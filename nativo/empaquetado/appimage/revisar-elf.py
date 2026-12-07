"""Falla si en alguna biblioteca empaquetada DT_INIT no apunta a la sección .init (daño de patchelf)."""
import pathlib, re, subprocess, sys
malas, total = [], 0
for f in pathlib.Path(sys.argv[1]).rglob("*"):
    if f.is_symlink() or not f.is_file() or f.open("rb").read(4) != b"\x7fELF":
        continue
    s = subprocess.run(["readelf", "-W", "-S", "-d", str(f)], capture_output=True, text=True, env={"LC_ALL": "C"}).stdout
    init = re.search(r"\(INIT\)\s+0x([0-9a-f]+)", s)
    if not init:
        continue
    total += 1
    sec = re.search(r"\] \.init\s+PROGBITS\s+([0-9a-f]+)", s)
    if not sec or int(sec[1], 16) != int(init[1], 16):
        malas.append(f.name)
print(f"{total} archivos con DT_INIT; dañados: {len(malas)} {sorted(malas)[:12]}")
sys.exit(bool(malas))
