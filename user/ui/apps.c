// Bega OS — apps del escritorio: Terminal, Monitor, Mei, Acerca de (y Bega Web en web.c).
// Creado por Arnau.
#include "ui.h"

extern int cpu_pct[16];

const struct app apps[APP_COUNT] = {
    [APP_TERMINAL] = { "Terminal", "Leer el estado del sistema\nApagar o reiniciar (si se lo pides)\nEscribir solo en su ventana",
                       640, 400, term_open, term_draw, term_key, 0 },
    [APP_MONITOR]  = { "Monitor", "Leer el estado del sistema\n(solo lectura: no puede cambiar nada)",
                       620, 590, mon_open, mon_draw, 0, mon_tick },
    [APP_MEI]    = { "Mei", "Leer el estado del sistema\nAbrir y cerrar apps\nSin red: todo se queda en tu equipo",
                       480, 440, mei_open, mei_draw, mei_key, 0 },
    [APP_ABOUT]    = { "Acerca de Bega", "Leer la versión y el hardware",
                       420, 340, 0, about_draw, 0, 0 },
    [APP_WEB]      = { "Bega Web", "Usar la red: conectarse a webs (HTTP y HTTPS)\nNo puede leer tus archivos ni tus contraseñas",
                       1100, 760, web_open, web_draw, web_key, 0, web_click, web_scroll },
};

// =================== Terminal ===================
#define TL 120
#define TC 100
struct term { char lines[TL][TC]; int n; char in[TC]; int inlen; };

static void tputs(struct term *t, const char *s) {
    if (t->n == TL) { for (int i = 1; i < TL; i++) ustrcpy(t->lines[i - 1], t->lines[i], TC); t->n--; }
    ustrcpy(t->lines[t->n++], s, TC);
}
void term_open(struct win *w) {
    struct term *t = w->state ? w->state : (w->state = ui_alloc(sizeof(struct term)));
    t->n = 0; t->inlen = 0; t->in[0] = 0;
    tputs(t, "Terminal de Bega. Escribe 'ayuda' para ver los comandos.");
    tputs(t, "");
}
void term_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct term *t = w->state;
    fill(s, x, y, ww, hh, C_PANEL);
    int rows = (hh - 20) / 18, first = t->n + 1 > rows ? t->n + 1 - rows : 0, yy = y + 10;
    for (int i = first; i < t->n; i++, yy += 18) text(s, &MONO, x + 14, yy, t->lines[i], C_TXT2);
    char pr[64] = ""; ustrcat(pr, info.user, 64); ustrcat(pr, " >", 64);
    int px = x + 14 + text(s, &MONO, x + 14, yy, pr, C_TXT3);
    px += 8;
    px += text(s, &MONO, px, yy, t->in, C_TXT);
    fill(s, px + 1, yy + 2, 7, 15, C_TXT2);
}
static int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
static void run(struct win *w, struct term *t, const char *c) {
    char b[128], n[24];
    while (*c == ' ') c++;
    if (!*c) return;
    if (starts(c, "ayuda")) {
        tputs(t, "Comandos: ayuda, info, cpu, memoria, hora, encendido, procesos,");
        tputs(t, "          permisos, eco <texto>, abrir <app>, mei <pregunta>,");
        tputs(t, "          limpiar, quien, reiniciar, apagar");
    } else if (starts(c, "limpiar") || starts(c, "clear")) t->n = 0;
    else if (starts(c, "eco ")) tputs(t, c + 4);
    else if (starts(c, "quien")) { ustrcpy(b, "Eres ", 128); ustrcat(b, info.user, 128); ustrcat(b, ". Sesion abierta con el llavero de Bega.", 128); tputs(t, b); }
    else if (starts(c, "mei ")) { mei_answer(c + 6, b, 128); tputs(t, b); }
    else if (starts(c, "abrir ")) {
        const char *a = c + 6;
        int id = starts(a, "mon") ? APP_MONITOR : starts(a, "bri") ? APP_MEI : starts(a, "ace") ? APP_ABOUT : starts(a, "ter") ? APP_TERMINAL : -1;
        if (id < 0) tputs(t, "No conozco esa app. Prueba: monitor, mei, acerca, terminal");
        else win_open(id);
    } else if (starts(c, "permisos")) {
        tputs(t, "La interfaz tiene estos permisos (handles):");
        tputs(t, "  pantalla (mapear/escribir), teclado+raton (leer), memoria (cuota 128 MiB)");
        tputs(t, "  llavero (login), registro, y tras el login: sistema (leer) y energia");
        tputs(t, "Nada mas: sin esos handles, el resto del sistema no existe para ella.");
    } else if (starts(c, "apagar") || starts(c, "reiniciar")) {
        tputs(t, starts(c, "apagar") ? "Apagando..." : "Reiniciando...");
        if (h_power >= 0) sc(SYS_POWER, h_power, starts(c, "reiniciar"), 0);
    } else if (starts(c, "info") || starts(c, "cpu") || starts(c, "memoria") || starts(c, "mem") ||
               starts(c, "hora") || starts(c, "encendido") || starts(c, "uptime") || starts(c, "procesos")) {
        info_refresh();
        if (starts(c, "info")) {
            ustrcpy(b, "Bega OS ", 128); ustrcat(b, info.version, 128); ustrcat(b, " - ", 128); ustrcat(b, info.arch, 128);
            ustrcat(b, " · ", 128); ustrcat(b, itoa_u(n, info.ncpu), 128); ustrcat(b, " núcleos · creado por Arnau", 128);
            tputs(t, b);
        } else if (starts(c, "cpu")) {
            for (u32 i = 0; i < info.ncpu && i < 16; i++) {
                ustrcpy(b, "  nucleo ", 128); ustrcat(b, itoa_u(n, i), 128); ustrcat(b, ": ", 128);
                ustrcat(b, itoa_u(n, (u64)cpu_pct[i]), 128); ustrcat(b, "%", 128); tputs(t, b);
            }
        } else if (starts(c, "mem")) {
            ustrcpy(b, "Memoria: ", 128); ustrcat(b, itoa_u(n, (info.mem_total - info.mem_free) >> 20), 128);
            ustrcat(b, " MiB usados de ", 128); ustrcat(b, itoa_u(n, info.mem_total >> 20), 128); ustrcat(b, " MiB", 128); tputs(t, b);
        } else if (starts(c, "hora")) { char h[16], d[64]; clock_str(h, 1); date_str(d); ustrcpy(b, h, 128); ustrcat(b, "  ", 128); ustrcat(b, d, 128); tputs(t, b); }
        else if (starts(c, "procesos")) { ustrcpy(b, "Procesos en marcha: ", 128); ustrcat(b, itoa_u(n, info.nproc), 128); tputs(t, b); }
        else { u64 s2 = info.uptime_ns / 1000000000ull; ustrcpy(b, "Encendido desde hace ", 128); ustrcat(b, itoa_u(n, s2 / 60), 128); ustrcat(b, " min ", 128); ustrcat(b, itoa_u(n, s2 % 60), 128); ustrcat(b, " s", 128); tputs(t, b); }
    } else { ustrcpy(b, "No conozco '", 128); ustrcat(b, c, 100); ustrcat(b, "'. Escribe 'ayuda'.", 128); tputs(t, b); }
    (void)w;
}
void term_key(struct win *w, int cp, int code) {
    struct term *t = w->state;
    if (code == K_ENTER) {
        char line[TC + 64] = ""; ustrcat(line, info.user, 64); ustrcat(line, " > ", 64); ustrcat(line, t->in, TC + 64);
        tputs(t, line);
        run(w, t, t->in);
        t->inlen = 0; t->in[0] = 0;
    } else if (code == K_BACKSPACE) utf8_backspace(t->in, &t->inlen);
    else if (cp >= 32) utf8_put(t->in, &t->inlen, TC - 4, cp);
    damage_win(w);
}

// =================== Monitor ===================
#define HIST 60
struct mon { u8 hist[HIST]; int nh; };
void mon_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct mon)); }
void mon_tick(struct win *w) {
    struct mon *m = w->state;
    int avg = 0;
    for (u32 i = 0; i < info.ncpu && i < 16; i++) avg += cpu_pct[i];
    avg /= info.ncpu ? (int)info.ncpu : 1;
    if (m->nh == HIST) { for (int i = 1; i < HIST; i++) m->hist[i - 1] = m->hist[i]; m->nh--; }
    m->hist[m->nh++] = (u8)avg;
    damage_win(w);
}
void mon_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mon *m = w->state;
    char b[96], n[24];
    fill(s, x, y, ww, hh, C_PANEL);
    int yy = y + 16;
    text(s, &B16, x + 18, yy, "Procesador", C_TXT);
    ustrcpy(b, itoa_u(n, info.ncpu), 96); ustrcat(b, " núcleos", 96);
    text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, C_TXT3);
    yy += 30;
    for (u32 i = 0; i < info.ncpu && i < 8; i++, yy += 24) {
        ustrcpy(b, "Núcleo ", 96); ustrcat(b, itoa_u(n, i), 96);
        text(s, &F16, x + 18, yy, b, C_TXT2);
        int bw = ww - 190;
        rrect(s, x + 110, yy + 6, bw, 6, 3, C_PANEL2, 255);
        int f = bw * cpu_pct[i] / 100;
        if (f > 0) rrect(s, x + 110, yy + 6, f < 6 ? 6 : f, 6, 3, C_TXT2, 255);
        ustrcpy(b, itoa_u(n, (u64)cpu_pct[i]), 96); ustrcat(b, "%", 96);
        text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, C_TXT);
    }
    yy += 8;
    int gh = 90, gw = ww - 36;                                 // historia (últimos 60 s)
    rrect(s, x + 18, yy, gw, gh, 10, 0x19191B, 255);
    rrect_line(s, x + 18, yy, gw, gh, 10, 0xFFFFFF, 12);
    for (int i = 0; i < m->nh; i++) {
        int bx = x + 18 + 4 + i * (gw - 8) / HIST, bh = 2 + (gh - 30) * m->hist[i] / 100;
        if (bh > 0) fill(s, bx, yy + gh - 4 - bh, (gw - 8) / HIST - 1, bh, mix(C_HOVER, C_TXT2, i * 255 / HIST));
    }
    text(s, &F16, x + 28, yy + 8, "Uso medio · últimos 60 s", C_TXT3);
    yy += gh + 16;
    text(s, &B16, x + 18, yy, "Memoria", C_TXT);
    u64 used = info.mem_total - info.mem_free;
    ustrcpy(b, itoa_u(n, used >> 20), 96); ustrcat(b, " / ", 96); ustrcat(b, itoa_u(n, info.mem_total >> 20), 96); ustrcat(b, " MiB", 96);
    text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, C_TXT3);
    yy += 26;
    rrect(s, x + 18, yy, ww - 36, 6, 3, C_PANEL2, 255);
    if (info.mem_total) rrect(s, x + 18, yy, (int)((u64)(ww - 36) * used / info.mem_total) + 6, 6, 3, C_TXT2, 255);
    yy += 28;
    u64 up = info.uptime_ns / 1000000000ull;
    ustrcpy(b, "Procesos: ", 96); ustrcat(b, itoa_u(n, info.nproc), 96);
    ustrcat(b, "     Encendido: ", 96); ustrcat(b, itoa_u(n, up / 3600), 96); ustrcat(b, "h ", 96);
    ustrcat(b, itoa_u(n, up / 60 % 60), 96); ustrcat(b, "m ", 96); ustrcat(b, itoa_u(n, up % 60), 96); ustrcat(b, "s", 96);
    text(s, &F16, x + 18, yy, b, C_TXT2);
    yy += 34;
    { extern int ui_fps, ui_draw_us, ui_copy_us; char t[96];          // pantalla: ¿dónde se va el tiempo?
      text(s, &B16, x + 18, yy, "Pantalla", C_TXT);
      ustrcpy(t, itoa_u(n, (u64)ui_fps), 96); ustrcat(t, " fps · dibujar ", 96); ustrcat(t, itoa_u(n, (u64)(ui_draw_us / 1000)), 96); ustrcat(t, ".", 96);
      ustrcat(t, itoa_u(n, (u64)(ui_draw_us / 100 % 10)), 96); ustrcat(t, " ms · copiar ", 96); ustrcat(t, itoa_u(n, (u64)(ui_copy_us / 1000)), 96);
      ustrcat(t, ".", 96); ustrcat(t, itoa_u(n, (u64)(ui_copy_us / 100 % 10)), 96); ustrcat(t, " ms", 96);
      text(s, &F16, x + ww - 18 - text_w(&F16, t), yy, t, C_TXT3); }
    yy += 30;
    { struct bega_net_status st; char ip[64];                 // red: tarjeta y dirección
      text(s, &B16, x + 18, yy, "Red", C_TXT);
      if (bega_net_status(H_NET_, &st) < 0 || st.nic[0] == 'n') ustrcpy(ip, "Sin tarjeta compatible", 64);
      else {
          ustrcpy(ip, st.nic, 64); ustrcat(ip, !st.link ? " · sin cable" : !st.have_ip ? " · pidiendo IP..." : " · ", 64);
          if (st.link && st.have_ip) for (int k = 3; k >= 0; k--) { ustrcat(ip, itoa_u(n, st.ip >> (k * 8) & 255), 64); if (k) ustrcat(ip, ".", 64); }
      }
      text(s, &F16, x + ww - 18 - text_w(&F16, ip), yy, ip, C_TXT3); }
    yy += 34;
    text(s, &B16, x + 18, yy, "Dispositivos de entrada", C_TXT);       // lo que ha detectado Bega
    yy += 24;
    char line[160]; int li = 0;
    if (!info.devices[0]) text(s, &F16, x + 18, yy, "Ningún USB detectado (teclado PS/2 o virtio)", C_TXT3);
    for (int i = 0; info.devices[i] && yy < y + hh - 18; i++) {
        if (info.devices[i] == '\n' || li >= 158) { line[li] = 0; text(s, &F16, x + 18, yy, line, C_TXT2); yy += 20; li = 0; }
        else line[li++] = info.devices[i];
    }
}

// =================== Mei (ventana de chat) ===================
#define BM 24
struct mei { char msg[BM][200]; u8 who[BM]; int n; char in[120]; int inlen; };
static void bpush(struct mei *b, int who, const char *t) {
    if (b->n == BM) { for (int i = 1; i < BM; i++) { ustrcpy(b->msg[i - 1], b->msg[i], 200); b->who[i - 1] = b->who[i]; } b->n--; }
    ustrcpy(b->msg[b->n], t, 200); b->who[b->n++] = (u8)who;
}
static struct win *mei_win;
void mei_open(struct win *w) {
    mei_win = w;
    if (w->state) return;
    struct mei *b = w->state = ui_alloc(sizeof(struct mei));
    char hi[200] = "Hola, "; ustrcat(hi, info.user, 200);
    ustrcat(hi, ". Soy Mei. Pregúntame la hora o cuánta memoria queda, pídeme que abra apps, que te avise o que apunte algo.", 200);
    bpush(b, 0, hi);
}
void mei_say(const char *t) {
    struct mei *b = mei_win ? mei_win->state : 0;
    if (!b) return;
    bpush(b, 0, t);
    damage_win(mei_win);
}
void mei_ask_from_launcher(const char *q) {
    struct mei *b = mei_win ? mei_win->state : 0;
    if (!b) return;
    char out[200];
    bpush(b, 1, q);
    mei_answer(q, out, 200);
    bpush(b, 0, out);
    damage_win(mei_win);
}
// Texto con salto de línea automático; devuelve líneas usadas
static int wrap(Surf *s, int x, int y, int cols, const char *t, u32 c, int draw) {
    char line[80]; int li = 0, lines = 0, i = 0, last_space = -1, cp;
    int start = 0;
    while (1) {
        int prev = i;
        cp = utf8_next(t, &i);
        if (cp == ' ') last_space = prev;
        if (!cp || li >= cols) {
            int end = !cp ? i : (last_space > start ? last_space : prev);
            int k = 0; for (int j = start; j < end && k < 78; j++) line[k++] = t[j]; line[k] = 0;
            if (draw) text(s, &F16, x, y + lines * 18, line, c);
            lines++;
            if (!cp) break;
            start = end; while (t[start] == ' ') start++;
            i = start; li = 0; last_space = -1;
            continue;
        }
        li++;
    }
    return lines;
}
void mei_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mei *b = w->state;
    fill(s, x, y, ww, hh, C_PANEL);
    int cols = (ww - 120) / 7, by = y + hh - 64;
    for (int i = b->n - 1; i >= 0 && by > y; i--) {
        int lines = wrap(s, 0, 0, cols, b->msg[i], 0, 0);
        int bh = lines * 18 + 16, bw = 0;
        if (lines == 1) bw = text_w(&F16, b->msg[i]) + 28; else bw = cols * 7 + 28;
        by -= bh + 10;
        int bx = b->who[i] ? x + ww - 16 - bw : x + 16;
        if (b->who[i]) rrect(s, bx, by, bw, bh, 12, C_TXT, 255);
        else rrect(s, bx, by, bw, bh, 12, C_PANEL2, 255);
        wrap(s, bx + 14, by + 8, cols, b->msg[i], b->who[i] ? C_BG : C_TXT, 1);
    }
    rrect(s, x + 12, y + hh - 52, ww - 24, 40, 12, 0x19191B, 255);
    rrect_line(s, x + 12, y + hh - 52, ww - 24, 40, 12, 0xFFFFFF, 20);
    if (b->inlen) text(s, &F16, x + 28, y + hh - 41, b->in, C_TXT);
    else text(s, &F16, x + 28, y + hh - 41, "Escribe a Mei", C_TXT3);
    fill(s, x + 28 + text_w(&F16, b->in), y + hh - 41, 1, 18, C_TXT);
}
void mei_key(struct win *w, int cp, int code) {
    struct mei *b = w->state;
    if (code == K_ENTER && b->inlen) {
        char out[200];
        bpush(b, 1, b->in);
        mei_answer(b->in, out, 200);
        bpush(b, 0, out);
        b->inlen = 0; b->in[0] = 0;
    } else if (code == K_BACKSPACE) utf8_backspace(b->in, &b->inlen);
    else if (cp >= 32) utf8_put(b->in, &b->inlen, 118, cp);
    damage_win(w);
}

// =================== Acerca de ===================
void about_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    (void)w;
    char b[96], n[24];
    fill(s, x, y, ww, hh, C_PANEL);
    icon_ex(s, 0, x + ww / 2 - 36, y + 28, 72, 1);
    text_c(s, &B32, x + ww / 2, y + 116, "Bega", C_TXT);
    ustrcpy(b, "Versión ", 96); ustrcat(b, info.version, 96);
    text_c(s, &F16, x + ww / 2, y + 152, b, C_TXT2);
    text_c(s, &F16, x + ww / 2, y + 174, "Creado por Arnau", C_TXT);
    int yy = y + 214, lx = x + 40, rx = x + ww - 40;
    const char *lab[3] = { "Procesador", "Memoria", "Arranque" };
    for (int i = 0; i < 3; i++, yy += 30) {
        fill(s, lx, yy - 8, rx - lx, 1, C_LINE);
        text(s, &F16, lx, yy, lab[i], C_TXT3);
        if (i == 0) { ustrcpy(b, info.arch, 96); ustrcat(b, " · ", 96); ustrcat(b, itoa_u(n, info.ncpu), 96); ustrcat(b, " núcleos", 96); }
        else if (i == 1) { ustrcpy(b, itoa_u(n, info.mem_total >> 20), 96); ustrcat(b, " MiB", 96); }
        else { ustrcpy(b, itoa_u(n, info.boot_ns / 1000000), 96); ustrcat(b, " ms hasta la interfaz", 96); }
        text(s, &F16, rx - text_w(&F16, b), yy, b, C_TXT);
    }
    (void)hh;
}
