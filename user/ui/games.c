// Bega OS — Tienda de apps y los juegos que instala: Serpiente, 2048, Buscaminas, Bloques y Solitario.
// Lo instalado se guarda con los ajustes (fs_set[5]) y aparece en el dock y el lanzador.
// Creado por Arnau.
#include "ui.h"
#include "fs.h"

static u32 rng;
static u32 rnd(void) { if (!rng) rng = (u32)bega_time() | 1; rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static u64 ms(void) { return bega_time() / 1000000ull; }

// ---------------- Catálogo ----------------
// cat: 0 juegos, 1 herramientas, 2 de serie. def: viene instalada (entonces su bit significa «quitada»)
struct item { int app, bit, cat, def; const char *name, *desc, *size; };
static const struct item CAT[] = {
    { APP_PAINT,  6, 1, 0, "Pizarra", "Dibuja con el ratón: colores, grosores y goma. Guarda el dibujo en Imágenes.", "12 KB" },
    { APP_TTT,    5, 0, 0, "Tres en raya", "Contra Bega, que juega perfecto. ¿Consigues un empate? Ganarle es otra historia.", "6 KB" },
    { APP_SNAKE,  0, 0, 0, "Serpiente", "El clásico: come, crece y no te muerdas. Flechas para moverte, espacio para pausar.", "9 KB" },
    { APP_2048,   1, 0, 0, "2048", "Desliza las fichas con las flechas y junta números iguales hasta llegar a 2048.", "7 KB" },
    { APP_MINES,  2, 0, 0, "Buscaminas", "Descubre las casillas sin pisar ninguna de las 10 minas. Marca con banderas.", "8 KB" },
    { APP_BLOCKS, 3, 0, 0, "Bloques", "Encaja las piezas que caen y completa líneas. Flechas para mover y girar, espacio para soltar.", "9 KB" },
    { APP_SOLITAIRE, 4, 0, 0, "Solitario", "El de las cartas de toda la vida: ordénalas por palos del as al rey.", "11 KB" },
    { APP_NOTES,  8, 2, 1, "Notas", "Notas rápidas que se guardan solas en tu carpeta Notas.", "14 KB" },
    { APP_EDITOR, 9, 2, 1, "Editor", "Editor de texto con números de línea, buscar y guardar.", "18 KB" },
    { APP_MUSIC, 10, 2, 1, "Música", "Tus MP3, con lista, aleatorio y el control desde la pantalla de bloqueo.", "22 KB" },
    { APP_CALENDAR, 11, 2, 1, "Agenda", "Citas con aviso a su hora, también las que se repiten cada semana.", "16 KB" },
    { APP_PHOTOS, 12, 2, 1, "Fotos", "Tus imágenes en cuadrícula, pase de fotos y ponerlas de fondo.", "15 KB" },
    { APP_VIEWER, 16, 2, 1, "Visor", "Abre PDF, Word, PowerPoint, Excel, LibreOffice y ZIP: lo que descargas, a un clic.", "40 KB" },
    { APP_BACKUP, 15, 1, 1, "Copias", "Copias de seguridad de tus archivos: una al día sola, y recuperar un archivo o todo.", "13 KB" },
    { APP_CLOCK, 13, 1, 1, "Reloj", "Reloj, cronómetro y temporizador.", "6 KB" },
    { APP_CALC,  14, 1, 1, "Calculadora", "Cuentas con prioridad de operadores, paréntesis y memoria.", "5 KB" },
};
#define NCAT ((int)(sizeof CAT / sizeof CAT[0]))
static const struct item *cat_of(int a) { for (int i = 0; i < NCAT; i++) if (CAT[i].app == a) return &CAT[i]; return 0; }
int app_installed(int a) { const struct item *c = cat_of(a); if (!c) return 1; int on = (fs_set[5] >> c->bit) & 1; return c->def ? !on : on; }
static void set_installed(int a, int on) {
    const struct item *c = cat_of(a); if (!c) return;
    int bit = 1 << c->bit, flag = c->def ? !on : on;
    if (flag) fs_set[5] |= bit; else fs_set[5] &= ~bit;
    if (!on) win_close(a);
    fs_mark_dirty(); extern void ui_dock_changed(void); ui_dock_changed();
}

// ---------------- La Tienda ----------------
struct store { int tab, scroll, busy_i; u64 busy_t; char msg[96]; };
static struct win *store_w; static u64 store_anim_until;          // mientras se instala, se redibuja cada fotograma
void store_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct store)); struct store *st = w->state; if (st) st->busy_i = -1; }
static const char *TABS[4] = { "Destacado", "Juegos", "Herramientas", "De serie" };
static int in_tab(int i, int tab) { return tab == 0 || (tab == 1 && CAT[i].cat == 0) || (tab == 2 && CAT[i].cat == 1) || (tab == 3 && CAT[i].cat == 2); }
#define SROW 92
#define HERO 168
static int list_top(int tab) { return 104 + (tab == 0 ? HERO + 16 : 0); }
static void wrap2(Surf *s, int x, int y, int maxw, const char *t, u32 c) {   // como mucho dos líneas
    char d[160]; ustrcpy(d, t, 160); int n = ustrlen(d), cut = n;
    while (cut > 0 && text_w(&F16, d) > maxw) { cut--; while (cut > 0 && d[cut] != ' ') cut--; d[cut] = 0; }
    text(s, &F16, x, y, d, c);
    if (cut < n) { char e[160]; ustrcpy(e, t + cut + 1, 160); while (ustrlen(e) > 4 && text_w(&F16, e) > maxw) { int l = ustrlen(e); e[l - 4] = '.'; e[l - 3] = '.'; e[l - 2] = '.'; e[l - 1] = 0; } text(s, &F16, x, y + 20, e, c); }
}
static void btn(Surf *s, int bx, int by, int inst, int busy, u64 bt) {
    if (busy) {                                               // instalando: un anillo que se llena
        int p = (int)((ms() - bt) * 100 / 700); if (p > 100) p = 100;
        rrect(s, bx, by, 112, 32, 16, C_PANEL, 255); rrect(s, bx, by, 112 * p / 100 < 32 ? 32 : 112 * p / 100, 32, 16, accent == C_TXT ? C_HOVER : accent, 255);
        text_c(s, &B16, bx + 56, by + 7, "Instalando", C_TXT); return; }
    if (inst) { rrect(s, bx, by, 112, 32, 16, C_TXT, 255); text_c(s, &B16, bx + 56, by + 7, "Abrir", C_BG); }
    else { rrect(s, bx, by, 112, 32, 16, C_HOVER, 255); rrect_line(s, bx, by, 112, 32, 16, 0xFFFFFF, 30); text_c(s, &B16, bx + 56, by + 7, "Obtener", C_TXT); }
}
void store_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct store *st = w->state; if (!st) return;
    if (st->busy_i >= 0 && ms() - st->busy_t >= 700) {            // terminó de instalarse
        int i = st->busy_i; st->busy_i = -1; set_installed(CAT[i].app, 1);
        ustrcpy(st->msg, CAT[i].name, 96); ustrcat(st->msg, " ya está en el dock.", 96); notify("Tienda", st->msg);
    }
    fill(s, x, y, ww, hh, C_PANEL);
    text(s, &B32, x + 24, y + 16, "Tienda", C_TXT);
    int tx = x + 24;
    for (int t = 0; t < 4; t++) { int tw = text_w(&F16, TABS[t]) + 28; rrect(s, tx, y + 62, tw, 30, 15, t == st->tab ? C_TXT : C_PANEL2, 255); text(s, &F16, tx + 14, y + 68, TABS[t], t == st->tab ? C_BG : C_TXT2); tx += tw + 8; }
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1;
    int clip0 = y + 100; if (clip0 > s->cy0) s->cy0 = clip0; if (s->cy0 > s->cy1) s->cy0 = s->cy1;
    int yy = y + list_top(st->tab) - st->scroll;
    if (st->tab == 0) {                                       // destacada: la Pizarra
        int hy = y + 104 - st->scroll;
        hgrad_rr(s, x + 16, hy, ww - 32, HERO, 20, mix(accent, 0x3E63DD, 150), mix(accent, 0x8E4EC6, 170));
        icon(s, APP_PAINT + 1, x + 40, hy + 34, 100);
        text(s, &F16, x + 164, hy + 30, "NUEVA EN LA TIENDA", 0xFFFFFF);
        text(s, &B32, x + 164, hy + 52, "Pizarra", 0xFFFFFF);
        wrap2(s, x + 164, hy + 94, ww - 32 - 164 - 150, "Dibuja con el ratón y guarda tus dibujos en Imágenes.", 0xEDEDF5);
        int i0 = 0; btn(s, x + ww - 16 - 136, hy + 30, app_installed(CAT[i0].app), st->busy_i == i0, st->busy_t);
    }
    for (int i = 0; i < NCAT; i++) {
        if (!in_tab(i, st->tab)) continue;
        int ry = yy; yy += SROW;
        if (ry + SROW < s->cy0 || ry > s->cy1) continue;
        int inst = app_installed(CAT[i].app);
        rrect(s, x + 16, ry, ww - 32, SROW - 12, 16, C_PANEL2, 255);
        icon(s, CAT[i].app + 1, x + 30, ry + 12, 56);
        text(s, &B16, x + 100, ry + 12, CAT[i].name, C_TXT);
        text(s, &F16, x + 100 + text_w(&B16, CAT[i].name) + 10, ry + 12, CAT[i].size, C_TXT3);
        wrap2(s, x + 100, ry + 34, ww - 32 - 100 - 150, CAT[i].desc, C_TXT2);
        int bx = x + ww - 16 - 130, by = ry + 12;
        btn(s, bx, by, inst, st->busy_i == i, st->busy_t);
        if (inst && st->busy_i != i) text_c(s, &F16, bx + 56, by + 40, "Quitar", C_TXT3);
    }
    s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
    if (st->msg[0]) { int mw = text_w(&F16, st->msg) + 32; rrect(s, x + (ww - mw) / 2, y + hh - 46, mw, 32, 16, C_PANEL2, 255); text_c(s, &F16, x + ww / 2, y + hh - 40, st->msg, C_TXT); }
}
static int content_h(int tab) { int n = 0; for (int i = 0; i < NCAT; i++) n += in_tab(i, tab); return list_top(tab) + n * SROW + 60; }
void store_scroll(struct win *w, int d) {
    struct store *st = w->state; if (!st) return;
    int maxs = content_h(st->tab) - (w->h - TITLE_H - 7); if (maxs < 0) maxs = 0;
    st->scroll += d * 48; if (st->scroll < 0) st->scroll = 0; if (st->scroll > maxs) st->scroll = maxs;
    damage_win(w);
}
static void store_act(struct win *w, struct store *st, int i, int quit) {
    int inst = app_installed(CAT[i].app);
    if (quit) { if (inst) { set_installed(CAT[i].app, 0); ustrcpy(st->msg, CAT[i].name, 96); ustrcat(st->msg, " quitada. La puedes volver a instalar cuando quieras.", 96); } }
    else if (inst) win_open(CAT[i].app);
    else if (st->busy_i < 0) { st->busy_i = i; st->busy_t = ms(); store_w = w; store_anim_until = ms() + 800; }
    damage_win(w);
}
void store_click(struct win *w, int x, int y) {
    struct store *st = w->state; if (!st) return;
    int ww = w->w - 2;
    if (y >= 62 && y < 92) { int tx = 24; for (int t = 0; t < 4; t++) { int tw = text_w(&F16, TABS[t]) + 28; if (x >= tx && x < tx + tw) { st->tab = t; st->scroll = 0; st->msg[0] = 0; } tx += tw + 8; } damage_win(w); return; }
    if (y < 100) return;
    int bx = ww - 16 - 130;
    if (st->tab == 0) { int hy = 104 - st->scroll; if (y >= hy + 30 && y < hy + 62 && x >= ww - 16 - 136 && x < ww - 16 - 136 + 112) { store_act(w, st, 0, 0); return; } }
    int yy = list_top(st->tab) - st->scroll;
    for (int i = 0; i < NCAT; i++) {
        if (!in_tab(i, st->tab)) continue;
        int ry = yy; yy += SROW;
        if (x < bx || x >= bx + 112) continue;
        if (y >= ry + 12 && y < ry + 44) { store_act(w, st, i, 0); return; }
        if (y >= ry + 48 && y < ry + 72) { store_act(w, st, i, 1); return; }
    }
}
// Para Mei: «instala el buscaminas»
int store_install_by_name(const char *n) {
    for (int i = 0; i < NCAT; i++) { const char *a = CAT[i].name; int k = 0; while (a[k] && ((a[k] | 32) == (n[k] | 32))) k++; if (!a[k]) { if (!app_installed(CAT[i].app)) set_installed(CAT[i].app, 1); return CAT[i].app; } }
    return -1;
}

// Récords: Serpiente y 2048 en fs_set[6]; Bloques en la mitad alta de fs_set[5] (la baja: apps instaladas)
static int best_get(int slot) { u32 v = slot < 2 ? (u32)fs_set[6] : (u32)fs_set[5]; int sh = slot == 1 ? 16 : slot == 2 ? 16 : 0; return (int)(v >> sh & 0xFFFF); }
static void best_put(int slot, int v) {
    if (v > 0xFFFF) v = 0xFFFF; if (v <= best_get(slot)) return;
    int *f = slot < 2 ? &fs_set[6] : &fs_set[5]; int sh = slot == 0 ? 0 : 16;
    *f = (int)(((u32)*f & ~(0xFFFFu << sh)) | ((u32)v << sh)); fs_mark_dirty();
}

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
int blocks_poll(void);
int games_poll(void) {                                    // desde el bucle principal: avanzar la serpiente
    struct snake *g = SN; extern int win_visible(int a);
    if (store_w && store_anim_until) { if (ms() < store_anim_until) { damage_win(store_w); return 1; } store_anim_until = 0; damage_win(store_w); }
    int bb = blocks_poll();
    if (bb && (!g || g->dead || g->paused || !win_visible(APP_SNAKE))) return 1;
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

// ---------------- Bloques (piezas que caen) ----------------
#define BW 10
#define BH 20
#define BC 26
static const u16 SHAPES[7][4] = {                         // 4x4 en 16 bits, las 4 rotaciones
    { 0x0F00, 0x2222, 0x00F0, 0x4444 },                   // I
    { 0x8E00, 0x6440, 0x0E20, 0x44C0 },                   // J
    { 0x2E00, 0x4460, 0x0E80, 0xC440 },                   // L
    { 0x6600, 0x6600, 0x6600, 0x6600 },                   // O
    { 0x6C00, 0x4620, 0x06C0, 0x8C40 },                   // S
    { 0x4E00, 0x4640, 0x0E40, 0x4C40 },                   // T
    { 0xC600, 0x2640, 0x0C60, 0x4C80 },                   // Z
};
static const u32 BCOL[8] = { 0, 0x4FC3F7, 0x5C6BC0, 0xFFA726, 0xFFEE58, 0x66BB6A, 0xAB47BC, 0xEF5350 };
struct blocks { u8 b[BH][BW]; int p, r, x, y, next, score, lines, level, over, paused, started; u64 last; struct win *w; };
static struct blocks *BK;
static int bk_fits(struct blocks *g, int p, int r, int x, int y) {
    u16 m = SHAPES[p][r];
    for (int i = 0; i < 16; i++) if (m & (0x8000 >> i)) { int cx = x + (i & 3), cy = y + (i >> 2);
        if (cx < 0 || cx >= BW || cy >= BH) return 0; if (cy >= 0 && g->b[cy][cx]) return 0; }
    return 1;
}
static void bk_spawn(struct blocks *g) {
    g->p = g->next; g->next = (int)(rnd() % 7); g->r = 0; g->x = 3; g->y = -1;
    if (!bk_fits(g, g->p, g->r, g->x, g->y)) { g->over = 1; best_put(2, g->score / 10); }
}
static void bk_reset(struct blocks *g) {
    for (int y = 0; y < BH; y++) for (int x = 0; x < BW; x++) g->b[y][x] = 0;
    g->score = g->lines = 0; g->level = 1; g->over = 0; g->paused = 0; g->started = 0;
    g->next = (int)(rnd() % 7); bk_spawn(g); g->last = ms();
}
void blocks_open(struct win *w) { if (!w->state) { BK = w->state = ui_alloc(sizeof(struct blocks)); bk_reset(BK); } BK = w->state; BK->w = w; }
static void bk_lock(struct blocks *g) {
    u16 m = SHAPES[g->p][g->r];
    for (int i = 0; i < 16; i++) if (m & (0x8000 >> i)) { int cx = g->x + (i & 3), cy = g->y + (i >> 2); if (cy < 0) { g->over = 1; best_put(2, g->score / 10); return; } g->b[cy][cx] = (u8)(g->p + 1); }
    int cleared = 0;
    for (int y = BH - 1; y >= 0; y--) {
        int full = 1; for (int x = 0; x < BW; x++) if (!g->b[y][x]) full = 0;
        if (full) { cleared++; for (int k = y; k > 0; k--) for (int x = 0; x < BW; x++) g->b[k][x] = g->b[k - 1][x]; for (int x = 0; x < BW; x++) g->b[0][x] = 0; y++; }
    }
    static const int PTS[5] = { 0, 100, 300, 500, 800 };
    g->score += PTS[cleared] * g->level; g->lines += cleared; g->level = 1 + g->lines / 10;
    bk_spawn(g);
}
static void bk_down(struct blocks *g) { if (bk_fits(g, g->p, g->r, g->x, g->y + 1)) g->y++; else bk_lock(g); }
int blocks_poll(void) {
    struct blocks *g = BK; extern int win_visible(int a);
    if (!g || g->over || g->paused || !g->started || !win_visible(APP_BLOCKS)) return 0;
    int speed = 700 - (g->level - 1) * 60; if (speed < 90) speed = 90;
    u64 t = ms(); if (t - g->last < (u64)speed) return 1;
    g->last = t; bk_down(g); damage_win(g->w); return 1;
}
static void bk_cell(Surf *s, int x, int y, int sz, u32 c) { rrect(s, x + 1, y + 1, sz - 2, sz - 2, 5, c, 255); fill(s, x + 4, y + 3, sz - 8, 2, 0xFFFFFF); }
void blocks_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct blocks *g = w->state; if (!g) return; (void)hh;
    fill(s, x, y, ww, hh, C_PANEL);
    int ox = x + 20, oy = y + 16;
    rrect(s, ox - 4, oy - 4, BW * BC + 8, BH * BC + 8, 10, C_BG, 255);
    for (int yy = 0; yy < BH; yy++) for (int xx = 0; xx < BW; xx++) if (g->b[yy][xx]) bk_cell(s, ox + xx * BC, oy + yy * BC, BC, BCOL[g->b[yy][xx]]);
    if (!g->over) {
        int gy = g->y; while (bk_fits(g, g->p, g->r, g->x, gy + 1)) gy++;            // sombra: dónde caerá
        u16 m = SHAPES[g->p][g->r];
        for (int i = 0; i < 16; i++) if (m & (0x8000 >> i)) { int cx = g->x + (i & 3), cy = gy + (i >> 2); if (cy >= 0) rrect_line(s, ox + cx * BC + 2, oy + cy * BC + 2, BC - 4, BC - 4, 5, BCOL[g->p + 1], 120); }
        for (int i = 0; i < 16; i++) if (m & (0x8000 >> i)) { int cx = g->x + (i & 3), cy = g->y + (i >> 2); if (cy >= 0) bk_cell(s, ox + cx * BC, oy + cy * BC, BC, BCOL[g->p + 1]); }
    }
    int sx = ox + BW * BC + 28; char b[48], n[16];
    text(s, &F16, sx, oy, "Siguiente", C_TXT3);
    u16 nm = SHAPES[g->next][0]; for (int i = 0; i < 16; i++) if (nm & (0x8000 >> i)) bk_cell(s, sx + (i & 3) * 20, oy + 26 + (i >> 2) * 20, 20, BCOL[g->next + 1]);
    text(s, &F16, sx, oy + 120, "Puntos", C_TXT3); text(s, &B24, sx, oy + 142, itoa_u(n, (u64)g->score), C_TXT);
    text(s, &F16, sx, oy + 190, "Líneas", C_TXT3); text(s, &B16, sx, oy + 212, itoa_u(n, (u64)g->lines), C_TXT);
    text(s, &F16, sx, oy + 246, "Nivel", C_TXT3); text(s, &B16, sx, oy + 268, itoa_u(n, (u64)g->level), C_TXT);
    ustrcpy(b, "Récord ", 48); ustrcat(b, itoa_u(n, (u64)best_get(2) * 10), 48); text(s, &F16, sx, oy + 310, b, C_TXT3);
    text(s, &F16, sx, oy + 360, "Izq./Der.: mover", C_TXT3); text(s, &F16, sx, oy + 382, "Arriba: girar", C_TXT3); text(s, &F16, sx, oy + 404 - 0, "Abajo: bajar", C_TXT3); text(s, &F16, sx, oy + 426, "Espacio: soltar", C_TXT3); text(s, &F16, sx, oy + 448, "P: pausa", C_TXT3);
    const char *msg = g->over ? "Fin. Intro para otra partida." : !g->started ? "Pulsa una tecla para empezar." : g->paused ? "En pausa (P)." : 0;
    if (msg) { int tw = text_w(&B16, msg) + 30; rrect(s, ox + BW * BC / 2 - tw / 2, oy + BH * BC / 2 - 22, tw, 44, 12, C_PANEL2, 240); text_c(s, &B16, ox + BW * BC / 2, oy + BH * BC / 2 - 9, msg, C_TXT); }
}
void blocks_key(struct win *w, int cp, int code) {
    struct blocks *g = w->state; if (!g) return;
    if (g->over) { if (code == K_ENTER) { bk_reset(g); g->started = 1; } damage_win(w); return; }
    if (!g->started) { g->started = 1; g->last = ms(); damage_win(w); return; }
    if (cp == 'p' || cp == 'P') { g->paused = !g->paused; g->last = ms(); damage_win(w); return; }
    if (g->paused) return;
    if (code == K_LEFT && bk_fits(g, g->p, g->r, g->x - 1, g->y)) g->x--;
    else if (code == K_RIGHT && bk_fits(g, g->p, g->r, g->x + 1, g->y)) g->x++;
    else if (code == K_DOWN) { bk_down(g); g->score++; g->last = ms(); }
    else if (code == K_UP) { int nr = (g->r + 1) & 3; static const int kick[4] = { 0, -1, 1, 2 };
        for (int k = 0; k < 4; k++) if (bk_fits(g, g->p, nr, g->x + kick[k], g->y)) { g->r = nr; g->x += kick[k]; break; } }
    else if (cp == ' ') { int d = 0; while (bk_fits(g, g->p, g->r, g->x, g->y + 1)) { g->y++; d++; } g->score += d * 2; bk_lock(g); g->last = ms(); }
    damage_win(w);
}
