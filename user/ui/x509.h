// Bega OS — datos del certificado de una web. Creado por Arnau.
#ifndef BEGA_X509_H
#define BEGA_X509_H
#ifndef TLS_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif
#define CERT_SAN 8192                    // espacio para los nombres (Google pone más de 100)
struct certinfo {
    int parsed, nnames;
    char cn[64], issuer[64];
    char san[CERT_SAN];                  // nombres para los que vale (SAN), uno tras otro separados por \0
    int sanlen;
    i64 not_before, not_after;           // segundos desde 1970 (UTC)
    int nchain, chain_ok;                // cadena: cuántos certificados y si cuadra (1 sí, <0 no, 0 sin comprobar)
    char chain[8][48];                   // quién es cada uno (CN u organización)
    char chain_err[80];
    int trusted;                         // 1: la cadena acaba en una autoridad raíz de confianza
    char keydesc[24];                    // «ECDSA P-256», «RSA 2048»...
    char root[48];                       // cuál
};
int x509_leaf(const u8 *der, int len, struct certinfo *ci);
// Clave pública y firma de un certificado (para comprobar la cadena)
enum { K_NONE = 0, K_RSA, K_EC };
struct pubkey {
    int type;                          // K_RSA o K_EC
    const u8 *n, *e; int nlen, elen;   // RSA: módulo y exponente (big-endian, sin ceros delante)
    int curve;                         // EC: 256 o 384
    const u8 *q; int qlen;             // EC: punto 04 || x || y
};
struct x509 {
    const u8 *tbs; int tbslen;         // la parte firmada
    int sig_scheme, sig_hash;          // cómo está firmado (S_PKCS1/S_PSS/S_ECDSA, H_SHA*)
    const u8 *sig; int siglen;
    const u8 *issuer, *subject; int issuerlen, subjectlen;   // nombres en DER, para encadenar
    struct pubkey key;
    const u8 *spki; int spkilen;       // la clave pública tal cual (DER)
    int is_ca;
};
int x509_parse(const u8 *der, int len, struct x509 *c);
int x509_signed_by(const struct x509 *c, const struct x509 *up);   // 1 si «up» firmó «c»
void x509_who(const struct x509 *c, char *out, int max);
void x509_chain(const u8 *buf, const int *off, const int *len, int n, i64 now, struct certinfo *ci);
// Raíces de confianza: las de serie (roots.c) y las que añada el usuario (~/.raices)
struct root_ca { const char *name; const u8 *subj; int sl; const u8 *spki; int kl; };
extern const struct root_ca ROOTS[]; extern const int NROOTS;
void x509_user_roots(const struct root_ca *r, int n);
int  x509_spki(const u8 *der, int len, struct pubkey *k);
int x509_host_ok(const struct certinfo *ci, const char *host);   // 1 sí, 0 no, -1 no se pudo leer
#endif
