// Bega OS — Editor: texto y código con colores, números de línea y guardar. Creado por Arnau.
#include "ui.h"
#include "fs.h"
void *malloc(unsigned long n); void free(void *p);
extern int ui_ctrl, ui_shift;
static void mcpy(void *d, const void *s, int n) { for (int i = 0; i < n; i++) ((char *)d)[i] = ((const char *)s)[i]; }
#define EMAX (512 * 1024)
struct ed { char *b; int len, cur, top, node, dirty, lang, sel; char name[48], msg[80]; u64 msg_t; int find, fl; char fq[64]; int rl, rf; char rq[64]; };
// Deshacer (Ctrl+Z): cada cambio se apunta (insertar o borrar, dónde y qué texto)
#define NUNDO 256
#define UPOOL (256 * 1024)
static struct { int ins, at, n, off; } U[NUNDO]; static int nu, upool_used, undoing; static char *upool;
static void undo_rec(int ins, int at, const char *t, int n) {
    if (undoing || n <= 0) return;
    if (!upool) upool = ui_alloc(UPOOL); if (!upool) return;
    if (n > UPOOL / 4) { nu = 0; upool_used = 0; return; }                    // cambio enorme: se olvida el historial
    if (nu > 0 && ins && U[nu - 1].ins && U[nu - 1].at + U[nu - 1].n == at && n == 1 && t[0] != '\n' && t[0] != ' ' && U[nu - 1].off + U[nu - 1].n == upool_used && upool_used < UPOOL) {
        upool[upool_used++] = t[0]; U[nu - 1].n++; return;                    // letras seguidas: una sola palabra que deshacer
    }
    if (nu == NUNDO || upool_used + n > UPOOL) { nu = 0; upool_used = 0; }
    for (int i = 0; i < n; i++) upool[upool_used + i] = t[i];
    U[nu].ins = ins; U[nu].at = at; U[nu].n = n; U[nu].off = upool_used; upool_used += n; nu++;
}
static struct ed *E_;
static int lang_of(const char *n) {
    int l = ustrlen(n);
    if (l > 2 && (!ustrcmp_(n + l - 2, ".c") || !ustrcmp_(n + l - 2, ".h"))) return 1;
    if (l > 3 && !ustrcmp_(n + l - 3, ".js")) return 2;
    if (l > 3 && !ustrcmp_(n + l - 3, ".py")) return 3;
    if (l > 5 && !ustrcmp_(n + l - 5, ".html")) return 4;
    return 0;
}
static void ins(struct ed *e, const char *s, int n); static void del(struct ed *e, int at, int n);
static void undo(struct ed *e) {
    if (!nu) { ustrcpy(e->msg, "Nada que deshacer", 80); e->msg_t = bega_time() / 1000000; return; }
    nu--; undoing = 1;
    if (U[nu].ins) { del(e, U[nu].at, U[nu].n); e->cur = U[nu].at; }
    else { e->cur = U[nu].at; ins(e, upool + U[nu].off, U[nu].n); }
    upool_used = U[nu].off; undoing = 0; e->sel = -1;
}
static int find_next(struct ed *e) {                    // Ctrl+F: la siguiente vez que aparece (sin distinguir mayúsculas)
    if (!e->fl) return 0;
    for (int k = 0; k < e->len; k++) {
        int p = (e->cur + 1 + k) % e->len, j = 0;
        while (j < e->fl && p + j < e->len && ((e->b[p + j] | 32) == (e->fq[j] | 32) || e->b[p + j] == e->fq[j])) j++;
        if (j == e->fl) { e->sel = p; e->cur = p + e->fl; return 1; }
    }
    return 0;
}
static void load(struct ed *e, int node) {
    struct fnode *n = fs_node(node); e->len = 0; e->cur = 0; e->top = 0; e->dirty = 0; e->node = node;
    if (n && !n->dir) { int l = n->size < EMAX - 1 ? n->size : EMAX - 1; if (n->data) mcpy(e->b, n->data, l); e->len = l; ustrcpy(e->name, n->name, 48); }
    e->b[e->len] = 0; e->lang = lang_of(e->name); e->sel = -1; nu = 0; upool_used = 0;
}
void editor_open_node(int node);
void editor_open(struct win *w) {
    if (!w->state) {
        struct ed *e = w->state = ui_alloc(sizeof(struct ed)); E_ = e;
        e->b = ui_alloc(EMAX + 16); e->node = -1; e->sel = -1; ustrcpy(e->name, "sin título.txt", 48);
    }
}
void editor_open_node(int node) {                      // desde Archivos
    extern void win_open(int a);
    win_open(APP_EDITOR);
    if (E_ && E_->b) { load(E_, node); }
}
static void save(struct ed *e) {
    if (e->node < 0) {                                  // nuevo: a Documentos
        int h = fs_home(), er; int d = fs_lookup(h, "Documentos"); if (d < 0) d = h;
        e->node = fs_create(d, e->name, 0, &er);
    }
    if (e->node >= 0 && fs_write(e->node, e->b, e->len, 0) >= 0) { fs_mark_dirty(); e->dirty = 0; ustrcpy(e->msg, "Guardado", 80); }
    else ustrcpy(e->msg, "No se pudo guardar (¿carpeta de solo lectura?)", 80);
    e->msg_t = bega_time() / 1000000;
}
static int line_start(struct ed *e, int p) { while (p > 0 && e->b[p - 1] != '\n') p--; return p; }
static int line_end(struct ed *e, int p) { while (p < e->len && e->b[p] != '\n') p++; return p; }
static int line_of(struct ed *e, int p) { int n = 0; for (int i = 0; i < p; i++) if (e->b[i] == '\n') n++; return n; }
static int pos_of_line(struct ed *e, int ln) { int p = 0; while (ln > 0 && p < e->len) { if (e->b[p] == '\n') ln--; p++; } return p; }
static void ins(struct ed *e, const char *s, int n) {
    if (e->len + n >= EMAX - 1) return;
    undo_rec(1, e->cur, s, n);
    for (int i = e->len - 1; i >= e->cur; i--) e->b[i + n] = e->b[i];
    mcpy(e->b + e->cur, s, n); e->len += n; e->cur += n; e->b[e->len] = 0; e->dirty = 1;
}
static void del(struct ed *e, int at, int n) {
    if (at < 0 || at + n > e->len) return;
    undo_rec(0, at, e->b + at, n);
    for (int i = at; i + n < e->len; i++) e->b[i] = e->b[i + n];
    e->len -= n; e->b[e->len] = 0; e->dirty = 1;
}
// ---- Selección (Mayús + flechas, Ctrl+A) y portapapeles ----
static int sel_range(struct ed *e, int *a, int *b) {
    if (e->sel < 0 || e->sel == e->cur) return 0;
    *a = e->sel < e->cur ? e->sel : e->cur; *b = e->sel < e->cur ? e->cur : e->sel; return 1;
}
static int del_sel(struct ed *e) { int a, b; if (!sel_range(e, &a, &b)) { e->sel = -1; return 0; } del(e, a, b - a); e->cur = a; e->sel = -1; return 1; }
int editor_copy(char *out, int max, int cut) {         // Ctrl+C / Ctrl+X: la selección o, si no hay, la línea entera
    struct ed *e = E_; if (!e || !e->b) return 0;
    int a, b, line = 0;
    if (!sel_range(e, &a, &b)) { a = line_start(e, e->cur); b = line_end(e, e->cur); if (b < e->len) b++; line = 1; }
    int n = b - a; if (n > max - 1) n = max - 1; mcpy(out, e->b + a, n); out[n] = 0;
    if (cut) { del(e, a, b - a); e->cur = a; e->sel = -1; }
    (void)line; return n;
}
void editor_paste(const char *t, int n) { struct ed *e = E_; if (!e || !e->b) return; del_sel(e); ins(e, t, n); }
static const char *KW[5][40] = {
    { 0 },
    { "int","char","void","return","if","else","for","while","struct","static","const","unsigned","long","short","float","double","sizeof","switch","case","break","continue","typedef","enum","union","do","default","goto","extern","u8","u16","u32","u64","i64","#include","#define", 0 },
    { "function","return","if","else","for","while","const","let","var","new","class","this","import","export","from","async","await","try","catch","throw","typeof","null","undefined","true","false", 0 },
    { "def","return","if","elif","else","for","while","in","import","from","class","as","with","try","except","raise","None","True","False","and","or","not","lambda","pass","print", 0 },
    { 0 } };
static int is_id(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '#'; }
#define LH 20
void editor_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct ed *e = w->state; if (!e || !e->b) return;
    int dark = !ui_theme;
    u32 bg = dark ? 0x1B1B1E : 0xFFFFFF, fg = dark ? 0xE6E6EA : 0x1F1F24, gut = dark ? 0x5A5A63 : 0xA0A0A8;
    u32 ckw = dark ? 0xC792EA : 0x8A2BE2, cstr = dark ? 0xC3E88D : 0x2E7D32, ccom = dark ? 0x6B6B78 : 0x9A9AA5, cnum = dark ? 0xF78C6C : 0xD35400;
    fill(s, x, y, ww, hh, bg);
    int sb = 28, rows = (hh - sb - 8) / LH, gw = 54;
    int cl = line_of(e, e->cur);
    if (cl < e->top) e->top = cl; if (cl >= e->top + rows) e->top = cl - rows + 1;
    int p = pos_of_line(e, e->top), cw = text_w(&MONO, "M");
    int in_com = 0;                                       // (los comentarios /* */ que empiezan arriba no se detectan)
    for (int r = 0; r < rows && p <= e->len; r++) {
        int ln = e->top + r, ly = y + 6 + r * LH, ls = p, le = line_end(e, p);
        if (ln == cl) fill(s, x + gw, ly - 1, ww - gw, LH, dark ? 0x242428 : 0xF3F3F6);
        { int a, b; if (sel_range(e, &a, &b) && a <= le && b > ls) {       // trozo seleccionado de esta línea
            int sa = a > ls ? a : ls, sbb = b < le ? b : le; char pre[512]; int n;
            n = sa - ls; if (n > 511) n = 511; mcpy(pre, e->b + ls, n); pre[n] = 0; for (int z = 0; z < n; z++) if (pre[z] == '\t') pre[z] = ' ';
            int x0 = x + gw + 10 + text_w(&MONO, pre);
            n = sbb - ls; if (n > 511) n = 511; mcpy(pre, e->b + ls, n); pre[n] = 0; for (int z = 0; z < n; z++) if (pre[z] == '\t') pre[z] = ' ';
            int x1 = x + gw + 10 + text_w(&MONO, pre); if (b > le) x1 += 8;
            if (x1 > x0) fill(s, x0, ly - 1, x1 - x0, LH, dark ? 0x264F78 : 0xB4D5FE); } }
        char nb[16]; itoa_u(nb, (u64)(ln + 1)); text(s, &MONO, x + gw - 10 - text_w(&MONO, nb), ly, nb, ln == cl ? fg : gut);
        int cx = x + gw + 10; int i = ls;
        while (i < le) {
            char c = e->b[i]; int j = i + 1; u32 col = fg;
            if (in_com || (c == '/' && i + 1 < le && e->b[i + 1] == '*')) { j = i + 1; while (j < le && !(e->b[j - 1] == '*' && e->b[j] == '/' && j > i + 1)) j++; if (j < le) { j++; in_com = 0; } else in_com = 1; col = ccom; }
            else if ((c == '/' && i + 1 < le && e->b[i + 1] == '/' && e->lang != 3) || (c == '#' && e->lang == 3)) { j = le; col = ccom; }
            else if (c == '"' || c == '\'' || c == '`') { while (j < le && e->b[j] != c) { if (e->b[j] == '\\') j++; j++; } if (j < le) j++; col = cstr; }
            else if (c >= '0' && c <= '9') { while (j < le && (is_id(e->b[j]) || e->b[j] == '.')) j++; col = cnum; }
            else if (is_id(c)) { while (j < le && is_id(e->b[j])) j++;
                if (e->lang) for (int k = 0; KW[e->lang][k]; k++) { int kl = ustrlen(KW[e->lang][k]); if (kl == j - i) { int m = 1; for (int z = 0; z < kl; z++) if (e->b[i + z] != KW[e->lang][k][z]) { m = 0; break; } if (m) { col = ckw; break; } } } }
            char seg[256]; int n = j - i; if (n > 255) n = 255; mcpy(seg, e->b + i, n); seg[n] = 0;
            for (int z = 0; z < n; z++) if (seg[z] == '\t') seg[z] = ' ';
            if (cx < x + ww) text(s, &MONO, cx, ly, seg, col);
            cx += text_w(&MONO, seg); i = j;
        }
        if (ln == cl) {                                   // cursor
            char pre[512]; int n = e->cur - ls; if (n > 511) n = 511; mcpy(pre, e->b + ls, n); pre[n] = 0;
            for (int z = 0; z < n; z++) if (pre[z] == '\t') pre[z] = ' ';
            fill(s, x + gw + 10 + text_w(&MONO, pre), ly, 2, LH - 2, accent == 0xF4F4F5 || accent == C_TXT ? fg : accent);
        }
        p = le + 1;
        (void)cw;
    }
    fill(s, x + gw, y, 1, hh - sb, dark ? 0x2A2A2F : 0xE4E4E8);
    // barra de estado
    int by = y + hh - sb; fill(s, x, by, ww, sb, C_PANEL2);
    char st[160], nb[16]; ustrcpy(st, e->name, 160); if (e->dirty) ustrcat(st, "  ·  sin guardar", 160);
    if (e->find == 2) { ustrcpy(st, "Ir a la línea: ", 160); ustrcat(st, e->fq, 160); ustrcat(st, "_   (Intro: ir · Esc: cerrar)", 160); text(s, &F16, x + 12, by + 5, st, C_TXT); }
    else if (e->find == 3) { ustrcpy(st, "Buscar: ", 160); ustrcat(st, e->fq, 160); if (!e->rf) ustrcat(st, "_", 160); ustrcat(st, "   por: ", 160); ustrcat(st, e->rq, 160); if (e->rf) ustrcat(st, "_", 160);
        ustrcat(st, "   (Tab: cambiar · Intro: uno · Mayús+Intro: todos)", 160); text(s, &F16, x + 12, by + 5, st, C_TXT); }
    else if (e->find) { ustrcpy(st, "Buscar: ", 160); ustrcat(st, e->fq, 160); ustrcat(st, "_   (Intro: siguiente · Esc: cerrar)", 160); text(s, &F16, x + 12, by + 5, st, C_TXT); }
    else text(s, &F16, x + 12, by + 5, st, C_TXT2);
    ustrcpy(st, "Ln ", 160); ustrcat(st, itoa_u(nb, (u64)(cl + 1)), 160); ustrcat(st, ", Col ", 160); ustrcat(st, itoa_u(nb, (u64)(e->cur - line_start(e, e->cur) + 1)), 160);
    static const char *LN[] = { "Texto", "C", "JavaScript", "Python", "HTML" };
    ustrcat(st, "   ", 160); ustrcat(st, LN[e->lang], 160); ustrcat(st, e->find ? "" : "   Ctrl+S guardar · Z deshacer · F buscar · H reemplazar · G línea", 160);
    if (e->msg[0] && bega_time() / 1000000 - e->msg_t < 2500) { ustrcpy(st, e->msg, 160); }
    text(s, &F16, x + ww - 12 - text_w(&F16, st), by + 5, st, C_TXT3);
}
void editor_key(struct win *w, int cp, int code) {
    struct ed *e = w->state; if (!e) return;
    if (e->find == 2 && !ui_ctrl) {                                       // Ctrl+G: ir a la línea
        if (code == K_ESC) e->find = 0;
        else if (code == K_ENTER) { int n = 0; for (int i = 0; e->fq[i] >= '0' && e->fq[i] <= '9'; i++) n = n * 10 + e->fq[i] - '0'; if (n > 0) { e->cur = pos_of_line(e, n - 1); e->sel = -1; } e->find = 0; e->fq[0] = 0; e->fl = 0; }
        else if (code == K_BACKSPACE) utf8_backspace(e->fq, &e->fl);
        else if (cp >= '0' && cp <= '9') utf8_put(e->fq, &e->fl, 8, cp);
        damage_win(w); return;
    }
    if (e->find == 3 && !ui_ctrl) {                                       // Ctrl+H: reemplazar
        char *q = e->rf ? e->rq : e->fq; int *ql = e->rf ? &e->rl : &e->fl;
        if (code == K_ESC) e->find = 0;
        else if (code == K_TAB) e->rf ^= 1;
        else if (code == K_ENTER && e->fl) {
            int cnt = 0;
            do {
                int a, b; int match = sel_range(e, &a, &b) && b - a == e->fl;
                if (match) for (int j = 0; j < e->fl; j++) if ((e->b[a + j] | 32) != (e->fq[j] | 32) && e->b[a + j] != e->fq[j]) match = 0;
                if (match) { del(e, a, b - a); e->cur = a; ins(e, e->rq, e->rl); e->sel = -1; cnt++; if (!ui_shift) { find_next(e); break; } }
                else if (!find_next(e)) break;
            } while (cnt < 5000);
            char z[16]; ustrcpy(e->msg, cnt ? "Reemplazados: " : "No aparece", 80); if (cnt) ustrcat(e->msg, itoa_u(z, (u64)cnt), 80); e->msg_t = bega_time() / 1000000;
        }
        else if (code == K_BACKSPACE) utf8_backspace(q, ql);
        else if (cp >= 32) utf8_put(q, ql, 60, cp);
        damage_win(w); return;
    }
    if (e->find && !ui_ctrl) {                                            // escribiendo lo que se busca
        if (code == K_ESC) e->find = 0;
        else if (code == K_ENTER) { if (!find_next(e)) { ustrcpy(e->msg, "No aparece", 80); e->msg_t = bega_time() / 1000000; } }
        else if (code == K_BACKSPACE) utf8_backspace(e->fq, &e->fl);
        else if (cp >= 32) utf8_put(e->fq, &e->fl, 60, cp);
        damage_win(w); return;
    }
    if (ui_ctrl) {
        if (code == 31) save(e);                                          // Ctrl+S
        else if (code == 30) { e->sel = 0; e->cur = e->len; }             // Ctrl+A: todo
        else if (code == 44) undo(e);                                     // Ctrl+Z: deshacer
        else if (code == 34) { e->find = 2; e->fq[0] = 0; e->fl = 0; }    // Ctrl+G: ir a la línea
        else if (code == 35) { e->find = 3; e->rf = 0; }                  // Ctrl+H: reemplazar
        else if (code == 32) {                                            // Ctrl+D: duplicar la línea
            int ls = line_start(e, e->cur), le = line_end(e, e->cur), col = e->cur - ls; char t[1024]; int n = le - ls; if (n > 1000) n = 1000;
            mcpy(t + 1, e->b + ls, n); t[0] = '\n'; e->cur = le; ins(e, t, n + 1); e->cur = le + 1 + col; e->sel = -1;
        }
        else if (code == 33) { e->find = 1; if (e->sel >= 0) { int a = e->sel < e->cur ? e->sel : e->cur, b = e->sel < e->cur ? e->cur : e->sel; if (b - a < 60) { mcpy(e->fq, e->b + a, b - a); e->fq[b - a] = 0; e->fl = b - a; } } }   // Ctrl+F: buscar
        damage_win(w); return;
    }
    int moving = code == K_LEFT || code == K_RIGHT || code == K_UP || code == K_DOWN || code == 104 || code == 109 || code == 102 || code == 107;
    if (moving) { if (ui_shift) { if (e->sel < 0) e->sel = e->cur; } else e->sel = -1; }
    else if (code == K_BACKSPACE || code == 111) { if (del_sel(e)) { damage_win(w); return; } }
    else if (code == K_ENTER || code == K_TAB || cp >= 32) del_sel(e);
    int ls = line_start(e, e->cur);
    if (code == K_LEFT) { if (e->cur > 0) e->cur--; }
    else if (code == K_RIGHT) { if (e->cur < e->len) e->cur++; }
    else if (code == K_UP || code == K_DOWN || code == 104 || code == 109) {
        int col = e->cur - ls, n = code == K_UP || code == K_DOWN ? 1 : 20;
        for (int k = 0; k < n; k++) {
            if (code == K_UP || code == 104) { if (ls == 0) break; int ps = line_start(e, ls - 1); e->cur = ps; ls = ps; }
            else { int le = line_end(e, e->cur); if (le >= e->len) break; e->cur = le + 1; ls = e->cur; }
        }
        int le = line_end(e, ls); e->cur = ls + col < le ? ls + col : le;
    }
    else if (code == 102) e->cur = ls;
    else if (code == 107) e->cur = line_end(e, e->cur);
    else if (code == K_BACKSPACE) { if (e->cur > 0) { int n = 1; while (e->cur - n > 0 && (e->b[e->cur - n] & 0xC0) == 0x80) n++; e->cur -= n; del(e, e->cur, n); } }
    else if (code == 111) { if (e->cur < e->len) { int n = 1; while (e->cur + n < e->len && (e->b[e->cur + n] & 0xC0) == 0x80) n++; del(e, e->cur, n); } }
    else if (code == K_ENTER) {                          // nueva línea con la misma sangría
        char ind[64]; int k = 0; while (k < 60 && (e->b[ls + k] == ' ' || e->b[ls + k] == '\t') && ls + k < e->cur) { ind[k] = e->b[ls + k]; k++; }
        if (e->cur > 0 && (e->b[e->cur - 1] == '{' || e->b[e->cur - 1] == ':') && k < 56) { for (int z = 0; z < 4; z++) ind[k++] = ' '; }
        ins(e, "\n", 1); ins(e, ind, k);
    }
    else if (code == K_TAB) ins(e, "    ", 4);
    else if ((cp == '(' || cp == '[' || cp == '{' || cp == '"') && (e->cur >= e->len || e->b[e->cur] == '\n' || e->b[e->cur] == ' ' || e->b[e->cur] == ')')) {
        char pr[2] = { (char)cp, cp == '(' ? ')' : cp == '[' ? ']' : cp == '{' ? '}' : '"' }; ins(e, pr, 2); e->cur--;   // cerrar el paréntesis solo
    }
    else if ((cp == ')' || cp == ']' || cp == '}' || cp == '"') && e->cur < e->len && e->b[e->cur] == cp) e->cur++;      // saltar el que ya está
    else if (cp >= 32) { char u[4]; int n = 0;
        if (cp < 0x80) u[n++] = (char)cp; else if (cp < 0x800) { u[n++] = (char)(0xC0 | cp >> 6); u[n++] = (char)(0x80 | (cp & 63)); }
        else { u[n++] = (char)(0xE0 | cp >> 12); u[n++] = (char)(0x80 | ((cp >> 6) & 63)); u[n++] = (char)(0x80 | (cp & 63)); }
        ins(e, u, n); }
    damage_win(w);
}
void editor_click(struct win *w, int x, int y) {
    struct ed *e = w->state; if (!e) return;
    int ln = e->top + (y - 6) / LH; if (ln < 0) ln = 0;
    int p = pos_of_line(e, ln), le = line_end(e, p), cx = 54 + 10;
    while (p < le) { char c[2] = { e->b[p] == '\t' ? ' ' : e->b[p], 0 }; int cw = text_w(&MONO, c); if (cx + cw / 2 > x) break; cx += cw; p++; }
    e->cur = p; e->sel = -1; damage_win(w);
}
void editor_scroll(struct win *w, int d) {
    struct ed *e = w->state; if (!e) return;
    int cl = line_of(e, e->cur), n = d > 0 ? -3 : 3;
    int target = cl + n; if (target < 0) target = 0;
    int p = pos_of_line(e, target); e->cur = p; damage_win(w);
}
