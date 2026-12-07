import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Tema, dónde quedan las reuniones nuevas, con qué se procesa y «Acerca de».
Dialog {
    id: ajustes
    required property Proceso proceso
    modal: true; focus: true
    anchors.centerIn: Overlay.overlay
    width: 560; padding: 22
    background: Rectangle { radius: 16; color: Tema.superficie; border.color: Tema.borde }
    onAboutToShow: acerca.checked = false

    FolderDialog {
        id: nuevas
        title: "Carpeta para las reuniones nuevas"
        onAccepted: ajustes.proceso.elegirCarpetaNuevas(selectedFolder)
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text { text: "Ajustes"; color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold }

        Text { text: "Tema"; color: Tema.secundario; font.pixelSize: 12 }
        Selector {}

        Text { text: "Las reuniones nuevas se guardan en"; color: Tema.secundario; font.pixelSize: 12 }
        RowLayout {
            spacing: 10
            Text {
                objectName: "rutaNuevas"
                Layout.fillWidth: true; elide: Text.ElideMiddle; textFormat: Text.PlainText
                text: ajustes.proceso.carpetaNuevas; color: Tema.texto; font.pixelSize: 13
            }
            Boton { objectName: "cambiarNuevas"; text: "Cambiar"; onClicked: nuevas.open() }
        }

        Text { text: "Procesar con"; color: Tema.secundario; font.pixelSize: 12 }
        Opciones {
            rotulo: "Procesar con"
            opciones: [ { id: "auto", nombre: "Automático", obj: "dispositivo_auto" },
                        { id: "gpu", nombre: "Placa de video", obj: "dispositivo_gpu" },
                        { id: "cpu", nombre: "Procesador", obj: "dispositivo_cpu" } ]
            elegida: ajustes.proceso.dispositivo
            onElegir: (cual) => ajustes.proceso.dispositivo = cual
        }
        Text {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "Automático usa la placa si puede y, si no, el procesador, que tarda bastante más."
            color: Tema.secundario; font.pixelSize: 11
        }

        RowLayout {
            Layout.topMargin: 8; spacing: 10
            Boton { id: acerca; objectName: "acerca"; checkable: true; text: "Acerca de" }
            Item { Layout.fillWidth: true }
            Boton { objectName: "cerrarAjustes"; principal: true; text: "Cerrar"; onClicked: ajustes.close() }
        }
        ScrollView {
            Layout.fillWidth: true; Layout.preferredHeight: 220; clip: true
            visible: acerca.checked
            contentWidth: availableWidth
            TextArea {
                objectName: "textoAcerca"
                readOnly: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                activeFocusOnTab: true; color: Tema.texto; font.pixelSize: 12
                background: Rectangle {
                    radius: 10; color: Tema.fondo
                    border.width: parent.activeFocus ? 3 : 1
                    border.color: Tema.borde
                }
                text: ["Taquí", Application.version].filter(Boolean).join(" ") + " (alfa). Transcribe reuniones en tu computadora, sin enviar nada afuera.\n"
                    + "Uso propio: todavía no hay acuerdo para distribuirla.\n\n"
                    + "Usa:\n"
                    + "• Qt 6, licencia LGPL 3 — https://www.qt.io/licensing\n"
                    + "• whisper.cpp y ggml, licencia MIT — https://github.com/ggml-org/whisper.cpp\n"
                    + "• El modelo Whisper medium de OpenAI, licencia MIT — https://github.com/openai/whisper\n"
                    + "• speakrs, licencia Apache 2.0 — https://github.com/avencera/speakrs\n"
                    + "• Los modelos de separación de voces pyannote community-1, convertidos por speakrs a su formato "
                    + "(avencera/speakrs-models), licencia CC BY 4.0 — https://creativecommons.org/licenses/by/4.0/\n"
                    + "• miniaudio, dominio público o MIT-0 — https://miniaud.io\n"
                    + "• nlohmann/json, PicoSHA2 y reproc, licencia MIT\n"
                    + "• FFmpeg, el instalado en el sistema, con su propia licencia — https://ffmpeg.org/legal.html"
            }
        }
    }
}
