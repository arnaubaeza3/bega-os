// Bega OS — bega-ui: compositor, login y escritorio. Creado por Arnau.
//
// ARQUITECTURA DE DIBUJO
//  - Todo se pinta en un "backbuffer" en RAM y solo la ZONA QUE CAMBIA se
//    copia a la pantalla (que es memoria de vídeo: escribir ahí es caro).
//  - El cursor nunca se pinta en el backbuffer: va encima, directamente en
//    la pantalla. Moverlo solo repinta dos rectángulos de 12x19 píxeles.
//  - El fondo y su versión desenfocada (el "cristal") se calculan UNA vez
//    al arrancar: el efecto cristal no cuesta nada por fotograma.
#include "ui.h"

struct bega_info info;
i64 h_sysinfo = -1, h_power = -1;
int screen_w, screen_h;
u32 accent = 0x8B7CF6;

static Surf fb, back, wall, glass, login_bg;
static enum { ST_LOGIN, ST_DESKTOP } state = ST_LOGIN;
static int mx, my, buttons;
static int dmg_x0, dmg_y0, dmg_x1, dmg_y1, dmg_any;

// ---------- Utilidades del sistema ----------
void logmsg(const char *s) { bega_write(H_LOG, s, (u64)ustrlen(s)); }
void *ui_alloc(u64 size) { i64 a = bega_mem_alloc(H_MEM, size); return a > 0 ? (void *)a : 0; }
void info_refresh(void) { sc(SYS_INFO, h_sysinfo >= 0 ? h_sysinfo : H_DISPLAY, (i64)&info, 0); }

static u64 now_secs(void) {
    if (!info.epoch) return 0;
    return info.epoch + bega_time() / 1000000000ull + (i64)info.tz_min * 60;
}
static void two(char *o, u64 v) { o[0] = '0' + v / 10 % 10; o[1] = '0' + v % 10; }
void clock_str(char *out, int sec) {
    u64 t = now_secs();
    if (!t) { ustrcpy(out, "--:--", 8); return; }
    two(out, t / 3600 % 24); out[2] = ':'; two(out + 3, t / 60 % 60);
    if (sec) { out[5] = ':'; two(out + 6, t % 60); out[8] = 0; } else out[5] = 0;
}
void date_str(char *out) {
    static const char *wd[] = { "jueves", "viernes", "sábado", "domingo", "lunes", "martes", "miércoles" };
    static const char *mo[] = { "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                                "agosto", "septiembre", "octubre", "noviembre", "diciembre" };
    u64 t = now_secs();
    if (!t) { out[0] = 0; return; }
    i64 z = (i64)(t / 86400), days = z;
    z += 719468;                                   // fecha civil (algoritmo de H. Hinnant)
    i64 era = z / 146097, doe = z - era * 146097;
    i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    i64 mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    char n[8];
    out[0] = 0;
    ustrcat(out, wd[days % 7], 64); ustrcat(out, ", ", 64); ustrcat(out, itoa_u(n, (u64)d), 64);
    ustrcat(out, " de ", 64); ustrcat(out, mo[m - 1], 64);
}

// ---------- Daño (zonas a redibujar) ----------
void damage(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (!dmg_any) { dmg_x0 = x; dmg_y0 = y; dmg_x1 = x + w; dmg_y1 = y + h; dmg_any = 1; return; }
    if (x < dmg_x0) dmg_x0 = x;
    if (y < dmg_y0) dmg_y0 = y;
    if (x + w > dmg_x1) dmg_x1 = x + w;
    if (y + h > dmg_y1) dmg_y1 = y + h;
}
static void damage_all(void) { damage(0, 0, screen_w, screen_h); }

// ---------- Fondo: degradado nocturno con auroras (generado por código) ----------
static void aurora(Surf *s, int cx, int cy, int r, u32 c, int amax) {
    int r2 = r * r;
    for (int y = cy - r; y < cy + r; y++) {
        if (y < 0 || y >= s->h) continue;
        for (int x = cx - r; x < cx + r; x++) {
            if (x < 0 || x >= s->w) continue;
            int dx = x - cx, dy = (y - cy) * 3 / 2, d2 = dx * dx + dy * dy;
            if (d2 >= r2) continue;
            int t = 255 - d2 * 255 / r2;           // caída suave (cuadrática)
            int a = amax * t / 255 * t / 255;
            u32 *p = s->px + (long)y * s->stride + x;
            *p = mix(*p, c, a);
        }
    }
}
static void make_wallpaper(void) {
    int W = screen_w, H = screen_h;
    vgrad(&wall, 0, 0, W, H, 0x090C1F, 0x10223F);
    aurora(&wall, W * 22 / 100, H * 30 / 100, W * 45 / 100, 0x6D28D9, 150);
    aurora(&wall, W * 78 / 100, H * 22 / 100, W * 40 / 100, 0x0891B2, 120);
    aurora(&wall, W * 62 / 100, H * 88 / 100, W * 36 / 100, 0xBE185D, 80);
    aurora(&wall, W * 40 / 100, H * 60 / 100, W * 25 / 100, 0x4F46E5, 70);
    u32 *tmp = ui_alloc((u64)(W > H ? W : H) * 4);
    blit(&glass, 0, 0, &wall, 0, 0, W, H);          // cristal = fondo muy desenfocado
    blur(&glass, W / 60 + 6, 3, tmp);
    blit(&login_bg, 0, 0, &glass, 0, 0, W, H);      // login: cristal oscurecido
    blend(&login_bg, 0, 0, W, H, 0x05060F, 90);
}

// Panel de cristal: el fondo desenfocado de esa zona + un velo + filo
static void glass_panel(Surf *s, int x, int y, int w, int h, int r, int veil) {
    shadow(s, x, y, w, h, r, 14, 90);
    blit_rr(s, x, y, &glass, x, y, w, h, r);
    rrect(s, x, y, w, h, r, 0xFFFFFF, veil);
    rrect_line(s, x, y, w, h, r, 0xFFFFFF, 50);
}

// ================= LOGIN =================
static char pw[64]; static int pwlen;
static char login_msg[64]; static u32 login_msg_color;
static int shake;

static void login_layout(int *cx, int *cy, int *cw, int *ch) { *cw = 360; *ch = 280; *cx = (screen_w - *cw) / 2 + shake; *cy = screen_h / 2 - 90; }

static void draw_login(Surf *s) {
    blit(s, 0, 0, &login_bg, 0, 0, screen_w, screen_h);
    char t[16], d[64];
    clock_str(t, 0); date_str(d);
    int k = screen_h >= 700 ? 3 : 2;
    text_s(s, &B32, (screen_w - text_w(&B32, t) * k) / 2, screen_h / 2 - 260 + (k == 2 ? 60 : 0), t, 0xF5F3FF, k);
    text_c(s, &B24, screen_w / 2, screen_h / 2 - 150 + (k == 2 ? 30 : 0), d, 0xC7D2FE);
    int x, y, w, h;
    login_layout(&x, &y, &w, &h);
    y += 40;
    rrect(s, x, y, w, h - 40, 22, 0xFFFFFF, 26);
    rrect_line(s, x, y, w, h - 40, 22, 0xFFFFFF, 60);
    int ax = x + w / 2 - 36, ay = y - 36;                   // avatar
    hgrad_rr(s, ax, ay, 72, 72, 36, accent, 0x22D3EE);
    rrect_line(s, ax, ay, 72, 72, 36, 0xFFFFFF, 120);
    char ini[2] = { info.user[0] ? info.user[0] : 'A', 0 };
    text_c(s, &B32, ax + 36, ay + 20, ini, 0xFFFFFF);
    text_c(s, &B24, x + w / 2, y + 50, info.user[0] ? info.user : "Arnau", 0xFFFFFF);
    rrect(s, x + 40, y + 96, w - 80, 42, 21, 0x000000, 90);
    rrect_line(s, x + 40, y + 96, w - 80, 42, 21, 0xFFFFFF, 50);
    if (pwlen) {
        for (int i = 0; i < pwlen && i < 22; i++) rrect(s, x + 60 + i * 12, y + 113, 8, 8, 4, 0xFFFFFF, 230);
    } else text(s, &F16, x + 60, y + 109, "Contraseña", 0x94A3B8);
    rrect(s, x + w - 82, y + 102, 30, 30, 15, accent, 255);           // botón "entrar"
    text_c(s, &B16, x + w - 67, y + 109, ">", 0xFFFFFF);
    if (login_msg[0]) text_c(s, &F16, x + w / 2, y + 158, login_msg, login_msg_color);
    else text_c(s, &F16, x + w / 2, y + 158, "Escribe tu contraseña y pulsa Intro", 0x94A3B8);
    char foot[80] = "Bega OS ";
    ustrcat(foot, info.version, 80); ustrcat(foot, "  ·  ", 80); ustrcat(foot, info.arch, 80);
    text_c(s, &F16, screen_w / 2, screen_h - 40, foot, 0x7C83A8);
}

static void desktop_enter(void);

static void try_login(void) {
    char req[160]; int n = 0;
    for (int i = 0; info.user[i] && n < 60; i++) req[n++] = info.user[i];
    if (!info.user[0]) { const char *u = "Arnau"; for (int i = 0; u[i]; i++) req[n++] = u[i]; }
    req[n++] = 0;
    for (int i = 0; i < pwlen; i++) req[n++] = pw[i];
    ustrcpy(login_msg, "Comprobando...", 64); login_msg_color = 0xC7D2FE;
    damage_all();
    extern void present(void); present();
    i64 r = bega_call(H_KEYRING, req, (u64)n);
    int ok = r >= 0 && req[0] == 'O' && req[1] == 'K';       // la respuesta llega en req
    for (int i = 0; i < (int)sizeof req; i++) ((volatile char *)req)[i] = 0;   // no dejar la clave en memoria
    for (int i = 0; i < pwlen; i++) ((volatile char *)pw)[i] = 0;
    pwlen = 0; pw[0] = 0;
    if (ok) {
        h_sysinfo = ((r >> 16) & 0xFF) - 1;                  // ¡las llaves de la sesión!
        h_power = ((r >> 24) & 0xFF) - 1;
        login_msg[0] = 0;
        desktop_enter();
        return;
    }
    ustrcpy(login_msg, "Contraseña incorrecta", 64); login_msg_color = 0xFCA5A5;
    static const int off[] = { -14, 12, -10, 8, -5, 3, 0 };    // "sacudida"
    for (int i = 0; i < 7; i++) { shake = off[i]; damage(screen_w / 2 - 240, screen_h / 2 - 140, 480, 340); present(); bega_sleep(25); }
}

// ================= ESCRITORIO =================
static struct win wins[APP_COUNT];
static int zorder[APP_COUNT], nz;
static int focus = -1, drag = -1, drag_dx, drag_dy;
static int launcher, lsel; static char lq[64]; static int lqlen;
static char toast_t[64], toast_b[96]; static int toast_ttl, toast_icon;

#define ISLA_H 60
static int isla_x, isla_y, isla_w;
static void isla_layout(void) {
    isla_w = 16 + 48 + 12 + APP_COUNT * 52 + 16 + 230;
    isla_x = (screen_w - isla_w) / 2; isla_y = screen_h - ISLA_H - 14;
}

static void toast(const char *t, const char *b) {
    ustrcpy(toast_t, t, 64); ustrcpy(toast_b, b, 96); toast_ttl = 6; toast_icon = 0;
    damage(screen_w - 380, 0, 380, 110);
}
// Avisos de Mei: con su icono y más tiempo en pantalla
void notify(const char *t, const char *b) { toast(t, b); toast_icon = 3; toast_ttl = 10; }

void damage_win(struct win *w) { damage(w->x - 30, w->y - 30, w->w + 60, w->h + 60); }

static void raise(int app) {
    int j = 0;
    for (int i = 0; i < nz; i++) if (zorder[i] != app) zorder[j++] = zorder[i];
    zorder[j++] = app; nz = j; focus = app;
}

void win_open(int a) {
    struct win *w = &wins[a];
    if (!w->open) {
        w->app = a; w->open = 1; w->minimized = 0; w->show_perms = 0;
        w->w = apps[a].w; w->h = apps[a].h;
        if (w->w > screen_w - 40) w->w = screen_w - 40;
        if (w->h > screen_h - ISLA_H - 60) w->h = screen_h - ISLA_H - 60;
        w->x = (screen_w - w->w) / 2 + (a - 1) * 28; w->y = (screen_h - ISLA_H - w->h) / 2 - 10 + (a - 1) * 20;
        if (w->x < 10) w->x = 10;
        if (w->y < 10) w->y = 10;
        if (apps[a].open) apps[a].open(w);
    }
    w->minimized = 0;
    raise(a);
    damage_win(w);
    damage(isla_x, isla_y, isla_w, ISLA_H);
}
void win_close(int a) {
    struct win *w = &wins[a];
    if (!w->open) return;
    damage_win(w);
    w->open = 0;
    int j = 0;
    for (int i = 0; i < nz; i++) if (zorder[i] != a) zorder[j++] = zorder[i];
    nz = j; focus = nz ? zorder[nz - 1] : -1;
    damage(isla_x, isla_y, isla_w, ISLA_H);
}

#define TITLE_H 38
static void draw_window(Surf *s, struct win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h, act = (focus == w->app);
    shadow(s, x, y, W, H, 14, act ? 22 : 14, act ? 150 : 90);
    rrect(s, x, y, W, H, 14, 0x141827, 255);
    rrect(s, x, y, W, TITLE_H + 14, 14, act ? 0x1E2338 : 0x191D2E, 255);
    fill(s, x, y + TITLE_H, W, 14, 0x141827);
    fill(s, x, y + TITLE_H, W, 1, act ? 0x2A3050 : 0x22263A);
    rrect_line(s, x, y, W, H, 14, 0xFFFFFF, act ? 34 : 18);
    icon(s, w->app + 1, x + 12, y + 9, 20);
    text(s, &B16, x + 42, y + 11, apps[w->app].name, act ? 0xFFFFFF : 0x9AA3C7);
    // Inspector de permisos: la llave muestra qué puede tocar esta app
    int kx = x + W - 150;
    rrect(s, kx, y + 9, 76, 20, 10, w->show_perms ? accent : 0xFFFFFF, w->show_perms ? 230 : 22);
    rrect(s, kx + 8, y + 14, 9, 9, 5, 0xFBBF24, 255);
    fill(s, kx + 15, y + 17, 9, 3, 0xFBBF24);
    text(s, &F16, kx + 28, y + 11, "llaves", 0xE5E7EB);
    rrect(s, x + W - 64, y + 8, 22, 22, 11, 0xFFFFFF, 20);  // minimizar
    fill(s, x + W - 58, y + 19, 10, 2, 0xD1D5DB);
    rrect(s, x + W - 36, y + 8, 22, 22, 11, 0xFFFFFF, 20);  // cerrar
    for (int i = 0; i < 9; i++) { fill(s, x + W - 30 + i, y + 15 + i, 2, 1, 0xD1D5DB); fill(s, x + W - 30 + i, y + 23 - i, 2, 1, 0xD1D5DB); }
    // contenido (la app dibuja dentro de su rectángulo, recortado)
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1;
    int cx0 = x + 1, cy0 = y + TITLE_H + 1, cx1 = x + W - 1, cy1 = y + H - 6;
    s_clip(s, cx0 > ox0 ? cx0 : ox0, cy0 > oy0 ? cy0 : oy0, cx1 < ox1 ? cx1 : ox1, cy1 < oy1 ? cy1 : oy1);
    if (s->cx0 < s->cx1 && s->cy0 < s->cy1) apps[w->app].draw(w, s, cx0, cy0, cx1 - cx0, cy1 - cy0);
    s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
    if (w->show_perms) {
        int px = kx - 120, py = y + 34, pw2 = 250, ph = 26;
        const char *p = apps[w->app].perms;
        for (int i = 0; p[i]; i++) if (p[i] == '\n') ph += 20;
        ph += 20;
        rrect(s, px, py, pw2, ph, 12, 0x0B0E1A, 245);
        rrect_line(s, px, py, pw2, ph, 12, accent, 160);
        text(s, &B16, px + 12, py + 8, "Esta app puede:", 0xFFFFFF);
        char line[64]; int li = 0, ly = py + 30;
        for (int i = 0;; i++) {
            if (p[i] == '\n' || !p[i]) { line[li] = 0; text(s, &F16, px + 16, ly, line, 0xC7D2FE); ly += 20; li = 0; if (!p[i]) break; }
            else if (li < 62) line[li++] = p[i];
        }
    }
}

static void draw_isla(Surf *s) {
    int x = isla_x, y = isla_y;
    glass_panel(s, x, y, isla_w, ISLA_H, ISLA_H / 2, 34);
    int ix = x + 16;
    icon(s, 0, ix, y + 8, 44);                                  // botón de Bega
    ix += 44 + 12;
    fill(s, ix - 6, y + 14, 1, ISLA_H - 28, 0x6B7280);
    for (int a = 0; a < APP_COUNT; a++, ix += 52) {
        icon(s, a + 1, ix + 4, y + 8, 40);
        if (wins[a].open) rrect(s, ix + 20, y + ISLA_H - 8, 8, 4, 2, wins[a].minimized ? 0x9CA3AF : 0xFFFFFF, 230);
    }
    fill(s, ix + 2, y + 14, 1, ISLA_H - 28, 0x6B7280);
    int sx = ix + 16;
    // uso de CPU por núcleo (mini barras)
    extern int cpu_pct[16];
    u32 n = info.ncpu ? info.ncpu : 1;
    if (n > 8) n = 8;
    for (u32 c = 0; c < n; c++) {
        int hh = 28 * cpu_pct[c] / 100;
        rrect(s, sx + c * 8, y + 16, 5, 28, 2, 0xFFFFFF, 40);
        if (hh > 0) rrect(s, sx + c * 8, y + 44 - hh, 5, hh, 2, mix(0x22D3EE, 0xF472B6, cpu_pct[c] * 255 / 100), 255);
    }
    sx += n * 8 + 12;
    char buf[32], num[16];
    if (info.mem_total) {
        u64 used = (info.mem_total - info.mem_free) * 100 / info.mem_total;
        ustrcpy(buf, "RAM ", 32); ustrcat(buf, itoa_u(num, used), 32); ustrcat(buf, "%", 32);
        text(s, &F16, sx, y + 22, buf, 0xD1D5DB);
    }
    clock_str(buf, 0);
    text(s, &B24, x + isla_w - 18 - text_w(&B24, buf), y + 18, buf, 0xFFFFFF);
}

// ---------- Buscador (Ctrl+Espacio o botón de Bega) ----------
static const char *cmd_names[] = { "Bloquear la sesión", "Reiniciar", "Apagar" };
#define NCMDS 3
static int lres[8], nres;                     // <APP_COUNT: app; 100+i: comando; 200: Mei
static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int contains(const char *h, const char *n) {
    if (!*n) return 1;
    for (int i = 0; h[i]; i++) {
        int j = 0;
        while (n[j] && h[i + j] && lower((u8)h[i + j]) == lower((u8)n[j])) j++;
        if (!n[j]) return 1;
    }
    return 0;
}
static void launcher_search(void) {
    nres = 0;
    for (int a = 0; a < APP_COUNT; a++) if (contains(apps[a].name, lq)) lres[nres++] = a;
    if (lqlen) for (int c = 0; c < NCMDS; c++) if (contains(cmd_names[c], lq)) lres[nres++] = 100 + c;
    if (lqlen) lres[nres++] = 200;
    if (lsel >= nres) lsel = nres ? nres - 1 : 0;
}
static int lw(void) { return screen_w < 700 ? screen_w - 40 : 600; }
static void draw_launcher(Surf *s) {
    int w = lw(), x = (screen_w - w) / 2, y = screen_h / 6, h = 64 + nres * 48 + (nres ? 12 : 0);
    glass_panel(s, x, y, w, h, 22, 30);
    rrect(s, x + 10, y + 10, w - 20, 44, 16, 0x000000, 70);
    icon(s, 3, x + 20, y + 18, 28);
    if (lqlen) text(s, &B16, x + 60, y + 24, lq, 0xFFFFFF);
    else text(s, &F16, x + 60, y + 24, "Busca apps, comandos o pregunta a Mei...", 0x94A3B8);
    fill(s, x + 60 + text_w(&B16, lq) + 2, y + 22, 2, 20, accent);
    for (int i = 0; i < nres; i++) {
        int ry = y + 64 + i * 48, id = lres[i];
        if (i == lsel) rrect(s, x + 10, ry, w - 20, 44, 14, accent, 120);
        char lab[120];
        if (id < APP_COUNT) { icon(s, id + 1, x + 20, ry + 8, 28); ustrcpy(lab, apps[id].name, 120); }
        else if (id < 200) { icon(s, 0, x + 20, ry + 8, 28); ustrcpy(lab, cmd_names[id - 100], 120); }
        else { icon(s, 3, x + 20, ry + 8, 28); ustrcpy(lab, "Preguntar a Mei: ", 120); ustrcat(lab, lq, 120); }
        text(s, &B16, x + 60, ry + 14, lab, 0xFFFFFF);
        text(s, &F16, x + w - 110, ry + 14, id < APP_COUNT ? "App" : id < 200 ? "Sistema" : "Asistente", 0xA5B4FC);
    }
}
static void launcher_toggle(int on) {
    launcher = on; lqlen = 0; lq[0] = 0; lsel = 0;
    if (on) launcher_search();
    damage((screen_w - lw()) / 2 - 30, screen_h / 6 - 30, lw() + 60, 64 + 8 * 48 + 80);
}
extern void mei_ask_from_launcher(const char *q);
static void launcher_activate(void) {
    if (!nres) return;
    int id = lres[lsel];
    char q[64]; ustrcpy(q, lq, 64);
    launcher_toggle(0);
    if (id < APP_COUNT) win_open(id);
    else if (id == 100) { state = ST_LOGIN; damage_all(); }          // bloquear
    else if (id == 101 || id == 102) { if (h_power >= 0) sc(SYS_POWER, h_power, id == 101, 0); }
    else { win_open(APP_MEI); mei_ask_from_launcher(q); }
}

static void draw_toast(Surf *s) {
    int w = 340, x = screen_w - w - 16, y = 16;
    glass_panel(s, x, y, w, 72, 18, 34);
    icon(s, toast_icon, x + 14, y + 14, 44);
    text(s, &B16, x + 70, y + 16, toast_t, 0xFFFFFF);
    text(s, &F16, x + 70, y + 40, toast_b, 0xC7D2FE);
}

// Widget del escritorio: la hora en grande, la fecha y lo próximo de Mei
#define WG_X 28
#define WG_Y 28
#define WG_W 330
#define WG_H 132
static void draw_widget(Surf *s) {
    glass_panel(s, WG_X, WG_Y, WG_W, WG_H, 22, 26);
    char t[16], d[64], m[96];
    clock_str(t, 0); date_str(d);
    text(s, &B32, WG_X + 20, WG_Y + 16, t, 0xFFFFFF);
    text(s, &F16, WG_X + 22, WG_Y + 56, d, 0xC7D2FE);
    fill(s, WG_X + 20, WG_Y + 84, WG_W - 40, 1, 0x3B3F63);
    icon(s, 3, WG_X + 20, WG_Y + 94, 24);
    int k = mei_next(m, 96);
    if (!k) ustrcpy(m, "Ctrl+M: habla con Mei", 96);
    if (text_w(&F16, m) > WG_W - 74) { int n = 0; while (m[n]) n++; while (n > 3 && text_w(&F16, m) > WG_W - 74) { m[--n] = 0; } ustrcat(m, "...", 96); }
    text(s, &F16, WG_X + 54, WG_Y + 98, m, k == 2 ? 0xFDE68A : 0xE0E7FF);
}

static void draw_desktop(Surf *s) {
    blit(s, 0, 0, &wall, 0, 0, screen_w, screen_h);
    draw_widget(s);
    for (int i = 0; i < nz; i++) if (!wins[zorder[i]].minimized) draw_window(s, &wins[zorder[i]]);
    draw_isla(s);
    if (toast_ttl > 0) draw_toast(s);
    if (launcher) draw_launcher(s);
}

static void desktop_enter(void) {
    state = ST_DESKTOP;
    info_refresh();
    char b[96] = "Bega ", n[16];
    ustrcat(b, info.version, 96); ustrcat(b, " lista en ", 96);
    ustrcat(b, itoa_u(n, info.boot_ns / 1000000), 96); ustrcat(b, " ms", 96);
    char t[96]; mei_answer("hola", t, 96);           // Mei saluda según la hora del día
    for (int i = 0; t[i]; i++) if (t[i] == ',') { t[i] = 0; break; }
    ustrcat(b, " - Ctrl+Espacio para empezar", 96);
    notify(t, b);
    damage_all();
}

// ================= Presentar en pantalla =================
static int cur_x = -100, cur_y = -100;
void present(void) {
    if (dmg_any) {
        int x0 = dmg_x0 < 0 ? 0 : dmg_x0, y0 = dmg_y0 < 0 ? 0 : dmg_y0;
        int x1 = dmg_x1 > screen_w ? screen_w : dmg_x1, y1 = dmg_y1 > screen_h ? screen_h : dmg_y1;
        if (x0 < x1 && y0 < y1) {
            s_clip(&back, x0, y0, x1, y1);
            if (state == ST_LOGIN) draw_login(&back); else draw_desktop(&back);
            s_noclip(&back);
            s_clip(&fb, x0, y0, x1, y1);
            blit(&fb, x0, y0, &back, x0, y0, x1 - x0, y1 - y0);   // solo la zona cambiada
            s_noclip(&fb);
            if (cur_x < x1 && cur_x + CURSOR_W > x0 && cur_y < y1 && cur_y + CURSOR_H > y0) cursor_draw(&fb, cur_x, cur_y);
        }
        dmg_any = 0;
    }
    if (cur_x != mx || cur_y != my) {                // mover el cursor: 2 rectángulos pequeños
        blit(&fb, cur_x, cur_y, &back, cur_x < 0 ? 0 : cur_x, cur_y < 0 ? 0 : cur_y, CURSOR_W, CURSOR_H);
        cur_x = mx; cur_y = my;
        cursor_draw(&fb, cur_x, cur_y);
    }
}

// ================= Teclado español =================
static const char *km_n = "\0\0" "1234567890'\xA1" "\0\0" "qwertyuiop`+" "\0\0" "asdfghjkl\xF1\xB4\xBA" "\0\xE7" "zxcvbnm,.-";
static const char *km_s = "\0\0" "!\"\xB7$%&/()=?\xBF" "\0\0" "QWERTYUIOP^*" "\0\0" "ASDFGHJKL\xD1\xA8\xAA" "\0\xC7" "ZXCVBNM;:_";
static int shift, ctrl, altgr, caps;
static int keymap(int code) {
    if (code == 57) return ' ';
    if (code == 86) return shift ? '>' : '<';
    if (altgr) {
        switch (code) { case 2: return '|'; case 3: return '@'; case 4: return '#'; case 5: return '~';
                        case 26: return '['; case 27: return ']'; case 40: return '{'; case 43: return '}'; case 41: return '\\'; }
        return 0;
    }
    if (code < 2 || code > 53) return 0;
    int c = (u8)(shift ? km_s : km_n)[code];
    if (caps && ((c >= 'a' && c <= 'z') || c == 0xF1)) c = (u8)km_s[code];
    return c;
}

// ================= Entrada =================
static int hit_isla(int x, int y) {
    if (x < isla_x || x >= isla_x + isla_w || y < isla_y || y >= isla_y + ISLA_H) return -2;
    int ix = isla_x + 16;
    if (x < ix + 50) return -1;                           // botón de Bega
    ix += 56;
    for (int a = 0; a < APP_COUNT; a++, ix += 52) if (x >= ix && x < ix + 52) return a;
    return -3;
}

static void on_click(int x, int y) {
    if (state != ST_DESKTOP) {
        int cx, cy, cw, ch; login_layout(&cx, &cy, &cw, &ch);
        if (x >= cx + cw - 82 && x < cx + cw - 52 && y >= cy + 142 && y < cy + 172) try_login();
        return;
    }
    if (launcher) {
        int w = lw(), lx = (screen_w - w) / 2, ly = screen_h / 6;
        for (int i = 0; i < nres; i++)
            if (x >= lx && x < lx + w && y >= ly + 64 + i * 48 && y < ly + 108 + i * 48) { lsel = i; launcher_activate(); return; }
        launcher_toggle(0);
        return;
    }
    int hi = hit_isla(x, y);
    if (hi == -1) { launcher_toggle(1); return; }
    if (hi >= 0) {
        struct win *w = &wins[hi];
        if (w->open && !w->minimized && focus == hi) { w->minimized = 1; damage_win(w); focus = -1; damage(isla_x, isla_y, isla_w, ISLA_H); }
        else win_open(hi);
        return;
    }
    if (hi != -2) return;
    for (int i = nz - 1; i >= 0; i--) {                     // de arriba a abajo
        struct win *w = &wins[zorder[i]];
        if (w->minimized || x < w->x || x >= w->x + w->w || y < w->y || y >= w->y + w->h) continue;
        if (focus != w->app) { raise(w->app); damage_win(w); }
        if (y < w->y + TITLE_H) {
            if (x >= w->x + w->w - 36) { win_close(w->app); return; }
            if (x >= w->x + w->w - 64) { w->minimized = 1; damage_win(w); focus = -1; damage(isla_x, isla_y, isla_w, ISLA_H); return; }
            if (x >= w->x + w->w - 150 && x < w->x + w->w - 74) { w->show_perms = !w->show_perms; damage(w->x - 140, w->y, w->w + 160, w->h + 200); return; }
            drag = w->app; drag_dx = x - w->x; drag_dy = y - w->y;
        }
        return;
    }
}

static void on_key(int code, int val) {
    if (code == 42 || code == 54) { shift = val != 0; return; }
    if (code == 29 || code == 97) { ctrl = val != 0; return; }
    if (code == 100) { altgr = val != 0; return; }
    if (!val) return;
    if (code == 58) { caps = !caps; return; }
    int cp = keymap(code);
    if (state != ST_DESKTOP) {
        if (code == K_ENTER) { try_login(); return; }
        if (code == K_BACKSPACE) { if (pwlen) pw[--pwlen] = 0; }
        else if (cp >= 32 && cp < 127 && pwlen < 62) { pw[pwlen++] = (char)cp; pw[pwlen] = 0; }
        if (login_msg_color == 0xFCA5A5) login_msg[0] = 0;
        damage(screen_w / 2 - 240, screen_h / 2 - 140, 480, 340);
        return;
    }
    if ((ctrl && code == 57) || code == 125) { launcher_toggle(!launcher); return; }   // Ctrl+Espacio / tecla Super
    if (ctrl && !launcher) {                                       // atajos de teclado
        if (code == 50) { win_open(APP_MEI); return; }                     // Ctrl+M: Mei
        if (code == 20) { win_open(APP_TERMINAL); return; }                // Ctrl+T: Terminal
        if (code == 17 && focus >= 0) { win_close(focus); return; }        // Ctrl+W: cerrar ventana
        if (code == 15 && nz > 1) { int a = zorder[0]; if (wins[a].minimized) wins[a].minimized = 0; raise(a); damage_all(); return; }  // Ctrl+Tab
    }
    if (launcher) {
        if (code == K_ESC) launcher_toggle(0);
        else if (code == K_ENTER) launcher_activate();
        else if (code == K_DOWN) { if (lsel < nres - 1) lsel++; }
        else if (code == K_UP) { if (lsel > 0) lsel--; }
        else if (code == K_BACKSPACE) { utf8_backspace(lq, &lqlen); lsel = 0; launcher_search(); }
        else if (cp >= 32) { utf8_put(lq, &lqlen, 60, cp); lsel = 0; launcher_search(); }
        if (launcher) damage((screen_w - lw()) / 2 - 30, screen_h / 6 - 30, lw() + 60, 64 + 8 * 48 + 80);
        return;
    }
    if (focus >= 0 && wins[focus].open && apps[focus].key) apps[focus].key(&wins[focus], cp, code);
}

int cpu_pct[16];
static u64 last_idle[16], last_up;
static void on_tick(void) {
    info_refresh();
    u64 dt = info.uptime_ns - last_up;
    for (u32 c = 0; c < info.ncpu && c < 16; c++) {
        u64 di = info.idle_ns[c] - last_idle[c];
        cpu_pct[c] = dt ? (int)(100 - (di > dt ? dt : di) * 100 / dt) : 0;
        last_idle[c] = info.idle_ns[c];
    }
    last_up = info.uptime_ns;
    if (state == ST_LOGIN) { damage(0, 0, screen_w, screen_h / 2 - 100); return; }
    damage(isla_x, isla_y, isla_w, ISLA_H);
    mei_tick();
    damage(WG_X - 20, WG_Y - 20, WG_W + 40, WG_H + 40);     // el widget: reloj y cuenta atrás
    if (toast_ttl > 0 && --toast_ttl == 0) damage(screen_w - 380, 0, 380, 110);
    for (int a = 0; a < APP_COUNT; a++) if (wins[a].open && !wins[a].minimized && apps[a].tick) apps[a].tick(&wins[a]);
}

// ================= Arranque =================
int main(void) {
    info_refresh();
    screen_w = (int)info.fb_w; screen_h = (int)info.fb_h;
    u32 *vram = bega_vmo_map(H_DISPLAY, 1);
    if ((i64)vram <= 0 || !screen_w) { logmsg("bega-ui: sin pantalla\n"); return 1; }
    s_init(&fb, vram, screen_w, screen_h, (int)info.fb_pitch / 4);
    u64 px = (u64)screen_w * screen_h * 4;
    s_init(&back, ui_alloc(px), screen_w, screen_h, screen_w);
    s_init(&wall, ui_alloc(px), screen_w, screen_h, screen_w);
    s_init(&glass, ui_alloc(px), screen_w, screen_h, screen_w);
    s_init(&login_bg, ui_alloc(px), screen_w, screen_h, screen_w);
    if (!back.px || !wall.px || !glass.px || !login_bg.px) { logmsg("bega-ui: sin memoria\n"); return 1; }
    make_wallpaper();
    isla_layout();
    mx = screen_w / 2; my = screen_h / 2;
    damage_all(); present();
    logmsg("bega-ui: lista\n");

    struct { u16 type, code; i32 value; } ev[32];
    for (;;) {
        i64 r = bega_recv(H_INPUT, ev, sizeof ev);
        if (r < 0) return 1;
        int n = (int)(recv_len(r) / 8);
        for (int i = 0; i < n; i++) {
            if (ev[i].type == 2) {                         // ratón relativo
                if (ev[i].code == 0) mx += ev[i].value; else if (ev[i].code == 1) my += ev[i].value;
            } else if (ev[i].type == 3) {                  // tableta (absoluta)
                if (ev[i].code == 0) mx = ev[i].value * screen_w / 32768;
                else if (ev[i].code == 1) my = ev[i].value * screen_h / 32768;
            } else if (ev[i].type == 1 && ev[i].code == 0x110) {
                if (ev[i].value) on_click(mx, my); else drag = -1;
                buttons = ev[i].value;
            } else if (ev[i].type == 1 && ev[i].code < 0x100) on_key(ev[i].code, ev[i].value);
            else if (ev[i].type == 0x20) on_tick();
        }
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx >= screen_w) mx = screen_w - 1;
        if (my >= screen_h) my = screen_h - 1;
        if (drag >= 0 && buttons) {                        // arrastrar ventana
            struct win *w = &wins[drag];
            int nx = mx - drag_dx, ny = my - drag_dy;
            if (ny < 0) ny = 0;
            if (nx != w->x || ny != w->y) { damage_win(w); w->x = nx; w->y = ny; damage_win(w); }
        }
        present();
    }
}

__attribute__((noreturn, used)) void _start(void) { bega_exit(main()); }
