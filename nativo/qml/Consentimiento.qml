import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// El aviso que se confirma antes de grabar. Nada se abre hasta aceptarlo, y lo que queda elegido es «Cancelar».
Dialog {
    id: dialogo
    required property string texto
    modal: true; focus: true
    anchors.centerIn: Overlay.overlay
    width: 480; padding: 22
    background: Rectangle { radius: 16; color: Tema.superficie; border.color: Tema.borde }
    onOpened: cancelar.forceActiveFocus(Qt.TabFocusReason)

    contentItem: ColumnLayout {
        spacing: 12
        Text { text: "Aviso de grabación"; color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold }
        Text {
            objectName: "textoDelAviso"
            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: dialogo.texto + "\n\n¿Avisaste a todos los participantes?"
            color: Tema.texto; font.pixelSize: 15
        }
        RowLayout {
            spacing: 10
            Item { Layout.fillWidth: true }
            Boton {
                objectName: "avise"
                text: "Avisé: grabar"
                onClicked: dialogo.accept()
                Keys.onReturnPressed: dialogo.accept()
                Keys.onEnterPressed: dialogo.accept()
            }
            Boton {
                id: cancelar
                objectName: "noGrabar"
                principal: true
                text: "Cancelar"
                onClicked: dialogo.reject()
                Keys.onReturnPressed: dialogo.reject()
                Keys.onEnterPressed: dialogo.reject()
            }
        }
    }
}
