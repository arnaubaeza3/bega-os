// Bega OS — Bega Render: CSS (selectores, cascada, herencia, variables y calc). Creado por Arnau.
//
// Selectores: etiqueta, .clase, #id, [atributo], [a=v], [a^=v], [a$=v], [a*=v], [a~=v],
// :first-child, :last-child, :only-child, :nth-child(), :not(), :root, :empty, :checked,
// combinadores descendiente, >, + y ~. Prioridad: !important, origen, especificidad, orden.
// Valores: px, em, rem, %, vw, vh, pt, calc(), min(), max(), clamp(), var(--x, reserva),
// colores hex/rgb/hsl/nombres, y los atajos habituales (margin, border, flex, font...).
#include "rnd.h"
void *malloc(unsigned long n); void *realloc(void *p, unsigned long n); void free(void *p);

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }
static int ident(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c >= 0x80 || c == '\\'; }
static int eqn(const char *a, int n, const char *b) { int i = 0; for (; i < n; i++) if (lower(a[i]) != b[i]) return 0; return !b[i]; }
static int starts(const char *a, int n, const char *b) { int i = 0; for (; b[i]; i++) if (i >= n || lower(a[i]) != b[i]) return 0; return 1; }
static void *grow(void *p, int *cap, int need, int esz, int init) {
    if (need <= *cap) return p;
    int nc = *cap ? *cap * 2 : init; while (nc < need) nc *= 2;
    void *q = realloc(p, (unsigned long)nc * (unsigned long)esz); if (!q) return 0;
    *cap = nc; return q;
}
static u32 hashs(const char *s, int n) { u32 h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ (u8)s[i]) * 16777619u; return h; }

// ---------------- Almacén de reglas ----------------
#define MAXCLS 6
#define MAXATR 4
int rc_has_hover;
enum { PS_HOVER = 16384, PS_FIRST = 1, PS_LAST = 2, PS_ONLY = 4, PS_NTH = 8, PS_ROOT = 16, PS_EMPTY = 32, PS_CHECKED = 64, PS_NEVER = 128,
       PS_NOT = 256, PS_LASTNTH = 512, PS_FIRSTTYPE = 1024, PS_LASTTYPE = 2048, PS_DISABLED = 4096, PS_LINK = 8192 };
struct cattr { u32 name; int val, vl; u8 op; };              // op: 0 existe, '=', '^', '$', '*', '~', '|'
struct compound {
    u32 tag;                     // hash del nombre (0 = cualquiera)
    u32 id; u32 cls[MAXCLS]; u8 ncls, nattr; u8 comb;   // comb: con el compuesto de su izquierda: ' ', '>', '+', '~', 0 = ninguno
    struct cattr at[MAXATR];
    int ps; short nth_a, nth_b; int notc, nxt;                    // :not(...) -> índice de otro compuesto
    u8 pse;                                                  // 1 ::before, 2 ::after
};
struct rule { int c0, nc; int d0, nd; int spec, order; u8 origin, pse, lay, nreq; u32 req[4]; };   // req: clases/ids/etiquetas que tiene que haber entre los antepasados
struct decl { short prop; u8 imp; int name, nl, val, vl; };
static struct compound *CP; static int ncp, cpcap;
static struct rule *RU; static int nru, rucap;
static struct decl *DE; static int nde, decap;
static char *TX; static int ntx, txcap;                      // texto de los valores
static int order_ctr;
static int tx_put(const char *s, int n) {
    void *q = grow(TX, &txcap, ntx + n + 1, 1, 1 << 18); if (!q) return 0; TX = q;
    int a = ntx; for (int i = 0; i < n; i++) TX[a + i] = s[i]; TX[a + n] = 0; ntx += n + 1; return a;
}
// índice: id / clase / etiqueta del compuesto de la derecha -> reglas
#define NB 4096
static int bk_head[NB]; struct bent { u32 key; int rule, next; };
static struct bent *BE; static int nbe, becap;
static int univ[4096], nuniv;
static void bk_add(u32 key, int rule) {
    void *q = grow(BE, &becap, nbe + 1, sizeof(struct bent), 8192); if (!q) return; BE = q;
    int b = (int)(key & (NB - 1));
    BE[nbe].key = key; BE[nbe].rule = rule; BE[nbe].next = bk_head[b]; bk_head[b] = nbe++;
}

// ---------------- Propiedades ----------------
enum { PR_DISPLAY, PR_POSITION, PR_FLOAT, PR_CLEAR, PR_BOXSIZING, PR_OVERFLOW, PR_OVERFLOWX, PR_OVERFLOWY, PR_VISIBILITY,
       PR_WHITESPACE, PR_FLEXDIR, PR_FLEXWRAP, PR_FLEXFLOW, PR_JUSTIFY, PR_ALIGNITEMS, PR_ALIGNSELF, PR_ALIGNCONTENT,
       PR_PLACEITEMS, PR_PLACECONTENT, PR_TEXTALIGN, PR_VALIGN, PR_FONTFAMILY, PR_FONTWEIGHT, PR_FONTSTYLE, PR_FONTSIZE,
       PR_FONT, PR_LINEHEIGHT, PR_LETTERSP, PR_TEXTDECO, PR_TEXTDECOLINE, PR_TEXTTRANSFORM, PR_LISTSTYLE, PR_LISTSTYLETYPE,
       PR_OBJECTFIT, PR_COLOR, PR_BACKGROUND, PR_BGCOLOR, PR_BGIMAGE, PR_BGSIZE, PR_BGPOS, PR_BGREPEAT, PR_WIDTH, PR_HEIGHT,
       PR_MINW, PR_MINH, PR_MAXW, PR_MAXH, PR_MARGIN, PR_MT, PR_MR, PR_MB, PR_ML, PR_PADDING, PR_PT, PR_PR, PR_PB, PR_PL,
       PR_TOP, PR_RIGHT, PR_BOTTOM, PR_LEFT, PR_INSET, PR_BORDER, PR_BT, PR_BR, PR_BB, PR_BL, PR_BWIDTH, PR_BCOLOR, PR_BSTYLE,
       PR_BTW, PR_BRW, PR_BBW, PR_BLW, PR_BTC, PR_BRC, PR_BBC, PR_BLC, PR_BTS, PR_BRS, PR_BBS, PR_BLS, PR_RADIUS, PR_SHADOW,
       PR_FLEX, PR_GROW, PR_SHRINK, PR_BASIS, PR_GAP, PR_ROWGAP, PR_COLGAP, PR_ORDER, PR_GRIDCOLS, PR_GRIDROWS, PR_GRIDCOL,
       PR_GRIDCOLSTART, PR_GRIDCOLEND, PR_GRIDROW, PR_TRANSFORM, PR_ZINDEX, PR_OPACITY, PR_TEXTOVERFLOW, PR_CURSOR, PR_INDENT,
       PR_MINLINE, PR_MBLOCK, PR_PINLINE, PR_PBLOCK, PR_MIS, PR_MIE, PR_MBS, PR_MBE, PR_PIS, PR_PIE, PR_PBS, PR_PBE,
       PR_ASPECT, PR_BRTL, PR_INSETINLINE, PR_INSETBLOCK, PR_WORDBREAK, PR_GRIDAREA, PR_TEXTSHADOW, PR_CONTENT, PR_MASKIMG, PR_MASK, PR_GRIDAREAS, PR_GRIDTEMPLATE, PR_GRIDROWSTART, PR_GRIDROWEND, PR_SRC, PR_BSPACING, PR_JITEMS, PR_JSELF, PR_BACKDROP, PR_COUNT };
static const char *PROPS[PR_COUNT] = { "display", "position", "float", "clear", "box-sizing", "overflow", "overflow-x", "overflow-y", "visibility",
    "white-space", "flex-direction", "flex-wrap", "flex-flow", "justify-content", "align-items", "align-self", "align-content",
    "place-items", "place-content", "text-align", "vertical-align", "font-family", "font-weight", "font-style", "font-size",
    "font", "line-height", "letter-spacing", "text-decoration", "text-decoration-line", "text-transform", "list-style", "list-style-type",
    "object-fit", "color", "background", "background-color", "background-image", "background-size", "background-position", "background-repeat", "width", "height",
    "min-width", "min-height", "max-width", "max-height", "margin", "margin-top", "margin-right", "margin-bottom", "margin-left", "padding", "padding-top", "padding-right", "padding-bottom", "padding-left",
    "top", "right", "bottom", "left", "inset", "border", "border-top", "border-right", "border-bottom", "border-left", "border-width", "border-color", "border-style",
    "border-top-width", "border-right-width", "border-bottom-width", "border-left-width", "border-top-color", "border-right-color", "border-bottom-color", "border-left-color",
    "border-top-style", "border-right-style", "border-bottom-style", "border-left-style", "border-radius", "box-shadow",
    "flex", "flex-grow", "flex-shrink", "flex-basis", "gap", "row-gap", "column-gap", "order", "grid-template-columns", "grid-template-rows", "grid-column",
    "grid-column-start", "grid-column-end", "grid-row", "transform", "z-index", "opacity", "text-overflow", "cursor", "text-indent",
    "margin-inline", "margin-block", "padding-inline", "padding-block", "margin-inline-start", "margin-inline-end", "margin-block-start", "margin-block-end",
    "padding-inline-start", "padding-inline-end", "padding-block-start", "padding-block-end",
    "aspect-ratio", "border-top-left-radius", "inset-inline", "inset-block", "word-break", "grid-area", "text-shadow", "content", "mask-image", "mask", "grid-template-areas", "grid-template", "grid-row-start", "grid-row-end", "src", "border-spacing", "justify-items", "justify-self", "backdrop-filter" };
static int prop_id(const char *s, int n) {
    static u32 ph[PR_COUNT]; static int init;
    if (!init) { for (int i = 0; i < PR_COUNT; i++) { int l = 0; while (PROPS[i][l]) l++; ph[i] = hashs(PROPS[i], l); } init = 1; }
    char b[40]; if (n > 39) return -1;
    for (int i = 0; i < n; i++) b[i] = (char)lower(s[i]);
    if (n > 8 && b[0] == '-' && b[1] == 'w' && starts(b, n, "-webkit-")) { u32 h = hashs(b + 8, n - 8); for (int i = 0; i < PR_COUNT; i++) if (ph[i] == h) return i; return -1; }
    u32 h = hashs(b, n);
    for (int i = 0; i < PR_COUNT; i++) if (ph[i] == h) return i;
    if (eqn(b, n, "grid-gap")) return PR_GAP;
    // propiedades lógicas (escritura horizontal de izquierda a derecha): bloque = alto, línea = ancho
    if (eqn(b, n, "block-size")) return PR_HEIGHT; if (eqn(b, n, "inline-size")) return PR_WIDTH;
    if (eqn(b, n, "min-block-size")) return PR_MINH; if (eqn(b, n, "min-inline-size")) return PR_MINW;
    if (eqn(b, n, "max-block-size")) return PR_MAXH; if (eqn(b, n, "max-inline-size")) return PR_MAXW;
    if (eqn(b, n, "inset-inline-start")) return PR_LEFT; if (eqn(b, n, "inset-inline-end")) return PR_RIGHT;
    if (eqn(b, n, "inset-block-start")) return PR_TOP; if (eqn(b, n, "inset-block-end")) return PR_BOTTOM;
    if (eqn(b, n, "border-inline-start")) return PR_BL; if (eqn(b, n, "border-inline-end")) return PR_BR;
    if (eqn(b, n, "border-block-start")) return PR_BT; if (eqn(b, n, "border-block-end")) return PR_BB;
    if (eqn(b, n, "grid-row-gap")) return PR_ROWGAP;
    if (eqn(b, n, "grid-column-gap")) return PR_COLGAP;
    if (eqn(b, n, "word-wrap") || eqn(b, n, "overflow-wrap")) return PR_WORDBREAK;
    return -1;
}

// ---------------- Lectura de hojas ----------------
static int parse_compound(const char *s, int n, int *spec, struct compound *c);
static int parse_selector(const char *s, int n, int *c0, int *nc, int *spec) {
    // de izquierda a derecha; se guardan en orden y se emparejan de derecha a izquierda
    *c0 = ncp; *nc = 0; *spec = 0; struct compound L[24]; int save = ncp;
    int i = 0; u8 comb = 0;
    while (i < n) {
        int sp = 0; while (i < n && is_sp(s[i])) { i++; sp = 1; }
        if (i >= n) break;
        if (s[i] == '>' || s[i] == '+' || s[i] == '~') { comb = (u8)s[i]; i++; continue; }
        if (sp && *nc) comb = comb ? comb : ' ';
        int k = i, depth = 0; char q = 0;
        while (k < n) {
            char c = s[k];
            if (q) { if (c == q) q = 0; k++; continue; }
            if (c == '"' || c == '\'') { q = c; k++; continue; }
            if (c == '(' || c == '[') depth++;
            else if (c == ')' || c == ']') depth--;
            else if (!depth && (is_sp(c) || c == '>' || c == '+' || c == '~')) break;
            k++;
        }
        if (*nc >= 24) return 0;
        if (!parse_compound(s + i, k - i, spec, &L[*nc])) { ncp = save; return 0; }   // los :not() internos van antes en CP
        L[*nc].comb = *nc ? (comb ? comb : ' ') : 0;
        (*nc)++; comb = 0; i = k;
    }
    if (!*nc) return 0;
    void *g = grow(CP, &cpcap, ncp + *nc + 1, sizeof(struct compound), 4096); if (!g) { ncp = save; return 0; } CP = g;
    *c0 = ncp; for (int z = 0; z < *nc; z++) CP[ncp++] = L[z];          // compuestos seguidos
    return 1;
}
static int parse_nth(const char *s, int n, short *a, short *b) {
    while (n && is_sp(*s)) { s++; n--; }
    while (n && is_sp(s[n - 1])) n--;
    if (eqn(s, n, "odd")) { *a = 2; *b = 1; return 1; }
    if (eqn(s, n, "even")) { *a = 2; *b = 0; return 1; }
    int i = 0, sign = 1, v = 0, has = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) { if (s[i] == '-') sign = -1; i++; }
    while (i < n && s[i] >= '0' && s[i] <= '9') { v = v * 10 + s[i++] - '0'; has = 1; }
    if (i < n && lower(s[i]) == 'n') {
        *a = (short)(sign * (has ? v : 1)); i++;
        while (i < n && is_sp(s[i])) i++;
        int bs = 1; if (i < n && (s[i] == '+' || s[i] == '-')) { if (s[i] == '-') bs = -1; i++; }
        while (i < n && is_sp(s[i])) i++;
        int bv = 0; while (i < n && s[i] >= '0' && s[i] <= '9') bv = bv * 10 + s[i++] - '0';
        *b = (short)(bs * bv); return 1;
    }
    *a = 0; *b = (short)(sign * v); return has;
}
static int parse_compound(const char *s, int n, int *spec, struct compound *c) {
    for (int z = 0; z < (int)sizeof *c; z++) ((u8 *)c)[z] = 0;
    c->notc = -1; c->nxt = -1;
    int i = 0;
    while (i < n) {
        char ch = s[i];
        if (ch == '*') { i++; continue; }
        if (ch == '.' || ch == '#') {
            i++; int k = i; char nb[160]; int nl = 0;       // con escapes de CSS: .md\:flex, .w-\[400px\], .\31 0
            while (k < n && ident((u8)s[k])) {
                if (s[k] == '\\' && k + 1 < n) {
                    k++; int hx = 0, nh = 0;
                    while (nh < 6 && k < n && ((s[k] >= '0' && s[k] <= '9') || (lower(s[k]) >= 'a' && lower(s[k]) <= 'f'))) { hx = hx * 16 + (s[k] <= '9' ? s[k] - '0' : lower(s[k]) - 'a' + 10); k++; nh++; }
                    if (nh) { if (k < n && is_sp(s[k])) k++; if (hx < 0x80) { if (nl < 159) nb[nl++] = (char)hx; } else if (hx < 0x800) { if (nl < 158) { nb[nl++] = (char)(0xC0 | hx >> 6); nb[nl++] = (char)(0x80 | (hx & 63)); } } else if (nl < 157) { nb[nl++] = (char)(0xE0 | hx >> 12); nb[nl++] = (char)(0x80 | (hx >> 6 & 63)); nb[nl++] = (char)(0x80 | (hx & 63)); } }
                    else { if (nl < 159) nb[nl++] = s[k]; k++; }
                    continue;
                }
                if (nl < 159) nb[nl++] = s[k]; k++;
            }
            if (k == i) return 0;
            u32 h = hashs(nb, nl);
            if (ch == '#') { c->id = h; *spec += 10000; }
            else { if (c->ncls >= MAXCLS) return 0; c->cls[c->ncls++] = h; *spec += 100; }
            i = k; continue;
        }
        if (ch == '[') {
            int k = i + 1; while (k < n && s[k] != ']') k++;
            if (c->nattr >= MAXATR) return 0;
            struct cattr *a = &c->at[c->nattr++];
            int p = i + 1; while (p < k && is_sp(s[p])) p++;
            int n0 = p; while (p < k && (ident((u8)s[p]) || s[p] == ':')) p++;
            char nb[40]; int nl = 0; for (int z = n0; z < p && nl < 39; z++) nb[nl++] = (char)lower(s[z]);
            a->name = hashs(nb, nl);
            while (p < k && is_sp(s[p])) p++;
            if (p < k && s[p] != '=') { a->op = (u8)s[p]; p++; }
            if (p < k && s[p] == '=') { if (!a->op) a->op = '='; p++;
                while (p < k && is_sp(s[p])) p++;
                int v0 = p, v1;
                if (p < k && (s[p] == '"' || s[p] == '\'')) { char q = s[p]; v0 = ++p; while (p < k && s[p] != q) p++; v1 = p; }
                else { while (p < k && !is_sp(s[p])) p++; v1 = p; }
                a->val = tx_put(s + v0, v1 - v0); a->vl = v1 - v0;
            }
            *spec += 100; i = k + 1; continue;
        }
        if (ch == ':') {
            int el = i + 1 < n && s[i + 1] == ':';
            i += el ? 2 : 1;
            int k = i; while (k < n && ident((u8)s[k])) k++;
            const char *p = s + i; int pl = k - i;
            int a0 = -1, a1 = -1;
            if (k < n && s[k] == '(') { int d = 1, z = k + 1; while (z < n && d) { if (s[z] == '(') d++; else if (s[z] == ')') d--; z++; } a0 = k + 1; a1 = z - 1; k = z; }
            if (eqn(p, pl, "before") || eqn(p, pl, "after")) { c->pse = p[0] == 'b' ? 1 : 2; *spec += 1; i = k; continue; }
            if (el || eqn(p, pl, "before") || eqn(p, pl, "after") || eqn(p, pl, "first-letter") || eqn(p, pl, "first-line") ||
                eqn(p, pl, "placeholder") || eqn(p, pl, "selection") || eqn(p, pl, "marker") || eqn(p, pl, "backdrop") ||
                starts(p, pl, "-webkit") || starts(p, pl, "-moz") || starts(p, pl, "-ms")) return 0;   // pseudo-elementos: no
            if (eqn(p, pl, "first-child")) c->ps |= PS_FIRST;
            else if (eqn(p, pl, "last-child")) c->ps |= PS_LAST;
            else if (eqn(p, pl, "only-child")) c->ps |= PS_ONLY;
            else if (eqn(p, pl, "first-of-type")) c->ps |= PS_FIRSTTYPE;
            else if (eqn(p, pl, "last-of-type")) c->ps |= PS_LASTTYPE;
            else if (eqn(p, pl, "root")) c->ps |= PS_ROOT;
            else if (eqn(p, pl, "empty")) c->ps |= PS_EMPTY;
            else if (eqn(p, pl, "checked")) c->ps |= PS_CHECKED;
            else if (eqn(p, pl, "disabled")) c->ps |= PS_DISABLED;
            else if (eqn(p, pl, "link") || eqn(p, pl, "any-link")) c->ps |= PS_LINK;
            else if (eqn(p, pl, "nth-child") || eqn(p, pl, "nth-last-child") || eqn(p, pl, "nth-of-type")) {
                if (a0 < 0 || !parse_nth(s + a0, a1 - a0, &c->nth_a, &c->nth_b)) return 0;
                c->ps |= p[4] == 'l' ? PS_LASTNTH : PS_NTH;
            }
            else if (eqn(p, pl, "not")) {
                if (a0 < 0) return 0;
                { int z = a0; while (z < a1 && is_sp(s[z])) z++; if (z >= a1) return 0; }
                // :not(a, b) = ni a ni b: cada alternativa simple se encadena
                int q = a0, best = 0;
                while (q < a1) { int e = q, dd = 0; while (e < a1 && (s[e] != ',' || dd)) { if (s[e] == '(') dd++; else if (s[e] == ')') dd--; e++; }
                    int b0 = q, b1 = e; while (b0 < b1 && is_sp(s[b0])) b0++; while (b1 > b0 && is_sp(s[b1 - 1])) b1--;
                    for (int z = b0; z < b1; z++) if (s[z] == ' ' || s[z] == '>' || s[z] == '+' || s[z] == '~') return 0;   // solo compuestos
                    void *g = grow(CP, &cpcap, ncp + 2, sizeof(struct compound), 4096); if (!g) return 0; CP = g;
                    int sub = ncp++; int sp2 = 0; struct compound tmp;
                    if (!parse_compound(s + b0, b1 - b0, &sp2, &tmp)) { ncp--; return 0; }
                    tmp.nxt = c->notc; CP[sub] = tmp; c->notc = sub; c->ps |= PS_NOT; if (sp2 > best) best = sp2;
                    q = e + 1; }
                *spec += best;
            }
            else if (eqn(p, pl, "is") || eqn(p, pl, "where") || eqn(p, pl, "matches")) {
                if (a0 < 0) return 0;                       // :is(a) con un solo selector simple
                { int z = a0; while (z < a1 && is_sp(s[z])) z++; if (z >= a1) return 0; }   // :is() vacío no casa con nada (antes casaba con todo)
                for (int z = a0; z < a1; z++) if (s[z] == ',' || s[z] == ' ') return 0;
                int sp2 = 0; struct compound tmp;
                if (!parse_compound(s + a0, a1 - a0, &sp2, &tmp)) return 0;
                if (tmp.tag) c->tag = tmp.tag;
                if (tmp.id) c->id = tmp.id;
                for (int z = 0; z < tmp.ncls && c->ncls < MAXCLS; z++) c->cls[c->ncls++] = tmp.cls[z];
                if (p[0] != 'w') *spec += sp2;
            }
            else if (eqn(p, pl, "hover")) { c->ps |= PS_HOVER; rc_has_hover = 1; }
            else if (eqn(p, pl, "focus") || eqn(p, pl, "active") || eqn(p, pl, "visited") || eqn(p, pl, "focus-within") ||
                     eqn(p, pl, "focus-visible") || eqn(p, pl, "target") || eqn(p, pl, "invalid") || eqn(p, pl, "indeterminate") || eqn(p, pl, "has") ||
                     eqn(p, pl, "placeholder-shown") || eqn(p, pl, "autofill") || eqn(p, pl, "fullscreen") || eqn(p, pl, "modal") || eqn(p, pl, "open") ||
                     eqn(p, pl, "popover-open")) c->ps |= PS_NEVER;
            else if (eqn(p, pl, "defined") || eqn(p, pl, "enabled") || eqn(p, pl, "valid") || eqn(p, pl, "required") || eqn(p, pl, "optional") || eqn(p, pl, "lang") || eqn(p, pl, "dir") || eqn(p, pl, "scope")) { }
            else return 0;
            *spec += 100; i = k; continue;
        }
        if (ident((u8)ch)) {
            int k = i; while (k < n && ident((u8)s[k])) k++;
            char b[40]; int l = 0; for (int z = i; z < k && l < 39; z++) b[l++] = (char)lower(s[z]);
            c->tag = hashs(b, l); *spec += 1; i = k; continue;
        }
        return 0;
    }
    return 1;
}
extern const char *rc_base; void web_resolve_base(const char *href, const char *base, char *out);
static void parse_decls(const char *s, int n, int *d0, int *nd) {
    *d0 = nde; *nd = 0;
    int i = 0;
    while (i < n) {
        while (i < n && (is_sp(s[i]) || s[i] == ';')) i++;
        int p0 = i; while (i < n && s[i] != ':' && s[i] != ';' && s[i] != '{' && s[i] != '}') i++;
        int p1 = i; while (p1 > p0 && is_sp(s[p1 - 1])) p1--;
        if (i >= n || s[i] != ':') { int d = 0; while (i < n && (s[i] != ';' || d)) { if (s[i] == '{') d++; if (s[i] == '}') d--; i++; } continue; }
        i++;
        int v0 = i, depth = 0; char q = 0;
        while (i < n) { char c = s[i]; if (q) { if (c == q) q = 0; } else if (c == '"' || c == '\'') q = c; else if (c == '(') depth++; else if (c == ')') depth--; else if (c == ';' && depth <= 0) break; i++; }
        int v1 = i;
        while (v0 < v1 && is_sp(s[v0])) v0++;
        while (v1 > v0 && is_sp(s[v1 - 1])) v1--;
        int imp = 0;
        for (int k = v1 - 1; k > v0; k--) if (s[k] == '!') { if (starts(s + k + 1, v1 - k - 1, "important") || (k + 1 < v1 && is_sp(s[k + 1]))) { imp = 1; v1 = k; while (v1 > v0 && is_sp(s[v1 - 1])) v1--; } break; }
        if (p1 <= p0) continue;
        short pid;
        int custom = p1 - p0 > 2 && s[p0] == '-' && s[p0 + 1] == '-';
        int csch = !custom && eqn(s + p0, p1 - p0, "color-scheme");
        if (custom || csch) pid = -2; else { pid = (short)prop_id(s + p0, p1 - p0); if (pid < 0) continue; }
        void *g = grow(DE, &decap, nde + 1, sizeof(struct decl), 8192); if (!g) return; DE = g;
        struct decl *d = &DE[nde++]; (*nd)++;
        d->prop = pid; d->imp = (u8)imp;
        d->name = custom ? tx_put(s + p0, p1 - p0) : csch ? tx_put("--bega-cs", 9) : 0; d->nl = custom ? p1 - p0 : csch ? 9 : 0;
        d->val = tx_put(s + v0, v1 - v0); d->vl = v1 - v0;
        if (rc_base && v1 - v0 < 3000) {                           // url() relativas: se resuelven ya, con la dirección de la hoja
            int has = 0; for (int k = v0; k + 4 < v1; k++) if (s[k] == 'u' && s[k + 1] == 'r' && s[k + 2] == 'l' && s[k + 3] == '(') { has = 1; break; }
            if (has) { static char ob[6000]; int o = 0;
                for (int k = v0; k < v1 && o < 5600; ) {
                    if (k + 4 < v1 && s[k] == 'u' && s[k + 1] == 'r' && s[k + 2] == 'l' && s[k + 3] == '(') {
                        int a = k + 4; while (a < v1 && is_sp(s[a])) a++; char qq = 0; if (a < v1 && (s[a] == '"' || s[a] == '\'')) qq = s[a++];
                        int b = a; while (b < v1 && (qq ? s[b] != qq : s[b] != ')')) b++;
                        int rel = b - a > 0 && b - a < 290 && !starts(s + a, b - a, "data:") && !starts(s + a, b - a, "http:") && !starts(s + a, b - a, "https:") && !(b - a > 1 && s[a] == '/' && s[a + 1] == '/') && s[a] != '#';
                        if (rel) { char u[300], ab[300]; int l = 0; for (int z = a; z < b; z++) u[l++] = s[z]; u[l] = 0; web_resolve_base(u, rc_base, ab);
                            const char *pre = "url(\""; for (int z = 0; pre[z]; z++) ob[o++] = pre[z]; for (int z = 0; ab[z] && o < 5900; z++) ob[o++] = ab[z]; ob[o++] = '"';
                            k = b; if (qq && k < v1) k++; continue; }
                    }
                    ob[o++] = s[k++];
                }
                d->val = tx_put(ob, o); d->vl = o; }
        }
    }
}
static float g_vw = 1280, g_vh = 800;
// Consultas @media: listas con comas (o), «not», «only», tipos de medio, «and»/«or» y rangos (width>=768px)
static float mq_num(const char *q, int n, int *z) {
    float v = 0, f = 0, d = 1; int k = *z; while (k < n && is_sp(q[k])) k++;
    if (k + 5 < n && starts(q + k, n - k, "calc(")) {         // calc(48rem - .02px)
        int e = k + 5, dd = 1; while (e < n && dd) { if (q[e] == '(') dd++; else if (q[e] == ')') dd--; e++; }
        int z2 = k + 5; float a = mq_num(q, e - 1, &z2); while (z2 < e - 1 && is_sp(q[z2])) z2++;
        if (z2 < e - 1 && (q[z2] == '-' || q[z2] == '+')) { char op = q[z2++]; float b = mq_num(q, e - 1, &z2); a = op == '-' ? a - b : a + b; }
        *z = e; return a;
    }
    while (k < n && q[k] >= '0' && q[k] <= '9') v = v * 10 + q[k++] - '0';
    if (k < n && q[k] == '.') { k++; while (k < n && q[k] >= '0' && q[k] <= '9') { f = f * 10 + q[k++] - '0'; d *= 10; } }
    v += f / d;
    if (k + 1 < n && (lower(q[k]) == 'e' || lower(q[k]) == 'r') && lower(q[k + 1]) == 'm') { v *= 16; k += 2; }
    else if (k + 2 < n && lower(q[k]) == 'r' && lower(q[k + 1]) == 'e' && lower(q[k + 2]) == 'm') { v *= 16; k += 3; }
    while (k < n && (lower(q[k]) >= 'a' && lower(q[k]) <= 'z')) k++;
    *z = k; return v;
}
static int mq_cmp(float a, const char *op, int ol, float b) {
    if (ol == 2 && op[0] == '>' ) return a >= b; if (ol == 2 && op[0] == '<') return a <= b;
    if (ol == 1 && op[0] == '>') return a > b; if (ol == 1 && op[0] == '<') return a < b; if (ol == 1 && op[0] == '=') return a == b;
    return 1;
}
extern int rnd_prefers_dark;
static int mq_feature(const char *q, int n, float vw, float vh) {      // contenido de un paréntesis
    int k = 0; while (k < n && is_sp(q[k])) k++;
    if (k < n && q[k] == '(') { // anidado: (not (x)) / ((a) or (b))
        return 1;
    }
    if (starts(q + k, n - k, "not ")) { return !mq_feature(q + k + 4, n - k - 4, vw, vh); }
    // forma «nombre: valor» o rangos «width >= 768px», «400px <= width < 800px»
    int e = k; while (e < n && (q[e] == '-' || (lower(q[e]) >= 'a' && lower(q[e]) <= 'z'))) e++;
    const char *nm = q + k; int nl = e - k;
    int z = e; while (z < n && is_sp(q[z])) z++;
    if (nl == 0) {                    // empieza por número: «400px <= width <= 800px»
        float a = mq_num(q, n, &z); while (z < n && is_sp(q[z])) z++;
        int o1 = z; while (z < n && (q[z] == '<' || q[z] == '>' || q[z] == '=')) z++; int ol1 = z - o1;
        while (z < n && is_sp(q[z])) z++;
        int f0 = z; while (z < n && (q[z] == '-' || (lower(q[z]) >= 'a' && lower(q[z]) <= 'z'))) z++;
        float fv = eqn(q + f0, z - f0, "width") ? vw : eqn(q + f0, z - f0, "height") ? vh : 0;
        int ok = mq_cmp(a, q + o1, ol1, fv); // a op fv
        while (z < n && is_sp(q[z])) z++;
        if (z < n && (q[z] == '<' || q[z] == '>')) { int o2 = z; while (z < n && (q[z] == '<' || q[z] == '>' || q[z] == '=')) z++; float c = mq_num(q, n, &z); ok = ok && mq_cmp(fv, q + o2, z - o2 > 2 ? 2 : (int)(z - o2), c); }
        return ok;
    }
    float fv = -1; int mn = 0, mx = 0;
    if (eqn(nm, nl, "width")) fv = vw; else if (eqn(nm, nl, "height")) fv = vh;
    else if (eqn(nm, nl, "min-width")) { fv = vw; mn = 1; } else if (eqn(nm, nl, "max-width")) { fv = vw; mx = 1; }
    else if (eqn(nm, nl, "min-height")) { fv = vh; mn = 1; } else if (eqn(nm, nl, "max-height")) { fv = vh; mx = 1; }
    else if (eqn(nm, nl, "min-device-width") || eqn(nm, nl, "min-device-height")) { fv = vw; mn = 1; }
    else if (eqn(nm, nl, "max-device-width") || eqn(nm, nl, "max-device-height")) { fv = vw; mx = 1; }
    if (fv >= 0) {
        if (z < n && q[z] == ':') { z++; float v = mq_num(q, n, &z); return mn ? fv >= v : mx ? fv <= v : fv == v; }
        int o = z; while (z < n && (q[z] == '<' || q[z] == '>' || q[z] == '=')) z++;
        if (z == o) return 1;
        float v = mq_num(q, n, &z); return mq_cmp(fv, q + o, z - o > 2 ? 2 : z - o, v);
    }
    // otras características
    const char *v = q + z; int vl = 0; if (z < n && q[z] == ':') { z++; while (z < n && is_sp(q[z])) z++; v = q + z; while (z + vl < n && !is_sp(q[z + vl]) && q[z + vl] != ')') vl++; }
    if (eqn(nm, nl, "prefers-color-scheme")) return vl && eqn(v, vl, rnd_prefers_dark ? "dark" : "light");
    if (eqn(nm, nl, "prefers-reduced-motion")) return !vl || eqn(v, vl, "no-preference");
    if (eqn(nm, nl, "prefers-contrast")) return !vl ? 0 : eqn(v, vl, "no-preference");
    if (eqn(nm, nl, "forced-colors")) return vl && eqn(v, vl, "none");
    if (eqn(nm, nl, "inverted-colors")) return vl && eqn(v, vl, "none");
    if (eqn(nm, nl, "hover") || eqn(nm, nl, "any-hover")) return !vl || eqn(v, vl, "hover");
    if (eqn(nm, nl, "pointer") || eqn(nm, nl, "any-pointer")) return !vl || eqn(v, vl, "fine");
    if (eqn(nm, nl, "orientation")) return vl && eqn(v, vl, vw >= vh ? "landscape" : "portrait");
    if (eqn(nm, nl, "display-mode")) return vl && eqn(v, vl, "browser");
    if (eqn(nm, nl, "scripting")) return vl && eqn(v, vl, "enabled");
    if (eqn(nm, nl, "update")) return vl && eqn(v, vl, "fast");
    if (eqn(nm, nl, "color") || eqn(nm, nl, "min-color")) return 1;
    if (eqn(nm, nl, "monochrome")) return vl && v[0] == '0';
    if (eqn(nm, nl, "min-resolution") || eqn(nm, nl, "-webkit-min-device-pixel-ratio") || eqn(nm, nl, "min--moz-device-pixel-ratio")) { int zz = z; float r = mq_num(q, n, &zz); return r <= 1.01f || (vl > 3 && starts(v + vl - 3, 3, "dpi") && r <= 97); }
    if (eqn(nm, nl, "max-resolution") || eqn(nm, nl, "-webkit-max-device-pixel-ratio")) return 1;
    if (eqn(nm, nl, "dynamic-range") || eqn(nm, nl, "video-dynamic-range")) return vl && eqn(v, vl, "standard");
    return 0;
}
static int mq_one(const char *q, int n, float vw, float vh) {          // una consulta sin comas
    int i = 0; while (i < n && is_sp(q[i])) i++;
    int neg = 0;
    if (starts(q + i, n - i, "not ")) { neg = 1; i += 4; } else if (starts(q + i, n - i, "only ")) i += 5;
    int ok = 1, isor = 0;
    while (i < n) {
        while (i < n && is_sp(q[i])) i++;
        if (i >= n) break;
        if (q[i] == '(') {
            int d = 0, k = i; for (; k < n; k++) { if (q[k] == '(') d++; else if (q[k] == ')' && --d == 0) break; }
            int r;
            int j = i + 1; while (j < k && is_sp(q[j])) j++;
            if (j < k && q[j] == '(') r = mq_one(q + i + 1, k - i - 1, vw, vh); else r = mq_feature(q + i + 1, k - i - 1, vw, vh);
            ok = isor ? (ok || r) : (ok && r); isor = 0;
            i = k + 1; continue;
        }
        int e = i; while (e < n && !is_sp(q[e]) && q[e] != '(') e++;
        if (eqn(q + i, e - i, "and")) { }
        else if (eqn(q + i, e - i, "or")) isor = 1;
        else if (eqn(q + i, e - i, "not")) { // «not (x)» dentro de una condición
            int k = e; while (k < n && is_sp(q[k])) k++;
            if (k < n && q[k] == '(') { int d = 0, m = k; for (; m < n; m++) { if (q[m] == '(') d++; else if (q[m] == ')' && --d == 0) break; } int r = !mq_feature(q + k + 1, m - k - 1, vw, vh); ok = ok && r; i = m + 1; continue; }
        }
        else if (eqn(q + i, e - i, "all") || eqn(q + i, e - i, "screen")) { }
        else ok = 0;                                       // print, speech, tv…
        i = e;
    }
    return neg ? !ok : ok;
}
static int media_ok(const char *q, int n, float vw) {
    float vh = vw == g_vw ? g_vh : vw * 0.625f;
    int any = 0, i = 0, d = 0, s0 = 0;
    for (; i <= n; i++) {
        if (i < n && q[i] == '(') d++; else if (i < n && q[i] == ')') d--;
        if (i == n || (q[i] == ',' && d == 0)) { int k = s0; while (k < i && is_sp(q[k])) k++; if (k < i && mq_one(q + s0, i - s0, vw, vh)) any = 1; else if (k >= i && n == 0) any = 1; s0 = i + 1; }
    }
    return n == 0 || any;
}
// @layer: orden de capas en cascada (sin capa = 63, gana)
static const char *g_scs; static int g_scl;
static u32 LN[62]; static int nln, g_lay = 63; static u32 g_layh; static int lay_anon;
static int lay_id(u32 h) { for (int i = 0; i < nln; i++) if (LN[i] == h) return i; if (nln < 62) { LN[nln] = h; return nln++; } return 61; }
static u32 lay_hash(const char *s, int n) { while (n && is_sp(*s)) { s++; n--; } while (n && is_sp(s[n - 1])) n--;
    u32 h = g_layh; int a = 0; for (int i = 0; i <= n; i++) if (i == n || s[i] == '.') { h = h * 31u + hashs(s + a, i - a) + 1; if (i < n) lay_id(h); a = i + 1; } return h; }
static void lay_list(const char *s, int n) { int i = 0; while (i < n) { int j = i; while (j < n && s[j] != ',') j++; lay_id(lay_hash(s + i, j - i)); i = j + 1; } }
static void add_one(const char *ps, int pl, int d0, int nd, int origin, int sadj) {
    int c0, nc, spec;
        if (parse_selector(ps, pl, &c0, &nc, &spec)) {
            void *g = grow(RU, &rucap, nru + 1, sizeof(struct rule), 4096);
            if (g) {
                RU = g; struct rule *r = &RU[nru];
                r->c0 = c0; r->nc = nc; r->d0 = d0; r->nd = nd; r->spec = spec - sadj < 0 ? 0 : spec - sadj; r->order = order_ctr++; r->origin = (u8)origin; r->lay = (u8)g_lay; r->pse = CP[c0 + nc - 1].pse;
                struct compound *k = &CP[c0 + nc - 1];
                r->nreq = 0;
                for (int i = c0 + nc - 1; i > c0; i--) {           // de derecha a izquierda, mientras sean antepasados
                    u8 cb = CP[i].comb; if (cb != ' ' && cb != '>') break;
                    const struct compound *A = &CP[i - 1];
                    if (A->id && r->nreq < 4) r->req[r->nreq++] = A->id;
                    for (int z = 0; z < A->ncls && r->nreq < 4; z++) r->req[r->nreq++] = A->cls[z];
                    if (A->tag && r->nreq < 4) r->req[r->nreq++] = A->tag;
                }
                if (k->id) bk_add(k->id * 3 + 1, nru);
                else if (k->ncls) bk_add(k->cls[0] * 3 + 2, nru);
                else if (k->tag) bk_add(k->tag * 3, nru);
                else if (k->nattr) bk_add((k->at[0].name * 3 + 2) ^ 0xA5A5A5A5u, nru);   // [atributo]: solo para los que lo tienen
                else if (nuniv < 4096) univ[nuniv++] = nru;
                nru++;
            }
        }
}
// :is()/:where() con listas o combinadores al principio de un compuesto: se despliega en selectores sueltos
static int g_nexp;
static void add_exp(const char *ps, int pl, int d0, int nd, int origin, int sadj, int dep) {
    for (int z = 0; z + 4 < pl && dep < 4; z++) {
        if (ps[z] != ':' || (z && !(is_sp(ps[z - 1]) || ps[z - 1] == '>' || ps[z - 1] == '+' || ps[z - 1] == '~'))) continue;
        int w = starts(ps + z + 1, pl - z - 1, "where("), is = starts(ps + z + 1, pl - z - 1, "is("), mt = starts(ps + z + 1, pl - z - 1, "matches(");
        if (!w && !is && !mt) continue;
        int a0 = z + (w ? 7 : is ? 4 : 9), k = a0, d = 1; while (k < pl && d) { if (ps[k] == '(') d++; else if (ps[k] == ')') d--; k++; }
        if (d) return; int a1 = k - 1, cx = 0;
        for (int q = a0; q < a1; q++) if (ps[q] == ',' || ps[q] == ' ' || ps[q] == '>' || ps[q] == '+' || ps[q] == '~') cx = 1;
        if (!cx) continue;
        int q = a0;
        while (q < a1) { int e = q, dd = 0; while (e < a1 && (ps[e] != ',' || dd)) { if (ps[e] == '(') dd++; else if (ps[e] == ')') dd--; e++; }
            char buf[600]; int o = 0, al = e - q;
            if (z + al + (pl - k) + 2 < (int)sizeof buf && g_nexp < 64) {
                for (int t = 0; t < z; t++) buf[o++] = ps[t];
                for (int t = q; t < e; t++) buf[o++] = ps[t];
                for (int t = k; t < pl; t++) buf[o++] = ps[t];
                int adj = sadj;
                if (w) { int c0, nc, sp = 0, save = ncp; if (parse_selector(ps + q, al, &c0, &nc, &sp)) adj += sp; ncp = save; }
                g_nexp++; add_exp(buf, o, d0, nd, origin, adj, dep + 1);
            }
            q = e + 1; }
        return;
    }
    add_one(ps, pl, d0, nd, origin, sadj);
}
static void add_rule(const char *sel, int sl, int d0, int nd, int origin) {
    int i = 0;
    while (i < sl) {
        int e = i, depth = 0;
        while (e < sl && (sel[e] != ',' || depth)) { if (sel[e] == '(') depth++; else if (sel[e] == ')') depth--; e++; }
        const char *ps = sel + i; int pl = e - i; static char sbuf[512];
        if (g_scl > 0 && g_scl + pl + 2 < (int)sizeof sbuf) {     // @scope (X): solo dentro de X
            int o = 0, z = 0, found = 0;
            while (z < pl && is_sp(ps[z])) z++;
            for (; z < pl; z++) { if (z + 6 <= pl && !found && ps[z] == ':' && starts(ps + z + 1, pl - z - 1, "scope")) { for (int q = 0; q < g_scl; q++) sbuf[o++] = g_scs[q]; z += 5; found = 1; continue; } sbuf[o++] = ps[z]; }
            if (!found) { if (o + g_scl + 1 >= (int)sizeof sbuf) o = 0; for (int t = o - 1; t >= 0; t--) sbuf[t + g_scl + 1] = sbuf[t]; for (int q = 0; q < g_scl; q++) sbuf[q] = g_scs[q]; sbuf[g_scl] = ' '; o += g_scl + 1; }
            ps = sbuf; pl = o;
        }
        g_nexp = 0; add_exp(ps, pl, d0, nd, origin, 0, 0);
        i = e + 1;
    }
}
void rc_viewport(float vw, float vh) { g_vw = vw; g_vh = vh; }
// ---- @font-face: letras que trae la página ----
struct rc_font rc_fonts[RC_NFONT]; int rc_nfonts;
static char fam_names[16][48]; static int nfam;
const char *rc_base;                                       // dirección de la hoja que se está leyendo (para url() relativas)
void rc_fonts_reset(void) { rc_nfonts = 0; nfam = 0; }
static int strlen_(const char *a) { int n = 0; while (a[n]) n++; return n; }
static int strcmp_(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
static int fam_id(const char *x, int xl) {                 // 3.. = familias de la página
    for (int i = 0; i < nfam; i++) if (eqn(x, xl, fam_names[i])) return 3 + i;
    return -1;
}
static void font_face(const char *b, int n) {
    int d0, nd; parse_decls(b, n, &d0, &nd);
    char fam[48] = ""; int bold = 0, italic = 0; const char *src = 0; int sl = 0;
    for (int i = d0; i < d0 + nd; i++) {
        const char *v = TX + DE[i].val; int vl = DE[i].vl;
        if (DE[i].prop == PR_FONTFAMILY) { if (vl && (v[0] == '"' || v[0] == '\'')) { v++; vl -= 2; } int l = 0; for (; l < vl && l < 47; l++) fam[l] = (char)lower(v[l]); fam[l] = 0; }
        else if (DE[i].prop == PR_FONTWEIGHT) { int w = 0; for (int k = 0; k < vl && v[k] >= '0' && v[k] <= '9'; k++) w = w * 10 + v[k] - '0'; if (w >= 600 || starts(v, vl, "bold")) bold = 1; }
        else if (DE[i].prop == PR_FONTSTYLE) { if (starts(v, vl, "italic") || starts(v, vl, "oblique")) italic = 1; }
        else if (DE[i].prop == PR_SRC) { src = v; sl = vl; }
    }
    nde = d0;                                              // no son reglas de elementos
    if (!fam[0] || !src || rc_nfonts >= RC_NFONT) return;
    // elegir la primera url() que no sea WOFF2
    char best[300]; best[0] = 0;
    for (int i = 0; i + 4 < sl; i++) {
        if (!starts(src + i, sl - i, "url(")) continue;
        int a = i + 4; while (a < sl && is_sp(src[a])) a++;
        char q = 0; if (src[a] == '"' || src[a] == '\'') q = src[a++];
        int e = a; while (e < sl && (q ? src[e] != q : src[e] != ')')) e++;
        int f = e; while (f < sl && src[f] != ',') f++;              // format(...) de esta entrada
        int w2 = 0; for (int k = e; k + 5 <= f; k++) if (starts(src + k, f - k, "woff2")) w2 = 1;
        for (int k = a; k + 6 <= e; k++) if (starts(src + k, e - k, ".woff2")) w2 = 1;
        if (!w2 && e - a > 3 && e - a < 290 && !starts(src + a, e - a, "data:")) { int l = 0; for (int k = a; k < e; k++) best[l++] = src[k]; best[l] = 0; break; }
        i = e;
    }
    if (!best[0]) return;
    struct rc_font *F = &rc_fonts[rc_nfonts];
    char abs[300]; web_resolve_base(best, rc_base, abs);
    for (int i = 0; i < rc_nfonts; i++) if (!strcmp_(rc_fonts[i].url, abs) && rc_fonts[i].bold == bold && rc_fonts[i].italic == italic && !strcmp_(rc_fonts[i].fam, fam)) return;
    int l = 0; for (; abs[l] && l < 299; l++) F->url[l] = abs[l]; F->url[l] = 0;
    l = 0; for (; fam[l] && l < 47; l++) F->fam[l] = fam[l]; F->fam[l] = 0;
    F->bold = (unsigned char)bold; F->italic = (unsigned char)italic; F->face = -1; F->state = 0;
    if (fam_id(fam, (int)strlen_(fam)) < 0 && nfam < 16) { l = 0; for (; fam[l]; l++) fam_names[nfam][l] = fam[l]; fam_names[nfam][l] = 0; nfam++; }
    F->famid = fam_id(fam, (int)strlen_(fam));
    rc_nfonts++;
}
int rc_web_face(int family, int bold, int italic) {        // la cara cargada que mejor encaja (o -1)
    int best = -1, bs = -1;
    for (int i = 0; i < rc_nfonts; i++) {
        if (rc_fonts[i].famid != family || rc_fonts[i].face < 0) continue;
        int sc = (rc_fonts[i].bold == bold) * 2 + (rc_fonts[i].italic == italic);
        if (sc > bs) { bs = sc; best = rc_fonts[i].face; }
    }
    return best;
}
void rc_reset(void) {
    ncp = nru = nde = ntx = nbe = nuniv = 0; order_ctr = 0; nln = 0; g_lay = 63; g_layh = 0; lay_anon = 0;
    for (int i = 0; i < NB; i++) bk_head[i] = -1;
}
static void add_sheet(const char *s, int n, int origin, int depth) {
    int i = 0;
    while (i < n) {
        while (i < n && is_sp(s[i])) i++;
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        if (i + 3 < n && s[i] == '<' && s[i + 1] == '!') { i += 4; continue; }
        if (i + 2 < n && s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>') { i += 3; continue; }
        if (i >= n) break;
        if (s[i] == '@') {
            int a = i; while (i < n && s[i] != '{' && s[i] != ';') i++;
            if (i >= n) break;
            if (s[i] == ';') { if (i - a > 6 && starts(s + a + 1, 5, "layer") && is_sp(s[a + 6])) lay_list(s + a + 7, i - a - 7); i++; continue; }
            int b0 = ++i, d = 1; while (i < n && d) { if (s[i] == '{') d++; else if (s[i] == '}') d--; i++; }
            const char *at = s + a + 1; int al = b0 - 1 - a - 1;
            if (starts(at, al, "font-face")) { font_face(s + b0, i - 1 - b0); continue; }
            if (depth < 4 && starts(at, al, "media")) { if (media_ok(at + 5, al - 5, g_vw)) add_sheet(s + b0, i - 1 - b0, origin, depth + 1); }
            else if (depth < 4 && starts(at, al, "layer")) {
                int sl = g_lay; u32 sh = g_layh; const char *nm = at + 5; int nl = al - 5;
                int k = 0; while (k < nl && is_sp(nm[k])) k++;
                u32 h = k < nl ? lay_hash(nm, nl) : g_layh * 31u + 0x9e3779b9u + (u32)(++lay_anon);
                g_lay = lay_id(h); g_layh = h;
                add_sheet(s + b0, i - 1 - b0, origin, depth + 1);
                g_lay = sl; g_layh = sh;
            }
            else if (depth < 4 && starts(at, al, "scope")) {
                const char *sp = g_scs; int sl2 = g_scl; int k = 5; while (k < al && is_sp(at[k])) k++;
                if (k < al && at[k] == '(') { int k2 = k + 1; while (k2 < al && at[k2] != ')') k2++; int k1 = k + 1;
                    int hasc = 0; for (int q = k1; q < k2; q++) if (at[q] == ',') hasc = 1;
                    if (!hasc && !g_scl) { g_scs = at + k1; g_scl = k2 - k1; } }
                add_sheet(s + b0, i - 1 - b0, origin, depth + 1);
                g_scs = sp; g_scl = sl2;
            }
            else if (depth < 4 && (starts(at, al, "supports") || starts(at, al, "container") || starts(at, al, "document"))) {
                int notsup = starts(at, al, "supports") && (al > 13 && starts(at + 9, al - 9, "not"));
                if (!notsup) add_sheet(s + b0, i - 1 - b0, origin, depth + 1);
            }
            continue;
        }
        int s0 = i; char q = 0;
        while (i < n && (q || (s[i] != '{' && s[i] != '}'))) { if (q) { if (s[i] == q) q = 0; } else if (s[i] == '"' || s[i] == '\'') q = s[i]; i++; }
        if (i >= n) break;
        if (s[i] == '}') { i++; continue; }
        int s1 = i, b0 = ++i, d = 1; q = 0;
        while (i < n && d) { char c = s[i]; if (q) { if (c == q) q = 0; } else if (c == '"' || c == '\'') q = c; else if (c == '{') d++; else if (c == '}') d--; i++; }
        int d0, nd; parse_decls(s + b0, i - 1 - b0, &d0, &nd);
        if (nd) add_rule(s + s0, s1 - s0, d0, nd, origin);
    }
}
void rc_add_sheet(const char *css, int n, int ua) { add_sheet(css, n, ua ? 0 : 1, 0); }

// ---------------- Coincidencia ----------------
static u32 *nh_tag, *nh_id;                  // por nodo: hash de etiqueta e id
static int nh_cap;
static u32 *nh_cls; static int *nh_c0; static u8 *nh_cn; static u64 *nh_cb; static int nh_ccap, nh_ncls, nh_nn;   // nh_nn: nodos que había al empezar (los ::before/::after se crean después)   // clases de cada nodo, ya en hash
static int has_class(int node, u32 h) {
    if (nh_cb && node < nh_nn) {
        if (!(nh_cb[node] >> (h & 63) & 1)) return 0;            // filtro rápido: seguro que no la tiene
        if (nh_cn[node] != 255) { const u32 *c = nh_cls + nh_c0[node]; for (int i = 0; i < nh_cn[node]; i++) if (c[i] == h) return 1; return 0; }
    }
    const char *c = rh_attr(node, "class"); if (!c) return 0;
    for (int i = 0; c[i]; ) {
        while (c[i] && is_sp(c[i])) i++;
        int k = i; while (c[k] && !is_sp(c[k])) k++;
        if (k > i && hashs(c + i, k - i) == h) return 1;
        i = k;
    }
    return 0;
}
static int elem_prev(int n) { int p = R.n[n].prev; while (p >= 0 && (R.n[p].type != N_ELEM || (R.n[p].flags & NF_PSEUDO))) p = R.n[p].prev; return p; }
static int elem_next(int n) { int p = R.n[n].next; while (p >= 0 && (R.n[p].type != N_ELEM || (R.n[p].flags & NF_PSEUDO))) p = R.n[p].next; return p; }
static int elem_index(int n, int from_end, int same_type) {
    int k = 1;
    for (int p = from_end ? elem_next(n) : elem_prev(n); p >= 0; p = from_end ? elem_next(p) : elem_prev(p))
        if (!same_type || nh_tag[p] == nh_tag[n]) k++;
    return k;
}
static int attr_match(int node, const struct cattr *a) {
    struct rnode *n = &R.n[node];
    for (int i = 0; i < n->nattr; i++) {
        const char *nm = R.sp + R.at[n->attr + i].name; int l = 0; while (nm[l]) l++;
        if (hashs(nm, l) != a->name) continue;
        if (!a->op) return 1;
        const char *v = R.sp + R.at[n->attr + i].val; int vl = 0; while (v[vl]) vl++;
        const char *w = TX + a->val; int wl = a->vl;
        switch (a->op) {
        case '=': if (vl != wl) return 0; for (int k = 0; k < wl; k++) if (v[k] != w[k]) return 0; return 1;
        case '^': if (vl < wl || !wl) return 0; for (int k = 0; k < wl; k++) if (v[k] != w[k]) return 0; return 1;
        case '$': if (vl < wl || !wl) return 0; for (int k = 0; k < wl; k++) if (v[vl - wl + k] != w[k]) return 0; return 1;
        case '*': if (!wl) return 0; for (int s = 0; s + wl <= vl; s++) { int m = 1; for (int k = 0; k < wl; k++) if (v[s + k] != w[k]) { m = 0; break; } if (m) return 1; } return 0;
        case '~': for (int s = 0; s < vl; ) { while (s < vl && is_sp(v[s])) s++; int e = s; while (e < vl && !is_sp(v[e])) e++; if (e - s == wl) { int m = 1; for (int k = 0; k < wl; k++) if (v[s + k] != w[k]) m = 0; if (m) return 1; } s = e; } return 0;
        case '|': if (vl < wl) return 0; for (int k = 0; k < wl; k++) if (v[k] != w[k]) return 0; return vl == wl || v[wl] == '-';
        }
        return 0;
    }
    return 0;
}
static int match_compound(const struct compound *c, int node) {
    if (R.n[node].type != N_ELEM) return 0;
    if (c->tag && nh_tag[node] != c->tag) return 0;
    if (c->id && nh_id[node] != c->id) return 0;
    for (int i = 0; i < c->ncls; i++) if (!has_class(node, c->cls[i])) return 0;
    for (int i = 0; i < c->nattr; i++) if (!attr_match(node, &c->at[i])) return 0;
    if (c->ps) {
        if (c->ps & PS_NEVER) return 0;
        if ((c->ps & PS_HOVER) && !(R.n[node].flags & NF_HOVER)) return 0;
        if ((c->ps & PS_ROOT) && node != R.html) return 0;
        if ((c->ps & (PS_FIRST | PS_ONLY)) && elem_prev(node) >= 0) return 0;
        if ((c->ps & (PS_LAST | PS_ONLY)) && elem_next(node) >= 0) return 0;
        if (c->ps & PS_FIRSTTYPE && elem_index(node, 0, 1) != 1) return 0;
        if (c->ps & PS_LASTTYPE && elem_index(node, 1, 1) != 1) return 0;
        if (c->ps & (PS_NTH | PS_LASTNTH)) {
            int idx = elem_index(node, (c->ps & PS_LASTNTH) != 0, 0), a = c->nth_a, b = c->nth_b;
            if (a == 0) { if (idx != b) return 0; }
            else { int d = idx - b; if (d % a != 0 || d / a < 0) return 0; }
        }
        if (c->ps & PS_EMPTY) { for (int k = R.n[node].first; k >= 0; k = R.n[k].next) if (R.n[k].type == N_ELEM || R.n[k].tlen) return 0; }
        if (c->ps & PS_CHECKED && !(R.n[node].tag == T_INPUT ? web_checked(node) : rh_attr(node, "selected") != 0)) return 0;
        if (c->ps & PS_DISABLED && !rh_attr(node, "disabled")) return 0;
        if (c->ps & PS_LINK && !(R.n[node].tag == T_A && rh_attr(node, "href"))) return 0;
        if (c->ps & PS_NOT) for (int k = c->notc; k >= 0; k = CP[k].nxt) if (match_compound(&CP[k], node)) return 0;
    }
    return 1;
}
static int match_from(int ci, int c0, int node) {          // compuesto ci (ya coincide en node) hacia la izquierda
    if (ci == c0) return 1;
    u8 comb = CP[ci].comb;
    const struct compound *L = &CP[ci - 1];
    if (comb == '>') { int p = R.n[node].parent; return p >= 0 && p != R.root && match_compound(L, p) && match_from(ci - 1, c0, p); }
    if (comb == '+') { int p = elem_prev(node); return p >= 0 && match_compound(L, p) && match_from(ci - 1, c0, p); }
    if (comb == '~') { for (int p = elem_prev(node); p >= 0; p = elem_prev(p)) if (match_compound(L, p) && match_from(ci - 1, c0, p)) return 1; return 0; }
    for (int p = R.n[node].parent; p >= 0 && p != R.root; p = R.n[p].parent) if (match_compound(L, p) && match_from(ci - 1, c0, p)) return 1;
    return 0;
}
static int rule_matches(const struct rule *r, int node) {
    int last = r->c0 + r->nc - 1;
    return match_compound(&CP[last], node) && match_from(last, r->c0, node);
}

// ---------------- Valores ----------------
struct cvar { u32 h; int val, vl, next; };
static struct cvar *CV; static int ncv, cvcap;
// Las variables de cada nodo son una lista que sigue en la de su padre: en páginas con cientos de --variables en
// :root (GitHub, Bootstrap 5) buscar en ella era lo más lento. Una caché por (lista, nombre) lo evita.
static struct { int list, res; u32 h, gen; } VC[16384]; static u32 vc_gen = 1;
static const char *var_get(int list, const char *name, int nl, int *vl) {
    u32 h = hashs(name, nl);
    u32 k = (h ^ ((u32)list * 2654435761u)) & 16383;
    int res = -1;
    if (VC[k].gen == vc_gen && VC[k].list == list && VC[k].h == h) res = VC[k].res;
    else { for (int v = list; v >= 0; v = CV[v].next) if (CV[v].h == h) { res = v; break; } VC[k].gen = vc_gen; VC[k].list = list; VC[k].h = h; VC[k].res = res; }
    if (res < 0) return 0;
    *vl = CV[res].vl; return TX + CV[res].val;
}
// Sustituye var(--x, reserva) en el valor; el resultado queda en un búfer temporal
static char vbuf[2][8192];
int rnd_prefers_dark;                                   // el tema del sistema (lo pone la interfaz)
// light-dark(a, b): según el color-scheme heredado del elemento
static int ld_dark(int list) { int l = 0; const char *v = var_get(list, "--bega-cs", 9, &l); if (!v) return 0;
    for (int i = 0; i + 4 <= l; i++) { if (starts(v + i, l - i, "light")) return 0; if (starts(v + i, l - i, "dark")) return 1; } return 0; }
static const char *ld_fix(const char *v, int *vl, int list) {
    int n = *vl, has = 0; for (int i = 0; i + 11 < n; i++) if (v[i] == 'l' && starts(v + i, n - i, "light-dark(")) { has = 1; break; }
    if (!has || n >= (int)sizeof vbuf[1]) return v;
    int dark = ld_dark(list), o = 0; char *out = vbuf[1];
    for (int i = 0; i < n; ) {
        if (v[i] == 'l' && starts(v + i, n - i, "light-dark(")) {
            int a0 = i + 11, k = a0, d = 1, cm = -1; while (k < n && d) { if (v[k] == '(') d++; else if (v[k] == ')') d--; else if (v[k] == ',' && d == 1 && cm < 0) cm = k; k++; }
            if (cm < 0) { out[o++] = v[i++]; continue; }
            int b0 = dark ? cm + 1 : a0, b1 = dark ? k - 1 : cm;
            for (int z = b0; z < b1; z++) out[o++] = v[z];
            i = k; continue; }
        out[o++] = v[i++]; }
    *vl = o; return out;
}
static int subst_vars(const char *v, int vl, int list, char *out, int max, int depth) {
    int o = 0;
    for (int i = 0; i < vl; ) {
        if (i + 4 <= vl && lower(v[i]) == 'v' && lower(v[i + 1]) == 'a' && lower(v[i + 2]) == 'r' && v[i + 3] == '(') {
            int d = 1, k = i + 4; while (k < vl && d) { if (v[k] == '(') d++; else if (v[k] == ')') d--; k++; }
            int a0 = i + 4, a1 = k - 1;
            while (a0 < a1 && is_sp(v[a0])) a0++;
            int nm0 = a0; while (a0 < a1 && v[a0] != ',' && !is_sp(v[a0])) a0++;
            int nm1 = a0;
            while (a0 < a1 && v[a0] != ',') a0++;
            int fl = 0; const char *val = var_get(list, v + nm0, nm1 - nm0, &fl);
            if (val) {                                      // «--x: initial» es como no tenerla: va la reserva (truco light-dark de lightningcss)
                int b = 0, e = fl; while (b < e && is_sp(val[b])) b++; while (e > b && is_sp(val[e - 1])) e--;
                if (e - b == 7 && lower(val[b]) == 'i' && lower(val[b + 1]) == 'n' && lower(val[b + 2]) == 'i' && lower(val[b + 3]) == 't' && lower(val[b + 6]) == 'l') val = 0;
            }
            const char *src; int sl;
            if (val) { src = val; sl = fl; }
            else if (a0 < a1) { src = v + a0 + 1; sl = a1 - a0 - 1; }
            else { return -1; }
            if (depth < 16) { int r = subst_vars(src, sl, list, out + o, max - o, depth + 1);
                if (r < 0 && val && a0 < a1) r = subst_vars(v + a0 + 1, a1 - a0 - 1, list, out + o, max - o, depth + 1);   // variable inválida: la reserva
                if (r < 0) return -1; o += r; }
            i = k; continue;
        }
        if (i + 4 <= vl && lower(v[i]) == 'e' && lower(v[i + 1]) == 'n' && lower(v[i + 2]) == 'v' && v[i + 3] == '(' && (i == 0 || !ident((u8)v[i - 1]))) {
            // env(): en un escritorio las zonas seguras (safe-area-inset-*) y la barra de título valen 0
            int d = 1, k = i + 4; while (k < vl && d) { if (v[k] == '(') d++; else if (v[k] == ')') d--; k++; }
            int a0 = i + 4, a1 = k - 1; while (a0 < a1 && v[a0] != ',') a0++;
            if (a0 < a1 && depth < 16) { int r = subst_vars(v + a0 + 1, a1 - a0 - 1, list, out + o, max - o, depth + 1); if (r < 0) return -1; o += r; }
            else if (o < max - 4) { out[o++] = '0'; out[o++] = 'p'; out[o++] = 'x'; }
            i = k; continue;
        }
        if (o < max - 1) out[o++] = v[i];
        i++;
    }
    out[o] = 0; return o;
}
// --- colores ---
static const struct { const char *n; u32 c; } NAMED[] = {
    {"black",0},{"white",0xFFFFFF},{"red",0xFF0000},{"green",0x008000},{"blue",0x0000FF},{"gray",0x808080},{"grey",0x808080},{"silver",0xC0C0C0},
    {"navy",0x000080},{"maroon",0x800000},{"orange",0xFFA500},{"yellow",0xFFFF00},{"purple",0x800080},{"teal",0x008080},{"olive",0x808000},
    {"lime",0x00FF00},{"aqua",0x00FFFF},{"cyan",0x00FFFF},{"fuchsia",0xFF00FF},{"magenta",0xFF00FF},{"lightgray",0xD3D3D3},{"lightgrey",0xD3D3D3},
    {"darkgray",0xA9A9A9},{"darkgrey",0xA9A9A9},{"dimgray",0x696969},{"whitesmoke",0xF5F5F5},{"gainsboro",0xDCDCDC},{"ghostwhite",0xF8F8FF},
    {"aliceblue",0xF0F8FF},{"azure",0xF0FFFF},{"beige",0xF5F5DC},{"ivory",0xFFFFF0},{"linen",0xFAF0E6},{"snow",0xFFFAFA},{"seashell",0xFFF5EE},
    {"lightblue",0xADD8E6},{"skyblue",0x87CEEB},{"steelblue",0x4682B4},{"royalblue",0x4169E1},{"dodgerblue",0x1E90FF},{"darkblue",0x00008B},
    {"midnightblue",0x191970},{"cornflowerblue",0x6495ED},{"lightgreen",0x90EE90},{"darkgreen",0x006400},{"forestgreen",0x228B22},{"seagreen",0x2E8B57},
    {"limegreen",0x32CD32},{"darkred",0x8B0000},{"crimson",0xDC143C},{"firebrick",0xB22222},{"tomato",0xFF6347},{"coral",0xFF7F50},{"salmon",0xFA8072},
    {"pink",0xFFC0CB},{"hotpink",0xFF69B4},{"gold",0xFFD700},{"khaki",0xF0E68C},{"brown",0xA52A2A},{"chocolate",0xD2691E},{"tan",0xD2B48C},
    {"indigo",0x4B0082},{"violet",0xEE82EE},{"orchid",0xDA70D6},{"plum",0xDDA0DD},{"lavender",0xE6E6FA},{"darkorange",0xFF8C00},{"orangered",0xFF4500},
    {"slategray",0x708090},{"lightslategray",0x778899},{"darkslategray",0x2F4F4F},{"lightyellow",0xFFFFE0},{"honeydew",0xF0FFF0},{"mintcream",0xF5FFFA},
    {"wheat",0xF5DEB3},{"turquoise",0x40E0D0},{"darkcyan",0x008B8B},{"lightcyan",0xE0FFFF},{"lightpink",0xFFB6C1},{"mediumblue",0x0000CD},{0,0} };
static int hexv(int c) { c = lower(c); return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static float num(const char *v, int n, int *i) {
    float s = 1, x = 0, f = 0, d = 1; int k = *i;
    if (k < n && (v[k] == '-' || v[k] == '+')) { if (v[k] == '-') s = -1; k++; }
    while (k < n && v[k] >= '0' && v[k] <= '9') x = x * 10 + (float)(v[k++] - '0');
    if (k < n && v[k] == '.') { k++; while (k < n && v[k] >= '0' && v[k] <= '9') { f = f * 10 + (float)(v[k++] - '0'); d *= 10; } }
    if (k + 1 < n && lower(v[k]) == 'e' && (v[k + 1] == '-' || (v[k + 1] >= '0' && v[k + 1] <= '9'))) {     // 1e-5
        int j = k + 1, es = 1, e = 0; if (v[j] == '-') { es = -1; j++; } while (j < n && v[j] >= '0' && v[j] <= '9') e = e * 10 + v[j++] - '0';
        float r = s * (x + f / d); while (e-- > 0) r = es > 0 ? r * 10 : r / 10; *i = j; return r;
    }
    *i = k; return s * (x + f / d);
}
static int isnum(const char *v, int n, int i) { if (i < n && (v[i] == '-' || v[i] == '+')) i++; return i < n && ((v[i] >= '0' && v[i] <= '9') || (v[i] == '.' && i + 1 < n && v[i + 1] >= '0' && v[i + 1] <= '9')); }
static u32 hsl2rgb(float h, float s, float l) {
    h = h - 360.0f * (float)(int)(h / 360.0f); if (h < 0) h += 360;
    float c = (1 - (2 * l - 1 < 0 ? -(2 * l - 1) : 2 * l - 1)) * s;
    float hp = h / 60, x = c * (1 - ((hp - 2 * (float)(int)(hp / 2)) - 1 < 0 ? -((hp - 2 * (float)(int)(hp / 2)) - 1) : (hp - 2 * (float)(int)(hp / 2)) - 1));
    float r = 0, g = 0, b = 0;
    if (hp < 1) { r = c; g = x; } else if (hp < 2) { r = x; g = c; } else if (hp < 3) { g = c; b = x; } else if (hp < 4) { g = x; b = c; } else if (hp < 5) { r = x; b = c; } else { r = c; b = x; }
    float m = l - c / 2;
    int R8 = (int)((r + m) * 255 + 0.5f), G8 = (int)((g + m) * 255 + 0.5f), B8 = (int)((b + m) * 255 + 0.5f);
    return (u32)(R8 < 0 ? 0 : R8 > 255 ? 255 : R8) << 16 | (u32)(G8 < 0 ? 0 : G8 > 255 ? 255 : G8) << 8 | (u32)(B8 < 0 ? 0 : B8 > 255 ? 255 : B8);
}
static u32 cur_color;
static int parse_color(const char *v, int n, u32 *out) {      // ARGB; 0 = transparente
    while (n && is_sp(*v)) { v++; n--; }
    while (n && is_sp(v[n - 1])) n--;
    if (!n) return 0;
    if (v[0] == '#') {
        int k = 1; while (k < n && hexv(v[k]) >= 0) k++;
        if (k == 4 || k == 5) { u32 a = k == 5 ? (u32)hexv(v[4]) * 17 : 255; *out = a << 24 | (u32)(hexv(v[1]) * 17) << 16 | (u32)(hexv(v[2]) * 17) << 8 | (u32)(hexv(v[3]) * 17); return 1; }
        if (k == 7 || k == 9) { u32 c = 0; for (int i = 1; i < 7; i++) c = c << 4 | (u32)hexv(v[i]); u32 a = k == 9 ? (u32)(hexv(v[7]) * 16 + hexv(v[8])) : 255; *out = a << 24 | c; return 1; }
        return 0;
    }
    if (starts(v, n, "rgb") || starts(v, n, "hsl")) {
        int hsl = lower(v[0]) == 'h';
        int i = 0; while (i < n && v[i] != '(') i++;
        i++;
        float c[4] = { 0, 0, 0, 1 }; int k = 0, pct[4] = { 0 };
        while (i < n && k < 4) {
            while (i < n && (is_sp(v[i]) || v[i] == ',' || v[i] == '/')) i++;
            if (i >= n || v[i] == ')') break;
            if (!isnum(v, n, i)) { if (starts(v + i, n - i, "none")) { i += 4; k++; continue; } return 0; }
            c[k] = num(v, n, &i);
            if (i < n && v[i] == '%') { pct[k] = 1; i++; }
            else if (i + 2 < n && lower(v[i]) == 'd' && lower(v[i + 1]) == 'e' && lower(v[i + 2]) == 'g') i += 3;
            k++;
        }
        if (k < 3) return 0;
        float a = pct[3] ? c[3] / 100 : c[3]; if (k < 4) a = 1;
        u32 A = (u32)(a < 0 ? 0 : a > 1 ? 255 : a * 255 + 0.5f);
        u32 rgb;
        if (hsl) rgb = hsl2rgb(c[0], c[1] / (pct[1] || c[1] > 1 ? 100 : 1), c[2] / (pct[2] || c[2] > 1 ? 100 : 1));
        else { int r[3]; for (int j = 0; j < 3; j++) { float x = pct[j] ? c[j] * 2.55f : c[j]; r[j] = x < 0 ? 0 : x > 255 ? 255 : (int)(x + 0.5f); } rgb = (u32)r[0] << 16 | (u32)r[1] << 8 | (u32)r[2]; }
        *out = A << 24 | rgb; return 1;
    }
    if (eqn(v, n, "transparent")) { *out = 0; return 1; }
    if (eqn(v, n, "currentcolor")) { *out = cur_color; return 1; }
    for (int i = 0; NAMED[i].n; i++) if (eqn(v, n, NAMED[i].n)) { *out = 0xFF000000 | NAMED[i].c; return 1; }
    return 0;
}
int rc_color_str(const char *s, u32 *out) { int l = 0; while (s[l]) l++; return parse_color(s, l, out); }
// --- longitudes y calc() ---
static float g_fs, g_rootfs = 16;
struct cv2 { float px, pct; int ok; };
static struct cv2 calc_expr(const char *v, int n, int *i);
static struct cv2 calc_term(const char *v, int n, int *i);
static void skip(const char *v, int n, int *i) { while (*i < n && is_sp(v[*i])) (*i)++; }
static struct cv2 unit_val(const char *v, int n, int *i) {
    struct cv2 r = { 0, 0, 1 };
    skip(v, n, i);
    if (*i < n && v[*i] == '(') { (*i)++; r = calc_expr(v, n, i); skip(v, n, i); if (*i < n && v[*i] == ')') (*i)++; return r; }
    if (starts(v + *i, n - *i, "calc(")) { *i += 5; r = calc_expr(v, n, i); skip(v, n, i); if (*i < n && v[*i] == ')') (*i)++; return r; }
    int fmin = starts(v + *i, n - *i, "min("), fmax = starts(v + *i, n - *i, "max("), fcl = starts(v + *i, n - *i, "clamp(");
    if (fmin || fmax || fcl) {
        *i += fcl ? 6 : 4;
        struct cv2 a[3]; int k = 0;
        while (*i < n && k < 3) { a[k++] = calc_expr(v, n, i); skip(v, n, i); if (*i < n && v[*i] == ',') (*i)++; else break; }
        skip(v, n, i); if (*i < n && v[*i] == ')') (*i)++;
        float val[3]; for (int z = 0; z < k; z++) val[z] = a[z].px + a[z].pct * g_vw / 100;   // los % se aproximan con el ancho de la ventana
        float res = val[0];
        if (fcl && k == 3) { res = val[1]; if (res < val[0]) res = val[0]; if (res > val[2]) res = val[2]; }
        else for (int z = 1; z < k; z++) res = fmin ? (val[z] < res ? val[z] : res) : (val[z] > res ? val[z] : res);
        r.px = res; r.pct = 0; return r;
    }
    if (!isnum(v, n, *i)) { r.ok = 0; return r; }
    float x = num(v, n, i);
    const char *u = v + *i; int ul = 0; while (*i + ul < n && ((u[ul] >= 'a' && u[ul] <= 'z') || (u[ul] >= 'A' && u[ul] <= 'Z') || u[ul] == '%')) ul++;
    *i += ul;
    if (!ul || eqn(u, ul, "px")) r.px = x;
    else if (eqn(u, ul, "%")) r.pct = x;
    else if (eqn(u, ul, "em")) r.px = x * g_fs;
    else if (eqn(u, ul, "rem")) r.px = x * g_rootfs;
    else if (eqn(u, ul, "vw") || eqn(u, ul, "svw") || eqn(u, ul, "lvw") || eqn(u, ul, "dvw") || eqn(u, ul, "vi")) r.px = x * g_vw / 100;
    else if (eqn(u, ul, "vh") || eqn(u, ul, "svh") || eqn(u, ul, "lvh") || eqn(u, ul, "dvh") || eqn(u, ul, "vb")) r.px = x * g_vh / 100;
    else if (eqn(u, ul, "vmin")) r.px = x * (g_vw < g_vh ? g_vw : g_vh) / 100;
    else if (eqn(u, ul, "vmax")) r.px = x * (g_vw > g_vh ? g_vw : g_vh) / 100;
    else if (eqn(u, ul, "pt")) r.px = x * 4 / 3;
    else if (eqn(u, ul, "pc")) r.px = x * 16;
    else if (eqn(u, ul, "ch") || eqn(u, ul, "ex")) r.px = x * g_fs * 0.5f;
    else if (eqn(u, ul, "cm")) r.px = x * 37.8f;
    else if (eqn(u, ul, "mm")) r.px = x * 3.78f;
    else if (eqn(u, ul, "in")) r.px = x * 96;
    else if (eqn(u, ul, "fr")) { r.px = x; r.ok = 2; }
    else if (eqn(u, ul, "deg") || eqn(u, ul, "s") || eqn(u, ul, "ms") || eqn(u, ul, "turn") || eqn(u, ul, "rad")) r.px = x;
    else r.ok = 0;
    return r;
}
static struct cv2 calc_term(const char *v, int n, int *i) {
    struct cv2 a = unit_val(v, n, i);
    for (;;) {
        skip(v, n, i);
        if (*i < n && (v[*i] == '*' || v[*i] == '/')) {
            char op = v[(*i)++]; struct cv2 b = unit_val(v, n, i);
            if (op == '*') { if (b.pct == 0 && (a.pct != 0 || b.px == 0 || 1)) { float k = b.px; if (a.px == 0 && a.pct == 0 && 0) {} a.px *= k; a.pct *= k; if (b.pct != 0) { a.pct = b.pct * a.px; a.px = 0; } } }
            else if (b.px != 0) { a.px /= b.px; a.pct /= b.px; }
            continue;
        }
        return a;
    }
}
static struct cv2 calc_expr(const char *v, int n, int *i) {
    struct cv2 a = calc_term(v, n, i);
    for (;;) {
        skip(v, n, i);
        if (*i < n && (v[*i] == '+' || v[*i] == '-') && *i + 1 < n && is_sp(v[*i + 1])) {
            char op = v[(*i)++]; struct cv2 b = calc_term(v, n, i);
            if (op == '+') { a.px += b.px; a.pct += b.pct; } else { a.px -= b.px; a.pct -= b.pct; }
            if (!b.ok) a.ok = 0;
            continue;
        }
        return a;
    }
}
static int parse_len(const char *v, int n, struct len *L) {
    while (n && is_sp(*v)) { v++; n--; }
    while (n && is_sp(v[n - 1])) n--;
    if (!n) return 0;
    if (eqn(v, n, "auto")) { L->k = LK_AUTO; L->px = L->pct = 0; return 1; }
    if (eqn(v, n, "none")) { L->k = LK_NONE; L->px = L->pct = 0; return 1; }
    if (eqn(v, n, "min-content") || eqn(v, n, "max-content") || eqn(v, n, "fit-content") || starts(v, n, "fit-content(") || eqn(v, n, "-webkit-fill-available") || eqn(v, n, "stretch")) {
        L->k = eqn(v, n, "-webkit-fill-available") || eqn(v, n, "stretch") ? LK_AUTO : LK_FIT; L->px = L->pct = 0; return 1; }
    int i = 0; struct cv2 r = calc_expr(v, n, &i);
    if (!r.ok) return 0;
    L->k = LK_VAL; L->px = r.px; L->pct = r.pct; return 1;
}
float rc_lenv(const struct len *l, float base) { return l->px + l->pct * base / 100; }
static int px_of(const char *v, int n, float *out) { struct len L; if (!parse_len(v, n, &L) || L.k != LK_VAL) return 0; *out = L.px + L.pct * g_fs / 100; return 1; }

// partir un valor en palabras (respetando paréntesis)
static int words(const char *v, int n, int *ws, int *we, int max) {
    int k = 0, i = 0;
    while (i < n && k < max) {
        while (i < n && (is_sp(v[i]) || v[i] == ',')) i++;
        if (i >= n) break;
        int s = i, d = 0; char q = 0;
        while (i < n && (q || d || (!is_sp(v[i]) && v[i] != ','))) { char c = v[i]; if (q) { if (c == q) q = 0; } else if (c == '"' || c == '\'') q = c; else if (c == '(') d++; else if (c == ')') d--; i++; }
        ws[k] = s; we[k] = i; k++;
    }
    return k;
}
static void box4(const char *v, int n, struct len *dst) {
    int ws[4], we[4]; int k = words(v, n, ws, we, 4);
    struct len L[4]; int ok = 0;
    for (int i = 0; i < k; i++) if (parse_len(v + ws[i], we[i] - ws[i], &L[i])) ok++;
    if (ok != k || !k) return;
    if (k == 1) { dst[0] = dst[1] = dst[2] = dst[3] = L[0]; }
    else if (k == 2) { dst[0] = dst[2] = L[0]; dst[1] = dst[3] = L[1]; }
    else if (k == 3) { dst[0] = L[0]; dst[1] = dst[3] = L[1]; dst[2] = L[2]; }
    else { dst[0] = L[0]; dst[1] = L[1]; dst[2] = L[2]; dst[3] = L[3]; }
}
static int bstyle(const char *v, int n) {
    if (eqn(v, n, "none") || eqn(v, n, "hidden")) return 0;
    if (eqn(v, n, "solid") || eqn(v, n, "dashed") || eqn(v, n, "dotted") || eqn(v, n, "double") || eqn(v, n, "groove") ||
        eqn(v, n, "ridge") || eqn(v, n, "inset") || eqn(v, n, "outset")) return 1;
    return -1;
}
static void border_side(struct cstyle *s, int side, const char *v, int n) {   // "1px solid #ccc"
    int ws[6], we[6]; int k = words(v, n, ws, we, 6);
    if (k == 1 && (eqn(v + ws[0], we[0] - ws[0], "none") || eqn(v + ws[0], we[0] - ws[0], "0"))) { s->bs[side] = 0; s->bw[side] = 0; return; }
    int got_style = 0; float w = 3; int got_w = 0; u32 c = s->color;
    for (int i = 0; i < k; i++) {
        const char *x = v + ws[i]; int xl = we[i] - ws[i];
        int b = bstyle(x, xl);
        if (b >= 0) { s->bs[side] = (u8)b; got_style = 1; continue; }
        if (eqn(x, xl, "thin")) { w = 1; got_w = 1; continue; }
        if (eqn(x, xl, "medium")) { w = 3; got_w = 1; continue; }
        if (eqn(x, xl, "thick")) { w = 5; got_w = 1; continue; }
        float p; if (isnum(x, xl, 0) && px_of(x, xl, &p)) { w = p; got_w = 1; continue; }
        u32 cc; if (parse_color(x, xl, &cc)) c = cc;
    }
    if (!got_style) s->bs[side] = 0;
    s->bw[side] = got_w ? w : 3; s->bcol[side] = c;
}
static int family_of(const char *v, int n) {
    int ws[12], we[12]; int k = words(v, n, ws, we, 12), any = 0;
    for (int i = 0; i < k; i++) {
        const char *x = v + ws[i]; int xl = we[i] - ws[i];
        if (xl && (x[0] == '"' || x[0] == '\'')) { x++; xl -= 2; }
        if (xl <= 0) continue;
        while (xl && x[xl - 1] == ',') xl--;
        { int fid = fam_id(x, xl); if (fid >= 0) return fid; }      // letra de la propia página
        any = 1;
        if (eqn(x, xl, "monospace") || starts(x, xl, "courier") || starts(x, xl, "consolas") || starts(x, xl, "menlo") || starts(x, xl, "monaco") ||
            starts(x, xl, "sf mono") || starts(x, xl, "roboto mono") || starts(x, xl, "source code") || starts(x, xl, "fira code") || starts(x, xl, "fira mono") || starts(x, xl, "jetbrains") ||
            starts(x, xl, "lucida console") || starts(x, xl, "ui-monospace") || starts(x, xl, "dejavu sans mono") || starts(x, xl, "liberation mono") || starts(x, xl, "ibm plex mono") || starts(x, xl, "ubuntu mono")) return 2;
        if (eqn(x, xl, "serif") || starts(x, xl, "times") || starts(x, xl, "georgia") || starts(x, xl, "garamond") || starts(x, xl, "cambria") ||
            starts(x, xl, "palatino") || starts(x, xl, "book antiqua") || starts(x, xl, "noto serif") || starts(x, xl, "merriweather") || starts(x, xl, "playfair") ||
            starts(x, xl, "lora") || starts(x, xl, "libre baskerville") || starts(x, xl, "baskerville") || starts(x, xl, "ui-serif") || starts(x, xl, "liberation serif") ||
            starts(x, xl, "pt serif") || starts(x, xl, "source serif") || starts(x, xl, "droid serif") || starts(x, xl, "charter") || starts(x, xl, "iowan") || starts(x, xl, "linux libertine") || starts(x, xl, "crimson")) return 1;
        if (eqn(x, xl, "sans-serif") || starts(x, xl, "arial") || starts(x, xl, "helvetica") || starts(x, xl, "verdana") || starts(x, xl, "tahoma") ||
            starts(x, xl, "segoe") || starts(x, xl, "roboto") || starts(x, xl, "open sans") || starts(x, xl, "lato") || starts(x, xl, "inter") || starts(x, xl, "system-ui") ||
            starts(x, xl, "-apple-system") || starts(x, xl, "blinkmacsystemfont") || starts(x, xl, "ui-sans") || starts(x, xl, "noto sans") || starts(x, xl, "liberation sans") ||
            starts(x, xl, "montserrat") || starts(x, xl, "poppins") || starts(x, xl, "source sans") || starts(x, xl, "ubuntu") || starts(x, xl, "trebuchet") ||
            starts(x, xl, "lucida") || starts(x, xl, "google sans") || starts(x, xl, "product sans") || starts(x, xl, "sf pro") || starts(x, xl, "nunito") || starts(x, xl, "raleway") ||
            starts(x, xl, "work sans") || starts(x, xl, "dm sans") || starts(x, xl, "ibm plex sans") || starts(x, xl, "manrope") || starts(x, xl, "figtree") || starts(x, xl, "geist")) return 0;
    }
    return any ? 0 : -1;
}
static void parse_tracks(const char *v, int n, struct track *t, u8 *nt, int maxt);
static u32 (*ptr_names)[2];                    // dónde apuntar los nombres de las líneas (solo en el primer nivel)
static void parse_tracks(const char *v, int n, struct track *t, u8 *nt, int maxt) {
    *nt = 0; u32 (*names)[2] = ptr_names; ptr_names = 0;
    int ws[24], we[24]; int k = words(v, n, ws, we, 24);
    for (int i = 0; i < k && *nt < maxt; i++) {
        const char *x = v + ws[i]; int xl = we[i] - ws[i];
        if (xl && x[0] == '[') {                           // nombres de líneas: [full-start content-start]
            if (names && *nt <= 16) { int a = 1, slot = 0; while (a < xl && x[a] != ']') { while (a < xl && is_sp(x[a])) a++; int b = a; while (b < xl && !is_sp(x[b]) && x[b] != ']') b++; if (b > a && slot < 2 && !names[*nt][slot]) names[*nt][slot++] = hashs(x + a, b - a); else if (b > a && slot < 2) slot++; a = b; } }
            continue; }
        if (starts(x, xl, "repeat(")) {
            int a = 7, cnt = 0; int autofill = 0;
            while (a < xl && is_sp(x[a])) a++;
            if (starts(x + a, xl - a, "auto-fill") || starts(x + a, xl - a, "auto-fit")) { autofill = 1; while (a < xl && x[a] != ',') a++; }
            else { while (a < xl && x[a] >= '0' && x[a] <= '9') cnt = cnt * 10 + x[a++] - '0'; while (a < xl && x[a] != ',') a++; }
            a++;
            struct track sub[NTRACK]; u8 ns = 0; parse_tracks(x + a, xl - a - 1, sub, &ns, NTRACK);
            if (!ns) continue;
            if (autofill) {                                 // se resuelve al maquetar: marca con k = 5 (min en mn)
                t[*nt] = sub[0]; t[*nt].k = 5; if (sub[0].k == 4 || sub[0].k == 0) t[*nt].mn = sub[0].k == 4 ? sub[0].mn : sub[0].v; else t[*nt].mn = 200; (*nt)++;
                continue;
            }
            if (cnt > maxt) cnt = maxt;
            for (int r = 0; r < cnt; r++) for (int z = 0; z < ns && *nt < maxt; z++) t[(*nt)++] = sub[z];
            continue;
        }
        struct track tr = { 3, 0, 0 };
        if (starts(x, xl, "minmax(")) {
            int a = 7; int c = a; while (c < xl && x[c] != ',') c++;
            struct len L; float mn = 0; if (parse_len(x + a, c - a, &L) && L.k == LK_VAL) mn = L.px;
            int i2 = 0; const char *y = x + c + 1; int yl = xl - c - 2; while (yl > 0 && is_sp(*y)) { y++; yl--; }
            struct cv2 r = unit_val(y, yl, &i2);
            if (r.ok == 2) { tr.k = 4; tr.v = r.px; tr.mn = mn; }
            else if (r.ok && r.pct) { tr.k = 1; tr.v = r.pct; tr.mn = mn; }
            else if (r.ok) { tr.k = 0; tr.v = r.px > mn ? r.px : mn; }
            else { tr.k = 4; tr.v = 1; tr.mn = mn; }
        } else if (eqn(x, xl, "auto") || eqn(x, xl, "min-content") || eqn(x, xl, "max-content") || starts(x, xl, "fit-content")) tr.k = 3;
        else {
            int i2 = 0; struct cv2 r = unit_val(x, xl, &i2);
            if (!r.ok) continue;
            if (r.ok == 2) { tr.k = 2; tr.v = r.px; }
            else if (r.pct) { tr.k = 1; tr.v = r.pct; }
            else { tr.k = 0; tr.v = r.px; }
        }
        t[(*nt)++] = tr;
    }
}
static void grid_names(const char *v, int n, u32 *sn, u32 *en) {   // «center-start / center-end»: los nombres de línea
    *sn = *en = 0; int part = 0;
    for (int i = 0; i < n; ) {
        while (i < n && is_sp(v[i])) i++; if (i >= n) break;
        if (v[i] == '/') { part = 1; i++; continue; }
        int a = i; while (i < n && !is_sp(v[i]) && v[i] != '/') i++;
        int id = (v[a] >= 'a' && v[a] <= 'z') || (v[a] >= 'A' && v[a] <= 'Z') || v[a] == '_';
        if (id && !eqn(v + a, i - a, "span") && !eqn(v + a, i - a, "auto")) { if (part) *en = hashs(v + a, i - a); else *sn = hashs(v + a, i - a); }
    }
}
static void grid_line(const char *v, int n, short *start, short *span) {
    // "1 / 3", "span 2", "1 / -1", "2"
    int i = 0; *start = 0; *span = 1;
    while (i < n && is_sp(v[i])) i++;
    int sp1 = 0;
    if (starts(v + i, n - i, "span")) { i += 4; sp1 = 1; while (i < n && is_sp(v[i])) i++; }
    int a = 0, neg = 0; if (i < n && v[i] == '-') { neg = 1; i++; } while (i < n && v[i] >= '0' && v[i] <= '9') a = a * 10 + v[i++] - '0';
    if (sp1) { *span = (short)(a ? a : 1); }
    else *start = (short)(neg ? -a : a);
    while (i < n && v[i] != '/') i++;
    if (i < n) {
        i++; while (i < n && is_sp(v[i])) i++;
        if (starts(v + i, n - i, "span")) { i += 4; while (i < n && is_sp(v[i])) i++; int b = 0; while (i < n && v[i] >= '0' && v[i] <= '9') b = b * 10 + v[i++] - '0'; *span = (short)(b ? b : 1); }
        else { int nb = 0; if (i < n && v[i] == '-') { nb = 1; i++; } int b = 0; while (i < n && v[i] >= '0' && v[i] <= '9') b = b * 10 + v[i++] - '0';
               if (nb && b == 1) *span = -1;                 // hasta el final
               else if (!nb && *start > 0 && b > *start) *span = (short)(b - *start); }
    }
}
static int kw_align(const char *v, int n) {
    if (starts(v, n, "safe ") || starts(v, n, "unsafe ")) { while (n && *v != ' ') { v++; n--; } v++; n--; }
    if (eqn(v, n, "flex-start") || eqn(v, n, "start") || eqn(v, n, "left") || eqn(v, n, "self-start") || eqn(v, n, "normal")) return J_START;
    if (eqn(v, n, "flex-end") || eqn(v, n, "end") || eqn(v, n, "right") || eqn(v, n, "self-end")) return J_END;
    if (eqn(v, n, "center")) return J_CENTER;
    if (eqn(v, n, "space-between")) return J_BETWEEN;
    if (eqn(v, n, "space-around")) return J_AROUND;
    if (eqn(v, n, "space-evenly")) return J_EVENLY;
    if (eqn(v, n, "stretch")) return J_STRETCH;
    if (eqn(v, n, "baseline") || starts(v, n, "first baseline") || starts(v, n, "last baseline")) return J_BASELINE;
    return -1;
}
static int bg_image_url(const char *v, int n) {             // url(...) -> imagen de la página
    for (int i = 0; i + 4 < n; i++) {
        if (!starts(v + i, n - i, "url(")) continue;
        int a = i + 4; while (a < n && is_sp(v[a])) a++;
        char q = 0; if (a < n && (v[a] == '"' || v[a] == '\'')) q = v[a++];
        int b = a; while (b < n && (q ? v[b] != q : v[b] != ')')) b++;
        if (b - a < 4) return -1;
        if (starts(v + a, b - a, "data:")) { extern int web_img_slot_data(const char *d, int len, int aw, int ah); return starts(v + a, b - a, "data:image/") ? web_img_slot_data(v + a, b - a, 0, 0) : -1; }
        if (b - a > 290) return -1;
        char u[300], abs[300]; int l = 0; for (int k = a; k < b; k++) u[l++] = v[k]; u[l] = 0;
        if (rc_base) web_resolve_base(u, rc_base, abs); else web_resolve(u, abs);
        return web_img_slot(abs, 0, 0);
    }
    return -1;
}
static void gradient(struct cstyle *s, const char *v, int n) {
    // linear-gradient(<dirección>, color1, ..., colorN): primer y último color
    int a = 0; while (a < n && v[a] != '(') a++;
    a++;
    int ws[12], we[12], k = 0;
    { int i = a, d = 0, st = a; for (; i < n; i++) { if (v[i] == '(') d++; else if (v[i] == ')') { if (!d) break; d--; } else if (v[i] == ',' && !d) { if (k < 12) { ws[k] = st; we[k] = i; k++; } st = i + 1; } }
      if (k < 12) { ws[k] = st; we[k] = i; k++; } }
    float ang = 180; int first = 0;
    if (k) {
        const char *x = v + ws[0]; int xl = we[0] - ws[0]; while (xl && is_sp(*x)) { x++; xl--; }
        if (starts(x, xl, "to ")) { first = 1; if (starts(x + 3, xl - 3, "right")) ang = 90; else if (starts(x + 3, xl - 3, "left")) ang = 270; else if (starts(x + 3, xl - 3, "top")) ang = 0; else ang = 180; }
        else if (isnum(x, xl, 0)) { int i = 0; ang = num(x, xl, &i); if (i + 3 <= xl && starts(x + i, xl - i, "turn")) ang *= 360; first = 1; }
    }
    u32 c0 = 0, c1 = 0; int got = 0;
    for (int i = first; i < k; i++) {
        const char *x = v + ws[i]; int xl = we[i] - ws[i]; while (xl && is_sp(*x)) { x++; xl--; }
        int e = 0, d = 0; while (e < xl && (d || !is_sp(x[e]))) { if (x[e] == '(') d++; if (x[e] == ')') d--; e++; }
        u32 c; if (parse_color(x, e, &c)) { if (!got) c0 = c; c1 = c; got++; }
    }
    if (got >= 1) { s->bg_grad = 1; s->grad0 = c0; s->grad1 = c1; s->grad_angle = ang; }
}

// ---------------- Aplicar una declaración ----------------
static void apply(struct cstyle *s, const struct cstyle *ps, int p, const char *v, int n) {
    while (n && is_sp(*v)) { v++; n--; }
    if (!n) return;
    int inherit = eqn(v, n, "inherit"), initial = eqn(v, n, "initial") || eqn(v, n, "unset") || eqn(v, n, "revert") || eqn(v, n, "revert-layer");
    struct len L; float f; u32 c;
#define LEN(f) if (inherit) s->f = ps->f; else if (parse_len(v, n, &L)) s->f = L;
    if (inherit) switch (p) {
        case PR_BOXSIZING: s->boxsz = ps->boxsz; return;
        case PR_DISPLAY: s->display = ps->display; return;
        case PR_POSITION: s->position = ps->position; return;
        case PR_BGCOLOR: case PR_BACKGROUND: s->bg = ps->bg; s->bgimg = ps->bgimg; s->bg_grad = ps->bg_grad; s->grad0 = ps->grad0; s->grad1 = ps->grad1; return;
        case PR_BORDER: case PR_BWIDTH: case PR_BCOLOR: case PR_BSTYLE: for (int i = 0; i < 4; i++) { s->bw[i] = ps->bw[i]; s->bcol[i] = ps->bcol[i]; s->bs[i] = ps->bs[i]; } return;
        case PR_RADIUS: s->radius = ps->radius; return;
        case PR_OVERFLOW: case PR_OVERFLOWX: case PR_OVERFLOWY: s->ovf = ps->ovf; return;
        case PR_FLEXDIR: s->fdir = ps->fdir; return;
        case PR_JUSTIFY: s->jc = ps->jc; return;
        case PR_ALIGNITEMS: s->ai = ps->ai; return;
        case PR_MARGIN: for (int i = 0; i < 4; i++) s->m[i] = ps->m[i]; return;
        case PR_PADDING: for (int i = 0; i < 4; i++) s->p[i] = ps->p[i]; return;
        case PR_TEXTDECO: case PR_TEXTDECOLINE: s->deco = ps->deco; return;
        case PR_VALIGN: s->valign = ps->valign; return;
        case PR_OPACITY: s->opacity = ps->opacity; return;
        case PR_GAP: s->gap_r = ps->gap_r; s->gap_c = ps->gap_c; return;
        case PR_LETTERSP: s->lspace = ps->lspace; return;
        case PR_TEXTTRANSFORM: s->ttrans = ps->ttrans; return;
        default: break;
    }
    if (initial && p == PR_BOXSIZING) { s->boxsz = 0; return; }
    switch (p) {
    case PR_DISPLAY: {
        static const struct { const char *k; u8 d; } D[] = { {"none",D_NONE},{"block",D_BLOCK},{"inline",D_INLINE},{"inline-block",D_INLINE_BLOCK},
            {"flex",D_FLEX},{"inline-flex",D_INLINE_FLEX},{"grid",D_GRID},{"inline-grid",D_INLINE_GRID},{"list-item",D_LIST_ITEM},{"table",D_TABLE},
            {"table-row",D_TABLE_ROW},{"table-cell",D_TABLE_CELL},{"table-row-group",D_TABLE_GROUP},{"table-header-group",D_TABLE_GROUP},
            {"table-footer-group",D_TABLE_GROUP},{"table-caption",D_TABLE_CAPTION},{"contents",D_CONTENTS},{"inline-table",D_INLINE_TABLE},
            {"flow-root",D_BLOCK},{"block flow",D_BLOCK},{"-webkit-box",D_FLEX},{"-ms-flexbox",D_FLEX},{"-webkit-flex",D_FLEX},{"table-column",D_TABLE_COL},
            {"table-column-group",D_TABLE_COL},{"inline flow-root",D_INLINE_BLOCK},{"block flex",D_FLEX},{"-webkit-inline-box",D_INLINE_FLEX},{0,0} };
        for (int i = 0; D[i].k; i++) if (eqn(v, n, D[i].k)) { s->display = D[i].d; return; }
        return; }
    case PR_POSITION: s->position = eqn(v, n, "relative") ? P_RELATIVE : eqn(v, n, "absolute") ? P_ABSOLUTE : eqn(v, n, "fixed") ? P_FIXED : (eqn(v, n, "sticky") || eqn(v, n, "-webkit-sticky")) ? P_STICKY : P_STATIC; return;
    case PR_FLOAT: s->flt = eqn(v, n, "left") || eqn(v, n, "inline-start") ? 1 : eqn(v, n, "right") || eqn(v, n, "inline-end") ? 2 : 0; return;
    case PR_CLEAR: s->clear = eqn(v, n, "left") ? 1 : eqn(v, n, "right") ? 2 : eqn(v, n, "both") ? 3 : 0; return;
    case PR_BOXSIZING: s->boxsz = eqn(v, n, "border-box"); return;
    case PR_OVERFLOW: case PR_OVERFLOWX: case PR_OVERFLOWY:
        if (eqn(v, n, "visible")) { if (p == PR_OVERFLOW) s->ovf = O_VISIBLE; }
        else if ((eqn(v, n, "auto") || eqn(v, n, "scroll") || eqn(v, n, "overlay")) && p != PR_OVERFLOWX) s->ovf = O_SCROLL;
        else if (p != PR_OVERFLOWX || s->ovf != O_SCROLL) s->ovf = O_HIDDEN;
        return;
    case PR_VISIBILITY: s->vis = inherit ? ps->vis : (eqn(v, n, "hidden") || eqn(v, n, "collapse")); return;
    case PR_WHITESPACE: s->wsp = inherit ? ps->wsp : eqn(v, n, "nowrap") ? 1 : eqn(v, n, "pre") ? 2 : (eqn(v, n, "pre-wrap") || eqn(v, n, "break-spaces")) ? 3 : eqn(v, n, "pre-line") ? 4 : 0; return;
    case PR_FLEXDIR: s->fdir = eqn(v, n, "column") ? 1 : eqn(v, n, "row-reverse") ? 2 : eqn(v, n, "column-reverse") ? 3 : 0; return;
    case PR_FLEXWRAP: s->fwrap = eqn(v, n, "wrap") || eqn(v, n, "wrap-reverse"); return;
    case PR_FLEXFLOW: { int ws[2], we[2]; int k = words(v, n, ws, we, 2); for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i];
        if (starts(x, xl, "row") || starts(x, xl, "column")) apply(s, ps, PR_FLEXDIR, x, xl); else apply(s, ps, PR_FLEXWRAP, x, xl); } return; }
    case PR_JUSTIFY: { int a = kw_align(v, n); if (a >= 0) s->jc = (u8)a; return; }
    case PR_ALIGNITEMS: { int a = kw_align(v, n); if (eqn(v, n, "normal")) a = J_STRETCH; if (a >= 0) s->ai = (u8)a; return; }
    case PR_ALIGNSELF: { int a = kw_align(v, n); if (eqn(v, n, "auto") || eqn(v, n, "normal")) a = 255; if (a >= 0) s->as = (u8)a; return; }
    case PR_ALIGNCONTENT: { int a = kw_align(v, n); if (a >= 0) s->ac = (u8)a; return; }
    case PR_PLACEITEMS: { int ws[2], we[2]; int k = words(v, n, ws, we, 2); if (k) { apply(s, ps, PR_ALIGNITEMS, v + ws[0], we[0] - ws[0]); apply(s, ps, PR_JITEMS, v + ws[k - 1], we[k - 1] - ws[k - 1]); } return; }
    case PR_JITEMS: { int a = kw_align(v, n); if (eqn(v, n, "normal") || eqn(v, n, "legacy")) a = J_STRETCH; if (a >= 0) s->ji = (u8)a; return; }
    case PR_JSELF: { int a = kw_align(v, n); if (eqn(v, n, "auto") || eqn(v, n, "normal")) a = 255; if (a >= 0) s->js = (u8)a; return; }
    case PR_PLACECONTENT: { int ws[2], we[2]; int k = words(v, n, ws, we, 2); if (k) { apply(s, ps, PR_ALIGNCONTENT, v + ws[0], we[0] - ws[0]); apply(s, ps, PR_JUSTIFY, v + ws[k - 1], we[k - 1] - ws[k - 1]); } return; }
    case PR_TEXTALIGN: s->talign = inherit ? ps->talign : (eqn(v, n, "center") || eqn(v, n, "-webkit-center")) ? 1 : (eqn(v, n, "right") || eqn(v, n, "end") || eqn(v, n, "-webkit-right")) ? 2 : eqn(v, n, "justify") ? 3 : 0; return;
    case PR_VALIGN: s->valign = eqn(v, n, "middle") ? 1 : eqn(v, n, "top") ? 2 : eqn(v, n, "bottom") ? 3 : eqn(v, n, "sub") ? 4 : eqn(v, n, "super") ? 5 : eqn(v, n, "text-top") ? 6 : eqn(v, n, "text-bottom") ? 3 : 0; return;
    case PR_FONTFAMILY: { if (inherit) { s->family = ps->family; return; } int fm = family_of(v, n); if (fm >= 0) s->family = (u8)fm; return; }
    case PR_FONTWEIGHT: if (inherit) s->bold = ps->bold; else if (eqn(v, n, "bold") || eqn(v, n, "bolder")) s->bold = 1; else if (eqn(v, n, "normal") || eqn(v, n, "lighter")) s->bold = 0; else if (isnum(v, n, 0)) { int i = 0; s->bold = num(v, n, &i) >= 600; } return;
    case PR_FONTSTYLE: s->italic = inherit ? ps->italic : (eqn(v, n, "italic") || starts(v, n, "oblique")); return;
    case PR_FONTSIZE: {
        if (inherit) { s->fsize = ps->fsize; return; }
        static const struct { const char *k; float p; } K[] = { {"xx-small",9},{"x-small",10},{"small",13},{"medium",16},{"large",18},{"x-large",24},{"xx-large",32},{"xxx-large",48},{0,0} };
        for (int i = 0; K[i].k; i++) if (eqn(v, n, K[i].k)) { s->fsize = K[i].p; return; }
        if (eqn(v, n, "smaller")) { s->fsize = ps->fsize * 0.83f; return; }
        if (eqn(v, n, "larger")) { s->fsize = ps->fsize * 1.2f; return; }
        float sv = g_fs; g_fs = ps->fsize;
        if (parse_len(v, n, &L) && L.k == LK_VAL) { float x = L.px + L.pct * ps->fsize / 100; if (x > 0.5f) s->fsize = x > 200 ? 200 : x; }
        g_fs = sv; return; }
    case PR_FONT: {
        if (inherit) { s->fsize = ps->fsize; s->bold = ps->bold; s->italic = ps->italic; s->family = ps->family; return; }
        int ws[10], we[10]; int k = words(v, n, ws, we, 10);
        if (k == 1) return;                                 // font: inherit / system font
        int fam_from = -1;
        for (int i = 0; i < k; i++) {
            const char *x = v + ws[i]; int xl = we[i] - ws[i];
            if (eqn(x, xl, "bold") || eqn(x, xl, "bolder")) s->bold = 1;
            else if (eqn(x, xl, "italic")) s->italic = 1;
            else if (eqn(x, xl, "normal")) { }
            else if (xl >= 1 && xl <= 4 && x[0] >= '1' && x[0] <= '9' && ((x[xl - 1] >= '0' && x[xl - 1] <= '9'))) { int q = 0; s->bold = num(x, xl, &q) >= 600; }   // peso numérico (420, 500…)
            else if (isnum(x, xl, 0) || starts(x, xl, "calc") || starts(x, xl, "var") || starts(x, xl, "clamp") || starts(x, xl, "min(") || starts(x, xl, "max(") ||
                     eqn(x, xl, "small") || eqn(x, xl, "medium") || eqn(x, xl, "large") || eqn(x, xl, "x-large") || eqn(x, xl, "smaller") || eqn(x, xl, "larger")) {
                int sl = 0, dp = 0; while (sl < xl && (x[sl] != '/' || dp)) { if (x[sl] == '(') dp++; else if (x[sl] == ')') dp--; sl++; }   // la «/» de la altura de línea, fuera de paréntesis
                apply(s, ps, PR_FONTSIZE, x, sl);
                if (sl < xl) { const char *lh = x + sl + 1; int ll = xl - sl - 1; if (ll) apply(s, ps, PR_LINEHEIGHT, lh, ll); }
                else if (i + 2 < k && we[i + 1] - ws[i + 1] == 1 && v[ws[i + 1]] == '/') { apply(s, ps, PR_LINEHEIGHT, v + ws[i + 2], we[i + 2] - ws[i + 2]); i += 2; }
                else if (i + 1 < k && v[ws[i + 1]] == '/') { apply(s, ps, PR_LINEHEIGHT, v + ws[i + 1] + 1, we[i + 1] - ws[i + 1] - 1); i++; }
                fam_from = i + 1; break;
            }
        }
        if (fam_from >= 0 && fam_from < k) apply(s, ps, PR_FONTFAMILY, v + ws[fam_from], n - ws[fam_from]);
        return; }
    case PR_LINEHEIGHT:
        if (inherit) { s->lh = ps->lh; return; }
        if (eqn(v, n, "normal")) { s->lh = 0; return; }
        { int i = 0; if (isnum(v, n, 0)) { float x = num(v, n, &i); if (i == n) { s->lh = -x; return; } }
          if (parse_len(v, n, &L) && L.k == LK_VAL) s->lh = L.px + L.pct * s->fsize / 100; }
        return;
    case PR_LETTERSP: if (eqn(v, n, "normal")) s->lspace = 0; else if (px_of(v, n, &f)) s->lspace = f; return;
    case PR_TEXTDECO: case PR_TEXTDECOLINE:
        if (eqn(v, n, "none")) s->deco = 0;
        else { for (int i = 0; i + 4 <= n; i++) { if (starts(v + i, n - i, "underline")) s->deco = 1; else if (starts(v + i, n - i, "line-through")) s->deco = 2; } }
        return;
    case PR_TEXTTRANSFORM: s->ttrans = eqn(v, n, "uppercase") ? 1 : eqn(v, n, "lowercase") ? 2 : eqn(v, n, "capitalize") ? 3 : 0; return;
    case PR_LISTSTYLE: case PR_LISTSTYLETYPE:
        if (inherit) { s->liststyle = ps->liststyle; return; }
        for (int i = 0; i < n; i++) {
            if (starts(v + i, n - i, "none")) { s->liststyle = 0; return; }
            if (starts(v + i, n - i, "decimal")) { s->liststyle = 3; return; }
            if (starts(v + i, n - i, "disc")) { s->liststyle = 1; return; }
            if (starts(v + i, n - i, "circle")) { s->liststyle = 2; return; }
            if (starts(v + i, n - i, "square")) { s->liststyle = 4; return; }
            if (starts(v + i, n - i, "lower-alpha") || starts(v + i, n - i, "lower-latin")) { s->liststyle = 5; return; }
            if (starts(v + i, n - i, "upper-alpha") || starts(v + i, n - i, "upper-latin")) { s->liststyle = 6; return; }
            if (starts(v + i, n - i, "lower-roman") || starts(v + i, n - i, "upper-roman")) { s->liststyle = 3; return; }
        }
        return;
    case PR_OBJECTFIT: s->object_fit = eqn(v, n, "cover") ? 1 : eqn(v, n, "contain") || eqn(v, n, "scale-down") ? 2 : 0; return;
    case PR_COLOR: if (inherit || eqn(v, n, "currentcolor")) s->color = ps->color; /* en «color», currentColor es el color heredado */ else if (parse_color(v, n, &c)) s->color = c; cur_color = s->color; return;
    case PR_BGCOLOR: if (parse_color(v, n, &c)) s->bg = c; return;
    case PR_BACKGROUND: {
        if (eqn(v, n, "none") || eqn(v, n, "transparent") || initial) { s->bg = 0; s->bgimg = -1; s->bg_grad = 0; return; }
        s->bg = 0; s->bgimg = -1; s->bg_grad = 0; s->bgrep = 1; s->bgposx = s->bgposy = 0; s->bgp_px = 0; s->bgsize = 0; s->bgsz_len = 0;   // el atajo empieza de cero: «background: 0 0» quita el color
        if (starts(v, n, "linear-gradient") || starts(v, n, "-webkit-linear-gradient") || starts(v, n, "radial-gradient") || starts(v, n, "repeating-linear")) { gradient(s, v, n); }
        static char bsb[2048];                                   // «center/cover»: la barra separa posición y tamaño
        if (n < (int)sizeof bsb / 2) { int o = 0, dp = 0; for (int i = 0; i < n; i++) { char ch = v[i]; if (ch == '(') dp++; else if (ch == ')') dp--; if (ch == '/' && !dp) { bsb[o++] = ' '; bsb[o++] = '/'; bsb[o++] = ' '; } else bsb[o++] = ch; } v = bsb; n = o; }
        int ws[16], we[16]; int k = words(v, n, ws, we, 16);
        for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i];
            if (xl == 1 && x[0] == '/') {                          // tamaño tras la barra
                int j = i + 1; while (j < k && j < i + 3) { const char *y = v + ws[j]; int yl = we[j] - ws[j]; if (!(isnum(y, yl, 0) || eqn(y, yl, "auto") || eqn(y, yl, "cover") || eqn(y, yl, "contain"))) break; j++; }
                if (j > i + 1) apply(s, ps, PR_BGSIZE, v + ws[i + 1], we[j - 1] - ws[i + 1]);
                i = j - 1; continue; }
            if (parse_color(x, xl, &c)) s->bg = c;
            else if (starts(x, xl, "url(")) s->bgimg = bg_image_url(x, xl);
            else if (eqn(x, xl, "no-repeat")) s->bgrep = 0;
            else if (eqn(x, xl, "repeat-x")) s->bgrep = 2;
            else if (eqn(x, xl, "repeat-y")) s->bgrep = 3;
            else if (isnum(x, xl, 0) && i + 1 < k && (isnum(v + ws[i + 1], we[i + 1] - ws[i + 1], 0))) {      // posición en píxeles: "0 -261px"
                float a, b; if (px_of(x, xl, &a) && px_of(v + ws[i + 1], we[i + 1] - ws[i + 1], &b)) { s->bgpx = a; s->bgpy = b; s->bgp_px = 1; } i++; }
            else if (eqn(x, xl, "center")) { s->bgposx = s->bgposy = 0.5f; }
            else if (eqn(x, xl, "top")) s->bgposy = 0; else if (eqn(x, xl, "bottom")) s->bgposy = 1;
            else if (eqn(x, xl, "left")) s->bgposx = 0; else if (eqn(x, xl, "right")) s->bgposx = 1;
            else if (eqn(x, xl, "cover")) s->bgsize = 1;
            else if (eqn(x, xl, "contain")) s->bgsize = 2;
        }
        return; }
    case PR_BGIMAGE:
        if (eqn(v, n, "none")) { s->bgimg = -1; s->bg_grad = 0; return; }
        if (starts(v, n, "linear-gradient") || starts(v, n, "-webkit-linear-gradient") || starts(v, n, "radial-gradient") || starts(v, n, "repeating-linear")) { gradient(s, v, n); return; }
        s->bgimg = bg_image_url(v, n); return;
    case PR_BGSIZE: {
        s->bgsize = starts(v, n, "cover") ? 1 : starts(v, n, "contain") ? 2 : (eqn(v, n, "100%") || eqn(v, n, "100% 100%") ? 3 : 0); s->bgsz_len = 0;
        if (!s->bgsize) { int ws[3], we[3]; int k = words(v, n, ws, we, 3); struct len a, b;
            if (k >= 1 && parse_len(v + ws[0], we[0] - ws[0], &a)) { b.k = LK_AUTO; b.px = b.pct = 0;
                if (k >= 2) parse_len(v + ws[1], we[1] - ws[1], &b);
                s->bgsw = a; s->bgsh = b; s->bgsz_len = 1; } }
        return; }
    case PR_BGPOS: {
        int ws[4], we[4]; int k = words(v, n, ws, we, 4); s->bgposx = s->bgposy = 0; s->bgp_px = 0;
        if (k == 2 && isnum(v + ws[0], we[0] - ws[0], 0) && isnum(v + ws[1], we[1] - ws[1], 0) && v[we[0] - 1] != '%' && v[we[1] - 1] != '%') {
            float a, b; if (px_of(v + ws[0], we[0] - ws[0], &a) && px_of(v + ws[1], we[1] - ws[1], &b)) { s->bgpx = a; s->bgpy = b; s->bgp_px = 1; return; } }
        for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i];
            float val = eqn(x, xl, "center") ? 0.5f : (eqn(x, xl, "right") || eqn(x, xl, "bottom")) ? 1.0f : 0;
            if (x[xl - 1] == '%') { int q = 0; val = num(x, xl, &q) / 100; }
            if (eqn(x, xl, "top") || eqn(x, xl, "bottom")) s->bgposy = val;
            else if (eqn(x, xl, "left") || eqn(x, xl, "right")) s->bgposx = val;
            else if (i == 0) { s->bgposx = val; if (k == 1) s->bgposy = 0.5f; } else s->bgposy = val; }
        return; }
    case PR_BSPACING: { int q = 0; float a = 0; if (parse_len(v, n, &L) && L.k == LK_VAL) a = L.px; else if (isnum(v, n, 0)) a = num(v, n, &q); s->gap_c = a < 0 ? 0 : a; return; }   // las tablas lo usan como separación entre celdas
    case PR_BGREPEAT: s->bgrep = eqn(v, n, "no-repeat") ? 0 : eqn(v, n, "repeat-x") ? 2 : eqn(v, n, "repeat-y") ? 3 : 1; return;
    case PR_WIDTH: LEN(width) return;
    case PR_HEIGHT: LEN(height) return;
    case PR_MINW: LEN(minw) return;
    case PR_MINH: LEN(minh) return;
    case PR_MAXW: LEN(maxw) return;
    case PR_MAXH: LEN(maxh) return;
    case PR_MARGIN: box4(v, n, s->m); return;
    case PR_MT: LEN(m[0]) return;
    case PR_MR: case PR_MIE: LEN(m[1]) return;
    case PR_MB: case PR_MBE: LEN(m[2]) return;
    case PR_ML: case PR_MIS: LEN(m[3]) return;
    case PR_MBS: LEN(m[0]) return;
    case PR_MINLINE: { struct len t[4] = { s->m[0], s->m[1], s->m[2], s->m[3] }; int ws[2], we[2]; int k = words(v, n, ws, we, 2);
        if (k >= 1 && parse_len(v + ws[0], we[0] - ws[0], &t[3])) { t[1] = t[3]; if (k == 2) parse_len(v + ws[1], we[1] - ws[1], &t[1]); s->m[1] = t[1]; s->m[3] = t[3]; } return; }
    case PR_MBLOCK: { int ws[2], we[2]; int k = words(v, n, ws, we, 2);
        if (k >= 1 && parse_len(v + ws[0], we[0] - ws[0], &s->m[0])) { s->m[2] = s->m[0]; if (k == 2) parse_len(v + ws[1], we[1] - ws[1], &s->m[2]); } return; }
    case PR_PADDING: box4(v, n, s->p); return;
    case PR_PT: case PR_PBS: LEN(p[0]) return;
    case PR_PR: case PR_PIE: LEN(p[1]) return;
    case PR_PB: case PR_PBE: LEN(p[2]) return;
    case PR_PL: case PR_PIS: LEN(p[3]) return;
    case PR_PINLINE: { int ws[2], we[2]; int k = words(v, n, ws, we, 2);
        if (k >= 1 && parse_len(v + ws[0], we[0] - ws[0], &s->p[3])) { s->p[1] = s->p[3]; if (k == 2) parse_len(v + ws[1], we[1] - ws[1], &s->p[1]); } return; }
    case PR_PBLOCK: { int ws[2], we[2]; int k = words(v, n, ws, we, 2);
        if (k >= 1 && parse_len(v + ws[0], we[0] - ws[0], &s->p[0])) { s->p[2] = s->p[0]; if (k == 2) parse_len(v + ws[1], we[1] - ws[1], &s->p[2]); } return; }
    case PR_TOP: LEN(pos[0]) return;
    case PR_RIGHT: LEN(pos[1]) return;
    case PR_BOTTOM: LEN(pos[2]) return;
    case PR_LEFT: LEN(pos[3]) return;
    case PR_INSET: box4(v, n, s->pos); return;
    case PR_INSETINLINE: if (parse_len(v, n, &L)) s->pos[1] = s->pos[3] = L; return;
    case PR_INSETBLOCK: if (parse_len(v, n, &L)) s->pos[0] = s->pos[2] = L; return;
    case PR_BORDER: for (int i = 0; i < 4; i++) border_side(s, i, v, n); return;
    case PR_BT: border_side(s, 0, v, n); return;
    case PR_BR: border_side(s, 1, v, n); return;
    case PR_BB: border_side(s, 2, v, n); return;
    case PR_BL: border_side(s, 3, v, n); return;
    case PR_BWIDTH: { struct len t[4] = { {s->bw[0],0,1},{s->bw[1],0,1},{s->bw[2],0,1},{s->bw[3],0,1} };
        int ws[4], we[4]; int k = words(v, n, ws, we, 4); int ok = 1;
        for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i]; if (eqn(x, xl, "thin") || eqn(x, xl, "medium") || eqn(x, xl, "thick")) ok = 0; }
        if (ok) box4(v, n, t); for (int i = 0; i < 4; i++) s->bw[i] = t[i].px; return; }
    case PR_BCOLOR: { int ws[4], we[4]; int k = words(v, n, ws, we, 4); u32 cc[4]; int ok = 0;
        for (int i = 0; i < k; i++) if (parse_color(v + ws[i], we[i] - ws[i], &cc[i])) ok++;
        if (ok != k || !k) return;
        if (k == 1) s->bcol[0] = s->bcol[1] = s->bcol[2] = s->bcol[3] = cc[0];
        else if (k == 2) { s->bcol[0] = s->bcol[2] = cc[0]; s->bcol[1] = s->bcol[3] = cc[1]; }
        else if (k == 3) { s->bcol[0] = cc[0]; s->bcol[1] = s->bcol[3] = cc[1]; s->bcol[2] = cc[2]; }
        else for (int i = 0; i < 4; i++) s->bcol[i] = cc[i];
        return; }
    case PR_BSTYLE: { int ws[4], we[4]; int k = words(v, n, ws, we, 4); int b[4];
        for (int i = 0; i < k; i++) { b[i] = bstyle(v + ws[i], we[i] - ws[i]); if (b[i] < 0) return; }
        if (k == 1) for (int i = 0; i < 4; i++) s->bs[i] = (u8)b[0];
        else if (k == 2) { s->bs[0] = s->bs[2] = (u8)b[0]; s->bs[1] = s->bs[3] = (u8)b[1]; }
        else if (k == 3) { s->bs[0] = (u8)b[0]; s->bs[1] = s->bs[3] = (u8)b[1]; s->bs[2] = (u8)b[2]; }
        else for (int i = 0; i < 4; i++) s->bs[i] = (u8)b[i];
        return; }
    case PR_BTW: case PR_BRW: case PR_BBW: case PR_BLW: { int sd = p - PR_BTW; if (eqn(v, n, "thin")) s->bw[sd] = 1; else if (eqn(v, n, "medium")) s->bw[sd] = 3; else if (eqn(v, n, "thick")) s->bw[sd] = 5; else if (px_of(v, n, &f)) s->bw[sd] = f; return; }
    case PR_BTC: case PR_BRC: case PR_BBC: case PR_BLC: if (parse_color(v, n, &c)) s->bcol[p - PR_BTC] = c; return;
    case PR_BTS: case PR_BRS: case PR_BBS: case PR_BLS: { int b = bstyle(v, n); if (b >= 0) s->bs[p - PR_BTS] = (u8)b; return; }
    case PR_RADIUS: case PR_BRTL: { int ws[4], we[4]; int k = words(v, n, ws, we, 4);
        if (p == PR_BRTL) { if (k && parse_len(v + ws[0], we[0] - ws[0], &L) && L.k == LK_VAL) { s->radius = L.pct >= 50 ? 9999 : L.px + L.pct * 0.4f; } return; }
        { int sl = 0; while (sl < k && v[ws[sl]] != '/') sl++; k = sl; }      // "a b / c d": solo la parte horizontal
        float cr[4]; int ok = 0;
        for (int i = 0; i < k; i++) { if (parse_len(v + ws[i], we[i] - ws[i], &L) && L.k == LK_VAL) { cr[i] = L.pct >= 50 ? 9999 : L.px + L.pct * 0.4f; ok++; } else cr[i] = 0; }
        if (!ok) return;
        if (k == 1) cr[1] = cr[2] = cr[3] = cr[0];
        else if (k == 2) { cr[2] = cr[0]; cr[3] = cr[1]; }
        else if (k == 3) cr[3] = cr[1];
        float mx = 0; for (int i = 0; i < 4; i++) if (cr[i] > mx) mx = cr[i];
        s->radius = mx; s->rsq = 0;
        for (int i = 0; i < 4; i++) if (cr[i] < 0.5f) s->rsq |= (u8)(1 << i);
        return; }
    case PR_SHADOW: {
        if (eqn(v, n, "none")) { s->has_shadow = 0; return; }
        int e = 0, d = 0; while (e < n && (v[e] != ',' || d)) { if (v[e] == '(') d++; if (v[e] == ')') d--; e++; }   // la primera sombra
        int ws[8], we[8]; int k = words(v, e, ws, we, 8); float nums[4] = { 0 }; int nn = 0; u32 col = 0x40000000; int inset = 0;
        for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i];
            if (eqn(x, xl, "inset")) inset = 1;
            else if (isnum(x, xl, 0) && nn < 4) { px_of(x, xl, &nums[nn]); nn++; }
            else parse_color(x, xl, &col); }
        if (inset || nn < 2 || !(col >> 24)) { s->has_shadow = 0; return; }
        s->has_shadow = 1; s->shadow_x = nums[0]; s->shadow_y = nums[1]; s->shadow_blur = nums[2]; s->shadow_spread = nums[3]; s->shadow_col = col;
        return; }
    case PR_TEXTSHADOW: return;
    case PR_FLEX: {
        if (eqn(v, n, "none")) { s->grow = 0; s->shrink = 0; s->basis.k = LK_AUTO; return; }
        if (eqn(v, n, "auto")) { s->grow = 1; s->shrink = 1; s->basis.k = LK_AUTO; return; }
        if (initial) { s->grow = 0; s->shrink = 1; s->basis.k = LK_AUTO; return; }
        int ws[3], we[3]; int k = words(v, n, ws, we, 3); int nn = 0;
        s->basis.k = LK_VAL; s->basis.px = 0; s->basis.pct = 0; s->shrink = 1;
        for (int i = 0; i < k; i++) { const char *x = v + ws[i]; int xl = we[i] - ws[i]; int q = 0;
            if (isnum(x, xl, 0)) { float val = num(x, xl, &q); if (q == xl) { if (nn == 0) s->grow = val; else s->shrink = val; nn++; continue; } }
            parse_len(x, xl, &s->basis); }
        return; }
    case PR_GROW: { int q = 0; if (isnum(v, n, 0)) s->grow = num(v, n, &q); return; }
    case PR_SHRINK: { int q = 0; if (isnum(v, n, 0)) s->shrink = num(v, n, &q); return; }
    case PR_BASIS: if (eqn(v, n, "content")) s->basis.k = LK_AUTO; else parse_len(v, n, &s->basis); return;
    case PR_GAP: case PR_ROWGAP: case PR_COLGAP: {
        if (eqn(v, n, "normal")) { if (p != PR_COLGAP) s->gap_r = 0; if (p != PR_ROWGAP) s->gap_c = 0; return; }
        int ws[2], we[2]; int k = words(v, n, ws, we, 2); if (!k) return;
        struct len a, b; if (!parse_len(v + ws[0], we[0] - ws[0], &a)) return; b = a;
        if (k == 2) parse_len(v + ws[1], we[1] - ws[1], &b);
        float av = a.px + a.pct * g_vw / 100 * 0.6f, bv = b.px + b.pct * g_vw / 100 * 0.6f;
        if (p == PR_GAP) { s->gap_r = av; s->gap_c = bv; } else if (p == PR_ROWGAP) s->gap_r = av; else s->gap_c = av;
        return; }
    case PR_ORDER: { int q = 0; if (isnum(v, n, 0)) { s->order = (int)num(v, n, &q); s->order_set = 1; } return; }
    case PR_GRIDCOLS: for (int z = 0; z < 17; z++) s->lnames[z][0] = s->lnames[z][1] = 0;
        if (eqn(v, n, "none")) s->ntrack = 0; else if (!starts(v, n, "subgrid") && !starts(v, n, "masonry")) { ptr_names = s->lnames; parse_tracks(v, n, s->tracks, &s->ntrack, NTRACK); ptr_names = 0; } return;
    case PR_GRIDROWS: if (eqn(v, n, "none")) s->nrtrack = 0; else parse_tracks(v, n, s->rtracks, &s->nrtrack, 6); return;
    case PR_GRIDAREAS: {
        s->narows = s->nacols = 0;
        for (int i = 0; i < n && s->narows < 6; i++) {
            if (v[i] != '"' && v[i] != '\'') continue;
            char q = v[i++]; int col = 0;
            while (i < n && v[i] != q) {
                while (i < n && v[i] == ' ') i++;
                if (i >= n || v[i] == q) break;
                int a = i;                                   // «a.b» minificado = «a . b»: los puntos son celdas vacías
                if (v[i] == '.') { while (i < n && v[i] == '.') i++; }
                else while (i < n && v[i] != ' ' && v[i] != q && v[i] != '.') i++;
                if (col < 8) s->areas[s->narows][col++] = (v[a] == '.' ? 0 : hashs(v + a, i - a));
            }
            if (col > s->nacols) s->nacols = (u8)col;
            s->narows++;
        }
        return; }
    case PR_GRIDTEMPLATE: {
        if (eqn(v, n, "none")) { s->ntrack = 0; s->nrtrack = 0; s->narows = 0; return; }
        int sl = -1; for (int i = 0; i < n; i++) if (v[i] == '/') sl = i;
        if (sl < 0) return;
        int hasq = 0; for (int i = 0; i < sl; i++) if (v[i] == '"' || v[i] == '\'') hasq = 1;
        if (hasq) apply(s, ps, PR_GRIDAREAS, v, sl);
        else parse_tracks(v, sl, s->rtracks, &s->nrtrack, 6);
        parse_tracks(v + sl + 1, n - sl - 1, s->tracks, &s->ntrack, NTRACK);
        return; }
    case PR_GRIDROWSTART: { int q = 0; if (isnum(v, n, 0)) s->grow_start = (short)num(v, n, &q); else if (!starts(v, n, "span") && !eqn(v, n, "auto")) s->garea = hashs(v, n); return; }
    case PR_GRIDROWEND: { int q = 0; if (starts(v, n, "span")) { short a, b; grid_line(v, n, &a, &b); s->grow_span = b; } else if (isnum(v, n, 0)) { int e = (int)num(v, n, &q); if (s->grow_start > 0 && e > s->grow_start) s->grow_span = (short)(e - s->grow_start); } return; }
    case PR_GRIDCOL: grid_line(v, n, &s->gcol_start, &s->gcol_span); grid_names(v, n, &s->gcol_sname, &s->gcol_ename); return;
    case PR_GRIDCOLSTART: { int q = 0; if (starts(v, n, "span")) { short a, b; grid_line(v, n, &a, &b); s->gcol_span = b; } else if (isnum(v, n, 0)) s->gcol_start = (short)num(v, n, &q); return; }
    case PR_GRIDCOLEND: { int q = 0; if (starts(v, n, "span")) { short a, b; grid_line(v, n, &a, &b); s->gcol_span = b; }
        else if (isnum(v, n, 0)) { int e = (int)num(v, n, &q); if (e == -1) s->gcol_span = -1; else if (s->gcol_start > 0 && e > s->gcol_start) s->gcol_span = (short)(e - s->gcol_start); } return; }
    case PR_GRIDROW: grid_line(v, n, &s->grow_start, &s->grow_span); return;
    case PR_GRIDAREA: {
        if (eqn(v, n, "auto")) return;
        if (!isnum(v, n, 0) && !starts(v, n, "span")) { int e = 0; while (e < n && v[e] != ' ' && v[e] != '/') e++; s->garea = hashs(v, e); return; }
        // fila-inicio / columna-inicio / fila-fin / columna-fin
        float x[4] = { 0 }; int k = 0; int i = 0;
        while (i < n && k < 4) { while (i < n && (is_sp(v[i]) || v[i] == '/')) i++; if (i >= n) break; if (isnum(v, n, i)) x[k++] = num(v, n, &i); else { while (i < n && v[i] != '/') i++; k++; } }
        if (k >= 1 && x[0] > 0) s->grow_start = (short)x[0];
        if (k >= 2 && x[1] > 0) s->gcol_start = (short)x[1];
        if (k >= 3 && x[2] > x[0]) s->grow_span = (short)(x[2] - x[0]);
        if (k >= 4) { if (x[3] == -1) s->gcol_span = -1; else if (x[3] > x[1]) s->gcol_span = (short)(x[3] - x[1]); }
        return; }
    case PR_TRANSFORM: {
        s->tx = s->ty = s->txp = s->typ = 0;
        if (eqn(v, n, "none")) return;
        for (int i = 0; i < n; i++) {
            int tx = starts(v + i, n - i, "translatex("), ty = starts(v + i, n - i, "translatey("), tb = starts(v + i, n - i, "translate("), t3 = starts(v + i, n - i, "translate3d(");
            if (!(tx || ty || tb || t3)) continue;
            int a = i + (tx || ty ? 11 : t3 ? 12 : 10); int e = a, d = 0; while (e < n && (v[e] != ')' || d)) { if (v[e] == '(') d++; if (v[e] == ')') d--; e++; }
            int ws[3], we[3]; int k = words(v + a, e - a, ws, we, 3);
            for (int z = 0; z < k && z < 2; z++) { struct len q; if (!parse_len(v + a + ws[z], we[z] - ws[z], &q) || q.k != LK_VAL) continue;
                int axis = ty ? 1 : z; if (axis == 0) { s->tx += q.px; s->txp += q.pct; } else { s->ty += q.px; s->typ += q.pct; } }
            i = e;
        }
        return; }
    case PR_ZINDEX: if (eqn(v, n, "auto")) s->zauto = 1; else { int q = 0; if (isnum(v, n, 0)) { float z = num(v, n, &q); s->zindex = (short)(z > 30000 ? 30000 : z < -30000 ? -30000 : z); s->zauto = 0; } } return;
    case PR_BACKDROP: { s->bdblur = 0; for (int i = 0; i + 5 < n; i++) if (starts(v + i, n - i, "blur(")) { int q = i + 5; while (q < n && is_sp(v[q])) q++; int z = 0; float b = num(v + q, n - q, &z); if (b > 0) s->bdblur = (u8)(b > 80 ? 80 : b + 0.5f); break; } return; }
    case PR_OPACITY: { int q = 0; if (isnum(v, n, 0)) { float o = num(v, n, &q); if (q < n && v[q] == '%') o /= 100; s->opacity = (u8)(o <= 0 ? 0 : o >= 1 ? 255 : o * 255); } return; }
    case PR_TEXTOVERFLOW: s->ellipsis = eqn(v, n, "ellipsis"); return;
    case PR_CURSOR: s->cursorptr = eqn(v, n, "pointer"); return;
    case PR_INDENT: if (px_of(v, n, &f)) s->indent = f; return;
    case PR_ASPECT: { int q = 0; if (!isnum(v, n, 0)) return; float a = num(v, n, &q); while (q < n && is_sp(v[q])) q++;
        if (q < n && v[q] == '/') { q++; while (q < n && is_sp(v[q])) q++; float b = num(v, n, &q); if (b > 0) a /= b; } if (a > 0) s->aspect = a; return; }
    case PR_WORDBREAK: return;
    case PR_MASKIMG: case PR_MASK: s->masked = !eqn(v, n, "none"); return;
    case PR_CONTENT: {
        if (eqn(v, n, "none") || eqn(v, n, "normal")) { s->content = -1; return; }
        static char cb[256]; int o = 0;
        for (int i = 0; i < n && o < 240; ) {
            if (v[i] == '"' || v[i] == '\'') {
                char q = v[i++];
                while (i < n && v[i] != q && o < 240) {
                    if (v[i] == '\\' && i + 1 < n) {               // \201C -> carácter
                        i++; int cp = 0, d = 0; while (i < n && d < 6 && hexv(v[i]) >= 0) { cp = cp * 16 + hexv(v[i]); i++; d++; }
                        if (d) { if (i < n && v[i] == ' ') i++;
                                 if (cp >= 0xE000 && cp <= 0xF8FF) continue;          // iconos de fuentes que no tenemos
                                 if (cp < 0x80) cb[o++] = (char)cp; else if (cp < 0x800) { cb[o++] = (char)(0xC0 | cp >> 6); cb[o++] = (char)(0x80 | (cp & 63)); }
                                 else { cb[o++] = (char)(0xE0 | cp >> 12); cb[o++] = (char)(0x80 | (cp >> 6 & 63)); cb[o++] = (char)(0x80 | (cp & 63)); } continue; }
                        cb[o++] = v[i++]; continue;
                    }
                    if ((u8)v[i] == 0xEF && i + 2 < n && (u8)v[i + 1] >= 0x80 && (u8)v[i + 1] <= 0xA3) { i += 3; continue; }   // zona privada (U+E000-U+F8FF)
                    cb[o++] = v[i++];
                }
                i++; continue;
            }
            if (starts(v + i, n - i, "open-quote")) { cb[o++] = (char)0xE2; cb[o++] = (char)0x80; cb[o++] = (char)0x9C; i += 10; continue; }
            if (starts(v + i, n - i, "close-quote")) { cb[o++] = (char)0xE2; cb[o++] = (char)0x80; cb[o++] = (char)0x9D; i += 11; continue; }
            i++;
        }
        s->content = tx_put(cb, o); s->contentl = o;
        return; }
    }
}

// ---------------- Cálculo de estilos ----------------
static struct cstyle initial_style;
static void init_initial(void) {
    struct cstyle *s = &initial_style;
    for (int i = 0; i < (int)sizeof *s; i++) ((u8 *)s)[i] = 0;
    s->display = D_INLINE; s->color = 0xFF000000; s->fsize = 16; s->family = 1; s->opacity = 255; s->shrink = 1; s->zauto = 1;
    s->as = 255; s->ai = J_STRETCH; s->js = 255; s->ji = J_STRETCH; s->bgimg = -1; s->vars = -1; s->liststyle = 1; s->bgrep = 1; s->content = -1;
    for (int i = 0; i < 4; i++) { s->bcol[i] = 0xFF000000; s->pos[i].k = LK_AUTO; s->m[i].k = LK_VAL; s->p[i].k = LK_VAL; }
    s->width.k = s->height.k = s->minw.k = s->minh.k = LK_AUTO; s->maxw.k = s->maxh.k = LK_NONE;
    s->basis.k = LK_AUTO;
}
static void inherit_from(struct cstyle *s, const struct cstyle *p) {
    *s = initial_style;
    s->color = p->color; s->family = p->family; s->bold = p->bold; s->italic = p->italic; s->fsize = p->fsize; s->lh = p->lh;
    s->lspace = p->lspace; s->talign = p->talign; s->wsp = p->wsp; s->vis = p->vis; s->ttrans = p->ttrans; s->liststyle = p->liststyle;
    s->cursorptr = p->cursorptr; s->vars = p->vars; s->deco = p->deco; s->indent = p->indent;
}
struct mdecl { long long key; int d; };
static struct mdecl *MD; static int mdcap;
static int cand[8192];
static int npse, pse_list[64], pse_n;
static void make_pseudo(int node, const int *rules, int nr);
static struct mdecl *md_tmp; static int md_tcap;
static void sort_md(struct mdecl *a, int n) {                   // estable (mezcla): con muchas declaraciones, la inserción era cuadrática
    if (n < 24) { for (int i = 1; i < n; i++) { struct mdecl t = a[i]; int j = i - 1; while (j >= 0 && a[j].key > t.key) { a[j + 1] = a[j]; j--; } a[j + 1] = t; } return; }
    void *g = grow(md_tmp, &md_tcap, n, sizeof(struct mdecl), 1024); if (!g) { for (int i = 1; i < n; i++) { struct mdecl t = a[i]; int j = i - 1; while (j >= 0 && a[j].key > t.key) { a[j + 1] = a[j]; j--; } a[j + 1] = t; } return; } md_tmp = g;
    for (int w = 1; w < n; w *= 2) {
        for (int lo = 0; lo < n; lo += 2 * w) {
            int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n, i = lo, j = mid, o = lo;
            while (i < mid && j < hi) md_tmp[o++] = a[j].key < a[i].key ? a[j++] : a[i++];
            while (i < mid) md_tmp[o++] = a[i++]; while (j < hi) md_tmp[o++] = a[j++];
        }
        for (int i = 0; i < n; i++) a[i] = md_tmp[i];
    }
}
static void collect(int node, int *nm, u32 key) {
    for (int b = bk_head[key & (NB - 1)]; b >= 0; b = BE[b].next) if (BE[b].key == key && *nm < 8192) cand[(*nm)++] = BE[b].rule;
}
static u32 *seen; static int seencap; static u32 seen_stamp;
// Lo que hay entre los antepasados del nodo que se está calculando (contadores, por si se repite): «.a .b» no se
// comprueba subiendo por el árbol si ningún antepasado tiene .a
static unsigned short anc_bf[4096];
static void anc_node(int n, int d) {
    if (n < 0 || n >= nh_nn || R.n[n].type != N_ELEM) return;
    anc_bf[nh_tag[n] & 4095] += d; if (nh_id[n]) anc_bf[nh_id[n] & 4095] += d;
    if (nh_cb && nh_cn[n] != 255) for (int i = 0; i < nh_cn[n]; i++) anc_bf[nh_cls[nh_c0[n] + i] & 4095] += d;
}
static int anc_ok(const struct rule *r) {
    if (!nh_cb) return 1;
    for (int i = 0; i < r->nreq; i++) if (!anc_bf[r->req[i] & 4095]) return 0;
    return 1;
}
static void compute(int node, const struct cstyle *ps) {
    struct cstyle *s = &R.cs[R.n[node].st];
    inherit_from(s, ps);
    // reglas candidatas
    int nc = 0;
    if (nh_id[node]) collect(node, &nc, nh_id[node] * 3 + 1);
    const char *cl = rh_attr(node, "class");
    if (cl) for (int i = 0; cl[i]; ) { while (cl[i] && is_sp(cl[i])) i++; int k = i; while (cl[k] && !is_sp(cl[k])) k++; if (k > i) collect(node, &nc, hashs(cl + i, k - i) * 3 + 2); i = k; }
    collect(node, &nc, nh_tag[node] * 3);
    { struct rnode *rn = &R.n[node]; for (int i = 0; i < rn->nattr; i++) { const char *nm = R.sp + R.at[rn->attr + i].name; int l = 0; while (nm[l]) l++; collect(node, &nc, (hashs(nm, l) * 3 + 2) ^ 0xA5A5A5A5u); } }
    for (int i = 0; i < nuniv && nc < 8192; i++) cand[nc++] = univ[i];
    // declaraciones que aplican
    if (seencap < nru) { void *q = realloc(seen, (unsigned long)(nru + 1024) * sizeof(u32)); if (q) { seen = q; for (int z = seencap; z < nru + 1024; z++) seen[z] = 0; seencap = nru + 1024; } }
    if (++seen_stamp == 0) { for (int z = 0; z < seencap; z++) seen[z] = 0; seen_stamp = 1; }
    int nmd = 0; int pse_rules[64]; npse = 0;
    for (int i = 0; i < nc; i++) {
        int r = cand[i];
        if (r < seencap && seen[r] == seen_stamp) continue;            // repetida (estaba en dos cubos)
        if (r < seencap) seen[r] = seen_stamp;
        if (RU[r].nreq && !anc_ok(&RU[r])) continue;
        if (!rule_matches(&RU[r], node)) continue;
        if (RU[r].pse) { if (npse < 64) pse_rules[npse++] = r; continue; }
        for (int k = 0; k < RU[r].nd; k++) {
            void *g = grow(MD, &mdcap, nmd + 1, sizeof(struct mdecl), 1024); if (!g) break; MD = g;
            struct decl *d = &DE[RU[r].d0 + k];
            long long imp = d->imp ? 1 : 0, org = RU[r].origin;
            long long layer = imp ? (org ? 3 : 4) : (org ? 1 : 0);
            MD[nmd].key = layer << 56 | (long long)(imp ? 63 - RU[r].lay : RU[r].lay) << 50 | (long long)RU[r].spec << 26 | (long long)RU[r].order << 8 | k;
            MD[nmd].d = RU[r].d0 + k; nmd++;
        }
    }
    // atributo style=""
    const char *st = rh_attr(node, "style");
    int sd0 = 0, snd = 0;
    if (st && st[0]) {
        int l = 0; while (st[l]) l++;
        parse_decls(st, l, &sd0, &snd);
        for (int k = 0; k < snd; k++) {
            void *g = grow(MD, &mdcap, nmd + 1, sizeof(struct mdecl), 1024); if (!g) break; MD = g;
            MD[nmd].key = (long long)(DE[sd0 + k].imp ? 5 : 2) << 56 | (long long)k; MD[nmd].d = sd0 + k; nmd++;
        }
    }
    sort_md(MD, nmd);
    // 1) variables
    for (int i = 0; i < nmd; i++) {
        struct decl *d = &DE[MD[i].d];
        if (d->prop != -2) continue;
        void *g = grow(CV, &cvcap, ncv + 1, sizeof(struct cvar), 4096); if (!g) break; CV = g;
        int vl = d->vl, val = d->val;
        if (d->vl > 4) {                                  // una variable que usa otras: resolver ya
            const char *vv = TX + d->val; int has = 0; for (int z = 0; z + 3 < d->vl; z++) if (((vv[z] == 'v' && vv[z + 1] == 'a' && vv[z + 2] == 'r') || (vv[z] == 'e' && vv[z + 1] == 'n' && vv[z + 2] == 'v')) && vv[z + 3] == '(') { has = 1; break; }
            if (has) { int r = subst_vars(vv, d->vl, s->vars, vbuf[1], sizeof vbuf[1], 0); if (r >= 0) { val = tx_put(vbuf[1], r); vl = r; } }
        }
        CV[ncv].h = hashs(TX + d->name, d->nl); CV[ncv].val = val; CV[ncv].vl = vl; CV[ncv].next = s->vars; s->vars = ncv++;
    }
    // 2) tamaño de letra (lo usan las unidades em) y color (currentcolor)
    g_fs = ps->fsize; cur_color = ps->color;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < nmd; i++) {
            struct decl *d = &DE[MD[i].d];
            if (d->prop < 0) continue;
            int early = d->prop == PR_FONTSIZE || d->prop == PR_FONT || d->prop == PR_COLOR || d->prop == PR_FONTWEIGHT || d->prop == PR_FONTSTYLE || d->prop == PR_FONTFAMILY;   // el atajo «font» y sus partes, en orden de cascada
            if ((pass == 0) != early) continue;
            const char *v = TX + d->val; int vl = d->vl;
            for (int z = 0; z + 3 < vl; z++) if (((v[z] == 'v' && v[z + 1] == 'a' && v[z + 2] == 'r') || (v[z] == 'e' && v[z + 1] == 'n' && v[z + 2] == 'v')) && v[z + 3] == '(') {
                int r = subst_vars(v, vl, s->vars, vbuf[0], sizeof vbuf[0], 0); if (r < 0) { vl = -1; break; } v = vbuf[0]; vl = r; break; }
            if (vl < 0) continue;
            v = ld_fix(v, &vl, s->vars);
            apply(s, ps, d->prop, v, vl);
        }
        if (pass == 0) { g_fs = s->fsize; cur_color = s->color; if (node == R.html) g_rootfs = s->fsize; }
    }
    nde -= snd;                                           // las del atributo style ya no hacen falta
    if (npse) make_pseudo(node, pse_rules, npse);
}
// Los hijos de flex y grid se «blockifican»: inline -> block, inline-flex -> flex... (como en los navegadores)
static void blockify(struct cstyle *s, const struct cstyle *ps) {
    if (ps->display != D_FLEX && ps->display != D_INLINE_FLEX && ps->display != D_GRID && ps->display != D_INLINE_GRID) return;
    if (s->display == D_INLINE || s->display == D_INLINE_BLOCK) s->display = D_BLOCK;
    else if (s->display == D_INLINE_FLEX) s->display = D_FLEX;
    else if (s->display == D_INLINE_GRID) s->display = D_GRID;
}
// ::before / ::after: estilo propio a partir del elemento; si tienen "content", se crean
static void make_pseudo(int node, const int *rules, int nr) {
    for (int which = 1; which <= 2; which++) {
        int nmd = 0;
        for (int i = 0; i < nr; i++) { const struct rule *r = &RU[rules[i]]; if (r->pse != which) continue;
            for (int k = 0; k < r->nd; k++) { void *g = grow(MD, &mdcap, nmd + 1, sizeof(struct mdecl), 1024); if (!g) break; MD = g;
                struct decl *d = &DE[r->d0 + k]; long long layer = d->imp ? (r->origin ? 3 : 4) : (r->origin ? 1 : 0);
                MD[nmd].key = layer << 56 | (long long)(d->imp ? 63 - r->lay : r->lay) << 50 | (long long)r->spec << 26 | (long long)r->order << 8 | k; MD[nmd].d = r->d0 + k; nmd++; } }
        if (!nmd) continue;
        sort_md(MD, nmd);
        struct cstyle ps = R.cs[R.n[node].st], st;
        inherit_from(&st, &ps); st.content = -1;
        g_fs = ps.fsize; cur_color = ps.color;
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < nmd; i++) { struct decl *d = &DE[MD[i].d]; if (d->prop < 0) continue;
                int early = d->prop == PR_FONTSIZE || d->prop == PR_FONT || d->prop == PR_COLOR || d->prop == PR_FONTWEIGHT || d->prop == PR_FONTSTYLE || d->prop == PR_FONTFAMILY;   /* el atajo «font» y sus partes, en orden de cascada */ if ((pass == 0) != early) continue;
                const char *v = TX + d->val; int vl = d->vl;
                for (int z = 0; z + 3 < vl; z++) if (((v[z] == 'v' && v[z + 1] == 'a' && v[z + 2] == 'r') || (v[z] == 'e' && v[z + 1] == 'n' && v[z + 2] == 'v')) && v[z + 3] == '(') { int rr = subst_vars(v, vl, st.vars, vbuf[0], sizeof vbuf[0], 0); if (rr < 0) { vl = -1; break; } v = vbuf[0]; vl = rr; break; }
                if (vl < 0) continue;
                v = ld_fix(v, &vl, st.vars);
                apply(&st, &ps, d->prop, v, vl); if (pass == 0) { g_fs = st.fsize; cur_color = st.color; } }
        if (st.content < 0 || st.display == D_NONE) continue;
        blockify(&st, &ps);
        // decorativos vacíos sin tamaño ni fondo: no hace falta crearlos
        if (!st.contentl && !(st.bg >> 24) && !st.bs[0] && !st.bs[1] && !st.bs[2] && !st.bs[3] && st.bgimg < 0 && !st.bg_grad && !st.clear) continue;
        int e = rh_pseudo(node, which == 2, TX + st.content, st.contentl); if (e < 0) continue;
        void *q = grow(R.cs, &R.cscap, R.ncs + 1, sizeof(struct cstyle), 4096); if (!q) continue; R.cs = q;
        R.n[e].st = R.ncs++; R.cs[R.n[e].st] = st;
        int t = R.n[e].first; if (t >= 0) R.n[t].st = -1;
    }
}
static void blockify(struct cstyle *s, const struct cstyle *ps);
static void walk_in(int node);
static void walk(int node) { anc_node(node, 1); walk_in(node); anc_node(node, -1); }
static void walk_in(int node) {
    for (int c = R.n[node].first; c >= 0; c = R.n[c].next) {
        if (R.n[c].type != N_ELEM) continue;
        const struct cstyle *ps = &R.cs[R.n[node].st];
        int t = R.n[c].tag;
        struct cstyle *s = &R.cs[R.n[c].st];
        if (t == T_HEAD || t == T_SCRIPT || t == T_STYLE || t == T_TEMPLATE || t == T_NOSCRIPT || t == T_TITLE || t == T_META || t == T_LINK) {
            inherit_from(s, ps); s->display = D_NONE; continue;
        }
        if (R.n[c].flags & NF_PSEUDO) { walk(c); continue; }
        compute(c, ps);
        s = &R.cs[R.n[c].st];
        if (s->position != P_ABSOLUTE && s->position != P_FIXED) blockify(s, ps);
        else if (s->display == D_INLINE || s->display == D_INLINE_BLOCK) s->display = D_BLOCK;   // posicionados: siempre en bloque (como Chrome)
        else if (s->display == D_INLINE_FLEX) s->display = D_FLEX;
        else if (s->display == D_INLINE_GRID) s->display = D_GRID;
        // atributos de presentación (cuando el CSS no dice nada)
        if (t == T_IMG || t == T_VIDEO || t == T_CANVAS || t == T_IFRAME || t == T_SVG || t == T_TABLE || t == T_TD || t == T_TH || t == T_EMBED || t == T_OBJECT || t == T_INPUT) {
            const char *w = rh_attr(c, "width"), *h = rh_attr(c, "height");
            struct len L;
            int css_w = s->width.k != LK_AUTO;
            if ((t == T_IMG || t == T_VIDEO || t == T_CANVAS) && w && h && !(s->aspect > 0)) {   // width+height en el HTML dan la proporción (como Chrome)
                struct len A, B; int l1 = 0, l2 = 0; while (w[l1]) l1++; while (h[l2]) l2++;
                if (parse_len(w, l1, &A) && parse_len(h, l2, &B) && A.k == LK_VAL && B.k == LK_VAL && A.px > 0 && B.px > 0) s->aspect = A.px / B.px; }
            if (w && s->width.k == LK_AUTO) { int l = 0; while (w[l]) l++; if (parse_len(w, l, &L) && L.k == LK_VAL && (L.px > 0 || L.pct > 0)) s->width = L; }
            if (h && s->height.k == LK_AUTO && t != T_TD && t != T_TH && t != T_TABLE && !(css_w && (t == T_IMG || t == T_VIDEO || t == T_CANVAS))) { int l = 0; while (h[l]) l++; if (parse_len(h, l, &L) && L.k == LK_VAL && L.px > 0) s->height = L; }
        }
        { const char *bg = rh_attr(c, "bgcolor"); u32 cc; if (bg && !(s->bg >> 24)) { int l = 0; while (bg[l]) l++; if (parse_color(bg, l, &cc)) s->bg = cc; } }
        { const char *al = rh_attr(c, "align"); if (al && (t == T_DIV || t == T_P || t == T_TD || t == T_TH || t == T_TR || t == T_H1 || t == T_H2 || t == T_H3 || t == T_TABLE)) {
            if (al[0] == 'c' || al[0] == 'C') { if (t == T_TABLE) { s->m[1].k = s->m[3].k = LK_AUTO; } else s->talign = 1; } else if (al[0] == 'r' || al[0] == 'R') s->talign = 2; } }
        if (t == T_FONT) { const char *co = rh_attr(c, "color"); u32 cc; if (co) { int l = 0; while (co[l]) l++; if (parse_color(co, l, &cc)) s->color = cc; }
                           const char *sz = rh_attr(c, "size"); if (sz) { int v = sz[0] - '0'; if (sz[0] == '+') v = 3 + sz[1] - '0'; if (sz[0] == '-') v = 3 - (sz[1] - '0'); static const float fz[8] = { 10, 10, 13, 16, 18, 24, 32, 48 }; if (v >= 1 && v <= 7) s->fsize = fz[v]; } }
        if ((t == T_TD || t == T_TH) && rh_attr(c, "nowrap")) s->wsp = 1;
        if (t == T_TABLE) { const char *cs = rh_attr(c, "cellspacing"); if (cs) { float a = 0; for (int z = 0; cs[z] >= '0' && cs[z] <= '9'; z++) a = a * 10 + cs[z] - '0'; s->gap_c = a; } }
        if (t == T_TD || t == T_TH) {                       // cellpadding de la tabla (si el CSS deja el relleno de serie)
            int tb = R.n[c].parent; for (int z = 0; z < 3 && tb >= 0 && R.n[tb].tag != T_TABLE; z++) tb = R.n[tb].parent;
            const char *cp = tb >= 0 && R.n[tb].tag == T_TABLE ? rh_attr(tb, "cellpadding") : 0;
            if (cp) { float a = 0; for (int z = 0; cp[z] >= '0' && cp[z] <= '9'; z++) a = a * 10 + cp[z] - '0';
                for (int z = 0; z < 4; z++) if (s->p[z].px == 1 && s->p[z].pct == 0) s->p[z].px = a; } }
        { const char *va = rh_attr(c, "valign"); if (va && (t == T_TD || t == T_TH || t == T_TR)) s->valign = va[0] == 't' ? 2 : va[0] == 'b' ? 3 : 1; }
        if (rh_attr(c, "hidden")) s->display = D_NONE;
        if (t == T_INPUT) { const char *ty = rh_attr(c, "type"); if (ty && (ty[0] == 'h' || ty[0] == 'H')) s->display = D_NONE; }
        if (s->display == D_NONE) continue;
        walk(c);
    }
}
void rc_compute_all(float vw, float vh) {
    g_vw = vw; g_vh = vh;
    if (!initial_style.fsize) init_initial();
    rh_unpseudo();
    ncv = 0; if (++vc_gen == 0) vc_gen = 1;
    void *q = grow(R.cs, &R.cscap, R.nn + 1, sizeof(struct cstyle), 4096); if (!q) return; R.cs = q;
    if (nh_cap < R.nn) { free(nh_tag); free(nh_id); nh_cap = R.nn + 1024; nh_tag = malloc((unsigned long)nh_cap * 4); nh_id = malloc((unsigned long)nh_cap * 4); if (!nh_tag || !nh_id) { nh_cap = 0; return; } }
    R.ncs = 0;
    for (int i = 0; i < R.nn; i++) {
        struct rnode *n = &R.n[i];
        if (n->type == N_ELEM) {
            n->st = R.ncs++;
            const char *nm = R.sp + n->name; int l = 0; while (nm[l]) l++;
            nh_tag[i] = hashs(nm, l);
            const char *id = rh_attr(i, "id"); if (id && id[0]) { int k = 0; while (id[k]) k++; nh_id[i] = hashs(id, k); } else nh_id[i] = 0;
        } else n->st = -1;
    }
    // las clases de cada nodo, una vez: comprobar «.x» luego es mirar una lista corta (antes, trocear el texto cada vez)
    if (nh_ccap < R.nn) { free(nh_c0); free(nh_cn); free(nh_cb); nh_ccap = R.nn + 1024; nh_c0 = malloc((unsigned long)nh_ccap * 4); nh_cn = malloc((unsigned long)nh_ccap); nh_cb = malloc((unsigned long)nh_ccap * 8); if (!nh_c0 || !nh_cn || !nh_cb) { free(nh_c0); free(nh_cn); free(nh_cb); nh_c0 = 0; nh_cn = 0; nh_cb = 0; nh_ccap = 0; } }
    nh_nn = 0;
    if (nh_cb) {
        static int clcap; nh_ncls = 0; nh_nn = R.nn;
        for (int i = 0; i < R.nn; i++) {
            nh_cb[i] = 0; nh_cn[i] = 0; nh_c0[i] = nh_ncls;
            if (R.n[i].type != N_ELEM) continue;
            const char *c = rh_attr(i, "class"); if (!c) continue;
            for (int j = 0; c[j]; ) {
                while (c[j] && is_sp(c[j])) j++;
                int k = j; while (c[k] && !is_sp(c[k])) k++;
                if (k > j) {
                    u32 h = hashs(c + j, k - j); nh_cb[i] |= 1ull << (h & 63);
                    if (nh_cn[i] < 254) { void *g = grow(nh_cls, &clcap, nh_ncls + 1, 4, 8192); if (g) { nh_cls = g; nh_cls[nh_ncls++] = h; nh_cn[i]++; } else nh_cn[i] = 255; }
                    else nh_cn[i] = 255;                          // demasiadas: se mira el texto
                }
                j = k;
            }
        }
    }
    for (int i = 0; i < 4096; i++) anc_bf[i] = 0;
    struct cstyle root = initial_style;
    g_rootfs = 16;
    R.cs[R.n[R.root].st] = root;
    compute(R.html, &root);
    walk(R.html);
}
int rc_sheet_urls(char urls[][300], int max, void (*resolve)(const char *, char *)) {
    int k = 0;
    for (int i = 0; i < R.nn && k < max; i++) {
        if (R.n[i].type != N_ELEM || R.n[i].tag != T_LINK) continue;
        const char *rel = rh_attr(i, "rel"), *href = rh_attr(i, "href"), *media = rh_attr(i, "media");
        if (!rel || !href || !href[0]) continue;
        int ok = 0; for (int j = 0; rel[j]; j++) if (starts(rel + j, 10, "stylesheet")) ok = 1;
        for (int j = 0; rel[j]; j++) if (starts(rel + j, 9, "alternate")) ok = 0;
        if (!ok) continue;
        if (media) { int l = 0; while (media[l]) l++; if (!media_ok(media, l, g_vw)) continue; }
        resolve(href, urls[k++]);
    }
    return k;
}
