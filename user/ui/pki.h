// Bega OS — firmas digitales (RSA y ECDSA) y hashes SHA-2. Creado por Arnau.
#ifndef BEGA_PKI_H
#define BEGA_PKI_H
#include "tls.h"

enum { H_SHA256 = 1, H_SHA384, H_SHA512 };
enum { S_PKCS1 = 1, S_PSS, S_ECDSA };
struct sha5 { u64 h[8]; u8 buf[128]; int n, is384; u64 len; };
void sha512_init(struct sha5 *s, int is384);
void sha512_add(struct sha5 *s, const void *d, int n);
void sha512_done(struct sha5 *s, u8 *out);            // 64 bytes (48 si es SHA-384)
void pki_hash(int alg, const void *d, int n, u8 *out);
int  pki_ecdh_bytes(int group);                                   // 0x17 P-256: 32, 0x18 P-384: 48
int  pki_ecdh_pub(int group, const u8 *priv, u8 *pub);           // devuelve el largo de 04||x||y (0 si falla)
int  pki_ecdh_shared(int group, const u8 *priv, const u8 *peer, int pl, u8 *out);   // largo del secreto (0 si el punto no vale)
int  pki_hlen(int alg);
// 1 si la firma es buena. hash: el resumen del mensaje con el algoritmo alg.
int  pki_verify(const struct pubkey *k, int scheme, int alg, const u8 *hash, const u8 *sig, int sl);
#endif
