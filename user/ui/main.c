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
#include "fs.h"

struct bega_info info;
i64 h_sysinfo = -1, h_power = -1;
int screen_w, screen_h;
u32 ui_pal[8] = { 0x161618, 0x202023, 0x29292D, 0x323237, 0x2F2F34, 0xF4F4F5, 0xA1A1AA, 0x71717A };
static const u32 PAL_DARK[8]  = { 0x161618, 0x202023, 0x29292D, 0x323237, 0x2F2F34, 0xF4F4F5, 0xA1A1AA, 0x71717A };
static const u32 PAL_LIGHT[8] = { 0xEEEEF1, 0xFAFAFB, 0xE9E9EC, 0xDCDCE1, 0xD9D9DE, 0x18181B, 0x52525B, 0x8A8A93 };
static const u32 ACCENTS[6] = { 0, 0x4C8DF6, 0x9B6BF2, 0x34C27A, 0xF29B38, 0xEF5A7A };   // 0: el del texto
u32 accent = 0xF4F4F5;
int ui_theme, ui_accent;
int ui_big_cursor, ui_contrast, ui_reduce_motion;

static Surf fb, back, wall, login_bg;
static enum { ST_LOGIN, ST_DESKTOP, ST_SLEEP, ST_OFF } state = ST_LOGIN;
static int mx, my, buttons;
// Zonas a redibujar: hasta 8 rectángulos separados. Antes era uno solo que
// abarcaba todo lo cambiado: el reloj (arriba a la izquierda) y la barra (abajo
// en el centro) obligaban a repintar media pantalla cada segundo.
#define NDMG 8
static struct { int x0, y0, x1, y1; } dr[NDMG]; static int ndr;
#define dmg_any (ndr > 0)
int ui_fps, ui_ms, ui_draw_us, ui_copy_us;      // + cuánto cuesta dibujar y copiar a la pantalla
static int w_draw, w_copy;                                   // fotogramas por segundo y coste del más lento
static int frames, worst;

// ---------- Utilidades del sistema ----------
void logmsg(const char *s) { bega_write(H_LOG, s, (u64)ustrlen(s)); }
void *ui_alloc(u64 size) { i64 a = bega_mem_alloc(H_MEM, size); return a > 0 ? (void *)a : 0; }
void ui_yield(void) { bega_yield(); }
char session_user[32];                         // quien ha entrado (varios usuarios)
void info_refresh(void) { sc(SYS_INFO, h_sysinfo >= 0 ? h_sysinfo : H_DISPLAY, (i64)&info, 0); if (session_user[0]) ustrcpy(info.user, session_user, 32); }

u64 ui_now_secs(void);
u64 ui_wall_secs(void) { return info.epoch ? info.epoch + bega_time() / 1000000000ull : 0; }   // para la biblioteca C (Date de JS)
i64 ui_tz_secs(void) { return (i64)info.tz_min * 60; }
u64 ui_mono_ns(void) { return bega_time(); }
static u64 now_secs(void) { return ui_now_secs(); }
u64 ui_now_secs(void) {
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
static long area(int x0, int y0, int x1, int y1) { return (long)(x1 - x0) * (y1 - y0); }
static bega_lock_t DL;                                  // el hilo del navegador también marca zonas
static void damage_(int x, int y, int w, int h);
void damage(int x, int y, int w, int h) { bega_lock(&DL); damage_(x, y, w, h); bega_unlock(&DL); }
static void damage_(int x, int y, int w, int h) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > screen_w ? screen_w : x + w, y1 = y + h > screen_h ? screen_h : y + h;
    if (x0 >= x1 || y0 >= y1) return;
    // unir con un rectángulo existente si la unión no desperdicia mucho
    int best = -1; long bcost = 0;
    for (int i = 0; i < ndr; i++) {
        int ux0 = dr[i].x0 < x0 ? dr[i].x0 : x0, uy0 = dr[i].y0 < y0 ? dr[i].y0 : y0;
        int ux1 = dr[i].x1 > x1 ? dr[i].x1 : x1, uy1 = dr[i].y1 > y1 ? dr[i].y1 : y1;
        long extra = area(ux0, uy0, ux1, uy1) - area(dr[i].x0, dr[i].y0, dr[i].x1, dr[i].y1) - area(x0, y0, x1, y1);
        if (best < 0 || extra < bcost) { best = i; bcost = extra; }
    }
    if (best >= 0 && (bcost <= 20000 || ndr == NDMG)) {
        if (x0 < dr[best].x0) dr[best].x0 = x0;
        if (y0 < dr[best].y0) dr[best].y0 = y0;
        if (x1 > dr[best].x1) dr[best].x1 = x1;
        if (y1 > dr[best].y1) dr[best].y1 = y1;
        return;
    }
    dr[ndr].x0 = x0; dr[ndr].y0 = y0; dr[ndr].x1 = x1; dr[ndr].y1 = y1; ndr++;
}
static void damage_all(void) { damage(0, 0, screen_w, screen_h); }
void ui_damage_all(void) { damage_all(); }

// ---------- Fondo Grafito: carbón casi liso, con una luz muy suave arriba ----------
int ui_wallpaper = 0, ui_widgets_on = 1;
static const u32 wall_glow[] = { 0x2A2A2F, 0x1E2A4A, 0x1F3D3A, 0x4A2A2A, 0x22351F };
// Fondo con una foto tuya (Archivos → «Usar como fondo»): se guarda en ~/.fondo
int  bimg_decode(const unsigned char *d, int n, int *w, int *h, int *alpha, unsigned **px);
void bimg_free(void *p);
static int photo_wallpaper(void) {
    int f = fs_lookup(fs_home(), ".fondo"); struct fnode *n = f >= 0 ? fs_node(f) : 0;
    if (!n || !n->data || n->size < 8) return 0;
    int iw, ih, a; unsigned *px = 0;
    if (bimg_decode((const unsigned char *)n->data, n->size, &iw, &ih, &a, &px) || !px || iw < 1 || ih < 1) return 0;
    int W = screen_w, H = screen_h;
    long sw = (long)iw * H, sh = (long)ih * W;                  // «cubrir»: llena la pantalla y recorta lo que sobra
    int cw, ch; if (sw > sh) { ch = ih; cw = (int)((long)ih * W / H); } else { cw = iw; ch = (int)((long)iw * H / W); }
    int ox = (iw - cw) / 2, oy = (ih - ch) / 2;
    for (int y = 0; y < H; y++) {
        u32 *row = wall.px + (long)y * wall.stride; const unsigned *src = px + (long)(oy + (long)y * ch / H) * iw + ox;
        for (int x = 0; x < W; x++) row[x] = mix(src[(long)x * cw / W] & 0xFFFFFF, 0x000000, 70);   // un poco oscurecida: el texto se lee
    }
    bimg_free(px);
    return 1;
}
void ui_wallpaper_image(int node) {
    struct fnode *n = fs_node(node); if (!n || !n->data) return;
    int h = fs_home(), e; int f = fs_lookup(h, ".fondo"); if (f < 0) f = fs_create(h, ".fondo", 0, &e);
    if (f < 0 || fs_write(f, n->data, n->size, 0) < 0) { notify("Fondo", "No se pudo guardar la imagen."); return; }
    ui_set_wallpaper(5);
    if (ui_wallpaper != 5) notify("Fondo", "No se puede usar esta imagen como fondo.");
}
// Fondo dinámico: el color del cielo según la hora (amanecer, día, atardecer, noche), con transiciones suaves
static u32 sky_glow(int *minute_out) {
    char t[16]; clock_str(t, 0); int m = 12 * 60;
    if (t[0] >= '0' && t[0] <= '9') m = ((t[0] - '0') * 10 + t[1] - '0') * 60 + (t[3] - '0') * 10 + (t[4] - '0');
    if (minute_out) *minute_out = m;
    static const int K[] = { 0, 300, 420, 600, 1020, 1170, 1290, 1440 };          // 0:00 5:00 7:00 10:00 17:00 19:30 21:30 24:00
    static const u32 C[] = { 0x1A1D45, 0x1A1D45, 0x8A4A26, 0x2A5AA8, 0x2A5AA8, 0x9A3A4A, 0x1A1D45, 0x1A1D45 };
    for (int i = 0; i < 7; i++) if (m < K[i + 1]) return mix(C[i], C[i + 1], (m - K[i]) * 255 / (K[i + 1] - K[i]));
    return C[0];
}
static int sky_last = -100;
static u32 *ftmp;
// Fondo de la pantalla de entrada: el del escritorio, desenfocado y más oscuro (como un cristal)
// Fondo de la pantalla de entrada: se hace a media resolución (4 veces menos trabajo; desenfocado no se nota)
// y solo cuando hace falta enseñarlo (al arrancar o al bloquear), no cada vez que cambia el tema.
static int login_bg_dirty = 1;
static void login_bg_make(void) {
    login_bg_dirty = 0;
    int W = screen_w, H = screen_h, F = 4, w2 = W / F, h2 = H / F;      // a un cuarto de resolución
    if (!ftmp || w2 < 4 || h2 < 4) { blit(&login_bg, 0, 0, &wall, 0, 0, W, H); return; }
    u32 *sm = ftmp + W * 4; Surf half; s_init(&half, sm, w2, h2, w2);
    for (int y = 0; y < h2; y++) { u32 *o = sm + (long)y * w2;
        for (int x = 0; x < w2; x++) { u32 rb = 0, g = 0;
            for (int j = 0; j < F; j++) { const u32 *a = wall.px + (long)(F * y + j) * wall.stride + F * x; for (int i = 0; i < F; i++) { rb += a[i] & 0xFF00FF; g += a[i] & 0xFF00; } }
            o[x] = (rb >> 4 & 0xFF00FF) | (g >> 4 & 0xFF00); } }
    blur(&half, 6, 2, ftmp);
    long R2 = (long)W * W / 64 + 1;
    for (int y = 0; y < H; y++) { u32 *r = login_bg.px + (long)y * login_bg.stride; long dy = y - H / 2;
        int sy = (y * 256 + 128) / F - 128; if (sy < 0) sy = 0; int y0 = sy >> 8, fy = sy & 255; if (y0 >= h2 - 1) { y0 = h2 - 2; fy = 255; }
        const u32 *r0 = sm + (long)y0 * w2, *r1 = r0 + w2;
        int vy = (int)(dy * dy * 3 / R2);
        for (int x = 0; x < W; x++) {
            int sx = (x * 256 + 128) / F - 128; if (sx < 0) sx = 0; int x0 = sx >> 8, fx = sx & 255; if (x0 >= w2 - 1) { x0 = w2 - 2; fx = 255; }
            u32 c = mix(mix(r0[x0], r0[x0 + 1], fx), mix(r1[x0], r1[x0 + 1], fx), fy);
            long dx = x - W / 2; long d = dx * dx / R2 + vy; int k = 70 + (int)(d > 60 ? 60 : d); r[x] = mix(c, 0x000000, k); } }   // viñeta suave
}
static u32 wall_key = 0xFFFFFFFF;                                   // fondo ya hecho con estos datos: no repetirlo
static void make_wallpaper(void) {
    if (ui_wallpaper == 5) { wall_key = 0xFFFFFFFF; if (photo_wallpaper()) { login_bg_dirty = 1; return; } ui_wallpaper = 0; }
    int W = screen_w, H = screen_h, cx = W / 2, cy = -H / 3, R = W;
    u32 glow = wall_glow[ui_wallpaper % 5]; int strength = ui_wallpaper ? 1 : 3;   // los de color, bien visibles
    if (ui_wallpaper == 6) { glow = sky_glow(&sky_last); strength = 1; }
    u32 key = (glow ^ C_BG * 2654435761u) + (u32)ui_wallpaper * 7 + (u32)strength;
    if (key == wall_key) return;
    wall_key = key; login_bg_dirty = 1;
    u32 lut[29]; for (int t = 0; t <= 28; t++) lut[t] = mix(C_BG, glow, t * 255 / 28 / strength);
    u64 K = ((u64)28 << 40) / ((u64)R * R);                         // t = 28 - 28·(dx²+dy²)/R², con una multiplicación
    for (int y = 0; y < H; y++) {
        u32 *row = wall.px + (long)y * wall.stride; long dy = (y - cy) * 2; u64 dy2 = (u64)(dy * dy);
        for (int x = 0; x < cx; x++) {                              // simétrico: la mitad y espejo
            long dx = x - cx; u64 k = ((u64)(dx * dx) + dy2) * K >> 40;
            u32 c = lut[k >= 28 ? 0 : 28 - k]; row[x] = c; row[W - 1 - x] = c;
        }
        if (W & 1) { u64 k = dy2 * K >> 40; row[cx] = lut[k >= 28 ? 0 : 28 - k]; }
    }
}

// Panel: superficie lisa con filo de 1 px y una sombra suave (sin cristal)
static void glass_panel(Surf *s, int x, int y, int w, int h, int r, int veil) {
    (void)veil;
    shadow(s, x, y, w, h, r, 18, 70);
    rrect(s, x, y, w, h, r, C_PANEL, 255);
    rrect_line(s, x, y, w, h, r, 0xFFFFFF, 16);
}

// ================= LOGIN =================
static char pw[64]; static int pwlen;
static char login_msg[96]; static u32 login_msg_color;
static u64 last_input; int ui_autolock;                     // bloqueo automático: minutos (0 = nunca)
static int shake, login_focus = 1;           // el campo empieza listo para escribir

// ---- Usuarios: el de fábrica + los que se crean en Ajustes ----
#define NUSR 9
static char unames[NUSR][32]; static int nusr, usel;       // unames[0]: el de fábrica
static const char *hx = "0123456789abcdef";
static int users_file(int create) {
    int r = fs_root(); if (r < 0) return -1;                  // /.usuarios (nombre, sal y huella; nunca la contraseña)
    int f = fs_lookup(r, ".usuarios"); if (f < 0 && create) { int e; f = fs_create(r, ".usuarios", 0, &e); }
    return f;
}
static void users_boot(void) {                              // antes del login: dárselos al llavero
    ustrcpy(unames[0], info.user[0] ? info.user : "Arnau", 32); nusr = 1;
    fs_init(info.user);
    int f = users_file(0); struct fnode *fn = f >= 0 ? fs_node(f) : 0;
    if (!fn || !fn->data) return;
    const char *d = fn->data; int len = fn->size, i = 0;
    while (i < len && nusr < NUSR) {
        char line[200]; int k = 0; while (i < len && d[i] != '\n') { if (k < 199) line[k++] = d[i]; i++; } line[k] = 0; i++;
        int c1 = -1, c2 = -1; for (int j = 0; line[j]; j++) if (line[j] == ':') { if (c1 < 0) c1 = j; else { c2 = j; break; } }
        if (c1 < 1 || c2 < 0 || k - c2 - 1 != 64 || c2 - c1 - 1 != 32) continue;
        u8 req[128]; int n = 0; req[n++] = 1; req[n++] = 'L';
        for (int j = 0; j < c1 && j < 31; j++) req[n++] = (u8)line[j]; req[n++] = 0;
        for (int j = c1 + 1; j + 1 < k; j += 2) { if (j == c2) { j--; continue; }
            int a = 0, b = 0; for (int z = 0; z < 16; z++) { if (hx[z] == line[j]) a = z; if (hx[z] == line[j + 1]) b = z; } req[n++] = (u8)(a * 16 + b); }
        if (n != 2 + c1 + 1 + 48) continue;
        if (bega_call(H_KEYRING, req, (u64)n) >= 0 && req[0] == 'O') { ustrcpy(unames[nusr], line, 32); unames[nusr][c1] = 0; nusr++; }
    }
}
static void users_save_line(const char *name, const u8 *salt, const u8 *hash, int remove) {
    int f = users_file(1); if (f < 0) return;
    struct fnode *fn = fs_node(f); static char out[2048]; int o = 0;
    if (fn && fn->data) {                                    // copiar las demás líneas
        const char *d = fn->data; int len = fn->size, i = 0;
        while (i < len) { int a = i; while (i < len && d[i] != '\n') i++; int l = i - a; i++;
            int nl = 0; while (nl < l && d[a + nl] != ':') nl++;
            int same = nl == ustrlen(name); for (int z = 0; same && z < nl; z++) if ((d[a + z] | 32) != (name[z] | 32)) same = 0;
            if (same || l <= 0 || o + l + 2 >= (int)sizeof out) continue;
            for (int z = 0; z < l; z++) out[o++] = d[a + z]; out[o++] = '\n'; }
    }
    if (!remove && o + 120 < (int)sizeof out) {
        for (int z = 0; name[z]; z++) out[o++] = name[z]; out[o++] = ':';
        for (int z = 0; z < 16; z++) { out[o++] = hx[salt[z] >> 4]; out[o++] = hx[salt[z] & 15]; } out[o++] = ':';
        for (int z = 0; z < 32; z++) { out[o++] = hx[hash[z] >> 4]; out[o++] = hx[hash[z] & 15]; } out[o++] = '\n';
    }
    fs_write(f, out, o, 0); fs_mark_dirty();
}
// Ajustes ▸ Usuarios: crear (o borrar) con la contraseña del administrador
int ui_user_add(const char *admin, const char *name, const char *pw) {
    if (!name[0] || !pw[0] || nusr >= NUSR) return -1;
    for (int i = 0; i < nusr; i++) { int same = 1; for (int z = 0; same && (name[z] || unames[i][z]); z++) if ((name[z] | 32) != (unames[i][z] | 32)) same = 0; if (same) return -2; }
    u8 req[200]; int n = 0; req[n++] = 1; req[n++] = 'A';
    for (int i = 0; admin[i] && n < 70; i++) req[n++] = (u8)admin[i]; req[n++] = 0;
    for (int i = 0; name[i] && i < 31; i++) req[n++] = (u8)name[i]; req[n++] = 0;
    for (int i = 0; pw[i] && n < 190; i++) req[n++] = (u8)pw[i];
    i64 r = bega_call(H_KEYRING, req, (u64)n);
    int ok = r >= 0 && req[0] == 'O' && req[1] == 'K';
    if (ok) { users_save_line(name, req + 2, req + 18, 0); ustrcpy(unames[nusr++], name, 32); }
    for (int i = 0; i < (int)sizeof req; i++) ((volatile u8 *)req)[i] = 0;
    return ok ? 0 : -3;
}
int ui_user_del(const char *admin, int idx) {
    if (idx <= 0 || idx >= nusr) return -1;
    u8 req[200]; int n = 0; req[n++] = 1; req[n++] = 'D';
    for (int i = 0; admin[i] && n < 70; i++) req[n++] = (u8)admin[i]; req[n++] = 0;
    for (int i = 0; unames[idx][i]; i++) req[n++] = (u8)unames[idx][i]; req[n++] = 0;
    i64 r = bega_call(H_KEYRING, req, (u64)n);
    int ok = r >= 0 && req[0] == 'O' && req[1] == 'K';
    for (int i = 0; i < (int)sizeof req; i++) ((volatile u8 *)req)[i] = 0;
    if (!ok) return -3;
    users_save_line(unames[idx], 0, 0, 1);
    for (int i = idx; i + 1 < nusr; i++) ustrcpy(unames[i], unames[i + 1], 32);
    nusr--; if (usel >= nusr) usel = 0;
    return 0;
}
int ui_users(const char **names) { for (int i = 0; i < nusr; i++) names[i] = unames[i]; return nusr; }
static void login_layout(int *cx, int *cy, int *cw, int *ch) { *cw = 360; *ch = 280; *cx = (screen_w - *cw) / 2 + shake; *cy = screen_h / 2 - 90; }

#define NNOT 24
static struct { char t[64], b[96]; u64 at; } nots[NNOT]; static int nnot, unread, dnd;
static u64 now_ms(void);
// ---- Pantalla de bloqueo: lo que ha llegado mientras no estabas y la música ----
static u64 lock_at;
int music_now(char *name, int max, int *pos, int *len); int music_cmd(int c);
static void lock_music_rect(int *x, int *y, int *w, int *h) { *w = 440; *h = 72; *x = (screen_w - *w) / 2; *y = screen_h - 150; }
static void lock_extras(Surf *s) {
    if (!session_user[0]) return;                                 // primer arranque: aún no hay sesión
    int k = 0; for (int i = 0; i < nnot && i < NNOT; i++) if (nots[i].at > lock_at) k++;
    if (k) {                                                      // solo el título: el resto, al entrar
        int show = k < 3 ? k : 3, x = 40, y = screen_h - 110 - show * 54 - 34;
        char h[48]; char nb[16]; ustrcpy(h, itoa_u(nb, (u64)k), 48); ustrcat(h, k == 1 ? " notificación mientras no estabas" : " notificaciones mientras no estabas", 48);
        text(s, &B16, x + 4, y, h, C_TXT); y += 30;
        for (int i = 0, j = 0; i < nnot && j < show; i++) { if (nots[i].at <= lock_at) continue;
            rrect(s, x, y, 320, 46, 12, C_PANEL, 230); rrect_line(s, x, y, 320, 46, 12, 0xFFFFFF, 18);
            char ln[160]; ustrcpy(ln, nots[i].t, 160); if (nots[i].b[0]) { ustrcat(ln, " · ", 160); ustrcat(ln, nots[i].b, 160); }
            if (text_w(&F16, ln) > 236) { int l = ustrlen(ln);
                for (;;) { l--; while (l > 0 && ((u8)ln[l] & 0xC0) == 0x80) l--; ln[l] = 0;
                    char tmp[164]; ustrcpy(tmp, ln, 160); ustrcat(tmp, "...", 164); if (l <= 1 || text_w(&F16, tmp) <= 236) { ustrcpy(ln, tmp, 160); break; } } }
            text(s, &F16, x + 16, y + 13, ln, C_TXT);
            u64 ago = (now_ms() - nots[i].at) / 60000; char a[24]; if (!ago) ustrcpy(a, "ahora", 24); else { ustrcpy(a, itoa_u(nb, ago), 24); ustrcat(a, " min", 24); }
            text(s, &F16, x + 304 - text_w(&F16, a), y + 13, a, C_TXT3);
            y += 54; j++; }
    }
    char nm[64]; int pos, len, st = music_now(nm, 64, &pos, &len);
    if (st) {
        int x, y, w, h; lock_music_rect(&x, &y, &w, &h);
        rrect(s, x, y, w, h, 18, C_PANEL, 235); rrect_line(s, x, y, w, h, 18, 0xFFFFFF, 20);
        rrect(s, x + 14, y + 14, 44, 44, 10, accent, 255);           // carátula: una nota
        fill(s, x + 38, y + 22, 3, 22, 0xFFFFFF); rrect(s, x + 29, y + 38, 12, 10, 5, 0xFFFFFF, 255); fill(s, x + 38, y + 22, 9, 3, 0xFFFFFF);
        char t[64]; ustrcpy(t, nm, 34); if (ustrlen(nm) > 33) ustrcat(t, "...", 64);
        text(s, &B16, x + 72, y + 16, t, C_TXT);
        text(s, &F16, x + 72, y + 40, st == 1 ? "Sonando" : "En pausa", C_TXT3);
        if (len > 0) { int pw2 = 200, px = x + 72, py = y + 64; fill(s, px, py, pw2, 2, C_PANEL2); fill(s, px, py, (int)((long)pw2 * (pos < len ? pos : len) / len), 2, accent); }
        int bx = x + w - 96, by = y + 18;                            // ⏯ y ⏭
        rrect(s, bx, by, 36, 36, 18, C_TXT, 255);
        if (st == 1) { fill(s, bx + 12, by + 11, 4, 14, C_BG); fill(s, bx + 20, by + 11, 4, 14, C_BG); }
        else for (int i = 0; i < 7; i++) fill(s, bx + 14 + i, by + 11 + i, 1, 14 - 2 * i, C_BG);
        int nx = bx + 46; rrect(s, nx, by, 36, 36, 18, C_PANEL2, 255);
        for (int i = 0; i < 6; i++) fill(s, nx + 11 + i, by + 12 + i, 1, 12 - 2 * i, C_TXT);
        fill(s, nx + 22, by + 12, 3, 12, C_TXT);
    }
}
static int lock_click(int x, int y) {
    if (!session_user[0]) return 0;
    char nm[64]; int pos, len, st = music_now(nm, 64, &pos, &len); if (!st) return 0;
    int mx, my, w, h; lock_music_rect(&mx, &my, &w, &h);
    int bx = mx + w - 96, by = my + 18;
    if (y >= by && y < by + 36 && x >= bx && x < bx + 36) { music_cmd(st == 1 ? 1 : 0); damage(mx, my, w, h); return 1; }
    if (y >= by && y < by + 36 && x >= bx + 46 && x < bx + 82) { music_cmd(2); damage(mx, my, w, h); return 1; }
    return 0;
}

// Letras grandes y nítidas (las vectoriales del navegador) para el reloj de la pantalla de bloqueo
void rp_text(Surf *s, int face, int px, float x, int y, const char *t, int n, u32 col, float lsp);
float rl_text_w(int face, int px, const char *t, int n, float lsp);
int bf_face(int family, int bold, int italic);
static void big_text_c(Surf *s, int px, int bold, int cx, int base, const char *t, u32 col, float lsp) {
    int f = bf_face(0, bold, 0), n = ustrlen(t); float w = rl_text_w(f, px, t, n, lsp);
    rp_text(s, f, px, (float)cx - w / 2, base, t, n, 0xFF000000u | col, lsp);
}
static int anim_vis(struct anim *a); static int anim_running(struct anim *a); static int anim_p(struct anim *a); static int ease(int p); static void anim_start(struct anim *a, int dir, int dur);
static int fade_begin(Surf *s, int x, int y, int w, int h); static void fade_end(Surf *s, int a);
static struct anim lgan, lxan, lkan;                         // aparecer el login · login → escritorio · escritorio → bloqueo
static u32 *lsnap;                                           // foto de la pantalla para las transiciones
static void draw_login_raw(Surf *s) {
    if (login_bg_dirty) login_bg_make();
    blit(s, 0, 0, &login_bg, 0, 0, screen_w, screen_h);
    char t[16], d[64];
    clock_str(t, 0); date_str(d);
    int top = screen_h / 2 - 340;
    big_text_c(s, 124, 0, screen_w / 2, top + 110, t, C_TXT, -2);       // reloj grande, fino y nítido
    big_text_c(s, 20, 0, screen_w / 2, top + 150, d, C_TXT2, 0);
    int x, y, w, h;
    login_layout(&x, &y, &w, &h);
    int cx = x + w / 2, ay = y + 20;
    glass_panel(s, cx - 170, ay - 26, 340, 252, 22, 0);                  // tarjeta de cristal
    rrect_line(s, cx - 170, ay - 26, 340, 252, 22, 0xFFFFFF, 18);
    hgrad_rr(s, cx - 34, ay, 68, 68, 34, 0x6B6B76, 0x2A2A30);   // avatar con degradado
    rrect_line(s, cx - 34, ay, 68, 68, 34, 0xFFFFFF, 40);
    const char *who = nusr ? unames[usel] : (info.user[0] ? info.user : "Arnau");
    char ini[2] = { who[0] >= 'a' && who[0] <= 'z' ? (char)(who[0] - 32) : who[0], 0 };
    big_text_c(s, 30, 1, cx, ay + 45, ini, 0xFFFFFF, 0);
    big_text_c(s, 18, 1, cx, ay + 96, who, C_TXT, 0);
    if (nusr > 1) {                                             // elegir usuario: ↑ ↓ o clic
        int tw = 0; for (int i = 0; i < nusr; i++) tw += text_w(&F16, unames[i]) + 28 + 8;
        int ux = cx - tw / 2, uy = y + h + 30;
        for (int i = 0; i < nusr; i++) { int w2 = text_w(&F16, unames[i]) + 28;
            rrect(s, ux, uy, w2, 30, 15, i == usel ? C_TXT : C_PANEL2, 255); text(s, &F16, ux + 14, uy + 6, unames[i], i == usel ? C_BG : C_TXT2); ux += w2 + 8; }
    }
    int fx = cx - 130, fy = ay + 116, fw = 260, fh = 40;
    rrect(s, fx, fy, fw, fh, 20, C_BG, 255);                             // campo de contraseña (píldora)
    rrect_line(s, fx, fy, fw, fh, 20, 0xFFFFFF, login_focus ? (pwlen ? 70 : 44) : 20);
    if (pwlen) {
        for (int i = 0; i < pwlen && i < 18; i++) rrect(s, fx + 18 + i * 11, fy + 17, 6, 6, 3, C_TXT, 255);
    } else text(s, &F16, fx + 18, fy + 11, "Contraseña", C_TXT3);
    if (login_focus && ((now_ms() / 530) & 1) == 0) fill(s, fx + 17 + (pwlen ? (pwlen < 18 ? pwlen : 18) * 11 : 0), fy + 11, 1, 18, C_TXT);   // cursor que parpadea
    rrect(s, fx + fw - 34, fy + 6, 28, 28, 14, pwlen ? C_TXT : C_PANEL2, 255);   // entrar
    u32 ac = pwlen ? C_BG : C_TXT3;
    for (int i = 0; i < 5; i++) { fill(s, fx + fw - 22 + i, fy + 15 + i, 2, 1, ac); fill(s, fx + fw - 22 + i, fy + 24 - i, 2, 1, ac); }
    fill(s, fx + fw - 26, fy + 19, 9, 2, ac);
    text_c(s, &F16, cx, fy + 56, login_msg[0] ? login_msg : (session_user[0] ? "Bloqueado · Intro para entrar" : "Pulsa Intro para entrar"), login_msg[0] ? login_msg_color : C_TXT3);
#ifdef BEGA_PW_HINT
    if (usel == 0 && !session_user[0]) text_c(s, &F16, cx, fy + 78, "Contraseña de fábrica: bega", C_TXT3);
#endif
    lock_extras(s);
    char foot[80] = "Bega ";
    ustrcat(foot, info.version, 80); ustrcat(foot, "  ·  ", 80); ustrcat(foot, info.arch, 80);
    text_c(s, &F16, screen_w / 2, screen_h - 40, foot, C_TXT3);
}
// la foto de la pantalla, más grande o más pequeña (sc en 1/256) y medio transparente (al 0..255)
static void draw_snap_xf(Surf *s, const u32 *src, int sc, int al) {
    if (!src || al <= 0) return;
    int cx = screen_w / 2, cy = screen_h / 2;
    if (sc == 256) {                                            // sin escala: mezcla rápida de dos canales a la vez
        u32 a = al >= 255 ? 256 : al, b = 256 - a;
        for (int y = s->cy0; y < s->cy1; y++) { const u32 *r = src + (long)y * screen_w; u32 *d = s->px + (long)y * s->stride;
            for (int x = s->cx0; x < s->cx1; x++) { u32 p = d[x], q = r[x];
                u32 rb = ((p & 0xFF00FF) * b + (q & 0xFF00FF) * a) >> 8 & 0xFF00FF, g = ((p & 0xFF00) * b + (q & 0xFF00) * a) >> 8 & 0xFF00;
                d[x] = rb | g; } }
        return;
    }
    for (int y = s->cy0; y < s->cy1; y++) {
        int sy = cy + (int)((long)(y - cy) * 256 / sc); if (sy < 0 || sy >= screen_h) continue;
        const u32 *r = src + (long)sy * screen_w; u32 *d = s->px + (long)y * s->stride;
        for (int x = s->cx0; x < s->cx1; x++) { int sx = cx + (int)((long)(x - cx) * 256 / sc); if (sx < 0 || sx >= screen_w) continue;
            d[x] = al >= 255 ? r[sx] : mix(d[x], r[sx], al); }
    }
}
static void draw_login(Surf *s) {
    int v = anim_vis(&lgan);
    if (v < 256 && anim_running(&lgan)) { if (fade_begin(s, 0, 0, screen_w, screen_h)) { draw_login_raw(s); fade_end(s, v * 255 / 256); } }
    else draw_login_raw(s);
    if (anim_running(&lkan)) {                                  // bloquear: el escritorio se aleja y se desvanece
        int p = ease(anim_p(&lkan)); draw_snap_xf(s, lsnap, 256 - 20 * p / 256, 255 - p * 255 / 256);
    }
}

static void desktop_enter(void);

static void try_login(void) {
    char req[160]; int n = 0;
    const char *who = nusr ? unames[usel] : (info.user[0] ? info.user : "Arnau");
    for (int i = 0; who[i] && n < 60; i++) req[n++] = who[i];
    req[n++] = 0;
    for (int i = 0; i < pwlen; i++) req[n++] = pw[i];
    ustrcpy(login_msg, "Comprobando...", 64); login_msg_color = C_TXT2;
    damage_all();
    extern void present(void); present();
    i64 r = bega_call(H_KEYRING, req, (u64)n);
    int ok = r >= 0 && req[0] == 'O' && req[1] == 'K';       // la respuesta llega en req
    if (ok) { extern void keys_unlock(const char *, const char *, int); keys_unlock(who, pw, pwlen); }   // abre el llavero de las webs
    for (int i = 0; i < (int)sizeof req; i++) ((volatile char *)req)[i] = 0;   // no dejar la clave en memoria
    for (int i = 0; i < pwlen; i++) ((volatile char *)pw)[i] = 0;
    pwlen = 0; pw[0] = 0;
    if (ok) {
        h_sysinfo = ((r >> 16) & 0xFF) - 1;                  // ¡las llaves de la sesión!
        h_power = ((r >> 24) & 0xFF) - 1;
        login_msg[0] = 0;
        if (lsnap) { s_noclip(&back); draw_login_raw(&back); for (long i = 0; i < (long)screen_w * screen_h; i++) lsnap[i] = back.px[(i / screen_w) * back.stride + i % screen_w]; anim_start(&lxan, 1, 520); }   // la pantalla de entrada se va hacia ti
        if (session_user[0] && ustrcmp_(session_user, who)) {   // otro usuario: sus ventanas no se ven
            extern void ui_close_all(void); ui_close_all();
        }
        ustrcpy(session_user, who, 32); ustrcpy(info.user, who, 32);
        fs_set_user(who); { extern void mei_forget_user(void); mei_forget_user(); }
        desktop_enter();
        return;
    }
    ustrcpy(login_msg, "Contraseña incorrecta", 64); login_msg_color = C_ERR;
    static const int off[] = { -14, 12, -10, 8, -5, 3, 0 };    // "sacudida"
    for (int i = 0; i < 7; i++) { shake = off[i]; damage(screen_w / 2 - 240, screen_h / 2 - 140, 480, 340); present(); bega_sleep(25); }
}

// ================= ESCRITORIO =================
static struct win wins[APP_COUNT];
static int zorder[APP_COUNT], nz;
static int focus = -1, drag = -1, drag_dx, drag_dy, app_press = -1;   // app_press: app con el botón pulsado dentro
static int launcher, lsel, launcher_dy; static char lq[64]; static int lqlen;
static char toast_t[64], toast_b[96]; static int toast_ttl, toast_icon;

// ================= Animaciones (60 fps) =================
// Cada elemento que aparece o desaparece lleva una animación: inicio,
// duración y sentido. Mientras alguna está en marcha, la interfaz dibuja un
// fotograma cada 16 ms; cuando no, duerme hasta el siguiente evento (0% CPU).
// Curva "ease-out" cúbica: arranca rápido y frena suave, como en macOS/iOS.
static u64 frame_now;
static u64 now_ms(void) { return bega_time() / 1000000ull; }
static int anim_p(struct anim *a) {
    if (!a->t0) return 256;
    u64 d = frame_now - a->t0;
    return d >= (u64)a->dur ? 256 : (int)(d * 256 / (u64)a->dur);
}
static int ease(int p) { int q = 256 - p; return 256 - q * q / 256 * q / 256; }
static int anim_vis(struct anim *a) { int e = ease(anim_p(a)); return a->dir < 0 ? 256 - e : e; }
// Muelle amortiguado (ζ 0,68): llega rápido, se pasa un 5% y se asienta. Como las ventanas de iOS/macOS.
static const short SPR[65] = { 0, 5, 17, 36, 57, 81, 105, 129, 152, 172, 191, 208, 222, 234, 244, 252, 258, 263, 266, 268, 270, 270, 270, 269, 268, 267, 266, 264, 263, 262, 261, 260, 259, 258, 257, 257, 256, 256, 256, 255, 255, 255, 255, 255, 255, 255, 255, 255, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256, 256 };
static int spring(int p) { if (p >= 256) return 256; if (p <= 0) return 0; int i = p >> 2, f = p & 3; return (SPR[i] * (4 - f) + SPR[i + 1] * f) >> 2; }
static int spring_vis(struct anim *a) { int p = anim_p(a); return a->dir < 0 ? 256 - ease(p) : spring(p); }   // entra con muelle, sale suave
static int anim_running(struct anim *a) { return a->t0 && frame_now - a->t0 < (u64)a->dur; }
static void anim_start(struct anim *a, int dir, int dur) {
    int p = anim_p(a), np = (a->t0 && a->dir == -dir && p < 256) ? 256 - p : 0;   // invertir a medio camino
    if (ui_reduce_motion) dur = 1;                     // menos movimiento: todo aparece al momento
    a->dir = dir; a->dur = dur;
    a->t0 = frame_now - (u64)np * (u64)dur / 256;
    if (!a->t0) a->t0 = 1;
}
static struct anim lan = { 0, 0, -1 }, tan = { 0, 0, -1 }, san = { 0, 0, -1 }, ian;   // buscador, aviso, menú (ocultos al empezar), entrada al escritorio

// Fundido: se guarda lo que hay debajo, se dibuja el elemento encima y se
// mezclan ambos con la opacidad del momento. Solo dentro de la zona a redibujar.
static int fr0x, fr0y, fr1x, fr1y;
static int fade_begin(Surf *s, int x, int y, int w, int h) {
    fr0x = x > s->cx0 ? x : s->cx0; fr0y = y > s->cy0 ? y : s->cy0;
    fr1x = x + w < s->cx1 ? x + w : s->cx1; fr1y = y + h < s->cy1 ? y + h : s->cy1;
    if (fr0x >= fr1x || fr0y >= fr1y) return 0;
    for (int yy = fr0y; yy < fr1y; yy++) {
        u32 *src = s->px + (long)yy * s->stride, *dst = ftmp + (long)yy * screen_w;
        for (int xx = fr0x; xx < fr1x; xx++) dst[xx] = src[xx];
    }
    return 1;
}
static void fade_end(Surf *s, int a) {
    if (a >= 255) return;
    for (int yy = fr0y; yy < fr1y; yy++) {
        u32 *px = s->px + (long)yy * s->stride, *old = ftmp + (long)yy * screen_w;
        for (int xx = fr0x; xx < fr1x; xx++) px[xx] = mix(old[xx], px[xx], a);
    }
}

#define ISLA_H 60
static int isla_x, isla_y, isla_w;
static int dock_shown(int a) { return app_installed(a) && a != APP_WELCOME; }   // Bienvenida: solo desde el lanzador
static void isla_layout(void) {
    int k = 0; for (int a = 0; a < APP_COUNT; a++) k += dock_shown(a);
    isla_w = 16 + 48 + 12 + k * 52 + 16 + 230;
    isla_x = (screen_w - isla_w) / 2; isla_y = screen_h - ISLA_H - 14;
}

static void toast(const char *t, const char *b) {
    ustrcpy(toast_t, t, 64); ustrcpy(toast_b, b, 96); toast_ttl = 6; toast_icon = 0;
    anim_start(&tan, 1, 260);
    damage(screen_w - 520, 0, 520, 120);
}
// Avisos de Mei: con su icono y más tiempo en pantalla
// ---- Centro de notificaciones ----
void notify(const char *t, const char *b) {
    for (int i = (nnot < NNOT ? nnot : NNOT - 1); i > 0; i--) nots[i] = nots[i - 1];   // la más nueva arriba
    ustrcpy(nots[0].t, t, 64); ustrcpy(nots[0].b, b, 96); nots[0].at = now_ms(); if (nnot < NNOT) nnot++;
    unread++;
    if (!dnd) { toast(t, b); toast_icon = 3; toast_ttl = 10; }
}

void damage_win(struct win *w) { damage(w->x - 40, w->y - 40, w->w + 80, w->h + 96); }

static void raise(int app) {
    int j = 0;
    for (int i = 0; i < nz; i++) if (zorder[i] != app) zorder[j++] = zorder[i];
    zorder[j++] = app; nz = j; focus = app;
}
int ui_focused(void) { return focus; }
void ui_raise(int app) { if (app >= 0 && app < APP_COUNT && wins[app].open) { raise(app); damage_all(); } }
int ui_win_open(int a) { return a >= 0 && a < APP_COUNT && wins[a].open; }

// ---- Escritorios virtuales y ventanas encajadas ----
#define NDESK 4
static int cur_desk; static u64 desk_osd_t;
static int vis(struct win *w) { return w->open && !w->minimized && w->desk == cur_desk; }
static void work_area(int *x, int *y, int *w, int *h) { *x = 8; *y = 8; *w = screen_w - 16; *h = screen_h - ISLA_H - 14 - 22; }
static void win_snap(struct win *w, int how) {               // 1 mitad izquierda, 2 derecha, 3 pantalla completa, 0 volver
    damage_win(w);
    w->ax = w->x; w->ay = w->y; w->aw = w->w; w->ah = w->h; anim_start(&w->gan, 1, 380);   // el cambio de tamaño se anima
    if (how && !w->snap) { w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h; }
    int ax, ay, aw, ah; work_area(&ax, &ay, &aw, &ah);
    if (how == 1) { w->x = ax; w->y = ay; w->w = aw / 2 - 4; w->h = ah; }
    else if (how == 2) { w->x = ax + aw / 2 + 4; w->y = ay; w->w = aw / 2 - 4; w->h = ah; }
    else if (how == 3) { w->x = ax; w->y = ay; w->w = aw; w->h = ah; }
    else if (w->snap) { w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh; }
    w->snap = how;
    damage_win(w);
}
// ---- Capturas de pantalla: Impr Pant o Ctrl+Mayús+S -> Imágenes/Captura ... .png ----
long png_encode(const u32 *px, int w, int h, int stride, u8 **out);
void free(void *p);
static void save_png(int x0, int y0, int w, int h);
static void screenshot(void) { save_png(0, 0, screen_w, screen_h); }
// Captura de una zona (Ctrl+Mayús+A): arrastra un rectángulo; Esc cancela
static int shot_sel, shot_x0, shot_y0;
static void shot_rect(int x1, int y1, int *x, int *y, int *w, int *h) {
    *x = shot_x0 < x1 ? shot_x0 : x1; *y = shot_y0 < y1 ? shot_y0 : y1;
    *w = (shot_x0 > x1 ? shot_x0 : x1) - *x; *h = (shot_y0 > y1 ? shot_y0 : y1) - *y;
}
static void save_png(int x0, int y0, int w, int h) {
    if (w < 4 || h < 4) return;
    u8 *png = 0; long n = png_encode(back.px + (long)y0 * back.stride + x0, w, h, back.stride, &png);
    if (n <= 0 || !png) { notify("Captura", "No hay memoria para guardarla."); return; }
    int hm = fs_home(), e; int d = fs_lookup(hm, "Imágenes"); if (d < 0) d = fs_create(hm, "Imágenes", 1, &e);
    char nm[64] = "Captura "; char t[16]; clock_str(t, 1);
    for (int i = 0; t[i]; i++) if (t[i] == ':') t[i] = '.';
    ustrcat(nm, t, 64); ustrcat(nm, ".png", 64);
    int f = d >= 0 ? fs_create(d, nm, 0, &e) : -1;
    if (f >= 0 && fs_write(f, (const char *)png, (int)n, 0) >= 0) { fs_mark_dirty(); char b[96]; ustrcpy(b, nm, 96); ustrcat(b, " · en Imágenes", 96); notify("Captura guardada", b); }
    else notify("Captura", "No se pudo guardar.");
    free(png);
}
static void refocus(void);
void ui_dock_changed(void) { damage(isla_x - 80, isla_y - 50, isla_w + 160, ISLA_H + 60); isla_layout(); damage_all(); }
int win_visible(int a) { return wins[a].open && !wins[a].minimized && wins[a].desk == cur_desk; }
void ui_close_all(void) { for (int a = 0; a < APP_COUNT; a++) wins[a].open = 0; nz = 0; focus = -1; }
static struct anim dan; static int desk_prev = -1, desk_dirn;            // cambio de escritorio: se deslizan
static int desk_anim_on(void) { return desk_prev >= 0 && anim_running(&dan); }
static void desk_switch(int d) {
    if (d < 0 || d >= NDESK || d == cur_desk) return;
    desk_prev = cur_desk; desk_dirn = d > cur_desk ? 1 : -1; anim_start(&dan, 1, 420);
    cur_desk = d; desk_osd_t = now_ms() ? now_ms() : 1;
    refocus(); damage_all();
}
static void recent_note(int a);
void win_open(int a) {
    struct win *w = &wins[a];
    recent_note(a);
    if (w->open && w->desk != cur_desk) { w->desk = cur_desk; damage_all(); }   // la ventana viene al escritorio actual
    if (!w->open) {
        w->desk = cur_desk; w->snap = 0;
        w->app = a; w->open = 1; w->minimized = 0; w->show_perms = 0;
        w->w = apps[a].w; w->h = apps[a].h;
        if (w->w > screen_w - 40) w->w = screen_w - 40;
        if (w->h > screen_h - ISLA_H - 60) w->h = screen_h - ISLA_H - 60;
        w->x = (screen_w - w->w) / 2 + (a - 1) * 28; w->y = (screen_h - ISLA_H - w->h) / 2 - 10 + (a - 1) * 20;
        if (w->x + w->w > screen_w - 10) w->x = screen_w - 10 - w->w;
        if (w->y + w->h > screen_h - ISLA_H - 30) w->y = screen_h - ISLA_H - 30 - w->h;
        if (w->x < 10) w->x = 10;
        if (w->y < 10) w->y = 10;
        if (apps[a].open) apps[a].open(w);
    }
    if (w->minimized || w->closing || anim_vis(&w->an) < 256 || !w->an.t0) { w->akind = w->minimized || w->closing == 2; anim_start(&w->an, 1, w->akind ? 460 : 400); }   // aparecer (desde el Dock si estaba minimizada)
    w->minimized = 0; w->closing = 0;
    raise(a);
    damage_win(w);
    damage(isla_x, isla_y, isla_w, ISLA_H);
}
static void refocus(void) {
    focus = -1;
    for (int i = nz - 1; i >= 0; i--) if (!wins[zorder[i]].minimized && !wins[zorder[i]].closing && wins[zorder[i]].desk == cur_desk) { focus = zorder[i]; break; }
}
// Cerrar o minimizar: primero la animación de salida; al terminar, se aplica
static void win_leave(int a, int how) {
    struct win *w = &wins[a];
    if (!w->open || w->closing || w->minimized) return;
    w->closing = how; w->show_perms = 0; w->akind = how == 2;
    anim_start(&w->an, -1, how == 2 ? 300 : 170);
    refocus();
    damage_win(w);
    damage(isla_x, isla_y, isla_w, ISLA_H);
}
void win_close(int a) { win_leave(a, 1); }
int ui_open_apps(int *out, int max) { int n = 0; for (int i = nz - 1; i >= 0 && n < max; i--) if (wins[zorder[i]].open) out[n++] = zorder[i]; return n; }   // del frente hacia atrás
static void win_minimize(int a) { win_leave(a, 2); }
static void win_finish(struct win *w) {
    if (w->closing == 1) {
        w->open = 0;
        int j = 0;
        for (int i = 0; i < nz; i++) if (zorder[i] != w->app) zorder[j++] = zorder[i];
        nz = j;
    } else w->minimized = 1;
    w->closing = 0;
    refocus();
    damage_win(w);
}

#define TITLE_H 38
static void perm_pill(struct win *w, int *kx, int *kw) { *kw = text_w(&F16, "permisos") + 36; *kx = w->x + w->w - 106 - *kw; }
static void draw_window_raw(Surf *s, struct win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h, act = (focus == w->app);
    shadow(s, x, y, W, H, 12, act ? 26 : 16, act ? 130 : 70);
    rrect(s, x, y, W, H, 12, C_PANEL, 255);
    fill(s, x + 1, y + TITLE_H, W - 2, 1, C_LINE);
    rrect_line(s, x, y, W, H, 12, 0xFFFFFF, act ? 26 : 14);
    { const char *t = w->app == APP_WEB ? web_title() : apps[w->app].name;   // el navegador muestra el título de la página
      char tt[96]; ustrcpy(tt, t, 96); int kx0, kw0; perm_pill(w, &kx0, &kw0);
      while (ustrlen(tt) > 4 && x + 16 + text_w(&B16, tt) > kx0 - 16) { int l = ustrlen(tt); tt[l - 4] = 0; ustrcat(tt, "...", 96); }
      if (w->app == APP_WEB) { extern void web_draw_tabs(Surf *, int, int, int, int); web_draw_tabs(s, x + 8, y, kx0 - x - 24, act); }
      else text(s, &B16, x + 16, y + 10, tt, act ? C_TXT : C_TXT3); }
    // Permisos: la app solo puede tocar lo que dice esta lista
    int kx, kw; perm_pill(w, &kx, &kw);
    rrect(s, kx, y + 9, kw, 20, 10, w->show_perms ? C_TXT : C_PANEL2, 255);
    rrect(s, kx + 9, y + 15, 7, 7, 4, w->show_perms ? C_BG : C_TXT2, 255);
    fill(s, kx + 14, y + 18, 7, 2, w->show_perms ? C_BG : C_TXT2);
    text(s, &F16, kx + 27, y + 10, "permisos", w->show_perms ? C_BG : C_TXT2);
    u32 bc = act ? C_TXT2 : C_TXT3;
    fill(s, x + W - 86, y + 19, 10, 1, bc);                           // minimizar
    if (w->snap == 3) {                                               // restaurar: dos ventanas
        fill(s, x + W - 55, y + 13, 8, 1, bc); fill(s, x + W - 48, y + 13, 1, 8, bc);
        rrect_line(s, x + W - 58, y + 16, 8, 8, 1, bc, 255);
    } else rrect_line(s, x + W - 58, y + 14, 10, 10, 2, bc, 255);    // maximizar
    for (int i = 0; i < 9; i++) { fill(s, x + W - 30 + i, y + 15 + i, 1, 1, bc); fill(s, x + W - 30 + i, y + 23 - i, 1, 1, bc); }  // cerrar
    // contenido (la app dibuja dentro de su rectángulo, recortado)
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1;
    int cx0 = x + 1, cy0 = y + TITLE_H + 1, cx1 = x + W - 1, cy1 = y + H - 6;
    s_clip(s, cx0 > ox0 ? cx0 : ox0, cy0 > oy0 ? cy0 : oy0, cx1 < ox1 ? cx1 : ox1, cy1 < oy1 ? cy1 : oy1);
    if (s->cx0 < s->cx1 && s->cy0 < s->cy1) apps[w->app].draw(w, s, cx0, cy0, cx1 - cx0, cy1 - cy0);
    s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
    if (w->show_perms) {
        const char *p = apps[w->app].perms;
        int ph = 46, pw2 = text_w(&B16, "Esta app puede") + 28;
        { char line[64]; int li = 0;                        // ancho según la línea más larga
          for (int i = 0;; i++) {
              if (p[i] == '\n' || !p[i]) { line[li] = 0; int tw = text_w(&F16, line) + 28; if (tw > pw2) pw2 = tw; li = 0; if (!p[i]) break; ph += 20; }
              else if (li < 62) line[li++] = p[i];
          } }
        ph += 14;
        int px = kx + kw - pw2, py = y + 36;
        if (px < 8) px = 8;
        shadow(s, px, py, pw2, ph, 12, 16, 90);
        rrect(s, px, py, pw2, ph, 12, C_PANEL2, 255);
        rrect_line(s, px, py, pw2, ph, 12, 0xFFFFFF, 22);
        text(s, &B16, px + 14, py + 8, "Esta app puede", C_TXT);
        char line[64]; int li = 0, ly = py + 30;
        for (int i = 0;; i++) {
            if (p[i] == '\n' || !p[i]) { line[li] = 0; text(s, &F16, px + 14, ly, line, C_TXT2); ly += 20; li = 0; if (!p[i]) break; }
            else if (li < 62) line[li++] = p[i];
        }
    }
}

// ---- Ventanas animadas: se dibujan una vez en una imagen aparte y se escalan ----
void *malloc(unsigned long n);
static u32 *wsnap; static long wsnap_cap; static int wsnap_app = -1; static u64 wsnap_t;
static void win_snapshot(struct win *w) {
    long need = (long)w->w * w->h; if (need <= 0) return;
    if (wsnap_app == w->app && wsnap_t == frame_now && need <= wsnap_cap) return;
    if (need > wsnap_cap) { if (wsnap) free(wsnap); wsnap = malloc((unsigned long)need * 4); wsnap_cap = wsnap ? need : 0; if (!wsnap) return; }
    for (long i = 0; i < need; i++) wsnap[i] = C_PANEL;
    Surf o; o.px = wsnap - ((long)w->y * w->w + w->x); o.w = w->x + w->w; o.h = w->y + w->h; o.stride = w->w;
    o.cx0 = w->x; o.cy0 = w->y; o.cx1 = w->x + w->w; o.cy1 = w->y + w->h;
    draw_window_raw(&o, w);
    wsnap_app = w->app; wsnap_t = frame_now;
}
static void draw_win_xf(Surf *s, struct win *w, int dx0, int dy0, int dw, int dh, int alpha) {   // la ventana en otro rectángulo
    if (dw < 4 || dh < 4 || alpha <= 0) return;
    if (dx0 >= s->cx1 || dx0 + dw + 40 <= s->cx0 || dy0 - 40 >= s->cy1 || dy0 + dh + 60 <= s->cy0) return;
    win_snapshot(w); if (!wsnap) return;
    if (alpha > 255) alpha = 255;
    int r = 12 * dw / (w->w ? w->w : 1); if (r < 3) r = 3; if (r > 12) r = 12;
    shadow(s, dx0, dy0, dw, dh, r, focus == w->app ? 26 : 16, (focus == w->app ? 130 : 70) * alpha / 255);
    int x0 = dx0 < s->cx0 ? s->cx0 : dx0, x1 = dx0 + dw > s->cx1 ? s->cx1 : dx0 + dw, y0 = dy0 < s->cy0 ? s->cy0 : dy0, y1 = dy0 + dh > s->cy1 ? s->cy1 : dy0 + dh;
    for (int y = y0; y < y1; y++) {
        int ry = y - dy0, sy = (int)((long)ry * w->h / dh); if (sy >= w->h) sy = w->h - 1;
        int cy = ry < r ? r - ry : ry >= dh - r ? ry - (dh - r - 1) : 0;            // distancia vertical a la esquina
        const u32 *src = wsnap + (long)sy * w->w; u32 *d = s->px + (long)y * s->stride;
        for (int x = x0; x < x1; x++) {
            int rx = x - dx0;
            if (cy) { int cx = rx < r ? r - rx : rx >= dw - r ? rx - (dw - r - 1) : 0; if (cx && cx * cx + cy * cy > r * r) continue; }   // esquinas redondeadas
            int sx = (int)((long)rx * w->w / dw); if (sx >= w->w) sx = w->w - 1;
            d[x] = alpha >= 255 ? src[sx] : mix(d[x], src[sx], alpha);
        }
    }
}
static void dock_icon_pos(int a, int *x, int *y) {                       // centro del icono de una app en el Dock
    int slot = 0; for (int i = 0; i < a; i++) slot += dock_shown(i);
    *x = isla_x + 12 + 54 + slot * 50 + 24; *y = isla_y + ISLA_H / 2;
}
static void draw_window(Surf *s, struct win *w) {
    int v = anim_vis(&w->an);
    if (v <= 0) return;
    int geo = anim_running(&w->gan), mov = anim_running(&w->an);
    if (!geo && !mov && v >= 256) {
        if (w->x - 48 >= s->cx1 || w->x + w->w + 48 <= s->cx0 || w->y - 48 >= s->cy1 || w->y + w->h + 100 <= s->cy0) return;   // fuera de la zona a pintar
        draw_window_raw(s, w); return;
    }
    if (geo && !mov) {                                                   // maximizar / encajar: del rectángulo viejo al nuevo, con muelle
        int k = spring(anim_p(&w->gan));
        int x = w->ax + (w->x - w->ax) * k / 256, y = w->ay + (w->y - w->ay) * k / 256;
        int ww = w->aw + (w->w - w->aw) * k / 256, hh = w->ah + (w->h - w->ah) * k / 256;
        draw_win_xf(s, w, x, y, ww, hh, 255); return;
    }
    int p = anim_p(&w->an), in = w->an.dir > 0;
    int t = in ? spring(p) : 256 - ease(p);                               // 0 escondida … 256 en su sitio (con rebote al entrar)
    int cx = w->x + w->w / 2, cy = w->y + w->h / 2, sc, al;
    if (w->akind) {                                                       // hacia el Dock (minimizar) o desde él
        int ix, iy; dock_icon_pos(w->app, &ix, &iy);
        int tt = t > 256 ? 256 + (t - 256) / 2 : t;
        cx = ix + (cx - ix) * tt / 256; cy = iy + (cy - iy) * tt / 256;
        sc = 14 + (256 - 14) * t / 256; al = 80 + 175 * (t > 256 ? 256 : t) / 256;
    } else { sc = 236 + 20 * t / 256; al = (in ? ease(p) : 256 - ease(p)) * 255 / 256; }
    int dw = w->w * sc / 256, dh = w->h * sc / 256;
    draw_win_xf(s, w, cx - dw / 2, cy - dh / 2, dw, dh, al);
}
// zona a redibujar de una ventana que se anima (incluye el camino hasta el Dock)
static void damage_win_anim(struct win *w) {
    damage_win(w);
    if (w->akind) { int ix, iy; dock_icon_pos(w->app, &ix, &iy);
        int x0 = w->x < ix ? w->x : ix, y0 = w->y < iy ? w->y : iy, x1 = w->x + w->w > ix ? w->x + w->w : ix, y1 = w->y + w->h > iy ? w->y + w->h : iy;
        damage(x0 - 40, y0 - 40, x1 - x0 + 80, y1 - y0 + 96); }
    if (w->gan.t0) { int x0 = w->ax < w->x ? w->ax : w->x, y0 = w->ay < w->y ? w->ay : w->y;
        int x1 = w->ax + w->aw > w->x + w->w ? w->ax + w->aw : w->x + w->w, y1 = w->ay + w->ah > w->y + w->h ? w->ay + w->ah : w->y + w->h;
        damage(x0 - 40, y0 - 40, x1 - x0 + 80, y1 - y0 + 120); }
}

static int isla_hover = -9;
static int ccen;
static void draw_isla(Surf *s) {
    int x = isla_x, y = isla_y;
    glass_panel(s, x, y, isla_w, ISLA_H, 16, 0);
    int ix = x + 12;
    icon_ex(s, 0, ix, y + 10, 40, 1);                            // Bega (invertido)
    ix += 40 + 14;
    fill(s, ix - 7, y + 18, 1, ISLA_H - 36, C_LINE);
    for (int a = 0; a < APP_COUNT; a++, ix += 50) {
        if (!dock_shown(a)) { ix -= 50; continue; }
        int up = isla_hover == a ? 3 : 0;                         // al pasar el ratón, el icono se eleva
        icon(s, a + 1, ix + 4, y + 10 - up, 40);
        if (wins[a].open) rrect(s, ix + 22, y + ISLA_H - 6, 4, 4, 2, wins[a].minimized ? C_TXT3 : C_TXT, 255);
    }
    fill(s, ix + 4, y + 18, 1, ISLA_H - 36, C_LINE);
    int sx = ix + 18;
    extern int cpu_pct[16];
    u32 n = info.ncpu ? info.ncpu : 1;
    if (n > 8) n = 8;
    for (u32 c = 0; c < n; c++) {                                 // uso de cada núcleo
        int hh = 24 * cpu_pct[c] / 100;
        rrect(s, sx + c * 7, y + 18, 4, 24, 2, C_PANEL2, 255);
        if (hh > 0) rrect(s, sx + c * 7, y + 42 - hh, 4, hh < 4 ? 4 : hh, 2, C_TXT2, 255);
    }
    sx += n * 7 + 14;
    char buf[32], num[16];
    if (info.mem_total) {
        u64 used = (info.mem_total - info.mem_free) * 100 / info.mem_total;
        ustrcpy(buf, itoa_u(num, used), 32); ustrcat(buf, "% RAM", 32);
        text(s, &F16, sx, y + 21, buf, C_TXT3);
    }
    clock_str(buf, 0);
    text(s, &B16, x + isla_w - 18 - text_w(&B16, buf), y + 21, buf, C_TXT);
    if (unread && !ccen) rrect(s, x + isla_w - 14, y + 12, 8, 8, 4, accent, 255);   // notificaciones sin ver
    if (dnd) { int mx0 = x + isla_w - 30 - text_w(&B16, buf); rrect(s, mx0, y + 24, 10, 10, 5, C_TXT3, 255); rrect(s, mx0 + 3, y + 22, 9, 9, 5, C_PANEL, 255); }   // luna: no molestar
}

// ---------- Buscador (Ctrl+Espacio o botón de Bega) ----------
static const char *cmd_names[] = { "Bloquear la sesión", "Reposo", "Reiniciar", "Apagar" };
#define NCMDS 4
static void sys_action(int i);
static int lres[24], nres;                     // <APP_COUNT: app; 100+i: comando; 200: Mei
static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static void fold(const char *in, char *out, int max) {      // minúsculas y sin tildes: «Música» -> «musica»
    int k = 0;
    for (int i = 0; in[i] && k < max - 1; i++) {
        u8 c = (u8)in[i];
        if (c == 0xC3 && in[i + 1]) { u8 d = (u8)in[++i] | 0x20; char r = d == 0xA1 || d == 0xA0 || d == 0xA4 ? 'a' : d == 0xA9 || d == 0xA8 ? 'e' : d == 0xAD || d == 0xAC ? 'i' : d == 0xB3 || d == 0xB2 || d == 0xB6 ? 'o' : d == 0xBA || d == 0xB9 || d == 0xBC ? 'u' : d == 0xB1 ? 'n' : d == 0xA7 ? 'c' : '?'; out[k++] = r; }
        else out[k++] = (char)lower(c);
    }
    out[k] = 0;
}
static int contains(const char *h, const char *n) {
    if (!*n) return 1;
    char a[128], b[64]; fold(h, a, 128); fold(n, b, 64);
    for (int i = 0; a[i]; i++) { int j = 0; while (b[j] && a[i + j] == b[j]) j++; if (!b[j]) return 1; }
    return 0;
}
// Buscar también en tus archivos (por nombre), hasta 4 resultados
static int lfile[8];
static void find_files(int dir, int depth, int *nf) {
    int k[160]; int n = fs_children(dir, k, 160);
    for (int i = 0; i < n && *nf < 4; i++) { struct fnode *f = fs_node(k[i]); if (!f || f->name[0] == '.') continue;
        if (contains(f->name, lq)) lfile[(*nf)++] = k[i];
        if (f->dir && depth < 4) find_files(k[i], depth + 1, nf); }
}
static int is_math(const char *q) {                       // «12*7», «(3+4)/2»: Mei lo calcula al momento
    int d = 0, op = 0; for (int i = 0; q[i]; i++) { char c = q[i];
        if (c >= '0' && c <= '9') d = 1; else if (c == '+' || c == '-' || c == '*' || c == '/' || c == 'x' || c == '%') op = 1;
        else if (c != ' ' && c != '(' && c != ')' && c != '.' && c != ',') return 0; }
    return d && op;
}
// Apps recientes: las últimas abiertas, la más nueva primero (en ~/.ajustes, «reciente0»…)
#define NREC 5
static int nrecent;
static void recent_note(int a) {
    if (state != ST_DESKTOP || a == APP_MEI || a == APP_WELCOME) return;
    int r[NREC], n = 0; r[n++] = a;
    for (int i = 0; i < NREC && n < NREC; i++) { char k[12] = "reciente"; k[8] = (char)('0' + i); k[9] = 0; int v = cfg_get(k, 0) - 1; if (v >= 0 && v < APP_COUNT && v != a) r[n++] = v; }
    for (int i = 0; i < NREC; i++) { char k[12] = "reciente"; k[8] = (char)('0' + i); k[9] = 0; int want = i < n ? r[i] + 1 : 0; if (cfg_get(k, 0) != want) cfg_set(k, want); }
}
static void launcher_search(void) {
    nres = 0; nrecent = 0;
    if (!lqlen && state == ST_DESKTOP) {                   // sin texto: primero las recientes
        for (int i = 0; i < NREC; i++) { char k[12] = "reciente"; k[8] = (char)('0' + i); k[9] = 0; int v = cfg_get(k, 0) - 1;
            if (v >= 0 && v < APP_COUNT && app_installed(v)) lres[nres++] = v; }
        nrecent = nres;
    }
    for (int a = 0; a < APP_COUNT && nres < 12; a++) { if (!app_installed(a) || !contains(apps[a].name, lq)) continue;
        int dup = 0; for (int j = 0; j < nrecent; j++) if (lres[j] == a) dup = 1; if (!dup) lres[nres++] = a; }
    if (lqlen >= 2) for (int a = 0; a < APP_COUNT && nres < 12; a++) if (!app_installed(a) && contains(apps[a].name, lq)) lres[nres++] = 400 + a;   // de la Tienda: «Instalar …»
    if (lqlen) for (int c = 0; c < NCMDS; c++) if (contains(cmd_names[c], lq)) lres[nres++] = 100 + c;
    if (lqlen >= 2 && state == ST_DESKTOP) { int nf = 0; find_files(fs_home(), 0, &nf); for (int i = 0; i < nf && nres < 7; i++) lres[nres++] = 300 + i; }
    if (lqlen) lres[nres++] = 200;
    if (nres > 8) { if (lqlen) lres[7] = 200; nres = 8; }       // como mucho 8 filas
    if (lsel >= nres) lsel = nres ? nres - 1 : 0;
}
static int lw(void) { return screen_w < 700 ? screen_w - 40 : 600; }
static void draw_launcher(Surf *s) {
    int w = lw(), x = (screen_w - w) / 2, y = screen_h / 6 + launcher_dy, h = 64 + nres * 48 + (nres ? 12 : 0);
    glass_panel(s, x, y, w, h, 22, 30);
    icon(s, 3, x + 18, y + 16, 30);
    if (lqlen) text(s, &B24, x + 60, y + 19, lq, C_TXT);
    else text(s, &B24, x + 60, y + 19, "Busca o pregunta a Mei", C_TXT3);
    fill(s, x + 60 + (lqlen ? text_w(&B24, lq) : 0) + 1, y + 19, 2, 24, C_TXT);
    if (nres) fill(s, x + 1, y + 61, w - 2, 1, C_LINE);
    for (int i = 0; i < nres; i++) {
        int ry = y + 64 + i * 48, id = lres[i];
        if (i == lsel) rrect(s, x + 8, ry, w - 16, 44, 10, C_HOVER, 255);
        char lab[120];
        if (id < APP_COUNT) { icon(s, id + 1, x + 20, ry + 8, 28); ustrcpy(lab, apps[id].name, 120); }
        else if (id >= 400) { icon(s, id - 400 + 1, x + 20, ry + 8, 28); ustrcpy(lab, "Instalar ", 120); ustrcat(lab, apps[id - 400].name, 120); }
        else if (id < 200) { icon(s, 0, x + 20, ry + 8, 28); ustrcpy(lab, cmd_names[id - 100], 120); }
        else if (id >= 300 && id < 400) { struct fnode *f = fs_node(lfile[id - 300]); icon(s, 6, x + 20, ry + 8, 28); ustrcpy(lab, f ? f->name : "?", 120);
            if (f && f->parent >= 0) { struct fnode *p = fs_node(f->parent); if (p) { ustrcat(lab, "  ·  ", 120); ustrcat(lab, p->name[0] ? p->name : "/", 120); } } }
        else if (is_math(lq)) { icon(s, 8, x + 20, ry + 8, 28); char a[96]; mei_answer(lq, a, 96); ustrcpy(lab, a, 120); }
        else { icon(s, 3, x + 20, ry + 8, 28); ustrcpy(lab, "Preguntar a Mei: ", 120); ustrcat(lab, lq, 120); }
        text(s, &F16, x + 60, ry + 13, lab, C_TXT);
        const char *kind = i < nrecent ? "Reciente" : id < APP_COUNT ? "App" : id >= 400 ? "Tienda" : id < 200 ? "Sistema" : id >= 300 ? "Archivo" : is_math(lq) ? "Cuenta" : "Mei";
        text(s, &F16, x + w - 24 - text_w(&F16, kind), ry + 13, kind, C_TXT3);
    }
}
static void launcher_toggle(int on) {
    if (on == launcher) return;
    launcher = on;
    if (on) { lqlen = 0; lq[0] = 0; lsel = 0; launcher_search(); }
    anim_start(&lan, on ? 1 : -1, on ? 380 : 140);
    damage((screen_w - lw()) / 2 - 40, screen_h / 6 - 40, lw() + 80, 64 + 8 * 48 + 100);
}
extern void mei_ask_from_launcher(const char *q);
static void launcher_activate(void) {
    if (!nres) return;
    int id = lres[lsel];
    char q[64]; ustrcpy(q, lq, 64);
    launcher_toggle(0);
    if (id < APP_COUNT) win_open(id);
    else if (id >= 400) { extern int store_install_by_name(const char *n); char nm[40]; fold(apps[id - 400].name, nm, 40);
        if (store_install_by_name(nm) >= 0) { win_open(id - 400); notify("Tienda", "Instalado y en el dock."); } }
    else if (id >= 100 && id < 200) sys_action(id - 100);
    else if (id >= 300 && id < 400) {                        // archivo: texto al Editor; lo demás, en Archivos
        int node = lfile[id - 300]; struct fnode *f = fs_node(node);
        extern void editor_open_node(int), files_reveal(int);
        int text = f && !f->dir && f->size < 400000; if (text && f->data) for (int i = 0; i < f->size && i < 512; i++) { u8 c = (u8)f->data[i]; if (c < 9 || (c > 13 && c < 32)) { text = 0; break; } }
        if (text) editor_open_node(node); else { extern void file_open_node(int); file_open_node(node); }
    }
    else { win_open(APP_MEI); mei_ask_from_launcher(q); }
}

static void draw_toast_raw(Surf *s, int dx) {
    int tw = text_w(&B16, toast_t), bw = text_w(&F16, toast_b);
    int w = (tw > bw ? tw : bw) + 96;
    if (w < 280) w = 280;
    if (w > 500) w = 500;
    int x = screen_w - w - 16 + dx, y = 16;
    glass_panel(s, x, y, w, 68, 14, 0);
    icon(s, toast_icon, x + 14, y + 14, 40);
    text(s, &B16, x + 68, y + 15, toast_t, C_TXT);
    char b[96]; ustrcpy(b, toast_b, 96);                      // recortar si no cabe
    int l = ustrlen(b);
    if (text_w(&F16, b) > w - 84) { while (l > 3 && text_w(&F16, b) > w - 96) b[--l] = 0; ustrcat(b, "...", 96); }
    text(s, &F16, x + 68, y + 36, b, C_TXT2);
}
static void draw_toast(Surf *s) {
    int v = anim_vis(&tan);
    if (v <= 0) return;
    if (v >= 256) { draw_toast_raw(s, 0); return; }
    if (fade_begin(s, screen_w - 560, 0, 560, 120)) { draw_toast_raw(s, (256 - v) * 40 / 256); fade_end(s, v * 255 / 256); }
}

// ---------- Menú del sistema (botón de Bega) ----------
static int smenu, shover = -1;
static const char *sm_items[] = { "Acerca de Bega", "Bloquear", "Reposo", "Reiniciar", "Apagar" };
static const char *sm_keys[]  = { "", "Ctrl+L", "", "", "" };
#define SM_N 5
#define SM_W 250
#define SM_ROW 38
static void sm_rect(int *x, int *y, int *h) { *h = 16 + SM_N * SM_ROW + 9; *x = isla_x; *y = isla_y - *h - 10; }
static int sm_hit(int mx2, int my2) {
    int x, y, h; sm_rect(&x, &y, &h);
    if (mx2 < x || mx2 >= x + SM_W || my2 < y + 8 || my2 >= y + h - 8) return -1;
    int ry = my2 - y - 8;
    if (ry >= SM_ROW) ry -= 9;                        // separador tras "Acerca de"
    int i = ry / SM_ROW;
    return i >= 0 && i < SM_N ? i : -1;
}
static void draw_smenu_raw(Surf *s, int dy) {
    int x, y, h; sm_rect(&x, &y, &h); y += dy;
    glass_panel(s, x, y, SM_W, h, 14, 0);
    int ry = y + 8;
    for (int i = 0; i < SM_N; i++) {
        if (i == 1) { fill(s, x + 12, ry + 4, SM_W - 24, 1, C_LINE); ry += 9; }
        if (i == shover) rrect(s, x + 6, ry, SM_W - 12, SM_ROW - 4, 8, C_HOVER, 255);
        text(s, &F16, x + 18, ry + 9, sm_items[i], i == 4 ? C_ERR : C_TXT);
        if (sm_keys[i][0]) text(s, &F16, x + SM_W - 18 - text_w(&F16, sm_keys[i]), ry + 9, sm_keys[i], C_TXT3);
        ry += SM_ROW;
    }
}
static void draw_smenu(Surf *s) {
    int v = anim_vis(&san), sv = spring_vis(&san);
    if (v <= 0) return;
    if (v >= 256 && !anim_running(&san)) { draw_smenu_raw(s, 0); return; }
    int x, y, h; sm_rect(&x, &y, &h);
    if (fade_begin(s, x - 30, y - 30, SM_W + 60, h + 60)) { draw_smenu_raw(s, (256 - sv) * 18 / 256); fade_end(s, v * 255 / 256); }
}
static void smenu_damage(void) { int x, y, h; sm_rect(&x, &y, &h); damage(x - 30, y - 30, SM_W + 60, h + 60); }
static void smenu_toggle(int on) {
    if (on == smenu) return;
    smenu = on; shover = -1;
    anim_start(&san, on ? 1 : -1, on ? 360 : 130);
    smenu_damage();
}
static void power_now(int reboot);
void ui_set_wallpaper(int k) { ui_wallpaper = k; make_wallpaper(); damage_all(); fs_set[0] = ui_wallpaper + 1; fs_mark_dirty(); }
// Accesibilidad: alto contraste, menos movimiento y cursor grande (en ~/.ajustes, por usuario)
void ui_set_access(int contrast, int motion, int cursor) {
    ui_contrast = contrast; ui_reduce_motion = motion; ui_big_cursor = cursor;
    if (state == ST_DESKTOP) { cfg_set("contraste", contrast); cfg_set("sin_animaciones", motion); cfg_set("cursor_grande", cursor); }
    ui_set_theme(ui_theme, ui_accent);
}
void ui_set_theme(int theme, int acc) {
    if (theme < 0 || theme > 1) theme = 0; if (acc < 0 || acc > 5) acc = 0;
    ui_theme = theme; ui_accent = acc; { extern int rnd_prefers_dark; rnd_prefers_dark = !theme; }
    for (int i = 0; i < 8; i++) ui_pal[i] = theme ? PAL_LIGHT[i] : PAL_DARK[i];
    if (ui_contrast) {                                 // alto contraste: textos secundarios y filos más marcados
        if (theme) { ui_pal[4] = 0x71717A; ui_pal[6] = 0x18181B; ui_pal[7] = 0x3F3F46; }
        else { ui_pal[2] = 0x34343A; ui_pal[4] = 0x7A7A84; ui_pal[6] = 0xF4F4F5; ui_pal[7] = 0xD4D4D8; }
    }
    accent = acc ? ACCENTS[acc] : C_TXT;
    fs_set[4] = 1 + theme + acc * 2; fs_mark_dirty();
    make_wallpaper(); damage_all();
}
// ---- Tema automático (1.22): oscuro de noche, claro de día, con un fundido suave al cambiar ----
int ui_theme_auto, ui_dark_from = 20, ui_dark_to = 8;
static struct anim tfan;                                     // fundido del cambio de tema
static int theme_want(void) {
    u64 t = now_secs(); if (!t) return ui_theme;
    int h = t / 3600 % 24, a = ui_dark_from, b = ui_dark_to;
    int dark = a == b ? 0 : a < b ? (h >= a && h < b) : (h >= a || h < b);
    return dark ? 0 : 1;
}
void ui_set_theme_fade(int theme, int acc) {
    if (theme == ui_theme && acc == ui_accent) return;
    if (lsnap && state == ST_DESKTOP && !ui_reduce_motion) {
        for (long k = 0; k < (long)screen_w * screen_h; k++) lsnap[k] = back.px[(k / screen_w) * back.stride + k % screen_w];
        anim_start(&tfan, 1, 520);
    }
    ui_set_theme(theme, acc);
}
void ui_set_theme_auto(int on, int from, int to) {
    ui_theme_auto = on; ui_dark_from = (from % 24 + 24) % 24; ui_dark_to = (to % 24 + 24) % 24;
    if (state == ST_DESKTOP) { cfg_set("tema_auto", on); cfg_set("tema_desde", ui_dark_from); cfg_set("tema_hasta", ui_dark_to); }
    if (on) ui_set_theme_fade(theme_want(), ui_accent);
    damage_all();
}
static void theme_tick(void) { if (ui_theme_auto && state == ST_DESKTOP) { int w = theme_want(); if (w != ui_theme) ui_set_theme_fade(w, ui_accent); } }
void ui_set_widgets(int on) { ui_widgets_on = on; damage_all(); fs_set[1] = on ? 1 : 2; fs_mark_dirty(); }
void ui_system(int a) { sys_action(a); }
static void sys_action(int i) {                      // 0 bloquear, 1 reposo, 2 reiniciar, 3 apagar
    smenu_toggle(0); launcher_toggle(0);
    if (state == ST_DESKTOP && i <= 1) lock_at = now_ms();
    if (i == 0) {
        if (lsnap && state == ST_DESKTOP) { for (long k = 0; k < (long)screen_w * screen_h; k++) lsnap[k] = back.px[(k / screen_w) * back.stride + k % screen_w]; anim_start(&lkan, 1, 420); }   // el escritorio se aleja
        state = ST_LOGIN; login_focus = 1; damage_all(); }
    else if (i == 1) { state = ST_SLEEP; damage_all(); }
    else power_now(i == 2);
}

// Widget del escritorio: la hora en grande, la fecha y lo próximo de Mei
#define WG_X 28
#define WG_Y 28
#define WG_W 330
#define WG_H 132
static void draw_widget(Surf *s) {
    char t[16], d[64], m[96];                                    // sin caja: directamente sobre el fondo
    clock_str(t, 0); date_str(d);
    text(s, &L40, WG_X, WG_Y, t, C_TXT);
    text(s, &F16, WG_X + 2, WG_Y + 52, d, C_TXT2);
    icon(s, 3, WG_X, WG_Y + 90, 22);
    int k = mei_next(m, 96);
    if (!k) ustrcpy(m, "Ctrl+M: habla con Mei", 96);
    if (text_w(&F16, m) > WG_W - 74) { int n = 0; while (m[n]) n++; while (n > 3 && text_w(&F16, m) > WG_W - 74) { m[--n] = 0; } ustrcat(m, "...", 96); }
    text(s, &F16, WG_X + 32, WG_Y + 92, m, k == 2 ? C_TXT : C_TXT2);
}

static void draw_launcher_anim(Surf *s) {
    int v = anim_vis(&lan), sv = spring_vis(&lan);
    if (v <= 0) return;
    if (v >= 256 && !anim_running(&lan)) { draw_launcher(s); return; }
    int w = lw(), x = (screen_w - w) / 2, y = screen_h / 6;
    if (fade_begin(s, x - 40, y - 40, w + 80, 64 + 8 * 48 + 100)) {
        int off = (256 - sv) * 24 / 256;
        int oy0 = screen_h; (void)oy0;
        launcher_dy = -off; draw_launcher(s); launcher_dy = 0;
        fade_end(s, v * 255 / 256);
    }
}

// ---- Luz nocturna: tonos cálidos (menos azul) para la noche. 0 no, 1 sí, 2 automática (21:00-7:00) ----
int ui_night_mode; static int night_on;
static int night_should(void) {
    if (ui_night_mode == 1) return 1; if (ui_night_mode != 2) return 0;
    char t[16]; clock_str(t, 0); if (t[0] < '0' || t[0] > '9') return 0;
    int h = (t[0] - '0') * 10 + (t[1] - '0'); return h >= 21 || h < 7;
}
static void night_update(void) { int n = night_should(); if (n != night_on) { night_on = n; damage_all(); } }
void ui_set_night(int m) { ui_night_mode = m; fs_set[3] = (fs_set[3] & 7) | (m << 3); fs_mark_dirty(); night_update(); }
static void night_tint(Surf *s, int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; y++) { u32 *p = s->px + (long)y * s->stride + x0;
        for (int x = x0; x < x1; x++, p++) { u32 c = *p; u32 r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255; *p = r << 16 | (g * 225 >> 8) << 8 | (b * 165 >> 8); } }
}
// ---- Centro de control (clic en el reloj del dock) ----
static int ccen, cc_vol = 80, cc_mute, cc_drag;
#define CC_W 400
int ui_bright = 100;                                          // brillo (atenuado por programa): 20-100
void ui_set_bright(int v) { if (v < 20) v = 20; if (v > 100) v = 100; ui_bright = v; if (state == ST_DESKTOP) cfg_set("brillo", v); damage_all(); }
static char cc_open[64];                                      // grupo de avisos desplegado
#define CC_TOP 432                                            // donde empiezan los avisos
// Avisos agrupados por su título (la app que avisa): los grupos van del más nuevo al más viejo
#define CC_NG 8
static int cc_ng, cc_gn[CC_NG], cc_gi[CC_NG][NNOT];
static void cc_groups(void) {
    cc_ng = 0;
    for (int i = 0; i < nnot && i < NNOT; i++) {
        int g = 0; while (g < cc_ng && ustrcmp_(nots[cc_gi[g][0]].t, nots[i].t)) g++;
        if (g == cc_ng) { if (cc_ng == CC_NG) continue; cc_gn[cc_ng++] = 0; }
        cc_gi[g][cc_gn[g]++] = i;
    }
}
static int cc_gh(int g) { int open = cc_gn[g] > 1 && !ustrcmp_(cc_open, nots[cc_gi[g][0]].t); return open ? 40 + cc_gn[g] * 50 : 62 + (cc_gn[g] > 1 ? 8 : 0); }
static void cc_rect(int *x, int *y, int *h) {
    cc_groups();
    int nh = 0; for (int g = 0; g < cc_ng; g++) nh += cc_gh(g) + 8;
    if (!cc_ng) nh = 40;
    *h = CC_TOP + nh + 8;
    if (*h > screen_h - ISLA_H - 60) *h = screen_h - ISLA_H - 60;
    *x = isla_x + isla_w - CC_W; if (*x + CC_W > screen_w - 10) *x = screen_w - 10 - CC_W; if (*x < 10) *x = 10;
    *y = isla_y - 12 - *h;
}
static void cc_damage(void) { int x, y, h; cc_rect(&x, &y, &h); damage(x - 30, y - 30, CC_W + 60, h + 60); }
static void cc_apply_volume(void) { extern void snd_volume(int); snd_volume(cc_mute ? 0 : cc_vol); fs_set[2] = cc_vol + 1; fs_set[3] = (cc_mute ? 2 : 1) | (dnd ? 4 : 0) | (ui_night_mode << 3); fs_mark_dirty(); }
// Para Mei: 0 volumen fijo, 1 subir/bajar, 2 silencio, 3 no molestar, 4 captura
int ui_mei_ctl(int what, int v) {
    if (what == 0 || what == 1) { cc_vol = what ? cc_vol + v : v; if (cc_vol < 0) cc_vol = 0; if (cc_vol > 100) cc_vol = 100; if (what == 0 || v) cc_mute = 0; cc_apply_volume(); cc_damage(); return cc_vol; }
    if (what == 2) { cc_mute = v; cc_apply_volume(); cc_damage(); return 0; }
    if (what == 3) { dnd = v; cc_apply_volume(); damage_all(); return 0; }
    if (what == 4) { screenshot(); return 0; }
    if (what == 5) { shot_sel = 1; damage_all(); return 0; }
    return 0;
}
static void cc_toggle(int on) { if (on == ccen) return; cc_damage(); ccen = on; if (on) unread = 0; cc_damage(); damage(isla_x, isla_y, isla_w, ISLA_H); }
static void ago(char *b, u64 at) {
    u64 m = (now_ms() - at) / 60000; char n[16];
    if (m < 1) ustrcpy(b, "ahora", 24); else if (m < 60) { ustrcpy(b, "hace ", 24); ustrcat(b, itoa_u(n, m), 24); ustrcat(b, " min", 24); }
    else { ustrcpy(b, "hace ", 24); ustrcat(b, itoa_u(n, m / 60), 24); ustrcat(b, " h", 24); }
}
static void cc_tile(Surf *s, int x, int y, int w, const char *t, const char *sub, int on) {
    rrect(s, x, y, w, 60, 14, on ? C_TXT : C_PANEL2, 255);
    text(s, &B16, x + 14, y + 12, t, on ? C_BG : C_TXT);
    text(s, &F16, x + 14, y + 33, sub, on ? 0x44444A : C_TXT3);
}
// ---- Selector de ventanas (Alt+Tab / Ctrl+Tab): iconos grandes; se cambia al soltar la tecla ----
static int sw_on, sw_sel, sw_n, sw_list[APP_COUNT], sw_mod;    // sw_mod: 1 Alt, 2 Ctrl
static void sw_rect(int *x, int *y, int *w, int *h) { int cw = 132; *w = sw_n * cw + 40; *h = 168; *x = (screen_w - *w) / 2; *y = screen_h / 2 - 84; }
static void draw_switcher(Surf *s) {
    if (!sw_on) return;
    int x, y, w, h; sw_rect(&x, &y, &w, &h);
    rrect(s, x + 4, y + 8, w, h, 26, 0x000000, 110); rrect(s, x, y, w, h, 26, C_PANEL, 245); rrect_line(s, x, y, w, h, 26, 0xFFFFFF, 30);
    for (int i = 0; i < sw_n; i++) {
        int cx = x + 20 + i * 132, a = sw_list[i];
        if (i == sw_sel) rrect(s, cx + 6, y + 16, 120, 136, 18, C_HOVER, 255);
        icon_ex(s, a + 1, cx + 30, y + 30, 72, i == sw_sel);
        char nm[24]; ustrcpy(nm, apps[a].name, 14); if (ustrlen(apps[a].name) > 12) ustrcat(nm, "…", 24);
        text_c(s, &F16, cx + 66, y + 116, nm, i == sw_sel ? C_TXT : C_TXT2);
    }
}
static void sw_damage(void) { int x, y, w, h; sw_rect(&x, &y, &w, &h); damage(x - 20, y - 20, w + 50, h + 50); }
static int sw_step(int mod, int back) {                       // otra pulsación de Tab
    extern int ui_open_apps(int *, int);
    if (!sw_on) { sw_n = ui_open_apps(sw_list, APP_COUNT); if (sw_n < 2) return 0; sw_on = 1; sw_mod = mod; sw_sel = back ? sw_n - 1 : 1; }
    else sw_sel = (sw_sel + (back ? sw_n - 1 : 1)) % sw_n;
    sw_damage(); return 1;
}
static void sw_finish(int go) { if (!sw_on) return; sw_damage(); sw_on = 0; if (go && sw_sel < sw_n) win_open(sw_list[sw_sel]); }
static void cc_tile(Surf *s, int x, int y, int w, const char *t, const char *sub, int on);
static void cc_round(Surf *s, int cx, int cy, int kind, int on, const char *label) {   // botón redondo con su dibujo
    u32 bg = on ? C_TXT : C_PANEL2, fg = on ? C_BG : C_TXT;
    rrect(s, cx - 24, cy - 24, 48, 48, 24, bg, 255);
    switch (kind) {
    case 0: for (int i = 0; i < 4; i++) rrect(s, cx - 10 + (i & 1) * 11, cy - 10 + (i >> 1) * 11, 9, 9, 2, fg, 255); break;        // escritorios
    case 1: rrect(s, cx - 11, cy - 10, 10, 20, 3, fg, 255); rrect(s, cx + 1, cy - 10, 10, 9, 3, fg, 255); rrect(s, cx + 1, cy + 1, 10, 9, 3, fg, 255); break;   // widgets
    case 2: rrect_line(s, cx - 10, cy - 10, 20, 20, 10, fg, 255); for (int k = 0; k < 20; k++) { int hw = k < 10 ? k : 19 - k; int r2 = 100 - (k - 10) * (k - 10); int w2 = 0; while ((w2 + 1) * (w2 + 1) <= r2) w2++; (void)hw; if (w2) fill(s, cx, cy - 10 + k, w2, 1, fg); } break;   // tema: medio círculo
    case 3: { int L = 6; fill(s, cx - 12, cy - 10, L, 2, fg); fill(s, cx - 12, cy - 10, 2, L, fg); fill(s, cx + 12 - L, cy - 10, L, 2, fg); fill(s, cx + 10, cy - 10, 2, L, fg);
              fill(s, cx - 12, cy + 8, L, 2, fg); fill(s, cx - 12, cy + 10 - L, 2, L, fg); fill(s, cx + 12 - L, cy + 8, L, 2, fg); fill(s, cx + 10, cy + 10 - L, 2, L, fg);
              rrect(s, cx - 4, cy - 4, 8, 8, 4, fg, 255); } break;                                                                    // captura
    case 4: rrect(s, cx - 9, cy - 2, 18, 13, 3, fg, 255); rrect_line(s, cx - 6, cy - 11, 12, 16, 6, fg, 255); rrect_line(s, cx - 5, cy - 10, 10, 14, 5, fg, 255); break;   // candado
    }
    text_c(s, &F16, cx, cy + 30, label, C_TXT2);
}
static void cc_slider(Surf *s, int x, int y, int w, int v, const char *name, int dim) {
    char b[24], n[8]; text(s, &F16, x, y, name, C_TXT2);
    ustrcpy(b, itoa_u(n, (u64)v), 24); ustrcat(b, " %", 24); text(s, &F16, x + w - text_w(&F16, b), y, b, C_TXT3);
    int sy = y + 28; rrect(s, x, sy, w, 8, 4, C_PANEL2, 255);
    int f = w * v / 100; if (f > 0) rrect(s, x, sy, f, 8, 4, dim ? C_TXT3 : C_TXT, 255);
    rrect(s, x + f - 9, sy - 5, 18, 18, 9, 0xFFFFFF, 255); rrect_line(s, x + f - 9, sy - 5, 18, 18, 9, 0x000000, 40);
}
static void cc_ellip(char *bb, int max, int w) {
    while (ustrlen(bb) > 4 && text_w(&F16, bb) > w) { int l = ustrlen(bb); int c = l - 4; while (c > 0 && (bb[c] & 0xC0) == 0x80) c--; bb[c] = 0; ustrcat(bb, "…", max); }
}
static void draw_ccen(Surf *s) {
    if (!ccen) return;
    int x, y, h; cc_rect(&x, &y, &h);
    shadow(s, x, y, CC_W, h, 18, 26, 130);
    glass_panel(s, x, y, CC_W, h, 18, 1);
    Surf c = *s; if (c.cx0 < x) c.cx0 = x; if (c.cx1 > x + CC_W) c.cx1 = x + CC_W; if (c.cy0 < y) c.cy0 = y; if (c.cy1 > y + h - 6) c.cy1 = y + h - 6; s = &c;
    text(s, &B16, x + 18, y + 16, "Centro de control", C_TXT);
    int tw = (CC_W - 36 - 10) / 2;
    struct bega_net_status st; char net[40], ip[32], k[8]; int on = bega_net_status(H_NET_, &st) >= 0 && st.nic[0] != 'n';
    if (!on) { ustrcpy(net, "Sin conexión", 40); ip[0] = 0; }
    else if (!st.have_ip) ustrcpy(net, "Conectando…", 40);
    else { ip[0] = 0; for (int i = 3; i >= 0; i--) { ustrcat(ip, itoa_u(k, st.ip >> (i * 8) & 255), 32); if (i) ustrcat(ip, ".", 32); } ustrcpy(net, ip, 40); }
    cc_tile(s, x + 18, y + 48, tw, "Red", net, on && st.have_ip);
    cc_tile(s, x + 28 + tw, y + 48, tw, "No molestar", dnd ? "Activado" : "Desactivado", dnd);
    cc_tile(s, x + 18, y + 118, tw, "Sonido", cc_mute ? "Silenciado" : "Activado", !cc_mute);
    cc_tile(s, x + 28 + tw, y + 118, tw, "Luz nocturna", ui_night_mode == 1 ? "Activada" : ui_night_mode == 2 ? "Auto (21-7 h)" : "Desactivada", ui_night_mode != 0);
    // botones redondos
    extern int ui_theme_auto; int by = y + 222, step = (CC_W - 36) / 5;
    char d[16]; ustrcpy(d, "Escr. ", 16); ustrcat(d, itoa_u(k, (u64)(cur_desk + 1)), 16);
    cc_round(s, x + 18 + step / 2, by, 0, 0, d);
    cc_round(s, x + 18 + step * 3 / 2, by, 1, ui_widgets_on, "Widgets");
    cc_round(s, x + 18 + step * 5 / 2, by, 2, 0, ui_theme_auto ? "Auto" : ui_theme ? "Claro" : "Oscuro");
    cc_round(s, x + 18 + step * 7 / 2, by, 3, 0, "Captura");
    cc_round(s, x + 18 + step * 9 / 2, by, 4, 0, "Bloquear");
    // deslizadores
    cc_slider(s, x + 18, y + 290, CC_W - 36, ui_bright, "Brillo", 0);
    cc_slider(s, x + 18, y + 348, CC_W - 36, cc_vol, "Volumen", cc_mute);
    // notificaciones agrupadas
    int ny = y + CC_TOP - 34;
    fill(s, x + 18, ny - 10, CC_W - 36, 1, C_LINE);
    text(s, &B16, x + 18, ny + 2, "Notificaciones", C_TXT);
    if (nnot) text(s, &F16, x + CC_W - 18 - text_w(&F16, "Borrar todo"), ny + 2, "Borrar todo", accent == C_TXT ? C_TXT2 : accent);
    ny = y + CC_TOP;
    if (!cc_ng) text(s, &F16, x + 18, ny + 4, "No hay notificaciones.", C_TXT3);
    for (int g = 0; g < cc_ng && ny < y + h; g++) {
        int n0 = cc_gi[g][0], cnt = cc_gn[g], gh = cc_gh(g), open = gh > 70 + 1 && cnt > 1 && !ustrcmp_(cc_open, nots[n0].t);
        char a[24], bb[96], nb[8];
        if (!open) {
            if (cnt > 1) rrect(s, x + 24, ny + 10, CC_W - 48, 60, 12, C_PANEL2, 150);          // la pila de debajo
            rrect(s, x + 14, ny, CC_W - 28, 62, 12, C_PANEL2, 255);
            text(s, &B16, x + 28, ny + 9, nots[n0].t, C_TXT);
            if (cnt > 1) { int tw2 = text_w(&B16, nots[n0].t); ustrcpy(bb, itoa_u(nb, (u64)cnt), 8); rrect(s, x + 36 + tw2, ny + 9, 26, 20, 10, C_HOVER, 255); text_c(s, &F16, x + 49 + tw2, ny + 10, bb, C_TXT2); }
            ago(a, nots[n0].at); text(s, &F16, x + CC_W - 52 - text_w(&F16, a), ny + 9, a, C_TXT3);
            text(s, &F16, x + CC_W - 40, ny + 8, "×", C_TXT3);
            ustrcpy(bb, nots[n0].b, 96); cc_ellip(bb, 96, CC_W - 60); text(s, &F16, x + 28, ny + 33, bb, C_TXT2);
        } else {
            text(s, &B16, x + 22, ny + 8, nots[n0].t, C_TXT);
            text(s, &F16, x + CC_W - 18 - text_w(&F16, "Mostrar menos"), ny + 8, "Mostrar menos", C_TXT3);
            for (int i = 0; i < cnt; i++) {
                int iy = ny + 40 + i * 50, ni = cc_gi[g][i];
                rrect(s, x + 14, iy, CC_W - 28, 44, 12, C_PANEL2, 255);
                ustrcpy(bb, nots[ni].b[0] ? nots[ni].b : nots[ni].t, 96); ago(a, nots[ni].at);
                cc_ellip(bb, 96, CC_W - 80 - text_w(&F16, a)); text(s, &F16, x + 28, iy + 13, bb, C_TXT);
                text(s, &F16, x + CC_W - 28 - text_w(&F16, a), iy + 13, a, C_TXT3);
            }
        }
        ny += gh + 8;
    }
}
static void nots_remove_title(const char *t) {
    int j = 0; for (int i = 0; i < nnot; i++) if (ustrcmp_(nots[i].t, t)) nots[j++] = nots[i]; nnot = j;
}
static int cc_click(int px, int py) {                          // 1 si el clic era del panel
    int x, y, h; cc_rect(&x, &y, &h);
    if (px < x || px >= x + CC_W || py < y || py >= y + h) return 0;
    int tw = (CC_W - 36 - 10) / 2, rx = px - x, ry = py - y, step = (CC_W - 36) / 5;
    if (ry >= 48 && ry < 108) { if (rx < 18 + tw) { cc_toggle(0); win_open(APP_SETTINGS); return 1; } else { dnd = !dnd; cc_apply_volume(); } }
    else if (ry >= 118 && ry < 178) { if (rx < 18 + tw) { cc_mute = !cc_mute; cc_apply_volume(); } else ui_set_night((ui_night_mode + 1) % 3); }
    else if (ry >= 196 && ry < 270 && rx >= 18) {
        int b = (rx - 18) / step;
        if (b == 0) desk_switch((cur_desk + 1) % NDESK);
        else if (b == 1) ui_set_widgets(!ui_widgets_on);
        else if (b == 2) { extern int ui_theme_auto, ui_dark_from, ui_dark_to; void ui_set_theme_auto(int, int, int);   // oscuro → claro → automático
            if (ui_theme_auto) { ui_set_theme_auto(0, ui_dark_from, ui_dark_to); ui_set_theme_fade(0, ui_accent); }
            else if (ui_theme == 0) ui_set_theme_fade(1, ui_accent); else ui_set_theme_auto(1, ui_dark_from, ui_dark_to); }
        else if (b == 3) { cc_toggle(0); screenshot(); return 1; }
        else if (b == 4) { cc_toggle(0); sys_action(0); return 1; }
    }
    else if (ry >= 308 && ry < 338) { int v = (rx - 18) * 100 / (CC_W - 36); if (v < 20) v = 20; if (v > 100) v = 100; ui_bright = v; cc_drag = 2; damage_all(); }
    else if (ry >= 366 && ry < 396) { int v = (rx - 18) * 100 / (CC_W - 36); if (v < 0) v = 0; if (v > 100) v = 100; cc_vol = v; cc_mute = 0; cc_apply_volume(); cc_drag = 1; }
    else if (ry >= CC_TOP - 40 && ry < CC_TOP - 6 && nnot && rx > CC_W - 18 - text_w(&F16, "Borrar todo")) { nnot = 0; unread = 0; cc_open[0] = 0; damage_all(); }
    else if (ry >= CC_TOP) {
        cc_groups(); int ny = CC_TOP;
        for (int g = 0; g < cc_ng; g++) { int gh = cc_gh(g);
            if (ry >= ny && ry < ny + gh) {
                const char *t = nots[cc_gi[g][0]].t; int open = cc_gn[g] > 1 && !ustrcmp_(cc_open, t);
                if (!open && rx >= CC_W - 48 && ry < ny + 32) { cc_damage(); char tt[64]; ustrcpy(tt, t, 64); nots_remove_title(tt); damage_all(); return 1; }   // ×: quitar el grupo
                if (open) { if (ry < ny + 36) cc_open[0] = 0; }
                else if (cc_gn[g] > 1) ustrcpy(cc_open, t, 64);
                damage_all(); return 1;
            }
            ny += gh + 8; }
    }
    cc_damage(); return 1;
}
static int snap_hint;
static void draw_snap_hint(Surf *s) {                         // vista previa al llevar una ventana al borde
    if (!snap_hint || drag < 0) return;
    int ax, ay, aw, ah; work_area(&ax, &ay, &aw, &ah);
    int x = ax, w = aw; if (snap_hint == 1) w = aw / 2 - 4; else if (snap_hint == 2) { x = ax + aw / 2 + 4; w = aw / 2 - 4; }
    rrect(s, x, ay, w, ah, 14, accent, 40); rrect_line(s, x, ay, w, ah, 14, accent, 160);
}
static void draw_desk_osd(Surf *s) {                          // "Escritorio 2" al cambiar
    if (!desk_osd_t) return;
    u64 t = now_ms() - desk_osd_t; if (t > 900) { desk_osd_t = 0; return; }
    int a = t < 650 ? 230 : (int)(230 * (900 - t) / 250);
    int W = 260, H = 96, x = (screen_w - W) / 2, y = (screen_h - H) / 2 - 40;
    rrect(s, x, y, W, H, 18, C_PANEL, a);
    char b[32] = "Escritorio "; char nb[8]; ustrcat(b, itoa_u(nb, (u64)(cur_desk + 1)), 32);
    text_c(s, &B16, x + W / 2, y + 22, b, C_TXT);
    for (int i = 0; i < NDESK; i++) { int cx = x + W / 2 - 54 + i * 36; rrect(s, cx, y + 58, 28, 18, 5, i == cur_desk ? C_TXT : C_HOVER, a); }
}
// ¿Tapa esta ventana (opaca, quieta) toda la zona a pintar? Entonces lo de debajo no se ve
// y no hace falta dibujarlo: ni el fondo, ni los widgets, ni las otras ventanas.
static int win_covers(struct win *w, Surf *s) {
    if (w->minimized || w->closing || w->desk != cur_desk || anim_vis(&w->an) < 256 || anim_running(&w->an) || anim_running(&w->gan) || desk_anim_on()) return 0;
    int x0 = s->cx0, y0 = s->cy0, x1 = s->cx1, y1 = s->cy1;
    if (x0 >= w->x && x1 <= w->x + w->w && y0 >= w->y + 12 && y1 <= w->y + w->h - 12) return 1;   // esquinas redondeadas
    if (x0 >= w->x + 12 && x1 <= w->x + w->w - 12 && y0 >= w->y && y1 <= w->y + w->h) return 1;
    return 0;
}
int ui_skipped;                                               // estadística: zonas en las que se evitó pintar lo tapado
static void draw_ctx(Surf *s);
static void draw_desktop(Surf *s) {
    int v = anim_vis(&ian);                                    // entrada: el escritorio aparece suave
    int from = 0;
    for (int i = nz - 1; i >= 0; i--) if (win_covers(&wins[zorder[i]], s)) { from = i; break; }
    if (from == 0 && !(nz && win_covers(&wins[zorder[0]], s))) {
        blit(s, 0, 0, &wall, 0, 0, screen_w, screen_h);
        if (fade_begin(s, 0, 0, 420, screen_h - ISLA_H - 40)) { draw_widget(s); if (ui_widgets_on) widgets_draw(s); fade_end(s, v * 255 / 256); }
    } else ui_skipped++;
    if (desk_anim_on()) {                                                 // las ventanas del escritorio de antes salen y las del nuevo entran
        int k = spring(anim_p(&dan)), on = desk_dirn * screen_w * (256 - k) / 256, oo = -desk_dirn * screen_w * k / 256;
        for (int i = 0; i < nz; i++) { struct win *w = &wins[zorder[i]]; if (w->minimized || !w->open) continue;
            int o = w->desk == desk_prev ? oo : w->desk == cur_desk ? on : 0x7FFFFFFF; if (o == 0x7FFFFFFF) continue;
            w->x += o; if (w->x - 48 < s->cx1 && w->x + w->w + 48 > s->cx0) draw_window_raw(s, w); w->x -= o; }
    } else
    for (int i = from; i < nz; i++) if (!wins[zorder[i]].minimized && wins[zorder[i]].desk == cur_desk) draw_window(s, &wins[zorder[i]]);
    draw_snap_hint(s);
    draw_desk_osd(s);
    if (v >= 256) draw_isla(s);
    else if (fade_begin(s, isla_x - 30, isla_y - 30, isla_w + 60, ISLA_H + 120)) {
        int off = (256 - v) * 60 / 256;
        isla_y += off; draw_isla(s); isla_y -= off;
        fade_end(s, v * 255 / 256);
    }
    if (isla_hover >= 0 && !smenu && !launcher) {                // nombre de la app bajo el ratón
        const char *n = apps[isla_hover].name;
        int slot = 0; for (int a = 0; a < isla_hover; a++) slot += dock_shown(a);   // las apps no instaladas no ocupan hueco
        int tw = text_w(&F16, n) + 24, tx = isla_x + 12 + 54 + slot * 50 + 24 - tw / 2, ty = isla_y - 42;
        glass_panel(s, tx, ty, tw, 30, 8, 0);
        text(s, &F16, tx + 12, ty + 6, n, C_TXT);
    }
    draw_toast(s);
    draw_smenu(s);
    draw_ccen(s);
    draw_switcher(s);
    draw_launcher_anim(s);
    draw_ctx(s);
    if (anim_running(&lxan)) { int p = ease(anim_p(&lxan)); draw_snap_xf(s, lsnap, 256 + 28 * p / 256, 255 - p * 255 / 256); }   // la entrada se acerca y se desvanece
    else if (anim_running(&tfan)) { int p = ease(anim_p(&tfan)); draw_snap_xf(s, lsnap, 256, 255 - p * 255 / 256); }   // tema nuevo: fundido cruzado
    if (shot_sel) {                                              // captura de una zona: oscurecer todo menos lo elegido
        int x, y, w, h;
        if (shot_sel == 2) shot_rect(mx, my, &x, &y, &w, &h); else { x = y = w = h = 0; }
        blend(s, 0, 0, screen_w, y, 0x000000, 120); blend(s, 0, y + h, screen_w, screen_h - y - h, 0x000000, 120);
        blend(s, 0, y, x, h, 0x000000, 120); blend(s, x + w, y, screen_w - x - w, h, 0x000000, 120);
        if (w && h) rrect_line(s, x - 1, y - 1, w + 2, h + 2, 2, 0xFFFFFF, 220);
        const char *t = shot_sel == 1 ? "Arrastra para elegir la zona · Esc cancela" : "Suelta para guardar"; int tw = text_w(&B16, t) + 32;
        rrect(s, (screen_w - tw) / 2, 30, tw, 40, 20, C_PANEL, 235); text_c(s, &B16, screen_w / 2, 40, t, C_TXT);
    }
}

// ---- Sesión que se recupera (1.25): las ventanas abiertas se apuntan en ~/.sesion y vuelven al entrar ----
static u32 sess_hash;
static void session_save(void) {
    if (state != ST_DESKTOP) return;
    char b[1600]; int o = 0; u32 h = 2166136261u; char n[16];
    for (int a = 0; a < APP_COUNT; a++) { struct win *w = &wins[a];
        if (!w->open || w->closing == 1 || a == APP_WELCOME || a == APP_MEI) continue;
        int v[8] = { a, w->snap ? w->rx : w->x, w->snap ? w->ry : w->y, w->snap ? w->rw : w->w, w->snap ? w->rh : w->h, w->desk, w->snap, w->minimized || w->closing == 2 };
        for (int k = 0; k < 8 && o < 1500; k++) { const char *t = itoa_u(n, (u64)(v[k] < 0 ? 0 : v[k])); while (*t) b[o++] = *t++; b[o++] = k == 7 ? '\n' : ' '; h = (h ^ (u32)v[k]) * 16777619u; }
    }
    b[o] = 0;
    if (h == sess_hash) return;
    sess_hash = h;
    int hm = fs_home(), e, f = fs_lookup(hm, ".sesion"); if (f < 0) f = fs_create(hm, ".sesion", 0, &e);
    if (f >= 0 && fs_write(f, b, o, 0) >= 0) fs_mark_dirty();
}
static void session_restore(void) {
    if (!cfg_get("recuperar_sesion", 1)) return;
    for (int a = 0; a < APP_COUNT; a++) if (wins[a].open && a != APP_WELCOME) return;      // ya hay ventanas (se bloqueó y se vuelve): nada que hacer
    int f = fs_lookup(fs_home(), ".sesion"); struct fnode *fn = f >= 0 ? fs_node(f) : 0; if (!fn || !fn->data) return;
    extern int app_installed(int);
    const char *d = fn->data; int i = 0, len = fn->size, keep = cur_desk;
    while (i < len) {
        int v[8] = { 0 }, k = 0;
        while (i < len && d[i] != '\n' && k < 8) { while (i < len && d[i] == ' ') i++; int x = 0, any = 0; while (i < len && d[i] >= '0' && d[i] <= '9') { x = x * 10 + d[i++] - '0'; any = 1; } if (any) v[k++] = x; else if (i < len && d[i] != '\n') i++; }
        while (i < len && d[i] != '\n') i++; i++;
        int a = v[0]; if (k < 8 || a <= 0 || a >= APP_COUNT || a == APP_WELCOME || a == APP_MEI || !app_installed(a)) continue;
        cur_desk = v[5] < NDESK ? v[5] : 0;
        win_open(a); struct win *w = &wins[a];
        if (v[3] >= 200 && v[4] >= 120 && v[3] <= screen_w && v[4] <= screen_h) { w->w = v[3]; w->h = v[4]; }
        if (v[1] + 80 < screen_w && v[2] + 40 < screen_h - ISLA_H) { w->x = v[1]; w->y = v[2]; }
        if (v[6]) { w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h; w->snap = v[6];
            if (v[6] == 3) { w->x = 0; w->y = 0; w->w = screen_w; w->h = screen_h - ISLA_H - 20; }
            else { w->w = screen_w / 2; w->h = screen_h - ISLA_H - 20; w->y = 0; w->x = v[6] == 2 ? screen_w / 2 : 0; } }
        if (v[7]) { w->minimized = 1; }
    }
    cur_desk = keep; extern void ui_damage_all(void); ui_damage_all();
}
static void desktop_enter(void) {
    state = ST_DESKTOP;
    { extern void snd_chime(void); snd_chime(); }            // sonido de bienvenida
    info_refresh();
    fs_init(info.user);                                   // archivos (y ajustes) desde el disco, si lo hay
    if (fs_set[0] > 0 && fs_set[0] <= 7 && fs_set[0] - 1 != ui_wallpaper) { ui_wallpaper = fs_set[0] - 1; make_wallpaper(); }
    if (fs_set[1]) ui_widgets_on = fs_set[1] == 1;
    if (fs_set[2] > 0 && fs_set[2] <= 101) cc_vol = fs_set[2] - 1;
    ui_contrast = cfg_get("contraste", 0); ui_reduce_motion = cfg_get("sin_animaciones", 0); ui_big_cursor = cfg_get("cursor_grande", 0);
    if (fs_set[4] > 0) ui_set_theme((fs_set[4] - 1) & 1, (fs_set[4] - 1) >> 1); else ui_set_theme(ui_theme, ui_accent);
    ui_bright = cfg_get("brillo", 100); if (ui_bright < 20 || ui_bright > 100) ui_bright = 100;
    ui_theme_auto = cfg_get("tema_auto", 0); ui_dark_from = cfg_get("tema_desde", 20); ui_dark_to = cfg_get("tema_hasta", 8);
    if (ui_theme_auto && theme_want() != ui_theme) ui_set_theme(theme_want(), ui_accent);
    isla_layout();                                       // apps instaladas desde la Tienda
    if (fs_set[3]) { cc_mute = (fs_set[3] & 3) == 2; dnd = (fs_set[3] & 4) != 0; ui_night_mode = (fs_set[3] >> 3) & 3; night_update(); }
    if (fs_set[7] > 0) ui_autolock = fs_set[7] - 1;
    last_input = now_ms();
    { extern void snd_volume(int); snd_volume(cc_mute ? 0 : cc_vol); }
    char b[96] = "Bega lista en ", n[16];
    ustrcat(b, itoa_u(n, info.boot_ns / 1000000), 96); ustrcat(b, " ms", 96);
    { int h = fs_home(); extern int welcome_mode;
      if (fs_lookup(h, ".bienvenida") < 0) { int e; int f = fs_create(h, ".bienvenida", 0, &e); if (f >= 0) { fs_write(f, "vista\n", 6, 0); fs_mark_dirty(); } cfg_set("novedades", 200); win_open(APP_WELCOME); }   // la primera vez: la guía
      else if (cfg_get("novedades", 0) < 200) { cfg_set("novedades", 200); welcome_mode = 1; win_open(APP_WELCOME); } }   // venías de antes: lo nuevo de la 2.0
    char t[96]; mei_answer("hola", t, 96);           // Mei saluda según la hora del día
    for (int i = 0; t[i]; i++) if (t[i] == ',') { t[i] = 0; break; }
    ustrcat(b, " · Ctrl+Espacio para buscar", 96);
    notify(t, b);
    session_restore(); sess_hash = 0;
    anim_start(&ian, 1, 420);
    damage_all();
}

// Apagar/reiniciar: primero un fundido a negro con el mensaje, luego el núcleo
static void power_now(int reboot) {
    state = ST_OFF; damage_all();
    extern void present(void);
    present();
    bega_sleep(400);
    if (h_power >= 0) sc(SYS_POWER, h_power, reboot, 0);
}
static void draw_off(Surf *s, int reboot_msg) {
    fill(s, 0, 0, screen_w, screen_h, 0x000000);
    if (reboot_msg) text_c(s, &F16, screen_w / 2, screen_h / 2 - 9, "Hasta pronto", C_TXT3);
}

// ================= Presentar en pantalla =================
static int cur_x = -100, cur_y = -100;
void present(void) {
    struct { int x0, y0, x1, y1; } L[NDMG + 1]; int nl;
    bega_lock(&DL); nl = ndr; for (int r = 0; r < nl; r++) { L[r].x0 = dr[r].x0; L[r].y0 = dr[r].y0; L[r].x1 = dr[r].x1; L[r].y1 = dr[r].y1; } ndr = 0; bega_unlock(&DL);
    for (int r = 0; r < nl; r++) {
        int x0 = L[r].x0, y0 = L[r].y0, x1 = L[r].x1, y1 = L[r].y1;
        if (x0 < x1 && y0 < y1) {
            u64 t0 = bega_time();
            s_clip(&back, x0, y0, x1, y1);
            if (state == ST_LOGIN) draw_login(&back);
            else if (state == ST_DESKTOP) draw_desktop(&back);
            else draw_off(&back, state == ST_OFF);
            s_noclip(&back);
            if (night_on) night_tint(&back, x0, y0, x1, y1);
            if (ui_bright < 100 && state != ST_OFF) {            // brillo: atenuar lo que se va a enseñar
                u32 f = 77 + (u32)(179 * ui_bright / 100);
                for (int yy = y0; yy < y1; yy++) { u32 *p = back.px + (long)yy * back.stride + x0;
                    for (int xx = x0; xx < x1; xx++, p++) { u32 q = *p; *p = ((q & 0xFF00FF) * f >> 8 & 0xFF00FF) | ((q & 0xFF00) * f >> 8 & 0xFF00); } }
            }
            u64 t1 = bega_time();
            s_clip(&fb, x0, y0, x1, y1);
            blit(&fb, x0, y0, &back, x0, y0, x1 - x0, y1 - y0);   // solo la zona cambiada
            { u64 t2 = bega_time(); int d = (int)((t1 - t0) / 1000), c = (int)((t2 - t1) / 1000);
              if (d > w_draw) w_draw = d;
              if (c > w_copy) w_copy = c; }
            s_noclip(&fb);
            if (cur_x < x1 && cur_x + CURSOR_W > x0 && cur_y < y1 && cur_y + CURSOR_H > y0) cursor_draw(&fb, cur_x, cur_y);
        }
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
static int shift, ctrl, altgr, caps, alt;
int ui_ctrl, ui_shift;
static int keymap(int code) {
    if (code == 57) return ' ';
    if (code == 86) return shift ? '>' : '<';
    if (altgr || alt) {                                    // AltGr, o Alt/Opción (en el Mac, Opción+1 es «|»)
        switch (code) { case 2: return '|'; case 3: return '@'; case 4: return '#'; case 5: return '~';
                        case 26: return '['; case 27: return ']'; case 40: return '{'; case 43: return '}'; case 41: return '\\'; }
        return 0;
    }
    if (code < 2 || code > 53) return 0;
    int c = (u8)(shift ? km_s : km_n)[code];
    if (caps && ((c >= 'a' && c <= 'z') || c == 0xF1)) c = (u8)km_s[code];
    return c;
}

// ================= Portapapeles =================
// Uno para todo Bega: copiar en una app y pegar en otra (Editor, Terminal, Bega Web, Mei, lanzador...).
static char clipb[64 * 1024]; static int cliplen;
int ui_clip_get(char *out, int max) { int n = cliplen < max - 1 ? cliplen : max - 1; for (int i = 0; i < n; i++) out[i] = clipb[i]; out[n] = 0; return n; }
void ui_clip_set(const char *t, int n) { if (n > (int)sizeof clipb - 1) n = sizeof clipb - 1; for (int i = 0; i < n; i++) clipb[i] = t[i]; clipb[n] = 0; cliplen = n; }
static void clip_key(int code) {
    static char tmp[64 * 1024]; int n = 0;
    if (code == 47) {                                                     // pegar
        if (!cliplen) return;
        if (launcher) { int i = 0, cp; while ((cp = utf8_next(clipb, &i))) if (cp >= 32) utf8_put(lq, &lqlen, 60, cp); lsel = 0; launcher_search(); damage_all(); return; }
        if (focus < 0 || !wins[focus].open) return;
        if (focus == APP_EDITOR) { extern void editor_paste(const char *, int); editor_paste(clipb, cliplen); damage_win(&wins[focus]); return; }
        if (!apps[focus].key) return;
        int i = 0, cp, k = 0;
        while ((cp = utf8_next(clipb, &i)) && k++ < 4000) apps[focus].key(&wins[focus], cp == '\n' || cp == '\t' ? ' ' : cp, 0);
        return;
    }
    if (focus < 0 || !wins[focus].open) return;                           // copiar / cortar
    extern int editor_copy(char *, int, int), term_copy(char *, int), web_copy(char *, int), mei_copy(char *, int);
    if (focus == APP_EDITOR) { n = editor_copy(tmp, sizeof tmp, code == 45); damage_win(&wins[focus]); }
    else if (focus == APP_TERMINAL) n = term_copy(tmp, sizeof tmp);
    else if (focus == APP_WEB) n = web_copy(tmp, sizeof tmp);
    else if (focus == APP_MEI) n = mei_copy(tmp, sizeof tmp);
    else if (focus == APP_NOTES) { extern int notes_copy(void *, char *, int); n = notes_copy(wins[APP_NOTES].state, tmp, sizeof tmp); }
    else if (focus == APP_CALC) { extern int calc_copy(void *, char *, int); n = calc_copy(wins[APP_CALC].state, tmp, sizeof tmp); }
    if (n <= 0) return;
    ui_clip_set(tmp, n);
    char b[64]; int k = 0; for (int i = 0; tmp[i] && k < 40; i++) b[k++] = tmp[i] == '\n' ? ' ' : tmp[i]; b[k] = 0; if (n > 40) ustrcat(b, "...", 64);
    toast(code == 45 ? "Cortado" : "Copiado", b); toast_icon = 3; toast_ttl = 3;
}

// ================= Entrada =================
static int hit_isla(int x, int y) {
    if (x < isla_x || x >= isla_x + isla_w || y < isla_y || y >= isla_y + ISLA_H) return -2;
    int ix = isla_x + 12;
    if (x < ix + 47) return -1;                           // botón de Bega
    ix += 54;
    for (int a = 0; a < APP_COUNT; a++) { if (!dock_shown(a)) continue; if (x >= ix && x < ix + 50) return a; ix += 50; }
    return -3;
}

// Ventana visible bajo el punto (la de más arriba)
static struct win *win_at(int x, int y) {
    if (launcher || smenu) return 0;
    for (int i = nz - 1; i >= 0; i--) {
        struct win *w = &wins[zorder[i]];
        if (w->minimized || w->closing || w->desk != cur_desk || x < w->x || x >= w->x + w->w || y < w->y || y >= w->y + w->h) continue;
        return w;
    }
    return 0;
}
static void on_wheel(int d) {                      // rueda / dos dedos en el touchpad
    struct win *w = win_at(mx, my);
    if (!w && focus >= 0 && wins[focus].open && !wins[focus].minimized) w = &wins[focus];
    if (w && apps[w->app].scroll) apps[w->app].scroll(w, d);
}

// ---- Bloqueo automático: tras N minutos sin tocar teclado ni ratón, a la pantalla de inicio ----
void ui_set_autolock(int min) { ui_autolock = min; fs_set[7] = min + 1; fs_mark_dirty(); }
void present(void);

// ---- Menú contextual (clic derecho): en el escritorio y en la barra de título de una ventana ----
static int ctx_on, ctx_x, ctx_y, ctx_win = -1, ctx_hover = -1;
static const char *CTX_DESK[] = { "Nueva nota", "Abrir Terminal", "Captura de una zona", "Buscar o preguntar a Mei", "Cambiar el fondo", "Bloquear" };
static const char *CTX_WIN[]  = { "Minimizar", "Pantalla completa", "Mitad izquierda", "Mitad derecha", "Cerrar" };
static int ctx_n(void) { return ctx_win < 0 ? 6 : 5; }
static const char *ctx_item(int i) { return ctx_win < 0 ? CTX_DESK[i] : CTX_WIN[i]; }
#define CTX_W 250
#define CTX_IH 34
static void ctx_damage(void) { damage(ctx_x - 20, ctx_y - 20, CTX_W + 40, ctx_n() * CTX_IH + 56); }
static void draw_ctx(Surf *s) {
    if (!ctx_on) return;
    int h = ctx_n() * CTX_IH + 12;
    glass_panel(s, ctx_x, ctx_y, CTX_W, h, 12, 0);
    for (int i = 0; i < ctx_n(); i++) {
        int y = ctx_y + 6 + i * CTX_IH;
        if (i == ctx_hover) rrect(s, ctx_x + 6, y, CTX_W - 12, CTX_IH, 8, C_HOVER, 255);
        int red = ctx_win >= 0 && i == 4;
        text(s, &F16, ctx_x + 18, y + 8, ctx_item(i), red ? C_ERR : C_TXT);
    }
}
static int ctx_hit(int x, int y) { if (!ctx_on || x < ctx_x || x >= ctx_x + CTX_W || y < ctx_y + 6) return -1; int i = (y - ctx_y - 6) / CTX_IH; return i < ctx_n() ? i : -1; }
static void ctx_close(void) { if (ctx_on) { ctx_damage(); ctx_on = 0; ctx_hover = -1; } }
static void win_snap(struct win *w, int how);
void win_fullscreen(int app, int on) {                  // pantalla completa de una web: la ventana, maximizada
    static int prev = -1; struct win *w = &wins[app]; if (!w->open) return;
    if (on) { if (prev < 0) prev = w->snap; if (w->snap != 3) win_snap(w, 3); }
    else { if (prev >= 0 && prev != 3 && w->snap == 3) win_snap(w, prev); prev = -1; }
    damage_all();
}
static void ctx_run(int i) {
    int wi = ctx_win; ctx_close();
    extern void notes_new_ext(struct win *w);
    if (wi >= 0) {
        struct win *w = &wins[wi]; if (!w->open) return;
        if (i == 0) win_minimize(wi); else if (i == 1) win_snap(w, w->snap == 3 ? 0 : 3); else if (i == 2) win_snap(w, 1); else if (i == 3) win_snap(w, 2); else win_close(wi);
        damage_all(); return;
    }
    if (i == 0) { win_open(APP_NOTES); notes_new_ext(&wins[APP_NOTES]); }
    else if (i == 1) win_open(APP_TERMINAL);
    else if (i == 2) { shot_sel = 1; damage_all(); }
    else if (i == 3) launcher_toggle(1);
    else if (i == 4) win_open(APP_SETTINGS);
    else sys_action(0);
}
static struct win *win_at(int x, int y);
static void on_rclick(int x, int y) {
    if (state != ST_DESKTOP || launcher || smenu) return;
    ctx_close();
    struct win *w = win_at(x, y);
    if (w && y >= w->y + TITLE_H) return;                  // dentro de una app: es cosa suya
    ctx_win = w ? w->app : -1;
    ctx_x = x; ctx_y = y; ctx_on = 1; ctx_hover = -1;
    int h = ctx_n() * CTX_IH + 12;
    if (ctx_x + CTX_W > screen_w - 8) ctx_x = screen_w - 8 - CTX_W;
    if (ctx_y + h > screen_h - 8) ctx_y = screen_h - 8 - h;
    ctx_damage();
}
static void on_click(int x, int y) {
    if (shot_sel == 1) { shot_sel = 2; shot_x0 = x; shot_y0 = y; damage_all(); return; }
    if (ctx_on) { int i = ctx_hit(x, y); if (i >= 0) ctx_run(i); else ctx_close(); return; }
    if (state == ST_SLEEP) { state = ST_LOGIN; damage_all(); return; }      // despertar del reposo
    if (state == ST_OFF) return;
    if (state != ST_DESKTOP) {
        int cx, cy, cw, ch; login_layout(&cx, &cy, &cw, &ch);
        int fx = cx + cw / 2 - 130, fy = cy + 136;                     // campo de contraseña y su flecha
        if (lock_click(x, y)) return;
        if (x >= fx + 226 && x < fx + 260 && y >= fy && y < fy + 40) try_login();
        else if (x >= fx && x < fx + 260 && y >= fy && y < fy + 40) { login_focus = 1; damage(fx - 4, fy - 4, 270, 50); }
        else if (nusr > 1) {                                        // chips de usuario
            int tw = 0; for (int i = 0; i < nusr; i++) tw += text_w(&F16, unames[i]) + 28 + 8;
            int ux = cx + cw / 2 - tw / 2, uy = cy + ch + 30;
            for (int i = 0; i < nusr; i++) { int w2 = text_w(&F16, unames[i]) + 28; if (x >= ux && x < ux + w2 && y >= uy && y < uy + 30) { usel = i; damage_all(); } ux += w2 + 8; }
        }
        return;
    }
    if (launcher) {
        int w = lw(), lx = (screen_w - w) / 2, ly = screen_h / 6;
        for (int i = 0; i < nres; i++)
            if (x >= lx && x < lx + w && y >= ly + 64 + i * 48 && y < ly + 108 + i * 48) { lsel = i; launcher_activate(); return; }
        launcher_toggle(0);
        return;
    }
    if (smenu) {
        int i = sm_hit(x, y);
        if (i == 0) { smenu_toggle(0); win_open(APP_ABOUT); }
        else if (i > 0) sys_action(i - 1);
        else if (hit_isla(x, y) != -1) smenu_toggle(0);
        if (i >= 0 || hit_isla(x, y) != -1) return;
    }
    int hi = hit_isla(x, y);
    if (ccen) { if (cc_click(x, y)) return; if (hi == -3) { cc_toggle(0); return; } cc_toggle(0); }
    if (hi == -3) { cc_toggle(1); return; }                                // reloj del dock: centro de control
    if (hi == -1) { smenu_toggle(!smenu); return; }                       // menú del sistema
    if (hi >= 0) {
        struct win *w = &wins[hi];
        if (w->open && !w->minimized && !w->closing && focus == hi) win_minimize(hi);
        else win_open(hi);
        return;
    }
    if (hi != -2) return;
    if (!win_at(x, y) && ui_widgets_on && widgets_click(x, y)) return;      // tarjetas del escritorio
    for (int i = nz - 1; i >= 0; i--) {                     // de arriba a abajo
        struct win *w = &wins[zorder[i]];
        if (w->minimized || w->closing || w->desk != cur_desk || x < w->x || x >= w->x + w->w || y < w->y || y >= w->y + w->h) continue;
        if (focus != w->app) { raise(w->app); damage_win(w); }
        if (y < w->y + TITLE_H) {
            static u64 last_t; static int last_app = -1;              // doble clic en la barra: pantalla completa
            u64 tnow = now_ms();
            int dbl = last_app == w->app && tnow - last_t < 400 && x < w->x + w->w - 98;
            last_t = tnow; last_app = w->app;
            if (dbl) { int kx, kw; perm_pill(w, &kx, &kw); if (!(x >= kx && x < kx + kw)) { win_snap(w, w->snap == 3 ? 0 : 3); last_app = -1; return; } }
            if (x >= w->x + w->w - 36) { win_close(w->app); return; }
            if (x >= w->x + w->w - 64) { win_snap(w, w->snap == 3 ? 0 : 3); damage_all(); return; }   // maximizar / restaurar
            if (x >= w->x + w->w - 92) { win_minimize(w->app); return; }
            { int kx, kw; perm_pill(w, &kx, &kw);
              if (x >= kx && x < kx + kw) { w->show_perms = !w->show_perms; damage(w->x - 80, w->y, w->w + 160, w->h + 220); return; }
              if (w->app == APP_WEB) { extern int web_tabs_click(int, int); if (web_tabs_click(x - w->x - 8, kx - w->x - 24)) { damage_win(w); return; } } }
            drag = w->app; drag_dx = x - w->x; drag_dy = y - w->y;
        } else if (apps[w->app].click) { apps[w->app].click(w, x - w->x - 1, y - w->y - TITLE_H - 1); app_press = w->app; }
        return;
    }
}

static int super_down, super_used;
static void on_key(int code, int val) {
    // Tecla ⌘/Super: el buscador solo se abre si se pulsa y se suelta SOLA. Así los atajos del
    // Mac (⌘⇧4 para capturas, ⌘Tab...) que VMware deja pasar no lo abren ni escriben nada.
    if (code == 125 || code == 126) {
        if (val == 1) { super_down = 1; super_used = 0; }
        else if (!val) { if (super_down && !super_used && state == ST_DESKTOP) launcher_toggle(!launcher); super_down = 0; }
        return;
    }
    if (super_down && val) { super_used = 1; if (code != 42 && code != 54 && code != 29 && code != 97) return; }
    if (code == 42 || code == 54) { shift = val != 0; ui_shift = shift; return; }
    if (code == 29 || code == 97) { ctrl = val != 0; ui_ctrl = ctrl; if (!val && sw_on && sw_mod == 2) sw_finish(1); return; }
    if (code == 100) { altgr = val != 0; return; }
    if (code == 56) { alt = val != 0; if (!val && sw_on && sw_mod == 1) sw_finish(1); return; }
    if (val && sw_on && code == K_ESC) { sw_finish(0); return; }
    if (val && alt && code == 15 && state == ST_DESKTOP && !launcher) { sw_step(1, shift); return; }   // Alt+Tab
    if (!val) return;
    if (code == 58) { caps = !caps; return; }
    int cp = keymap(code);
    if (state == ST_SLEEP) { state = ST_LOGIN; damage_all(); return; }      // cualquier tecla despierta
    if (state == ST_OFF) return;
    if (state != ST_DESKTOP) {
        if (code == K_ENTER) { try_login(); return; }
        if ((code == K_UP || code == K_DOWN || code == K_LEFT || code == K_RIGHT) && nusr > 1) { usel = (usel + (code == K_UP || code == K_LEFT ? nusr - 1 : 1)) % nusr; damage_all(); return; }
        if (code == K_BACKSPACE) { if (pwlen) pw[--pwlen] = 0; }
        else if (cp >= 32 && cp < 127 && pwlen < 62) { pw[pwlen++] = (char)cp; pw[pwlen] = 0; }
        if (login_msg_color == C_ERR) login_msg[0] = 0;
        damage(screen_w / 2 - 240, screen_h / 2 - 140, 480, 340);
        return;
    }
    if (code == 99 || (ctrl && shift && code == 31)) { if (state == ST_DESKTOP) screenshot(); return; }   // captura
    if (ctrl && shift && code == 30 && state == ST_DESKTOP) { shot_sel = 1; damage_all(); return; }        // Ctrl+Mayús+A: captura de una zona
    if (shot_sel && code == K_ESC) { shot_sel = 0; damage_all(); return; }
    if (ctrl && alt && !launcher) {                                // escritorios y ventanas
        struct win *fw = focus >= 0 && wins[focus].open ? &wins[focus] : 0;
        if (code == K_LEFT || code == K_RIGHT) {
            int d = cur_desk + (code == K_LEFT ? -1 : 1); if (d < 0 || d >= NDESK) return;
            if (shift && fw) { fw->desk = d; }                           // Ctrl+Alt+Mayús: llevarse la ventana
            desk_switch(d); if (shift && fw) { raise(fw->app); damage_all(); }
            return;
        }
        if (code >= 2 && code <= 5) { desk_switch(code - 2); return; }   // Ctrl+Alt+1..4
        if (fw && code == K_UP) { win_snap(fw, fw->snap == 3 ? 0 : 3); return; }
        if (fw && code == K_DOWN) { if (fw->snap) win_snap(fw, 0); else win_minimize(fw->app); return; }   // abajo: restaurar o minimizar
        if (fw && (code == 30 || code == 32)) { win_snap(fw, code == 30 ? 1 : 2); return; }   // Ctrl+Alt+A / D: mitades
    }
    if (ctrl && code == 57) { launcher_toggle(!launcher); return; }   // Ctrl+Espacio (la tecla Super, arriba)
    if (smenu && code == K_ESC) { smenu_toggle(0); return; }
    if (ccen && code == K_ESC) { cc_toggle(0); return; }
    if (ctrl && code == 38) { sys_action(0); return; }                   // Ctrl+L: bloquear
    if (ctrl && !launcher && focus == APP_WEB && wins[APP_WEB].open) {   // pestañas, marcadores, historial
        extern int web_shortcut(int); if (web_shortcut(code)) { damage_win(&wins[APP_WEB]); return; }
    }
    if (ctrl && code == 35 && !launcher && focus == APP_FILES && wins[APP_FILES].open) { extern int files_hidden_toggle(void); if (files_hidden_toggle()) return; }   // Ctrl+H: ocultos
    if (ctrl && (code == 46 || code == 45 || code == 47) && !launcher && focus == APP_FILES && wins[APP_FILES].open) { extern int files_clip(int); if (files_clip(code)) return; }
    if (ctrl && (code == 46 || code == 45 || code == 47)) { clip_key(code); return; }   // Ctrl+C / X / V
    if (ctrl && !launcher && focus == APP_TERMINAL && wins[APP_TERMINAL].open) {   // pestañas de la Terminal
        extern int term_shortcut(struct win *, int); if (term_shortcut(&wins[APP_TERMINAL], code)) { damage_win(&wins[APP_TERMINAL]); return; }
    }
    if (ctrl && !launcher) {                                       // atajos de teclado
        if (code == 50) { win_open(APP_MEI); return; }                     // Ctrl+M: Mei
        if (code == 20) { win_open(APP_TERMINAL); return; }                // Ctrl+T: Terminal
        if (code == 17 && focus >= 0) { win_close(focus); return; }        // Ctrl+W: cerrar ventana
        if (code == 15 && nz > 1) { sw_step(2, shift); return; }   // Ctrl+Tab: selector de ventanas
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
    night_update();
    theme_tick();
    if (state == ST_DESKTOP) { backup_auto_tick(); session_save(); }
    if (ui_wallpaper == 6) { int m; sky_glow(&m); if (m / 10 != sky_last / 10) { make_wallpaper(); damage_all(); } }   // cada 10 minutos
    if (state == ST_DESKTOP && ui_autolock > 0 && last_input && now_ms() - last_input > (u64)ui_autolock * 60000) {
        extern int snd_state(void);
        if (snd_state() != 1) { sys_action(0); ustrcpy(login_msg, "Bloqueada por inactividad", 96); login_msg_color = C_TXT2; }   // con música sonando, no
    }
    u64 dt = info.uptime_ns - last_up;
    for (u32 c = 0; c < info.ncpu && c < 16; c++) {
        u64 di = info.idle_ns[c] - last_idle[c];
        cpu_pct[c] = dt ? (int)(100 - (di > dt ? dt : di) * 100 / dt) : 0;
        last_idle[c] = info.idle_ns[c];
    }
    last_up = info.uptime_ns;
    if (state == ST_LOGIN) {
        damage(0, 0, screen_w, screen_h / 2 - 100);
        if (session_user[0]) {                       // bloqueada, pero la sesión sigue viva: avisos, agenda y música
            damage(0, screen_h - 330, screen_w, 330);
            mei_tick(); fs_tick(); cal_tick();
            if (wins[APP_MUSIC].open && apps[APP_MUSIC].tick) apps[APP_MUSIC].tick(&wins[APP_MUSIC]);
        }
        return;
    }
    damage(isla_x, isla_y, isla_w, ISLA_H);
    mei_tick();
    damage(WG_X - 20, WG_Y - 20, WG_W + 40, WG_H + 40);     // el widget: reloj y cuenta atrás
    widgets_tick();
    if (state == ST_DESKTOP) { fs_tick(); cal_tick(); }                   // guardar en el disco si algo cambió
    ui_fps = frames; ui_ms = worst; frames = 0; worst = 0;
    ui_draw_us = w_draw; ui_copy_us = w_copy; w_draw = w_copy = 0;
    if (toast_ttl > 0 && --toast_ttl == 0) anim_start(&tan, -1, 220);
    for (int a = 0; a < APP_COUNT; a++) if (wins[a].open && !wins[a].minimized && apps[a].tick) apps[a].tick(&wins[a]);
}

// ================= Arranque =================
// Avanza las animaciones: marca qué redibujar y aplica las que terminan.
// Devuelve 1 si queda alguna en marcha (hay que seguir a 60 fps).
static int anims_step(void) {
    int any = 0;
    for (int a = 0; a < APP_COUNT; a++) {
        struct win *w = &wins[a];
        if (!w->open) continue;
        if (anim_running(&w->gan)) { damage_win_anim(w); any = 1; }
        else if (w->gan.dur) { damage_win_anim(w); w->gan.dur = 0; w->gan.t0 = 0; }
        if (!w->an.t0) continue;
        if (anim_running(&w->an)) { damage_win_anim(w); any = 1; }
        else if (w->closing) { damage_win_anim(w); win_finish(w); }
        else if (w->an.dur) { damage_win_anim(w); w->an.dur = 0; }
    }
    if (anim_running(&lan)) { damage((screen_w - lw()) / 2 - 40, screen_h / 6 - 40, lw() + 80, 64 + 8 * 48 + 100); any = 1; }
    else if (lan.dur) { damage((screen_w - lw()) / 2 - 40, screen_h / 6 - 40, lw() + 80, 64 + 8 * 48 + 100); lan.dur = 0; }
    if (anim_running(&tan)) { damage(screen_w - 560, 0, 560, 120); any = 1; }
    else if (tan.dur) { damage(screen_w - 560, 0, 560, 120); tan.dur = 0; }
    if (anim_running(&san)) { smenu_damage(); any = 1; }
    else if (san.dur) { smenu_damage(); san.dur = 0; }
    if (anim_running(&lxan) || anim_running(&lkan) || anim_running(&lgan) || anim_running(&tfan)) { damage_all(); any = 1; }
    else if (lxan.dur || lkan.dur || lgan.dur || tfan.dur) { damage_all(); lxan.dur = lkan.dur = lgan.dur = tfan.dur = 0; }
    if (state == ST_LOGIN && login_focus) { static u64 cb; u64 t = now_ms() / 530; if (t != cb) { cb = t; int x, y, w, h; login_layout(&x, &y, &w, &h); damage(x + w / 2 - 130, y + 136, 260, 40); } }   // cursor que parpadea
    if (desk_prev >= 0) { if (anim_running(&dan)) { damage(0, 0, screen_w, isla_y); any = 1; } else { desk_prev = -1; damage_all(); } }
    if (anim_running(&ian)) { damage(0, 0, 420, 170); damage(isla_x - 30, isla_y - 30, isla_w + 60, ISLA_H + 120); any = 1; }
    else if (ian.dur) { damage_all(); ian.dur = 0; }
    return any;
}

int main(void) {
    info_refresh();
    screen_w = (int)info.fb_w; screen_h = (int)info.fb_h;
    u32 *vram = bega_vmo_map(H_DISPLAY, 1);
    if ((i64)vram <= 0 || !screen_w) { logmsg("bega-ui: sin pantalla\n"); return 1; }
    s_init(&fb, vram, screen_w, screen_h, (int)info.fb_pitch / 4);
    u64 px = (u64)screen_w * screen_h * 4;
    s_init(&back, ui_alloc(px), screen_w, screen_h, screen_w);
    s_init(&wall, ui_alloc(px), screen_w, screen_h, screen_w);
    s_init(&login_bg, ui_alloc(px), screen_w, screen_h, screen_w);
    lsnap = ui_alloc(px);
    ftmp = ui_alloc(px);
    if (!back.px || !wall.px || !login_bg.px || !ftmp) { logmsg("bega-ui: sin memoria\n"); return 1; }
    make_wallpaper();
    anim_start(&lgan, 1, 700);                          // la pantalla de entrada aparece suave
    isla_layout();
    mx = screen_w / 2; my = screen_h / 2;
    users_boot();                                            // usuarios guardados -> llavero
    { u8 q[8] = { 1, 'R' }; if (bega_call(H_KEYRING, q, 2) >= 0 && q[0] == 'R' && q[1]) {   // ¿nos ha relanzado el guardián?
        ustrcpy(login_msg, "Bega se ha recuperado de un fallo. Tus archivos están a salvo.", 96); login_msg_color = C_TXT2; } }
    damage_all(); present();
    logmsg("bega-ui: lista\n");

    struct { u16 type, code; i32 value; } ev[32];
    u64 last_present = 0, last_present_us = 0;
#define FRAME_US 6944
    (void)last_present;
    for (;;) {
        // Un fotograma como mucho cada 16 ms (60 fps): los eventos que lleguen mientras
        // tanto (el touchpad manda cientos por segundo) se juntan en el mismo dibujo.
        frame_now = now_ms();
        int busy = anims_step();
        if (web_poll()) busy = 1;                       // el navegador está cargando
        { extern int mei_animating(void); if (mei_animating()) busy = 1; }   // el núcleo de Mei se mueve
        if (state == ST_DESKTOP && widgets_poll()) busy = 1;
        if (state == ST_DESKTOP && games_poll()) busy = 1;          // la serpiente se mueve sola
        if (desk_osd_t) { busy = 1; damage(screen_w / 2 - 150, screen_h / 2 - 110, 300, 140); }   // aviso de escritorio
        extern int snd_poll(void), snd_state(void); snd_poll(); int sbusy = snd_state() == 1;   // alimentar el sonido
        int dirty = busy || dmg_any || cur_x != mx || cur_y != my;
        // 144 fotogramas por segundo: uno cada 6,94 ms (se mide en microsegundos)
        u64 now_us = bega_time() / 1000;
        if (dirty && now_us - last_present_us >= FRAME_US) {
            int had = ndr; present(); last_present = frame_now; last_present_us = now_us; if (had) frames++;   // solo cuentan los fotogramas que pintan algo
            int cost = (int)(now_ms() - frame_now); if (cost > worst) worst = cost;
            dirty = busy;
        }
        i64 r;
        if (dirty || sbusy || dmg_any || cur_x != mx || cur_y != my) {
            r = bega_recv_now(H_INPUT, ev, sizeof ev);
            if (r == E_AGAIN) {
                u64 spent = bega_time() / 1000 - last_present_us;
                if (spent + 1000 < FRAME_US) bega_sleep((FRAME_US - spent) / 1000 >= 2 ? (FRAME_US - spent) / 1000 - 1 : 1); else bega_yield();
                continue;
            }
        } else r = bega_recv(H_INPUT, ev, sizeof ev);
        if (r < 0) return 1;
        frame_now = now_ms();
        int n = (int)(recv_len(r) / 8);
        for (int i = 0; i < n; i++) if (ev[i].type != 0x20) { last_input = frame_now; break; }   // actividad (no el tic del reloj)
        int omx = mx, omy = my;
        for (int i = 0; i < n; i++) {
            if (ev[i].type == 2) {                         // ratón relativo
                if (ev[i].code == 0) mx += ev[i].value; else if (ev[i].code == 1) my += ev[i].value;
                else if (ev[i].code == 8 && state == ST_DESKTOP) on_wheel(ev[i].value);
            } else if (ev[i].type == 3) {                  // tableta (absoluta)
                if (ev[i].code == 0) mx = ev[i].value * screen_w / 32768;
                else if (ev[i].code == 1) my = ev[i].value * screen_h / 32768;
            } else if (ev[i].type == 1 && ev[i].code == 0x110) {
                if (ev[i].value) on_click(mx, my);
                else { if (drag >= 0 && snap_hint) { win_snap(&wins[drag], snap_hint); snap_hint = 0; damage_all(); } drag = -1;
                       if (shot_sel == 2) { int x, y, w, h; shot_rect(mx, my, &x, &y, &w, &h); shot_sel = 0; damage_all(); present(); save_png(x, y, w, h); } }
                buttons = ev[i].value;
            } else if (ev[i].type == 1 && ev[i].code == 0x111) { if (ev[i].value) on_rclick(mx, my); }
            else if (ev[i].type == 1 && ev[i].code < 0x100) { if (ctx_on && ev[i].value && ev[i].code == K_ESC) { ctx_close(); continue; } on_key(ev[i].code, ev[i].value); }
            else if (ev[i].type == 0x20) on_tick();
        }
        if (mx < 0) mx = 0;
        if (my < 0) my = 0;
        if (mx >= screen_w) mx = screen_w - 1;
        if (my >= screen_h) my = screen_h - 1;
        if (shot_sel == 2 && (mx != omx || my != omy)) damage_all();
        if ((mx != omx || my != omy) && state == ST_DESKTOP) {   // efectos al pasar el ratón
            int h = hit_isla(mx, my);
            if (h < 0) h = -9;
            if (h != isla_hover) { isla_hover = h; damage(isla_x - 80, isla_y - 50, isla_w + 160, ISLA_H + 60); }
            if (smenu) { int sh = sm_hit(mx, my); if (sh != shover) { shover = sh; smenu_damage(); } }
            if (ctx_on) { int ch = ctx_hit(mx, my); if (ch != ctx_hover) { ctx_hover = ch; ctx_damage(); } }
            struct win *ww = win_at(mx, my);
            if (ww && ww->app == APP_WEB) web_hover(ww, mx - ww->x - 1, my - ww->y - TITLE_H - 1);
        }
        if (ccen && cc_drag && buttons) {                  // arrastrar el volumen o el brillo
            int x, y, h; cc_rect(&x, &y, &h); int v = (mx - x - 18) * 100 / (CC_W - 36); if (v < 0) v = 0; if (v > 100) v = 100;
            if (cc_drag == 2) { if (v < 20) v = 20; if (v != ui_bright) { ui_bright = v; damage_all(); } }
            else if (v != cc_vol) { cc_vol = v; cc_apply_volume(); cc_damage(); }
        }
        if (!buttons && cc_drag == 2 && state == ST_DESKTOP) cfg_set("brillo", ui_bright);
        if (!buttons) cc_drag = 0;
        if (!buttons) app_press = -1;
        if (app_press >= 0 && buttons && (mx != omx || my != omy) && apps[app_press].drag && wins[app_press].open) {   // dibujar, arrastrar dentro de una app
            struct win *w = &wins[app_press]; apps[app_press].drag(w, mx - w->x - 1, my - w->y - TITLE_H - 1); }
        if (drag >= 0 && buttons) {                        // arrastrar ventana
            struct win *w = &wins[drag];
            if (w->snap && (mx != omx || my != omy)) {        // al despegarla recupera su tamaño, bajo el ratón
                int fx = drag_dx * 1000 / (w->w ? w->w : 1);
                damage_win(w); w->snap = 0; w->w = w->rw; w->h = w->rh; drag_dx = fx * w->w / 1000; damage_win(w);
            }
            int hint = mx <= 2 ? 1 : mx >= screen_w - 3 ? 2 : my <= 2 ? 3 : 0;
            if (hint != snap_hint) { snap_hint = hint; damage_all(); }
            int nx = mx - drag_dx, ny = my - drag_dy;
            if (ny < 0) ny = 0;
            if (nx != w->x || ny != w->y) { damage_win(w); w->x = nx; w->y = ny; damage_win(w); }
        }
    }
}

__attribute__((noreturn, used)) void _start(void) { bega_exit(main()); }
