#include "dispositivos.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

#include <algorithm>

#include "flujo/grabacion.h"
#include "grabacion.h"
#include "textos.h"

namespace {

const QString sufijo_monitor = QStringLiteral(".monitor");
constexpr int cada_cuanto_ms = 3000;

bool es_monitor(const QString& id) { return id.endsWith(sufijo_monitor); }

QProcessEnvironment entorno_de_hijo() {
    QProcessEnvironment entorno = QProcessEnvironment::systemEnvironment();
    entorno.insert(QStringLiteral("TAQUI_HIJO"), QStringLiteral("1"));  // si la ventana muere, que termine
#ifdef Q_OS_WIN
    entorno.insert(QStringLiteral("TAQUI_CORTE_POR_ENTRADA"), QStringLiteral("1"));
#endif
    return entorno;
}

/// Lo mismo que para la grabación: en Windows `terminate()` no llega a un proceso de consola.
void pedir_que_termine(QProcess& proceso) {
#ifdef Q_OS_WIN
    proceso.closeWriteChannel();
#endif
    proceso.terminate();
}

}  // namespace

Dispositivos::Dispositivos(QString programa, QObject* parent) : QObject(parent), programa_(std::move(programa)) {
    listador_.setProcessEnvironment(entorno_de_hijo());
    previa_.setProcessEnvironment(entorno_de_hijo());
    connect(&listador_, &QProcess::readyReadStandardError, this,
            [this] { errores_de_lista_ += QString::fromUtf8(listador_.readAllStandardError()); });
    connect(&listador_, &QProcess::finished, this, [this] { leer_lista(); });
    connect(&listador_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        problema_ = listador_.errorString();
        emit lista();
    });
    connect(&previa_, &QProcess::readyReadStandardOutput, this, [this] { leer_previa(); });
    connect(&previa_, &QProcess::readyReadStandardError, this,
            [this] { errores_de_previa_ += QString::fromUtf8(previa_.readAllStandardError()); });
    connect(&previa_, &QProcess::finished, this, [this](int codigo, QProcess::ExitStatus como) {
        leer_previa();
        if (codigo != 0 || como != QProcess::NormalExit) {
            // Cortarla a propósito no es un problema; que se caiga sola, sí.
            if (mirando_ && !grabando_) problema_de_previa_ = motivoDe(errores_de_previa_);
        }
        for (auto& n : niveles_) n = {-120, -120, {}};
        emit medida();
        emit previa();
    });
    connect(&previa_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        problema_de_previa_ = previa_.errorString();
        emit previa();
    });
    vuelta_.setInterval(cada_cuanto_ms);
    connect(&vuelta_, &QTimer::timeout, this, [this] { actualizar(); });
}

Dispositivos::~Dispositivos() {
    listador_.disconnect(this);
    previa_.disconnect(this);
    if (listador_.state() != QProcess::NotRunning) listador_.kill();
    if (previa_.state() != QProcess::NotRunning) {
        pedir_que_termine(previa_);
        if (!previa_.waitForFinished(3000)) previa_.kill();
    }
}

QString Dispositivos::predeterminado(bool entrada) const {
    for (const auto& d : hay_)
        if (d.entrada == entrada && d.predeterminado && !(entrada && es_monitor(d.id))) return d.id;
    return {};
}

QString Dispositivos::micResuelto() const {
    if (mic_elegido_.isEmpty() && salida_elegida_.isEmpty()) return {};
    const QString mic = mic_elegido_.isEmpty() ? predeterminado(true) : mic_elegido_;
    return sistemaResuelto().isEmpty() ? QString() : mic;
}

QString Dispositivos::sistemaResuelto() const {
    if (mic_elegido_.isEmpty() && salida_elegida_.isEmpty()) return {};
    const QString mic = mic_elegido_.isEmpty() ? predeterminado(true) : mic_elegido_;
    const QString salida = salida_elegida_.isEmpty() ? predeterminado(false) : salida_elegida_;
    return mic.isEmpty() || salida.isEmpty() ? QString() : salida + sufijo_monitor;
}

QVariantList Dispositivos::opciones(bool entrada, const QString& elegido) const {
    QVariantList lista;
    QString por_defecto;
    bool esta = elegido.isEmpty();
    QVariantList cuales;
    for (const auto& d : hay_) {
        if (d.entrada != entrada || (entrada && es_monitor(d.id))) continue;
        if (d.predeterminado) por_defecto = d.nombre;
        esta = esta || d.id == elegido;
        cuales.push_back(QVariantMap{{"id", d.id},
                                     {"etiqueta", d.predeterminado ? d.nombre + QStringLiteral(" (predeterminado)") : d.nombre},
                                     {"predeterminado", d.predeterminado}});
    }
    lista.push_back(QVariantMap{
        {"id", QString()},
        {"etiqueta", por_defecto.isEmpty() ? QStringLiteral("El predeterminado del sistema")
                                           : QStringLiteral("Seguir al predeterminado: ") + por_defecto},
        {"predeterminado", false}});
    lista += cuales;
    if (!esta)  // lo elegido ya no está: se sigue viendo, y grabar con eso avisa que no existe
        lista.push_back(QVariantMap{{"id", elegido}, {"etiqueta", QStringLiteral("No conectado: ") + elegido}, {"predeterminado", false}});
    return lista;
}

QString Dispositivos::firma() const {
    QStringList partes;
    for (const auto& d : hay_) partes << d.id + (d.entrada ? "<" : ">") + (d.predeterminado ? "*" : "");
    partes.sort();
    return partes.join(QLatin1Char('|'));
}

void Dispositivos::actualizar() {
    if (listador_.state() != QProcess::NotRunning) return;
    errores_de_lista_.clear();
    listador_.start(programa_, {"--etapa", "dispositivos", "--json"});
}

void Dispositivos::leer_lista() {
    const QJsonDocument doc = QJsonDocument::fromJson(listador_.readAllStandardOutput());
    if (listador_.exitCode() != 0 || listador_.exitStatus() != QProcess::NormalExit || !doc.isArray()) {
        problema_ = QStringLiteral("No se pudo ver qué dispositivos de audio hay.\n") + motivoDe(errores_de_lista_);
        hay_.clear();
        hay_lista_ = false;
    } else {
        problema_.clear();
        hay_.clear();
        for (const QJsonValue& v : doc.array()) {
            const QJsonObject o = v.toObject();
            hay_.push_back({o.value("id").toString(), o.value("nombre").toString(), o.value("entrada").toBool(),
                            o.value("predeterminado").toBool()});
        }
        hay_lista_ = true;
    }
    microfonos_ = opciones(true, mic_elegido_);
    salidas_ = opciones(false, salida_elegida_);
    emit lista();
    emit equipos();
    // La primera vez, o si algo se enchufó, se desenchufó o cambió de predeterminado, la previa vuelve a empezar.
    const QString ahora = firma();
    const bool cambio = ahora != firma_vista_;
    firma_vista_ = ahora;
    if (mirando_ && !grabando_ && (cambio || !previaActiva())) {
        if (cambio) {
            reiniciar_previa();
        } else if (problema_de_previa_.isEmpty()) {
            arrancar_previa();
        }
    }
}

void Dispositivos::elegirMic(const QString& id) {
    if (id == mic_elegido_) return;
    mic_elegido_ = id;
    cambio_la_eleccion();
}

void Dispositivos::elegirSalida(const QString& id) {
    if (id == salida_elegida_) return;
    salida_elegida_ = id;
    cambio_la_eleccion();
}

void Dispositivos::cambio_la_eleccion() {
    microfonos_ = opciones(true, mic_elegido_);
    salidas_ = opciones(false, salida_elegida_);
    emit eleccion();
    emit lista();
    emit equipos();
    if (mirando_ && !grabando_) reiniciar_previa();
}

void Dispositivos::ponerMirando(bool mirando) {
    if (mirando_ == mirando) return;
    mirando_ = mirando;
    if (mirando_) {  // también grabando: la lista tiene que estar al día para cambiar de equipo
        problema_de_previa_.clear();
        actualizar();
        vuelta_.start();
    } else {
        vuelta_.stop();
        parar_previa();
    }
    emit previa();
}

void Dispositivos::ponerGrabando(bool grabando) {
    if (grabando_ == grabando) return;
    grabando_ = grabando;
    if (grabando_) {
        parar_previa();  // la lista se sigue mirando si el diálogo está abierto; los niveles son los de la grabación
    } else if (mirando_) {
        problema_de_previa_.clear();
        actualizar();
        vuelta_.start();
    }
    emit previa();
}

void Dispositivos::arrancar_previa() {
    if (previa_.state() != QProcess::NotRunning) return;
    errores_de_previa_.clear();
    problema_de_previa_.clear();
    QStringList argumentos{"--etapa", "previa"};
    const QString mic = micResuelto(), sistema = sistemaResuelto();
    if (!mic.isEmpty() && !sistema.isEmpty()) argumentos << "--mic" << mic << "--sistema" << sistema;
    previa_.start(programa_, argumentos);
    emit previa();
}

void Dispositivos::parar_previa() {
    if (previa_.state() == QProcess::NotRunning) return;
    pedir_que_termine(previa_);
}

void Dispositivos::reiniciar_previa() {
    problema_de_previa_.clear();
    if (previa_.state() == QProcess::NotRunning) {
        arrancar_previa();
        return;
    }
    // Se espera a que la anterior termine para no dejar dos mirando a la vez.
    pedir_que_termine(previa_);
    previa_.waitForFinished(3000);
    if (previa_.state() != QProcess::NotRunning) previa_.kill();
    previa_.waitForFinished(1000);
    if (mirando_ && !grabando_) arrancar_previa();
}

void Dispositivos::leer_previa() {
    bool hubo = false;
    while (previa_.canReadLine()) {
        const std::string linea = previa_.readLine().trimmed().toStdString();
        if (const auto fuente = taqui::flujo::entender_fuente(linea)) {
            niveles_[fuente->fuente].equipo = QString::fromStdString(fuente->dispositivo);
            hubo = true;
            continue;
        }
        const auto niveles = taqui::flujo::entender_niveles(linea);
        if (!niveles) continue;
        for (int i = 0; i < 2; ++i) {
            niveles_[i].db = niveles->entrada_rms_dbfs[i];
            niveles_[i].pico_db = niveles->entrada_pico_dbfs[i];
        }
        hubo = true;
    }
    if (hubo) emit medida();
}

void conectar(Dispositivos& dispositivos, Grabacion& grabacion) {
    const auto pasar = [&] { grabacion.ponerEquipos(dispositivos.micResuelto(), dispositivos.sistemaResuelto()); };
    QObject::connect(&dispositivos, &Dispositivos::equipos, &grabacion, pasar);
    QObject::connect(&grabacion, &Grabacion::cambio, &dispositivos, [&] { dispositivos.ponerGrabando(grabacion.activa()); });
    pasar();
}
