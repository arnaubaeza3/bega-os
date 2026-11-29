// Bega OS — WebP sin pérdida (VP8L), escrito desde cero. Creado por Arnau.
//
// Los píxeles van comprimidos con códigos de Huffman (5 por grupo: verde+longitudes+caché, rojo,
// azul, alfa y distancia), con copias hacia atrás (como LZ77) y una caché de colores recientes.
// Antes de comprimir, la imagen pasa por hasta 4 transformaciones que aquí se deshacen al revés:
// predicción, color cruzado, restar el verde e índice de colores (paleta).
#include <stdlib.h>
#include <string.h>

struct br { const unsigned char *p; int n, pos; unsigned long long buf; int nb; int eos; };
static void br_fill(struct br *b) { while (b->nb <= 56) { b->buf |= (unsigned long long)(b->pos < b->n ? b->p[b->pos] : 0) << b->nb; if (b->pos >= b->n) b->eos++; b->pos++; b->nb += 8; } }
static unsigned rb(struct br *b, int n) {
    if (!n) return 0;
    if (b->nb < n) br_fill(b);
    unsigned v = (unsigned)(b->buf & ((1ull << n) - 1)); b->buf >>= n; b->nb -= n; return v;
}

// ---------------- Huffman ----------------
#define HB 9
struct huff { int single; unsigned short *tab; int *sym; short cnt[16], first_idx[16]; int nsym; };
static void huff_free(struct huff *h) { free(h->tab); free(h->sym); h->tab = 0; h->sym = 0; }
static int huff_build(struct huff *h, const unsigned char *len, int n) {
    memset(h, 0, sizeof *h);
    int nz = 0, last = 0;
    for (int i = 0; i < n; i++) if (len[i]) { nz++; last = i; h->cnt[len[i]]++; }
    if (nz == 0) { h->single = 1; h->nsym = 0; return 0; }
    if (nz == 1) { h->single = 1; h->nsym = last; return 0; }
    h->sym = malloc(sizeof(int) * (size_t)nz);
    h->tab = malloc(sizeof(unsigned short) * (1u << HB));
    if (!h->sym || !h->tab) return -1;
    // comprobar que el código es completo
    int left = 1; for (int l = 1; l < 16; l++) { left = left * 2 - h->cnt[l]; if (left < 0) return -1; }
    if (left) return -1;
    int idx = 0; for (int l = 1; l < 16; l++) { h->first_idx[l] = (short)idx; idx += h->cnt[l]; }
    int fill[16]; memcpy(fill, (int[16]){0}, sizeof fill);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[h->first_idx[len[i]] + fill[len[i]]++] = i;
    for (unsigned i = 0; i < (1u << HB); i++) h->tab[i] = 0xFFFF;
    // tabla rápida para códigos de hasta HB bits (los bits llegan del más significativo al menos)
    int code = 0; idx = 0;
    for (int l = 1; l < 16; l++) {
        for (int k = 0; k < h->cnt[l]; k++, code++, idx++) {
            if (l > HB) continue;
            int rev = 0; for (int b = 0; b < l; b++) if (code >> b & 1) rev |= 1 << (l - 1 - b);
            for (int r = rev; r < (1 << HB); r += 1 << l) h->tab[r] = (unsigned short)(idx | l << 12);
        }
        code <<= 1;
    }
    h->nsym = nz;
    return 0;
}
static int huff_read(struct br *b, struct huff *h) {
    if (h->single) return h->nsym;
    if (b->nb < 16) br_fill(b);
    unsigned e = h->tab[b->buf & ((1u << HB) - 1)];
    if (e != 0xFFFF) { int l = e >> 12; b->buf >>= l; b->nb -= l; return h->sym[e & 0xFFF]; }
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)rb(b, 1);
        int c = h->cnt[l];
        if (code - first < c) return h->sym[idx + code - first];
        idx += c; first = (first + c) << 1; code <<= 1;
    }
    return 0;
}

static const unsigned char CLORDER[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static int read_code(struct br *b, int alpha, struct huff *h) {
    unsigned char *len = calloc((size_t)alpha, 1); int r = -1;
    if (!len) return -1;
    if (rb(b, 1)) {                                                 // código simple: 1 o 2 símbolos
        int ns = (int)rb(b, 1) + 1, first8 = (int)rb(b, 1);
        int s0 = (int)rb(b, first8 ? 8 : 1);
        if (s0 < alpha) len[s0] = 1;
        if (ns == 2) { int s1 = (int)rb(b, 8); if (s1 < alpha) len[s1] = 1; }
        if (ns == 1) { memset(h, 0, sizeof *h); h->single = 1; h->nsym = s0; free(len); return 0; }
        r = huff_build(h, len, alpha); free(len); return r;
    }
    unsigned char cl[19] = { 0 };
    int ncl = 4 + (int)rb(b, 4);
    for (int i = 0; i < ncl && i < 19; i++) cl[CLORDER[i]] = (unsigned char)rb(b, 3);
    struct huff ch; if (huff_build(&ch, cl, 19)) { huff_free(&ch); free(len); return -1; }
    int maxs = alpha;
    if (rb(b, 1)) { int nb = 2 + 2 * (int)rb(b, 3); maxs = 2 + (int)rb(b, nb); if (maxs > alpha) goto out; }
    int prev = 8;
    for (int s = 0; s < alpha; ) {
        if (maxs-- == 0) break;
        int c = huff_read(b, &ch);
        if (c < 16) { len[s++] = (unsigned char)c; if (c) prev = c; }
        else {
            int rep, val = 0;
            if (c == 16) { rep = 3 + (int)rb(b, 2); val = prev; }
            else if (c == 17) rep = 3 + (int)rb(b, 3);
            else rep = 11 + (int)rb(b, 7);
            if (s + rep > alpha) goto out;
            while (rep--) len[s++] = (unsigned char)val;
        }
    }
    r = huff_build(h, len, alpha);
out:
    huff_free(&ch); free(len);
    return r;
}

// ---------------- Flujo de imagen ----------------
static const unsigned char PLANE[120] = {
    0x18,0x07,0x17,0x19,0x28,0x06,0x27,0x29,0x16,0x1a,0x26,0x2a,0x38,0x05,0x37,0x39,0x15,0x1b,0x36,0x3a,
    0x25,0x2b,0x48,0x04,0x47,0x49,0x14,0x1c,0x35,0x3b,0x46,0x4a,0x24,0x2c,0x58,0x45,0x4b,0x34,0x3c,0x03,
    0x57,0x59,0x13,0x1d,0x56,0x5a,0x23,0x2d,0x44,0x4c,0x55,0x5b,0x33,0x3d,0x68,0x02,0x67,0x69,0x12,0x1e,
    0x66,0x6a,0x22,0x2e,0x54,0x5c,0x43,0x4d,0x65,0x6b,0x32,0x3e,0x78,0x01,0x77,0x79,0x53,0x5d,0x11,0x1f,
    0x64,0x6c,0x42,0x4e,0x76,0x7a,0x21,0x2f,0x75,0x7b,0x31,0x3f,0x63,0x6d,0x52,0x5e,0x00,0x74,0x7c,0x41,
    0x4f,0x10,0x20,0x62,0x6e,0x30,0x73,0x7d,0x51,0x5f,0x40,0x72,0x7e,0x61,0x6f,0x50,0x71,0x7f,0x60,0x70 };
static int prefix_val(struct br *b, int sym) {
    if (sym < 4) return sym + 1;
    int eb = (sym - 2) >> 1; int off = (2 + (sym & 1)) << eb;
    return off + (int)rb(b, eb) + 1;
}

static int decode_stream(struct br *b, int w, int h, int level0, unsigned **out);

static int read_entropy_image(struct br *b, int w, int h, unsigned **out) { return decode_stream(b, w, h, 0, out); }

static int decode_stream(struct br *b, int w, int h, int level0, unsigned **out) {
    int cache_bits = 0;
    if (rb(b, 1)) { cache_bits = (int)rb(b, 4); if (cache_bits < 1 || cache_bits > 11) return -1; }
    int pbits = 0, ngroups = 1, pw = 0; unsigned *meta = 0;
    if (level0 && rb(b, 1)) {
        pbits = (int)rb(b, 3) + 2;
        pw = (w + (1 << pbits) - 1) >> pbits; int ph = (h + (1 << pbits) - 1) >> pbits;
        if (read_entropy_image(b, pw, ph, &meta)) return -1;
        for (long i = 0; i < (long)pw * ph; i++) { int g = (int)(meta[i] >> 8 & 0xFFFF); if (g + 1 > ngroups) ngroups = g + 1; }
    }
    int csize = cache_bits ? 1 << cache_bits : 0;
    struct huff *H = calloc((size_t)ngroups * 5, sizeof *H);
    unsigned *px = malloc((size_t)w * h * 4), *cache = csize ? calloc((size_t)csize, 4) : 0;
    int ret = -1;
    if (!H || !px || (csize && !cache)) goto done;
    for (int g = 0; g < ngroups; g++) {
        int al[5] = { 256 + 24 + csize, 256, 256, 256, 40 };
        for (int k = 0; k < 5; k++) if (read_code(b, al[k], &H[g * 5 + k])) goto done;
    }
    long total = (long)w * h, pos = 0, cached = 0;
    struct huff *cur = H;
    while (pos < total) {
        if (b->eos > 8) goto done;
        int x = (int)(pos % w), y = (int)(pos / w);
        if (meta && (x & ((1 << pbits) - 1)) == 0) cur = H + 5 * (int)(meta[(y >> pbits) * pw + (x >> pbits)] >> 8 & 0xFFFF);
        int s = huff_read(b, &cur[0]);
        if (s < 256) {
            int r = huff_read(b, &cur[1]), bl = huff_read(b, &cur[2]), a = huff_read(b, &cur[3]);
            px[pos++] = (unsigned)a << 24 | (unsigned)r << 16 | (unsigned)s << 8 | (unsigned)bl;
        } else if (s < 256 + 24) {
            int len = prefix_val(b, s - 256);
            int ds = huff_read(b, &cur[4]);
            int dc = prefix_val(b, ds), dist;
            if (dc > 120) dist = dc - 120;
            else { int c = PLANE[dc - 1]; dist = (c >> 4) * w + (8 - (c & 15)); if (dist < 1) dist = 1; }
            if (dist > pos || pos + len > total) goto done;
            for (int i = 0; i < len; i++, pos++) px[pos] = px[pos - dist];
            if (meta) {                                             // la copia puede cruzar de bloque: recalcular el grupo
                int nx = (int)(pos % w), ny = (int)(pos / w);
                if (pos < total) cur = H + 5 * (int)(meta[(ny >> pbits) * pw + (nx >> pbits)] >> 8 & 0xFFFF);
            }
        } else {
            int k = s - 280;
            if (!cache || k >= csize) goto done;
            while (cached < pos) { unsigned c = px[cached++]; cache[(0x1e35a7bdu * c) >> (32 - cache_bits)] = c; }
            px[pos++] = cache[k];
        }
        if (cache) while (cached < pos) { unsigned c = px[cached++]; cache[(0x1e35a7bdu * c) >> (32 - cache_bits)] = c; }
    }
    ret = 0;
done:
    if (H) for (int i = 0; i < ngroups * 5; i++) huff_free(&H[i]);
    free(H); free(cache); free(meta);
    if (ret) free(px); else *out = px;
    return ret;
}

// ---------------- Transformaciones ----------------
static unsigned add_px(unsigned a, unsigned b) {
    unsigned ag = (a & 0xFF00FF00u) + (b & 0xFF00FF00u), rb_ = (a & 0x00FF00FFu) + (b & 0x00FF00FFu);
    return (ag & 0xFF00FF00u) | (rb_ & 0x00FF00FFu);
}
static unsigned avg2(unsigned a, unsigned b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }
static int cl8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static unsigned sel(unsigned L, unsigned T, unsigned TL) {
    int pl = 0, pt = 0;
    for (int s = 0; s < 32; s += 8) {
        int l = L >> s & 255, t = T >> s & 255, tl = TL >> s & 255;
        pl += abs(t - tl); pt += abs(l - tl);                       // |pred - L| = |T - TL|, |pred - T| = |L - TL|
    }
    return pl < pt ? L : T;
}
static unsigned casf(unsigned a, unsigned b, unsigned c) {
    unsigned r = 0; for (int s = 0; s < 32; s += 8) r |= (unsigned)cl8((int)(a >> s & 255) + (int)(b >> s & 255) - (int)(c >> s & 255)) << s; return r;
}
static unsigned cash(unsigned a, unsigned b) {
    unsigned r = 0; for (int s = 0; s < 32; s += 8) { int x = a >> s & 255, y = b >> s & 255; r |= (unsigned)cl8(x + (x - y) / 2) << s; } return r;
}
static void inv_predict(unsigned *px, int w, int h, int bits, const unsigned *mi) {
    int mw = (w + (1 << bits) - 1) >> bits;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        unsigned *p = px + (long)y * w + x, pr;
        if (y == 0) pr = x ? p[-1] : 0xFF000000u;
        else if (x == 0) pr = p[-w];
        else {
            unsigned L = p[-1], T = p[-w], TL = p[-w - 1], TR = p[-w + 1];
            int m = (int)(mi[(y >> bits) * mw + (x >> bits)] >> 8 & 15);
            switch (m) {
            case 0: pr = 0xFF000000u; break; case 1: pr = L; break; case 2: pr = T; break; case 3: pr = TR; break;
            case 4: pr = TL; break; case 5: pr = avg2(avg2(L, TR), T); break; case 6: pr = avg2(L, TL); break;
            case 7: pr = avg2(L, T); break; case 8: pr = avg2(TL, T); break; case 9: pr = avg2(T, TR); break;
            case 10: pr = avg2(avg2(L, TL), avg2(T, TR)); break; case 11: pr = sel(L, T, TL); break;
            case 12: pr = casf(L, T, TL); break; case 13: pr = cash(avg2(L, T), TL); break; default: pr = 0xFF000000u;
            }
        }
        *p = add_px(*p, pr);
    }
}
static int ctd(int t, int c) { return ((signed char)t * (signed char)c) >> 5; }
static void inv_cross(unsigned *px, int w, int h, int bits, const unsigned *mi) {
    int mw = (w + (1 << bits) - 1) >> bits;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        unsigned m = mi[(y >> bits) * mw + (x >> bits)], *p = px + (long)y * w + x;
        int g2r = m & 255, g2b = m >> 8 & 255, r2b = m >> 16 & 255;
        int a = *p >> 24, r = *p >> 16 & 255, g = *p >> 8 & 255, bl = *p & 255;
        r = (r + ctd(g2r, g)) & 255;
        bl = (bl + ctd(g2b, g)) & 255; bl = (bl + ctd(r2b, r)) & 255;
        *p = (unsigned)a << 24 | (unsigned)r << 16 | (unsigned)g << 8 | (unsigned)bl;
    }
}

struct tf { int type, bits, w; unsigned *data; int n; };

static int decode_image(struct br *b, int w, int h, unsigned **out) {
    struct tf T[4]; int nt = 0, xs = w, ret = -1; unsigned *px = 0;
    while (rb(b, 1)) {
        if (nt >= 4) goto out;
        struct tf *t = &T[nt]; memset(t, 0, sizeof *t);
        t->type = (int)rb(b, 2); t->w = xs;
        for (int i = 0; i < nt; i++) if (T[i].type == t->type) goto out;
        nt++;
        if (t->type == 0 || t->type == 1) {
            t->bits = (int)rb(b, 3) + 2;
            int bw = (xs + (1 << t->bits) - 1) >> t->bits, bh = (h + (1 << t->bits) - 1) >> t->bits;
            if (read_entropy_image(b, bw, bh, &t->data)) goto out;
        } else if (t->type == 3) {
            int n = (int)rb(b, 8) + 1; t->n = n;
            if (read_entropy_image(b, n, 1, &t->data)) goto out;
            for (int i = 1; i < n; i++) t->data[i] = add_px(t->data[i], t->data[i - 1]);
            t->bits = n <= 2 ? 3 : n <= 4 ? 2 : n <= 16 ? 1 : 0;
            xs = (xs + (1 << t->bits) - 1) >> t->bits;
        }
    }
    if (decode_stream(b, xs, h, 1, &px)) goto out;
    for (int i = nt - 1; i >= 0; i--) {
        struct tf *t = &T[i];
        if (t->type == 0) inv_predict(px, t->w, h, t->bits, t->data);
        else if (t->type == 1) inv_cross(px, t->w, h, t->bits, t->data);
        else if (t->type == 2) for (long k = 0; k < (long)t->w * h; k++) { unsigned p = px[k], g = p >> 8 & 255; px[k] = (p & 0xFF00FF00u) | (((p >> 16 & 255) + g) & 255) << 16 | (((p & 255) + g) & 255); }
        else {
            unsigned *o = malloc((size_t)t->w * h * 4);
            if (!o) goto out;
            int bits = t->bits, per = 1 << bits, bpp = 8 >> bits, mask = (1 << bpp) - 1, pw = (t->w + per - 1) >> bits;
            for (int y = 0; y < h; y++) for (int x = 0; x < t->w; x++) {
                int idx = (int)(px[(long)y * pw + (x >> bits)] >> 8 & 255);
                if (bits) idx = idx >> ((x & (per - 1)) * bpp) & mask;
                o[(long)y * t->w + x] = idx < t->n ? t->data[idx] : 0;
            }
            free(px); px = o;
        }
    }
    ret = 0; *out = px; px = 0;
out:
    for (int i = 0; i < nt; i++) free(T[i].data);
    free(px);
    return ret;
}

int webp_lossless(const unsigned char *d, int n, int *w, int *h, unsigned **px) {
    if (n < 5 || d[0] != 0x2f) return -1;
    struct br b = { d + 1, n - 1, 0, 0, 0, 0 };
    int W = (int)rb(&b, 14) + 1, Hh = (int)rb(&b, 14) + 1; rb(&b, 1);
    if (rb(&b, 3) != 0) return -1;
    if ((long)W * Hh > 40l * 1000 * 1000) return -1;
    if (decode_image(&b, W, Hh, px)) return -1;
    *w = W; *h = Hh;
    return 0;
}

int webp_lossless_alpha(const unsigned char *d, int n, int w, int h, unsigned char *out) {
    struct br b = { d, n, 0, 0, 0, 0 }; unsigned *px;
    if (decode_image(&b, w, h, &px)) return -1;
    for (long i = 0; i < (long)w * h; i++) out[i] = (unsigned char)(px[i] >> 8);
    free(px);
    return 0;
}
