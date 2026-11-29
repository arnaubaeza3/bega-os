// Bega OS — letras TrueType e imágenes (stb) para Bega Web. Creado por Arnau.
#ifndef BEGA_EXT_H
#define BEGA_EXT_H
struct bglyph { const unsigned char *bmp; short w, h, xoff, yoff; int adv64; };
int  bf_face(int family, int bold, int italic);     // familia: 0 sin serifa, 1 con serifa, 2 monoespaciada
void bf_metrics(int face, int px, int *asc, int *desc, int *lineh);
const struct bglyph *bf_glyph(int face, int px, int cp);
int  bf_kern64(int face, int px, int a, int b);
int  bf_add(const unsigned char *data, int len);     // letra de una web (TTF, OTF o WOFF): nº de cara o -1
void bf_web_reset(void);
int  bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);   // ARGB
int  bimg_info(const unsigned char *d, int n, int *w, int *h);
void bimg_free(void *p);
// Vídeo MP4 (H.264 Baseline)
int  bv_open(const unsigned char *d, long n, int *w, int *h, int *nframes, int *dur_ms);
const unsigned *bv_at(int t_ms, int *done);       // imagen del instante t (avanza en orden)
void bv_close(void);
const char *bv_error(void);
#endif
// Audio MP3 (minimp3)
int bm_decode(const unsigned char *d, int len, const short **out, int *frames, int *rate);
void bm_close(void);
const char *bm_error(void);
