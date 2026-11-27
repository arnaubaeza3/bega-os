#!/usr/bin/env python3
"""Convierte una fuente de consola PSF1 (Linux) en un array C con los
caracteres ASCII imprimibles (32..126), 8x16 píxeles, 1 bit por píxel.
Uso: psf2c.py fuente.psf.gz > kernel/font.c"""
import gzip, sys

data = gzip.open(sys.argv[1]).read()
assert data[0:2] == b"\x36\x04", "solo PSF1"
mode, height = data[2], data[3]
nglyphs = 512 if mode & 1 else 256
glyphs = data[4:4 + nglyphs * height]

# La tabla unicode dice qué carácter representa cada glifo
cmap = {}
if mode & 2:
    tab, g, i = data[4 + nglyphs * height:], 0, 0
    while g < nglyphs and i + 1 < len(tab):
        cp = tab[i] | tab[i + 1] << 8
        i += 2
        if cp == 0xFFFF:
            g += 1
        elif cp != 0xFFFE:
            cmap.setdefault(cp, g)
else:
    cmap = {c: c for c in range(nglyphs)}

print("// Generado por tools/psf2c.py a partir de Terminus (licencia SIL OFL)")
print("#include \"bega.h\"\n")
print("const u8 bega_font[95][16] = {")
for c in range(32, 127):
    g = cmap.get(c, cmap.get(ord("?"), 0))
    row = glyphs[g * height:(g + 1) * height]
    print("    {" + ",".join(f"0x{b:02x}" for b in row) + f"}}, // '{chr(c)}'"
          .replace("'\\'", "'\\\\'"))
print("};")
