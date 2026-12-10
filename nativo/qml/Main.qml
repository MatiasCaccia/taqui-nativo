import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: ventana
    required property Biblioteca biblioteca
    required property Proceso proceso
    required property Identificacion identificacion
    required property Exportacion exportacion
    required property Grabacion grabacion
    required property Dispositivos dispositivos
    property bool cerrando: false
    property bool cerrarAlGuardar: false
    width: 1000; height: 660; minimumWidth: 700; minimumHeight: 440
    visible: true
    title: "Taquí"
    color: Tema.fondo

    Vista {
        anchors.fill: parent
        biblioteca: ventana.biblioteca; proceso: ventana.proceso
        identificacion: ventana.identificacion; exportacion: ventana.exportacion; grabacion: ventana.grabacion
        dispositivos: ventana.dispositivos
    }

    // Cerrar mientras graba termina la grabación y espera a que quede guardada; mientras procesa, corta el
    // procesamiento. Las dos cosas se preguntan antes.
    onClosing: (cierre) => {
        if (grabacion.activa) {
            cierre.accepted = false
            if (!cerrarAlGuardar) alGrabar.open()
            return
        }
        if (!proceso.activo) return
        cierre.accepted = false
        if (!cerrando) alCerrar.open()
    }
    Connections {
        target: ventana.proceso
        function onCambio() { if (ventana.cerrando && !ventana.proceso.activo) ventana.close() }
    }
    Connections {
        target: ventana.grabacion
        function onCambio() {
            if (ventana.grabacion.activa) return
            alGrabar.close()
            if (!ventana.cerrarAlGuardar) return
            ventana.cerrarAlGuardar = false
            if (ventana.grabacion.problema === "") ventana.close()  // si falló, que se pueda leer por qué
        }
    }
    Dialog {
        id: alGrabar
        objectName: "alCerrarGrabando"
        anchors.centerIn: Overlay.overlay
        modal: true; focus: true
        width: 420; padding: 20; spacing: 14
        background: Rectangle { radius: 16; color: Tema.superficie; border.color: Tema.borde }
        contentItem: Text {
            text: "Se está grabando.\nSi cerrás, la grabación termina acá y la reunión queda guardada para procesarla después."
            wrapMode: Text.Wrap; color: Tema.texto; font.pixelSize: 15
        }
        footer: Row {
            spacing: 10; padding: 16; layoutDirection: Qt.RightToLeft
            Boton { objectName: "terminarYCerrar"; text: "Terminar y cerrar"; onClicked: alGrabar.accept() }
            Boton {
                id: seguirGrabando
                objectName: "seguirGrabando"; principal: true; text: "Seguir grabando"
                onClicked: alGrabar.reject()
                Keys.onReturnPressed: alGrabar.reject()
            }
        }
        onOpened: seguirGrabando.forceActiveFocus(Qt.TabFocusReason)
        onAccepted: { ventana.cerrarAlGuardar = true; ventana.grabacion.terminar() }
    }
    Dialog {
        id: alCerrar
        objectName: "alCerrar"
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 420; padding: 20; spacing: 14
        background: Rectangle { radius: 16; color: Tema.superficie; border.color: Tema.borde }
        contentItem: Text {
            text: "Se está procesando.\nSi cerrás ahora se corta. Lo que ya está hecho queda guardado y después se puede reanudar."
            wrapMode: Text.Wrap; color: Tema.texto; font.pixelSize: 15
        }
        footer: Row {
            spacing: 10; padding: 16; layoutDirection: Qt.RightToLeft
            Boton { objectName: "cortarYCerrar"; text: "Cortar y cerrar"; onClicked: alCerrar.accept() }
            Boton { id: seguir; objectName: "seguir"; principal: true; text: "Seguir procesando"; onClicked: alCerrar.reject() }
        }
        onOpened: seguir.forceActiveFocus()
        onAccepted: { ventana.cerrando = true; ventana.proceso.cancelar() }
    }
}
