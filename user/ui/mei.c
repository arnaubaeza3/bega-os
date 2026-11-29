// Bega OS — Mei, el asistente. Creado por Arnau.
//
// Mei funciona en tu equipo, sin internet: nada de lo que le preguntas
// sale de aquí. Entiende frases en español buscando la INTENCIÓN (hora,
// memoria, abrir una app, una cuenta...) en el texto normalizado (sin
// mayúsculas ni tildes), y responde con datos reales del sistema.
#include "ui.h"

extern int cpu_pct[16];
int memcmp_s(const char *a, const char *b);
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
// ¿a y b se diferencian como mucho en UNA letra (cambiada, sobrante o que falta)?
static int near1(const char *a, int la, const char *b, int lb) {
    if (la - lb > 1 || lb - la > 1) return 0;
    int i = 0, j = 0, e = 0;
    while (i < la && j < lb) {
        if (a[i] == b[j]) { i++; j++; continue; }
        if (++e > 1) return 0;
        if (la == lb && i + 1 < la && a[i] == b[j + 1] && a[i + 1] == b[j]) { i += 2; j += 2; continue; }  // letras cambiadas de orden
        if (la > lb) i++; else if (lb > la) j++; else { i++; j++; }
    }
    return e + (la - i) + (lb - j) <= 1;
}
// ¿Aparece la palabra w (al inicio de una palabra de s)? Las palabras largas
// también se aceptan con una errata: "memroia" -> "memoria".
static int has(const char *s, const char *w) {
    for (int i = 0; s[i]; i++) {
        int j = 0;
        while (w[j] && s[i + j] == w[j]) j++;
        if (!w[j] && (i == 0 || s[i - 1] == ' ')) return 1;
    }
    int lw = 0, space = 0;
    while (w[lw]) { if (w[lw] == ' ') space = 1; lw++; }
    if (lw < 5 || space) return 0;
    for (int i = 0; s[i];) {
        while (s[i] == ' ') i++;
        int st = i; while (s[i] && s[i] != ' ') i++;
        if (i > st && near1(s + st, i - st, w, lw)) return 1;
    }
    return 0;
}

// ---- Avisos (temporizadores) y notas ----
#define NT 8
static struct { u64 due; char label[64]; } timers[NT];
#define NN 12
static char notes[NN][96]; static int nnotes;
static char last_answer[200];

static u64 now_ns(void) { info_refresh(); return info.uptime_ns; }
// Busca "N segundos|minutos|horas" (también "N min", "N s", "media hora", "un minuto")
static int parse_delay(const char *q, u64 *secs, const char **after) {
    for (int i = 0; q[i]; i++) {
        u64 n = 0; int k = i, num = 0;
        if (!memcmp_s(q + i, "media hora")) { *secs = 1800; *after = q + i + 10; return 1; }
        if ((i == 0 || q[i - 1] == ' ') && (!memcmp_s(q + i, "un ") || !memcmp_s(q + i, "una "))) { n = 1; k = i + (q[i + 2] == ' ' ? 3 : 4); num = 1; }
        else while (q[k] >= '0' && q[k] <= '9') { n = n * 10 + (q[k++] - '0'); num = 1; }
        if (!num || (i && q[i - 1] >= '0' && q[i - 1] <= '9')) continue;
        while (q[k] == ' ') k++;
        u64 mul = 0; int len = 0;
        if (!memcmp_s(q + k, "segundo")) { mul = 1; len = 7; }
        else if (!memcmp_s(q + k, "seg")) { mul = 1; len = 3; }
        else if (!memcmp_s(q + k, "minuto")) { mul = 60; len = 6; }
        else if (!memcmp_s(q + k, "min")) { mul = 60; len = 3; }
        else if (!memcmp_s(q + k, "hora")) { mul = 3600; len = 4; }
        else if (q[k] == 's' && (q[k + 1] == ' ' || !q[k + 1])) { mul = 1; len = 1; }
        if (!mul || n == 0 || n > 100000) continue;
        k += len; while (q[k] && q[k] != ' ') k++;
        *secs = n * mul; *after = q + k; return 1;
    }
    return 0;
}
static void fmt_dur(char *out, int max, u64 s) {
    char n[24]; out[0] = 0;
    if (s >= 3600) { ustrcat(out, itoa_u(n, s / 3600), max); ustrcat(out, " h ", max); s %= 3600; }
    if (s >= 60) { ustrcat(out, itoa_u(n, s / 60), max); ustrcat(out, " min ", max); s %= 60; }
    if (s || !out[0]) { ustrcat(out, itoa_u(n, s), max); ustrcat(out, " s", max); }
    int l = ustrlen(out); while (l && out[l - 1] == ' ') out[--l] = 0;
}
// El escritorio pregunta cada segundo: ¿ha vencido algún aviso?
void mei_tick(void) {
    u64 t = now_ns();
    for (int i = 0; i < NT; i++)
        if (timers[i].due && t >= timers[i].due) {
            timers[i].due = 0;
            char m[120] = "Aviso: "; ustrcat(m, timers[i].label, 120);
            notify("Mei", timers[i].label);
            mei_say(m);
        }
}
// Para el widget del escritorio: el aviso más próximo ("pizza - 4 min 10 s")
int mei_next(char *out, int max) {
    u64 t = now_ns(), best = 0; int bi = -1;
    for (int i = 0; i < NT; i++) if (timers[i].due && (bi < 0 || timers[i].due < best)) { best = timers[i].due; bi = i; }
    if (bi < 0) {
        if (!nnotes) return 0;
        ustrcpy(out, "Nota: ", max); ustrcat(out, notes[nnotes - 1], max); return 1;
    }
    char d[40]; fmt_dur(d, 40, best > t ? (best - t + 999999999) / 1000000000 : 0);
    ustrcpy(out, timers[bi].label, max); ustrcat(out, " - en ", max); ustrcat(out, d, max);
    return 2;
}
// Para el widget «Mei»: elemento i de la lista (primero avisos, luego notas).
// Devuelve 1 aviso (con *left en segundos), 2 nota, 0 fin.
int mei_item(int i, char *out, int max, u64 *left) {
    u64 t = now_ns();
    for (int k = 0; k < NT; k++) if (timers[k].due) {
        if (i-- == 0) { ustrcpy(out, timers[k].label, max); *left = timers[k].due > t ? (timers[k].due - t + 999999999) / 1000000000 : 0; return 1; }
    }
    for (int k = nnotes - 1; k >= 0; k--) if (i-- == 0) { ustrcpy(out, notes[k], max); return 2; }
    return 0;
}
static const char *skipw(const char *a) {
    while (*a == ' ') a++;
    static const char *fill_w[] = { "para ", "que ", "de ", "y ", 0 };
    for (int r = 0; r < 3; r++) for (int i = 0; fill_w[i]; i++)
        if (!memcmp_s(a, fill_w[i])) { a += ustrlen(fill_w[i]); while (*a == ' ') a++; }
    return a;
}
static int timers_and_notes(const char *q, char *out, int max) {
    u64 secs; const char *after;
    if ((has(q, "avisa") || has(q, "temporizador") || has(q, "alarma") || has(q, "recuerdame en") || has(q, "cuenta atras")) &&
        parse_delay(q, &secs, &after)) {
        int i = 0; while (i < NT && timers[i].due) i++;
        if (i == NT) { ustrcpy(out, "Ya tengo 8 avisos en marcha; espera a que acabe alguno.", max); return 1; }
        const char *l = skipw(after);
        ustrcpy(timers[i].label, *l ? l : "Tiempo cumplido", 64);
        if (*l) timers[i].label[0] = timers[i].label[0] >= 'a' && timers[i].label[0] <= 'z' ? timers[i].label[0] - 32 : timers[i].label[0];
        timers[i].due = now_ns() + secs * 1000000000ull;
        char d[40]; fmt_dur(d, 40, secs);
        ustrcpy(out, "Hecho. Te aviso en ", max); ustrcat(out, d, max);
        if (*l) { ustrcat(out, ": ", max); ustrcat(out, timers[i].label, max); }
        ustrcat(out, ".", max);
        return 1;
    }
    if ((has(q, "cancela") || has(q, "quita") || has(q, "borra")) && (has(q, "aviso") || has(q, "temporizador") || has(q, "alarma"))) {
        int n = 0; for (int i = 0; i < NT; i++) if (timers[i].due) { timers[i].due = 0; n++; }
        ustrcpy(out, n ? "Avisos cancelados." : "No había ningún aviso en marcha.", max); return 1;
    }
    if (has(q, "que avisos") || has(q, "mis avisos") || has(q, "cuanto falta")) {
        char b[96];
        if (mei_next(b, 96) == 2) { ustrcpy(out, "El próximo: ", max); ustrcat(out, b, max); ustrcat(out, ".", max); }
        else ustrcpy(out, "No tienes avisos en marcha. Prueba: «avísame en 10 minutos de sacar la pizza».", max);
        return 1;
    }
    if ((has(q, "borra") || has(q, "olvida")) && (has(q, "notas") || has(q, "nota"))) {
        nnotes = 0; ustrcpy(out, "Notas borradas.", max); return 1;
    }
    if (has(q, "que tengo hoy") || has(q, "mi agenda") || has(q, "tengo algo hoy") || has(q, "citas de hoy")) { cal_today(out, max); return 1; }
    if (has(q, "mis notas") || has(q, "que te pedi") || has(q, "que tengo apuntado") || has(q, "lee las notas") || has(q, "que recuerdas")) {
        if (!nnotes) { ustrcpy(out, "No tengo ninguna nota. Dime «apunta comprar pan».", max); return 1; }
        ustrcpy(out, "Tus notas: ", max);
        for (int i = 0; i < nnotes; i++) { if (i) ustrcat(out, "; ", max); ustrcat(out, notes[i], max); }
        ustrcat(out, ".", max); return 1;
    }
    const char *n = 0;
    static const char *keys[] = { "recuerdame que ", "recuerda que ", "apunta que ", "apunta ", "anota que ", "anota ", "recuerdame ", 0 };
    for (int k = 0; keys[k] && !n; k++)
        for (int i = 0; q[i]; i++) if ((i == 0 || q[i - 1] == ' ') && !memcmp_s(q + i, keys[k])) { n = q + i + ustrlen(keys[k]); break; }
    if (n && *n) {
        if (nnotes == NN) { for (int i = 1; i < NN; i++) ustrcpy(notes[i - 1], notes[i], 96); nnotes--; }
        ustrcpy(notes[nnotes++], n, 96);
        ustrcpy(out, "Apuntado: ", max); ustrcat(out, n, max); ustrcat(out, ". Pregúntame «mis notas» cuando quieras.", max);
        return 1;
    }
    return 0;
}

// ---- Calculadora: + - * / % y paréntesis (también "por", "entre", "mas", "menos") ----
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
    if (has(q, "navegador") || has(q, "web") || has(q, "internet")) return APP_WEB;
    if (has(q, "terminal") || has(q, "consola")) return APP_TERMINAL;
    if (has(q, "acerca") || has(q, "informacion")) return APP_ABOUT;
    if (has(q, "mei")) return APP_MEI;
    return -1;
}

static void answer(const char *question, char *out, int max) {
    char q[200], n[24];
    norm(question, q, 200);
    info_refresh();
    out[0] = 0;
    if (pending_power >= 0) {
        int p = pending_power; pending_power = -1;
        if (has(q, "si") || has(q, "vale") || has(q, "claro")) {
            ustrcpy(out, p ? "Reiniciando..." : "Apagando. ¡Hasta pronto!", max);
            if (h_power >= 0) sc(SYS_POWER, h_power, p, 0);
            return;
        }
        ustrcpy(out, "Vale, no hago nada.", max); return;
    }
    if (has(q, "repite") || has(q, "otra vez") || has(q, "que has dicho")) {
        ustrcpy(out, last_answer[0] ? last_answer : "Aún no te he dicho nada.", max); return;
    }
    if (timers_and_notes(q, out, max)) return;
    if (calc(q, out, max)) return;
    if (has(q, "hola") || has(q, "buenas") || has(q, "hey") || has(q, "buenos")) {
        char t[16]; clock_str(t, 0);
        int h = (t[0] - '0') * 10 + (t[1] - '0');
        ustrcpy(out, t[0] == '-' ? "Hola, " : h < 13 ? "Buenos días, " : h < 20 ? "Buenas tardes, " : "Buenas noches, ", max);
        ustrcat(out, info.user, max); ustrcat(out, ". ¿En qué te ayudo?", max); return;
    }
    if (has(q, "gracias")) { ustrcpy(out, "De nada. Aquí estoy para lo que necesites.", max); return; }
    if (has(q, "apaga") || has(q, "apagar") || has(q, "reinicia") || has(q, "reiniciar")) {
        pending_power = (has(q, "reinicia") || has(q, "reiniciar")) ? 1 : 0;
        ustrcpy(out, pending_power ? "¿Seguro que quieres reiniciar? Responde «sí»." : "¿Seguro que quieres apagar? Responde «sí».", max);
        return;
    }
    if (has(q, "abre") || has(q, "abrir") || has(q, "lanza") || has(q, "ejecuta") || has(q, "muestra") || has(q, "ensena")) {
        int a = app_in(q);
        if (a >= 0) { win_open(a); ustrcpy(out, "Abriendo ", max); ustrcat(out, apps[a].name, max); ustrcat(out, ".", max); return; }
    }
    if (has(q, "cierra") || has(q, "cerrar")) {
        int a = app_in(q);
        if (a >= 0 && a != APP_MEI) { win_close(a); ustrcpy(out, "Cerrado.", max); return; }
    }
    if (has(q, "hora")) { char t[16]; clock_str(t, 0); ustrcpy(out, "Son las ", max); ustrcat(out, t, max); ustrcat(out, ".", max); return; }
    if (has(q, "fecha") || has(q, "dia") || has(q, "hoy")) { char d[64]; date_str(d); ustrcpy(out, "Hoy es ", max); ustrcat(out, d, max); ustrcat(out, ".", max); return; }
    if (has(q, "memoria") || has(q, "ram")) {
        u64 used = (info.mem_total - info.mem_free) >> 20, tot = info.mem_total >> 20;
        ustrcpy(out, "Estás usando ", max); ustrcat(out, itoa_u(n, used), max); ustrcat(out, " MiB de ", max);
        ustrcat(out, itoa_u(n, tot), max); ustrcat(out, " MiB (", max); ustrcat(out, itoa_u(n, tot ? used * 100 / tot : 0), max);
        ustrcat(out, "%).", max); return;
    }
    if (has(q, "cpu") || has(q, "procesador") || has(q, "nucleos") || has(q, "nucleo") || has(q, "cores")) {
        int avg = 0; for (u32 i = 0; i < info.ncpu && i < 16; i++) avg += cpu_pct[i];
        avg /= info.ncpu ? (int)info.ncpu : 1;
        ustrcpy(out, "Tienes ", max); ustrcat(out, itoa_u(n, info.ncpu), max); ustrcat(out, " núcleos (", max);
        ustrcat(out, info.arch, max); ustrcat(out, ") y ahora mismo van al ", max); ustrcat(out, itoa_u(n, (u64)avg), max);
        ustrcat(out, "% de media.", max); return;
    }
    if (has(q, "encendido") || has(q, "uptime") || has(q, "cuanto tiempo") || has(q, "arranque")) {
        u64 s = info.uptime_ns / 1000000000ull;
        ustrcpy(out, "El sistema lleva encendido ", max); ustrcat(out, itoa_u(n, s / 60), max); ustrcat(out, " min y ", max);
        ustrcat(out, itoa_u(n, s % 60), max); ustrcat(out, " s. Llegó a la pantalla de inicio en ", max);
        ustrcat(out, itoa_u(n, info.boot_ns / 1000000), max); ustrcat(out, " ms.", max); return;
    }
    if (has(q, "procesos") || has(q, "programas")) {
        ustrcpy(out, "Hay ", max); ustrcat(out, itoa_u(n, info.nproc), max); ustrcat(out, " procesos en marcha.", max); return;
    }
    if (has(q, "quien te") || has(q, "creador") || has(q, "creo") || has(q, "hizo") || has(q, "autor")) {
        ustrcpy(out, "Bega, y yo con él, lo creó Arnau: escrito desde cero, del arranque al escritorio.", max); return;
    }
    if (has(q, "quien eres") || has(q, "que eres") || has(q, "como te llamas") || has(q, "tu nombre")) {
        ustrcpy(out, "Soy Mei, el asistente de Bega. Funciono en tu equipo, sin internet: lo que me preguntas no sale de aquí.", max); return;
    }
    if (has(q, "permisos") || has(q, "seguridad") || has(q, "seguro") || has(q, "capabilities")) {
        ustrcpy(out, "En Bega cada programa solo puede usar los objetos de los que tiene un permiso (handle). Pulsa «permisos» en una ventana para verlos.", max); return;
    }
    if (has(q, "bega") || has(q, "sistema operativo")) {
        ustrcpy(out, "Bega es un sistema operativo propio: micronúcleo con objetos y permisos, multinúcleo y sin tick, para PC y ARM.", max); return;
    }
    if (has(q, "chiste")) {
        static int k;
        static const char *j[] = {
            "Hay 10 tipos de personas: las que entienden binario y las que no.",
            "¿Por qué los programadores confunden Halloween y Navidad? Porque OCT 31 = DEC 25.",
            "Un kernel entra en un bar... y el bar entra en pánico.",
        };
        ustrcpy(out, j[k++ % 3], max); return;
    }
    if (has(q, "ayuda") || has(q, "que puedes") || has(q, "que sabes")) {
        ustrcpy(out, "Puedo decirte la hora, la fecha, la memoria y la CPU; abrir o cerrar apps; hacer cuentas (12 por 7); avisarte («avísame en 5 minutos de...»); apuntar notas («apunta...»); y apagar o reiniciar.", max); return;
    }
    ustrcpy(out, "Aún no sé responder a eso. Prueba: «¿cuánta memoria queda?», «avísame en 5 minutos», «apunta comprar pan» o «¿qué sabes hacer?».", max);
}

void mei_answer(const char *question, char *out, int max) {
    answer(question, out, max);
    ustrcpy(last_answer, out, 200);
}
