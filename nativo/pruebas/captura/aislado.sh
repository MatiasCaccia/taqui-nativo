#!/usr/bin/env bash
# Corre un programa contra un PipeWire privado: sin /dev/snd, sin red y sin el audio real. Solo salidas nulas.
# Sale con 77 (prueba salteada) si no están las herramientas o no se puede aislar.
# Uso: aislado.sh <programa> [argumentos…]
set -euo pipefail
for p in bwrap dbus-run-session pipewire wireplumber pipewire-pulse pactl; do
  command -v "$p" > /dev/null || { echo "falta $p: no se prueba la captura"; exit 77; }
done
bwrap --unshare-all --ro-bind / / true 2> /dev/null || { echo "no se puede aislar: no se prueba la captura"; exit 77; }
aqui="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
programa="$(readlink -f "$1")"; shift
exec bwrap --unshare-all --die-with-parent --new-session --clearenv \
  --ro-bind /usr /usr --symlink usr/lib64 /lib64 --symlink usr/lib /lib --symlink usr/bin /bin --symlink usr/sbin /sbin \
  --ro-bind /etc /etc --proc /proc --dev /dev --tmpfs /tmp --perms 0700 --dir /tmp/rt --tmpfs /run \
  --ro-bind "$aqui" "$aqui" --ro-bind "$(dirname "$programa")" "$(dirname "$programa")" \
  --setenv HOME /tmp/home --setenv XDG_RUNTIME_DIR /tmp/rt --setenv XDG_CONFIG_HOME /tmp/home/.config \
  --setenv LANG C.UTF-8 --setenv PATH /usr/bin --chdir /tmp dbus-run-session -- bash "$aqui/dentro.sh" "$programa" "$@"
