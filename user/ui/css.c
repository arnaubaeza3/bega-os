// Bega OS — CSS básico para Bega Web. Creado por Arnau.
//
// Lo justo para que las páginas se parezcan a su diseño:
//   selectores: etiqueta, .clase, #id, combinados (div.caja) y descendientes
//               ("nav a"), listas con coma. Se ignoran pseudo-clases y atributos.
//   propiedades: display:none, visibility:hidden, color, background(-color),
//               font-weight, font-style, font-size, text-align.
//   @media: se aplican las que encajan con una pantalla de escritorio.
// Prioridad: especificidad (id > clase > etiqueta), luego el orden, y el
// atributo style="" por encima de todo, como en los navegadores de verdad.
#include "css.h"

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }
static int ident(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; }
static int seq(const char *a, const char *b) { while (*a && lower(*a) == lower(*b)) { a++; b++; } return !*a && !*b; }

#define NRULES 3000
struct csel { char tag[12], id[28], cls[2][28]; };
struct crule { struct csel s[4]; int ns, spec; struct cdecl d; };
static struct crule *rules; static int nrules;
static struct crule rule_store[NRULES];

void css_reset(void) { rules = rule_store; nrules = 0; }

// Declaraciones: "color: red; display:none"
static u32 named(const char *v, int n, int *ok) {
    static const struct { const char *n; u32 c; } t[] = {
        {"white",0xFFFFFF},{"black",0},{"red",0xFF0000},{"green",0x008000},{"blue",0x0000FF},{"gray",0x808080},{"grey",0x808080},
        {"silver",0xC0C0C0},{"navy",0x000080},{"maroon",0x800000},{"orange",0xFFA500},{"yellow",0xFFFF00},{"purple",0x800080},
        {"teal",0x008080},{"lightgray",0xD3D3D3},{"lightgrey",0xD3D3D3},{"darkgray",0xA9A9A9},{"whitesmoke",0xF5F5F5},{"transparent",0x1000000},{0,0} };
    for (int i = 0; t[i].n; i++) { int l = 0; while (t[i].n[l]) l++; if (l == n) { int m = 1; for (int k = 0; k < n; k++) if (lower(v[k]) != t[i].n[k]) m = 0; if (m) { *ok = 1; return t[i].c; } } }
    *ok = 0; return 0;
}
static int hexv(int c) { c = lower(c); return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int color(const char *v, int n, u32 *out) {
    while (n && is_sp(*v)) { v++; n--; }
    if (n >= 4 && v[0] == '#') {
        int k = 1; while (k < n && hexv(v[k]) >= 0) k++;
        if (k == 4 || k == 5) { *out = (u32)(hexv(v[1]) * 17) << 16 | (u32)(hexv(v[2]) * 17) << 8 | (u32)(hexv(v[3]) * 17); return 1; }
        if (k == 7 || k == 9) { u32 c = 0; for (int i = 1; i < 7; i++) c = c << 4 | (u32)hexv(v[i]); *out = c; return 1; }
        return 0;
    }
    if (n >= 4 && lower(v[0]) == 'r' && lower(v[1]) == 'g' && lower(v[2]) == 'b') {
        int c[4] = { 0, 0, 0, 255 }, k = 0, i = 0; while (i < n && v[i] != '(') i++;
        for (i++; i < n && k < 4; i++) {
            if (v[i] >= '0' && v[i] <= '9') { int x = 0; while (i < n && v[i] >= '0' && v[i] <= '9') x = x * 10 + v[i++] - '0'; if (i < n && v[i] == '.') { while (i < n && (v[i] == '.' || (v[i] >= '0' && v[i] <= '9'))) i++; } if (i < n && v[i] == '%') x = x * 255 / 100; c[k++] = x > 255 ? 255 : x; i--; }
            else if (v[i] == ')') break;
        }
        if (k >= 3) { if (k == 4 && c[3] == 0) { *out = 0x1000000; return 1; } *out = (u32)c[0] << 16 | (u32)c[1] << 8 | (u32)c[2]; return 1; }
        return 0;
    }
    int l = 0; while (l < n && ident(v[l])) l++;
    int ok; u32 c = named(v, l, &ok); if (ok) { *out = c; return 1; }
    return 0;
}
static int px(const char *v, int n, int *out) {           // tamaño en píxeles (px, em, rem, %, palabras)
    while (n && is_sp(*v)) { v++; n--; }
    if (n >= 5 && (seq("large", "large"))) {}
    int x = 0, frac = 0, d = 1, i = 0;
    if (i < n && !(v[i] >= '0' && v[i] <= '9') && v[i] != '.') {
        static const struct { const char *w; int p; } kw[] = { {"xx-small",9},{"x-small",10},{"small",13},{"medium",16},{"large",18},{"x-large",24},{"xx-large",32},{"smaller",13},{"larger",19},{0,0} };
        for (int k = 0; kw[k].w; k++) { int l = 0; while (kw[k].w[l]) l++; if (l <= n && !ident(l < n ? v[l] : ' ')) { int m = 1; for (int j = 0; j < l; j++) if (lower(v[j]) != kw[k].w[j]) m = 0; if (m) { *out = kw[k].p; return 1; } } }
        return 0;
    }
    while (i < n && v[i] >= '0' && v[i] <= '9') x = x * 10 + v[i++] - '0';
    if (i < n && v[i] == '.') { i++; while (i < n && v[i] >= '0' && v[i] <= '9') { if (d < 1000) { frac = frac * 10 + v[i] - '0'; d *= 10; } i++; } }
    int val100 = x * 100 + frac * 100 / d;                  // ×100
    if (i + 1 < n && lower(v[i]) == 'p' && lower(v[i + 1]) == 'x') { *out = val100 / 100; return 1; }
    if (i + 1 < n && lower(v[i]) == 'p' && lower(v[i + 1]) == 't') { *out = val100 * 4 / 300; return 1; }
    if (i < n && (lower(v[i]) == 'e' || lower(v[i]) == 'r')) { *out = val100 * 16 / 100; return 1; }
    if (i < n && v[i] == '%') { *out = val100 * 16 / 10000; return 1; }
    return 0;
}
void css_decls(const char *s, int n, struct cdecl *d, int spec) {
    int i = 0;
    while (i < n) {
        while (i < n && (is_sp(s[i]) || s[i] == ';')) i++;
        int p0 = i; while (i < n && s[i] != ':' && s[i] != ';') i++;
        int p1 = i; while (p1 > p0 && is_sp(s[p1 - 1])) p1--;
        if (i >= n || s[i] != ':') { while (i < n && s[i] != ';') i++; continue; }
        i++;
        int v0 = i, depth = 0; while (i < n && (s[i] != ';' || depth)) { if (s[i] == '(') depth++; if (s[i] == ')') depth--; i++; }
        int v1 = i; while (v1 > v0 && is_sp(s[v1 - 1])) v1--;
        while (v0 < v1 && is_sp(s[v0])) v0++;
        int imp = 0;
        for (int k = v0; k + 9 < v1 + 1; k++) if (s[k] == '!' ) { imp = 1; v1 = k; while (v1 > v0 && is_sp(s[v1 - 1])) v1--; break; }
        int sp = spec + (imp ? 100000 : 0);
        char name[24]; int nl = 0; for (int k = p0; k < p1 && nl < 23; k++) name[nl++] = (char)lower(s[k]); name[nl] = 0;
        const char *v = s + v0; int vl = v1 - v0;
#define SET(field, flag, val) if (sp >= d->spec_##field) { d->field = (val); d->spec_##field = sp; d->set |= flag; }
        if (seq(name, "display")) { int none = vl >= 4 && lower(v[0]) == 'n' && lower(v[1]) == 'o' && lower(v[2]) == 'n' && lower(v[3]) == 'e'; SET(hide, CS_HIDE, none) }
        else if (seq(name, "visibility")) { int h = vl >= 6 && lower(v[0]) == 'h'; SET(hide, CS_HIDE, h) }
        else if (seq(name, "color")) { u32 c; if (color(v, vl, &c) && c != 0x1000000) { SET(color, CS_COLOR, c) } }
        else if (seq(name, "background-color") || seq(name, "background")) {
            u32 c; int ok = 0;
            for (int k = 0; k < vl && !ok; ) {                       // primer valor que sea un color
                while (k < vl && is_sp(v[k])) k++;
                int e = k, dp = 0; while (e < vl && (!is_sp(v[e]) || dp)) { if (v[e] == '(') dp++; if (v[e] == ')') dp--; e++; }
                if (color(v + k, e - k, &c)) ok = 1; else k = e;
            }
            if (ok) { SET(bg, CS_BG, c) }
        }
        else if (seq(name, "font-weight")) { int b = (vl >= 4 && lower(v[0]) == 'b' && lower(v[1]) == 'o') || (v[0] >= '6' && v[0] <= '9' && vl == 3); SET(bold, CS_BOLD, b) }
        else if (seq(name, "font-style")) { int it = vl >= 6 && (lower(v[0]) == 'i' || lower(v[0]) == 'o'); SET(italic, CS_ITALIC, it) }
        else if (seq(name, "font-size")) { int p; if (px(v, vl, &p)) { SET(size, CS_SIZE, p) } }
        else if (seq(name, "text-align")) { int a = vl >= 6 && lower(v[0]) == 'c' ? 1 : vl >= 5 && lower(v[0]) == 'r' ? 2 : 0; SET(align, CS_ALIGN, a) }
        else if (seq(name, "font")) {                                 // atajo: "bold 20px Arial"
            for (int k = 0; k < vl; k++) if (v[k] >= '0' && v[k] <= '9') { int p; if (px(v + k, vl - k, &p)) { SET(size, CS_SIZE, p) } break; }
            if (vl >= 4 && lower(v[0]) == 'b' && lower(v[1]) == 'o') { SET(bold, CS_BOLD, 1) }
        }
    }
}

// Selector compuesto: "div.caja#x" -> partes
static int parse_compound(const char *s, int n, struct csel *c, int *spec) {
    for (int i = 0; i < (int)sizeof *c; i++) ((char *)c)[i] = 0;
    int i = 0, nc = 0;
    while (i < n) {
        char kind = 't';
        if (s[i] == '.' || s[i] == '#') kind = s[i++];
        else if (s[i] == '*') { i++; continue; }
        else if (!ident(s[i])) return 0;                         // :hover, [attr]...: no soportado
        int k = 0; char buf[28];
        while (i < n && ident(s[i])) { if (k < 27) buf[k++] = kind == 't' ? (char)lower(s[i]) : s[i]; i++; }   // clases e ids distinguen mayúsculas
        buf[k] = 0;
        if (!k) return 0;
        if (kind == 't') { for (int j = 0; j <= k && j < 12; j++) c->tag[j] = buf[j]; c->tag[11] = 0; *spec += 1; }
        else if (kind == '#') { for (int j = 0; j <= k; j++) c->id[j] = buf[j]; *spec += 10000; }
        else { if (nc >= 2) return 0; for (int j = 0; j <= k; j++) c->cls[nc][j] = buf[j]; nc++; *spec += 100; }
    }
    return 1;
}
static void add_rule(const char *sel, int sl, const char *body, int bl, int order) {
    int i = 0;
    while (i < sl) {                                              // cada selector de la lista "a, b"
        int e = i; while (e < sl && sel[e] != ',') e++;
        struct crule r; int ns = 0, spec = 0, ok = 1;
        int k = i;
        while (k < e && ok) {
            while (k < e && (is_sp(sel[k]) || sel[k] == '>' || sel[k] == '+' || sel[k] == '~')) k++;
            if (k >= e) break;
            int c0 = k; while (k < e && !is_sp(sel[k]) && sel[k] != '>' && sel[k] != '+' && sel[k] != '~') k++;
            if (ns >= 4) { ok = 0; break; }
            ok = parse_compound(sel + c0, k - c0, &r.s[ns], &spec); ns++;
        }
        if (ok && ns && nrules < NRULES) {
            r.ns = ns; r.spec = spec * 4 + 0;
            for (int z = 0; z < (int)sizeof r.d; z++) ((char *)&r.d)[z] = 0;
            css_decls(body, bl, &r.d, 0);
            r.spec = spec;
            if (r.d.set) { r.d.order = order; rules[nrules++] = r; }
        }
        i = e + 1;
    }
}
static int media_ok(const char *q, int n) {                   // ¿encaja con un escritorio de ~1100 px?
    for (int i = 0; i + 5 <= n; i++) if (lower(q[i]) == 'p' && lower(q[i + 1]) == 'r' && lower(q[i + 2]) == 'i' && lower(q[i + 3]) == 'n' && lower(q[i + 4]) == 't') return 0;
    for (int i = 0; i + 9 < n; i++) {
        int mx = lower(q[i + 1]) == 'a';
        if (q[i] == 'm' && (seq("max-width", "max-width")) && ((mx && lower(q[i + 2]) == 'x') || (!mx && lower(q[i + 1]) == 'i' && lower(q[i + 2]) == 'n')) && q[i + 3] == '-' && lower(q[i + 4]) == 'w') {
            int k = i + 9; while (k < n && (q[k] == ':' || is_sp(q[k]))) k++;
            int p; if (px(q + k, n - k, &p)) { if (mx && p < 1000) return 0; if (!mx && p > 1100) return 0; }
        }
    }
    return 1;
}
void css_add(const char *s, int n) {
    static int order;
    int i = 0;
    while (i < n) {
        while (i < n && is_sp(s[i])) i++;
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        if (i < n && s[i] == '<') { while (i < n && s[i] != '>') i++; i++; continue; }      // restos de <!-- -->
        if (i < n && s[i] == '@') {
            int a = i; while (i < n && s[i] != '{' && s[i] != ';') i++;
            if (i >= n) break;
            if (s[i] == ';') { i++; continue; }
            int is_media = (i - a > 6 && lower(s[a + 1]) == 'm' && lower(s[a + 2]) == 'e');
            int ok = is_media && media_ok(s + a, i - a);
            int b0 = ++i, depth = 1; while (i < n && depth) { if (s[i] == '{') depth++; else if (s[i] == '}') depth--; i++; }
            if (ok) css_add(s + b0, i - 1 - b0);
            continue;
        }
        int s0 = i; while (i < n && s[i] != '{' && s[i] != '}') i++;
        if (i >= n) break;
        if (s[i] == '}') { i++; continue; }
        int s1 = i; int b0 = ++i; while (i < n && s[i] != '}') i++;
        add_rule(s + s0, s1 - s0, s + b0, i - b0, order++);
        i++;
    }
}

static int has_class(const char *list, const char *c) {
    int l = 0; while (c[l]) l++;
    for (const char *p = list; *p; ) {
        while (*p == ' ') p++;
        int k = 0; while (p[k] && p[k] != ' ') k++;
        if (k == l) { int m = 1; for (int j = 0; j < l; j++) if (p[j] != c[j]) m = 0; if (m) return 1; }
        p += k;
    }
    return 0;
}
static int match1(const struct csel *c, const struct celem *e) {
    if (c->tag[0] && !seq(c->tag, e->tag)) return 0;
    if (c->id[0]) { const char *a = c->id, *b = e->id; while (*a && *a == *b) { a++; b++; } if (*a || *b) return 0; }
    for (int k = 0; k < 2; k++) if (c->cls[k][0] && !has_class(e->cls, c->cls[k])) return 0;
    return 1;
}
// Estilo del elemento st[depth-1] (st[0..depth-2] son sus antepasados)
void css_compute(const struct celem *st, int depth, const char *inline_style, int il, struct cdecl *out) {
    for (int z = 0; z < (int)sizeof *out; z++) ((char *)out)[z] = 0;
    const struct celem *e = &st[depth - 1];
    for (int r = 0; r < nrules; r++) {
        const struct crule *ru = &rules[r];
        if (!match1(&ru->s[ru->ns - 1], e)) continue;
        int k = ru->ns - 2, a = depth - 2;                      // antepasados, de dentro hacia fuera
        while (k >= 0 && a >= 0) { if (match1(&ru->s[k], &st[a])) k--; a--; }
        if (k >= 0) continue;
        const struct cdecl *d = &ru->d; int sp = ru->spec * 4096 + d->order;
#define TAKE(field, flag) if ((d->set & flag) && sp + (d->spec_##field >= 100000 ? 1000000000 : 0) >= out->spec_##field) { out->field = d->field; out->spec_##field = sp + (d->spec_##field >= 100000 ? 1000000000 : 0); out->set |= flag; }
        TAKE(hide, CS_HIDE) TAKE(color, CS_COLOR) TAKE(bg, CS_BG) TAKE(bold, CS_BOLD) TAKE(italic, CS_ITALIC) TAKE(size, CS_SIZE) TAKE(align, CS_ALIGN)
    }
    if (il > 0) {
        struct cdecl d; for (int z = 0; z < (int)sizeof d; z++) ((char *)&d)[z] = 0;
        css_decls(inline_style, il, &d, 0);
        int sp = 900000000;
        const struct cdecl *dd = &d;
#undef TAKE
#define TAKE(field, flag) if ((dd->set & flag) && sp >= out->spec_##field) { out->field = dd->field; out->spec_##field = sp; out->set |= flag; }
        TAKE(hide, CS_HIDE) TAKE(color, CS_COLOR) TAKE(bg, CS_BG) TAKE(bold, CS_BOLD) TAKE(italic, CS_ITALIC) TAKE(size, CS_SIZE) TAKE(align, CS_ALIGN)
    }
}
int css_count(void) { return nrules; }
