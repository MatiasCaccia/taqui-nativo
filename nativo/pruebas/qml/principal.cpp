// Corre las pruebas de Qt Quick Test de esta carpeta: una biblioteca sobre reuniones inventadas y un procesamiento que
// llama a un programa de mentira y escribe en una carpeta temporal.
#include <QCoreApplication>
#include <QDir>
#include <QThread>
#include <QFile>
#include <QFileInfo>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QUrl>
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>

#include "audio/reproduccion.h"
#include "audio/wav.h"
#include "biblioteca.h"
#include "dispositivos.h"
#include "exportacion.h"
#include "grabacion.h"
#include "identificacion.h"
#include "proceso.h"
#include "reunion_con_voces.h"

Q_IMPORT_QML_PLUGIN(TaquiPlugin)

class Banco : public QObject {
    Q_OBJECT
    Q_PROPERTY(QUrl datos READ datos CONSTANT)
    Q_PROPERTY(QUrl propia READ propia CONSTANT)
public:
    using QObject::QObject;
    QUrl datos() const { return QUrl::fromLocalFile(TAQUI_REUNIONES); }
    QUrl propia() const { return QUrl::fromLocalFile(carpeta()); }
    QString carpeta() const { return temporal_.filePath("reuniones"); }
    QString salida() const { return temporal_.filePath("exportadas"); }
    QString motores() const { return temporal_.filePath("motores"); }
    /// Cómo se lanzó cada `--etapa previa`, una línea por vez.
    QString previa() const { return temporal_.filePath("previa.txt"); }
    Q_INVOKABLE QString previas() const {
        QFile f(previa());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    Q_INVOKABLE void olvidarPrevias() const { QFile::remove(previa()); }
    /// Si está ese archivo, con la ruta relativa a la carpeta propia o, con «../», a la de al lado.
    Q_INVOKABLE bool existe(const QString& archivo) const { return QFileInfo::exists(carpeta() + "/" + archivo); }
    Q_INVOKABLE QString leer(const QString& archivo) const {
        QFile f(carpeta() + "/" + archivo);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    /// Deja un archivo vacío en la carpeta propia: el programa de mentira lo mira para saber qué hacer.
    Q_INVOKABLE void marcar(const QString& nombre) {
        QDir().mkpath(carpeta());
        QFile marca(carpeta() + "/" + nombre);
        if (!marca.open(QIODevice::WriteOnly)) qWarning("no se pudo marcar");
    }
    /// Una grabación que quedó a medias, en la carpeta de grabaciones de la propia.
    Q_INVOKABLE void interrumpida(const QString& nombre) {
        const QString donde = carpeta() + "/grabaciones";
        QDir().mkpath(donde);
        const auto base = std::filesystem::path((donde + "/" + nombre).toStdU16String());
        taqui::audio::EscritorWav(std::filesystem::path(base) += ".wav").escribir(std::vector<float>(48000, 0.1F));
        QFile reporte(donde + "/" + nombre + ".json");
        if (!reporte.open(QIODevice::WriteOnly)) qWarning("no se pudo escribir el reporte");
        reporte.write(QStringLiteral(R"({"archivo":"%1.wav","inicio":"2026-12-05T10:00:00","estado":"grabando"})")
                          .arg(nombre)
                          .toUtf8());
    }
    /// La carpeta de la primera reunión grabada, o vacío.
    Q_INVOKABLE QString grabada() const {
        const auto hay = QDir(carpeta()).entryList({"reunion-*"}, QDir::Dirs);
        return hay.isEmpty() ? QString() : hay.first();
    }
    Q_INVOKABLE void vaciar() {
        QDir(carpeta()).removeRecursively();
        QDir(salida()).removeRecursively();
        QDir().mkpath(salida());
    }
    Q_INVOKABLE QUrl audio(const QString& nombre) const { return QUrl::fromLocalFile(temporal_.filePath(nombre + ".wav")); }

    /// Una reunión transcripta con dos voces, en la carpeta propia.
    Q_INVOKABLE void conVoces(const QString& nombre) {
        crear_reunion_con_voces(std::filesystem::path((carpeta() + "/" + nombre).toStdU16String()));
    }

    /// Lo que pasa si se cierra la ventana con un borrado en marcha: se destruye sin esperar el resultado.
    Q_INVOKABLE void borrarYCerrar(const QString& nombre) {
        Exportacion exportacion(salida());
        const QString reunion = carpeta() + "/" + nombre;
        exportacion.mirar(reunion);
        exportacion.pedir(reunion);
        // Sin esperar eventos: en Windows, un `processEvents` bloqueante dentro del bucle de la prueba no se despierta.
        while (exportacion.trabajando()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        exportacion.confirmar();
    }

private:
    QTemporaryDir temporal_;
};

class Preparacion : public QObject {
    Q_OBJECT
    QTemporaryDir registro_;
public slots:
    void applicationAvailable() {
        QQuickStyle::setStyle("Basic");
        // Recuperar anota la grabación como propia: nunca en el registro de verdad.
        qputenv("MIA_REGISTRO_GRABACIONES", registro_.filePath("grabaciones.jsonl").toUtf8());
    }
    void qmlEngineAvailable(QQmlEngine* motor) {
        auto* banco = new Banco(motor);
        qputenv("TAQUI_FALSO_PREVIA", banco->previa().toUtf8());
        auto* biblioteca = new Biblioteca(motor);
        // Con TAQUI_PROGRAMA se puede correr una prueba aparte contra el `taqui` de verdad.
        auto* proceso = new Proceso(qEnvironmentVariable("TAQUI_PROGRAMA", TAQUI_FALSO_PROCESO), banco->carpeta(), banco->motores(), motor);
        auto* identificacion = new Identificacion(taqui::audio::Reproductor::Salida::ninguna, motor);
        conectar(*proceso, *biblioteca);
        conectar(*identificacion, *biblioteca, *proceso);
        auto* exportacion = new Exportacion(banco->salida(), motor);
        conectar(*exportacion, *biblioteca);
        auto* grabacion = new Grabacion(qEnvironmentVariable("TAQUI_PROGRAMA", TAQUI_FALSO_PROCESO), motor);
        conectar(*grabacion, *biblioteca);
        auto* dispositivos = new Dispositivos(qEnvironmentVariable("TAQUI_PROGRAMA", TAQUI_FALSO_PROCESO), motor);
        conectar(*dispositivos, *grabacion);
        dispositivos->actualizar();
        biblioteca->abrir(TAQUI_REUNIONES);
        motor->rootContext()->setContextProperty("micro", grabacion);
        motor->rootContext()->setContextProperty("equipos", dispositivos);
        motor->rootContext()->setContextProperty("banco", banco);
        motor->rootContext()->setContextProperty("prueba", biblioteca);
        motor->rootContext()->setContextProperty("trabajo", proceso);
        motor->rootContext()->setContextProperty("quien", identificacion);
        motor->rootContext()->setContextProperty("borrado", exportacion);
    }
};

QUICK_TEST_MAIN_WITH_SETUP(ventana, Preparacion)
#include "principal.moc"
