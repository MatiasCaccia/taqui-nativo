# El núcleo no depende de nada más del proyecto: sin Qt y sin entrada o salida de audio.
add_library(taqui_nucleo STATIC asociacion.cpp contrato.cpp contrato_salida.cpp diarizacion.cpp fragmentos.cpp nombres.cpp reglas.cpp segmentos.cpp texto.cpp tiempos.cpp turnos.cpp)
target_include_directories(taqui_nucleo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(taqui_nucleo PUBLIC nlohmann_json::nlohmann_json PRIVATE taqui_opciones)
