# Taquí nativa

La reescritura de Taquí en C++20. Las fases 0 a 3 están cerradas: de audio a transcripción sin Python, con las 74 transcripciones de referencia idénticas. Por terminal ya [procesa una reunión entera](#procesar-una-reunión), [importa audio](#importar-audio), [separa voces](#separar-voces), [transcribe](#transcribir), [identifica voces](#identificar-las-voces) y [exporta y borra el audio](#exportar-y-borrar-el-audio). De la fase 4, la [ventana](#abrir-la-app) es una alfa: importa, procesa, pone los nombres, muestra la transcripción y exporta y borra el audio. Para grabar, la app que funciona sigue siendo la de Python. Plan y tickets: [spec.md](../.scratch/refactor-nativo/spec.md).

## Compilar y probar

Desde esta carpeta, un solo comando:

```bash
cmake --workflow --preset desarrollo
```

Necesita g++ con C++20, CMake 3.25 o posterior, Ninja, git y, en Linux, Qt 6.8 o posterior (en Fedora: `qt6-qtbase-devel qt6-qtdeclarative-devel`) y Vulkan con `glslc` (en Fedora: `vulkan-headers vulkan-loader-devel glslc`). Para importar audio y para sus pruebas, FFmpeg en el `PATH` (en Fedora: `ffmpeg` o `ffmpeg-free`); en Windows esas pruebas se saltean si no está. La primera vez descarga las dependencias, así que necesita red. En Windows: `cmake --workflow --preset windows`.

Todo lo compilado y descargado queda **fuera del repo**, en `taqui-build/`, al lado de la carpeta del repo.

| Dependencia | Versión | Dónde se fija |
|---|---|---|
| nlohmann-json | 3.12.0 | [Dependencias.cmake](cmake/Dependencias.cmake), con SHA-256 |
| Catch2 | 3.16.1 | ídem |
| PicoSHA2 | 1.0.1 | ídem |
| reproc | 14.2.7 | ídem |
| whisper.cpp | 1.9.6 | ídem (solo con `TAQUI_WHISPER`, encendida en Linux) |
| SPIRV-Headers | vulkan-sdk-1.4.341.0 | ídem |

## Abrir la app

```bash
../../taqui-build/desarrollo/src/app/taqui                          # tus reuniones, en ~/Documentos/Taquí
../../taqui-build/desarrollo/src/app/taqui --reuniones <carpeta>    # otra carpeta, por ejemplo resultados/ de la app en Python
```

**Importar audio** crea una reunión en `~/Documentos/Taquí` (varios archivos se unen en orden de nombre) y la procesa en otro proceso: la ventana muestra la etapa y el avance, permite cancelar y se puede seguir leyendo otras. Al terminar queda la transcripción. Lo que se cortó o falló dice por qué, tiene el detalle técnico en «Avanzado» y se retoma con **Reanudar**. Cerrar mientras procesa pregunta antes y corta. Se procesa de a una. Las reuniones de la app en Python se leen y se copian, sin modificarlas.

**Nombres** pide quién es cada voz, y al terminar de procesar se abre solo: de cada una se escucha un fragmento (u otro), se escribe el nombre o se deja vacío, y «Guardar nombres» lo pone en la transcripción. Se puede volver después a corregirlos, o seguir sin ellos. El audio suena por la salida del sistema (miniaudio, que baja la build); si está grabado bajo, se sube solo al escuchar.

**Exportar y borrar** muestra qué se va a guardar, qué se borra y qué se conserva, y recién al confirmar lo hace, con las reglas de [`--etapa exportar`](#exportar-y-borrar-el-audio). En una reunión larga revisar, borrar y guardar nombres tardan unos segundos: la ventana sigue respondiendo y avisa «Trabajando…»; si se cierra en medio de un borrado, el programa lo termina antes de salir. En **Ajustes** están el tema, la carpeta de las reuniones nuevas, con qué procesar (automático, placa o procesador) y «Acerca de», con las licencias. La carpeta mirada y el tema quedan recordados. Los motores y modelos se instalan una vez, con [`--etapa instalar`](#instalar-los-motores-y-modelos); si faltan, la ventana lo avisa arriba y muestra el comando.

La ventana también compila y abre en Windows (preset `windows`, con `TAQUI_APP` encendida); ver [Instalar en Windows](#instalar-en-windows).

## Instalar (AppImage)

Por ahora solo Linux de 64 bits (procesador con AVX2, de 2013 en adelante) con glibc 2.39 o posterior (probado en Ubuntu 24.04 y Fedora 43). La CI ([appimage.yml](../.github/workflows/appimage.yml)) lo arma en Ubuntu 24.04 con el Qt oficial 6.8.3 y deja `Taqui-<versión>-x86_64.AppImage` (unos 55 MiB, sin modelos) como artefacto de la corrida, con su `.sha256`.

```bash
chmod +x Taqui-<versión>-x86_64.AppImage && ./Taqui-<versión>-x86_64.AppImage
```

Necesita lo que trae cualquier escritorio (OpenGL, `libxkbcommon`, `fontconfig`, D-Bus) y FUSE para montarse; sin FUSE, `--appimage-extract-and-run`. Para importar audio hace falta `ffmpeg` instalado. Los motores y modelos se instalan una vez con `./Taqui-<versión>-x86_64.AppImage --etapa instalar` ([Instalar los motores y modelos](#instalar-los-motores-y-modelos)). Qt viaja suelto y se puede cambiar: [licencias/Qt.txt](licencias/Qt.txt). Para armarlo acá: `QMAKE=<qmake6 de Qt 6.8> empaquetado/appimage/armar.sh <carpeta de compilación> <salida>`; para probarlo en una máquina limpia, `empaquetado/appimage/probar.sh <AppImage>`.

## Instalar en Windows

Windows 10 o posterior, 64 bits. El instalador (`Taqui-<versión>-x64-instalador.exe`, de Inno Setup) es **por usuario**: no pide permisos de administrador, deja el programa en `%LOCALAPPDATA%\Programs\Taqui`, agrega un acceso en el menú Inicio y su entrada en «Aplicaciones instaladas» del usuario. **No está firmado**: SmartScreen avisa de un editor desconocido («Más información», «Ejecutar de todas formas»). Lo arma la CI ([nativo.yml](../.github/workflows/nativo.yml)) y lo deja como artefacto `taqui-instalador`; para armarlo acá, con el paquete ya desplegado con `windeployqt`: `ISCC /DPaquete=<carpeta> /DVersion=<x.y.z> empaquetado\windows\taqui.iss`.

Hace falta **FFmpeg en el `PATH`** para importar audio (`winget install Gyan.FFmpeg` o `choco install ffmpeg`): no viaja adentro, igual que en el AppImage. Los motores y modelos se instalan una vez con `taqui --etapa instalar` y viven en `%LOCALAPPDATA%\taqui\motores`, fuera de la carpeta de instalación: desinstalar no toca ni los motores ni las reuniones. Lo que se probó y lo que no: [F8](../docs/refactor-nativo/F8-evidencia.md).

## Procesar una reunión

De uno o varios audios a la transcripción, en un solo comando:

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa procesar --reunion <carpeta> parte1.m4a parte2.wav
```

Importa, separa voces, transcribe y asocia sin nombres; separar voces y transcribir corren cada una en su proceso. `workflow.json` (versión 2) anota qué se hizo y con qué: al volver a correrlo no repite lo que siga correspondiendo, y después de un corte retoma desde ahí (sin pasar los audios, usa las copias de la reunión). `--dispositivo auto`, `cpu` o `gpu` y `--motores` valen para las dos etapas pesadas. `Ctrl+C` corta y queda anotado como cancelado. Una reunión no se puede procesar dos veces a la vez, y las de la app en Python se leen pero no se modifican. Las etapas de abajo se pueden pedir sueltas.

## Exportar y borrar el audio

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa exportar --reunion <carpeta> --salida <carpeta>              # muestra qué haría
../../taqui-build/desarrollo/src/app/taqui --etapa exportar --reunion <carpeta> --salida <carpeta> --confirmar  # lo hace
```

Solo con una reunión completada: las cuatro etapas vigentes y una `transcription.json` que cumpla el contrato. Escribe `<reunión>-transcripcion.txt` en `--salida` (fuera de la reunión, sin sobrescribir), anota en `workflow.json` qué va a borrar y recién entonces borra `audio.wav` y las copias de `fuentes/`. El archivo original se borra solo si lo grabó la app en Python o [`--etapa grabar`](#grabar), con las mismas pruebas: su reporte al lado y el registro privado que comparten (`~/.local/state/mia-minutas/grabaciones.jsonl`). Lo que cargaste vos queda. Si algo cambió desde que se anotó, se conserva; si se corta, repetir el comando completa lo que falte. Después la reunión se lee, pero no se vuelve a procesar. **No se puede deshacer.**

## Grabar

Solo Linux, con PulseAudio o PipeWire.

**En la ventana:** «Grabar reunión» muestra primero el aviso de consentimiento (lo elegido es «Cancelar») y recién al confirmarlo abre el micrófono. Mientras se graba se ven el reloj y, por cada fuente, su medidor, su volumen (de silencio a +12 dB; doble clic o tecla 0 vuelven a 0 dB) y «Silenciar». Eso cambia solo lo grabado, nunca el volumen del sistema; el volumen se recuerda para la próxima grabación y el silencio no. «Terminar» deja la reunión en la lista, sin procesar, con el botón «Procesar»; el WAV original y su informe quedan en `grabaciones/`, dentro de la carpeta de reuniones nuevas. Cerrar la ventana mientras se graba pregunta y, si se confirma, guarda antes de cerrar.

**Dispositivos y vúmetro.** El botón «Dispositivos» abre la lista de micrófonos y de salidas de audio (cuyo sonido se graba), con el predeterminado marcado, y muestra en vivo el nivel de lo elegido *antes* de grabar: un vúmetro por fuente con escala de −60 a 0 dB (tramos verde, ámbar desde −18 y rojo desde −6), una raya con el pico reciente que baja de a 20 dB por segundo y una luz que queda prendida 2 s después de llegar a 0 dB. La lista se actualiza sola cada 3 s mientras está abierta, y la previa se reinicia si algo se enchufa o se saca. Sin elegir nada se sigue al predeterminado del sistema; lo elegido se recuerda, y si ya no está conectado se dice y grabar avisa que no existe, en vez de grabar con otro. Elegir uno solo deja el otro en el predeterminado de ese momento, y entonces ya no lo sigue si cambia. Con la reunión en marcha el botón «Dispositivos» sigue disponible junto a «Terminar»: lo que elegís vale desde ya (la fuente se reabre con el equipo nuevo y queda un hueco de silencio, anotado en `interrupciones` con motivo `cambio`), y el vúmetro del diálogo es el de lo que se graba. A la etapa se lo pide por su entrada con una línea `equipos <mic>⇥<sistema>` (los dos ids o los dos vacíos). Detrás, `taqui --etapa dispositivos --json` y `taqui --etapa previa [--mic <id> --sistema <id>] [--duracion <s>]` (cuenta los niveles con las mismas líneas que `--niveles`, sin escribir nada).

**Si cambia un dispositivo a mitad de grabación**, Taquí sigue a la entrada y a la salida predeterminadas y muestra con cuál está grabando cada fuente. Si una deja de entregar audio la reabre, y si se queda sin ninguno sigue grabando la otra, pone silencio en su lugar y la retoma cuando vuelve. El hueco se rellena según el reloj, queda anotado en el informe (`interrupciones`, `relleno_s`) y, si pasa de un segundo, la reunión lo avisa.

**Grabaciones interrumpidas.** Las que quedaron a medias (corte de luz, programa muerto, disco que falla) aparecen primeras en la lista de su carpeta como «Interrumpida». «Recuperar» arma la reunión con lo que quedó escrito y anota la grabación como propia; «No avisar más» la saca de la lista sin borrar nada. Se ofrecen con las mismas verificaciones y marcas que usa la app en Python.

**Por terminal.** **Avisá a quienes participan antes de grabar**: la terminal no lo pregunta.

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa dispositivos [--json]
../../taqui-build/desarrollo/src/app/taqui --etapa previa [--mic <id> --sistema <id>] [--duracion <s>]
../../taqui-build/desarrollo/src/app/taqui --etapa grabar --salida <carpeta> [--duracion <s>] [--tono] [--mic <id> --sistema <id>] [--reunion <carpeta nueva>] [--controles]
```

Graba el micrófono y el sonido del sistema (el monitor de la salida predeterminada) hasta `Ctrl+C` o la duración pedida. Deja `<fecha y hora>.wav` (la mezcla, mono, 16 kHz) y `.json` con las mediciones de cada fuente, tomadas antes de mezclar, y las pruebas de la app en Python; `--tono` hace sonar un pitido para comprobar que el sistema se está capturando. El WAV se escribe mientras se graba: si el programa muere, se pierde a lo sumo un cuarto de segundo. Una grabación terminada queda anotada como propia. Con `--mic` y `--sistema` no sigue a los predeterminados: usa esos dos y los reabre si vuelven. Una interrumpida se recupera con `--etapa recuperar --reunion <carpeta nueva> <grabacion.wav>`.

Sus pruebas (`captura-aislada`) levantan un PipeWire privado, sin micrófono, parlantes ni red; necesitan `bwrap`, `pipewire`, `wireplumber` y `pactl`, y donde no se puede aislar se saltean.

## Importar audio

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa ingesta --reunion <carpeta> parte1.m4a parte2.wav
```

Deja en la carpeta `audio.wav` (16 kHz, mono, PCM16, con las partes en el orden dado), una copia de cada original y `ingesta.json`. No modifica los originales. Si falla, no queda nada a medias. No necesita pantalla.

## Separar voces

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa voces --reunion <carpeta con audio.wav>
```

Deja `diarization.json` y `diarization.meta.json`; si falla, `diarization.error.json`, sin tocar un resultado anterior. Usa la GPU y, si no puede, avisa por qué y repite en CPU (bastante más lento: en el experimento E1, de 17 a 20 s por minuto de audio contra 1 o menos). Con `--dispositivo cpu` o `cuda` se fija; pidiendo `cuda` no pasa a CPU. `Ctrl+C` corta. No permite fijar la cantidad de voces.

Por ahora solo Linux. Los motores se instalan con [`--etapa instalar`](#instalar-los-motores-y-modelos) en `~/.local/share/taqui/motores/` (otra carpeta: `--motores` o `TAQUI_MOTORES`):

```text
speakrs-0.8.1/
├── speakrs      # el de la publicación v0.8.1 de https://github.com/avencera/speakrs
└── modelos/     # los 10 archivos de avencera/speakrs-models, revisión 67f963b6a1d94fcd4678948237b3cc8bd69bf1d8 (CC BY 4.0)
```

Cuáles son y su SHA-256: [fijados.inc](src/motores/fijados.inc). `taqui` los verifica antes de cada corrida y siempre le pasa la carpeta de modelos a speakrs, así que no descarga nada.

## Transcribir

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa transcribir --reunion <carpeta con audio.wav>
```

Deja `asr.json`, en castellano, con el modelo `medium` de Whisper y marcas por palabra; si falla, no toca nada. Usa la primera placa de video dedicada que Vulkan vea; si no hay, si tiene menos de 2300 MiB libres o si falla, avisa y usa la CPU. Con `--dispositivo cpu` o `gpu` se fija; pidiendo `gpu` no pasa a CPU. Muestra el avance en porcentaje. `Ctrl+C` corta al instante, libera la placa y no toca un resultado anterior.

Por ahora solo Linux. El modelo (1,5 GB) lo pone [`--etapa instalar`](#instalar-los-motores-y-modelos) en la carpeta de motores:

```text
whisper-1.9.6/
└── ggml-medium.bin   # de https://huggingface.co/ggerganov/whisper.cpp, revisión 5359861c739e955e79d9a303bcbc70fb988958b1
```

`taqui` verifica su SHA-256 ([whisper.cpp](src/motores/whisper.cpp)) antes de cada corrida; eso suma unos segundos.

## Instalar los motores y modelos

```bash
taqui --etapa instalar                      # los baja
taqui --etapa instalar --desde <carpeta>    # o los trae de una carpeta, sin red
```

Se hace una vez y es lo único que usa internet: después `taqui` funciona sin red (medido con la red cortada, ver abajo). Pone en la carpeta de motores speakrs (21 MB, de GitHub), sus 10 modelos (33 MB) y el modelo `medium` de Whisper (1,5 GB), los dos de Hugging Face, en revisiones fijas. Hace falta `curl` y `tar`, que casi toda instalación de Linux ya trae.

- **Nada se usa sin verificar.** Cada archivo se baja a un `.parte`, se le calcula el SHA-256 y recién si coincide con el de [fijados.inc](src/motores/fijados.inc) o [whisper.cpp](src/motores/whisper.cpp) toma su nombre final. Si no coincide se borra y el comando falla diciendo cuál. Uno ya puesto pero alterado se reemplaza; los que están bien no se vuelven a bajar.
- **Si se corta, sigue.** Lo bajado queda como `.parte` y la próxima vez retoma desde ahí (o empieza de cero si el servidor no lo permite). `Ctrl+C` corta.
- **`--desde <carpeta>`** sirve con los archivos sueltos, con la misma disposición que la carpeta de motores o con el `.tar.gz` de speakrs tal como se publica. Para llevarlos a una máquina sin red, copiar la carpeta de motores de otra instalación.
- Solo se baja por `https`. Para no tener que esperar a procesar y ver recién ahí que falta algo, `--etapa procesar` revisa que estén antes de importar el audio, y la ventana lo avisa si no están.

## Identificar las voces

Sobre una carpeta que ya tenga `audio.wav`, `asr.json` y `diarization.json`:

```bash
../../taqui-build/desarrollo/src/app/taqui --etapa fragmentos --reunion <carpeta> --salida <otra carpeta>
../../taqui-build/desarrollo/src/app/taqui --etapa nombres --reunion <carpeta> SPEAKER_00=Ana SPEAKER_01="Luis Pérez"
```

El primero escribe fuera de la reunión un WAV por voz, para escucharlo, y muestra su texto; `--cual 2` pide el siguiente. El segundo publica `transcription.json`, su meta y `speakers.json`; `--sin-nombres` publica sin ellos. En una reunión procesada, deja los nombres anotados para que volver a procesarla no los borre.

## Hook antes de subir

Se activa una vez por copia del repo:

```bash
git config core.hooksPath nativo/hooks
```

Corre las pruebas solo si lo que se sube toca `nativo/`, el flujo de CI o la muestra del oráculo. Prueba la carpeta de trabajo tal como está.

## Oráculo

Compara lo que produce el núcleo nuevo, a partir de los `asr.json` y `diarization.json` congelados, contra las 74 transcripciones de la app en Python. La duración de cada audio sale del manifiesto de la muestra: no hacen falta los audios.

```bash
cmake --workflow --preset desarrollo                # incluye el oráculo
ctest --preset desarrollo -R '^oraculo$' -V         # para ver el detalle
```

Hoy da **74 de 74**. Están anotadas en [identicas.txt](pruebas/oraculo/identicas.txt) y la prueba falla si alguna deja de salir idéntica. `oraculo-control` verifica el comparador usando las congeladas como si fueran la salida nueva: tiene que dar 74 de 74.

## Carpetas

| Carpeta | Qué va |
|---|---|
| `src/nucleo` | Contratos, tiempos, asociación, fragmentos y nombres. Sin Qt ni entrada o salida de audio |
| `src/audio` | WAV, huellas e importación. Sin Qt |
| `src/motores` | Los motores de terceros, cada uno detrás de su propia cara: speakrs, whisper.cpp y el posproceso de palabras. Sin Qt |
| `licencias` | Avisos del código portado o compilado de terceros |
| `src/flujo` | Qué reuniones hay, cómo se lee una transcripción y lo que se hace con una carpeta. Sin Qt |
| `src/app` | Lo que conecta la ventana con `flujo` |
| `qml` | Tema, componentes y pantallas |
| `pruebas/unidad` | Pruebas con Catch2 |
| `pruebas/qml` | La ventana con Qt Quick Test, sin pantalla |
| `pruebas/captura` | Grabar de verdad, contra un PipeWire privado |
| `pruebas/datos` | Reuniones inventadas para las pruebas |
| `pruebas/oraculo` | El comparador contra las transcripciones congeladas |
| `pruebas/hook` | Pruebas del hook |
| `herramientas` | Scripts que generan código |

## Tabla Unicode

`src/nucleo/tabla_alfanumericos.inc` dice qué caracteres son letras o números y `tabla_casefold.inc` cómo se comparan sin distinguir mayúsculas, igual que Python 3.12. No se editan a mano: se regeneran con `python3.12 herramientas/generar_tabla_unicode.py`.

La carpeta `motores` del [plan](../docs/refactor-nativo/PLAN.md) se crea cuando tenga código. Dentro de `nativo/` no usar carpetas llamadas `build`, `dist`, `data` ni `resultados`: `.gitignore` las excluye.
