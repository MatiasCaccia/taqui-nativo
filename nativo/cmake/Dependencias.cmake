# Dependencias fijadas por versión y SHA-256. Se descargan al configurar, a la carpeta de compilación (fuera del repo).
include(FetchContent)

# Coincide con el SHA-256 publicado en las notas de la versión.
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  SYSTEM)

# El proyecto no publica el SHA-256 del archivo de fuentes: se calculó al bajarlo y se comprobó que su contenido
# es idéntico al de la etiqueta v3.16.1 (commit 08092139210881f01a34e60c5f2fd6afa0ea4024).
FetchContent_Declare(Catch2
  URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
  URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  SYSTEM)

# Ninguno de los dos publica el SHA-256 de sus fuentes: se calculó al bajarlas y se comprobó que el contenido
# es idéntico al de la etiqueta (PicoSHA2 v1.0.1, commit 161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29;
# reproc v14.2.7, commit 06034a7fca1ec46eddb4997f7764db89380c5216).
# PicoSHA2 es un solo encabezado: no se usa su CMake.
FetchContent_Declare(picosha2
  URL https://github.com/okdshin/PicoSHA2/archive/refs/tags/v1.0.1.tar.gz
  URL_HASH SHA256=9983136544234e573fe07cc1a22fdf978ad7979043e7be2e9082f6d4991ff8a8
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  SOURCE_SUBDIR sin-cmake)

set(REPROC_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(reproc
  URL https://github.com/DaanDeMeyer/reproc/archive/refs/tags/v14.2.7.tar.gz
  URL_HASH SHA256=77914ba566356d86986db240ecdb1762dfdd55bb1e8e127d016d9c5c4c9300e8
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  SYSTEM)

# El proyecto no publica el SHA-256 de sus fuentes: se calculó al bajarlas y se comprobó que su contenido es idéntico
# al de la etiqueta 0.11.26 (commit 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6). No se usa su CMake.
FetchContent_Declare(miniaudio
  URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz
  URL_HASH SHA256=838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
  SOURCE_SUBDIR sin-cmake)

FetchContent_MakeAvailable(nlohmann_json Catch2 picosha2 reproc miniaudio)

if(TAQUI_WHISPER)
  # whisper.cpp con Vulkan. Ninguno de los dos publica el SHA-256 de sus fuentes: se calculó al bajarlas y se comprobó
  # que el contenido es idéntico al de la etiqueta (whisper.cpp v1.9.6, commit 96ec4d9; SPIRV-Headers vulkan-sdk-1.4.341.0).
  # OVERRIDE_FIND_PACKAGE: ggml pide SPIRV-Headers con find_package y le llega esta copia, sin instalar nada.
  FetchContent_Declare(SPIRV-Headers
    URL https://github.com/KhronosGroup/SPIRV-Headers/archive/refs/tags/vulkan-sdk-1.4.341.0.tar.gz
    URL_HASH SHA256=cab0a654c4917e16367483296b44cdb1d614e3120c721beafcd37e3a8580486c
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    SYSTEM
    OVERRIDE_FIND_PACKAGE)
  FetchContent_Declare(whisper
    URL https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v1.9.6.tar.gz
    URL_HASH SHA256=7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    SYSTEM)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)  # whisper.cpp las arma compartidas si no se le dice
  set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  set(GGML_VULKAN ON CACHE BOOL "" FORCE)
  set(GGML_CCACHE OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(SPIRV-Headers whisper)
  # ggml busca el paquete pero no lo enlaza: cuenta con que las cabeceras estén instaladas en el sistema.
  target_include_directories(ggml-vulkan SYSTEM PRIVATE ${spirv-headers_SOURCE_DIR}/include)
endif()

add_library(taqui_picosha2 INTERFACE)
target_include_directories(taqui_picosha2 SYSTEM INTERFACE ${picosha2_SOURCE_DIR})

# Solo la salida y la entrada de audio: leer y escribir archivos lo hace taqui_audio. Carga PulseAudio o ALSA al
# arrancar, sin necesitar sus cabeceras.
add_library(taqui_miniaudio STATIC ${miniaudio_SOURCE_DIR}/miniaudio.c)
target_include_directories(taqui_miniaudio SYSTEM PUBLIC ${miniaudio_SOURCE_DIR})
target_compile_definitions(taqui_miniaudio PUBLIC MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION MA_NO_ENGINE
                                                  MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER)
if(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(taqui_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
