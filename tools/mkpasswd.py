#!/usr/bin/env python3
"""Genera build/credentials.h con el usuario y la HUELLA de su contraseña
(nunca la contraseña). Misma derivación que kernel/sha256.c (kdf).
Uso: mkpasswd.py USUARIO CONTRASEÑA ITERACIONES > build/credentials.h"""
import hashlib, os, sys

user, pw, iters = sys.argv[1], sys.argv[2].encode(), int(sys.argv[3])
salt = os.urandom(16)
h = hashlib.sha256(salt + pw).digest()
for _ in range(iters - 1):
    h = hashlib.sha256(h + pw).digest()
c = lambda b: ", ".join(f"0x{x:02x}" for x in b)
print("// Generado por tools/mkpasswd.py: NO contiene la contraseña, solo su huella")
print(f'#define CRED_USER "{user}"')
print(f"#define CRED_ITERS {iters}")
print(f"static const unsigned char CRED_SALT[16] = {{ {c(salt)} }};")
print(f"static const unsigned char CRED_HASH[32] = {{ {c(h)} }};")
