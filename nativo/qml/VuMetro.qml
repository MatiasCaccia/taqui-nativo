import QtQuick

// Un vúmetro: el nivel (RMS) de un tramo corto sobre una escala en dBFS, el pico reciente que baja de a poco y una luz que
// queda prendida un rato después de llegar a 0 dB. Los colores no son lo único que avisa: la escala y la luz también.
Item {
    id: vu
    property string cual: ""        // para los nombres de sus partes
    property double rmsDb: -120
    property double picoDb: -120
    property bool apagado: false    // silenciado: se ve más tenue
    property bool conEscala: true
    readonly property double piso: -60
    readonly property double verde: -18   // arriba de esto, ámbar
    readonly property double rojo: -6     // arriba de esto, rojo
    property double retenido: -120
    property bool saturado: false
    implicitHeight: conEscala ? 30 : 14
    implicitWidth: 240

    function pos(db) { return Math.max(0, Math.min(1, (db - piso) / -piso)) }

    property double _desde: 0
    property double _clipHasta: 0
    Timer {
        interval: 40; repeat: true; running: vu.visible
        onTriggered: {
            const ahora = Date.now()
            if (vu.picoDb >= vu.retenido) {
                vu.retenido = vu.picoDb
                vu._desde = ahora
            } else if (ahora - vu._desde > 1000) {
                vu.retenido = Math.max(vu.picoDb, vu.retenido - 20 * 0.04)  // 20 dB por segundo
            }
            if (vu.picoDb >= -0.1) vu._clipHasta = ahora + 2000
            vu.saturado = ahora < vu._clipHasta
        }
    }

    Rectangle {
        id: pista
        width: parent.width - 20; height: 14; radius: 4; color: Tema.suave
        border.width: 1; border.color: Tema.borde
        clip: true
        // Lo lleno, recortado al nivel; los tres tramos de colores quedan fijos en la escala.
        Item {
            objectName: "barra" + vu.cual
            height: parent.height
            width: parent.width * vu.pos(vu.rmsDb)
            clip: true
            opacity: vu.apagado ? 0.35 : 1
            Behavior on width { NumberAnimation { duration: 90 } }
            Rectangle { x: 0; width: pista.width * vu.pos(vu.verde); height: parent.height; color: Tema.accion }
            Rectangle {
                x: pista.width * vu.pos(vu.verde); width: pista.width * (vu.pos(vu.rojo) - vu.pos(vu.verde))
                height: parent.height; color: Tema.cuidado
            }
            Rectangle {
                x: pista.width * vu.pos(vu.rojo); width: pista.width * (1 - vu.pos(vu.rojo))
                height: parent.height; color: Tema.grabacion
            }
        }
        // El pico reciente.
        Rectangle {
            objectName: "pico" + vu.cual
            visible: vu.retenido > vu.piso
            x: Math.min(parent.width - width, pista.width * vu.pos(vu.retenido) - width / 2)
            width: 3; height: parent.height; color: Tema.texto
            opacity: vu.apagado ? 0.35 : 1
        }
    }
    // Luz de saturación.
    Rectangle {
        objectName: "clip" + vu.cual
        property bool prendida: vu.saturado
        anchors.verticalCenter: pista.verticalCenter
        x: pista.width + 6; width: 12; height: 12; radius: 6
        color: prendida ? Tema.grabacion : Tema.suave
        border.width: 1; border.color: prendida ? Tema.grabacion : Tema.borde
        Accessible.role: Accessible.StaticText
        Accessible.name: prendida ? "Saturó hace poco" : "Sin saturar"
    }
    // La escala.
    Repeater {
        model: vu.conEscala ? [-60, -40, -20, -6, 0] : []
        delegate: Item {
            required property int modelData
            x: pista.width * vu.pos(modelData); y: pista.height + 1
            Rectangle { x: -0.5; width: 1; height: 4; color: Tema.borde }
            Text {
                y: 4; x: -width / 2
                text: modelData === 0 ? "0 dB" : String(modelData).replace("-", "−")
                color: Tema.secundario; font.pixelSize: 10
            }
        }
    }
}
