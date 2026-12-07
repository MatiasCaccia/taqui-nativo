# Lo que la app hace con las carpetas de reuniones. Sin Qt.
add_library(taqui_flujo STATIC anotaciones.cpp bloqueo.cpp borrado.cpp etapas.cpp grabacion.cpp identificacion.cpp lectura.cpp procesamiento.cpp publicar.cpp recuperacion.cpp reloj.cpp reuniones.cpp transcripcion.cpp voces.cpp)
target_include_directories(taqui_flujo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(taqui_flujo PUBLIC taqui_nucleo taqui_motores PRIVATE taqui_audio taqui_opciones)
