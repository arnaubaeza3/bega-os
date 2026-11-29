// Bega OS — Notas: notas rápidas que se guardan solas en ~/Notas (una por archivo).
// Creado por Arnau.
#include "ui.h"
#include "fs.h"

#define NB 6000
#define NMAX 40
struct notes {
    int ids[NMAX], n, sel;          // nodos de ~/Notas (más recientes primero)
    char b[NB]; int len, cur;       // texto de la nota abierta
    int dirty, scroll, confirm;
    char q[40]; int qlen, searching;
};
static int inr(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }
static int notes_dir(void) {
    int e, d = fs_lookup(fs_home(), "Notas");
    if (d < 0) d = fs_create(fs_home(), "Notas", 1, &e);
    return d;
}
static int has_q(const struct fnode *f, const char *q) {   // búsqueda sin distinguir mayúsculas
    if (!q[0]) return 1;
    for (int i = 0; i < f->size; i++) {
        int k = 0; while (q[k] && i + k < f->size) { char a = f->data[i + k], b = q[k]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) break; k++; }
        if (!q[k]) return 1;
    }
    return 0;
}
static void reload(struct notes *g) {
    int d = notes_dir(); if (d < 0) { g->n = 0; return; }
    int all[NMAX]; int k = fs_children(d, all, NMAX); g->n = 0;
    for (int i = 0; i < k; i++) if (!fs_node(all[i])->dir && has_q(fs_node(all[i]), g->q)) g->ids[g->n++] = all[i];
    for (int i = 1; i < g->n; i++) { int v = g->ids[i], j = i - 1; while (j >= 0 && fs_node(g->ids[j])->mtime < fs_node(v)->mtime) { g->ids[j + 1] = g->ids[j]; j--; } g->ids[j + 1] = v; }
}
static void save(struct notes *g) {
    if (!g->dirty || g->sel < 0) return;
    fs_write(g->sel, g->b, g->len, 0); fs_mark_dirty(); g->dirty = 0;
}
static void open_note(struct notes *g, int node) {
    save(g); g->sel = node; g->len = 0; g->cur = 0; g->scroll = 0; g->confirm = 0;
    if (node >= 0) { struct fnode *f = fs_node(node); int n = f->size < NB - 1 ? f->size : NB - 1; for (int i = 0; i < n; i++) g->b[i] = f->data[i]; g->len = n; g->cur = n; }
    g->b[g->len] = 0;
}
static void new_note(struct notes *g) {
    int d = notes_dir(); if (d < 0) return;
    char nm[32], t[16];
    for (int i = 1; i < 1000; i++) { ustrcpy(nm, "nota-", 32); ustrcat(nm, itoa_u(t, (u64)i), 32); ustrcat(nm, ".txt", 32); if (fs_lookup(d, nm) < 0) break; }
    int e, f = fs_create(d, nm, 0, &e); if (f < 0) return;
    g->q[0] = 0; g->qlen = 0; g->searching = 0;
    open_note(g, f); reload(g);
}
void notes_open(struct win *w) {
    struct notes *g = w->state;
    if (!g) { g = w->state = ui_alloc(sizeof(struct notes)); g->sel = -1; }
    reload(g);
    if (g->sel < 0 || fs_node(g->sel)->used == 0) { if (g->n) open_note(g, g->ids[0]); else new_note(g); }
}
static void title_of(int node, char *out, int max) {
    struct fnode *f = fs_node(node); int k = 0;
    for (int i = 0; i < f->size && f->data[i] != '\n' && k < max - 1; i++) out[k++] = f->data[i];
    out[k] = 0; if (!k) ustrcpy(out, "Nota vacía", max);
}
#define LW 250
void notes_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct notes *g = w->state; if (!g) return;
    fill(s, x, y, ww, hh, C_PANEL);
    // lista
    rrect(s, x + 12, y + 12, LW - 12, hh - 24, 14, C_PANEL2, 255);
    rrect(s, x + 24, y + 24, 110, 32, 12, C_TXT, 255); text_c(s, &F16, x + 79, y + 31, "+ Nueva", C_BG);
    rrect(s, x + 142, y + 24, LW - 154, 32, 12, g->searching ? C_HOVER : C_PANEL, 255);
    text(s, &F16, x + 152, y + 31, g->qlen ? g->q : "Buscar", g->qlen ? C_TXT : C_TXT3);
    for (int i = 0; i < g->n && i < 12; i++) {
        int ry = y + 68 + i * 50; char t[64]; title_of(g->ids[i], t, 26);
        if (g->ids[i] == g->sel) rrect(s, x + 20, ry, LW - 28, 46, 10, C_HOVER, 255);
        text(s, &B16, x + 32, ry + 6, t, C_TXT);
        struct fnode *f = fs_node(g->ids[i]); char sz[32], n[16]; ustrcpy(sz, itoa_u(n, (u64)f->size), 32); ustrcat(sz, " letras", 32);
        text(s, &F16, x + 32, ry + 26, sz, C_TXT3);
    }
    if (!g->n) text(s, &F16, x + 28, y + 74, g->qlen ? "Ninguna nota con eso." : "Aún no hay notas.", C_TXT3);
    // nota abierta
    int ex = x + LW + 16, ew = ww - LW - 32, ey = y + 16;
    if (g->sel < 0) { text(s, &F16, ex, ey + 10, "Crea una nota con «+ Nueva».", C_TXT3); return; }
    char nm[64]; fs_path(g->sel, nm, 64);
    text(s, &F16, ex, ey + 4, nm, C_TXT3);
    if (g->confirm) { rrect(s, x + ww - 260, ey, 244, 30, 12, 0xC62828, 255); text_c(s, &F16, x + ww - 138, ey + 6, "Pulsa otra vez para borrar", 0xFFFFFF); }
    else { rrect(s, x + ww - 110, ey, 94, 30, 12, C_PANEL2, 255); text_c(s, &F16, x + ww - 63, ey + 6, "Borrar", C_TXT); }
    // texto con ajuste de línea
    int lh = 24, ty = ey + 44, maxl = (hh - 70) / lh, line = 0, cx = ex, cy = -1, cyy = 0;
    int i = 0, first = 1;
    while (i <= g->len) {
        int st = i, last_sp = -1, wd = 0; char tmp[512]; int tk = 0;
        while (i < g->len && g->b[i] != '\n' && tk < 500) {
            int bl = 1; while (i + bl < g->len && (g->b[i + bl] & 0xC0) == 0x80) bl++;
            char ch[5]; for (int q = 0; q < bl; q++) ch[q] = g->b[i + q]; ch[bl] = 0;
            int cw = text_w(first ? &B24 : &F16, ch);
            if (wd + cw > ew && tk) { if (last_sp > st) { tk -= i - last_sp; i = last_sp; } break; }
            if (g->b[i] == ' ') last_sp = i + 1;
            for (int q = 0; q < bl; q++) tmp[tk++] = g->b[i + q];
            wd += cw; i += bl;
        }
        tmp[tk] = 0;
        int vis = line - g->scroll;
        const struct font *f = first ? &B24 : &F16;
        if (vis >= 0 && vis < maxl) {
            text(s, f, ex, ty + vis * lh + (first ? 0 : 4), tmp, C_TXT);
            if (g->cur >= st && g->cur <= st + tk && cy < 0) { char pre[512]; int pk = g->cur - st; for (int q = 0; q < pk; q++) pre[q] = tmp[q]; pre[pk] = 0; cx = ex + text_w(f, pre); cy = ty + vis * lh; cyy = vis; }
        } else if (g->cur >= st && g->cur <= st + tk && cy < 0) cyy = vis;
        line++;
        if (i < g->len && g->b[i] == '\n') { i++; first = 0; if (i == g->len) { vis = line - g->scroll; if (g->cur == g->len && vis >= 0 && vis < maxl) { cx = ex; cy = ty + vis * lh; } else if (g->cur == g->len) cyy = vis; line++; break; } }
        else if (i >= g->len) break;
    }
    if (cy >= 0 && w->open) fill(s, cx, cy + 2, 2, 22, C_TXT);
    if (cy < 0 && (cyy < 0 || cyy >= maxl)) { g->scroll += cyy < 0 ? cyy : cyy - maxl + 1; if (g->scroll < 0) g->scroll = 0; damage_win(w); }
    if (!g->len) text(s, &B24, ex + 4, ty, "Escribe aquí…", C_TXT3);
}
static void ins(struct notes *g, const char *t, int n) {
    if (g->len + n >= NB - 1) return;
    for (int i = g->len - 1; i >= g->cur; i--) g->b[i + n] = g->b[i];
    for (int i = 0; i < n; i++) g->b[g->cur + i] = t[i];
    g->len += n; g->cur += n; g->b[g->len] = 0; g->dirty = 1;
}
static int line_start(struct notes *g, int p) { while (p > 0 && g->b[p - 1] != '\n') p--; return p; }
static int line_end(struct notes *g, int p) { while (p < g->len && g->b[p] != '\n') p++; return p; }
void notes_key(struct win *w, int cp, int code) {
    struct notes *g = w->state; if (!g) return;
    if (g->searching) {
        if (code == K_ESC || code == K_ENTER) g->searching = 0;
        else if (code == K_BACKSPACE) utf8_backspace(g->q, &g->qlen);
        else if (cp >= 32) utf8_put(g->q, &g->qlen, 38, cp);
        reload(g); damage_win(w); return;
    }
    if (g->sel < 0) return;
    g->confirm = 0;
    if (code == K_LEFT) { if (g->cur > 0) { g->cur--; while (g->cur > 0 && (g->b[g->cur] & 0xC0) == 0x80) g->cur--; } }
    else if (code == K_RIGHT) { if (g->cur < g->len) { g->cur++; while (g->cur < g->len && (g->b[g->cur] & 0xC0) == 0x80) g->cur++; } }
    else if (code == K_UP || code == K_DOWN) {
        int ls = line_start(g, g->cur), col = g->cur - ls;
        if (code == K_UP) { if (!ls) g->cur = 0; else { int ps = line_start(g, ls - 1); g->cur = ps + col < ls - 1 ? ps + col : ls - 1; } }
        else { int le = line_end(g, g->cur); if (le >= g->len) g->cur = g->len; else { int ns = le + 1, ne = line_end(g, ns); g->cur = ns + col < ne ? ns + col : ne; } }
        while (g->cur > 0 && g->cur < g->len && (g->b[g->cur] & 0xC0) == 0x80) g->cur--;
    }
    else if (code == 102) g->cur = line_start(g, g->cur);
    else if (code == 107) g->cur = line_end(g, g->cur);
    else if (code == K_BACKSPACE) {
        if (g->cur > 0) { int p = g->cur - 1; while (p > 0 && (g->b[p] & 0xC0) == 0x80) p--; int n = g->cur - p; for (int i = p; i + n <= g->len; i++) g->b[i] = g->b[i + n]; g->len -= n; g->cur = p; g->dirty = 1; }
    }
    else if (code == 111) {
        if (g->cur < g->len) { int n = 1; while (g->cur + n < g->len && (g->b[g->cur + n] & 0xC0) == 0x80) n++; for (int i = g->cur; i + n <= g->len; i++) g->b[i] = g->b[i + n]; g->len -= n; g->dirty = 1; }
    }
    else if (code == K_ENTER) ins(g, "\n", 1);
    else if (code == K_TAB) ins(g, "    ", 4);
    else if (cp >= 32) { char t[5]; int n = 0; utf8_put(t, &n, 5, cp); ins(g, t, n); }
    else return;
    if (g->dirty) { save(g); reload(g); }
    damage_win(w);
}
void notes_click(struct win *w, int x, int y) {
    struct notes *g = w->state; if (!g) return;
    int ww = w->w - 2;
    if (inr(x, y, 24, 24, 110, 32)) { new_note(g); damage_win(w); return; }
    if (inr(x, y, 142, 24, LW - 154, 32)) { g->searching = 1; damage_win(w); return; }
    g->searching = 0;
    if (x < LW && y >= 68) { int i = (y - 68) / 50; if (i < g->n && i < 12) open_note(g, g->ids[i]); damage_win(w); return; }
    if (g->sel >= 0 && y >= 16 && y < 46 && x >= ww - 260) {
        if (!g->confirm) { g->confirm = 1; damage_win(w); return; }
        g->dirty = 0; fs_remove(g->sel, 0); fs_mark_dirty(); g->sel = -1; g->confirm = 0;
        reload(g); if (g->n) open_note(g, g->ids[0]); else new_note(g);
        notify("Notas", "Nota borrada"); damage_win(w); return;
    }
    if (x > LW && g->sel >= 0) { g->cur = g->len; damage_win(w); }       // clic en el texto: al final
}
void notes_scroll(struct win *w, int d) { struct notes *g = w->state; if (!g) return; g->scroll += d > 0 ? -2 : 2; if (g->scroll < 0) g->scroll = 0; damage_win(w); }
int notes_copy(void *st, char *out, int max) {                    // Ctrl+C: copia la nota entera
    struct notes *g = st; if (!g || g->sel < 0) return 0;
    int n = g->len < max - 1 ? g->len : max - 1; for (int i = 0; i < n; i++) out[i] = g->b[i]; out[n] = 0; return n;
}

// Desde el menú del escritorio (clic derecho ▸ Nueva nota)
void notes_new_ext(struct win *w) { struct notes *g = w->state; if (!g) return; if (g->sel < 0 || g->len) new_note(g); damage_win(w); }
