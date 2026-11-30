// Bega OS — descargas en segundo plano (Bega Web). Creado por Arnau.
#ifndef BEGA_FETCH_H
#define BEGA_FETCH_H
#define FETCH_MAX (3 * 1024 * 1024)
struct tls;
struct fetch {
    int state, sock, https, port, redirects, code;
    char host[128], path[4096], ctype[64];
    unsigned long long t0;
    unsigned char *buf; int len, cap;
    unsigned char *body; int blen;              // cuerpo ya listo (sin trozos ni gzip)
    struct tls *tls;
    int reused;                                 // conexión reaprovechada (keep-alive)
    char method[8];                             // "" = GET
    char *pbody; int pblen;                     // cuerpo para POST/PUT (lo guarda quien llama)
    char xhdr[4096];                            // cabeceras extra ("Nombre: valor\r\n...")
};
// Las cookies las lleva el navegador: estas dos funciones las pone web.c
extern void (*fetch_cookies)(const char *host, char *out, int max);
extern void (*fetch_setcookie)(const char *host, const char *v);
int  fetch_start(struct fetch *f, const char *url);
const char *fetch_ua(const char *host, const char *path);
int  fetch_poll(struct fetch *f);
int  fetch_pool_drop(int all);            // suelta conexiones guardadas (1 si liberó alguna)             // 1 = sigue trabajando
int  fetch_busy(struct fetch *f);
int  fetch_ok(struct fetch *f);
void fetch_reset(struct fetch *f);
#endif
