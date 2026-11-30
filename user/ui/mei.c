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
        if (cp > 0xFF) cp = ' ';
        else if (cp >= 0xC0) {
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
static char notes[NN][96]; static int nnotes, notes_loaded;
#include "fs.h"
static void notes_save(void) {                      // las notas se guardan en ~/.mei-notas
    static char b[NN * 98]; int o = 0;
    for (int i = 0; i < nnotes; i++) { for (int k = 0; notes[i][k] && o < (int)sizeof b - 2; k++) b[o++] = notes[i][k]; b[o++] = '\n'; }
    int h = fs_home(), e; int f = fs_lookup(h, ".mei-notas"); if (f < 0) f = fs_create(h, ".mei-notas", 0, &e);
    if (f >= 0) { fs_write(f, b, o, 0); fs_mark_dirty(); }
}
static void notes_load(void) {
    if (notes_loaded) return; notes_loaded = 1;
    int f = fs_lookup(fs_home(), ".mei-notas"); struct fnode *n = f >= 0 ? fs_node(f) : 0; if (!n || !n->data) return;
    for (int i = 0; i < n->size && nnotes < NN;) { int k = 0; while (i < n->size && n->data[i] != '\n') { if (k < 95) notes[nnotes][k++] = n->data[i]; i++; } i++; notes[nnotes][k] = 0; if (k) nnotes++; }
}
static char last_answer[320];

static u64 now_ns(void) { info_refresh(); return info.uptime_ns; }
// Busca "N segundos|minutos|horas" (también "N min", "N s", "media hora", "un minuto")
static int parse_delay(const char *q, u64 *secs, const char **after) {
    for (int i = 0; q[i]; i++) if ((i == 0 || q[i - 1] == ' ') && (!memcmp_s(q + i, "a las ") || !memcmp_s(q + i, "a la ")) ) {   // «a las 18 30», «a la 1»
        int k = i + (q[i + 4] == ' ' ? 5 : 6), h = 0, m = 0, d = 0;
        while (q[k] >= '0' && q[k] <= '9') { h = h * 10 + q[k++] - '0'; d = 1; }
        if (!d || h > 23) continue;
        if (q[k] == ' ' && q[k + 1] >= '0' && q[k + 1] <= '9' && q[k + 2] >= '0' && q[k + 2] <= '9' && (q[k + 3] == ' ' || !q[k + 3])) { m = (q[k + 1] - '0') * 10 + q[k + 2] - '0'; k += 3; }
        while (q[k] == ' ') k++;
        if (!memcmp_s(q + k, "y media")) { m = 30; k += 7; } else if (!memcmp_s(q + k, "y cuarto")) { m = 15; k += 8; }
        while (q[k] == ' ') k++;
        if (!memcmp_s(q + k, "de la tarde") || !memcmp_s(q + k, "de la noche")) { if (h < 12) h += 12; k += 11; }
        else if (!memcmp_s(q + k, "de la manana")) k += 12;
        char t[16]; clock_str(t, 1); if (t[0] < '0' || t[0] > '9') return 0;      // sin hora real no se puede
        int now = ((t[0] - '0') * 10 + t[1] - '0') * 3600 + ((t[3] - '0') * 10 + t[4] - '0') * 60 + (t[6] - '0') * 10 + t[7] - '0';
        int want = h * 3600 + m * 60; if (want <= now) want += 86400;
        *secs = (u64)(want - now); *after = q + k; return 1;
    }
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
int mei_cancel(int i) {                                         // quita el aviso número i (en el orden de mei_item)
    for (int k = 0; k < NT; k++) if (timers[k].due) { if (i-- == 0) { timers[k].due = 0; return 1; } }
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
    if ((has(q, "avisa") || has(q, "temporizador") || has(q, "alarma") || has(q, "recuerdame en") || has(q, "recuerdame a las") || has(q, "recuerdame a la") || has(q, "cuenta atras")) &&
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
        nnotes = 0; notes_save(); ustrcpy(out, "Notas borradas.", max); return 1;
    }
    if (has(q, "que tengo manana") || has(q, "tengo algo manana") || has(q, "citas de manana") || has(q, "agenda de manana")) { extern int cal_day(int, char *, int); cal_day(1, out, max); return 1; }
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
        ustrcpy(notes[nnotes++], n, 96); notes_save();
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
    if (has(q, "archivos") || has(q, "carpeta") || has(q, "ficheros")) return APP_FILES;
    if (has(q, "ajustes") || has(q, "configuracion") || has(q, "preferencias")) return APP_SETTINGS;
    if (has(q, "calculadora")) return APP_CALC;
    if (has(q, "reloj") || has(q, "cronometro")) return APP_CLOCK;
    if (has(q, "editor") || has(q, "codigo")) return APP_EDITOR;
    if (has(q, "musica") || has(q, "reproductor")) return APP_MUSIC;
    if (has(q, "agenda") || has(q, "calendario")) return APP_CALENDAR;
    if (has(q, "tienda")) return APP_STORE;
    if (has(q, "serpiente") && app_installed(APP_SNAKE)) return APP_SNAKE;
    if (has(q, "2048") && app_installed(APP_2048)) return APP_2048;
    if (has(q, "buscaminas") && app_installed(APP_MINES)) return APP_MINES;
    if (has(q, "bloques") && app_installed(APP_BLOCKS)) return APP_BLOCKS;
    if (has(q, "solitario") && app_installed(APP_SOLITAIRE)) return APP_SOLITAIRE;
    if (has(q, "fotos") || has(q, "galeria") || has(q, "imagenes")) return APP_PHOTOS;
    if (has(q, "app de notas") || has(q, "abre notas") || has(q, "abre las notas")) return APP_NOTES;
    if (has(q, "acerca") || has(q, "informacion")) return APP_ABOUT;
    if (has(q, "mei")) return APP_MEI;
    return -1;
}
// ---- Mei 2: manda sobre el sistema (volumen, tema, música, web, agenda, capturas) ----
int ui_mei_ctl(int what, int v);
void ui_set_theme(int theme, int acc); void ui_set_theme_fade(int, int); extern int ui_theme, ui_accent;
int music_cmd(int c);
void web_goto(const char *u);
int cal_add(int day_off, int hh, int mm, const char *t);
static const char *after_word(const char *q, const char *w) {
    for (int i = 0; q[i]; i++) if ((i == 0 || q[i - 1] == ' ') && !memcmp_s(q + i, w)) { const char *r = q + i + ustrlen(w); while (*r == ' ') r++; return r; }
    return 0;
}
static int first_num(const char *q) { for (int i = 0; q[i]; i++) if (q[i] >= '0' && q[i] <= '9') { int v = 0; while (q[i] >= '0' && q[i] <= '9') v = v * 10 + q[i++] - '0'; return v; } return -1; }
static int actions(const char *q, char *out, int max) {
    char n[16];
    // tienda: «instala el buscaminas»
    const char *ins = after_word(q, "instala");
    if (ins) {
        for (int r = 0; r < 3; r++) { static const char *art[] = { "el ", "la ", "los ", "las ", "un ", "una ", "juego ", "de ", 0 };
            for (int k = 0; art[k]; k++) if (!memcmp_s(ins, art[k])) { ins += ustrlen(art[k]); break; } }
        int a = store_install_by_name(ins);
        if (a >= 0) { ustrcpy(out, "Instalado. Ya lo tienes en el dock: ", max); ustrcat(out, apps[a].name, max); ustrcat(out, ". Dime «abre ", max); ustrcat(out, apps[a].name, max); ustrcat(out, "» para abrirlo.", max); }   // sin abrirlo: puedes seguir hablando conmigo
        else { win_open(APP_STORE); ustrcpy(out, "Eso no está en la Tienda. Te la abro para que veas lo que hay.", max); }
        return 1;
    }
    // volumen
    if (has(q, "volumen") || has(q, "silencia") || has(q, "silencio") || (has(q, "sonido") && (has(q, "quita") || has(q, "activa")))) {
        int v;
        if (has(q, "silencia") || has(q, "silencio") || has(q, "quita")) { ui_mei_ctl(2, 1); ustrcpy(out, "Sonido silenciado.", max); return 1; }
        if ((v = first_num(q)) >= 0) v = ui_mei_ctl(0, v);
        else if (has(q, "sube") || has(q, "mas alto") || has(q, "aumenta")) v = ui_mei_ctl(1, 15);
        else if (has(q, "baja") || has(q, "mas bajo") || has(q, "reduce")) v = ui_mei_ctl(1, -15);
        else if (has(q, "activa")) { ui_mei_ctl(2, 0); ustrcpy(out, "Sonido activado.", max); return 1; }
        else { v = ui_mei_ctl(1, 0); ustrcpy(out, "El volumen está al ", max); ustrcat(out, itoa_u(n, (u64)v), max); ustrcat(out, " %.", max); return 1; }
        ustrcpy(out, "Volumen al ", max); ustrcat(out, itoa_u(n, (u64)v), max); ustrcat(out, " %.", max); return 1;
    }
    if (has(q, "no molestar")) {
        int off = has(q, "quita") || has(q, "desactiva") || has(q, "apaga");
        ui_mei_ctl(3, !off); ustrcpy(out, off ? "«No molestar» desactivado." : "«No molestar» activado: guardo los avisos sin interrumpirte.", max); return 1;
    }
    if (has(q, "bloquea") || has(q, "bloquear")) {
        int m = first_num(q); extern void ui_set_autolock(int);
        if (m > 0 && (has(q, "minutos") || has(q, "min"))) { ui_set_autolock(m); char n2[12]; ustrcpy(out, "Vale: se bloqueará tras ", max); ustrcat(out, itoa_u(n2, (u64)m), max); ustrcat(out, m == 1 ? " minuto sin usarla." : " minutos sin usarla.", max); return 1; }
        extern void ui_system(int); ui_system(0); ustrcpy(out, "Pantalla bloqueada.", max); return 1;
    }
    // resumen del día: fecha, tiempo, agenda, avisos y notas, todo junto
    if (has(q, "resumen") || has(q, "como viene el dia") || has(q, "que hay hoy") || has(q, "mi dia")) {
        extern int weather_info(char *, int); char d[64], w[200], a[200], nx[96], n2[12];
        date_str(d); ustrcpy(out, "Hoy es ", max); ustrcat(out, d, max); ustrcat(out, ". ", max);
        if (weather_info(w, 200)) { ustrcat(out, w, max); ustrcat(out, " ", max); }
        cal_today(a, 200); ustrcat(out, a, max); if (a[0] && a[ustrlen(a) - 1] != '.') ustrcat(out, ".", max); ustrcat(out, " ", max);
        if (mei_next(nx, 96) == 2) { ustrcat(out, "Próximo aviso: ", max); ustrcat(out, nx, max); ustrcat(out, ". ", max); }
        if (nnotes) { ustrcat(out, "Tienes ", max); ustrcat(out, itoa_u(n2, (u64)nnotes), max); ustrcat(out, nnotes == 1 ? " nota apuntada." : " notas apuntadas.", max); }
        return 1;
    }
    // el tiempo: «¿qué tiempo hace?», «¿hace frío?», «mi ciudad es Bilbao», «el tiempo en Bilbao»
    { extern int weather_info(char *, int); extern void weather_set_city(const char *); extern const char *weather_cond(void);
      const char *c = 0;
      if ((c = after_word(q, "mi ciudad es")) || (c = after_word(q, "vivo en")) || (c = after_word(q, "el tiempo en")) || (c = after_word(q, "que tiempo hace en"))) {
          if (*c) { char cc[64]; ustrcpy(cc, c, 64); if (cc[0] >= 'a' && cc[0] <= 'z') cc[0] -= 32; weather_set_city(cc);
              ustrcpy(out, "Hecho: miro el tiempo de ", max); ustrcat(out, cc, max); ustrcat(out, ". En unos segundos lo tienes en el widget (pregúntame «¿qué tiempo hace?»).", max); return 1; } }
      if (has(q, "que tiempo") || has(q, "tiempo hace") || has(q, "temperatura") || has(q, "hace frio") || has(q, "hace calor") || has(q, "llueve") || has(q, "llover") || has(q, "paraguas")) {
          char w[200]; int ok = weather_info(w, 200); ustrcpy(out, w, max);
          if (ok && (has(q, "llueve") || has(q, "llover") || has(q, "paraguas"))) { const char *cd = weather_cond(); int rain = 0;
              for (int i = 0; cd[i]; i++) if ((cd[i] | 32) == 'l' && (cd[i + 1] | 32) == 'l' && (cd[i + 2] | 32) == 'u') rain = 1;
              ustrcat(out, rain ? " Sí, coge paraguas." : " No parece que llueva.", max); }
          return 1; }
    }
    if (has(q, "luz nocturna") || has(q, "modo noche") || has(q, "luz calida")) {
        extern void ui_set_night(int); int off = has(q, "quita") || has(q, "desactiva") || has(q, "apaga"), aut = has(q, "automatica") || has(q, "auto");
        ui_set_night(off ? 0 : aut ? 2 : 1);
        ustrcpy(out, off ? "Luz nocturna desactivada." : aut ? "Luz nocturna automática: de 21:00 a 7:00." : "Luz nocturna activada: tonos más cálidos para tus ojos.", max); return 1;
    }
    if (has(q, "contraste") || has(q, "animaciones") || has(q, "cursor grande") || has(q, "raton grande") || has(q, "puntero grande")) {
        int off = has(q, "quita") || has(q, "desactiva") || has(q, "apaga") || has(q, "normal") || (has(q, "animaciones") && (has(q, "pon") || has(q, "activa") || has(q, "vuelve")) && !has(q, "sin") && !has(q, "quita"));
        int c = ui_contrast, m = ui_reduce_motion, k = ui_big_cursor;
        if (has(q, "contraste")) { c = !off; ustrcpy(out, off ? "Alto contraste quitado." : "Alto contraste activado.", max); }
        else if (has(q, "animaciones")) { m = has(q, "quita") || has(q, "sin") ? 1 : 0; ustrcpy(out, m ? "Animaciones quitadas: todo aparece al momento." : "Animaciones de vuelta.", max); }
        else { k = !off; ustrcpy(out, off ? "Cursor de tamaño normal." : "Cursor grande activado.", max); }
        ui_set_access(c, m, k); return 1;
    }
    if (has(q, "fondo") && (has(q, "dinamico") || has(q, "segun la hora") || has(q, "cielo"))) { extern void ui_set_wallpaper(int); ui_set_wallpaper(6); ustrcpy(out, "Fondo dinámico puesto: cambia de color con la hora del día.", max); return 1; }
    if (has(q, "novedades") || has(q, "que hay de nuevo") || has(q, "qué hay de nuevo") || has(q, "que hay nuevo")) { extern int welcome_mode; welcome_mode = 1; win_open(APP_WELCOME);
        ustrcpy(out, "Aquí tienes lo nuevo de Bega 2.0.", max); return 1; }
    if (has(q, "brillo")) { extern int ui_bright; void ui_set_bright(int); int v = -1;
        for (const char *c = q; *c; c++) if (*c >= '0' && *c <= '9') { v = 0; while (*c >= '0' && *c <= '9') v = v * 10 + (*c++ - '0'); break; }
        if (v < 0) v = has(q, "sube") || has(q, "mas") || has(q, "más") || has(q, "aumenta") ? ui_bright + 20 : has(q, "baja") || has(q, "menos") || has(q, "reduce") ? ui_bright - 20 : has(q, "maximo") || has(q, "máximo") ? 100 : -1;
        if (v >= 0) { ui_set_bright(v); char n[8]; ustrcpy(out, "Brillo al ", max); ustrcat(out, itoa_u(n, (u64)ui_bright), max); ustrcat(out, " %.", max); return 1; } }
    if ((has(q, "copia de seguridad") || has(q, "copia de mis archivos") || has(q, "haz una copia")) && !has(q, "restaura")) {
        if (!fs_backup_slots()) { ustrcpy(out, "Para hacer copias hace falta un disco en Bega.", max); return 1; }
        ustrcpy(out, fs_backup_make(-1) ? "No he podido hacer la copia." : "Copia de seguridad hecha. Las tienes en «Copias».", max); return 1; }
    if (has(q, "automatico") || has(q, "automático")) if (has(q, "modo") || has(q, "tema")) { void ui_set_theme_auto(int, int, int); extern int ui_dark_from, ui_dark_to;
        ui_set_theme_auto(1, ui_dark_from, ui_dark_to); ustrcpy(out, "Tema automático: oscuro de noche y claro de día.", max); return 1; }
    if (has(q, "modo oscuro") || has(q, "tema oscuro")) { void ui_set_theme_auto(int, int, int); extern int ui_dark_from, ui_dark_to; ui_set_theme_auto(0, ui_dark_from, ui_dark_to); ui_set_theme_fade(0, ui_accent); ustrcpy(out, "Tema oscuro puesto.", max); return 1; }
    if (0) { ui_set_theme(0, ui_accent); ustrcpy(out, "Tema oscuro puesto.", max); return 1; }
    if (has(q, "modo claro") || has(q, "tema claro")) { void ui_set_theme_auto(int, int, int); extern int ui_dark_from, ui_dark_to; ui_set_theme_auto(0, ui_dark_from, ui_dark_to); ui_set_theme_fade(1, ui_accent); ustrcpy(out, "Tema claro puesto.", max); return 1; }
    if ((has(q, "captura") || has(q, "pantallazo")) && (has(q, "zona") || has(q, "trozo") || has(q, "parte"))) { ui_mei_ctl(5, 0); ustrcpy(out, "Arrastra con el ratón la zona que quieres guardar (Esc cancela).", max); return 1; }
    if (has(q, "captura") || has(q, "pantallazo")) { ui_mei_ctl(4, 0); ustrcpy(out, "Captura hecha. La tienes en Imágenes.", max); return 1; }
    // música
    if (has(q, "aleatorio") || has(q, "mezcla") || has(q, "shuffle")) { extern int music_shuffle(int); int on = !(has(q, "quita") || has(q, "desactiva")); music_shuffle(on); ustrcpy(out, on ? "Modo aleatorio activado." : "Modo aleatorio desactivado.", max); return 1; }
    if (has(q, "siguiente") || has(q, "pasa de cancion") || has(q, "otra cancion")) { int r = music_cmd(2); ustrcpy(out, r ? "Siguiente canción." : "No tengo canciones: pon tus MP3 en la carpeta Música.", max); return 1; }
    if ((has(q, "pausa") && !has(q, "pasa")) || has(q, "para la musica") || has(q, "para la cancion")) { music_cmd(1); ustrcpy(out, "Música en pausa.", max); return 1; }
    if (has(q, "pon musica") || has(q, "reproduce") || has(q, "pon algo") || has(q, "continua la musica") || has(q, "sigue la musica")) {
        int r = music_cmd(0); ustrcpy(out, r ? "¡Música!" : "No encuentro canciones: pon tus MP3 en la carpeta Música.", max); return 1;
    }
    // agenda: «añade a la agenda mañana a las 10 dentista», «tengo cita el ... »
    const char *a = 0;
    if ((a = after_word(q, "anade a la agenda")) || (a = after_word(q, "apunta en la agenda")) || (a = after_word(q, "pon en la agenda")) || (a = after_word(q, "agenda una cita")) || (a = after_word(q, "crea una cita"))) {
        int off = 0, hh = 9, mm = 0; const char *t = a;
        for (int r = 0; r < 4; r++) {
            while (*t == ' ') t++;
            if (!memcmp_s(t, "pasado manana")) { off = 2; t += 13; }
            else if (!memcmp_s(t, "manana")) { off = 1; t += 6; }
            else if (!memcmp_s(t, "hoy")) { off = 0; t += 3; }
            else if (!memcmp_s(t, "a las ") || !memcmp_s(t, "a la ")) {
                t += t[4] == ' ' ? 5 : 6; int h = 0; while (*t >= '0' && *t <= '9') h = h * 10 + *t++ - '0';
                int m = 0; if (*t == ' ' && t[1] >= '0' && t[1] <= '9' && t[2] >= '0') { t++; while (*t >= '0' && *t <= '9') m = m * 10 + *t++ - '0'; }
                while (*t == ' ') t++;
                if (!memcmp_s(t, "y media")) { m = 30; t += 7; } else if (!memcmp_s(t, "y cuarto")) { m = 15; t += 8; }
                while (*t == ' ') t++;
                if (!memcmp_s(t, "de la tarde") || !memcmp_s(t, "de la noche")) { if (h < 12) h += 12; t += 11; }
                else if (!memcmp_s(t, "de la manana")) t += 12;
                if (h < 24 && m < 60) { hh = h; mm = m; }
            } else if (!memcmp_s(t, "para ") || !memcmp_s(t, "de ")) t += t[0] == 'p' ? 5 : 3;
            else break;
        }
        while (*t == ' ') t++;
        if (!*t) { ustrcpy(out, "¿Qué apunto? Ejemplo: «añade a la agenda mañana a las 10 dentista».", max); return 1; }
        char ti[60]; ustrcpy(ti, t, 60); if (ti[0] >= 'a' && ti[0] <= 'z') ti[0] -= 32;
        extern int cal_next_weekly; int wk = 0;
        { int l = ustrlen(ti); const char *suf[] = { " cada semana", " todas las semanas", 0 };
          for (int k = 0; suf[k]; k++) { int sl = ustrlen(suf[k]); if (l > sl && !memcmp_s(ti + l - sl, suf[k])) { ti[l - sl] = 0; wk = 1; break; } } }
        cal_next_weekly = wk;
        if (!cal_add(off, hh, mm, ti)) { ustrcpy(out, "La agenda está llena.", max); return 1; }
        ustrcpy(out, "Apuntado en tu agenda: ", max); ustrcat(out, ti, max);
        ustrcat(out, off == 0 ? ", hoy" : off == 1 ? ", mañana" : ", pasado mañana", max);
        ustrcat(out, " a las ", max); ustrcat(out, itoa_u(n, (u64)hh), max); ustrcat(out, mm < 10 ? ":0" : ":", max); ustrcat(out, itoa_u(n, (u64)mm), max); ustrcat(out, wk ? ", y se repite cada semana. Te aviso a esa hora." : ". Te aviso a esa hora.", max);
        return 1;
    }
    // web: «busca recetas de lentejas», «abre wikipedia.org»
    const char *b = 0;
    if ((b = after_word(q, "busca en internet")) || (b = after_word(q, "buscame")) || (b = after_word(q, "busca")) || (b = after_word(q, "googlea"))) {
        if (!*b) { ustrcpy(out, "¿Qué busco?", max); return 1; }
        char u[300] = "https://lite.duckduckgo.com/lite/?q="; int k = ustrlen(u);
        for (int i = 0; b[i] && k < 290; i++) u[k++] = b[i] == ' ' ? '+' : b[i]; u[k] = 0;
        web_goto(u); ustrcpy(out, "Buscando «", max); ustrcat(out, b, max); ustrcat(out, "» en Bega Web.", max); return 1;
    }
    if ((b = after_word(q, "abre")) || (b = after_word(q, "ve a")) || (b = after_word(q, "entra en"))) {
        int dot = 0; for (int i = 0; b[i] && b[i] != ' '; i++) if (b[i] == ' ') break;
        char u[120]; int k = 0; for (int i = 0; b[i] && b[i] != ' ' && k < 110; i++) u[k++] = b[i]; u[k] = 0;
        // norm() quita los puntos: «wikipedia org» -> wikipedia.org
        const char *tld[] = { "com", "org", "es", "net", "cat", "io", "dev", "eu", 0 };
        const char *r = b + k; while (*r == ' ') r++;
        for (int j = 0; tld[j]; j++) if (!memcmp_s(r, tld[j]) && (r[ustrlen(tld[j])] == 0 || r[ustrlen(tld[j])] == ' ')) { dot = 1; u[k++] = '.'; ustrcpy(u + k, tld[j], 120 - k); break; }
        if (dot) { web_goto(u); ustrcpy(out, "Abriendo ", max); ustrcat(out, u, max); ustrcat(out, ".", max); return 1; }
    }
    return 0;
}


// ---- Conversiones de unidades y porcentajes («¿cuántas libras son 3 kilos?», «20% de 80») ----
struct unit { const char *w; int kind; double f; const char *name; };
static const struct unit UN[] = {
    { "km", 1, 1000, "kilómetros" }, { "kilometro", 1, 1000, "kilómetros" }, { "kilometros", 1, 1000, "kilómetros" },
    { "m", 1, 1, "metros" }, { "metro", 1, 1, "metros" }, { "metros", 1, 1, "metros" },
    { "cm", 1, 0.01, "centímetros" }, { "centimetro", 1, 0.01, "centímetros" }, { "centimetros", 1, 0.01, "centímetros" },
    { "mm", 1, 0.001, "milímetros" }, { "milimetro", 1, 0.001, "milímetros" }, { "milimetros", 1, 0.001, "milímetros" },
    { "milla", 1, 1609.344, "millas" }, { "millas", 1, 1609.344, "millas" },
    { "pie", 1, 0.3048, "pies" }, { "pies", 1, 0.3048, "pies" },
    { "pulgada", 1, 0.0254, "pulgadas" }, { "pulgadas", 1, 0.0254, "pulgadas" },
    { "yarda", 1, 0.9144, "yardas" }, { "yardas", 1, 0.9144, "yardas" },
    { "kg", 2, 1, "kilos" }, { "kilo", 2, 1, "kilos" }, { "kilos", 2, 1, "kilos" }, { "kilogramo", 2, 1, "kilos" }, { "kilogramos", 2, 1, "kilos" },
    { "g", 2, 0.001, "gramos" }, { "gramo", 2, 0.001, "gramos" }, { "gramos", 2, 0.001, "gramos" },
    { "libra", 2, 0.45359237, "libras" }, { "libras", 2, 0.45359237, "libras" },
    { "onza", 2, 0.028349523, "onzas" }, { "onzas", 2, 0.028349523, "onzas" },
    { "tonelada", 2, 1000, "toneladas" }, { "toneladas", 2, 1000, "toneladas" },
    { "litro", 3, 1, "litros" }, { "litros", 3, 1, "litros" }, { "l", 3, 1, "litros" },
    { "ml", 3, 0.001, "mililitros" }, { "mililitro", 3, 0.001, "mililitros" }, { "mililitros", 3, 0.001, "mililitros" },
    { "galon", 3, 3.785411784, "galones" }, { "galones", 3, 3.785411784, "galones" }, { "taza", 3, 0.24, "tazas" }, { "tazas", 3, 0.24, "tazas" },
    { "segundo", 4, 1, "segundos" }, { "segundos", 4, 1, "segundos" }, { "minuto", 4, 60, "minutos" }, { "minutos", 4, 60, "minutos" },
    { "hora", 4, 3600, "horas" }, { "horas", 4, 3600, "horas" }, { "dia", 4, 86400, "días" }, { "dias", 4, 86400, "días" },
    { "semana", 4, 604800, "semanas" }, { "semanas", 4, 604800, "semanas" },
    { "byte", 5, 1, "bytes" }, { "bytes", 5, 1, "bytes" }, { "kb", 5, 1024, "KB" }, { "mb", 5, 1048576, "MB" }, { "gb", 5, 1073741824.0, "GB" }, { "tb", 5, 1099511627776.0, "TB" },
    { "celsius", 6, 0, "grados Celsius" }, { "centigrados", 6, 0, "grados Celsius" }, { "fahrenheit", 6, 1, "grados Fahrenheit" }, { "kelvin", 6, 2, "kelvin" },
};
#define NUN (int)(sizeof UN / sizeof UN[0])
static int unit_at(const char *q, int i, int *len) {             // ¿empieza una unidad (palabra entera) en q[i]?
    if (i > 0 && q[i - 1] != ' ' && !(q[i - 1] >= '0' && q[i - 1] <= '9')) return -1;
    for (int u = 0; u < NUN; u++) { int k = 0; while (UN[u].w[k] && q[i + k] == UN[u].w[k]) k++;
        if (!UN[u].w[k] && (q[i + k] == ' ' || !q[i + k])) { *len = k; return u; } }
    return -1;
}
static int raw_number(const char *s, double *v) {                // el primer número del texto original (admite 1,5 y 1.5)
    for (int i = 0; s[i]; i++) if (s[i] >= '0' && s[i] <= '9') {
        double x = 0, dv = 0; int dec = 0, neg = i > 0 && s[i - 1] == '-';
        for (; s[i]; i++) {
            if (s[i] >= '0' && s[i] <= '9') { if (dec) { dv /= 10; x += (s[i] - '0') * dv; } else x = x * 10 + (s[i] - '0'); }
            else if ((s[i] == ',' || s[i] == '.') && !dec && s[i + 1] >= '0' && s[i + 1] <= '9') { dec = 1; dv = 1; }
            else break;
        }
        *v = neg ? -x : x; return 1;
    }
    return 0;
}
static void fmt_num(double v, char *out, int max) {              // 1234.5 -> «1.234,5» (hasta 3 decimales)
    char t[40]; int k = 0; if (v < 0) { t[k++] = '-'; v = -v; }
    u64 ip = (u64)v; double fr = v - (double)ip; int dd = (int)(fr * 1000 + 0.5); if (dd >= 1000) { ip++; dd -= 1000; }
    if (ip >= 100000 || v >= 1000) dd = (int)(fr * 100 + 0.5) * 10 >= 1000 ? 0 : (int)(fr * 100 + 0.5) * 10;
    char ib[24]; int n = 0; do { ib[n++] = (char)('0' + ip % 10); ip /= 10; } while (ip);
    for (int i = n - 1; i >= 0; i--) { t[k++] = ib[i]; if (i && i % 3 == 0) t[k++] = '.'; }
    if (dd) { t[k++] = ','; t[k++] = (char)('0' + dd / 100); if (dd % 100) { t[k++] = (char)('0' + dd / 10 % 10); if (dd % 10) t[k++] = (char)('0' + dd % 10); } }
    t[k] = 0; ustrcpy(out, t, max);
}
static int convert(const char *q, const char *raw, char *out, int max) {
    // porcentajes: «20% de 80», «el 15 por ciento de 200»
    for (int i = 0; raw[i]; i++) {
        int pc = raw[i] == '%' ? 1 : 0;
        if (!pc) continue;
        double a, b; if (!raw_number(raw, &a)) return 0;
        const char *r = raw + i + 1; while (*r == ' ') r++;
        if (!(r[0] == 'd' && r[1] == 'e' && r[2] == ' ')) return 0;
        if (!raw_number(r, &b)) return 0;
        char x[40], y[40], z[40]; fmt_num(a, x, 40); fmt_num(b, y, 40); fmt_num(a * b / 100, z, 40);
        ustrcpy(out, "El ", max); ustrcat(out, x, max); ustrcat(out, " % de ", max); ustrcat(out, y, max); ustrcat(out, " es ", max); ustrcat(out, z, max); ustrcat(out, ".", max);
        return 1;
    }
    if (has(q, "por ciento de")) {
        double a, b; const char *d = raw; while (*d && !(d[0] == 'c' && d[1] == 'i' && d[2] == 'e' && d[3] == 'n')) d++;
        if (!raw_number(raw, &a) || !*d || !raw_number(d, &b)) return 0;
        char x[40], y[40], z[40]; fmt_num(a, x, 40); fmt_num(b, y, 40); fmt_num(a * b / 100, z, 40);
        ustrcpy(out, "El ", max); ustrcat(out, x, max); ustrcat(out, " % de ", max); ustrcat(out, y, max); ustrcat(out, " es ", max); ustrcat(out, z, max); ustrcat(out, ".", max);
        return 1;
    }
    // unidades: un número, una unidad y otra unidad del mismo tipo
    int u1 = -1, u2 = -1, l;
    for (int i = 0; q[i]; i++) { int u = unit_at(q, i, &l); if (u < 0) continue; if (u1 < 0) u1 = u; else if (UN[u].kind == UN[u1].kind && UN[u].f != UN[u1].f) { u2 = u; break; } i += l - 1; }
    if (u1 < 0 || u2 < 0) return 0;
    double v; if (!raw_number(raw, &v)) return 0;
    // «¿cuántas libras son 3 kilos?»: la unidad pedida va antes que el número
    int numfirst = 0; { int iu = -1, in = -1; for (int i = 0; q[i]; i++) { if (in < 0 && q[i] >= '0' && q[i] <= '9') in = i; if (iu < 0 && unit_at(q, i, &l) == u1) iu = i; } numfirst = in >= 0 && in < iu; }
    int from = numfirst ? u1 : u2, to = numfirst ? u2 : u1;
    double r;
    if (UN[from].kind == 6) {                                    // temperatura
        double c = UN[from].f == 0 ? v : UN[from].f == 1 ? (v - 32) * 5 / 9 : v - 273.15;
        r = UN[to].f == 0 ? c : UN[to].f == 1 ? c * 9 / 5 + 32 : c + 273.15;
    } else r = v * UN[from].f / UN[to].f;
    char a[40], b[40]; fmt_num(v, a, 40); fmt_num(r, b, 40);
    ustrcpy(out, a, max); ustrcat(out, " ", max); ustrcat(out, UN[from].name, max); ustrcat(out, " son ", max); ustrcat(out, b, max); ustrcat(out, " ", max); ustrcat(out, UN[to].name, max); ustrcat(out, ".", max);
    return 1;
}

// ---- Lo que Mei sabe de ti: «recuerda que…», «llámame…», «¿qué sabes de mí?», «olvida…» (~/.mei-recuerdos) ----
#define NM 20
static char mem[NM][120]; static int nmem, mem_loaded; static char nick[32];
static void mem_save(void) {
    static char b[NM * 122 + 40]; int o = 0;
    if (nick[0]) { const char *p = "nombre="; while (*p) b[o++] = *p++; for (int k = 0; nick[k]; k++) b[o++] = nick[k]; b[o++] = '\n'; }
    for (int i = 0; i < nmem; i++) { for (int k = 0; mem[i][k] && o < (int)sizeof b - 2; k++) b[o++] = mem[i][k]; b[o++] = '\n'; }
    int h = fs_home(), e; int f = fs_lookup(h, ".mei-recuerdos"); if (f < 0) f = fs_create(h, ".mei-recuerdos", 0, &e);
    if (f >= 0) { fs_write(f, b, o, 0); fs_mark_dirty(); }
}
static void mem_load(void) {
    if (mem_loaded) return; mem_loaded = 1; nmem = 0; nick[0] = 0;
    int f = fs_lookup(fs_home(), ".mei-recuerdos"); struct fnode *n = f >= 0 ? fs_node(f) : 0; if (!n || !n->data) return;
    for (int i = 0; i < n->size;) { char l[120]; int k = 0; while (i < n->size && n->data[i] != '\n') { if (k < 119) l[k++] = n->data[i]; i++; } i++; l[k] = 0;
        if (!k) continue;
        if (!memcmp_s(l, "nombre=")) ustrcpy(nick, l + 7, 32); else if (nmem < NM) ustrcpy(mem[nmem++], l, 120); }
}
void mei_forget_user(void) { mem_loaded = 0; }                   // otro usuario: otros recuerdos
static int word(const char *s, const char *w) {                 // la palabra entera
    int l = ustrlen(w); for (int i = 0; s[i]; i++) if ((i == 0 || s[i - 1] == ' ') && !memcmp_s(s + i, w) && (s[i + l] == ' ' || !s[i + l])) return 1; return 0;
}
static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static const char *after_ci(const char *s, const char *w) {      // lo que va después de la palabra w (sin distinguir mayúsculas)
    for (int i = 0; s[i]; i++) { int j = 0; while (w[j] && lc((u8)s[i + j]) == w[j]) j++;
        if (!w[j] && (i == 0 || s[i - 1] == ' ' || s[i - 1] == ',')) { const char *r = s + i + j; while (*r == ' ' || *r == ',' || *r == ':') r++; return r; } }
    return 0;
}
static void trim_end(char *s) { int l = ustrlen(s); while (l && (s[l - 1] == '.' || s[l - 1] == ' ' || s[l - 1] == '!' || s[l - 1] == '?')) s[--l] = 0; }
static int memories(const char *q, const char *raw, char *out, int max) {
    mem_load();
    if ((has(q, "recuerda que") || has(q, "acuerdate de que") || has(q, "acuerdate que") || has(q, "que sepas que") || has(q, "apunta que me")) ) {
        const char *t = after_ci(raw, "que "); if (!t || !*t) return 0;
        char m[120]; ustrcpy(m, t, 120); trim_end(m); if (!m[0]) return 0;
        if (nmem == NM) { for (int i = 1; i < NM; i++) ustrcpy(mem[i - 1], mem[i], 120); nmem--; }   // lleno: se va el más viejo
        ustrcpy(mem[nmem++], m, 120); mem_save();
        ustrcpy(out, "Me lo apunto: «", max); ustrcat(out, m, max); ustrcat(out, "». Pregúntame «¿qué sabes de mí?» cuando quieras.", max); return 1;
    }
    if (has(q, "llamame") || has(q, "me llamo") || has(q, "mi nombre es")) {
        const char *t = after_ci(raw, "llámame"); if (!t) t = after_ci(raw, "llamame"); if (!t) t = after_ci(raw, "me llamo"); if (!t) t = after_ci(raw, "mi nombre es");
        if (!t || !*t) return 0;
        ustrcpy(nick, t, 32); trim_end(nick); for (int i = 0; nick[i]; i++) if (nick[i] == ' ') { nick[i] = 0; break; }
        if (nick[0] >= 'a' && nick[0] <= 'z') nick[0] -= 32;
        mem_save(); ustrcpy(out, "Encantada, ", max); ustrcat(out, nick, max); ustrcat(out, ". Te llamaré así.", max); return 1;
    }
    if (has(q, "que sabes de mi") || has(q, "que recuerdas") || has(q, "que te he dicho") || has(q, "que sabes sobre mi")) {
        if (!nmem && !nick[0]) { ustrcpy(out, "Aún no me has contado nada. Dime «recuerda que…» y lo guardo (solo en tu equipo).", max); return 1; }
        ustrcpy(out, nick[0] ? "Te llamas " : "", max); if (nick[0]) { ustrcat(out, nick, max); ustrcat(out, nmem ? ". Y me dijiste: " : ".", max); } else ustrcat(out, "Me dijiste: ", max);
        for (int i = 0; i < nmem; i++) { if (i) ustrcat(out, i == nmem - 1 ? " y " : "; ", max); ustrcat(out, "«", max); ustrcat(out, mem[i], max); ustrcat(out, "»", max); }
        ustrcat(out, ".", max); return 1;
    }
    if (has(q, "olvida") && !has(q, "nota")) {
        if (has(q, "todo")) { int k = nmem; nmem = 0; nick[0] = 0; mem_save(); ustrcpy(out, k ? "Hecho: he olvidado todo lo que me contaste." : "No tenía nada guardado.", max); return 1; }
        const char *t = after_ci(raw, "olvida"); char k[64]; norm(t ? t : "", k, 64);
        for (int i = 0; i < nmem; i++) { char a[160]; norm(mem[i], a, 160); int hit = 0;
            for (int p = 0; k[p] && !hit;) { while (k[p] == ' ') p++; int st = p; while (k[p] && k[p] != ' ') p++;
                if (p - st >= 4) { char wd[40]; int L = p - st < 39 ? p - st : 39; for (int z = 0; z < L; z++) wd[z] = k[st + z]; wd[L] = 0; if (has(a, wd)) hit = 1; } }
            if (!hit) continue;
            ustrcpy(out, "Olvidado: «", max); ustrcat(out, mem[i], max); ustrcat(out, "».", max);
            for (int j = i + 1; j < nmem; j++) ustrcpy(mem[j - 1], mem[j], 120); nmem--; mem_save(); return 1; }
        ustrcpy(out, "No tenía nada guardado sobre eso.", max); return 1;
    }
    // «¿cuál es mi color favorito?»: buscar en lo que me contaste
    if (nmem && (word(q, "mi") || word(q, "mis") || word(q, "me")) && (word(q, "cual") || word(q, "que") || word(q, "como") || word(q, "donde") || word(q, "cuando") || word(q, "quien"))) {
        static const char *stop[] = { "cual", "cuales", "como", "donde", "cuando", "quien", "sabes", "tengo", "esta", "estan", "eres", "sobre", "para", "dime", 0 };
        int best = -1, bs = 0;
        for (int i = 0; i < nmem; i++) { char a[160]; norm(mem[i], a, 160); int sc_ = 0;
            for (int p = 0; q[p];) { while (q[p] == ' ') p++; int st = p; while (q[p] && q[p] != ' ') p++;
                if (p - st < 4) continue; char wd[40]; int L = p - st < 39 ? p - st : 39; for (int z = 0; z < L; z++) wd[z] = q[st + z]; wd[L] = 0;
                int skip = 0; for (int z = 0; stop[z]; z++) if (!ustrcmp_(wd, stop[z])) skip = 1;
                if (!skip && has(a, wd)) sc_++; }
            if (sc_ > bs) { bs = sc_; best = i; } }
        if (best >= 0) { ustrcpy(out, "Me dijiste: «", max); ustrcat(out, mem[best], max); ustrcat(out, "».", max); return 1; }
    }
    return 0;
}
// Palabras que no cambian lo que se pide («oye Mei, ¿puedes …, por favor?») y números escritos con letra
static void tidy(char *q) {
    static const char *fill[] = { "oye mei ", "mei ", "por favor", "porfa", "podrias ", "puedes ", "me puedes ", "quiero que ", "necesito que ", "oye ", "venga " };
    static const struct { const char *w; const char *d; } nums[] = {
        { "un cuarto de hora", "15 minutos" }, { "tres cuartos de hora", "45 minutos" }, { "hora y media", "90 minutos" },
        { "una ", "1 " }, { "uno ", "1 " }, { "dos ", "2 " }, { "tres ", "3 " }, { "cuatro ", "4 " }, { "cinco ", "5 " }, { "seis ", "6 " }, { "siete ", "7 " },
        { "ocho ", "8 " }, { "nueve ", "9 " }, { "diez ", "10 " }, { "once ", "11 " }, { "doce ", "12 " }, { "quince ", "15 " }, { "veinte ", "20 " },
        { "veinticinco ", "25 " }, { "treinta ", "30 " }, { "cuarenta ", "40 " }, { "cuarenta y cinco ", "45 " }, { "cincuenta ", "50 " }, { "sesenta ", "60 " } };
    char t[220];
    for (unsigned f = 0; f < sizeof fill / sizeof fill[0]; f++) {
        int lw = ustrlen(fill[f]);
        int any = !memcmp_s(fill[f], "por");                                   // «por favor» va en cualquier sitio; el resto, al principio
        for (int i = 0; q[i]; i++) if ((i == 0 || (any && q[i - 1] == ' ')) && !memcmp_s(q + i, fill[f])) { int j = i; while (q[j + lw]) { q[j] = q[j + lw]; j++; } q[j] = 0; i--; }
    }
    for (unsigned f = 0; f < sizeof nums / sizeof nums[0]; f++) {
        int lw = ustrlen(nums[f].w), ld = ustrlen(nums[f].d);
        for (int i = 0; q[i]; i++) if ((i == 0 || q[i - 1] == ' ') && !memcmp_s(q + i, nums[f].w)) {
            const char *nx = q + i + lw;                                   // solo delante de una unidad de tiempo («tres en raya» se queda igual)
            if (f >= 3 && memcmp_s(nx, "min") && memcmp_s(nx, "seg") && memcmp_s(nx, "hora") && memcmp_s(nx, "h ") && memcmp_s(nx, "dia") && memcmp_s(nx, "semana") && memcmp_s(nx, "y media") && memcmp_s(nx, "y cuarto")) continue;
            int k = 0; for (int j = 0; j < i && k < 200; j++) t[k++] = q[j];
            for (int j = 0; j < ld && k < 200; j++) t[k++] = nums[f].d[j];
            for (int j = i + lw; q[j] && k < 200; j++) t[k++] = q[j];
            t[k] = 0; ustrcpy(q, t, 200); i += ld - 1;
        }
    }
    int l = ustrlen(q); while (l && q[l - 1] == ' ') q[--l] = 0; while (q[0] == ' ') { int j = 0; while (q[j]) { q[j] = q[j + 1]; j++; } }
}
static void answer(const char *question, char *out, int max) {
    char q[200], n[24];
    norm(question, q, 200);
    { int l = ustrlen(q); if (l < 198) { q[l] = ' '; q[l + 1] = 0; } tidy(q); }   // «una hora» → «1 hora»; fuera muletillas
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
    notes_load();
    if (memories(q, question, out, max)) return;
    if (timers_and_notes(q, out, max)) return;
    if (actions(q, out, max)) return;
    if (convert(q, question, out, max)) return;
    if (calc(q, out, max)) return;
    if (has(q, "hola") || has(q, "buenas") || has(q, "hey") || has(q, "buenos")) {
        char t[16]; clock_str(t, 0);
        int h = (t[0] - '0') * 10 + (t[1] - '0');
        ustrcpy(out, t[0] == '-' ? "Hola, " : h < 13 ? "Buenos días, " : h < 20 ? "Buenas tardes, " : "Buenas noches, ", max);
        ustrcat(out, nick[0] ? nick : info.user, max); ustrcat(out, ". ¿En qué te ayudo?", max); return;
    }
    if (has(q, "gracias")) { ustrcpy(out, "De nada.", max); return; }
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
        ustrcpy(out, "Soy Mei, el asistente de Bega. Funciono en tu equipo: lo que me dices no sale de aquí.", max); return;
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
        ustrcpy(out, "Avisos, agenda, notas, música, volumen, apps, búsquedas, cuentas y conversiones. Prueba «avísame en 10 minutos» o «¿cómo viene el día?».", max); return;
    }
    // lo que no sé: si es una pregunta, la busco en la web (como Siri)
    { static const char *qw[] = { "que ", "quien ", "quienes ", "como ", "cuando ", "donde ", "cual ", "cuales ", "cuanto ", "cuantos ", "cuanta ", "por que ", "porque ", "es ", "son ", "hay " };
      int ask = 0; for (int i = 0; question[i]; i++) if (question[i] == '?') ask = 1;
      for (unsigned k = 0; k < sizeof qw / sizeof qw[0]; k++) if (!memcmp_s(q, qw[k])) ask = 1;
      if (ask && ustrlen(q) > 6) {
          char u[300] = "https://lite.duckduckgo.com/lite/?q="; int k = ustrlen(u);
          for (int i = 0; q[i] && k < 290; i++) u[k++] = q[i] == ' ' ? '+' : q[i]; u[k] = 0;
          web_goto(u); ustrcpy(out, "No lo sé, pero lo busco en la web.", max); return; } }
    ustrcpy(out, "No te he entendido. Prueba «¿qué sabes hacer?».", max);
}

void mei_answer(const char *question, char *out, int max) {
    answer(question, out, max);
    ustrcpy(last_answer, out, 320);
}
int mei_copy(char *out, int max) { ustrcpy(out, last_answer, max); return ustrlen(out); }   // Ctrl+C: la última respuesta
