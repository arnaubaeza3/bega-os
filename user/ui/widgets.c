// Bega OS — widgets del escritorio. Creado por Arnau.
//
// Cuatro tarjetas útiles bajo el reloj, en la columna izquierda:
//   Tiempo      — el tiempo de donde estás (wttr.in por la red propia de Bega,
//                 que deduce la ciudad de la conexión). Se actualiza cada 30 min.
//   Calendario  — el mes actual con el día de hoy marcado.
//   Sistema     — procesador (con su historia del último minuto), memoria, red y
//                 los fotogramas por segundo reales de la interfaz.
//   Mei         — avisos con su cuenta atrás y notas. Clic: abrir Mei.
// Se redibujan solo cuando cambia algo, y el tiempo se descarga sin bloquear.
#include "ui.h"
#include "fs.h"

#define H_NET H_NET_
#define WX 28
#define WW 330
#define GAP 14
extern int cpu_pct[16];
extern int ui_fps, ui_ms, ui_draw_us, ui_copy_us;
u64 ui_now_secs(void);
int mei_item(int i, char *out, int max, u64 *left);

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int has(const char *h, const char *n) {
    int l = ustrlen(n);
    for (; *h; h++) { int i = 0; while (i < l && lower((u8)h[i]) == n[i]) i++; if (i == l) return 1; }
    return 0;
}

// ---------------- Posiciones ----------------
enum { C_WEATHER, C_CAL, C_SYS, C_MEI, NCARDS };
static int card_y[NCARDS], card_h[NCARDS], card_on[NCARDS];
static int top_y = 186;
static int mei_rows(void) {
    char b[80]; u64 l; int n = 0;
    while (n < 5 && mei_item(n, b, 80, &l)) n++;
    return n;
}
static void layout(void) {
    static const int base[NCARDS] = { 112, 248, 150, 0 };
    int y = top_y;
    for (int i = 0; i < NCARDS; i++) {
        int h = i == C_MEI ? 52 + (mei_rows() ? mei_rows() : 1) * 26 : base[i];
        card_y[i] = y; card_h[i] = h;
        card_on[i] = y + h < screen_h - 100;              // pantallas pequeñas: solo lo que cabe
        y += h + GAP;
    }
}
static void card(Surf *s, int i, const char *label) {
    int y = card_y[i], h = card_h[i];
    rrect(s, WX, y, WW, h, 16, C_PANEL, 255);
    rrect_line(s, WX, y, WW, h, 16, 0xFFFFFF, 16);
    text(s, &F16, WX + 18, y + 14, label, C_TXT3);
}
void widgets_damage(void) { layout(); damage(WX - 4, top_y - 4, WW + 8, card_y[C_MEI] + card_h[C_MEI] - top_y + 8); }

// ---------------- Tiempo ----------------
static struct {
    int st;                       // 0 sin datos, 1 cargando, 2 listo, 3 error
    int phase, sock; u64 t0, next;
    char raw[1024]; int len;
    char place[48], temp[16], cond[64], feels[16], hum[16];
} wx;
// Tu ciudad (Mei: «mi ciudad es Bilbao»): se guarda en ~/.ciudad. Sin ella, wttr.in adivina por la red.
static char wx_city[64]; static int wx_city_loaded;
static void city_load(void) {
    if (wx_city_loaded) return; wx_city_loaded = 1;
    int f = fs_lookup(fs_home(), ".ciudad"); struct fnode *n = f >= 0 ? fs_node(f) : 0;
    if (n && n->data) { int k = 0; for (int i = 0; i < n->size && k < 63 && n->data[i] != '\n'; i++) wx_city[k++] = n->data[i]; wx_city[k] = 0; }
}
void weather_set_city(const char *c) {
    ustrcpy(wx_city, c, 64); wx_city_loaded = 1;
    int h = fs_home(), e; int f = fs_lookup(h, ".ciudad"); if (f < 0) f = fs_create(h, ".ciudad", 0, &e);
    if (f >= 0) { fs_write(f, wx_city, ustrlen(wx_city), 0); fs_mark_dirty(); }
    if (wx.st != 1) { wx.st = 0; wx.next = 0; }
}
int weather_info(char *out, int max) {                    // para Mei
    if (wx.st != 2) { ustrcpy(out, wx.st == 1 ? "Estoy mirando el tiempo, pregúntame en unos segundos." : "Ahora mismo no puedo saber el tiempo (¿hay red?).", max); return 0; }
    ustrcpy(out, "En ", max); ustrcat(out, wx.place, max); ustrcat(out, " hace ", max); ustrcat(out, wx.temp, max);
    ustrcat(out, " y está ", max); { char c[64]; ustrcpy(c, wx.cond, 64); if (c[0] >= 'A' && c[0] <= 'Z') c[0] += 32; ustrcat(out, c, max); }
    ustrcat(out, ". Sensación de ", max); ustrcat(out, wx.feels, max); ustrcat(out, ", humedad ", max); ustrcat(out, wx.hum, max); ustrcat(out, ".", max);
    return 1;
}
const char *weather_cond(void) { return wx.st == 2 ? wx.cond : ""; }
static void wx_parse(void) {
    wx.raw[wx.len] = 0;
    char *b = 0;
    for (int i = 0; i + 3 < wx.len; i++) if (wx.raw[i] == '\r' && wx.raw[i + 1] == '\n' && wx.raw[i + 2] == '\r' && wx.raw[i + 3] == '\n') { b = wx.raw + i + 4; break; }
    if (!b || !(wx.raw[9] == '2')) { wx.st = 3; return; }
    char *f[5]; int nf = 0; f[nf++] = b;
    for (char *p = b; *p && nf < 5; p++) if (*p == '|') { *p = 0; f[nf++] = p + 1; }
    if (nf < 5) { wx.st = 3; return; }
    for (int i = 0; i < 5; i++) { char *p = f[i]; int l = ustrlen(p); while (l && (p[l - 1] == '\n' || p[l - 1] == '\r' || p[l - 1] == ' ')) p[--l] = 0; }
    char *pl = f[0]; for (int i = 0; pl[i]; i++) if (pl[i] == ',') { pl[i] = 0; break; }
    if (pl[0] >= 'a' && pl[0] <= 'z') pl[0] -= 32;
    ustrcpy(wx.place, pl, 48);
    ustrcpy(wx.temp, f[1][0] == '+' ? f[1] + 1 : f[1], 16);
    ustrcpy(wx.cond, f[2], 64);
    ustrcpy(wx.feels, f[3][0] == '+' ? f[3] + 1 : f[3], 16);
    ustrcpy(wx.hum, f[4], 16);
    for (char *t = wx.temp; *t; t++) if (*t == 'C' && t > wx.temp) { *t = 0; break; }      // "12°C" -> "12°"
    for (char *t = wx.feels; *t; t++) if (*t == 'C' && t > wx.feels) { *t = 0; break; }
    wx.st = 2;
}
static int wx_poll(void) {
    u64 now = bega_time() / 1000000;
    if (wx.st != 1) {
        if (now < wx.next) return 0;
        wx.st = 1; wx.phase = 0; wx.len = 0; wx.t0 = now; wx.sock = -1;
    }
    if (now - wx.t0 > 15000) goto fail;
    if (wx.phase == 0) {
        struct bega_net_status st;
        if (bega_net_status(H_NET, &st) < 0 || st.nic[0] == 'n') goto fail;
        if (!st.have_ip) { if (now - wx.t0 > 12000) goto fail; return 1; }
        i64 ip = bega_net_resolve(H_NET, "wttr.in", 7);
        if (ip == E_AGAIN) return 1;
        if (ip < 0) goto fail;
        i64 s = bega_net_connect(H_NET, (u32)ip, 80);
        if (s == E_AGAIN) return 1;
        if (s < 0) goto fail;
        wx.sock = (int)s; wx.phase = 1; return 1;
    }
    if (wx.phase == 1) {
        i64 st = bega_net_state(H_NET, wx.sock);
        if (st == 0) return 1;
        if (st < 0) goto fail;
        city_load();
        static char req[400]; int k = 0; const char *a = "GET /";
        while (*a) req[k++] = *a++;
        for (int i = 0; wx_city[i] && k < 200; i++) { u8 c = (u8)wx_city[i];               // la ciudad, con %XX
            if (c == ' ') req[k++] = '+';
            else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-') req[k++] = (char)c;
            else { req[k++] = '%'; req[k++] = "0123456789ABCDEF"[c >> 4]; req[k++] = "0123456789ABCDEF"[c & 15]; } }
        a = "?format=%25l%7C%25t%7C%25C%7C%25f%7C%25h&lang=es&m HTTP/1.1\r\nHost: wttr.in\r\nUser-Agent: curl/8.0 (Bega OS)\r\nAccept: text/plain\r\nConnection: close\r\n\r\n";
        while (*a) req[k++] = *a++;
        bega_net_send(H_NET, wx.sock, req, (u64)k);
        wx.phase = 2; return 1;
    }
    for (;;) {
        i64 r = bega_net_recv(H_NET, wx.sock, wx.raw + wx.len, (u64)(sizeof wx.raw - 1 - wx.len));
        if (r == E_AGAIN) return 1;
        if (r <= 0 || wx.len + r >= (int)sizeof wx.raw - 1) { if (r > 0) wx.len += (int)r; break; }
        wx.len += (int)r;
    }
    bega_net_close(H_NET, wx.sock);
    wx_parse();
    wx.next = now + (wx.st == 2 ? 30 * 60 * 1000 : 2 * 60 * 1000);
    widgets_damage();
    return 0;
fail:
    if (wx.sock >= 0) bega_net_close(H_NET, wx.sock);
    wx.sock = -1; wx.st = 3; wx.next = now + 2 * 60 * 1000;
    widgets_damage();
    return 0;
}
static void cloud(Surf *s, int x, int y, u32 c) {
    rrect(s, x, y + 12, 40, 18, 9, c, 255);
    rrect(s, x + 7, y + 4, 18, 18, 9, c, 255);
    rrect(s, x + 18, y, 20, 20, 10, c, 255);
}
static void weather_icon(Surf *s, int x, int y) {
    const char *c = wx.cond;
    int rain = has(c, "lluv") || has(c, "llovizna") || has(c, "chubasco") || has(c, "rain");
    int snow = has(c, "niev") || has(c, "snow"), storm = has(c, "torment"), fog = has(c, "niebla") || has(c, "bruma") || has(c, "fog");
    int sun = has(c, "sol") || has(c, "despejado") || has(c, "clear"), part = has(c, "parcial") || has(c, "intervalos");
    if (fog) { for (int i = 0; i < 4; i++) rrect(s, x + (i & 1) * 6, y + 6 + i * 9, 40, 4, 2, C_TXT2, 255); return; }
    if (sun && !part && !rain) {
        rrect(s, x + 10, y + 10, 24, 24, 12, 0xF5D76E, 255);
        for (int i = 0; i < 8; i++) {
            static const int dx[8] = { 0, 15, 22, 15, 0, -15, -22, -15 }, dy[8] = { -22, -15, 0, 15, 22, 15, 0, -15 };
            rrect(s, x + 20 + dx[i], y + 20 + dy[i], 4, 4, 2, 0xF5D76E, 255);
        }
        return;
    }
    if (part || sun) rrect(s, x + 18, y - 2, 22, 22, 11, 0xF5D76E, 255);
    cloud(s, x, y + 6, rain || storm ? 0x9A9AA3 : C_TXT2);
    if (rain) for (int i = 0; i < 3; i++) rrect(s, x + 8 + i * 11, y + 40, 3, 8, 2, 0x8AB4F8, 255);
    if (snow) for (int i = 0; i < 3; i++) rrect(s, x + 8 + i * 11, y + 41, 5, 5, 3, C_TXT, 255);
    if (storm) for (int i = 0; i < 6; i++) fill(s, x + 22 - i, y + 38 + i * 2, 3, 2, 0xF5D76E);
}
static void draw_weather(Surf *s) {
    card(s, C_WEATHER, "Tiempo");
    int y = card_y[C_WEATHER];
    if (wx.st != 2) {
        const char *m = wx.st == 3 ? "Sin conexión con el servicio del tiempo" : "Consultando el tiempo...";
        text(s, &F16, WX + 18, y + 52, m, C_TXT2);
        if (wx.st == 3) text(s, &F16, WX + 18, y + 74, "Se reintentará en unos minutos", C_TXT3);
        return;
    }
    weather_icon(s, WX + 18, y + 44);
    text(s, &L40, WX + 78, y + 40, wx.temp, C_TXT);
    int tx = WX + 90 + text_w(&L40, wx.temp);
    text(s, &B16, tx, y + 44, wx.place, C_TXT);
    char c[64]; ustrcpy(c, wx.cond, 64);
    while (ustrlen(c) > 4 && text_w(&F16, c) > WX + WW - 18 - tx) { int l = ustrlen(c); c[l - 4] = 0; ustrcat(c, "...", 64); }
    text(s, &F16, tx, y + 64, c, C_TXT2);
    char d[64] = "Sensación "; ustrcat(d, wx.feels, 64); ustrcat(d, " · Humedad ", 64); ustrcat(d, wx.hum, 64);
    if (text_w(&F16, d) > WX + WW - 18 - tx) { ustrcpy(d, wx.feels, 64); ustrcat(d, " · ", 64); ustrcat(d, wx.hum, 64); ustrcat(d, " humedad", 64); }
    text(s, &F16, tx, y + 84, d, C_TXT3);
}

// ---------------- Calendario ----------------
static void civil(u64 t, int *y, int *m, int *d, int *wd) {
    i64 z = (i64)(t / 86400);
    *wd = (int)((z + 3) % 7);                              // 0 = lunes (1/1/1970 fue jueves)
    z += 719468;
    i64 era = z / 146097, doe = z - era * 146097;
    i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    i64 mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}
static void draw_cal(Surf *s) {
    static const char *mo[] = { "Enero", "Febrero", "Marzo", "Abril", "Mayo", "Junio", "Julio",
                                "Agosto", "Septiembre", "Octubre", "Noviembre", "Diciembre" };
    card(s, C_CAL, "Calendario");
    u64 t = ui_now_secs();
    int y0 = card_y[C_CAL];
    if (!t) { text(s, &F16, WX + 18, y0 + 50, "Sin hora del sistema", C_TXT3); return; }
    int yy, mm, dd, wd; civil(t, &yy, &mm, &dd, &wd);
    char h[40], n[12]; ustrcpy(h, mo[mm - 1], 40); ustrcat(h, " ", 40); ustrcat(h, itoa_u(n, (u64)yy), 40);
    text(s, &B16, WX + WW - 18 - text_w(&B16, h), y0 + 14, h, C_TXT);
    static const char *wn[] = { "L", "M", "X", "J", "V", "S", "D" };
    int cw = (WW - 36) / 7, gx = WX + 18;
    for (int i = 0; i < 7; i++) text_c(s, &F16, gx + i * cw + cw / 2, y0 + 44, wn[i], i >= 5 ? C_TXT3 : C_TXT2);
    int first = ((wd - (dd - 1)) % 7 + 7) % 7;              // día de la semana del día 1
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int days = dm[mm - 1] + (mm == 2 && ((yy % 4 == 0 && yy % 100) || yy % 400 == 0));
    for (int d = 1; d <= days; d++) {
        int cell = first + d - 1, cx = gx + (cell % 7) * cw + cw / 2, cy = y0 + 72 + (cell / 7) * 28;
        char b[4]; itoa_u(b, (u64)d);
        if (d == dd) { rrect(s, cx - 13, cy - 4, 26, 26, 13, C_TXT, 255); text_c(s, &B16, cx, cy, b, C_BG); }
        else text_c(s, &F16, cx, cy, b, (cell % 7) >= 5 ? C_TXT3 : C_TXT2);
    }
}

// ---------------- Sistema ----------------
static u8 hist[60]; static int nh;
static void draw_sys(Surf *s) {
    card(s, C_SYS, "Sistema");
    int y0 = card_y[C_SYS];
    int avg = 0; u32 n = info.ncpu ? info.ncpu : 1;
    for (u32 i = 0; i < n && i < 16; i++) avg += cpu_pct[i];
    avg /= (int)n;
    char b[64], k[16];
    ustrcpy(b, itoa_u(k, (u64)avg), 64); ustrcat(b, "%", 64);
    text(s, &B24, WX + 18, y0 + 38, b, C_TXT);
    text(s, &F16, WX + 26 + text_w(&B24, b), y0 + 45, "procesador", C_TXT3);
    int gx = WX + 190, gw = WW - 190 - 18, gy = y0 + 36, gh = 34;  // historia de 60 s
    for (int i = 0; i < nh; i++) {
        int bh = 1 + (gh - 1) * hist[i] / 100;
        fill(s, gx + i * gw / 60, gy + gh - bh, gw / 60 > 1 ? gw / 60 - 1 : 1, bh, mix(0x3A3A40, C_TXT2, i * 255 / 60));
    }
    u64 used = info.mem_total - info.mem_free;
    int bw = WW - 36;
    rrect(s, WX + 18, y0 + 84, bw, 6, 3, C_PANEL2, 255);
    if (info.mem_total) rrect(s, WX + 18, y0 + 84, (int)((u64)bw * used / info.mem_total) + 6, 6, 3, C_TXT2, 255);
    ustrcpy(b, "Memoria ", 64); ustrcat(b, itoa_u(k, used >> 20), 64); ustrcat(b, " / ", 64); ustrcat(b, itoa_u(k, info.mem_total >> 20), 64); ustrcat(b, " MiB", 64);
    text(s, &F16, WX + 18, y0 + 96, b, C_TXT3);
    struct bega_net_status st; char net[64];
    if (bega_net_status(H_NET, &st) < 0 || st.nic[0] == 'n') ustrcpy(net, "Sin red", 64);
    else if (!st.have_ip) ustrcpy(net, "Red: conectando...", 64);
    else { ustrcpy(net, "Red ", 64); for (int i = 3; i >= 0; i--) { ustrcat(net, itoa_u(k, st.ip >> (i * 8) & 255), 64); if (i) ustrcat(net, ".", 64); } }
    text(s, &F16, WX + 18, y0 + 118, net, C_TXT3);
    // Interfaz: fotogramas del último segundo (en reposo no se dibuja nada) y el más lento
    if (ui_fps >= 2) { ustrcpy(b, itoa_u(k, (u64)ui_fps), 64); ustrcat(b, " fps · ", 64); ustrcat(b, itoa_u(k, (u64)ui_ms), 64); ustrcat(b, " ms", 64); }
    else ustrcpy(b, "Interfaz en reposo", 64);
    text(s, &F16, WX + WW - 18 - text_w(&F16, b), y0 + 118, b, C_TXT3);
}

// ---------------- Mei ----------------
static void draw_mei(Surf *s) {
    card(s, C_MEI, "Mei · avisos y notas");
    int y0 = card_y[C_MEI];
    icon(s, 3, WX + WW - 18 - 22, y0 + 12, 22);
    char b[80]; u64 left; int k, i = 0;
    while (i < 5 && (k = mei_item(i, b, 80, &left))) {
        int ry = y0 + 46 + i * 26;
        char r[24] = "";
        if (k == 1) {
            char n[12]; u64 m = left / 60, sec = left % 60;
            if (m >= 60) { ustrcat(r, itoa_u(n, m / 60), 24); ustrcat(r, " h ", 24); m %= 60; }
            ustrcat(r, itoa_u(n, m), 24); ustrcat(r, ":", 24); if (sec < 10) ustrcat(r, "0", 24); ustrcat(r, itoa_u(n, sec), 24);
            rrect(s, WX + 18, ry + 5, 8, 8, 4, C_TXT, 255);
        } else rrect(s, WX + 19, ry + 6, 6, 6, 3, C_TXT3, 255);
        int rw = r[0] ? text_w(&B16, r) + 10 : 0;
        while (ustrlen(b) > 4 && text_w(&F16, b) > WW - 54 - rw) { int l = ustrlen(b); b[l - 4] = 0; ustrcat(b, "...", 80); }
        text(s, &F16, WX + 36, ry, b, k == 1 ? C_TXT : C_TXT2);
        if (r[0]) text(s, &B16, WX + WW - 18 - text_w(&B16, r), ry, r, C_TXT);
        i++;
    }
    if (!i) text(s, &F16, WX + 18, y0 + 46, "Dile a Mei «avísame en 10 minutos»", C_TXT3);
}

// ---------------- Entrada desde main.c ----------------
void widgets_draw(Surf *s) {
    layout();
    if (s->cx0 > WX + WW || s->cx1 < WX) return;
    if (card_on[C_WEATHER]) draw_weather(s);
    if (card_on[C_CAL]) draw_cal(s);
    if (card_on[C_SYS]) draw_sys(s);
    if (card_on[C_MEI]) draw_mei(s);
}
void widgets_tick(void) {                                  // cada segundo
    int avg = 0; u32 n = info.ncpu ? info.ncpu : 1;
    for (u32 i = 0; i < n && i < 16; i++) avg += cpu_pct[i];
    if (nh == 60) { for (int i = 1; i < 60; i++) hist[i - 1] = hist[i]; nh--; }
    hist[nh++] = (u8)(avg / (int)n);
    layout();
    damage(WX - 4, card_y[C_SYS] - 4, WW + 8, card_h[C_SYS] + 8);
    damage(WX - 4, card_y[C_MEI] - 4, WW + 8, card_h[C_MEI] + 40);
    static int last_day = -1; int d = (int)(ui_now_secs() / 86400);
    if (d != last_day) { last_day = d; damage(WX - 4, card_y[C_CAL] - 4, WW + 8, card_h[C_CAL] + 8); }
}
int widgets_poll(void) { return wx_poll(); }
int widgets_click(int x, int y) {
    layout();
    if (x < WX || x >= WX + WW) return 0;
    if (card_on[C_MEI] && y >= card_y[C_MEI] && y < card_y[C_MEI] + card_h[C_MEI]) { win_open(APP_MEI); return 1; }
    if (card_on[C_WEATHER] && y >= card_y[C_WEATHER] && y < card_y[C_WEATHER] + card_h[C_WEATHER]) {
        if (wx.st == 3) { wx.next = 0; wx.st = 0; widgets_damage(); }  // reintentar ya
        return 1;
    }
    return 0;
}
