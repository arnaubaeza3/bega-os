// Bega OS — <canvas> 2D de verdad: rasterizador vectorial propio.
// Creado por Arnau.
//
// Trazados (líneas, curvas, arcos) aplanados a polígonos en coordenadas de
// pantalla, relleno con suavizado (4 sub-líneas por fila y cobertura exacta
// en horizontal), reglas nonzero / evenodd, trazos con uniones y remates,
// discontinuos, degradados lineales/radiales/cónicos, recorte, texto con las
// letras de Bega, imágenes con escalado bilineal, getImageData/putImageData y
// toDataURL (PNG sin comprimir). Los píxeles se guardan premultiplicados.
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "quickjs.h"
#include "ext.h"

typedef unsigned char u8; typedef unsigned int u32;

int rc_color_str(const char *s, u32 *out);                              // rnd_css.c (ARGB)
const u32 *bjs_img_px(const char *url, int *w, int *h);                 // web.c (ARGB sin premultiplicar)

// ---------------- Lienzos ----------------
#define NCV 256
#define NSAVE 64
struct cv {
    int w, h; u32 *px; u8 *clip;
    double m[6];                                   // matriz actual (a b c d e f)
    u8 *stk[NSAVE]; int ns;                        // recortes guardados
    float *pt; int np, pcap;                       // puntos aplanados (x, y)
    int *sp; int nsp, spcap;                       // subtrazados: inicio, n.º de puntos, cerrado
    double ux, uy; int has_cur;                    // punto actual (espacio del usuario)
    float dash[32]; int ndash; float dash_off;
};
static struct cv *CV[NCV];
static int cv_dirty_flag;
int bjs_canvas_dirty(void) { int d = cv_dirty_flag; cv_dirty_flag = 0; return d; }
const u32 *bjs_canvas(int id, int *w, int *h) {
    if (id < 0 || id >= NCV || !CV[id] || !CV[id]->px) return 0;
    *w = CV[id]->w; *h = CV[id]->h; return CV[id]->px;
}

// ---------------- Degradados ----------------
#define NGR 1024
struct grad { int type; double x0, y0, r0, x1, y1, r1; int ns; float off[32]; u32 col[32]; u32 lut[256]; int lut_ok; };
static struct grad *GR[NGR]; static int ngr;

static void cv_free(struct cv *c) {
    if (!c) return;
    for (int i = 0; i < c->ns; i++) if (c->stk[i] && c->stk[i] != c->clip) { int dup = 0; for (int j = 0; j < i; j++) if (c->stk[j] == c->stk[i]) dup = 1; if (!dup) free(c->stk[i]); }
    free(c->clip); free(c->px); free(c->pt); free(c->sp); free(c);
}
void canvas_reset(void) {
    for (int i = 0; i < NCV; i++) { cv_free(CV[i]); CV[i] = 0; }
    for (int i = 0; i < ngr; i++) { free(GR[i]); GR[i] = 0; } ngr = 0;
}

static int cv_alloc(struct cv *c, int w, int h) {
    if (w < 0) w = 0; if (h < 0) h = 0;
    if (w > 8192) w = 8192; if (h > 8192) h = 8192;
    if ((long)w * h > 16l << 20) { h = (int)((16l << 20) / (w ? w : 1)); }
    free(c->px); c->px = 0;
    for (int i = 0; i < c->ns; i++) if (c->stk[i] && c->stk[i] != c->clip) { int dup = 0; for (int j = 0; j < i; j++) if (c->stk[j] == c->stk[i]) dup = 1; if (!dup) free(c->stk[i]); }
    free(c->clip); c->clip = 0; c->ns = 0;
    c->w = w; c->h = h;
    if (w && h) { c->px = calloc((size_t)w * h, 4); if (!c->px) { c->w = c->h = 0; return -1; } }
    c->m[0] = 1; c->m[1] = 0; c->m[2] = 0; c->m[3] = 1; c->m[4] = 0; c->m[5] = 0;
    c->np = 0; c->nsp = 0; c->has_cur = 0; c->ndash = 0;
    cv_dirty_flag = 1;
    return 0;
}

// ---------------- Trazado ----------------
static void tf(struct cv *c, double x, double y, float *ox, float *oy) {
    *ox = (float)(c->m[0] * x + c->m[2] * y + c->m[4]);
    *oy = (float)(c->m[1] * x + c->m[3] * y + c->m[5]);
}
static double scale_of(struct cv *c) { double d = c->m[0] * c->m[3] - c->m[1] * c->m[2]; return sqrt(d < 0 ? -d : d); }
static int pt_add(struct cv *c, float x, float y) {
    if (c->np + 1 > c->pcap) { int nc = c->pcap ? c->pcap * 2 : 1024; float *q = realloc(c->pt, (size_t)nc * 2 * sizeof(float)); if (!q) return -1; c->pt = q; c->pcap = nc; }
    if (!(x == x) || !(y == y)) return 0;                       // NaN: fuera
    if (x > 1e7f) x = 1e7f; if (x < -1e7f) x = -1e7f; if (y > 1e7f) y = 1e7f; if (y < -1e7f) y = -1e7f;
    c->pt[c->np * 2] = x; c->pt[c->np * 2 + 1] = y; c->np++;
    if (c->nsp) c->sp[(c->nsp - 1) * 3 + 1]++;
    return 0;
}
static void sub_new(struct cv *c) {
    if (c->nsp + 1 > c->spcap) { int nc = c->spcap ? c->spcap * 2 : 64; int *q = realloc(c->sp, (size_t)nc * 3 * sizeof(int)); if (!q) return; c->sp = q; c->spcap = nc; }
    c->sp[c->nsp * 3] = c->np; c->sp[c->nsp * 3 + 1] = 0; c->sp[c->nsp * 3 + 2] = 0; c->nsp++;
}
static void p_move(struct cv *c, double x, double y) { float a, b; tf(c, x, y, &a, &b); sub_new(c); pt_add(c, a, b); c->ux = x; c->uy = y; c->has_cur = 1; }
static void p_line(struct cv *c, double x, double y) {
    if (!c->has_cur || !c->nsp) { p_move(c, x, y); return; }
    float a, b; tf(c, x, y, &a, &b); pt_add(c, a, b); c->ux = x; c->uy = y;
}
static void p_close(struct cv *c) {
    if (!c->nsp) return;
    int *s = &c->sp[(c->nsp - 1) * 3]; s[2] = 1;
    if (s[1] > 0) {                                              // el punto actual vuelve al inicio
        double a = c->m[0], b = c->m[1], cc = c->m[2], d = c->m[3], det = a * d - b * cc;
        float x = c->pt[s[0] * 2], y = c->pt[s[0] * 2 + 1];
        if (det != 0) { double X = x - c->m[4], Y = y - c->m[5]; c->ux = (d * X - cc * Y) / det; c->uy = (-b * X + a * Y) / det; }
        int st = s[0];
        sub_new(c); pt_add(c, c->pt[st * 2], c->pt[st * 2 + 1]);  // lo siguiente empieza ahí
    }
}
static int segs_for(struct cv *c, double len) { double n = len * scale_of(c) / 3.0; if (n < 2) n = 2; if (n > 400) n = 400; return (int)n; }
static void p_quad(struct cv *c, double cx, double cy, double x, double y) {
    if (!c->has_cur) p_move(c, cx, cy);
    double x0 = c->ux, y0 = c->uy;
    int n = segs_for(c, fabs(cx - x0) + fabs(cy - y0) + fabs(x - cx) + fabs(y - cy));
    for (int i = 1; i <= n; i++) { double t = (double)i / n, u = 1 - t;
        p_line(c, u * u * x0 + 2 * u * t * cx + t * t * x, u * u * y0 + 2 * u * t * cy + t * t * y); }
}
static void p_cubic(struct cv *c, double c1x, double c1y, double c2x, double c2y, double x, double y) {
    if (!c->has_cur) p_move(c, c1x, c1y);
    double x0 = c->ux, y0 = c->uy;
    int n = segs_for(c, fabs(c1x - x0) + fabs(c1y - y0) + fabs(c2x - c1x) + fabs(c2y - c1y) + fabs(x - c2x) + fabs(y - c2y));
    for (int i = 1; i <= n; i++) { double t = (double)i / n, u = 1 - t;
        double a = u * u * u, b = 3 * u * u * t, cc = 3 * u * t * t, d = t * t * t;
        p_line(c, a * x0 + b * c1x + cc * c2x + d * x, a * y0 + b * c1y + cc * c2y + d * y); }
}
#define PI2 6.283185307179586
static void p_ellipse(struct cv *c, double x, double y, double rx, double ry, double rot, double a0, double a1, int ccw) {
    if (rx < 0 || ry < 0) return;
    double sw;
    if (!ccw && a1 - a0 >= PI2) sw = PI2;
    else if (ccw && a0 - a1 >= PI2) sw = -PI2;
    else {
        sw = a1 - a0;
        if (!ccw) { sw = fmod(sw, PI2); if (sw < 0) sw += PI2; }
        else { sw = fmod(sw, PI2); if (sw > 0) sw -= PI2; }
    }
    double r = (rx > ry ? rx : ry) * scale_of(c);
    int n = (int)(fabs(sw) / PI2 * (r < 2 ? 8 : 16 + r * 1.2)); if (n < 2) n = 2; if (n > 720) n = 720;
    double cr = cos(rot), sr = sin(rot);
    for (int i = 0; i <= n; i++) {
        double t = a0 + sw * i / n, ex = rx * cos(t), ey = ry * sin(t);
        double px = x + ex * cr - ey * sr, py = y + ex * sr + ey * cr;
        if (i == 0 && !c->has_cur) p_move(c, px, py); else p_line(c, px, py);
    }
}
static void p_arcto(struct cv *c, double x1, double y1, double x2, double y2, double r) {
    if (!c->has_cur) p_move(c, x1, y1);
    double x0 = c->ux, y0 = c->uy;
    double v1x = x0 - x1, v1y = y0 - y1, v2x = x2 - x1, v2y = y2 - y1;
    double l1 = sqrt(v1x * v1x + v1y * v1y), l2 = sqrt(v2x * v2x + v2y * v2y);
    double cr = v1x * v2y - v1y * v2x;
    if (r == 0 || l1 == 0 || l2 == 0 || fabs(cr) < 1e-9) { p_line(c, x1, y1); return; }
    v1x /= l1; v1y /= l1; v2x /= l2; v2y /= l2;
    double ang = acos(v1x * v2x + v1y * v2y), d = r / tan(ang / 2);
    double t1x = x1 + v1x * d, t1y = y1 + v1y * d, t2x = x1 + v2x * d, t2y = y1 + v2y * d;
    double bx = v1x + v2x, by = v1y + v2y, bl = sqrt(bx * bx + by * by); bx /= bl; by /= bl;
    double dc = r / sin(ang / 2), cx = x1 + bx * dc, cy = y1 + by * dc;
    double a0 = atan2(t1y - cy, t1x - cx), a1 = atan2(t2y - cy, t2x - cx);
    p_line(c, t1x, t1y);
    p_ellipse(c, cx, cy, r, r, 0, a0, a1, cr > 0);
}

// ---------------- Rasterizador ----------------
struct edge { float x0, y0, x1, y1; int dir; };
static struct edge *E; static int ne, ecap;
static float *ACC, *DIF; static int acc_w;
static void edge_add(float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    int dir = 1; if (y0 > y1) { float t; t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
    if (ne + 1 > ecap) { int nc = ecap ? ecap * 2 : 4096; struct edge *q = realloc(E, (size_t)nc * sizeof *E); if (!q) return; E = q; ecap = nc; }
    E[ne].x0 = x0; E[ne].y0 = y0; E[ne].x1 = x1; E[ne].y1 = y1; E[ne].dir = dir; ne++;
}
static void poly_edges(const float *p, int n) {          // polígono cerrado
    for (int i = 0; i < n; i++) { int j = i + 1 == n ? 0 : i + 1; edge_add(p[i * 2], p[i * 2 + 1], p[j * 2], p[j * 2 + 1]); }
}
static void path_edges(struct cv *c) {
    ne = 0;
    for (int s = 0; s < c->nsp; s++) { int st = c->sp[s * 3], n = c->sp[s * 3 + 1]; if (n >= 2) poly_edges(c->pt + st * 2, n); }
}
static int ecmp(const void *a, const void *b) { float d = ((const struct edge *)a)->y0 - ((const struct edge *)b)->y0; return d < 0 ? -1 : d > 0; }
struct xing { float x; int d; };
static int xcmp(const void *a, const void *b) { float d = ((const struct xing *)a)->x - ((const struct xing *)b)->x; return d < 0 ? -1 : d > 0; }

// Cobertura de las aristas de E: llama a row(y, x0, x1, cob[]) por cada fila con algo
typedef void (*rowfn)(void *ud, int y, int x0, int x1, const float *cov);
static void raster(int W, int H, int evenodd, rowfn row, void *ud) {
    if (!ne || W <= 0 || H <= 0) return;
    if (W + 2 > acc_w) { free(ACC); free(DIF); ACC = calloc((size_t)W + 2, sizeof(float)); DIF = calloc((size_t)W + 2, sizeof(float)); acc_w = ACC && DIF ? W + 2 : 0; if (!acc_w) return; }
    qsort(E, (size_t)ne, sizeof *E, ecmp);
    float ymin = E[0].y0, ymax = E[0].y1; for (int i = 1; i < ne; i++) if (E[i].y1 > ymax) ymax = E[i].y1;
    int y0 = (int)(float)floor(ymin), y1 = (int)(float)ceil(ymax); if (y0 < 0) y0 = 0; if (y1 > H) y1 = H;
    static int *act; static int acap; static struct xing *xs; static int xcap;
    if (ne > acap) { free(act); act = malloc((size_t)ne * sizeof(int)); acap = act ? ne : 0; if (!act) return; }
    if (ne > xcap) { free(xs); xs = malloc((size_t)ne * sizeof *xs); xcap = xs ? ne : 0; if (!xs) return; }
    int na = 0, nxt = 0;
    while (nxt < ne && E[nxt].y1 <= y0) nxt++;
    for (int y = y0; y < y1; y++) {
        int k = 0; for (int i = 0; i < na; i++) if (E[act[i]].y1 > y) act[k++] = act[i]; na = k;    // las que siguen
        while (nxt < ne && E[nxt].y0 < y + 1) { if (E[nxt].y1 > y) act[na++] = nxt; nxt++; }
        if (!na) { if (nxt >= ne) break; continue; }
        int xmin = W, xmax = -1;
        for (int s = 0; s < 4; s++) {
            float sy = y + (s + 0.5f) * 0.25f; int nx = 0;
            for (int i = 0; i < na; i++) { struct edge *e = &E[act[i]];
                if (sy < e->y0 || sy >= e->y1) continue;
                xs[nx].x = e->x0 + (sy - e->y0) * (e->x1 - e->x0) / (e->y1 - e->y0); xs[nx].d = e->dir; nx++; }
            if (nx < 2) continue;
            if (nx < 24) { for (int i = 1; i < nx; i++) { struct xing t = xs[i]; int j = i - 1; while (j >= 0 && xs[j].x > t.x) { xs[j + 1] = xs[j]; j--; } xs[j + 1] = t; } }
            else qsort(xs, (size_t)nx, sizeof *xs, xcmp);
            int wnd = 0;
            for (int i = 0; i + 1 < nx; i++) {
                wnd += xs[i].d;
                int in = evenodd ? (wnd & 1) : wnd != 0;
                if (!in) continue;
                float xa = xs[i].x, xb = xs[i + 1].x;
                if (xa < 0) xa = 0; if (xb > W) xb = (float)W; if (xb <= xa) continue;
                int ia = (int)xa, ib = (int)xb;
                if (ia < xmin) xmin = ia; if ((xb > ib ? ib : ib - 1) > xmax) xmax = xb > ib ? ib : ib - 1;
                if (ia == ib) { ACC[ia] += (xb - xa) * 0.25f; continue; }
                ACC[ia] += (ia + 1 - xa) * 0.25f;
                if (ib > ia + 1) { DIF[ia + 1] += 0.25f; DIF[ib] -= 0.25f; }
                if (ib < W) ACC[ib] += (xb - ib) * 0.25f;
            }
        }
        if (xmax < xmin) continue;
        if (xmax >= W) xmax = W - 1;
        float run = 0;
        for (int x = xmin; x <= xmax; x++) { run += DIF[x]; ACC[x] += run; DIF[x] = 0; }
        DIF[xmax + 1] = 0;
        row(ud, y, xmin, xmax + 1, ACC + 0);
        for (int x = xmin; x <= xmax + 1 && x < acc_w; x++) ACC[x] = 0;
    }
}

// ---------------- Pintura y composición ----------------
struct paint {
    u32 col;                    // ARGB premultiplicado (color sólido)
    struct grad *g; double inv[6];
    int alpha;                  // 0..256 (globalAlpha)
    int op;
    struct cv *c;
};
static u32 premul(u32 c) {
    u32 a = c >> 24; if (a == 255) return c; if (!a) return 0;
    u32 r = (c >> 16 & 255) * a / 255, g = (c >> 8 & 255) * a / 255, b = (c & 255) * a / 255;
    return a << 24 | r << 16 | g << 8 | b;
}
static void grad_lut(struct grad *g) {
    if (g->lut_ok) return;
    for (int i = 0; i < 256; i++) {
        float t = i / 255.0f; u32 c;
        if (!g->ns) c = 0;
        else if (t <= g->off[0]) c = g->col[0];
        else if (t >= g->off[g->ns - 1]) c = g->col[g->ns - 1];
        else {
            int k = 0; while (k + 1 < g->ns && g->off[k + 1] < t) k++;
            float a = g->off[k], b = g->off[k + 1], f = b > a ? (t - a) / (b - a) : 0;
            u32 c0 = g->col[k], c1 = g->col[k + 1]; c = 0;
            for (int sh = 0; sh < 32; sh += 8) { float v = (c0 >> sh & 255) * (1 - f) + (c1 >> sh & 255) * f; c |= (u32)(v + 0.5f) << sh; }
        }
        g->lut[i] = premul(c);
    }
    g->lut_ok = 1;
}
static u32 grad_at(struct paint *p, float px, float py) {
    struct grad *g = p->g; double *m = p->inv;
    double x = m[0] * px + m[2] * py + m[4], y = m[1] * px + m[3] * py + m[5], t;
    if (g->type == 0) {
        double dx = g->x1 - g->x0, dy = g->y1 - g->y0, l = dx * dx + dy * dy;
        t = l > 0 ? ((x - g->x0) * dx + (y - g->y0) * dy) / l : 0;
    } else if (g->type == 1) {
        double cdx = g->x1 - g->x0, cdy = g->y1 - g->y0, dr = g->r1 - g->r0, pdx = x - g->x0, pdy = y - g->y0;
        double a = cdx * cdx + cdy * cdy - dr * dr, b = pdx * cdx + pdy * cdy + g->r0 * dr, cc = pdx * pdx + pdy * pdy - g->r0 * g->r0;
        if (fabs(a) < 1e-9) { if (fabs(b) < 1e-12) return 0; t = cc / (2 * b); }
        else { double disc = b * b - a * cc; if (disc < 0) return 0; double sq = sqrt(disc); t = (b + sq) / a; if (g->r0 + t * dr < 0) { t = (b - sq) / a; if (g->r0 + t * dr < 0) return 0; } }
    } else {
        t = (atan2(y - g->y0, x - g->x0) - g->x1) / PI2; t -= floor(t);
    }
    int i = (int)(t * 255 + 0.5); if (i < 0) i = 0; if (i > 255) i = 255;
    return g->lut[i];
}
static inline u32 mul8(u32 c, u32 k) {           // c premultiplicado × k (0..256)
    if (k >= 256) return c;
    return (((c & 0x00FF00FF) * k >> 8) & 0x00FF00FF) | (((c >> 8 & 0x00FF00FF) * k) & 0xFF00FF00);
}
static inline u32 comp(u32 s, u32 d, int op, u32 k) {      // s ya con cobertura; k = cobertura 0..256 (para «copy»)
    u32 sa = s >> 24, da = d >> 24;
    switch (op) {
    default: {                                                  // source-over
        if (sa == 255) return s; if (!sa) return d;
        u32 ia = 255 - sa;
        u32 rb = (d & 0x00FF00FF) * ia + 0x00800080; rb = ((rb + (rb >> 8 & 0x00FF00FF)) >> 8) & 0x00FF00FF;     // dos canales a la vez, ÷255 exacto
        u32 ag = (d >> 8 & 0x00FF00FF) * ia + 0x00800080; ag = (ag + (ag >> 8 & 0x00FF00FF)) & 0xFF00FF00;
        return s + (rb | ag); }
    case 1: return comp(s, mul8(d, 256 - k), 3, 0);                                    // copy (s ya multiplicada por k)
    case 2: { u32 ia = 255 - sa; return mul8(d, ia + (ia >> 7)); }                 // destination-out
    case 3: { u32 r = 0; for (int sh = 0; sh < 32; sh += 8) { u32 v = (s >> sh & 255) + (d >> sh & 255); if (v > 255) v = 255; r |= v << sh; } return r; }   // lighter
    case 4: { u32 ia = 255 - da; return comp(mul8(s, ia + (ia >> 7)), d, 3, 0); }   // destination-over
    case 5: { u32 ia = 255 - sa; u32 a = mul8(s, da + (da >> 7)), b = mul8(d, ia + (ia >> 7)); return comp(a, b, 3, 0); }   // source-atop
    case 6: { u32 a = mul8(s, da + (da >> 7)); u32 ik = 256 - k; return comp(a, mul8(d, ik), 3, 0); }   // source-in
    case 7: { u32 a = mul8(d, sa + (sa >> 7)); u32 ik = 256 - k; return comp(a, mul8(d, ik), 3, 0); }   // destination-in
    case 8: { u32 ia = 255 - sa, ja = 255 - da; return comp(mul8(s, ja + (ja >> 7)), mul8(d, ia + (ia >> 7)), 3, 0); }   // xor
    case 9: { u32 ik = 256 - k; return comp(0, mul8(d, ik), 3, 0); }   // clear
    }
}
static void paint_row(void *ud, int y, int x0, int x1, const float *cov) {
    struct paint *p = ud; struct cv *c = p->c;
    u32 *row = c->px + (long)y * c->w; const u8 *cl = c->clip ? c->clip + (long)y * c->w : 0;
    if (p->op == 9 && !cl) {                                     // clearRect
        for (int x = x0; x < x1; x++) { float f = cov[x]; if (f <= 0.001f) continue; if (f >= 0.999f) { int e = x; while (e + 1 < x1 && cov[e + 1] >= 0.999f) e++; memset(row + x, 0, (size_t)(e - x + 1) * 4); x = e; continue; } row[x] = mul8(row[x], 256 - (u32)(f * 256 + 0.5f)); }
        return;
    }
    if (!p->g && !cl && !p->op && p->alpha >= 256) {             // lo más común: color liso, sin recorte
        u32 s = p->col, opaque = s >> 24 == 255;
        for (int x = x0; x < x1; x++) {
            float f = cov[x]; if (f <= 0.001f) continue;
            if (f >= 0.999f) { if (opaque) { int e = x; while (e + 1 < x1 && cov[e + 1] >= 0.999f) e++; for (int q = x; q <= e; q++) row[q] = s; x = e; continue; } row[x] = comp(s, row[x], 0, 256); continue; }
            u32 k = (u32)(f * 256 + 0.5f); row[x] = comp(mul8(s, k), row[x], 0, k);
        }
        return;
    }
    double lt = 0, ldt = 0; int lin = p->g && p->g->type == 0;
    if (lin) {                                                    // degradado lineal: t crece igual en toda la fila
        struct grad *g = p->g; double *m = p->inv, dx = g->x1 - g->x0, dy = g->y1 - g->y0, l = dx * dx + dy * dy;
        if (l <= 0) lin = 0; else { double ux = m[0] * (x0 + 0.5) + m[2] * (y + 0.5) + m[4], uy = m[1] * (x0 + 0.5) + m[3] * (y + 0.5) + m[5];
            lt = ((ux - g->x0) * dx + (uy - g->y0) * dy) / l * 255; ldt = (m[0] * dx + m[1] * dy) / l * 255; }
    }
    for (int x = x0; x < x1; x++) {
        float f = cov[x]; if (f <= 0.001f) continue; if (f > 1) f = 1;
        u32 k = (u32)(f * 256 + 0.5f); if (cl) k = k * cl[x] / 255;
        k = k * (u32)p->alpha >> 8; if (!k) continue;
        u32 s;
        if (lin) { int i = (int)(lt + ldt * (x - x0) + 0.5); if (i < 0) i = 0; if (i > 255) i = 255; s = p->g->lut[i]; }
        else s = p->g ? grad_at(p, x + 0.5f, y + 0.5f) : p->col;
        row[x] = comp(mul8(s, k), row[x], p->op, k);
    }
}
static void fill_edges(struct cv *c, struct paint *p, int evenodd) {
    p->c = c; if (p->g) grad_lut(p->g);
    raster(c->w, c->h, evenodd, paint_row, p);
    cv_dirty_flag = 1;
}

// ---------------- Trazos ----------------
static float *PB; static int pbcap;
static void poly_pos(float *p, int n) {                  // orientación positiva (para la unión con nonzero)
    double a = 0; for (int i = 0; i < n; i++) { int j = (i + 1) % n; a += (double)p[i * 2] * p[j * 2 + 1] - (double)p[j * 2] * p[i * 2 + 1]; }
    if (a >= 0) return;
    for (int i = 0, j = n - 1; i < j; i++, j--) { float tx = p[i * 2], ty = p[i * 2 + 1]; p[i * 2] = p[j * 2]; p[i * 2 + 1] = p[j * 2 + 1]; p[j * 2] = tx; p[j * 2 + 1] = ty; }
}
static void add_poly(float *p, int n) { poly_pos(p, n); poly_edges(p, n); }
static void disc(float cx, float cy, float r) {
    int n = (int)(r * 1.5f) + 8; if (n > 128) n = 128;
    float q[256]; for (int i = 0; i < n; i++) { double t = PI2 * i / n; q[i * 2] = cx + (float)(r * cos(t)); q[i * 2 + 1] = cy + (float)(r * sin(t)); }
    add_poly(q, n);
}
static void seg_quad(float ax, float ay, float bx, float by, float hw, int cap0, int cap1, int capk) {
    float dx = bx - ax, dy = by - ay, l = (float)sqrt(dx * dx + dy * dy); if (l <= 0) return;
    float nx = -dy / l * hw, ny = dx / l * hw, ex = dx / l * hw, ey = dy / l * hw;
    if (cap0 && capk == 2) { ax -= ex; ay -= ey; }
    if (cap1 && capk == 2) { bx += ex; by += ey; }
    float q[8] = { ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny };
    add_poly(q, 4);
}
static void join(float px, float py, float ax, float ay, float bx, float by, float hw, int jk, float ml) {
    // vértice p, entra por a→p, sale por p→b
    float d1x = px - ax, d1y = py - ay, d2x = bx - px, d2y = by - py;
    float l1 = (float)sqrt(d1x * d1x + d1y * d1y), l2 = (float)sqrt(d2x * d2x + d2y * d2y); if (l1 <= 0 || l2 <= 0) return;
    d1x /= l1; d1y /= l1; d2x /= l2; d2y /= l2;
    float cr = d1x * d2y - d1y * d2x; if ((float)fabs(cr) < 1e-6f && d1x * d2x + d1y * d2y > 0) return;
    if (jk == 1) { disc(px, py, hw); return; }
    float s = cr > 0 ? -1.f : 1.f;                     // lado exterior
    float o1x = px - d1y * hw * s, o1y = py + d1x * hw * s, o2x = px - d2y * hw * s, o2y = py + d2x * hw * s;
    if (jk == 0) {                                      // miter
        float cosv = -(d1x * d2x + d1y * d2y), half = (float)sqrt((1 + cosv) / 2 > 0 ? (1 + cosv) / 2 : 0);
        float sinh2 = (float)sqrt((1 - cosv) / 2 > 0 ? (1 - cosv) / 2 : 0);
        if (sinh2 > 1e-4f && 1 / sinh2 <= ml) {
            float bxv = (o1x + o2x) / 2 - px, byv = (o1y + o2y) / 2 - py, bl = (float)sqrt(bxv * bxv + byv * byv);
            if (bl > 1e-6f) { float len = hw / sinh2; float mx = px + bxv / bl * len, my = py + byv / bl * len;
                float q[8] = { px, py, o1x, o1y, mx, my, o2x, o2y }; add_poly(q, 4); (void)half; return; }
        }
    }
    float q[6] = { px, py, o1x, o1y, o2x, o2y }; add_poly(q, 3);
}
static void stroke_poly(const float *p, int n, int closed, float hw, int capk, int jk, float ml) {
    // quita puntos repetidos
    if (n * 2 > pbcap) { free(PB); pbcap = n * 2 + 64; PB = malloc((size_t)pbcap * sizeof(float)); if (!PB) { pbcap = 0; return; } }
    int m = 0; for (int i = 0; i < n; i++) { if (m && (float)fabs(PB[(m - 1) * 2] - p[i * 2]) < 1e-4f && (float)fabs(PB[(m - 1) * 2 + 1] - p[i * 2 + 1]) < 1e-4f) continue; PB[m * 2] = p[i * 2]; PB[m * 2 + 1] = p[i * 2 + 1]; m++; }
    if (closed && m > 2 && (float)fabs(PB[0] - PB[(m - 1) * 2]) < 1e-4f && (float)fabs(PB[1] - PB[(m - 1) * 2 + 1]) < 1e-4f) m--;
    float *q = PB;
    if (m == 1) { if (capk == 1) disc(q[0], q[1], hw); else if (capk == 2) { float r[8] = { q[0] - hw, q[1] - hw, q[0] + hw, q[1] - hw, q[0] + hw, q[1] + hw, q[0] - hw, q[1] + hw }; add_poly(r, 4); } return; }
    if (m < 2) return;
    int ns = closed ? m : m - 1;
    for (int i = 0; i < ns; i++) { int j = (i + 1) % m; seg_quad(q[i * 2], q[i * 2 + 1], q[j * 2], q[j * 2 + 1], hw, !closed && i == 0, !closed && i == ns - 1, capk); }
    for (int i = closed ? 0 : 1; i < (closed ? m : m - 1); i++) { int a = (i - 1 + m) % m, b = (i + 1) % m; join(q[i * 2], q[i * 2 + 1], q[a * 2], q[a * 2 + 1], q[b * 2], q[b * 2 + 1], hw, jk, ml); }
    if (!closed && capk == 1) { disc(q[0], q[1], hw); disc(q[(m - 1) * 2], q[(m - 1) * 2 + 1], hw); }
}
static float *DB; static int dbcap;
static void stroke_path(struct cv *c, float hw, int capk, int jk, float ml) {
    ne = 0;
    double sc = scale_of(c);
    for (int s = 0; s < c->nsp; s++) {
        int st = c->sp[s * 3], n = c->sp[s * 3 + 1], cl = c->sp[s * 3 + 2]; if (n < 2) continue;
        const float *p = c->pt + st * 2;
        if (!c->ndash) { stroke_poly(p, n, cl, hw, capk, jk, ml); continue; }
        // discontinuo: se recorre la línea y se cortan tramos
        float tot = 0; for (int i = 0; i < c->ndash; i++) tot += c->dash[i]; if (tot <= 0) { stroke_poly(p, n, cl, hw, capk, jk, ml); continue; }
        int di = 0; float left = (float)(c->dash[0] * sc), off = (float)(fmod(c->dash_off, tot) * sc); int on = 1;
        while (off > 0) { if (off >= left) { off -= left; di = (di + 1) % c->ndash; left = (float)(c->dash[di] * sc); on = !on; } else { left -= off; off = 0; } }
        int npts = cl ? n + 1 : n; int k = 0;
        if (dbcap < 2048) { free(DB); dbcap = 2048; DB = malloc((size_t)dbcap * sizeof(float)); if (!DB) { dbcap = 0; return; } }
        if (on) { DB[0] = p[0]; DB[1] = p[1]; k = 1; }
        for (int i = 1; i < npts; i++) {
            int ii = i % n; float ax = p[(i - 1) * 2], ay = p[(i - 1) * 2 + 1], bx = p[ii * 2], by = p[ii * 2 + 1];
            float dx = bx - ax, dy = by - ay, l = (float)sqrt(dx * dx + dy * dy), pos = 0;
            while (l - pos > left) {
                pos += left; float x = ax + dx * pos / l, y = ay + dy * pos / l;
                if (on) { if (k < dbcap / 2) { DB[k * 2] = x; DB[k * 2 + 1] = y; k++; } stroke_poly(DB, k, 0, hw, capk, jk, ml); k = 0; }
                else { DB[0] = x; DB[1] = y; k = 1; }
                on = !on; di = (di + 1) % c->ndash; left = (float)(c->dash[di] * sc); if (left <= 0) left = 0.01f;
            }
            left -= l - pos;
            if (on && k < dbcap / 2) { DB[k * 2] = bx; DB[k * 2 + 1] = by; k++; }
        }
        if (on && k > 1) stroke_poly(DB, k, 0, hw, capk, jk, ml);
    }
}

// ---------------- Texto ----------------
struct tctx { struct cv *c; struct paint *p; };
static void glyph_draw(struct cv *c, struct paint *p, const struct bglyph *g, double ox, double oy, double ax, double ay, double bx, double by) {
    // ox,oy: esquina del mapa en pantalla; (ax,ay) un píxel del mapa en x; (bx,by) en y
    if (!g->bmp || g->w <= 0 || g->h <= 0) return;
    double det = ax * by - ay * bx; if (fabs(det) < 1e-9) return;
    double cxs[4] = { ox, ox + ax * g->w, ox + bx * g->h, ox + ax * g->w + bx * g->h }, cys[4] = { oy, oy + ay * g->w, oy + by * g->h, oy + ay * g->w + by * g->h };
    double x0 = cxs[0], x1 = cxs[0], y0 = cys[0], y1 = cys[0];
    for (int i = 1; i < 4; i++) { if (cxs[i] < x0) x0 = cxs[i]; if (cxs[i] > x1) x1 = cxs[i]; if (cys[i] < y0) y0 = cys[i]; if (cys[i] > y1) y1 = cys[i]; }
    int X0 = (int)floor(x0), X1 = (int)ceil(x1), Y0 = (int)floor(y0), Y1 = (int)ceil(y1);
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > c->w) X1 = c->w; if (Y1 > c->h) Y1 = c->h;
    int axis = fabs(ay) < 1e-9 && fabs(bx) < 1e-9 && fabs(ax - 1) < 1e-6 && fabs(by - 1) < 1e-6;
    for (int y = Y0; y < Y1; y++) {
        u32 *row = c->px + (long)y * c->w; const u8 *cl = c->clip ? c->clip + (long)y * c->w : 0;
        for (int x = X0; x < X1; x++) {
            int a;
            if (axis) { int gx = x - (int)floor(ox + 0.5), gy = y - (int)floor(oy + 0.5); if (gx < 0 || gy < 0 || gx >= g->w || gy >= g->h) continue; a = g->bmp[gy * g->w + gx]; }
            else {
                double px = x + 0.5 - ox, py = y + 0.5 - oy;
                double u = (by * px - bx * py) / det - 0.5, v = (-ay * px + ax * py) / det - 0.5;
                int iu = (int)floor(u), iv = (int)floor(v); double fu = u - iu, fv = v - iv; double s = 0;
                for (int k = 0; k < 4; k++) { int xx = iu + (k & 1), yy = iv + (k >> 1); if (xx < 0 || yy < 0 || xx >= g->w || yy >= g->h) continue;
                    double wgt = ((k & 1) ? fu : 1 - fu) * ((k >> 1) ? fv : 1 - fv); s += wgt * g->bmp[yy * g->w + xx]; }
                a = (int)(s + 0.5);
            }
            if (!a) continue;
            u32 k = (u32)a + (a >> 7); if (cl) k = k * cl[x] / 255; k = k * (u32)p->alpha >> 8; if (!k) continue;
            u32 s = p->g ? grad_at(p, x + 0.5f, y + 0.5f) : p->col;
            row[x] = comp(mul8(s, k), row[x], p->op, k);
        }
    }
}
static int utf8_dec(const char *s, int n, int *i) {
    unsigned char c = (unsigned char)s[*i]; int cp, k;
    if (c < 0x80) { (*i)++; return c; }
    if (c >> 5 == 6) { cp = c & 31; k = 1; } else if (c >> 4 == 14) { cp = c & 15; k = 2; } else if (c >> 3 == 30) { cp = c & 7; k = 3; } else { (*i)++; return 0xFFFD; }
    (*i)++; while (k-- && *i < n) { cp = cp << 6 | ((unsigned char)s[*i] & 63); (*i)++; } return cp;
}
static double text_width(int face, int px, const char *s, int n, double lsp) {
    double w = 0; int i = 0; while (i < n) { int cp = utf8_dec(s, n, &i); const struct bglyph *g = bf_glyph(face, px, cp); if (g) w += g->adv64 / 64.0 + lsp; } return w;
}

// ---------------- Imágenes ----------------
static inline u32 px_get(const u32 *src, int sw, int sh, int x, int y, int pm) {
    if (x < 0) x = 0; if (y < 0) y = 0; if (x >= sw) x = sw - 1; if (y >= sh) y = sh - 1;
    u32 v = src[(long)y * sw + x]; return pm ? v : premul(v);
}
static void draw_image(struct cv *c, const u32 *src, int sw_, int sh_, int pm, double sx, double sy, double sw, double sh, double dx, double dy, double dw, double dh, struct paint *p, int smooth) {
    if (sw == 0 || sh == 0 || dw == 0 || dh == 0) return;
    double *m = c->m, cx[4], cy[4];
    double ux[4] = { dx, dx + dw, dx, dx + dw }, uy[4] = { dy, dy, dy + dh, dy + dh };
    for (int i = 0; i < 4; i++) { cx[i] = m[0] * ux[i] + m[2] * uy[i] + m[4]; cy[i] = m[1] * ux[i] + m[3] * uy[i] + m[5]; }
    double x0 = cx[0], x1 = cx[0], y0 = cy[0], y1 = cy[0];
    for (int i = 1; i < 4; i++) { if (cx[i] < x0) x0 = cx[i]; if (cx[i] > x1) x1 = cx[i]; if (cy[i] < y0) y0 = cy[i]; if (cy[i] > y1) y1 = cy[i]; }
    int X0 = (int)floor(x0), X1 = (int)ceil(x1), Y0 = (int)floor(y0), Y1 = (int)ceil(y1);
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > c->w) X1 = c->w; if (Y1 > c->h) Y1 = c->h;
    double det = m[0] * m[3] - m[1] * m[2]; if (fabs(det) < 1e-12) return;
    double ia = m[3] / det, ib = -m[1] / det, ic = -m[2] / det, id = m[0] / det, ie = (m[2] * m[5] - m[3] * m[4]) / det, iff = (m[1] * m[4] - m[0] * m[5]) / det;
    double kx = sw / dw, ky = sh / dh;
    int scaled = fabs(fabs(kx * scale_of(c)) - 1) > 1e-3 || fabs(m[1]) > 1e-9 || fabs(m[2]) > 1e-9;
    for (int y = Y0; y < Y1; y++) {
        u32 *row = c->px + (long)y * c->w; const u8 *cl = c->clip ? c->clip + (long)y * c->w : 0;
        for (int x = X0; x < X1; x++) {
            double px = x + 0.5, py = y + 0.5;
            double uxv = ia * px + ic * py + ie, uyv = ib * px + id * py + iff;
            double fx = (uxv - dx) / dw, fy = (uyv - dy) / dh;
            if (fx < 0 || fy < 0 || fx >= 1 || fy >= 1) continue;
            double sxv = sx + fx * sw, syv = sy + fy * sh;
            u32 s;
            if (smooth && scaled) {
                double u = sxv - 0.5, v = syv - 0.5; int iu = (int)floor(u), iv = (int)floor(v); u32 fu = (u32)((u - iu) * 256), fv = (u32)((v - iv) * 256);
                int lx = (int)floor(sx), ly = (int)floor(sy), hx = (int)ceil(sx + sw) - 1, hy = (int)ceil(sy + sh) - 1;
                int u0 = iu < lx ? lx : iu, u1 = iu + 1 > hx ? hx : iu + 1, v0 = iv < ly ? ly : iv, v1 = iv + 1 > hy ? hy : iv + 1;
                u32 a = px_get(src, sw_, sh_, u0, v0, pm), b = px_get(src, sw_, sh_, u1, v0, pm), cc = px_get(src, sw_, sh_, u0, v1, pm), d = px_get(src, sw_, sh_, u1, v1, pm);
                s = 0;
                for (int sh2 = 0; sh2 < 32; sh2 += 8) {
                    u32 t0 = ((a >> sh2 & 255) * (256 - fu) + (b >> sh2 & 255) * fu) >> 8, t1 = ((cc >> sh2 & 255) * (256 - fu) + (d >> sh2 & 255) * fu) >> 8;
                    s |= ((t0 * (256 - fv) + t1 * fv) >> 8) << sh2; }
            } else s = px_get(src, sw_, sh_, (int)floor(sxv), (int)floor(syv), pm);
            u32 k = 256; if (cl) k = k * cl[x] / 255; k = k * (u32)p->alpha >> 8; if (!k) continue;
            row[x] = comp(mul8(s, k), row[x], p->op, k);
        }
    }
    cv_dirty_flag = 1;
}

// ---------------- PNG (sin comprimir) ----------------
static u32 crc_tab[256]; static int crc_ok;
static u32 crc32b(u32 c, const u8 *p, long n) {
    if (!crc_ok) { for (u32 i = 0; i < 256; i++) { u32 v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crc_tab[i] = v; } crc_ok = 1; }
    c = ~c; for (long i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 255] ^ (c >> 8); return ~c;
}
static void be32(u8 *p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static u8 *png_make(struct cv *c, long *outn) {
    int w = c->w ? c->w : 1, h = c->h ? c->h : 1; long raw = (long)(w * 4 + 1) * h;
    long nblk = (raw + 65534) / 65535, zl = 2 + raw + nblk * 5 + 4;
    long tot = 8 + 25 + 12 + zl + 12;
    u8 *o = malloc((size_t)tot); if (!o) return 0;
    static const u8 sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }; memcpy(o, sig, 8);
    u8 *q = o + 8; be32(q, 13); memcpy(q + 4, "IHDR", 4); be32(q + 8, (u32)w); be32(q + 12, (u32)h); q[16] = 8; q[17] = 6; q[18] = 0; q[19] = 0; q[20] = 0; be32(q + 21, crc32b(0, q + 4, 17)); q += 25;
    be32(q, (u32)zl); memcpy(q + 4, "IDAT", 4); u8 *z = q + 8; z[0] = 0x78; z[1] = 0x01; long zi = 2;
    u32 a1 = 1, a2 = 0; long done = 0, rowlen = (long)w * 4 + 1;
    u8 *rb = malloc((size_t)rowlen); if (!rb) { free(o); return 0; }
    long blk_left = 0;
    for (int y = 0; y < h; y++) {
        rb[0] = 0;
        for (int x = 0; x < w; x++) { u32 v = c->px && x < c->w && y < c->h ? c->px[(long)y * c->w + x] : 0, a = v >> 24;
            u8 *d = rb + 1 + x * 4;
            if (a) { d[0] = (u8)((v >> 16 & 255) * 255 / a); d[1] = (u8)((v >> 8 & 255) * 255 / a); d[2] = (u8)((v & 255) * 255 / a); } else d[0] = d[1] = d[2] = 0;
            d[3] = (u8)a; }
        for (long i = 0; i < rowlen; i++) {
            if (!blk_left) { long rem = raw - done; long bl = rem > 65535 ? 65535 : rem; z[zi++] = rem <= 65535 ? 1 : 0; z[zi++] = bl & 255; z[zi++] = bl >> 8; z[zi++] = ~bl & 255; z[zi++] = (~bl >> 8) & 255; blk_left = bl; }
            z[zi++] = rb[i]; blk_left--; done++;
            a1 = (a1 + rb[i]) % 65521; a2 = (a2 + a1) % 65521;
        }
    }
    free(rb);
    be32(z + zi, a2 << 16 | a1); zi += 4;
    be32(q + 8 + zl, crc32b(0, q + 4, zl + 4)); q += 12 + zl;
    be32(q, 0); memcpy(q + 4, "IEND", 4); be32(q + 8, crc32b(0, q + 4, 4)); q += 12;
    *outn = q - o; return o;
}

// ---------------- Enlace con JavaScript ----------------
static JSContext *cctx;
static struct cv *getc_(JSContext *ctx, JSValueConst v) { int id; if (JS_ToInt32(ctx, &id, v)) return 0; return id >= 0 && id < NCV ? CV[id] : 0; }
static double D(JSContext *ctx, JSValueConst v) { double d = 0; JS_ToFloat64(ctx, &d, v); return d; }
static int I(JSContext *ctx, JSValueConst v) { int d = 0; JS_ToInt32(ctx, &d, v); return d; }

static JSValue j_new(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    for (int i = 0; i < NCV; i++) if (!CV[i]) { CV[i] = calloc(1, sizeof(struct cv)); if (!CV[i]) break; cv_alloc(CV[i], I(ctx, a[0]), I(ctx, a[1])); return JS_NewInt32(ctx, i); }
    return JS_NewInt32(ctx, -1);
}
static JSValue j_size(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) { struct cv *c = getc_(ctx, a[0]); if (c) cv_alloc(c, I(ctx, a[1]), I(ctx, a[2])); return JS_UNDEFINED; }
static JSValue j_del(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) { int id = I(ctx, a[0]); if (id >= 0 && id < NCV) { cv_free(CV[id]); CV[id] = 0; } return JS_UNDEFINED; }
static JSValue j_tf(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) { struct cv *c = getc_(ctx, a[0]); if (c) for (int i = 0; i < 6; i++) c->m[i] = D(ctx, a[1 + i]); return JS_UNDEFINED; }
// trazado: op 0 begin, 1 move, 2 line, 3 close, 4 quad, 5 cubic, 6 ellipse/arc, 7 rect, 8 arcTo
static JSValue j_path(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c) return JS_UNDEFINED;
    double v[8]; for (int i = 0; i < 8; i++) v[i] = i + 2 < argc ? D(ctx, a[i + 2]) : 0;
    for (int i = 0; i < 8; i++) if (!(v[i] == v[i]) || v[i] > 1e15 || v[i] < -1e15) return JS_UNDEFINED;   // NaN/Infinity: se ignora, como Chrome
    switch (I(ctx, a[1])) {
    case 0: c->np = 0; c->nsp = 0; c->has_cur = 0; break;
    case 1: p_move(c, v[0], v[1]); break;
    case 2: p_line(c, v[0], v[1]); break;
    case 3: p_close(c); break;
    case 4: p_quad(c, v[0], v[1], v[2], v[3]); break;
    case 5: p_cubic(c, v[0], v[1], v[2], v[3], v[4], v[5]); break;
    case 6: p_ellipse(c, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7] != 0); break;
    case 7: p_move(c, v[0], v[1]); p_line(c, v[0] + v[2], v[1]); p_line(c, v[0] + v[2], v[1] + v[3]); p_line(c, v[0], v[1] + v[3]); p_close(c); break;
    case 8: p_arcto(c, v[0], v[1], v[2], v[3], v[4]); break;
    }
    return JS_UNDEFINED;
}
static void paint_from(JSContext *ctx, struct paint *p, JSValueConst col, JSValueConst gid, JSValueConst alpha, JSValueConst op, struct cv *c) {
    memset(p, 0, sizeof *p);
    double av = D(ctx, alpha); if (av < 0) av = 0; if (av > 1) av = 1; p->alpha = (int)(av * 256 + 0.5);
    p->op = I(ctx, op);
    int g = I(ctx, gid);
    if (g >= 0 && g < ngr && GR[g]) {
        p->g = GR[g];
        double *m = c->m, det = m[0] * m[3] - m[1] * m[2];
        if (fabs(det) < 1e-12) { p->g = 0; p->col = 0; return; }
        p->inv[0] = m[3] / det; p->inv[1] = -m[1] / det; p->inv[2] = -m[2] / det; p->inv[3] = m[0] / det;
        p->inv[4] = (m[2] * m[5] - m[3] * m[4]) / det; p->inv[5] = (m[1] * m[4] - m[0] * m[5]) / det;
    } else { double cv = D(ctx, col); p->col = premul((u32)(long long)cv); }
}
// fill(id, col, gid, alpha, op, evenodd)
static JSValue j_fill(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    struct paint p; paint_from(ctx, &p, a[1], a[2], a[3], a[4], c);
    path_edges(c); fill_edges(c, &p, I(ctx, a[5]));
    return JS_UNDEFINED;
}
// stroke(id, col, gid, alpha, op, lw, cap, join, miter)
static JSValue j_stroke(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    struct paint p; paint_from(ctx, &p, a[1], a[2], a[3], a[4], c);
    double lw = D(ctx, a[5]) * scale_of(c); if (!(lw > 0)) return JS_UNDEFINED;
    stroke_path(c, (float)(lw / 2), I(ctx, a[6]), I(ctx, a[7]), (float)D(ctx, a[8]));
    fill_edges(c, &p, 0);
    return JS_UNDEFINED;
}
// rect(id, mode 0 fill / 1 stroke / 2 clear, x, y, w, h, col, gid, alpha, op, lw, join)
static JSValue j_rect(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    int mode = I(ctx, a[1]); double x = D(ctx, a[2]), y = D(ctx, a[3]), w = D(ctx, a[4]), h = D(ctx, a[5]);
    if (!(x == x && y == y && w == w && h == h)) return JS_UNDEFINED;
    // trazado aparte (no toca el de la página)
    float *spt = c->pt; int snp = c->np, spc = c->pcap; int *ssp = c->sp; int snsp = c->nsp, sspc = c->spcap; double sux = c->ux, suy = c->uy; int shc = c->has_cur;
    static float tp[64]; static int tsp[12];
    c->pt = tp; c->np = 0; c->pcap = 32; c->sp = tsp; c->nsp = 0; c->spcap = 4; c->has_cur = 0;
    p_move(c, x, y); p_line(c, x + w, y); p_line(c, x + w, y + h); p_line(c, x, y + h); c->sp[2] = 1;
    struct paint p;
    if (mode == 2) { memset(&p, 0, sizeof p); p.alpha = 256; p.op = 9; path_edges(c); fill_edges(c, &p, 0); }
    else {
        paint_from(ctx, &p, a[6], a[7], a[8], a[9], c);
        if (mode == 0) { path_edges(c); fill_edges(c, &p, 0); }
        else { double lw = D(ctx, a[10]) * scale_of(c); if (lw > 0) { int nd = c->ndash; c->ndash = 0; stroke_path(c, (float)(lw / 2), 0, I(ctx, a[11]), 10); c->ndash = nd; fill_edges(c, &p, 0); } }
    }
    c->pt = spt; c->np = snp; c->pcap = spc; c->sp = ssp; c->nsp = snsp; c->spcap = sspc; c->ux = sux; c->uy = suy; c->has_cur = shc;
    return JS_UNDEFINED;
}
static u8 *mask_of_path(struct cv *c, int evenodd);
static void mask_row(void *ud, int y, int x0, int x1, const float *cov) {
    struct cv *c = ud; u8 *m = c->clip + (long)y * c->w;   // (se usa con c->clip apuntando a la máscara nueva)
    for (int x = x0; x < x1; x++) { float f = cov[x]; if (f > 1) f = 1; if (f > 0) m[x] = (u8)(f * 255 + 0.5f); }
}
static u8 *mask_of_path(struct cv *c, int evenodd) {
    u8 *m = calloc((size_t)c->w * c->h + 1, 1); if (!m) return 0;
    u8 *old = c->clip; c->clip = m; path_edges(c); raster(c->w, c->h, evenodd, mask_row, c); c->clip = old;
    return m;
}
static int in_stack(struct cv *c, u8 *m) { for (int i = 0; i < c->ns; i++) if (c->stk[i] == m) return 1; return 0; }
// clip(id, evenodd) · save(id) · restore(id)
static JSValue j_clip(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    u8 *m = mask_of_path(c, I(ctx, a[1])); if (!m) return JS_UNDEFINED;
    if (c->clip) { long n = (long)c->w * c->h; for (long i = 0; i < n; i++) m[i] = (u8)(m[i] * c->clip[i] / 255); if (!in_stack(c, c->clip)) free(c->clip); }
    c->clip = m; return JS_UNDEFINED;
}
static JSValue j_save(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) { struct cv *c = getc_(ctx, a[0]); if (c && c->ns < NSAVE) c->stk[c->ns++] = c->clip; return JS_UNDEFINED; }
static JSValue j_restore(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->ns) return JS_UNDEFINED;
    u8 *m = c->stk[--c->ns];
    if (c->clip != m && !in_stack(c, c->clip)) free(c->clip);
    c->clip = m; return JS_UNDEFINED;
}
static JSValue j_dash(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c) return JS_UNDEFINED;
    c->dash_off = (float)D(ctx, a[1]); c->ndash = 0;
    for (int i = 2; i < argc && c->ndash < 32; i++) { double d = D(ctx, a[i]); if (!(d >= 0)) { c->ndash = 0; break; } c->dash[c->ndash++] = (float)d; }
    return JS_UNDEFINED;
}
// grad(type, x0, y0, r0, x1, y1, r1) → número; stop(g, off, color)
static JSValue j_grad(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    if (ngr >= NGR) { for (int i = 0; i < ngr; i++) free(GR[i]); ngr = 0; }   // páginas que crean miles: se reciclan
    struct grad *g = calloc(1, sizeof *g); if (!g) return JS_NewInt32(ctx, -1);
    g->type = I(ctx, a[0]); g->x0 = D(ctx, a[1]); g->y0 = D(ctx, a[2]); g->r0 = D(ctx, a[3]); g->x1 = D(ctx, a[4]); g->y1 = D(ctx, a[5]); g->r1 = D(ctx, a[6]);
    GR[ngr] = g; return JS_NewInt32(ctx, ngr++);
}
static JSValue j_stop(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    int id = I(ctx, a[0]); if (id < 0 || id >= ngr || !GR[id]) return JS_UNDEFINED;
    struct grad *g = GR[id]; if (g->ns >= 32) return JS_UNDEFINED;
    float o = (float)D(ctx, a[1]); u32 col = (u32)(long long)D(ctx, a[2]);
    int k = g->ns; while (k > 0 && g->off[k - 1] > o) { g->off[k] = g->off[k - 1]; g->col[k] = g->col[k - 1]; k--; }
    g->off[k] = o; g->col[k] = col; g->ns++; g->lut_ok = 0;
    return JS_UNDEFINED;
}
// color(str) → ARGB o -1
static JSValue j_color(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    const char *s = JS_ToCString(ctx, a[0]); if (!s) return JS_NewInt32(ctx, -1);
    u32 c = 0; int ok = rc_color_str(s, &c); JS_FreeCString(ctx, s);
    return ok ? JS_NewFloat64(ctx, (double)c) : JS_NewInt32(ctx, -1);
}
// text(id, str, x, y, px, bold, italic, fam, align(0 izq 1 centro 2 der), base, col, gid, alpha, op, maxw, lsp)
static JSValue j_text(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    size_t n; const char *s = JS_ToCStringLen(ctx, &n, a[1]); if (!s) return JS_UNDEFINED;
    double x = D(ctx, a[2]), y = D(ctx, a[3]), size = D(ctx, a[4]); int bold = I(ctx, a[5]), ital = I(ctx, a[6]), fam = I(ctx, a[7]), al = I(ctx, a[8]), base = I(ctx, a[9]);
    double maxw = D(ctx, a[14]), lsp = argc > 15 ? D(ctx, a[15]) : 0;
    struct paint p; paint_from(ctx, &p, a[10], a[11], a[12], a[13], c);
    if (p.g) grad_lut(p.g);
    double sc = scale_of(c); int px = (int)(size * sc + 0.5); if (px < 1) px = 1; if (px > 400) px = 400;
    int face = bf_face(fam, bold, ital);
    double wdev = text_width(face, px, s, (int)n, lsp * sc), wu = wdev / sc;          // ancho en unidades del usuario
    double kx = 1; if (maxw > 0 && wu > maxw) kx = maxw / wu;
    int asc, desc, lh; bf_metrics(face, px, &asc, &desc, &lh);
    double ascu = asc / sc, descu = (desc < 0 ? -desc : desc) / sc;
    double ox = x - (al == 1 ? wu * kx / 2 : al == 2 ? wu * kx : 0), oy = y;
    if (base == 1) oy += ascu; else if (base == 2) oy += (ascu - descu) / 2; else if (base == 3) oy -= descu; else if (base == 4) oy += ascu * 0.8;
    // ejes de un píxel del glifo en pantalla
    double ux = c->m[0] / sc * kx, uy = c->m[1] / sc * kx, vx = c->m[2] / sc, vy = c->m[3] / sc;
    double bx = c->m[0] * ox + c->m[2] * oy + c->m[4], by = c->m[1] * ox + c->m[3] * oy + c->m[5];
    double pen = 0; int i = 0;
    while (i < (int)n) {
        int cp = utf8_dec(s, (int)n, &i); if (cp == 0xA0) cp = ' ';
        const struct bglyph *g = bf_glyph(face, px, cp); if (!g) continue;
        double gx = pen + g->xoff, gy = g->yoff;
        glyph_draw(c, &p, g, bx + ux * gx + vx * gy, by + uy * gx + vy * gy, ux, uy, vx, vy);
        pen += g->adv64 / 64.0 + lsp * sc;
    }
    JS_FreeCString(ctx, s); cv_dirty_flag = 1;
    return JS_UNDEFINED;
}
// measure(str, px, bold, italic, fam, lsp) → [ancho, asc, desc]
static JSValue j_measure(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    size_t n; const char *s = JS_ToCStringLen(ctx, &n, a[0]); if (!s) return JS_UNDEFINED;
    double size = D(ctx, a[1]); int px = (int)(size + 0.5); if (px < 1) px = 1; if (px > 400) px = 400;
    int face = bf_face(I(ctx, a[4]), I(ctx, a[2]), I(ctx, a[3]));
    double w = text_width(face, px, s, (int)n, argc > 5 ? D(ctx, a[5]) : 0) * (size / px);
    int asc, desc, lh; bf_metrics(face, px, &asc, &desc, &lh);
    JS_FreeCString(ctx, s);
    JSValue r = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, r, 0, JS_NewFloat64(ctx, w));
    JS_SetPropertyUint32(ctx, r, 1, JS_NewFloat64(ctx, asc * size / px));
    JS_SetPropertyUint32(ctx, r, 2, JS_NewFloat64(ctx, (desc < 0 ? -desc : desc) * size / px));
    return r;
}
// img(id, src (número = lienzo, texto = URL), sx, sy, sw, sh, dx, dy, dw, dh, alpha, op, smooth) → 1 si se dibujó
static JSValue j_img(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_NewInt32(ctx, 0);
    const u32 *src = 0; int sw = 0, sh = 0, pm = 0;
    if (JS_IsNumber(a[1])) { struct cv *s = getc_(ctx, a[1]); if (s && s->px) { src = s->px; sw = s->w; sh = s->h; pm = 1; } }
    else { const char *u = JS_ToCString(ctx, a[1]); if (u) { src = bjs_img_px(u, &sw, &sh); JS_FreeCString(ctx, u); } }
    if (!src || sw <= 0 || sh <= 0) return JS_NewInt32(ctx, 0);
    double v[8]; for (int i = 0; i < 8; i++) v[i] = D(ctx, a[2 + i]);
    if (v[2] < 0) { v[0] += v[2]; v[2] = -v[2]; } if (v[3] < 0) { v[1] += v[3]; v[3] = -v[3]; }
    if (v[2] == 0 && v[3] == 0) { v[2] = sw; v[3] = sh; }                       // sin recorte: la imagen entera
    if (v[6] == -1e300) { v[6] = v[2]; v[7] = v[3]; }
    struct paint p; memset(&p, 0, sizeof p); double al = D(ctx, a[10]); if (al < 0) al = 0; if (al > 1) al = 1; p.alpha = (int)(al * 256 + 0.5); p.op = I(ctx, a[11]);
    if (src == c->px) {                                                          // de sí mismo: copia antes
        u32 *cp = malloc((size_t)sw * sh * 4); if (!cp) return JS_NewInt32(ctx, 0); memcpy(cp, src, (size_t)sw * sh * 4);
        draw_image(c, cp, sw, sh, pm, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], &p, I(ctx, a[12])); free(cp);
    } else draw_image(c, src, sw, sh, pm, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], &p, I(ctx, a[12]));
    return JS_NewInt32(ctx, 1);
}
// natural(src) → [w, h] de una imagen ya cargada (o [0, 0])
static JSValue j_natural(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    int w = 0, h = 0; const char *u = JS_ToCString(ctx, a[0]); if (u) { if (!bjs_img_px(u, &w, &h)) w = h = 0; JS_FreeCString(ctx, u); }
    JSValue r = JS_NewArray(ctx); JS_SetPropertyUint32(ctx, r, 0, JS_NewInt32(ctx, w)); JS_SetPropertyUint32(ctx, r, 1, JS_NewInt32(ctx, h)); return r;
}
static void free_buf(JSRuntime *rt, void *op, void *p) { free(p); }
// get(id, x, y, w, h) → ArrayBuffer RGBA
static JSValue j_get(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); int x = I(ctx, a[1]), y = I(ctx, a[2]), w = I(ctx, a[3]), h = I(ctx, a[4]);
    if (w <= 0 || h <= 0 || (long)w * h > (64l << 20)) return JS_UNDEFINED;
    u8 *o = calloc((size_t)w * h, 4); if (!o) return JS_UNDEFINED;
    if (c && c->px) for (int yy = 0; yy < h; yy++) { int sy = y + yy; if (sy < 0 || sy >= c->h) continue;
        for (int xx = 0; xx < w; xx++) { int sx = x + xx; if (sx < 0 || sx >= c->w) continue;
            u32 v = c->px[(long)sy * c->w + sx], al = v >> 24; u8 *d = o + ((long)yy * w + xx) * 4;
            if (al) { d[0] = (u8)((v >> 16 & 255) * 255 / al); d[1] = (u8)((v >> 8 & 255) * 255 / al); d[2] = (u8)((v & 255) * 255 / al); } d[3] = (u8)al; } }
    return JS_NewArrayBuffer(ctx, o, (size_t)w * h * 4, free_buf, 0, 0);
}
// put(id, buffer, w, h, dx, dy, x0, y0, x1, y1)
static JSValue j_put(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c || !c->px) return JS_UNDEFINED;
    size_t bl; u8 *b = JS_GetArrayBuffer(ctx, &bl, a[1]); if (!b) { JS_FreeValue(ctx, JS_GetException(ctx)); return JS_UNDEFINED; }
    int w = I(ctx, a[2]), h = I(ctx, a[3]), dx = I(ctx, a[4]), dy = I(ctx, a[5]), x0 = I(ctx, a[6]), y0 = I(ctx, a[7]), x1 = I(ctx, a[8]), y1 = I(ctx, a[9]);
    if ((size_t)w * h * 4 > bl) return JS_UNDEFINED;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > w) x1 = w; if (y1 > h) y1 = h;
    for (int yy = y0; yy < y1; yy++) { int ty = dy + yy; if (ty < 0 || ty >= c->h) continue;
        for (int xx = x0; xx < x1; xx++) { int tx = dx + xx; if (tx < 0 || tx >= c->w) continue;
            const u8 *s = b + ((long)yy * w + xx) * 4; u32 v = (u32)s[3] << 24 | (u32)s[0] << 16 | (u32)s[1] << 8 | s[2];
            c->px[(long)ty * c->w + tx] = premul(v); } }
    cv_dirty_flag = 1; return JS_UNDEFINED;
}
static JSValue j_png(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c) return JS_UNDEFINED;
    long n = 0; u8 *p = png_make(c, &n); if (!p) return JS_UNDEFINED;
    return JS_NewArrayBuffer(ctx, p, (size_t)n, free_buf, 0, 0);
}
// inpath(id, x, y, evenodd) → ¿el punto (pantalla) está dentro del trazado?
static int hit; static int hit_x;
static void hit_row(void *ud, int y, int x0, int x1, const float *cov) { if (hit_x >= x0 && hit_x < x1 && cov[hit_x] > 0.2f) hit = 1; }
static JSValue j_inpath(JSContext *ctx, JSValueConst t, int argc, JSValueConst *a) {
    struct cv *c = getc_(ctx, a[0]); if (!c) return JS_FALSE;
    float x = (float)D(ctx, a[1]), y = (float)D(ctx, a[2]);
    int ix = (int)floor(x), iy = (int)floor(y); if (ix < 0 || iy < 0 || ix > 30000 || iy > 30000) return JS_FALSE;
    path_edges(c); for (int i = 0; i < ne; i++) { E[i].y0 -= iy; E[i].y1 -= iy; }
    hit = 0; hit_x = ix; raster(ix + 2, 1, I(ctx, a[3]), hit_row, 0);
    return JS_NewBool(ctx, hit);
}

void canvas_js_init(JSContext *ctx, JSValue b) {
    cctx = ctx;
    static const struct { const char *n; JSCFunction *f; int a; } F[] = {
        { "cv_new", j_new, 2 }, { "cv_size", j_size, 3 }, { "cv_del", j_del, 1 }, { "cv_tf", j_tf, 7 }, { "cv_path", j_path, 10 },
        { "cv_fill", j_fill, 6 }, { "cv_stroke", j_stroke, 9 }, { "cv_rect", j_rect, 12 }, { "cv_clip", j_clip, 2 }, { "cv_save", j_save, 1 },
        { "cv_restore", j_restore, 1 }, { "cv_dash", j_dash, 2 }, { "cv_grad", j_grad, 7 }, { "cv_stop", j_stop, 3 }, { "cv_color", j_color, 1 },
        { "cv_text", j_text, 16 }, { "cv_measure", j_measure, 6 }, { "cv_img", j_img, 13 }, { "cv_natural", j_natural, 1 }, { "cv_get", j_get, 5 },
        { "cv_put", j_put, 10 }, { "cv_png", j_png, 1 }, { "cv_inpath", j_inpath, 4 },
    };
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) JS_SetPropertyStr(ctx, b, F[i].n, JS_NewCFunction(ctx, F[i].f, F[i].n, F[i].a));
}
