#include "proceso.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <array>

#include "biblioteca.h"
#include "audio/rutas.h"
#include "flujo/procesamiento.h"
#include "motores/instalacion.h"
#include "motores/instalar.h"
#include "textos.h"

namespace {

using taqui::flujo::Novedad;

constexpr std::array<const char*, 4> orden{"preparar", "voces", "transcribir", "asociar"};
constexpr std::array<const char*, 4> rotulos{"Preparar el audio", "Separar voces", "Transcribir", "Juntar voces y texto"};
constexpr int lineas_guardadas = 200;

}  // namespace

/// En Windows `terminate()` no llega a un proceso de consola: se le cierra la entrada, que taqui toma como pedido de corte.
void Proceso::pedir_que_termine() {
#ifdef Q_OS_WIN
    proceso_.closeWriteChannel();
#endif
    proceso_.terminate();
}

Proceso::Proceso(QString programa, QString raiz, QString motores, QObject* parent)
    : QObject(parent), programa_(std::move(programa)), raiz_(QDir::cleanPath(raiz)), motores_(std::move(motores)) {
    revisarMotores();
    QProcessEnvironment entorno = QProcessEnvironment::systemEnvironment();
    entorno.insert(QStringLiteral("TAQUI_HIJO"), QStringLiteral("1"));  // si la ventana muere, que no siga solo
#ifdef Q_OS_WIN
    entorno.insert(QStringLiteral("TAQUI_CORTE_POR_ENTRADA"), QStringLiteral("1"));  // Windows no tiene señal de terminar
#endif
    proceso_.setProcessEnvironment(entorno);
    connect(&proceso_, &QProcess::readyReadStandardOutput, this, &Proceso::leer);
    connect(&proceso_, &QProcess::readyReadStandardError, this,
            [this] { errores_ += QString::fromUtf8(proceso_.readAllStandardError()); });
    connect(&proceso_, &QProcess::finished, this, [this](int codigo, QProcess::ExitStatus como) {
        leer();
        const bool mal = codigo != 0 || como != QProcess::NormalExit;
        // Una vez empezado, el motivo queda en la reunión y lo muestra la lista.
        const bool bien = !mal && !cortando_;
        cerrar(mal && !cortando_ && !empezo_ ? motivoDe(errores_) : QString());
        if (bien) emit completo(carpeta_);
    });
    connect(&proceso_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) cerrar(proceso_.errorString());
    });
}

Proceso::~Proceso() {
    proceso_.disconnect(this);
    if (proceso_.state() == QProcess::NotRunning) return;
    pedir_que_termine();
    if (!proceso_.waitForFinished(5000)) proceso_.kill();
}

QVariantList Proceso::etapas() const {
    QVariantList salida;
    for (int i = 0; i < static_cast<int>(orden.size()); ++i) {
        const char* estado = i < hechas_ ? "hecha" : (i == etapa_ ? "actual" : "pendiente");
        salida.append(QVariantMap{{"texto", QString::fromUtf8(rotulos[static_cast<std::size_t>(i)])},
                                  {"estado", QString::fromUtf8(estado)}});
    }
    return salida;
}

QString Proceso::detalle() const {
    const QString dicho = registro_.join(QLatin1Char('\n'));
    return errores_.isEmpty() ? dicho : dicho + QLatin1Char('\n') + errores_.trimmed();
}

QString Proceso::programa() const {
    // Dentro de un AppImage el programa está en un montaje que cambia en cada arranque: el que vale es el archivo.
    const QString imagen = qEnvironmentVariable("APPIMAGE");
    return imagen.isEmpty() ? programa_ : imagen;
}

QString Proceso::comandoInstalar() const {
    const QString programa = this->programa();
    const bool comillas = programa.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9_./+=:@%-]")));
    QString texto = comillas ? QStringLiteral("'") + QString(programa).replace(QLatin1Char('\''), QStringLiteral("'\\''")) +
                                   QStringLiteral("'")
                             : programa;
    return texto + QStringLiteral(" --etapa instalar");
}

void Proceso::revisarMotores() {
    const std::filesystem::path carpeta =
        motores_.isEmpty() ? taqui::motores::motores_por_defecto() : std::filesystem::path(motores_.toStdU16String());
    const bool faltan = !taqui::motores::faltantes(taqui::motores::paquetes_de_taqui(), carpeta).empty();
    if (faltan == motoresFaltan_) return;
    motoresFaltan_ = faltan;
    emit motoresCambio();
}

void Proceso::ponerDispositivo(const QString& dispositivo) {
    const bool conocido = dispositivo == QStringLiteral("cpu") || dispositivo == QStringLiteral("gpu");
    const QString nuevo = conocido ? dispositivo : QStringLiteral("auto");
    if (nuevo == dispositivo_) return;
    dispositivo_ = nuevo;
    emit ajustesCambio();
}

void Proceso::elegirCarpetaNuevas(const QUrl& carpeta) {
    const QString nueva = QDir::cleanPath(carpeta.toLocalFile());
    if (nueva.isEmpty() || nueva == raiz_) return;
    raiz_ = nueva;
    emit ajustesCambio();
}

void Proceso::importar(const QList<QUrl>& audios) {
    if (activo_ || audios.isEmpty()) return;
    QStringList rutas;
    for (const auto& url : audios) rutas.append(url.toLocalFile());
    std::sort(rutas.begin(), rutas.end(), [](const QString& a, const QString& b) {
        return QString::localeAwareCompare(QFileInfo(a).fileName(), QFileInfo(b).fileName()) < 0;
    });
    empezar(reunionNueva(raiz_), QFileInfo(rutas.front()).completeBaseName(), rutas);
}

void Proceso::reanudar(const QString& carpeta) {
    if (activo_ || carpeta.isEmpty()) return;
    empezar(QDir::cleanPath(carpeta), QFileInfo(carpeta).fileName(), {});
}

void Proceso::empezar(const QString& carpeta, const QString& nombre, const QStringList& audios) {
    carpeta_ = carpeta;
    nombre_ = nombre;
    problema_.clear();
    errores_.clear();
    registro_.clear();
    etapa_ = -1;
    hechas_ = 0;
    avance_ = -1;
    cortando_ = empezo_ = false;
    activo_ = true;
    emit cambio();
    QStringList argumentos = QStringList{"--etapa", "procesar", "--reunion", carpeta_} + audios;
    if (dispositivo_ != QStringLiteral("auto")) argumentos += {QStringLiteral("--dispositivo"), dispositivo_};
    proceso_.start(programa_, argumentos);
}

void Proceso::cancelar() {
    if (!activo_ || cortando_) return;
    cortando_ = true;
    emit cambio();
    const auto cual = proceso_.processId();
    pedir_que_termine();
    QTimer::singleShot(5000, this, [this, cual] {
        if (proceso_.state() != QProcess::NotRunning && proceso_.processId() == cual) proceso_.kill();
    });
}

void Proceso::olvidar() {
    if (activo_) return;
    problema_.clear();
    carpeta_.clear();
    emit cambio();
}

void Proceso::leer() {
    while (proceso_.canReadLine()) entender(proceso_.readLine().trimmed().toStdString());
}

void Proceso::entender(const std::string& linea) {
    const Novedad novedad = taqui::flujo::entender_linea(linea);
    if (novedad.tipo != Novedad::Tipo::avance) {
        registro_.append(QString::fromStdString(linea));
        if (registro_.size() > lineas_guardadas) registro_.removeFirst();
    }
    const auto posicion = static_cast<int>(std::find(orden.begin(), orden.end(), novedad.etapa) - orden.begin());
    const bool conocida = posicion < static_cast<int>(orden.size());
    if (novedad.tipo == Novedad::Tipo::avance) {
        avance_ = novedad.porcentaje;
    } else if (conocida && novedad.tipo == Novedad::Tipo::empieza) {
        etapa_ = hechas_ = posicion;
        avance_ = -1;
    } else if (conocida && novedad.tipo == Novedad::Tipo::ya_estaba) {
        hechas_ = posicion + 1;
    }
    const bool primera = conocida && !empezo_;
    if (primera) empezo_ = true;
    emit cambio();
    if (primera)
        emit aparecio(carpeta_);
    else if (conocida && novedad.tipo == Novedad::Tipo::empieza)
        emit paso(carpeta_);
}

void Proceso::cerrar(const QString& problema) {
    if (!activo_) return;
    activo_ = cortando_ = false;
    problema_ = problema.isEmpty() ? QString() : QStringLiteral("No se pudo empezar a procesar.\n") + problema;
    emit cambio();
    revisarMotores();
    emit termino(carpeta_);
}

void conectar(Proceso& proceso, Biblioteca& biblioteca) {
    QObject::connect(&proceso, &Proceso::aparecio, &biblioteca, &Biblioteca::mostrar);
    // Al terminar de importar la reunión ya tiene nombre y duración.
    QObject::connect(&proceso, &Proceso::paso, &biblioteca, [&biblioteca](const QString& carpeta) {
        if (biblioteca.carpeta() == QFileInfo(carpeta).path()) biblioteca.actualizar();
    });
    QObject::connect(&proceso, &Proceso::termino, &biblioteca, [&biblioteca](const QString& carpeta) {
        if (biblioteca.carpeta() != QFileInfo(carpeta).path()) return;
        const bool nada = biblioteca.elegida() < 0;
        biblioteca.actualizar();
        if (nada) biblioteca.mostrar(carpeta);
    });
}
