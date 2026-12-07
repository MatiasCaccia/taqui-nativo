#!/usr/bin/env bash
# Prueba que el AppImage abre en ESTA máquina (pensada para un contenedor limpio): sin FUSE, sin pantalla y sin red.
#   probar.sh <Taqui-x86_64.AppImage>
# Con ffmpeg instalado también importa un audio, lo que comprueba que el programa del sistema anda desde adentro.
set -uo pipefail
appimage="$(realpath "${1:?falta el AppImage}")"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
mkdir -m 700 "$t/rt" "$t/casa"
export HOME="$t/casa" XDG_RUNTIME_DIR="$t/rt" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
fallas=0
falla() { echo "FALLA: $*"; fallas=$((fallas + 1)); }
ok() { echo "ok: $*"; }
fatal='Could not find the Qt platform plugin|Could not load the Qt platform plugin|is not installed|cannot open shared object|error while loading|version `[A-Z_0-9.]*'"'"' not found|Cannot create|ReferenceError|TypeError'

echo "== $(. /etc/os-release && echo "$PRETTY_NAME"), glibc $(ldd --version | head -1 | sed 's/.* //')"

# 0. Se abre el archivo (sin FUSE: en un contenedor no hay) y de ahí en más se corre su AppRun.
(cd "$t" && "$appimage" --appimage-extract > /dev/null 2>&1) && [ -x "$t/squashfs-root/AppRun" ] || { echo "FALLA: no se pudo abrir el AppImage"; exit 1; }
appimage="$t/squashfs-root/AppRun"; ok "el AppImage se abre ($(du -sm "$t/squashfs-root" | cut -f1) MiB)"

# 1. Muestra la ayuda: arranca Qt, carga la plataforma y sale.
salida="$("$appimage" --help 2>&1)"; rc=$?
if [ "$rc" = 0 ] && grep -qi 'reuniones' <<<"$salida"; then ok "--help"; else falla "--help (código $rc): $salida"; fi

# 2. La ventana queda abierta: si faltara un complemento o un módulo de QML se cierra o avisa.
timeout 8 "$appimage" --reuniones "$t/reuniones" > "$t/ventana.log" 2>&1; rc=$?
if [ "$rc" = 124 ] && ! grep -Eq "$fatal" "$t/ventana.log"; then ok "la ventana sigue abierta a los 8 s"
else falla "la ventana (código $rc, esperado 124 por el tiempo)"; head -30 "$t/ventana.log"; fi

# 2b. Lo mismo en una sesión X11 (con Xvfb), que es lo que usa Qt si no hay Wayland. Qt 6.5 o posterior pide libxcb-cursor.
if command -v xvfb-run > /dev/null; then
  QT_QPA_PLATFORM=xcb timeout 8 xvfb-run -a "$appimage" --reuniones "$t/reuniones" > "$t/x11.log" 2>&1; rc=$?
  if [ "$rc" = 124 ] && ! grep -Eq "$fatal" "$t/x11.log"; then ok "la ventana abre en X11"
  else falla "la ventana en X11 (código $rc)"; head -30 "$t/x11.log"; fi
else echo "sin xvfb-run en esta máquina: no se prueba X11"; fi

# 3. Una etapa sin ventana.
# Sin servidor de sonido en el contenedor termina con error, pero con su propio aviso: eso prueba que el programa corre.
"$appimage" --etapa dispositivos > "$t/etapa.log" 2>&1; rc=$?
if [ "$rc" = 0 ] || grep -q 'servidor de sonido' "$t/etapa.log"; then ok "--etapa dispositivos"; else falla "--etapa dispositivos (código $rc)"; cat "$t/etapa.log"; fi

# 3b. Los motores faltan: procesar lo dice antes de tocar nada e instalar no inventa lo que no hay. Sin red ni ffmpeg.
mkdir -p "$t/vacio"
"$appimage" --etapa procesar --reunion "$t/sin-motores" --motores "$t/vacio" "$t/audio-que-no-importa.wav" > "$t/motores.log" 2>&1; rc=$?
if [ "$rc" = 1 ] && grep -q -- '--etapa instalar' "$t/motores.log" && [ ! -e "$t/sin-motores" ]; then ok "procesar sin motores avisa cómo instalarlos"
else falla "procesar sin motores (código $rc)"; cat "$t/motores.log"; fi
"$appimage" --etapa instalar --desde "$t/vacio" --motores "$t/destino" > "$t/instalar.log" 2>&1; rc=$?
if [ "$rc" = 1 ] && grep -q 'No está' "$t/instalar.log"; then ok "--etapa instalar con una carpeta sin los archivos"
else falla "--etapa instalar (código $rc)"; cat "$t/instalar.log"; fi

# 4. Importar un audio con el ffmpeg del sistema, lanzado desde el AppImage.
if command -v ffmpeg > /dev/null; then
  ffmpeg -nostdin -loglevel error -f lavfi -i sine=frequency=440:duration=2 "$t/tono.m4a"
  if "$appimage" --etapa ingesta --reunion "$t/r" "$t/tono.m4a" > "$t/ingesta.log" 2>&1 && [ -s "$t/r/audio.wav" ]; then ok "importar audio con ffmpeg del sistema"
  else falla "importar audio"; cat "$t/ingesta.log"; ls -R "$t/r" 2>&1 | head; fi
else echo "sin ffmpeg en esta máquina: no se prueba importar"; fi

# Si algo falló, qué bibliotecas no encuentra el sistema.
if [ "$fallas" != 0 ]; then
  echo "== bibliotecas que faltan:"; find "$t/squashfs-root/usr" -type f \( -name 'taqui' -o -name '*.so*' \) -print0 2>/dev/null \
    | xargs -0 -n1 env LD_LIBRARY_PATH="$t/squashfs-root/usr/lib" ldd 2>/dev/null | grep 'not found' | sort | uniq -c | sort -rn | head -30
fi
exit $((fallas != 0))
