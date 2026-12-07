# Audio: WAV, huellas e importación. Sin Qt.
add_library(taqui_audio STATIC archivos.cpp captura.cpp huella.cpp ingesta.cpp medicion.cpp mezcla.cpp remuestreo.cpp reproduccion.cpp wav.cpp)
target_include_directories(taqui_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(taqui_audio PUBLIC nlohmann_json::nlohmann_json PRIVATE taqui_picosha2 reproc taqui_miniaudio taqui_opciones)
