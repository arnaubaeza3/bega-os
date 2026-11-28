// Bega OS — Brisa, el asistente. Creado por Arnau.
//
// Brisa funciona en tu equipo, sin internet: nada de lo que le preguntas
// sale de aquí. Entiende frases en español buscando la INTENCIÓN (hora,
// memoria, abrir una app, una cuenta...) en el texto normalizado (sin
// mayúsculas ni tildes), y responde con datos reales del sistema.
#include "ui.h"

extern int cpu_pct[16];
static int pending_power = -1;                 // confirmación pendiente de apagar/reiniciar

// Normalizar: minúsculas, sin tildes ni signos
static void norm(const char *in, char *out, int max) {
    int i = 0, n = 0, cp;
    while ((cp = utf8_next(in, &i)) && n < max - 1) {
        if (cp >= 'A' && cp <= 'Z') cp += 32;
        if (cp >= 0xC0) {
            static const char map[] = "aaaaaaaceeeeiiiidnooooo/ouuuuyps" "aaaaaaaceeeeiiiidnooooo/ouuuuypy";
            cp = map[cp - 0xC0];
        }
        if ((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == ' ' || cp == '+' || cp == '-' ||
            cp == '*' || cp == '/' || cp == '(' || cp == ')' || cp == '%' || cp == 'x') out[n++] = (char)cp;
        else if (n && out[n - 1] != ' ') out[n++] = ' ';
    }
    out[n] = 0;
}
static int has(const char *s, const char *w) {
    for (int i = 0; s[i]; i++) {
        int j = 0;
        while (w[j] && s[i + j] == w[j]) j++;
        if (!w[j] && (i == 0 || s[i - 1] == ' ')) return 1;
    }
    return 0;
}

// ---- Calculadora: + - * / % y paréntesis (también "por", "entre", "mas", "menos") ----
int memcmp_s(const char *a, const char *b);
static const char *ep; static int eerr;
static i64 expr(void);
static void sp(void) { while (*ep == ' ') ep++; }
static i64 atom(void) {
    sp();
    if (*ep == '(') { ep++; i64 v = expr(); sp(); if (*ep == ')') ep++; else eerr = 1; return v; }
    if (*ep == '-') { ep++; return -atom(); }
    if (*ep < '0' || *ep > '9') { eerr = 1; return 0; }
    i64 v = 0; while (*ep >= '0' && *ep <= '9') v = v * 10 + (*ep++ - '0');
    return v;
}
static i64 term(void) {
    i64 v = atom();
    for (;;) {
        sp();
        char op = *ep;
        if (op == 'x') op = '*';
        if (op != '*' && op != '/' && op != '%') return v;
        ep++;
        i64 r = atom();
        if ((op == '/' || op == '%') && r == 0) { eerr = 2; return 0; }
        v = op == '*' ? v * r : op == '/' ? v / r : v % r;
    }
}
static i64 expr(void) {
    i64 v = term();
    for (;;) { sp(); if (*ep != '+' && *ep != '-') return v; char op = *ep++; i64 r = term(); v = op == '+' ? v + r : v - r; }
}
static int calc(const char *s, char *out, int max) {
    char e[128]; int n = 0;
    for (int i = 0; s[i] && n < 120; i++) {           // quedarse con la parte matemática
        if (!memcmp_s(s + i, "por ")) { e[n++] = '*'; i += 3; continue; }
        if (!memcmp_s(s + i, "entre ")) { e[n++] = '/'; i += 5; continue; }
        if (!memcmp_s(s + i, "mas ")) { e[n++] = '+'; i += 3; continue; }
        if (!memcmp_s(s + i, "menos ")) { e[n++] = '-'; i += 5; continue; }
        char c = s[i];
        if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '*' || c == '/' || c == '(' || c == ')' || c == '%' || c == ' ' ||
            (c == 'x' && n && e[n - 1] != ' ' ? 1 : (c == 'x' && n && i > 0 && s[i - 1] == ' ' && s[i + 1] == ' '))) e[n++] = c;
    }
    e[n] = 0;
    int digits = 0, ops = 0;
    for (int i = 0; e[i]; i++) { if (e[i] >= '0' && e[i] <= '9') digits = 1; if (e[i] == '+' || e[i] == '-' || e[i] == '*' || e[i] == '/' || e[i] == '%' || e[i] == 'x') ops = 1; }
    if (!digits || !ops) return 0;
    ep = e; eerr = 0;
    i64 v = expr();
    sp();
    if (eerr == 2) { ustrcpy(out, "No se puede dividir entre cero.", max); return 1; }
    if (eerr || *ep) return 0;
    char num[24];
    ustrcpy(out, "El resultado es ", max);
    if (v < 0) { ustrcat(out, "-", max); v = -v; }
    ustrcat(out, itoa_u(num, (u64)v), max); ustrcat(out, ".", max);
    return 1;
}
int memcmp_s(const char *a, const char *b) { while (*b) if (*a++ != *b++) return 1; return 0; }

int memcmp_s(const char *a, const char *b);
static int app_in(const char *q) {
    if (has(q, "monitor")) return APP_MONITOR;
    if (has(q, "terminal") || has(q, "consola")) return APP_TERMINAL;
    if (has(q, "acerca") || has(q, "informacion")) return APP_ABOUT;
    if (has(q, "brisa")) return APP_BRISA;
    return -1;
}

void brisa_answer(const char *question, char *out, int max) {
    char q[200], n[24];
    norm(question, q, 200);
    info_refresh();
    out[0] = 0;
    if (pending_power >= 0) {
        int p = pending_power; pending_power = -1;
        if (has(q, "si") || has(q, "vale") || has(q, "claro")) {
            ustrcpy(out, p ? "Reiniciando..." : "Apagando. Hasta pronto!", max);
            if (h_power >= 0) sc(SYS_POWER, h_power, p, 0);
            return;
        }
        ustrcpy(out, "Vale, no hago nada.", max); return;
    }
    if (calc(q, out, max)) return;
    if (has(q, "hola") || has(q, "buenas") || has(q, "hey") || has(q, "buenos")) {
        char t[16]; clock_str(t, 0);
        int h = (t[0] - '0') * 10 + (t[1] - '0');
        ustrcpy(out, t[0] == '-' ? "Hola, " : h < 13 ? "Buenos dias, " : h < 20 ? "Buenas tardes, " : "Buenas noches, ", max);
        ustrcat(out, info.user, max); ustrcat(out, ". En que te ayudo?", max); return;
    }
    if (has(q, "gracias")) { ustrcpy(out, "De nada! Aqui estoy para lo que necesites.", max); return; }
    if (has(q, "apaga") || has(q, "apagar") || has(q, "reinicia") || has(q, "reiniciar")) {
        pending_power = (has(q, "reinicia") || has(q, "reiniciar")) ? 1 : 0;
        ustrcpy(out, pending_power ? "Seguro que quieres reiniciar? Responde 'si'." : "Seguro que quieres apagar? Responde 'si'.", max);
        return;
    }
    if (has(q, "abre") || has(q, "abrir") || has(q, "lanza") || has(q, "ejecuta") || has(q, "muestra") || has(q, "ensena")) {
        int a = app_in(q);
        if (a >= 0) { win_open(a); ustrcpy(out, "Abriendo ", max); ustrcat(out, apps[a].name, max); ustrcat(out, ".", max); return; }
    }
    if (has(q, "cierra") || has(q, "cerrar")) {
        int a = app_in(q);
        if (a >= 0 && a != APP_BRISA) { win_close(a); ustrcpy(out, "Cerrado.", max); return; }
    }
    if (has(q, "hora")) { char t[16]; clock_str(t, 0); ustrcpy(out, "Son las ", max); ustrcat(out, t, max); ustrcat(out, ".", max); return; }
    if (has(q, "fecha") || has(q, "dia") || has(q, "hoy")) { char d[64]; date_str(d); ustrcpy(out, "Hoy es ", max); ustrcat(out, d, max); ustrcat(out, ".", max); return; }
    if (has(q, "memoria") || has(q, "ram")) {
        u64 used = (info.mem_total - info.mem_free) >> 20, tot = info.mem_total >> 20;
        ustrcpy(out, "Estas usando ", max); ustrcat(out, itoa_u(n, used), max); ustrcat(out, " MiB de ", max);
        ustrcat(out, itoa_u(n, tot), max); ustrcat(out, " MiB (", max); ustrcat(out, itoa_u(n, tot ? used * 100 / tot : 0), max);
        ustrcat(out, "%).", max); return;
    }
    if (has(q, "cpu") || has(q, "procesador") || has(q, "nucleos") || has(q, "nucleo") || has(q, "cores")) {
        int avg = 0; for (u32 i = 0; i < info.ncpu && i < 16; i++) avg += cpu_pct[i];
        avg /= info.ncpu ? (int)info.ncpu : 1;
        ustrcpy(out, "Tienes ", max); ustrcat(out, itoa_u(n, info.ncpu), max); ustrcat(out, " nucleos (", max);
        ustrcat(out, info.arch, max); ustrcat(out, ") y ahora mismo van al ", max); ustrcat(out, itoa_u(n, (u64)avg), max);
        ustrcat(out, "% de media.", max); return;
    }
    if (has(q, "encendido") || has(q, "uptime") || has(q, "cuanto tiempo") || has(q, "arranque")) {
        u64 s = info.uptime_ns / 1000000000ull;
        ustrcpy(out, "El sistema lleva encendido ", max); ustrcat(out, itoa_u(n, s / 60), max); ustrcat(out, " min y ", max);
        ustrcat(out, itoa_u(n, s % 60), max); ustrcat(out, " s. Llego a la pantalla de inicio en ", max);
        ustrcat(out, itoa_u(n, info.boot_ns / 1000000), max); ustrcat(out, " ms.", max); return;
    }
    if (has(q, "procesos") || has(q, "programas")) {
        ustrcpy(out, "Hay ", max); ustrcat(out, itoa_u(n, info.nproc), max); ustrcat(out, " procesos en marcha.", max); return;
    }
    if (has(q, "quien te") || has(q, "creador") || has(q, "creo") || has(q, "hizo") || has(q, "autor")) {
        ustrcpy(out, "Bega, y yo con el, lo creo Arnau: escrito desde cero, del arranque al escritorio.", max); return;
    }
    if (has(q, "quien eres") || has(q, "que eres") || has(q, "como te llamas") || has(q, "tu nombre")) {
        ustrcpy(out, "Soy Brisa, el asistente de Bega. Funciono en tu equipo, sin internet: lo que me preguntas no sale de aqui.", max); return;
    }
    if (has(q, "permisos") || has(q, "seguridad") || has(q, "seguro") || has(q, "capabilities")) {
        ustrcpy(out, "En Bega cada programa solo puede usar los objetos de los que tiene un permiso (handle). Pulsa 'llaves' en una ventana para verlos.", max); return;
    }
    if (has(q, "bega") || has(q, "sistema operativo")) {
        ustrcpy(out, "Bega es un sistema operativo propio: micronucleo con objetos y permisos, multinucleo, sin tick, para PC y ARM.", max); return;
    }
    if (has(q, "chiste")) {
        static int k;
        static const char *j[] = {
            "Hay 10 tipos de personas: las que entienden binario y las que no.",
            "Por que los programadores confunden Halloween y Navidad? Porque OCT 31 = DEC 25.",
            "Un kernel entra en un bar... y el bar entra en panico.",
        };
        ustrcpy(out, j[k++ % 3], max); return;
    }
    if (has(q, "ayuda") || has(q, "que puedes") || has(q, "que sabes")) {
        ustrcpy(out, "Puedo decirte la hora y la fecha, la memoria, la CPU y los procesos; abrir o cerrar apps; hacer cuentas (12*7); apagar o reiniciar.", max); return;
    }
    ustrcpy(out, "Aun no se responder a eso. Prueba: 'cuanta memoria queda?', 'abre el monitor' o 'cuanto es 12*7'.", max);
}
