// Bega OS — Fotos: todas las imágenes de tu carpeta en una cuadrícula, y una a una a pantalla grande.
// Creado por Arnau.
#include "ui.h"
#include "fs.h"

#define NP 64          // fotos como mucho
#define TS 150         // miniatura cuadrada (px)
int  bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);
void bimg_free(void *p);
void ui_wallpaper_image(int node);
void files_reveal(int node);

struct photos {
    int nodes[NP], n;
    u32 *th; signed char ok[NP];     // miniaturas (NP × TS × TS) y su estado: 0 sin hacer, 1 lista, -1 no se puede leer
    int view, scroll;                // view: -1 cuadrícula; si no, la foto que se ve en grande
    unsigned *pv; int pv_w, pv_h, pv_node;
    int slide, slide_t; char msg[80];
};
static int inr(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }
static int is_img(const struct fnode *n) {
    if (!n || n->dir || n->size < 8 || !n->data) return 0;
    const u8 *d = (const u8 *)n->data;
    return (d[0] == 0x89 && d[1] == 'P') || (d[0] == 0xFF && d[1] == 0xD8) || (d[0] == 'G' && d[1] == 'I' && d[2] == 'F') || (d[0] == 'B' && d[1] == 'M');
}
static void scan(struct photos *p, int dir, int depth) {
    int k[160]; int n = fs_children(dir, k, 160);
    for (int i = 0; i < n && p->n < NP; i++) { struct fnode *f = fs_node(k[i]); if (!f || f->name[0] == '.') continue;   // .fondo y demás ocultos, no
        if (f->dir) { if (depth < 4 && !(depth == 0 && !ustrcmp_(f->name, "Papelera"))) scan(p, k[i], depth + 1); }
        else if (is_img(f)) p->nodes[p->n++] = k[i]; }
}
static void rescan(struct photos *p) {
    int old[NP], on = p->n; signed char ook[NP]; for (int i = 0; i < on; i++) { old[i] = p->nodes[i]; ook[i] = p->ok[i]; }
    p->n = 0; scan(p, fs_home(), 0);
    for (int i = 1; i < p->n; i++) { int v = p->nodes[i], j = i - 1;              // las más nuevas primero
        while (j >= 0 && fs_node(p->nodes[j])->mtime < fs_node(v)->mtime) { p->nodes[j + 1] = p->nodes[j]; j--; } p->nodes[j + 1] = v; }
    int same = on == p->n; for (int i = 0; same && i < on; i++) if (old[i] != p->nodes[i]) same = 0;
    for (int i = 0; i < p->n; i++) p->ok[i] = same ? ook[i] : 0;          // si algo cambió, las miniaturas se rehacen
    if (p->view >= p->n) p->view = -1;
}
static struct photos *P;
void photos_open(struct win *w) {
    struct photos *p = w->state;
    if (!p) { p = w->state = ui_alloc(sizeof(struct photos)); p->th = ui_alloc((u64)NP * TS * TS * 4); p->view = -1; p->pv_node = -1; }
    P = p; rescan(p);
}
// Una miniatura: la imagen recortada al cuadrado («cubrir») y reducida a TS × TS
static void make_thumb(struct photos *p, int i) {
    struct fnode *f = fs_node(p->nodes[i]); int w, h, a; unsigned *px;
    if (!f || !f->data || bimg_decode((const unsigned char *)f->data, f->size, &w, &h, &a, &px) || w <= 0 || h <= 0) { p->ok[i] = -1; return; }
    int side = w < h ? w : h, ox = (w - side) / 2, oy = (h - side) / 2;
    u32 *t = p->th + (long)i * TS * TS;
    for (int y = 0; y < TS; y++) { const unsigned *row = px + (long)(oy + (long)y * side / TS) * w + ox;
        for (int x = 0; x < TS; x++) t[y * TS + x] = row[(long)x * side / TS] & 0xFFFFFF; }
    bimg_free(px); p->ok[i] = 1;
}
static void load_big(struct photos *p) {
    int node = p->nodes[p->view]; if (p->pv_node == node && p->pv) return;
    if (p->pv) bimg_free(p->pv); p->pv = 0; p->pv_node = node;
    struct fnode *f = fs_node(node); int a;
    if (!f || !f->data || bimg_decode((const unsigned char *)f->data, f->size, &p->pv_w, &p->pv_h, &a, &p->pv)) p->pv = 0;
}
void photos_open_node(int node) {                       // desde Archivos o el Visor: esa foto, en grande
    extern void win_open(int a);
    win_open(APP_PHOTOS); struct photos *p = P; if (!p) return;
    int i = 0; while (i < p->n && p->nodes[i] != node) i++;
    if (i == p->n) { if (p->n >= NP) return; p->nodes[p->n] = node; p->ok[p->n] = 0; p->n++; }
    p->view = i; load_big(p);
}
static int cols_of(int ww) { int c = (ww - 40 + 10) / (TS + 10); return c < 1 ? 1 : c; }
static void blit_fit(Surf *s, const unsigned *px, int iw, int ih, int x, int y, int aw, int ah) {
    if (aw < 4 || ah < 4 || iw <= 0 || ih <= 0) return;
    int tw = aw, th = (int)((long)ih * aw / iw); if (th > ah) { th = ah; tw = (int)((long)iw * ah / ih); }
    if (tw > iw && th > ih) { tw = iw; th = ih; }                  // las pequeñas, a su tamaño
    int ox = x + (aw - tw) / 2, oy = y + (ah - th) / 2;
    for (int yy = oy > s->cy0 ? oy : s->cy0; yy < oy + th && yy < s->cy1; yy++) {
        const unsigned *src = px + (long)((yy - oy) * (long)ih / th) * iw; u32 *dst = s->px + (long)yy * s->stride;
        for (int xx = ox > s->cx0 ? ox : s->cx0; xx < ox + tw && xx < s->cx1; xx++) dst[xx] = src[(long)(xx - ox) * iw / tw] & 0xFFFFFF;
    }
}
static void pill(Surf *s, int x, int y, int w, const char *t, int on) {
    rrect(s, x, y, w, 32, 16, on ? C_TXT : C_PANEL2, 255); text_c(s, &F16, x + w / 2, y + 7, t, on ? C_BG : C_TXT);
}
void photos_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct photos *p = w->state; if (!p) return;
    if (p->view >= 0) {                                             // una foto en grande
        fill(s, x, y, ww, hh, 0x0B0B0D);
        load_big(p);
        if (p->pv) blit_fit(s, p->pv, p->pv_w, p->pv_h, x + 20, y + 60, ww - 40, hh - 120);
        else text_c(s, &F16, x + ww / 2, y + hh / 2, "No se puede abrir esta imagen.", C_TXT3);
        pill(s, x + 16, y + 14, 96, "< Todas", 0);
        struct fnode *f = fs_node(p->nodes[p->view]);
        char t[96], z[16]; ustrcpy(t, f ? f->name : "", 96); text_c(s, &B16, x + ww / 2, y + 20, t, C_TXT);
        ustrcpy(t, itoa_u(z, (u64)(p->view + 1)), 96); ustrcat(t, " de ", 96); ustrcat(t, itoa_u(z, (u64)p->n), 96);
        if (p->pv) { ustrcat(t, "  ·  ", 96); ustrcat(t, itoa_u(z, (u64)p->pv_w), 96); ustrcat(t, " × ", 96); ustrcat(t, itoa_u(z, (u64)p->pv_h), 96); }
        text(s, &F16, x + ww - 20 - text_w(&F16, t), y + 20, t, C_TXT3);
        int by = y + hh - 46, bx = x + ww / 2 - 280;
        pill(s, bx, by, 40, "<", 0); pill(s, bx + 50, by, 160, "Usar como fondo", 0); pill(s, bx + 220, by, 150, "Ver en Archivos", 0);
        pill(s, bx + 380, by, 130, p->slide ? "Parar pase" : "Pase de fotos", p->slide); pill(s, bx + 520, by, 40, ">", 0);
        if (p->msg[0]) text_c(s, &F16, x + ww / 2, by - 26, p->msg, C_TXT2);
        return;
    }
    fill(s, x, y, ww, hh, C_PANEL);
    char t[64], z[16]; text(s, &B24, x + 20, y + 16, "Fotos", C_TXT);
    ustrcpy(t, itoa_u(z, (u64)p->n), 64); ustrcat(t, p->n == 1 ? " imagen" : " imágenes", 64);
    text(s, &F16, x + 24 + text_w(&B24, "Fotos") + 10, y + 24, t, C_TXT3);
    if (!p->n) {
        text_c(s, &B16, x + ww / 2, y + hh / 2 - 30, "Aún no hay fotos", C_TXT);
        text_c(s, &F16, x + ww / 2, y + hh / 2, "Haz una captura con Ctrl+Mayús+A o guarda imágenes desde Bega Web.", C_TXT3);
        text_c(s, &F16, x + ww / 2, y + hh / 2 + 22, "Aquí salen todas las de tu carpeta personal.", C_TXT3);
        return;
    }
    int cols = cols_of(ww), gx = x + (ww - (cols * (TS + 10) - 10)) / 2, gy = y + 60 - p->scroll, made = 0, pending = 0;
    for (int i = 0; i < p->n; i++) {
        int cx = gx + (i % cols) * (TS + 10), cy = gy + (i / cols) * (TS + 10);
        if (cy + TS < y + 56 || cy > y + hh) continue;
        if (!p->ok[i]) { if (made < 2) { make_thumb(p, i); made++; } else pending = 1; }
        if (p->ok[i] == 1) {
            u32 *th = p->th + (long)i * TS * TS;
            for (int yy = cy > s->cy0 ? cy : s->cy0, y1 = y + 56 > s->cy0 ? y + 56 : s->cy0; yy < cy + TS && yy < s->cy1; yy++) { if (yy < y1) continue;
                u32 *dst = s->px + (long)yy * s->stride; const u32 *src = th + (yy - cy) * TS;
                for (int xx = cx > s->cx0 ? cx : s->cx0; xx < cx + TS && xx < s->cx1; xx++) dst[xx] = src[xx - cx]; }
            if (cy >= y + 56) round_corners(s, cx, cy, TS, TS, 10, C_PANEL);
        } else { rrect(s, cx, cy, TS, TS, 10, C_PANEL2, 255); text_c(s, &F16, cx + TS / 2, cy + TS / 2 - 9, p->ok[i] < 0 ? "?" : "...", C_TXT3); }
    }
    if (pending) damage_win(w);                                     // quedan miniaturas: se siguen haciendo en el próximo fotograma
}
static void go(struct photos *p, int d) { if (!p->n) return; p->view = (p->view + d + p->n) % p->n; p->msg[0] = 0; }
void photos_key(struct win *w, int cp, int code) {
    struct photos *p = w->state; if (!p) return;
    if (p->view >= 0) {
        if (code == K_ESC || code == K_BACKSPACE) { p->view = -1; p->slide = 0; }
        else if (code == K_LEFT) go(p, -1);
        else if (code == K_RIGHT || cp == ' ') go(p, 1);
        else if (cp == 'p' || cp == 'P') { p->slide = !p->slide; p->slide_t = 0; }
    } else if (code == K_ENTER && p->n) p->view = 0;
    else if (cp == 'r' || cp == 'R') rescan(p);
    damage_win(w);
}
void photos_click(struct win *w, int x, int y) {
    struct photos *p = w->state; if (!p) return;
    int ww = w->w - 2, hh = w->h - 45;
    if (p->view >= 0) {
        int by = hh - 46, bx = ww / 2 - 280;
        if (inr(x, y, 16, 14, 96, 32)) { p->view = -1; p->slide = 0; }
        else if (inr(x, y, bx, by, 40, 32)) go(p, -1);
        else if (inr(x, y, bx + 520, by, 40, 32)) go(p, 1);
        else if (inr(x, y, bx + 50, by, 160, 32)) { ui_wallpaper_image(p->nodes[p->view]); ustrcpy(p->msg, "Puesta como fondo de pantalla.", 80); }
        else if (inr(x, y, bx + 220, by, 150, 32)) { extern void win_open(int); int nd = p->nodes[p->view]; win_open(APP_FILES); files_reveal(nd); }
        else if (inr(x, y, bx + 380, by, 130, 32)) { p->slide = !p->slide; p->slide_t = 0; }
        else if (y > 50 && y < by - 10) go(p, x < ww / 3 ? -1 : x > ww * 2 / 3 ? 1 : 0);   // tocar los lados: anterior / siguiente
        damage_win(w); return;
    }
    int cols = cols_of(ww), gx = (ww - (cols * (TS + 10) - 10)) / 2;
    if (y < 56 || x < gx) return;
    int c = (x - gx) / (TS + 10), r = (y - 60 + p->scroll) / (TS + 10);
    if (c >= cols || (x - gx) % (TS + 10) >= TS) return;
    int i = r * cols + c; if (i >= 0 && i < p->n) { p->view = i; p->msg[0] = 0; damage_win(w); }
}
void photos_scroll(struct win *w, int d) {
    struct photos *p = w->state; if (!p || p->view >= 0) return;
    int cols = cols_of(w->w - 2), rows = (p->n + cols - 1) / cols, maxs = rows * (TS + 10) + 70 - (w->h - 45);
    p->scroll -= d * 40; if (p->scroll > maxs) p->scroll = maxs; if (p->scroll < 0) p->scroll = 0;
    damage_win(w);
}
void photos_tick(struct win *w) {
    struct photos *p = w->state; if (!p || !p->slide || p->view < 0) return;
    if (++p->slide_t >= 4) { p->slide_t = 0; go(p, 1); damage_win(w); }   // una foto cada 4 segundos
}
