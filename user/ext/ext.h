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
unsigned char *bz_inflate(const unsigned char *d, int n, int *outlen, int zlib);   // libérese con bimg_free
// Vídeo MP4 (H.264 Baseline)
int  bv_open(const unsigned char *d, long n, int *w, int *h, int *nframes, int *dur_ms);
const unsigned *bv_at(int t_ms, int *done);       // imagen del instante t (avanza en orden)
const unsigned *bv_at_n(int t_ms, int *done, int maxn, int *more);   // igual, a trozos
int bv_pts(void); int bv_frame_ready(void); const unsigned *bv_frame(void);
void bv_close(void);
const char *bv_error(void);
int  bv_audio(const short **pcm, int *frames, int *rate);   // sonido del MP4 (estéreo), si lo tiene
// MSE (Media Source Extensions): kind 1 vídeo, 2 audio
void bv_mse_open(void); int bv_mse_active(void);
int  bv_mse_append(int kind, const unsigned char *data, long n);
void bv_mse_remove(int kind, double s, double e); void bv_mse_abort(int kind); void bv_mse_offset(int kind, double sec);
int  bv_mse_buffered(int kind, int *ms_pairs, int max);
void bv_mse_eos(int on); void bv_mse_set_duration(double sec); void bv_mse_seek(double sec);
int  bv_mse_waiting(void); int bv_mse_eos_on(void); int bv_mse_size(int *w, int *h); int bv_mse_has(int kind);
int  bv_mse_audio(const short **pcm, int *frames, int *rate, double *t0); void bv_mse_audio_trim(int frames);
int  bv_duration(void);
#endif
// Audio MP3 (minimp3)
int bm_decode(const unsigned char *d, int len, const short **out, int *frames, int *rate);
void bm_close(void);
const char *bm_error(void);
