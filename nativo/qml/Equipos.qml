import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Qué micrófono y qué salida de audio se usan para grabar, y cómo llega el sonido de cada uno antes de empezar.
Dialog {
    id: equipos
    required property Dispositivos dispositivos
    required property Grabacion grabacion
    readonly property bool grabando: grabacion.activa
    modal: true; focus: true
    anchors.centerIn: Overlay.overlay
    width: 600; padding: 22
    background: Rectangle { radius: 16; color: Tema.superficie; border.color: Tema.borde }
    onAboutToShow: dispositivos.mirando = true
    onClosed: dispositivos.mirando = false

    // Una lista desplegable con los colores de la aplicación.
    component Elegir: ComboBox {
        id: lista
        required property string elegido
        textRole: "etiqueta"; valueRole: "id"
        Layout.fillWidth: true
        font.pixelSize: 14
        focusPolicy: Qt.StrongFocus
        // Al volver a armarse el modelo, queda lo elegido.
        onModelChanged: currentIndex = Math.max(0, indexOfValue(elegido))
        onElegidoChanged: currentIndex = Math.max(0, indexOfValue(elegido))
        contentItem: Text {
            leftPadding: 12; rightPadding: lista.indicator.width + 12
            text: lista.displayText; font: lista.font; elide: Text.ElideRight
            color: Tema.texto; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            implicitHeight: 40; radius: 10; color: Tema.superficie
            border.width: lista.visualFocus ? 3 : 1; border.color: lista.visualFocus ? Tema.foco : Tema.borde
        }
        delegate: ItemDelegate {
            required property var modelData
            required property int index
            width: lista.width
            highlighted: lista.highlightedIndex === index
            contentItem: Text { text: modelData.etiqueta; color: Tema.texto; font.pixelSize: 14; elide: Text.ElideRight }
            background: Rectangle { color: highlighted ? Tema.suave : Tema.superficie }
        }
        popup.background: Rectangle { color: Tema.superficie; border.color: Tema.borde; radius: 8 }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text { text: "Dispositivos de audio"; color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold }

        Text { text: "Micrófono"; color: Tema.secundario; font.pixelSize: 12 }
        Elegir {
            objectName: "elegirMicrofono"
            model: equipos.dispositivos.microfonos
            elegido: equipos.dispositivos.micElegido
            Accessible.name: "Micrófono con el que se graba"
            onActivated: equipos.dispositivos.elegirMic(currentValue)
        }
        VuMetro {
            Layout.fillWidth: true
            cual: "PreviaMicrófono"
            rmsDb: equipos.grabando ? equipos.grabacion.micDb : equipos.dispositivos.micDb
            picoDb: equipos.grabando ? equipos.grabacion.micPicoDb : equipos.dispositivos.micPicoDb
            Accessible.role: Accessible.ProgressBar
            Accessible.name: "Nivel del micrófono"
        }

        Text { Layout.topMargin: 6; text: "Salida de audio, cuyo sonido se graba"; color: Tema.secundario; font.pixelSize: 12 }
        Elegir {
            objectName: "elegirSalida"
            model: equipos.dispositivos.salidas
            elegido: equipos.dispositivos.salidaElegida
            Accessible.name: "Salida de audio cuyo sonido se graba"
            onActivated: equipos.dispositivos.elegirSalida(currentValue)
        }
        VuMetro {
            Layout.fillWidth: true
            cual: "PreviaSistema"
            rmsDb: equipos.grabando ? equipos.grabacion.sistemaDb : equipos.dispositivos.sistemaDb
            picoDb: equipos.grabando ? equipos.grabacion.sistemaPicoDb : equipos.dispositivos.sistemaPicoDb
            Accessible.role: Accessible.ProgressBar
            Accessible.name: "Nivel del sonido de la salida"
        }

        Text {
            objectName: "equipoEnUso"
            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            visible: text !== ""
            text: equipos.grabando ? "Se graba: " + equipos.grabacion.micEquipo + " y " + equipos.grabacion.sistemaEquipo
                : equipos.dispositivos.micEquipo === "" ? ""
                : "Se mira: " + equipos.dispositivos.micEquipo + " y " + equipos.dispositivos.sistemaEquipo
            color: Tema.secundario; font.pixelSize: 11
        }
        Text {
            objectName: "problemaDeDispositivos"
            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            visible: text !== ""
            text: [equipos.dispositivos.problema, equipos.dispositivos.problemaDePrevia].filter(Boolean).join("\n")
            color: Tema.grabacion; font.pixelSize: 13
        }
        Text {
            objectName: "avisoDeGrabacion"
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: equipos.grabando
            text: "Se está grabando: lo que cambies vale desde ya. Ese equipo se reabre y queda un hueco de silencio de menos de un segundo."
            color: Tema.cuidado; font.pixelSize: 13
        }
        Text {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "Si no elegís nada, se sigue al micrófono y a la salida predeterminados del sistema, aunque cambien. " +
                  "Lo que elegís queda guardado para las próximas grabaciones."
            color: Tema.secundario; font.pixelSize: 11
        }

        RowLayout {
            Layout.topMargin: 8; spacing: 10
            Boton { objectName: "actualizarDispositivos"; text: "Actualizar"; onClicked: equipos.dispositivos.actualizar() }
            Item { Layout.fillWidth: true }
            Boton { objectName: "cerrarDispositivos"; principal: true; text: "Cerrar"; onClicked: equipos.close() }
        }
    }
}
