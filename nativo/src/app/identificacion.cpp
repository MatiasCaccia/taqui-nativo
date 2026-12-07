#include "identificacion.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <optional>

#include "aparte.h"
#include "biblioteca.h"
#include "nucleo/nombres.h"
#include "nucleo/tiempos.h"
#include "proceso.h"
#include "textos.h"

namespace {

std::filesystem::path ruta(const QString& texto) { return std::filesystem::path(texto.toStdU16String()); }

QString habla(taqui::nucleo::Ms ms) {
    const auto s = (ms + 500) / 1000;
    if (s < 60) return QStringLiteral("habla %1 s").arg(s);
    return QStringLiteral("habla %1 min %2 s").arg(s / 60).arg(s % 60);
}

}  // namespace

Identificacion::Identificacion(taqui::audio::Reproductor::Salida salida, QObject* parent)
    : QObject(parent), reproductor_(salida) {
    reloj_.setInterval(100);
    connect(&reloj_, &QTimer::timeout, this, [this] {
        if (reproductor_.sonando()) return;
        callar();
        emit cambio();
    });
}

const Identificacion::Sesion* Identificacion::actual() const {
    const auto it = abiertas_.find(mirando_);
    return it == abiertas_.end() ? nullptr : &it->second;
}

Identificacion::Sesion* Identificacion::actual() {
    const auto it = abiertas_.find(mirando_);
    return it == abiertas_.end() ? nullptr : &it->second;
}

int Identificacion::cuantas() const { return actual() ? static_cast<int>(actual()->escritos.size()) : 0; }
bool Identificacion::guardada() const { return actual() && actual()->datos.guardada; }
QString Identificacion::avisoTildes() const { return actual() ? actual()->aviso : QString(); }
QString Identificacion::problema() const { return actual() ? actual()->problema : QString(); }
bool Identificacion::trabajando() const { return actual() && actual()->guardando; }

std::map<std::string, std::string> Identificacion::escritos(const Sesion& sesion) const {
    std::map<std::string, std::string> salida;
    for (std::size_t i = 0; i < sesion.escritos.size(); ++i)
        salida[sesion.datos.voces[i].etiqueta] = sesion.escritos[i].toStdString();
    return salida;
}

QVariantList Identificacion::voces() const {
    const Sesion* sesion = actual();
    if (!sesion) return {};
    std::vector<std::string> orden;
    for (const auto& voz : sesion->datos.voces) orden.push_back(voz.etiqueta);
    const auto todos = escritos(*sesion);
    QVariantList salida;
    for (std::size_t i = 0; i < sesion->datos.voces.size(); ++i) {
        const auto& voz = sesion->datos.voces[i];
        const auto& fragmento = voz.fragmentos[sesion->cual[i] - 1];
        QStringList avisos;
        if (fragmento.superpuesto) avisos.append(QStringLiteral("Esta voz nunca habla sola: se oye otra."));
        if (fragmento.texto_incierto) avisos.append(QStringLiteral("El texto puede no coincidir del todo con lo que se oye."));
        QStringList parecidos;
        for (const auto& nombre : taqui::nucleo::sugerencias(orden, todos, voz.etiqueta))
            if (QString::fromStdString(nombre) != sesion->escritos[i]) parecidos.append(QString::fromStdString(nombre));
        salida.append(QVariantMap{
            {"etiqueta", QString::fromStdString(voz.etiqueta)},
            {"habla", habla(voz.tiempo_habla)},
            {"texto", QString::fromStdString(fragmento.texto)},
            {"contador", QStringLiteral("fragmento %1 de %2").arg(sesion->cual[i]).arg(voz.fragmentos.size())},
            {"hayOtro", voz.fragmentos.size() > 1},
            {"aviso", avisos.join(QLatin1Char(' '))},
            {"nombre", sesion->escritos[i]},
            {"sugerencias", parecidos}});
    }
    return salida;
}

void Identificacion::mirar(const QString& reunion) {
    const QString cual = reunion.isEmpty() ? QString() : QDir::cleanPath(reunion);
    if (cual == mirando_) return;
    callar();
    mirando_ = cual;
    emit cambio();
}

bool Identificacion::abrir(const QString& reunion, bool soloSiFaltan) {
    const QString cual = QDir::cleanPath(reunion);
    if (abiertas_.count(cual)) return true;
    Sesion sesion;
    try {
        sesion.datos = taqui::flujo::leer_identificacion(ruta(cual));
        if (sesion.datos.voces.empty()) sesion.problema = QStringLiteral("No se detectaron voces en esta reunión.");
    } catch (const std::exception& error) {
        sesion.problema = QStringLiteral("No se pueden pedir los nombres.\n") + motivoDe(QString::fromUtf8(error.what()));
    }
    if (soloSiFaltan && (sesion.datos.guardada || sesion.datos.voces.empty())) return false;
    for (const auto& voz : sesion.datos.voces) {
        const auto nombre = sesion.datos.nombres.find(voz.etiqueta);
        sesion.escritos.push_back(nombre == sesion.datos.nombres.end() ? QString() : QString::fromStdString(nombre->second));
        sesion.cual.push_back(sesion.datos.fragmento.at(voz.etiqueta));
    }
    abiertas_.emplace(cual, std::move(sesion));
    return true;
}

void Identificacion::pedir(const QString& reunion) {
    if (reunion.isEmpty()) return;
    abrir(reunion, false);
    emit cambio();
}

void Identificacion::pedirSiFaltan(const QString& reunion) {
    if (abrir(reunion, true)) emit cambio();
}

bool Identificacion::existe(int voz) const { return voz >= 0 && voz < cuantas(); }

void Identificacion::escribir(int voz, const QString& nombre) {
    if (!existe(voz) || trabajando()) return;
    Sesion& sesion = *actual();
    if (sesion.escritos[static_cast<std::size_t>(voz)] == nombre) return;
    sesion.escritos[static_cast<std::size_t>(voz)] = nombre;
    sesion.avisadas = false;
    sesion.aviso.clear();
    emit cambio();
}

void Identificacion::tocar(int voz) {
    callar();
    Sesion& sesion = *actual();
    const auto i = static_cast<std::size_t>(voz);
    const auto& fragmento = sesion.datos.voces[i].fragmentos[sesion.cual[i] - 1];
    sesion.problema.clear();
    try {
        reproductor_.tocar(ruta(mirando_) / "audio.wav", static_cast<std::uint64_t>(fragmento.intervalo.ini),
                           static_cast<std::uint64_t>(fragmento.intervalo.fin - fragmento.intervalo.ini));
        sonando_ = voz;
        reloj_.start();
    } catch (const std::exception& error) {
        sesion.problema = QString::fromUtf8(error.what());
    }
}

void Identificacion::callar() {
    reloj_.stop();
    reproductor_.parar();
    sonando_ = -1;
}

void Identificacion::escuchar(int voz) {
    if (!existe(voz)) return;
    if (voz == sonando_)
        callar();
    else
        tocar(voz);
    emit cambio();
}

void Identificacion::otro(int voz) {
    if (!existe(voz)) return;
    Sesion& sesion = *actual();
    const auto i = static_cast<std::size_t>(voz);
    sesion.cual[i] = sesion.cual[i] % sesion.datos.voces[i].fragmentos.size() + 1;
    tocar(voz);  // pedir otro es querer oírlo
    emit cambio();
}

void Identificacion::guardar() {
    Sesion* sesion = actual();
    if (!sesion || sesion->escritos.empty() || sesion->guardando) return;
    std::vector<std::string> orden;
    for (const auto& voz : sesion->datos.voces) orden.push_back(voz.etiqueta);
    if (!sesion->avisadas) {
        QStringList distintos, pares;
        const auto nombres = taqui::nucleo::unificar_nombres(orden, escritos(*sesion));
        for (const auto& etiqueta : orden)
            if (const auto& nombre = nombres.at(etiqueta); nombre && !distintos.contains(QString::fromStdString(*nombre)))
                distintos.append(QString::fromStdString(*nombre));
        for (int a = 0; a < distintos.size(); ++a)
            for (int b = a + 1; b < distintos.size(); ++b)
                if (sinTildes(distintos[a]) == sinTildes(distintos[b]))
                    pares.append(QStringLiteral("%1 / %2").arg(distintos[a], distintos[b]));
        if (!pares.isEmpty()) {
            sesion->avisadas = true;
            sesion->aviso = QStringLiteral("Estos nombres difieren solo en tildes y van a quedar como personas distintas: ") +
                            pares.join(QStringLiteral("; ")) + QLatin1Char('.');
            emit cambio();
            return;
        }
    }
    std::map<std::string, std::size_t> fragmento;
    for (std::size_t i = 0; i < orden.size(); ++i) fragmento[orden[i]] = sesion->cual[i];
    escribirAparte(escritos(*sesion), std::move(fragmento), QStringLiteral("No se pudieron guardar los nombres.\n"));
}

void Identificacion::seguirSinNombres() {
    if (!actual() || trabajando()) return;
    escribirAparte(std::nullopt, {}, QStringLiteral("No se pudo guardar.\n"));
}

void Identificacion::escribirAparte(std::optional<std::map<std::string, std::string>> nombres,
                                    std::map<std::string, std::size_t> fragmento, const QString& queFallo) {
    callar();
    Sesion& sesion = *actual();
    sesion.guardando = true;
    sesion.problema.clear();
    emit cambio();
    aparte(
        hilos_, this,
        [cual = mirando_, nombres = std::move(nombres), fragmento = std::move(fragmento)] {
            try {
                if (nombres)
                    taqui::flujo::nombrar_voces(ruta(cual), *nombres, fragmento);
                else
                    taqui::flujo::nombrar_voces(ruta(cual), std::nullopt);
            } catch (const std::exception& error) {
                return QString::fromUtf8(error.what());
            }
            return QString();
        },
        [this, cual = mirando_, queFallo](const QString& error) {
            if (error.isEmpty()) {
                cerrar(cual);
                emit guardado(cual);
                return;
            }
            const auto it = abiertas_.find(cual);
            if (it == abiertas_.end()) return;
            it->second.guardando = false;
            it->second.problema = queFallo + error;
            emit cambio();
        });
}

void Identificacion::volver() {
    if (actual() && !trabajando()) cerrar(mirando_);
}

void Identificacion::cerrar(const QString& reunion) {
    if (reunion == mirando_) callar();
    abiertas_.erase(reunion);
    emit cambio();
}

void Identificacion::olvidar() {
    callar();
    abiertas_.clear();
    emit cambio();
}

void conectar(Identificacion& identificacion, Biblioteca& biblioteca, Proceso& proceso) {
    QObject::connect(&biblioteca, &Biblioteca::lecturaCambio, &identificacion,
                     [&identificacion, &biblioteca] { identificacion.mirar(biblioteca.carpetaElegida()); });
    QObject::connect(&identificacion, &Identificacion::guardado, &biblioteca, [&biblioteca](const QString& reunion) {
        if (biblioteca.carpeta() == QFileInfo(reunion).path()) biblioteca.actualizar();
    });
    QObject::connect(&proceso, &Proceso::completo, &identificacion, &Identificacion::pedirSiFaltan);
    identificacion.mirar(biblioteca.carpetaElegida());
}
