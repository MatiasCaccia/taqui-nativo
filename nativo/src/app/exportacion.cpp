#include "exportacion.h"

#include <QDir>
#include <QFileInfo>

#include <exception>
#include <filesystem>
#include <string>
#include <vector>

#include "aparte.h"
#include "biblioteca.h"
#include "flujo/borrado.h"

namespace {

std::filesystem::path ruta(const QString& texto) { return std::filesystem::path(texto.toStdU16String()); }

QString texto(const std::string& utf8) { return QString::fromStdString(utf8); }

QStringList con_motivo(const std::vector<taqui::flujo::Conservado>& conservados) {
    QStringList lista;
    for (const auto& c : conservados) lista.append(texto(c.archivo) + QStringLiteral(" — ") + texto(c.motivo));
    return lista;
}

struct Plan {
    QStringList aBorrar, conservados;
    bool yaExportada = false, confirmable = false;
    QString problema;
};

Plan leer_plan(const QString& reunion) {
    Plan plan;
    try {
        const auto vista = taqui::flujo::vista_previa_borrado(ruta(reunion));
        for (const auto& audio : vista.a_borrar) plan.aBorrar.append(texto(audio.archivo));
        plan.conservados = con_motivo(vista.conservados);
        plan.yaExportada = vista.ya_exportada;
        plan.confirmable = true;
    } catch (const std::exception& error) {
        plan.problema = QString::fromUtf8(error.what());
    }
    return plan;
}

struct Resultado {
    QString hecho, problema;
    Plan queda;  ///< si no se pudo terminar: pudo haber quedado a medias
};

Resultado exportar_y_borrar(const QString& reunion, const QString& destino) {
    Resultado resultado;
    try {
        const auto borrado = taqui::flujo::exportar_y_borrar_audio(ruta(reunion), ruta(destino));
        QStringList partes{QStringLiteral("Listo. Se borraron %1 archivos de audio.").arg(borrado.borrados.size())};
        if (borrado.borrados.size() == 1) partes[0] = QStringLiteral("Listo. Se borró el audio.");
        for (const auto& exportada : borrado.exportados)
            partes.append(QStringLiteral("La transcripción quedó en ") +
                          QDir::toNativeSeparators(QString::fromStdU16String(exportada.u16string())));
        if (!borrado.conservados.empty())
            partes.append(QStringLiteral("Se conservaron:\n") + con_motivo(borrado.conservados).join(QLatin1Char('\n')));
        resultado.hecho = partes.join(QLatin1Char('\n'));
    } catch (const std::exception& error) {
        resultado.problema = QStringLiteral("No se pudo terminar.\n") + QString::fromUtf8(error.what());
        resultado.queda = leer_plan(reunion);
    }
    return resultado;
}

}  // namespace

Exportacion::Exportacion(QString destino, QObject* parent) : QObject(parent), destino_(QDir::cleanPath(destino)) {}

void Exportacion::olvidar() {
    pedida_.clear();
    archivo_.clear();
    hecho_.clear();
    problema_.clear();
    aBorrar_.clear();
    conservados_.clear();
    yaExportada_ = confirmable_ = leyendo_ = false;
    ++pedido_;
}

void Exportacion::mirar(const QString& reunion) {
    const QString cual = reunion.isEmpty() ? QString() : QDir::cleanPath(reunion);
    if (cual == mirando_) return;
    mirando_ = cual;
    if (!borrando_ && cual != pedida_) olvidar();
    emit cambio();
}

void Exportacion::pedir(const QString& reunion) {
    if (reunion.isEmpty() || borrando_) return;
    olvidar();
    pedida_ = QDir::cleanPath(reunion);
    archivo_ = QFileInfo(pedida_).fileName() + QStringLiteral("-transcripcion.txt");
    leyendo_ = true;
    emit cambio();
    aparte(
        hilos_, this, [cual = pedida_] { return leer_plan(cual); },
        [this, pedido = pedido_](const Plan& plan) {
            if (pedido != pedido_) return;
            leyendo_ = false;
            aBorrar_ = plan.aBorrar;
            conservados_ = plan.conservados;
            yaExportada_ = plan.yaExportada;
            confirmable_ = plan.confirmable;
            problema_ = plan.problema;
            emit cambio();
        });
}

void Exportacion::elegirDestino(const QUrl& carpeta) {
    if (borrando_) return;
    destino_ = QDir::cleanPath(carpeta.toLocalFile());
    problema_.clear();
    emit cambio();
    emit destinoCambio();
}

void Exportacion::confirmar() {
    if (!abierta() || !confirmable_ || borrando_) return;
    problema_.clear();
    borrando_ = true;
    emit cambio();
    aparte(
        hilos_, this, [cual = pedida_, destino = destino_] { return exportar_y_borrar(cual, destino); },
        [this, cual = pedida_](const Resultado& resultado) {
            borrando_ = false;
            hecho_ = resultado.hecho;
            problema_ = resultado.problema;
            aBorrar_ = resultado.queda.aBorrar;
            conservados_ = resultado.queda.conservados;
            yaExportada_ = resultado.queda.yaExportada;
            confirmable_ = resultado.queda.confirmable;
            emit cambio();
            emit borrada(cual);
        });
}

void Exportacion::volver() {
    if (borrando_) return;
    olvidar();
    emit cambio();
}

void conectar(Exportacion& exportacion, Biblioteca& biblioteca) {
    QObject::connect(&biblioteca, &Biblioteca::lecturaCambio, &exportacion,
                     [&exportacion, &biblioteca] { exportacion.mirar(biblioteca.carpetaElegida()); });
    QObject::connect(&exportacion, &Exportacion::borrada, &biblioteca, [&biblioteca](const QString& reunion) {
        if (biblioteca.carpeta() == QFileInfo(reunion).path()) biblioteca.actualizar();
    });
    exportacion.mirar(biblioteca.carpetaElegida());
}
