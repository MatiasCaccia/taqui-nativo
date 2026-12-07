import QtQuick
import QtQuick.Controls.Basic

// Varias opciones de las que se elige una. La elegida se marca con color, borde y una tilde.
Row {
    id: grupo
    property var opciones: []  // {id, nombre, obj}
    property string elegida
    property string rotulo
    signal elegir(string cual)
    spacing: 4
    Repeater {
        model: grupo.opciones
        delegate: AbstractButton {
            id: o
            required property var modelData
            objectName: modelData.obj
            checked: grupo.elegida === modelData.id
            focusPolicy: Qt.StrongFocus
            padding: 8; leftPadding: 14; rightPadding: 14
            Accessible.role: Accessible.RadioButton
            Accessible.name: grupo.rotulo + ": " + modelData.nombre
            onClicked: grupo.elegir(modelData.id)
            contentItem: Text { text: (o.checked ? "✓ " : "") + o.modelData.nombre; color: Tema.texto; font.pixelSize: 13 }
            background: Rectangle {
                radius: height / 2
                color: o.checked ? Tema.suave : "transparent"
                border.width: o.visualFocus ? 3 : 1
                border.color: o.visualFocus ? Tema.foco : (o.checked ? Tema.borde : "transparent")
            }
        }
    }
}
