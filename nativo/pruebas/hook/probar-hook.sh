#!/bin/sh
# Prueba el hook de pre-push como lo usa git: en un repo temporal, pasándole por la entrada lo que se va a subir.
# Uso: probar-hook.sh <ruta al hook>
set -eu
hook=$1

# Sin la configuración ni el entorno de git de quien corre la prueba (también corre desde un hook).
unset $(git rev-parse --local-env-vars)
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=prueba GIT_AUTHOR_EMAIL=prueba@ejemplo.invalid
export GIT_COMMITTER_NAME=prueba GIT_COMMITTER_EMAIL=prueba@ejemplo.invalid

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
git init -q -b main .
mkdir nativo docs
echo 1 > nativo/a
echo 1 > docs/a
git add . && git commit -qm base
git update-ref refs/remotes/origin/main HEAD
cero=0000000000000000000000000000000000000000
fallas=0

cambiar() { # rama archivo
    git switch -qc "$1" main
    mkdir -p "$(dirname "$2")"
    echo "$1" >> "$2"
    git add . && git commit -qm "$1"
}

caso() { # nombre, esperado (corre|no-corre), código de las pruebas, código esperado, línea de entrada
    rm -f corrio
    codigo=0
    printf '%s\n' "$5" | TAQUI_PRUEBAS="touch '$tmp/corrio'; exit $3" sh "$hook" origin url >salida 2>&1 || codigo=$?
    if [ -e corrio ]; then paso=corre; else paso=no-corre; fi
    if [ "$paso" != "$2" ] || [ "$codigo" != "$4" ]; then
        echo "FALLA: $1 (pruebas: $paso, se esperaba $2; código $codigo, se esperaba $4)"
        cat salida
        fallas=1
    fi
}

subir() { # rama, sha remoto
    echo "refs/heads/$1 $(git rev-parse "$1") refs/heads/$1 $2"
}

cambiar solo-docs docs/a
cambiar codigo nativo/a
cambiar ci .github/workflows/nativo.yml
cambiar muestra evaluacion/modular/muestra.manifest.json

caso "rama nueva que solo toca documentos" no-corre 0 0 "$(subir solo-docs $cero)"
caso "rama nueva que toca el código nativo" corre 0 0 "$(subir codigo $cero)"
caso "cambio en el flujo de CI" corre 0 0 "$(subir ci $cero)"
caso "cambio en la muestra del oráculo" corre 0 0 "$(subir muestra $cero)"
caso "si las pruebas fallan, no se sube" corre 1 1 "$(subir codigo $cero)"
caso "rama ya subida: cuenta solo lo nuevo" no-corre 0 0 "$(subir codigo "$(git rev-parse codigo)")"
caso "rama ya subida con código nuevo" corre 0 0 "$(subir codigo "$(git rev-parse main)")"
caso "borrar una rama remota" no-corre 0 0 "(delete) $cero refs/heads/codigo $(git rev-parse codigo)"
caso "el remoto tiene un commit que acá no está" corre 0 0 "$(subir solo-docs 1111111111111111111111111111111111111111)"
caso "varias referencias a la vez" corre 0 0 "$(subir solo-docs $cero)
$(subir codigo $cero)"

git update-ref -d refs/remotes/origin/main
caso "sin referencia contra qué comparar, corre por las dudas" corre 0 0 "$(subir solo-docs $cero)"

exit $fallas
