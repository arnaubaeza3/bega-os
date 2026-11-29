// Bega OS — Solitario (Klondike, robando de una en una). Se instala desde la Tienda.
// Clic en una carta para elegirla y clic donde quieres ponerla; clic otra vez en la misma
// carta la manda a su montón de palo si puede. Creado por Arnau.
#include "ui.h"

#define CW 92
#define CH 128
#define GAP 14
#define TOPY 16
#define TABY 168
struct sol {
    u8 stock[52], waste[52], found[4][13], tab[7][20];
    int ns, nw, nf[4], nt[7], down[7];          // down: cuántas boca abajo en cada columna
    int sel_kind, sel_col, sel_idx;              // 0 nada, 1 descarte, 2 montón de palo, 3 columna
    int moves, won; u64 t0;
};
static u32 srng;
static u32 srnd(void) { if (!srng) srng = (u32)bega_time() | 1; srng ^= srng << 13; srng ^= srng >> 17; srng ^= srng << 5; return srng; }
static int suit(int c) { return c / 13; }
static int rank(int c) { return c % 13; }
static int red(int c) { return suit(c) == 1 || suit(c) == 2; }
static void deal(struct sol *g) {
    u8 d[52]; for (int i = 0; i < 52; i++) d[i] = (u8)i;
    for (int i = 51; i > 0; i--) { int j = (int)(srnd() % (u32)(i + 1)); u8 t = d[i]; d[i] = d[j]; d[j] = t; }
    int k = 0;
    for (int c = 0; c < 7; c++) { g->nt[c] = c + 1; g->down[c] = c; for (int i = 0; i <= c; i++) g->tab[c][i] = d[k++]; }
    g->ns = 0; while (k < 52) g->stock[g->ns++] = d[k++];
    g->nw = 0; for (int f = 0; f < 4; f++) g->nf[f] = 0;
    g->sel_kind = 0; g->moves = 0; g->won = 0; g->t0 = bega_time();
}
void sol_open(struct win *w) { if (!w->state) { w->state = ui_alloc(sizeof(struct sol)); deal(w->state); } }

// ---- dibujo de las cartas ----
static void disc(Surf *s, int cx, int cy, int r, u32 c) { rrect(s, cx - r, cy - r, 2 * r + 1, 2 * r + 1, r, c, 255); }
static void tri(Surf *s, int cx, int top, int h, int half, u32 c, int down) {   // triángulo (hacia abajo o hacia arriba)
    for (int i = 0; i < h; i++) { int w2 = down ? half - half * i / h : half * i / h; fill(s, cx - w2, top + i, 2 * w2 + 1, 1, c); }
}
static void pip(Surf *s, int st, int cx, int cy, int r, u32 c) {   // ♠ ♥ ♦ ♣ dibujados a mano
    if (st == 1) { disc(s, cx - r / 2, cy - r / 3, r / 2, c); disc(s, cx + r / 2, cy - r / 3, r / 2, c); tri(s, cx, cy - r / 4, r, r, c, 1); }
    else if (st == 2) { tri(s, cx, cy - r, r, r * 3 / 4, c, 0); tri(s, cx, cy, r, r * 3 / 4, c, 1); }
    else if (st == 0) { tri(s, cx, cy - r, r, r, c, 0); disc(s, cx - r / 2, cy + r / 4, r / 2, c); disc(s, cx + r / 2, cy + r / 4, r / 2, c); fill(s, cx - 1, cy, 3, r, c); }
    else { disc(s, cx, cy - r / 2, r / 2, c); disc(s, cx - r / 2, cy + r / 6, r / 2, c); disc(s, cx + r / 2, cy + r / 6, r / 2, c); fill(s, cx - 1, cy, 3, r, c); }
}
static const char *RK[13] = { "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
static void card(Surf *s, int x, int y, int c, int up, int sel) {
    if (!up) {                                                     // reverso
        rrect(s, x, y, CW, CH, 10, 0x2F4A8A, 255); rrect_line(s, x, y, CW, CH, 10, 0xFFFFFF, 60);
        rrect_line(s, x + 6, y + 6, CW - 12, CH - 12, 6, 0xFFFFFF, 40);
        return;
    }
    rrect(s, x, y, CW, CH, 10, 0xFAFAF7, 255); rrect_line(s, x, y, CW, CH, 10, sel ? 0xFFC107 : 0x000000, sel ? 255 : 60);
    if (sel) rrect_line(s, x + 1, y + 1, CW - 2, CH - 2, 9, 0xFFC107, 255);
    u32 col = red(c) ? 0xD32F2F : 0x1F1F24;
    text(s, &B16, x + 8, y + 6, RK[rank(c)], col);
    pip(s, suit(c), x + CW - 16, y + 16, 7, col);
    pip(s, suit(c), x + CW / 2, y + CH / 2 + 8, 16, col);
}
static void slot(Surf *s, int x, int y, const char *t) { rrect_line(s, x, y, CW, CH, 10, 0xFFFFFF, 50); if (t) text_c(s, &F16, x + CW / 2, y + CH / 2 - 9, t, 0x9FBFA5); }
static int colx(int i) { return 20 + i * (CW + GAP); }
static int tab_y(struct sol *g, int c, int i) { int y = TABY; for (int k = 0; k < i; k++) y += k < g->down[c] ? 16 : 28; return y; }
void sol_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct sol *g = w->state; if (!g) return;
    fill(s, x, y, ww, hh, 0x1E5631);                               // tapete verde
    if (g->ns) card(s, x + colx(0), y + TOPY, 0, 0, 0); else slot(s, x + colx(0), y + TOPY, "Girar");
    if (g->nw) card(s, x + colx(1), y + TOPY, g->waste[g->nw - 1], 1, g->sel_kind == 1); else slot(s, x + colx(1), y + TOPY, 0);
    for (int f = 0; f < 4; f++) {
        if (g->nf[f]) card(s, x + colx(3 + f), y + TOPY, g->found[f][g->nf[f] - 1], 1, g->sel_kind == 2 && g->sel_col == f);
        else { slot(s, x + colx(3 + f), y + TOPY, 0); pip(s, f, x + colx(3 + f) + CW / 2, y + TOPY + CH / 2, 14, 0x3E7A50); }
    }
    for (int c = 0; c < 7; c++) {
        if (!g->nt[c]) slot(s, x + colx(c), y + TABY, "K");
        for (int i = 0; i < g->nt[c]; i++) card(s, x + colx(c), y + tab_y(g, c, i), g->tab[c][i], i >= g->down[c], g->sel_kind == 3 && g->sel_col == c && i >= g->sel_idx);
    }
    char b[96], n[16]; ustrcpy(b, "Movimientos: ", 96); ustrcat(b, itoa_u(n, (u64)g->moves), 96); ustrcat(b, "   ·   N: nueva partida", 96);
    text(s, &F16, x + 20, y + hh - 30, b, 0xCFE3D4);
    if (g->won) {
        int bw = 420, bx = x + (ww - bw) / 2, by = y + hh / 2 - 60;
        rrect(s, bx, by, bw, 120, 20, 0x000000, 170);
        text_c(s, &B24, x + ww / 2, by + 26, "¡Has ganado!", 0xFFFFFF);
        u64 sec = (bega_time() - g->t0) / 1000000000ull; ustrcpy(b, itoa_u(n, (u64)g->moves), 96); ustrcat(b, " movimientos · ", 96); ustrcat(b, itoa_u(n, sec / 60), 96); ustrcat(b, " min ", 96); ustrcat(b, itoa_u(n, sec % 60), 96); ustrcat(b, " s · pulsa N", 96);
        text_c(s, &F16, x + ww / 2, by + 70, b, 0xDDDDDD);
    }
}
// ---- reglas ----
static int sel_card(struct sol *g) {
    if (g->sel_kind == 1) return g->nw ? g->waste[g->nw - 1] : -1;
    if (g->sel_kind == 2) return g->nf[g->sel_col] ? g->found[g->sel_col][g->nf[g->sel_col] - 1] : -1;
    if (g->sel_kind == 3) return g->tab[g->sel_col][g->sel_idx];
    return -1;
}
static int sel_count(struct sol *g) { return g->sel_kind == 3 ? g->nt[g->sel_col] - g->sel_idx : 1; }
static void take(struct sol *g) {                                 // quita lo elegido de su sitio
    if (g->sel_kind == 1) g->nw--;
    else if (g->sel_kind == 2) g->nf[g->sel_col]--;
    else if (g->sel_kind == 3) g->nt[g->sel_col] = g->sel_idx;     // (la nueva de arriba se vuelve al final del clic)
}
static int to_found(struct sol *g, int f) {
    int c = sel_card(g); if (c < 0 || sel_count(g) != 1) return 0;
    if (suit(c) != f) return 0;
    if (rank(c) != g->nf[f]) return 0;
    take(g); g->found[f][g->nf[f]++] = (u8)c; return 1;
}
static int to_tab(struct sol *g, int col) {
    int c = sel_card(g); if (c < 0) return 0;
    if (g->sel_kind == 3 && g->sel_col == col) return 0;
    if (g->nt[col]) { int top = g->tab[col][g->nt[col] - 1]; if (red(top) == red(c) || rank(top) != rank(c) + 1) return 0; }
    else if (rank(c) != 12) return 0;                              // en un hueco solo cabe un rey
    if (g->nt[col] + sel_count(g) > 20) return 0;
    u8 buf[20]; int n = sel_count(g);
    for (int i = 0; i < n; i++) buf[i] = g->sel_kind == 3 ? g->tab[g->sel_col][g->sel_idx + i] : (u8)c;
    take(g); for (int i = 0; i < n; i++) g->tab[col][g->nt[col]++] = buf[i];
    return 1;
}
static void check_win(struct sol *g) { int t = 0; for (int f = 0; f < 4; f++) t += g->nf[f]; if (t == 52) g->won = 1; }
static int hit_tab(struct sol *g, int c, int y) {                 // qué carta de la columna c está bajo y (-1 ninguna)
    for (int i = g->nt[c] - 1; i >= 0; i--) { int ty = tab_y(g, c, i); if (y >= ty && y < ty + CH) return i; }
    return -1;
}
void sol_click(struct win *w, int x, int y) {
    struct sol *g = w->state; if (!g || g->won) return;
    int col = -1; for (int i = 0; i < 7; i++) if (x >= colx(i) && x < colx(i) + CW) col = i;
    if (col < 0) { g->sel_kind = 0; damage_win(w); return; }
    if (y >= TOPY && y < TOPY + CH) {
        if (col == 0) {                                            // mazo: robar una (o dar la vuelta al descarte)
            if (g->ns) g->waste[g->nw++] = g->stock[--g->ns];
            else { while (g->nw) g->stock[g->ns++] = g->waste[--g->nw]; }
            g->sel_kind = 0; g->moves++;
        } else if (col == 1) {
            if (g->sel_kind == 1) { int ok = 0; for (int f = 0; f < 4 && !ok; f++) ok = to_found(g, f); if (ok) g->moves++; g->sel_kind = 0; }
            else if (g->nw) g->sel_kind = 1;
        } else if (col >= 3) {
            int f = col - 3;
            if (g->sel_kind && !(g->sel_kind == 2 && g->sel_col == f)) { if (to_found(g, f)) g->moves++; g->sel_kind = 0; }
            else if (g->sel_kind == 2) g->sel_kind = 0;
            else if (g->nf[f]) { g->sel_kind = 2; g->sel_col = f; }
        }
    } else if (y >= TABY) {
        int i = hit_tab(g, col, y);
        if (g->sel_kind == 3 && g->sel_col == col && i >= g->sel_idx && i == g->nt[col] - 1 && g->sel_idx == i) {   // otra vez la misma: a su palo
            int ok = 0; for (int f = 0; f < 4 && !ok; f++) ok = to_found(g, f); if (ok) g->moves++; g->sel_kind = 0;
        } else if (g->sel_kind) { if (to_tab(g, col)) g->moves++; g->sel_kind = 0; }
        else if (i >= 0 && i >= g->down[col]) { g->sel_kind = 3; g->sel_col = col; g->sel_idx = i; }
        else if (i >= 0 && i == g->nt[col] - 1 && i < g->down[col]) { g->down[col] = i; }   // dar la vuelta a la de arriba
    }
    for (int c = 0; c < 7; c++) if (g->nt[c] && g->down[c] >= g->nt[c]) g->down[c] = g->nt[c] - 1;   // la última siempre boca arriba
    check_win(g); damage_win(w);
}
void sol_key(struct win *w, int cp, int code) {
    struct sol *g = w->state; (void)code; if (!g) return;
    if (cp == 'n' || cp == 'N') { deal(g); damage_win(w); }
    else if (code == K_ESC) { g->sel_kind = 0; damage_win(w); }
}
