#!/usr/bin/env bash
# Arma el AppImage de Taquí a partir de un `taqui` ya compilado contra el Qt oficial.
#   QMAKE=<qmake6 del Qt que se usó para compilar>  armar.sh <carpeta de compilación> <carpeta de salida>
# La salida queda en <salida>/Taqui-<versión>-x86_64.AppImage y su .sha256. Los modelos y los motores no van adentro.
set -euo pipefail
aqui="$(cd "$(dirname "$0")" && pwd)"
nativo="$(cd "$aqui/../.." && pwd)"
compilacion="$(realpath "${1:?falta la carpeta de compilación}")"
salida="$(mkdir -p "${2:?falta la carpeta de salida}" && realpath "$2")"
: "${QMAKE:?falta QMAKE (el qmake6 del Qt con que se compiló)}"
version="$(sed -n 's/^project(taqui VERSION \([0-9.]*\).*/\1/p' "$nativo/CMakeLists.txt")"
taqui="$compilacion/src/app/taqui"
[ -x "$taqui" ] || { echo "No está $taqui: compilá primero el objetivo taqui" >&2; exit 2; }

trabajo="$salida/trabajo"; rm -rf "$trabajo"; mkdir -p "$trabajo/herramientas" "$trabajo/bin"
qt_plugins="$("$QMAKE" -query QT_INSTALL_PLUGINS)"
qt_libs="$("$QMAKE" -query QT_INSTALL_LIBS)"

# 1. Las herramientas, con su SHA-256. Se descomprimen sin FUSE (valen en un contenedor).
cd "$trabajo/herramientas"
while IFS=$'\t' read -r nombre archivo url sha; do
  case "$nombre" in '#'*|'') continue;; esac
  # Si ya está bajada una copia (HERRAMIENTAS=<carpeta>) y su SHA-256 coincide, no se vuelve a bajar.
  if [ -n "${HERRAMIENTAS:-}" ] && [ -f "$HERRAMIENTAS/$archivo" ] && echo "$sha  $HERRAMIENTAS/$archivo" | sha256sum -c --quiet - 2>/dev/null; then
    cp "$HERRAMIENTAS/$archivo" "$archivo"
  else
    curl -fsSL --retry 3 -o "$archivo" "$url"
    echo "$sha  $archivo" | sha256sum -c --quiet - || { echo "SHA-256 distinto en $archivo: no se usa" >&2; exit 3; }
    [ -z "${HERRAMIENTAS:-}" ] || { mkdir -p "$HERRAMIENTAS" && cp "$archivo" "$HERRAMIENTAS/$archivo"; }
  fi
  chmod +x "$archivo"
done < "$aqui/herramientas.tsv"
for f in linuxdeploy-x86_64 linuxdeploy-plugin-qt-x86_64 appimagetool-x86_64; do
  mkdir "$f"; (cd "$f" && "../$f.AppImage" --appimage-extract > /dev/null && mv squashfs-root/* . )
done

# 2. El patchelf 0.15 que trae linuxdeploy daña bibliotecas modernas (mueve .init y no actualiza DT_INIT, ticket 07).
#    Se lo reemplaza por el del sistema, que tiene que ser 0.18 o posterior; más abajo se verifica el resultado.
sistema_patchelf="$(command -v patchelf)" || { echo "Falta patchelf 0.18 o posterior en el sistema" >&2; exit 4; }
version_patchelf="$("$sistema_patchelf" --version | awk '{print $2}')"
[ "$(printf '%s\n0.18\n' "$version_patchelf" | sort -V | head -1)" = 0.18 ] \
  || { echo "patchelf demasiado viejo: $version_patchelf" >&2; exit 4; }
for dir in linuxdeploy-x86_64 linuxdeploy-plugin-qt-x86_64; do  # el complemento de Qt trae el suyo
  while IFS= read -r viejo; do cp "$sistema_patchelf" "$viejo"; done < <(find "$dir" -name patchelf -type f)
done

# 3. El complemento de Qt, con el nombre que linuxdeploy busca.
printf '#!/bin/sh\nexec "%s/herramientas/linuxdeploy-plugin-qt-x86_64/AppRun" "$@"\n' "$trabajo" > "$trabajo/bin/linuxdeploy-plugin-qt"
chmod +x "$trabajo/bin/linuxdeploy-plugin-qt"
# Que no se haya compilado para la CPU de quien lo armó (ggml lo hace por defecto): sin AVX-512 en el código.
if objdump -d "$taqui" | grep -q '%zmm'; then
  echo "taqui usa instrucciones AVX-512: compilar con -DGGML_NATIVE=OFF para que corra en cualquier CPU con AVX2" >&2; exit 6
fi
# El ejecutable va sin símbolos de depuración (el strip de linuxdeploy es viejo y se lo salta: NO_STRIP).
mkdir "$trabajo/entrada"; cp "$taqui" "$trabajo/entrada/taqui"; strip --strip-unneeded "$trabajo/entrada/taqui"
export PATH="$trabajo/bin:$PATH" LD_LIBRARY_PATH="$qt_libs" QMAKE NO_STRIP=1
linuxdeploy="$trabajo/herramientas/linuxdeploy-x86_64/AppRun"

# Wayland: según la versión de Qt el complemento es uno (libqwayland.so) o varios (libqwayland-egl.so, -generic.so, ...).
wayland="$(cd "$qt_plugins/platforms" && ls libqwayland*.so | paste -sd';')"
[ -n "$wayland" ] || { echo "Este Qt no trae el complemento de Wayland" >&2; exit 6; }

# 4. El AppDir: ejecutable, bibliotecas, complementos y QML. Wayland y el tema del portal van explícitos.
QML_SOURCES_PATHS="$nativo/qml" EXTRA_PLATFORM_PLUGINS="$wayland;libqoffscreen.so" EXTRA_QT_MODULES="waylandclient" \
"$linuxdeploy" --appdir "$trabajo/AppDir" --plugin qt --executable "$trabajo/entrada/taqui" \
  --desktop-file "$aqui/taqui.desktop" --icon-file "$aqui/taqui.svg" > "$trabajo/linuxdeploy.log" 2>&1 \
  || { tail -30 "$trabajo/linuxdeploy.log" >&2; exit 5; }

destino="$trabajo/AppDir/usr/plugins"
agregar() {  # <carpeta de complementos> <archivo>: lo copia si el complemento de Qt no lo trajo
  [ -e "$destino/$1/$2" ] && return 0
  mkdir -p "$destino/$1"; cp "$qt_plugins/$1/$2" "$destino/$1/"
  "$linuxdeploy" --appdir "$trabajo/AppDir" --deploy-deps-only="$destino/$1" >> "$trabajo/linuxdeploy.log" 2>&1
}
agregar platformthemes libqxdgdesktopportal.so
for f in libqt-plugin-wayland-egl.so libvulkan-server.so; do
  [ -e "$qt_plugins/wayland-graphics-integration-client/$f" ] && agregar wayland-graphics-integration-client "$f"
done

# 5. Avisos y licencias: Qt va enlazado dinámicamente y se puede reemplazar (README, «Instalar»).
doc="$trabajo/AppDir/usr/share/doc/taqui"; mkdir -p "$doc"
cp "$nativo"/licencias/*.txt "$doc/"

# 6. Verificaciones: lo que tiene que estar y que patchelf no haya dañado nada.
for f in platforms/libqxcb.so platforms/libqoffscreen.so platformthemes/libqxdgdesktopportal.so; do
  [ -e "$destino/$f" ] || { echo "Falta $f en el AppImage" >&2; exit 6; }
done
ls "$destino"/platforms/libqwayland*.so > /dev/null || { echo "Falta el complemento de Wayland en el AppImage" >&2; exit 6; }
# Sin el tema de GTK: arrastraría GTK 3 entero y el tema sale del portal.
! ls "$trabajo"/AppDir/usr/lib/libgtk-3* > /dev/null 2>&1 || { echo "El AppImage trae GTK 3: sobra" >&2; exit 6; }
python3 -I "$aqui/revisar-elf.py" "$trabajo/AppDir"
tamano_appdir="$(du -sm "$trabajo/AppDir" | cut -f1)"
(cd "$trabajo/AppDir" && find usr -name '*.so*' -type f | sort) > "$salida/bibliotecas.txt"

# 7. El archivo.
nombre="Taqui-$version-x86_64.AppImage"
env ARCH=x86_64 VERSION="$version" "$trabajo/herramientas/appimagetool-x86_64/AppRun" --no-appstream \
    --runtime-file "$trabajo/herramientas/runtime-x86_64" "$trabajo/AppDir" "$salida/$nombre" > "$trabajo/appimagetool.log" 2>&1 \
    || { tail -30 "$trabajo/appimagetool.log" >&2; exit 7; }
(cd "$salida" && sha256sum "$nombre" > "$nombre.sha256")
echo "AppImage: $salida/$nombre"
echo "Tamaño: $(stat -c %s "$salida/$nombre") bytes; AppDir: $tamano_appdir MiB"
cat "$salida/$nombre.sha256"
