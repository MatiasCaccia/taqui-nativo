import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// La lista de reuniones a la izquierda y, a la derecha, la transcripción de la elegida o por dónde va su procesamiento.
Rectangle {
    id: vista
    required property Biblioteca biblioteca
    required property Proceso proceso
    required property Identificacion identificacion
    required property Exportacion exportacion
    required property Grabacion grabacion
    required property Dispositivos dispositivos
    color: Tema.fondo

    // Mientras se graba, o si la grabación terminó mal, no se ve otra cosa.
    readonly property bool grabando: grabacion.activa || grabacion.problema !== ""

    // El panel de procesamiento: mientras se mira la reunión en curso, o si no llegó a empezar.
    readonly property bool mirandola: biblioteca.elegida < 0 || biblioteca.carpetaElegida === proceso.carpeta
    readonly property bool conProceso: mirandola && (proceso.activo || proceso.problema !== "")
    readonly property bool conNombres: !conProceso && identificacion.abierta
    readonly property bool conExportacion: !conProceso && !conNombres && exportacion.abierta

    Component.onCompleted: Tema.modo = biblioteca.tema
    Connections {
        target: Tema
        function onModoChanged() { vista.biblioteca.tema = Tema.modo }
    }

    function colorDe(tono) {
        if (tono === "bien") return Tema.accion
        if (tono === "mal") return Tema.grabacion
        return Tema.secundario
    }

    FolderDialog {
        id: dialogo
        title: "Carpeta de reuniones"
        onAccepted: vista.biblioteca.abrirUrl(selectedFolder)
    }

    FileDialog {
        id: audios
        title: "Importar audio"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Audio (*.wav *.mp3 *.m4a *.ogg *.opus *.flac *.aac *.wma *.mp4 *.mkv *.webm)", "Todos los archivos (*)"]
        onAccepted: vista.proceso.importar(selectedFiles)
    }

    Ajustes { id: ajustes; objectName: "dialogoAjustes"; proceso: vista.proceso }
    Equipos { id: equipos; objectName: "dialogoDispositivos"; dispositivos: vista.dispositivos; grabacion: vista.grabacion }

    Consentimiento {
        id: consentimiento
        objectName: "consentimiento"
        texto: vista.grabacion.aviso
        onAccepted: { vista.identificacion.callar(); vista.grabacion.empezar(vista.proceso.carpetaNuevas) }
    }

    Grabando {
        objectName: "grabando"
        anchors.fill: parent; anchors.margins: 20
        visible: vista.grabando
        grabacion: vista.grabacion
        onVerEquipos: equipos.open()
    }

    ColumnLayout {
        anchors.fill: parent; anchors.margins: 20; spacing: 14
        visible: !vista.grabando

        RowLayout {
            spacing: 10
            Rectangle { width: 14; height: 14; radius: 7; color: Tema.identidad }
            Text { text: "Taquí"; color: Tema.texto; font.pixelSize: 22; font.weight: Font.Bold }
            Item { Layout.preferredWidth: 14 }
            Boton {
                objectName: "grabar"
                principal: true
                text: "● Grabar reunión"
                onClicked: consentimiento.open()
            }
            Boton {
                objectName: "importar"
                enabled: !vista.proceso.activo
                text: "Importar audio"
                onClicked: audios.open()
            }
            Item { Layout.fillWidth: true }
            Boton { objectName: "dispositivos"; text: "Dispositivos"; onClicked: equipos.open() }
            Boton { objectName: "ajustes"; text: "Ajustes"; onClicked: ajustes.open() }
        }

        RowLayout {
            spacing: 10
            Boton { objectName: "elegirCarpeta"; text: "Elegir carpeta"; onClicked: dialogo.open() }
            Boton { objectName: "actualizar"; text: "Actualizar"; onClicked: vista.biblioteca.actualizar() }
            Text {
                Layout.fillWidth: true; elide: Text.ElideMiddle
                text: vista.biblioteca.carpeta; color: Tema.secundario; font.pixelSize: 12
            }
        }

        Rectangle {
            objectName: "avisoMotores"
            Layout.fillWidth: true
            visible: vista.proceso.motoresFaltan
            implicitHeight: textos.implicitHeight + 24; radius: 10; color: Tema.suave
            ColumnLayout {
                id: textos
                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12
                spacing: 6
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    color: Tema.texto; font.pixelSize: 13
                    text: "Faltan los programas y modelos para separar voces y transcribir (unos 1,6 GB). Se instalan una sola vez, con internet, desde una terminal:"
                }
                TextEdit {
                    objectName: "comandoInstalar"
                    Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                    color: Tema.texto; font.pixelSize: 12; font.family: "monospace"
                    text: vista.proceso.comandoInstalar
                    Accessible.role: Accessible.EditableText
                    Accessible.name: "Comando para instalar los motores"
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    color: Tema.secundario; font.pixelSize: 12
                    text: "Si ya los tenés en una carpeta, agregá --desde <carpeta> y no baja nada. Después de eso, Taquí no necesita red."
                }
            }
            // Si se instalaron con la ventana abierta, el aviso se va al volver a ella.
            Connections {
                target: Qt.application
                function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) vista.proceso.revisarMotores() }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 16

            Item {
                Layout.preferredWidth: 320; Layout.fillHeight: true

                ListView {
                    id: lista
                    objectName: "reuniones"
                    anchors.fill: parent; spacing: 8; clip: true
                    activeFocusOnTab: true
                    keyNavigationEnabled: true
                    model: vista.biblioteca.reuniones
                    currentIndex: -1
                    // La elección la guarda la biblioteca: acá solo se la sigue.
                    onCurrentIndexChanged: if (!vista.biblioteca.actualizando()) vista.biblioteca.elegir(currentIndex)
                    Component.onCompleted: currentIndex = vista.biblioteca.elegida
                    Connections {
                        target: vista.biblioteca
                        function onLecturaCambio() { lista.currentIndex = vista.biblioteca.elegida }
                    }
                    // Al llegar con el teclado, queda elegida la primera.
                    onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
                    ScrollBar.vertical: ScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: "Reuniones"

                    delegate: Rectangle {
                        id: reunion
                        required property var modelData
                        required property int index
                        readonly property bool actual: ListView.isCurrentItem
                        readonly property bool enCurso: vista.proceso.activo && modelData.carpeta === vista.proceso.carpeta
                        readonly property string estadoMostrado: enCurso ? "Procesando" : modelData.estado
                        width: ListView.view.width; height: 72; radius: 14
                        color: actual ? Tema.suave : Tema.superficie
                        border.width: actual && lista.activeFocus ? 3 : 1
                        border.color: actual && lista.activeFocus ? Tema.foco : (actual ? Tema.borde : Tema.suave)
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.nombre + ", " + modelData.cuando + ", " + estadoMostrado

                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 4
                            Text {
                                Layout.fillWidth: true; elide: Text.ElideRight
                                textFormat: Text.PlainText; text: reunion.modelData.nombre; color: Tema.texto
                                font.pixelSize: 15; font.weight: Font.DemiBold
                            }
                            RowLayout {
                                Text {
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                    text: [reunion.modelData.cuando, reunion.modelData.duracion].filter(Boolean).join(" · ")
                                    color: Tema.secundario; font.pixelSize: 12
                                }
                                Text {
                                    text: reunion.estadoMostrado
                                    color: reunion.enCurso ? Tema.accion : vista.colorDe(reunion.modelData.tono)
                                    font.pixelSize: 12
                                }
                            }
                        }
                        TapHandler { onTapped: { lista.currentIndex = reunion.index; lista.forceActiveFocus() } }
                    }
                }
                Text {
                    anchors.centerIn: parent; width: parent.width - 24
                    visible: lista.count === 0
                    text: "No hay reuniones en esta carpeta."
                    horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: Tema.secundario
                }
            }

            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                radius: 16; color: Tema.superficie; border.color: Tema.suave

                Procesando {
                    objectName: "procesando"
                    anchors.fill: parent; anchors.margins: 18
                    visible: vista.conProceso
                    proceso: vista.proceso
                }

                Nombres {
                    objectName: "identificacion"
                    anchors.fill: parent; anchors.margins: 18
                    visible: vista.conNombres
                    identificacion: vista.identificacion
                    titulo: vista.biblioteca.titulo
                }

                Exportar {
                    objectName: "exportacion"
                    anchors.fill: parent; anchors.margins: 18
                    visible: vista.conExportacion
                    exportacion: vista.exportacion
                    titulo: vista.biblioteca.titulo
                }

                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 18; spacing: 10
                    visible: !vista.conProceso && !vista.conNombres && !vista.conExportacion

                    RowLayout {
                        Text {
                            Layout.fillWidth: true; elide: Text.ElideRight
                            textFormat: Text.PlainText; text: vista.biblioteca.titulo || "Elegí una reunión"
                            color: Tema.texto; font.pixelSize: 18; font.weight: Font.Bold
                        }
                        Boton {
                            objectName: "nombres"
                            visible: vista.biblioteca.nombrable
                            text: "Nombres"
                            onClicked: vista.identificacion.pedir(vista.biblioteca.carpetaElegida)
                        }
                        Boton {
                            objectName: "exportar"
                            visible: vista.biblioteca.borrable
                            enabled: !vista.exportacion.borrando
                            text: "Exportar y borrar"
                            onClicked: vista.exportacion.pedir(vista.biblioteca.carpetaElegida)
                        }
                        Boton {
                            id: copiar
                            objectName: "copiar"
                            property bool hecho: false
                            visible: vista.biblioteca.turnos.length > 0
                            text: hecho ? "Copiado ✓" : "Copiar"
                            onClicked: hecho = vista.biblioteca.copiar()
                            Connections {
                                target: vista.biblioteca
                                function onLecturaCambio() { copiar.hecho = false }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: vista.biblioteca.avisos.join(" "); color: Tema.secundario; font.pixelSize: 12
                    }
                    Text {
                        objectName: "problema"
                        Layout.fillWidth: true; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: vista.biblioteca.problema; color: Tema.texto
                        textFormat: Text.PlainText; maximumLineCount: 8; elide: Text.ElideRight
                    }
                    RowLayout {
                        spacing: 10
                        visible: vista.biblioteca.interrumpida !== ""
                        Boton {
                            objectName: "recuperar"
                            principal: true
                            enabled: !vista.grabacion.recuperando
                            text: vista.grabacion.recuperando ? "Recuperando…" : "Recuperar"
                            onClicked: vista.grabacion.recuperar(vista.biblioteca.interrumpida)
                        }
                        Boton {
                            objectName: "noAvisar"
                            enabled: !vista.grabacion.recuperando
                            text: "No avisar más"
                            onClicked: vista.grabacion.noAvisarMas(vista.biblioteca.interrumpida)
                        }
                    }
                    Text {
                        objectName: "problemaRecuperacion"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        visible: text !== ""
                        text: vista.grabacion.problemaDeRecuperacion; color: Tema.grabacion; font.pixelSize: 13
                        maximumLineCount: 6; elide: Text.ElideRight
                    }
                    RowLayout {
                        spacing: 10
                        visible: vista.biblioteca.reanudable
                        Boton {
                            objectName: "reanudar"
                            enabled: !vista.proceso.activo
                            text: vista.biblioteca.seguirCon
                            onClicked: vista.proceso.reanudar(vista.biblioteca.carpetaElegida)
                        }
                        Boton {
                            id: avanzado
                            objectName: "avanzado"
                            visible: vista.biblioteca.detalle !== ""
                            checkable: true
                            text: "Avanzado"
                            Connections {
                                target: vista.biblioteca
                                function onLecturaCambio() { avanzado.checked = false }
                            }
                        }
                    }
                    Text {
                        objectName: "detalle"
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        visible: avanzado.checked && vista.biblioteca.reanudable
                        text: vista.biblioteca.detalle; color: Tema.secundario; font.pixelSize: 11; font.family: "monospace"
                        maximumLineCount: 14; elide: Text.ElideRight
                    }
                    ListView {
                        id: turnos
                        objectName: "turnos"
                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 16; clip: true
                        activeFocusOnTab: count > 0
                        boundsBehavior: Flickable.StopAtBounds
                        model: vista.biblioteca.turnos
                        ScrollBar.vertical: ScrollBar {}
                        Keys.onDownPressed: contentY = Math.min(contentY + 60, originY + Math.max(0, contentHeight - height))
                        Keys.onUpPressed: contentY = Math.max(contentY - 60, originY)
                        Accessible.role: Accessible.List
                        Accessible.name: "Transcripción"
                        delegate: Column {
                            id: turno
                            required property var modelData
                            width: ListView.view.width - 14; spacing: 3
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: turno.modelData.hablante; color: Tema.accion
                                font.pixelSize: 14; font.weight: Font.Bold
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: turno.modelData.detalle; color: Tema.secundario; font.pixelSize: 11
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: turno.modelData.texto; color: Tema.texto; font.pixelSize: 15; lineHeight: 1.2
                            }
                        }
                    }
                }
                Rectangle {
                    anchors.fill: parent; radius: parent.radius; color: "transparent"
                    visible: turnos.activeFocus
                    border.width: 3; border.color: Tema.foco
                }
            }
        }
    }
}
