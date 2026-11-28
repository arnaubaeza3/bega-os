// Bega OS — descargas en segundo plano (Bega Web). Creado por Arnau.
#ifndef BEGA_FETCH_H
#define BEGA_FETCH_H
#define FETCH_MAX (3 * 1024 * 1024)
struct tls;
struct fetch {
    int state, sock, https, port, redirects, code;
    char host[80], path[1100], ctype[64];
    unsigned long long t0;
    unsigned char *buf; int len, cap;
    unsigned char *body; int blen;              // cuerpo ya listo (sin trozos ni gzip)
    struct tls *tls;
    int reused;                                 // conexión reaprovechada (keep-alive)
};
int  fetch_start(struct fetch *f, const char *url);
int  fetch_poll(struct fetch *f);             // 1 = sigue trabajando
int  fetch_busy(struct fetch *f);
int  fetch_ok(struct fetch *f);
void fetch_reset(struct fetch *f);
#endif
