// Bega OS — TLS 1.3 (cliente) para Bega Web. Creado por Arnau.
#ifndef BEGA_TLS_H
#define BEGA_TLS_H
#ifndef TLS_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif

#define TLS_INMAX  (32 * 1024)
#define TLS_HSMAX  (48 * 1024)
#define TLS_OUTMAX (40 * 1024)
#define TLS_APPMAX (96 * 1024)

#include "x509.h"
struct sha { u32 h[8]; u8 buf[64]; int n; u64 len; };
struct tls {
    int state, closed, cert_seen, suite;
    char host[128];                               // a quién queríamos hablar
    struct certinfo cert;                         // el certificado que presentó el servidor
    u8 chain[24576]; int coff[8], clen[8], ncert; // la cadena tal cual llegó (hasta 8 certificados)
    int cv_ok;                                    // 1: el servidor demostró tener la clave del certificado
    i64 now;                                      // hora real (para las fechas de la cadena; 0 si no se sabe)
    char err[96];
    u8 priv[32], pub[32];
    struct sha tr;                                // huella de todo el saludo
    u8 hs[32], chs[32], shs[32];
    u8 rkey[32], riv[12], wkey[32], wiv[12];
    int v12, ems, renc, creq;                     // TLS 1.2: sí/no, extended master secret, ya cifra el servidor, pide certificado
    u8 crand[32], srand[32], ms[48], sk12[97]; int sk12_ok, sk12len;
    u8 sid[32], ecpriv[48], ecpub[97]; int group, ecpl, hrr;   // grupo del intercambio: 0x1d X25519, 0x17 P-256, 0x18 P-384              // TLS 1.2: aleatorios y secreto maestro
    u64 rseq, wseq;
    u8 in[TLS_INMAX]; int inlen;
    u8 hs_buf[TLS_HSMAX]; int hslen;
    u8 out[TLS_OUTMAX]; int outlen;               // lo que hay que enviar por TCP
    u8 app[TLS_APPMAX]; int applen;               // datos de la web ya descifrados
};
void tls_start(struct tls *t, const char *host, const u8 rnd[64]);
int  tls_feed(struct tls *t, const u8 *d, int n);  // <0 = error (t->err)
int  tls_ready(struct tls *t);
int  tls_write(struct tls *t, const void *d, int n);
int  tls_take_app(struct tls *t, u8 *dst, int max);
void x25519(u8 q[32], const u8 n[32], const u8 p[32]);
void sha_init(struct sha *s);
void sha_add(struct sha *s, const void *d, int n);
void sha_done(const struct sha *s, u8 out[32]);
void gcm_seal(const u8 key[16], const u8 iv[12], const u8 *aad, int al, u8 *d, int n, u8 tag[16]);
void aead_seal(const u8 key[32], const u8 nonce[12], const u8 *aad, int al, u8 *d, int n, u8 tag[16]);
#endif
