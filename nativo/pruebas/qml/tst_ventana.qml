import QtQuick
import QtTest
import Taqui

Item {
    id: raiz
    width: 1000; height: 660

    Component {
        id: nueva
        Vista { width: raiz.width; height: raiz.height; biblioteca: prueba; proceso: trabajo; identificacion: quien; exportacion: borrado; grabacion: micro; dispositivos: equipos }
    }
    Component {
        id: ventanaEntera
        Main { biblioteca: prueba; proceso: trabajo; identificacion: quien; exportacion: borrado; grabacion: micro; dispositivos: equipos }
    }

    TestCase {
        name: "Ventana"
        when: windowShown

        property Item vista

        function init() {
            trabajo.cancelar()
            tryCompare(trabajo, "activo", false)
            trabajo.olvidar()
            micro.terminar()
            tryCompare(micro, "activa", false, 5000)
            micro.olvidar()
            for (const fuente of [0, 1]) { micro.ponerVolumen(fuente, 0); micro.silenciar(fuente, false) }
            equipos.mirando = false
            equipos.elegirMic("")
            equipos.elegirSalida("")
            banco.olvidarPrevias()
            quien.olvidar()
            esperarTrabajo()
            borrado.volver()
            trabajo.dispositivo = "auto"
            banco.vaciar()
            prueba.abrirUrl(banco.datos)
            prueba.tema = "claro"
            vista = createTemporaryObject(nueva, raiz)
            vista.forceActiveFocus()
        }

        /// También busca dentro del diálogo de ajustes, que dibuja su contenido aparte.
        function cosa(nombre) {
            const hallada = findChild(vista, nombre)
            if (hallada) return hallada
            for (const cual of ["dialogoAjustes", "consentimiento", "dialogoDispositivos"]) {
                const dialogo = findChild(vista, cual)
                const adentro = dialogo ? findChild(dialogo.contentItem, nombre) : null
                if (adentro) return adentro
            }
            return null
        }

        /// Avanza con Tab hasta que el control con ese nombre tenga el foco.
        function irA(nombre) {
            for (let i = 0; i < 40; ++i) {
                if (cosa(nombre).activeFocus) return
                keyClick(Qt.Key_Tab)
            }
            fail("no se llega con Tab a " + nombre)
        }

        function posicionDe(nombre) {
            return prueba.reuniones.findIndex(r => r.nombre === nombre)
        }

        function test_lista_las_reuniones_con_su_estado_en_texto() {
            compare(cosa("reuniones").count, 3)
            const completa = prueba.reuniones[posicionDe("Planificación anual")]
            compare(completa.estado, "Completada")
            compare(completa.duracion, "48 min")
            compare(prueba.reuniones[posicionDe("Seguimiento")].estado, "Faltan nombres")
            compare(prueba.reuniones[posicionDe("Prueba corta")].estado, "Falló")
        }

        function test_solo_con_el_teclado_se_elige_lee_y_copia() {
            irA("reuniones")
            const destino = posicionDe("Planificación anual")
            while (cosa("reuniones").currentIndex < destino) keyClick(Qt.Key_Down)
            while (cosa("reuniones").currentIndex > destino) keyClick(Qt.Key_Up)
            compare(prueba.titulo, "Planificación anual")
            compare(cosa("turnos").count, 5)
            irA("copiar")
            keyClick(Qt.Key_Space)
            compare(cosa("copiar").text, "Copiado ✓")
        }

        function test_una_reunion_sin_transcripcion_lo_explica() {
            cosa("reuniones").currentIndex = posicionDe("Prueba corta")
            compare(prueba.problema, "Esta reunión no tiene transcripción.")
            compare(cosa("turnos").count, 0)
            verify(!cosa("copiar").visible)
        }

        function test_avisa_si_faltan_los_motores_y_dice_como_instalarlos() {
            // La carpeta de motores de la prueba está vacía.
            verify(trabajo.motoresFaltan)
            verify(cosa("avisoMotores").visible)
            verify(cosa("comandoInstalar").text.includes("--etapa instalar"))
            verify(cosa("comandoInstalar").text.includes(trabajo.programa))
        }

        function importar(nombre) { trabajo.importar([banco.audio(nombre)]) }

        function esperarElFin() { tryCompare(trabajo, "activo", false, 5000) }

        function pedirGrabar() {
            irA("grabar")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("consentimiento"), "opened", true)
        }

        function grabarHastaQueLlegue() {
            pedirGrabar()
            keyClick(Qt.Key_Tab, Qt.ShiftModifier)
            verify(cosa("avise").activeFocus)
            keyClick(Qt.Key_Space)
            tryCompare(micro, "llegando", true, 5000)
        }

        function test_antes_de_grabar_se_avisa_y_lo_elegido_es_cancelar_data() {
            return [{tag: "enter", tecla: Qt.Key_Return}, {tag: "espacio", tecla: Qt.Key_Space},
                    {tag: "escape", tecla: Qt.Key_Escape}]
        }
        function test_antes_de_grabar_se_avisa_y_lo_elegido_es_cancelar(datos) {
            pedirGrabar()
            verify(cosa("textoDelAviso").text.includes("avisá a todas las personas"))
            verify(cosa("noGrabar").activeFocus)
            keyClick(datos.tecla)
            tryCompare(cosa("consentimiento"), "visible", false)
            wait(200)
            compare(micro.activa, false)
            compare(banco.grabada(), "")
        }

        function test_se_graba_viendo_el_reloj_y_los_niveles_y_al_terminar_queda_para_procesar() {
            grabarHastaQueLlegue()
            verify(cosa("grabando").visible)
            verify(!cosa("grabar").visible)
            compare(cosa("estadoGrabacion").text, "Grabando")
            tryVerify(() => cosa("relojGrabacion").text >= "00:00:01", 5000)
            compare(cosa("textoMicrófono").text, "Con señal (−20 dB)")
            compare(cosa("textoSistema").text, "Sin señal")
            tryVerify(() => cosa("barraMicrófono").width > 100)
            verify(cosa("terminar").activeFocus)
            keyClick(Qt.Key_Space)
            tryCompare(micro, "activa", false, 5000)
            verify(!cosa("grabando").visible)
            compare(prueba.reuniones.length, 1)
            compare(prueba.reuniones[0].estado, "Sin procesar")
            compare(prueba.elegida, 0)
            compare(cosa("reanudar").text, "Procesar")
            verify(prueba.avisos.join(" ").includes("ambas fuentes registran señal"))
            const pedido = banco.leer(banco.grabada() + "/pedido.txt")
            verify(pedido.includes("--avisado\n20"))
            verify(pedido.includes("/grabaciones\n"))
        }

        function test_si_no_se_puede_grabar_se_explica_y_se_vuelve() {
            banco.marcar("sin-sonido")
            pedirGrabar()
            cosa("avise").forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => cosa("problemaGrabacion").text.includes("No hay un servidor de sonido"), 5000)
            compare(banco.grabada(), "")
            irA("volverDeGrabar")
            keyClick(Qt.Key_Space)
            verify(!cosa("grabando").visible)
            verify(cosa("grabar").visible)
        }

        function test_cerrar_mientras_graba_pregunta_y_guarda_antes_de_cerrar() {
            const ventana = createTemporaryObject(ventanaEntera, raiz)
            micro.empezar(trabajo.carpetaNuevas)
            tryCompare(micro, "llegando", true, 5000)
            ventana.close()
            const pregunta = findChild(ventana, "alCerrarGrabando")
            tryCompare(pregunta, "opened", true)
            verify(ventana.visible)
            pregunta.reject()
            compare(micro.activa, true)
            compare(micro.terminando, false)
            ventana.close()
            tryCompare(pregunta, "opened", true)
            pregunta.accept()
            tryCompare(ventana, "visible", false, 5000)
            compare(micro.activa, false)
            verify(banco.existe(banco.grabada() + "/workflow.json"))
        }

        function ordenes() { return banco.leer("ordenes.txt") }

        function test_el_volumen_se_mueve_con_las_flechas_y_vuelve_a_cero_con_la_tecla_0() {
            grabarHastaQueLlegue()
            compare(cosa("valorMicrófono").text, "0,0 dB")
            irA("volumenMicrófono")
            keyClick(Qt.Key_Left)
            keyClick(Qt.Key_Left)
            compare(micro.micVolumen, -1)
            compare(micro.sistemaVolumen, 0)
            compare(cosa("valorMicrófono").text, "−1,0 dB")
            tryVerify(() => ordenes().includes("mic -10 0"), 5000)
            keyClick(Qt.Key_0)
            compare(micro.micVolumen, 0)
            compare(cosa("volumenMicrófono").value, 0)
            tryVerify(() => ordenes().trim().endsWith("mic 0 0"), 5000)
        }

        function test_con_doble_clic_el_volumen_vuelve_a_cero_sin_cambiar_el_silencio() {
            grabarHastaQueLlegue()
            const control = cosa("volumenSistema")
            micro.ponerVolumen(1, -20)
            micro.silenciar(1, true)
            compare(control.value, -20)
            mouseDoubleClickSequence(control, control.width * 0.2, control.height / 2)
            tryCompare(micro, "sistemaVolumen", 0)
            wait(100)
            compare(control.value, 0)
            compare(micro.sistemaSilencio, true)
        }

        function test_silenciar_se_dice_con_texto_y_se_sigue_viendo_que_llega() {
            grabarHastaQueLlegue()
            irA("silenciarMicrófono")
            keyClick(Qt.Key_Space)
            compare(cosa("silenciarMicrófono").text, "Activar")
            tryCompare(cosa("textoMicrófono"), "text", "Silenciado · llega señal", 5000)
            verify(cosa("barraMicrófono").width > 100)
            tryVerify(() => ordenes().includes("mic 0 1"), 5000)
            micro.silenciar(1, true)
            tryCompare(cosa("textoSistema"), "text", "Silenciado · sin señal", 5000)
            keyClick(Qt.Key_Space)
            compare(cosa("silenciarMicrófono").text, "Silenciar")
            tryCompare(cosa("textoMicrófono"), "text", "Con señal (−20 dB)", 5000)
        }

        function test_el_volumen_se_recuerda_en_la_siguiente_grabacion_y_el_silencio_no() {
            grabarHastaQueLlegue()
            micro.ponerVolumen(0, -60)
            micro.silenciar(1, true)
            compare(cosa("valorMicrófono").text, "Silencio (−∞)")
            micro.terminar()
            tryCompare(micro, "activa", false, 5000)
            banco.vaciar()
            grabarHastaQueLlegue()
            compare(micro.micVolumen, -60)
            compare(cosa("volumenMicrófono").value, -60)
            compare(micro.sistemaSilencio, false)
            tryVerify(() => ordenes().includes("mic -600 0"), 5000)
            verify(!ordenes().includes("sistema"))
        }

        function test_avisa_si_la_mezcla_satura() {
            banco.marcar("satura")
            grabarHastaQueLlegue()
            tryVerify(() => cosa("avisoSatura").visible, 5000)
            verify(cosa("avisoSatura").text.includes("La mezcla satura"))
        }

        function test_se_ve_con_que_se_graba_y_cuando_falta_un_dispositivo() {
            grabarHastaQueLlegue()
            compare(cosa("equipoMicrófono").text, "Micrófono interno")
            compare(cosa("equipoSistema").text, "Monitor de auriculares")
            micro.terminar()
            tryCompare(micro, "activa", false, 5000)
            banco.marcar("sin-micro")
            grabarHastaQueLlegue()
            tryVerify(() => cosa("equipoMicrófono").text.startsWith("Sin micrófono"), 5000)
            compare(cosa("textoMicrófono").text, "Sin dispositivo")
            compare(cosa("equipoSistema").text, "Monitor de auriculares")
        }

        function test_una_grabacion_interrumpida_aparece_primera_y_se_puede_recuperar() {
            banco.interrumpida("corte-de-luz")
            prueba.abrirUrl(banco.propia)
            compare(prueba.reuniones.length, 1)
            compare(prueba.reuniones[0].estado, "Interrumpida")
            compare(prueba.reuniones[0].duracion, "3 s")
            verify(!cosa("recuperar").visible)
            prueba.elegir(0)
            verify(cosa("problema").text.includes("se interrumpió antes de terminar"))
            verify(!cosa("reanudar").visible)
            verify(!cosa("exportar").visible)
            irA("recuperar")
            keyClick(Qt.Key_Space)
            tryCompare(micro, "recuperando", false, 10000)
            compare(micro.problemaDeRecuperacion, "")
            tryVerify(() => prueba.reuniones.length === 1 && prueba.reuniones[0].estado === "Sin procesar", 5000)
            compare(prueba.elegida, 0)
            verify(!cosa("recuperar").visible)
            verify(cosa("reanudar").visible)
            verify(banco.existe("grabaciones/corte-de-luz.wav"))
            verify(banco.existe(banco.grabada() + "/audio.wav"))
        }

        function test_no_avisar_mas_la_saca_de_la_lista_sin_borrar_nada() {
            banco.interrumpida("corte-de-luz")
            prueba.abrirUrl(banco.propia)
            prueba.elegir(0)
            irA("noAvisar")
            keyClick(Qt.Key_Space)
            compare(micro.problemaDeRecuperacion, "")
            compare(prueba.reuniones.length, 0)
            verify(banco.existe("grabaciones/corte-de-luz.wav"))
            verify(banco.existe("grabaciones/corte-de-luz.json"))
        }

        function test_si_la_grabacion_se_corta_queda_a_la_vista_para_recuperar() {
            prueba.abrirUrl(banco.propia)
            banco.marcar("se-rompe")
            pedirGrabar()
            cosa("avise").forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => cosa("problemaGrabacion").text.includes("Se rompió el disco"), 5000)
            tryVerify(() => prueba.reuniones.length === 1, 5000)
            compare(prueba.reuniones[0].estado, "Interrumpida")
        }

        function test_grabar_es_la_accion_principal() {
            verify(cosa("grabar").principal)
            verify(!cosa("importar").principal)
            verify(cosa("importar").enabled)
            verify(!cosa("copiar").principal)
        }

        function test_mientras_procesa_se_ve_la_etapa_y_el_avance_y_se_puede_cancelar() {
            importar("lento")
            tryCompare(trabajo, "avance", 50, 5000)
            tryCompare(cosa("reuniones"), "count", 1)
            compare(prueba.reuniones[0].nombre, "lento")
            compare(cosa("reuniones").itemAtIndex(0).estadoMostrado, "Procesando")
            verify(cosa("procesando").visible)
            compare(trabajo.etapas.map(e => e.estado), ["hecha", "hecha", "actual", "pendiente"])
            verify(!cosa("importar").enabled)
            irA("cancelar")
            keyClick(Qt.Key_Space)
            esperarElFin()
            tryVerify(() => prueba.reuniones[0].estado === "Cancelada")
            verify(!cosa("procesando").visible)
            verify(cosa("reanudar").visible)
        }

        function test_al_terminar_se_llega_a_la_transcripcion() {
            importar("bien")
            tryCompare(cosa("turnos"), "count", 5, 5000)
            compare(prueba.reuniones[0].estado, "Completada")
            verify(!cosa("procesando").visible)
            verify(!cosa("reanudar").visible)
        }

        function test_un_error_se_explica_y_lo_tecnico_queda_en_avanzado() {
            importar("falla")
            esperarElFin()
            tryVerify(() => prueba.problema.startsWith("No se pudo transcribir."))
            verify(prueba.problema.includes("se rompió el motor"))
            verify(!prueba.problema.includes("código 1"))
            verify(!cosa("detalle").visible)
            irA("avanzado")
            keyClick(Qt.Key_Space)
            verify(cosa("detalle").visible)
            verify(cosa("detalle").text.includes("se rompió el motor"))
            verify(cosa("reanudar").visible)
        }

        function test_lo_cortado_queda_y_se_reanuda() {
            importar("lento")
            tryCompare(trabajo, "avance", 50, 5000)
            trabajo.cancelar()
            esperarElFin()
            prueba.abrirUrl(banco.datos)
            prueba.abrirUrl(banco.propia)  // como al volver a abrir la app
            compare(prueba.reuniones[0].estado, "Cancelada")
            cosa("reuniones").currentIndex = 0
            irA("reanudar")
            keyClick(Qt.Key_Space)
            tryCompare(trabajo, "activo", true)
            tryVerify(() => cosa("procesando").visible)
        }

        function test_mientras_procesa_se_puede_leer_otra() {
            importar("bien")
            esperarElFin()
            importar("lento")
            tryCompare(cosa("reuniones"), "count", 2, 5000)
            const otra = prueba.reuniones.findIndex(r => r.estado === "Completada")
            cosa("reuniones").currentIndex = otra
            tryCompare(cosa("turnos"), "count", 5)
            verify(!cosa("procesando").visible)
            compare(trabajo.activo, true)
        }

        function test_cerrar_mientras_procesa_pregunta() {
            const ventana = createTemporaryObject(ventanaEntera, raiz)
            importar("lento")
            tryCompare(trabajo, "avance", 50, 5000)
            ventana.close()
            const pregunta = findChild(ventana, "alCerrar")
            tryCompare(pregunta, "opened", true)
            verify(ventana.visible)
            pregunta.reject()
            compare(trabajo.activo, true)
            ventana.close()
            tryCompare(pregunta, "opened", true)
            pregunta.accept()
            tryCompare(ventana, "visible", false, 5000)
            compare(trabajo.activo, false)
        }

        function abrirAjustes() {
            irA("ajustes")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("dialogoAjustes"), "opened", true)
        }
        function cerrarAjustes() {
            keyClick(Qt.Key_Escape)
            tryCompare(cosa("dialogoAjustes"), "visible", false)
        }

        function test_el_tema_se_cambia_con_el_teclado() {
            abrirAjustes()
            irA("modoOscuro")
            keyClick(Qt.Key_Space)
            verify(Tema.oscuro)
            compare(prueba.tema, "oscuro")
            compare(vista.color, "#18110e")
            cerrarAjustes()
        }

        function test_se_elige_con_que_procesar() {
            abrirAjustes()
            compare(cosa("rutaNuevas").text, trabajo.carpetaNuevas)
            irA("dispositivo_cpu")
            keyClick(Qt.Key_Space)
            compare(trabajo.dispositivo, "cpu")
            cerrarAjustes()
            prueba.abrirUrl(banco.propia)
            trabajo.importar([banco.audio("bien")])
            tryCompare(trabajo, "activo", false, 10000)
            const nombre = trabajo.carpeta.split("/").pop()
            verify(banco.leer(nombre + "/pedido.txt").includes("--dispositivo\ncpu"), banco.leer(nombre + "/pedido.txt"))
        }

        function test_acerca_de_dice_las_licencias() {
            abrirAjustes()
            verify(!cosa("textoAcerca").visible)
            irA("acerca")
            keyClick(Qt.Key_Space)
            verify(cosa("textoAcerca").visible)
            for (const parte of ["Qt", "LGPL", "whisper.cpp", "speakrs", "Apache", "CC BY 4.0", "miniaudio", "FFmpeg"])
                verify(cosa("textoAcerca").text.includes(parte), parte)
            cerrarAjustes()
        }

        function abrirExportar() {
            irA("exportar")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("exportacion"), "visible", true)
            esperarTrabajo()
        }
        function esperarTrabajo() {
            tryCompare(borrado, "trabajando", false, 10000)
            tryCompare(quien, "trabajando", false, 10000)
        }

        function test_exportar_muestra_antes_que_se_borra_y_se_puede_volver() {
            conVoces()
            abrirExportar()
            verify(borrado.aBorrar.includes("audio.wav"), borrado.aBorrar)
            compare(borrado.archivo, "charla-transcripcion.txt")
            tryCompare(cosa("volverExportar"), "activeFocus", true)
            keyClick(Qt.Key_Space)
            tryCompare(cosa("exportacion"), "visible", false)
            verify(banco.existe("charla/audio.wav"))
            verify(!banco.existe("../exportadas/charla-transcripcion.txt"))
        }

        function test_exportar_y_borrar_solo_con_el_teclado() {
            conVoces()
            abrirExportar()
            irA("confirmar")
            keyClick(Qt.Key_Space)
            esperarTrabajo()
            verify(!banco.existe("charla/audio.wav"))
            verify(banco.existe("../exportadas/charla-transcripcion.txt"), borrado.problema)
            verify(cosa("hecho").text.includes("charla-transcripcion.txt"), cosa("hecho").text)
            compare(prueba.reuniones[0].estado, "Audio borrado")
            irA("listo")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("exportacion"), "visible", false)
            verify(cosa("turnos").count > 0)
            verify(!cosa("exportar").visible)
            verify(!cosa("nombres").visible)
        }

        function test_si_ya_existe_la_exportacion_no_se_borra_nada() {
            conVoces()
            abrirExportar()
            irA("confirmar")
            keyClick(Qt.Key_Space)
            esperarTrabajo()
            banco.conVoces("charla")  // la misma reunión, rehecha: la exportación anterior sigue en destino
            borrado.volver()
            prueba.actualizar()
            cosa("reuniones").currentIndex = posicionDe("charla")
            abrirExportar()
            cosa("confirmar").clicked()
            esperarTrabajo()
            verify(borrado.problema.includes("Ya existe"), borrado.problema)
            verify(banco.existe("charla/audio.wav"))
        }

        // En una reunión larga estas acciones tardan segundos: se hacen aparte y la ventana lo dice mientras tanto.
        function test_exportar_y_borrar_no_traba_la_ventana() {
            conVoces()
            cosa("exportar").clicked()
            compare(borrado.trabajando, true)
            verify(cosa("trabajandoExportar").visible)
            verify(!cosa("confirmar").visible)
            verify(!cosa("hecho").visible)
            esperarTrabajo()
            verify(!cosa("trabajandoExportar").visible)
            cosa("confirmar").clicked()
            compare(borrado.trabajando, true)
            verify(cosa("trabajandoExportar").visible)
            verify(!cosa("confirmar").enabled)
            verify(!cosa("volverExportar").enabled)
            esperarTrabajo()
            verify(!banco.existe("charla/audio.wav"))
            verify(cosa("hecho").visible)
        }

        function test_se_puede_mirar_otra_reunion_mientras_borra() {
            banco.conVoces("otra")
            conVoces()
            abrirExportar()
            cosa("confirmar").clicked()
            cosa("reuniones").currentIndex = posicionDe("otra")
            verify(!cosa("exportacion").visible)
            verify(!cosa("exportar").enabled)  // de a un borrado por vez
            esperarTrabajo()
            verify(cosa("exportar").enabled)
            verify(banco.existe("otra/audio.wav"))
            cosa("reuniones").currentIndex = posicionDe("charla")
            tryCompare(cosa("exportacion"), "visible", true)
            verify(cosa("hecho").text.includes("charla-transcripcion.txt"), cosa("hecho").text)
        }

        function test_cerrar_en_medio_de_un_borrado_lo_deja_terminar() {
            banco.conVoces("charla")
            banco.borrarYCerrar("charla")
            verify(!banco.existe("charla/audio.wav"))
            verify(banco.existe("../exportadas/charla-transcripcion.txt"))
        }

        function test_la_vista_previa_de_otra_reunion_no_se_cuela() {
            banco.conVoces("otra")
            conVoces()
            cosa("exportar").clicked()
            cosa("reuniones").currentIndex = posicionDe("otra")
            esperarTrabajo()
            verify(!cosa("exportacion").visible)
            verify(!borrado.confirmable)
        }

        function test_recorrido_completo_con_el_teclado_data() {
            return [{tag: "claro"}, {tag: "oscuro"}]
        }
        function test_recorrido_completo_con_el_teclado(datos) {
            abrirAjustes()
            irA(datos.tag === "claro" ? "modoClaro" : "modoOscuro")
            keyClick(Qt.Key_Space)
            cerrarAjustes()
            compare(prueba.tema, datos.tag)
            prueba.abrirUrl(banco.propia)
            trabajo.importar([banco.audio("voces")])  // lo que hace el selector de archivos del sistema
            tryCompare(trabajo, "activo", false, 10000)
            tryCompare(cosa("identificacion"), "visible", true)
            tryCompare(cosa("nombre0"), "activeFocus", true)
            escribir("Ana")
            irA("guardar")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("identificacion"), "visible", false)
            irA("copiar")
            keyClick(Qt.Key_Space)
            compare(cosa("copiar").text, "Copiado ✓")
            abrirExportar()
            irA("confirmar")
            keyClick(Qt.Key_Space)
            esperarTrabajo()
            irA("listo")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("exportacion"), "visible", false)
            verify(hablantes().includes("Ana"))
        }

        /// Una reunión propia con dos voces, elegida en la lista.
        function conVoces() {
            banco.conVoces("charla")
            prueba.abrirUrl(banco.propia)
            cosa("reuniones").currentIndex = posicionDe("charla")
        }
        function abrirNombres() {
            irA("nombres")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("identificacion"), "visible", true)
        }
        function escribir(texto) { for (const letra of texto) keyClick(letra) }
        function hablantes() { return prueba.turnos.map(t => t.hablante).join(" ") }

        function test_nombres_solo_con_el_teclado() {
            conVoces()
            abrirNombres()
            compare(cosa("voces").count, 2)
            tryCompare(cosa("nombre0"), "activeFocus", true)
            escribir("Ana")
            irA("nombre1")
            escribir("an")
            irA("sugerencia1")
            compare(cosa("sugerencia1").text, "Ana")
            keyClick(Qt.Key_Space)
            compare(cosa("nombre1").text, "Ana")
            keyClick(Qt.Key_Backspace, Qt.ControlModifier)
            escribir("Berto")
            irA("guardar")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("identificacion"), "visible", false)
            verify(hablantes().includes("Ana") && hablantes().includes("Berto"), hablantes())
            abrirNombres()
            compare(cosa("nombre0").text, "Ana")
            compare(cosa("nombre1").text, "Berto")
            verify(!cosa("sinNombres").visible)
            irA("volver")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("identificacion"), "visible", false)
        }

        function test_las_sugerencias_quedan_a_la_vista() {
            conVoces()
            vista.height = 470  // poco alto: la segunda ficha queda abajo
            abrirNombres()
            tryCompare(cosa("nombre0"), "activeFocus", true)
            escribir("Ana")
            irA("nombre1")
            escribir("a")
            const lista = cosa("listaVoces")
            tryVerify(() => cosa("sugerencia1") !== null && cosa("sugerencia1").visible, 2000)
            wait(300)  // que la ficha termine de acomodarse
            const abajo = cosa("sugerencia1").mapToItem(lista, 0, cosa("sugerencia1").height).y
            verify(cosa("sugerencia1").height > 0 && abajo <= lista.height + 0.5,
                   "la sugerencia queda tapada: llega a " + abajo + " de " + lista.height)
        }

        function test_se_escucha_un_fragmento_y_se_pide_otro() {
            conVoces()
            abrirNombres()
            compare(quien.voces[0].contador, "fragmento 1 de 2")
            verify(!cosa("otro1").visible)
            irA("escuchar0")
            keyClick(Qt.Key_Space)
            compare(quien.sonando, 0)
            compare(cosa("escuchar0").text, "■ Parar")
            keyClick(Qt.Key_Space)
            compare(quien.sonando, -1)
            irA("otro0")
            keyClick(Qt.Key_Space)
            compare(quien.voces[0].contador, "fragmento 2 de 2")
            compare(quien.sonando, 0)
            tryCompare(quien, "sonando", -1, 12000)
        }

        function test_guardar_los_nombres_no_traba_la_ventana() {
            conVoces()
            abrirNombres()
            quien.escribir(0, "Ana")
            cosa("guardar").clicked()
            compare(quien.trabajando, true)
            verify(cosa("trabajandoNombres").visible)
            verify(!cosa("guardar").enabled)
            verify(!cosa("nombre0").enabled)
            quien.escribir(0, "Otra")  // mientras guarda no cambia nada
            tryCompare(cosa("identificacion"), "visible", false)
            compare(quien.trabajando, false)
            verify(hablantes().includes("Ana") && !hablantes().includes("Otra"), hablantes())
        }

        function test_se_puede_seguir_sin_nombres() {
            conVoces()
            abrirNombres()
            cosa("sinNombres").clicked()
            tryCompare(cosa("identificacion"), "visible", false)
            compare(cosa("turnos").visible, true)
            verify(hablantes().includes("SPEAKER_00"), hablantes())
        }

        function test_lo_escrito_sin_guardar_sigue_al_volver_a_la_reunion() {
            banco.conVoces("otra")
            conVoces()
            abrirNombres()
            tryCompare(cosa("nombre0"), "activeFocus", true)
            escribir("Ana")
            cosa("reuniones").currentIndex = posicionDe("otra")
            verify(!cosa("identificacion").visible)
            cosa("reuniones").currentIndex = posicionDe("charla")
            tryCompare(cosa("identificacion"), "visible", true)
            compare(cosa("nombre0").text, "Ana")
        }

        function test_avisa_si_dos_nombres_difieren_solo_en_tildes() {
            conVoces()
            abrirNombres()
            quien.escribir(0, "Ana")
            quien.escribir(1, "Aná")
            cosa("guardar").clicked()
            verify(cosa("identificacion").visible)
            verify(quien.avisoTildes.includes("tildes"))
            compare(cosa("guardar").text, "Guardar igual")
            cosa("guardar").clicked()
            tryCompare(cosa("identificacion"), "visible", false)
            verify(hablantes().includes("Aná"), hablantes())
        }

        function test_las_reuniones_que_no_son_propias_no_ofrecen_nombres() {
            cosa("reuniones").currentIndex = posicionDe("Seguimiento")
            verify(!cosa("nombres").visible)
        }

        function test_al_terminar_de_procesar_se_piden_los_nombres() {
            prueba.abrirUrl(banco.propia)
            trabajo.importar([banco.audio("voces")])
            tryCompare(trabajo, "activo", false, 10000)
            tryCompare(cosa("identificacion"), "visible", true)
            compare(cosa("voces").count, 2)
        }

        // El vúmetro de la grabación: escala en dB, el pico reciente y la luz de saturación.
        function test_el_vumetro_muestra_la_escala_el_pico_reciente_y_no_satura_con_un_nivel_normal() {
            grabarHastaQueLlegue()
            const barra = cosa("barraMicrófono")
            tryVerify(() => barra.width > 100)
            tryVerify(() => cosa("picoMicrófono").visible)
            // El pico (−10,5 dB) queda más a la derecha que el nivel (−20 dB), sobre la misma escala.
            verify(cosa("picoMicrófono").x > barra.width)
            compare(cosa("clipMicrófono").prendida, false)
            compare(cosa("picoSistema").visible, false)
        }

        function test_la_luz_del_vumetro_se_prende_si_el_pico_llega_a_cero_dbfs() {
            banco.marcar("clip")
            grabarHastaQueLlegue()
            tryCompare(cosa("clipMicrófono"), "prendida", true, 5000)
        }

        /// Termina la grabación y devuelve cómo se la pidió a `taqui`, que la anota recién al guardar.
        function comoSePidio() {
            micro.terminar()
            tryCompare(micro, "activa", false, 5000)
            const pedido = banco.leer(banco.grabada() + "/pedido.txt")
            verify(pedido.includes("--etapa\ngrabar\n"))
            return pedido
        }

        // Elegir los dispositivos y ver sus niveles antes de grabar.
        function abrirDispositivos() {
            irA("dispositivos")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("dialogoDispositivos"), "opened", true)
        }

        function test_se_ven_los_dispositivos_y_sus_niveles_antes_de_grabar() {
            abrirDispositivos()
            // El primero es seguir al predeterminado; los monitores de las salidas no son micrófonos.
            tryCompare(cosa("elegirMicrofono"), "count", 3)
            compare(cosa("elegirMicrofono").textAt(0), "Seguir al predeterminado: Micrófono interno")
            compare(cosa("elegirMicrofono").textAt(1), "Micrófono interno (predeterminado)")
            compare(cosa("elegirMicrofono").textAt(2), "Micrófono USB")
            compare(cosa("elegirSalida").count, 3)
            compare(cosa("elegirSalida").textAt(1), "Auriculares (predeterminado)")
            tryVerify(() => cosa("barraPreviaMicrófono").width > 100, 5000)
            tryVerify(() => cosa("picoPreviaMicrófono").visible, 5000)
            tryVerify(() => cosa("equipoEnUso").text.includes("Micrófono interno"), 5000)
            // Sin elegir nada, se mira lo predeterminado y se graba igual.
            compare(banco.previas().includes("--mic"), false)
        }

        function test_al_cerrar_los_dispositivos_deja_de_mirar() {
            abrirDispositivos()
            tryCompare(equipos, "previaActiva", true, 5000)
            cosa("cerrarDispositivos").clicked()
            tryCompare(equipos, "previaActiva", false, 5000)
        }

        function test_elegir_otro_microfono_cambia_lo_que_se_mira_y_con_lo_que_se_graba() {
            abrirDispositivos()
            tryCompare(cosa("elegirMicrofono"), "count", 3)
            const lista = cosa("elegirMicrofono")
            lista.currentIndex = lista.indexOfValue("usb")
            lista.activated(lista.currentIndex)
            tryCompare(equipos, "micElegido", "usb")
            // La previa se vuelve a lanzar con lo elegido: el otro lado es el predeterminado de ahora.
            tryVerify(() => banco.previas().includes("--mic usb --sistema auriculares.monitor"), 5000)
            tryVerify(() => cosa("equipoEnUso").text.includes("Micrófono USB"), 5000)
            cosa("cerrarDispositivos").clicked()
            tryCompare(cosa("dialogoDispositivos"), "visible", false)
            grabarHastaQueLlegue()
            const pedido = comoSePidio()
            verify(pedido.includes("--mic\nusb\n--sistema\nauriculares.monitor\n"))
        }

        function test_elegir_una_salida_graba_el_sonido_de_esa_salida() {
            equipos.elegirSalida("hdmi")
            grabarHastaQueLlegue()
            const pedido = comoSePidio()
            verify(pedido.includes("--mic\ninterno\n--sistema\nhdmi.monitor\n"))
        }

        function test_con_la_grabacion_en_marcha_el_cambio_de_equipo_vale_ya() {
            grabarHastaQueLlegue()
            verify(!ordenes().includes("equipos"))
            equipos.elegirMic("usb")
            tryVerify(() => ordenes().includes("equipos usb\tauriculares.monitor\n"), 5000)
            equipos.elegirSalida("hdmi")
            tryVerify(() => ordenes().includes("equipos usb\thdmi.monitor\n"), 5000)
            // Volver a los predeterminados es pedir los dos vacíos.
            equipos.elegirMic("")
            equipos.elegirSalida("")
            tryVerify(() => ordenes().endsWith("equipos \t\n"), 5000)
        }

        function test_el_dialogo_dice_que_el_cambio_vale_ya_y_muestra_lo_que_se_graba() {
            grabarHastaQueLlegue()
            irA("equiposEnGrabacion")
            keyClick(Qt.Key_Space)
            tryCompare(cosa("dialogoDispositivos"), "opened", true)
            verify(cosa("avisoDeGrabacion").visible)
            compare(cosa("elegirMicrofono").enabled, true)
            // Mientras se graba, el vúmetro es el de lo grabado.
            tryVerify(() => cosa("barraPreviaMicrófono").width > 0, 5000)
        }

        function test_sin_elegir_nada_se_graba_siguiendo_a_los_predeterminados() {
            grabarHastaQueLlegue()
            const pedido = comoSePidio()
            verify(!pedido.includes("--mic"))
            verify(!pedido.includes("--sistema"))
        }

        function test_si_lo_elegido_ya_no_esta_se_dice_y_no_se_graba_con_otro() {
            equipos.elegirMic("no-esta")
            abrirDispositivos()
            tryVerify(() => cosa("problemaDeDispositivos").text.includes("no-esta"), 5000)
            compare(cosa("elegirMicrofono").currentText, "No conectado: no-esta")
        }

        function test_lo_elegido_vuelve_a_seguir_al_predeterminado() {
            equipos.elegirMic("usb")
            abrirDispositivos()
            const lista = cosa("elegirMicrofono")
            tryCompare(lista, "currentValue", "usb")
            lista.currentIndex = 0
            lista.activated(0)
            tryCompare(equipos, "micElegido", "")
        }

        function test_mientras_se_graba_no_se_mira_el_nivel_aparte() {
            abrirDispositivos()
            tryCompare(equipos, "previaActiva", true, 5000)
            cosa("cerrarDispositivos").clicked()
            grabarHastaQueLlegue()
            compare(equipos.previaActiva, false)
        }
    }
}
