// Bega OS — bibliotecas externas para Bega Web. Creado por Arnau.
//
// Se compila con la libc de Bega (como QuickJS). Expone a la interfaz:
//   - letras TrueType a cualquier tamaño (stb_truetype, dominio público) con fuentes
//     Liberation (SIL OFL 1.1), con caché de glifos ya rasterizados;
//   - imágenes JPEG (también progresivas), PNG, GIF y BMP (stb_image, dominio público).
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_TGA
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "fonts_ttf.h"
#include "ext.h"

// ---------------- Letras ----------------
#define NFACE 7
#define NWEB 24                                           // letras que trae la página (@font-face)
static stbtt_fontinfo faces[NFACE + NWEB];
static unsigned char *webdata[NWEB]; static int nweb;
static int faces_ok;
static int init_faces(void) {
    if (faces_ok) return faces_ok > 0;
    faces_ok = 1;
    for (int i = 0; i < NFACE; i++)
        if (!stbtt_InitFont(&faces[i], bega_ttf[i], stbtt_GetFontOffsetForIndex(bega_ttf[i], 0))) faces_ok = -1;
    return faces_ok > 0;
}
static void gc_clear(void);
// WOFF 1.0 -> TrueType/OpenType (tablas comprimidas con zlib)
static unsigned char *woff_to_sfnt(const unsigned char *d, int len, int *outlen) {
    #define R32(p) ((unsigned)(p)[0] << 24 | (unsigned)(p)[1] << 16 | (unsigned)(p)[2] << 8 | (p)[3])
    #define R16(p) ((unsigned)(p)[0] << 8 | (p)[1])
    if (len < 44) return 0;
    int nt = (int)R16(d + 12); unsigned total = R32(d + 16);
    if (nt <= 0 || nt > 64 || total > 8u << 20 || 44 + nt * 20 > len) return 0;
    unsigned char *o = calloc(1, total + 16); if (!o) return 0;
    memcpy(o, d + 4, 4);                                       // flavor
    o[4] = (unsigned char)(nt >> 8); o[5] = (unsigned char)nt;
    int es = 1, lg = 0; while (es * 2 <= nt) { es *= 2; lg++; }
    o[6] = (unsigned char)((es * 16) >> 8); o[7] = (unsigned char)(es * 16); o[8] = 0; o[9] = (unsigned char)lg;
    o[10] = (unsigned char)((nt * 16 - es * 16) >> 8); o[11] = (unsigned char)(nt * 16 - es * 16);
    unsigned off = 12 + (unsigned)nt * 16;
    for (int i = 0; i < nt; i++) {
        const unsigned char *e = d + 44 + i * 20;
        unsigned toff = R32(e + 4), clen = R32(e + 8), olen = R32(e + 12);
        if (toff + clen > (unsigned)len || off + olen > total) { free(o); return 0; }
        unsigned char *dir = o + 12 + i * 16;
        memcpy(dir, e, 4); memcpy(dir + 4, e + 16, 4);
        dir[8] = (unsigned char)(off >> 24); dir[9] = (unsigned char)(off >> 16); dir[10] = (unsigned char)(off >> 8); dir[11] = (unsigned char)off;
        memcpy(dir + 12, e + 12, 4);
        if (clen < olen) { if (stbi_zlib_decode_buffer((char *)o + off, (int)olen, (const char *)d + toff, (int)clen) != (int)olen) { free(o); return 0; } }
        else memcpy(o + off, d + toff, olen);
        off += (olen + 3) & ~3u;
    }
    *outlen = (int)total; return o;
    #undef R32
    #undef R16
}
int bf_add(const unsigned char *data, int len) {           // devuelve la cara nueva (o -1)
    if (!init_faces() || nweb >= NWEB || len < 12) return -1;
    unsigned char *c = 0; int cl = len;
    if (data[0] == 'w' && data[1] == 'O' && data[2] == 'F' && data[3] == 'F') c = woff_to_sfnt(data, len, &cl);
    else if (data[0] == 'w' && data[1] == 'O' && data[2] == 'F' && data[3] == '2') return -1;   // WOFF2 (Brotli): todavía no
    else { c = malloc((size_t)len); if (c) memcpy(c, data, (size_t)len); }
    if (!c) return -1;
    int off = stbtt_GetFontOffsetForIndex(c, 0);
    if (off < 0 || !stbtt_InitFont(&faces[NFACE + nweb], c, off)) { free(c); return -1; }
    webdata[nweb] = c; (void)cl;
    return NFACE + nweb++;
}
void bf_web_reset(void) {                                   // página nueva: fuera sus letras
    if (!nweb) return;
    for (int i = 0; i < nweb; i++) { free(webdata[i]); webdata[i] = 0; }
    nweb = 0; gc_clear();
}
int bf_face(int family, int bold, int italic) {          // 0 sans, 1 serif, 2 mono
    if (family == 2) return 6;
    if (family == 1) return bold ? 5 : 4;
    return bold ? (italic ? 3 : 1) : (italic ? 2 : 0);
}
void bf_metrics(int face, int px, int *asc, int *desc, int *lineh) {
    if (face < 0 || face >= NFACE + nweb) face = 0;
    if (!init_faces()) { *asc = px * 4 / 5; *desc = px / 5; *lineh = px * 115 / 100; return; }
    int a, d, g; stbtt_GetFontVMetrics(&faces[face], &a, &d, &g);
    float s = stbtt_ScaleForMappingEmToPixels(&faces[face], (float)px);
    *asc = (int)(a * s + 0.5f); *desc = (int)(-d * s + 0.5f); *lineh = (int)((a - d + g) * s + 0.5f);
}
// Caché: tabla abierta por (cara, tamaño, carácter)
#define GC_SIZE 16384
struct gent { unsigned long long key; struct bglyph g; };
static struct gent *gc; static int gc_used;
static unsigned char *gpool; static int gpool_used, gpool_cap;
static void gc_clear(void) { if (gc) memset(gc, 0, GC_SIZE * sizeof *gc); gc_used = 0; gpool_used = 0; }
static void *gpool_alloc(int n) {
    if (!gpool || gpool_used + n > gpool_cap) {
        gpool_cap = 1 << 20; gpool = malloc((size_t)gpool_cap); gpool_used = 0;
        if (!gpool) return 0;
    }
    void *p = gpool + gpool_used; gpool_used += (n + 3) & ~3; return p;
}
static int glyph_index(int *face, int cp) {
    int gi = stbtt_FindGlyphIndex(&faces[*face], cp);
    if (gi) return gi;
    if (*face != 0) { gi = stbtt_FindGlyphIndex(&faces[0], cp); if (gi) { *face = 0; return gi; } }
    return 0;
}
const struct bglyph *bf_glyph(int face, int px, int cp) {
    if (face < 0 || face >= NFACE + nweb) face = 0;
    if (px < 4) px = 4;
    if (px > 200) px = 200;
    if (!init_faces()) return 0;
    if (!gc) { gc = calloc(GC_SIZE, sizeof *gc); if (!gc) return 0; }
    unsigned long long key = 1ull | (unsigned long long)face << 1 | (unsigned long long)px << 4 | (unsigned long long)cp << 12;
    unsigned h = (unsigned)((key * 0x9E3779B97F4A7C15ull) >> 50) & (GC_SIZE - 1);
    for (int n = 0; n < GC_SIZE; n++, h = (h + 1) & (GC_SIZE - 1)) {
        if (gc[h].key == key) return &gc[h].g;
        if (!gc[h].key) break;
    }
    if (gc_used > GC_SIZE * 3 / 4) { memset(gc, 0, GC_SIZE * sizeof *gc); gc_used = 0; gpool_used = 0; h = (unsigned)((key * 0x9E3779B97F4A7C15ull) >> 50) & (GC_SIZE - 1); }
    struct gent *e = &gc[h]; e->key = key; gc_used++;
    struct bglyph *g = &e->g; memset(g, 0, sizeof *g);
    int f = face, gi = glyph_index(&f, cp);
    float s = stbtt_ScaleForMappingEmToPixels(&faces[f], (float)px);
    int adv, lsb; stbtt_GetGlyphHMetrics(&faces[f], gi, &adv, &lsb);
    g->adv64 = (int)(adv * s * 64 + 0.5f);
    int x0, y0, x1, y1; stbtt_GetGlyphBitmapBox(&faces[f], gi, s, s, &x0, &y0, &x1, &y1);
    int w = x1 - x0, hh = y1 - y0;
    if (w > 0 && hh > 0 && w < 400 && hh < 400) {
        unsigned char *b = gpool_alloc(w * hh);
        if (b) { stbtt_MakeGlyphBitmap(&faces[f], b, w, hh, w, s, s, gi); g->bmp = b; g->w = (short)w; g->h = (short)hh; g->xoff = (short)x0; g->yoff = (short)y0; }
    }
    return g;
}
int bf_kern64(int face, int px, int a, int b) {
    if (!init_faces() || face == 6 || face >= NFACE + nweb) return 0;
    int k = stbtt_GetCodepointKernAdvance(&faces[face], a, b);
    if (!k) return 0;
    return (int)(k * stbtt_ScaleForMappingEmToPixels(&faces[face], (float)px) * 64);
}

// ---------------- Imágenes ----------------
int webp_is(const unsigned char *d, int n);
int webp_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);
int webp_info(const unsigned char *d, int n, int *w, int *h);
int bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px) {
    if (webp_is(d, n)) return webp_decode(d, n, w, h, alpha, px);   // WebP: lector propio (webp.c)
    int comp = 0;
    unsigned char *p = stbi_load_from_memory(d, n, w, h, &comp, 4);
    if (!p) return -1;
    unsigned *q = (unsigned *)p; long cnt = (long)*w * *h; int a = 0;
    for (long i = 0; i < cnt; i++) {
        unsigned char *c = p + i * 4;
        unsigned r = c[0], g = c[1], b = c[2], al = c[3];
        if (al != 255) a = 1;
        q[i] = al << 24 | r << 16 | g << 8 | b;
    }
    *alpha = a; *px = q;
    return 0;
}
void bimg_free(void *p) { stbi_image_free(p); }
// Datos comprimidos con deflate (PDF, ZIP, DOCX...): zlib=1 con cabecera zlib (PDF), 0 deflate pelado (ZIP)
unsigned char *bz_inflate(const unsigned char *d, int n, int *outlen, int zlib) {
    if (!d || n <= 0) return 0;
    return (unsigned char *)stbi_zlib_decode_malloc_guesssize_headerflag((const char *)d, n, n * 4 + 4096, outlen, zlib);
}
int bimg_info(const unsigned char *d, int n, int *w, int *h) { int c; if (webp_is(d, n)) return webp_info(d, n, w, h); return stbi_info_from_memory(d, n, w, h, &c) ? 0 : -1; }
