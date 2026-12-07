#include "biblioteca.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "flujo/grabacion.h"
#include "textos.h"

namespace {

using taqui::flujo::Estado;
using taqui::flujo::Reunion;

QString texto(const std::string& utf8) { return QString::fromStdString(utf8); }

std::filesystem::path ruta(const QString& carpeta) { return std::filesystem::path(carpeta.toStdU16String()); }

QString carpeta_de(const Reunion& reunion) { return QString::fromStdU16String(reunion.carpeta.u16string()); }

QString wav_de(const taqui::flujo::Interrumpida& g) { return QDir::cleanPath(QString::fromStdU16String(g.wav.u16string())); }

/// La fecha que anotó al empezar o, si no anotó, la del archivo.
QDateTime cuando(const taqui::flujo::Interrumpida& g) {
    const QDateTime anotada = QDateTime::fromString(texto(g.inicio), Qt::ISODate);
    return anotada.isValid() ? anotada : QFileInfo(wav_de(g)).lastModified();
}

/// La fecha que anota la reunión o, si no anota ninguna, la de su carpeta.
QDateTime cuando(const Reunion& reunion) {
    const QDateTime anotada = QDateTime::fromString(texto(reunion.fecha), Qt::ISODate);
    return anotada.isValid() ? anotada : QFileInfo(carpeta_de(reunion)).lastModified();
}

QString duracion(std::optional<double> segundos) {
    if (!segundos) return {};
    const auto total = static_cast<long long>(std::llround(*segundos));
    if (total < 60) return QStringLiteral("%1 s").arg(total);
    if (total < 3600) return QStringLiteral("%1 min").arg(total / 60);
    return QStringLiteral("%1 h %2 min").arg(total / 3600).arg(total / 60 % 60, 2, 10, QLatin1Char('0'));
}

/// El estado en texto, y con qué tono se lo acompaña: el color nunca es la única señal.
std::pair<QString, QString> estado(Estado e) {
    switch (e) {
        case Estado::completada: return {QStringLiteral("Completada"), QStringLiteral("bien")};
        case Estado::faltan_nombres: return {QStringLiteral("Faltan nombres"), QStringLiteral("atencion")};
        case Estado::sin_transcripcion: return {QStringLiteral("Sin procesar"), QStringLiteral("neutro")};
        case Estado::sin_terminar: return {QStringLiteral("Sin terminar"), QStringLiteral("atencion")};
        case Estado::fallida: return {QStringLiteral("Falló"), QStringLiteral("mal")};
        case Estado::cancelada: return {QStringLiteral("Cancelada"), QStringLiteral("neutro")};
        case Estado::ilegible: return {QStringLiteral("No se puede leer"), QStringLiteral("mal")};
        case Estado::sin_audio: return {QStringLiteral("Audio borrado"), QStringLiteral("neutro")};
    }
    return {};
}

/// Por qué no hay transcripción y qué se puede esperar al reanudar.
QString explicacion(const Reunion& reunion) {
    const QString guardado = QStringLiteral(" Lo que ya estaba hecho quedó guardado.");
    if (reunion.estado == Estado::cancelada) return QStringLiteral("Se canceló el procesamiento.") + guardado;
    if (reunion.estado == Estado::sin_terminar) return QStringLiteral("El procesamiento quedó a mitad de camino.") + guardado;
    if (reunion.estado == Estado::sin_transcripcion) return QStringLiteral("Esta reunión todavía no se procesó.");
    const QString titular = QStringLiteral("No se pudo %1.").arg(accionDe(reunion.etapa));
    const QString motivo = motivoDe(texto(reunion.error));
    return motivo.isEmpty() ? titular : titular + QLatin1Char('\n') + motivo;
}

}  // namespace

void Biblioteca::ponerTema(const QString& tema) {
    if (tema == tema_) return;
    tema_ = tema;
    emit temaCambio();
}

void Biblioteca::olvidarLectura() {
    elegida_ = -1;
    titulo_.clear();
    problema_.clear();
    detalle_.clear();
    reanudable_ = nombrable_ = borrable_ = false;
    avisos_.clear();
    turnos_.clear();
    lectura_ = {};
}

QString Biblioteca::claveDe(int posicion) const {
    if (posicion < 0) return {};
    const auto i = static_cast<std::size_t>(posicion);
    if (i < interrumpidas_.size()) return wav_de(interrumpidas_[i]);
    return QDir::cleanPath(carpeta_de(leidas_[i - interrumpidas_.size()]));
}

QString Biblioteca::carpetaElegida() const { return interrumpida().isEmpty() ? claveDe(elegida_) : QString(); }

QString Biblioteca::interrumpida() const {
    return elegida_ >= 0 && static_cast<std::size_t>(elegida_) < interrumpidas_.size() ? claveDe(elegida_) : QString();
}

int Biblioteca::posicionDe(const QString& reunion) const {
    for (int i = 0; i < static_cast<int>(interrumpidas_.size() + leidas_.size()); ++i)
        if (claveDe(i) == reunion) return i;
    return -1;
}

void Biblioteca::mostrar(const QString& reunion) {
    const QString cual = QDir::cleanPath(reunion);
    abrir(QFileInfo(cual).path());
    elegir(posicionDe(cual));
}

void Biblioteca::abrir(const QString& carpeta) {
    const QString antes = QDir::cleanPath(carpeta) == carpeta_ ? claveDe(elegida_) : QString();
    carpeta_ = QDir::cleanPath(carpeta);
    interrumpidas_ = carpeta.isEmpty() ? std::vector<taqui::flujo::Interrumpida>{}
                                       : taqui::flujo::consultar_interrumpidas(ruta(carpeta_) / "grabaciones");
    leidas_ = carpeta.isEmpty() ? std::vector<Reunion>{} : taqui::flujo::listar_reuniones(ruta(carpeta_));
    std::stable_sort(leidas_.begin(), leidas_.end(),
                     [](const Reunion& a, const Reunion& b) { return cuando(a) > cuando(b); });
    reuniones_.clear();
    for (const auto& g : interrumpidas_)
        reuniones_.append(QVariantMap{{"nombre", QFileInfo(wav_de(g)).completeBaseName()},
                                      {"carpeta", wav_de(g)},
                                      {"cuando", cuando(g).toLocalTime().toString("dd/MM/yyyy HH:mm")},
                                      {"duracion", duracion(g.duracion_s)},
                                      {"estado", QStringLiteral("Interrumpida")},
                                      {"tono", QStringLiteral("atencion")}});
    for (const auto& reunion : leidas_) {
        const auto [nombre, tono] = estado(reunion.estado);
        reuniones_.append(QVariantMap{{"nombre", texto(reunion.nombre)},
                                      {"carpeta", QDir::cleanPath(carpeta_de(reunion))},
                                      {"cuando", cuando(reunion).toLocalTime().toString("dd/MM/yyyy HH:mm")},
                                      {"duracion", duracion(reunion.duracion_s)},
                                      {"estado", nombre},
                                      {"tono", tono}});
    }
    olvidarLectura();
    actualizando_ = true;
    emit listaCambio();
    actualizando_ = false;
    if (const int sigue = antes.isEmpty() ? -1 : posicionDe(antes); sigue >= 0)
        elegir(sigue);
    else
        emit lecturaCambio();
}

void Biblioteca::elegir(int indice) {
    if (actualizando_ || indice == elegida_) return;
    olvidarLectura();
    const int antes = static_cast<int>(interrumpidas_.size());
    if (indice >= 0 && indice < antes) {
        const auto& g = interrumpidas_[static_cast<std::size_t>(indice)];
        elegida_ = indice;
        titulo_ = QFileInfo(wav_de(g)).completeBaseName();
        problema_ = QStringLiteral("La grabación del %1 se interrumpió antes de terminar. Quedaron escritos %2.")
                        .arg(cuando(g).toLocalTime().toString("dd/MM/yyyy HH:mm"), duracion(g.duracion_s));
    } else if (indice >= antes && indice - antes < static_cast<int>(leidas_.size())) {
        const Reunion& reunion = leidas_[static_cast<std::size_t>(indice - antes)];
        elegida_ = indice;
        titulo_ = texto(reunion.nombre);
        nombrable_ = reunion.nombrable;
        borrable_ = reunion.borrable;
        if (reunion.estado == Estado::completada || reunion.estado == Estado::faltan_nombres ||
            reunion.estado == Estado::ilegible || reunion.estado == Estado::sin_audio) {
            try {
                lectura_ = taqui::flujo::leer_reunion(reunion.carpeta);
            } catch (const std::exception& error) {
                problema_ = QStringLiteral("No se puede leer la transcripción.\n") + QString::fromUtf8(error.what());
            }
        } else if (reunion.reanudable) {
            reanudable_ = true;
            seguirCon_ = reunion.estado == Estado::sin_transcripcion ? QStringLiteral("Procesar")
                                                                     : QStringLiteral("Reanudar");
            detalle_ = texto(reunion.error);
            problema_ = explicacion(reunion);
        } else {
            problema_ = QStringLiteral("Esta reunión no tiene transcripción.");
        }
        for (const auto& aviso : taqui::flujo::avisos_de_captura(reunion.carpeta)) avisos_.append(texto(aviso));
        for (const auto& aviso : lectura_.avisos) avisos_.append(texto(aviso));
        for (const auto& fila : lectura_.filas)
            turnos_.append(QVariantMap{{"hablante", texto(fila.hablante)},
                                       {"detalle", texto(fila.detalle)},
                                       {"texto", texto(fila.texto)}});
    }
    emit lecturaCambio();
}

bool Biblioteca::copiar() {
    if (lectura_.filas.empty()) return false;
    // Con formato (correo, documentos) y como texto (chat, editores): cada aplicación toma el que admite.
    auto* datos = new QMimeData;  // la libera el portapapeles
    datos->setHtml(QStringLiteral("<html><body>%1</body></html>").arg(texto(taqui::flujo::a_html(lectura_))));
    datos->setText(texto(taqui::flujo::a_markdown(lectura_)));
    QGuiApplication::clipboard()->setMimeData(datos);
    return true;
}
