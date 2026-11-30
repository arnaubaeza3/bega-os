// Bega OS — vistas propias para webs que solo funcionan con JavaScript completo. Creado por Arnau.
#ifndef BEGA_SITES_H
#define BEGA_SITES_H
#ifndef SITES_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif
// Si la página (host + ruta) tiene una vista propia de Bega, escribe el HTML nuevo en out
// y devuelve su longitud; si no, devuelve -1 y la página se muestra tal cual.
int site_transform(const char *host, const char *path, const char *body, int bl, char *out, int max);
// Bing envuelve sus enlaces en bing.com/ck/a?...&u=a1<base64>; devuelve 1 si lo ha desenvuelto.
int site_unwrap_bing(const char *url, char *out, int max);
// YouTube: lo visto y los recomendados (para guardarlos en un archivo y que el inicio no salga vacío)
int  sites_yt_save(char *out, int max);
void sites_yt_load(const char *s, int n);
int  sites_yt_has(void);
#endif
