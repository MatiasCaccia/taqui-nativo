import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Mientras se graba: el reloj, el mezclador de las dos fuentes y «Terminar». Nada de esto toca el volumen del sistema.
Rectangle {
    id: pantalla
    required property Grabacion grabacion
    signal verEquipos()
    radius: 16; color: Tema.superficie; border.color: Tema.suave
    onVisibleChanged: if (visible && grabacion.activa) terminar.forceActiveFocus(Qt.TabFocusReason)

    // Una fuente del mezclador: cuánto queda grabado, su volumen y su silencio.
    component Fuente: ColumnLayout {
        id: fuente
        required property int cual  // 0 micrófono, 1 sistema
        required property string nombre
        required property double db
        required property double picoDb
        required property string dice
        required property double volumen
        required property bool silencio
        required property string equipo
        required property bool ausente
        spacing: 4

        function poner(db) { pantalla.grabacion.ponerVolumen(fuente.cual, db) }
        function enDb(db) {
            if (db <= -60) return "Silencio (−∞)"
            return (db > 0 ? "+" : "") + db.toFixed(1).replace(".", ",").replace("-", "−") + " dB"
        }

        RowLayout {
            Text { Layout.fillWidth: true; text: fuente.nombre; color: Tema.texto; font.pixelSize: 15; font.weight: Font.DemiBold }
            Text { objectName: "texto" + fuente.nombre; text: fuente.dice; color: Tema.secundario; font.pixelSize: 13 }
        }
        VuMetro {
            Layout.fillWidth: true
            cual: fuente.nombre
            rmsDb: fuente.db; picoDb: fuente.picoDb
            apagado: fuente.silencio
            Accessible.role: Accessible.ProgressBar
            Accessible.name: fuente.nombre + ": " + fuente.dice
        }
        Text {
            objectName: "equipo" + fuente.nombre
            Layout.fillWidth: true; elide: Text.ElideRight
            visible: text !== ""
            textFormat: Text.PlainText; text: fuente.equipo
            color: fuente.ausente ? Tema.grabacion : Tema.secundario; font.pixelSize: 11
        }
        RowLayout {
            spacing: 12
            Text { text: "Volumen"; color: Tema.secundario; font.pixelSize: 12 }
            Slider {
                id: control
                objectName: "volumen" + fuente.nombre
                Layout.fillWidth: true
                from: -60; to: 12; stepSize: 0.5
                enabled: !pantalla.grabacion.terminando
                focusPolicy: Qt.StrongFocus
                onMoved: fuente.poner(value)
                Binding { target: control; property: "value"; value: fuente.volumen; restoreMode: Binding.RestoreNone }
                // Con las flechas el control también se da por «pulsado»: eso no cuenta como clic.
                property bool conTecla: false
                Keys.onPressed: (tecla) => {
                    conTecla = true
                    tecla.accepted = tecla.key === Qt.Key_0
                    if (tecla.accepted) fuente.poner(0)
                }
                Keys.onReleased: (tecla) => { conTecla = false; tecla.accepted = false }
                // El control se queda con el ratón: el doble clic se reconoce por dos pulsaciones seguidas, y vuelve a
                // 0 dB al soltar la segunda, que si no la propia soltada lo mueve.
                property double pulsado: 0
                property bool doble: false
                onPressedChanged: {
                    if (conTecla) return
                    if (pressed) {
                        const ahora = Date.now()
                        doble = ahora - pulsado < Application.styleHints.mouseDoubleClickInterval
                        pulsado = doble ? 0 : ahora
                    } else if (doble) {
                        doble = false
                        Qt.callLater(fuente.poner, 0)
                    }
                }
                Accessible.name: "Volumen de " + fuente.nombre + ": " + fuente.enDb(fuente.volumen)
                background: Rectangle {
                    x: control.leftPadding; y: control.topPadding + control.availableHeight / 2 - height / 2
                    width: control.availableWidth; height: 4; radius: 2; color: Tema.suave
                    // La marca de 0 dB, donde la mezcla queda como entra.
                    Rectangle { x: parent.width * 60 / 72 - 1; y: -5; width: 2; height: 14; color: Tema.borde }
                }
                handle: Rectangle {
                    x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
                    y: control.topPadding + control.availableHeight / 2 - height / 2
                    implicitWidth: 20; implicitHeight: 20; radius: 10
                    color: Tema.superficie
                    border.width: control.visualFocus ? 3 : 2
                    border.color: control.visualFocus ? Tema.foco : Tema.accion
                }
            }
            Text {
                objectName: "valor" + fuente.nombre
                Layout.preferredWidth: 92; horizontalAlignment: Text.AlignRight
                text: fuente.enDb(fuente.volumen); color: Tema.texto; font.pixelSize: 13
            }
            Boton {
                objectName: "silenciar" + fuente.nombre
                Layout.preferredWidth: 116
                enabled: !pantalla.grabacion.terminando
                checked: fuente.silencio
                text: fuente.silencio ? "Activar" : "Silenciar"
                onClicked: pantalla.grabacion.silenciar(fuente.cual, !fuente.silencio)
            }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent; width: Math.min(parent.width - 48, 640); spacing: 18

        RowLayout {
            visible: pantalla.grabacion.activa
            spacing: 10
            Rectangle {
                width: 14; height: 14; radius: 7; color: Tema.grabacion
                visible: pantalla.grabacion.llegando && !pantalla.grabacion.terminando
            }
            Text {
                objectName: "estadoGrabacion"
                Layout.fillWidth: true
                text: pantalla.grabacion.terminando ? "Guardando la grabación…"
                    : pantalla.grabacion.llegando ? "Grabando" : "Preparando…"
                color: Tema.texto; font.pixelSize: 20; font.weight: Font.Bold
            }
            Text {
                objectName: "relojGrabacion"
                text: pantalla.grabacion.reloj; color: Tema.texto; font.pixelSize: 28; font.family: "monospace"
            }
        }

        Fuente {
            visible: pantalla.grabacion.activa
            Layout.fillWidth: true; cual: 0; nombre: "Micrófono"
            db: pantalla.grabacion.micDb; picoDb: pantalla.grabacion.micPicoDb; dice: pantalla.grabacion.micTexto
            volumen: pantalla.grabacion.micVolumen; silencio: pantalla.grabacion.micSilencio
            equipo: pantalla.grabacion.micEquipo; ausente: pantalla.grabacion.micAusente
        }
        Fuente {
            visible: pantalla.grabacion.activa
            Layout.fillWidth: true; cual: 1; nombre: "Sistema"
            db: pantalla.grabacion.sistemaDb; picoDb: pantalla.grabacion.sistemaPicoDb; dice: pantalla.grabacion.sistemaTexto
            volumen: pantalla.grabacion.sistemaVolumen; silencio: pantalla.grabacion.sistemaSilencio
            equipo: pantalla.grabacion.sistemaEquipo; ausente: pantalla.grabacion.sistemaAusente
        }
        Text {
            objectName: "avisoSatura"
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: pantalla.grabacion.activa && pantalla.grabacion.satura
            text: "La mezcla satura: bajá algún volumen."; color: Tema.grabacion; font.pixelSize: 13
        }

        RowLayout {
            visible: pantalla.grabacion.activa
            Layout.alignment: Qt.AlignHCenter
            spacing: 10
            Boton {
                id: terminar
                objectName: "terminar"
                enabled: !pantalla.grabacion.terminando
                principal: true
                text: "Terminar"
                onClicked: pantalla.grabacion.terminar()
                Keys.onReturnPressed: pantalla.grabacion.terminar()
            }
            Boton {
                objectName: "equiposEnGrabacion"
                enabled: !pantalla.grabacion.terminando
                text: "Dispositivos"
                onClicked: pantalla.verEquipos()
            }
        }

        Text {
            objectName: "problemaGrabacion"
            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            visible: !pantalla.grabacion.activa
            text: pantalla.grabacion.problema; color: Tema.texto; font.pixelSize: 15
        }
        Boton {
            objectName: "volverDeGrabar"
            visible: !pantalla.grabacion.activa
            Layout.alignment: Qt.AlignHCenter
            text: "Volver"
            onClicked: pantalla.grabacion.olvidar()
        }
    }
}
