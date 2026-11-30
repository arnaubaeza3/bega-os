// Bega OS — dos apps de la Tienda: Tres en raya (contra Bega, que no pierde nunca)
// y Pizarra (dibujar con el ratón y guardar en Imágenes). Creado por Arnau.
#include "ui.h"
#include "fs.h"

void free(void *p);
long png_encode(const u32 *px, int w, int h, int stride, u8 **out);

// =================== Tres en raya ===================
struct ttt { char b[9]; int turn, over, win[3], wins_you, wins_bega, draws, hover; };
static int line_of(const char *b, int *w) {
    static const int L[8][3] = { {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6} };
    for (int i = 0; i < 8; i++) { char c = b[L[i][0]]; if (c && c == b[L[i][1]] && c == b[L[i][2]]) { if (w) { w[0] = L[i][0]; w[1] = L[i][1]; w[2] = L[i][2]; } return c; } }
    return 0;
}
static int full(const char *b) { for (int i = 0; i < 9; i++) if (!b[i]) return 0; return 1; }
static int minimax(char *b, int me, int depth) {                // +: gana Bega (O), -: ganas tú (X)
    int w = line_of(b, 0); if (w == 'O') return 10 - depth; if (w == 'X') return depth - 10; if (full(b)) return 0;
    int best = me ? -100 : 100;
    for (int i = 0; i < 9; i++) if (!b[i]) {
        b[i] = me ? 'O' : 'X'; int v = minimax(b, !me, depth + 1); b[i] = 0;
        if (me ? v > best : v < best) best = v;
    }
    return best;
}
static void ttt_bega(struct ttt *t) {                            // el turno de Bega: la mejor jugada (y entre iguales, al azar)
    int best = -100, pick[9], np = 0;
    for (int i = 0; i < 9; i++) if (!t->b[i]) { t->b[i] = 'O'; int v = minimax(t->b, 0, 1); t->b[i] = 0;
        if (v > best) { best = v; np = 0; } if (v == best) pick[np++] = i; }
    if (np) t->b[pick[(bega_time() >> 10) % (u64)np]] = 'O';
}
static void ttt_check(struct ttt *t) {
    int w = line_of(t->b, t->win);
    if (w == 'X') { t->over = 1; t->wins_you++; } else if (w == 'O') { t->over = 2; t->wins_bega++; } else if (full(t->b)) { t->over = 3; t->draws++; }
}
static void ttt_new(struct ttt *t) { for (int i = 0; i < 9; i++) t->b[i] = 0; t->over = 0; t->turn ^= 1; if (t->turn) ttt_bega(t); }
void ttt_open(struct win *w) { if (!w->state) { struct ttt *t = ui_alloc(sizeof *t); w->state = t; if (t) { t->turn = 1; ttt_new(t); } } }
static void ttt_geom(int ww, int hh, int *gx, int *gy, int *cs) { int c = (hh - 150) / 3; if (c > (ww - 60) / 3) c = (ww - 60) / 3; *cs = c; *gx = (ww - 3 * c) / 2; *gy = 92; }
void ttt_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct ttt *t = w->state; if (!t) return;
    fill(s, x, y, ww, hh, C_PANEL);
    text(s, &B24, x + 24, y + 18, "Tres en raya", C_TXT);
    char m[64], n[12];
    ustrcpy(m, "Tú ", 64); ustrcat(m, itoa_u(n, (u64)t->wins_you), 64); ustrcat(m, "  ·  Bega ", 64); ustrcat(m, itoa_u(n, (u64)t->wins_bega), 64);
    ustrcat(m, "  ·  Empates ", 64); ustrcat(m, itoa_u(n, (u64)t->draws), 64);
    text(s, &F16, x + 24, y + 54, m, C_TXT3);
    int gx, gy, cs; ttt_geom(ww, hh, &gx, &gy, &cs); gx += x; gy += y;
    for (int i = 0; i < 9; i++) {
        int cx = gx + (i % 3) * cs, cy = gy + (i / 3) * cs, win = t->over && t->over < 3 && (i == t->win[0] || i == t->win[1] || i == t->win[2]);
        rrect(s, cx + 6, cy + 6, cs - 12, cs - 12, 18, win ? C_HOVER : C_PANEL2, 255);
        int r = cs / 2 - 26, mx = cx + cs / 2, my = cy + cs / 2;
        if (t->b[i] == 'X') { int th = cs / 14 > 3 ? cs / 14 : 3; for (int k = -r; k <= r; k++) { fill(s, mx + k - th / 2, my + k - th / 2, th, th, C_TXT); fill(s, mx + k - th / 2, my - k - th / 2, th, th, C_TXT); } }
        else if (t->b[i] == 'O') { int th = cs / 14 > 3 ? cs / 14 : 3; rrect(s, mx - r, my - r, 2 * r, 2 * r, r, C_TXT2, 255); rrect(s, mx - r + th, my - r + th, 2 * (r - th), 2 * (r - th), r - th, win ? C_HOVER : C_PANEL2, 255); }
    }
    const char *st = t->over == 1 ? "¡Has ganado! (Bega no se lo cree)" : t->over == 2 ? "Gana Bega. Haz clic para otra." : t->over == 3 ? "Empate. Haz clic para otra." : "Tu turno: eres la X";
    text_c(s, &B16, x + ww / 2, gy + 3 * cs + 18, st, t->over == 1 ? accent : C_TXT);
}
void ttt_click(struct win *w, int x, int y) {
    struct ttt *t = w->state; if (!t) return;
    if (t->over) { ttt_new(t); damage_win(w); return; }
    int gx, gy, cs; ttt_geom(w->w - 2, w->h - TITLE_H - 7, &gx, &gy, &cs);
    if (x < gx || y < gy || x >= gx + 3 * cs || y >= gy + 3 * cs) return;
    int i = (y - gy) / cs * 3 + (x - gx) / cs; if (t->b[i]) return;
    t->b[i] = 'X'; ttt_check(t);
    if (!t->over) { ttt_bega(t); ttt_check(t); }
    damage_win(w);
}
void ttt_key(struct win *w, int cp, int code) { struct ttt *t = w->state; if (t && (cp == 'n' || cp == 'N' || code == K_ENTER)) { ttt_new(t); damage_win(w); } }

// =================== Pizarra ===================
#define PW 1600
#define PH 1000
static const u32 PCOL[8] = { 0x111111, 0xF5F5F5, 0xE5484D, 0xF5A524, 0x30A46C, 0x3E63DD, 0x8E4EC6, 0xD6409F };
static const int PSZ[4] = { 3, 7, 14, 28 };
struct paint { u32 *px; int col, sz, lx, ly, down, erase; char msg[64]; };
void paint_open(struct win *w) {
    if (w->state) return;
    struct paint *p = ui_alloc(sizeof *p); w->state = p; if (!p) return;
    p->px = ui_alloc((u64)PW * PH * 4); p->sz = 1; p->lx = -1;
    if (p->px) for (long i = 0; i < (long)PW * PH; i++) p->px[i] = 0xFFFFFF;
}
#define PTOP 56
static void dab(struct paint *p, int x, int y) {                  // un punto redondo y suave
    int r = PSZ[p->sz] / 2 + (p->erase ? 6 : 0); u32 c = p->erase ? 0xFFFFFF : PCOL[p->col];
    for (int yy = y - r - 1; yy <= y + r + 1; yy++) { if (yy < 0 || yy >= PH) continue;
        for (int xx = x - r - 1; xx <= x + r + 1; xx++) { if (xx < 0 || xx >= PW) continue;
            int dx = xx - x, dy = yy - y, d2 = dx * dx + dy * dy, R2 = r * r;
            if (d2 > (r + 1) * (r + 1)) continue;
            u32 *q = &p->px[(long)yy * PW + xx];
            if (d2 <= R2 - r) *q = c; else *q = mix(*q, c, 140); } }
}
static void stroke_to(struct paint *p, int x, int y) {
    if (p->lx < 0) { dab(p, x, y); p->lx = x; p->ly = y; return; }
    int dx = x - p->lx, dy = y - p->ly, n = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy); n = n / 2 + 1;
    for (int i = 1; i <= n; i++) dab(p, p->lx + dx * i / n, p->ly + dy * i / n);
    p->lx = x; p->ly = y;
}
void paint_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct paint *p = w->state; if (!p || !p->px) return;
    fill(s, x, y, ww, PTOP, C_PANEL);
    for (int i = 0; i < 8; i++) { int cx = x + 18 + i * 34; rrect(s, cx, y + 14, 26, 26, 13, PCOL[i], 255); if (i == p->col && !p->erase) rrect_line(s, cx - 3, y + 11, 32, 32, 16, C_TXT, 255); else rrect_line(s, cx, y + 14, 26, 26, 13, 0xFFFFFF, 30); }
    int sx = x + 18 + 8 * 34 + 14;
    for (int i = 0; i < 4; i++) { int bx = sx + i * 34; rrect(s, bx, y + 12, 30, 30, 8, i == p->sz ? C_HOVER : C_PANEL2, 255); int r = PSZ[i] / 2 + 1; if (r > 11) r = 11; rrect(s, bx + 15 - r, y + 27 - r, 2 * r, 2 * r, r, C_TXT, 255); }
    int ex = sx + 4 * 34 + 14;
    rrect(s, ex, y + 12, 74, 30, 15, p->erase ? C_TXT : C_PANEL2, 255); text_c(s, &F16, ex + 37, y + 18, "Goma", p->erase ? C_BG : C_TXT);
    rrect(s, ex + 82, y + 12, 74, 30, 15, C_PANEL2, 255); text_c(s, &F16, ex + 119, y + 18, "Borrar", C_TXT);
    rrect(s, x + ww - 104, y + 12, 88, 30, 15, C_TXT, 255); text_c(s, &B16, x + ww - 60, y + 18, "Guardar", C_BG);
    if (p->msg[0]) text(s, &F16, ex + 172, y + 18, p->msg, C_TXT3);
    Surf src; s_init(&src, p->px, PW, PH, PW);
    int cw = ww < PW ? ww : PW, ch = hh - PTOP < PH ? hh - PTOP : PH;
    if (cw > 0 && ch > 0) blit(s, x, y + PTOP, &src, 0, 0, cw, ch);
}
static void paint_save(struct paint *p, int w, int h) {
    if (w > PW) w = PW; if (h > PH) h = PH; if (w < 8 || h < 8) return;
    u8 *png = 0; long n = png_encode(p->px, w, h, PW, &png);
    if (n <= 0 || !png) { ustrcpy(p->msg, "No hay memoria para guardarla.", 64); return; }
    int hm = fs_home(), e; int d = fs_lookup(hm, "Imágenes"); if (d < 0) d = fs_create(hm, "Imágenes", 1, &e);
    char nm[64] = "Dibujo "; char t[16]; clock_str(t, 1); for (int i = 0; t[i]; i++) if (t[i] == ':') t[i] = '.';
    ustrcat(nm, t, 64); ustrcat(nm, ".png", 64);
    int f = d >= 0 ? fs_create(d, nm, 0, &e) : -1;
    if (f >= 0 && fs_write(f, (const char *)png, (int)n, 0) >= 0) { fs_mark_dirty(); ustrcpy(p->msg, "Guardado en Imágenes", 64); notify("Pizarra", nm); }
    else ustrcpy(p->msg, "No se pudo guardar.", 64);
    free(png);
}
void paint_click(struct win *w, int x, int y) {
    struct paint *p = w->state; if (!p || !p->px) return;
    if (y < PTOP) {
        p->msg[0] = 0;
        if (y >= 10 && y < 44) {
            for (int i = 0; i < 8; i++) if (x >= 18 + i * 34 && x < 18 + i * 34 + 30) { p->col = i; p->erase = 0; }
            int sx = 18 + 8 * 34 + 14; for (int i = 0; i < 4; i++) if (x >= sx + i * 34 && x < sx + i * 34 + 30) p->sz = i;
            int ex = sx + 4 * 34 + 14;
            if (x >= ex && x < ex + 74) p->erase = !p->erase;
            if (x >= ex + 82 && x < ex + 156) for (long i = 0; i < (long)PW * PH; i++) p->px[i] = 0xFFFFFF;
            if (x >= w->w - 2 - 104 && x < w->w - 2 - 16) paint_save(p, w->w - 2, w->h - TITLE_H - 7 - PTOP);
        }
        p->lx = -1; damage_win(w); return;
    }
    p->lx = -1; stroke_to(p, x, y - PTOP); damage_win(w);
}
void paint_drag(struct win *w, int x, int y) {
    struct paint *p = w->state; if (!p || !p->px || y < PTOP) { if (p) p->lx = -1; return; }
    stroke_to(p, x, y - PTOP);
    damage(w->x + 1, w->y + TITLE_H + 1 + PTOP, w->w - 2, w->h - TITLE_H - 7 - PTOP);
}
void paint_key(struct win *w, int cp, int code) { (void)w; (void)cp; (void)code; }

// =================== Copias de seguridad (1.23) ===================
// Lista de copias a la izquierda; a la derecha, los archivos de la copia elegida.
// Hacer copia, recuperar un archivo suelto o volver a como estaba todo (con una copia previa por si acaso).
#define BK_MAXF 400
struct bkapp {
    struct fs_backup L[FS_NBACK]; int n, sel, fsel, nf, scroll, confirm, loaded;
    char (*paths)[FS_PATHMAX]; int *sizes; char msg[120];
};
static void bk_date(u64 t, char *o, int max) {                  // «lun 30 nov, 08:12»
    static const char *wd[] = { "jue", "vie", "sáb", "dom", "lun", "mar", "mié" };
    static const char *mo[] = { "ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic" };
    long z = (long)(t / 86400) + 719468, era = z / 146097; long doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    char n[8]; o[0] = 0; ustrcat(o, wd[(t / 86400) % 7], max); ustrcat(o, " ", max); ustrcat(o, itoa_u(n, (u64)d), max); ustrcat(o, " ", max); ustrcat(o, mo[m - 1], max);
    ustrcat(o, ", ", max); u64 h = t / 3600 % 24, mi = t / 60 % 60; char hm[6] = { (char)('0' + h / 10), (char)('0' + h % 10), ':', (char)('0' + mi / 10), (char)('0' + mi % 10), 0 }; ustrcat(o, hm, max);
}
static void bk_size(u32 b, char *o, int max) {
    char n[16]; o[0] = 0;
    if (b < 1024) { ustrcat(o, itoa_u(n, b), max); ustrcat(o, " B", max); }
    else if (b < (1u << 20)) { ustrcat(o, itoa_u(n, (b + 512) >> 10), max); ustrcat(o, " KB", max); }
    else { u32 t = (u32)((u64)b * 10 >> 20); ustrcat(o, itoa_u(n, t / 10), max); ustrcat(o, ",", max); ustrcat(o, itoa_u(n, t % 10), max); ustrcat(o, " MB", max); }
}
static void bk_reload(struct bkapp *a) {
    a->n = fs_backup_list(a->L); if (a->sel >= a->n) a->sel = a->n - 1; if (a->sel < 0 && a->n) a->sel = 0;
    a->nf = 0; a->fsel = -1; a->scroll = 0; a->confirm = 0;
    if (a->sel >= 0 && a->paths) { int r = fs_backup_files(a->L[a->sel].slot, a->paths, a->sizes, BK_MAXF); a->nf = r < 0 ? 0 : r; if (r < 0) ustrcpy(a->msg, "Esa copia no se puede leer.", 120); }
    a->loaded = 1;
}
void backup_open(struct win *w) {
    if (!w->state) { struct bkapp *a = ui_alloc(sizeof *a); w->state = a; if (!a) return;
        a->paths = ui_alloc(sizeof(char[FS_PATHMAX]) * BK_MAXF); a->sizes = ui_alloc(sizeof(int) * BK_MAXF); a->sel = 0; }
    struct bkapp *a = w->state; a->msg[0] = 0; bk_reload(a);
}
#define BK_LW 280
void backup_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct bkapp *a = w->state; if (!a) return;
    if (!a->loaded) bk_reload(a);
    fill(s, x, y, ww, hh, C_PANEL);
    text(s, &B24, x + 24, y + 20, "Copias de seguridad", C_TXT);
    int ns = fs_backup_slots();
    char st[120];
    if (!ns) ustrcpy(st, "Hace falta un disco para guardar copias. Sin disco, los archivos duran hasta que apagas.", 120);
    else if (!a->n) ustrcpy(st, "Aún no hay copias. La primera se hace sola hoy, o pulsa «Hacer copia ahora».", 120);
    else { char d[40]; bk_date(a->L[0].time, d, 40); ustrcpy(st, "Última copia: ", 120); ustrcat(st, d, 120); ustrcat(st, " · caben ", 120); char n[8]; ustrcat(st, itoa_u(n, (u64)ns), 120); ustrcat(st, ", la más vieja deja sitio a la nueva", 120); }
    text(s, &F16, x + 24, y + 56, a->msg[0] ? a->msg : st, a->msg[0] ? C_TXT : C_TXT3);
    // botones de arriba
    int by = y + 88;
    rrect(s, x + 24, by, 180, 34, 17, ns ? C_TXT : C_PANEL2, 255); text_c(s, &B16, x + 114, by + 8, "Hacer copia ahora", ns ? C_BG : C_TXT3);
    int au = cfg_get("copia_auto", 1);
    rrect(s, x + 216, by, 210, 34, 17, C_PANEL2, 255);
    rrect(s, x + 228, by + 9, 30, 16, 8, au ? (ui_accent ? accent : 0x34C27A) : C_LINE, 255); rrect(s, x + (au ? 244 : 230), by + 11, 12, 12, 6, 0xFFFFFF, 255);
    text(s, &F16, x + 268, by + 8, "Copia diaria sola", C_TXT);
    // lista de copias
    int ly = y + 140, lh = hh - 140 - 64;
    fill(s, x + 24, ly, BK_LW, lh, C_BG); round_corners(s, x + 24, ly, BK_LW, lh, 12, C_PANEL);
    for (int i = 0; i < a->n && 12 + i * 62 + 56 < lh; i++) {
        int cy = ly + 8 + i * 62, sel = i == a->sel;
        if (sel) rrect(s, x + 32, cy, BK_LW - 16, 56, 10, C_HOVER, 255);
        char d[40], z[24], line[64], n[8]; bk_date(a->L[i].time, d, 40);
        u64 nd = ui_now_secs() / 86400, bd = a->L[i].time / 86400;
        if (nd == bd || nd == bd + 1) { char hm[8]; ustrcpy(hm, d + ustrlen(d) - 5, 8); ustrcpy(d, nd == bd ? "Hoy, " : "Ayer, ", 40); ustrcat(d, hm, 40); }
        text(s, &B16, x + 46, cy + 8, d, C_TXT);
        if (i == 0) { int tw = text_w(&B16, d); rrect(s, x + 54 + tw, cy + 8, 84, 20, 10, accent, 60); text_c(s, &F16, x + 96 + tw, cy + 9, "reciente", C_TXT2); }
        line[0] = 0;
        ustrcat(line, itoa_u(n, (u64)a->L[i].files), 64); ustrcat(line, " archivos · ", 64); bk_size(a->L[i].bytes, z, 24); ustrcat(line, z, 64);
        text(s, &F16, x + 46, cy + 30, line, C_TXT2);
    }
    // archivos de la copia
    int rx = x + 24 + BK_LW + 16, rw = ww - (rx - x) - 24;
    fill(s, rx, ly, rw, lh, C_BG); round_corners(s, rx, ly, rw, lh, 12, C_PANEL);
    if (a->sel >= 0 && a->n) {
        int rows = (lh - 16) / 30;
        for (int i = 0; i < rows && a->scroll + i < a->nf; i++) {
            int k = a->scroll + i, ry = ly + 8 + i * 30;
            if (k == a->fsel) rrect(s, rx + 6, ry, rw - 12, 28, 8, C_HOVER, 255);
            Surf c = *s; c.cx0 = rx + 14 > c.cx0 ? rx + 14 : c.cx0; c.cx1 = rx + rw - 90 < c.cx1 ? rx + rw - 90 : c.cx1;
            text(&c, &F16, rx + 16, ry + 5, a->paths[k], k == a->fsel ? C_TXT : C_TXT2);
            char z[24]; bk_size((u32)a->sizes[k], z, 24); text(s, &F16, rx + rw - 16 - text_w(&F16, z), ry + 5, z, C_TXT3);
        }
        if (!a->nf) text(s, &F16, rx + 16, ly + 14, "Esta copia no tiene archivos.", C_TXT3);
    } else text_c(s, &F16, rx + rw / 2, ly + lh / 2 - 8, ns ? "Elige una copia para ver lo que guarda." : "Conecta un disco a Bega para usar copias.", C_TXT3);
    // botones de abajo
    int fy = y + hh - 50;
    int canf = a->fsel >= 0, cana = a->sel >= 0 && a->n;
    rrect(s, rx, fy, 190, 34, 17, canf ? C_TXT : C_PANEL2, 255); text_c(s, &B16, rx + 95, fy + 8, "Recuperar archivo", canf ? C_BG : C_TXT3);
    rrect(s, rx + 200, fy, 200, 34, 17, a->confirm ? 0xE5484D : C_PANEL2, 255);
    text_c(s, &B16, rx + 300, fy + 8, a->confirm ? "¿Seguro? Pulsa otra vez" : "Volver a esta copia", a->confirm ? 0xFFFFFF : cana ? C_TXT : C_TXT3);
    rrect(s, rx + 410, fy, 96, 34, 17, C_PANEL2, 255); text_c(s, &F16, rx + 458, fy + 8, "Borrar", cana ? C_TXT2 : C_TXT3);
}
void backup_click(struct win *w, int x, int y) {
    struct bkapp *a = w->state; if (!a) return;
    int ww = w->w - 2, hh = w->h - TITLE_H - 7, ns = fs_backup_slots();
    int by = 88, ly = 140, lh = hh - 140 - 64, rx = 24 + BK_LW + 16, rw = ww - rx - 24, fy = hh - 50;
    int was = a->confirm; a->confirm = 0;
    if (y >= by && y < by + 34) {
        if (x >= 24 && x < 204 && ns) { ustrcpy(a->msg, "Haciendo la copia…", 120); damage_win(w);
            int r = fs_backup_make(-1); ustrcpy(a->msg, r ? (r == -2 ? "No cabe: hay demasiados datos para una copia." : "No se pudo escribir en el disco.") : "Copia hecha.", 120); a->sel = 0; bk_reload(a); }
        else if (x >= 216 && x < 426) cfg_set("copia_auto", !cfg_get("copia_auto", 1));
    }
    else if (x >= 24 && x < 24 + BK_LW && y >= ly && y < ly + lh) {
        int i = (y - ly - 8) / 62; if (i >= 0 && i < a->n && i != a->sel) { a->sel = i; a->msg[0] = 0; bk_reload(a); }
    }
    else if (x >= rx && x < rx + rw && y >= ly && y < ly + lh) {
        int i = (y - ly - 8) / 30 + a->scroll; if (i >= 0 && i < a->nf) a->fsel = i;
    }
    else if (y >= fy && y < fy + 34 && a->sel >= 0 && a->n) {
        int k = a->L[a->sel].slot;
        if (x >= rx && x < rx + 190 && a->fsel >= 0) {
            char got[FS_PATHMAX]; int r = fs_backup_restore_file(k, a->paths[a->fsel], got, FS_PATHMAX);
            if (!r) { ustrcpy(a->msg, "Recuperado en ", 120); ustrcat(a->msg, got, 120); } else ustrcpy(a->msg, "No se pudo recuperar ese archivo.", 120);
        }
        else if (x >= rx + 200 && x < rx + 400) {
            if (!was) a->confirm = 1;
            else { ustrcpy(a->msg, "Restaurando…", 120); damage_win(w); int r = fs_backup_restore_all(k);
                ustrcpy(a->msg, r ? "No se pudo restaurar: la copia está dañada." : "Hecho: todo está como en esa copia (y lo de antes, guardado en otra).", 120);
                extern void ui_damage_all(void); ui_damage_all(); a->sel = 0; bk_reload(a); if (!r) ustrcpy(a->msg, "Hecho: todo está como en esa copia. Lo de antes quedó en otra copia.", 120); }
        }
        else if (x >= rx + 410 && x < rx + 506) { fs_backup_delete(k); ustrcpy(a->msg, "Copia borrada.", 120); bk_reload(a); }
    }
    damage_win(w);
}
void backup_scroll(struct win *w, int d) {
    struct bkapp *a = w->state; if (!a) return;
    a->scroll += d > 0 ? 3 : -3; if (a->scroll > a->nf - 5) a->scroll = a->nf - 5; if (a->scroll < 0) a->scroll = 0; damage_win(w);
}
void backup_key(struct win *w, int cp, int code) {
    struct bkapp *a = w->state; if (!a) return; (void)cp;
    if (code == K_DOWN && a->fsel + 1 < a->nf) a->fsel++; else if (code == K_UP && a->fsel > 0) a->fsel--; else return;
    damage_win(w);
}
// Copia diaria automática: la llama la interfaz cada minuto
void backup_auto_tick(void) {
    static u64 last_try;
    u64 now = ui_now_secs(); if (!now || now - last_try < 600) return;   // como mucho un intento cada 10 minutos
    if (!fs_backup_slots() || !cfg_get("copia_auto", 1)) return;
    last_try = now;
    struct fs_backup L[FS_NBACK]; int n = fs_backup_list(L);
    if (n && now - L[0].time < 24 * 3600) return;
    if (!fs_backup_make(-1)) notify("Copia de seguridad hecha", "Tus archivos están a salvo. Ábrela en «Copias».");
}
