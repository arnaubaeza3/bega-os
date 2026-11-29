// Bega OS — guardar imágenes PNG (para las capturas de pantalla). Creado por Arnau.
// Filtro "Sub" por fila (las zonas lisas quedan en ceros) y deflate con códigos fijos
// que solo usa repeticiones a distancia 1 (rachas): sencillo y rinde muy bien con
// capturas de interfaces.
#include "ui.h"
void *malloc(unsigned long n); void free(void *p);
static void mcpy(void *d, const void *s, long n) { for (long i = 0; i < n; i++) ((u8 *)d)[i] = ((const u8 *)s)[i]; }
static u32 crc_tab[256];
static void crc_init(void) { if (crc_tab[1]) return; for (u32 n = 0; n < 256; n++) { u32 c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_tab[n] = c; } }
static u32 crc(u32 c, const u8 *b, long n) { c ^= 0xFFFFFFFFu; for (long i = 0; i < n; i++) c = crc_tab[(c ^ b[i]) & 255] ^ (c >> 8); return c ^ 0xFFFFFFFFu; }
struct bw { u8 *o; long n, cap; u32 acc; int bits; };
static void put(struct bw *w, u32 v, int nb) {               // bits de menos a más significativo
    w->acc |= v << w->bits; w->bits += nb;
    while (w->bits >= 8) { if (w->n < w->cap) w->o[w->n] = (u8)w->acc; w->n++; w->acc >>= 8; w->bits -= 8; }
}
static void putrev(struct bw *w, u32 code, int len) { u32 r = 0; for (int i = 0; i < len; i++) r |= ((code >> i) & 1) << (len - 1 - i); put(w, r, len); }
static void lit(struct bw *w, int c) {                        // códigos fijos de deflate
    if (c < 144) putrev(w, 0x30 + c, 8); else if (c < 256) putrev(w, 0x190 + c - 144, 9);
    else if (c < 280) putrev(w, c - 256, 7); else putrev(w, 0xC0 + c - 280, 8);
}
static const u16 lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const u8 lext[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static void match(struct bw *w, int len) {                    // repetir el byte anterior 'len' veces (distancia 1)
    int k = 28; while (lbase[k] > len) k--;
    lit(w, 257 + k); if (lext[k]) put(w, (u32)(len - lbase[k]), lext[k]);
    putrev(w, 0, 5);                                          // distancia 1 = código 0
}
static void be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
// px: 0xRRGGBB. Devuelve los bytes del PNG en *out (ui_alloc) o 0 si no hay memoria.
long png_encode(const u32 *px, int w, int h, int stride, u8 **out) {
    crc_init();
    long raw = (long)h * (1 + (long)w * 3);
    long cap = raw + raw / 8 + 1024;
    u8 *o = malloc((unsigned long)cap + 64); if (!o) return 0;
    static const u8 sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    long p = 0; for (int i = 0; i < 8; i++) o[p++] = sig[i];
    be32(o + p, 13); p += 4; long ih = p; mcpy(o + p, "IHDR", 4); p += 4;
    be32(o + p, (u32)w); be32(o + p + 4, (u32)h); o[p + 8] = 8; o[p + 9] = 2; o[p + 10] = 0; o[p + 11] = 0; o[p + 12] = 0; p += 13;
    be32(o + p, crc(0, o + ih, 17)); p += 4;
    long lenpos = p; p += 4; long idat = p; mcpy(o + p, "IDAT", 4); p += 4;
    o[p++] = 0x78; o[p++] = 0x01;                              // cabecera zlib
    struct bw bw = { o + p, 0, cap - p - 64, 0, 0 };
    put(&bw, 1, 1); put(&bw, 1, 2);                            // último bloque, códigos fijos
    u32 a1 = 1, a2 = 0; int prev = -1, run = 0;
    #define EMIT(c) do { int c_ = (c); a1 = (a1 + (u32)c_) % 65521; a2 = (a2 + a1) % 65521; \
        if (c_ == prev && run < 258) { run++; } else { if (run >= 3) match(&bw, run); else while (run-- > 0) lit(&bw, prev); run = 0; lit(&bw, c_); prev = c_; } \
        if (run == 258) { match(&bw, 258); run = 0; } } while (0)
    for (int y = 0; y < h; y++) {
        const u32 *row = px + (long)y * stride;
        EMIT(1);                                               // filtro Sub
        u32 l = 0;
        for (int x = 0; x < w; x++) { u32 c = row[x];
            EMIT((int)(((c >> 16) - (l >> 16)) & 255)); EMIT((int)(((c >> 8) - (l >> 8)) & 255)); EMIT((int)((c - l) & 255)); l = c; }
        if (bw.n > bw.cap) { free(o); return 0; }
    }
    if (run >= 3) match(&bw, run); else while (run-- > 0) lit(&bw, prev);
    lit(&bw, 256); if (bw.bits) put(&bw, 0, 8 - bw.bits);
    #undef EMIT
    p += bw.n;
    o[p++] = (u8)(a2 >> 8); o[p++] = (u8)a2; o[p++] = (u8)(a1 >> 8); o[p++] = (u8)a1;
    be32(o + lenpos, (u32)(p - idat - 4)); be32(o + p, crc(0, o + idat, p - idat)); p += 4;
    be32(o + p, 0); p += 4; long ie = p; mcpy(o + p, "IEND", 4); p += 4; be32(o + p, crc(0, o + ie, 4)); p += 4;
    *out = o; return p;
}
