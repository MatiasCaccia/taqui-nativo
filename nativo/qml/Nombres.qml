import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Una ficha por voz: se escucha un fragmento y se escribe el nombre, o se sigue sin ponerlo.
ColumnLayout {
    id: panel
    required property Identificacion identificacion
    property string titulo
    spacing: 10

    function enfocar() {
        const primera = fichas.itemAt(0)
        if (visible && primera) primera.campo.forceActiveFocus()
    }
    onVisibleChanged: if (visible) Qt.callLater(enfocar)
    // Mientras guarda los campos se deshabilitan y pierden el foco: si no se pudo, vuelve.
    readonly property bool guardando: identificacion.trabajando
    onGuardandoChanged: if (!guardando) Qt.callLater(enfocar)

    /// Desplaza la lista para que se vea la ficha con el foco o, si no entra entera, la parte que importa.
    function mostrar(ficha, parte) {
        acomodar.ficha = ficha
        acomodar.parte = parte || ficha
        acomodar.restart()
    }
    // Un instante después: la ficha crece cuando aparecen las sugerencias.
    Timer {
        id: acomodar
        property Item ficha
        property Item parte
        interval: 30
        onTriggered: if (ficha && parte) panel.desplazar(ficha.height + 16 <= lista.height ? ficha : parte)
    }
    function desplazar(cosa) {
        const y = cosa.mapToItem(columna, 0, 0).y
        if (y - 8 < lista.contentY) lista.contentY = Math.max(0, y - 8)
        else if (y + cosa.height + 8 > lista.contentY + lista.height) lista.contentY = y + cosa.height + 8 - lista.height
    }

    Text {
        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
        text: "¿Quién es cada voz?" + (panel.titulo ? " · " + panel.titulo : "")
        color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap
        text: "Escuchá un fragmento de cada una. Los nombres que no sepas pueden quedar vacíos."
        color: Tema.secundario; font.pixelSize: 12
    }
    Flickable {
        id: lista
        objectName: "listaVoces"
        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
        contentHeight: columna.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: columna
            objectName: "voces"
            readonly property int count: fichas.count
            width: lista.width - 14; spacing: 10

            Repeater {
                id: fichas
                model: panel.identificacion.cuantas
                delegate: Rectangle {
                    id: ficha
                    required property int index
                    readonly property var voz: panel.identificacion.voces[index] || ({sugerencias: []})
                    readonly property bool suena: panel.identificacion.sonando === index
                    property alias campo: campo
                    width: columna.width; height: dentro.implicitHeight + 24; radius: 14
                    color: Tema.superficie; border.color: suena ? Tema.accion : Tema.suave; border.width: suena ? 2 : 1

                    ColumnLayout {
                        id: dentro
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                        anchors.margins: 12; spacing: 6
                        RowLayout {
                            spacing: 10
                            Text {
                                textFormat: Text.PlainText; text: ficha.voz.etiqueta || ""
                                color: Tema.accion; font.pixelSize: 14; font.weight: Font.Bold
                            }
                            Text {
                                Layout.fillWidth: true; elide: Text.ElideRight
                                text: [ficha.voz.habla, ficha.voz.contador].filter(Boolean).join(" · ")
                                color: Tema.secundario; font.pixelSize: 12
                            }
                        }
                        Text {
                            Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            maximumLineCount: 3; elide: Text.ElideRight
                            text: "«" + (ficha.voz.texto || "") + "»"; color: Tema.texto; font.pixelSize: 15
                        }
                        Text {
                            Layout.fillWidth: true; wrapMode: Text.Wrap
                            visible: !!ficha.voz.aviso
                            text: ficha.voz.aviso || ""; color: Tema.secundario; font.pixelSize: 11
                        }
                        RowLayout {
                            spacing: 8
                            Boton {
                                objectName: "escuchar" + ficha.index
                                text: ficha.suena ? "■ Parar" : "▶ Escuchar"
                                onClicked: panel.identificacion.escuchar(ficha.index)
                                onActiveFocusChanged: if (activeFocus) panel.mostrar(ficha)
                                Accessible.name: text + " " + ficha.voz.etiqueta
                            }
                            Boton {
                                objectName: "otro" + ficha.index
                                visible: !!ficha.voz.hayOtro
                                text: "Otro fragmento"
                                onClicked: panel.identificacion.otro(ficha.index)
                                onActiveFocusChanged: if (activeFocus) panel.mostrar(ficha)
                            }
                        }
                        // Las sugerencias solo se ven mientras se está en este nombre.
                        FocusScope {
                            id: zona
                            Layout.fillWidth: true; implicitHeight: nombre.implicitHeight
                            onHeightChanged: if (activeFocus) panel.mostrar(ficha, zona)
                            ColumnLayout {
                                id: nombre
                                anchors.left: parent.left; anchors.right: parent.right; spacing: 6
                                TextField {
                                    id: campo
                                    objectName: "nombre" + ficha.index
                                    Layout.fillWidth: true; focus: true; activeFocusOnTab: true
                                    enabled: !panel.identificacion.trabajando
                                    placeholderText: "Nombre (opcional)"; placeholderTextColor: Tema.secundario
                                    color: Tema.texto; font.pixelSize: 15; leftPadding: 12; topPadding: 9; bottomPadding: 9
                                    background: Rectangle {
                                        radius: 10; color: Tema.fondo
                                        border.width: campo.activeFocus ? 3 : 1
                                        border.color: campo.activeFocus ? Tema.foco : Tema.borde
                                    }
                                    Accessible.name: "Nombre de " + ficha.voz.etiqueta
                                    onTextEdited: panel.identificacion.escribir(ficha.index, text)
                                    onActiveFocusChanged: if (activeFocus) panel.mostrar(ficha, zona)
                                    function releer() { text = ficha.voz.nombre || "" }
                                    Component.onCompleted: releer()
                                    Connections {
                                        target: panel.identificacion
                                        function onCambio() { if (campo.text !== (ficha.voz.nombre || "")) campo.releer() }
                                    }
                                }
                                Flow {
                                    Layout.fillWidth: true; spacing: 6
                                    visible: parent.parent.activeFocus && sugeridas.count > 0
                                    Repeater {
                                        id: sugeridas
                                        model: ficha.voz.sugerencias
                                        delegate: Boton {
                                            required property string modelData
                                            required property int index
                                            objectName: index === 0 ? "sugerencia" + ficha.index : ""
                                            text: modelData
                                            font.pixelSize: 13; topPadding: 5; bottomPadding: 5
                                            enabled: !panel.identificacion.trabajando
                                            Accessible.name: "Usar " + modelData
                                            onClicked: {
                                                const elegido = modelData, cual = ficha.index, destino = campo
                                                destino.forceActiveFocus()
                                                panel.identificacion.escribir(cual, elegido)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        visible: text !== ""
        text: [panel.identificacion.avisoTildes, panel.identificacion.problema].filter(Boolean).join("\n")
        color: Tema.texto; font.pixelSize: 13
    }
    Text {
        objectName: "trabajandoNombres"
        Layout.fillWidth: true; wrapMode: Text.Wrap
        visible: panel.identificacion.trabajando
        text: "Trabajando… guardando."
        color: Tema.accion; font.pixelSize: 14; font.weight: Font.DemiBold
        Accessible.role: Accessible.StaticText; Accessible.name: text
    }
    RowLayout {
        spacing: 10
        enabled: !panel.identificacion.trabajando
        Boton {
            objectName: "guardar"
            principal: true
            visible: panel.identificacion.cuantas > 0
            text: panel.identificacion.avisoTildes ? "Guardar igual" : "Guardar nombres"
            onClicked: panel.identificacion.guardar()
        }
        Boton {
            objectName: "sinNombres"
            visible: panel.identificacion.cuantas > 0 && !panel.identificacion.guardada
            text: "Seguir sin nombres"
            onClicked: panel.identificacion.seguirSinNombres()
        }
        Boton {
            objectName: "volver"
            visible: panel.identificacion.guardada || panel.identificacion.cuantas === 0
            text: "Volver sin cambios"
            onClicked: panel.identificacion.volver()
        }
    }
}
