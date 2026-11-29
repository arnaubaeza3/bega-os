// Bega OS — Tienda de apps y los juegos que instala: Serpiente, 2048 y Buscaminas.
// Lo instalado se guarda con los ajustes (fs_set[5]) y aparece en el dock y el lanzador.
// Creado por Arnau.
#include "ui.h"
#include "fs.h"

static u32 rng;
static u32 rnd(void) { if (!rng) rng = (u32)bega_time() | 1; rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static u64 ms(void) { return bega_time() / 1000000ull; }

// ---------------- Catálogo ----------------
struct item { int app; const char *name, *desc, *size; };
static const struct item CAT[] = {
    { APP_SNAKE, "Serpiente", "El clásico: come, crece y no te muerdas. Flechas para moverte, espacio para pausar.", "9 KB" },
    { APP_2048,  "2048", "Desliza las fichas con las flechas y junta números iguales hasta llegar a 2048.", "7 KB" },
    { APP_MINES, "Buscaminas", "Descubre las casillas sin pisar ninguna de las 10 minas. Marca con banderas.", "8 KB" },
};
#define NCAT 3
static int bit_of(int a) { for (int i = 0; i < NCAT; i++) if (CAT[i].app == a) return 1 << i; return 0; }
int app_installed(int a) { int b = bit_of(a); return !b || (fs_set[5] & b); }
static void set_installed(int a, int on) {
    int b = bit_of(a); if (on) fs_set[5] |= b; else { fs_set[5] &= ~b; win_close(a); }
    fs_mark_dirty(); extern void ui_dock_changed(void); ui_dock_changed();
}

struct store { int sel; char msg[96]; };
void store_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct store)); }
#define SROW 96
void store_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct store *st = w->state; if (!st) return;
    fill(s, x, y, ww, hh, C_PANEL);
    text(s, &B24, x + 24, y + 18, "Tienda", C_TXT);
    text(s, &F16, x + 24, y + 52, "Apps para Bega. Se instalan al momento y no usan la red.", C_TXT3);
    for (int i = 0; i < NCAT; i++) {
        int ry = y + 88 + i * SROW, inst = app_installed(CAT[i].app);
        rrect(s, x + 16, ry, ww - 32, SROW - 12, 14, C_PANEL2, 255);
        icon(s, CAT[i].app + 1, x + 30, ry + 14, 56);
        text(s, &B16, x + 100, ry + 14, CAT[i].name, C_TXT);
        text(s, &F16, x + 100 + text_w(&B16, CAT[i].name) + 10, ry + 14, CAT[i].size, C_TXT3);
        // descripción en dos líneas como mucho
        char d[120]; ustrcpy(d, CAT[i].desc, 120); int maxw = ww - 32 - 100 - 150, n = ustrlen(d), cut = n;
        while (cut > 0 && text_w(&F16, d) > maxw) { cut--; while (cut > 0 && d[cut] != ' ') cut--; d[cut] = 0; }
        text(s, &F16, x + 100, ry + 38, d, C_TXT2);
        if (cut < n) { char e[120]; ustrcpy(e, CAT[i].desc + cut + 1, 120); while (text_w(&F16, e) > maxw) { int l = ustrlen(e); e[l - 4] = '.'; e[l - 3] = '.'; e[l - 2] = '.'; e[l - 1] = 0; } text(s, &F16, x + 100, ry + 58, e, C_TXT2); }
        int bx = x + ww - 16 - 130, by = ry + 14;
        if (inst) {
            rrect(s, bx, by, 112, 30, 15, C_TXT, 255); text_c(s, &B16, bx + 56, by + 6, "Abrir", C_BG);
            text_c(s, &F16, bx + 56, by + 40, "Desinstalar", C_TXT3);
        } else { rrect(s, bx, by, 112, 30, 15, accent == C_TXT ? C_HOVER : accent, 255); text_c(s, &B16, bx + 56, by + 6, "Instalar", C_TXT); }
    }
    if (st->msg[0]) text(s, &F16, x + 24, y + hh - 34, st->msg, C_TXT3);
}
void store_click(struct win *w, int x, int y) {
    struct store *st = w->state; if (!st) return;
    int ww = w->w - 2;
    for (int i = 0; i < NCAT; i++) {
        int ry = 88 + i * SROW, bx = ww - 16 - 130, by = ry + 14;
        if (x < bx || x >= bx + 112) continue;
        int inst = app_installed(CAT[i].app);
        if (y >= by && y < by + 30) {
            if (inst) win_open(CAT[i].app);
            else { set_installed(CAT[i].app, 1); ustrcpy(st->msg, CAT[i].name, 96); ustrcat(st->msg, " instalada: ya está en el dock.", 96); notify("Tienda", st->msg); }
        } else if (inst && y >= by + 36 && y < by + 60) { set_installed(CAT[i].app, 0); ustrcpy(st->msg, CAT[i].name, 96); ustrcat(st->msg, " desinstalada.", 96); }
    }
    damage_win(w);
}
// Para Mei: «instala el buscaminas»
int store_install_by_name(const char *n) {
    for (int i = 0; i < NCAT; i++) { const char *a = CAT[i].name; int k = 0; while (a[k] && ((a[k] | 32) == n[k])) k++; if (!a[k]) { if (!app_installed(CAT[i].app)) set_installed(CAT[i].app, 1); return CAT[i].app; } }
    return -1;
}

static int best_get(int slot) { return fs_set[6] >> (slot * 16) & 0xFFFF; }
static void best_put(int slot, int v) { if (v > 0xFFFF) v = 0xFFFF; if (v <= best_get(slot)) return; fs_set[6] = (fs_set[6] & ~(0xFFFF << (slot * 16))) | (v << (slot * 16)); fs_mark_dirty(); }

#define MN 9
#define NMINES 10
#define MC 40
struct mines { u8 mine[MN * MN], open[MN * MN], flag[MN * MN]; int started, lost, won, flagmode, left; u64 t0, t1; };
static struct win *MW;
// ---------------- Serpiente ----------------
#define SW 26
#define SH 18
#define CS 22
struct snake { u8 bx[SW * SH], by[SW * SH]; int len, head, dir, ndir, fx, fy, score, dead, paused; u64 last; struct win *w; };
static struct snake *SN;
static void sn_food(struct snake *g) {
    for (;;) { int x = (int)(rnd() % SW), y = (int)(rnd() % SH), hit = 0;
        for (int i = 0; i < g->len; i++) { int k = (g->head - i + SW * SH) % (SW * SH); if (g->bx[k] == x && g->by[k] == y) hit = 1; }
        if (!hit) { g->fx = x; g->fy = y; return; } }
}
static void sn_reset(struct snake *g) {
    g->len = 4; g->head = 3; for (int i = 0; i < 4; i++) { g->bx[i] = (u8)(6 + i); g->by[i] = SH / 2; }
    g->dir = g->ndir = 0; g->score = 0; g->dead = 0; g->paused = 2; g->last = ms(); sn_food(g);
}
void snake_open(struct win *w) { if (!w->state) { SN = w->state = ui_alloc(sizeof(struct snake)); sn_reset(SN); } SN->w = w; }
static void sn_step(struct snake *g) {
    g->dir = g->ndir;
    int hx = g->bx[g->head], hy = g->by[g->head];
    hx += g->dir == 0 ? 1 : g->dir == 2 ? -1 : 0; hy += g->dir == 1 ? 1 : g->dir == 3 ? -1 : 0;
    if (hx < 0 || hy < 0 || hx >= SW || hy >= SH) { g->dead = 1; best_put(0, g->score); return; }
    int grow = hx == g->fx && hy == g->fy;
    for (int i = 0; i < g->len - (grow ? 0 : 1); i++) { int k = (g->head - i + SW * SH) % (SW * SH); if (g->bx[k] == hx && g->by[k] == hy) { g->dead = 1; best_put(0, g->score); return; } }
    g->head = (g->head + 1) % (SW * SH); g->bx[g->head] = (u8)hx; g->by[g->head] = (u8)hy;
    if (grow) { g->len++; g->score += 10; sn_food(g); }
}
static u64 mines_sec;
int games_poll(void) {                                    // desde el bucle principal: avanzar la serpiente
    struct snake *g = SN; extern int win_visible(int a);
    if (MW && MW->state && win_visible(APP_MINES)) { struct mines *m = MW->state; if (m->started && !m->lost && !m->won && ms() / 1000 != mines_sec) { mines_sec = ms() / 1000; damage_win(MW); } }
    if (!g || g->dead || g->paused || !win_visible(APP_SNAKE)) return 0;
    int speed = 130 - g->len * 2; if (speed < 60) speed = 60;
    u64 t = ms(); if (t - g->last < (u64)speed) return 1;
    g->last = t; sn_step(g); damage_win(g->w); return 1;
}
void snake_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct snake *g = w->state; if (!g) return;
    fill(s, x, y, ww, hh, C_PANEL);
    char b[48], n[12]; ustrcpy(b, "Puntos ", 48); ustrcat(b, itoa_u(n, (u64)g->score), 48);
    text(s, &B16, x + 16, y + 12, b, C_TXT);
    ustrcpy(b, "Récord ", 48); ustrcat(b, itoa_u(n, (u64)best_get(0)), 48); text(s, &F16, x + ww - 16 - text_w(&F16, b), y + 12, b, C_TXT3);
    int ox = x + (ww - SW * CS) / 2, oy = y + 42;
    rrect(s, ox - 4, oy - 4, SW * CS + 8, SH * CS + 8, 10, C_BG, 255);
    rrect(s, ox + g->fx * CS + 4, oy + g->fy * CS + 4, CS - 8, CS - 8, (CS - 8) / 2, 0xF28B82, 255);
    for (int i = g->len - 1; i >= 0; i--) {
        int k = (g->head - i + SW * SH) % (SW * SH);
        rrect(s, ox + g->bx[k] * CS + 1, oy + g->by[k] * CS + 1, CS - 2, CS - 2, 6, i == 0 ? C_TXT : (accent == C_TXT ? 0x81C995 : accent), 255);
    }
    const char *m = g->dead ? "¡Te has chocado! Pulsa Intro para jugar otra vez." : g->paused == 2 ? "Pulsa una flecha para empezar." : g->paused ? "En pausa. Espacio para seguir." : 0;
    if (m) { int tw = text_w(&B16, m) + 40; rrect(s, x + (ww - tw) / 2, oy + SH * CS / 2 - 24, tw, 48, 14, C_PANEL2, 240); text_c(s, &B16, x + ww / 2, oy + SH * CS / 2 - 9, m, C_TXT); }
}
void snake_key(struct win *w, int cp, int code) {
    struct snake *g = w->state; if (!g) return;
    if (g->paused == 2 && (code == K_RIGHT || code == K_DOWN || code == K_UP)) { g->paused = 0; g->last = ms(); }
    if (code == K_RIGHT && g->dir != 2) g->ndir = 0; else if (code == K_DOWN && g->dir != 3) g->ndir = 1;
    else if (code == K_LEFT && g->dir != 0) g->ndir = 2; else if (code == K_UP && g->dir != 1) g->ndir = 3;
    else if (cp == ' ' && g->paused != 2) g->paused = !g->paused;
    else if (code == K_ENTER && g->dead) sn_reset(g);
    damage_win(w);
}

// ---------------- 2048 ----------------
struct g48 { int c[16], score, over, won; };
static void g48_add(struct g48 *g) { int e[16], n = 0; for (int i = 0; i < 16; i++) if (!g->c[i]) e[n++] = i; if (n) g->c[e[rnd() % n]] = rnd() % 10 ? 2 : 4; }
static void g48_reset(struct g48 *g) { for (int i = 0; i < 16; i++) g->c[i] = 0; g->score = g->over = g->won = 0; g48_add(g); g48_add(g); }
void g2048_open(struct win *w) { if (!w->state) { w->state = ui_alloc(sizeof(struct g48)); g48_reset(w->state); } }
static int g48_move(struct g48 *g, int dir) {               // 0 izq, 1 der, 2 arriba, 3 abajo
    int moved = 0;
    for (int l = 0; l < 4; l++) {
        int idx[4]; for (int k = 0; k < 4; k++) { int p = dir & 1 ? 3 - k : k; idx[k] = dir < 2 ? l * 4 + p : p * 4 + l; }
        int v[4], n = 0; for (int k = 0; k < 4; k++) if (g->c[idx[k]]) v[n++] = g->c[idx[k]];
        int o[4] = { 0 }, m = 0;
        for (int k = 0; k < n; k++) { if (k + 1 < n && v[k] == v[k + 1]) { o[m++] = v[k] * 2; g->score += v[k] * 2; if (v[k] * 2 == 2048) g->won = 1; k++; } else o[m++] = v[k]; }
        for (int k = 0; k < 4; k++) { if (g->c[idx[k]] != o[k]) moved = 1; g->c[idx[k]] = o[k]; }
    }
    return moved;
}
static int g48_stuck(struct g48 *g) {
    for (int i = 0; i < 16; i++) { if (!g->c[i]) return 0; if (i % 4 < 3 && g->c[i] == g->c[i + 1]) return 0; if (i < 12 && g->c[i] == g->c[i + 4]) return 0; }
    return 1;
}
static u32 tile_col(int v) {
    static const u32 c[] = { 0x3A3A40, 0x55555E, 0x6B6B76, 0xC98A4B, 0xD9783F, 0xE0613D, 0xE5483A, 0xD9B54A, 0xD9AE3A, 0xDCA62E, 0xE09F24, 0xE6951A };
    int k = 0; while (v > 2 && k < 11) { v >>= 1; k++; } return c[k];
}
void g2048_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct g48 *g = w->state; if (!g) return;
    fill(s, x, y, ww, hh, C_PANEL);
    char b[48], n[12]; ustrcpy(b, "Puntos ", 48); ustrcat(b, itoa_u(n, (u64)g->score), 48); text(s, &B16, x + 20, y + 14, b, C_TXT);
    ustrcpy(b, "Récord ", 48); ustrcat(b, itoa_u(n, (u64)best_get(1)), 48); text(s, &F16, x + ww - 20 - text_w(&F16, b), y + 14, b, C_TXT3);
    int sz = (ww - 40 < hh - 70 ? ww - 40 : hh - 70), cs = (sz - 10) / 4, ox = x + (ww - sz) / 2, oy = y + 48;
    rrect(s, ox, oy, sz, sz, 14, C_BG, 255);
    for (int i = 0; i < 16; i++) {
        int cx = ox + 6 + (i % 4) * cs, cy = oy + 6 + (i / 4) * cs, v = g->c[i];
        rrect(s, cx + 3, cy + 3, cs - 6, cs - 6, 10, v ? tile_col(v) : C_PANEL2, 255);
        if (v) { itoa_u(n, (u64)v); const struct font *f = v < 1000 ? &B32 : &B24; text_c(s, f, cx + cs / 2, cy + (cs - f->h) / 2, n, 0xFFFFFF); }
    }
    if (g->over || g->won == 1) {
        const char *m = g->won == 1 ? "¡2048! Sigue jugando o pulsa Intro." : "Sin movimientos. Intro para empezar de nuevo.";
        int tw = text_w(&B16, m) + 40; rrect(s, x + (ww - tw) / 2, oy + sz / 2 - 24, tw, 48, 14, C_PANEL2, 240); text_c(s, &B16, x + ww / 2, oy + sz / 2 - 9, m, C_TXT);
    }
}
void g2048_key(struct win *w, int cp, int code) {
    struct g48 *g = w->state; if (!g) return; (void)cp;
    if (code == K_ENTER && (g->over || g->won)) { if (g->won == 1 && !g->over) g->won = 2; else g48_reset(g); damage_win(w); return; }
    int d = code == K_LEFT ? 0 : code == K_RIGHT ? 1 : code == K_UP ? 2 : code == K_DOWN ? 3 : -1;
    if (d < 0 || g->over) return;
    if (g->won == 1) g->won = 2;
    if (g48_move(g, d)) { g48_add(g); best_put(1, g->score); if (g48_stuck(g)) g->over = 1; }
    damage_win(w);
}

// ---------------- Buscaminas ----------------
static void mi_reset(struct mines *g) { for (int i = 0; i < MN * MN; i++) g->mine[i] = g->open[i] = g->flag[i] = 0; g->started = g->lost = g->won = 0; g->left = MN * MN - NMINES; }
void mines_open(struct win *w) { MW = w; if (!w->state) { w->state = ui_alloc(sizeof(struct mines)); mi_reset(w->state); } }
static int mi_near(struct mines *g, int i) { int x = i % MN, y = i / MN, n = 0;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int a = x + dx, b = y + dy; if ((dx || dy) && a >= 0 && b >= 0 && a < MN && b < MN && g->mine[b * MN + a]) n++; } return n; }
static void mi_open(struct mines *g, int i) {
    if (g->open[i] || g->flag[i]) return;
    g->open[i] = 1; g->left--;
    if (!mi_near(g, i)) { int x = i % MN, y = i / MN;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int a = x + dx, b = y + dy; if (a >= 0 && b >= 0 && a < MN && b < MN) mi_open(g, b * MN + a); } }
}
static int mi_ox(int ww) { return (ww - MN * MC) / 2; }
#define MOY 60
void mines_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mines *g = w->state; if (!g) return; (void)hh;
    fill(s, x, y, ww, hh, C_PANEL);
    int nf = 0; for (int i = 0; i < MN * MN; i++) nf += g->flag[i];
    char b[48], n[12]; ustrcpy(b, "Minas ", 48); ustrcat(b, itoa_u(n, (u64)(NMINES - nf < 0 ? 0 : NMINES - nf)), 48); text(s, &B16, x + 20, y + 18, b, C_TXT);
    u64 sec = g->started ? ((g->lost || g->won ? g->t1 : ms()) - g->t0) / 1000 : 0;
    ustrcpy(b, itoa_u(n, sec), 48); ustrcat(b, " s", 48); text_c(s, &B16, x + ww / 2, y + 18, b, C_TXT2);
    int bx = x + ww - 20 - 120; rrect(s, bx, y + 12, 120, 30, 15, g->flagmode ? C_TXT : C_PANEL2, 255);
    text_c(s, &F16, bx + 60, y + 18, g->flagmode ? "Bandera: sí" : "Bandera: no", g->flagmode ? C_BG : C_TXT);
    int ox = x + mi_ox(ww), oy = y + MOY;
    for (int i = 0; i < MN * MN; i++) {
        int cx = ox + (i % MN) * MC, cy = oy + (i / MN) * MC;
        int show = g->open[i] || (g->lost && g->mine[i]);
        rrect(s, cx + 2, cy + 2, MC - 4, MC - 4, 8, show ? C_BG : C_PANEL2, 255);
        if (show && g->mine[i]) rrect(s, cx + MC / 2 - 8, cy + MC / 2 - 8, 16, 16, 8, 0xF28B82, 255);
        else if (show) { int k = mi_near(g, i); static const u32 col[] = { 0, 0x8AB4F8, 0x81C995, 0xF28B82, 0xC58AF9, 0xFDD663, 0x78D9EC, 0xE8EAED, 0x9AA0A6 };
            if (k) { itoa_u(n, (u64)k); text_c(s, &B16, cx + MC / 2, cy + (MC - 18) / 2, n, col[k]); } }
        else if (g->flag[i]) { fill(s, cx + MC / 2 - 1, cy + 10, 2, MC - 20, C_TXT); rrect(s, cx + MC / 2, cy + 10, 10, 8, 2, 0xF28B82, 255); }
    }
    const char *m = g->lost ? "¡Boom! Toca el tablero para jugar otra vez." : g->won ? "¡Despejado! Toca el tablero para otra partida." : "Clic: descubrir. Activa «Bandera» o pulsa F para marcar.";
    text_c(s, &F16, x + ww / 2, oy + MN * MC + 14, m, g->lost || g->won ? C_TXT : C_TXT3);
}
void mines_key(struct win *w, int cp, int code) { struct mines *g = w->state; (void)code; if (g && (cp == 'f' || cp == 'F')) { g->flagmode = !g->flagmode; damage_win(w); } }
void mines_click(struct win *w, int x, int y) {
    struct mines *g = w->state; if (!g) return;
    int ww = w->w - 2;
    if (y >= 12 && y < 42 && x >= ww - 140 && x < ww - 20) { g->flagmode = !g->flagmode; damage_win(w); return; }
    if (g->lost || g->won) { mi_reset(g); damage_win(w); return; }
    int cx = (x - mi_ox(ww)) / MC, cy = (y - MOY) / MC;
    if (x < mi_ox(ww) || y < MOY || cx >= MN || cy >= MN) return;
    int i = cy * MN + cx;
    if (g->flagmode) { if (!g->open[i]) g->flag[i] = !g->flag[i]; damage_win(w); return; }
    if (g->flag[i]) return;
    if (!g->started) {                                     // la primera casilla nunca es mina
        int k = 0; while (k < NMINES) { int r = (int)(rnd() % (MN * MN)); int rx = r % MN, ry = r / MN;
            if (g->mine[r] || (rx - cx <= 1 && cx - rx <= 1 && ry - cy <= 1 && cy - ry <= 1)) continue; g->mine[r] = 1; k++; }
        g->started = 1; g->t0 = ms();
    }
    if (g->mine[i]) { g->lost = 1; g->t1 = ms(); }
    else { mi_open(g, i); if (g->left == 0) { g->won = 1; g->t1 = ms(); int t = (int)((g->t1 - g->t0) / 1000); (void)t; } }
    damage_win(w);
}
