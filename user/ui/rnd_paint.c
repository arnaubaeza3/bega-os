// Bega OS — Bega Render: lista de dibujo, pintado, SVG y "qué hay bajo el ratón". Creado por Arnau.
#include "rnd.h"
#include "../ext/ext.h"
void *malloc(unsigned long n); void *realloc(void *p, unsigned long n); void free(void *p);
double sqrt(double); double sin(double); double cos(double); double atan2(double, double);
static float sqrtf(float x) { return (float)sqrt(x); }
static float sinf(float x) { return (float)sin(x); }
static float cosf(float x) { return (float)cos(x); }
static float atan2f(float y, float x) { return (float)atan2(y, x); }
static float fabsf(float x) { return x < 0 ? -x : x; }

#define S(x_) (&R.cs[R.n[x_].st])
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == ','; }
static float bwd(const struct cstyle *s, int i) { return s->bs[i] ? s->bw[i] : 0; }

// ---------------- Recortes ----------------
struct clipr { float x0, y0, x1, y1; u8 fixed; };
static struct clipr *CL; static int ncl, clcap;
static int clip_add(float x0, float y0, float x1, float y1, int parent, int fixed) {
    if (parent >= 0) { struct clipr *p = &CL[parent]; if (p->x0 > x0) x0 = p->x0; if (p->y0 > y0) y0 = p->y0; if (p->x1 < x1) x1 = p->x1; if (p->y1 < y1) y1 = p->y1; }
    if (ncl + 1 > clcap) { int nc = clcap ? clcap * 2 : 256; void *q = realloc(CL, (unsigned long)nc * sizeof *CL); if (!q) return parent; CL = q; clcap = nc; }
    CL[ncl].x0 = x0; CL[ncl].y0 = y0; CL[ncl].x1 = x1; CL[ncl].y1 = y1; CL[ncl].fixed = (u8)fixed;
    return ncl++;
}

// ---------------- Construcción ----------------
static struct ditem *add(int kind, float x, float y, float w, float h, int layer, int clip, int fixed) {
    if (R.nd + 1 > R.dcap) { int nc = R.dcap ? R.dcap * 2 : 8192; void *q = realloc(R.d, (unsigned long)nc * sizeof(struct ditem)); if (!q) return 0; R.d = q; R.dcap = nc; }
    struct ditem *d = &R.d[R.nd++];
    for (int i = 0; i < (int)sizeof *d; i++) ((u8 *)d)[i] = 0;
    d->kind = (u8)kind; d->x = x; d->y = y; d->w = w; d->h = h; d->layer = (short)layer; d->fixed = (u8)fixed;
    d->a = clip; d->link = -1; d->node = -1;
    return d;
}
static u32 fade(u32 c, int op) { if (op >= 255) return c; u32 a = (c >> 24) * (u32)op / 255; return a << 24 | (c & 0xFFFFFF); }
static void box_paint(int n, float x, float y, float w, float h, int layer, int clip, int fixed, int op) {
    const struct cstyle *s = S(n);
    float r = s->radius; if (r > w / 2) r = w / 2; if (r > h / 2) r = h / 2;
    if (s->has_shadow && (s->shadow_col >> 24)) {
        struct ditem *d = add(DI_SHADOW, x + s->shadow_x - s->shadow_spread, y + s->shadow_y - s->shadow_spread, w + 2 * s->shadow_spread, h + 2 * s->shadow_spread, layer, clip, fixed);
        if (d) { d->col = fade(s->shadow_col, op); d->r = r; d->bw = s->shadow_blur; }
    }
    if (s->bdblur) { struct ditem *d = add(DI_BACKDROP, x, y, w, h, layer, clip, fixed); if (d) { d->r = r; d->b = s->bdblur; } }   // cristal esmerilado
    if (s->masked) return;                                 // iconos hechos con máscaras: sin la máscara no se pueden dibujar bien
    if (s->bg >> 24) { struct ditem *d = add(DI_RECT, x, y, w, h, layer, clip, fixed); if (d) { d->col = fade(s->bg, op); d->r = r; d->node = n; d->rsq = s->rsq; } }
    if (s->bg_grad) {
        float gx = x, gy = y, gw = w, gh = h;
        if (s->bgsz_len) {                                  // background-size con medidas: el degradado ocupa solo eso (subrayados animados, barras)
            gw = s->bgsw.k == LK_AUTO ? w : s->bgsw.px + s->bgsw.pct * w / 100;
            gh = s->bgsh.k == LK_AUTO ? h : s->bgsh.px + s->bgsh.pct * h / 100;
            if (s->bgp_px) { gx = x + s->bgpx; gy = y + s->bgpy; } else { gx = x + (w - gw) * s->bgposx; gy = y + (h - gh) * s->bgposy; }
        }
        if (gw >= 0.5f && gh >= 0.5f) { struct ditem *d = add(DI_GRAD, gx, gy, gw, gh, layer, clip, fixed); if (d) { d->col = fade(s->grad0, op); d->col2 = fade(s->grad1, op); d->r = s->bgsz_len ? 0 : r; d->bw = s->grad_angle; } }
    }
    if (s->bgimg >= 0) { struct ditem *d = add(DI_IMG, x, y, w, h, layer, clip, fixed); if (d) { d->b = s->bgimg; d->c = 10 + s->bgsize;
        if (!s->bgsize && s->bgsz_len) { d->c = 14; d->uw = s->bgsw.k == LK_AUTO ? -1 : s->bgsw.px + s->bgsw.pct * w / 100; d->bw = s->bgsh.k == LK_AUTO ? -1 : s->bgsh.px + s->bgsh.pct * h / 100; }   // background-size: 120px 40px
        d->r = r; d->col = (u32)(s->bgposx * 100) << 8 | (u32)(s->bgposy * 100); d->col2 = s->bgrep;
        if (s->bgp_px) { d->col = 0x80000000u | (u32)((int)s->bgpx & 0x7FFF) << 15 | (u32)((int)s->bgpy & 0x7FFF); } } }
    float b[4]; int any = 0; for (int i = 0; i < 4; i++) { b[i] = bwd(s, i); if (b[i] > 0 && (s->bcol[i] >> 24)) any = 1; }
    if (any) {
        struct ditem *d = add(DI_BORDER, x, y, w, h, layer, clip, fixed);
        if (d) { d->r = r; d->node = n; d->col = fade(s->bcol[0], op); d->col2 = (u32)op; d->rsq = s->rsq; }
    }
}
static int build_link;
static void walk(int n, float ox, float oy, int layer, int clip, int fixed, int op) {
    struct rnode *r = &R.n[n];
    if (r->type != N_ELEM) return;
    const struct cstyle *s = S(n);
    if (s->display == D_NONE) return;
    int o = op * s->opacity / 255;
    if (o <= 3) return;
    if (r->flags & NF_FIXED) fixed = 1;
    float x = ox + r->x, y = oy + r->y;
    int lay = layer;
    // Capas: cada contexto de apilamiento tiene una base par; lo posicionado sin z-index va en base+1 (encima de lo normal,
    // y entre sí en el orden del documento, como en CSS); con z-index, un contexto nuevo más arriba
    if (s->position != P_STATIC) {
        if (s->zauto) lay = layer | 1;
        else if (s->zindex < 0) lay = (layer & ~1) - 2;
        else { int z = s->zindex > 10000 ? 10000 : s->zindex; int v = (layer & ~1) + 2 * z + 2; lay = v > 30000 ? 30000 : v; }
    }
    int vis = !s->vis;
    int t = r->tag;
    int inline_elem = s->display == D_INLINE && t != T_IMG && t != T_INPUT && t != T_SELECT && t != T_TEXTAREA && t != T_SVG && t != T_VIDEO && t != T_IFRAME && t != T_CANVAS;
    if (vis && !inline_elem && n != R.html && n != R.body) box_paint(n, x, y, r->w, r->h, lay, clip, fixed, o);
    else if (vis && (n == R.body || n == R.html)) {
        // el fondo de html/body pinta toda la página (lo pone web.c)
        if (s->bg_grad || s->bgimg >= 0) box_paint(n, x, y, r->w, r->h, lay, clip, fixed, o);
    }
    float bl = bwd(s, 3), bt = bwd(s, 0), br = bwd(s, 1), bb = bwd(s, 2);
    float pl = rc_lenv(&s->p[3], r->w), pt = rc_lenv(&s->p[0], r->w), pr = rc_lenv(&s->p[1], r->w), pb = rc_lenv(&s->p[2], r->w);
    if (vis) {
        float cx = x + bl + pl, cy = y + bt + pt, cw = r->w - bl - br - pl - pr, ch = r->h - bt - bb - pt - pb;
        if (t == T_IMG && r->img >= 0) { struct ditem *d = add(DI_IMG, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->b = r->img; d->c = s->object_fit; d->r = s->radius; d->link = r->link; d->node = n; } }
        else if (t == T_IMG) {
            const char *alt = rh_attr(n, "alt");
            if (alt && alt[0] && cw > 20 && ch > 14) { struct ditem *d = add(DI_TEXT, cx + 2, cy + 14, cw, 16, lay, clip, fixed); if (d) { int l = 0; while (alt[l]) l++; d->b = l; d->c = 13; d->face = 0; d->col = 0xFF70757A; d->link = r->link; d->node = n; d->col2 = (u32)(alt - R.sp); } }
        }
        else if (t == T_INPUT) {
            const char *ty = rh_attr(n, "type");
            if (ty && (ty[0] == 'c' || ty[0] == 'r')) { struct ditem *d = add(DI_CHECK, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->c = ty[0] == 'r'; d->b = web_checked(n); } }
            else { struct ditem *d = add(DI_FIELD, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->col = fade(s->color, o); d->c = (int)(s->fsize + 0.5f); d->face = (u8)rl_face(s); d->link = r->link; } }
        }
        else if (t == T_SELECT || t == T_TEXTAREA) { struct ditem *d = add(DI_FIELD, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->col = fade(s->color, o); d->c = (int)(s->fsize + 0.5f); d->face = (u8)rl_face(s); } }
        else if (t == T_AUDIO) { struct ditem *d = add(DI_FIELD, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->c = -1; } }
        else if (t == T_SVG) { struct ditem *d = add(DI_SVG, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->col = fade(s->color, o); d->link = r->link; } }
        else if (t == T_VIDEO || t == T_IFRAME || t == T_EMBED || t == T_OBJECT || t == T_CANVAS) {
            if (r->img >= 0) { struct ditem *d = add(DI_IMG, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->b = r->img; d->c = 2; d->link = r->link; } }
            else if (t == T_CANVAS) { const char *cv = rh_attr(n, "data-bcv");
                if (cv) { int id = 0; while (*cv >= '0' && *cv <= '9') id = id * 10 + (*cv++ - '0'); struct ditem *d = add(DI_CANVAS, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->b = id; d->node = n; } } }
            else {
                const char *vs = t == T_VIDEO ? rh_attr(n, "src") : 0; int kids = 0;
                if (t == T_VIDEO) for (int c = R.n[n].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM) kids = 1;
                int empty = t == T_VIDEO && !kids && (!vs || !vs[0] || (vs[0] == 'b' && vs[1] == 'l'));   // la página aún no ha puesto el vídeo
                if (!empty) { struct ditem *d = add(DI_RECT, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->col = 0xFF202124; d->r = 8; } } }
            if (t == T_VIDEO || t == T_IFRAME) { struct ditem *d = add(DI_FIELD, cx, cy, cw, ch, lay, clip, fixed); if (d) { d->node = n; d->c = -1; d->link = r->link; } }
        }
    }
    // recorte para los hijos
    int cclip = clip;
    if (r->flags & NF_CLIP) cclip = clip_add(x + bl, y + bt, x + r->w - br, y + r->h - bb, clip, fixed);
    float y0 = y; if (s->ovf == O_SCROLL) y -= r->scy;                // caja con su propio desplazamiento
    // trozos de línea de este bloque
    // primero los fondos de los elementos en línea (<code>, <mark>...), después el texto encima
    if (vis) for (int f = r->ffirst; f >= 0; f = R.fr[f].next) { struct frag *fr = &R.fr[f]; if (fr->kind == FR_RECT && !R.cs[fr->st].vis) box_paint(fr->node, x + fr->x, y + fr->y, fr->w, fr->h, lay, cclip, fixed, o); }
    if (vis) for (int f = r->ffirst; f >= 0; f = R.fr[f].next) {
        struct frag *fr = &R.fr[f];
        const struct cstyle *fs = &R.cs[fr->st];
        if (fs->vis) continue;
        if (fr->kind == FR_RECT) continue;
        if (fr->kind == FR_BULLET) {
            struct ditem *d = add(DI_BULLET, x + fr->x, y + fr->y, 0, 0, lay, cclip, fixed);
            if (d) { d->col = fade(fs->color, o); d->c = (int)(fs->fsize + 0.5f); d->b = fr->len; d->face = (u8)rl_face(fs); d->bw = (float)fr->off; }
            continue;
        }
        float uw = fr->w;                                      // el subrayado sigue por el espacio hasta la palabra siguiente
        if (fs->deco && fr->next >= 0) { struct frag *nx = &R.fr[fr->next]; if (nx->kind == FR_TEXT && nx->y == fr->y && nx->x > fr->x && R.cs[nx->st].deco == fs->deco && nx->link == fr->link) uw = nx->x - fr->x; }
        struct ditem *d = add(DI_TEXT, x + fr->x, y + fr->y + fr->base, fr->w, fr->h, lay, cclip, fixed);
        if (d) { d->col = fade(fs->color, o); d->c = (int)(fs->fsize + 0.5f); d->b = fr->len; d->col2 = (u32)fr->off; d->face = (u8)rl_face(fs); d->deco = fs->deco; d->link = fr->link; d->node = fr->node; d->bw = fs->lspace; d->h = fr->h; d->r = fr->base; d->uw = uw; }
    }
    for (int c = r->first; c >= 0; c = R.n[c].next) walk(c, x, y, lay, cclip, fixed, o);
    (void)y0;
}
static struct ditem *tmpd; static int tmpcap;
void rp_build(void) {
    R.nd = 0; ncl = 0; build_link = -1;
    walk(R.html, 0, 0, 0, -1, 0, 255);
    // orden por capas (estable)
    int n = R.nd;
    if (n > tmpcap) { free(tmpd); tmpd = malloc((unsigned long)n * sizeof(struct ditem)); tmpcap = tmpd ? n : 0; }
    if (!tmpd) return;
    int lo = 0, hi = 0; for (int i = 0; i < n; i++) { if (R.d[i].layer < lo) lo = R.d[i].layer; if (R.d[i].layer > hi) hi = R.d[i].layer; }
    if (lo == hi) return;
    int k = 0;
    // capas distintas que existen (pocas): pasadas por cada una
    int last = lo - 1;
    for (;;) {
        int cur = 1 << 30; for (int i = 0; i < n; i++) if (R.d[i].layer > last && R.d[i].layer < cur) cur = R.d[i].layer;
        if (cur == 1 << 30) break;
        for (int i = 0; i < n; i++) if (R.d[i].layer == cur) tmpd[k++] = R.d[i];
        last = cur;
    }
    for (int i = 0; i < k; i++) R.d[i] = tmpd[i];
}

// ---------------- Primitivas ----------------
static u32 blend1(u32 dst, u32 src, int a) { return mix(dst, src & 0xFFFFFF, a); }
static void fill_a(Surf *s, int x, int y, int w, int h, u32 c) {
    int a = (int)(c >> 24); if (a <= 0) return;
    blend(s, x, y, w, h, c & 0xFFFFFF, a);
}
static void rrect_a(Surf *s, int x, int y, int w, int h, int r, u32 c) {
    int a = (int)(c >> 24); if (a <= 0 || w <= 0 || h <= 0) return;
    if (r > 0) rrect(s, x, y, w, h, r, c & 0xFFFFFF, a); else blend(s, x, y, w, h, c & 0xFFFFFF, a);
}
// Igual, pero con algunas esquinas rectas: se pinta por cuartos, cada uno recortado a su zona
static void quarters(Surf *s, int x, int y, int w, int h, int sq, void (*fn)(Surf *, int, int, int, int, int, u32, int), int r, u32 c, int a) {
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1, mx = x + w / 2, my = y + h / 2;
    static const int bit[4] = { 1, 2, 8, 4 };                      // cuartos: arriba-izq, arriba-der, abajo-izq, abajo-der
    for (int q = 0; q < 4; q++) {
        int qx0 = q & 1 ? mx : x, qx1 = q & 1 ? x + w : mx, qy0 = q & 2 ? my : y, qy1 = q & 2 ? y + h : my;
        s->cx0 = qx0 > ox0 ? qx0 : ox0; s->cx1 = qx1 < ox1 ? qx1 : ox1; s->cy0 = qy0 > oy0 ? qy0 : oy0; s->cy1 = qy1 < oy1 ? qy1 : oy1;
        if (s->cx0 < s->cx1 && s->cy0 < s->cy1) fn(s, x, y, w, h, sq & bit[q] ? 0 : r, c, a);
    }
    s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
}
static void rrect_q(Surf *s, int x, int y, int w, int h, int r, u32 c, int sq) {
    int a = (int)(c >> 24); if (a <= 0 || w <= 0 || h <= 0) return;
    if (!sq || r <= 0) { rrect_a(s, x, y, w, h, r, c); return; }
    if (sq == 15) { blend(s, x, y, w, h, c & 0xFFFFFF, a); return; }
    quarters(s, x, y, w, h, sq, rrect, r, c & 0xFFFFFF, a);
}
static void rline_sq(Surf *s, int x, int y, int w, int h, int r, u32 c, int a) {
    if (r > 0) rrect_line(s, x, y, w, h, r, c, a);
    else { blend(s, x, y, w, 1, c, a); blend(s, x, y + h - 1, w, 1, c, a); blend(s, x, y + 1, 1, h - 2, c, a); blend(s, x + w - 1, y + 1, 1, h - 2, c, a); }
}
void rp_text(Surf *s, int face, int px, float x, int y, const char *t, int n, u32 col, float lsp) {
    int a0 = (int)(col >> 24); if (a0 <= 0) return;
    u32 c = col & 0xFFFFFF;
    float pen = x; int i = 0;
    while (i < n) {
        int cp = rh_utf8(t, n, &i);
        if (cp == 0xA0) cp = ' ';
        const struct bglyph *g = bf_glyph(face, px, cp);
        if (!g) continue;
        if (g->bmp) {
            int gx = (int)(pen + 0.5f) + g->xoff, gy = y + g->yoff;
            int x0 = gx < s->cx0 ? s->cx0 : gx, x1 = gx + g->w > s->cx1 ? s->cx1 : gx + g->w;
            int y0 = gy < s->cy0 ? s->cy0 : gy, y1 = gy + g->h > s->cy1 ? s->cy1 : gy + g->h;
            for (int yy = y0; yy < y1; yy++) {
                const u8 *row = g->bmp + (yy - gy) * g->w;
                u32 *p = s->px + (long)yy * s->stride;
                for (int xx = x0; xx < x1; xx++) { int k = row[xx - gx]; if (k) { k = k * a0 / 255; p[xx] = k >= 255 ? c : mix(p[xx], c, k); } }
            }
        }
        pen += g->adv64 / 64.0f + lsp;
    }
}
static void gradient(Surf *s, int x, int y, int w, int h, u32 c0, u32 c1, float ang, int r) {
    int vert = !((ang > 45 && ang < 135) || (ang > 225 && ang < 315));
    int flip = vert ? (ang > 90 && ang < 270 ? 0 : 1) : (ang < 180 ? 0 : 1);
    int n = vert ? h : w; if (n <= 0) return;
    for (int i = 0; i < n; i++) {
        int t = n > 1 ? i * 255 / (n - 1) : 0; if (flip) t = 255 - t;
        u32 a = ((c0 >> 24) * (u32)(255 - t) + (c1 >> 24) * (u32)t) / 255;
        u32 rgb = mix(c0 & 0xFFFFFF, c1 & 0xFFFFFF, t);
        if (vert) { int rr = (i < r || i >= h - r) ? r : 0; (void)rr; blend(s, x + (r && (i < r || i >= h - r) ? r / 3 : 0), y + i, w - (r && (i < r || i >= h - r) ? 2 * (r / 3) : 0), 1, rgb, (int)a); }
        else blend(s, x + i, y, 1, h, rgb, (int)a);
    }
}
// <canvas>: sus píxeles (premultiplicados) estirados a la caja del elemento
const u32 *bjs_canvas(int id, int *w, int *h);
static void draw_canvas(Surf *s, int dx, int dy, int dw, int dh, int id) {
    int cw, ch; const u32 *p = bjs_canvas(id, &cw, &ch); if (!p || cw <= 0 || ch <= 0 || dw <= 0 || dh <= 0) return;
    int y0 = dy < s->cy0 ? s->cy0 : dy, y1 = dy + dh > s->cy1 ? s->cy1 : dy + dh, x0 = dx < s->cx0 ? s->cx0 : dx, x1 = dx + dw > s->cx1 ? s->cx1 : dx + dw;
    int same = cw == dw && ch == dh;
    for (int y = y0; y < y1; y++) {
        int sy = same ? y - dy : (int)((long)(y - dy) * ch / dh); const u32 *srow = p + (long)sy * cw; u32 *d = s->px + (long)y * s->stride;
        for (int x = x0; x < x1; x++) {
            u32 c = srow[same ? x - dx : (int)((long)(x - dx) * cw / dw)], a = c >> 24;
            if (!a) continue;
            if (a == 255) { d[x] = c & 0xFFFFFF; continue; }
            u32 o = d[x], ia = 255 - a;
            d[x] = ((c >> 16 & 255) + ((o >> 16 & 255) * ia + 127) / 255) << 16 | ((c >> 8 & 255) + ((o >> 8 & 255) * ia + 127) / 255) << 8 | ((c & 255) + ((o & 255) * ia + 127) / 255);
        }
    }
}
int web_img_ratio_only(int id);
static void draw_img(Surf *s, int dx, int dy, int dw, int dh, int id, int fit, int radius, u32 pos, int rep, float ew, float eh) {
    int iw, ih;
    if (dw <= 0 || dh <= 0 || !web_img_size(id, &iw, &ih) || iw <= 0 || ih <= 0) return;
    int tw = dw, th = dh, ox = 0, oy = 0;
    float px = (float)(pos >> 8 & 255) / 100, py = (float)(pos & 255) / 100;
    if (fit >= 10) {                                         // fondo: 10 auto, 11 cover, 12 contain, 13 100%
        int m = fit - 10;
        if (m == 1) { if ((long)iw * dh > (long)ih * dw) { th = dh; tw = iw * dh / ih; } else { tw = dw; th = ih * dw / iw; } }
        else if (m == 2) { if ((long)iw * dh > (long)ih * dw) { tw = dw; th = ih * dw / iw; } else { th = dh; tw = iw * dh / ih; } }
        else if (m == 3) { tw = dw; th = dh; }
        else if (m == 4) { if (ew > 0 && eh > 0) { tw = (int)(ew + 0.5f); th = (int)(eh + 0.5f); } else if (ew > 0) { tw = (int)(ew + 0.5f); th = (int)((float)ih * ew / iw + 0.5f); } else if (eh > 0) { th = (int)(eh + 0.5f); tw = (int)((float)iw * eh / ih + 0.5f); } else { tw = iw; th = ih; } if (tw < 1) tw = 1; if (th < 1) th = 1; }
        else if (web_img_ratio_only(id)) { if ((long)iw * dh > (long)ih * dw) { tw = dw; th = ih * dw / iw; } else { th = dh; tw = iw * dh / ih; } }   // SVG sin tamaño propio: como contain (lo dice la norma)
        else { tw = iw; th = ih; }
        ox = (int)((dw - tw) * px); oy = (int)((dh - th) * py);
        if (pos & 0x80000000u) {                               // posición en píxeles (sprites): se recorta a la caja
            int ax = (int)(pos >> 15 & 0x7FFF), ay = (int)(pos & 0x7FFF); if (ax & 0x4000) ax -= 0x8000; if (ay & 0x4000) ay -= 0x8000;
            ox = ax; oy = ay;
            if (rep == 2 || rep == 1) {                         // repeat-x: la franja de la imagen a lo ancho
                const u32 *p = web_img_scaled(id, tw, th); if (!p) return;
                for (int yy = 0; yy < dh; yy++) { int sy = yy - oy; if (sy < 0 || sy >= th) continue; int dyy = dy + yy; if (dyy < s->cy0 || dyy >= s->cy1) continue;
                    u32 *d = s->px + (long)dyy * s->stride; const u32 *srow = p + (long)sy * tw;
                    for (int xx = 0; xx < dw; xx++) { int dxx = dx + xx; if (dxx < s->cx0 || dxx >= s->cx1) continue; int sx = ((xx - ox) % tw + tw) % tw; u32 c = srow[sx]; u32 a = c >> 24; if (a >= 255) d[dxx] = c & 0xFFFFFF; else if (a) d[dxx] = mix(d[dxx], c & 0xFFFFFF, (int)a); } }
                return;
            }
        }
        if ((m == 0 || m == 4) && rep && tw > 0 && th > 0 && (tw < dw || th < dh)) {   // mosaico
            const u32 *p = web_img_scaled(id, tw, th); if (!p) return;
            Surf src; s_init(&src, (u32 *)p, tw, th, tw);
            for (int yy = 0; yy < dh; yy += th) for (int xx = 0; xx < dw; xx += tw) {
                int ww = tw < dw - xx ? tw : dw - xx, hh = th < dh - yy ? th : dh - yy;
                blit(s, dx + xx, dy + yy, &src, 0, 0, ww, hh);
            }
            return;
        }
    } else if (fit == 1) { if ((long)iw * dh > (long)ih * dw) { th = dh; tw = iw * dh / ih; } else { tw = dw; th = ih * dw / iw; } ox = (dw - tw) / 2; oy = (dh - th) / 2; }
    else if (fit == 2) { if ((long)iw * dh > (long)ih * dw) { tw = dw; th = ih * dw / iw; } else { th = dh; tw = iw * dh / ih; } ox = (dw - tw) / 2; oy = (dh - th) / 2; }
    if (tw <= 0 || th <= 0 || tw > 6000 || th > 6000) return;
    const u32 *p = web_img_scaled(id, tw, th); if (!p) return;
    // recorte a la caja (y esquinas redondeadas)
    int x0 = dx + ox, y0 = dy + oy;
    int cx0 = s->cx0, cy0 = s->cy0, cx1 = s->cx1, cy1 = s->cy1;
    int bx0 = dx > cx0 ? dx : cx0, by0 = dy > cy0 ? dy : cy0, bx1 = dx + dw < cx1 ? dx + dw : cx1, by1 = dy + dh < cy1 ? dy + dh : cy1;
    int r = radius; if (r > dw / 2) r = dw / 2; if (r > dh / 2) r = dh / 2;
    for (int yy = by0; yy < by1; yy++) {
        int sy = yy - y0; if (sy < 0 || sy >= th) continue;
        u32 *d = s->px + (long)yy * s->stride; const u32 *srow = p + (long)sy * tw;
        int xa = bx0, xb = bx1;
        if (r > 0) {                                         // esquinas: recorte circular sencillo
            int ry = yy - dy < r ? r - (yy - dy) : (dy + dh - 1 - yy < r ? r - (dy + dh - 1 - yy) : 0);
            if (ry > 0) { float k = (float)r * r - (float)ry * ry; int cut = r - (int)(k > 0 ? sqrtf(k) : 0); if (xa < dx + cut) xa = dx + cut; if (xb > dx + dw - cut) xb = dx + dw - cut; }
        }
        for (int xx = xa; xx < xb; xx++) {
            int sx = xx - x0; if (sx < 0 || sx >= tw) continue;
            u32 c = srow[sx]; u32 a = c >> 24;
            if (a >= 255) d[xx] = c & 0xFFFFFF; else if (a) d[xx] = mix(d[xx], c & 0xFFFFFF, (int)a);
        }
    }
}

// ---------------- SVG ----------------
// Formas (path, circle, rect, polygon...) -> polígonos -> relleno con antialiasing.
#define SV_MAXPT 16384
static float *SX, *SY; static int *SC; static int nsp, ncont;     // puntos y contornos
static int cont_start[2048];
struct mat { float a, b, c, d, e, f; };
static struct mat M;
static void sp_reset(void) { nsp = 0; ncont = 0; }
static void sp_move(float x, float y) {
    if (!SX) { SX = malloc(SV_MAXPT * 4); SY = malloc(SV_MAXPT * 4); SC = malloc(SV_MAXPT * 4); }
    if (!SX || !SY || ncont >= 2048 || nsp >= SV_MAXPT) return;
    cont_start[ncont++] = nsp;
    SX[nsp] = M.a * x + M.c * y + M.e; SY[nsp] = M.b * x + M.d * y + M.f; nsp++;
}
static void sp_line(float x, float y) {
    if (!SX || nsp >= SV_MAXPT || !ncont) return;
    SX[nsp] = M.a * x + M.c * y + M.e; SY[nsp] = M.b * x + M.d * y + M.f; nsp++;
}
static float *ACC; static int acc_w;
// rellenar el polígono actual en un mapa de opacidad (w x h)
static void sp_fill(u8 *mask, int w, int h, int evenodd) {
    if (!ncont || !SX) return;
    if (acc_w < w + 2) { free(ACC); ACC = malloc((unsigned long)(w + 2) * 4); acc_w = ACC ? w + 2 : 0; }
    if (!ACC) return;
    float ymin = 1e9f, ymax = -1e9f; for (int i = 0; i < nsp; i++) { if (SY[i] < ymin) ymin = SY[i]; if (SY[i] > ymax) ymax = SY[i]; }
    int r0 = (int)ymin; if (r0 < 0) r0 = 0; int r1 = (int)ymax + 1; if (r1 > h) r1 = h;
    static float xs[1024]; static int ws[1024];
    for (int row = r0; row < r1; row++) {
        for (int i = 0; i < w + 2; i++) ACC[i] = 0;
        int any = 0;
        for (int sub = 0; sub < 4; sub++) {
            float sy = row + (sub + 0.5f) / 4;
            int nx = 0;
            for (int c = 0; c < ncont; c++) {
                int a0 = cont_start[c], a1 = c + 1 < ncont ? cont_start[c + 1] : nsp;
                for (int i = a0; i < a1; i++) {
                    int j = i + 1 < a1 ? i + 1 : a0;
                    float y0 = SY[i], y1 = SY[j];
                    if (y0 == y1) continue;
                    int dir = y1 > y0 ? 1 : -1;
                    float lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
                    if (sy < lo || sy >= hi) continue;
                    float x = SX[i] + (sy - y0) * (SX[j] - SX[i]) / (y1 - y0);
                    if (nx < 1024) { xs[nx] = x; ws[nx] = dir; nx++; }
                }
            }
            for (int i = 1; i < nx; i++) { float t = xs[i]; int d = ws[i]; int j = i - 1; while (j >= 0 && xs[j] > t) { xs[j + 1] = xs[j]; ws[j + 1] = ws[j]; j--; } xs[j + 1] = t; ws[j + 1] = d; }
            int wind = 0;
            for (int i = 0; i + 1 < nx; i++) {
                wind += ws[i];
                int inside = evenodd ? ((i + 1) & 1) : wind != 0;
                if (!inside) continue;
                float xa = xs[i], xb = xs[i + 1];
                if (xa < 0) xa = 0;
                if (xb > w) xb = (float)w;
                if (xb <= xa) continue;
                int ia = (int)xa, ib = (int)xb;
                any = 1;
                if (ia == ib) { ACC[ia] += (xb - xa) * 0.25f; continue; }
                ACC[ia] += (ia + 1 - xa) * 0.25f;
                for (int k = ia + 1; k < ib; k++) ACC[k] += 0.25f;
                if (ib < w) ACC[ib] += (xb - ib) * 0.25f;
            }
        }
        if (!any) continue;
        u8 *mrow = mask + (long)row * w;
        for (int i = 0; i < w; i++) { float v = ACC[i]; if (v <= 0) continue; int k = (int)(v * 255 + 0.5f); if (k > 255) k = 255; int o = mrow[i] + k; mrow[i] = (u8)(o > 255 ? 255 : o); }
    }
}
// trazo: cada segmento como un rectángulo fino
static void sp_stroke_to_fill(float sw) {
    if (!ncont || !SX) return;
    int n0 = nsp, c0 = ncont;
    static float px[SV_MAXPT / 4], py[SV_MAXPT / 4]; static int pc[2048];
    if (n0 > SV_MAXPT / 4) n0 = SV_MAXPT / 4;
    for (int i = 0; i < n0; i++) { px[i] = SX[i]; py[i] = SY[i]; }
    for (int c = 0; c < c0; c++) pc[c] = cont_start[c];
    float scale = sqrtf(fabsf(M.a * M.d - M.b * M.c)); float hw = sw * scale / 2; if (hw < 0.5f) hw = 0.5f;
    struct mat save = M; M.a = 1; M.b = 0; M.c = 0; M.d = 1; M.e = 0; M.f = 0;
    nsp = 0; ncont = 0;
    for (int c = 0; c < c0; c++) {
        int a0 = pc[c], a1 = c + 1 < c0 ? pc[c + 1] : n0;
        if (a1 > n0) a1 = n0;
        for (int i = a0; i + 1 < a1; i++) {
            float x0 = px[i], y0 = py[i], x1 = px[i + 1], y1 = py[i + 1];
            float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy); if (l < 0.01f) continue;
            float nx = -dy / l * hw, ny = dx / l * hw;
            sp_move(x0 + nx, y0 + ny); sp_line(x1 + nx, y1 + ny); sp_line(x1 - nx, y1 - ny); sp_line(x0 - nx, y0 - ny);
        }
        for (int i = a0; i < a1; i++) {                      // uniones redondeadas
            float x = px[i], y = py[i];
            sp_move(x + hw, y); for (int k = 1; k < 8; k++) { float an = k * 0.785398f; sp_line(x + hw * cosf(an), y + hw * sinf(an)); }
        }
    }
    M = save;
}
static float pnum(const char *s, int *i) {
    while (s[*i] && (is_sp(s[*i]))) (*i)++;
    float sg = 1, x = 0, f = 0, d = 1; int k = *i;
    if (s[k] == '-') { sg = -1; k++; } else if (s[k] == '+') k++;
    while (s[k] >= '0' && s[k] <= '9') x = x * 10 + (float)(s[k++] - '0');
    if (s[k] == '.') { k++; while (s[k] >= '0' && s[k] <= '9') { f = f * 10 + (float)(s[k++] - '0'); d *= 10; } }
    if (s[k] == 'e' || s[k] == 'E') { k++; int es = 1, e = 0; if (s[k] == '-') { es = -1; k++; } else if (s[k] == '+') k++; while (s[k] >= '0' && s[k] <= '9') e = e * 10 + s[k++] - '0'; float r = sg * (x + f / d); while (e-- > 0) r = es > 0 ? r * 10 : r / 10; *i = k; return r; }
    *i = k; return sg * (x + f / d);
}
static int is_num_start(int c) { return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.'; }
static void arc_to(float x0, float y0, float rx, float ry, float rot, int large, int sweep, float x1, float y1) {
    if (rx == 0 || ry == 0) { sp_line(x1, y1); return; }
    rx = fabsf(rx); ry = fabsf(ry);
    float phi = rot * 3.14159265f / 180, cp = cosf(phi), sp = sinf(phi);
    float dx = (x0 - x1) / 2, dy = (y0 - y1) / 2;
    float x1p = cp * dx + sp * dy, y1p = -sp * dx + cp * dy;
    float lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
    if (lam > 1) { float s = sqrtf(lam); rx *= s; ry *= s; }
    float num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p, den = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
    float co = den > 0 && num > 0 ? sqrtf(num / den) : 0; if (large == sweep) co = -co;
    float cxp = co * rx * y1p / ry, cyp = -co * ry * x1p / rx;
    float cx = cp * cxp - sp * cyp + (x0 + x1) / 2, cy = sp * cxp + cp * cyp + (y0 + y1) / 2;
    float th1 = atan2f((y1p - cyp) / ry, (x1p - cxp) / rx), th2 = atan2f((-y1p - cyp) / ry, (-x1p - cxp) / rx);
    float dth = th2 - th1;
    if (sweep && dth < 0) dth += 6.2831853f; else if (!sweep && dth > 0) dth -= 6.2831853f;
    int steps = (int)(fabsf(dth) * 8) + 2; if (steps > 64) steps = 64;
    for (int k = 1; k <= steps; k++) { float t = th1 + dth * k / steps; float ex = rx * cosf(t), ey = ry * sinf(t); sp_line(cp * ex - sp * ey + cx, sp * ex + cp * ey + cy); }
}
static void parse_path(const char *d) {
    float cx = 0, cy = 0, sx = 0, sy = 0, lcx = 0, lcy = 0; char cmd = 0, last = 0; int i = 0;
    while (d[i]) {
        while (d[i] && is_sp(d[i])) i++;
        if (!d[i]) break;
        if (!is_num_start(d[i])) { cmd = d[i++]; if (cmd == 'z' || cmd == 'Z') { sp_line(sx, sy); cx = sx; cy = sy; last = cmd; continue; } }
        else if (!cmd) break;
        int rel = cmd >= 'a';
        char C = (char)(cmd & ~32);
        float ox = rel ? cx : 0, oy = rel ? cy : 0;
        int i0 = i;
        if (C == 'M') { float x = pnum(d, &i) + ox, y = pnum(d, &i) + oy; sp_move(x, y); cx = sx = x; cy = sy = y; cmd = rel ? 'l' : 'L'; }
        else if (C == 'L') { float x = pnum(d, &i) + ox, y = pnum(d, &i) + oy; sp_line(x, y); cx = x; cy = y; }
        else if (C == 'H') { float x = pnum(d, &i) + ox; sp_line(x, cy); cx = x; }
        else if (C == 'V') { float y = pnum(d, &i) + oy; sp_line(cx, y); cy = y; }
        else if (C == 'C' || C == 'S' || C == 'Q' || C == 'T') {
            float x1, y1, x2, y2, x, y;
            if (C == 'C') { x1 = pnum(d, &i) + ox; y1 = pnum(d, &i) + oy; x2 = pnum(d, &i) + ox; y2 = pnum(d, &i) + oy; }
            else if (C == 'S') { int pc = (last & ~32) == 'C' || (last & ~32) == 'S'; x1 = pc ? 2 * cx - lcx : cx; y1 = pc ? 2 * cy - lcy : cy; x2 = pnum(d, &i) + ox; y2 = pnum(d, &i) + oy; }
            else if (C == 'Q') { x1 = pnum(d, &i) + ox; y1 = pnum(d, &i) + oy; x2 = x1; y2 = y1; }
            else { int pq = (last & ~32) == 'Q' || (last & ~32) == 'T'; x1 = pq ? 2 * cx - lcx : cx; y1 = pq ? 2 * cy - lcy : cy; x2 = x1; y2 = y1; }
            x = pnum(d, &i) + ox; y = pnum(d, &i) + oy;
            int q = C == 'Q' || C == 'T';
            for (int k = 1; k <= 10; k++) {
                float t = k / 10.0f, u = 1 - t, px, py;
                if (q) { px = u * u * cx + 2 * u * t * x1 + t * t * x; py = u * u * cy + 2 * u * t * y1 + t * t * y; }
                else { px = u * u * u * cx + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x; py = u * u * u * cy + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y; }
                sp_line(px, py);
            }
            lcx = q ? x1 : x2; lcy = q ? y1 : y2; cx = x; cy = y;
        }
        else if (C == 'A') {
            float rx = pnum(d, &i), ry = pnum(d, &i), rot = pnum(d, &i);
            while (d[i] && is_sp(d[i])) i++;
            int large = d[i] == '1'; if (d[i]) i++;
            while (d[i] && is_sp(d[i])) i++;
            int sweep = d[i] == '1'; if (d[i]) i++;
            float x = pnum(d, &i) + ox, y = pnum(d, &i) + oy;
            arc_to(cx, cy, rx, ry, rot, large, sweep, x, y); cx = x; cy = y;
        }
        else { i++; }
        last = cmd;
        if (i == i0) i++;
    }
}
static float attrf(int n, const char *a, float def) { const char *v = rh_attr(n, a); if (!v || !v[0]) return def; int i = 0; float x = pnum(v, &i); if (v[i] == '%') return def; return x; }
static char svcls[96][40], svcls_val[96][40]; static u8 svcls_kind[96]; static int nsvcls;   // clases del <style> de un SVG externo
static int strncmp_(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) { if (a[i] != b[i]) return 1; if (!a[i]) return 1; } return 0; }
static int strlen_(const char *s) { int l = 0; while (s[l]) l++; return l; }
static int svg_color(int n, const char *name, u32 cur, u32 *out, u32 inherited, int *has) {
    const char *v = rh_attr(n, name);
    // también en style="fill:..."
    static char tmp[64];
    if (!v) { const char *st = rh_attr(n, "style"); if (st) { int l = 0; while (name[l]) l++; for (int i = 0; st[i]; i++) { int m = 1; for (int k = 0; k < l; k++) if (st[i + k] != name[k]) { m = 0; break; } if (m && st[i + l] == ':') { int a = i + l + 1, b = a; while (st[b] && st[b] != ';') b++; int k = 0; while (a < b && k < 63) tmp[k++] = st[a++]; tmp[k] = 0; v = tmp; break; } } } }
    if (!v && nsvcls) { const char *cl = rh_attr(n, "class"); if (cl) for (int i = 0; cl[i]; ) { while (cl[i] == ' ') i++; int a = i; while (cl[i] && cl[i] != ' ') i++;   // <style>.cls-1{fill:…}</style> del propio SVG
            for (int k = 0; k < nsvcls; k++) if ((name[0] == 'f') == (svcls_kind[k] == 0) && (int)strlen_(svcls[k]) == i - a) { int m = 1; for (int z = 0; z < i - a; z++) if (svcls[k][z] != cl[a + z]) { m = 0; break; } if (m) { v = svcls_val[k]; break; } } if (v) break; } }
    if (v) { const char *t = v; while (*t == ' ') t++; if (!*t) v = 0; }     // fill="" no cuenta
    *has = v != 0;
    if (!v) { *out = inherited; return 1; }
    while (*v == ' ') v++;
    if (!v[0] || (v[0] == 'n' && v[1] == 'o')) { *out = 0; return 1; }
    if ((v[0] == 'c' || v[0] == 'C') && (v[1] == 'u' || v[1] == 'U')) { *out = cur; return 1; }
    if (v[0] == 'u' && v[1] == 'r' && v[2] == 'l') {                       // degradado: su primer color
        int a = 0; while (v[a] && v[a] != '#') a++;
        char id[64]; int k = 0; a++; while (v[a] && v[a] != ')' && k < 63) id[k++] = v[a++]; id[k] = 0;
        for (int q = 0; q < R.nn; q++) { const char *qi = rh_attr(q, "id"); if (qi) { int m = 1; for (int z = 0; z <= k; z++) if (qi[z] != id[z]) { m = 0; break; }
            if (m) { for (int c = R.n[q].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && R.n[c].tag == T_STOP) { const char *sc = rh_attr(c, "stop-color"); if (!sc) { const char *st = rh_attr(c, "style"); if (st) for (int z = 0; st[z]; z++) if (st[z] == ':') { sc = st + z + 1; break; } }
                if (sc) { int has2; (void)has2; u32 cc; int l2 = 0; while (sc[l2] && sc[l2] != ';') l2++; char b2[40]; int m2 = l2 < 39 ? l2 : 39; for (int z = 0; z < m2; z++) b2[z] = sc[z]; b2[m2] = 0;
                    extern int rc_color_str(const char *, u32 *); if (rc_color_str(b2, &cc)) { *out = cc; return 1; } } }
                break; } } }
        *out = inherited; return 1;
    }
    extern int rc_color_str(const char *, u32 *);
    u32 c; if (rc_color_str(v, &c)) { *out = c; return 1; }
    *out = inherited; return 1;
}
static void mat_mul(struct mat *m, struct mat t) {
    struct mat r = { m->a * t.a + m->c * t.b, m->b * t.a + m->d * t.b, m->a * t.c + m->c * t.d, m->b * t.c + m->d * t.d, m->a * t.e + m->c * t.f + m->e, m->b * t.e + m->d * t.f + m->f };
    *m = r;
}
static void apply_transform(int n) {
    const char *t = rh_attr(n, "transform"); if (!t) return;
    for (int i = 0; t[i]; ) {
        while (t[i] && (is_sp(t[i]))) i++;
        int a = i; while (t[i] && t[i] != '(') i++;
        if (!t[i]) break;
        int k = i + 1; float v[6] = { 0 }; int nv = 0;
        while (t[k] && t[k] != ')' && nv < 6) { while (t[k] && is_sp(t[k])) k++; if (t[k] == ')') break; v[nv++] = pnum(t, &k); }
        struct mat m = { 1, 0, 0, 1, 0, 0 };
        if (t[a] == 't') { m.e = v[0]; m.f = nv > 1 ? v[1] : 0; }
        else if (t[a] == 's' && t[a + 1] == 'c') { m.a = v[0]; m.d = nv > 1 ? v[1] : v[0]; }
        else if (t[a] == 'm') { m.a = v[0]; m.b = v[1]; m.c = v[2]; m.d = v[3]; m.e = v[4]; m.f = v[5]; }
        else if (t[a] == 'r') { float an = v[0] * 3.14159265f / 180; float cs = cosf(an), sn = sinf(an);
            if (nv >= 3) { struct mat t1 = { 1, 0, 0, 1, v[1], v[2] }; mat_mul(&M, t1); }
            m.a = cs; m.b = sn; m.c = -sn; m.d = cs;
            mat_mul(&M, m);
            if (nv >= 3) { struct mat t2 = { 1, 0, 0, 1, -v[1], -v[2] }; mat_mul(&M, t2); }
            while (t[k] && t[k] != ')') k++;
            i = t[k] ? k + 1 : k; continue; }
        mat_mul(&M, m);
        while (t[k] && t[k] != ')') k++;
        i = t[k] ? k + 1 : k;
    }
}
static u32 *svg_px; static u8 *svg_mask; static int svg_w, svg_h; static float vp_w = 300, vp_h = 150;   // vp: el hueco del <svg> actual en sus unidades
static void svg_shape_done(u32 fill, u32 stroke, float sw, int evenodd) {
    if (!ncont) return;
    long n = (long)svg_w * svg_h;
    if (fill >> 24) {
        for (long i = 0; i < n; i++) svg_mask[i] = 0;
        sp_fill(svg_mask, svg_w, svg_h, evenodd);
        u32 a0 = fill >> 24;
        for (long i = 0; i < n; i++) if (svg_mask[i]) { u32 k = svg_mask[i] * a0 / 255; u32 d = svg_px[i]; u32 da = d >> 24; u32 oa = k + da * (255 - k) / 255; u32 rgb = oa ? mix(d & 0xFFFFFF, fill & 0xFFFFFF, da ? (int)(k * 255 / oa) : 255) : 0; svg_px[i] = oa << 24 | rgb; }
    }
    if ((stroke >> 24) && sw > 0) {
        sp_stroke_to_fill(sw);
        for (long i = 0; i < n; i++) svg_mask[i] = 0;
        sp_fill(svg_mask, svg_w, svg_h, 0);
        u32 a0 = stroke >> 24;
        for (long i = 0; i < n; i++) if (svg_mask[i]) { u32 k = svg_mask[i] * a0 / 255; u32 d = svg_px[i]; u32 da = d >> 24; u32 oa = k + da * (255 - k) / 255; u32 rgb = oa ? mix(d & 0xFFFFFF, stroke & 0xFFFFFF, da ? (int)(k * 255 / oa) : 255) : 0; svg_px[i] = oa << 24 | rgb; }
    }
    sp_reset();
}
static int find_id(const char *id) {
    for (int q = 0; q < R.nn; q++) if (R.n[q].type == N_ELEM) { const char *v = rh_attr(q, "id"); if (v) { int m = 1, k = 0; for (; id[k]; k++) if (v[k] != id[k]) { m = 0; break; } if (m && !v[k]) return q; } }
    return -1;
}
static void svg_node(int n, u32 cur, u32 fill, u32 stroke, float sw, int depth) {
    if (depth > 30) return;
    struct rnode *r = &R.n[n]; int t = r->tag;
    if (t == T_DEFS || t == T_CLIPPATH || t == T_MASK || t == T_LINEARGRADIENT || t == T_SYMBOL && depth > 0 || t == T_TEXT || t == T_FOREIGN) return;
    const char *disp = rh_attr(n, "display"); if (disp && disp[0] == 'n') return;
    struct mat save = M;
    apply_transform(n);
    int has; u32 c;
    svg_color(n, "fill", cur, &c, fill, &has); fill = c;
    svg_color(n, "stroke", cur, &c, stroke, &has); stroke = c;
    { const char *w = rh_attr(n, "stroke-width"); if (w) { int i = 0; sw = pnum(w, &i); } }
    { const char *op = rh_attr(n, "opacity"); if (!op) op = rh_attr(n, "fill-opacity"); if (op) { int i = 0; float o = pnum(op, &i); u32 a = (u32)((fill >> 24) * (o < 0 ? 0 : o > 1 ? 1 : o)); fill = a << 24 | (fill & 0xFFFFFF); } }
    const char *fr = rh_attr(n, "fill-rule"); int eo = fr && fr[0] == 'e';
    if (t == T_PATH) { const char *d = rh_attr(n, "d"); if (d) { parse_path(d); svg_shape_done(fill, stroke, sw, eo); } }
    else if (t == T_CIRCLE || t == T_ELLIPSE) {
        float cx = attrf(n, "cx", 0), cy = attrf(n, "cy", 0), rx = t == T_CIRCLE ? attrf(n, "r", 0) : attrf(n, "rx", 0), ry = t == T_CIRCLE ? rx : attrf(n, "ry", 0);
        if (rx > 0 && ry > 0) { sp_move(cx + rx, cy); for (int k = 1; k < 48; k++) { float an = k * 6.2831853f / 48; sp_line(cx + rx * cosf(an), cy + ry * sinf(an)); } svg_shape_done(fill, stroke, sw, 0); }
    }
    else if (t == T_RECT) {
        float x = attrf(n, "x", 0), y = attrf(n, "y", 0), w = attrf(n, "width", 0), h = attrf(n, "height", 0), rx = attrf(n, "rx", 0);
        const char *wa = rh_attr(n, "width"); if (wa) { int l = 0; while (wa[l]) l++; if (l && wa[l - 1] == '%') { int i = 0; float p = pnum(wa, &i); w = svg_w * p / 100; } }
        const char *ha = rh_attr(n, "height"); if (ha) { int l = 0; while (ha[l]) l++; if (l && ha[l - 1] == '%') { int i = 0; float p = pnum(ha, &i); h = svg_h * p / 100; } }
        if (w > 0 && h > 0) {
            if (rx > 0) { if (rx > w / 2) rx = w / 2; if (rx > h / 2) rx = h / 2;
                sp_move(x + rx, y); sp_line(x + w - rx, y); for (int k = 1; k <= 6; k++) { float an = -1.5708f + k * 1.5708f / 6; sp_line(x + w - rx + rx * cosf(an), y + rx + rx * sinf(an)); }
                sp_line(x + w, y + h - rx); for (int k = 1; k <= 6; k++) { float an = k * 1.5708f / 6; sp_line(x + w - rx + rx * cosf(an), y + h - rx + rx * sinf(an)); }
                sp_line(x + rx, y + h); for (int k = 1; k <= 6; k++) { float an = 1.5708f + k * 1.5708f / 6; sp_line(x + rx + rx * cosf(an), y + h - rx + rx * sinf(an)); }
                sp_line(x, y + rx); for (int k = 1; k <= 6; k++) { float an = 3.14159f + k * 1.5708f / 6; sp_line(x + rx + rx * cosf(an), y + rx + rx * sinf(an)); } }
            else { sp_move(x, y); sp_line(x + w, y); sp_line(x + w, y + h); sp_line(x, y + h); }
            svg_shape_done(fill, stroke, sw, 0);
        }
    }
    else if (t == T_LINE) { sp_move(attrf(n, "x1", 0), attrf(n, "y1", 0)); sp_line(attrf(n, "x2", 0), attrf(n, "y2", 0)); svg_shape_done(0, stroke, sw, 0); }
    else if (t == T_POLYGON || t == T_POLYLINE) {
        const char *p = rh_attr(n, "points");
        if (p) { int i = 0, first = 1; while (p[i]) { while (p[i] && is_sp(p[i])) i++; if (!p[i]) break; float x = pnum(p, &i), y = pnum(p, &i); if (first) { sp_move(x, y); first = 0; } else sp_line(x, y); }
                 if (t == T_POLYLINE) svg_shape_done(0, stroke, sw, 0); else svg_shape_done(fill, stroke, sw, eo); }
    }
    else if (t == T_USE) {
        const char *h = rh_attr(n, "href"); if (!h) h = rh_attr(n, "xlink:href");
        if (h && h[0] == '#') { int ref = find_id(h + 1);
            if (ref >= 0) {
                float ux = attrf(n, "x", 0), uy = attrf(n, "y", 0); struct mat tm = { 1, 0, 0, 1, ux, uy }; mat_mul(&M, tm);
                const char *vb = rh_attr(ref, "viewbox");
                if (vb && R.n[ref].tag == T_SYMBOL) { int i = 0; float v0 = pnum(vb, &i), v1 = pnum(vb, &i), v2 = pnum(vb, &i), v3 = pnum(vb, &i);
                    float uw = attrf(n, "width", v2), uh = attrf(n, "height", v3);
                    if (v2 > 0 && v3 > 0) { float sc = uw / v2 < uh / v3 ? uw / v2 : uh / v3; struct mat sm = { sc, 0, 0, sc, -v0 * sc + (uw - v2 * sc) / 2, -v1 * sc + (uh - v3 * sc) / 2 }; mat_mul(&M, sm); } }
                if (R.n[ref].tag == T_SYMBOL) { for (int c2 = R.n[ref].first; c2 >= 0; c2 = R.n[c2].next) if (R.n[c2].type == N_ELEM) svg_node(c2, cur, fill, stroke, sw, depth + 1); }
                else svg_node(ref, cur, fill, stroke, sw, depth + 1);
            } }
    }
    if (t == T_G || t == T_SVG || t == T_A || (t == T_SYMBOL && depth == 0) || t == T_OTHER) {
        for (int c2 = r->first; c2 >= 0; c2 = R.n[c2].next) if (R.n[c2].type == N_ELEM) {
            if (R.n[c2].tag == T_SVG) {                     // svg anidado: su viewBox se encaja en el hueco (por defecto todo el del padre)
                float x = attrf(c2, "x", 0), y = attrf(c2, "y", 0); struct mat s2 = M; struct mat tm = { 1, 0, 0, 1, x, y }; mat_mul(&M, tm);
                float ow = vp_w, oh = vp_h;
                const char *wa = rh_attr(c2, "width"), *ha = rh_attr(c2, "height");
                float nw = wa && wa[0] ? attrf(c2, "width", 0) : 0, nh = ha && ha[0] ? attrf(c2, "height", 0) : 0;
                if (wa && strlen_(wa) && wa[strlen_(wa) - 1] == '%') { int z = 0; nw = vp_w * pnum(wa, &z) / 100; }
                if (ha && strlen_(ha) && ha[strlen_(ha) - 1] == '%') { int z = 0; nh = vp_h * pnum(ha, &z) / 100; }
                if (nw <= 0) nw = vp_w; if (nh <= 0) nh = vp_h;
                const char *vb2 = rh_attr(c2, "viewbox");
                if (vb2) { int z = 0; float v0 = pnum(vb2, &z), v1 = pnum(vb2, &z), v2 = pnum(vb2, &z), v3 = pnum(vb2, &z);
                    if (v2 > 0 && v3 > 0 && nw > 0 && nh > 0) { const char *par = rh_attr(c2, "preserveaspectratio"); float sx = nw / v2, sy = nh / v3;
                        struct mat vm; if (par && par[0] == 'n') { vm.a = sx; vm.b = 0; vm.c = 0; vm.d = sy; vm.e = -v0 * sx; vm.f = -v1 * sy; }
                        else { float sc = sx < sy ? sx : sy; vm.a = vm.d = sc; vm.b = vm.c = 0; vm.e = -v0 * sc + (nw - v2 * sc) / 2; vm.f = -v1 * sc + (nh - v3 * sc) / 2; }
                        mat_mul(&M, vm); vp_w = v2; vp_h = v3; } }
                else { vp_w = nw; vp_h = nh; }
                svg_node(c2, cur, fill, stroke, sw, depth + 1); M = s2; vp_w = ow; vp_h = oh;
            } else svg_node(c2, cur, fill, stroke, sw, depth + 1);
        }
    }
    M = save;
}
static void svcls_collect(int root) {          // clases de los <style> dentro del SVG: .a,.b{fill:#123;stroke:…}
    int end = root + 1; { int p = root; while (p >= 0 && R.n[p].next < 0) p = R.n[p].parent; end = p >= 0 ? R.n[p].next : R.nn; if (end < 0 || end > R.nn) end = R.nn; }
    for (int q = root; q < end; q++) if (R.n[q].type == N_ELEM && R.n[q].tag == T_STYLE) for (int c = R.n[q].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_TEXT) {
            const char *st = R.sp + R.n[c].text; int L = R.n[c].tlen;
            for (int a = 0; a < L; ) {
                int b = a; while (b < L && st[b] != '{') b++; if (b >= L) break;
                int e = b; while (e < L && st[e] != '}') e++;
                char fillv[40] = "", strokev[40] = "";
                for (int k = b + 1; k < e; k++) { const char *d = st + k;
                    int isf = !strncmp_(d, "fill:", 5), iss = !strncmp_(d, "stroke:", 7);
                    if ((isf || iss) && (k == b + 1 || st[k - 1] == ';' || is_sp(st[k - 1]) || st[k - 1] == '{')) { int z = k + (isf ? 5 : 7), o = 0; char *dst = isf ? fillv : strokev; while (z < e && st[z] != ';' && o < 39) dst[o++] = st[z++]; dst[o] = 0; } }
                for (int k = a; k < b; ) { while (k < b && (is_sp(st[k]) || st[k] == ',')) k++; if (k >= b) break; int s0 = k; while (k < b && st[k] != ',' && !is_sp(st[k])) k++;
                    if (st[s0] == '.' && nsvcls < 95) { for (int kind = 0; kind < 2; kind++) { const char *val = kind ? strokev : fillv; if (!val[0] || nsvcls >= 95) continue; int o = 0; for (int z = s0 + 1; z < k && o < 39; z++) svcls[nsvcls][o++] = st[z]; svcls[nsvcls][o] = 0; for (o = 0; val[o]; o++) svcls_val[nsvcls][o] = val[o]; svcls_val[nsvcls][o] = 0; svcls_kind[nsvcls] = (u8)kind; nsvcls++; } } }
                a = e + 1;
            }
        }
}
// caché de SVG ya dibujados
struct svgc { int node, w, h; u32 col; u32 *px; };
static struct svgc SVC[256]; static int nsvc, svc_gen;
static const u32 *svg_render(int node, int w, int h, u32 cur) {
    for (int i = 0; i < nsvc; i++) if (SVC[i].node == node && SVC[i].w == w && SVC[i].h == h && SVC[i].col == cur) return SVC[i].px;
    if (w <= 0 || h <= 0 || w > 1600 || h > 1600) return 0;
    u32 *px = malloc((unsigned long)w * h * 4); u8 *mask = malloc((unsigned long)w * h);
    if (!px || !mask) { free(px); free(mask); return 0; }
    for (long i = 0; i < (long)w * h; i++) px[i] = 0;
    svg_px = px; svg_mask = mask; svg_w = w; svg_h = h;
    // viewBox -> caja
    const char *vb = rh_attr(node, "viewbox");
    M.a = 1; M.b = 0; M.c = 0; M.d = 1; M.e = 0; M.f = 0;
    vp_w = (float)w; vp_h = (float)h;
    if (vb) { int i = 0; float v0 = pnum(vb, &i), v1 = pnum(vb, &i), v2 = pnum(vb, &i), v3 = pnum(vb, &i);
        if (v2 > 0 && v3 > 0) { vp_w = v2; vp_h = v3; const char *par = rh_attr(node, "preserveaspectratio"); float sx = w / v2, sy = h / v3;
            if (par && par[0] == 'n') { M.a = sx; M.d = sy; M.e = -v0 * sx; M.f = -v1 * sy; }
            else { float sc = sx < sy ? sx : sy; M.a = M.d = sc; M.e = -v0 * sc + (w - v2 * sc) / 2; M.f = -v1 * sc + (h - v3 * sc) / 2; } } }
    else {
        float aw = attrf(node, "width", 0), ah = attrf(node, "height", 0);
        if (aw > 0 && ah > 0) { M.a = w / aw; M.d = h / ah; }
    }
    sp_reset();
    // fill por defecto: negro (o lo que diga el CSS del svg: color)
    const struct cstyle *s = S(node);
    u32 deffill = 0xFF000000;
    { int has; u32 c; svg_color(node, "fill", cur, &c, 0xFF000000, &has); if (has) deffill = c;
        // si el <svg> no lo dice, el fill se hereda del HTML que lo contiene (style="fill: currentcolor")
        for (int p = R.n[node].parent, k = 0; !has && p >= 0 && k < 6; p = R.n[p].parent, k++) { if (R.n[p].type != N_ELEM || !rh_attr(p, "style")) continue;
            u32 pc = R.cs[R.n[p].st].color | 0xFF000000; svg_color(p, "fill", pc, &c, 0xFF000000, &has); if (has) deffill = c; } }
    (void)s;
    nsvcls = 0; svcls_collect(node);
    svg_node(node, cur, deffill, 0, 1, 0);
    nsvcls = 0;
    free(mask);
    if (nsvc >= 256) { free(SVC[svc_gen].px); SVC[svc_gen].node = -1; nsvc--; for (int i = svc_gen; i < nsvc; i++) SVC[i] = SVC[i + 1]; }
    SVC[nsvc].node = node; SVC[nsvc].w = w; SVC[nsvc].h = h; SVC[nsvc].col = cur; SVC[nsvc].px = px; nsvc++;
    return px;
}

int rp_svg_dbg;
// ---------------- SVG externo (<img src=…svg>, url(…svg) en CSS) ----------------
extern void rh_swap_out(void); extern void rh_swap_in(void);
static float svg_len(const char *v) { if (!v) return 0; int i = 0; float x = pnum(v, &i); if (v[i] == '%') return 0; if (v[i] == 'e' && v[i + 1] == 'm') x *= 16; return x; }
// tamaño propio del SVG: width/height del <svg> o su viewBox (si no, 300×150 como Chrome)
int rp_svg_size(const char *t, int n, float *w, float *h) {
    int i = 0; for (; i + 4 < n; i++) if (t[i] == '<' && (t[i + 1] | 32) == 's' && (t[i + 2] | 32) == 'v' && (t[i + 3] | 32) == 'g' && (t[i + 4] == ' ' || t[i + 4] == '\n' || t[i + 4] == '\t' || t[i + 4] == '>' || t[i + 4] == '\r')) break;
    if (i + 4 >= n) return 0;
    int e = i; while (e < n && t[e] != '>') e++;
    char tag[1024]; int l = e - i < 1023 ? e - i : 1023; for (int k = 0; k < l; k++) tag[k] = t[i + k]; tag[l] = 0;
    float aw = 0, ah = 0, vw = 0, vh = 0;
    for (int k = 0; tag[k]; k++) {
        if ((k == 0 || tag[k - 1] == ' ' || tag[k - 1] == '\n' || tag[k - 1] == '\t')) {
            const char *a = tag + k; int q;
            if (!strncmp_(a, "width=", 6)) { q = 6; if (a[q] == '"' || a[q] == '\'') q++; aw = svg_len(a + q); }
            else if (!strncmp_(a, "height=", 7)) { q = 7; if (a[q] == '"' || a[q] == '\'') q++; ah = svg_len(a + q); }
            else if (!strncmp_(a, "viewBox=", 8) || !strncmp_(a, "viewbox=", 8)) { q = 8; if (a[q] == '"' || a[q] == '\'') q++; int z = 0; const char *vb = a + q; pnum(vb, &z); pnum(vb, &z); vw = pnum(vb, &z); vh = pnum(vb, &z); }
        }
    }
    if (aw > 0 && ah > 0) { *w = aw; *h = ah; }
    else if (vw > 0 && vh > 0) { if (aw > 0) { *w = aw; *h = aw * vh / vw; } else if (ah > 0) { *h = ah; *w = ah * vw / vh; } else { *w = vw; *h = vh; return 2; } }   // 2: solo proporción (sin tamaño propio)
    else { *w = 300; *h = 150; }
    return 1;
}
// dibuja el SVG (texto) en px (w×h, ARGB). 1 si ha ido bien.
int rp_svg_raster(const char *t, int n, int w, int h, u32 *px) {
    if (w <= 0 || h <= 0 || w > 2400 || h > 2400) return 0;
    u8 *mask = malloc((unsigned long)w * h); if (!mask) return 0;
    rh_swap_out();
    int ok = 0;
    rh_parse(t, n);
    int root = -1; for (int q = 0; q < R.nn; q++) if (R.n[q].type == N_ELEM && R.n[q].tag == T_SVG) { root = q; break; }
    if (root >= 0) {
        nsvcls = 0; svcls_collect(root);
        for (long i = 0; i < (long)w * h; i++) px[i] = 0;
        svg_px = px; svg_mask = mask; svg_w = w; svg_h = h;
        M.a = 1; M.b = 0; M.c = 0; M.d = 1; M.e = 0; M.f = 0;
        const char *vb = rh_attr(root, "viewbox"); vp_w = (float)w; vp_h = (float)h;
        if (vb) { int i = 0; float v0 = pnum(vb, &i), v1 = pnum(vb, &i), v2 = pnum(vb, &i), v3 = pnum(vb, &i);
            if (v2 > 0 && v3 > 0) { vp_w = v2; vp_h = v3; const char *par = rh_attr(root, "preserveaspectratio"); float sx = w / v2, sy = h / v3;
                if (par && par[0] == 'n') { M.a = sx; M.d = sy; M.e = -v0 * sx; M.f = -v1 * sy; }
                else { float sc = sx < sy ? sx : sy; M.a = M.d = sc; M.e = -v0 * sc + (w - v2 * sc) / 2; M.f = -v1 * sc + (h - v3 * sc) / 2; } } }
        else { float aw = attrf(root, "width", 0), ah = attrf(root, "height", 0); if (aw > 0 && ah > 0) { M.a = w / aw; M.d = h / ah; } }
        sp_reset();
        u32 deffill = 0xFF000000; { int has; u32 c; svg_color(root, "fill", 0xFF000000, &c, 0xFF000000, &has); if (has) deffill = c; }
        svg_node(root, 0xFF000000, deffill, 0, 1, 0);
        nsvcls = 0; ok = 1;
    }
    rh_swap_in();
    free(mask);
    return ok;
}
void rp_svg_reset(void) { for (int i = 0; i < nsvc; i++) free(SVC[i].px); nsvc = 0; }

// ---------------- Dibujo ----------------
static void draw_field(Surf *s, struct ditem *d, int x, int y, int focus, int caret) {
    int n = d->node; struct rnode *r = &R.n[n]; int t = r->tag;
    if (d->c < 0 && t == T_AUDIO) {                          // reproductor de audio
        int vw, vh, st, pos, dur, kb; const char *msg;
        web_video(n, &vw, &vh, &st, &pos, &dur, &msg, &kb);
        int W = (int)d->w, H = (int)d->h; if (H > 54) { y += (H - 54) / 2; H = 54; }
        rrect(s, x, y, W, H, H / 2, 0xF1F3F4, 255);
        int bx = x + 14, by = y + H / 2;
        rrect(s, bx, by - 15, 30, 30, 15, 0x1A73E8, 255);
        if (st == 2) { fill(s, bx + 10, by - 7, 4, 14, 0xFFFFFF); fill(s, bx + 17, by - 7, 4, 14, 0xFFFFFF); }
        else for (int k = 0; k < 12; k++) { int hh = 14 - k * 14 / 12; fill(s, bx + 11 + k, by - hh / 2, 1, hh, 0xFFFFFF); }
        char b[140], nb[16];
        if (st == 1) { ustrcpy(b, "Cargando... ", 140); ustrcat(b, itoa_u(nb, (u64)kb), 140); ustrcat(b, " KB", 140); }
        else if (st == 4) ustrcpy(b, msg, 140);
        else { int a = pos / 1000, z = dur / 1000; b[0] = 0;
            ustrcat(b, itoa_u(nb, (u64)(a / 60)), 140); ustrcat(b, a % 60 < 10 ? ":0" : ":", 140); ustrcat(b, itoa_u(nb, (u64)(a % 60)), 140);
            ustrcat(b, " / ", 140);
            ustrcat(b, itoa_u(nb, (u64)(z / 60)), 140); ustrcat(b, z % 60 < 10 ? ":0" : ":", 140); ustrcat(b, itoa_u(nb, (u64)(z % 60)), 140); }
        int l = ustrlen(b); float tw = rl_text_w(0, 13, b, l, 0);
        rp_text(s, 0, 13, bx + 42, by + 5, b, l, 0xFF202124, 0);
        int px0 = bx + 42 + (int)tw + 14, px1 = x + W - 22;
        if (st != 1 && st != 4 && px1 - px0 > 30) {
            rrect(s, px0, by - 2, px1 - px0, 4, 2, 0xC4C7C5, 255);
            int f = dur > 0 ? (int)((long)(px1 - px0) * (pos > dur ? dur : pos) / dur) : 0;
            if (f > 0) rrect(s, px0, by - 2, f, 4, 2, 0x1A73E8, 255);
            rrect(s, px0 + f - 6, by - 6, 12, 12, 6, 0x1A73E8, 255);
        }
        return;
    }
    if (d->c < 0 && t == T_VIDEO) {                          // vídeo: la imagen actual, la carga o el botón
        int vw, vh, st, pos, dur, kb; const char *msg;
        const u32 *fr = web_video(n, &vw, &vh, &st, &pos, &dur, &msg, &kb);
        int W = (int)d->w, H = (int)d->h;
        if (fr && vw > 0 && vh > 0) {
            fill(s, x, y, W, H, 0);
            int tw = W, th = (int)((long)vh * W / vw); if (th > H) { th = H; tw = (int)((long)vw * H / vh); }
            int ox = x + (W - tw) / 2, oy = y + (H - th) / 2;
            int y0 = oy > s->cy0 ? oy : s->cy0, y1 = oy + th < s->cy1 ? oy + th : s->cy1, x0 = ox > s->cx0 ? ox : s->cx0, x1 = ox + tw < s->cx1 ? ox + tw : s->cx1;
            for (int yy = y0; yy < y1; yy++) { const u32 *src = fr + (long)((yy - oy) * vh / th) * vw; u32 *dst = s->px + (long)yy * s->stride;
                for (int xx = x0; xx < x1; xx++) dst[xx] = src[(xx - ox) * vw / tw]; }
            if (dur > 0) { fill(s, x, y + H - 4, W, 4, 0x3A3A3A); fill(s, x, y + H - 4, (int)((long)W * (pos > dur ? dur : pos) / dur), 4, 0xFF3B30); }
            if (st == 3 || st == 5) { rrect(s, x + W / 2 - 34, y + H / 2 - 24, 68, 48, 14, 0x000000, 160); for (int k = 0; k < 20; k++) { int hh = 20 - k; fill(s, x + W / 2 - 8 + k, y + H / 2 - hh / 2, 1, hh, 0xFFFFFF); } }
            return;
        }
        if (st == 1 || st == 4) {
            char b[140], nb[16];
            if (st == 1) { ustrcpy(b, "Cargando vídeo... ", 140); ustrcat(b, itoa_u(nb, (u64)kb), 140); ustrcat(b, " KB", 140); }
            else ustrcpy(b, msg, 140);
            int l = ustrlen(b); float tw = rl_text_w(0, 14, b, l, 0);
            rrect(s, x + W / 2 - (int)tw / 2 - 14, y + H / 2 - 18, (int)tw + 28, 36, 10, 0x000000, 190);
            rp_text(s, 0, 14, x + W / 2 - tw / 2, y + H / 2 + 5, b, l, 0xFFFFFFFF, 0);
            return;
        }
    }
    if (d->c < 0) {                                          // vídeo / contenido incrustado
        if (t == T_VIDEO) { const char *vs = rh_attr(n, "src"); int kids = 0; for (int c = R.n[n].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM) kids = 1;
            if ((!vs || !vs[0] || (vs[0] == 'b' && vs[1] == 'l')) && !kids) return; }   // sin vídeo todavía (lo pone la página): transparente
        int cx = x + (int)d->w / 2, cy = y + (int)d->h / 2;
        if (d->w > 60 && d->h > 40) {
            rrect(s, cx - 34, cy - 24, 68, 48, 14, 0xFF0000, 230);
            for (int k = 0; k < 18; k++) fill(s, cx - 7 + k * 0, cy - 9 + k / 2, 1, 0, 0xFFFFFF);
            for (int k = 0; k < 20; k++) { int hh = 20 - k; fill(s, cx - 8 + k, cy - hh / 2, 1, hh, 0xFFFFFF); }
        }
        return;
    }
    int px = d->c > 0 ? d->c : 13; int face = d->face;
    int asc, desc, lh; bf_metrics(face, px, &asc, &desc, &lh);
    int ty = y + ((int)d->h - (asc + desc)) / 2 + asc;
    if (t == T_SELECT) {
        const char *txt = ""; int len = 0;
        int oc = web_select_opt(n);
        if (oc >= 0) { int tx = R.n[oc].first; if (tx >= 0 && R.n[tx].type == N_TEXT) { txt = R.sp + R.n[tx].text; len = R.n[tx].tlen; while (len && is_sp(*txt)) { txt++; len--; } while (len && is_sp(txt[len - 1])) len--; } }
        rp_text(s, face, px, (float)x + 2, ty, txt, len, d->col, 0);
        int ax = x + (int)d->w - 12, ay = y + (int)d->h / 2 - 2;
        for (int k = 0; k < 4; k++) fill(s, ax + k, ay + k, 8 - 2 * k, 1, d->col & 0xFFFFFF);
        return;
    }
    const char *val = web_field_value(n);
    const char *ty_ = rh_attr(n, "type");
    int pass = ty_ && ty_[0] == 'p' && ty_[1] == 'a';
    int is_btn = t == T_INPUT && ty_ && ((ty_[0] == 's' && ty_[1] == 'u') || ty_[0] == 'b' || (ty_[0] == 'r' && ty_[1] == 'e'));
    if (is_btn) {
        const char *v = rh_attr(n, "value"); if (!v) v = ty_[0] == 'r' ? "Restablecer" : ty_[0] == 's' ? "Enviar" : "";
        int l = 0; while (v[l]) l++;
        float w = rl_text_w(face, px, v, l, 0);
        rp_text(s, face, px, x + (d->w - w) / 2, ty, v, l, d->col, 0);
        return;
    }
    int clip_x1 = s->cx1; if (s->cx1 > x + (int)d->w) s->cx1 = x + (int)d->w;
    if (val && val[0]) {
        int l = 0; while (val[l]) l++;
        if (pass) { char b[64]; int k = 0; for (int i = 0; i < l && k < 63; i++) if (((u8)val[i] & 0xC0) != 0x80) b[k++] = '*'; rp_text(s, face, px, (float)x + 1, ty, b, k, d->col, 0); }
        else {
            float w = rl_text_w(face, px, val, l, 0);
            float sx = (float)x + 1; if (w > d->w - 4 && focus) sx = x + d->w - 4 - w;
            if (t == T_TEXTAREA) sx = (float)x + 1;
            rp_text(s, face, px, sx, t == T_TEXTAREA ? y + asc + 2 : ty, val, l, d->col, 0);
            if (focus && caret) fill(s, (int)(sx + w) + 1, (t == T_TEXTAREA ? y + 2 : ty - asc), 1, asc + desc, d->col & 0xFFFFFF);
        }
    } else {
        const char *ph = rh_attr(n, "placeholder");
        if (ph) { int l = 0; while (ph[l]) l++; rp_text(s, face, px, (float)x + 1, t == T_TEXTAREA ? y + asc + 2 : ty, ph, l, 0xFF757575, 0); }
        if (focus && caret) fill(s, x + 1, t == T_TEXTAREA ? y + 2 : ty - asc, 1, asc + desc, d->col & 0xFFFFFF);
    }
    s->cx1 = clip_x1;
}
static void draw_border(Surf *s, struct ditem *d, int x, int y, int w, int h) {
    const struct cstyle *st = S(d->node);
    int op = (int)d->col2;
    float b[4]; for (int i = 0; i < 4; i++) b[i] = bwd(st, i);
    int r = (int)d->r;
    int uniform = b[0] == b[1] && b[1] == b[2] && b[2] == b[3] && st->bcol[0] == st->bcol[1] && st->bcol[1] == st->bcol[2] && st->bcol[2] == st->bcol[3];
    if (r > 0 && uniform) {
        u32 c = fade(st->bcol[0], op); int a = (int)(c >> 24); int k = (int)(b[0] + 0.5f); if (k < 1) k = 1;
        for (int i = 0; i < k && i < w / 2 && i < h / 2; i++) {
            int ri = r - i > 0 ? r - i : 0;
            if (d->rsq) quarters(s, x + i, y + i, w - 2 * i, h - 2 * i, d->rsq, rline_sq, ri, c & 0xFFFFFF, a);
            else rrect_line(s, x + i, y + i, w - 2 * i, h - 2 * i, ri, c & 0xFFFFFF, a);
        }
        return;
    }
    int t0 = (int)(b[0] + 0.5f), r0 = (int)(b[1] + 0.5f), b0 = (int)(b[2] + 0.5f), l0 = (int)(b[3] + 0.5f);
    if (b[0] > 0 && t0 < 1) t0 = 1;
    if (b[1] > 0 && r0 < 1) r0 = 1;
    if (b[2] > 0 && b0 < 1) b0 = 1;
    if (b[3] > 0 && l0 < 1) l0 = 1;
    if (t0) fill_a(s, x, y, w, t0, fade(st->bcol[0], op));
    if (b0) fill_a(s, x, y + h - b0, w, b0, fade(st->bcol[2], op));
    if (l0) fill_a(s, x, y + t0, l0, h - t0 - b0, fade(st->bcol[3], op));
    if (r0) fill_a(s, x + w - r0, y + t0, r0, h - t0 - b0, fade(st->bcol[1], op));
}
// ---- Buscar en la página (Ctrl+F en Bega Web) ----
static int hl_item = -1, hl_off, hl_len;
static int lc1(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int rp_find(const char *q, int dir, int *count, float *y) {      // dir 0: desde el principio, 1: siguiente, -1: anterior
    int ql = 0; while (q[ql]) ql++; *count = 0; if (!ql) { hl_item = -1; return 0; }
    int fi = -1, fo = 0, first_i = -1, first_o = 0, last_i = -1, last_o = 0, prev_i = -1, prev_o = 0, cur_seen = 0;
    for (int i = 0; i < R.nd; i++) {
        struct ditem *d = &R.d[i]; if (d->kind != DI_TEXT) continue;
        const char *t = R.sp + d->col2;
        for (int o = 0; o + ql <= d->b; o++) {
            int k = 0; while (k < ql && lc1((u8)t[o + k]) == lc1((u8)q[k])) k++;
            if (k < ql) continue;
            (*count)++;
            if (first_i < 0) { first_i = i; first_o = o; }
            int is_cur = i == hl_item && o == hl_off;
            if (dir == 1 && cur_seen && fi < 0) { fi = i; fo = o; }
            if (is_cur) { cur_seen = 1; if (dir == -1 && prev_i >= 0) { fi = prev_i; fo = prev_o; } }
            prev_i = i; prev_o = o; last_i = i; last_o = o;
        }
    }
    if (!*count) { hl_item = -1; return 0; }
    if (dir == 0 || (dir == 1 && fi < 0 && !cur_seen) || hl_item < 0) { fi = first_i; fo = first_o; }
    else if (dir == 1 && fi < 0) { fi = first_i; fo = first_o; }                       // vuelta al principio
    else if (dir == -1 && fi < 0) { fi = last_i; fo = last_o; }                        // vuelta al final
    hl_item = fi; hl_off = fo; hl_len = ql; *y = R.d[fi].y;
    return 1;
}
void rp_find_clear(void) { hl_item = -1; }
void rp_draw(Surf *s, int ox, int oy, int scroll, int vh, int hover, int focus, int caret) {
    int sx0 = s->cx0, sy0 = s->cy0, sx1 = s->cx1, sy1 = s->cy1;
    (void)vh;
    for (int i = 0; i < R.nd; i++) {
        struct ditem *d = &R.d[i];
        int dy = d->fixed ? 0 : scroll;
        int x = ox + (int)(d->x + 0.5f), y = oy + (int)(d->y + 0.5f) - dy;
        int w = (int)(d->w + 0.5f), h = (int)(d->h + 0.5f);
        // descartar lo que no se ve
        int top = d->kind == DI_TEXT ? y - (int)d->r - 4 : y - 40, bot = d->kind == DI_TEXT ? y + h : y + h + 40;
        if (bot < sy0 || top > sy1) continue;
        // recorte del elemento
        if (d->a >= 0) {
            struct clipr *c = &CL[d->a]; int cdy = c->fixed ? 0 : scroll;
            int cx0 = ox + (int)c->x0, cy0 = oy + (int)c->y0 - cdy, cx1 = ox + (int)(c->x1 + 0.5f), cy1 = oy + (int)(c->y1 + 0.5f) - cdy;
            s->cx0 = cx0 > sx0 ? cx0 : sx0; s->cy0 = cy0 > sy0 ? cy0 : sy0; s->cx1 = cx1 < sx1 ? cx1 : sx1; s->cy1 = cy1 < sy1 ? cy1 : sy1;
            if (s->cx0 >= s->cx1 || s->cy0 >= s->cy1) { s->cx0 = sx0; s->cy0 = sy0; s->cx1 = sx1; s->cy1 = sy1; continue; }
        }
        switch (d->kind) {
        case DI_RECT: rrect_q(s, x, y, w, h, (int)d->r, d->col, d->rsq); break;
        case DI_GRAD: gradient(s, x, y, w, h, d->col, d->col2, d->bw, (int)d->r); break;
        case DI_SHADOW: { int a = (int)(d->col >> 24); int bl = (int)d->bw; if (bl < 2) { rrect_a(s, x, y, w, h, (int)d->r, d->col); break; }
            shadow(s, x + bl / 2, y + bl / 2, w - bl, h - bl, (int)d->r, bl, a > 120 ? 120 : a); break; }
        case DI_BORDER: draw_border(s, d, x, y, w, h); break;
        case DI_CANVAS: draw_canvas(s, x, y, w, h, d->b); break;
        case DI_BACKDROP: {                                    // backdrop-filter: blur() sobre lo ya pintado debajo
            int x0 = x < s->cx0 ? s->cx0 : x, y0 = y < s->cy0 ? s->cy0 : y, x1 = x + w > s->cx1 ? s->cx1 : x + w, y1 = y + h > s->cy1 ? s->cy1 : y + h;
            if (x1 - x0 < 2 || y1 - y0 < 2) break;
            static u32 btmp[8192]; Surf sub; s_init(&sub, s->px + (long)y0 * s->stride + x0, x1 - x0, y1 - y0, s->stride);
            if (sub.w <= 8192 && sub.h <= 8192) { int rr = d->b * 2 / 3; if (rr < 1) rr = 1; blur(&sub, rr, 2, btmp); }
            break; }
        case DI_IMG: draw_img(s, x, y, w, h, d->b, d->c, (int)d->r, d->col, (int)d->col2, d->c == 14 ? d->uw : 0, d->c == 14 ? d->bw : 0); break;
        case DI_TEXT: {
            const char *t = R.sp + d->col2;
            if (i == hl_item && hl_off + hl_len <= d->b) {          // lo encontrado: resaltado en amarillo
                float a = rl_text_w(d->face, d->c, t, hl_off, d->bw), b = rl_text_w(d->face, d->c, t + hl_off, hl_len, d->bw);
                rrect(s, (int)(ox + d->x + a) - 2, y - (int)d->r - 1, (int)b + 4, (int)d->h + 2, 3, 0xFFD54F, 255);
            }
            rp_text(s, d->face, d->c, (float)ox + d->x, y, t, d->b, i == hl_item ? 0xFF111111 : d->col, d->bw);
            { int uw = d->uw > 0 ? (int)(d->uw + 0.5f) : w;
              if (d->deco == 1) fill(s, x, y + d->c / 9 + 1, uw, d->c >= 20 ? 2 : 1, d->col & 0xFFFFFF);
              else if (d->deco == 2) fill(s, x, y - d->c / 3, uw, 1, d->col & 0xFFFFFF); }
            break; }
        case DI_BULLET: {
            int px = d->c, st = d->b;
            if (st == 3 || st >= 5) {
                char b[16]; int v = (int)d->bw, k = 0;
                if (st == 5 || st == 6) { if (v < 1) v = 1; b[k++] = (char)((st == 5 ? 'a' : 'A') + (v - 1) % 26); }
                else { char tmp[12]; int m = 0; int neg = v < 0; if (neg) v = -v; do { tmp[m++] = (char)('0' + v % 10); v /= 10; } while (v); if (neg) b[k++] = '-'; while (m) b[k++] = tmp[--m]; }
                b[k++] = '.';
                float w2 = rl_text_w(d->face, px, b, k, 0);
                rp_text(s, d->face, px, x - w2 - 6, y, b, k, d->col, 0);
            } else {
                int sz = px / 3 < 5 ? 5 : px / 3, bx = x - 16, by = y - px / 3 - sz / 2;
                if (st == 4) fill(s, bx, by, sz, sz, d->col & 0xFFFFFF);
                else if (st == 2) rrect_line(s, bx, by, sz, sz, sz / 2, d->col & 0xFFFFFF, (int)(d->col >> 24));
                else rrect(s, bx, by, sz, sz, sz / 2, d->col & 0xFFFFFF, (int)(d->col >> 24));
            }
            break; }
        case DI_FIELD: draw_field(s, d, x, y, d->node == focus, caret); break;
        case DI_CHECK: {
            int sz = w < h ? w : h; if (sz < 8) sz = 13;
            if (d->b) { rrect(s, x, y, sz, sz, d->c ? sz / 2 : 2, 0x0B57D0, 255); if (d->c) rrect(s, x + sz / 2 - 2, y + sz / 2 - 2, 5, 5, 2, 0xFFFFFF, 255);
                        else { for (int k = 0; k < 3; k++) fill(s, x + 3 + k, y + sz / 2 + k - 1, 1, 2, 0xFFFFFF); for (int k = 0; k < 6; k++) fill(s, x + 5 + k, y + sz / 2 + 1 - k, 1, 2, 0xFFFFFF); } }
            else { rrect(s, x, y, sz, sz, d->c ? sz / 2 : 2, 0x767676, 255); rrect(s, x + 1, y + 1, sz - 2, sz - 2, d->c ? sz / 2 - 1 : 1, 0xFFFFFF, 255); }
            break; }
        case DI_SVG: {
            if (w <= 0 || h <= 0) break;
            const u32 *p = svg_render(d->node, w, h, d->col);
            if (!p) break;
            for (int yy = y > s->cy0 ? y : s->cy0; yy < y + h && yy < s->cy1; yy++) {
                const u32 *srow = p + (long)(yy - y) * w; u32 *dst = s->px + (long)yy * s->stride;
                for (int xx = x > s->cx0 ? x : s->cx0; xx < x + w && xx < s->cx1; xx++) { u32 c = srow[xx - x]; u32 a = c >> 24; if (a) dst[xx] = a >= 255 ? c & 0xFFFFFF : blend1(dst[xx], c, (int)a); }
            }
            break; }
        }
        s->cx0 = sx0; s->cy0 = sy0; s->cx1 = sx1; s->cy1 = sy1;
    }
}
// El elemento más profundo que se ve bajo el puntero (para los eventos de ratón del JavaScript)
int rp_node_at(int x, int y, int scroll) {
    for (int i = R.nd - 1; i >= 0; i--) {
        struct ditem *d = &R.d[i];
        if (d->node < 0 || d->kind == DI_CLIP || d->kind == DI_UNCLIP || d->kind == DI_SHADOW) continue;
        int dy = d->fixed ? 0 : scroll;
        float ix = d->x, iy = d->y - dy, iw = d->w, ih = d->h;
        if (d->kind == DI_TEXT) iy = d->y - d->r - dy;
        if (x < ix || x >= ix + iw || y < iy || y >= iy + ih) continue;
        if (d->a >= 0 && d->kind != DI_TEXT) { struct clipr *c = &CL[d->a]; int cdy = c->fixed ? 0 : scroll; if (x < c->x0 || x >= c->x1 || y < c->y0 - cdy || y >= c->y1 - cdy) continue; }
        int n = d->node; while (n >= 0 && R.n[n].type != N_ELEM) n = R.n[n].parent;
        if (n >= 0) return n;
    }
    return -1;
}
int rp_hit_dnode = -1;                     // el nodo de lo que se ha tocado (texto, imagen, caja): para dárselo al JavaScript
int rp_hit(int x, int y, int scroll, int *node) {
    *node = -1; rp_hit_dnode = -1;
    for (int i = R.nd - 1; i >= 0; i--) {
        struct ditem *d = &R.d[i];
        int dy = d->fixed ? 0 : scroll;
        float ix = d->x, iy = d->y - dy, iw = d->w, ih = d->h;
        if (d->kind == DI_TEXT) iy = d->y - d->r - dy;
        if (x < ix - 1 || x >= ix + iw + 1 || y < iy || y >= iy + ih) continue;
        if (d->a >= 0) { struct clipr *c = &CL[d->a]; int cdy = c->fixed ? 0 : scroll; if (x < c->x0 || x >= c->x1 || y < c->y0 - cdy || y >= c->y1 - cdy) continue; }
        if (d->kind == DI_FIELD || d->kind == DI_CHECK) { if (d->c >= 0 || d->kind == DI_CHECK || (R.n[d->node].tag == T_VIDEO || R.n[d->node].tag == T_AUDIO)) { *node = d->node; rp_hit_dnode = d->node; return d->link; } }
        if (d->link >= 0) { rp_hit_dnode = d->node; return d->link; }
        if (d->kind == DI_RECT || d->kind == DI_IMG || d->kind == DI_GRAD) {     // un fondo opaco tapa lo de debajo
            if (d->node >= 0) { int ln = R.n[d->node].link; if (ln >= 0) return ln; }
            if (d->node >= 0 && R.n[d->node].jsclick >= 0) return -2 - R.n[d->node].jsclick;
            if ((d->col >> 24) > 200 && d->kind == DI_RECT && d->layer > 0) return -1;
        }
    }
    return -1;
}
