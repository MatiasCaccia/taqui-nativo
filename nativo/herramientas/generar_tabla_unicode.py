"""Genera dos tablas de src/nucleo: los rangos para los que `str.isalnum` de Python es verdadero y lo que cambia
`str.casefold`.

La app en Python usa Python 3.12 (Unicode 15.0.0): correr con esa versión para conservar la paridad.
Uso, desde la carpeta nativo/:  python3.12 herramientas/generar_tabla_unicode.py
"""
import sys
import unicodedata
from pathlib import Path

assert sys.version_info[:2] == (3, 12), f"hace falta Python 3.12, no {sys.version.split()[0]}"
rangos = []
for c in range(sys.maxunicode + 1):
    if chr(c).isalnum():
        if rangos and rangos[-1][1] == c - 1:
            rangos[-1][1] = c
        else:
            rangos.append([c, c])
pares = [f"{{0x{a:X}, 0x{b:X}}}," for a, b in rangos]
lineas = [f"// Generado por herramientas/generar_tabla_unicode.py (Unicode {unicodedata.unidata_version}). No editar."]
lineas += ["    " + " ".join(pares[i:i + 6]) for i in range(0, len(pares), 6)]
Path("src/nucleo/tabla_alfanumericos.inc").write_text("\n".join(lineas) + "\n", encoding="utf-8", newline="\n")
print(len(rangos), "rangos")

# La segunda tabla: lo que `str.casefold` cambia, para comparar nombres sin distinguir mayúsculas.
cambios = []
for c in range(sys.maxunicode + 1):
    plegado = chr(c).casefold()
    if plegado != chr(c):
        puntos = [ord(x) for x in plegado] + [0] * (3 - len(plegado))
        cambios.append(f"{{0x{c:X}, {{0x{puntos[0]:X}, 0x{puntos[1]:X}, 0x{puntos[2]:X}}}}},")
lineas = [f"// Generado por herramientas/generar_tabla_unicode.py (Unicode {unicodedata.unidata_version}). No editar."]
lineas += ["    " + " ".join(cambios[i:i + 4]) for i in range(0, len(cambios), 4)]
Path("src/nucleo/tabla_casefold.inc").write_text("\n".join(lineas) + "\n", encoding="utf-8", newline="\n")
print(len(cambios), "cambios de casefold")
