// Bega OS — Bega Render: maquetación. Creado por Arnau.
//
// Cajas de bloque con márgenes, relleno y bordes; líneas de texto con ajuste de palabras,
// alineación y línea base; elementos en línea con fondo; inline-block; flotantes;
// flexbox (fila/columna, envolver, crecer/encoger, justificar/alinear, gap, order);
// grid (columnas px/%/fr/auto/minmax/repeat, auto-fill, span); tablas; posición
// relativa, absoluta y fija; translate(); aspect-ratio; listas con viñetas y números.
#include "rnd.h"
#include "../ext/ext.h"
void *malloc(unsigned long n); void *realloc(void *p, unsigned long n); void free(void *p);

#define S(x_) (&R.cs[R.n[x_].st])
static float lv(const struct len *l, float base) { return l->px + l->pct * (base > 0 ? base : 0) / 100; }
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }
static float bw(const struct cstyle *s, int i) { return s->bs[i] ? s->bw[i] : 0; }
static float fmaxf_(float a, float b) { return a > b ? a : b; }
static float fminf_(float a, float b) { return a < b ? a : b; }

int rl_face(const struct cstyle *s) {
    if (s->family >= 3) { int f = rc_web_face(s->family, s->bold, s->italic); if (f >= 0) return f; return bf_face(0, s->bold, s->italic); }
    return bf_face(s->family, s->bold, s->italic);
}
static int fpx(const struct cstyle *s) { int p = (int)(s->fsize + 0.5f); return p < 1 ? 1 : p; }
float rl_text_w(int face, int px, const char *t, int n, float lsp) {
    float w = 0; int i = 0;
    while (i < n) { int cp = rh_utf8(t, n, &i); const struct bglyph *g = bf_glyph(face, px, cp); if (g) w += g->adv64 / 64.0f + lsp; }
    return w;
}
static float line_h(const struct cstyle *s, float *asc, float *desc) {
    int a, d, lh; bf_metrics(rl_face(s), fpx(s), &a, &d, &lh);
    *asc = (float)a; *desc = (float)d;
    if (s->lh < 0) return -s->lh * s->fsize;
    if (s->lh > 0) return s->lh;
    return (float)lh;
}
static int frag_new(int owner) {
    void *q = R.fr; int cap = R.frcap;
    if (R.nfr + 1 > cap) { int nc = cap ? cap * 2 : 8192; q = realloc(R.fr, (unsigned long)nc * sizeof(struct frag)); if (!q) return -1; R.fr = q; R.frcap = nc; }
    int id = R.nfr++; struct frag *f = &R.fr[id];
    for (int i = 0; i < (int)sizeof *f; i++) ((u8 *)f)[i] = 0;
    f->owner = owner; f->next = -1; f->link = -1;
    struct rnode *o = &R.n[owner];
    if (o->flast >= 0) R.fr[o->flast].next = id; else o->ffirst = id;
    o->flast = id;
    return id;
}
static int is_replaced(int n) {
    int t = R.n[n].tag;
    return t == T_IMG || t == T_INPUT || t == T_SELECT || t == T_TEXTAREA || t == T_SVG || t == T_VIDEO || t == T_IFRAME ||
           t == T_CANVAS || t == T_EMBED || t == T_OBJECT || t == T_AUDIO;
}
static int is_blocklvl(const struct cstyle *s) {
    int d = s->display;
    return d == D_BLOCK || d == D_FLEX || d == D_GRID || d == D_LIST_ITEM || d == D_TABLE || d == D_TABLE_ROW || d == D_TABLE_GROUP ||
           d == D_TABLE_CAPTION || d == D_TABLE_CELL;
}
static int out_of_flow(const struct cstyle *s) { return s->position == P_ABSOLUTE || s->position == P_FIXED; }
static int text_ws_only(int n) { const char *t = R.sp + R.n[n].text; for (int i = 0; i < R.n[n].tlen; i++) if (!is_sp(t[i])) return 0; return 1; }

static void layout_node(int n, float cbw, float cbh, float fw, float fh, int shrink);
static void intrinsic(int n, float *mn, float *mx);

// ---- tamaño natural de los elementos reemplazados ----
static void natural(int n, float *w, float *h) {
    struct rnode *r = &R.n[n]; int t = r->tag; const struct cstyle *s = S(n);
    *w = 0; *h = 0;
    if (t == T_IMG) {
        int iw, ih;
        if (r->img >= 0 && web_img_size(r->img, &iw, &ih)) { *w = (float)iw; *h = (float)ih; }
        else { *w = 0; *h = 0; if (s->aspect > 0) { *w = 300; *h = 300 / s->aspect; } }
        return;
    }
    if (t == T_INPUT) {
        const char *ty = rh_attr(n, "type");
        if (ty && (ty[0] == 'c' || ty[0] == 'r')) { *w = 13; *h = 13; return; }
        float a, d, lh = line_h(s, &a, &d);
        if (ty && (ty[0] == 's' || ty[0] == 'b' || ty[0] == 'r') && (ty[1] == 'u' || ty[1] == 'u' || ty[0] == 'b' || ty[1] == 'e') && !(ty[0] == 's' && ty[1] == 'e')) {
            const char *v = rh_attr(n, "value"); if (!v) v = ty[0] == 'r' ? "Restablecer" : ty[0] == 's' ? "Enviar" : "";
            int l = 0; while (v[l]) l++;
            *w = rl_text_w(rl_face(s), fpx(s), v, l, 0); *h = lh; return;
        }
        const char *sz = rh_attr(n, "size"); int k = 20; if (sz) { k = 0; for (int i = 0; sz[i] >= '0' && sz[i] <= '9'; i++) k = k * 10 + sz[i] - '0'; if (k <= 0) k = 20; }
        *w = k * s->fsize * 0.48f; *h = lh; return;
    }
    if (t == T_SELECT) {
        float best = 40; float a, d, lh = line_h(s, &a, &d);
        for (int c = r->first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && R.n[c].tag == T_OPTION) {
            int tx = R.n[c].first; if (tx >= 0 && R.n[tx].type == N_TEXT) { float ww = rl_text_w(rl_face(s), fpx(s), R.sp + R.n[tx].text, R.n[tx].tlen, 0); if (ww > best) best = ww; } }
        *w = best + 24; *h = lh; return;
    }
    if (t == T_TEXTAREA) { *w = s->fsize * 10; *h = s->fsize * 2.4f; return; }
    if (t == T_SVG) {
        const char *vb = rh_attr(n, "viewbox");
        float vw = 0, vh = 0;
        if (vb) { float v[4] = { 0 }; int k = 0; for (int i = 0; vb[i] && k < 4; ) { while (vb[i] && (is_sp(vb[i]) || vb[i] == ',')) i++; if (!vb[i]) break; float x = 0, f = 0, dd = 1, sg = 1; if (vb[i] == '-') { sg = -1; i++; } while (vb[i] >= '0' && vb[i] <= '9') x = x * 10 + vb[i++] - '0'; if (vb[i] == '.') { i++; while (vb[i] >= '0' && vb[i] <= '9') { f = f * 10 + vb[i++] - '0'; dd *= 10; } } v[k++] = sg * (x + f / dd); while (vb[i] && !is_sp(vb[i]) && vb[i] != ',') i++; } vw = v[2]; vh = v[3]; }
        if (vw > 0 && vh > 0) { *w = vw; *h = vh; if (*w > 300 || 1) { *h = 150 * vh / vw > 0 ? vh * 300 / vw : 150; *w = 300; } }
        else { *w = 300; *h = 150; }
        return;
    }
    if (t == T_VIDEO || t == T_IFRAME || t == T_CANVAS || t == T_EMBED || t == T_OBJECT) {
        *w = 300; *h = 150;
        if (t == T_VIDEO && r->img >= 0) { int iw, ih; if (web_img_size(r->img, &iw, &ih) && iw > 0) { *h = 300.0f * ih / iw; } }
        return;
    }
    if (t == T_AUDIO) { *w = 300; *h = 54; return; }
}
// tamaño de contenido de un reemplazado con width/height/aspect del CSS
static void replaced_size(int n, float cbw, float cbh, float *cw, float *ch) {
    const struct cstyle *s = S(n);
    float nw, nh; natural(n, &nw, &nh);
    float pad = lv(&s->p[1], cbw) + lv(&s->p[3], cbw) + bw(s, 1) + bw(s, 3);
    float padv = lv(&s->p[0], cbw) + lv(&s->p[2], cbw) + bw(s, 0) + bw(s, 2);
    int hw = s->width.k == LK_VAL && !(s->width.pct > 0 && cbw <= 0), hh = s->height.k == LK_VAL && !(s->height.pct > 0 && cbh < 0);
    float w = hw ? lv(&s->width, cbw) - (s->boxsz ? pad : 0) : 0, h = hh ? lv(&s->height, cbh) - (s->boxsz ? padv : 0) : 0;
    int t = R.n[n].tag, ctl = t == T_INPUT || t == T_SELECT || t == T_TEXTAREA;
    float ratio = s->aspect > 0 ? s->aspect : (!ctl && nw > 0 && nh > 0 ? nw / nh : 0);
    if (t == T_SVG && !rh_attr(n, "width") && !rh_attr(n, "height") && cbw > 0 && ratio > 0) { nw = cbw - pad; if (nw < 0) nw = 0; nh = nw / ratio; }   // svg solo con viewBox: llena el ancho
    if (hw && !hh) h = ratio > 0 ? w / ratio : nh;
    else if (!hw && hh) w = ratio > 0 ? h * ratio : nw;
    else if (!hw && !hh) { w = nw; h = nh; }
    // máximos y mínimos
    if (s->maxw.k == LK_VAL) { float mx = lv(&s->maxw, cbw) - (s->boxsz ? pad : 0); if (cbw <= 0 && s->maxw.pct > 0) mx = 1e9f; if (w > mx) { if (!hh && ratio > 0) h = mx / ratio; w = mx; } }
    if (s->minw.k == LK_VAL) { float mn = lv(&s->minw, cbw) - (s->boxsz ? pad : 0); if (w < mn) w = mn; }
    if (s->maxh.k == LK_VAL && !(s->maxh.pct > 0 && cbh < 0)) { float mx = lv(&s->maxh, cbh) - (s->boxsz ? padv : 0); if (h > mx) { if (!hw && ratio > 0) w = mx * ratio; h = mx; } }
    if (s->minh.k == LK_VAL && !(s->minh.pct > 0 && cbh < 0)) { float mn = lv(&s->minh, cbh); if (h < mn) h = mn; }
    *cw = w < 0 ? 0 : w; *ch = h < 0 ? 0 : h;
}

// ---------------- Anchos intrínsecos ----------------
static void tt_apply(char *b, int n, int tt) {             // text-transform sobre una copia (igual que al maquetar)
    int cap = 1;
    for (int i = 0; i < n; i++) { u8 ch = (u8)b[i];
        if (tt == 1 || (tt == 3 && cap)) { if (ch >= 'a' && ch <= 'z') b[i] = (char)(ch - 32); }
        else if (tt == 2) { if (ch >= 'A' && ch <= 'Z') b[i] = (char)(ch + 32); }
        if (ch >= 0xC3 && i + 1 < n && tt == 1) { u8 d2 = (u8)b[i + 1]; if (ch == 0xC3 && d2 >= 0xA0 && d2 <= 0xBE && d2 != 0xB7) b[i + 1] = (char)(d2 - 32); i++; }
        cap = is_sp(ch) || ch == '-'; }
}
static void text_intrinsic(int tn, const struct cstyle *s, float *mn, float *mx) {
    const char *t = R.sp + R.n[tn].text; int n = R.n[tn].tlen;
    static char tb[8192];
    if (s->ttrans && n <= (int)sizeof tb) { for (int i = 0; i < n; i++) tb[i] = t[i]; tt_apply(tb, n, s->ttrans); t = tb; }   // MAYÚSCULAS ocupan más
    int face = rl_face(s), px = fpx(s);
    float sw = rl_text_w(face, px, " ", 1, s->lspace);
    float line = 0, word = 0, best = 0, wmax = 0; int pend = 0, pre = s->wsp == 2 || s->wsp == 3;
    for (int i = 0; i < n; ) {
        if (is_sp(t[i])) {
            if (pre && t[i] == '\n') { if (word > wmax) wmax = word; line += word; if (line > best) best = line; line = 0; word = 0; pend = 0; i++; continue; }
            if (word > wmax) wmax = word;
            line += word; word = 0;
            if (pre) line += sw; else pend = 1;
            i++; continue;
        }
        if (pend && line > 0) line += sw;
        pend = 0;
        int j = i; while (j < n && !is_sp(t[j])) j++;
        word += rl_text_w(face, px, t + i, j - i, s->lspace);
        i = j;
    }
    if (word > wmax) wmax = word;
    line += word; if (line > best) best = line;
    if (!pre && n && best > 0) { if (is_sp(t[0])) best += sw; if (n > 1 && is_sp(t[n - 1])) best += sw; }   // espacios que unen con los vecinos
    *mn = s->wsp == 1 || s->wsp == 2 ? best : wmax; *mx = best;
}
static float hpad(int n, float cbw) {
    const struct cstyle *s = S(n);
    float p = lv(&s->p[1], cbw) + lv(&s->p[3], cbw) + bw(s, 1) + bw(s, 3);
    if (s->m[1].k == LK_VAL) p += lv(&s->m[1], cbw);
    if (s->m[3].k == LK_VAL) p += lv(&s->m[3], cbw);
    return p;
}
static void intrinsic(int n, float *mn, float *mx) {
    struct rnode *r = &R.n[n];
    if (r->mn >= 0) { *mn = r->mn; *mx = r->mx; return; }
    const struct cstyle *s = S(n);
    float a = 0, b = 0;
    if (s->display == D_NONE) { *mn = *mx = 0; r->mn = r->mx = 0; return; }
    float pad = hpad(n, 0);
    if (s->width.k == LK_VAL && s->width.pct == 0) {
        float w = s->width.px + (s->boxsz ? 0 : lv(&s->p[1], 0) + lv(&s->p[3], 0) + bw(s, 1) + bw(s, 3));
        if (s->maxw.k == LK_VAL && s->maxw.pct == 0 && w > s->maxw.px) w = s->maxw.px;
        float m = (s->m[1].k == LK_VAL ? s->m[1].px : 0) + (s->m[3].k == LK_VAL ? s->m[3].px : 0);
        *mn = *mx = w + m; r->mn = r->mx = w + m; return;
    }
    if (is_replaced(n)) {                    // imágenes, botones, campos: su tamaño natural (con %, como en Chrome: 0 de mínimo, natural de máximo)
        float w, h; replaced_size(n, 0, -1, &w, &h);
        float wb = w + pad, minb = 0;
        if (s->minw.k == LK_VAL && s->minw.pct == 0) { minb = s->minw.px + (s->boxsz ? 0 : pad); if (wb < minb) wb = minb; }   // min-width manda
        *mx = wb; *mn = (s->maxw.pct > 0 || s->width.pct > 0) ? minb : wb;
        r->mn = *mn; r->mx = *mx; return; }
    int flexrow = (s->display == D_FLEX || s->display == D_INLINE_FLEX) && !(s->fdir & 1);
    int isgrid = s->display == D_GRID || s->display == D_INLINE_GRID;
    float line = 0; int cnt = 0;
    for (int c = r->first; c >= 0; c = R.n[c].next) {
        float cm, cx;
        if (R.n[c].type == N_TEXT) {
            if (R.n[c].flags & NF_RAW) continue;
            text_intrinsic(c, s, &cm, &cx);
            if (flexrow) { a += cm; b += cx; cnt++; continue; }
            if (cm > a) a = cm;
            line += cx; continue;
        }
        const struct cstyle *cs = S(c);
        if (cs->display == D_NONE || out_of_flow(cs)) continue;
        if (cs->display == D_TABLE_CAPTION && (s->display == D_TABLE || s->display == D_INLINE_TABLE)) continue;   // el título se ajusta a la tabla
        if (R.n[c].tag == T_BR) { if (line > b) b = line; line = 0; continue; }
        intrinsic(c, &cm, &cx);
        if (flexrow) { if (s->fwrap) { if (cm > a) a = cm; } else a += cm; b += cx; cnt++; continue; }
        if (isgrid) { if (cm > a) a = cm; if (cx > b) b = cx; cnt++; continue; }
        if (s->display == D_TABLE_ROW) { a += cm; b += cx; continue; }
        if (is_blocklvl(cs) && cs->flt == 0) { if (line > b) b = line; line = 0; if (cm > a) a = cm; if (cx > b) b = cx; }
        else { if (cm > a) a = cm; line += cx; }
    }
    if (line > b) b = line;
    if (flexrow && cnt > 1) { float g = s->gap_c * (cnt - 1); b += g; if (!s->fwrap) a += g; }
    if (isgrid && s->ntrack > 1 && s->tracks[0].k != 5) {             // columnas: suma
        float sum = 0; int fixed = 1;
        for (int i = 0; i < s->ntrack; i++) { if (s->tracks[i].k == 0) sum += s->tracks[i].v; else fixed = 0; }
        if (fixed) { a = b = sum + s->gap_c * (s->ntrack - 1); }
        else { b = b * s->ntrack + s->gap_c * (s->ntrack - 1); }
    }
    if (b < a) b = a;
    float mxw = s->maxw.k == LK_VAL && s->maxw.pct == 0 ? s->maxw.px : 1e9f;
    if (b > mxw) b = mxw;
    if (a > mxw) a = mxw;
    if (s->minw.k == LK_VAL && s->minw.pct == 0) { if (a < s->minw.px) a = s->minw.px; if (b < s->minw.px) b = s->minw.px; }
    a += pad; b += pad;
    *mn = a; *mx = b; r->mn = a; r->mx = b;
}

// ---------------- Posicionados ----------------
struct absent { int node, cb; };
static struct absent *ABS; static int nabs, abscap;
static int cb_of(int n) {
    if (S(n)->position == P_FIXED) return R.html;
    for (int p = R.n[n].parent; p >= 0; p = R.n[p].parent) {
        if (p == R.html || p == R.root) return R.html;
        const struct cstyle *ps = S(p);
        if (ps->position != P_STATIC || ps->tx != 0 || ps->txp != 0 || ps->ty != 0 || ps->typ != 0) return p;
    }
    return R.html;
}
static void abs_add(int n) {
    if (nabs + 1 > abscap) { int nc = abscap ? abscap * 2 : 256; void *q = realloc(ABS, (unsigned long)nc * sizeof *ABS); if (!q) return; ABS = q; abscap = nc; }
    ABS[nabs].node = n; ABS[nabs].cb = cb_of(n); nabs++;
}
static void place_abs(int cb) {
    for (int i = 0; i < nabs; i++) {
        if (ABS[i].cb != cb) continue;
        int n = ABS[i].node; ABS[i].cb = -2;
        const struct cstyle *s = S(n), *cs = S(cb);
        float cbw = R.n[cb].w - bw(cs, 1) - bw(cs, 3), cbh = R.n[cb].h - bw(cs, 0) - bw(cs, 2);
        if (s->position == P_FIXED || cb == R.html) { cbw = R.vw; if (s->position == P_FIXED) cbh = R.vh; else if (cbh < R.vh) cbh = R.vh; }
        int L = s->pos[3].k == LK_VAL, Rr = s->pos[1].k == LK_VAL, T = s->pos[0].k == LK_VAL, B = s->pos[2].k == LK_VAL;
        float l = lv(&s->pos[3], cbw), rr = lv(&s->pos[1], cbw), t = lv(&s->pos[0], cbh), b = lv(&s->pos[2], cbh);
        float fw = -1, fh = -1;
        if (s->width.k != LK_VAL && L && Rr) fw = cbw - l - rr - (s->m[1].k == LK_VAL ? lv(&s->m[1], cbw) : 0) - (s->m[3].k == LK_VAL ? lv(&s->m[3], cbw) : 0);
        if (s->height.k != LK_VAL && T && B) fh = cbh - t - b - (s->m[0].k == LK_VAL ? lv(&s->m[0], cbw) : 0) - (s->m[2].k == LK_VAL ? lv(&s->m[2], cbw) : 0);
        layout_node(n, cbw, cbh, fw, fh, fw < 0);
        struct rnode *r = &R.n[n];
        // posición en el bloque contenedor (caja de relleno)
        float x, y;
        float ml = r->m[3], mr = r->m[1], mt = r->m[0], mb = r->m[2];
        if (L && Rr && s->width.k == LK_VAL && s->m[1].k == LK_AUTO && s->m[3].k == LK_AUTO) { float fr = cbw - l - rr - r->w; ml = fr > 0 ? fr / 2 : 0; }
        if (T && B && s->height.k == LK_VAL && s->m[0].k == LK_AUTO && s->m[2].k == LK_AUTO) { float fr = cbh - t - b - r->h; mt = fr > 0 ? fr / 2 : 0; }
        // desplazamiento del padre respecto al contenedor
        float px = 0, py = 0;
        for (int p = r->parent; p >= 0 && p != cb; p = R.n[p].parent) { px += R.n[p].x; py += R.n[p].y; }
        float bl = bw(cs, 3), bt = bw(cs, 0);
        if (s->position == P_FIXED || cb == R.html) { bl = 0; bt = 0; }
        if (L) x = bl + l + ml; else if (Rr) x = bl + cbw - rr - mr - r->w; else x = px + r->sx + ml;
        if (T) y = bt + t + mt; else if (B) y = bt + cbh - b - mb - r->h; else y = py + r->sy + mt;
        if (s->position == P_FIXED || cb == R.html) { float hx = 0, hy = 0; for (int p = R.html; p >= 0 && p != R.root; p = R.n[p].parent) { hx += R.n[p].x; hy += R.n[p].y; } x -= hx; y -= hy; }
        r->x = x - px; r->y = y - py;
        if (s->position == P_FIXED) r->flags |= NF_FIXED;
    }
}

// ---------------- Líneas (contexto en línea) ----------------
enum { LI_WORD, LI_SPACE, LI_BR, LI_BOX, LI_OPEN, LI_CLOSE };
struct litem { u8 k; int node; int off, len; float w; int st; };
static struct litem *LI; static int nli, licap;
static int li_add(int k, int node, int off, int len, float w, int st) {
    if (nli + 1 > licap) { int nc = licap ? licap * 2 : 4096; void *q = realloc(LI, (unsigned long)nc * sizeof *LI); if (!q) return -1; LI = q; licap = nc; }
    struct litem *it = &LI[nli]; it->k = (u8)k; it->node = node; it->off = off; it->len = len; it->w = w; it->st = st;
    return nli++;
}
static float run_avail;
static void collect_inline(int c, const struct cstyle *ps, int pst) {
    struct rnode *r = &R.n[c];
    if (r->type == N_TEXT) {
        if (r->flags & NF_RAW) return;
        const char *t = R.sp + r->text; int n = r->tlen;
        int face = rl_face(ps), px = fpx(ps);
        int pre = ps->wsp == 2 || ps->wsp == 3, keepnl = pre || ps->wsp == 4;
        const char *src = t; int off0 = r->text;
        if (ps->ttrans) {                                       // mayúsculas / minúsculas
            char *b = 0; int at = rh_str(t, n); b = R.sp + at; src = b; off0 = at;
            int cap = 1;
            for (int i = 0; i < n; i++) { u8 ch = (u8)b[i];
                if (ps->ttrans == 1 || (ps->ttrans == 3 && cap)) { if (ch >= 'a' && ch <= 'z') b[i] = (char)(ch - 32); }
                else if (ps->ttrans == 2) { if (ch >= 'A' && ch <= 'Z') b[i] = (char)(ch + 32); }
                if (ch >= 0xC3 && i + 1 < n && ps->ttrans == 1) { u8 d2 = (u8)b[i + 1]; if (ch == 0xC3 && d2 >= 0xA0 && d2 <= 0xBE && d2 != 0xB7) b[i + 1] = (char)(d2 - 32); i++; }
                cap = is_sp(ch) || ch == '-'; }
        }
        for (int i = 0; i < n; ) {
            if (is_sp(src[i])) {
                if (keepnl && src[i] == '\n') { li_add(LI_BR, c, 0, 0, 0, pst); i++; continue; }
                if (pre) { int j = i; while (j < n && is_sp(src[j]) && src[j] != '\n') j++; float w = rl_text_w(face, px, " ", 1, ps->lspace) * (src[i] == '\t' ? 4 : 1) * (j - i); li_add(LI_SPACE, c, 1, j - i, w, pst); i = j; continue; }
                while (i < n && is_sp(src[i]) && !(keepnl && src[i] == '\n')) i++;
                if (nli && LI[nli - 1].k == LI_SPACE) continue;
                li_add(LI_SPACE, c, 0, 1, rl_text_w(face, px, " ", 1, ps->lspace), pst);
                continue;
            }
            int j = i; while (j < n && !is_sp(src[j])) j++;
            // palabras muy largas (URL): se parten en trozos que quepan
            float w = rl_text_w(face, px, src + i, j - i, ps->lspace);
            if (w > run_avail && run_avail > 40 && j - i > 8) {
                int a = i;
                while (a < j) { int b = a; float ww = 0;
                    while (b < j) { int q = b; int cp = rh_utf8(src, j, &q); const struct bglyph *g = bf_glyph(face, px, cp); float gw = g ? g->adv64 / 64.0f + ps->lspace : 0; if (ww + gw > run_avail && b > a) break; ww += gw; b = q; (void)cp; }
                    li_add(LI_WORD, c, off0 + a, b - a, ww, pst); a = b; }
            } else li_add(LI_WORD, c, off0 + i, j - i, w, pst);
            i = j;
        }
        return;
    }
    const struct cstyle *s = S(c);
    if (s->display == D_NONE) return;
    if (out_of_flow(s)) { abs_add(c); li_add(LI_BOX, c, 1, 0, 0, pst); return; }   // marcador de posición estática
    if (r->tag == T_BR) { li_add(LI_BR, c, 0, 0, 0, pst); return; }
    if (r->tag == T_WBR) return;
    if (s->display == D_CONTENTS) { for (int k = r->first; k >= 0; k = R.n[k].next) collect_inline(k, s, r->st); return; }
    if (s->display == D_INLINE && !is_replaced(c) && s->flt == 0) {
        float cw = run_avail;
        float left = lv(&s->p[3], cw) + bw(s, 3) + (s->m[3].k == LK_VAL ? lv(&s->m[3], cw) : 0);
        float right = lv(&s->p[1], cw) + bw(s, 1) + (s->m[1].k == LK_VAL ? lv(&s->m[1], cw) : 0);
        r->x = r->y = r->w = r->h = 0;
        li_add(LI_OPEN, c, 0, 0, left, r->st);
        for (int k = r->first; k >= 0; k = R.n[k].next) collect_inline(k, s, r->st);
        li_add(LI_CLOSE, c, 0, 0, right, r->st);
        return;
    }
    if (is_blocklvl(s) && s->flt == 0 && s->display != D_TABLE_CELL) {     // bloque dentro de un elemento en línea: su propia línea
        li_add(LI_BR, c, 1, 0, 0, pst);
        layout_node(c, run_avail, -1, -1, -1, 0);
        li_add(LI_BOX, c, 2, 0, R.n[c].w + R.n[c].m[1] + R.n[c].m[3], pst);
        li_add(LI_BR, c, 1, 0, 0, pst);
        return;
    }
    // caja atómica: inline-block, imagen, campo, flotante dentro de texto...
    layout_node(c, run_avail, -1, -1, -1, 1);
    li_add(LI_BOX, c, 0, 0, R.n[c].w + R.n[c].m[1] + R.n[c].m[3], pst);
}
struct fl { float x, y, w, h; int side, inh; };
static struct fl OFL[48]; static int nofl;              // flotantes que un bloque deja salir hacia su padre
static struct fl *FL; static int nfl;                  // flotantes del bloque actual
static struct fl *IFL; static int infl; static float ifx, ify;   // flotantes que un bloque hereda de su padre
static void float_edges(float y, float h, float x0, float x1, float *l, float *r) {
    *l = x0; *r = x1;
    for (int i = 0; i < nfl; i++) {
        if (FL[i].y >= y + h || FL[i].y + FL[i].h <= y) continue;
        if (FL[i].side == 1) { if (FL[i].x + FL[i].w > *l) *l = FL[i].x + FL[i].w; }
        else if (FL[i].x < *r) *r = FL[i].x;
    }
}
// Coloca las palabras en líneas. Devuelve la altura usada.
static float lay_lines(int owner, int i0, int i1, float x0, float y0, float width, const struct cstyle *cs, int first_line, int *nlines, float *last_base) {
    float y = y0;
    float sa, sd, slh = line_h(cs, &sa, &sd);
    int i = i0; int open_stack[32]; float open_x[32]; int nopen = 0;
    *nlines = 0;
    while (i < i1) {
        // saltar espacios al principio de la línea
        while (i < i1 && LI[i].k == LI_SPACE && cs->wsp != 2 && cs->wsp != 3) i++;
        if (i >= i1) break;
        float lx0, lx1; float_edges(y, slh, x0, x0 + width, &lx0, &lx1);
        float indent = (first_line && *nlines == 0) ? cs->indent : 0;
        float avail = lx1 - lx0 - indent;
        // cuántos elementos caben
        int j = i; float w = 0; int last_break = -1; float w_at_break = 0;
        int nowrap = cs->wsp == 1 || cs->wsp == 2;
        for (; j < i1; j++) {
            struct litem *it = &LI[j];
            if (it->k == LI_BR) break;
            int wrap_here = it->k == LI_SPACE && !(R.cs[it->st].wsp == 1 || R.cs[it->st].wsp == 2);
            if (wrap_here) { last_break = j; w_at_break = w; }
            if (it->k == LI_BOX && it->off == 1) continue;
            float nw = w + it->w;
            if (it->k == LI_WORD || it->k == LI_BOX) {
                int nwr = nowrap || R.cs[it->st].wsp == 1 || R.cs[it->st].wsp == 2;
                if (nw > avail + 0.5f && j > i && !nwr) {
                    if (it->k == LI_BOX && last_break < 0) { int any = 0; for (int q = i; q < j; q++) if (LI[q].k == LI_WORD || (LI[q].k == LI_BOX && LI[q].off != 1)) any = 1; if (any) { last_break = j; w_at_break = w; } }
                    if (last_break >= 0) { j = last_break; w = w_at_break; }
                    break;
                }
                if (it->k == LI_BOX && j > i && !nwr && last_break < 0) { last_break = j; w_at_break = w; }
                if (it->k == LI_BOX && j + 1 < i1 && LI[j + 1].k == LI_BOX && !nwr) { last_break = j + 1; w_at_break = nw; }
            }
            w = nw;
        }
        int end = j;                                        // [i, end)
        int had_br = end < i1 && LI[end].k == LI_BR;
        // quitar espacios finales
        int e2 = end; while (e2 > i && LI[e2 - 1].k == LI_SPACE && cs->wsp != 2 && cs->wsp != 3) { w -= LI[e2 - 1].w; e2--; }
        // altura de la línea y línea base
        float A = sa + (slh - sa - sd) / 2, D = sd + (slh - sa - sd) / 2;
        int any = 0;
        for (int k = i; k < e2; k++) {
            struct litem *it = &LI[k];
            if (it->k == LI_WORD || it->k == LI_SPACE || it->k == LI_OPEN) {
                const struct cstyle *ts = &R.cs[it->st]; float a, d, lh = line_h(ts, &a, &d);
                float hl = (lh - a - d) / 2; if (a + hl > A) A = a + hl; if (d + hl > D) D = d + hl; any = 1;
            } else if (it->k == LI_BOX && it->off != 1) {
                struct rnode *b = &R.n[it->node]; const struct cstyle *bs = S(it->node);
                float bh = b->h + b->m[0] + b->m[2];
                if (bs->valign == 1) { float xh = cs->fsize * 0.25f; if (bh / 2 + xh > A) A = bh / 2 + xh; if (bh / 2 - xh > D) D = bh / 2 - xh; }
                else if (bs->valign == 2 || bs->valign == 6) { if (bh - A > D) D = bh - A; }
                else { float above = b->base > 0 ? b->base + b->m[0] : bh, below = bh - above; if (above > A) A = above; if (below > D) D = below; }
                any = 1;
            }
        }
        (void)any;
        float lh = A + D;
        float base = y + A;
        // alineación
        float x = lx0 + indent;
        int ta = cs->talign;
        if (ta == 1) x += (avail - w) / 2; else if (ta == 2) x += avail - w;
        if (x < lx0 + indent && ta) x = lx0 + indent;          // no cabe: empieza al principio (con su sangría: text-indent:-1000em esconde el texto)
        // reabrir elementos en línea que vienen de la línea anterior
        for (int k = 0; k < nopen; k++) open_x[k] = x;
        for (int k = i; k < e2; k++) {
            struct litem *it = &LI[k];
            if (it->k == LI_OPEN) { if (nopen < 32) { open_stack[nopen] = it->node; open_x[nopen] = x; nopen++; } x += it->w; continue; }
            if (it->k == LI_CLOSE) {
                x += it->w;
                for (int q = nopen - 1; q >= 0; q--) if (open_stack[q] == it->node) {
                    const struct cstyle *es = S(it->node);
                    if ((es->bg >> 24) || es->bs[0] || es->bs[2] || es->bs[1] || es->bs[3] || es->bg_grad) {
                        float a, d; line_h(es, &a, &d);
                        int f = frag_new(owner); if (f >= 0) { struct frag *fr = &R.fr[f]; fr->kind = FR_RECT; fr->node = it->node; fr->st = R.n[it->node].st;
                            fr->x = open_x[q] + (es->m[3].k == LK_VAL ? lv(&es->m[3], width) : 0); fr->w = x - fr->x - (es->m[1].k == LK_VAL ? lv(&es->m[1], width) : 0);
                            float pt = lv(&es->p[0], width) + bw(es, 0), pb = lv(&es->p[2], width) + bw(es, 2);
                            fr->y = base - a - pt; fr->h = a + d + pt + pb; fr->link = R.n[it->node].link; }
                    }
                    for (int z = q; z < nopen - 1; z++) { open_stack[z] = open_stack[z + 1]; open_x[z] = open_x[z + 1]; }
                    nopen--; break;
                }
                continue;
            }
            if (it->k == LI_SPACE) { x += it->w; continue; }
            if (it->k == LI_WORD) {
                int f = frag_new(owner);
                if (f >= 0) { struct frag *fr = &R.fr[f]; fr->kind = FR_TEXT; fr->node = it->node; fr->off = it->off; fr->len = it->len; fr->st = it->st;
                    float a, d; line_h(&R.cs[it->st], &a, &d);
                    fr->x = x; fr->w = it->w; fr->y = base - a; fr->h = a + d; fr->base = a;
                    const struct cstyle *ts = &R.cs[it->st];
                    if (ts->valign == 5) { fr->y -= ts->fsize * 0.35f; } else if (ts->valign == 4) fr->y += ts->fsize * 0.2f;
                    int p = R.n[it->node].parent; fr->link = p >= 0 ? R.n[p].link : -1; }
                x += it->w; continue;
            }
            if (it->k == LI_BOX) {
                struct rnode *b = &R.n[it->node];
                if (it->off == 1) { b->sx = x; b->sy = y; continue; }           // absoluto: posición estática
                const struct cstyle *bs = S(it->node);
                float bh = b->h + b->m[0] + b->m[2];
                float top;
                if (bs->valign == 1) top = base - cs->fsize * 0.25f - bh / 2;
                else if (bs->valign == 2 || bs->valign == 6) top = y;
                else if (bs->valign == 3) top = y + lh - bh;
                else top = base - (b->base > 0 ? b->base + b->m[0] : bh);
                // relativo al padre: los elementos en línea están en (0,0)
                float px = 0, py = 0; for (int p = b->parent; p >= 0 && p != owner; p = R.n[p].parent) { px += R.n[p].x; py += R.n[p].y; }
                b->x = x + b->m[3] - px; b->y = top + b->m[0] - py;
                x += it->w; continue;
            }
        }
        // elementos que siguen abiertos al final de la línea: su fondo hasta aquí
        for (int q = 0; q < nopen; q++) {
            const struct cstyle *es = S(open_stack[q]);
            if ((es->bg >> 24) || es->bs[2] || es->bg_grad) {
                float a, d; line_h(es, &a, &d);
                int f = frag_new(owner); if (f >= 0) { struct frag *fr = &R.fr[f]; fr->kind = FR_RECT; fr->node = open_stack[q]; fr->st = R.n[open_stack[q]].st;
                    fr->x = open_x[q]; fr->w = x - open_x[q]; float pt = lv(&es->p[0], width) + bw(es, 0), pb = lv(&es->p[2], width) + bw(es, 2);
                    fr->y = base - a - pt; fr->h = a + d + pt + pb; }
            }
        }
        int content = 0; for (int k = i; k < e2; k++) if (LI[k].k == LI_WORD || (LI[k].k == LI_BOX && LI[k].off != 1)) { content = 1; break; }
        int synth = had_br && LI[end].off == 1 && !content;        // salto puesto por un bloque: sin línea vacía
        if (((content) || (had_br && LI[end].off != 1)) && !synth) { y += lh; (*nlines)++; *last_base = base; }
        // los marcadores de posición estática que quedaron tras los espacios
        for (int k = e2; k < end; k++) if (LI[k].k == LI_BOX && LI[k].off == 1) { R.n[LI[k].node].sx = x; R.n[LI[k].node].sy = y; }
        i = end;
        if (had_br) {
            if (LI[end].off == 1 && end + 1 < i1 && LI[end + 1].k == LI_BOX && LI[end + 1].off == 2) {   // bloque dentro de un elemento en línea
                if (!(e2 > i0 && end > 0 && 0)) {}
                struct rnode *b = &R.n[LI[end + 1].node];
                float px = 0, py = 0; for (int p = b->parent; p >= 0 && p != owner; p = R.n[p].parent) { px += R.n[p].x; py += R.n[p].y; }
                b->x = x0 + b->m[3] - px; b->y = y + b->m[0] - py;
                y += b->h + b->m[0] + b->m[2];
                i = end + 2; if (i < i1 && LI[i].k == LI_BR && LI[i].off == 1) i++;
                continue;
            }
            i = end + 1;
        }
    }
    return y - y0;
}
// Contexto en línea con los hijos [c0..c1] de owner (o un solo nodo)
static float inline_run(int owner, int c0, int c1, float x0, float y0, float width, const struct cstyle *cs, int first_line, float *last_base) {
    int save = nli;
    float sv = run_avail; run_avail = width;
    for (int c = c0; c >= 0; c = R.n[c].next) { collect_inline(c, cs, R.n[owner].st >= 0 ? R.n[owner].st : 0); if (c == c1) break; }
    run_avail = sv;
    int nl = 0; float lb = 0;
    float h = lay_lines(owner, save, nli, x0, y0, width, cs, first_line, &nl, &lb);
    nli = save;
    if (last_base) *last_base = nl ? lb : -1;
    return h;
}

// ---------------- Bloques ----------------
static float clear_y(int side, float y) {
    for (int i = 0; i < nfl; i++) if ((FL[i].side & side) && FL[i].y + FL[i].h > y) y = FL[i].y + FL[i].h;
    return y;
}
static int list_index(int n) {
    int k = 0, start = 1;
    int p = R.n[n].parent;
    if (p >= 0) { const char *st = rh_attr(p, "start"); if (st) { start = 0; int neg = st[0] == '-'; for (int i = neg; st[i] >= '0' && st[i] <= '9'; i++) start = start * 10 + st[i] - '0'; if (neg) start = -start; } }
    for (int c = R.n[n].prev; c >= 0; c = R.n[c].prev) if (R.n[c].type == N_ELEM && S(c)->display == D_LIST_ITEM) k++;
    const char *v = rh_attr(n, "value"); if (v) { int x = 0; for (int i = 0; v[i] >= '0' && v[i] <= '9'; i++) x = x * 10 + v[i] - '0'; return x; }
    return start + k;
}
static float block_flow(int n, float cx, float cy, float cw, float ch_def, float *last_base) {
    struct rnode *r = &R.n[n]; const struct cstyle *s = S(n);
    struct fl *saved = FL; int savedn = nfl;
    struct fl local[48]; FL = local; nfl = 0;
    if (IFL && infl) {                                         // flotantes del padre que nos tocan
        for (int i = 0; i < infl && nfl < 48; i++) { local[nfl] = IFL[i]; local[nfl].x -= ifx; local[nfl].y -= ify; local[nfl].inh = 1; nfl++; }
    }
    IFL = 0; infl = 0;
    float y = cy, pend_m = 0; int have_pend = 0;
    float lb = -1;
    int first_inline = 1;
    int marker_done = s->display != D_LIST_ITEM || s->liststyle == 0;
    int c = r->first;
    while (c >= 0) {
        struct rnode *k = &R.n[c];
        int blk = 0;
        if (k->type == N_ELEM) {
            const struct cstyle *ks = S(c);
            if (ks->display == D_NONE) { c = k->next; continue; }
            if (out_of_flow(ks)) { abs_add(c); k->sx = cx; k->sy = y + (have_pend ? pend_m : 0); c = k->next; continue; }
            if (ks->flt) {
                layout_node(c, cw, ch_def, -1, -1, 1);
                float ow = k->w + k->m[1] + k->m[3], oh = k->h + k->m[0] + k->m[2];
                float fy = y + (have_pend ? pend_m : 0);
                if (ks->clear) fy = clear_y(ks->clear, fy);
                float l, rr;
                for (int guard = 0; guard < 50; guard++) {
                    float_edges(fy, oh, cx, cx + cw, &l, &rr);
                    if (rr - l + 0.75f >= ow || (l == cx && rr == cx + cw)) break;          // medio píxel de margen por los redondeos
                    float ny = 1e9f; for (int i = 0; i < nfl; i++) if (FL[i].y + FL[i].h > fy && FL[i].y + FL[i].h < ny) ny = FL[i].y + FL[i].h;
                    if (ny >= 1e9f) break;
                    fy = ny;
                }
                float fx = ks->flt == 1 ? l : rr - ow;
                k->x = fx + k->m[3]; k->y = fy + k->m[0];
                if (nfl < 48) { FL[nfl].x = fx; FL[nfl].y = fy; FL[nfl].w = ow; FL[nfl].h = oh; FL[nfl].side = ks->flt; FL[nfl].inh = 0; nfl++; }
                c = k->next; continue;
            }
            blk = is_blocklvl(ks) && ks->display != D_TABLE_CELL && ks->display != D_TABLE_ROW;
            if (ks->display == D_TABLE_ROW || ks->display == D_TABLE_CELL || ks->display == D_TABLE_GROUP) blk = 1;
        }
        if (!blk) {
            // un tramo de contenido en línea: hasta el siguiente hijo de bloque
            int c0 = c, c1 = c, only_ws = 1;
            for (int z = c; z >= 0; z = R.n[z].next) {
                if (R.n[z].type == N_ELEM) { const struct cstyle *zs = S(z); if (zs->display != D_NONE && !out_of_flow(zs) && (zs->flt || (is_blocklvl(zs) && zs->display != D_TABLE_CELL))) break;
                    if (zs->display != D_NONE && !out_of_flow(zs)) only_ws = 0; }
                else if (!(R.n[z].flags & NF_RAW) && !text_ws_only(z)) only_ws = 0;
                c1 = z;
            }
            int next = R.n[c1].next;
            if (!only_ws || (s->wsp == 2 || s->wsp == 3)) {
                if (have_pend) { y += pend_m; have_pend = 0; pend_m = 0; }
                int fl0 = R.n[n].flast;
                float before = y;
                float b = -1;
                float h = inline_run(n, c0, c1, cx, y, cw, s, first_inline, &b);
                if (!marker_done && h > 0) {                     // viñeta o número de la lista
                    int f = frag_new(n);
                    if (f >= 0) { struct frag *fr = &R.fr[f]; fr->kind = FR_BULLET; fr->st = r->st; fr->node = n;
                        float a, d; line_h(s, &a, &d);
                        int fl = fl0 >= 0 ? R.fr[fl0].next : R.n[n].ffirst; float base = before + a;
                        if (fl >= 0 && fl != f && R.fr[fl].kind == FR_TEXT) base = R.fr[fl].y + R.fr[fl].base;
                        fr->y = base; fr->x = cx; fr->off = s->liststyle == 3 || s->liststyle >= 5 ? list_index(n) : 0; fr->len = s->liststyle; }
                    marker_done = 1;
                }
                if (b >= 0) lb = b;
                y += h; first_inline = 0;
            } else {                                                // solo espacios: los absolutos que haya dentro
                for (int z = c0; z >= 0; z = R.n[z].next) { if (R.n[z].type == N_ELEM && out_of_flow(S(z))) { abs_add(z); R.n[z].sx = cx; R.n[z].sy = y; } if (z == c1) break; }
            }
            c = next; continue;
        }
        const struct cstyle *ks = S(c);
        if (ks->clear) { float ny = clear_y(ks->clear, y + (have_pend ? pend_m : 0)); if (ny > y + pend_m) { y = ny; pend_m = 0; have_pend = 0; } }
        // ¿establece su propio contexto (no se mete debajo de los flotantes)?
        int bfc = ks->ovf || ks->display == D_FLEX || ks->display == D_GRID || ks->display == D_TABLE;
        float bx = cx, bwid = cw;
        if (bfc && nfl) { float l, rr; float_edges(y, 1, cx, cx + cw, &l, &rr); bx = l; bwid = rr - l; }
        if (!bfc && nfl) {                                       // los flotantes siguen afectando a sus líneas
            float pmt = ks->m[0].k == LK_VAL ? lv(&ks->m[0], cw) : 0;
            float py = y + (have_pend ? (pmt >= 0 && pend_m >= 0 ? fmaxf_(pmt, pend_m) : pmt + pend_m) : pmt);
            IFL = FL; infl = nfl; ifx = bx + (ks->m[3].k == LK_VAL ? lv(&ks->m[3], cw) : 0); ify = py;
        }
        nofl = 0;
        layout_node(c, bwid, ch_def, -1, -1, 0);
        IFL = 0; infl = 0;
        int got = bfc ? 0 : nofl; struct fl got_fl[48]; for (int i = 0; i < got; i++) got_fl[i] = OFL[i];
        nofl = 0;
        float mt = k->m[0];
        if (!marker_done) {                                      // lista cuyo primer hijo es un bloque
            int f = frag_new(n); if (f >= 0) { struct frag *fr = &R.fr[f]; fr->kind = FR_BULLET; fr->st = r->st; fr->node = n; float a, d; line_h(s, &a, &d);
                fr->y = y + (have_pend ? fmaxf_(pend_m, mt) : mt) + a + (k->base > 0 ? 0 : 0); fr->x = cx; fr->off = s->liststyle == 3 || s->liststyle >= 5 ? list_index(n) : 0; fr->len = s->liststyle; }
            marker_done = 1;
        }
        // márgenes que se juntan entre hermanos
        float gap = have_pend ? (mt >= 0 && pend_m >= 0 ? fmaxf_(mt, pend_m) : mt < 0 && pend_m < 0 ? fminf_(mt, pend_m) : mt + pend_m) : mt;
        y += gap;
        k->x = bx + k->m[3]; k->y = y;
        for (int i = 0; i < got && nfl < 48; i++) { FL[nfl] = got_fl[i]; FL[nfl].x += k->x; FL[nfl].y += k->y; FL[nfl].inh = 0; nfl++; }   // flotantes que salen del hijo
        if (k->base > 0) lb = y + k->base;
        y += k->h;
        pend_m = k->m[2]; have_pend = 1;
        c = k->next;
    }
    if (have_pend) y += pend_m;
    // ¿este bloque contiene a sus flotantes? (si crea su propio contexto); si no, salen hacia el padre
    int par = R.n[n].parent; int pd = par >= 0 && R.n[par].st >= 0 ? S(par)->display : D_BLOCK;
    int own_bfc = n == R.html || s->ovf || s->flt || out_of_flow(s) || s->display == D_INLINE_BLOCK || s->display == D_TABLE_CELL ||
                  s->display == D_TABLE || s->display == D_INLINE_TABLE || pd == D_FLEX || pd == D_INLINE_FLEX || pd == D_GRID || pd == D_INLINE_GRID || s->display == D_TABLE_CAPTION;
    if (own_bfc) { for (int i = 0; i < nfl; i++) if (!FL[i].inh && FL[i].y + FL[i].h > y) y = FL[i].y + FL[i].h; }
    else { nofl = 0; for (int i = 0; i < nfl && nofl < 48; i++) if (!FL[i].inh && FL[i].y + FL[i].h > y) OFL[nofl++] = FL[i]; }
    FL = saved; nfl = savedn;
    if (last_base) *last_base = lb;
    return y - cy;
}

// ---------------- Flexbox ----------------
struct fitem { int node; float base, main, mn, mx, cross, m[4]; int auto_m[4]; float grow, shrink; int order, text; float outer_main; };
static int fit_cmp(const struct fitem *a, const struct fitem *b) { return a->order - b->order; }
static float g_flex_minmain = -1;
static float flex_layout(int n, float cx, float cy, float cw, float ch_def, float *last_base) {
    float minmain = g_flex_minmain; g_flex_minmain = -1;
    const struct cstyle *s = S(n); struct rnode *r = &R.n[n];
    int col = s->fdir & 1, rev = s->fdir >= 2;
    struct fitem *it = 0; int ni = 0, cap = 0;
    for (int c = r->first; c >= 0; c = R.n[c].next) {
        struct rnode *k = &R.n[c];
        int text = 0;
        if (k->type == N_TEXT) { if ((k->flags & NF_RAW) || text_ws_only(c)) continue; text = 1; }
        else { const struct cstyle *ks = S(c); if (ks->display == D_NONE) continue; if (out_of_flow(ks)) { abs_add(c); k->sx = cx; k->sy = cy; continue; } }
        if (ni + 1 > cap) { cap = cap ? cap * 2 : 16; void *q = realloc(it, (unsigned long)cap * sizeof *it); if (!q) break; it = q; }
        struct fitem *f = &it[ni++];
        for (int z = 0; z < (int)sizeof *f; z++) ((u8 *)f)[z] = 0;
        f->node = c; f->text = text;
        if (text) { f->grow = 0; f->shrink = 1; continue; }
        const struct cstyle *ks = S(c);
        f->grow = ks->grow; f->shrink = ks->shrink; f->order = ks->order;
        for (int z = 0; z < 4; z++) { f->auto_m[z] = ks->m[z].k == LK_AUTO; f->m[z] = f->auto_m[z] ? 0 : lv(&ks->m[z], cw); }
    }
    for (int i = 1; i < ni; i++) { struct fitem t = it[i]; int j = i - 1; while (j >= 0 && fit_cmp(&it[j], &t) > 0) { it[j + 1] = it[j]; j--; } it[j + 1] = t; }
    float gapm = col ? s->gap_r : s->gap_c, gapx = col ? s->gap_c : s->gap_r;
    float total_h = 0;
    if (!col) {
        // tamaño base de cada elemento
        for (int i = 0; i < ni; i++) {
            struct fitem *f = &it[i];
            if (f->text) { float mn, mx; text_intrinsic(f->node, s, &mn, &mx); f->base = mx; f->mn = mn; f->mx = mx; f->outer_main = mx; continue; }
            const struct cstyle *ks = S(f->node);
            float pad = lv(&ks->p[1], cw) + lv(&ks->p[3], cw) + bw(ks, 1) + bw(ks, 3);
            float mn, mx; intrinsic(f->node, &mn, &mx);
            float mmx = f->m[1] + f->m[3];
            mn -= (ks->m[1].k == LK_VAL ? lv(&ks->m[1], 0) : 0) + (ks->m[3].k == LK_VAL ? lv(&ks->m[3], 0) : 0);
            mx -= (ks->m[1].k == LK_VAL ? lv(&ks->m[1], 0) : 0) + (ks->m[3].k == LK_VAL ? lv(&ks->m[3], 0) : 0);
            if (ks->basis.k == LK_VAL && !(ks->basis.pct > 0 && cw <= 0)) { f->base = lv(&ks->basis, cw) + (ks->boxsz ? 0 : pad); if (ks->basis.px == 0 && ks->basis.pct == 0 && ks->boxsz) f->base = 0; if (f->base < pad) f->base = pad; }
            else if (ks->width.k == LK_VAL) f->base = lv(&ks->width, cw) + (ks->boxsz ? 0 : pad);
            else if (is_replaced(f->node)) { float w, h; replaced_size(f->node, cw, ch_def, &w, &h); f->base = w + pad; }
            else f->base = mx;
            // tamaño mínimo automático: el contenido (salvo overflow oculto)
            f->mn = ks->minw.k == LK_VAL ? lv(&ks->minw, cw) + (ks->boxsz ? 0 : pad) : (ks->ovf ? pad : (ks->width.k == LK_VAL && f->base < mn ? f->base : mn));
            if (ks->minw.k == LK_VAL && ks->minw.px == 0 && ks->minw.pct == 0) f->mn = pad;
            f->mx = ks->maxw.k == LK_VAL ? lv(&ks->maxw, cw) + (ks->boxsz ? 0 : pad) : 1e9f;
            if (f->base > f->mx) f->base = f->mx;
            if (f->base < f->mn) f->base = f->mn;
            f->outer_main = f->base + mmx;
        }
        // líneas
        int ls = 0; float y = cy; float lb = -1;
        while (ls < ni) {
            int le = ls; float sum = 0;
            while (le < ni) { float add = it[le].outer_main + (le > ls ? gapm : 0); if (s->fwrap && le > ls && sum + add > cw + 0.5f) break; sum += add; le++; }
            // repartir el espacio libre
            for (int i = ls; i < le; i++) it[i].main = it[i].base;
            for (int pass = 0; pass < 3; pass++) {
                float used = 0, tg = 0, ts = 0;
                for (int i = ls; i < le; i++) { used += it[i].main + it[i].m[1] + it[i].m[3] + (i > ls ? gapm : 0); tg += it[i].grow; ts += it[i].shrink * it[i].base; }
                float free = cw - used;
                if (free > 0.5f && tg > 0) { int clamped = 0; for (int i = ls; i < le; i++) if (it[i].grow > 0) { float nm = it[i].main + free * it[i].grow / tg; if (nm > it[i].mx) { nm = it[i].mx; clamped = 1; } it[i].main = nm; } if (!clamped) break; for (int i = ls; i < le; i++) if (it[i].main >= it[i].mx) it[i].grow = 0; }
                else if (free < -0.5f && ts > 0) { int clamped = 0; for (int i = ls; i < le; i++) if (it[i].shrink > 0) { float nm = it[i].main + free * it[i].shrink * it[i].base / ts; if (nm < it[i].mn) { nm = it[i].mn; clamped = 1; it[i].shrink = 0; } it[i].main = nm; } if (!clamped) break; }
                else break;
            }
            // maquetar cada elemento con su ancho final
            float lh = 0, used = 0;
            for (int i = ls; i < le; i++) {
                struct fitem *f = &it[i];
                if (f->text) { R.n[f->node].w = f->main; continue; }
                layout_node(f->node, cw, s->height.k == LK_VAL && !s->fwrap ? ch_def : -1, f->main, -1, 0);
                f->cross = R.n[f->node].h + R.n[f->node].m[0] + R.n[f->node].m[2];
                used += f->main + f->m[1] + f->m[3] + (i > ls ? gapm : 0);
            }
            for (int i = ls; i < le; i++) if (it[i].text) { used += it[i].main + (i > ls ? gapm : 0); float a, d; it[i].cross = line_h(s, &a, &d) * (it[i].main + 0.5f < it[i].mx ? 2 : 1); }
            for (int i = ls; i < le; i++) if (it[i].cross > lh) lh = it[i].cross;
            if (!s->fwrap && ch_def >= 0 && s->height.k == LK_VAL) lh = ch_def;
            else if (!s->fwrap && ch_def >= 0 && ch_def > lh) lh = ch_def;
            // justificar
            float free = cw - used, x = cx, step = 0;
            int nauto = 0; for (int i = ls; i < le; i++) nauto += it[i].auto_m[1] + it[i].auto_m[3];
            if (nauto && free > 0) { float each = free / nauto; for (int i = ls; i < le; i++) { if (it[i].auto_m[3]) it[i].m[3] = each; if (it[i].auto_m[1]) it[i].m[1] = each; } free = 0; }
            int cnt = le - ls;
            int jc = s->jc;
            if (rev && (jc == J_START || jc == J_END)) jc = jc == J_START ? J_END : J_START;
            if (free > 0) {
                if (jc == J_END) x += free; else if (jc == J_CENTER) x += free / 2;
                else if (jc == J_BETWEEN && cnt > 1) step = free / (cnt - 1);
                else if (jc == J_AROUND) { step = free / cnt; x += step / 2; }
                else if (jc == J_EVENLY) { step = free / (cnt + 1); x += step; }
            }
            for (int q = 0; q < cnt; q++) {
                int i = rev ? le - 1 - q : ls + q;
                struct fitem *f = &it[i]; struct rnode *k = &R.n[f->node];
                x += f->m[3];
                if (f->text) {
                    float b = -1;
                    float th = inline_run(n, f->node, f->node, x, y, f->main + 1, s, 1, &b);
                    if (th > lh) lh = th;
                    if (lb < 0 && b >= 0) lb = b;
                    x += f->main + gapm + step;
                    continue;
                }
                const struct cstyle *ks = S(f->node);
                int al = ks->as != 255 ? ks->as : s->ai;
                float oh = k->h + k->m[0] + k->m[2];
                if (al == J_STRETCH && ks->height.k != LK_VAL && !f->auto_m[0] && !f->auto_m[2] && lh - k->m[0] - k->m[2] > k->h + 0.5f) {
                    layout_node(f->node, cw, -1, f->main, lh - k->m[0] - k->m[2], 0); oh = k->h + k->m[0] + k->m[2];
                }
                float ty = y + k->m[0];
                if (f->auto_m[0] && f->auto_m[2]) ty = y + (lh - k->h) / 2;
                else if (f->auto_m[0]) ty = y + lh - k->h - k->m[2];
                else if (al == J_END) ty = y + lh - oh + k->m[0];
                else if (al == J_CENTER) ty = y + (lh - oh) / 2 + k->m[0];
                k->x = x; k->y = ty;
                if (lb < 0 && k->base > 0) lb = ty + k->base;
                x += f->main + f->m[1] + gapm + step;
            }
            y += lh + gapx;
            ls = le;
        }
        total_h = ni ? y - cy - gapx : 0;
        if (last_base) *last_base = lb;
    } else {
        // columna
        float y = cy;
        float hs[256]; int nh = ni < 256 ? ni : 256;
        for (int i = 0; i < ni; i++) {
            struct fitem *f = &it[i];
            if (f->text) { float b; f->cross = inline_run(n, f->node, f->node, cx, y, cw, s, 1, &b); f->main = f->cross; if (i < nh) hs[i] = f->main; continue; }
            const struct cstyle *ks = S(f->node);
            int al = ks->as != 255 ? ks->as : s->ai;
            int shrink = !(al == J_STRETCH && ks->width.k != LK_VAL) || f->auto_m[1] || f->auto_m[3];
            layout_node(f->node, cw, ch_def, shrink ? -1 : cw - f->m[1] - f->m[3], -1, shrink);   // height:% se resuelve con la altura del contenedor
            struct rnode *k = &R.n[f->node];
            f->main = k->h;
            if (ks->basis.k == LK_VAL && !(ks->basis.pct > 0 && ch_def < 0)) { float b = lv(&ks->basis, ch_def); if (b > 0 || ks->grow > 0) f->main = b > f->main || ks->grow > 0 ? b : f->main; }
            f->base = f->main;
            if (i < nh) hs[i] = f->main;
        }
        float used = 0; for (int i = 0; i < ni; i++) used += it[i].main + it[i].m[0] + it[i].m[2] + (i ? gapm : 0);
        float free = ch_def >= 0 ? ch_def - used : (minmain > used ? minmain - used : 0);
        if (free > 0.5f) {
            float tg = 0; for (int i = 0; i < ni; i++) tg += it[i].grow;
            if (tg > 0) { for (int i = 0; i < ni; i++) if (it[i].grow > 0 && !it[i].text) { it[i].main += free * it[i].grow / tg; const struct cstyle *ks = S(it[i].node); int al = ks->as != 255 ? ks->as : s->ai; int shrink = !(al == J_STRETCH && ks->width.k != LK_VAL);
                      layout_node(it[i].node, cw, -1, shrink ? -1 : cw - it[i].m[1] - it[i].m[3], it[i].main, shrink); } free = 0; }
        } else if (free < -0.5f && ch_def >= 0) {
            float ts = 0; for (int i = 0; i < ni; i++) if (!it[i].text) { const struct cstyle *ks = S(it[i].node); if (ks->ovf || ks->minh.k == LK_VAL) ts += it[i].shrink * it[i].main; }
            if (ts > 0) for (int i = 0; i < ni; i++) if (!it[i].text) { const struct cstyle *ks = S(it[i].node); if (!(ks->ovf || ks->minh.k == LK_VAL)) continue;
                float nm = it[i].main + free * it[i].shrink * it[i].main / ts; float mn = ks->minh.k == LK_VAL ? lv(&ks->minh, ch_def) : 0; if (nm < mn) nm = mn;
                int al = ks->as != 255 ? ks->as : s->ai; int shrink = !(al == J_STRETCH && ks->width.k != LK_VAL);
                it[i].main = nm; layout_node(it[i].node, cw, -1, shrink ? -1 : cw - it[i].m[1] - it[i].m[3], nm, shrink); }
            free = 0;
        }
        int nauto = 0; for (int i = 0; i < ni; i++) nauto += it[i].auto_m[0] + it[i].auto_m[2];
        float step = 0;
        if (free > 0 && nauto) { float each = free / nauto; for (int i = 0; i < ni; i++) { if (it[i].auto_m[0]) it[i].m[0] = each; if (it[i].auto_m[2]) it[i].m[2] = each; } free = 0; }
        if (free > 0) {
            int jc = s->jc; if (rev && (jc == J_START || jc == J_END)) jc = jc == J_START ? J_END : J_START;
            if (jc == J_END) y += free; else if (jc == J_CENTER) y += free / 2;
            else if (jc == J_BETWEEN && ni > 1) step = free / (ni - 1);
            else if (jc == J_AROUND && ni) { step = free / ni; y += step / 2; }
            else if (jc == J_EVENLY) { step = free / (ni + 1); y += step; }
        }
        float lb = -1;
        for (int q = 0; q < ni; q++) {
            int i = rev ? ni - 1 - q : q;
            struct fitem *f = &it[i]; struct rnode *k = &R.n[f->node];
            if (f->text) { if (q > 0 || rev) { k->ffirst = k->ffirst; } y += f->main + gapm + step; continue; }
            const struct cstyle *ks = S(f->node);
            int al = ks->as != 255 ? ks->as : s->ai;
            y += f->m[0];
            float ow = k->w + k->m[1] + k->m[3];
            float x = cx + k->m[3];
            if (f->auto_m[1] && f->auto_m[3]) x = cx + (cw - k->w) / 2;
            else if (f->auto_m[3]) x = cx + cw - k->w - k->m[1];
            else if (al == J_END) x = cx + cw - ow + k->m[3];
            else if (al == J_CENTER) x = cx + (cw - ow) / 2 + k->m[3];
            k->x = x; k->y = y;
            if (lb < 0 && k->base > 0) lb = y + k->base;
            y += k->h + f->m[2] + gapm + step;
        }
        total_h = ni ? y - cy - gapm - step : 0;
        if (last_base) *last_base = lb;
    }
    free(it);
    return total_h;
}

// ---------------- Grid ----------------
static float grid_layout(int n, float cx, float cy, float cw, float ch_def) {
    const struct cstyle *s = S(n); struct rnode *r = &R.n[n];
    struct track tr[NTRACK]; int nt = s->ntrack;
    for (int i = 0; i < nt; i++) tr[i] = s->tracks[i];
    float gc = s->gap_c, gr = s->gap_r;
    if (nt == 1 && tr[0].k == 5) {                       // repeat(auto-fill, minmax(Xpx, 1fr))
        float mn = tr[0].mn > 0 ? tr[0].mn : 200; int k = (int)((cw + gc) / (mn + gc)); if (k < 1) k = 1; if (k > NTRACK) k = NTRACK;
        struct track t0 = tr[0]; int fixed = t0.k == 5 && t0.v > 0 && 0;
        for (int i = 0; i < k; i++) { tr[i].k = fixed ? 0 : 4; tr[i].v = 1; tr[i].mn = mn; }
        nt = k;
    }
    for (int i = 0; i < nt; i++) if (tr[i].k == 5) { tr[i].k = 4; tr[i].v = 1; }
    if (nt == 0) { nt = 1; tr[0].k = 2; tr[0].v = 1; tr[0].mn = 0; }
    // elementos
    int items[1024]; int ni = 0;
    for (int c = r->first; c >= 0 && ni < 1024; c = R.n[c].next) {
        if (R.n[c].type != N_ELEM) continue;
        const struct cstyle *ks = S(c); if (ks->display == D_NONE) continue;
        if (out_of_flow(ks)) { abs_add(c); R.n[c].sx = cx; R.n[c].sy = cy; continue; }
        items[ni++] = c;
    }
    for (int i = 1; i < ni; i++) { int t = items[i]; int j = i - 1; while (j >= 0 && S(items[j])->order > S(t)->order) { items[j + 1] = items[j]; j--; } items[j + 1] = t; }
    // colocación (con áreas con nombre, líneas explícitas o automática)
    short pcol[1024], pspan[1024], prow[1024], prs[1024];
    if (s->narows && s->nacols > nt) { for (int i = nt; i < s->nacols && i < NTRACK; i++) { tr[i].k = 3; tr[i].v = 0; tr[i].mn = 0; } nt = s->nacols < NTRACK ? s->nacols : NTRACK; }
    int rowc = 0, colc = 0; int nrows = s->narows;
    u8 occ[256][NTRACK]; for (int a = 0; a < 256; a++) for (int b = 0; b < NTRACK; b++) occ[a][b] = 0;
    for (int i = 0; i < ni; i++) {
        const struct cstyle *ks = S(items[i]);
        int r0 = -1, rs = 1, c0 = -1, span = 1;
        if (ks->garea && s->narows) {
            int ra = 99, rb = -1, ca = 99, cb = -1;
            for (int r = 0; r < s->narows; r++) for (int c = 0; c < s->nacols; c++) if (s->areas[r][c] == ks->garea) { if (r < ra) ra = r; if (r > rb) rb = r; if (c < ca) ca = c; if (c > cb) cb = c; }
            if (rb >= 0) { r0 = ra; rs = rb - ra + 1; c0 = ca; span = cb - ca + 1; }
            else { R.n[items[i]].w = R.n[items[i]].h = 0; pcol[i] = -1; continue; }   // área que no existe: no se muestra
        }
        if (c0 < 0) {
            span = ks->gcol_span; int start = ks->gcol_start;
            if (ks->gcol_sname) {                                   // líneas con nombre: [content-start] … [content-end]
                int ls = -1, le = -1;
                for (int z = 0; z <= nt && z < 17; z++) { if (s->lnames[z][0] == ks->gcol_sname || s->lnames[z][1] == ks->gcol_sname) { if (ls < 0) ls = z; } if (ks->gcol_ename && (s->lnames[z][0] == ks->gcol_ename || s->lnames[z][1] == ks->gcol_ename)) le = z; }
                if (ls >= 0) { start = ls + 1; if (le > ls) span = le - ls; else if (!ks->gcol_ename) span = ks->gcol_span > 0 ? ks->gcol_span : 1; }
            }
            if (span < 0) { int st0 = start > 0 ? start - 1 : 0; span = nt - st0; }
            if (span < 1) span = 1;
            if (span > nt) span = nt;
            if (ks->grow_start > 0) { r0 = ks->grow_start - 1; rs = ks->grow_span > 0 ? ks->grow_span : 1; }
            if (start > 0) { c0 = start - 1; if (c0 + span > nt) c0 = nt - span; if (c0 < 0) c0 = 0; if (r0 < 0) { if (c0 < colc) rowc++; r0 = rowc; } }
            else if (start < 0) { c0 = nt + start + 1 - span; if (c0 < 0) c0 = 0; if (r0 < 0) r0 = rowc; }
            else {
                int rr = r0 >= 0 ? r0 : rowc; c0 = r0 >= 0 ? 0 : colc;
                for (int guard = 0; guard < 600; guard++) {
                    if (c0 + span > nt) { if (r0 >= 0) break; rr++; c0 = 0; continue; }
                    int free = 1; for (int z = 0; z < span; z++) if (rr < 256 && occ[rr][c0 + z]) free = 0;
                    if (free) break;
                    c0++;
                }
                if (r0 < 0) { r0 = rr; rowc = rr; }
            }
        }
        if (r0 > 255) r0 = 255;
        if (r0 + rs > 256) rs = 256 - r0;
        for (int y = r0; y < r0 + rs; y++) for (int z = 0; z < span && c0 + z < NTRACK; z++) occ[y][c0 + z] = 1;
        pcol[i] = (short)c0; pspan[i] = (short)span; prow[i] = (short)r0; prs[i] = (short)rs;
        if (r0 + rs > nrows) nrows = r0 + rs;
        if (!ks->garea && ks->grow_start <= 0 && r0 == rowc) { colc = c0 + span; if (colc >= nt) { colc = 0; rowc++; } }
    }
#ifdef HOSTDBG
#endif
    // anchos de columna
    float colw[NTRACK]; float used = gc * (nt - 1), frs = 0;
    for (int i = 0; i < nt; i++) {
        colw[i] = 0;
        if (tr[i].k == 0) colw[i] = tr[i].v;
        else if (tr[i].k == 1) colw[i] = tr[i].v * cw / 100;
        else if (tr[i].k == 3) {                          // auto: el contenido más ancho de esa columna
            float w = 0; for (int k = 0; k < ni; k++) if (pcol[k] == i && pspan[k] == 1) { float mn, mx; intrinsic(items[k], &mn, &mx); if (mx > w) w = mx; }
            if (w > cw) w = cw;
            colw[i] = w;
        } else { frs += tr[i].v; colw[i] = tr[i].mn; }
        if (tr[i].k != 2 && tr[i].k != 4) used += colw[i];
    }
    float rest = cw - used;
    if (frs > 0) {
        // pistas fr (con mínimo)
        float remain = rest; float tf = frs;
        for (int pass = 0; pass < 3; pass++) {
            int changed = 0; float per = tf > 0 ? remain / tf : 0;
            for (int i = 0; i < nt; i++) if ((tr[i].k == 2 || tr[i].k == 4) && tr[i].v > 0 && colw[i] >= 0) {
                if (per * tr[i].v < tr[i].mn) { colw[i] = -tr[i].mn; remain -= tr[i].mn; tf -= tr[i].v; changed = 1; }
            }
            if (!changed) break;
        }
        float per = tf > 0 ? remain / tf : 0; if (per < 0) per = 0;
        for (int i = 0; i < nt; i++) if (tr[i].k == 2 || tr[i].k == 4) colw[i] = colw[i] < 0 ? -colw[i] : per * tr[i].v;
    } else if (rest > 0) {                              // sobra espacio: las auto lo reparten
        int na = 0; for (int i = 0; i < nt; i++) if (tr[i].k == 3) na++;
        if (na) for (int i = 0; i < nt; i++) if (tr[i].k == 3) colw[i] += rest / na;
    } else if (rest < 0) {
        float ta = 0; for (int i = 0; i < nt; i++) if (tr[i].k == 3) ta += colw[i];
        if (ta > 0) for (int i = 0; i < nt; i++) if (tr[i].k == 3) { colw[i] += rest * colw[i] / ta; if (colw[i] < 20) colw[i] = 20; }
    }
    float colx[NTRACK + 1]; colx[0] = 0; for (int i = 0; i < nt; i++) colx[i + 1] = colx[i] + colw[i] + gc;
    // filas
    float rowh[256]; for (int i = 0; i < nrows; i++) rowh[i] = 0;
    for (int i = 0; i < nrows && i < s->nrtrack; i++) if (s->rtracks[i].k == 0) rowh[i] = s->rtracks[i].v;
    for (int pass = 0; pass < 2; pass++)                    // primero los de una fila; luego los que ocupan varias
    for (int k = 0; k < ni; k++) {
        if (pcol[k] < 0 || (pass == 0) != (prs[k] == 1)) continue;
        float w = colx[pcol[k] + pspan[k]] - colx[pcol[k]] - gc;
        const struct cstyle *ks = S(items[k]);
        float mlr = (ks->m[1].k == LK_VAL ? lv(&ks->m[1], w) : 0) + (ks->m[3].k == LK_VAL ? lv(&ks->m[3], w) : 0);
        layout_node(items[k], w, -1, ks->width.k == LK_VAL ? -1 : w - mlr, -1, 0);
        struct rnode *it = &R.n[items[k]];
        float oh = it->h + it->m[0] + it->m[2];
        int r0 = prow[k], r1 = prow[k] + prs[k] - 1;
        float have = 0; for (int r = r0; r <= r1; r++) have += rowh[r] + (r > r0 ? gr : 0);
        if (oh > have) {                                     // lo que falta, a la última fila "flexible" (fr/auto)
            int tgt = r1; for (int r = r1; r >= r0; r--) { int fixed = r < s->nrtrack && s->rtracks[r].k == 0; if (!fixed) { tgt = r; break; } }
            rowh[tgt] += oh - have;
        }
    }
    float rowy[257]; rowy[0] = 0; for (int i = 0; i < nrows; i++) rowy[i + 1] = rowy[i] + rowh[i] + gr;
    for (int k = 0; k < ni; k++) {
        if (pcol[k] < 0) continue;
        struct rnode *it = &R.n[items[k]]; const struct cstyle *ks = S(items[k]);
        float w = colx[pcol[k] + pspan[k]] - colx[pcol[k]] - gc;
        float rh = rowy[prow[k] + prs[k]] - rowy[prow[k]] - gr;
        int al = ks->as != 255 ? ks->as : s->ai;
        if (al == J_STRETCH && ks->height.k != LK_VAL && rh - it->m[0] - it->m[2] > it->h + 0.5f) {
            float mlr = (ks->m[1].k == LK_VAL ? lv(&ks->m[1], w) : 0) + (ks->m[3].k == LK_VAL ? lv(&ks->m[3], w) : 0);
            layout_node(items[k], w, -1, ks->width.k == LK_VAL ? -1 : w - mlr, rh - it->m[0] - it->m[2], 0);
        }
        float x = cx + colx[pcol[k]] + it->m[3];
        int jl = ks->js != 255 ? ks->js : s->ji;
        if (jl != J_STRETCH && ks->width.k != LK_VAL && !(ks->display == D_TABLE)) {     // sin estirar: el ancho de su contenido
            float ow = it->w;
            layout_node(items[k], w, -1, -1, -1, 1);
            if (it->w > ow + 0.5f) layout_node(items[k], w, -1, ow, -1, 0);
        }
        float free_ = w - it->w - it->m[1] - it->m[3];
        if (ks->m[3].k == LK_AUTO && ks->m[1].k == LK_AUTO && (ks->width.k == LK_VAL || ks->maxw.k == LK_VAL) && jl == J_STRETCH) x = cx + colx[pcol[k]] + (w - it->w) / 2;
        else if (free_ > 0.5f && (jl == J_CENTER)) x += free_ / 2;
        else if (free_ > 0.5f && (jl == J_END)) x += free_;
        float y = cy + rowy[prow[k]] + it->m[0];
        float oh = it->h + it->m[0] + it->m[2];
        if (al == J_CENTER) y += (rh - oh) / 2; else if (al == J_END) y += rh - oh;
        it->x = x; it->y = y;
    }
    return nrows ? rowy[nrows] - gr : 0;
}

// ---------------- Tablas ----------------
static int table_rows(int n, int *rows, int max) {
    int k = 0;
    for (int c = R.n[n].first; c >= 0 && k < max; c = R.n[c].next) {
        if (R.n[c].type != N_ELEM) continue;
        const struct cstyle *cs = S(c); if (cs->display == D_NONE) continue;
        if (cs->display == D_TABLE_ROW) rows[k++] = c;
        else if (cs->display == D_TABLE_GROUP) {
            for (int g = R.n[c].first; g >= 0 && k < max; g = R.n[g].next) if (R.n[g].type == N_ELEM && S(g)->display == D_TABLE_ROW) rows[k++] = g;
            R.n[c].x = 0; R.n[c].y = 0;
        }
    }
    return k;
}
static int table_has_rows(int n) {
    for (int c = R.n[n].first; c >= 0; c = R.n[c].next) {
        if (R.n[c].type != N_ELEM) continue;
        int d = S(c)->display;
        if (d == D_TABLE_ROW) return 1;
        if (d == D_TABLE_GROUP) for (int g = R.n[c].first; g >= 0; g = R.n[g].next) if (R.n[g].type == N_ELEM && S(g)->display == D_TABLE_ROW) return 1;
    }
    return 0;
}
static int colspan(int c) { const char *v = rh_attr(c, "colspan"); int x = 0; if (v) for (int i = 0; v[i] >= '0' && v[i] <= '9'; i++) x = x * 10 + v[i] - '0'; return x < 1 ? 1 : x > 20 ? 20 : x; }
static float table_layout(int n, float cx, float cy, float cw, float fixed_w, float fixed_h) {
    int rows[1024];
    int nr = table_rows(n, rows, 1024);
    #define MC 40
    float cmn[MC], cmx[MC]; int nc = 0;
    for (int i = 0; i < MC; i++) cmn[i] = cmx[i] = 0;
    float sp = S(n)->gap_c;                                 // border-spacing / cellspacing
    u8 cfix[MC]; for (int i = 0; i < MC; i++) cfix[i] = 0;    // columnas con ancho en píxeles: no se estiran
    for (int r = 0; r < nr; r++) {
        int col = 0;
        for (int c = R.n[rows[r]].first; c >= 0; c = R.n[c].next) {
            if (R.n[c].type != N_ELEM || S(c)->display == D_NONE) continue;
            int span = colspan(c); float mn, mx; intrinsic(c, &mn, &mx);
            if (col + span > MC) break;
            { const struct cstyle *cs = S(c); if (cs->width.k == LK_VAL && span == 1) { float w = cs->width.px + cs->width.pct * (fixed_w > 0 ? fixed_w : cw) / 100;
                if (cs->width.pct == 0) { float bx = cs->boxsz ? 0 : cs->p[1].px + cs->p[3].px + bw(cs, 1) + bw(cs, 3); w += bx; cfix[col] = 1; }
                if (w > mx) mx = w; if (cs->width.pct == 0 && w > mn) mn = w; } }
            for (int z = 0; z < span; z++) { if (mn / span > cmn[col + z]) cmn[col + z] = mn / span; if (mx / span > cmx[col + z]) cmx[col + z] = mx / span; }
            col += span;
        }
        if (col > nc) nc = col;
    }
    if (!nc) return 0;
    float smn = 0, smx = 0; for (int i = 0; i < nc; i++) { smn += cmn[i]; smx += cmx[i]; }
    float avail = (fixed_w > 0 ? fixed_w : cw) - sp * (nc + 1);
    float colw[MC];
    if (fixed_w <= 0 && smx <= avail) for (int i = 0; i < nc; i++) colw[i] = cmx[i];
    else if (smx <= avail) {                                // sobra sitio: se reparte entre las columnas sin ancho fijo
        float sfl = 0; int nfl = 0; for (int i = 0; i < nc; i++) if (!cfix[i]) { sfl += cmx[i]; nfl++; }
        if (!nfl) { sfl = smx; nfl = nc; for (int i = 0; i < nc; i++) cfix[i] = 0; }
        for (int i = 0; i < nc; i++) colw[i] = cmx[i] + (cfix[i] ? 0 : (avail - smx) * (sfl > 0 ? cmx[i] / sfl : 1.0f / nfl));
    }
    else if (smn >= avail) for (int i = 0; i < nc; i++) colw[i] = cmn[i];
    else { float d = smx - smn; for (int i = 0; i < nc; i++) colw[i] = cmn[i] + (avail - smn) * (d > 0 ? (cmx[i] - cmn[i]) / d : 1.0f / nc); }
    float y = cy + sp;
    float tw = sp; for (int i = 0; i < nc; i++) tw += colw[i] + sp;
    // 1.ª pasada: cada fila con su alto natural
    float RH[1024]; const int rhcap = 1024;                 // local: las tablas anidadas no pisan las alturas de la de fuera
    float sumh = sp;
    for (int r = 0; r < nr && r < rhcap; r++) {
        int row = rows[r]; float x = sp; int col = 0; float rh = 0;
        for (int c = R.n[row].first; c >= 0; c = R.n[c].next) {
            if (R.n[c].type != N_ELEM || S(c)->display == D_NONE) continue;
            int span = colspan(c); if (col + span > nc) span = nc - col; if (span <= 0) break;
            float w = 0; for (int z = 0; z < span; z++) w += colw[col + z] + (z ? sp : 0);
            layout_node(c, w, -1, w, -1, 0);
            R.n[c].x = x; R.n[c].y = 0;
            if (R.n[c].h > rh) rh = R.n[c].h;
            x += w + sp; col += span;
        }
        { const struct cstyle *rs = S(row); if (rs->height.k == LK_VAL && rs->height.px > rh) rh = rs->height.px; }   // <tr style="height:..">
        RH[r] = rh; sumh += rh + sp;
    }
    // la tabla tiene un alto fijo mayor (p. ej. height:100% para centrar en vertical): el sobrante se reparte entre las filas
    if (fixed_h > sumh + 0.5f && nr > 0 && nr <= rhcap) { float ex = (fixed_h - sumh) / nr; for (int r = 0; r < nr; r++) RH[r] += ex; }
    // 2.ª pasada: estirar las celdas al alto de su fila y colocarlas
    for (int r = 0; r < nr && r < rhcap; r++) {
        int row = rows[r]; float rh = RH[r];
        for (int c = R.n[row].first; c >= 0; c = R.n[c].next) {        // misma altura y centrado vertical
            if (R.n[c].type != N_ELEM || S(c)->display == D_NONE) continue;
            if (R.n[c].h < rh - 0.5f) {
                float old = R.n[c].h; const struct cstyle *cs = S(c);
                float w = R.n[c].w; float xx = R.n[c].x;
                layout_node(c, w, -1, w, rh, 0); R.n[c].x = xx; R.n[c].y = 0;
                float dy = cs->valign == 2 ? 0 : cs->valign == 3 ? rh - old : (rh - old) / 2;
                if (dy > 0.5f) {
                    for (int k = R.n[c].first; k >= 0; k = R.n[k].next) if (R.n[k].type == N_ELEM && !out_of_flow(S(k))) R.n[k].y += dy;
                    for (int f = R.n[c].ffirst; f >= 0; f = R.fr[f].next) R.fr[f].y += dy;
                }
            }
        }
        struct rnode *rw = &R.n[row];
        float gx = 0, gy = 0; int grp = rw->parent; if (grp != n) { gx = R.n[grp].x; gy = R.n[grp].y; }
        rw->x = cx - gx; rw->y = y - gy; rw->w = tw; rw->h = rh;
        y += rh + sp;
    }
    // los grupos (tbody...) ocupan toda la tabla
    for (int c = R.n[n].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && S(c)->display == D_TABLE_GROUP) { R.n[c].w = tw; R.n[c].h = y - cy; }
    R.n[n].mx = R.n[n].mx;
    return y - cy;
}

// ---------------- Nodo ----------------
static int depth_guard;
static void layout_node(int n, float cbw, float cbh, float fw, float fh, int shrink) {
    struct rnode *r = &R.n[n]; const struct cstyle *s = S(n);
    if (++depth_guard > 200) { depth_guard--; r->w = r->h = 0; return; }
    r->ffirst = r->flast = -1; r->base = -1;
    // márgenes, relleno, bordes
    for (int i = 0; i < 4; i++) r->m[i] = s->m[i].k == LK_VAL ? lv(&s->m[i], cbw) : 0;
    float pt = lv(&s->p[0], cbw), pr = lv(&s->p[1], cbw), pb = lv(&s->p[2], cbw), pl = lv(&s->p[3], cbw);
    if (pt < 0) pt = 0;
    if (pr < 0) pr = 0;
    if (pb < 0) pb = 0;
    if (pl < 0) pl = 0;
    float bt = bw(s, 0), br = bw(s, 1), bb = bw(s, 2), bl = bw(s, 3);
    float ph = pl + pr + bl + br, pv = pt + pb + bt + bb;
    // ancho del contenido
    float cw;
    int repl = is_replaced(n);
    float rcw = 0, rch = 0;
    if (repl) replaced_size(n, cbw, cbh, &rcw, &rch);
    if (fw >= 0) cw = fw - ph;
    else if (s->width.k == LK_VAL && !(s->width.pct > 0 && cbw <= 0)) cw = lv(&s->width, cbw) - (s->boxsz ? ph : 0);
    else if (repl) cw = rcw;
    else if (shrink || s->display == D_TABLE || s->display == D_INLINE_TABLE || s->width.k == LK_FIT) {
        float mn, mx; intrinsic(n, &mn, &mx);
        float av = cbw - r->m[1] - r->m[3];
        float w = mx < av ? mx : (mn > av ? mn : av);
        if (s->display == D_TABLE && s->width.k != LK_VAL) w = mx < av ? mx : av;
        cw = w - ph - r->m[1] - r->m[3] + (s->m[1].k == LK_VAL ? lv(&s->m[1], 0) : 0) + (s->m[3].k == LK_VAL ? lv(&s->m[3], 0) : 0);
        cw = w - ph;
    }
    else cw = cbw - r->m[1] - r->m[3] - ph;
    if (fw < 0) {
        if (s->maxw.k == LK_VAL && !(s->maxw.pct > 0 && cbw <= 0)) { float mx = lv(&s->maxw, cbw) - (s->boxsz ? ph : 0); if (cw > mx) { if (repl && s->height.k != LK_VAL && rcw > 0) rch = rch * mx / rcw; cw = mx; } }
        if (s->minw.k == LK_VAL && !(s->minw.pct > 0 && cbw <= 0)) { float mn = lv(&s->minw, cbw) - (s->boxsz ? ph : 0); if (cw < mn) cw = mn; }
    }
    if (cw < 0) cw = 0;
    // márgenes automáticos: centrar
    if (fw < 0 && !shrink && is_blocklvl(s) && s->flt == 0 && !out_of_flow(s)) {
        float free = cbw - cw - ph - (s->m[1].k == LK_VAL ? r->m[1] : 0) - (s->m[3].k == LK_VAL ? r->m[3] : 0);
        if (s->m[1].k == LK_AUTO && s->m[3].k == LK_AUTO) { r->m[1] = r->m[3] = free > 0 ? free / 2 : 0; }
        else if (s->m[3].k == LK_AUTO) r->m[3] = free > 0 ? free : 0;
        else if (s->m[1].k == LK_AUTO) r->m[1] = free > 0 ? free : 0;
    }
    // altura definida
    float chd = -1;
    if (fh >= 0) chd = fh - pv;
    else if (s->height.k == LK_VAL && !(s->height.pct > 0 && cbh < 0)) chd = lv(&s->height, cbh) - (s->boxsz ? pv : 0);
    else if (s->aspect > 0 && !repl && s->height.k != LK_VAL) chd = (cw + ph) / s->aspect - (s->boxsz ? pv : 0);
    if (n == R.html && chd < 0) chd = -1;
    float cx = bl + pl, cy = bt + pt;
    float ch = 0, lb = -1;
    r->w = cw + ph;
    if (repl) ch = rch;
    else if (s->display == D_FLEX || s->display == D_INLINE_FLEX) {
        g_flex_minmain = -1;                                  // columna sin alto pero con min-height: los hijos crecen hasta ahí
        if (chd < 0 && s->minh.k == LK_VAL && !(s->minh.pct > 0 && cbh < 0)) g_flex_minmain = lv(&s->minh, cbh) - (s->boxsz ? pv : 0);
        ch = flex_layout(n, cx, cy, cw, chd, &lb);
    }
    else if (s->display == D_GRID || s->display == D_INLINE_GRID) ch = grid_layout(n, cx, cy, cw, chd);
    else if ((s->display == D_TABLE || s->display == D_INLINE_TABLE) && !table_has_rows(n)) {
        ch = block_flow(n, cx, cy, cw, chd, &lb);          // tabla sin filas (display:table en un div): como un bloque
    }
    else if (s->display == D_TABLE || s->display == D_INLINE_TABLE) {
        float th = table_layout(n, cx, cy, cw, s->width.k == LK_VAL ? cw : -1, chd);
        float tw = 0; for (int c = r->first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && S(c)->display == D_TABLE_ROW && R.n[c].w > tw) tw = R.n[c].w;
        for (int c = r->first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && S(c)->display == D_TABLE_GROUP && R.n[c].w > tw) tw = R.n[c].w;
        if (s->width.k != LK_VAL && tw > 0) { cw = tw; r->w = cw + ph; }
        // título (caption) encima
        ch = th;
        for (int c = r->first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && S(c)->display == D_TABLE_CAPTION) {
            layout_node(c, cw, -1, -1, -1, 0); R.n[c].x = cx; R.n[c].y = cy;
            float dh = R.n[c].h;
            for (int k = r->first; k >= 0; k = R.n[k].next) if (k != c && R.n[k].type == N_ELEM) R.n[k].y += dh;
            ch += dh;
        }
    }
    else {
        ch = block_flow(n, cx, cy, cw, chd, &lb);
        if (r->tag == T_BUTTON && chd > ch + 0.5f) {                  // los botones centran su contenido en vertical (como Chrome)
            float dy = (chd - ch) / 2;
            for (int k = r->first; k >= 0; k = R.n[k].next) if (R.n[k].type == N_ELEM && !out_of_flow(S(k))) R.n[k].y += dy;
            for (int f = r->ffirst; f >= 0; f = R.fr[f].next) R.fr[f].y += dy;
            if (lb >= 0) lb += dy;
        }
    }
    if (chd >= 0) ch = chd;
    if (s->minh.k == LK_VAL && !(s->minh.pct > 0 && cbh < 0)) { float mn = lv(&s->minh, cbh) - (s->boxsz ? pv : 0); if (ch < mn) ch = mn; }
    if (s->maxh.k == LK_VAL && !(s->maxh.pct > 0 && cbh < 0) && fh < 0) { float mx = lv(&s->maxh, cbh) - (s->boxsz ? pv : 0); if (ch > mx) ch = mx; }
    if (ch < 0) ch = 0;
    r->h = ch + pv;
    if (lb >= 0) r->base = lb;
    if (s->ovf && n != R.html && n != R.root) r->flags |= NF_CLIP; else r->flags &= (u16)~NF_CLIP;   // el overflow de <html> es el de la ventana
    // los absolutos que dependen de este elemento
    if (s->position != P_STATIC || n == R.html || s->tx != 0 || s->txp != 0 || s->ty != 0 || s->typ != 0) place_abs(n);
    depth_guard--;
}
// Desplazamientos: position: relative / sticky y translate()
static void offsets(int n, float pw, float ph) {
    struct rnode *r = &R.n[n];
    if (r->type != N_ELEM) return;
    const struct cstyle *s = S(n);
    if (s->display == D_NONE) return;
    if (s->position == P_RELATIVE || s->position == P_STICKY) {
        if (s->pos[3].k == LK_VAL) r->x += lv(&s->pos[3], pw); else if (s->pos[1].k == LK_VAL) r->x -= lv(&s->pos[1], pw);
        if (s->position == P_RELATIVE) { if (s->pos[0].k == LK_VAL) r->y += lv(&s->pos[0], ph); else if (s->pos[2].k == LK_VAL) r->y -= lv(&s->pos[2], ph); }
    }
    if (s->tx || s->txp || s->ty || s->typ) { r->x += s->tx + s->txp * r->w / 100; r->y += s->ty + s->typ * r->h / 100; }
    for (int c = r->first; c >= 0; c = R.n[c].next) offsets(c, r->w, r->h);
}
static void reset_nodes(void) { for (int i = 0; i < R.nn; i++) { R.n[i].mn = R.n[i].mx = -1; R.n[i].x = R.n[i].y = R.n[i].w = R.n[i].h = 0; R.n[i].flags &= (u16)~NF_FIXED; R.n[i].ffirst = R.n[i].flast = -1; } }
// Lo más bajo que llega el contenido: con html y body a height:100% (Moodle, muchos temas de Bootstrap) el
// contenido se sale de <html>, y la página igualmente se desplaza hasta el final, como en los navegadores
static float max_bottom(int n, float ay, int d) {
    struct rnode *r = &R.n[n]; float y = ay + r->y, b = r->h > 0 ? y + r->h : y;
    if ((r->flags & NF_CLIP) || (r->flags & NF_HIDDEN) || d > 200) return b;
    for (int c = r->first; c >= 0; c = R.n[c].next) if (!(R.n[c].flags & NF_FIXED) && R.n[c].type == N_ELEM) { float cb = max_bottom(c, y, d + 1); if (cb > b) b = cb; }
    return b;
}
void rl_layout(float vw, float vh) {
    R.vw = vw; R.vh = vh; R.nfr = 0; nabs = 0; nli = 0; nfl = 0; FL = 0; depth_guard = 0;
    reset_nodes();
    layout_node(R.html, vw, vh, vw, -1, 0);
    R.n[R.html].x = R.n[R.html].m[3]; R.n[R.html].y = R.n[R.html].m[0];
    float h = R.n[R.html].h + R.n[R.html].m[0] + R.n[R.html].m[2];
    // ¿queda algún absoluto sin colocar?
    for (int i = 0; i < nabs; i++) if (ABS[i].cb >= 0) { ABS[i].cb = R.html; }
    place_abs(R.html);
    offsets(R.html, vw, vh);
    // alto de la página: lo más bajo que se dibuja
    { float mb = max_bottom(R.html, 0, 0); if (mb > h && mb < h + 200000) h = mb; }
    R.page_h = h < vh ? vh : h;
    R.page_w = vw;
}
