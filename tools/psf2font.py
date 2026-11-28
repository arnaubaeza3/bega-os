#!/usr/bin/env python3
"""Convierte una fuente PSF (consola de Linux) en un array C para Bega.
Admite cualquier ancho (filas de 1 o 2 bytes) y cualquier rango de
caracteres Latin-1 (para tener ñ, á, é, ¿, ¡...).
Uso: psf2font.py fuente.psf.gz NOMBRE PRIMER ULTIMO TIPO_BYTE"""
import gzip, sys

path, name, first, last = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
u8 = sys.argv[5] if len(sys.argv) > 5 else "unsigned char"
d = gzip.open(path).read()
if d[:2] == b"\x36\x04":                       # PSF1 (8 de ancho)
    mode, h = d[2], d[3]; w = 8; n = 512 if mode & 1 else 256; off = 4
    gsize = h; has_tab = mode & 2
else:                                          # PSF2
    import struct
    _, ver, off, flags, n, gsize, h, w = struct.unpack("<IIIIIIII", d[:32])
    has_tab = flags & 1
glyphs = d[off:off + n * gsize]
cmap = {}
if has_tab:
    tab, g, i = d[off + n * gsize:], 0, 0
    if d[:2] == b"\x36\x04":
        while g < n and i + 1 < len(tab):
            cp = tab[i] | tab[i + 1] << 8; i += 2
            if cp == 0xFFFF: g += 1
            elif cp != 0xFFFE: cmap.setdefault(cp, g)
    else:                                      # UTF-8, 0xFF separa glifos
        cur = bytearray()
        for b in tab:
            if b == 0xFF:
                for ch in bytes(cur).decode("utf-8", "ignore"):
                    cmap.setdefault(ord(ch), g)
                cur = bytearray(); g += 1
            elif b == 0xFE: pass
            else: cur.append(b)
else:
    cmap = {c: c for c in range(n)}
bpr = (w + 7) // 8
print(f"// Generado por tools/psf2font.py (Terminus, licencia SIL OFL)")
print(f"// {name}: {w}x{h}, caracteres {first}..{last}")
print(f"const {u8} {name}_data[{last - first + 1}][{bpr * h}] = {{")
for c in range(first, last + 1):
    g = cmap.get(c, cmap.get(ord("?"), 0))
    rows = glyphs[g * gsize:g * gsize + bpr * h]
    print("    {" + ",".join(str(x) for x in rows) + "},")
print("};")
print(f"// ancho={w} alto={h} bytes_por_fila={bpr} primero={first}")
