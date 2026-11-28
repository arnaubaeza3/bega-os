// Bega OS — apps del escritorio: Terminal, Monitor, Mei, Acerca de (y Bega Web en web.c).
// Creado por Arnau.
#include "ui.h"
#include "js.h"
#include "fs.h"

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
    [APP_FILES]    = { "Archivos", "Leer y escribir tus archivos\nSin red", 860, 560, files_open, files_draw, 0, 0, files_click, files_scroll },
    [APP_SETTINGS] = { "Ajustes", "Cambiar el fondo y el escritorio\nLeer el estado del sistema\nBloquear, reiniciar o apagar (si se lo pides)", 760, 520, settings_open, settings_draw, 0, 0, settings_click, 0 },
    [APP_CALC]     = { "Calculadora", "Nada: solo hace cuentas", 340, 520, calc_open, calc_draw, calc_key, 0, calc_click, 0 },
    [APP_CLOCK]    = { "Reloj", "Leer la hora\nPoner avisos con Mei", 520, 470, clock_open, clock_draw, 0, clock_tick, clock_click, 0 },
};

// =================== Terminal ===================
#define TL 120
#define TC 100
struct term { char lines[TL][TC]; int n; char in[TC]; int inlen; int cwd; char hist[16][TC]; int nh, hpos; };

static void tputs(struct term *t, const char *s) {
    if (t->n == TL) { for (int i = 1; i < TL; i++) ustrcpy(t->lines[i - 1], t->lines[i], TC); t->n--; }
    ustrcpy(t->lines[t->n++], s, TC);
}
static void term_prompt(struct term *t, char *out, int max);
static void term_complete(struct term *t);
void term_open(struct win *w) {
    struct term *t = w->state ? w->state : (w->state = ui_alloc(sizeof(struct term)));
    t->n = 0; t->inlen = 0; t->in[0] = 0; t->nh = 0; t->hpos = 0;
    fs_init(info.user); t->cwd = fs_home();
    tputs(t, "Terminal de Bega. Escribe 'ayuda' para ver los comandos.");
    tputs(t, "");
}
void term_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct term *t = w->state;
    fill(s, x, y, ww, hh, C_PANEL);
    int rows = (hh - 20) / 18, first = t->n + 1 > rows ? t->n + 1 - rows : 0, yy = y + 10;
    for (int i = first; i < t->n; i++, yy += 18) text(s, &MONO, x + 14, yy, t->lines[i], C_TXT2);
    char pr[160]; term_prompt(t, pr, 160);
    int px = x + 14 + text(s, &MONO, x + 14, yy, pr, C_TXT3);
    px += 8;
    px += text(s, &MONO, px, yy, t->in, C_TXT);
    fill(s, px + 1, yy + 2, 7, 15, C_TXT2);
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
static void run(struct win *w, struct term *t, const char *c) {
    char b[128], n[24];
    while (*c == ' ') c++;
    if (!*c) return;
    if (glob_cmd(w, t, c)) return;
    if (fs_cmd(w, t, c)) return;
    if (starts(c, "ayuda") || starts(c, "help")) {
        tputs(t, "Archivos:  ls [-l] [ruta]  cd <ruta>  pwd  arbol  mkdir <carpeta>  touch <archivo>");
        tputs(t, "           cat <archivo>  rm [-r] <ruta>  mv <de> <a>  cp <de> <a>  espacio  disco");
        tputs(t, "           Comodines: cat *  rm *.txt  ls doc*   (se guarda solo en el disco)");
        tputs(t, "           eco <texto> > archivo   (>> para añadir al final)");
        tputs(t, "Sistema:   info  cpu  memoria  hora  fecha  encendido  procesos  permisos  quien");
        tputs(t, "Utilidades: calc <cuenta>  temporizador <5 min> [motivo]  alarma <07:30> [motivo]");
        tputs(t, "           historial  limpiar  abrir <app>  mei <pregunta>  js <código>");
        tputs(t, "Energía:   reiniciar  apagar        Trucos: ↑↓ historial, Tab completa nombres");
    } else if (starts(c, "limpiar") || starts(c, "clear")) t->n = 0;
    else if (starts(c, "eco ") || starts(c, "echo ")) tputs(t, c + (c[1] == 'c' ? 4 : 5));
    else if (starts(c, "quien")) { ustrcpy(b, "Eres ", 128); ustrcat(b, info.user, 128); ustrcat(b, ". Sesion abierta con el llavero de Bega.", 128); tputs(t, b); }
    else if (starts(c, "mei ")) { mei_answer(c + 6, b, 128); tputs(t, b); }
    else if (starts(c, "js ") || !ustrcmp_(c, "js")) {          // BegaScript: el intérprete de JavaScript propio
        static struct js_host h; static char out[600];
        for (int i = 0; i < (int)sizeof h; i++) ((char *)&h)[i] = 0;
        if (!c[2]) { tputs(t, "BegaScript (JavaScript propio). Ej: js var a=[3,1,2]; a.reverse()"); return; }
        js_eval(c + 3, out, sizeof out, &h);
        if (h.outlen) { char line[TC]; int k = 0; for (int i = 0; i < h.outlen; i++) { if (h.out[i] == '\n' || k >= TC - 2) { line[k] = 0; tputs(t, line); k = 0; } else line[k++] = h.out[i]; } }
        char line[TC]; int k = 0; line[k++] = '='; line[k++] = ' ';
        for (int i = 0; out[i]; i++) { if (k >= TC - 2) { line[k] = 0; tputs(t, line); k = 0; } line[k++] = out[i]; }
        line[k] = 0; tputs(t, line);
    }
    else if (starts(c, "abrir ")) {
        const char *a = c + 6;
        int id = starts(a, "arch") || starts(a, "fich") ? APP_FILES : starts(a, "aju") || starts(a, "conf") ? APP_SETTINGS : starts(a, "calc") ? APP_CALC : starts(a, "rel") || starts(a, "alar") ? APP_CLOCK : starts(a, "mon") ? APP_MONITOR : starts(a, "mei") ? APP_MEI : starts(a, "ace") ? APP_ABOUT : starts(a, "ter") ? APP_TERMINAL : starts(a, "web") || starts(a, "nav") ? APP_WEB : -1;
        if (id < 0) tputs(t, "No conozco esa app. Prueba: archivos, ajustes, calculadora, reloj, monitor, mei, web, terminal");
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
static int fs_cmd(struct win *w, struct term *t, const char *c) {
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
        while (*r == ' ') r++; if (r[0] == '-' && r[1] == 'l') { lng = 1; r += 2; }
        arg2(r, a, b);
        int d = a[0] ? fs_lookup(t->cwd, a) : t->cwd;
        if (d < 0) { ustrcpy(line, "No existe: ", TC); ustrcat(line, a, TC); tputs(t, line); return 1; }
        if (!fs_node(d)->dir) { tputs(t, fs_node(d)->name); return 1; }
        int kids[128], k = fs_children(d, kids, 128);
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
    struct term *t = w->state;
    if (code == K_ENTER) {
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
