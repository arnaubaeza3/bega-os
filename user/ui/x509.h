// Bega OS — datos del certificado de una web. Creado por Arnau.
#ifndef BEGA_X509_H
#define BEGA_X509_H
#ifndef TLS_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif
#define CERT_NAMES 12
struct certinfo {
    int parsed, nnames;
    char cn[64], issuer[64];
    char names[CERT_NAMES][64];          // nombres para los que vale (SAN)
    i64 not_before, not_after;           // segundos desde 1970 (UTC)
};
int x509_leaf(const u8 *der, int len, struct certinfo *ci);
int x509_host_ok(const struct certinfo *ci, const char *host);   // 1 sí, 0 no, -1 no se pudo leer
#endif
