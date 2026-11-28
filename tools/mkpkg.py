#!/usr/bin/env python3
# Bega OS — empaqueta los programas de usuario en un .pkg. Creado por Arnau.
# Uso: mkpkg.py salida.pkg prog1.elf prog2.elf ...
import os, struct, sys
out, files = sys.argv[1], sys.argv[2:]
n = len(files)
pos = 16 + 32 * n
entries, blobs = [], []
for f in files:
    name = os.path.basename(f).rsplit('.', 1)[0].encode()
    assert len(name) < 24, name
    pos = (pos + 15) & ~15
    data = open(f, 'rb').read()
    entries.append(struct.pack('<24sII', name, pos, len(data)))
    blobs.append((pos, data))
    pos += len(data)
buf = bytearray(pos)
buf[0:16] = b'BEGAPKG1' + struct.pack('<II', n, 0)
buf[16:16 + 32 * n] = b''.join(entries)
for off, data in blobs: buf[off:off + len(data)] = data
open(out, 'wb').write(buf)
