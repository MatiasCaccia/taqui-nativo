import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Qué se va a exportar y borrar, antes de hacerlo; después, qué pasó.
ColumnLayout {
    id: panel
    required property Exportacion exportacion
    property string titulo
    readonly property bool terminado: exportacion.hecho !== ""
    spacing: 10

    // Se llega con el foco en lo que no borra nada.
    function enfocar() { if (visible) (terminado ? listo : volver).forceActiveFocus() }
    onVisibleChanged: if (visible) Qt.callLater(enfocar)
    onTerminadoChanged: Qt.callLater(enfocar)
    // Al deshabilitarse los botones se pierde el foco: si no se pudo terminar, vuelve a lo que no borra nada.
    readonly property bool borrando: exportacion.borrando
    onBorrandoChanged: if (!borrando) Qt.callLater(enfocar)

    FolderDialog {
        id: carpetas
        title: "Dónde guardar la transcripción"
        onAccepted: panel.exportacion.elegirDestino(selectedFolder)
    }

    Text {
        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
        text: "Exportar y borrar el audio" + (panel.titulo ? " · " + panel.titulo : "")
        color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        visible: !panel.terminado
        text: "La transcripción se guarda en un archivo de texto y después se borra el audio. Acá se va a poder seguir "
              + "leyendo, pero no escuchar, cambiar nombres ni volver a procesar. No se puede deshacer."
        color: Tema.texto; font.pixelSize: 14
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        visible: !panel.terminado && panel.exportacion.yaExportada
        text: "La transcripción ya se exportó; falta terminar de borrar."; color: Tema.texto
    }
    ColumnLayout {
        Layout.fillWidth: true; spacing: 4
        visible: !panel.terminado && !panel.exportacion.yaExportada
        Text { text: "Se guarda «" + panel.exportacion.archivo + "» en"; textFormat: Text.PlainText; color: Tema.secundario; font.pixelSize: 12 }
        RowLayout {
            spacing: 10
            Text {
                Layout.fillWidth: true; elide: Text.ElideMiddle; textFormat: Text.PlainText
                text: panel.exportacion.destino; color: Tema.texto; font.pixelSize: 13
            }
            Boton { objectName: "destino"; text: "Cambiar carpeta"; enabled: !panel.exportacion.borrando; onClicked: carpetas.open() }
        }
    }
    ScrollView {
        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
        contentWidth: availableWidth
        Column {
            width: parent.width; spacing: 6
            Text {
                width: parent.width; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
                visible: !panel.terminado && panel.exportacion.aBorrar.length > 0
                text: "Se borra:\n• " + panel.exportacion.aBorrar.join("\n• "); color: Tema.texto; font.pixelSize: 13
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                visible: !panel.terminado && panel.exportacion.conservados.length > 0
                text: "Se conserva:\n• " + panel.exportacion.conservados.join("\n• "); color: Tema.secundario; font.pixelSize: 13
            }
            Text {
                objectName: "hecho"
                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                visible: panel.terminado
                text: panel.exportacion.hecho; color: Tema.texto; font.pixelSize: 14
            }
        }
    }
    Text {
        objectName: "trabajandoExportar"
        Layout.fillWidth: true; wrapMode: Text.Wrap
        visible: panel.exportacion.trabajando
        text: panel.exportacion.borrando ? "Trabajando… exportando y borrando." : "Trabajando… revisando el audio."
        color: Tema.accion; font.pixelSize: 14; font.weight: Font.DemiBold
        Accessible.role: Accessible.StaticText; Accessible.name: text
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        visible: text !== ""
        text: panel.exportacion.problema; color: Tema.grabacion; font.pixelSize: 13
    }
    RowLayout {
        spacing: 10
        Boton {
            objectName: "confirmar"
            principal: true
            visible: panel.exportacion.confirmable
            enabled: !panel.exportacion.trabajando
            text: panel.exportacion.yaExportada ? "Terminar de borrar" : "Exportar y borrar"
            onClicked: panel.exportacion.confirmar()
        }
        Boton {
            id: volver
            objectName: "volverExportar"
            visible: !panel.terminado
            enabled: !panel.exportacion.borrando
            text: "Volver sin borrar"
            onClicked: panel.exportacion.volver()
        }
        Boton {
            id: listo
            objectName: "listo"
            visible: panel.terminado
            text: "Volver a la transcripción"
            onClicked: panel.exportacion.volver()
        }
    }
}
