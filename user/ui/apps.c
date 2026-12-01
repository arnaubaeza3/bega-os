// Bega OS — apps del escritorio: Terminal, Monitor, Mei, Acerca de (y Bega Web en web.c).
// Creado por Arnau.
#include "ui.h"
#include "bjs.h"
#include "fs.h"

extern int cpu_pct[16];

const struct app apps[APP_COUNT] = {
    [APP_TERMINAL] = { "Terminal", "Leer el estado del sistema\nApagar o reiniciar (si se lo pides)\nEscribir solo en su ventana",
                       720, 440, term_open, term_draw, term_key, 0, term_click, term_scroll },
    [APP_MONITOR]  = { "Monitor", "Leer el estado del sistema\nCerrar ventanas que tú elijas",
                       960, 600, mon_open, mon_draw, 0, mon_tick, mon_click, 0 },
    [APP_MEI]    = { "Mei", "Leer el estado del sistema\nAbrir y cerrar apps\nSin red: todo se queda en tu equipo",
                       660, 640, mei_open, mei_draw, mei_key, 0 },
    [APP_ABOUT]    = { "Acerca de Bega", "Leer la versión y el hardware",
                       420, 340, 0, about_draw, 0, 0 },
    [APP_WEB]      = { "Bega Web", "Usar la red: conectarse a webs (HTTP y HTTPS)\nNo puede leer tus archivos ni tus contraseñas",
                       1440, 900, web_open, web_draw, web_key, 0, web_click, web_scroll },
    [APP_FILES]    = { "Archivos", "Leer y escribir tus archivos\nSin red", 960, 580, files_open, files_draw, files_key, 0, files_click, files_scroll },
    [APP_SETTINGS] = { "Ajustes", "Cambiar el fondo y el escritorio\nLeer el estado del sistema\nCrear usuarios (con tu contraseña)\nBloquear, reiniciar o apagar (si se lo pides)", 760, 640, settings_open, settings_draw, settings_key, 0, settings_click, 0 },
    [APP_CALC]     = { "Calculadora", "Nada: solo hace cuentas", 640, 520, calc_open, calc_draw, calc_key, 0, calc_click, 0 },
    [APP_EDITOR]   = { "Editor", "Leer y escribir tus archivos de texto\nSin red", 900, 620, editor_open, editor_draw, editor_key, 0, editor_click, editor_scroll },
    [APP_MUSIC]    = { "Música", "Leer tus archivos MP3\nUsar el sonido\nSin red", 680, 560, music_open, music_draw, music_key, music_tick, music_click, music_scroll },
    [APP_CALENDAR] = { "Agenda", "Leer y escribir tu agenda\nAvisarte a la hora de cada cita\nSin red", 820, 520, cal_open, cal_draw, cal_key, 0, cal_click, 0 },
    [APP_STORE]    = { "Tienda", "Instalar y quitar apps de Bega\nSin red", 820, 700, store_open, store_draw, 0, 0, store_click, store_scroll },
    [APP_SNAKE]    = { "Serpiente", "Nada: es un juego", 620, 500, snake_open, snake_draw, snake_key, 0 },
    [APP_2048]     = { "2048", "Nada: es un juego", 460, 540, g2048_open, g2048_draw, g2048_key, 0 },
    [APP_MINES]    = { "Buscaminas", "Nada: es un juego", 420, 530, mines_open, mines_draw, mines_key, 0, mines_click, 0 },
    [APP_BLOCKS]   = { "Bloques", "Nada: es un juego", 560, 600, blocks_open, blocks_draw, blocks_key, 0 },
    [APP_WELCOME]  = { "Bienvenida", "Nada: solo enseña cómo va Bega", 720, 470, welcome_open, welcome_draw, welcome_key, 0, welcome_click, 0 },
    [APP_NOTES]    = { "Notas", "Archivos: tu carpeta Notas", 900, 560, notes_open, notes_draw, notes_key, 0, notes_click, notes_scroll },
    [APP_SOLITAIRE] = { "Solitario", "Nada: es un juego", 760, 720, sol_open, sol_draw, sol_key, 0, sol_click, 0 },
    [APP_PHOTOS]   = { "Fotos", "Leer tus imágenes\nCambiar el fondo (si se lo pides)\nSin red", 980, 680, photos_open, photos_draw, photos_key, photos_tick, photos_click, photos_scroll },
    [APP_TTT]      = { "Tres en raya", "Nada: es un juego", 520, 640, ttt_open, ttt_draw, ttt_key, 0, ttt_click, 0 },
    [APP_BACKUP]   = { "Copias", "Leer y escribir tus archivos\nGuardar copias en el disco\nSin red", 900, 600, backup_open, backup_draw, backup_key, 0, backup_click, backup_scroll },
    [APP_PAINT]    = { "Pizarra", "Guardar dibujos en tu carpeta Imágenes\nSin red", 980, 680, paint_open, paint_draw, paint_key, 0, paint_click, 0, paint_drag },
    [APP_VIEWER]   = { "Visor", "Leer los archivos que abres (PDF, Word, PowerPoint, Excel, ZIP)\nSin red", 940, 720, viewer_open, viewer_draw, viewer_key, 0, viewer_click, viewer_scroll },
    [APP_CLOCK]    = { "Reloj", "Leer la hora\nPoner avisos con Mei", 860, 560, clock_open, clock_draw, clock_key, clock_tick, clock_click, 0 },
};

// =================== Terminal ===================
#define TL 120
#define TC 100
struct term { char lines[TL][TC]; int n; char in[TC]; int inlen; int cwd; char hist[16][TC]; int nh, hpos, sb; };
#define NTABS 6
struct tset { struct term *tab[NTABS]; int n, cur; };          // pestañas de la Terminal
#define TABH 34

static char *cap; static int caplen, capping;                  // tuberías: la salida va a este búfer en vez de a la pantalla
#define CAPMAX (64 * 1024)
static void tputs(struct term *t, const char *s) {
    if (capping) { int l = ustrlen(s); if (cap && caplen + l + 1 < CAPMAX) { for (int i = 0; i < l; i++) cap[caplen++] = s[i]; cap[caplen++] = '\n'; cap[caplen] = 0; } return; }
    if (t->n == TL) { for (int i = 1; i < TL; i++) ustrcpy(t->lines[i - 1], t->lines[i], TC); t->n--; }
    ustrcpy(t->lines[t->n++], s, TC);
}
static void term_prompt(struct term *t, char *out, int max);
static void term_complete(struct term *t);
static void term_init(struct term *t) {
    t->n = 0; t->inlen = 0; t->in[0] = 0; t->nh = 0; t->hpos = 0; t->sb = 0;
    t->cwd = fs_home();
    tputs(t, "Terminal de Bega. Escribe 'ayuda' para ver los comandos.");
    tputs(t, "Ctrl+T nueva pestaña · Ctrl+W cerrarla · Ctrl+Tab cambiar · rueda para ver lo anterior");
    tputs(t, "");
}
static struct tset *TS;
static int term_new_tab(void) {
    if (!TS || TS->n >= NTABS) return 0;
    struct term *t = TS->tab[TS->n] ? TS->tab[TS->n] : (TS->tab[TS->n] = ui_alloc(sizeof(struct term)));
    if (!t) return 0;
    term_init(t); TS->cur = TS->n++; return 1;
}
void term_open(struct win *w) {
    if (!w->state) { TS = w->state = ui_alloc(sizeof(struct tset)); }
    TS = w->state; fs_init(info.user);
    TS->n = 0; TS->cur = 0; term_new_tab();
}
static int tab_w(struct tset *ts, int ww) { int k = ts->n + 1 < 3 ? 3 : ts->n + 1; int tw = (ww - 50) / k; return tw > 190 ? 190 : tw; }
static struct term *cur_term(struct win *w) { struct tset *ts = w->state; return ts && ts->n ? ts->tab[ts->cur] : 0; }
static void tab_title(struct term *t, char *out, int max) {
    char p[160]; fs_path(t->cwd, p, 160); int k = ustrlen(p); while (k > 0 && p[k - 1] != '/') k--;
    ustrcpy(out, p[k] ? p + k : "/", max);
    char hp[160]; fs_path(fs_home(), hp, 160); if (!ustrcmp_(p, hp)) ustrcpy(out, "~", max);
}
void term_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct tset *ts = w->state; struct term *t = cur_term(w); if (!t) return;
    fill(s, x, y, ww, hh, C_PANEL);
    // barra de pestañas
    fill(s, x, y, ww, TABH, C_BG);
    int tw = tab_w(ts, ww);
    for (int i = 0; i < ts->n; i++) {
        int tx = x + 8 + i * (tw + 4), on = i == ts->cur;
        rrect(s, tx, y + 5, tw, TABH - 8, 8, on ? C_PANEL : C_PANEL2, on ? 255 : 160);
        char nm[48]; tab_title(ts->tab[i], nm, 48);
        while (ustrlen(nm) > 1 && text_w(&F16, nm) > tw - 40) nm[ustrlen(nm) - 1] = 0;
        text(s, &F16, tx + 12, y + 10, nm, on ? C_TXT : C_TXT3);
        if (ts->n > 1) text(s, &F16, tx + tw - 18, y + 10, "×", C_TXT3);
    }
    if (ts->n < NTABS) { int px = x + 8 + ts->n * (tw + 4); rrect(s, px, y + 5, 26, TABH - 8, 8, C_PANEL2, 160); text_c(s, &B16, px + 13, y + 9, "+", C_TXT2); }
    y += TABH; hh -= TABH;
    int rows = (hh - 20) / 18, total = t->n + 1;
    int first = total > rows ? total - rows : 0;
    if (t->sb > first) t->sb = first; if (t->sb < 0) t->sb = 0;
    first -= t->sb;
    int yy = y + 10;
    for (int i = first; i < t->n && yy + 18 <= y + hh; i++, yy += 18) text(s, &MONO, x + 14, yy, t->lines[i], C_TXT2);
    if (t->sb) { text(s, &F16, x + ww - 200, y + hh - 24, "Rueda abajo para volver", C_TXT3); return; }
    char pr[160]; term_prompt(t, pr, 160);
    int px = x + 14 + text(s, &MONO, x + 14, yy, pr, C_TXT3);
    px += 8;
    px += text(s, &MONO, px, yy, t->in, C_TXT);
    fill(s, px + 1, yy + 2, 7, 15, C_TXT2);
}
void term_click(struct win *w, int x, int y) {
    struct tset *ts = w->state; if (!ts || y >= TABH) return;
    int tw = tab_w(ts, w->w - 2);
    int i = (x - 8) / (tw + 4); if (x < 8) return;
    if (i < ts->n) {
        if (ts->n > 1 && x - 8 - i * (tw + 4) > tw - 26) {                // ×: cerrar la pestaña
            struct term *t = ts->tab[i]; for (int k = i; k < ts->n - 1; k++) ts->tab[k] = ts->tab[k + 1]; ts->tab[--ts->n] = t;
            if (ts->cur >= ts->n) ts->cur = ts->n - 1; else if (ts->cur > i) ts->cur--;
        } else ts->cur = i;
    } else if (i == ts->n && x - 8 - i * (tw + 4) < 26) term_new_tab();
    damage_win(w);
}
void term_scroll(struct win *w, int d) { struct term *t = cur_term(w); if (t) { t->sb += d > 0 ? 3 : -3; if (t->sb < 0) t->sb = 0; damage_win(w); } }
// Ctrl+C en la Terminal: lo que estás escribiendo o, si no hay nada, la última línea que salió
int term_copy(char *out, int max) {
    struct tset *ts = TS; if (!ts || !ts->n) return 0;
    struct term *t = ts->tab[ts->cur];
    if (t->inlen) { ustrcpy(out, t->in, max); return ustrlen(out); }
    for (int i = t->n - 1; i >= 0; i--) if (t->lines[i][0]) { ustrcpy(out, t->lines[i], max); return ustrlen(out); }
    return 0;
}
// Ctrl+T / Ctrl+W / Ctrl+Tab con la Terminal delante
int term_shortcut(struct win *w, int code) {
    struct tset *ts = w->state; if (!ts) return 0;
    if (code == 20) { term_new_tab(); return 1; }
    if (code == 17) { if (ts->n <= 1) return 0; int i = ts->cur; struct term *t = ts->tab[i]; for (int k = i; k < ts->n - 1; k++) ts->tab[k] = ts->tab[k + 1]; ts->tab[--ts->n] = t; if (ts->cur >= ts->n) ts->cur = ts->n - 1; return 1; }
    if (code == 15) { ts->cur = (ts->cur + 1) % ts->n; return 1; }
    return 0;
}
static int starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }

static void term_prompt(struct term *t, char *out, int max) {
    char p[160]; fs_path(t->cwd, p, 160);
    char hp[160]; fs_path(fs_home(), hp, 160);
    int hl = ustrlen(hp), same = 1;
    for (int i = 0; i < hl; i++) if (p[i] != hp[i]) { same = 0; break; }
    ustrcpy(out, info.user[0] ? info.user : "arnau", max); ustrcat(out, ":", max);
    if (same && (p[hl] == 0 || p[hl] == '/')) { ustrcat(out, "~", max); ustrcat(out, p + hl, max); } else ustrcat(out, p, max);
    ustrcat(out, " >", max);
}
static void term_complete(struct term *t) {                    // Tab: completa nombres de la carpeta
    int s = t->inlen; while (s > 0 && t->in[s - 1] != ' ') s--;
    char word[TC]; ustrcpy(word, t->in + s, TC);
    int sl = ustrlen(word); while (sl > 0 && word[sl - 1] != '/') sl--;
    char dirp[TC]; ustrcpy(dirp, word, TC); dirp[sl] = 0;
    int dir = sl ? fs_lookup(t->cwd, dirp) : t->cwd; if (dir < 0) return;
    int kids[128], n = fs_children(dir, kids, 128), hit = -1, cnt = 0;
    const char *pre = word + sl; int pl = ustrlen(pre);
    for (int i = 0; i < n; i++) { const char *nm = fs_node(kids[i])->name; int ok = 1; for (int j = 0; j < pl; j++) if (nm[j] != pre[j]) { ok = 0; break; } if (ok) { hit = kids[i]; cnt++; } }
    if (cnt != 1) return;
    t->in[s + sl] = 0; ustrcat(t->in, fs_node(hit)->name, TC - 4); if (fs_node(hit)->dir) ustrcat(t->in, "/", TC - 4);
    t->inlen = ustrlen(t->in);
}
static void tputs_long(struct term *t, const char *s) {        // texto largo: parte en líneas
    char line[TC]; int k = 0;
    for (int i = 0; ; i++) {
        char c = s[i];
        if (!c || c == '\n' || k >= 88) { line[k] = 0; tputs(t, line); k = 0; if (!c) break; if (c != '\n') line[k++] = c; continue; }
        line[k++] = c == '\t' ? ' ' : c;
    }
}
static const char *fs_err(int e) {
    return e == 1 ? "Ruta no válida." : e == 2 ? "Ya existe algo con ese nombre de otro tipo." : e == 3 ? "La carpeta /sistema es de solo lectura." : "No queda sitio para más archivos.";
}
static int fs_cmd(struct win *w, struct term *t, const char *c);

// ---- Comodines: cat *, rm *.txt, ls doc*, cp *.txt Documentos ----
static int wmatch(const char *p, const char *s) {
    if (!*p) return !*s;
    if (*p == '*') { for (;; s++) { if (wmatch(p + 1, s)) return 1; if (!*s) return 0; } }
    if (!*s) return 0;
    if (*p == '?' || *p == *s) return wmatch(p + 1, s + 1);
    return 0;
}
static int has_wild(const char *a) { for (; *a; a++) if (*a == '*' || *a == '?') return 1; return 0; }
static int glob_cmd(struct win *w, struct term *t, const char *c) {
    // separa: comando [opción] patrón [destino]
    char cmd[16], opt[8] = "", pat[TC], rest[TC] = ""; int k = 0; const char *p = c;
    while (*p && *p != ' ' && k < 15) cmd[k++] = *p++; cmd[k] = 0; while (*p == ' ') p++;
    if (p[0] == '-' && (p[1] == 'r' || p[1] == 'l') && (p[2] == ' ' || !p[2])) { opt[0] = '-'; opt[1] = p[1]; opt[2] = 0; p += 2; while (*p == ' ') p++; }
    k = 0; while (*p && *p != ' ' && k < TC - 1) pat[k++] = *p++; pat[k] = 0; while (*p == ' ') p++;
    k = 0; while (*p && k < TC - 1) rest[k++] = *p++; rest[k] = 0;
    if (!has_wild(pat)) return 0;
    int ok = !ustrcmp_(cmd, "cat") || !ustrcmp_(cmd, "rm") || !ustrcmp_(cmd, "ls") || !ustrcmp_(cmd, "cp") || !ustrcmp_(cmd, "mv") || !ustrcmp_(cmd, "dir");
    if (!ok) return 0;
    int sl = ustrlen(pat); while (sl > 0 && pat[sl - 1] != '/') sl--;
    char dirp[TC]; ustrcpy(dirp, pat, TC); dirp[sl] = 0;
    int dir = sl ? fs_lookup(t->cwd, dirp) : t->cwd;
    if (dir < 0 || !fs_node(dir)->dir) { tputs(t, "No existe esa carpeta."); return 1; }
    int kids[160], n = fs_children(dir, kids, 160), hits = 0;
    char names[64][FS_NAME]; int nn = 0;
    for (int i = 0; i < n && nn < 64; i++) if (wmatch(pat + sl, fs_node(kids[i])->name) && fs_node(kids[i])->name[0] != '.') ustrcpy(names[nn++], fs_node(kids[i])->name, FS_NAME);
    for (int i = 0; i < nn; i++) {
        char one[TC * 2]; ustrcpy(one, cmd, sizeof one); ustrcat(one, " ", sizeof one);
        if (opt[0]) { ustrcat(one, opt, sizeof one); ustrcat(one, " ", sizeof one); }
        ustrcat(one, dirp, sizeof one); ustrcat(one, names[i], sizeof one);
        if (rest[0]) { ustrcat(one, " ", sizeof one); ustrcat(one, rest, sizeof one); }
        if (!ustrcmp_(cmd, "cat") && nn > 1) { char h[TC]; ustrcpy(h, "== ", TC); ustrcat(h, names[i], TC); ustrcat(h, " ==", TC); tputs(t, h); }
        if (!ustrcmp_(cmd, "ls") || !ustrcmp_(cmd, "dir")) { if (!fs_node(fs_lookup(dir, names[i]))->dir) { tputs(t, names[i]); hits++; continue; } }
        fs_cmd(w, t, one); hits++;
    }
    if (!hits) { char m[TC]; ustrcpy(m, "Nada coincide con ", TC); ustrcat(m, pat, TC); tputs(t, m); }
    return 1;
}
static void run(struct win *w, struct term *t, const char *c);
// ---- Tuberías: «orden | filtro | filtro > archivo» ----
static int lcmp(const char *a, int al, const char *b, int bl, int rev) {   // comparar líneas sin distinguir mayúsculas
    int m = al < bl ? al : bl, r = 0; for (int i = 0; i < m && !r; i++) { int x = (u8)a[i], y = (u8)b[i]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; r = x - y; }
    if (!r) r = al - bl; return rev ? -r : r;
}
static int filter(char *buf, int len, const char *f, char *out) {        // aplica un filtro a las líneas de buf; devuelve el largo de out
    static int st[2000], ln[2000]; int n = 0, s0 = 0;
    for (int i = 0; i <= len && n < 2000; i++) if (i == len || buf[i] == '\n') { if (i > s0 || i < len) { st[n] = s0; ln[n] = i - s0; n++; } s0 = i + 1; }
    if (n && ln[n - 1] == 0 && st[n - 1] >= len) n--;
    while (*f == ' ') f++;
    int o = 0;
    #define EMIT(p, l) do { int _l = (l); if (o + _l + 1 < CAPMAX) { for (int _i = 0; _i < _l; _i++) out[o++] = (p)[_i]; out[o++] = '\n'; } } while (0)
    if (starts(f, "ordenar") || starts(f, "sort")) {
        int rev = 0; for (const char *q = f; *q; q++) if (q[0] == '-' && q[1] == 'r') rev = 1;
        for (int i = 1; i < n; i++) { int a = st[i], b = ln[i], j = i - 1; while (j >= 0 && lcmp(buf + st[j], ln[j], buf + a, b, rev) > 0) { st[j + 1] = st[j]; ln[j + 1] = ln[j]; j--; } st[j + 1] = a; ln[j + 1] = b; }
        for (int i = 0; i < n; i++) EMIT(buf + st[i], ln[i]);
    } else if (starts(f, "contar") || starts(f, "wc")) {
        int words = 0, in = 0; for (int i = 0; i < len; i++) { char c = buf[i]; if (c == ' ' || c == '\n' || c == '\t') in = 0; else if (!in) { in = 1; words++; } }
        char t[96], z[16]; ustrcpy(t, itoa_u(z, (u64)n), 96); ustrcat(t, " líneas · ", 96); ustrcat(t, itoa_u(z, (u64)words), 96); ustrcat(t, " palabras · ", 96); ustrcat(t, itoa_u(z, (u64)len), 96); ustrcat(t, " bytes", 96);
        EMIT(t, ustrlen(t));
    } else if (starts(f, "buscar") || starts(f, "grep")) {
        const char *q = f; while (*q && *q != ' ') q++; while (*q == ' ') q++; int ql = ustrlen(q);
        for (int i = 0; i < n; i++) { int hit = !ql; for (int k = 0; !hit && k + ql <= ln[i]; k++) { int m = 0; while (m < ql && ((buf[st[i] + k + m] | 32) == (q[m] | 32))) m++; if (m == ql) hit = 1; } if (hit) EMIT(buf + st[i], ln[i]); }
    } else if (starts(f, "primeras") || starts(f, "ultimas") || starts(f, "head") || starts(f, "tail")) {
        int last = f[0] == 'u' || f[0] == 't', k = 10; for (const char *q = f; *q; q++) if (*q >= '0' && *q <= '9') { k = 0; while (*q >= '0' && *q <= '9') k = k * 10 + *q++ - '0'; break; }
        int a = last ? (n > k ? n - k : 0) : 0, b = last ? n : (k < n ? k : n);
        for (int i = a; i < b; i++) EMIT(buf + st[i], ln[i]);
    } else return -1;
    #undef EMIT
    out[o] = 0; return o;
}
static int pipeline(struct win *w, struct term *t, const char *c) {      // 1 si era una tubería o una redirección
    int bar = -1, gt = -1;
    for (int i = 0; c[i]; i++) { if (c[i] == '|' && bar < 0) bar = i; if (c[i] == '>' && gt < 0) gt = i; }
    if (bar < 0 && gt < 0) return 0;
    if (bar < 0 && (starts(c, "eco ") || starts(c, "echo "))) return 0;  // «eco hola > a.txt» ya lo hace eco
    static char cmd[TC]; int k = 0; int end = bar >= 0 ? bar : gt; while (k < end && k < TC - 1) { cmd[k] = c[k]; k++; } while (k && cmd[k - 1] == ' ') k--; cmd[k] = 0;
    if (!cap) cap = ui_alloc(CAPMAX); static char *tmp; if (!tmp) tmp = ui_alloc(CAPMAX);
    if (!cap || !tmp) return 0;
    caplen = 0; cap[0] = 0; capping = 1; run(w, t, cmd); capping = 0;
    const char *p = c + end;
    while (*p == '|') {                                                    // cada filtro, en orden
        p++; char fl[TC]; int m = 0; while (*p && *p != '|' && *p != '>' && m < TC - 1) fl[m++] = *p++; while (m && fl[m - 1] == ' ') m--; fl[m] = 0;
        int r = filter(cap, caplen, fl, tmp);
        if (r < 0) { char e[TC + 40] = "Filtro desconocido: "; ustrcat(e, fl, TC + 40); tputs(t, e); tputs(t, "Filtros: ordenar [-r], contar, buscar <texto>, primeras [n], ultimas [n]"); return 1; }
        for (int i = 0; i <= r; i++) cap[i] = tmp[i]; caplen = r;
    }
    if (*p == '>') {                                                       // a un archivo (>> añade al final)
        int app = p[1] == '>'; p += app ? 2 : 1; while (*p == ' ') p++;
        char nm[96]; int m = 0; while (*p && *p != ' ' && m < 95) nm[m++] = *p++; nm[m] = 0;
        if (!nm[0]) { tputs(t, "Falta el nombre del archivo después de >"); return 1; }
        int e, f = fs_create(t->cwd, nm, 0, &e);
        if (f < 0 || e) { tputs(t, e ? fs_err(e) : "No se pudo crear."); return 1; }
        if (fs_write(f, cap, caplen, app)) tputs(t, "No queda memoria para archivos.");
        else { char z[16], msg[TC]; ustrcpy(msg, "Guardado en ", TC); ustrcat(msg, nm, TC); ustrcat(msg, " (", TC); ustrcat(msg, itoa_u(z, (u64)caplen), TC); ustrcat(msg, " bytes)", TC); tputs(t, msg); fs_mark_dirty(); }
        return 1;
    }
    while (caplen && cap[caplen - 1] == '\n') cap[--caplen] = 0;           // sin línea vacía al final
    if (!caplen) tputs(t, "(nada)"); else tputs_long(t, cap);
    return 1;
}
static void run(struct win *w, struct term *t, const char *c) {
    char b[128], n[24];
    while (*c == ' ') c++;
    if (!*c) return;
    if (!capping && pipeline(w, t, c)) return;
    if (glob_cmd(w, t, c)) return;
    if (fs_cmd(w, t, c)) return;
    if (starts(c, "ayuda") || starts(c, "help")) {
        tputs(t, "Archivos:  ls [-l] [-a] [ruta]  cd <ruta>  pwd  arbol  mkdir <carpeta>  touch <archivo>");
        tputs(t, "           cat <archivo>  rm [-r] <ruta>  mv <de> <a>  cp <de> <a>  espacio  disco");
        tputs(t, "           Comodines: cat *  rm *.txt  ls doc*   (se guarda solo en el disco)");
        tputs(t, "           eco <texto> > archivo   (>> para añadir al final)");
        tputs(t, "           buscar <texto> [carpeta]  contar <archivo>  primeras|ultimas <archivo> [n]  ordenar <archivo> [-r]  editar <archivo>");
        tputs(t, "Sistema:   info  cpu  memoria  hora  fecha  encendido  procesos  permisos  quien");
        tputs(t, "Utilidades: calc <cuenta>  temporizador <5 min> [motivo]  alarma <07:30> [motivo]");
        tputs(t, "           Tuberías: ls | ordenar -r · cat a.txt | buscar hola | contar · ls > lista.txt");
        tputs(t, "           historial  !! (repite)  !N  limpiar  abrir <app>  mei <pregunta>  js <código JavaScript>");
        tputs(t, "Energía:   reiniciar  apagar        Trucos: ↑↓ historial, Tab completa nombres");
    } else if (starts(c, "limpiar") || starts(c, "clear")) t->n = 0;
    else if (!ustrcmp_(c, "simular-fallo")) {               // para probar el guardián: la interfaz se cae a propósito
        logmsg("bega-ui: fallo simulado desde la Terminal\n");
        *(volatile int *)8 = 1;
    }
    else if (starts(c, "eco ") || starts(c, "echo ")) tputs(t, c + (c[1] == 'c' ? 4 : 5));
    else if (starts(c, "quien")) { ustrcpy(b, "Eres ", 128); ustrcat(b, info.user, 128); ustrcat(b, ". Sesion abierta con el llavero de Bega.", 128); tputs(t, b); }
    else if (starts(c, "mei ")) { mei_answer(c + 6, b, 128); tputs(t, b); }
    else if (starts(c, "js ") || !ustrcmp_(c, "js")) {          // JavaScript completo (QuickJS)
        static char out[2400];
        if (!c[2]) { tputs(t, "JavaScript completo (QuickJS). Ej: js [3,1,2].sort().map(x => x * 1.5)"); tputs(t, "Las variables se recuerdan entre órdenes: js let a = 2   y luego   js a ** 10"); return; }
        bjs_term_eval(c + 3, out, sizeof out);
        if (!out[0]) return;
        char line[TC]; int k = 0; const char *o = out;
        int multi = 0; for (const char *p = out; *p; p++) if (*p == '\n') multi = 1;
        if (!multi) { line[k++] = '='; line[k++] = ' '; }
        for (; ; o++) { if (!*o || *o == '\n' || k >= 88) { line[k] = 0; tputs(t, line); k = 0; if (!*o) break; if (*o != '\n') line[k++] = *o; continue; } line[k++] = *o; }
    }
    else if (starts(c, "abrir ")) {
        const char *a = c + 6;
        int id = starts(a, "arch") || starts(a, "fich") ? APP_FILES : starts(a, "aju") || starts(a, "conf") ? APP_SETTINGS : starts(a, "calc") ? APP_CALC : starts(a, "rel") || starts(a, "alar") ? APP_CLOCK : starts(a, "mon") ? APP_MONITOR : starts(a, "mei") ? APP_MEI : starts(a, "ace") ? APP_ABOUT : starts(a, "ter") ? APP_TERMINAL : starts(a, "web") || starts(a, "nav") ? APP_WEB : starts(a, "not") ? APP_NOTES : -1;
        if (id < 0) {                                       // si no, por el nombre de la app (sin tildes ni mayúsculas)
            extern int app_installed(int);
            for (int k = 0; k < APP_COUNT && id < 0; k++) {
                const char *nm = apps[k].name; int i = 0, j = 0, ok = 1;
                while (a[j] && a[j] != ' ' && ok) {
                    int cn = (u8)nm[i]; if (!cn) { ok = 0; break; }
                    if (cn == 0xC3) { cn = (u8)nm[i + 1]; i++; cn = cn == 0xA1 || cn == 0x81 ? 'a' : cn == 0xA9 || cn == 0x89 ? 'e' : cn == 0xAD || cn == 0x8D ? 'i' : cn == 0xB3 || cn == 0x93 ? 'o' : cn == 0xBA || cn == 0x9A ? 'u' : cn; }
                    int ca = (u8)a[j]; if (ca == 0xC3) { ca = (u8)a[j + 1]; j++; ca = ca == 0xA1 ? 'a' : ca == 0xA9 ? 'e' : ca == 0xAD ? 'i' : ca == 0xB3 ? 'o' : ca == 0xBA ? 'u' : ca; }
                    if ((cn | 32) != (ca | 32)) ok = 0;
                    i++; j++;
                }
                if (ok && j >= 3 && app_installed(k)) id = k;
            }
        }
        if (id < 0) tputs(t, "No conozco esa app. Prueba: archivos, música, agenda, notas, editor, reloj, monitor, web...");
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

// ---- Comandos de archivos y utilidades ----
static void arg2(const char *a, char *x, char *y) {             // "uno dos" → x, y
    int k = 0; while (*a == ' ') a++;
    while (*a && *a != ' ' && k < TC - 1) x[k++] = *a++; x[k] = 0;
    while (*a == ' ') a++; k = 0;
    while (*a && k < TC - 1) y[k++] = *a++; while (k && y[k - 1] == ' ') k--; y[k] = 0;
}
static void fmt_size(char *b, int n) {
    char x[24]; if (n < 1024) { ustrcpy(b, itoa_u(x, (u64)n), 24); ustrcat(b, " B", 24); }
    else { ustrcpy(b, itoa_u(x, (u64)(n / 1024)), 24); ustrcat(b, " KB", 24); }
}
static void tree(struct term *t, int dir, int depth) {
    int kids[64], n = fs_children(dir, kids, 64);
    for (int i = 0; i < n && t->n < TL - 1; i++) {
        char line[TC] = ""; for (int d = 0; d < depth && d < 10; d++) ustrcat(line, "   ", TC);
        ustrcat(line, i == n - 1 ? "`-- " : "|-- ", TC); ustrcat(line, fs_node(kids[i])->name, TC); if (fs_node(kids[i])->dir) ustrcat(line, "/", TC);
        tputs(t, line);
        if (fs_node(kids[i])->dir && depth < 6) tree(t, kids[i], depth + 1);
    }
}
static int target_for(struct term *t, const char *src, const char *dst, int *np, char *name) {   // mv/cp: destino
    int d = fs_lookup(t->cwd, dst);
    if (d >= 0 && fs_node(d)->dir) {                             // a una carpeta: mismo nombre
        int s = ustrlen(src); while (s > 0 && src[s - 1] == '/') s--; int b = s; while (b > 0 && src[b - 1] != '/') b--;
        int k = 0; for (int i = b; i < s && k < FS_NAME - 1; i++) name[k++] = src[i]; name[k] = 0;
        *np = d; return 1;
    }
    return fs_split(t->cwd, dst, np, name);
}
static int has_redirect(const char *c) { for (; *c; c++) if (*c == '>') return 1; return 0; }
static int has_op(const char *c) { for (; *c; c++) if (*c == '+' || *c == '-' || *c == '*' || *c == '/' || *c == '%' || *c == 'x') return 1; return 0; }
// buscar <texto> [carpeta]: dentro de los archivos de texto, con el número de línea
static int grep_n;
static void grep_dir(struct term *t, int dir, const char *q, int depth) {
    int k[160]; int n = fs_children(dir, k, 160); int ql = ustrlen(q);
    for (int i = 0; i < n && grep_n < 40; i++) {
        struct fnode *f = fs_node(k[i]); if (!f || f->name[0] == '.') continue;
        if (f->dir) { if (depth < 6) grep_dir(t, k[i], q, depth + 1); continue; }
        if (!f->data || f->size > 2000000) continue;
        int bin = 0; for (int j = 0; j < f->size && j < 256; j++) { u8 c = (u8)f->data[j]; if (c < 9 || (c > 13 && c < 32)) { bin = 1; break; } } if (bin) continue;
        int line = 1, ls = 0;
        for (int j = 0; j <= f->size - ql && grep_n < 40; j++) {
            if (f->data[j] == '\n') { line++; ls = j + 1; continue; }
            int m = 0; while (m < ql && ((f->data[j + m] | 32) == (q[m] | 32))) m++;
            if (m == ql) {
                char p[160], b[TC], z[12]; fs_path(k[i], p, 160);
                ustrcpy(b, p, TC); ustrcat(b, ":", TC); ustrcat(b, itoa_u(z, (u64)line), TC); ustrcat(b, ": ", TC);
                int bl = ustrlen(b); for (int x = ls; x < f->size && f->data[x] != '\n' && bl < TC - 2; x++) b[bl++] = f->data[x] == '\t' ? ' ' : f->data[x]; b[bl] = 0;
                tputs(t, b); grep_n++;
                while (j < f->size && f->data[j] != '\n') j++; line++; ls = j + 1;
            }
        }
    }
}
static int fs_cmd(struct win *w, struct term *t, const char *c) {
    if (starts(c, "buscar ") || starts(c, "grep ")) {
        const char *q = c + (c[0] == 'b' ? 7 : 5); char qq[64]; int k = 0; while (*q == ' ') q++;
        int dir = t->cwd; while (q[k] && q[k] != ' ' && k < 63) { qq[k] = q[k]; k++; } qq[k] = 0;
        if (q[k] == ' ') { int d = fs_lookup(t->cwd, q + k + 1); if (d >= 0) dir = d; else { tputs(t, "No existe esa carpeta."); return 1; } }
        if (!qq[0]) { tputs(t, "Uso: buscar <texto> [carpeta]"); return 1; }
        grep_n = 0; grep_dir(t, dir, qq, 0);
        if (!grep_n) tputs(t, "No aparece en ningún archivo de texto."); else if (grep_n >= 40) tputs(t, "(hay más; se muestran las 40 primeras)");
        return 1;
    }
    if (starts(c, "contar ") || starts(c, "wc ")) {
        const char *a = c + (c[0] == 'c' ? 7 : 3); while (*a == ' ') a++;
        int f = fs_lookup(t->cwd, a); struct fnode *n = f >= 0 ? fs_node(f) : 0;
        if (!n || n->dir) { tputs(t, "No existe ese archivo."); return 1; }
        int lines = 0, words = 0, inw = 0; for (int i = 0; i < n->size; i++) { char ch = n->data[i]; if (ch == '\n') lines++; if (ch == ' ' || ch == '\n' || ch == '\t') inw = 0; else if (!inw) { inw = 1; words++; } }
        if (n->size && n->data[n->size - 1] != '\n') lines++;
        char b[TC], z[16]; ustrcpy(b, itoa_u(z, (u64)lines), TC); ustrcat(b, " líneas · ", TC); ustrcat(b, itoa_u(z, (u64)words), TC); ustrcat(b, " palabras · ", TC); ustrcat(b, itoa_u(z, (u64)n->size), TC); ustrcat(b, " bytes", TC);
        tputs(t, b); return 1;
    }
    if (starts(c, "editar ") || starts(c, "nano ")) {             // editar <archivo>: lo abre en el Editor (y lo crea si no existe)
        const char *a = c + (c[0] == 'e' ? 7 : 5); while (*a == ' ') a++;
        int e2, f = fs_lookup(t->cwd, a); if (f < 0) f = fs_create(t->cwd, a, 0, &e2);
        if (f < 0 || fs_node(f)->dir) { tputs(t, "No se puede abrir eso en el Editor."); return 1; }
        editor_open_node(f); return 1;
    }
    if (starts(c, "ordenar ") || starts(c, "sort ")) {            // ordenar <archivo> [-r]: líneas en orden alfabético
        const char *a = c + (c[0] == 'o' ? 8 : 5); while (*a == ' ') a++;
        char nm[96]; int k = 0; while (a[k] && a[k] != ' ' && k < 95) { nm[k] = a[k]; k++; } nm[k] = 0;
        int rev = a[k] == ' ' && a[k + 1] == '-' && a[k + 2] == 'r';
        int f = fs_lookup(t->cwd, nm); struct fnode *n = f >= 0 ? fs_node(f) : 0;
        if (!n || n->dir) { tputs(t, "No existe ese archivo."); return 1; }
        static int st[400], ln[400]; int cnt = 0, s0 = 0;
        for (int i = 0; i <= n->size && cnt < 400; i++) if (i == n->size || n->data[i] == '\n') { if (i > s0 || i < n->size) { st[cnt] = s0; ln[cnt] = i - s0; cnt++; } s0 = i + 1; }
        for (int i = 1; i < cnt; i++) {                         // inserción, sin distinguir mayúsculas
            int ks = st[i], kl = ln[i], j = i - 1;
            while (j >= 0) {
                int r = 0, m = ln[j] < kl ? ln[j] : kl;
                for (int q = 0; q < m && !r; q++) { int x = n->data[st[j] + q], y = n->data[ks + q]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; r = x - y; }
                if (!r) r = ln[j] - kl;
                if (rev ? r >= 0 : r <= 0) break;
                st[j + 1] = st[j]; ln[j + 1] = ln[j]; j--;
            }
            st[j + 1] = ks; ln[j + 1] = kl;
        }
        char b[TC];
        for (int i = 0; i < cnt; i++) { int l = ln[i] < TC - 1 ? ln[i] : TC - 1; for (int q = 0; q < l; q++) b[q] = n->data[st[i] + q] == '\t' ? ' ' : n->data[st[i] + q]; b[l] = 0; tputs(t, b); }
        if (!cnt) tputs(t, "(archivo vacío)");
        return 1;
    }
    if (starts(c, "primeras ") || starts(c, "ultimas ") || starts(c, "head ") || starts(c, "tail ")) {
        int last = c[0] == 'u' || c[0] == 't'; const char *a = c; while (*a && *a != ' ') a++; while (*a == ' ') a++;
        int nl = 10; char nm[96]; int k = 0; while (a[k] && a[k] != ' ' && k < 95) { nm[k] = a[k]; k++; } nm[k] = 0;
        if (a[k] == ' ') { int v = 0; for (const char *p = a + k + 1; *p >= '0' && *p <= '9'; p++) v = v * 10 + *p - '0'; if (v > 0 && v < 200) nl = v; }
        int f = fs_lookup(t->cwd, nm); struct fnode *n = f >= 0 ? fs_node(f) : 0;
        if (!n || n->dir) { tputs(t, "No existe ese archivo."); return 1; }
        int start = 0;
        if (last) { int cnt = 0; start = n->size; if (start && n->data[start - 1] == '\n') start--; while (start > 0) { if (n->data[start - 1] == '\n' && ++cnt == nl) break; start--; } }
        int shown = 0; char b[TC]; int bl = 0;
        for (int i = start; i < n->size && shown < nl; i++) { if (n->data[i] == '\n' || bl >= TC - 2) { b[bl] = 0; tputs(t, b); bl = 0; shown++; if (n->data[i] != '\n') b[bl++] = n->data[i]; } else b[bl++] = n->data[i] == '\t' ? ' ' : n->data[i]; }
        if (bl && shown < nl) { b[bl] = 0; tputs(t, b); }
        return 1;
    }
    char a[TC], b[TC], line[TC + 64], n[24];
    (void)w;
    if (!ustrcmp_(c, "pwd")) { fs_path(t->cwd, line, TC); tputs(t, line); return 1; }
    if (!ustrcmp_(c, "whoami")) { tputs(t, info.user[0] ? info.user : "arnau"); return 1; }
    if (starts(c, "cd") && (c[2] == 0 || c[2] == ' ')) {
        arg2(c + 2, a, b);
        int d = a[0] ? fs_lookup(t->cwd, a) : fs_home();
        if (d < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); }
        else if (!fs_node(d)->dir) { ustrcpy(line, a, TC); ustrcat(line, " es un archivo, no una carpeta.", TC); tputs(t, line); }
        else t->cwd = d;
        return 1;
    }
    if ((starts(c, "ls") && (c[2] == 0 || c[2] == ' ')) || (starts(c, "dir") && (c[3] == 0 || c[3] == ' '))) {
        const char *r = c + (c[0] == 'l' ? 2 : 3); int lng = 0;
        int all = 0; while (*r == ' ') r++;
        while (r[0] == '-') { r++; while (*r && *r != ' ') { if (*r == 'l') lng = 1; else if (*r == 'a') all = 1; r++; } while (*r == ' ') r++; }   // -l, -a, -la

        arg2(r, a, b);
        int d = a[0] ? fs_lookup(t->cwd, a) : t->cwd;
        if (d < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); return 1; }
        if (!fs_node(d)->dir) { tputs(t, fs_node(d)->name); return 1; }
        int kids[128], k = fs_children(d, kids, 128);
        if (!all) { int m = 0; for (int i = 0; i < k; i++) if (fs_node(kids[i])->name[0] != '.') kids[m++] = kids[i]; k = m; }   // ocultos: ls -a
        if (!k) { tputs(t, "(carpeta vacía)"); return 1; }
        if (lng) {
            for (int i = 0; i < k; i++) {
                struct fnode *f = fs_node(kids[i]); char sz[24];
                if (f->dir) ustrcpy(sz, "carpeta", 24); else fmt_size(sz, f->size);
                ustrcpy(line, "  ", TC); ustrcat(line, sz, TC); while (ustrlen(line) < 14) ustrcat(line, " ", TC);
                ustrcat(line, f->name, TC); if (f->dir) ustrcat(line, "/", TC); tputs(t, line);
            }
        } else {                                                 // en columnas
            line[0] = 0;
            for (int i = 0; i < k; i++) {
                char nm[64]; ustrcpy(nm, fs_node(kids[i])->name, 60); if (fs_node(kids[i])->dir) ustrcat(nm, "/", 64);
                if (capping) { tputs(t, nm); continue; }               // en una tubería: un nombre por línea
                if (ustrlen(line) + ustrlen(nm) > 84) { tputs(t, line); line[0] = 0; }
                ustrcat(line, nm, TC); int pad = 20 - (ustrlen(nm) % 20); for (int q = 0; q < pad && pad < 20; q++) ustrcat(line, " ", TC); if (pad == 20) ustrcat(line, "  ", TC);
            }
            if (line[0]) tputs(t, line);
        }
        return 1;
    }
    if (starts(c, "arbol") || starts(c, "tree")) { fs_path(t->cwd, line, TC); tputs(t, line); tree(t, t->cwd, 0); return 1; }
    if (starts(c, "mkdir ") || starts(c, "touch ")) {
        int dir = c[0] == 'm'; arg2(c + 6, a, b);
        if (!a[0]) { tputs(t, dir ? "Uso: mkdir <carpeta>" : "Uso: touch <archivo>"); return 1; }
        int e; fs_create(t->cwd, a, dir, &e); if (e) tputs(t, fs_err(e));
        return 1;
    }
    if (!ustrcmp_(c, "cat")) { tputs(t, "Uso: cat <archivo>   (cat * para todos)"); return 1; }
    if (starts(c, "cat ")) {
        arg2(c + 4, a, b); int f = fs_lookup(t->cwd, a);
        if (f < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); }
        else if (fs_node(f)->dir) tputs(t, "Es una carpeta. Usa ls para ver qué hay dentro.");
        else if (!fs_node(f)->size) tputs(t, "(archivo vacío)");
        else tputs_long(t, fs_node(f)->data);
        return 1;
    }
    if (starts(c, "rm ") || starts(c, "rmdir ")) {
        const char *r = c + (c[2] == ' ' ? 3 : 6); int rec = 0; while (*r == ' ') r++;
        if (r[0] == '-' && r[1] == 'r') { rec = 1; r += 2; }
        arg2(r, a, b); int f = fs_lookup(t->cwd, a);
        if (f < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); return 1; }
        int e = fs_remove(f, rec);
        if (e == -1) tputs(t, "La carpeta no está vacía. Usa rm -r para borrarla con todo lo que tiene.");
        else if (e) tputs(t, "Eso no se puede borrar (carpeta del sistema o tu carpeta personal).");
        return 1;
    }
    if (starts(c, "mv ") || starts(c, "cp ")) {
        int mv = c[0] == 'm'; arg2(c + 3, a, b);
        if (!a[0] || !b[0]) { tputs(t, mv ? "Uso: mv <origen> <destino>" : "Uso: cp <origen> <destino>"); return 1; }
        int f = fs_lookup(t->cwd, a), np; char nm[FS_NAME];
        if (f < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); return 1; }
        if (!target_for(t, a, b, &np, nm)) { tputs(t, "Destino no válido."); return 1; }
        int e = mv ? fs_move(f, np, nm) : fs_copy(f, np, nm);
        if (e == -1) tputs(t, "Ya existe algo con ese nombre en el destino.");
        else if (e == -3) tputs(t, "No puedes mover una carpeta dentro de sí misma.");
        else if (e) tputs(t, "No se puede (solo lectura o sin sitio).");
        return 1;
    }
    if ((starts(c, "eco ") || starts(c, "echo ")) && (has_redirect(c))) {
        const char *txt = c + (c[1] == 'c' ? 4 : 5);
        int gt = 0; while (txt[gt] && txt[gt] != '>') gt++;
        int app = txt[gt + 1] == '>';
        char body[TC]; int k = 0; for (int i = 0; i < gt && k < TC - 2; i++) body[k++] = txt[i];
        while (k && body[k - 1] == ' ') k--;
        if (k >= 2 && (body[0] == '"' || body[0] == '\'') && body[k - 1] == body[0]) { for (int i = 1; i < k - 1; i++) body[i - 1] = body[i]; k -= 2; }
        body[k++] = '\n'; body[k] = 0;
        arg2(txt + gt + 1 + app, a, b);
        if (!a[0]) { tputs(t, "Falta el nombre del archivo después de >"); return 1; }
        int e, f = fs_create(t->cwd, a, 0, &e);
        if (f < 0 || e) { tputs(t, e ? fs_err(e) : "No se pudo crear."); return 1; }
        if (fs_write(f, body, k, app)) tputs(t, "No queda memoria para archivos.");
        return 1;
    }
    if (starts(c, "espacio") || starts(c, "df")) {
        int fi, di, by; int used = fs_count(&fi, &di, &by);
        ustrcpy(line, itoa_u(n, (u64)fi), TC); ustrcat(line, " archivos, ", TC); ustrcat(line, itoa_u(n, (u64)di), TC);
        ustrcat(line, " carpetas, ", TC); ustrcat(line, itoa_u(n, (u64)by), TC); ustrcat(line, " bytes de texto (", TC);
        ustrcat(line, itoa_u(n, (u64)(used / 1024)), TC); ustrcat(line, " KB de 4096 KB usados).", TC);
        tputs_long(t, line); { char ds[120]; fs_disk_status(ds, 120); tputs(t, ds); } return 1;
    }
    if (starts(c, "guardar") || starts(c, "sync")) { int r = fs_save(); tputs(t, r == 0 ? "Guardado en el disco." : r == -1 ? "No hay disco donde guardar (o es de solo lectura)." : r == -2 ? "No cabe: hay demasiados datos." : "Error al escribir en el disco."); return 1; }
    if (starts(c, "disco")) { char ds[120]; fs_disk_status(ds, 120); tputs(t, ds); return 1; }
    if (starts(c, "fecha") || starts(c, "date")) { char h[16], d[64]; clock_str(h, 1); date_str(d); ustrcpy(line, d, TC); ustrcat(line, ", ", TC); ustrcat(line, h, TC); tputs(t, line); return 1; }
    if (starts(c, "historial") || starts(c, "history")) {
        int lo = t->nh > 16 ? t->nh - 16 : 0;
        for (int i = lo; i < t->nh; i++) { ustrcpy(line, "  ", TC); ustrcat(line, itoa_u(n, (u64)(i + 1)), TC); ustrcat(line, "  ", TC); ustrcat(line, t->hist[i % 16], TC); tputs(t, line); }
        return 1;
    }
    if (starts(c, "calc ") || (c[0] >= '0' && c[0] <= '9' && has_op(c))) {   // calc 12,5*7 (o escribir la cuenta directamente)
        char out[80]; calc_eval(c[0] == 'c' ? c + 5 : c, out, 80);
        ustrcpy(line, "= ", TC); ustrcat(line, out, TC); tputs(t, line); return 1;
    }
    if (starts(c, "temporizador") || starts(c, "timer")) {
        char q[TC + 16] = "temporizador "; ustrcat(q, c + (c[1] == 'e' ? 12 : 5), TC + 16);
        char out[160]; mei_answer(q, out, 160);
        if (starts(out, "Hecho")) tputs(t, out); else tputs(t, "Uso: temporizador 5 min [motivo]   (también 30 s, 2 horas)");
        return 1;
    }
    if (starts(c, "alarma")) {                                 // alarma 07:30 [motivo]
        arg2(c + 6, a, b);
        int hh = 0, mm = 0, i = 0, ok = 0;
        while (a[i] >= '0' && a[i] <= '9') { hh = hh * 10 + a[i++] - '0'; ok = 1; }
        if (a[i] == ':' || a[i] == '.' || a[i] == 'h') { i++; while (a[i] >= '0' && a[i] <= '9') mm = mm * 10 + a[i++] - '0'; }
        if (!ok || hh > 23 || mm > 59) { tputs(t, "Uso: alarma 07:30 [motivo]"); return 1; }
        char now[16]; clock_str(now, 1);
        int ns = ((now[0] - '0') * 10 + now[1] - '0') * 3600 + ((now[3] - '0') * 10 + now[4] - '0') * 60 + (now[6] - '0') * 10 + now[7] - '0';
        int target = hh * 3600 + mm * 60, d = target - ns; if (d <= 0) d += 86400;
        char q[TC + 40] = "alarma en "; ustrcat(q, itoa_u(n, (u64)d), TC + 40); ustrcat(q, " segundos ", TC + 40); ustrcat(q, b[0] ? b : "Alarma", TC + 40);
        char out[160]; mei_answer(q, out, 160);
        ustrcpy(line, "Alarma puesta para las ", TC); ustrcat(line, a, TC); ustrcat(line, " (", TC); ustrcat(line, out + (starts(out, "Hecho. ") ? 7 : 0), TC); ustrcat(line, ")", TC);
        tputs(t, line); return 1;
    }
    return 0;
}
void term_key(struct win *w, int cp, int code) {
    struct term *t = cur_term(w); if (!t) return;
    t->sb = 0;
    if (code == K_ENTER) {
        if (t->in[0] == '!' && t->nh) {                         // !! repite la última orden, !N la número N del historial
            int idx = -1, lo = t->nh > 16 ? t->nh - 16 : 0;
            if (t->in[1] == '!' && !t->in[2]) idx = t->nh - 1;
            else if (t->in[1] >= '1' && t->in[1] <= '9') { int v = 0; for (const char *p = t->in + 1; *p >= '0' && *p <= '9'; p++) v = v * 10 + *p - '0'; if (v >= lo + 1 && v <= t->nh) idx = v - 1; }
            if (idx >= 0) { ustrcpy(t->in, t->hist[idx % 16], TC); t->inlen = ustrlen(t->in); }
        }
        char line[TC + 160]; term_prompt(t, line, 160); ustrcat(line, " ", TC + 160); ustrcat(line, t->in, TC + 160);
        tputs(t, line);
        if (t->in[0] && (!t->nh || ustrcmp_(t->hist[(t->nh - 1) % 16], t->in))) { ustrcpy(t->hist[t->nh % 16], t->in, TC); t->nh++; }
        t->hpos = t->nh;
        run(w, t, t->in);
        t->inlen = 0; t->in[0] = 0;
    } else if (code == K_UP || code == K_DOWN) {                  // historial con las flechas
        int lo = t->nh > 16 ? t->nh - 16 : 0;
        if (code == K_UP && t->hpos > lo) t->hpos--;
        else if (code == K_DOWN && t->hpos < t->nh) t->hpos++;
        if (t->hpos < t->nh) ustrcpy(t->in, t->hist[t->hpos % 16], TC); else t->in[0] = 0;
        t->inlen = ustrlen(t->in);
    } else if (code == K_TAB) term_complete(t);
    else if (code == K_BACKSPACE) utf8_backspace(t->in, &t->inlen);
    else if (cp >= 32) utf8_put(t->in, &t->inlen, TC - 4, cp);
    damage_win(w);
}

// =================== Monitor ===================
#define HIST 60
struct mon { u8 hist[HIST]; int nh; u8 core[8][HIST]; int ap[APP_COUNT], nap; };
#define MON_LW 600
void mon_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct mon)); }
void mon_tick(struct win *w) {
    struct mon *m = w->state;
    int avg = 0;
    for (u32 i = 0; i < info.ncpu && i < 16; i++) avg += cpu_pct[i];
    avg /= info.ncpu ? (int)info.ncpu : 1;
    if (m->nh == HIST) { for (int i = 1; i < HIST; i++) { m->hist[i - 1] = m->hist[i]; for (int c = 0; c < 8; c++) m->core[c][i - 1] = m->core[c][i]; } m->nh--; }
    for (u32 c = 0; c < info.ncpu && c < 8; c++) m->core[c][m->nh] = (u8)cpu_pct[c];
    m->hist[m->nh++] = (u8)avg;
    damage_win(w);
}
void mon_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mon *m = w->state;
    char b[96], n[24];
    fill(s, x, y, ww, hh, C_PANEL);
    {   // derecha: las apps abiertas, con botón para cerrarlas
        extern int ui_open_apps(int *out, int max);
        int rx = x + MON_LW, rw = ww - MON_LW - 16;
        rrect(s, rx, y + 12, rw, hh - 28, 14, C_PANEL2, 255);
        text(s, &B16, rx + 16, y + 28, "Apps abiertas", C_TXT);
        m->nap = ui_open_apps(m->ap, APP_COUNT);
        ustrcpy(b, itoa_u(n, (u64)m->nap), 96); text(s, &F16, rx + rw - 16 - text_w(&F16, b), y + 28, b, C_TXT3);
        for (int i = 0; i < m->nap && i < 12; i++) {
            int ry = y + 60 + i * 42;
            icon(s, m->ap[i] + 1, rx + 14, ry, 30);
            text(s, &F16, rx + 54, ry + 6, apps[m->ap[i]].name, C_TXT);
            if (m->ap[i] != APP_MONITOR) { rrect(s, rx + rw - 86, ry + 2, 72, 28, 10, C_PANEL, 255); text_c(s, &F16, rx + rw - 50, ry + 7, "Cerrar", C_TXT); }
        }
        text(s, &F16, rx + 16, y + hh - 46, "Cerrar no borra nada guardado.", C_TXT3);
    }
    ww = MON_LW;
    int yy = y + 16;
    text(s, &B16, x + 18, yy, "Procesador", C_TXT);
    ustrcpy(b, itoa_u(n, info.ncpu), 96); ustrcat(b, " núcleos", 96);
    text(s, &F16, x + ww - 18 - text_w(&F16, b), yy, b, C_TXT3);
    yy += 30;
    for (u32 i = 0; i < info.ncpu && i < 8; i++, yy += 24) {
        ustrcpy(b, "Núcleo ", 96); ustrcat(b, itoa_u(n, i), 96);
        text(s, &F16, x + 18, yy, b, C_TXT2);
        int bw = ww - 190, gx = x + 110;                       // historia de cada núcleo (últimos 60 s)
        rrect(s, gx, yy + 1, bw, 18, 5, C_PANEL2, 255);
        for (int k = 0; k < m->nh; k++) { int v = m->core[i][k] * 16 / 100; if (v > 0) fill(s, gx + 2 + k * (bw - 4) / HIST, yy + 18 - v, (bw - 4) / HIST, v, mix(C_HOVER, C_TXT2, 120 + k * 135 / HIST)); }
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

void mon_click(struct win *w, int x, int y) {
    struct mon *m = w->state; int rw = apps[APP_MONITOR].w - MON_LW - 16;
    if (x < MON_LW + rw - 86 || x > MON_LW + rw - 14 || y < 60) return;
    int i = (y - 60) / 42; if (i < 0 || i >= m->nap || (y - 60) % 42 > 32) return;
    if (m->ap[i] != APP_MONITOR) { win_close(m->ap[i]); damage_win(w); }
}

// =================== Mei (ventana de chat) ===================
#define BM 24
struct mei { char msg[BM][320]; u8 who[BM]; int n; char in[120]; int inlen; };
static void bpush(struct mei *b, int who, const char *t) {
    if (b->n == BM) { for (int i = 1; i < BM; i++) { ustrcpy(b->msg[i - 1], b->msg[i], 320); b->who[i - 1] = b->who[i]; } b->n--; }
    ustrcpy(b->msg[b->n], t, 320); b->who[b->n++] = (u8)who;
}
static struct win *mei_win;
static u64 mei_t_answer, mei_t_key;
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
    char out[320];
    bpush(b, 1, q);
    mei_answer(q, out, 320);
    bpush(b, 0, out);
    mei_t_answer = bega_time() / 1000000;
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
// ---- Mei con interfaz tipo «Jarvis»: núcleo de anillos animados, datos del sistema
//      alrededor y respuestas que se escriben solas. Todo dibujado aquí, sin imágenes.
double sin(double); double cos(double); double sqrt(double);
extern int cpu_pct[16];
#define JC 0x4FD8FF                                 // cian de la interfaz
static void dot(Surf *s, double x, double y, double r, u32 c, int a) {   // punto con bordes suaves
    int x0 = (int)(x - r - 1), x1 = (int)(x + r + 1), y0 = (int)(y - r - 1), y1 = (int)(y + r + 1);
    for (int yy = y0; yy <= y1; yy++) for (int xx = x0; xx <= x1; xx++) {
        if (xx < s->cx0 || yy < s->cy0 || xx >= s->cx1 || yy >= s->cy1) continue;
        double dx = xx + 0.5 - x, dy = yy + 0.5 - y, d = sqrt(dx * dx + dy * dy);
        double k = r + 0.5 - d; if (k <= 0) continue; if (k > 1) k = 1;
        int al = (int)(a * k); u32 *p = s->px + (long)yy * s->stride + xx; *p = mix(*p, c, al);
    }
}
static void arc(Surf *s, double cx, double cy, double r, double a0, double a1, double th, u32 c, int a) {
    double len = (a1 - a0) * r; int n = (int)(len / 1.2) + 2;
    for (int i = 0; i <= n; i++) { double t = a0 + (a1 - a0) * i / n; dot(s, cx + r * cos(t), cy + r * sin(t), th / 2, c, a); }
}
static void glow(Surf *s, int cx, int cy, int r, u32 c, int a) {          // resplandor redondo
    for (int yy = cy - r; yy <= cy + r; yy++) for (int xx = cx - r; xx <= cx + r; xx++) {
        if (xx < s->cx0 || yy < s->cy0 || xx >= s->cx1 || yy >= s->cy1) continue;
        int dx = xx - cx, dy = yy - cy, d2 = dx * dx + dy * dy; if (d2 > r * r) continue;
        int k = a * (r * r - d2) / (r * r); k = k * k / 255;
        u32 *p = s->px + (long)yy * s->stride + xx; *p = mix(*p, c, k);
    }
}
static void spaced(Surf *s, int x, int y, const char *t, u32 c, int gap) {  // texto con letras separadas
    char ch[2] = { 0, 0 };
    for (int i = 0; t[i]; i++) { int l = 1; while (((u8)t[i + l] & 0xC0) == 0x80) l++; char cb[5]; for (int k = 0; k < l && k < 4; k++) cb[k] = t[i + k]; cb[l < 4 ? l : 4] = 0; text(s, &F16, x, y, cb, c); x += text_w(&F16, cb) + gap; i += l - 1; } (void)ch;
}
static int spaced_w(const char *t, int gap) { int w = 0; for (int i = 0; t[i]; i++) { int l = 1; while (((u8)t[i + l] & 0xC0) == 0x80) l++; char cb[5]; for (int k = 0; k < l && k < 4; k++) cb[k] = t[i + k]; cb[l < 4 ? l : 4] = 0; w += text_w(&F16, cb) + gap; i += l - 1; } return w; }
static void core(Surf *s, int cx, int cy, double t, int busy) {
    double sp = busy ? 2.4 : 1.0;
    glow(s, cx, cy, 120, JC, busy ? 40 : 26);
    arc(s, cx, cy, 104, 0, 6.2832, 1, JC, 50);
    for (int i = 0; i < 60; i++) {                                         // marcas que giran despacio
        double an = i * 6.2832 / 60 + t * 0.08;
        double r0 = i % 5 ? 96 : 92;
        for (double r = r0; r < 100; r += 1) dot(s, cx + r * cos(an), cy + r * sin(an), 0.6, JC, i % 5 ? 90 : 170);
    }
    for (int k = 0; k < 3; k++) { double b = t * 0.9 * sp + k * 2.0944; arc(s, cx, cy, 84, b, b + 1.35, 3.2, JC, 210); }
    for (int k = 0; k < 2; k++) { double b = -t * 1.5 * sp + k * 3.1416; arc(s, cx, cy, 70, b, b + 2.2, 1.6, 0xBFF4FF, 160); }
    for (int k = 0; k < 6; k++) { double b = t * 2.6 * sp + k * 1.0472; arc(s, cx, cy, 57, b, b + 0.55, 4, JC, 120); }
    double pulse = 0.5 + 0.5 * sin(t * (busy ? 7 : 2.2));
    arc(s, cx, cy, 44, 0, 6.2832, 1.4, JC, 90 + (int)(pulse * 80));
    glow(s, cx, cy, 34, JC, 120 + (int)(pulse * 90));
    glow(s, cx, cy, 18, 0xE8FBFF, 200);
    dot(s, cx, cy, 7, 0xFFFFFF, 255);
}
// ---- Mei, estilo Siri: una esfera de luz que respira, la respuesta grande y limpia ----
void rp_text(Surf *s, int face, int px, float x, int y, const char *t, int n, u32 col, float lsp);
float rl_text_w(int face, int px, const char *t, int n, float lsp);
int bf_face(int family, int bold, int italic);
static void orb(Surf *s, int cx, int cy, double R, double t, int busy) {
    static const u32 OC[4] = { 0xFF2D95, 0x8E5CFF, 0x2D8CFF, 0x3DF5FF };   // rosa, violeta, azul, cian
    double sp = busy ? 2.2 : 0.7, bx[4], by[4];
    for (int k = 0; k < 4; k++) { double a = t * sp * (0.9 + 0.23 * k) + k * 1.57; bx[k] = cx + R * 0.34 * cos(a); by[k] = cy + R * 0.34 * sin(a * 1.31 + k); }
    int r0 = (int)(R * 1.6);
    for (int yy = cy - r0; yy <= cy + r0; yy++) {
        if (yy < s->cy0 || yy >= s->cy1) continue;
        u32 *row = s->px + (long)yy * s->stride;
        for (int xx = cx - r0; xx <= cx + r0; xx++) {
            if (xx < s->cx0 || xx >= s->cx1) continue;
            double dx = xx + 0.5 - cx, dy = yy + 0.5 - cy, d = sqrt(dx * dx + dy * dy);
            double halo = d > R ? (R * 1.6 - d) / (R * 0.6) : 1; if (halo <= 0) continue;
            double rr = 0, gg = 0, bb = 0;
            for (int k = 0; k < 4; k++) {
                double ex = xx + 0.5 - bx[k], ey = yy + 0.5 - by[k], q = (ex * ex + ey * ey) / (R * R * 0.55);
                double w = q < 3 ? 1 / (1 + q * q * 2.2) : 0; if (w <= 0) continue;
                rr += (OC[k] >> 16 & 255) * w; gg += (OC[k] >> 8 & 255) * w; bb += (OC[k] & 255) * w;
            }
            double in = d < R ? 1 : 0, edge = d < R - 1.2 ? 1 : d < R ? R - d : 0;
            double core = d < R ? 1 - d / R : 0; core = core * core * core;          // brillo blanco en el centro
            double k = in ? edge : halo * halo * 0.35;
            rr = rr * 0.95 + 255 * core * 0.5; gg = gg * 0.95 + 255 * core * 0.5; bb = bb * 0.95 + 255 * core * 0.5;
            if (rr > 255) rr = 255; if (gg > 255) gg = 255; if (bb > 255) bb = 255;
            u32 c = (u32)rr << 16 | (u32)gg << 8 | (u32)bb, o = row[xx];
            int al = (int)(k * 255); if (al <= 0) continue;
            if (!in) {                                                                // el halo suma luz
                u32 r2 = (o >> 16 & 255) + ((u32)rr * al >> 9), g2 = (o >> 8 & 255) + ((u32)gg * al >> 9), b2 = (o & 255) + ((u32)bb * al >> 9);
                row[xx] = (r2 > 255 ? 255 : r2) << 16 | (g2 > 255 ? 255 : g2) << 8 | (b2 > 255 ? 255 : b2);
            } else row[xx] = mix(o, c, al > 255 ? 255 : al);
        }
    }
}
// texto con las letras vectoriales, partido en líneas de como mucho «maxw» píxeles; devuelve el alto
static int vwrap(Surf *s, int face, int px, int x, int y, int maxw, const char *t, u32 col, int center, int draw, int lh) {
    int n = ustrlen(t), st = 0, lines = 0;
    while (st < n) {
        while (st < n && t[st] == ' ') st++;
        int best = st, i = st;
        while (i <= n) {
            int e = i; while (e < n && t[e] != ' ') e++;
            if (rl_text_w(face, px, t + st, e - st, 0) > maxw && best > st) break;
            best = e; i = e + 1; if (e >= n) break;
        }
        if (best == st) { best = st + 1; while (best < n && rl_text_w(face, px, t + st, best - st, 0) < maxw) best++; }
        if (draw) { float w = rl_text_w(face, px, t + st, best - st, 0); rp_text(s, face, px, center ? x + (maxw - w) / 2 : (float)x, y + lines * lh + px, t + st, best - st, 0xFF000000u | col, 0); }
        lines++; st = best;
    }
    return lines * lh;
}
void mei_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mei *b = w->state;
    u64 now = bega_time() / 1000000;
    double t = now / 1000.0;
    int busy = now - mei_t_answer < 1400, typing = now - mei_t_key < 700;
    vgrad(s, x, y, ww, hh, 0x050507, 0x0E0E14);
    int cx = x + ww / 2, cy = y + 150;
    double R = 58 + (busy ? 10 + 6 * sin(t * 7) : typing ? 6 : 3 * sin(t * 1.6));   // respira; al pensar se agranda y late
    orb(s, cx, cy, R, t, busy || typing);
    int fr = bf_face(0, 0, 0), fb = bf_face(0, 1, 0);
    const char *st = busy ? "Pensando…" : typing ? "Escuchando…" : (b->n ? "" : "¿En qué te ayudo?");
    if (st[0]) { float tw = rl_text_w(fr, 17, st, ustrlen(st), 0); rp_text(s, fr, 17, cx - tw / 2, cy + 118, st, ustrlen(st), 0xFF000000u | 0x9A9AA6, 0); }
    // la última pregunta (pequeña) y la respuesta (grande); lo anterior, arriba y apagado
    int top = cy + 140, bottom = y + hh - 78, mw = ww - 120;
    s_clip(s, x, top, x + ww, bottom);
    int last_a = -1, last_q = -1;
    for (int i = b->n - 1; i >= 0; i--) { if (!b->who[i] && last_a < 0) last_a = i; else if (b->who[i] && last_q < 0 && (last_a < 0 || i < last_a)) { last_q = i; break; } }
    int yy = top + 8;
    if (last_q >= 0) { yy += vwrap(s, fr, 17, x + 60, yy, mw, b->msg[last_q], 0x8E8E99, 1, 1, 24) + 10; }
    if (last_a >= 0) {
        const char *m = b->msg[last_a]; char tmp[320];
        if (last_a == b->n - 1 && busy) {                                // se va escribiendo
            int show = (int)((now - mei_t_answer) * 70 / 1000) + 1, k = 0, j = 0;
            while (m[j] && k < show) { j++; while (((u8)m[j] & 0xC0) == 0x80) j++; k++; }
            ustrcpy(tmp, m, j + 1 < 320 ? j + 1 : 320); m = tmp;
        }
        int px = ustrlen(b->msg[last_a]) > 140 ? 20 : 26;
        vwrap(s, fb, px, x + 60, yy, mw, m, 0xF4F4F7, 1, 1, px + 9);
    }
    s_noclip(s); s_clip(s, x, y, x + ww, y + hh);
    // entrada: una píldora, con ondas de colores mientras escribes
    int iy = y + hh - 62, ix = x + 40, iw = ww - 80;
    rrect(s, ix, iy, iw, 44, 22, 0x18181F, 255);
    rrect_line(s, ix, iy, iw, 44, 22, 0xFFFFFF, b->inlen ? 46 : 22);
    if (b->inlen) text(s, &F16, ix + 22, iy + 13, b->in, 0xF0F0F4);
    else text(s, &F16, ix + 22, iy + 13, "Pregunta a Mei", 0x6E6E7A);
    if ((now / 530) & 1) fill(s, ix + 22 + text_w(&F16, b->in), iy + 13, 1, 18, 0xF0F0F4);
    static const u32 WC[5] = { 0xFF2D95, 0xB04CFF, 0x8E5CFF, 0x2D8CFF, 0x3DF5FF };
    for (int k = 0; k < 5; k++) {
        double v = typing || busy ? 0.3 + 0.7 * (0.5 + 0.5 * sin(t * 12 + k * 1.1)) : 0.22;
        int hb = (int)(22 * v); if (hb < 4) hb = 4; rrect(s, ix + iw - 58 + k * 8, iy + 22 - hb / 2, 4, hb, 2, WC[k], 255);
    }
}
void mei_key(struct win *w, int cp, int code) {
    struct mei *b = w->state;
    mei_t_key = bega_time() / 1000000;
    if (code == K_ENTER && b->inlen) {
        char out[320];
        bpush(b, 1, b->in);
        mei_answer(b->in, out, 320);
        bpush(b, 0, out);
        mei_t_answer = bega_time() / 1000000;
        b->inlen = 0; b->in[0] = 0;
    } else if (code == K_BACKSPACE) utf8_backspace(b->in, &b->inlen);
    else if (cp >= 32) utf8_put(b->in, &b->inlen, 118, cp);
    damage_win(w);
}
// ¿hay que seguir animando la ventana de Mei? (lo pregunta el bucle principal)
int mei_animating(void) {
    if (!mei_win || !mei_win->open || mei_win->minimized) return 0;
    static u64 last; u64 now = bega_time() / 1000000;
    if (now - last < 33) return 1;                    // 30 fotogramas por segundo bastan
    last = now; damage_win(mei_win); return 1;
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
