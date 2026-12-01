// Bega OS — más apps: Archivos, Ajustes, Calculadora y Reloj. Creado por Arnau.
#include "ui.h"
#include "fs.h"
#define H_NET H_NET_

static int inr(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }
static void button(Surf *s, int x, int y, int w, int h, const char *t, int on) {
    rrect(s, x, y, w, h, h / 2 < 12 ? h / 2 : 12, on ? C_TXT : C_PANEL2, 255);
    text_c(s, &F16, x + w / 2, y + (h - 18) / 2, t, on ? C_BG : C_TXT);
}

// =================== Archivos ===================
struct files { int dir, sel, scroll, kids[160], nk, sort; int pv_node, pv_size, pv_w, pv_h; unsigned *pv; int edit, nl, confirm; char nm[64], msg[96]; int showhid; };
int  bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);
void bimg_free(void *p);
static int is_text_node(const struct fnode *n) {             // ¿se puede enseñar como texto?
    if (!n || !n->data) return 1; int lim = n->size < 2048 ? n->size : 2048, bad = 0;
    for (int i = 0; i < lim; i++) { u8 c = (u8)n->data[i]; if (c == 0 || c < 9 || (c > 13 && c < 32 && c != 27)) bad++; }
    return bad * 50 <= lim;
}
static int is_image(const struct fnode *n) {
    if (!n || n->dir || n->size < 8 || !n->data) return 0;
    const u8 *d = (const u8 *)n->data;
    return (d[0] == 0x89 && d[1] == 'P') || (d[0] == 0xFF && d[1] == 0xD8) || (d[0] == 'G' && d[1] == 'I' && d[2] == 'F') || (d[0] == 'B' && d[1] == 'M');
}
static struct win *FW;
void files_open(struct win *w) {
    int fresh = !w->state; FW = w;
    struct files *f = w->state ? w->state : (w->state = ui_alloc(sizeof(struct files)));
    fs_init(info.user);
    if (fresh) { f->dir = fs_home(); f->pv_node = -1; }
    if (!fs_node(f->dir) || !fs_node(f->dir)->dir) f->dir = fs_home();
    f->sel = -1; f->scroll = 0;
}
// Desde el lanzador: abrir Archivos con ese archivo seleccionado (y su vista previa)
void files_reveal(int node) {
    struct fnode *n = fs_node(node); if (!n) return;
    win_open(APP_FILES); if (!FW || !FW->state) return;
    struct files *f = FW->state; f->dir = n->dir ? node : n->parent; f->sel = n->dir ? -1 : node; f->scroll = 0;
    damage_win(FW);
}
static void folder_icon(Surf *s, int x, int y, int dir) {
    if (dir) { rrect(s, x, y + 3, 10, 5, 2, 0x8AB4F8, 255); rrect(s, x, y + 6, 22, 15, 3, 0x8AB4F8, 255); }
    else { rrect(s, x + 3, y, 16, 21, 3, C_TXT2, 255); fill(s, x + 6, y + 6, 10, 1, C_PANEL); fill(s, x + 6, y + 10, 10, 1, C_PANEL); fill(s, x + 6, y + 14, 7, 1, C_PANEL); }
}
#define FROW 34
#define FLIST_W 300
void files_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct files *f = w->state;
    if (!fs_node(f->dir)) f->dir = fs_home();
    fill(s, x, y, ww, hh, C_PANEL);
    // barra: subir + ruta
    fill(s, x, y, ww, 52, C_PANEL2); fill(s, x, y + 52, ww, 1, C_LINE);
    button(s, x + 12, y + 10, 82, 32, "Subir", 0);
    button(s, x + 100, y + 10, 92, 32, "Inicio", 0);
    static const char *SO[3] = { "Por nombre", "Por tamaño", "Recientes" };
    button(s, x + 198, y + 10, 108, 32, SO[f->sort], 0);
    int bx = x + ww - 12 - 3 * 112;                                     // a la derecha: nueva carpeta, renombrar, eliminar
    button(s, bx, y + 10, 104, 32, "Nueva carpeta", f->edit == 1);
    int in_trash = f->dir == fs_lookup(fs_home(), "Papelera");
    button(s, bx + 112, y + 10, 104, 32, in_trash ? "Restaurar" : "Renombrar", f->edit == 2);
    button(s, bx + 224, y + 10, 104, 32, f->confirm ? "¿Seguro?" : "Eliminar", f->confirm);
    if (f->edit) {                                                       // escribir el nombre
        rrect(s, x + 314, y + 10, bx - x - 326, 32, 10, C_BG, 255); rrect_line(s, x + 314, y + 10, bx - x - 326, 32, 10, C_TXT2, 255);
        text(s, &F16, x + 326, y + 17, f->nl ? f->nm : (f->edit == 1 ? "Nombre de la carpeta" : "Nuevo nombre"), f->nl ? C_TXT : C_TXT3);
        fill(s, x + 327 + (f->nl ? text_w(&F16, f->nm) : 0), y + 17, 1, 18, C_TXT);
    } else if (f->msg[0]) text(s, &F16, x + 316, y + 17, f->msg, C_TXT2);
    else { char p[200]; fs_path(f->dir, p, 200); while (ustrlen(p) > 4 && text_w(&F16, p) > bx - x - 330) { int k = 0; while (p[k + 1]) { p[k] = p[k + 1]; k++; } p[k] = 0; }
        text(s, &F16, x + 316, y + 17, p, C_TXT2); }
    // lista
    f->nk = fs_children(f->dir, f->kids, 160);
    if (!f->showhid) { int k = 0; for (int i = 0; i < f->nk; i++) { struct fnode *n = fs_node(f->kids[i]); if (n && n->name[0] != '.') f->kids[k++] = f->kids[i]; } f->nk = k; }   // los ocultos (.ajustes…), con Ctrl+H
    if (f->sort) for (int i = 1; i < f->nk; i++) {                  // orden: 1 tamaño, 2 más recientes (carpetas siempre primero)
        int v = f->kids[i], j = i - 1; struct fnode *b = fs_node(v);
        while (j >= 0) { struct fnode *a = fs_node(f->kids[j]);
            int before = a->dir != b->dir ? a->dir : f->sort == 1 ? a->size >= b->size : a->mtime >= b->mtime;
            if (before) break; f->kids[j + 1] = f->kids[j]; j--; }
        f->kids[j + 1] = v;
    }
    int ly = y + 60, lh = hh - 60, rows = lh / FROW;
    if (f->scroll > f->nk - rows) f->scroll = f->nk - rows; if (f->scroll < 0) f->scroll = 0;
    if (!f->nk) text(s, &F16, x + 20, ly + 10, "Carpeta vacía", C_TXT3);
    for (int i = f->scroll; i < f->nk && (i - f->scroll) < rows; i++) {
        struct fnode *n = fs_node(f->kids[i]); int ry = ly + (i - f->scroll) * FROW;
        if (f->kids[i] == f->sel) rrect(s, x + 8, ry, FLIST_W - 8, FROW - 2, 8, C_HOVER, 255);
        folder_icon(s, x + 18, ry + 5, n->dir);
        char nm[60]; ustrcpy(nm, n->name, 40); if (ustrlen(n->name) > 30) { nm[28] = 0; ustrcat(nm, "...", 60); }
        text(s, &F16, x + 52, ry + 7, nm, C_TXT);
        if (!n->dir) { char b[24], z[24]; u64 sz = (u64)n->size;                // tamaño legible: B, KB, MB
            if (sz < 1024) { ustrcpy(b, itoa_u(z, sz), 24); ustrcat(b, " B", 24); }
            else if (sz < 1048576) { ustrcpy(b, itoa_u(z, (sz + 512) / 1024), 24); ustrcat(b, " KB", 24); }
            else { ustrcpy(b, itoa_u(z, sz / 1048576), 24); ustrcat(b, ",", 24); ustrcat(b, itoa_u(z, sz % 1048576 * 10 / 1048576), 24); ustrcat(b, " MB", 24); }
            text(s, &F16, x + FLIST_W - 12 - text_w(&F16, b), ry + 7, b, C_TXT3); }
    }
    // vista previa
    int px = x + FLIST_W + 12, pw = ww - FLIST_W - 24;
    fill(s, x + FLIST_W + 4, ly, 1, lh - 8, C_LINE);
    struct fnode *sn = fs_node(f->sel);
    if (!sn) {
        int fi, di, by; fs_count(&fi, &di, &by);
        text(s, &B16, px, ly + 8, "Archivos de Bega", C_TXT);
        text(s, &F16, px, ly + 36, "Pulsa una carpeta dos veces para entrar y un archivo", C_TXT2);
        text(s, &F16, px, ly + 58, "para ver lo que tiene.", C_TXT2);
        char b[96], z[24]; ustrcpy(b, itoa_u(z, (u64)fi), 96); ustrcat(b, " archivos · ", 96); ustrcat(b, itoa_u(z, (u64)di), 96); ustrcat(b, " carpetas", 96);
        text(s, &F16, px, ly + 96, b, C_TXT3);
        char ds[120]; fs_disk_status(ds, 120); text(s, &F16, px, ly + 118, ds, C_TXT3);
        text(s, &F16, px, ly + 140, "En la Terminal: ls, cd, mkdir, eco hola > a.txt", C_TXT3);
        text(s, &F16, px, ly + 178, "Flechas para moverte, Intro para abrir.", C_TXT3);
        text(s, &F16, px, ly + 200, "Ctrl+C / Ctrl+X y Ctrl+V copian o mueven archivos.", C_TXT3);
        text(s, &F16, px, ly + 222, f->showhid ? "Ctrl+H esconde los archivos ocultos." : "Ctrl+H enseña los archivos ocultos (los que empiezan por punto).", C_TXT3);
        return;
    }
    text(s, &B16, px, ly + 8, sn->name, C_TXT);
    if (sn->dir) { int k[160]; int n = fs_children(f->sel, k, 160); char b[64], z[12]; ustrcpy(b, "Carpeta con ", 64); ustrcat(b, itoa_u(z, (u64)n), 64); ustrcat(b, n == 1 ? " elemento." : " elementos.", 64);
        text(s, &F16, px, ly + 36, b, C_TXT3); text(s, &F16, px, ly + 58, "Vuelve a pulsarla para entrar.", C_TXT3); return; }
    if (is_image(sn)) {                                              // Fotos: la imagen, encajada
        if (f->pv_node != f->sel || f->pv_size != sn->size) {
            if (f->pv) bimg_free(f->pv); f->pv = 0; int a; f->pv_node = f->sel; f->pv_size = sn->size;
            if (bimg_decode((const unsigned char *)sn->data, sn->size, &f->pv_w, &f->pv_h, &a, &f->pv)) f->pv = 0;
        }
        if (!f->pv) { text(s, &F16, px, ly + 40, "No se puede abrir esta imagen.", C_TXT3); return; }
        int aw = pw, ah = y + hh - 16 - (ly + 40); if (aw < 20 || ah < 20) return;
        int tw = aw, th = (int)((long)f->pv_h * aw / f->pv_w); if (th > ah) { th = ah; tw = (int)((long)f->pv_w * ah / f->pv_h); }
        int ox = px + (aw - tw) / 2, oy = ly + 40;
        for (int yy = oy > s->cy0 ? oy : s->cy0; yy < oy + th && yy < s->cy1; yy++) {
            const unsigned *src = f->pv + (long)((yy - oy) * f->pv_h / th) * f->pv_w; u32 *dst = s->px + (long)yy * s->stride;
            for (int xx = ox > s->cx0 ? ox : s->cx0; xx < ox + tw && xx < s->cx1; xx++) { u32 c = src[(long)(xx - ox) * f->pv_w / tw]; dst[xx] = c & 0xFFFFFF; }
        }
        char b[48], z[16]; ustrcpy(b, itoa_u(z, (u64)f->pv_w), 48); ustrcat(b, " × ", 48); ustrcat(b, itoa_u(z, (u64)f->pv_h), 48);
        button(s, px + pw - 150, ly + 2, 150, 30, "Usar como fondo", 0);
        text(s, &F16, px + pw - 164 - text_w(&F16, b), ly + 8, b, C_TXT3);
        return;
    }
    if (viewer_handles(f->sel) || !is_text_node(sn)) {                 // PDF, Word, ZIP, MP3...: no se enseña como texto
        button(s, px + pw - 150, ly + 2, 150, 30, "Abrir", 0);
        char b[96], z[16]; ustrcpy(b, itoa_u(z, (u64)((sn->size + 1023) / 1024)), 96); ustrcat(b, " KB", 96);
        text(s, &F16, px, ly + 40, b, C_TXT3);
        text(s, &F16, px, ly + 62, "Pulsa «Abrir» (o Intro) para verlo.", C_TXT2);
        return;
    }
    button(s, px + pw - 150, ly + 2, 150, 30, "Abrir en Editor", 0);
    int yy = ly + 40, maxy = y + hh - 22, cw = 0, k = 0; char line[160];
    const char *d = sn->data ? sn->data : "";
    for (int i = 0; ; i++) {
        char c = d[i];
        if (!c || c == '\n' || (k > 10 && (cw = text_w(&MONO, line)) > pw - 20)) {
            line[k] = 0; if (yy < maxy) text(s, &MONO, px, yy, line, C_TXT2); yy += 18; k = 0;
            if (!c) break; if (c != '\n') line[k++] = c; line[k] = 0; continue;
        }
        if (k < 158) { line[k++] = c; line[k] = 0; }
    }
    if (!sn->size) text(s, &F16, px, ly + 40, "(archivo vacío)", C_TXT3);
}
static int trash_dir(void) { int h = fs_home(), e; int t = fs_lookup(h, "Papelera"); if (t < 0) t = fs_create(h, "Papelera", 1, &e); return t; }
// De dónde vino cada cosa de la Papelera: ~/.papelera, líneas «nombre|carpeta de origen»
static int trash_log(void) { int h = fs_home(), e, f = fs_lookup(h, ".papelera"); if (f < 0) f = fs_create(h, ".papelera", 0, &e); return f; }
static void trash_note(const char *name, int from) {
    char line[300]; ustrcpy(line, name, 300); ustrcat(line, "|", 300); char p[240]; fs_path(from, p, 240); ustrcat(line, p, 300); ustrcat(line, "\n", 300);
    int f = trash_log(); if (f >= 0) fs_write(f, line, ustrlen(line), 1);
}
static int trash_origin(const char *name, char *path, int max, int remove) {   // 1 si se sabe de dónde vino
    int f = trash_log(); struct fnode *n = fs_node(f); if (!n || !n->data) return 0;
    int l = ustrlen(name), found = 0; static char keep[8192]; int k = 0;
    for (int i = 0; i < n->size; ) { int j = i; while (j < n->size && n->data[j] != '\n') j++;
        int match = !found && j - i > l && n->data[i + l] == '|'; for (int q = 0; match && q < l; q++) if (n->data[i + q] != name[q]) match = 0;
        if (match) { found = 1; int m = 0; for (int q = i + l + 1; q < j && m < max - 1; q++) path[m++] = n->data[q]; path[m] = 0; }
        else if (k + (j - i) + 1 < 8000) { for (int q = i; q < j; q++) keep[k++] = n->data[q]; if (j > i) keep[k++] = '\n'; }
        i = j + 1; }
    if (found && remove) fs_write(f, keep, k, 0);
    return found;
}
static void files_restore(struct files *f) {                      // devolver lo elegido a su sitio
    struct fnode *n = fs_node(f->sel); int t = trash_dir();
    if (!n || n->parent != t) { ustrcpy(f->msg, "Elige algo de la Papelera para restaurarlo.", 96); return; }
    char path[240], nm[64]; ustrcpy(nm, n->name, 64);
    int to = trash_origin(nm, path, 240, 0) ? fs_lookup(fs_root(), path) : -1;
    if (to < 0 || !fs_node(to)->dir) to = fs_home();                  // si la carpeta ya no está: a tu carpeta personal
    int k = 0; while (nm[k] && !(nm[k] == ' ' && nm[k + 1] == '(')) k++;   // quitar el «(1234)» que se le puso al tirarlo
    char base[64]; ustrcpy(base, nm, 64); if (nm[k]) base[k] = 0;
    if (fs_lookup(to, base) >= 0) ustrcat(base, " (restaurado)", 64);
    if (fs_move(f->sel, to, base) >= 0) { trash_origin(nm, path, 240, 1); char p[160]; fs_path(to, p, 160); ustrcpy(f->msg, "Restaurado en ", 96); ustrcat(f->msg, p, 96); f->sel = -1; fs_mark_dirty(); }
    else ustrcpy(f->msg, "No se puede restaurar.", 96);
}
static void files_delete(struct files *f) {                      // a la Papelera; dentro de la Papelera, para siempre
    struct fnode *n = fs_node(f->sel); if (!n || f->sel == fs_home()) { ustrcpy(f->msg, "Elige primero un archivo o una carpeta.", 96); return; }
    int t = trash_dir();
    if (n->parent == t || f->sel == t) { if (fs_remove(f->sel, 1) == 0) ustrcpy(f->msg, "Borrado para siempre.", 96); else ustrcpy(f->msg, "No se puede borrar.", 96); }
    else { char nm[64]; ustrcpy(nm, n->name, 64);
        if (fs_lookup(t, nm) >= 0) { int l = ustrlen(nm); char z[12]; ustrcat(nm, " (", 64); ustrcat(nm, itoa_u(z, (u64)(bega_time() / 1000000 % 10000)), 64); ustrcat(nm, ")", 64); (void)l; }
        int from = n->parent;
        if (fs_move(f->sel, t, nm) >= 0) { trash_note(nm, from); ustrcpy(f->msg, "Movido a la Papelera.", 96); } else ustrcpy(f->msg, "No se puede mover (¿carpeta del sistema?).", 96); }
    f->sel = -1; fs_mark_dirty();
}
static void files_commit(struct files *f) {
    if (!f->nl) { f->edit = 0; return; }
    for (int i = 0; f->nm[i]; i++) if (f->nm[i] == '/') { ustrcpy(f->msg, "El nombre no puede llevar «/».", 96); f->edit = 0; return; }
    int e;
    if (f->edit == 1) { if (fs_lookup(f->dir, f->nm) >= 0) ustrcpy(f->msg, "Ya hay algo con ese nombre.", 96); else { int n = fs_create(f->dir, f->nm, 1, &e); if (n >= 0) { f->sel = n; ustrcpy(f->msg, "Carpeta creada.", 96); } else ustrcpy(f->msg, "No se puede crear aquí.", 96); } }
    else if (f->sel >= 0) { if (fs_move(f->sel, fs_node(f->sel)->parent, f->nm) >= 0) ustrcpy(f->msg, "Nombre cambiado.", 96); else ustrcpy(f->msg, "No se puede cambiar el nombre.", 96); }
    f->edit = 0; f->nl = 0; f->nm[0] = 0; fs_mark_dirty();
}
void files_key(struct win *w, int cp, int code) {
    struct files *f = w->state; if (!f) return;
    if (f->edit) {
        if (code == K_ENTER) files_commit(f);
        else if (code == K_ESC) { f->edit = 0; f->nl = 0; f->nm[0] = 0; }
        else if (code == K_BACKSPACE) utf8_backspace(f->nm, &f->nl);
        else if (cp >= 32) utf8_put(f->nm, &f->nl, 60, cp);
    } else if (code == 60) { struct fnode *n = fs_node(f->sel); if (n) { f->edit = 2; ustrcpy(f->nm, n->name, 64); f->nl = ustrlen(f->nm); } }   // F2
    else if (code == 111) { if (f->confirm) { files_delete(f); f->confirm = 0; } else f->confirm = 1; }        // Supr (dos veces)
    else if (code == K_BACKSPACE) { struct fnode *n = fs_node(f->dir); if (n && n->parent >= 0) { f->sel = f->dir; f->dir = n->parent; f->scroll = 0; } }
    else if (code == K_UP || code == K_DOWN) {                       // flechas: elegir
        int i = -1; for (int k = 0; k < f->nk; k++) if (f->kids[k] == f->sel) i = k;
        i = code == K_UP ? (i <= 0 ? 0 : i - 1) : (i + 1 < f->nk ? i + 1 : f->nk - 1);
        if (i >= 0 && i < f->nk) { f->sel = f->kids[i]; int rows = (w->h - 38 - 7 - 60) / FROW; if (i < f->scroll) f->scroll = i; if (i >= f->scroll + rows) f->scroll = i - rows + 1; }
    }
    else if (code == K_ENTER) {                                       // Intro: entrar en la carpeta o abrir el archivo
        struct fnode *n = fs_node(f->sel);
        if (n && n->dir) { f->dir = f->sel; f->sel = -1; f->scroll = 0; }
        else if (n) { file_open_node(f->sel); return; }
    }
    damage_win(w);
}
void files_click(struct win *w, int x, int y) {
    struct files *f = w->state;
    f->msg[0] = 0;
    if (y < 52) {
        int bx = w->w - 2 - 12 - 3 * 112;
        if (inr(x, y, bx, 10, 104, 32)) { f->edit = f->edit == 1 ? 0 : 1; f->nl = 0; f->nm[0] = 0; f->confirm = 0; damage_win(w); return; }
        if (inr(x, y, bx + 112, 10, 104, 32) && f->dir == fs_lookup(fs_home(), "Papelera")) { files_restore(f); f->confirm = 0; damage_win(w); return; }
        if (inr(x, y, bx + 112, 10, 104, 32)) { struct fnode *n = fs_node(f->sel); if (n && f->sel != fs_home()) { f->edit = 2; ustrcpy(f->nm, n->name, 64); f->nl = ustrlen(f->nm); } else ustrcpy(f->msg, "Elige primero qué renombrar.", 96); f->confirm = 0; damage_win(w); return; }
        if (inr(x, y, bx + 224, 10, 104, 32)) { if (f->confirm) { files_delete(f); f->confirm = 0; } else if (f->sel >= 0) f->confirm = 1; else ustrcpy(f->msg, "Elige primero qué eliminar.", 96); damage_win(w); return; }
    }
    if (f->edit && y >= 52) { f->edit = 0; f->nl = 0; }
    f->confirm = 0;
    if (y < 52) {
        if (inr(x, y, 12, 10, 82, 32)) { struct fnode *n = fs_node(f->dir); if (n && n->parent >= 0) { f->sel = f->dir; f->dir = n->parent; f->scroll = 0; } }
        else if (inr(x, y, 100, 10, 92, 32)) { f->dir = fs_home(); f->sel = -1; f->scroll = 0; }
        else if (inr(x, y, 198, 10, 108, 32)) f->sort = (f->sort + 1) % 3;
        damage_win(w); return;
    }
    { struct fnode *sn = fs_node(f->sel); int pw = w->w - 2 - FLIST_W - 24;
      if (sn && !sn->dir && !is_image(sn) && inr(x, y, FLIST_W + 12 + pw - 150, 62, 150, 30)) { file_open_node(f->sel); return; }
      if (sn && is_image(sn) && inr(x, y, FLIST_W + 12 + pw - 150, 62, 150, 30)) { extern void ui_wallpaper_image(int); ui_wallpaper_image(f->sel); return; } }
    if (x < FLIST_W) {
        int i = f->scroll + (y - 60) / FROW;
        if (y >= 60 && i >= 0 && i < f->nk) {
            int id = f->kids[i];
            if (fs_node(id)->dir && f->sel == id) { f->dir = id; f->sel = -1; f->scroll = 0; }   // carpeta: 1.er clic la elige, 2.º entra
            else if (f->sel == id) { file_open_node(id); return; }                              // archivo: el 2.º clic lo abre
            else f->sel = id;
        }
    }
    damage_win(w);
}
// Copiar / cortar y pegar archivos (Ctrl+C, Ctrl+X, Ctrl+V con Archivos delante)
static int fclip = -1, fcut;
int files_hidden_toggle(void) {
    if (!FW || !FW->state) return 0; struct files *f = FW->state;
    f->showhid = !f->showhid; f->sel = -1; ustrcpy(f->msg, f->showhid ? "Se ven los ocultos" : "Ocultos escondidos", 96);
    damage_win(FW); return 1;
}
int files_clip(int code) {
    if (!FW || !FW->state) return 0;
    struct files *f = FW->state;
    if (code != 47) {
        struct fnode *n = fs_node(f->sel); if (!n || f->sel == fs_home()) { ustrcpy(f->msg, "Elige primero un archivo o una carpeta.", 96); damage_win(FW); return 1; }
        fclip = f->sel; fcut = code == 45; ustrcpy(f->msg, fcut ? "Cortado: " : "Copiado: ", 96); ustrcat(f->msg, n->name, 96); ustrcat(f->msg, " (Ctrl+V para pegar)", 96);
        damage_win(FW); return 1;
    }
    struct fnode *n = fs_node(fclip); if (!n || !n->used) { ustrcpy(f->msg, "No hay nada que pegar.", 96); damage_win(FW); return 1; }
    char nm[64]; ustrcpy(nm, n->name, 64);
    if (fs_lookup(f->dir, nm) >= 0) {                                 // mismo nombre: «nombre (copia).ext»
        if (fcut && n->parent == f->dir) { ustrcpy(f->msg, "Ya está en esta carpeta.", 96); damage_win(FW); return 1; }
        int dot = -1; for (int i = 0; nm[i]; i++) if (nm[i] == '.') dot = i;
        char ext[16] = ""; if (dot > 0) { ustrcpy(ext, nm + dot, 16); nm[dot] = 0; }
        ustrcat(nm, " (copia)", 64); ustrcat(nm, ext, 64);
        for (int k = 2; fs_lookup(f->dir, nm) >= 0 && k < 50; k++) { char z[8]; ustrcpy(nm, n->name, 64); if (dot > 0) nm[dot] = 0; ustrcat(nm, " (copia ", 64); ustrcat(nm, itoa_u(z, (u64)k), 64); ustrcat(nm, ")", 64); ustrcat(nm, ext, 64); }
    }
    int r = fcut ? fs_move(fclip, f->dir, nm) : fs_copy(fclip, f->dir, nm);
    if (r == -3) ustrcpy(f->msg, "No puedes meter una carpeta dentro de sí misma.", 96);
    else if (r < 0) ustrcpy(f->msg, "No se puede pegar aquí.", 96);
    else { ustrcpy(f->msg, fcut ? "Movido aquí: " : "Pegado: ", 96); ustrcat(f->msg, nm, 96); f->sel = fs_lookup(f->dir, nm); if (fcut) fclip = -1; fs_mark_dirty(); }
    damage_win(FW); return 1;
}
void files_scroll(struct win *w, int d) { struct files *f = w->state; f->scroll -= d; damage_win(w); }

// =================== Calculadora ===================
// Números en coma fija (6 decimales) con enteros de 64 bits: los programas de Bega aún no usan la coma flotante.
#define FX 1000000LL
struct calc { long long acc, cur; int op, fresh, dec, err; char disp[40]; char hist[12][64]; long long hval[12]; int nh; };
static void fx_str(long long v, char *o) {
    char t[40]; int k = 0, neg = v < 0; unsigned long long a = (unsigned long long)(neg ? -v : v);
    unsigned long long ip = a / FX, fp = a % FX;
    char ib[24]; int n = 0; do { ib[n++] = (char)('0' + ip % 10); ip /= 10; } while (ip);
    if (neg) t[k++] = '-';
    for (int i = n - 1; i >= 0; i--) { t[k++] = ib[i]; if (i && i % 3 == 0) t[k++] = '.'; }
    if (fp) { t[k++] = ','; char fb[7]; for (int i = 5; i >= 0; i--) { fb[i] = (char)('0' + fp % 10); fp /= 10; } int e = 6; while (e && fb[e - 1] == '0') e--; for (int i = 0; i < e; i++) t[k++] = fb[i]; }
    t[k] = 0; ustrcpy(o, t, 40);
}
static void calc_show(struct calc *c) { if (c->err) ustrcpy(c->disp, "Error", 40); else fx_str(c->cur, c->disp); }
void calc_open(struct win *w) {
    struct calc *c = w->state ? w->state : (w->state = ui_alloc(sizeof(struct calc)));
    c->acc = 0; c->cur = 0; c->op = 0; c->fresh = 1; c->dec = 0; c->err = 0; calc_show(c);
}
static long long fx_apply(long long a, long long b, int op, int *err) {
    if (op == '+') return a + b;
    if (op == '-') return a - b;
    int neg = (a < 0) != (b < 0); long long x = a < 0 ? -a : a, y = b < 0 ? -b : b, r;
    if (op == '*') {                                               // (xi + xf)·y sin desbordar
        long long xi = x / FX, xf = x % FX, yi = y / FX, yf = y % FX;
        r = xi * y + xf * yi + xf * yf / FX;
    } else if (op == '/') {
        if (!y) { *err = 1; return 0; }
        r = x / y; long long rem = x % y;
        for (int i = 0; i < 6; i++) { rem *= 10; r = r * 10 + rem / y; rem %= y; }
    } else return b;
    return neg ? -r : r;
}
// Cuentas escritas (Terminal: calc 12,5 * 3 + (4 / 3)) con la misma coma fija
static const char *ep; static int eerr;
static void esp(void) { while (*ep == ' ') ep++; }
static long long e_add(void);
static long long e_atom(void) {
    esp();
    if (*ep == '(') { ep++; long long v = e_add(); esp(); if (*ep == ')') ep++; else eerr = 1; return v; }
    if (*ep == '-') { ep++; return -e_atom(); }
    if (*ep == '+') { ep++; return e_atom(); }
    if (!((*ep >= '0' && *ep <= '9') || *ep == '.' || *ep == ',')) { eerr = 1; return 0; }
    long long ip = 0, fp = 0, p = FX;
    while (*ep >= '0' && *ep <= '9') { if (ip < 100000000000LL) ip = ip * 10 + (*ep - '0'); ep++; }
    if (*ep == '.' || *ep == ',') { ep++; while (*ep >= '0' && *ep <= '9') { if (p > 1) { p /= 10; fp += (*ep - '0') * p; } ep++; } }
    return ip * FX + fp;
}
static long long e_mul(void) {
    long long v = e_atom();
    for (;;) { esp(); char o = *ep;
        if (o == '*' || o == 'x' || o == '/' || o == ':' || o == '%') { ep++; long long r = e_atom();
            if (o == '%') { if (!r) { eerr = 2; return 0; } v = v % r; } else v = fx_apply(v, r, o == '*' || o == 'x' ? '*' : '/', &eerr); }
        else return v; }
}
static long long e_add(void) {
    long long v = e_mul();
    for (;;) { esp(); char o = *ep; if (o == '+' || o == '-') { ep++; long long r = e_mul(); v = o == '+' ? v + r : v - r; } else return v; }
}
int calc_eval(const char *expr, char *out, int max) {
    ep = expr; eerr = 0; long long v = e_add(); esp();
    if (eerr == 2 || (eerr == 1 && !*ep && v == 0 && 0)) { ustrcpy(out, "No se puede dividir entre cero", max); return 0; }
    if (eerr || *ep) { ustrcpy(out, "No entiendo la cuenta. Ejemplo: calc (12,5 + 3) * 2", max); return 0; }
    char b[40]; fx_str(v, b); ustrcpy(out, b, max); return 1;
}
static void calc_press(struct calc *c, int k) {                // k: '0'..'9', ',', + - * / = C % ±
    if (c->err && k != 'C') return;
    if (k >= '0' && k <= '9') {
        if (c->fresh) { c->cur = 0; c->dec = 0; c->fresh = 0; }
        long long d = k - '0';
        if (!c->dec) { if (c->cur < 100000000000LL * FX && c->cur > -100000000000LL * FX) c->cur = c->cur * 10 + (c->cur < 0 ? -d : d) * FX; }
        else if (c->dec < 7) { long long p = FX; for (int i = 0; i < c->dec; i++) p /= 10; c->cur += (c->cur < 0 ? -d : d) * p; c->dec++; }
    } else if (k == ',') { if (c->fresh) { c->cur = 0; c->fresh = 0; } if (!c->dec) c->dec = 1; }
    else if (k == 'C') { c->acc = c->cur = 0; c->op = 0; c->fresh = 1; c->dec = 0; c->err = 0; }
    else if (k == 'n') c->cur = -c->cur;
    else if (k == '%') c->cur = c->op ? fx_apply(c->acc, c->cur, '*', &c->err) / 100 : c->cur / 100;
    else if (k == '=' ) {
        if (c->op) {
            char a[40], b[40], e[64]; fx_str(c->acc, a); fx_str(c->cur, b);
            const char *os = c->op == '*' ? " × " : c->op == '/' ? " ÷ " : c->op == '+' ? " + " : " - ";
            c->cur = fx_apply(c->acc, c->cur, c->op, &c->err); c->op = 0;
            if (!c->err) {                                     // historial: las 12 últimas cuentas
                ustrcpy(e, a, 64); ustrcat(e, os, 64); ustrcat(e, b, 64); ustrcat(e, " =", 64);
                if (c->nh == 12) { for (int i = 1; i < 12; i++) { ustrcpy(c->hist[i - 1], c->hist[i], 64); c->hval[i - 1] = c->hval[i]; } c->nh--; }
                ustrcpy(c->hist[c->nh], e, 64); c->hval[c->nh] = c->cur; c->nh++;
            }
        }
        c->fresh = 1; c->dec = 0;
    }
    else if (k == 'B') {                                        // borrar la última cifra escrita
        if (c->fresh) return;
        if (!c->dec) c->cur = c->cur / (10 * FX) * FX;
        else if (c->dec == 1) c->dec = 0;
        else { long long p = FX; for (int i = 0; i < c->dec - 2; i++) p /= 10; c->cur = c->cur / p * p; c->dec--; }
    }
    else { if (c->op && !c->fresh) c->cur = fx_apply(c->acc, c->cur, c->op, &c->err); c->acc = c->cur; c->op = k; c->fresh = 1; c->dec = 0; }
    calc_show(c);
}
static const char *CK[5][4] = { { "C", "±", "%", "÷" }, { "7", "8", "9", "×" }, { "4", "5", "6", "-" }, { "1", "2", "3", "+" }, { "0", "", ",", "=" } };
static const char CV[5][4] = { { 'C', 'n', '%', '/' }, { '7', '8', '9', '*' }, { '4', '5', '6', '-' }, { '1', '2', '3', '+' }, { '0', '0', ',', '=' } };
#define CB_Y 120
#define CALC_KW 340
void calc_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct calc *c = w->state;
    fill(s, x, y, ww, hh, C_PANEL); ww = CALC_KW;
    if (c->op) { char o[2] = { (char)c->op, 0 }; char a[40]; fx_str(c->acc, a); ustrcat(a, " ", 40); ustrcat(a, o, 40); text(s, &F16, x + ww - 20 - text_w(&F16, a), y + 18, a, C_TXT3); }
    const struct font *f = text_w(&L64, c->disp) < ww - 40 ? &L64 : text_w(&L40, c->disp) < ww - 40 ? &L40 : &B24;
    text(s, f, x + ww - 20 - text_w(f, c->disp), y + 40 + (64 - f->h) / 2, c->disp, C_TXT);
    int kw = CALC_KW;
    {   int hx = x + kw + 10, hw = apps[APP_CALC].w - kw - 20;      // historial a la derecha
        rrect(s, hx, y + 14, hw, hh - 34, 14, C_PANEL2, 255);
        text(s, &B16, hx + 16, y + 30, "Historial", C_TXT);
        if (!c->nh) text(s, &F16, hx + 16, y + 62, "Aún no hay cuentas.", C_TXT3);
        for (int i = c->nh - 1, r = 0; i >= 0 && r < 12; i--, r++) {
            int ry = y + 60 + r * 46; char v[40]; fx_str(c->hval[i], v);
            text(s, &F16, hx + hw - 16 - text_w(&F16, c->hist[i]), ry, c->hist[i], C_TXT3);
            text(s, &B16, hx + hw - 16 - text_w(&B16, v), ry + 18, v, C_TXT);
        }
        text(s, &F16, hx + 16, y + hh - 46, "Clic: usar el resultado", C_TXT3);
    }
    int bw = (ww - 20 - 30) / 4, bh = (hh - CB_Y - 20 - 40) / 5;
    for (int r = 0; r < 5; r++) for (int k = 0; k < 4; k++) {
        if (r == 4 && k == 1) continue;
        int bx = x + 10 + k * (bw + 10), by = y + CB_Y + r * (bh + 10), w2 = (r == 4 && k == 0) ? bw * 2 + 10 : bw;
        int opk = k == 3, on = opk && c->op == CV[r][k] && c->fresh;
        u32 bg = on ? C_TXT : opk ? 0x3A3A40 : r == 0 ? 0x2F2F34 : C_PANEL2;
        rrect(s, bx, by, w2, bh, 14, bg, 255);
        text_c(s, &B24, bx + w2 / 2, by + (bh - 30) / 2, CK[r][k], on ? C_BG : C_TXT);
    }
}
void calc_click(struct win *w, int x, int y) {
    struct calc *c = w->state; int ww = CALC_KW, hh = apps[APP_CALC].h;
    if (x > CALC_KW) {                                          // clic en el historial: recupera ese resultado
        int r = (y - 60) / 46, i = c->nh - 1 - r;
        if (y >= 60 && i >= 0 && i < c->nh) { c->cur = c->hval[i]; c->fresh = 1; c->dec = 0; c->err = 0; calc_show(c); damage_win(w); }
        return;
    }
    int bw = (ww - 20 - 30) / 4, bh = (hh - CB_Y - 20 - 40) / 5;
    for (int r = 0; r < 5; r++) for (int k = 0; k < 4; k++) {
        if (r == 4 && k == 1) continue;
        int bx = 10 + k * (bw + 10), by = CB_Y + r * (bh + 10), w2 = (r == 4 && k == 0) ? bw * 2 + 10 : bw;
        if (inr(x, y, bx, by, w2, bh)) { calc_press(c, CV[r][k]); damage_win(w); return; }
    }
}
void calc_key(struct win *w, int cp, int code) {
    struct calc *c = w->state;
    if (code == K_ENTER) calc_press(c, '=');
    else if (code == K_BACKSPACE) calc_press(c, 'B');
    else if (code == K_ESC || cp == 'c' || cp == 'C') calc_press(c, 'C');
    else if (cp >= '0' && cp <= '9') calc_press(c, cp);
    else if (cp == '.' || cp == ',') calc_press(c, ',');
    else if (cp == '+' || cp == '-' || cp == '*' || cp == '/' || cp == '%' || cp == '=') calc_press(c, cp == 'x' ? '*' : cp);
    else if (cp == 'x') calc_press(c, '*');
    else return;
    damage_win(w);
}

// =================== Reloj ===================
// Hora, cronómetro con vueltas, temporizadores rápidos y alarmas con selector de hora.
struct clockapp { int running; u64 t0, acc; u64 laps[20]; int nlaps; int ah, am; };
void clock_open(struct win *w) {
    if (!w->state) { struct clockapp *c = w->state = ui_alloc(sizeof(struct clockapp)); c->ah = 7; c->am = 30; }
}
static u64 now_ms_(void) { return bega_time() / 1000000; }
static const int QT[4] = { 1, 5, 10, 25 };
static void ms_str(u64 ms, char *sw) {
    char n[24]; u64 m = ms / 60000, sec = ms / 1000 % 60, cs = ms / 10 % 100;
    ustrcpy(sw, itoa_u(n, m), 32); ustrcat(sw, ":", 32); if (sec < 10) ustrcat(sw, "0", 32); ustrcat(sw, itoa_u(n, sec), 32);
    ustrcat(sw, ",", 32); if (cs < 10) ustrcat(sw, "0", 32); ustrcat(sw, itoa_u(n, cs), 32);
}
static void two(char *b, int v) { b[0] = (char)('0' + v / 10); b[1] = (char)('0' + v % 10); b[2] = 0; }
#define CK_SPLIT 400
void clock_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct clockapp *c = w->state;
    fill(s, x, y, ww, hh, C_PANEL);
    int lw = CK_SPLIT;
    char t[16], d[64], n[24]; clock_str(t, 1); date_str(d);
    text_c(s, &L64, x + lw / 2, y + 22, t, C_TXT);
    text_c(s, &F16, x + lw / 2, y + 100, d, C_TXT2);
    // cronómetro
    int cy = y + 146;
    fill(s, x + 20, cy - 12, lw - 40, 1, C_LINE);
    text(s, &B16, x + 24, cy, "Cronómetro", C_TXT);
    u64 ms = c->acc + (c->running ? now_ms_() - c->t0 : 0);
    char sw[32]; ms_str(ms, sw);
    text(s, &L40, x + 24, cy + 28, sw, C_TXT);
    button(s, x + 24, cy + 84, 110, 36, c->running ? "Parar" : "Empezar", c->running);
    button(s, x + 144, cy + 84, 110, 36, c->running ? "Vuelta" : "Reiniciar", 0);
    text(s, &F16, x + 266, cy + 92, "Espacio · V · R", C_TXT3);
    // temporizadores
    int ty = cy + 150;
    fill(s, x + 20, ty - 12, lw - 40, 1, C_LINE);
    text(s, &B16, x + 24, ty, "Temporizador rápido", C_TXT);
    for (int i = 0; i < 4; i++) { char b[16]; ustrcpy(b, itoa_u(n, (u64)QT[i]), 16); ustrcat(b, " min", 16); button(s, x + 24 + i * 90, ty + 30, 82, 34, b, 0); }
    // alarma con selector
    int ay = ty + 90;
    fill(s, x + 20, ay - 12, lw - 40, 1, C_LINE);
    text(s, &B16, x + 24, ay, "Nueva alarma", C_TXT);
    char hb[4], mb[4]; two(hb, c->ah); two(mb, c->am);
    button(s, x + 24, ay + 34, 34, 34, "-", 0); text_c(s, &B24, x + 84, ay + 36, hb, C_TXT); button(s, x + 110, ay + 34, 34, 34, "+", 0);
    text_c(s, &B24, x + 156, ay + 34, ":", C_TXT2);
    button(s, x + 170, ay + 34, 34, 34, "-", 0); text_c(s, &B24, x + 230, ay + 36, mb, C_TXT); button(s, x + 256, ay + 34, 34, 34, "+", 0);
    button(s, x + 302, ay + 34, 76, 34, "Poner", 1);
    // columna derecha: vueltas y avisos
    int rx = x + lw, rw = ww - lw - 20;
    rrect(s, rx, y + 14, rw, hh - 34, 14, C_PANEL2, 255);
    text(s, &B16, rx + 16, y + 30, "Vueltas", C_TXT);
    if (!c->nlaps) text(s, &F16, rx + 16, y + 58, "Pulsa «Vuelta» con el cronómetro en marcha.", C_TXT3);
    for (int i = c->nlaps - 1, r = 0; i >= 0 && r < 7; i--, r++) {
        char a[32], b[32], l[16] = "Vuelta "; ustrcat(l, itoa_u(n, (u64)(i + 1)), 16);
        ms_str(c->laps[i] - (i ? c->laps[i - 1] : 0), a); ms_str(c->laps[i], b);
        int ry = y + 58 + r * 26;
        text(s, &F16, rx + 16, ry, l, C_TXT2); text(s, &B16, rx + 130, ry, a, C_TXT); text(s, &F16, rx + rw - 16 - text_w(&F16, b), ry, b, C_TXT3);
    }
    int ly = y + 260; fill(s, rx + 16, ly - 12, rw - 32, 1, C_LINE);
    text(s, &B16, rx + 16, ly, "Avisos y alarmas", C_TXT);
    char it[96]; u64 left; int shown = 0;
    for (int i = 0; i < 8; i++) {
        int k = mei_item(i, it, 96, &left); if (k != 1) break;
        int ry = ly + 30 + i * 30; if (ry > y + hh - 50) break;
        char b[140]; ustrcpy(b, it, 40);
        char tl[48]; u64 hh_ = left / 3600, mm = left / 60 % 60, ss = left % 60; tl[0] = 0;
        if (hh_) { ustrcat(tl, itoa_u(n, hh_), 48); ustrcat(tl, " h ", 48); }
        ustrcat(tl, itoa_u(n, mm), 48); ustrcat(tl, " min ", 48); if (!hh_) { ustrcat(tl, itoa_u(n, ss), 48); ustrcat(tl, " s", 48); }
        text(s, &F16, rx + 16, ry, b, C_TXT); text(s, &F16, rx + rw - 60 - text_w(&F16, tl), ry, tl, C_TXT2);
        text(s, &B16, rx + rw - 36, ry, "×", C_TXT3);
        shown++;
    }
    if (!shown) text(s, &F16, rx + 16, ly + 30, "Sin avisos en marcha.", C_TXT3);
    if (c->running) damage(x, cy + 20, lw, 60);                   // el cronómetro corre a 60 fps
}
void clock_tick(struct win *w) { damage_win(w); }
static void clock_set_alarm(struct clockapp *c) {
    char q[64], n[24], out[160]; char now[16]; clock_str(now, 1);
    int ns = ((now[0] - '0') * 10 + now[1] - '0') * 3600 + ((now[3] - '0') * 10 + now[4] - '0') * 60 + (now[6] - '0') * 10 + now[7] - '0';
    int dlt = c->ah * 3600 + c->am * 60 - ns; if (dlt <= 0) dlt += 86400;
    char hb[4], mb[4]; two(hb, c->ah); two(mb, c->am);
    ustrcpy(q, "alarma en ", 64); ustrcat(q, itoa_u(n, (u64)dlt), 64); ustrcat(q, " segundos Alarma ", 64); ustrcat(q, hb, 64); ustrcat(q, "h", 64); ustrcat(q, mb, 64);
    mei_answer(q, out, 160);
    char t[48] = "Alarma para las "; ustrcat(t, hb, 48); ustrcat(t, ":", 48); ustrcat(t, mb, 48);
    notify("Reloj", t);
}
static void clock_lap_or_reset(struct clockapp *c) {
    if (c->running) { if (c->nlaps < 20) c->laps[c->nlaps++] = c->acc + now_ms_() - c->t0; }
    else { c->acc = 0; c->nlaps = 0; }
}
static void clock_toggle(struct clockapp *c) { if (c->running) { c->acc += now_ms_() - c->t0; c->running = 0; } else { c->t0 = now_ms_(); c->running = 1; } }
void clock_click(struct win *w, int x, int y) {
    struct clockapp *c = w->state;
    int cy = 146, ty = cy + 150, ay = ty + 90;
    if (inr(x, y, 24, cy + 84, 110, 36)) clock_toggle(c);
    else if (inr(x, y, 144, cy + 84, 110, 36)) clock_lap_or_reset(c);
    else if (inr(x, y, 24, ay + 34, 34, 34)) c->ah = (c->ah + 23) % 24;
    else if (inr(x, y, 110, ay + 34, 34, 34)) c->ah = (c->ah + 1) % 24;
    else if (inr(x, y, 170, ay + 34, 34, 34)) c->am = (c->am + 55) % 60;
    else if (inr(x, y, 256, ay + 34, 34, 34)) c->am = (c->am + 5) % 60;
    else if (inr(x, y, 302, ay + 34, 76, 34)) clock_set_alarm(c);
    else if (x > CK_SPLIT && y >= 290) {                       // × de un aviso: lo cancela
        extern int mei_cancel(int); int i = (y - 290) / 30;
        if (x > apps[APP_CLOCK].w - 80 && mei_cancel(i)) notify("Reloj", "Aviso cancelado");
    }
    else for (int i = 0; i < 4; i++) if (inr(x, y, 24 + i * 90, ty + 30, 82, 34)) {
        char q[64] = "temporizador ", n[24], out[120]; ustrcat(q, itoa_u(n, (u64)QT[i]), 64); ustrcat(q, " min", 64);
        mei_answer(q, out, 120); notify("Temporizador", out);
    }
    damage_win(w);
}
void clock_key(struct win *w, int cp, int code) {
    struct clockapp *c = w->state; (void)code;
    if (cp == ' ') clock_toggle(c);
    else if (cp == 'v' || cp == 'V' || cp == 'l' || cp == 'L') { if (c->running) clock_lap_or_reset(c); }
    else if (cp == 'r' || cp == 'R') { if (!c->running) clock_lap_or_reset(c); }
    else return;
    damage_win(w);
}

// =================== Ajustes ===================
struct settings { int tab, focus; char name[32], pw[64], adm[64]; int nl, pl, al; char msg[80]; u32 mcol; int empty_confirm; };
void settings_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct settings)); }
static const char *TABS[] = { "Apariencia", "Escritorio", "Sistema", "Red", "Privacidad", "Usuarios", "Almacenamiento", "Accesibilidad" };
#define NTABS 8
int ui_user_add(const char *admin, const char *name, const char *pw);
int ui_user_del(const char *admin, int idx);
int ui_users(const char **names);
static void field(Surf *s, int x, int y, int w, const char *label, const char *v, int len, int masked, int focus) {
    text(s, &F16, x, y, label, C_TXT2);
    rrect(s, x, y + 22, w, 36, 10, C_PANEL2, 255); rrect_line(s, x, y + 22, w, 36, 10, 0xFFFFFF, focus ? 60 : 18);
    if (masked) for (int i = 0; i < len && i < 24; i++) rrect(s, x + 14 + i * 11, y + 37, 6, 6, 3, C_TXT, 255);
    else text(s, &F16, x + 12, y + 31, v, C_TXT);
    if (focus) fill(s, x + 13 + (masked ? (len < 24 ? len : 24) * 11 : text_w(&F16, v)), y + 31, 1, 18, C_TXT);
}
static const char *WALLS[] = { "Grafito", "Noche", "Aurora", "Atardecer", "Bosque", "Dinámico" };
static const u32 WALLC[] = { 0x2A2A2F, 0x1E2A4A, 0x1F3D3A, 0x4A2A2A, 0x22351F };
static int tree_size(int node) {                                   // bytes de un archivo o de todo lo que hay en una carpeta
    struct fnode *n = fs_node(node); if (!n) return 0; if (!n->dir) return n->size;
    int k[160], t = 0, c = fs_children(node, k, 160); for (int i = 0; i < c; i++) t += tree_size(k[i]); return t;
}
void settings_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct settings *st = w->state;
    fill(s, x, y, ww, hh, C_PANEL);
    fill(s, x, y, 180, hh, C_PANEL2); fill(s, x + 180, y, 1, hh, C_LINE);
    for (int i = 0; i < NTABS; i++) {
        if (i == st->tab) rrect(s, x + 8, y + 12 + i * 40, 164, 34, 9, C_HOVER, 255);
        text(s, &F16, x + 22, y + 20 + i * 40, TABS[i], i == st->tab ? C_TXT : C_TXT2);
    }
    int px = x + 204, py = y + 20; char b[128], n[24];
    text(s, &B24, px, py, TABS[st->tab], C_TXT); py += 50;
    if (st->tab == 0) {
        text(s, &B16, px, py, "Fondo de pantalla", C_TXT); py += 30;
        for (int i = 0; i < 7; i++) { if (i == 5) continue;           // 5 es «tu foto» (desde Archivos o Fotos)
            int bx = px + (i == 6 ? 5 : i) * 92;
            if (i == 6) { for (int k = 0; k < 54; k++) { static const u32 G[4] = { 0x4A3020, 0x1E3A6A, 0x5A2A3A, 0x1A1D45 }; int seg = k * 3 / 54, f = (k * 3 % 54) * 255 / 54; extern u32 mix(u32, u32, int);
                    u32 c = mix(G[seg], G[seg + 1], f); fill(s, bx, py + k, 80, 1, c); } round_corners(s, bx, py, 80, 54, 10, C_PANEL); }
            else rrect(s, bx, py, 80, 54, 10, WALLC[i], 255);
            if (ui_wallpaper == i) rrect_line(s, bx - 3, py - 3, 86, 60, 12, C_TXT, 255);
            text_c(s, &F16, bx + 40, py + 62, WALLS[i == 6 ? 5 : i], ui_wallpaper == i ? C_TXT : C_TXT2);
        }
        py += 96;
        text(s, &B16, px, py, "Tema", C_TXT); py += 28;
        { extern int ui_theme_auto, ui_dark_from, ui_dark_to;
          button(s, px, py, 120, 36, "Oscuro", !ui_theme_auto && ui_theme == 0); button(s, px + 130, py, 120, 36, "Claro", !ui_theme_auto && ui_theme == 1);
          button(s, px + 260, py, 140, 36, "Automático", ui_theme_auto);
          if (ui_theme_auto) { char h1[8], h2[8]; h1[0] = '0' + ui_dark_from / 10; h1[1] = '0' + ui_dark_from % 10; ustrcpy(h1 + 2, ":00", 6);
              h2[0] = '0' + ui_dark_to / 10; h2[1] = '0' + ui_dark_to % 10; ustrcpy(h2 + 2, ":00", 6);
              int hy = py + 46;
              text(s, &F16, px, hy + 4, "Oscuro de", C_TXT2);
              rrect(s, px + 86, hy, 64, 28, 8, C_HOVER, 255); text_c(s, &F16, px + 118, hy + 5, h1, C_TXT);
              text(s, &F16, px + 160, hy + 4, "a", C_TXT2);
              rrect(s, px + 176, hy, 64, 28, 8, C_HOVER, 255); text_c(s, &F16, px + 208, hy + 5, h2, C_TXT);
              text(s, &F16, px + 256, hy + 4, "clic +1 h · Mayús+clic -1 h", C_TXT3);
              py += 44; }
          py += 56; }
        text(s, &B16, px, py, "Color de acento", C_TXT); py += 28;
        static const u32 AC[6] = { 0xA1A1AA, 0x4C8DF6, 0x9B6BF2, 0x34C27A, 0xF29B38, 0xEF5A7A };
        for (int i = 0; i < 6; i++) { rrect(s, px + i * 44, py, 32, 32, 16, AC[i], 255); if (ui_accent == i) rrect_line(s, px + i * 44 - 4, py - 4, 40, 40, 20, C_TXT, 255); }
        py += 56;
        char ds[120]; int st2 = fs_disk_status(ds, 120);
        text(s, &F16, px, py, st2 == 2 ? "Los ajustes se guardan en el disco." : "Sin disco donde guardar: los cambios duran hasta que apagues.", C_TXT3);
    } else if (st->tab == 1) {
        text(s, &F16, px, py + 6, "Widgets del escritorio (tiempo, calendario, sistema, Mei)", C_TXT2);
        button(s, px, py + 36, 150, 36, ui_widgets_on ? "Activados" : "Desactivados", ui_widgets_on);
        text(s, &F16, px, py + 96, "Atajos: Ctrl+Espacio buscar · Ctrl+T Terminal · Ctrl+M Mei", C_TXT3);
        text(s, &F16, px, py + 118, "Ctrl+W cerrar ventana · Alt+Tab cambiar · Ctrl+L bloquear", C_TXT3);
        extern int ui_autolock; static const int LM[4] = { 0, 5, 15, 30 }; static const char *LN[4] = { "Nunca", "5 min", "15 min", "30 min" };
        text(s, &B16, px, py + 160, "Bloquear la pantalla si no la usas", C_TXT);
        for (int i = 0; i < 4; i++) button(s, px + i * 100, py + 190, 90, 34, LN[i], ui_autolock == LM[i]);
        text(s, &F16, px, py + 236, "Con música sonando no se bloquea.", C_TXT3);
    } else if (st->tab == 2) {
        info_refresh();
        ustrcpy(b, "Bega OS ", 128); ustrcat(b, info.version, 128); ustrcat(b, " · ", 128); ustrcat(b, info.arch, 128); text(s, &F16, px, py, b, C_TXT); py += 28;
        ustrcpy(b, "Procesador: ", 128); ustrcat(b, itoa_u(n, info.ncpu), 128); ustrcat(b, " núcleos", 128); text(s, &F16, px, py, b, C_TXT2); py += 26;
        ustrcpy(b, "Memoria: ", 128); ustrcat(b, itoa_u(n, (info.mem_total - info.mem_free) >> 20), 128); ustrcat(b, " de ", 128); ustrcat(b, itoa_u(n, info.mem_total >> 20), 128); ustrcat(b, " MiB en uso", 128); text(s, &F16, px, py, b, C_TXT2); py += 26;
        ustrcpy(b, "Pantalla: ", 128); ustrcat(b, itoa_u(n, (u64)screen_w), 128); ustrcat(b, " × ", 128); ustrcat(b, itoa_u(n, (u64)screen_h), 128); text(s, &F16, px, py, b, C_TXT2); py += 26;
        ustrcpy(b, "Procesos: ", 128); ustrcat(b, itoa_u(n, info.nproc), 128); text(s, &F16, px, py, b, C_TXT2); py += 26;
        { char ds[120]; fs_disk_status(ds, 120); text(s, &F16, px, py, ds, C_TXT2); py += 26; }
        u64 up = info.uptime_ns / 1000000000ull; ustrcpy(b, "Encendido: ", 128); ustrcat(b, itoa_u(n, up / 3600), 128); ustrcat(b, " h ", 128); ustrcat(b, itoa_u(n, up / 60 % 60), 128); ustrcat(b, " min", 128); text(s, &F16, px, py, b, C_TXT2); py += 40;
        button(s, px, py, 130, 36, "Bloquear", 0); button(s, px + 140, py, 130, 36, "Reiniciar", 0); button(s, px + 280, py, 130, 36, "Apagar", 0);
    } else if (st->tab == 3) {
        struct bega_net_status ns;
        if (bega_net_status(H_NET, &ns) < 0) { text(s, &F16, px, py, "Sin acceso a la red.", C_TXT2); return; }
        ustrcpy(b, "Tarjeta: ", 128); ustrcat(b, ns.nic, 128); text(s, &F16, px, py, b, C_TXT); py += 28;
        if (ns.have_ip) {
            ustrcpy(b, "Dirección IP: ", 128); for (int i = 0; i < 4; i++) { ustrcat(b, itoa_u(n, (ns.ip >> (24 - 8 * i)) & 255), 128); if (i < 3) ustrcat(b, ".", 128); }
            text(s, &F16, px, py, b, C_TXT2); py += 26;
            ustrcpy(b, "Router: ", 128); for (int i = 0; i < 4; i++) { ustrcat(b, itoa_u(n, (ns.gw >> (24 - 8 * i)) & 255), 128); if (i < 3) ustrcat(b, ".", 128); }
            text(s, &F16, px, py, b, C_TXT2); py += 26;
        } else { text(s, &F16, px, py, "Esperando dirección IP (DHCP)...", C_TXT2); py += 26; }
        text(s, &F16, px, py + 10, "Bega usa su propia pila TCP/IP (DHCP, DNS, TCP, TLS 1.3).", C_TXT3);
    } else if (st->tab == 7) {                                        // Accesibilidad
        static const char *T[3] = { "Alto contraste", "Menos movimiento", "Cursor grande" };
        static const char *D[3] = { "Textos secundarios y bordes más marcados, para leer mejor.", "Sin animaciones: menús y ventanas aparecen al momento.", "El puntero del ratón al doble de tamaño." };
        int v[3] = { ui_contrast, ui_reduce_motion, ui_big_cursor };
        for (int i = 0; i < 3; i++, py += 76) {
            text(s, &B16, px, py, T[i], C_TXT); text(s, &F16, px, py + 24, D[i], C_TXT2);
            int sx = x + ww - 30 - 52; rrect(s, sx, py + 4, 52, 30, 15, v[i] ? (accent == C_TXT ? 0x34C27A : accent) : C_PANEL2, 255);   // interruptor
            rrect(s, sx + (v[i] ? 25 : 3), py + 7, 24, 24, 12, 0xFFFFFF, 255);
        }
        text(s, &F16, px, py + 10, "Cada usuario tiene los suyos. Mei también los cambia: «activa el alto contraste».", C_TXT3);
    } else if (st->tab == 6) {                                        // Almacenamiento: qué ocupa cada carpeta
        int fi, di, by; int used = fs_count(&fi, &di, &by);
        ustrcpy(b, itoa_u(n, (u64)(used / 1024)), 128); ustrcat(b, " KB usados de 4096 KB", 128); text(s, &B16, px, py, b, C_TXT); py += 30;
        int bw = ww - (px - x) - 30; rrect(s, px, py, bw, 14, 7, C_PANEL2, 255);
        int f = (int)((long)bw * used / (4096 * 1024)); if (f > bw) f = bw; if (f > 0) rrect(s, px, py, f < 14 ? 14 : f, 14, 7, used > 3500 * 1024 ? C_ERR : accent == C_TXT ? C_TXT2 : accent, 255);
        py += 34;
        ustrcpy(b, itoa_u(n, (u64)fi), 128); ustrcat(b, " archivos · ", 128); ustrcat(b, itoa_u(n, (u64)di), 128); ustrcat(b, " carpetas", 128); text(s, &F16, px, py, b, C_TXT3); py += 36;
        text(s, &B16, px, py, "Por carpeta (en tu carpeta personal)", C_TXT); py += 30;
        int k[160]; int nk = fs_children(fs_home(), k, 160), sz[160], ord[160], no = 0, mx = 1;
        for (int i = 0; i < nk; i++) { sz[i] = tree_size(k[i]); if (sz[i] > mx) mx = sz[i]; }
        for (int i = 0; i < nk; i++) { int j = no; while (j > 0 && sz[ord[j - 1]] < sz[i]) { ord[j] = ord[j - 1]; j--; } ord[j] = i; no++; }
        for (int r = 0; r < no && r < 8; r++) {
            int i = ord[r]; struct fnode *nd = fs_node(k[i]);
            text(s, &F16, px, py, nd->name, C_TXT2);
            int gx = px + 170, gw = bw - 170 - 90;
            rrect(s, gx, py + 6, gw, 8, 4, C_PANEL2, 255);
            int g = (int)((long)gw * sz[i] / mx); if (g > 0) rrect(s, gx, py + 6, g < 8 ? 8 : g, 8, 4, C_TXT2, 255);
            ustrcpy(b, sz[i] < 1024 ? itoa_u(n, (u64)sz[i]) : itoa_u(n, (u64)((sz[i] + 512) / 1024)), 128); ustrcat(b, sz[i] < 1024 ? " B" : " KB", 128);
            text(s, &F16, px + bw - text_w(&F16, b), py, b, C_TXT3);
            py += 28;
        }
        py += 14;
        int t = fs_lookup(fs_home(), "Papelera"), tn = 0; if (t >= 0) { int kk[160]; tn = fs_children(t, kk, 160); }
        ustrcpy(b, "Papelera: ", 128); ustrcat(b, itoa_u(n, (u64)tn), 128); ustrcat(b, tn == 1 ? " elemento" : " elementos", 128);
        text(s, &F16, px, py + 8, b, C_TXT2);
        button(s, px + 200, py, 170, 36, st->empty_confirm ? "¿Seguro? Pulsa otra vez" : "Vaciar Papelera", st->empty_confirm);
        button(s, px + 380, py, 130, 36, "Guardar ahora", 0);
        if (st->msg[0] && st->tab == 6) text(s, &F16, px, py + 50, st->msg, C_TXT2);
    } else if (st->tab == 5) {
        const char *nm[12]; int n = ui_users(nm);
        for (int i = 0; i < n; i++) {
            rrect(s, px, py, 420, 40, 10, C_PANEL2, 255);
            text(s, &F16, px + 14, py + 11, nm[i], C_TXT);
            text(s, &F16, px + 200, py + 11, i == 0 ? "administrador" : "usuario", C_TXT3);
            if (i) text(s, &F16, px + 420 - 14 - text_w(&F16, "Borrar"), py + 11, "Borrar", C_ERR);
            py += 46;
        }
        py += 10;
        text(s, &B16, px, py, "Nuevo usuario", C_TXT); py += 28;
        field(s, px, py, 200, "Nombre", st->name, st->nl, 0, st->focus == 1);
        field(s, px + 220, py, 200, "Contraseña", 0, st->pl, 1, st->focus == 2); py += 70;
        field(s, px, py, 420, "Tu contraseña de administrador (para crear o borrar)", 0, st->al, 1, st->focus == 3); py += 72;
        button(s, px, py, 160, 36, "Crear usuario", 1);
        if (st->msg[0]) text(s, &F16, px + 176, py + 9, st->msg, st->mcol);
        text(s, &F16, px, py + 54, "Cada usuario tiene su carpeta personal. En la pantalla de entrada, elígelo con las flechas.", C_TXT3);
    } else {
        {   // certificados: raíces y webs aceptadas sin verificar
            extern void load_user_roots(void); extern int web_exceptions(const char **); extern const int NROOTS;
            int d = fs_lookup(fs_home(), ".raices"), nu = 0; if (d >= 0) { int k[16]; nu = fs_children(d, k, 16); }
            const char *ex[8]; int ne = web_exceptions(ex);
            text(s, &B16, px, py + 150, "Certificados de las webs", C_TXT);
            ustrcpy(b, itoa_u(n, (u64)NROOTS), 128); ustrcat(b, " autoridades raíz de serie (Mozilla)", 128);
            if (nu) { ustrcat(b, " + ", 128); ustrcat(b, itoa_u(n, (u64)nu), 128); ustrcat(b, " tuyas en ~/.raices", 128); }
            text(s, &F16, px, py + 178, b, C_TXT2);
            if (!ne) text(s, &F16, px, py + 202, "No has abierto ninguna web sin verificar.", C_TXT3);
            else {
                ustrcpy(b, "Abiertas sin verificar (hasta apagar): ", 128);
                for (int i = 0; i < ne; i++) { if (i) ustrcat(b, ", ", 128); ustrcat(b, ex[i], 128); }
                text(s, &F16, px, py + 202, b, 0xF5A524);
                button(s, px, py + 230, 200, 34, "Olvidar esas webs", 0);
            }
        }
        text(s, &F16, px, py, "Cada app solo tiene los permisos que necesita (botón «permisos»", C_TXT2);
        text(s, &F16, px, py + 22, "en cada ventana). Bega Web no puede leer tus archivos.", C_TXT2);
        text(s, &F16, px, py + 56, "Bega Web: sin anuncios ni rastreadores; las cookies de sesión se borran al apagar.", C_TXT2);
        text(s, &F16, px, py + 78, "Mei funciona en tu equipo: no envía nada a internet.", C_TXT2);
        text(s, &F16, px, py + 112, "Contraseña de fábrica: bega.", C_TXT3);
    }
}
void settings_key(struct win *w, int cp, int code) {
    struct settings *st = w->state;
    if (st->tab != 5 || !st->focus) return;
    char *b = st->focus == 1 ? st->name : st->focus == 2 ? st->pw : st->adm; int *l = st->focus == 1 ? &st->nl : st->focus == 2 ? &st->pl : &st->al;
    int max = st->focus == 1 ? 24 : 60;
    if (code == K_BACKSPACE) { if (*l) b[--*l] = 0; }
    else if (code == K_ENTER || code == 15) st->focus = st->focus % 3 + 1;
    else if (cp >= 32 && cp < 127 && *l < max && !(st->focus == 1 && (cp == ':' || cp == '/' || cp == ' '))) { b[(*l)++] = (char)cp; b[*l] = 0; }
    damage_win(w);
}
void settings_click(struct win *w, int x, int y) {
    struct settings *st = w->state;
    if (x < 180) { int i = (y - 12) / 40; if (i >= 0 && i < NTABS) st->tab = i; damage_win(w); return; }
    int px = 204, py = 70;
    if (st->tab == 0) {
        for (int i = 0; i < 6; i++) if (inr(x, y, px + i * 92, py + 30, 80, 54)) ui_set_wallpaper(i == 5 ? 6 : i);
        int ty = py + 30 + 96 + 28;
        { extern int ui_theme_auto, ui_dark_from, ui_dark_to; void ui_set_theme_fade(int, int); void ui_set_theme_auto(int, int, int);
          if (inr(x, y, px, ty, 120, 36)) { ui_set_theme_auto(0, ui_dark_from, ui_dark_to); ui_set_theme_fade(0, ui_accent); }
          else if (inr(x, y, px + 130, ty, 120, 36)) { ui_set_theme_auto(0, ui_dark_from, ui_dark_to); ui_set_theme_fade(1, ui_accent); }
          else if (inr(x, y, px + 260, ty, 140, 36)) ui_set_theme_auto(!ui_theme_auto, ui_dark_from, ui_dark_to);
          else if (ui_theme_auto && inr(x, y, px + 86, ty + 46, 64, 28)) ui_set_theme_auto(1, ui_dark_from + (ui_shift ? -1 : 1), ui_dark_to);
          else if (ui_theme_auto && inr(x, y, px + 176, ty + 46, 64, 28)) ui_set_theme_auto(1, ui_dark_from, ui_dark_to + (ui_shift ? -1 : 1)); }
        int ay = ty + 56 + 28; { extern int ui_theme_auto; if (ui_theme_auto) ay += 44; }
        for (int i = 0; i < 6; i++) if (inr(x, y, px + i * 44, ay, 32, 32)) ui_set_theme(ui_theme, i);
    }
    else if (st->tab == 1) {
        if (inr(x, y, px, py + 36, 150, 36)) ui_set_widgets(!ui_widgets_on);
        static const int LM[4] = { 0, 5, 15, 30 }; extern void ui_set_autolock(int);
        for (int i = 0; i < 4; i++) if (inr(x, y, px + i * 100, py + 190, 90, 34)) ui_set_autolock(LM[i]);
    }
    else if (st->tab == 5) {
        const char *nm[12]; int n = ui_users(nm); int yy = py;
        for (int i = 0; i < n; i++, yy += 46) if (i && inr(x, y, px + 340, yy, 80, 40)) {
            int r = ui_user_del(st->adm, i);
            ustrcpy(st->msg, r == 0 ? "Usuario borrado" : "Escribe abajo tu contraseña de administrador", 80); st->mcol = r == 0 ? C_TXT2 : C_ERR;
            damage_win(w); return;
        }
        yy += 10 + 28;
        if (inr(x, y, px, yy + 22, 200, 36)) st->focus = 1;
        else if (inr(x, y, px + 220, yy + 22, 200, 36)) st->focus = 2;
        else if (inr(x, y, px, yy + 70 + 22, 420, 36)) st->focus = 3;
        else if (inr(x, y, px, yy + 142, 160, 36)) {
            int r = ui_user_add(st->adm, st->name, st->pw);
            ustrcpy(st->msg, r == 0 ? "Usuario creado" : r == -1 ? "Faltan datos (o ya hay 9 usuarios)" : r == -2 ? "Ya existe ese usuario" : "Contraseña de administrador incorrecta", 80);
            st->mcol = r == 0 ? 0x4ADE80 : C_ERR;
            if (r == 0) { st->nl = st->pl = 0; st->name[0] = 0; }
            for (int i = 0; i < 64; i++) { ((volatile char *)st->pw)[i] = 0; ((volatile char *)st->adm)[i] = 0; } st->pl = st->al = 0;
        }
    }
    else if (st->tab == 7) {
        int sx = w->w - 2 - 30 - 52; int v[3] = { ui_contrast, ui_reduce_motion, ui_big_cursor };
        for (int i = 0; i < 3; i++) if (inr(x, y, 200, py + i * 76 - 6, sx - 200 + 60, 60)) { v[i] = !v[i]; ui_set_access(v[0], v[1], v[2]); }
    }
    else if (st->tab == 6) {
        int fi, di, by; fs_count(&fi, &di, &by);
        int k[160]; int nk = fs_children(fs_home(), k, 160); int rows = nk < 8 ? nk : 8;
        int yy = py + 30 + 34 + 36 + 30 + rows * 28 + 14;
        if (inr(x, y, px + 200, yy, 170, 36)) {
            if (!st->empty_confirm) st->empty_confirm = 1;
            else { int t = fs_lookup(fs_home(), "Papelera"), c = 0; if (t >= 0) { int kk[160]; int m = fs_children(t, kk, 160); for (int i = 0; i < m; i++) if (fs_remove(kk[i], 1) == 0) c++; }
                   char z[12]; ustrcpy(st->msg, "Papelera vaciada: ", 80); ustrcat(st->msg, itoa_u(z, (u64)c), 80); ustrcat(st->msg, " borrados para siempre.", 80); st->empty_confirm = 0; fs_mark_dirty(); }
        } else { st->empty_confirm = 0;
            if (inr(x, y, px + 380, yy, 130, 36)) { int r = fs_save(); ustrcpy(st->msg, r == 0 ? "Guardado en el disco." : r == -1 ? "No hay disco donde guardar." : "No se pudo guardar.", 80); } }
    }
    else if (st->tab == 4) {
        extern int web_exceptions(const char **); extern void web_forget_exceptions(void); const char *ex[8];
        if (web_exceptions(ex) && inr(x, y, px, py + 230, 200, 34)) { web_forget_exceptions(); }
    }
    else if (st->tab == 2) {
        int by = py + 28 + 26 * 6 + 40;
        if (inr(x, y, px, by, 130, 36)) ui_system(0);
        else if (inr(x, y, px + 140, by, 130, 36)) ui_system(2);
        else if (inr(x, y, px + 280, by, 130, 36)) ui_system(3);
    }
    damage_win(w);
}

int calc_copy(void *st, char *out, int max) {                   // Ctrl+C en la Calculadora: copia el número de la pantalla
    struct calc *c = st; if (!c) return 0;
    char b[40]; fx_str(c->cur, b); int k = 0; for (int i = 0; b[i] && k < max - 1; i++) if (b[i] != '.') out[k++] = b[i]; out[k] = 0; return k;
}
