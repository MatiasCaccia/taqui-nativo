#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QStandardPaths>
#include <QtQml/qqmlextensionplugin.h>

#include <iostream>
#include <string_view>

#include "aviso_de_caida.h"
#include "biblioteca.h"
#include "exportacion.h"
#include "flujo/etapas.h"
#include "dispositivos.h"
#include "grabacion.h"
#include "identificacion.h"
#include "proceso.h"

Q_IMPORT_QML_PLUGIN(TaquiPlugin)

int main(int argc, char** argv) {
    // El mismo ejecutable corre una etapa sin abrir la ventana ni necesitar pantalla.
    if (argc > 1 && std::string_view(argv[1]) == "--etapa")
        return taqui::flujo::correr_etapa({argv + 2, argv + argc}, std::cout, std::cerr);
    // Con el tema que Qt elige solo en GNOME la app arranca clara aunque el sistema esté en oscuro (medido en E4).
#ifndef _WIN32  // el tema por el portal de escritorio es de Linux
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
#endif
    taqui::app::instalar_aviso_de_caida();
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName("taqui");
    QGuiApplication::setApplicationName("Taquí");
    QGuiApplication::setApplicationVersion(TAQUI_VERSION);
    QGuiApplication::setDesktopFileName("taqui");
    QQuickStyle::setStyle("Basic");

    QCommandLineParser argumentos;
    argumentos.addHelpOption();
    argumentos.addOption({"reuniones", "Carpeta de reuniones para mostrar.", "carpeta"});
    // No `process()`: en Windows la ayuda y los errores salen en una ventana de mensaje, que sin pantalla nadie cierra.
    if (!argumentos.parse(app.arguments())) {
        std::cerr << argumentos.errorText().toStdString() << "\n";
        return 1;
    }
    if (argumentos.isSet("help")) {
        std::cout << argumentos.helpText().toStdString() << std::flush;
        return 0;
    }

    // Las reuniones nuevas van a una carpeta propia, que también es la que se muestra mientras no se elija otra.
    const QString documentos = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QSettings ajustes;
    const QString propia = ajustes.value("nuevas", QDir(documentos).filePath(QStringLiteral("Taquí"))).toString();
    Biblioteca biblioteca;
    Proceso proceso(QCoreApplication::applicationFilePath(), propia, QString());
    proceso.ponerDispositivo(ajustes.value("dispositivo", proceso.dispositivo()).toString());
    Exportacion exportacion(ajustes.value("exportar", documentos).toString());
    Identificacion identificacion(taqui::audio::Reproductor::Salida::sistema);
    Grabacion grabacion(QCoreApplication::applicationFilePath());
    conectar(proceso, biblioteca);
    conectar(grabacion, biblioteca);
    Dispositivos dispositivos(QCoreApplication::applicationFilePath());
    dispositivos.elegirMic(ajustes.value("equipos/mic").toString());
    dispositivos.elegirSalida(ajustes.value("equipos/salida").toString());
    conectar(dispositivos, grabacion);
    dispositivos.actualizar();  // para saber cuáles son los predeterminados cuando se elige uno solo
    grabacion.ponerVolumen(0, ajustes.value("mezclador/mic", 0.0).toDouble());
    grabacion.ponerVolumen(1, ajustes.value("mezclador/sistema", 0.0).toDouble());
    conectar(identificacion, biblioteca, proceso);
    conectar(exportacion, biblioteca);
    biblioteca.ponerTema(ajustes.value("tema", biblioteca.tema()).toString());
    biblioteca.abrir(argumentos.isSet("reuniones") ? argumentos.value("reuniones")
                                                   : ajustes.value("reuniones", propia).toString());
    const auto recordar = [&] {
        ajustes.setValue("reuniones", biblioteca.carpeta());
        ajustes.setValue("tema", biblioteca.tema());
    };
    QObject::connect(&proceso, &Proceso::ajustesCambio, &app, [&] {
        ajustes.setValue("nuevas", proceso.carpetaNuevas());
        ajustes.setValue("dispositivo", proceso.dispositivo());
    });
    QObject::connect(&exportacion, &Exportacion::destinoCambio, &app,
                     [&] { ajustes.setValue("exportar", exportacion.destino()); });
    QObject::connect(&grabacion, &Grabacion::volumenCambio, &app, [&] {
        ajustes.setValue("mezclador/mic", grabacion.micVolumen());
        ajustes.setValue("mezclador/sistema", grabacion.sistemaVolumen());
    });
    QObject::connect(&dispositivos, &Dispositivos::eleccion, &app, [&] {
        ajustes.setValue("equipos/mic", dispositivos.micElegido());
        ajustes.setValue("equipos/salida", dispositivos.salidaElegida());
    });
    recordar();
    QObject::connect(&biblioteca, &Biblioteca::listaCambio, &app, recordar);
    QObject::connect(&biblioteca, &Biblioteca::temaCambio, &app, recordar);

    QQmlApplicationEngine motor;
    motor.setInitialProperties({{"biblioteca", QVariant::fromValue(&biblioteca)},
                                {"proceso", QVariant::fromValue(&proceso)},
                                {"identificacion", QVariant::fromValue(&identificacion)},
                                {"exportacion", QVariant::fromValue(&exportacion)},
                                {"grabacion", QVariant::fromValue(&grabacion)},
                                {"dispositivos", QVariant::fromValue(&dispositivos)}});
    motor.loadFromModule("Taqui", "Main");
    return motor.rootObjects().isEmpty() ? 1 : app.exec();
}
