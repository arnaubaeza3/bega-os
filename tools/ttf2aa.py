#!/usr/bin/env python3
# Bega OS — convierte fuentes TrueType/OpenType en letras con antialiasing
# para la interfaz. Creado por Arnau.
#
# Cada letra se guarda como un mapa de opacidad (0..255 por píxel) y sus
# medidas: avance, desplazamiento y tamaño. Así Bega dibuja texto suave y
# proporcional sin necesitar un motor de fuentes dentro del sistema.
#
# Uso: ttf2aa.py salida.c  NOMBRE:fichero:tamaño_px:alto_linea[:caracteres] ...
import sys
from PIL import Image, ImageDraw, ImageFont

out = [ "// Generado por tools/ttf2aa.py — no editar a mano.",
        "// Fuentes: Inter (SIL Open Font License 1.1, rsms.me/inter) y DejaVu Sans Mono (licencia libre).",
        '#include "ui.h"', "" ]

for spec in sys.argv[2:]:
    parts = spec.split(":", 4)            # los caracteres (5º campo) pueden incluir ":"
    name, path, px, line = parts[0], parts[1], int(parts[2]), int(parts[3])
    chars = parts[4] if len(parts) > 4 else None
    f = ImageFont.truetype(path, px)
    asc, desc = f.getmetrics()
    base = (line - (asc + desc)) // 2 + asc               # línea base dentro de la caja
    data, glyphs = bytearray(), []
    for cp in range(32, 256):
        ch = chr(cp)
        if (chars and ch not in chars) or (0x7F <= cp < 0xA0):
            glyphs.append((0, 0, 0, 0, 0, 0)); continue
        adv = round(f.getlength(ch))
        bbox = f.getbbox(ch, anchor="ls")                 # respecto a la línea base
        if bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
            glyphs.append((adv, 0, 0, 0, 0, 0)); continue
        x0, y0, x1, y1 = bbox
        w, h = x1 - x0, y1 - y0
        im = Image.new("L", (w, h), 0)
        ImageDraw.Draw(im).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
        glyphs.append((adv, x0, base + y0, w, h, len(data)))
        data += im.tobytes()
    out.append(f"static const u8 {name}_a[{max(len(data),1)}] = {{")
    for i in range(0, len(data), 32):
        out.append("    " + ",".join(str(b) for b in data[i:i + 32]) + ",")
    out.append("};")
    out.append(f"static const struct glyph {name}_g[224] = {{")
    for g in glyphs:
        out.append("    {%d,%d,%d,%d,%d,%d}," % g)
    out.append("};")
    out.append(f"const struct font {name} = {{ {line}, {name}_g, {name}_a }};")
    out.append("")
open(sys.argv[1], "w").write("\n".join(out) + "\n")
