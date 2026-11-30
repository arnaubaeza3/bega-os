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
