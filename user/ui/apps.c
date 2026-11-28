// Bega OS — apps del escritorio: Terminal, Monitor, Mei y Acerca de.
// Creado por Arnau.
#include "ui.h"

extern int cpu_pct[16];

const struct app apps[APP_COUNT] = {
    [APP_TERMINAL] = { "Terminal", "Leer el estado del sistema\nApagar o reiniciar (si se lo pides)\nEscribir solo en su ventana",
                       640, 400, term_open, term_draw, term_key, 0 },
    [APP_MONITOR]  = { "Monitor", "Leer el estado del sistema\n(solo lectura: no puede cambiar nada)",
                       560, 380, mon_open, mon_draw, 0, mon_tick },
    [APP_MEI]    = { "Mei", "Leer el estado del sistema\nAbrir y cerrar apps\nSin red: todo se queda en tu equipo",
                       480, 480, mei_open, mei_draw, mei_key, 0 },
    [APP_ABOUT]    = { "Acerca de Bega", "Leer la versión y el hardware",
                       420, 400, 0, about_draw, 0, 0 },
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
    fill(s, x, y, ww, hh, 0x0D1020);
    int rows = (hh - 16) / 18, first = t->n + 1 > rows ? t->n + 1 - rows : 0, yy = y + 8;
    for (int i = first; i < t->n; i++, yy += 18) text(s, &F16, x + 12, yy, t->lines[i], 0xD7DCF5);
    char pr[64] = ""; ustrcat(pr, info.user, 64); ustrcat(pr, "@bega", 64);
    int px = x + 12 + text(s, &B16, x + 12, yy, pr, 0x8B7CF6);
    px += text(s, &B16, px, yy, " > ", 0x22D3EE);
    px += text(s, &F16, px, yy, t->in, 0xFFFFFF);
    fill(s, px + 1, yy + 1, 8, 15, 0x22D3EE);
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
            ustrcat(b, " - ", 128); ustrcat(b, itoa_u(n, info.ncpu), 128); ustrcat(b, " nucleos - creado por Arnau", 128);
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
        char line[TC + 64] = ""; ustrcat(line, info.user, 64); ustrcat(line, "@bega > ", 64); ustrcat(line, t->in, TC + 64);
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
    fill(s, x, y, ww, hh, 0x141827);
    int yy = y + 14;
    text(s, &B16, x + 18, yy, "Procesador", 0xFFFFFF);
    ustrcpy(b, itoa_u(n, info.ncpu), 96); ustrcat(b, " núcleos", 96);
    text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, 0x94A3B8);
    yy += 28;
    for (u32 i = 0; i < info.ncpu && i < 8; i++, yy += 24) {
        ustrcpy(b, "Núcleo ", 96); ustrcat(b, itoa_u(n, i), 96);
        text(s, &F16, x + 18, yy, b, 0xC7D2FE);
        int bw = ww - 190;
        rrect(s, x + 110, yy + 3, bw, 10, 5, 0xFFFFFF, 25);
        int f = bw * cpu_pct[i] / 100;
        if (f > 0) hgrad_rr(s, x + 110, yy + 3, f < 10 ? 10 : f, 10, 5, 0x22D3EE, mix(0x22D3EE, 0xF472B6, cpu_pct[i] * 255 / 100));
        ustrcpy(b, itoa_u(n, (u64)cpu_pct[i]), 96); ustrcat(b, "%", 96);
        text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, 0xFFFFFF);
    }
    yy += 8;
    int gh = 90, gw = ww - 36;                                 // historia (últimos 60 s)
    rrect(s, x + 18, yy, gw, gh, 10, 0x000000, 70);
    for (int i = 0; i < m->nh; i++) {
        int bx = x + 18 + 4 + i * (gw - 8) / HIST, bh = 2 + (gh - 30) * m->hist[i] / 100;
        if (bh > 0) fill(s, bx, yy + gh - 4 - bh, (gw - 8) / HIST - 1, bh, mix(0x8B7CF6, 0x22D3EE, i * 255 / HIST));
    }
    text(s, &F16, x + 26, yy + 6, "Uso medio - últimos 60 s", 0x94A3B8);
    yy += gh + 16;
    text(s, &B16, x + 18, yy, "Memoria", 0xFFFFFF);
    u64 used = info.mem_total - info.mem_free;
    ustrcpy(b, itoa_u(n, used >> 20), 96); ustrcat(b, " / ", 96); ustrcat(b, itoa_u(n, info.mem_total >> 20), 96); ustrcat(b, " MiB", 96);
    text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, 0x94A3B8);
    yy += 24;
    rrect(s, x + 18, yy, ww - 36, 12, 6, 0xFFFFFF, 25);
    if (info.mem_total) hgrad_rr(s, x + 18, yy, (int)((u64)(ww - 36) * used / info.mem_total) + 12, 12, 6, 0x8B7CF6, 0xF472B6);
    yy += 28;
    u64 up = info.uptime_ns / 1000000000ull;
    ustrcpy(b, "Procesos: ", 96); ustrcat(b, itoa_u(n, info.nproc), 96);
    ustrcat(b, "     Encendido: ", 96); ustrcat(b, itoa_u(n, up / 3600), 96); ustrcat(b, "h ", 96);
    ustrcat(b, itoa_u(n, up / 60 % 60), 96); ustrcat(b, "m ", 96); ustrcat(b, itoa_u(n, up % 60), 96); ustrcat(b, "s", 96);
    text(s, &F16, x + 18, yy, b, 0xC7D2FE);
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
    ustrcat(hi, ". Soy Mei. Preguntame por la hora, la memoria, la CPU, o pideme que abra apps. Tambien hago cuentas.", 200);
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
    fill(s, x, y, ww, hh, 0x121526);
    int cols = (ww - 120) / 8, by = y + hh - 64;
    for (int i = b->n - 1; i >= 0 && by > y; i--) {
        int lines = wrap(s, 0, 0, cols, b->msg[i], 0, 0);
        int bh = lines * 18 + 16, bw = 0;
        if (lines == 1) bw = text_w(&F16, b->msg[i]) + 24; else bw = cols * 8 + 24;
        by -= bh + 10;
        int bx = b->who[i] ? x + ww - 16 - bw : x + 16;
        if (b->who[i]) hgrad_rr(s, bx, by, bw, bh, 14, 0x7C6CF6, 0x6366F1);
        else { rrect(s, bx, by, bw, bh, 14, 0xFFFFFF, 22); rrect_line(s, bx, by, bw, bh, 14, 0xFFFFFF, 30); }
        wrap(s, bx + 12, by + 8, cols, b->msg[i], 0xFFFFFF, 1);
    }
    rrect(s, x + 12, y + hh - 52, ww - 24, 40, 20, 0x000000, 90);
    rrect_line(s, x + 12, y + hh - 52, ww - 24, 40, 20, 0xA78BFA, 90);
    if (b->inlen) text(s, &F16, x + 28, y + hh - 40, b->in, 0xFFFFFF);
    else text(s, &F16, x + 28, y + hh - 40, "Pregunta algo a Mei...", 0x7C83A8);
    fill(s, x + 29 + text_w(&F16, b->in), y + hh - 41, 2, 18, 0xA78BFA);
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
    (void)w; (void)hh;
    char b[96], n[24];
    vgrad(s, x, y, ww, hh, 0x1A1F38, 0x111427);
    icon(s, 0, x + ww / 2 - 40, y + 24, 80);
    text_c(s, &B32, x + ww / 2, y + 116, "Bega OS", 0xFFFFFF);
    ustrcpy(b, "Versión ", 96); ustrcat(b, info.version, 96);
    text_c(s, &F16, x + ww / 2, y + 152, b, 0xA5B4FC);
    text_c(s, &B16, x + ww / 2, y + 178, "Creado por Arnau", 0xF5F3FF);
    int yy = y + 214;
    ustrcpy(b, "Arquitectura: ", 96); ustrcat(b, info.arch, 96); text_c(s, &F16, x + ww / 2, yy, b, 0xC7D2FE); yy += 22;
    ustrcpy(b, itoa_u(n, info.ncpu), 96); ustrcat(b, " núcleos  -  ", 96); ustrcat(b, itoa_u(n, info.mem_total >> 20), 96); ustrcat(b, " MiB", 96);
    text_c(s, &F16, x + ww / 2, yy, b, 0xC7D2FE); yy += 22;
    ustrcpy(b, "Arranque hasta la interfaz: ", 96); ustrcat(b, itoa_u(n, info.boot_ns / 1000000), 96); ustrcat(b, " ms", 96);
    text_c(s, &F16, x + ww / 2, yy, b, 0xC7D2FE); yy += 30;
    text_c(s, &F16, x + ww / 2, yy, "Micronúcleo con objetos y permisos", 0x94A3B8); yy += 20;
    text_c(s, &F16, x + ww / 2, yy, "Multinúcleo, sin tick, escrito desde cero", 0x94A3B8);
}
