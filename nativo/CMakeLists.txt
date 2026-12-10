cmake_minimum_required(VERSION 3.25)
project(taqui VERSION 1.1.1 LANGUAGES C CXX)  # C: lo pide reproc

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TAQUI_AVISOS_SON_ERRORES "Un aviso del compilador corta la compilación" OFF)
# La ventana necesita Qt. En Windows, por ahora, se compila y prueba solo lo demás.
option(TAQUI_APP "Compila la ventana (Qt 6.8 o posterior)" ${UNIX})
# Transcribir necesita compilar whisper.cpp con Vulkan. En Windows, por ahora, tampoco.
option(TAQUI_WHISPER "Compila el motor de transcripción (whisper.cpp con Vulkan; en Windows pide el SDK de Vulkan)" ${UNIX})

include(cmake/Dependencias.cmake)

# Opciones de compilación del código propio (no se aplican a las dependencias).
add_library(taqui_opciones INTERFACE)
if(MSVC)
  target_compile_options(taqui_opciones INTERFACE /W4 /utf-8 $<$<BOOL:${TAQUI_AVISOS_SON_ERRORES}>:/WX>)
else()
  target_compile_options(taqui_opciones INTERFACE -Wall -Wextra -Wpedantic $<$<BOOL:${TAQUI_AVISOS_SON_ERRORES}>:-Werror>)
endif()

enable_testing()
add_subdirectory(src/nucleo)
add_subdirectory(src/audio)
add_subdirectory(src/motores)
add_subdirectory(src/flujo)
if(TAQUI_APP)
  find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 QuickTest)
  qt_standard_project_setup(REQUIRES 6.8)
  add_subdirectory(src/app)
endif()
add_subdirectory(pruebas)
