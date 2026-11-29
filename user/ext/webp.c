// Bega OS — lector de imágenes WebP escrito desde cero. Creado por Arnau.
//
// Un WebP es un contenedor RIFF con uno de estos trozos:
//   "VP8 "  imagen con pérdida (un fotograma clave de VP8, RFC 6386)
//   "VP8L"  imagen sin pérdida (lo decodifica webp_lossless.c)
//   "VP8X"  cabecera ampliada: puede traer "ALPH" (transparencia) + "VP8 ", o una animación (ANMF)
// VP8 en resumen: la imagen va en bloques de 16x16 (macrobloques). Cada uno se "adivina" a partir de
// los píxeles de arriba y de la izquierda (predicción) y luego se le suma la diferencia, que viaja
// como coeficientes de una transformada (DCT 4x4) comprimidos con un codificador aritmético binario.
// Al final se pasa un filtro que suaviza los bordes entre bloques.
#include <stdlib.h>
#include <string.h>
#include "vp8tab.h"

int webp_lossless(const unsigned char *d, int n, int *w, int *h, unsigned **px);          // webp_lossless.c
int webp_lossless_alpha(const unsigned char *d, int n, int w, int h, unsigned char *out);   // canal alfa (ALPH)

// ---------------- Decodificador aritmético binario ----------------
struct bd { const unsigned char *p, *end; unsigned value; int range, bits; };
static void bd_init(struct bd *b, const unsigned char *p, int n) {
    b->p = p; b->end = p + n; b->value = 0; b->range = 255; b->bits = -8;
    for (int i = 0; i < 2; i++) { b->value = b->value << 8 | (b->p < b->end ? *b->p++ : 0); }
    b->bits = 0;
}
static int bd_bool(struct bd *b, int prob) {
    unsigned split = 1 + (((unsigned)(b->range - 1) * (unsigned)prob) >> 8);
    unsigned big = split << 8; int r;
    if (b->value >= big) { r = 1; b->range -= (int)split; b->value -= big; }
    else { r = 0; b->range = (int)split; }
    while (b->range < 128) {
        b->value <<= 1; b->range <<= 1;
        if (++b->bits == 8) { b->bits = 0; b->value |= (unsigned)(b->p < b->end ? *b->p++ : 0); }
    }
    return r;
}
static int bd_lit(struct bd *b, int n) { int v = 0; while (n--) v = v << 1 | bd_bool(b, 128); return v; }
static int bd_sig(struct bd *b, int n) { int v = bd_lit(b, n); return bd_bool(b, 128) ? -v : v; }
static int bd_opt(struct bd *b, int n) { return bd_bool(b, 128) ? bd_sig(b, n) : 0; }

// ---------------- Tablas ----------------
static const unsigned char DCQ[128] = {
    4,5,6,7,8,9,10,10,11,12,13,14,15,16,17,17,18,19,20,20,21,21,22,22,23,23,24,25,25,26,27,28,
    29,30,31,32,33,34,35,36,37,37,38,39,40,41,42,43,44,45,46,46,47,48,49,50,51,52,53,54,55,56,57,58,
    59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,76,77,78,79,80,81,82,83,84,85,86,87,88,89,
    91,93,95,96,98,100,101,102,104,106,108,110,112,114,116,118,122,124,126,128,130,132,134,136,138,140,143,145,148,151,154,157 };
static const unsigned short ACQ[128] = {
    4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,
    36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,60,62,64,66,68,70,72,74,76,
    78,80,82,84,86,88,90,92,94,96,98,100,102,104,106,108,110,112,114,116,119,122,125,128,131,134,137,140,143,146,149,152,
    155,158,161,164,167,170,173,177,181,185,189,193,197,201,205,209,213,217,221,225,229,234,239,245,249,254,259,264,269,274,279,284 };
static const unsigned char ZIGZAG[16] = { 0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15 };
static const unsigned char BANDS[17] = { 0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0 };
static const unsigned char CAT3[] = { 173, 148, 140, 0 }, CAT4[] = { 176, 155, 140, 135, 0 }, CAT5[] = { 180, 157, 141, 134, 130, 0 };
static const unsigned char CAT6[] = { 254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0 };
// modos 4x4 (en el orden en que están las tablas): CC=DC TM VE HE RD VR LD VL HD HU
enum { B_DC, B_TM, B_VE, B_HE, B_RD, B_VR, B_LD, B_VL, B_HD, B_HU };
static const signed char BTREE[18] = { -B_DC, 1, -B_TM, 2, -B_VE, 3, 4, 6, -B_HE, 5, -B_RD, -B_VR, -B_LD, 7, -B_VL, 8, -B_HD, -B_HU };
enum { M_DC, M_V, M_H, M_TM, M_B };          // modos 16x16 (y 8x8 para el color)

// ---------------- Estado de la imagen ----------------
struct seg { int q, lf; };
struct vp8 {
    int w, h, mbw, mbh;
    unsigned char prob[4][8][3][11];
    int seg_on, seg_map, seg_abs; int segq[4], seglf[4]; int segp[3];
    int simple, level, sharp, lf_adj; int ref_d[4], mode_d[4];
    int skip_on, skip_p;
    int q[4][6];                              // por segmento: y1dc y1ac y2dc y2ac uvdc uvac
    unsigned char *Y, *U, *V; int ys, uvs;    // planos (con margen)
    unsigned char *mbinfo;                    // por macrobloque: segmento | (4x4<<2) | (coefs<<3)
    struct bd part[8]; int nparts;
};

static int clip255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static int parse_header(struct vp8 *v, struct bd *b) {
    bd_lit(b, 1); bd_lit(b, 1);                                    // espacio de color, recorte
    v->seg_on = bd_lit(b, 1);
    if (v->seg_on) {
        v->seg_map = bd_lit(b, 1);
        int upd = bd_lit(b, 1);
        if (upd) {
            v->seg_abs = bd_lit(b, 1);
            for (int i = 0; i < 4; i++) v->segq[i] = bd_opt(b, 7);
            for (int i = 0; i < 4; i++) v->seglf[i] = bd_opt(b, 6);
        }
        if (v->seg_map) for (int i = 0; i < 3; i++) v->segp[i] = bd_bool(b, 128) ? bd_lit(b, 8) : 255;
    }
    v->simple = bd_lit(b, 1); v->level = bd_lit(b, 6); v->sharp = bd_lit(b, 3);
    v->lf_adj = bd_lit(b, 1);
    if (v->lf_adj && bd_lit(b, 1)) {
        for (int i = 0; i < 4; i++) if (bd_bool(b, 128)) v->ref_d[i] = bd_sig(b, 6);
        for (int i = 0; i < 4; i++) if (bd_bool(b, 128)) v->mode_d[i] = bd_sig(b, 6);
    }
    v->nparts = 1 << bd_lit(b, 2);
    int qi = bd_lit(b, 7), d[5];
    for (int i = 0; i < 5; i++) d[i] = bd_opt(b, 4);            // y1dc y2dc y2ac uvdc uvac
    for (int s = 0; s < 4; s++) {
        int q = qi;
        if (v->seg_on) q = v->seg_abs ? v->segq[s] : qi + v->segq[s];
#define QC(x) ((x) < 0 ? 0 : (x) > 127 ? 127 : (x))
        v->q[s][0] = DCQ[QC(q + d[0])];
        v->q[s][1] = ACQ[QC(q)];
        v->q[s][2] = DCQ[QC(q + d[1])] * 2;
        v->q[s][3] = ACQ[QC(q + d[2])] * 155 / 100; if (v->q[s][3] < 8) v->q[s][3] = 8;
        v->q[s][4] = DCQ[QC(q + d[3])]; if (v->q[s][4] > 132) v->q[s][4] = 132;
        v->q[s][5] = ACQ[QC(q + d[4])];
    }
    bd_lit(b, 1);                                                  // refrescar probabilidades (da igual: una sola imagen)
    memcpy(v->prob, CPROB0, sizeof v->prob);
    for (int i = 0; i < 4 * 8 * 3 * 11; i++) if (bd_bool(b, CUPD[i])) ((unsigned char *)v->prob)[i] = (unsigned char)bd_lit(b, 8);
    v->skip_on = bd_lit(b, 1);
    v->skip_p = v->skip_on ? bd_lit(b, 8) : 0;
    return 0;
}

// Coeficientes de un bloque 4x4. Devuelve la posición tras el último no nulo (0 = vacío).
static int coeffs(struct bd *b, unsigned char (*pr)[3][11], int ctx, int first, int dcq, int acq, short *out) {
    const unsigned char *p = pr[BANDS[first]][ctx];
    int n = first;
    for (; n < 16; n++) {
        if (!bd_bool(b, p[0])) return n;                           // fin del bloque
        while (!bd_bool(b, p[1])) {                                // ceros
            if (++n == 16) return 16;
            p = pr[BANDS[n]][0];
        }
        int v;
        if (!bd_bool(b, p[2])) { v = 1; p = pr[BANDS[n + 1]][1]; }
        else {
            if (!bd_bool(b, p[3])) {
                if (!bd_bool(b, p[4])) v = 2; else v = 3 + bd_bool(b, p[5]);
            } else if (!bd_bool(b, p[6])) {
                if (!bd_bool(b, p[7])) v = 5 + bd_bool(b, 159);
                else { v = 7 + 2 * bd_bool(b, 165); v += bd_bool(b, 145); }
            } else {
                const unsigned char *t; int base;
                if (!bd_bool(b, p[8])) { if (!bd_bool(b, p[9])) { t = CAT3; base = 11; } else { t = CAT4; base = 19; } }
                else { if (!bd_bool(b, p[10])) { t = CAT5; base = 35; } else { t = CAT6; base = 67; } }
                v = 0; while (*t) v = v * 2 + bd_bool(b, *t++);
                v += base;
            }
            p = pr[BANDS[n + 1]][2];
        }
        if (bd_bool(b, 128)) v = -v;
        out[ZIGZAG[n]] = (short)(v * (n ? acq : dcq));
    }
    return 16;
}

static void idct_add(short *in, unsigned char *dst, int stride) {
    int tmp[16];
    for (int i = 0; i < 4; i++) {
        int a = in[i] + in[8 + i], b = in[i] - in[8 + i];
        int c = ((in[4 + i] * 35468) >> 16) - (in[12 + i] + ((in[12 + i] * 20091) >> 16));
        int d = (in[4 + i] + ((in[4 + i] * 20091) >> 16)) + ((in[12 + i] * 35468) >> 16);
        tmp[i] = a + d; tmp[12 + i] = a - d; tmp[4 + i] = b + c; tmp[8 + i] = b - c;
    }
    for (int i = 0; i < 4; i++) {
        int *r = tmp + 4 * i;
        int a = r[0] + r[2], b = r[0] - r[2];
        int c = ((r[1] * 35468) >> 16) - (r[3] + ((r[3] * 20091) >> 16));
        int d = (r[1] + ((r[1] * 20091) >> 16)) + ((r[3] * 35468) >> 16);
        unsigned char *o = dst + i * stride;
        o[0] = (unsigned char)clip255(o[0] + ((a + d + 4) >> 3));
        o[3] = (unsigned char)clip255(o[3] + ((a - d + 4) >> 3));
        o[1] = (unsigned char)clip255(o[1] + ((b + c + 4) >> 3));
        o[2] = (unsigned char)clip255(o[2] + ((b - c + 4) >> 3));
    }
}
static void iwht(short *in, short *dc) {                          // los 16 DC de la luminancia
    int t[16];
    for (int i = 0; i < 4; i++) {
        int a = in[i] + in[12 + i], b = in[4 + i] + in[8 + i], c = in[4 + i] - in[8 + i], d = in[i] - in[12 + i];
        t[i] = a + b; t[4 + i] = c + d; t[8 + i] = a - b; t[12 + i] = d - c;
    }
    for (int i = 0; i < 4; i++) {
        int *r = t + 4 * i;
        int a = r[0] + r[3], b = r[1] + r[2], c = r[1] - r[2], d = r[0] - r[3];
        dc[4 * i + 0] = (short)((a + b + 3) >> 3); dc[4 * i + 1] = (short)((c + d + 3) >> 3);
        dc[4 * i + 2] = (short)((a - b + 3) >> 3); dc[4 * i + 3] = (short)((d - c + 3) >> 3);
    }
}

// Predicción de un bloque cuadrado (16 o 8). top/left ya tienen los valores de borde (127/129) si hace falta.
static void pred_big(unsigned char *dst, int st, int n, int mode, int has_top, int has_left) {
    const unsigned char *top = dst - st;
    if (mode == M_DC) {
        int s = 0, sh = n == 16 ? 4 : 3, v;
        if (has_top && has_left) { for (int i = 0; i < n; i++) s += top[i] + dst[i * st - 1]; v = (s + n) >> (sh + 1); }
        else if (has_top) { for (int i = 0; i < n; i++) s += top[i]; v = (s + n / 2) >> sh; }
        else if (has_left) { for (int i = 0; i < n; i++) s += dst[i * st - 1]; v = (s + n / 2) >> sh; }
        else v = 128;
        for (int y = 0; y < n; y++) memset(dst + y * st, v, (size_t)n);
    } else if (mode == M_V) {
        for (int y = 0; y < n; y++) memcpy(dst + y * st, top, (size_t)n);
    } else if (mode == M_H) {
        for (int y = 0; y < n; y++) memset(dst + y * st, dst[y * st - 1], (size_t)n);
    } else {                                                        // TM
        int p = top[-1];
        for (int y = 0; y < n; y++) { int l = dst[y * st - 1]; for (int x = 0; x < n; x++) dst[y * st + x] = (unsigned char)clip255(l + top[x] - p); }
    }
}
#define A3(a, b, c) ((unsigned char)(((a) + 2 * (b) + (c) + 2) >> 2))
#define A2(a, b) ((unsigned char)(((a) + (b) + 1) >> 1))
// Predicción 4x4. ar: los 4 píxeles de arriba a la derecha.
static void pred4(unsigned char *d, int st, int mode, const unsigned char *ar) {
    const unsigned char *T = d - st; int P = T[-1];
    int A[8] = { T[0], T[1], T[2], T[3], ar[0], ar[1], ar[2], ar[3] };
    int L[4] = { d[-1], d[st - 1], d[2 * st - 1], d[3 * st - 1] };
    int E[9] = { L[3], L[2], L[1], L[0], P, A[0], A[1], A[2], A[3] };
    unsigned char B[4][4];
    switch (mode) {
    case B_DC: { int v = 4; for (int i = 0; i < 4; i++) v += A[i] + L[i]; v >>= 3; memset(B, v, 16); break; }
    case B_TM: for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) B[r][c] = (unsigned char)clip255(L[r] + A[c] - P); break;
    case B_VE: for (int c = 0; c < 4; c++) { unsigned char v = A3(c ? A[c - 1] : P, A[c], A[c + 1]); for (int r = 0; r < 4; r++) B[r][c] = v; } break;
    case B_HE: { unsigned char v[4] = { A3(P, L[0], L[1]), A3(L[0], L[1], L[2]), A3(L[1], L[2], L[3]), A3(L[2], L[3], L[3]) };
        for (int r = 0; r < 4; r++) memset(B[r], v[r], 4); break; }
    case B_LD: for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { int i = r + c; B[r][c] = A3(A[i], A[i + 1], i + 2 < 8 ? A[i + 2] : A[7]); } break;
    case B_RD: for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { int i = 3 - r + c; B[r][c] = A3(E[i], E[i + 1], E[i + 2]); } break;
    case B_VR:
        B[3][0] = A3(E[1], E[2], E[3]); B[2][0] = A3(E[2], E[3], E[4]);
        B[3][1] = B[1][0] = A3(E[3], E[4], E[5]); B[2][1] = B[0][0] = A2(E[4], E[5]);
        B[3][2] = B[1][1] = A3(E[4], E[5], E[6]); B[2][2] = B[0][1] = A2(E[5], E[6]);
        B[3][3] = B[1][2] = A3(E[5], E[6], E[7]); B[2][3] = B[0][2] = A2(E[6], E[7]);
        B[1][3] = A3(E[6], E[7], E[8]); B[0][3] = A2(E[7], E[8]); break;
    case B_VL:
        B[0][0] = A2(A[0], A[1]); B[1][0] = A3(A[0], A[1], A[2]);
        B[2][0] = B[0][1] = A2(A[1], A[2]); B[1][1] = B[3][0] = A3(A[1], A[2], A[3]);
        B[2][1] = B[0][2] = A2(A[2], A[3]); B[3][1] = B[1][2] = A3(A[2], A[3], A[4]);
        B[2][2] = B[0][3] = A2(A[3], A[4]); B[3][2] = B[1][3] = A3(A[3], A[4], A[5]);
        B[2][3] = A3(A[4], A[5], A[6]); B[3][3] = A3(A[5], A[6], A[7]); break;
    case B_HD:
        B[3][0] = A2(E[0], E[1]); B[3][1] = A3(E[0], E[1], E[2]);
        B[2][0] = B[3][2] = A2(E[1], E[2]); B[2][1] = B[3][3] = A3(E[1], E[2], E[3]);
        B[2][2] = B[1][0] = A2(E[2], E[3]); B[2][3] = B[1][1] = A3(E[2], E[3], E[4]);
        B[1][2] = B[0][0] = A2(E[3], E[4]); B[1][3] = B[0][1] = A3(E[3], E[4], E[5]);
        B[0][2] = A3(E[4], E[5], E[6]); B[0][3] = A3(E[5], E[6], E[7]); break;
    default:                                                        // HU
        B[0][0] = A2(L[0], L[1]); B[0][1] = A3(L[0], L[1], L[2]);
        B[0][2] = B[1][0] = A2(L[1], L[2]); B[0][3] = B[1][1] = A3(L[1], L[2], L[3]);
        B[1][2] = B[2][0] = A2(L[2], L[3]); B[1][3] = B[2][1] = A3(L[2], L[3], L[3]);
        B[2][2] = B[2][3] = B[3][0] = B[3][1] = B[3][2] = B[3][3] = (unsigned char)L[3]; break;
    }
    for (int r = 0; r < 4; r++) memcpy(d + r * st, B[r], 4);
}

// ---------------- Filtro de bordes ----------------
static int s8(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }
static int ab(int v) { return v < 0 ? -v : v; }
static int common_adj(int outer, unsigned char *P1, unsigned char *P0, unsigned char *Q0, unsigned char *Q1) {
    int p1 = *P1 - 128, p0 = *P0 - 128, q0 = *Q0 - 128, q1 = *Q1 - 128;
    int a = s8((outer ? s8(p1 - q1) : 0) + 3 * (q0 - p0));
    int b = s8(a + 3) >> 3; a = s8(a + 4) >> 3;
    *Q0 = (unsigned char)(s8(q0 - a) + 128); *P0 = (unsigned char)(s8(p0 + b) + 128);
    return a;
}
static void filt_simple(unsigned char *p, int step, int E) {
    if (ab(p[-step] - p[0]) * 2 + (ab(p[-2 * step] - p[step]) >> 1) <= E) common_adj(1, p - 2 * step, p - step, p, p + step);
}
static int filt_ok(unsigned char *p, int s, int I, int E) {
    int p3 = p[-4 * s], p2 = p[-3 * s], p1 = p[-2 * s], p0 = p[-s], q0 = p[0], q1 = p[s], q2 = p[2 * s], q3 = p[3 * s];
    return ab(p0 - q0) * 2 + (ab(p1 - q1) >> 1) <= E && ab(p3 - p2) <= I && ab(p2 - p1) <= I && ab(p1 - p0) <= I
        && ab(q3 - q2) <= I && ab(q2 - q1) <= I && ab(q1 - q0) <= I;
}
static int hev(unsigned char *p, int s, int t) { return ab(p[-2 * s] - p[-s]) > t || ab(p[s] - p[0]) > t; }
static void filt_inner(unsigned char *p, int s, int I, int E, int H) {
    if (!filt_ok(p, s, I, E)) return;
    int hv = hev(p, s, H);
    int a = (common_adj(hv, p - 2 * s, p - s, p, p + s) + 1) >> 1;
    if (!hv) { p[s] = (unsigned char)(s8(p[s] - 128 - a) + 128); p[-2 * s] = (unsigned char)(s8(p[-2 * s] - 128 + a) + 128); }
}
static void filt_mb(unsigned char *p, int s, int I, int E, int H) {
    if (!filt_ok(p, s, I, E)) return;
    if (hev(p, s, H)) { common_adj(1, p - 2 * s, p - s, p, p + s); return; }
    int p2 = p[-3 * s] - 128, p1 = p[-2 * s] - 128, p0 = p[-s] - 128, q0 = p[0] - 128, q1 = p[s] - 128, q2 = p[2 * s] - 128;
    int w = s8(s8(p1 - q1) + 3 * (q0 - p0));
    int a = s8((27 * w + 63) >> 7); p[0] = (unsigned char)(s8(q0 - a) + 128); p[-s] = (unsigned char)(s8(p0 + a) + 128);
    a = s8((18 * w + 63) >> 7); p[s] = (unsigned char)(s8(q1 - a) + 128); p[-2 * s] = (unsigned char)(s8(p1 + a) + 128);
    a = s8((9 * w + 63) >> 7); p[2 * s] = (unsigned char)(s8(q2 - a) + 128); p[-3 * s] = (unsigned char)(s8(p2 + a) + 128);
}
// hstep: paso a través del borde; along: paso a lo largo del borde
static void edge(unsigned char *p, int hstep, int along, int n, int I, int E, int H, int mb) {
    for (int i = 0; i < n; i++, p += along) { if (mb) filt_mb(p, hstep, I, E, H); else filt_inner(p, hstep, I, E, H); }
}
static void loop_filter(struct vp8 *v) {
    for (int my = 0; my < v->mbh; my++) for (int mx = 0; mx < v->mbw; mx++) {
        int info = v->mbinfo[my * v->mbw + mx], sg = info & 3, is4 = info >> 2 & 1, coefs = info >> 3 & 1;
        int lv = v->level;
        if (v->seg_on) { lv = v->seg_abs ? v->seglf[sg] : lv + v->seglf[sg]; }
        if (v->lf_adj) { lv += v->ref_d[0]; if (is4) lv += v->mode_d[0]; }
        if (lv < 0) lv = 0; if (lv > 63) lv = 63;
        if (!lv) continue;
        int I = lv;
        if (v->sharp) { I >>= v->sharp > 4 ? 2 : 1; if (I > 9 - v->sharp) I = 9 - v->sharp; }
        if (I < 1) I = 1;
        int H = lv >= 40 ? 2 : lv >= 15 ? 1 : 0;
        int Emb = (lv + 2) * 2 + I, Ein = lv * 2 + I, inner = is4 || coefs;
        unsigned char *y = v->Y + my * 16 * v->ys + mx * 16;
        unsigned char *u = v->U + my * 8 * v->uvs + mx * 8, *vv = v->V + my * 8 * v->uvs + mx * 8;
        if (v->simple) {
            if (mx > 0) for (int i = 0; i < 16; i++) filt_simple(y + i * v->ys, 1, Emb);
            if (inner) for (int x = 4; x < 16; x += 4) for (int i = 0; i < 16; i++) filt_simple(y + i * v->ys + x, 1, Ein);
            if (my > 0) for (int i = 0; i < 16; i++) filt_simple(y + i, v->ys, Emb);
            if (inner) for (int yy = 4; yy < 16; yy += 4) for (int i = 0; i < 16; i++) filt_simple(y + yy * v->ys + i, v->ys, Ein);
            continue;
        }
        if (mx > 0) { edge(y, 1, v->ys, 16, I, Emb, H, 1); edge(u, 1, v->uvs, 8, I, Emb, H, 1); edge(vv, 1, v->uvs, 8, I, Emb, H, 1); }
        if (inner) {
            for (int x = 4; x < 16; x += 4) edge(y + x, 1, v->ys, 16, I, Ein, H, 0);
            edge(u + 4, 1, v->uvs, 8, I, Ein, H, 0); edge(vv + 4, 1, v->uvs, 8, I, Ein, H, 0);
        }
        if (my > 0) { edge(y, v->ys, 1, 16, I, Emb, H, 1); edge(u, v->uvs, 1, 8, I, Emb, H, 1); edge(vv, v->uvs, 1, 8, I, Emb, H, 1); }
        if (inner) {
            for (int yy = 4; yy < 16; yy += 4) edge(y + yy * v->ys, v->ys, 1, 16, I, Ein, H, 0);
            edge(u + 4 * v->uvs, v->uvs, 1, 8, I, Ein, H, 0); edge(vv + 4 * v->uvs, v->uvs, 1, 8, I, Ein, H, 0);
        }
    }
}

// ---------------- Macrobloques ----------------
static int decode_frame(struct vp8 *v, const unsigned char *d, int n) {
    if (n < 10) return -1;
    unsigned tag = d[0] | d[1] << 8 | d[2] << 16;
    if (tag & 1) return -1;                                        // no es fotograma clave
    unsigned p0 = tag >> 5;
    if (d[3] != 0x9d || d[4] != 0x01 || d[5] != 0x2a) return -1;
    v->w = (d[6] | d[7] << 8) & 0x3fff; v->h = (d[8] | d[9] << 8) & 0x3fff;
    if (v->w <= 0 || v->h <= 0 || (long)v->w * v->h > 40l * 1000 * 1000) return -1;
    d += 10; n -= 10;
    if ((int)p0 > n) return -1;
    struct bd hb; bd_init(&hb, d, (int)p0);
    parse_header(v, &hb);
    // particiones de coeficientes
    const unsigned char *pp = d + p0; int rest = n - (int)p0 - 3 * (v->nparts - 1);
    if (rest < 0) return -1;
    const unsigned char *pd = pp + 3 * (v->nparts - 1);
    for (int i = 0; i < v->nparts; i++) {
        int sz = i < v->nparts - 1 ? (pp[3 * i] | pp[3 * i + 1] << 8 | pp[3 * i + 2] << 16) : rest;
        if (sz > rest) sz = rest;
        bd_init(&v->part[i], pd, sz); pd += sz; rest -= sz;
    }
    v->mbw = (v->w + 15) / 16; v->mbh = (v->h + 15) / 16;
    v->ys = v->mbw * 16 + 32; v->uvs = v->mbw * 8 + 32;
    int yh = v->mbh * 16 + 1, uvh = v->mbh * 8 + 1;
    unsigned char *yb = malloc((size_t)v->ys * yh), *ub = malloc((size_t)v->uvs * uvh), *vb = malloc((size_t)v->uvs * uvh);
    v->mbinfo = malloc((size_t)v->mbw * v->mbh);
    unsigned char *top_ctx = calloc((size_t)v->mbw, 9), *top_modes = malloc((size_t)v->mbw * 4);
    if (!yb || !ub || !vb || !v->mbinfo || !top_ctx || !top_modes) { free(yb); free(ub); free(vb); free(top_ctx); free(top_modes); return -1; }
    // margen: fila de arriba a 127, columna izquierda a 129
    memset(yb, 127, (size_t)v->ys); memset(ub, 127, (size_t)v->uvs); memset(vb, 127, (size_t)v->uvs);
    v->Y = yb + v->ys + 1; v->U = ub + v->uvs + 1; v->V = vb + v->uvs + 1;
    for (int y = 0; y < yh - 1; y++) v->Y[y * v->ys - 1] = 129;
    for (int y = 0; y < uvh - 1; y++) { v->U[y * v->uvs - 1] = 129; v->V[y * v->uvs - 1] = 129; }
    memset(top_modes, B_DC, (size_t)v->mbw * 4);
    short coef[25][16];
    for (int my = 0; my < v->mbh; my++) {
        struct bd *tb = &v->part[my % v->nparts];
        unsigned char left_ctx[9] = { 0 }, left_modes[4] = { B_DC, B_DC, B_DC, B_DC };
        if (my > 0) { v->Y[(my * 16 - 1) * v->ys - 1] = 129; v->U[(my * 8 - 1) * v->uvs - 1] = 129; v->V[(my * 8 - 1) * v->uvs - 1] = 129; }
        for (int mx = 0; mx < v->mbw; mx++) {
            int sg = 0;
            if (v->seg_map) sg = !bd_bool(&hb, v->segp[0]) ? bd_bool(&hb, v->segp[1]) : 2 + bd_bool(&hb, v->segp[2]);
            int skip = v->skip_on ? bd_bool(&hb, v->skip_p) : 0;
            int ym, bm[16];
            unsigned char *tm = top_modes + mx * 4;
            if (!bd_bool(&hb, 145)) {
                ym = M_B;
                for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
                    const unsigned char *pr = BMPROB + (tm[bx] * 10 + left_modes[by]) * 9;
                    int i = BTREE[bd_bool(&hb, pr[0])];
                    while (i > 0) i = BTREE[2 * i + bd_bool(&hb, pr[i])];
                    bm[by * 4 + bx] = -i; tm[bx] = (unsigned char)-i; left_modes[by] = (unsigned char)-i;
                }
            } else {
                ym = bd_bool(&hb, 156) ? (bd_bool(&hb, 128) ? M_TM : M_H) : (bd_bool(&hb, 163) ? M_V : M_DC);
                int im = ym == M_DC ? B_DC : ym == M_V ? B_VE : ym == M_H ? B_HE : B_TM;
                memset(tm, im, 4); memset(left_modes, im, 4);
            }
            int uvm = !bd_bool(&hb, 142) ? M_DC : !bd_bool(&hb, 114) ? M_V : bd_bool(&hb, 183) ? M_TM : M_H;
            // coeficientes
            unsigned char *tc = top_ctx + mx * 9; int anyc = 0;
            memset(coef, 0, sizeof coef);
            const int *q = v->q[sg];
            if (!skip) {
                int first = 0; unsigned char (*pr)[3][11];
                if (ym != M_B) {
                    short y2[16] = { 0 };
                    int nz = coeffs(tb, v->prob[1], tc[8] + left_ctx[8], 0, q[2], q[3], y2);
                    tc[8] = left_ctx[8] = nz > 0; if (nz) anyc = 1;
                    short dc[16]; iwht(y2, dc);
                    for (int i = 0; i < 16; i++) coef[i][0] = dc[i];
                    first = 1; pr = v->prob[0];
                } else pr = v->prob[3];
                for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
                    int nz = coeffs(tb, pr, tc[bx] + left_ctx[by], first, q[0], q[1], coef[by * 4 + bx]);
                    tc[bx] = left_ctx[by] = nz > first; if (nz > first) anyc = 1;
                }
                for (int c = 0; c < 2; c++) for (int by = 0; by < 2; by++) for (int bx = 0; bx < 2; bx++) {
                    int k = 4 + c * 2;
                    int nz = coeffs(tb, v->prob[2], tc[k + bx] + left_ctx[k + by], 0, q[4], q[5], coef[16 + c * 4 + by * 2 + bx]);
                    tc[k + bx] = left_ctx[k + by] = nz > 0; if (nz) anyc = 1;
                }
            } else {
                for (int i = 0; i < 8; i++) tc[i] = left_ctx[i] = 0;
                if (ym != M_B) tc[8] = left_ctx[8] = 0;
            }
            v->mbinfo[my * v->mbw + mx] = (unsigned char)(sg | (ym == M_B) << 2 | anyc << 3);
            // reconstrucción
            unsigned char *yd = v->Y + my * 16 * v->ys + mx * 16;
            if (ym == M_B) {
                unsigned char ar[4];                                // arriba a la derecha del macrobloque
                if (my == 0) memset(ar, 127, 4);
                else if (mx == v->mbw - 1) memset(ar, yd[-v->ys + 15], 4);
                else memcpy(ar, yd - v->ys + 16, 4);
                for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
                    unsigned char *bdst = yd + by * 4 * v->ys + bx * 4;
                    unsigned char a2[4];
                    if (bx < 3) memcpy(a2, bdst - v->ys + 4, 4);
                    else if (by == 0) memcpy(a2, ar, 4);
                    else memcpy(a2, ar, 4);                         // columna derecha: se repite el de arriba del todo
                    pred4(bdst, v->ys, bm[by * 4 + bx], a2);
                    idct_add(coef[by * 4 + bx], bdst, v->ys);
                }
            } else {
                pred_big(yd, v->ys, 16, ym, my > 0, mx > 0);
                for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) idct_add(coef[by * 4 + bx], yd + by * 4 * v->ys + bx * 4, v->ys);
            }
            unsigned char *ud = v->U + my * 8 * v->uvs + mx * 8, *vd = v->V + my * 8 * v->uvs + mx * 8;
            pred_big(ud, v->uvs, 8, uvm, my > 0, mx > 0); pred_big(vd, v->uvs, 8, uvm, my > 0, mx > 0);
            for (int by = 0; by < 2; by++) for (int bx = 0; bx < 2; bx++) {
                idct_add(coef[16 + by * 2 + bx], ud + by * 4 * v->uvs + bx * 4, v->uvs);
                idct_add(coef[20 + by * 2 + bx], vd + by * 4 * v->uvs + bx * 4, v->uvs);
            }
        }
    }
    free(top_ctx); free(top_modes);
    if (v->level) loop_filter(v);
    return 0;
}

// YUV -> RGB (BT.601, como libwebp) con el color interpolado ("fancy upsampling")
static int mulhi(int v, int c) { return (v * c) >> 8; }
static int clip8(int v) { return (v & ~16383) == 0 ? v >> 6 : v < 0 ? 0 : 255; }
static unsigned yuv2rgb(int y, int u, int v) {
    int r = clip8(mulhi(y, 19077) + mulhi(v, 26149) - 14234);
    int g = clip8(mulhi(y, 19077) - mulhi(u, 6419) - mulhi(v, 13320) + 8708);
    int b = clip8(mulhi(y, 19077) + mulhi(u, 33050) - 17685);
    return 0xFF000000u | (unsigned)r << 16 | (unsigned)g << 8 | (unsigned)b;
}
static void to_rgb(struct vp8 *v, unsigned *out) {
    int cw = (v->w + 1) / 2, ch = (v->h + 1) / 2;
    for (int y = 0; y < v->h; y++) {
        int cy = y >> 1, ny = (y & 1) ? cy + 1 : cy - 1;            // fila de color más cercana y la vecina
        if (ny < 0) ny = 0; if (ny >= ch) ny = ch - 1;
        const unsigned char *Y = v->Y + y * v->ys;
        const unsigned char *u0 = v->U + cy * v->uvs, *u1 = v->U + ny * v->uvs, *v0 = v->V + cy * v->uvs, *v1 = v->V + ny * v->uvs;
        for (int x = 0; x < v->w; x++) {
            int cx = x >> 1, nx = (x & 1) ? cx + 1 : cx - 1;
            if (nx < 0) nx = 0; if (nx >= cw) nx = cw - 1;
            int U = (9 * u0[cx] + 3 * u0[nx] + 3 * u1[cx] + u1[nx] + 8) >> 4;
            int V = (9 * v0[cx] + 3 * v0[nx] + 3 * v1[cx] + v1[nx] + 8) >> 4;
            out[y * v->w + x] = yuv2rgb(Y[x], U, V);
        }
    }
}

static int vp8_decode(const unsigned char *d, int n, int *w, int *h, unsigned **px) {
    struct vp8 *v = calloc(1, sizeof *v);
    if (!v) return -1;
    int r = decode_frame(v, d, n);
    if (!r) {
        unsigned *o = malloc((size_t)v->w * v->h * 4);
        if (o) { to_rgb(v, o); *w = v->w; *h = v->h; *px = o; } else r = -1;
    }
    if (v->Y) { free(v->Y - v->ys - 1); free(v->U - v->uvs - 1); free(v->V - v->uvs - 1); }
    free(v->mbinfo); free(v);
    return r;
}

// ---------------- Canal alfa (trozo ALPH) ----------------
static void alpha_apply(const unsigned char *d, int n, int w, int h, unsigned *px) {
    if (n < 1) return;
    int comp = d[0] & 3, filt = d[0] >> 2 & 3;
    unsigned char *a = malloc((size_t)w * h);
    if (!a) return;
    int ok = 0;
    if (comp == 0 && n - 1 >= w * h) { memcpy(a, d + 1, (size_t)w * h); ok = 1; }
    else if (comp == 1) ok = !webp_lossless_alpha(d + 1, n - 1, w, h, a);
    if (ok) {
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {      // deshacer el filtro de predicción
            unsigned char *p = a + y * w + x; int pred;
            if (!filt) break;
            if (y == 0) pred = x ? p[-1] : 0;
            else if (x == 0) pred = p[-w];
            else if (filt == 1) pred = p[-1];
            else if (filt == 2) pred = p[-w];
            else { pred = p[-1] + p[-w] - p[-w - 1]; pred = pred < 0 ? 0 : pred > 255 ? 255 : pred; }
            *p = (unsigned char)(*p + pred);
        }
        for (long i = 0; i < (long)w * h; i++) px[i] = (px[i] & 0xFFFFFF) | (unsigned)a[i] << 24;
    }
    free(a);
}

static unsigned le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

int webp_is(const unsigned char *d, int n) { return n >= 16 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4); }

// Devuelve 0 si va bien. *alpha: 1 si hay transparencia. Píxeles 0xAARRGGBB (se liberan con free).
int webp_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px) {
    if (!webp_is(d, n)) return -1;
    unsigned riff = le32(d + 4) + 8; if ((long)riff < n) n = (int)riff;
    const unsigned char *alph = 0; int alen = 0;
    for (int o = 12; o + 8 <= n; ) {
        unsigned sz = le32(d + o + 4); const unsigned char *c = d + o + 8;
        if ((long)o + 8 + sz > n) sz = (unsigned)(n - o - 8);
        if (!memcmp(d + o, "VP8 ", 4)) {
            if (vp8_decode(c, (int)sz, w, h, px)) return -1;
            *alpha = 0;
            if (alph) { alpha_apply(alph, alen, *w, *h, *px); *alpha = 1; }
            return 0;
        }
        if (!memcmp(d + o, "VP8L", 4)) {
            if (webp_lossless(c, (int)sz, w, h, px)) return -1;
            *alpha = 0; for (long i = 0; i < (long)*w * *h; i++) if ((*px)[i] >> 24 != 255) { *alpha = 1; break; }
            return 0;
        }
        if (!memcmp(d + o, "ALPH", 4)) { alph = c; alen = (int)sz; }
        if (!memcmp(d + o, "ANMF", 4) && sz > 16) {                 // animación: nos quedamos con el primer fotograma
            o += 8 + 16; continue;
        }
        o += 8 + (int)((sz + 1) & ~1u);
    }
    return -1;
}

int webp_info(const unsigned char *d, int n, int *w, int *h) {
    if (!webp_is(d, n)) return -1;
    for (int o = 12; o + 8 <= n; ) {
        unsigned sz = le32(d + o + 4); const unsigned char *c = d + o + 8;
        if (!memcmp(d + o, "VP8X", 4) && o + 18 <= n) { *w = (int)(c[4] | c[5] << 8 | c[6] << 16) + 1; *h = (int)(c[7] | c[8] << 8 | c[9] << 16) + 1; return 0; }
        if (!memcmp(d + o, "VP8 ", 4) && o + 18 <= n) { *w = (c[6] | c[7] << 8) & 0x3fff; *h = (c[8] | c[9] << 8) & 0x3fff; return 0; }
        if (!memcmp(d + o, "VP8L", 4) && o + 13 <= n) { unsigned b = le32(c + 1); *w = (int)(b & 0x3fff) + 1; *h = (int)(b >> 14 & 0x3fff) + 1; return 0; }
        o += 8 + (int)((sz + 1) & ~1u);
    }
    return -1;
}
