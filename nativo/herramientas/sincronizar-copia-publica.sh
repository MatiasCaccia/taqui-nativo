#!/usr/bin/env bash
# Pone en la copia pública (un repo aparte, sin historial) lo mismo que hay aquí en nativo/ y en el CI de la app.
# No toca su .git ni su README. No hace commit: se mira con `git status` y se sube a mano.
#   sincronizar-copia-publica.sh <carpeta de la copia>
set -euo pipefail
destino="$(realpath "${1:?falta la carpeta de la copia}")"
raiz="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
[ -d "$destino/.git" ] || { echo "No es un repositorio git: $destino" >&2; exit 1; }
git -C "$raiz" diff --quiet HEAD -- nativo .github/workflows/nativo.yml || { echo "Hay cambios sin commitear en nativo/: se copia lo que está commiteado." >&2; }
rm -rf "$destino/nativo"
git -C "$raiz" archive HEAD nativo .github/workflows/nativo.yml | tar -x -C "$destino"
git -C "$destino" status --short | head -40
