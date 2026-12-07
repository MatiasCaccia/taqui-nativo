import QtQuick
import QtQuick.Controls.Basic

Button {
    id: b
    property bool principal: false
    opacity: enabled ? 1 : 0.5
    font.pixelSize: 15
    font.weight: principal ? Font.DemiBold : Font.Normal
    leftPadding: 20; rightPadding: 20; topPadding: 11; bottomPadding: 11
    contentItem: Text {
        text: b.text; font: b.font
        color: b.principal ? Tema.sobreAccion : Tema.texto
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: height / 2
        color: b.principal ? Tema.accion : (b.hovered || b.down || b.checked ? Tema.suave : Tema.superficie)
        opacity: b.down ? 0.85 : 1
        border.width: b.visualFocus ? 3 : (b.principal ? 0 : 1)
        border.color: b.visualFocus ? Tema.foco : Tema.borde
        Behavior on color { ColorAnimation { duration: 120 } }
    }
}
