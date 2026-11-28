// Bega OS — imágenes y compresión para Bega Web. Creado por Arnau.
//
//   inflate  descompresor DEFLATE (el de los .zip): lo usan PNG y las webs gzip
//   PNG      todos los tipos de color, 1-16 bits, paleta y transparencia
//   JPEG     "baseline" (el más común): Huffman, IDCT, color YCbCr, submuestreo
//   GIF      primer fotograma, LZW
// Todo lo que llega de la red se trata como hostil: cada lectura comprueba
// límites, y una imagen rota simplemente no se muestra.
#include "img.h"

#ifdef IMG_HOST_TEST
#include <stdlib.h>
static void *img_alloc(u64 n) { return calloc(1, n); }
static void img_free(void *p) { free(p); }
#else
#include "ui.h"
// Memoria propia para imágenes: una zona grande que se reinicia con cada página
static u8 *arena; static u64 arena_cap, arena_used;
void img_arena_reset(void) {
    if (!arena) { arena_cap = 48ull << 20; arena = ui_alloc(arena_cap); }
    arena_used = 0;
}
static void *img_alloc(u64 n) {
    if (!arena) img_arena_reset();
    n = (n + 15) & ~15ull;
    if (!arena || arena_used + n > arena_cap) return 0;
    void *p = arena + arena_used; arena_used += n;
    u8 *b = p; for (u64 i = 0; i < n; i++) b[i] = 0;
    return p;
}
static void img_free(void *p) { (void)p; }              // se libera todo junto
u64 img_arena_mark(void) { return arena_used; }
void img_arena_back(u64 m) { arena_used = m; }          // devolver memoria temporal
void *img_arena_alloc(u64 n) { return img_alloc(n); }
u8 *img_arena_at(u64 m) { return arena + m; }
#endif

// ======================= inflate =======================
struct bits { const u8 *p, *e; u32 buf; int n; int err; };
static int getbit(struct bits *b, int n) {
    while (b->n < n) { if (b->p >= b->e) { b->err = 1; return 0; } b->buf |= (u32)*b->p++ << b->n; b->n += 8; }
    int v = (int)(b->buf & ((1u << n) - 1)); b->buf >>= n; b->n -= n; return v;
}
struct huff { u16 cnt[16], sym[320]; };
static int huff_build(struct huff *h, const u8 *len, int n) {
    u16 off[16];
    for (int i = 0; i < 16; i++) h->cnt[i] = 0;
    for (int i = 0; i < n; i++) h->cnt[len[i]]++;
    h->cnt[0] = 0;
    off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->cnt[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (u16)i;
    return 0;
}
static int huff_dec(struct bits *b, const struct huff *h) {
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l < 16; l++) {
        code |= getbit(b, 1);
        int c = h->cnt[l];
        if (code - c < first) return h->sym[idx + (code - first)];
        idx += c; first += c; first <<= 1; code <<= 1;
        if (b->err) return -1;
    }
    b->err = 1; return -1;
}
static const u16 lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const u8  lext[29]  = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const u16 dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const u8  dext[30]  = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

// Devuelve bytes escritos o -1. src: flujo DEFLATE puro.
int inflate(const u8 *src, int sl, u8 *dst, int dl) {
    struct bits b = { src, src + sl, 0, 0, 0 };
    static struct huff lit, dist;
    int o = 0, last = 0;
    while (!last) {
        last = getbit(&b, 1);
        int type = getbit(&b, 2);
        if (b.err) return -1;
        if (type == 0) {
            b.buf = 0; b.n = 0;
            if (b.e - b.p < 4) return -1;
            int len = b.p[0] | b.p[1] << 8; b.p += 4;
            if (b.e - b.p < len || o + len > dl) return -1;
            for (int i = 0; i < len; i++) dst[o++] = b.p[i];
            b.p += len; continue;
        }
        if (type == 3) return -1;
        u8 ll[320];
        if (type == 1) {
            for (int i = 0; i < 144; i++) ll[i] = 8;
            for (int i = 144; i < 256; i++) ll[i] = 9;
            for (int i = 256; i < 280; i++) ll[i] = 7;
            for (int i = 280; i < 288; i++) ll[i] = 8;
            huff_build(&lit, ll, 288);
            for (int i = 0; i < 30; i++) ll[i] = 5;
            huff_build(&dist, ll, 30);
        } else {
            int hlit = getbit(&b, 5) + 257, hdist = getbit(&b, 5) + 1, hclen = getbit(&b, 4) + 4;
            static const u8 ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
            u8 cl[19]; for (int i = 0; i < 19; i++) cl[i] = 0;
            for (int i = 0; i < hclen; i++) cl[ord[i]] = (u8)getbit(&b, 3);
            struct huff ch; huff_build(&ch, cl, 19);
            int n = 0;
            while (n < hlit + hdist) {
                int sym = huff_dec(&b, &ch);
                if (sym < 0 || b.err) return -1;
                if (sym < 16) ll[n++] = (u8)sym;
                else {
                    int rep, val = 0;
                    if (sym == 16) { if (!n) return -1; val = ll[n - 1]; rep = 3 + getbit(&b, 2); }
                    else if (sym == 17) rep = 3 + getbit(&b, 3);
                    else rep = 11 + getbit(&b, 7);
                    if (n + rep > hlit + hdist) return -1;
                    while (rep--) ll[n++] = (u8)val;
                }
            }
            huff_build(&lit, ll, hlit);
            huff_build(&dist, ll + hlit, hdist);
        }
        for (;;) {
            int sym = huff_dec(&b, &lit);
            if (sym < 0 || b.err) return -1;
            if (sym < 256) { if (o >= dl) return -1; dst[o++] = (u8)sym; continue; }
            if (sym == 256) break;
            sym -= 257; if (sym >= 29) return -1;
            int len = lbase[sym] + getbit(&b, lext[sym]);
            int ds = huff_dec(&b, &dist); if (ds < 0 || ds >= 30) return -1;
            int d = dbase[ds] + getbit(&b, dext[ds]);
            if (d > o || o + len > dl || b.err) return -1;
            for (int i = 0; i < len; i++, o++) dst[o] = dst[o - d];
        }
    }
    return o;
}
// zlib (PNG): 2 bytes de cabecera + DEFLATE + adler32
int inflate_zlib(const u8 *s, int n, u8 *d, int dl) { if (n < 6 || (s[0] & 15) != 8) return -1; return inflate(s + 2, n - 2, d, dl); }
// gzip (webs): cabecera variable + DEFLATE
int inflate_gzip(const u8 *s, int n, u8 *d, int dl) {
    if (n < 18 || s[0] != 0x1f || s[1] != 0x8b || s[2] != 8) return -1;
    int fl = s[3], p = 10;
    if (fl & 4) { if (p + 2 > n) return -1; p += 2 + (s[p] | s[p + 1] << 8); }
    if (fl & 8) { while (p < n && s[p]) p++; p++; }
    if (fl & 16) { while (p < n && s[p]) p++; p++; }
    if (fl & 2) p += 2;
    if (p >= n) return -1;
    return inflate(s + p, n - p, d, dl);
}

// ======================= PNG =======================
static int tag4(const u8 *a, const char *b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3]; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static int paeth(int a, int b, int c) { int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
                                        return pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
static int png_decode(const u8 *d, int n, struct image *im) {
    if (n < 33 || be32(d) != 0x89504E47) return -1;
    int w = 0, h = 0, depth = 0, ct = 0, inter = 0;
    u32 pal[256]; int npal = 0; int trns_g = -1, trns_r = -1, trns_gg = -1, trns_b = -1;
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000;
    int idat_total = 0;
    for (int p = 8; p + 12 <= n; ) {                      // 1ª pasada: cabecera, paleta, tamaño de los datos
        u32 len = be32(d + p); const u8 *t = d + p + 4, *c = d + p + 8;
        if (len > (u32)(n - p - 12)) return -1;
        if (tag4(t, "IHDR") && len >= 13) { w = (int)be32(c); h = (int)be32(c + 4); depth = c[8]; ct = c[9]; inter = c[12]; }
        else if (tag4(t, "PLTE")) { npal = (int)len / 3; if (npal > 256) npal = 256; for (int i = 0; i < npal; i++) pal[i] = 0xFF000000u | (u32)c[3*i] << 16 | (u32)c[3*i+1] << 8 | c[3*i+2]; }
        else if (tag4(t, "tRNS")) {
            if (ct == 3) for (u32 i = 0; i < len && i < 256; i++) pal[i] = (pal[i] & 0xFFFFFF) | (u32)c[i] << 24;
            else if (ct == 0 && len >= 2) trns_g = c[0] << 8 | c[1];
            else if (ct == 2 && len >= 6) { trns_r = c[0] << 8 | c[1]; trns_gg = c[2] << 8 | c[3]; trns_b = c[4] << 8 | c[5]; }
        }
        else if (tag4(t, "IDAT")) idat_total += (int)len;
        else if (tag4(t, "IEND")) break;
        p += 12 + (int)len;
    }
    if (w <= 0 || h <= 0 || w > 8000 || h > 8000 || (long)w * h > 12000000 || inter) return -1;
    int ch = ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : ct == 6 ? 4 : 0;
    if (!ch || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)) return -1;
    int bpp = (ch * depth + 7) / 8, stride = (w * ch * depth + 7) / 8;
    u8 *z = img_alloc((u64)idat_total + 16);
    u8 *raw = img_alloc((u64)(stride + 1) * h + 16);
    im->px = img_alloc((u64)w * h * 4);
    if (!z || !raw || !im->px) return -1;
    int zl = 0;
    for (int p = 8; p + 12 <= n; ) {
        u32 len = be32(d + p);
        if (tag4(d + p + 4, "IDAT")) { for (u32 i = 0; i < len; i++) z[zl++] = d[p + 8 + i]; }
        p += 12 + (int)len;
    }
    int got = inflate_zlib(z, zl, raw, (stride + 1) * h);
    if (got < (stride + 1) * h) return -1;
    for (int y = 0; y < h; y++) {                         // deshacer los filtros de cada fila
        u8 *row = raw + (long)y * (stride + 1), f = row[0], *r = row + 1, *pr = y ? raw + (long)(y - 1) * (stride + 1) + 1 : 0;
        for (int x = 0; x < stride; x++) {
            int a = x >= bpp ? r[x - bpp] : 0, b = pr ? pr[x] : 0, c = (pr && x >= bpp) ? pr[x - bpp] : 0;
            if (f == 1) r[x] += (u8)a; else if (f == 2) r[x] += (u8)b; else if (f == 3) r[x] += (u8)((a + b) / 2); else if (f == 4) r[x] += (u8)paeth(a, b, c);
        }
    }
    im->w = w; im->h = h; im->alpha = 0;
    for (int y = 0; y < h; y++) {
        const u8 *r = raw + (long)y * (stride + 1) + 1;
        u32 *o = im->px + (long)y * w;
        for (int x = 0; x < w; x++) {
            u32 v;
            if (depth < 8) {
                int bit = x * depth, s = r[bit >> 3] >> (8 - depth - (bit & 7)) & ((1 << depth) - 1);
                if (ct == 3) v = pal[s];
                else { int g = s * 255 / ((1 << depth) - 1); v = 0xFF000000u | (u32)g * 0x010101u; if (s == trns_g) v &= 0xFFFFFF; }
            } else {
                int k = depth == 16 ? 2 : 1; const u8 *q = r + x * ch * k;
                int c0 = q[0], c1 = ch > 1 ? q[k] : 0, c2 = ch > 2 ? q[2 * k] : 0, c3 = ch > 3 ? q[3 * k] : 255;
                if (ct == 3) v = pal[c0];
                else if (ct == 0) { v = 0xFF000000u | (u32)c0 * 0x010101u; int raw16 = depth == 16 ? (q[0] << 8 | q[1]) : c0; if (raw16 == trns_g) v &= 0xFFFFFF; }
                else if (ct == 4) v = (u32)c1 << 24 | (u32)c0 * 0x010101u;
                else if (ct == 2) { v = 0xFF000000u | (u32)c0 << 16 | (u32)c1 << 8 | (u32)c2;
                                    if (depth == 8 && c0 == trns_r && c1 == trns_gg && c2 == trns_b) v &= 0xFFFFFF; }
                else v = (u32)c3 << 24 | (u32)c0 << 16 | (u32)c1 << 8 | (u32)c2;
            }
            if ((v >> 24) != 255) im->alpha = 1;
            o[x] = v;
        }
    }
    img_free(z); img_free(raw);
    return 0;
}

// ======================= GIF =======================
static int gif_decode(const u8 *d, int n, struct image *im) {
    if (n < 13 || !tag4(d, "GIF8")) return -1;
    int w = d[6] | d[7] << 8, h = d[8] | d[9] << 8, fl = d[10], p = 13;
    if (w <= 0 || h <= 0 || (long)w * h > 12000000) return -1;
    u32 gct[256], lct[256]; int trans = -1;
    for (int i = 0; i < 256; i++) gct[i] = 0xFF000000;
    if (fl & 0x80) { int k = 2 << (fl & 7); if (p + 3 * k > n) return -1; for (int i = 0; i < k; i++) gct[i] = 0xFF000000u | (u32)d[p+3*i] << 16 | (u32)d[p+3*i+1] << 8 | d[p+3*i+2]; p += 3 * k; }
    im->px = img_alloc((u64)w * h * 4); if (!im->px) return -1;
    im->w = w; im->h = h; im->alpha = 0;
    while (p < n) {
        if (d[p] == 0x21) {                              // extensiones (transparencia)
            if (p + 2 < n && d[p + 1] == 0xF9 && p + 7 < n && (d[p + 3] & 1)) trans = d[p + 6];
            p += 2; while (p < n && d[p]) p += d[p] + 1; p++; continue;
        }
        if (d[p] != 0x2C) break;
        if (p + 10 > n) return -1;
        int fx = d[p+1] | d[p+2] << 8, fy = d[p+3] | d[p+4] << 8, fw = d[p+5] | d[p+6] << 8, fh = d[p+7] | d[p+8] << 8, lf = d[p+9];
        p += 10;
        u32 *ct = gct;
        if (lf & 0x80) { int k = 2 << (lf & 7); if (p + 3 * k > n) return -1; for (int i = 0; i < k; i++) lct[i] = 0xFF000000u | (u32)d[p+3*i] << 16 | (u32)d[p+3*i+1] << 8 | d[p+3*i+2]; p += 3 * k; ct = lct; }
        int interlaced = lf & 0x40;
        if (p >= n) return -1;
        int mcs = d[p++]; if (mcs < 2 || mcs > 8) return -1;
        // juntar los sub-bloques
        int tot = 0, q = p; while (q < n && d[q]) { tot += d[q]; q += d[q] + 1; }
        u8 *z = img_alloc((u64)tot + 4); if (!z) return -1;
        int zl = 0; while (p < n && d[p]) { int l = d[p]; for (int i = 0; i < l && p + 1 + i < n; i++) z[zl++] = d[p + 1 + i]; p += l + 1; }
        p++;
        // LZW
        static u16 pre[4096]; static u8 suf[4096], stk[4097];
        int clear = 1 << mcs, eoi = clear + 1, avail = clear + 2, csz = mcs + 1, old = -1; u8 first = 0;
        u32 bb = 0; int bn = 0, zp = 0; long pix = 0, total = (long)fw * fh;
        for (int i = 0; i < clear; i++) { pre[i] = 0; suf[i] = (u8)i; }
        int pass = 0, row = 0;
        while (pix < total) {
            while (bn < csz) { if (zp >= zl) goto done; bb |= (u32)z[zp++] << bn; bn += 8; }
            int code = (int)(bb & ((1u << csz) - 1)); bb >>= csz; bn -= csz;
            if (code == clear) { csz = mcs + 1; avail = clear + 2; old = -1; continue; }
            if (code == eoi) break;
            int in = code, sp = 0;
            if (old < 0) { if (code >= clear) break; stk[sp++] = (u8)code; first = (u8)code; old = code; }
            else {
                if (code > avail) break;
                if (code == avail) { stk[sp++] = first; code = old; }
                while (code >= clear && sp < 4096) { stk[sp++] = suf[code]; code = pre[code]; }
                first = (u8)code; stk[sp++] = first;
                if (avail < 4096) { pre[avail] = (u16)old; suf[avail] = first; avail++; if (avail == (1 << csz) && csz < 12) csz++; }
                old = in;
            }
            while (sp && pix < total) {
                int c = stk[--sp];
                int x = (int)(pix % fw), yl = (int)(pix / fw), y = yl;
                if (interlaced) {
                    static const int st[4] = { 0, 4, 2, 1 }, inc[4] = { 8, 8, 4, 2 };
                    if (x == 0 && pix) { row += inc[pass]; while (row >= fh && pass < 3) { pass++; row = st[pass]; } }
                    y = row;
                }
                int X = fx + x, Y = fy + y;
                if (X < w && Y < h) { u32 v = c == trans ? 0 : ct[c]; if (c == trans) im->alpha = 1; im->px[(long)Y * w + X] = v; }
                pix++;
            }
        }
    done:
        if (!im->alpha) { /* fondo: transparente donde no se pintó */ }
        return 0;                                          // solo el primer fotograma
    }
    return 0;
}

// ======================= JPEG baseline =======================
static const u8 zz[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
                           35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
struct jh { u8 len[16]; u8 val[256]; u16 code[256]; u8 size[256]; int n; u16 maxc[17]; int valptr[17]; u16 minc[17]; };
struct jc { int id, h, v, tq, td, ta, pred; u8 *data; int bw, bh; };
struct jpg {
    const u8 *p, *e; u32 bits; int nb; int err;
    u16 q[4][64]; struct jh dc[4], ac[4]; struct jc c[3]; int nc, w, h, hmax, vmax, rst;
};
static void jh_build(struct jh *h) {
    int k = 0, code = 0;
    for (int l = 1; l <= 16; l++) {
        h->valptr[l] = k; h->minc[l] = (u16)code;
        for (int i = 0; i < h->len[l - 1]; i++) { h->code[k] = (u16)code; h->size[k] = (u8)l; k++; code++; }
        h->maxc[l] = h->len[l - 1] ? (u16)(code - 1) : 0xFFFF;
        if (!h->len[l - 1]) h->maxc[l] = 0;
        code <<= 1;
    }
    h->n = k;
}
static int jbit(struct jpg *j) {
    if (!j->nb) {
        if (j->p >= j->e) { j->err = 1; return 0; }
        u8 b = *j->p++;
        if (b == 0xFF) { u8 b2 = j->p < j->e ? *j->p : 0; if (b2 == 0) j->p++; else { j->p--; j->err = 2; return 0; } }
        j->bits = b; j->nb = 8;
    }
    j->nb--; return (j->bits >> j->nb) & 1;
}
static int jdec(struct jpg *j, struct jh *h) {
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = code << 1 | jbit(j);
        if (j->err) return -1;
        if (h->len[l - 1] && code <= h->maxc[l] && code >= h->minc[l]) return h->val[h->valptr[l] + code - h->minc[l]];
    }
    j->err = 3; return -1;
}
static int jrecv(struct jpg *j, int s) {
    if (!s) return 0;
    int v = 0; for (int i = 0; i < s; i++) v = v << 1 | jbit(j);
    if (v < (1 << (s - 1))) v -= (1 << s) - 1;
    return v;
}
// IDCT entera separable: tabla C(u)·cos((2x+1)uπ/16)·4096, calculada sin coma flotante
static int cst[8][8], cst_ok;
static void idct(int *in, u8 *out, int stride) {
    if (!cst_ok) {
        static const int T[9] = { 4096, 4017, 3784, 3406, 2896, 2276, 1567, 799, 0 };   // cos(kπ/16)·4096
        for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) {
            int k = ((2 * x + 1) * u) % 32, c;
            c = k <= 8 ? T[k] : k <= 16 ? -T[16 - k] : k <= 24 ? -T[k - 16] : T[32 - k];
            cst[x][u] = u ? c : c * 2896 / 4096;
        }
        cst_ok = 1;
    }
    int tmp[64];
    for (int v = 0; v < 8; v++)                              // filas: frecuencia horizontal -> x
        for (int x = 0; x < 8; x++) {
            long s = 0; for (int u = 0; u < 8; u++) s += (long)cst[x][u] * in[v * 8 + u];
            tmp[v * 8 + x] = (int)(s >> 12);
        }
    for (int x = 0; x < 8; x++)                              // columnas: frecuencia vertical -> y
        for (int y = 0; y < 8; y++) {
            long s = 0; for (int v = 0; v < 8; v++) s += (long)cst[y][v] * tmp[v * 8 + x];
            int val = (int)((s >> 12) / 4) + 128;
            out[y * stride + x] = (u8)(val < 0 ? 0 : val > 255 ? 255 : val);
        }
}
static int jpeg_decode(const u8 *d, int n, struct image *im) {
    static struct jpg J; struct jpg *j = &J;
    for (int i = 0; i < (int)sizeof J; i++) ((u8 *)j)[i] = 0;
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return -1;
    int p = 2;
    while (p + 4 <= n) {
        if (d[p] != 0xFF) { p++; continue; }
        int m = d[p + 1]; p += 2;
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01 || m == 0xFF) { if (m == 0xFF) p--; continue; }
        if (p + 2 > n) return -1;
        int len = d[p] << 8 | d[p + 1];
        if (len < 2 || p + len > n) return -1;
        const u8 *s = d + p + 2; int sl = len - 2;
        if (m == 0xDB) {
            for (int o = 0; o + 65 <= sl; ) { int pq = s[o] >> 4, tq = s[o] & 3; o++;
                for (int i = 0; i < 64; i++) { j->q[tq][zz[i]] = pq ? (u16)(s[o] << 8 | s[o + 1]) : s[o]; o += pq ? 2 : 1; } }
        } else if (m == 0xC4) {
            for (int o = 0; o + 17 <= sl; ) {
                int tc = s[o] >> 4, th = s[o] & 3; struct jh *h = tc ? &j->ac[th] : &j->dc[th];
                int tot = 0; for (int i = 0; i < 16; i++) { h->len[i] = s[o + 1 + i]; tot += h->len[i]; }
                if (tot > 256 || o + 17 + tot > sl) return -1;
                for (int i = 0; i < tot; i++) h->val[i] = s[o + 17 + i];
                jh_build(h); o += 17 + tot;
            }
        } else if (m == 0xC0 || m == 0xC1) {
            if (sl < 6) return -1;
            j->h = s[1] << 8 | s[2]; j->w = s[3] << 8 | s[4]; j->nc = s[5];
            if (j->nc != 1 && j->nc != 3) return -1;
            if (j->w <= 0 || j->h <= 0 || (long)j->w * j->h > 12000000 || sl < 6 + 3 * j->nc) return -1;
            for (int i = 0; i < j->nc; i++) { j->c[i].id = s[6 + 3*i]; j->c[i].h = s[7 + 3*i] >> 4; j->c[i].v = s[7 + 3*i] & 15; j->c[i].tq = s[8 + 3*i] & 3;
                if (j->c[i].h < 1 || j->c[i].v < 1 || j->c[i].h > 2 || j->c[i].v > 2) return -1;
                if (j->c[i].h > j->hmax) j->hmax = j->c[i].h;
                if (j->c[i].v > j->vmax) j->vmax = j->c[i].v; }
        } else if (m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            return -2;                                           // progresivo u otros: no soportado aún
        } else if (m == 0xDD) { j->rst = s[0] << 8 | s[1];
        } else if (m == 0xDA) {
            if (!j->nc) return -1;
            int ns = s[0];
            for (int i = 0; i < ns; i++) { int id = s[1 + 2*i]; for (int k = 0; k < j->nc; k++) if (j->c[k].id == id) { j->c[k].td = s[2 + 2*i] >> 4; j->c[k].ta = s[2 + 2*i] & 3; } }
            p += len;
            int mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax), mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
            for (int k = 0; k < j->nc; k++) {
                j->c[k].bw = mcux * j->c[k].h * 8; j->c[k].bh = mcuy * j->c[k].v * 8;
                j->c[k].data = img_alloc((u64)j->c[k].bw * j->c[k].bh); if (!j->c[k].data) return -1;
            }
            j->p = d + p; j->e = d + n;
            int left = j->rst;
            for (int my = 0; my < mcuy; my++)
                for (int mx = 0; mx < mcux; mx++) {
                    if (j->rst && left-- == 0) {                    // marcador de reinicio
                        j->nb = 0; j->err = 0;
                        while (j->p + 1 < j->e && !(j->p[0] == 0xFF && j->p[1] >= 0xD0 && j->p[1] <= 0xD7)) j->p++;
                        j->p += 2; for (int k = 0; k < j->nc; k++) j->c[k].pred = 0; left = j->rst - 1;
                    }
                    for (int k = 0; k < j->nc; k++) {
                        struct jc *c = &j->c[k];
                        for (int by = 0; by < c->v; by++) for (int bx = 0; bx < c->h; bx++) {
                            int blk[64]; for (int i = 0; i < 64; i++) blk[i] = 0;
                            int t = jdec(j, &j->dc[c->td]); if (t < 0) goto end;
                            c->pred += jrecv(j, t); blk[0] = c->pred * j->q[c->tq][0];
                            for (int i = 1; i < 64; ) {
                                int rs = jdec(j, &j->ac[c->ta]); if (rs < 0) goto end;
                                int r = rs >> 4, sz = rs & 15;
                                if (!sz) { if (r != 15) break; i += 16; continue; }
                                i += r; if (i > 63) break;
                                blk[zz[i]] = jrecv(j, sz) * j->q[c->tq][zz[i]]; i++;
                            }
                            idct(blk, c->data + (long)((my * c->v + by) * 8) * c->bw + (mx * c->h + bx) * 8, c->bw);
                        }
                    }
                }
        end:
            im->w = j->w; im->h = j->h; im->alpha = 0;
            im->px = img_alloc((u64)j->w * j->h * 4); if (!im->px) return -1;
            for (int y = 0; y < j->h; y++)
                for (int x = 0; x < j->w; x++) {
                    int Y = 0, Cb = 128, Cr = 128;
                    for (int k = 0; k < j->nc; k++) {
                        struct jc *c = &j->c[k];
                        int sx = x * c->h / j->hmax, sy = y * c->v / j->vmax;
                        int v = c->data[(long)sy * c->bw + sx];
                        if (k == 0) Y = v; else if (k == 1) Cb = v; else Cr = v;
                    }
                    int R = Y + ((91881 * (Cr - 128)) >> 16), G = Y - ((22554 * (Cb - 128) + 46802 * (Cr - 128)) >> 16), B = Y + ((116130 * (Cb - 128)) >> 16);
                    R = R < 0 ? 0 : R > 255 ? 255 : R; G = G < 0 ? 0 : G > 255 ? 255 : G; B = B < 0 ? 0 : B > 255 ? 255 : B;
                    im->px[(long)y * j->w + x] = 0xFF000000u | (u32)R << 16 | (u32)G << 8 | (u32)B;
                }
            return 0;
        }
        p += len;
    }
    return -1;
}

// ======================= entrada común =======================
int img_decode(const u8 *d, int n, struct image *im) {
    im->px = 0; im->w = im->h = 0;
    if (n >= 8 && d[0] == 0x89 && d[1] == 'P') return png_decode(d, n, im);
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) return jpeg_decode(d, n, im);
    if (n >= 6 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F') return gif_decode(d, n, im);
    return -3;                                                // WebP, SVG...: aún no
}
