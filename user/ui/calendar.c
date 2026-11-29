// Bega OS — Agenda: calendario del mes, citas por día y avisos a su hora. Creado por Arnau.
#include "ui.h"
#include "fs.h"
u64 ui_now_secs(void);
void notify(const char *t, const char *b);
#define NEV 200
struct ev { int y, m, d, hh, mm, wk; char t[60]; };          // wk: se repite cada semana (en el archivo, «*» antes del título)
static struct ev evs[NEV]; static int nev, loaded;
static void civil(i64 days, int *y, int *m, int *d) {        // días desde 1970 -> fecha (H. Hinnant)
    i64 z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    i64 mp = (5 * doy + 2) / 153; *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9); *y = (int)(yoe + era * 400 + (*m <= 2));
}
static i64 days_of(int y, int m, int d) { y -= m <= 2; i64 era = (y >= 0 ? y : y - 399) / 400; i64 yoe = y - era * 400;
    i64 doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy; return era * 146097 + doe - 719468; }
static int occurs(const struct ev *e, int y, int m, int d) {       // ¿esa cita cae ese día? (las semanales, cada 7 días)
    if (e->y == y && e->m == m && e->d == d) return 1;
    if (!e->wk) return 0;
    i64 a = days_of(e->y, e->m, e->d), b = days_of(y, m, d); return b > a && (b - a) % 7 == 0;
}
static int file(int create) { int h = fs_home(), e; int f = fs_lookup(h, ".agenda"); if (f < 0 && create) f = fs_create(h, ".agenda", 0, &e); return f; }
static int num(const char *s, int n) { int v = 0; for (int i = 0; i < n; i++) v = v * 10 + (s[i] - '0'); return v; }
static void load(void) {
    if (loaded) return; loaded = 1; nev = 0;
    int f = file(0); struct fnode *fn = f >= 0 ? fs_node(f) : 0; if (!fn || !fn->data) return;
    const char *d = fn->data; int len = fn->size, i = 0;
    while (i < len && nev < NEV) { char l[100]; int k = 0; while (i < len && d[i] != '\n') { if (k < 99) l[k++] = d[i]; i++; } l[k] = 0; i++;
        if (k < 17 || l[4] != '-' || l[13] != ':') continue;
        struct ev *e = &evs[nev++]; e->y = num(l, 4); e->m = num(l + 5, 2); e->d = num(l + 8, 2); e->hh = num(l + 11, 2); e->mm = num(l + 14, 2); e->wk = l[17] == '*'; ustrcpy(e->t, l + 17 + e->wk, 60); }
}
static void save(void) {
    static char b[NEV * 80]; int o = 0;
    for (int i = 0; i < nev; i++) { struct ev *e = &evs[i]; char x[80]; int v[5] = { e->y, e->m, e->d, e->hh, e->mm }, w[5] = { 4, 2, 2, 2, 2 }; char sep[5] = { '-', '-', ' ', ':', ' ' }; int k = 0;
        for (int j = 0; j < 5; j++) { for (int z = w[j] - 1; z >= 0; z--) { int p = 1; for (int q = 0; q < z; q++) p *= 10; x[k++] = (char)('0' + v[j] / p % 10); } x[k++] = sep[j]; }
        if (e->wk) x[k++] = '*';
        for (int z = 0; e->t[z] && k < 78; z++) x[k++] = e->t[z]; x[k++] = '\n';
        if (o + k < (int)sizeof b) { for (int z = 0; z < k; z++) b[o++] = x[z]; } }
    int f = file(1); if (f >= 0) { fs_write(f, b, o, 0); fs_mark_dirty(); }
}
static void today(int *y, int *m, int *d) { civil((i64)(ui_now_secs() / 86400), y, m, d); }
static void sort_last(void) {
    for (int i = nev - 1; i > 0; i--) { struct ev *a = &evs[i - 1], *b = &evs[i]; long ka = ((long)a->y * 400 + a->m * 32 + a->d) * 1440 + a->hh * 60 + a->mm, kb = ((long)b->y * 400 + b->m * 32 + b->d) * 1440 + b->hh * 60 + b->mm; if (ka <= kb) break; struct ev t = *a; *a = *b; *b = t; }
}
// Para Mei: «añade a la agenda mañana a las 10 dentista»
int cal_next_weekly;                                     // Mei: «... cada semana»
int cal_add(int day_off, int hh, int mm, const char *t) {
    load(); if (nev >= NEV) return 0;
    struct ev *e = &evs[nev++]; civil((i64)(ui_now_secs() / 86400) + day_off, &e->y, &e->m, &e->d); e->hh = hh; e->mm = mm; ustrcpy(e->t, t, 60);
    e->wk = cal_next_weekly; cal_next_weekly = 0;
    sort_last(); save(); return 1;
}
// Para Mei: «¿qué tengo hoy?» (off 0) o «¿qué tengo mañana?» (off 1)
int cal_day(int off, char *out, int max) {
    load(); int y, m, d; civil((i64)(ui_now_secs() / 86400) + off, &y, &m, &d); int n = 0; out[0] = 0;
    for (int i = 0; i < nev; i++) if (occurs(&evs[i], y, m, d)) {
        char b[16], z[8]; ustrcat(out, n ? "; " : off ? "Mañana tienes: " : "Hoy tienes: ", max);
        b[0] = 0; ustrcat(b, itoa_u(z, (u64)evs[i].hh), 16); ustrcat(b, evs[i].mm < 10 ? ":0" : ":", 16); ustrcat(b, itoa_u(z, (u64)evs[i].mm), 16);
        ustrcat(out, b, max); ustrcat(out, " ", max); ustrcat(out, evs[i].t, max); n++; }
    if (!n) ustrcpy(out, off ? "Mañana no tienes nada en la agenda." : "Hoy no tienes nada en la agenda.", max); else ustrcat(out, ".", max);
    return n;
}
int cal_today(char *out, int max) { return cal_day(0, out, max);
}
// Cada segundo: ¿empieza alguna cita ahora?
void cal_tick(void) {
    static i64 last = -1; u64 t = ui_now_secs(); if (!t) return;
    i64 mins = (i64)(t / 60); if (mins == last) return; last = mins;
    load(); int y, m, d; today(&y, &m, &d); int hh = (int)(t / 3600 % 24), mm = (int)(t / 60 % 60);
    for (int i = 0; i < nev; i++) if (occurs(&evs[i], y, m, d) && evs[i].hh == hh && evs[i].mm == mm) notify("Agenda", evs[i].t);
}
struct cal { int y, m, sd, field; char hora[6], titulo[60]; int hl, tl, wk; };
void cal_open(struct win *w) { load(); if (!w->state) { struct cal *c = w->state = ui_alloc(sizeof(struct cal)); int d; today(&c->y, &c->m, &d); c->sd = d; c->field = 1; } }
static const char *MES[] = { "Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio", "Julio", "Agosto", "Septiembre", "Octubre", "Noviembre", "Diciembre" };
static int mdays(int y, int m) { return (int)(days_of(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - days_of(y, m, 1)); }
#define CW 52
void cal_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct cal *c = w->state; if (!c) return;
    fill(s, x, y, ww, hh, C_PANEL);
    char t[40], n[8]; ustrcpy(t, MES[c->m - 1], 40); ustrcat(t, " ", 40); ustrcat(t, itoa_u(n, (u64)c->y), 40);
    text(s, &B24, x + 20, y + 16, t, C_TXT);
    rrect(s, x + 7 * CW - 60, y + 16, 30, 30, 15, C_PANEL2, 255); text_c(s, &B16, x + 7 * CW - 45, y + 22, "<", C_TXT);
    rrect(s, x + 7 * CW - 24, y + 16, 30, 30, 15, C_PANEL2, 255); text_c(s, &B16, x + 7 * CW - 9, y + 22, ">", C_TXT);
    static const char *WD[] = { "L", "M", "X", "J", "V", "S", "D" };
    for (int i = 0; i < 7; i++) text_c(s, &F16, x + 20 + i * CW + CW / 2, y + 62, WD[i], C_TXT3);
    int ty, tm, td; today(&ty, &tm, &td);
    int first = (int)((days_of(c->y, c->m, 1) + 3) % 7);    // 1970-01-01 fue jueves -> lunes = 0
    int nd = mdays(c->y, c->m);
    for (int d = 1; d <= nd; d++) {
        int cell = first + d - 1, cx = x + 20 + (cell % 7) * CW, cy = y + 88 + (cell / 7) * 44;
        int sel = d == c->sd, tod = c->y == ty && c->m == tm && d == td;
        if (sel) rrect(s, cx + 6, cy, CW - 12, 38, 12, C_TXT, 255); else if (tod) rrect_line(s, cx + 6, cy, CW - 12, 38, 12, C_TXT2, 255);
        text_c(s, &F16, cx + CW / 2, cy + 9, itoa_u(n, (u64)d), sel ? C_BG : C_TXT);
        for (int i = 0; i < nev; i++) if (occurs(&evs[i], c->y, c->m, d)) { rrect(s, cx + CW / 2 - 2, cy + 30, 4, 4, 2, sel ? C_BG : accent, 255); break; }
    }
    // día elegido
    int px = x + 20 + 7 * CW + 24, pw = ww - (px - x) - 20;
    fill(s, px - 12, y + 16, 1, hh - 32, C_LINE);
    ustrcpy(t, itoa_u(n, (u64)c->sd), 40); ustrcat(t, " de ", 40); ustrcat(t, MES[c->m - 1], 40);
    text(s, &B16, px, y + 20, t, C_TXT);
    int ey = y + 52, any = 0;
    for (int i = 0; i < nev; i++) if (occurs(&evs[i], c->y, c->m, c->sd)) {
        char b[16], z[8]; b[0] = 0; ustrcat(b, itoa_u(z, (u64)evs[i].hh), 16); ustrcat(b, evs[i].mm < 10 ? ":0" : ":", 16); ustrcat(b, itoa_u(z, (u64)evs[i].mm), 16);
        rrect(s, px, ey, pw, 40, 10, C_PANEL2, 255); text(s, &B16, px + 12, ey + 11, b, C_TXT); text(s, &F16, px + 70, ey + 11, evs[i].t, C_TXT2);
        if (evs[i].wk) text(s, &F16, px + pw - 40 - text_w(&F16, "cada semana"), ey + 11, "cada semana", C_TXT3);
        text(s, &F16, px + pw - 12 - text_w(&F16, "×"), ey + 11, "×", C_TXT3);
        ey += 46; any = 1; }
    if (!any) { text(s, &F16, px, ey, "Nada este día.", C_TXT3); ey += 30; }
    ey += 10; text(s, &F16, px, ey, "Nueva cita", C_TXT2); ey += 24;
    rrect(s, px, ey, 70, 36, 10, C_PANEL2, 255); rrect_line(s, px, ey, 70, 36, 10, 0xFFFFFF, c->field == 0 ? 60 : 16);
    text(s, &F16, px + 10, ey + 9, c->hl ? c->hora : "09:00", c->hl ? C_TXT : C_TXT3);
    rrect(s, px + 80, ey, pw - 80, 36, 10, C_PANEL2, 255); rrect_line(s, px + 80, ey, pw - 80, 36, 10, 0xFFFFFF, c->field == 1 ? 60 : 16);
    text(s, &F16, px + 92, ey + 9, c->tl ? c->titulo : "Título (Intro para guardar)", c->tl ? C_TXT : C_TXT3);
    rrect(s, px, ey + 46, 130, 30, 15, c->wk ? C_TXT : C_PANEL2, 255); text_c(s, &F16, px + 65, ey + 52, "Cada semana", c->wk ? C_BG : C_TXT);
    text(s, &F16, px + 142, ey + 52, "Tab cambia de campo · Intro guarda", C_TXT3);
}
static void add_event(struct cal *c) {
    if (!c->tl || nev >= NEV) return;
    int hh = 9, mm = 0; if (c->hl >= 1) { int k = 0, a = 0, b = 0, col = 0; for (; c->hora[k]; k++) { if (c->hora[k] == ':' || c->hora[k] == '.') col = 1; else if (c->hora[k] >= '0' && c->hora[k] <= '9') { if (col) b = b * 10 + c->hora[k] - '0'; else a = a * 10 + c->hora[k] - '0'; } } if (!col && a >= 100) { b = a % 100; a /= 100; } if (a < 24 && b < 60) { hh = a; mm = b; } }
    struct ev *e = &evs[nev++]; e->y = c->y; e->m = c->m; e->d = c->sd; e->hh = hh; e->mm = mm; ustrcpy(e->t, c->titulo, 60); e->wk = c->wk;
    for (int i = nev - 1; i > 0; i--) { struct ev *a = &evs[i - 1], *b = &evs[i]; long ka = ((long)a->y * 400 + a->m * 32 + a->d) * 1440 + a->hh * 60 + a->mm, kb = ((long)b->y * 400 + b->m * 32 + b->d) * 1440 + b->hh * 60 + b->mm; if (ka <= kb) break; struct ev t = *a; *a = *b; *b = t; }
    save(); c->tl = 0; c->titulo[0] = 0; c->hl = 0; c->hora[0] = 0; c->field = 1; c->wk = 0;
}
void cal_key(struct win *w, int cp, int code) {
    struct cal *c = w->state; if (!c) return;
    if (code == K_TAB) c->field = !c->field;
    else if (code == K_ENTER) add_event(c);
    else if (code == K_BACKSPACE) { if (c->field) { if (c->tl) c->titulo[--c->tl] = 0; } else if (c->hl) c->hora[--c->hl] = 0; }
    else if (cp >= 32) {
        if (c->field) { if (cp < 128 && c->tl < 58) { c->titulo[c->tl++] = (char)cp; c->titulo[c->tl] = 0; }
                        else if (cp >= 128 && c->tl < 56) { if (cp < 0x800) { c->titulo[c->tl++] = (char)(0xC0 | cp >> 6); c->titulo[c->tl++] = (char)(0x80 | (cp & 63)); c->titulo[c->tl] = 0; } } }
        else if (((cp >= '0' && cp <= '9') || cp == ':') && c->hl < 5) { c->hora[c->hl++] = (char)cp; c->hora[c->hl] = 0; }
    }
    damage_win(w);
}
void cal_click(struct win *w, int x, int y) {
    struct cal *c = w->state; if (!c) return;
    if (y >= 16 && y < 46) {
        if (x >= 7 * CW - 60 && x < 7 * CW - 30) { if (--c->m < 1) { c->m = 12; c->y--; } c->sd = 1; }
        else if (x >= 7 * CW - 24 && x < 7 * CW + 6) { if (++c->m > 12) { c->m = 1; c->y++; } c->sd = 1; }
    }
    int first = (int)((days_of(c->y, c->m, 1) + 3) % 7), nd = mdays(c->y, c->m);
    if (x >= 20 && x < 20 + 7 * CW && y >= 88) { int cell = (y - 88) / 44 * 7 + (x - 20) / CW, d = cell - first + 1; if (d >= 1 && d <= nd) c->sd = d; }
    int px = 20 + 7 * CW + 24, pw = w->w - 2 - px - 20, ey = 52;
    int any = 0;
    for (int i = 0; i < nev; i++) if (occurs(&evs[i], c->y, c->m, c->sd)) { any = 1;
        if (y >= ey && y < ey + 40 && x >= px + pw - 40 && x < px + pw) { for (int k = i; k + 1 < nev; k++) evs[k] = evs[k + 1]; nev--; save(); damage_win(w); return; }
        ey += 46; }
    if (!any) ey += 30;
    ey += 10 + 24;                                                   // «Nueva cita» y los campos
    if (y >= ey + 46 && y < ey + 76 && x >= px && x < px + 130) c->wk = !c->wk;
    damage_win(w);
}
