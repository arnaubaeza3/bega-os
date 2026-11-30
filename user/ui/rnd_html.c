// Bega OS — Bega Render: lector de HTML que construye el árbol DOM. Creado por Arnau.
//
// Sigue las reglas importantes del estándar HTML5: elementos vacíos, cierres implícitos
// (<p>, <li>, <td>, <option>...), texto crudo en <script>/<style>/<textarea>, entidades,
// y SVG con etiquetas que se cierran solas. Siempre hay <html>, <head> y <body>.
#include "rnd.h"
void *malloc(unsigned long n); void *realloc(void *p, unsigned long n); void free(void *p);

struct rnd R;

static const char *TAGS[T_COUNT] = { "", "html", "head", "body", "title", "meta", "link", "style", "script", "noscript", "template",
    "div", "span", "p", "a", "img", "br", "hr", "ul", "ol", "li", "dl", "dt", "dd", "table", "thead", "tbody",
    "tfoot", "tr", "td", "th", "caption", "colgroup", "col", "form", "input", "button", "select", "option", "optgroup",
    "textarea", "label", "h1", "h2", "h3", "h4", "h5", "h6", "pre", "code", "b", "strong", "i", "em", "svg",
    "iframe", "video", "audio", "source", "picture", "canvas", "nav", "header", "footer", "main", "section",
    "article", "aside", "figure", "figcaption", "blockquote", "center", "small", "sup", "sub", "wbr", "base",
    "path", "circle", "rect", "line", "polygon", "polyline", "ellipse", "g", "use", "object", "embed", "param",
    "details", "summary", "dialog", "fieldset", "legend", "u", "s", "del", "ins", "mark", "abbr", "time", "q",
    "kbd", "samp", "var", "cite", "dfn", "tt", "font", "big", "nobr", "area", "map", "track", "defs", "symbol",
    "clippath", "lineargradient", "stop", "mask", "text", "tspan", "foreignobject", "hgroup", "menu", "address" };

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }

static void *grow(void *p, int *cap, int need, int esz, int init) {
    if (need <= *cap) return p;
    int nc = *cap ? *cap * 2 : init; while (nc < need) nc *= 2;
    void *q = realloc(p, (unsigned long)nc * (unsigned long)esz);
    if (!q) return 0;
    *cap = nc; return q;
}
int rh_str(const char *s, int n) {
    void *q = grow(R.sp, &R.spcap, R.nsp + n + 1, 1, 1 << 18); if (!q) return 0;
    R.sp = q; int at = R.nsp;
    for (int i = 0; i < n; i++) R.sp[at + i] = s[i];
    R.sp[at + n] = 0; R.nsp += n + 1;
    return at;
}
int rh_tag_id(const char *name, int n) {
    for (int t = 1; t < T_COUNT; t++) {
        const char *k = TAGS[t]; int i = 0;
        while (i < n && k[i] && lower(name[i]) == k[i]) i++;
        if (i == n && !k[i]) return t;
    }
    return T_OTHER;
}
const char *rh_tagname(int node) { return R.sp + R.n[node].name; }
static int new_node(int type) {
    void *q = grow(R.n, &R.ncap, R.nn + 1, sizeof(struct rnode), 4096); if (!q) return -1;
    R.n = q; int id = R.nn++;
    struct rnode *n = &R.n[id];
    for (int i = 0; i < (int)sizeof *n; i++) ((u8 *)n)[i] = 0;
    n->type = (u8)type; n->parent = n->first = n->last = n->next = n->prev = -1;
    n->st = -1; n->link = -1; n->jsclick = -1; n->val = -1; n->img = -1; n->mn = n->mx = -1;
    return id;
}
static void append(int parent, int c) {
    struct rnode *p = &R.n[parent], *n = &R.n[c];
    n->parent = parent; n->prev = p->last; n->next = -1; n->idx_in_parent = p->nchild++;
    if (p->last >= 0) R.n[p->last].next = c; else p->first = c;
    p->last = c;
}
const char *rh_attr(int node, const char *name) {
    if (node < 0 || R.n[node].type != N_ELEM) return 0;
    struct rnode *n = &R.n[node];
    for (int i = 0; i < n->nattr; i++) {
        const char *a = R.sp + R.at[n->attr + i].name, *b = name;
        while (*a && *a == *b) { a++; b++; }
        if (!*a && !*b) return R.sp + R.at[n->attr + i].val;
    }
    return 0;
}

// ---- Entidades ----
static const struct { const char *n; int cp; } ENT[] = {
    {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",0xA0},{"copy",0xA9},{"reg",0xAE},{"trade",0x2122},
    {"hellip",0x2026},{"mdash",0x2014},{"ndash",0x2013},{"laquo",0xAB},{"raquo",0xBB},{"lsquo",0x2018},{"rsquo",0x2019},
    {"ldquo",0x201C},{"rdquo",0x201D},{"sbquo",0x201A},{"bdquo",0x201E},{"middot",0xB7},{"bull",0x2022},{"euro",0x20AC},
    {"pound",0xA3},{"yen",0xA5},{"cent",0xA2},{"deg",0xB0},{"times",0xD7},{"divide",0xF7},{"plusmn",0xB1},{"para",0xB6},
    {"sect",0xA7},{"iexcl",0xA1},{"iquest",0xBF},{"ordf",0xAA},{"ordm",0xBA},{"frac12",0xBD},{"frac14",0xBC},{"frac34",0xBE},
    {"aacute",0xE1},{"eacute",0xE9},{"iacute",0xED},{"oacute",0xF3},{"uacute",0xFA},{"ntilde",0xF1},{"uuml",0xFC},
    {"Aacute",0xC1},{"Eacute",0xC9},{"Iacute",0xCD},{"Oacute",0xD3},{"Uacute",0xDA},{"Ntilde",0xD1},{"Uuml",0xDC},
    {"agrave",0xE0},{"egrave",0xE8},{"igrave",0xEC},{"ograve",0xF2},{"ugrave",0xF9},{"Agrave",0xC0},{"Egrave",0xC8},
    {"Ograve",0xD2},{"ccedil",0xE7},{"Ccedil",0xC7},{"auml",0xE4},{"euml",0xEB},{"iuml",0xEF},{"ouml",0xF6},{"Auml",0xC4},
    {"Ouml",0xD6},{"szlig",0xDF},{"acirc",0xE2},{"ecirc",0xEA},{"icirc",0xEE},{"ocirc",0xF4},{"ucirc",0xFB},{"atilde",0xE3},
    {"otilde",0xF5},{"aring",0xE5},{"aelig",0xE6},{"oslash",0xF8},{"larr",0x2190},{"rarr",0x2192},{"uarr",0x2191},{"darr",0x2193},
    {"harr",0x2194},{"le",0x2264},{"ge",0x2265},{"ne",0x2260},{"minus",0x2212},{"infin",0x221E},{"check",0x2713},{"zwj",0x200D},
    {"zwnj",0x200C},{"shy",0xAD},{"ensp",0x2002},{"emsp",0x2003},{"thinsp",0x2009},{"prime",0x2032},{"dagger",0x2020},{"star",0x2606},
    {"hearts",0x2665},{"micro",0xB5},{"acute",0xB4},{"uml",0xA8},{"macr",0xAF},{"cedil",0xB8},{"sup2",0xB2},{"sup3",0xB3},{"sup1",0xB9},
    {"NewLine",'\n'},{"Tab",'\t'},{"colon",':'},{"comma",','},{"period",'.'},{"excl",'!'},{"quest",'?'},{"num",'#'},{"lpar",'('},
    {"rpar",')'},{"sol",'/'},{"semi",';'},{"equals",'='},{"lowbar",'_'},{"hyphen",0x2010},{"dash",0x2010},{0,0} };
static int put_utf8(char *o, int cp) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | (cp >> 6 & 63)); o[2] = (char)(0x80 | (cp & 63)); return 3; }
    o[0] = (char)(0xF0 | cp >> 18); o[1] = (char)(0x80 | (cp >> 12 & 63)); o[2] = (char)(0x80 | (cp >> 6 & 63)); o[3] = (char)(0x80 | (cp & 63)); return 4;
}
int rh_utf8(const char *s, int n, int *i) {             // siguiente carácter (acepta Latin-1 suelto)
    u8 c = (u8)s[*i];
    if (c < 0x80) { (*i)++; return c; }
    int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!k || *i + k >= n + 1) { (*i)++; return c; }
    int cp = c & (0x3F >> k);
    for (int j = 1; j <= k; j++) { u8 d = (u8)s[*i + j]; if ((d & 0xC0) != 0x80) { (*i)++; return c; } cp = cp << 6 | (d & 0x3F); }
    *i += k + 1; return cp;
}
static char *tbuf; static int tcap;
// Decodifica texto con entidades a UTF-8 (en tbuf); devuelve la longitud
static int decode(const char *s, int n, int utf) {
    void *q = grow(tbuf, &tcap, n * 4 + 8, 1, 4096); if (!q) return 0; tbuf = q;
    int o = 0;
    for (int i = 0; i < n; ) {
        if (s[i] == '&') {
            int j = i + 1, cp = -1;
            if (j < n && s[j] == '#') {
                j++; int hex = j < n && (s[j] == 'x' || s[j] == 'X'); if (hex) j++;
                int v = 0, d = 0;
                while (j < n && d < 8) { int c = s[j], dv = c >= '0' && c <= '9' ? c - '0' : hex && lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1; if (dv < 0) break; v = v * (hex ? 16 : 10) + dv; j++; d++; }
                if (d) cp = v ? v : 0xFFFD;
            } else {
                int e = j; while (e < n && e - j < 12 && ((s[e] >= 'a' && s[e] <= 'z') || (s[e] >= 'A' && s[e] <= 'Z') || (s[e] >= '0' && s[e] <= '9'))) e++;
                for (int k = 0; ENT[k].n && e > j; k++) {
                    int l = 0; while (ENT[k].n[l]) l++;
                    if (l == e - j) { int m = 1; for (int z = 0; z < l; z++) if (s[j + z] != ENT[k].n[z]) m = 0; if (m) { cp = ENT[k].cp; j = e; break; } }
                }
            }
            if (cp >= 0) { if (j < n && s[j] == ';') j++; if (cp > 0x10FFFF) cp = 0xFFFD; o += put_utf8(tbuf + o, cp); i = j; continue; }
            tbuf[o++] = '&'; i++; continue;
        }
        u8 c = (u8)s[i];
        if (c >= 0x80 && !utf) { o += put_utf8(tbuf + o, c); i++; continue; }
        if (c == '\r') { if (i + 1 < n && s[i + 1] == '\n') { i++; continue; } tbuf[o++] = '\n'; i++; continue; }
        if (c == 0) { i++; continue; }
        tbuf[o++] = (char)c; i++;
    }
    tbuf[o] = 0; return o;
}

// ---- Construcción del árbol ----
#define NSTK 512
static int stk[NSTK], nstk, head, in_svg, doc_utf;
static int cur(void) { return nstk ? stk[nstk - 1] : R.body; }
static int is_void(int t) { return t == T_BR || t == T_IMG || t == T_INPUT || t == T_META || t == T_LINK || t == T_HR || t == T_WBR ||
                                   t == T_SOURCE || t == T_COL || t == T_BASE || t == T_AREA || t == T_EMBED || t == T_PARAM || t == T_TRACK; }
static int closes_p(int t) { return t == T_P || t == T_DIV || t == T_UL || t == T_OL || t == T_DL || t == T_TABLE || (t >= T_H1 && t <= T_H6) ||
                                    t == T_PRE || t == T_BLOCKQUOTE || t == T_SECTION || t == T_ARTICLE || t == T_ASIDE || t == T_NAV ||
                                    t == T_HEADER || t == T_FOOTER || t == T_MAIN || t == T_FORM || t == T_FIGURE || t == T_HR ||
                                    t == T_FIELDSET || t == T_DETAILS || t == T_ADDRESS || t == T_MENU || t == T_CENTER || t == T_DIALOG || t == T_HGROUP; }
static int find_open(int t, int stop1, int stop2) {          // posición en la pila del último <t> abierto (-1)
    for (int i = nstk - 1; i >= 0; i--) {
        int g = R.n[stk[i]].tag;
        if (g == t) return i;
        if (g == stop1 || g == stop2) return -1;
    }
    return -1;
}
static void pop_to(int i) { if (i >= 0) nstk = i; }
static int is_head_tag(int t) { return t == T_TITLE || t == T_META || t == T_LINK || t == T_STYLE || t == T_BASE; }
static int body_started;
static int tagstr[T_COUNT];

static int add_elem(const char *name, int nl, const char *attrs, int al, int *selfclose) {
    int t = rh_tag_id(name, nl);
    int id = new_node(N_ELEM); if (id < 0) return -1;
    struct rnode *n = &R.n[id];
    n->tag = (u8)t;
    char lb[40]; int k = 0; for (int i = 0; i < nl && k < 39; i++) lb[k++] = (char)lower(name[i]);
    n->name = t ? 0 : rh_str(lb, k);
    if (t) { if (tagstr[t] < 0) { int l = 0; while (TAGS[t][l]) l++; tagstr[t] = rh_str(TAGS[t], l); } n->name = tagstr[t]; }
    // atributos
    n->attr = R.nat; n->nattr = 0;
    int i = 0;
    *selfclose = 0;
    while (i < al) {
        while (i < al && (is_sp(attrs[i]) || attrs[i] == '/')) { if (attrs[i] == '/' && i == al - 1) *selfclose = 1; i++; }
        if (i >= al) break;
        int a0 = i; while (i < al && !is_sp(attrs[i]) && attrs[i] != '=' && attrs[i] != '>' && !(attrs[i] == '/' && i == al - 1)) i++;
        int a1 = i;
        while (i < al && is_sp(attrs[i])) i++;
        int v0 = 0, v1 = 0, has = 0;
        if (i < al && attrs[i] == '=') {
            i++; while (i < al && is_sp(attrs[i])) i++;
            if (i < al && (attrs[i] == '"' || attrs[i] == '\'')) { char q = attrs[i++]; v0 = i; while (i < al && attrs[i] != q) i++; v1 = i; if (i < al) i++; }
            else { v0 = i; while (i < al && !is_sp(attrs[i])) i++; v1 = i; if (v1 > v0 && attrs[v1 - 1] == '/' && v1 == al) { v1--; *selfclose = 1; } }
            has = 1;
        }
        if (a1 <= a0) { i++; continue; }
        char an[48]; int z = 0; for (int q = a0; q < a1 && z < 47; q++) an[z++] = (char)lower(attrs[q]);
        void *g = grow(R.at, &R.atcap, R.nat + 1, sizeof(struct rattr), 8192); if (!g) break; R.at = g;
        R.at[R.nat].name = rh_str(an, z);
        if (has) { int dl = decode(attrs + v0, v1 - v0, doc_utf); R.at[R.nat].val = rh_str(tbuf, dl); }
        else R.at[R.nat].val = rh_str("", 0);
        R.nat++; n->nattr++;
    }
    return id;
}
static void merge_attrs(int dst, int src) {                 // <html>/<body> de la página sobre los implícitos
    if (R.n[src].nattr) { R.n[dst].attr = R.n[src].attr; R.n[dst].nattr = R.n[src].nattr; }
}
static void add_text(const char *s, int n, int raw) {
    int parent = cur();
    int dl = raw ? (n < 0 ? 0 : n) : decode(s, n, doc_utf);
    const char *src = raw ? s : tbuf;
    if (!body_started && !raw) {                             // texto antes de <body>: solo si no es espacio
        int ws = 1; for (int i = 0; i < dl; i++) if (!is_sp(src[i])) ws = 0;
        if (ws) return;
        body_started = 1; nstk = 0; stk[nstk++] = R.html; stk[nstk++] = R.body; parent = R.body;
    }
    int last = R.n[parent].last;
    if (last >= 0 && R.n[last].type == N_TEXT && R.n[last].text + R.n[last].tlen + 1 == R.nsp) {   // unir con el texto anterior
        R.nsp--;
        int at = rh_str(src, dl); (void)at;
        R.n[last].tlen += dl; return;
    }
    int id = new_node(N_TEXT); if (id < 0) return;
    R.n[id].text = rh_str(src, dl); R.n[id].tlen = dl;
    append(parent, id);
}
static int utf8_valid(const char *s, int n) {
    int bad = 0, multi = 0;
    for (int i = 0; i < n && i < 200000; i++) {
        u8 c = (u8)s[i]; if (c < 0x80) continue;
        int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
        if (k < 0 || i + k >= n) { bad++; continue; }
        int ok = 1; for (int j = 1; j <= k; j++) if (((u8)s[i + j] & 0xC0) != 0x80) ok = 0;
        if (ok) { multi++; i += k; } else bad++;
    }
    return bad * 4 <= multi + 1;
}

void rh_reset(void) { R.nn = 0; R.nat = 0; R.nsp = 0; R.ncs = 0; R.nd = 0; R.title[0] = 0; }

static int quirks;
int rh_parse(const char *h, int n) {
    rh_reset();
    rh_str("", 0);
    for (int z = 0; z < T_COUNT; z++) tagstr[z] = -1;
    doc_utf = utf8_valid(h, n);
    R.root = new_node(N_ELEM); R.n[R.root].name = rh_str("#document", 9);
    int sc;
    // Sin <!DOCTYPE> la página va en «modo quirks» (como en los navegadores): se marca para la hoja del sistema
    int dt = 0; for (int k = 0; k + 9 < n && k < 4096; k++) if (h[k] == '<' && h[k + 1] == '!' && (h[k + 2] | 32) == 'd' && (h[k + 3] | 32) == 'o' && (h[k + 4] | 32) == 'c') { dt = 1; break; }
    quirks = !dt;
    R.html = dt ? add_elem("html", 4, "", 0, &sc) : add_elem("html", 4, "data-bega-quirks", 16, &sc); append(R.root, R.html);
    head = add_elem("head", 4, "", 0, &sc); append(R.html, head);
    R.body = add_elem("body", 4, "", 0, &sc); append(R.html, R.body);
    nstk = 0; stk[nstk++] = R.html; stk[nstk++] = head;
    body_started = 0; in_svg = 0;
    int i = 0;
    while (i < n) {
        if (h[i] != '<') {
            int j = i; while (j < n && h[j] != '<') j++;
            add_text(h + i, j - i, 0); i = j; continue;
        }
        if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') {      // comentario
            int j = i + 4; while (j + 2 < n && !(h[j] == '-' && h[j + 1] == '-' && h[j + 2] == '>')) j++;
            i = j + 3; continue;
        }
        if (i + 1 < n && (h[i + 1] == '!' || h[i + 1] == '?')) {                         // <!DOCTYPE>, <?xml?>
            if (i + 8 < n && h[i + 2] == '[' && h[i + 3] == 'C') { int j = i + 9; while (j + 2 < n && !(h[j] == ']' && h[j + 1] == ']' && h[j + 2] == '>')) j++; add_text(h + i + 9, j - i - 9, 1); i = j + 3; continue; }
            while (i < n && h[i] != '>') i++;
            i++; continue;
        }
        int close = i + 1 < n && h[i + 1] == '/';
        int s = i + 1 + close;
        if (s >= n || !((h[s] >= 'a' && h[s] <= 'z') || (h[s] >= 'A' && h[s] <= 'Z'))) { add_text("<", 1, 0); i++; continue; }
        int e = s; while (e < n && !is_sp(h[e]) && h[e] != '>' && h[e] != '/') e++;
        int j = e; char q = 0;
        while (j < n && (q || h[j] != '>')) { if (q) { if (h[j] == q) q = 0; } else if ((h[j] == '"' || h[j] == '\'') && j > e && (h[j - 1] == '=' || is_sp(h[j - 1]))) q = h[j]; j++; }
        int t = rh_tag_id(h + s, e - s);
        if (close) {
            i = j + 1;
            if (t == T_SVG) in_svg = in_svg ? in_svg - 1 : 0;
            if (t == T_HEAD) { if (!body_started) { body_started = 1; nstk = 0; stk[nstk++] = R.html; stk[nstk++] = R.body; } continue; }
            if (t == T_BODY || t == T_HTML) continue;
            if (t == T_P && find_open(T_P, T_BUTTON, -1) < 0) continue;
            if (t == T_BR) { int sc2; int b = add_elem("br", 2, "", 0, &sc2); if (b >= 0) append(cur(), b); continue; }
            // buscar el elemento abierto con ese nombre
            for (int k = nstk - 1; k >= 1; k--) {
                int node = stk[k]; int same;
                if (t) same = R.n[node].tag == t;
                else { const char *nm = R.sp + R.n[node].name; int l = 0; same = 1; for (; l < e - s; l++) if (nm[l] != lower(h[s + l])) { same = 0; break; } if (same && nm[l]) same = 0; }
                if (same) { nstk = k; break; }
                if (R.n[node].tag == T_TABLE && t != T_TABLE) break;
            }
            continue;
        }
        // etiqueta de apertura
        if (t == T_HTML) {
            const char *ab = h + e; int al = j - e; static char qb[2048];
            if (quirks && al < (int)sizeof qb - 20) { for (int z = 0; z < al; z++) qb[z] = ab[z]; const char *q = " data-bega-quirks"; int ql = 0; while (q[ql]) { qb[al + ql] = q[ql]; ql++; } ab = qb; al += ql; }   // no perder la marca
            int x = add_elem(h + s, e - s, ab, al, &sc); if (x >= 0) { merge_attrs(R.html, x); R.nn--; } i = j + 1; continue; }
        if (t == T_HEAD) { i = j + 1; continue; }
        if (t == T_BODY) {
            int x = add_elem(h + s, e - s, h + e, j - e, &sc); if (x >= 0) { merge_attrs(R.body, x); R.nn--; }
            if (!body_started) { body_started = 1; nstk = 0; stk[nstk++] = R.html; stk[nstk++] = R.body; }
            i = j + 1; continue;
        }
        if (!body_started && !is_head_tag(t) && t != T_SCRIPT && t != T_NOSCRIPT && t != T_TEMPLATE) {
            body_started = 1; nstk = 0; stk[nstk++] = R.html; stk[nstk++] = R.body;
        }
        if (!in_svg) {                                        // cierres implícitos
            if (closes_p(t)) { int k = find_open(T_P, T_BUTTON, T_TD); if (k >= 0) pop_to(k); }
            if (t == T_LI) { int k = find_open(T_LI, T_UL, T_OL); if (k >= 0) pop_to(k); }
            if (t == T_DT || t == T_DD) { int k = find_open(T_DD, T_DL, -1); if (k < 0) k = find_open(T_DT, T_DL, -1); if (k >= 0) pop_to(k); }
            if (t == T_TR) { int k = find_open(T_TR, T_TABLE, -1); if (k >= 0) pop_to(k); }
            if (t == T_TD || t == T_TH) { int k = find_open(T_TD, T_TR, T_TABLE); if (k < 0) k = find_open(T_TH, T_TR, T_TABLE); if (k >= 0) pop_to(k); }
            if (t == T_THEAD || t == T_TBODY || t == T_TFOOT) { int k = find_open(T_TBODY, T_TABLE, -1); if (k < 0) k = find_open(T_THEAD, T_TABLE, -1); if (k >= 0) pop_to(k); }
            if (t == T_OPTION || t == T_OPTGROUP) { int k = find_open(T_OPTION, T_SELECT, -1); if (k >= 0) pop_to(k); }
            if (t == T_A) { int k = find_open(T_A, -1, -1); if (k >= 0) pop_to(k); }
            if (t >= T_H1 && t <= T_H6) { int top = R.n[cur()].tag; if (top >= T_H1 && top <= T_H6) nstk--; }
        }
        int id = add_elem(h + s, e - s, h + e, j - e, &sc);
        i = j + 1;
        if (id < 0) break;
        int parent = cur();
        if (!body_started && (is_head_tag(t) || t == T_SCRIPT || t == T_NOSCRIPT || t == T_TEMPLATE)) parent = head;
        append(parent, id);
        if (t == T_TITLE || t == T_STYLE || t == T_SCRIPT || t == T_TEXTAREA || t == T_NOSCRIPT || t == T_TEMPLATE || t == T_IFRAME || (t == T_OTHER && e - s == 3 && lower(h[s]) == 'x')) {
            // texto crudo hasta </etiqueta>
            int l = e - s, k = i;
            for (; k + l + 2 < n; k++) {
                if (h[k] == '<' && h[k + 1] == '/') { int m = 1; for (int z = 0; z < l; z++) if (lower(h[k + 2 + z]) != lower(h[s + z])) { m = 0; break; } if (m && (h[k + 2 + l] == '>' || is_sp(h[k + 2 + l]))) break; }
            }
            if (k + l + 2 >= n) k = n;
            int tid = new_node(N_TEXT);
            if (tid >= 0) {
                if (t == T_TITLE || t == T_TEXTAREA) { int dl = decode(h + i, k - i, doc_utf); R.n[tid].text = rh_str(tbuf, dl); R.n[tid].tlen = dl; }
                else { R.n[tid].text = rh_str(h + i, k - i); R.n[tid].tlen = k - i; }
                R.n[tid].flags = NF_RAW; append(id, tid);
                if (t == T_TITLE && !R.title[0]) { int z = 0; const char *tt = R.sp + R.n[tid].text; for (int q2 = 0; q2 < R.n[tid].tlen && z < 158; q2++) { char c = tt[q2]; if (c == '\n' || c == '\t') c = ' '; if (c == ' ' && (!z || R.title[z - 1] == ' ')) continue; R.title[z++] = c; } while (z && R.title[z - 1] == ' ') z--; R.title[z] = 0; }
            }
            while (k < n && h[k] != '>') k++;
            i = k + 1;
            continue;
        }
        if (t == T_SVG) in_svg++;
        if (is_void(t) || (sc && (in_svg || t == T_OTHER))) { if (t == T_SVG && in_svg) in_svg--; continue; }
        if (nstk < NSTK) stk[nstk++] = id;
    }
    R.nbase = R.nn;
    return R.root;
}
// Elementos ::before / ::after (los crea el CSS)
int rh_pseudo(int parent, int after, const char *txt, int len) {
    int e = new_node(N_ELEM); if (e < 0) return -1;
    struct rnode *n = &R.n[e];
    n->tag = T_SPAN; n->name = rh_str(after ? "::after" : "::before", after ? 7 : 8); n->flags = NF_PSEUDO;
    n->attr = 0; n->nattr = 0; n->link = R.n[parent].link;
    if (after) append(parent, e);
    else {
        struct rnode *p = &R.n[parent];
        n->parent = parent; n->prev = -1; n->next = p->first;
        if (p->first >= 0) R.n[p->first].prev = e; else p->last = e;
        p->first = e; p->nchild++;
    }
    if (len > 0) { int t = new_node(N_TEXT); if (t >= 0) { R.n[t].text = rh_str(txt, len); R.n[t].tlen = len; R.n[t].link = R.n[parent].link; append(e, t); } }
    return e;
}
void rh_unpseudo(void) {                   // quitar los ::before/::after de un cálculo anterior
    if (R.nn <= R.nbase) return;
    for (int i = 0; i < R.nbase; i++) {
        struct rnode *n = &R.n[i]; if (n->type != N_ELEM) continue;
        int prev = -1, c = n->first; n->first = -1; n->last = -1;
        while (c >= 0) {
            int nx = R.n[c].next;
            if (c < R.nbase) { R.n[c].prev = prev; R.n[c].next = -1; if (prev >= 0) R.n[prev].next = c; else n->first = c; n->last = c; prev = c; }
            c = nx;
        }
    }
    R.nn = R.nbase;
}

// Para dibujar un SVG externo (logo en <img src=…svg> o en un fondo CSS) se usa el mismo analizador
// con un árbol aparte: se guarda el de la página y luego se devuelve tal cual.
struct rh_saved { struct rnd r; int tagstr[T_COUNT]; int quirks, head, in_svg, doc_utf, nstk, body_started; };
static struct rh_saved rh_sv; static int rh_swapped;
void rh_swap_out(void) {
    if (rh_swapped) return;
    rh_sv.r = R; for (int i = 0; i < T_COUNT; i++) rh_sv.tagstr[i] = tagstr[i];
    rh_sv.quirks = quirks; rh_sv.head = head; rh_sv.in_svg = in_svg; rh_sv.doc_utf = doc_utf; rh_sv.nstk = nstk; rh_sv.body_started = body_started;
    char *z = (char *)&R; for (unsigned i = 0; i < sizeof R; i++) z[i] = 0;
    rh_swapped = 1;
}
void rh_swap_in(void) {
    if (!rh_swapped) return;
    free(R.n); free(R.at); free(R.sp); free(R.cs); free(R.d); free(R.fr);
    R = rh_sv.r; for (int i = 0; i < T_COUNT; i++) tagstr[i] = rh_sv.tagstr[i];
    quirks = rh_sv.quirks; head = rh_sv.head; in_svg = rh_sv.in_svg; doc_utf = rh_sv.doc_utf; nstk = rh_sv.nstk; body_started = rh_sv.body_started;
    rh_swapped = 0;
}
