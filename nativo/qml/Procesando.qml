import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Por dónde va el procesamiento, con la opción de cortarlo.
ColumnLayout {
    id: panel
    required property Proceso proceso
    spacing: 12

    Text {
        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
        text: panel.proceso.activo ? "Procesando «" + panel.proceso.nombre + "»" : "Procesamiento"
        color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold
    }
    Repeater {
        model: panel.proceso.activo ? panel.proceso.etapas : []
        Text {
            required property var modelData
            readonly property bool actual: modelData.estado === "actual"
            Layout.fillWidth: true
            text: (modelData.estado === "hecha" ? "✓  " : actual ? "▸  " : "○  ") + modelData.texto
                  + (actual && panel.proceso.avance >= 0 ? " · " + panel.proceso.avance + " %" : "")
            color: modelData.estado === "pendiente" ? Tema.secundario : Tema.texto
            font.pixelSize: 15; font.weight: actual ? Font.Bold : Font.Normal
            Accessible.role: Accessible.StaticText
            Accessible.name: modelData.texto + ", " + modelData.estado
        }
    }
    ProgressBar {
        id: barra
        Layout.fillWidth: true
        visible: panel.proceso.activo
        indeterminate: panel.proceso.avance < 0
        value: Math.max(panel.proceso.avance, 0) / 100
        background: Rectangle { implicitHeight: 8; radius: 4; color: Tema.suave }
        contentItem: Item {
            clip: true
            implicitHeight: 8
            Rectangle {
                id: relleno
                height: parent.height; radius: 4; color: Tema.accion
                width: barra.indeterminate ? parent.width / 4 : parent.width * barra.visualPosition
                SequentialAnimation on x {
                    running: barra.indeterminate && barra.visible; loops: Animation.Infinite
                    NumberAnimation { from: 0; to: barra.availableWidth * 0.75; duration: 900; easing.type: Easing.InOutQuad }
                    NumberAnimation { to: 0; duration: 900; easing.type: Easing.InOutQuad }
                    onStopped: relleno.x = 0
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        visible: text !== ""
        text: panel.proceso.problema; color: Tema.texto
    }
    RowLayout {
        spacing: 10
        Boton {
            objectName: "cancelar"
            visible: panel.proceso.activo
            enabled: !panel.proceso.cortando
            text: panel.proceso.cortando ? "Cortando…" : "Cancelar"
            onClicked: panel.proceso.cancelar()
        }
        Boton { id: avanzado; objectName: "avanzadoProceso"; checkable: true; text: "Avanzado" }
    }
    Text {
        objectName: "detalleProceso"
        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        visible: avanzado.checked
        text: panel.proceso.detalle; color: Tema.secundario; font.pixelSize: 11; font.family: "monospace"
        maximumLineCount: 14; elide: Text.ElideRight
    }
    Item { Layout.fillHeight: true }
}
