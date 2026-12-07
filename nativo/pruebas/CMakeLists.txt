add_library(taqui_oraculo_lib STATIC oraculo/oraculo.cpp)
target_include_directories(taqui_oraculo_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(taqui_oraculo_lib PUBLIC nlohmann_json::nlohmann_json PRIVATE taqui_opciones)

add_executable(taqui-pruebas unidad/prueba_oraculo.cpp unidad/prueba_entradas.cpp
                             unidad/prueba_asociacion.cpp unidad/prueba_salidas.cpp
                             unidad/prueba_flujo.cpp
                             unidad/prueba_ingesta.cpp
                             unidad/prueba_fragmentos.cpp unidad/prueba_identificacion.cpp
                             unidad/prueba_voces.cpp unidad/prueba_palabras.cpp unidad/prueba_transcripcion.cpp
                             unidad/prueba_procesamiento.cpp unidad/prueba_borrado.cpp
                             unidad/prueba_reproduccion.cpp unidad/prueba_nombrado.cpp
                             unidad/prueba_captura.cpp unidad/prueba_grabacion.cpp
                             unidad/prueba_recuperacion.cpp unidad/prueba_instalacion.cpp
                             unidad/prueba_corte_por_entrada.cpp)
target_link_libraries(taqui-pruebas PRIVATE taqui_oraculo_lib taqui_flujo taqui_motores taqui_audio taqui_nucleo Catch2::Catch2WithMain taqui_opciones)
# Un speakrs de mentira: las pruebas lo copian a una carpeta de motores.
add_executable(taqui-falso-speakrs falso/speakrs.cpp)
target_link_libraries(taqui-falso-speakrs PRIVATE taqui_opciones)
add_dependencies(taqui-pruebas taqui-falso-speakrs)
target_compile_definitions(taqui-pruebas PRIVATE TAQUI_FALSO_SPEAKRS="$<TARGET_FILE:taqui-falso-speakrs>")
add_test(NAME unidad COMMAND taqui-pruebas)

# La captura, contra un PipeWire privado. Se saltea donde no se puede aislar (la CI no tiene PipeWire).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(taqui-pruebas-captura captura/prueba_aislada.cpp)
  target_link_libraries(taqui-pruebas-captura PRIVATE taqui_flujo taqui_audio Catch2::Catch2WithMain taqui_opciones)
  # Las pruebas que cortan una grabación la corren en otro proceso: libpulse no sigue andando después de un `fork`.
  add_executable(taqui-etapas-prueba captura/etapas.cpp)
  target_link_libraries(taqui-etapas-prueba PRIVATE taqui_flujo taqui_opciones)
  add_dependencies(taqui-pruebas-captura taqui-etapas-prueba)
  target_compile_definitions(taqui-pruebas-captura PRIVATE TAQUI_ETAPAS="$<TARGET_FILE:taqui-etapas-prueba>")
  add_test(NAME captura-aislada COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/captura/aislado.sh $<TARGET_FILE:taqui-pruebas-captura>)
  set_tests_properties(captura-aislada PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 240)
endif()

# Oráculo: el núcleo nuevo contra las 74 transcripciones congeladas de la app en Python.
add_executable(taqui-oraculo oraculo/principal.cpp)
target_link_libraries(taqui-oraculo PRIVATE taqui_oraculo_lib taqui_nucleo taqui_opciones)

# Sin las transcripciones congeladas (una copia sin la carpeta evaluacion/) no hay con qué comparar: se omite.
if(EXISTS ${PROJECT_SOURCE_DIR}/../evaluacion/modular/muestra.manifest.json)
  set(modular ${PROJECT_SOURCE_DIR}/../evaluacion/modular)
  set(argumentos_oraculo
    --manifiesto ${modular}/muestra.manifest.json
    --salidas ${modular}/resultados/salidas
    --identicas ${CMAKE_CURRENT_SOURCE_DIR}/oraculo/identicas.txt
    --esperados 74)
  add_test(NAME oraculo COMMAND taqui-oraculo ${argumentos_oraculo})
  # Control del arnés: usando las congeladas como si fueran la salida nueva tienen que dar 74 de 74.
  add_test(NAME oraculo-control COMMAND taqui-oraculo ${argumentos_oraculo} --control)
endif()

# El hook de pre-push se prueba sobre repos git temporales. Solo donde hay un shell POSIX.
find_program(SH_PROGRAMA sh)
if(UNIX AND SH_PROGRAMA)
  add_test(NAME hook-pre-push COMMAND ${SH_PROGRAMA} ${CMAKE_CURRENT_SOURCE_DIR}/hook/probar-hook.sh
                                      ${PROJECT_SOURCE_DIR}/hooks/pre-push)
endif()

# La ventana se prueba sin pantalla, sobre las reuniones inventadas de pruebas/datos.
if(TAQUI_APP)
  qt_add_executable(taqui-ventana qml/principal.cpp)
  target_link_libraries(taqui-ventana PRIVATE taqui_ventanaplugin taqui_ventana Qt6::QuickTest Qt6::QuickControls2
                                              taqui_opciones)
  target_include_directories(taqui-ventana PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  add_executable(taqui-falso-proceso falso/taqui.cpp)
  target_link_libraries(taqui-falso-proceso PRIVATE taqui_flujo taqui_opciones)
  target_include_directories(taqui-falso-proceso PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(taqui-falso-proceso PRIVATE
    TAQUI_TRANSCRIPCION="${CMAKE_CURRENT_SOURCE_DIR}/datos/reuniones/reunion-completa/transcription.json")
  add_dependencies(taqui-ventana taqui-falso-proceso)
  target_compile_definitions(taqui-ventana PRIVATE TAQUI_REUNIONES="${CMAKE_CURRENT_SOURCE_DIR}/datos/reuniones"
                                                   TAQUI_FALSO_PROCESO="$<TARGET_FILE:taqui-falso-proceso>")
  # `-o -,txt`: en Windows, sin esto QtTest no escribe en la salida que ve ctest.
  add_test(NAME ventana COMMAND taqui-ventana -input ${CMAKE_CURRENT_SOURCE_DIR}/qml -o -,txt)
  set_tests_properties(ventana PROPERTIES TIMEOUT 300 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QPA_PLATFORMTHEME=;LANG=C.UTF-8;QT_FORCE_STDERR_LOGGING=1")
endif()
