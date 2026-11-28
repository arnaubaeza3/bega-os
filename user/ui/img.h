// Bega OS — decodificadores de imagen y descompresión. Creado por Arnau.
#ifndef BEGA_IMG_H
#define BEGA_IMG_H
#ifndef IMG_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif
struct image { int w, h, alpha; u32 *px; };          // píxeles ARGB
int  img_decode(const u8 *d, int n, struct image *im);   // 0 bien; <0 error o formato no soportado
int  inflate(const u8 *src, int sl, u8 *dst, int dl);
int  inflate_zlib(const u8 *s, int n, u8 *d, int dl);
int  inflate_gzip(const u8 *s, int n, u8 *d, int dl);
void img_arena_reset(void);
u64 img_arena_mark(void);
void img_arena_back(u64 m);
void *img_arena_alloc(u64 n);
u8 *img_arena_at(u64 m);
#endif
