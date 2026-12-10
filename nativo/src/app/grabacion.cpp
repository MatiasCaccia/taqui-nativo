#include "grabacion.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>

#include "biblioteca.h"
#include "flujo/grabacion.h"
#include "flujo/recuperacion.h"
#include "textos.h"

namespace {

constexpr int se_sigue_avisando = 20;  // unos 2 s

/// Qué decir de una fuente: `grabado` es lo que queda en el archivo y `llega`, lo que entra antes del volumen.
QString descripcion(double grabado_dbfs, double llega_dbfs, bool silencio, bool satura_al_entrar, bool satura) {
    if (silencio) return llega_dbfs < -60 ? QStringLiteral("Silenciado · sin señal") : QStringLiteral("Silenciado · llega señal");
    if (satura_al_entrar) return QStringLiteral("Satura a la entrada: bajar acá no lo arregla");
    if (satura) return QStringLiteral("Satura: bajá el volumen");
    if (grabado_dbfs < -60) return QStringLiteral("Sin señal");
    return QStringLiteral("Con señal (%1 dB)").arg(std::lround(grabado_dbfs)).replace(QLatin1Char('-'), QChar(0x2212));
}

double sobre_60(double dbfs) { return std::clamp((dbfs + 60.0) / 60.0, 0.0, 1.0); }

constexpr double tope = -0.1;  // dBFS a partir de los que se avisa

}  // namespace

/// En Windows `terminate()` no llega a un proceso de consola: se le cierra la entrada, que taqui toma como pedido de corte.
void Grabacion::pedir_que_termine() {
#ifdef Q_OS_WIN
    proceso_.closeWriteChannel();
#endif
    proceso_.terminate();
}

Grabacion::Grabacion(QString programa, QObject* parent) : QObject(parent), programa_(std::move(programa)) {
    QProcessEnvironment entorno = QProcessEnvironment::systemEnvironment();
    entorno.insert(QStringLiteral("TAQUI_HIJO"), QStringLiteral("1"));  // si la ventana muere, que termine y guarde
#ifdef Q_OS_WIN
    entorno.insert(QStringLiteral("TAQUI_CORTE_POR_ENTRADA"), QStringLiteral("1"));  // Windows no tiene señal de terminar
#endif
    proceso_.setProcessEnvironment(entorno);
    connect(&proceso_, &QProcess::readyReadStandardOutput, this, &Grabacion::leer);
    connect(&proceso_, &QProcess::readyReadStandardError, this,
            [this] { errores_ += QString::fromUtf8(proceso_.readAllStandardError()); });
    connect(&proceso_, &QProcess::finished, this, [this](int codigo, QProcess::ExitStatus como) {
        leer();
        const bool bien = codigo == 0 && como == QProcess::NormalExit;
        cerrar(bien ? QString() : motivoDe(errores_));
    });
    connect(&proceso_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) cerrar(proceso_.errorString());
    });
    connect(&recuperacion_, &QProcess::readyReadStandardError, this,
            [this] { errores_de_recuperacion_ += QString::fromUtf8(recuperacion_.readAllStandardError()); });
    connect(&recuperacion_, &QProcess::finished, this, [this](int codigo, QProcess::ExitStatus como) {
        const bool bien = codigo == 0 && como == QProcess::NormalExit;
        cerrar_recuperacion(bien ? QString() : motivoDe(errores_de_recuperacion_));
    });
    connect(&recuperacion_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) cerrar_recuperacion(recuperacion_.errorString());
    });
}

/// Cortar en seco perdería la reunión: se le pide que termine y se espera a que guarde. Una recuperación se espera.
Grabacion::~Grabacion() {
    recuperacion_.disconnect(this);
    if (recuperacion_.state() != QProcess::NotRunning) recuperacion_.waitForFinished(60000);
    proceso_.disconnect(this);
    if (proceso_.state() == QProcess::NotRunning) return;
    pedir_que_termine();
    proceso_.waitForFinished(60000);
}

void Grabacion::recuperar(const QString& wav) {
    if (recuperando() || wav.isEmpty()) return;
    const QString raiz = QFileInfo(QFileInfo(wav).path()).path();  // la carpeta que tiene a «grabaciones»
    recuperada_ = reunionNueva(raiz);
    problema_de_recuperacion_.clear();
    errores_de_recuperacion_.clear();
    recuperacion_.start(programa_, {"--etapa", "recuperar", "--reunion", recuperada_, wav});
    emit recuperacion();
}

void Grabacion::cerrar_recuperacion(const QString& problema) {
    const bool en_la_lista = QFileInfo::exists(recuperada_ + QStringLiteral("/workflow.json"));
    if (!problema.isEmpty() || !en_la_lista)
        problema_de_recuperacion_ = QStringLiteral("No se pudo recuperar la grabación.\n") + problema;
    emit recuperacion();
    if (en_la_lista)
        emit guardada(recuperada_);
    else
        emit quedaronCambios();
}

void Grabacion::noAvisarMas(const QString& wav) {
    problema_de_recuperacion_.clear();
    try {
        taqui::flujo::no_avisar_mas(taqui::flujo::interrumpida_en(std::filesystem::path(wav.toStdU16String())));
    } catch (const std::runtime_error& error) {
        problema_de_recuperacion_ = QString::fromUtf8(error.what());
    }
    emit recuperacion();
    emit quedaronCambios();
}

QString Grabacion::aviso() const { return QString::fromUtf8(taqui::flujo::aviso_de_grabacion); }

QString Grabacion::reloj() const {
    const auto total = static_cast<long long>(segundos_);
    return QStringLiteral("%1:%2:%3")
        .arg(total / 3600, 2, 10, QLatin1Char('0'))
        .arg(total / 60 % 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

void Grabacion::empezar(const QString& raiz) {
    if (activa_ || raiz.isEmpty()) return;
    const QString limpia = QDir::cleanPath(raiz);
    carpeta_ = reunionNueva(limpia);
    QDir().mkpath(carpeta_);  // desde ya, para que una importación del mismo minuto no tome el nombre
    problema_.clear();
    errores_.clear();
    segundos_ = 0;
    for (Fuente& f : fuentes_) f = {0, -120, -120, QStringLiteral("Esperando…"), 0, 0, QString(), false};
    for (auto& c : controles_) c.silencio = false;
    saturando_ = 0;
    terminando_ = llegando_ = false;
    activa_ = true;
    emit mezclador();
    emit medida();
    emit cambio();
    QStringList argumentos{"--etapa", "grabar", "--salida", limpia + QStringLiteral("/grabaciones"), "--reunion",
                           carpeta_, "--niveles", "--controles", "--avisado", QDateTime::currentDateTime().toString(Qt::ISODate)};
    if (!mic_.isEmpty() && !sistema_.isEmpty()) argumentos << "--mic" << mic_ << "--sistema" << sistema_;
    proceso_.start(programa_, argumentos);
    for (std::size_t i = 0; i < 2; ++i)
        if (!(controles_[i] == taqui::audio::Control{})) enviar(i);
}

void Grabacion::ponerEquipos(const QString& mic, const QString& sistema) {
    if (mic == mic_ && sistema == sistema_) return;
    mic_ = mic;
    sistema_ = sistema;
    // En plena grabación, el cambio vale ya: la captura reabre lo que cambió y anota el hueco.
    if (activa_ && !terminando_ && proceso_.state() != QProcess::NotRunning)
        proceso_.write(QByteArray::fromStdString(taqui::flujo::linea_de_equipos(mic.toStdString(), sistema.toStdString()) + "\n"));
}

void Grabacion::ponerVolumen(int fuente, double db) {
    if (fuente < 0 || fuente > 1) return;
    const double nuevo = std::clamp(db, taqui::audio::volumen_minimo_db, taqui::audio::volumen_maximo_db);
    auto& control = controles_[fuente];
    if (nuevo == control.volumen_db) return;
    control.volumen_db = nuevo;
    enviar(static_cast<std::size_t>(fuente));
    emit mezclador();
    emit volumenCambio();
}

void Grabacion::silenciar(int fuente, bool callada) {
    if (fuente < 0 || fuente > 1 || controles_[fuente].silencio == callada) return;
    controles_[fuente].silencio = callada;
    enviar(static_cast<std::size_t>(fuente));
    emit mezclador();
}

void Grabacion::enviar(std::size_t fuente) {
    if (!activa_ || proceso_.state() == QProcess::NotRunning) return;
    proceso_.write(QByteArray::fromStdString(taqui::flujo::linea_de_orden({fuente, controles_[fuente]}) + "\n"));
}

void Grabacion::terminar() {
    if (!activa_ || terminando_) return;
    terminando_ = true;
    emit cambio();
    pedir_que_termine();  // no se lo mata después: está guardando
}

void Grabacion::olvidar() {
    if (activa_) return;
    problema_.clear();
    emit cambio();
}

void Grabacion::leer() {
    bool hubo = false;
    while (proceso_.canReadLine()) {
        const std::string linea = proceso_.readLine().trimmed().toStdString();
        if (const auto cambio_de = taqui::flujo::entender_fuente(linea)) {
            Fuente& f = fuentes_[cambio_de->fuente];
            f.ausente = cambio_de->dispositivo.empty();
            f.equipo = !f.ausente ? QString::fromStdString(cambio_de->dispositivo)
                       : cambio_de->fuente == 0
                           ? QStringLiteral("Sin micrófono: se graba silencio hasta que vuelva uno.")
                           : QStringLiteral("Sin salida de audio: se graba silencio hasta que vuelva una.");
            hubo = true;
            continue;
        }
        const auto niveles = taqui::flujo::entender_niveles(linea);
        if (!niveles) continue;
        segundos_ = niveles->segundos;
        const auto avisar = [](int& quedan, bool pasa) { quedan = pasa ? se_sigue_avisando : std::max(0, quedan - 1); };
        for (int i = 0; i < 2; ++i) {
            Fuente& f = fuentes_[i];
            const bool silencio = controles_[i].silencio;
            avisar(f.saturada_al_entrar, niveles->entrada_pico_dbfs[i] >= tope);
            avisar(f.saturada, !silencio && niveles->pico_dbfs[i] >= tope);
            // Silenciada, la barra muestra lo que llega; si no, lo que queda grabado.
            f.db = silencio ? niveles->entrada_rms_dbfs[i] : niveles->rms_dbfs[i];
            f.pico_db = silencio ? niveles->entrada_pico_dbfs[i] : niveles->pico_dbfs[i];
            f.nivel = sobre_60(f.db);
            f.texto = f.ausente ? QStringLiteral("Sin dispositivo")
                                : descripcion(niveles->rms_dbfs[i], niveles->entrada_rms_dbfs[i], silencio,
                                              f.saturada_al_entrar > 0, f.saturada > 0);
        }
        avisar(saturando_, niveles->saturadas > 0);
        hubo = llegando_ = true;
    }
    if (hubo) emit medida();
}

void Grabacion::cerrar(const QString& problema) {
    if (!activa_) return;
    activa_ = terminando_ = false;
    const bool en_la_lista = QFileInfo::exists(carpeta_ + QStringLiteral("/workflow.json"));
    if (!problema.isEmpty() || !en_la_lista)
        problema_ = QStringLiteral("La grabación no terminó bien.\n") +
                    (problema.isEmpty() ? QStringLiteral("No quedó guardada ninguna reunión.") : problema);
    if (!en_la_lista) QDir().rmdir(carpeta_);  // solo si quedó vacía
    emit cambio();
    if (en_la_lista)
        emit guardada(carpeta_);
    else
        emit quedaronCambios();  // puede haber quedado audio para recuperar
}

void conectar(Grabacion& grabacion, Biblioteca& biblioteca) {
    QObject::connect(&grabacion, &Grabacion::guardada, &biblioteca, &Biblioteca::mostrar);
    QObject::connect(&grabacion, &Grabacion::quedaronCambios, &biblioteca, &Biblioteca::actualizar);
}
