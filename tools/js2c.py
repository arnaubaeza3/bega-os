#!/usr/bin/env python3
# Convierte un archivo .js en un array de C (para meter el DOM de Bega Web dentro del programa).
import sys
src, dst, name = sys.argv[1], sys.argv[2], sys.argv[3]
data = open(src, 'rb').read()
with open(dst, 'w') as f:
    f.write('// Generado por tools/js2c.py desde %s: no editar a mano.\n' % src)
    f.write('static const char %s[] = {\n' % name)
    for i in range(0, len(data), 24):
        f.write(''.join('%d,' % b for b in data[i:i+24]) + '\n')
    f.write('0 };\nstatic const unsigned %s_len = %d;\n' % (name, len(data)))
