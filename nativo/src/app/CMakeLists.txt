# La ventana. Muestra y pide: las reglas están en el núcleo y en flujo, y procesar corre en otro proceso.
qt_add_library(taqui_ventana STATIC)
foreach(nombre Main Vista Procesando Nombres Exportar Consentimiento Grabando Ajustes Tema Boton Selector Opciones VuMetro Equipos)
  set(archivo ${PROJECT_SOURCE_DIR}/qml/${nombre}.qml)
  set_source_files_properties(${archivo} PROPERTIES QT_RESOURCE_ALIAS ${nombre}.qml)
  list(APPEND pantallas ${archivo})
endforeach()
set_source_files_properties(${PROJECT_SOURCE_DIR}/qml/Tema.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(taqui_ventana URI Taqui VERSION 1.0
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Taqui
  SOURCES biblioteca.cpp biblioteca.h proceso.cpp proceso.h identificacion.cpp identificacion.h exportacion.cpp exportacion.h grabacion.cpp grabacion.h dispositivos.cpp dispositivos.h aparte.h textos.h
  QML_FILES ${pantallas})
target_include_directories(taqui_ventana PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(taqui_ventana PUBLIC Qt6::Quick taqui_flujo taqui_audio PRIVATE Qt6::QuickControls2)

qt_add_executable(taqui main.cpp aviso_de_caida.cpp)
target_link_libraries(taqui PRIVATE taqui_ventanaplugin taqui_ventana Qt6::QuickControls2 taqui_opciones)
if(WIN32)
  target_link_libraries(taqui PRIVATE dbghelp)
endif()
target_compile_definitions(taqui PRIVATE TAQUI_VERSION="${PROJECT_VERSION}")
