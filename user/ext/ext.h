// Bega OS — letras TrueType e imágenes (stb) para Bega Web. Creado por Arnau.
#ifndef BEGA_EXT_H
#define BEGA_EXT_H
struct bglyph { const unsigned char *bmp; short w, h, xoff, yoff; int adv64; };
int  bf_face(int family, int bold, int italic);     // familia: 0 sin serifa, 1 con serifa, 2 monoespaciada
void bf_metrics(int face, int px, int *asc, int *desc, int *lineh);
const struct bglyph *bf_glyph(int face, int px, int cp);
int  bf_kern64(int face, int px, int a, int b);
int  bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);   // ARGB
int  bimg_info(const unsigned char *d, int n, int *w, int *h);
void bimg_free(void *p);
#endif
