// Bega OS — Visor: abre los archivos que no son texto ni fotos ni música.
//   · PDF: lee el archivo (objetos, flujos comprimidos, tipos de letra, imágenes JPEG y PNG) y pinta cada página.
//   · Word, PowerPoint, Excel (docx, pptx, xlsx) y LibreOffice (odt, odp, ods): saca el texto con su forma
//     (títulos, párrafos, una tarjeta por diapositiva, filas de la hoja).
//   · ZIP: lo que lleva dentro.  · RTF: el texto.  · Lo demás: qué es y cuánto ocupa.
// Y file_open_node(): el «abrir» de todo Bega, que manda cada archivo a la app que lo sabe abrir.
// Creado por Arnau.
#include "ui.h"
#include "fs.h"
#include "../ext/ext.h"

void *malloc(unsigned long n); void free(void *p); void *realloc(void *p, unsigned long n);
void *memcpy(void *d, const void *s, unsigned long n); void *memset(void *d, int c, unsigned long n);
double sqrt(double x);
void files_reveal(int node); void editor_open_node(int node);
void photos_open_node(int node); void music_open_node(int node);

typedef unsigned char uc;
#ifdef VIEWER_HOSTTEST
u64 host_now(void);
#define vnow host_now
#else
#define vnow bega_time
#endif
static int lowc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ends_with(const char *s, const char *e) { int a = ustrlen(s), b = ustrlen(e); if (a < b) return 0; for (int i = 0; i < b; i++) if (lowc(s[a - b + i]) != e[i]) return 0; return 1; }
static int mem_eq(const uc *a, const char *b, int n) { for (int i = 0; i < n; i++) if (a[i] != (uc)b[i]) return 0; return 1; }

// ======================================================================================
// Qué es cada archivo
// ======================================================================================
enum { FK_TEXT, FK_IMAGE, FK_AUDIO, FK_PDF, FK_DOCX, FK_PPTX, FK_XLSX, FK_ODT, FK_ODP, FK_ODS, FK_ZIP, FK_RTF, FK_OTHER, FK_DIR };
static int file_kind(const struct fnode *f) {
    if (!f) return FK_OTHER; if (f->dir) return FK_DIR;
    const uc *d = (const uc *)f->data; int n = f->size; const char *nm = f->name;
    if (n >= 5 && mem_eq(d, "%PDF-", 5)) return FK_PDF;
    if (ends_with(nm, ".pdf")) return FK_PDF;
    if (n >= 8 && ((d[0] == 0x89 && d[1] == 'P') || (d[0] == 0xFF && d[1] == 0xD8) || mem_eq(d, "GIF8", 4) || (d[0] == 'B' && d[1] == 'M'))) return FK_IMAGE;
    if (ends_with(nm, ".mp3") || (n >= 3 && mem_eq(d, "ID3", 3))) return FK_AUDIO;
    if (ends_with(nm, ".docx") || ends_with(nm, ".docm") || ends_with(nm, ".dotx")) return FK_DOCX;
    if (ends_with(nm, ".pptx") || ends_with(nm, ".ppsx") || ends_with(nm, ".pptm")) return FK_PPTX;
    if (ends_with(nm, ".xlsx") || ends_with(nm, ".xlsm")) return FK_XLSX;
    if (ends_with(nm, ".odt")) return FK_ODT; if (ends_with(nm, ".odp")) return FK_ODP; if (ends_with(nm, ".ods")) return FK_ODS;
    if (ends_with(nm, ".rtf") || (n >= 5 && mem_eq(d, "{\\rtf", 5))) return FK_RTF;
    if (n >= 4 && mem_eq(d, "PK\x03\x04", 4)) return FK_ZIP;
    // ¿texto? (UTF-8 sin bytes de control raros en el principio)
    int bad = 0, lim = n < 4096 ? n : 4096;
    for (int i = 0; i < lim; i++) { uc c = d[i]; if (c == 0 || (c < 9) || (c > 13 && c < 32 && c != 27)) bad++; }
    if (n < 2000000 && bad * 50 <= lim) return FK_TEXT;
    return FK_OTHER;
}
int viewer_auto(int node) { int k = file_kind(fs_node(node)); return (k >= FK_PDF && k <= FK_ODS) || k == FK_RTF; }   // lo que se abre solo al descargarlo
int viewer_handles(int node) { int k = file_kind(fs_node(node)); return k >= FK_PDF && k <= FK_OTHER; }

// ======================================================================================
// Memoria del documento abierto (se libera entera al cerrarlo)
// ======================================================================================
struct blk { struct blk *next; int used, cap; };
static struct blk *arena;
static void *aalloc(int n) {
    n = (n + 15) & ~15;
    if (!arena || arena->used + n > arena->cap) {
        int cap = n > 1 << 20 ? n : 1 << 20;
        struct blk *b = malloc(sizeof(struct blk) + (unsigned long)cap); if (!b) return 0;
        b->next = arena; b->used = 0; b->cap = cap; arena = b;
    }
    void *p = (char *)(arena + 1) + arena->used; arena->used += n; memset(p, 0, (unsigned long)n); return p;
}
static void *owned[4096]; static int nowned;           // memoria de stb (flujos descomprimidos)
static void own(void *p) { if (p && nowned < 4096) owned[nowned++] = p; }
static void arena_free(void) {
    while (arena) { struct blk *b = arena->next; free(arena); arena = b; }
    for (int i = 0; i < nowned; i++) bimg_free(owned[i]); nowned = 0;
}

// ======================================================================================
// PDF: valores
// ======================================================================================
enum { V_NULL, V_BOOL, V_NUM, V_STR, V_NAME, V_ARR, V_DICT, V_REF, V_OP };
struct pv { uc t; int n; double num; const uc *s; int sl; struct pv **a; const uc *st; int stl; };   // a: elementos (dict: clave, valor, ...); st: flujo
struct pobj { const uc *p; const uc *end; struct pv *v; uc busy; };
static struct pobj *OB; static int nob;
static const uc *PB_, *PE_;                              // el archivo entero

static int is_ws(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0; }
static int is_dl(int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
static void skipws(const uc **p, const uc *e) {
    while (*p < e) { if (is_ws(**p)) (*p)++; else if (**p == '%') { while (*p < e && **p != '\n' && **p != '\r') (*p)++; } else break; }
}
static struct pv *mkv(int t) { struct pv *v = aalloc(sizeof *v); if (v) v->t = (uc)t; return v; }
static struct pv NULLV;
static int hexd(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static struct pv *parse_val(const uc **pp, const uc *e, int depth);
static struct pv *parse_list(const uc **pp, const uc *e, int close, int depth, int t) {
    struct pv *tmp[4096]; int n = 0;
    while (1) {
        skipws(pp, e); if (*pp >= e) break;
        if (**pp == close) { (*pp)++; if (close == '>') { if (*pp < e && **pp == '>') (*pp)++; } break; }
        struct pv *v = parse_val(pp, e, depth + 1); if (!v) break;
        if (v->t == V_OP) { if (v->sl == 1 && v->s[0] == 'R' && n >= 2 && tmp[n - 1]->t == V_NUM && tmp[n - 2]->t == V_NUM) { struct pv *r = mkv(V_REF); if (!r) break; r->n = (int)tmp[n - 2]->num; n -= 2; v = r; } else continue; }
        if (n < 4096) tmp[n++] = v;
    }
    struct pv *L = mkv(t); if (!L) return &NULLV;
    L->n = n; L->a = aalloc(n * (int)sizeof(struct pv *) + 8); if (L->a) for (int i = 0; i < n; i++) L->a[i] = tmp[i]; else L->n = 0;
    return L;
}
static struct pv *parse_val(const uc **pp, const uc *e, int depth) {
    skipws(pp, e); const uc *p = *pp; if (p >= e || depth > 60) return 0;
    if (*p == '/') {                                       // nombre
        p++; char buf[256]; int l = 0;
        while (p < e && !is_ws(*p) && !is_dl(*p)) { int c = *p++; if (c == '#' && p + 1 < e && hexd(p[0]) >= 0 && hexd(p[1]) >= 0) { c = hexd(p[0]) * 16 + hexd(p[1]); p += 2; } if (l < 255) buf[l++] = (char)c; }
        struct pv *v = mkv(V_NAME); if (!v) return 0; uc *s = aalloc(l + 1); if (s) memcpy(s, buf, (unsigned long)l); v->s = s; v->sl = l; *pp = p; return v;
    }
    if (*p == '(') {                                       // texto (con escapes y paréntesis anidados)
        p++; int cap = 256, l = 0, d = 1; uc *s = malloc((unsigned long)cap); if (!s) return 0;
        while (p < e) {
            int c = *p++;
            if (c == '\\' && p < e) {
                c = *p++;
                if (c == 'n') c = '\n'; else if (c == 'r') c = '\r'; else if (c == 't') c = '\t'; else if (c == 'b') c = 8; else if (c == 'f') c = 12;
                else if (c >= '0' && c <= '7') { int v = c - '0'; for (int k = 0; k < 2 && p < e && *p >= '0' && *p <= '7'; k++) v = v * 8 + *p++ - '0'; c = v & 255; }
                else if (c == '\r') { if (p < e && *p == '\n') p++; continue; } else if (c == '\n') continue;
            } else if (c == '(') d++; else if (c == ')') { if (--d == 0) break; }
            if (l + 1 >= cap) { cap *= 2; uc *q = realloc(s, (unsigned long)cap); if (!q) break; s = q; }
            s[l++] = (uc)c;
        }
        struct pv *v = mkv(V_STR); uc *c2 = aalloc(l + 1); if (v && c2) { memcpy(c2, s, (unsigned long)l); v->s = c2; v->sl = l; } free(s); *pp = p; return v;
    }
    if (*p == '<' && p + 1 < e && p[1] == '<') { p += 2; *pp = p; struct pv *d = parse_list(pp, e, '>', depth, V_DICT);
        // ¿flujo?
        const uc *q = *pp; skipws(&q, e);
        if (q + 6 <= e && mem_eq(q, "stream", 6)) { q += 6; if (q < e && *q == '\r') q++; if (q < e && *q == '\n') q++; d->st = q; d->stl = -1; *pp = q; }
        return d; }
    if (*p == '<') {                                       // texto en hexadecimal
        p++; int l = 0, hi = -1; const uc *q = p; while (q < e && *q != '>') q++;
        uc *s = aalloc((int)(q - p) / 2 + 2); if (!s) return 0;
        for (; p < q; p++) { int h = hexd(*p); if (h < 0) continue; if (hi < 0) hi = h; else { s[l++] = (uc)(hi * 16 + h); hi = -1; } }
        if (hi >= 0) s[l++] = (uc)(hi * 16);
        *pp = q < e ? q + 1 : q; struct pv *v = mkv(V_STR); if (v) { v->s = s; v->sl = l; } return v;
    }
    if (*p == '[') { p++; *pp = p; return parse_list(pp, e, ']', depth, V_ARR); }
    if (*p == ']' || *p == '>' || *p == ')' || *p == '{' || *p == '}') { *pp = p + 1; struct pv *v = mkv(V_OP); if (v) { v->s = p; v->sl = 1; } return v; }
    if ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.') {
        int neg = 0; if (*p == '-' || *p == '+') { neg = *p == '-'; p++; while (p < e && *p == '-') p++; }
        double v = 0, f = 0.1; int dot = 0;
        while (p < e && ((*p >= '0' && *p <= '9') || *p == '.')) { if (*p == '.') dot = 1; else if (!dot) v = v * 10 + (*p - '0'); else { v += (*p - '0') * f; f *= 0.1; } p++; }
        struct pv *r = mkv(V_NUM); if (r) r->num = neg ? -v : v; *pp = p; return r;
    }
    // palabra: true, false, null, R, operadores del contenido
    const uc *s0 = p; while (p < e && !is_ws(*p) && !is_dl(*p)) p++;
    if (p == s0) { *pp = p + 1; return mkv(V_NULL); }
    int l = (int)(p - s0); *pp = p;
    if (l == 4 && mem_eq(s0, "true", 4)) { struct pv *v = mkv(V_BOOL); if (v) v->n = 1; return v; }
    if (l == 5 && mem_eq(s0, "false", 5)) return mkv(V_BOOL);
    if (l == 4 && mem_eq(s0, "null", 4)) return mkv(V_NULL);
    struct pv *v = mkv(V_OP); if (v) { v->s = s0; v->sl = l; } return v;
}
static int name_is(const struct pv *v, const char *n) { if (!v || v->t != V_NAME) return 0; int l = ustrlen(n); return v->sl == l && mem_eq(v->s, n, l); }
static struct pv *obj_get(int num);
static struct pv *R_(struct pv *v) { int k = 0; while (v && v->t == V_REF && k++ < 16) v = obj_get(v->n); return v ? v : &NULLV; }
static struct pv *dget(struct pv *d, const char *key) {
    d = R_(d); if (d->t != V_DICT) return &NULLV; int l = ustrlen(key);
    for (int i = 0; i + 1 < d->n; i += 2) if (d->a[i]->t == V_NAME && d->a[i]->sl == l && mem_eq(d->a[i]->s, key, l)) return R_(d->a[i + 1]);
    return &NULLV;
}
static double numv(struct pv *v, double def) { v = R_(v); return v->t == V_NUM ? v->num : def; }
static struct pv *aget(struct pv *a, int i) { a = R_(a); return a->t == V_ARR && i >= 0 && i < a->n ? R_(a->a[i]) : &NULLV; }
static struct pv *obj_get(int num) {
    if (num <= 0 || num >= nob || !OB[num].p) return &NULLV;
    struct pobj *o = &OB[num]; if (o->v) return o->v; if (o->busy) return &NULLV;
    o->busy = 1; const uc *p = o->p; struct pv *v = parse_val(&p, o->end, 0); o->busy = 0;
    o->v = v ? v : &NULLV; return o->v;
}

// Datos de un flujo, descomprimidos (FlateDecode). raw=1: tal cual (JPEG)
static const uc *stream_data(struct pv *d, int *len, int raw) {
    d = R_(d); if (d->t != V_DICT || !d->st) { *len = 0; return 0; }
    const uc *s = d->st; int L = (int)numv(dget(d, "Length"), -1);
    if (L < 0 || s + L > PE_) {                            // longitud mala: hasta «endstream»
        const uc *q = s; while (q + 9 <= PE_ && !mem_eq(q, "endstream", 9)) q++; L = (int)(q - s);
    }
    struct pv *f = dget(d, "Filter"); if (f->t == V_ARR && f->n == 1) f = aget(f, 0);
    if (raw || f->t == V_NULL) { *len = L; return s; }
    if (name_is(f, "FlateDecode") || name_is(f, "Fl")) {
        int ol = 0; uc *o = bz_inflate(s, L, &ol, 1);
        if (!o) o = bz_inflate(s, L, &ol, 0);
        if (!o) { *len = 0; return 0; }
        own(o);
        struct pv *dp = dget(d, "DecodeParms"); if (dp->t == V_ARR) dp = aget(dp, 0);
        int pred = (int)numv(dget(dp, "Predictor"), 1);
        if (pred >= 10) {                                     // filtros PNG por fila
            int cols = (int)numv(dget(dp, "Columns"), 1), col = (int)numv(dget(dp, "Colors"), 1), bpc = (int)numv(dget(dp, "BitsPerComponent"), 8);
            int bpp = (col * bpc + 7) / 8, rl = (cols * col * bpc + 7) / 8; if (rl <= 0) { *len = 0; return 0; }
            int rows = ol / (rl + 1); uc *out = aalloc(rows * rl + 1); if (!out) { *len = 0; return 0; }
            for (int r = 0; r < rows; r++) {
                int ft = o[r * (rl + 1)]; const uc *in = o + r * (rl + 1) + 1; uc *cur = out + r * rl, *prv = r ? out + (r - 1) * rl : 0;
                for (int i = 0; i < rl; i++) {
                    int a = i >= bpp ? cur[i - bpp] : 0, b = prv ? prv[i] : 0, c = (prv && i >= bpp) ? prv[i - bpp] : 0, x = in[i];
                    if (ft == 1) x += a; else if (ft == 2) x += b; else if (ft == 3) x += (a + b) / 2;
                    else if (ft == 4) { int pp = a + b - c, pa = pp > a ? pp - a : a - pp, pb = pp > b ? pp - b : b - pp, pc = pp > c ? pp - c : c - pp; x += (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c; }
                    cur[i] = (uc)x;
                }
            }
            *len = rows * rl; return out;
        }
        *len = ol; return o;
    }
    *len = 0; return 0;                                    // otros filtros (LZW, ASCII85...): no
}

// Índice de objetos: se buscan todos los «N G obj» (así da igual si la tabla xref está rota) y los de dentro de
// los «ObjStm» (PDF 1.5+, lo que hacen Word y PowerPoint al guardar como PDF)
static int pdf_index(const uc *d, int n) {
    PB_ = d; PE_ = d + n; nob = 0;
    int maxn = 0;
    for (int i = 4; i + 3 < n; i++) if (d[i] == 'o' && d[i + 1] == 'b' && d[i + 2] == 'j' && is_ws(d[i - 1])) {
        int j = i - 1; while (j > 0 && is_ws(d[j])) j--; int g0 = j; while (j > 0 && d[j] >= '0' && d[j] <= '9') j--; if (j == g0) continue;
        while (j > 0 && is_ws(d[j])) j--; int n1 = j; while (j >= 0 && d[j] >= '0' && d[j] <= '9') j--; if (j == n1) continue;
        int num = 0; for (int k = j + 1; k <= n1; k++) num = num * 10 + d[k] - '0'; if (num > maxn && num < 2000000) maxn = num;
    }
    nob = maxn + 1; OB = aalloc(nob * (int)sizeof(struct pobj)); if (!OB) { nob = 0; return -1; }
    for (int i = 4; i + 3 < n; i++) if (d[i] == 'o' && d[i + 1] == 'b' && d[i + 2] == 'j' && is_ws(d[i - 1])) {
        int j = i - 1; while (j > 0 && is_ws(d[j])) j--; int g0 = j; while (j > 0 && d[j] >= '0' && d[j] <= '9') j--; if (j == g0) continue;
        while (j > 0 && is_ws(d[j])) j--; int n1 = j; while (j >= 0 && d[j] >= '0' && d[j] <= '9') j--; if (j == n1) continue;
        int num = 0; for (int k = j + 1; k <= n1; k++) num = num * 10 + d[k] - '0';
        if (num > 0 && num < nob) { OB[num].p = d + i + 3; OB[num].end = d + n; OB[num].v = 0; }   // el último gana (actualizaciones)
    }
    // objetos comprimidos dentro de ObjStm
    for (int num = 1; num < nob; num++) {
        if (!OB[num].p) continue; struct pv *v = obj_get(num);
        if (v->t != V_DICT || !name_is(dget(v, "Type"), "ObjStm")) continue;
        int L; const uc *s = stream_data(v, &L, 0); if (!s) continue;
        int N = (int)numv(dget(v, "N"), 0), first = (int)numv(dget(v, "First"), 0);
        const uc *p = s, *e = s + L;
        for (int k = 0; k < N && k < 100000; k++) {
            struct pv *a = parse_val(&p, e, 0), *b = parse_val(&p, e, 0);
            if (!a || !b || a->t != V_NUM || b->t != V_NUM) break;
            int on = (int)a->num, off = (int)b->num;
            if (on > 0 && on < nob && !OB[on].p && first + off < L) { OB[on].p = s + first + off; OB[on].end = e; OB[on].v = 0; }
        }
    }
    return 0;
}

// ======================================================================================
// PDF: páginas
// ======================================================================================
#define MAXPG 2000
struct page { struct pv *dict, *res; float x0, y0, x1, y1; int rot; };
static struct page *PG; static int npg;
static void collect_pages(struct pv *node, struct pv *res, struct pv *mb, int rot, int depth) {
    node = R_(node); if (node->t != V_DICT || depth > 40 || npg >= MAXPG) return;
    struct pv *r = dget(node, "Resources"); if (r->t == V_DICT) res = r;
    struct pv *m = dget(node, "MediaBox"); if (m->t == V_ARR && m->n >= 4) mb = m;
    struct pv *ro = dget(node, "Rotate"); if (ro->t == V_NUM) rot = (int)ro->num;
    struct pv *kids = dget(node, "Kids");
    if (kids->t == V_ARR) { for (int i = 0; i < kids->n; i++) collect_pages(kids->a[i], res, mb, rot, depth + 1); return; }
    struct page *p = &PG[npg++]; p->dict = node; p->res = res; p->rot = ((rot % 360) + 360) % 360;
    if (mb && mb->t == V_ARR && mb->n >= 4) { p->x0 = (float)numv(mb->a[0], 0); p->y0 = (float)numv(mb->a[1], 0); p->x1 = (float)numv(mb->a[2], 612); p->y1 = (float)numv(mb->a[3], 792); }
    else { p->x0 = 0; p->y0 = 0; p->x1 = 612; p->y1 = 792; }
    struct pv *cb = dget(node, "CropBox"); if (cb->t == V_ARR && cb->n >= 4) { float a = (float)numv(cb->a[0], p->x0), b = (float)numv(cb->a[1], p->y0), c = (float)numv(cb->a[2], p->x1), d = (float)numv(cb->a[3], p->y1); if (c > a + 10 && d > b + 10) { p->x0 = a; p->y0 = b; p->x1 = c; p->y1 = d; } }
    if (p->x1 < p->x0) { float t = p->x0; p->x0 = p->x1; p->x1 = t; } if (p->y1 < p->y0) { float t = p->y0; p->y0 = p->y1; p->y1 = t; }
    if (p->x1 - p->x0 < 10) p->x1 = p->x0 + 612; if (p->y1 - p->y0 < 10) p->y1 = p->y0 + 792;
}
static int pdf_open(const uc *d, int n) {
    if (pdf_index(d, n)) return -1;
    struct pv *cat = 0;
    for (int i = nob - 1; i > 0 && !cat; i--) if (OB[i].p) { struct pv *v = obj_get(i); if (v->t == V_DICT && name_is(dget(v, "Type"), "Catalog")) cat = v; }
    PG = aalloc(MAXPG * (int)sizeof(struct page)); npg = 0; if (!PG) return -1;
    if (cat) collect_pages(dget(cat, "Pages"), 0, 0, 0, 0);
    if (!npg) for (int i = 1; i < nob && npg < MAXPG; i++) if (OB[i].p) {          // sin catálogo: las páginas que haya
        struct pv *v = obj_get(i); if (v->t == V_DICT && name_is(dget(v, "Type"), "Page")) collect_pages(v, 0, 0, 0, 0); }
    return npg ? 0 : -1;
}

// ---------------- Pintar ----------------
struct cv { u32 *px; int w, h; };                      // la página en píxeles (RGB)
static void blendpx(struct cv *c, int x, int y, u32 col, int a) {
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || a <= 0) return;
    u32 *p = &c->px[(long)y * c->w + x]; if (a >= 255) { *p = col; return; }
    u32 d = *p; int r = ((d >> 16 & 255) * (255 - a) + (col >> 16 & 255) * a) / 255, g = ((d >> 8 & 255) * (255 - a) + (col >> 8 & 255) * a) / 255, b = ((d & 255) * (255 - a) + (col & 255) * a) / 255;
    *p = (u32)(r << 16 | g << 8 | b);
}
// Relleno de polígonos (varios contornos) con 4 submuestras por píxel en vertical
#define MAXPT 20000
static float PX_[MAXPT], PY_[MAXPT]; static int npt, cstart[512], ncont;
static void fill_poly(struct cv *c, u32 col, int evenodd, int alpha) {
    if (npt < 3) return;
    float miny = 1e9f, maxy = -1e9f; for (int i = 0; i < npt; i++) { if (PY_[i] < miny) miny = PY_[i]; if (PY_[i] > maxy) maxy = PY_[i]; }
    int y0 = (int)miny; if (y0 < 0) y0 = 0; int y1 = (int)maxy + 1; if (y1 > c->h) y1 = c->h;
    static unsigned short cov[8192]; int W = c->w < 8192 ? c->w : 8192;
    static float xs[4096]; static int dirs[4096];
    for (int y = y0; y < y1; y++) {
        int minx = W, maxx = -1;
        for (int sub = 0; sub < 4; sub++) {
            float sy = (float)y + 0.125f + sub * 0.25f; int nx = 0;
            for (int ci = 0; ci < ncont; ci++) {
                int a0 = cstart[ci], a1 = ci + 1 < ncont ? cstart[ci + 1] : npt;
                for (int i = a0; i < a1; i++) {
                    int j = i + 1 < a1 ? i + 1 : a0; float ya = PY_[i], yb = PY_[j];
                    if ((ya <= sy && yb > sy) || (yb <= sy && ya > sy)) { if (nx < 4096) { xs[nx] = PX_[i] + (sy - ya) * (PX_[j] - PX_[i]) / (yb - ya); dirs[nx] = yb > ya ? 1 : -1; nx++; } }
                }
            }
            for (int i = 1; i < nx; i++) { float t = xs[i]; int dd = dirs[i], j = i - 1; while (j >= 0 && xs[j] > t) { xs[j + 1] = xs[j]; dirs[j + 1] = dirs[j]; j--; } xs[j + 1] = t; dirs[j + 1] = dd; }
            int wind = 0;
            for (int i = 0; i + 1 < nx + 1 && i < nx; i++) {
                wind += evenodd ? 1 : dirs[i];
                int inside = evenodd ? (wind & 1) : wind != 0;
                if (!inside || i + 1 >= nx) continue;
                float xa = xs[i], xb = xs[i + 1]; if (xb - xa < 0.0001f) continue;
                int ia = (int)(xa + 0.5f), ib = (int)(xb + 0.5f); if (ia < 0) ia = 0; if (ib > W) ib = W;
                for (int x = ia; x < ib; x++) cov[x] += 64;
                if (ia < minx) minx = ia; if (ib - 1 > maxx) maxx = ib - 1;
            }
        }
        for (int x = minx; x <= maxx; x++) { if (cov[x]) { int a = cov[x] > 255 ? 255 : cov[x]; blendpx(c, x, y, col, a * alpha / 255); cov[x] = 0; } }
    }
}
// Estado de dibujo
struct pfont {                                         // un tipo de letra del PDF
    struct pv *d; int two, first, nw, face; float *w; float dw; int *um_c; int *um_u; int num;   // um: código -> unicode (ordenado)
    u32 enc[256];                                      // fuentes simples: código -> unicode
    int *cw_c; float *cw_w; int ncw;                   // CID: anchos sueltos
};
struct gs { float m[6]; u32 fc, sc; float lw, fa, sa; struct pfont *f; float fs, tc, tw, th, tl, rise; };
#define MAXF 64
static struct pfont *FC[MAXF]; static struct pv *FCK[MAXF]; static int nfc;
static void mmul(const float *a, const float *b, float *o) {       // o = a × b
    float r[6] = { a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3], a[4] * b[0] + a[5] * b[2] + b[4], a[4] * b[1] + a[5] * b[3] + b[5] };
    for (int i = 0; i < 6; i++) o[i] = r[i];
}
static void tpt(const float *m, float x, float y, float *ox, float *oy) { *ox = x * m[0] + y * m[2] + m[4]; *oy = x * m[1] + y * m[3] + m[5]; }

// Nombres de glifos más comunes -> unicode
static const struct { const char *n; u16 u; } GN[] = {
    {"space",32},{"exclam",33},{"quotedbl",34},{"numbersign",35},{"dollar",36},{"percent",37},{"ampersand",38},{"quotesingle",39},{"quoteright",0x2019},{"parenleft",40},{"parenright",41},
    {"asterisk",42},{"plus",43},{"comma",44},{"hyphen",45},{"minus",0x2212},{"period",46},{"slash",47},{"zero",48},{"one",49},{"two",50},{"three",51},{"four",52},{"five",53},{"six",54},
    {"seven",55},{"eight",56},{"nine",57},{"colon",58},{"semicolon",59},{"less",60},{"equal",61},{"greater",62},{"question",63},{"at",64},{"bracketleft",91},{"backslash",92},
    {"bracketright",93},{"asciicircum",94},{"underscore",95},{"grave",96},{"quoteleft",0x2018},{"braceleft",123},{"bar",124},{"braceright",125},{"asciitilde",126},{"bullet",0x2022},
    {"endash",0x2013},{"emdash",0x2014},{"quotedblleft",0x201C},{"quotedblright",0x201D},{"quotesinglbase",0x201A},{"quotedblbase",0x201E},{"ellipsis",0x2026},{"Euro",0x20AC},
    {"exclamdown",0xA1},{"questiondown",0xBF},{"guillemotleft",0xAB},{"guillemotright",0xBB},{"degree",0xB0},{"copyright",0xA9},{"registered",0xAE},{"trademark",0x2122},
    {"periodcentered",0xB7},{"middot",0xB7},{"section",0xA7},{"paragraph",0xB6},{"dagger",0x2020},{"daggerdbl",0x2021},{"fi",0xFB01},{"fl",0xFB02},{"ordfeminine",0xAA},{"ordmasculine",0xBA},
    {"aacute",0xE1},{"eacute",0xE9},{"iacute",0xED},{"oacute",0xF3},{"uacute",0xFA},{"Aacute",0xC1},{"Eacute",0xC9},{"Iacute",0xCD},{"Oacute",0xD3},{"Uacute",0xDA},
    {"agrave",0xE0},{"egrave",0xE8},{"igrave",0xEC},{"ograve",0xF2},{"ugrave",0xF9},{"Agrave",0xC0},{"Egrave",0xC8},{"Ograve",0xD2},{"ntilde",0xF1},{"Ntilde",0xD1},
    {"ccedilla",0xE7},{"Ccedilla",0xC7},{"udieresis",0xFC},{"Udieresis",0xDC},{"idieresis",0xEF},{"Idieresis",0xCF},{"adieresis",0xE4},{"odieresis",0xF6},{"edieresis",0xEB},
    {"acircumflex",0xE2},{"ecircumflex",0xEA},{"ocircumflex",0xF4},{"atilde",0xE3},{"otilde",0xF5},{"multiply",0xD7},{"divide",0xF7},{"plusminus",0xB1},{"germandbls",0xDF},
    {"dotlessi",0x131},{"nbspace",0xA0},{"uni00A0",0xA0},
};
static int glyph_uni(const uc *s, int l) {
    if (l == 1) return s[0];
    if (l == 7 && mem_eq(s, "uni", 3)) { int v = 0; for (int i = 3; i < 7; i++) { int h = hexd(s[i]); if (h < 0) return 0; v = v * 16 + h; } return v; }
    for (unsigned i = 0; i < sizeof GN / sizeof GN[0]; i++) { int gl = ustrlen(GN[i].n); if (gl == l && mem_eq(s, GN[i].n, l)) return GN[i].u; }
    if (l >= 2 && (s[0] == 'g' || s[0] == 'G')) return 0;
    return 0;
}
static const u16 WIN128[32] = { 0x20AC,0,0x201A,0x192,0x201E,0x2026,0x2020,0x2021,0x2C6,0x2030,0x160,0x2039,0x152,0,0x17D,0, 0,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x2DC,0x2122,0x161,0x203A,0x153,0,0x17E,0x178 };
// El texto UTF-16 de un ToUnicode -> un código: uno solo, o 2-3 letras juntas (ligaduras «fi», «ti», «ffi»...)
#define UNI2 0x400000
#define UNI3 0x800000
static int uni_of(const uc *s, int l) {
    int u[3], n = 0;
    for (int i = 0; i + 1 < l && n < 3; i += 2) { int c = s[i] << 8 | s[i + 1];
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < l) { c = 0x10000 + ((c - 0xD800) << 10) + ((s[i + 2] << 8 | s[i + 3]) - 0xDC00); i += 2; }
        u[n++] = c; }
    if (l == 1) return s[0];
    if (n == 2 && u[0] < 0x800 && u[1] < 0x800) return UNI2 | u[0] << 11 | u[1];
    if (n == 3 && u[0] < 128 && u[1] < 128 && u[2] < 128) return UNI3 | u[0] << 14 | u[1] << 7 | u[2];
    return n ? u[0] : 0;
}
// CMap ToUnicode (bfchar / bfrange)
static void read_tounicode(struct pfont *F, struct pv *st) {
    int L; const uc *s = stream_data(st, &L, 0); if (!s) return;
    int cap = 1024, n = 0; int *cc = malloc(cap * 4), *uu = malloc(cap * 4); if (!cc || !uu) { free(cc); free(uu); return; }
    const uc *p = s, *e = s + L; int mode = 0;
    #define ADD(c_, u_) do { if (n >= cap) { cap *= 2; int *a_ = realloc(cc, (unsigned long)cap * 4), *b_ = realloc(uu, (unsigned long)cap * 4); if (!a_ || !b_) break; cc = a_; uu = b_; } cc[n] = (c_); uu[n] = (u_); n++; } while (0)
    while (p < e) {
        struct pv *v = parse_val(&p, e, 0); if (!v) break;
        if (v->t == V_OP) { if (v->sl == 11 && mem_eq(v->s, "beginbfchar", 11)) mode = 1; else if (v->sl == 12 && mem_eq(v->s, "beginbfrange", 12)) mode = 2; else if (v->sl >= 9 && mem_eq(v->s, "endbf", 5)) mode = 0; continue; }
        if (mode == 1 && v->t == V_STR) {
            struct pv *u = parse_val(&p, e, 0); if (!u || u->t != V_STR) continue;
            int c = 0; for (int i = 0; i < v->sl; i++) c = c << 8 | v->s[i];
            ADD(c, uni_of(u->s, u->sl));
        } else if (mode == 2 && v->t == V_STR) {
            struct pv *hi = parse_val(&p, e, 0), *u = parse_val(&p, e, 0); if (!hi || !u || hi->t != V_STR) continue;
            int a = 0, b = 0; for (int i = 0; i < v->sl; i++) a = a << 8 | v->s[i]; for (int i = 0; i < hi->sl; i++) b = b << 8 | hi->s[i];
            if (b - a > 65535 || b < a) continue;
            if (u->t == V_STR) { int base = uni_of(u->s, u->sl); if (base & (UNI2 | UNI3)) base = u->sl >= 2 ? (u->s[0] << 8 | u->s[1]) : base; for (int c = a; c <= b; c++) ADD(c, base + (c - a)); }
            else if (u->t == V_ARR) { for (int c = a; c <= b && c - a < u->n; c++) { struct pv *x = u->a[c - a]; ADD(c, x->t == V_STR ? uni_of(x->s, x->sl) : 0); } }
        }
    }
    #undef ADD
    for (int i = 1; i < n; i++) { int c = cc[i], u = uu[i], j = i - 1; while (j >= 0 && cc[j] > c) { cc[j + 1] = cc[j]; uu[j + 1] = uu[j]; j--; } cc[j + 1] = c; uu[j + 1] = u; }
    F->um_c = aalloc(n * 4 + 4); F->um_u = aalloc(n * 4 + 4); if (F->um_c && F->um_u) { memcpy(F->um_c, cc, (unsigned long)n * 4); memcpy(F->um_u, uu, (unsigned long)n * 4); F->num = n; }
    free(cc); free(uu);
}
static int font_uni(struct pfont *F, int code) {
    if (F->num) { int lo = 0, hi = F->num - 1; while (lo <= hi) { int m = (lo + hi) / 2; if (F->um_c[m] == code) return F->um_u[m]; if (F->um_c[m] < code) lo = m + 1; else hi = m - 1; } }
    if (!F->two) return F->enc[code & 255];
    return 0;
}
static float font_w(struct pfont *F, int code) {
    if (F->two) { for (int i = 0; i < F->ncw; i++) if (F->cw_c[i] == code) return F->cw_w[i]; return F->dw; }
    if (F->w && code >= F->first && code < F->first + F->nw && F->w[code - F->first] > 0) return F->w[code - F->first];
    return F->dw;
}
static int has_sub_(const uc *s, int l, const char *n) { int k = ustrlen(n); for (int i = 0; i + k <= l; i++) { int ok = 1; for (int j = 0; j < k && ok; j++) if (lowc(s[i + j]) != n[j]) ok = 0; if (ok) return 1; } return 0; }
static struct pfont *get_font(struct pv *fd) {
    fd = R_(fd); if (fd->t != V_DICT) return 0;
    for (int i = 0; i < nfc; i++) if (FCK[i] == fd) return FC[i];
    struct pfont *F = aalloc(sizeof *F); if (!F) return 0; F->d = fd;
    struct pv *st = dget(fd, "Subtype"), *bf = dget(fd, "BaseFont"), *desc = 0;
    F->two = name_is(st, "Type0");
    const uc *bn = bf->t == V_NAME ? bf->s : (const uc *)""; int bl = bf->t == V_NAME ? bf->sl : 0;
    struct pv *fdesc = F->two ? dget(aget(dget(fd, "DescendantFonts"), 0), "FontDescriptor") : dget(fd, "FontDescriptor");
    int fw = (int)numv(dget(fdesc, "FontWeight"), 0), flags = (int)numv(dget(fdesc, "Flags"), 0);
    int bold = fw >= 600 || (flags & (1 << 18)) || has_sub_(bn, bl, "bold") || has_sub_(bn, bl, "black") || has_sub_(bn, bl, "heavy") || has_sub_(bn, bl, "semibold") || has_sub_(bn, bl, "demi") || has_sub_(bn, bl, "-bd") || has_sub_(bn, bl, "medi") || has_sub_(bn, bl, "cmbx");
    int ital = (flags & (1 << 6)) || numv(dget(fdesc, "ItalicAngle"), 0) < -3 || has_sub_(bn, bl, "italic") || has_sub_(bn, bl, "oblique") || has_sub_(bn, bl, "-it") || has_sub_(bn, bl, "cmti");
    int fam = ((flags & 1) || has_sub_(bn, bl, "courier") || has_sub_(bn, bl, "mono") || has_sub_(bn, bl, "consol") || has_sub_(bn, bl, "cmtt") || has_sub_(bn, bl, "typewriter")) ? 2
            : (((flags & 2) && !has_sub_(bn, bl, "sans")) || has_sub_(bn, bl, "times") || has_sub_(bn, bl, "georgia") || has_sub_(bn, bl, "garamond") || has_sub_(bn, bl, "cambria") || has_sub_(bn, bl, "nimbusrom") || has_sub_(bn, bl, "cmr") || has_sub_(bn, bl, "cmbx") || has_sub_(bn, bl, "cmti") || has_sub_(bn, bl, "palatino") || has_sub_(bn, bl, "bookman") || ((has_sub_(bn, bl, "serif") || has_sub_(bn, bl, "roman")) && !has_sub_(bn, bl, "sans"))) ? 1 : 0;
    F->face = bf_face(fam, bold, ital);
    if (F->two) {
        struct pv *df = aget(dget(fd, "DescendantFonts"), 0); desc = df;
        F->dw = (float)numv(dget(df, "DW"), 1000);
        struct pv *W = dget(df, "W");
        if (W->t == V_ARR) {
            int cap = 256; F->cw_c = aalloc(cap * 4); F->cw_w = aalloc(cap * 4);
            for (int i = 0; i < W->n && F->cw_c && F->cw_w; ) {
                struct pv *a = R_(W->a[i]), *b = i + 1 < W->n ? R_(W->a[i + 1]) : &NULLV;
                if (b->t == V_ARR) { int c0 = (int)numv(a, 0); for (int k = 0; k < b->n; k++) { if (F->ncw >= cap) { int nc = cap * 2; int *x = aalloc(nc * 4); float *y = aalloc(nc * 4); if (!x || !y) break; memcpy(x, F->cw_c, (unsigned long)cap * 4); memcpy(y, F->cw_w, (unsigned long)cap * 4); F->cw_c = x; F->cw_w = y; cap = nc; } F->cw_c[F->ncw] = c0 + k; F->cw_w[F->ncw] = (float)numv(b->a[k], F->dw); F->ncw++; } i += 2; }
                else if (i + 2 < W->n) { int c0 = (int)numv(a, 0), c1 = (int)numv(b, 0); float wv = (float)numv(W->a[i + 2], F->dw); for (int c = c0; c <= c1 && c - c0 < 65536; c++) { if (F->ncw >= cap) { int nc = cap * 2; int *x = aalloc(nc * 4); float *y = aalloc(nc * 4); if (!x || !y) break; memcpy(x, F->cw_c, (unsigned long)cap * 4); memcpy(y, F->cw_w, (unsigned long)cap * 4); F->cw_c = x; F->cw_w = y; cap = nc; } F->cw_c[F->ncw] = c; F->cw_w[F->ncw] = wv; F->ncw++; } i += 3; }
                else break;
            }
        }
    } else {
        F->first = (int)numv(dget(fd, "FirstChar"), 0); struct pv *w = dget(fd, "Widths");
        desc = dget(fd, "FontDescriptor");
        F->dw = (float)numv(dget(desc, "MissingWidth"), 0); if (F->dw <= 0) F->dw = 500;
        if (w->t == V_ARR) { F->nw = w->n; F->w = aalloc(w->n * 4 + 4); if (F->w) for (int i = 0; i < w->n; i++) F->w[i] = (float)numv(w->a[i], 0); }
        else if (name_is(st, "Type1") || bl) {             // las 14 de serie sin anchos: unos razonables
            F->dw = fam == 2 ? 600 : 520;
        }
        for (int c = 0; c < 256; c++) F->enc[c] = (u32)(c >= 32 && c < 127 ? c : c >= 160 ? c : c >= 128 ? WIN128[c - 128] : 0);
        struct pv *enc = dget(fd, "Encoding");
        struct pv *diff = enc->t == V_DICT ? dget(enc, "Differences") : &NULLV;
        if (diff->t == V_ARR) { int code = 0; for (int i = 0; i < diff->n; i++) { struct pv *x = R_(diff->a[i]); if (x->t == V_NUM) code = (int)x->num; else if (x->t == V_NAME) { int u = glyph_uni(x->s, x->sl); if (code >= 0 && code < 256 && u) F->enc[code] = (u32)u; code++; } } }
        if (has_sub_(bn, bl, "symbol") || has_sub_(bn, bl, "wingding") || has_sub_(bn, bl, "dingbat")) for (int c = 0; c < 256; c++) F->enc[c] = c > 32 ? 0x2022 : c;   // viñetas
    }
    struct pv *tu = dget(fd, "ToUnicode"); if (tu->t == V_DICT && tu->st) read_tounicode(F, tu);
    (void)desc;
    if (nfc < MAXF) { FCK[nfc] = fd; FC[nfc] = F; nfc++; }
    return F;
}
static void put_bmp(struct cv *c, const struct bglyph *gl, float ox, float oy, float ux, float uy, u32 col, int alpha, int upright) {
    if (upright) { int x0 = (int)(ox + 0.5f) + gl->xoff, y0 = (int)(oy + 0.5f) + gl->yoff;
        for (int y = 0; y < gl->h; y++) for (int x = 0; x < gl->w; x++) { int a = gl->bmp[y * gl->w + x]; if (a) blendpx(c, x0 + x, y0 + y, col, a * alpha / 255); } return; }
    // girada: cada punto del glifo (x a lo largo de la línea, y hacia abajo) a su sitio
    for (int y = 0; y < gl->h; y++) for (int x = 0; x < gl->w; x++) { int a = gl->bmp[y * gl->w + x]; if (!a) continue;
        float gx = (float)(x + gl->xoff), gy = (float)(y + gl->yoff);
        blendpx(c, (int)(ox + gx * ux - gy * uy + 0.5f), (int)(oy + gx * uy + gy * ux + 0.5f), col, a * alpha / 255); }
}
// Una letra del PDF: se pinta con la letra de Bega más parecida, centrada en el hueco que le da el PDF
static void draw_glyph(struct cv *c, struct gs *g, int cp, const float *trm, float adv) {
    if (!g->f || !cp) return;
    int cps[3], n = 0;
    if (cp & UNI3) { cps[0] = cp >> 14 & 127; cps[1] = cp >> 7 & 127; cps[2] = cp & 127; n = 3; }
    else if (cp & UNI2) { cps[0] = cp >> 11 & 0x7FF; cps[1] = cp & 0x7FF; n = 2; }
    else if (cp == 0xFB01) { cps[0] = 'f'; cps[1] = 'i'; n = 2; } else if (cp == 0xFB02) { cps[0] = 'f'; cps[1] = 'l'; n = 2; } else if (cp == 0xFB00) { cps[0] = 'f'; cps[1] = 'f'; n = 2; }
    else if (cp == 0xFB03) { cps[0] = 'f'; cps[1] = 'f'; cps[2] = 'i'; n = 3; } else if (cp == 0xFB04) { cps[0] = 'f'; cps[1] = 'f'; cps[2] = 'l'; n = 3; }
    else { if ((cp >= 0xF020 && cp <= 0xF0FF)) cp = 0x2022; cps[0] = cp; n = 1; }   // viñetas de Symbol/Wingdings
    float ox, oy; tpt(trm, 0, 0, &ox, &oy);
    float bx = trm[0], by = trm[1], bl = (float)sqrt((double)(bx * bx + by * by)); if (bl < 1e-6f) return;
    float ux = bx / bl, uy = by / bl;                           // dirección de la línea
    float px = (float)sqrt((double)(trm[2] * trm[2] + trm[3] * trm[3]));
    int upright = uy > -0.02f && uy < 0.02f && ux > 0;
    int alpha = (int)(g->fa * 255);
    if (px < 3) { if (px >= 0.8f && cps[0] > 32) blendpx(c, (int)ox, (int)oy - 1, g->fc, 120 * alpha / 255); return; }
    if (px > 400) px = 400;
    int ip = (int)(px + 0.5f);
    const struct bglyph *gl[3]; float tot = 0;
    for (int i = 0; i < n; i++) { gl[i] = bf_glyph(g->f->face, ip, cps[i]); tot += gl[i] ? gl[i]->adv64 / 64.f : 0; }
    float space = adv * bl;                                     // el hueco que da el PDF, en píxeles
    float off = space > 0 ? (space - tot) / 2 : 0; if (off < -space) off = -space;
    for (int i = 0; i < n; i++) {
        if (gl[i] && gl[i]->bmp && cps[i] > 32 && cps[i] != 0xA0) put_bmp(c, gl[i], ox + off * ux, oy + off * uy, ux, uy, g->fc, alpha, upright);
        off += gl[i] ? gl[i]->adv64 / 64.f : 0;
    }
}
// Imágenes
static u32 *decode_image(struct pv *im, int *W, int *H, uc **alpha_out) {
    im = R_(im); *alpha_out = 0;
    int w = (int)numv(dget(im, "Width"), 0), h = (int)numv(dget(im, "Height"), 0); if (w <= 0 || h <= 0 || (long)w * h > 40000000) return 0;
    struct pv *f = dget(im, "Filter"); if (f->t == V_ARR) f = aget(f, f->n - 1);
    u32 *out = 0;
    if (name_is(f, "DCTDecode") || name_is(f, "DCT") || name_is(f, "JPXDecode")) {
        int L; const uc *s = stream_data(im, &L, 1); int iw, ih, a; unsigned *px;
        if (!s || bimg_decode(s, L, &iw, &ih, &a, &px)) return 0;
        own(px); *W = iw; *H = ih; out = (u32 *)px;
    } else {
        int L; const uc *s = stream_data(im, &L, 0); if (!s) return 0;
        int bpc = (int)numv(dget(im, "BitsPerComponent"), 8); struct pv *cs = dget(im, "ColorSpace");
        int ncomp = 1, indexed = 0, hival = 0; const uc *lut = 0; int lutl = 0;
        if (name_is(cs, "DeviceRGB") || name_is(cs, "RGB") || name_is(cs, "CalRGB")) ncomp = 3;
        else if (name_is(cs, "DeviceCMYK") || name_is(cs, "CMYK")) ncomp = 4;
        else if (cs->t == V_ARR && cs->n > 0) {
            struct pv *k = aget(cs, 0);
            if (name_is(k, "ICCBased")) { ncomp = (int)numv(dget(aget(cs, 1), "N"), 3); }
            else if (name_is(k, "CalRGB")) ncomp = 3;
            else if (name_is(k, "Indexed") || name_is(k, "I")) {
                indexed = 1; hival = (int)numv(aget(cs, 2), 255); struct pv *base = aget(cs, 1); int bn = 3;
                if (name_is(base, "DeviceGray")) bn = 1; else if (name_is(base, "DeviceCMYK")) bn = 4; else if (base->t == V_ARR && name_is(aget(base, 0), "ICCBased")) bn = (int)numv(dget(aget(base, 1), "N"), 3);
                struct pv *lu = R_(cs->a[3 < cs->n ? 3 : 0]);
                if (lu->t == V_STR) { lut = lu->s; lutl = lu->sl; } else if (lu->t == V_DICT) lut = stream_data(lu, &lutl, 0);
                ncomp = 1; (void)bn;
                if (lut) { uc *l2 = aalloc(256 * 3); if (l2) { for (int i = 0; i < 256; i++) for (int k2 = 0; k2 < 3; k2++) { int idx = i * bn + (bn == 1 ? 0 : k2); l2[i * 3 + k2] = idx < lutl && i <= hival ? lut[idx] : 0; } lut = l2; } }
            }
        }
        int imask = dget(im, "ImageMask")->t == V_BOOL && dget(im, "ImageMask")->n;
        if (imask) { bpc = 1; ncomp = 1; }
        long rl = ((long)w * ncomp * bpc + 7) / 8; if (rl * h > L) return 0;
        out = aalloc(w * h * 4); if (!out) return 0;
        float dlo[4] = { 0, 0, 0, 0 }, dhi[4] = { 1, 1, 1, 1 }; int hasdec = 0;      // /Decode [1 0]: invertida (máscaras de PNG)
        { struct pv *dc = dget(im, "Decode"); if (dc->t == V_ARR && !imask && !indexed && dc->n >= 2 * ncomp) for (int k = 0; k < ncomp && k < 4; k++) { dlo[k] = (float)numv(dc->a[2 * k], 0); dhi[k] = (float)numv(dc->a[2 * k + 1], 1); if (dlo[k] != 0 || dhi[k] != 1) hasdec = 1; } }
        for (int y = 0; y < h; y++) { const uc *row = s + rl * y;
            for (int x = 0; x < w; x++) {
                int v[4] = { 0, 0, 0, 0 };
                for (int k = 0; k < ncomp; k++) {
                    long bit = (long)(x * ncomp + k) * bpc; int val;
                    if (bpc == 8) val = row[bit >> 3]; else if (bpc == 16) val = row[bit >> 3];
                    else { val = (row[bit >> 3] >> (8 - bpc - (bit & 7))) & ((1 << bpc) - 1); if (!indexed) val = val * 255 / ((1 << bpc) - 1); }
                    if (hasdec && k < 4) { float f = dlo[k] + val / 255.f * (dhi[k] - dlo[k]); val = (int)(f * 255 + .5f); if (val < 0) val = 0; if (val > 255) val = 255; }
                    v[k] = val;
                }
                u32 col;
                if (imask) col = v[0] ? 0x01000000u : 0;                     // bit 1: no se pinta (por defecto)
                else if (indexed && lut) { int i = v[0] & 255; col = (u32)(lut[i * 3] << 16 | lut[i * 3 + 1] << 8 | lut[i * 3 + 2]); }
                else if (ncomp >= 4) { int k2 = v[3]; col = (u32)((255 - v[0]) * (255 - k2) / 255 << 16 | (255 - v[1]) * (255 - k2) / 255 << 8 | (255 - v[2]) * (255 - k2) / 255); }
                else if (ncomp == 3) col = (u32)(v[0] << 16 | v[1] << 8 | v[2]);
                else col = (u32)(v[0] * 0x010101);
                out[(long)y * w + x] = col;
            }
        }
        *W = w; *H = h;
        if (imask) { uc *al = aalloc(w * h); if (al) { int dec1 = 0; struct pv *dc = dget(im, "Decode"); if (dc->t == V_ARR && numv(aget(dc, 0), 0) > 0.5) dec1 = 1;
            for (long i = 0; i < (long)w * h; i++) { int on = out[i] ? 1 : 0; al[i] = (uc)((on ^ dec1) ? 0 : 255); } *alpha_out = al; } return out; }
    }
    struct pv *sm = dget(im, "SMask");
    if (sm->t == V_DICT && out) {
        int mw, mh; uc *dummy; u32 *m = decode_image(sm, &mw, &mh, &dummy);
        if (m && mw > 0 && mh > 0) { uc *al = aalloc(*W * *H); if (al) { for (int y = 0; y < *H; y++) for (int x = 0; x < *W; x++) al[(long)y * *W + x] = (uc)(m[(long)(y * mh / *H) * mw + x * mw / *W] & 255); *alpha_out = al; } }
    }
    return out;
}
static void draw_image(struct cv *c, struct gs *g, struct pv *im) {
    int w, h; uc *al; u32 *px = decode_image(im, &w, &h, &al); if (!px) return;
    int imask = dget(im, "ImageMask")->t == V_BOOL && dget(im, "ImageMask")->n;
    // la imagen ocupa el cuadrado unidad, por la matriz actual; para cada píxel de la página, el de la imagen
    float *m = g->m; float det = m[0] * m[3] - m[1] * m[2]; if (det > -1e-9f && det < 1e-9f) return;
    float cx[4], cy[4]; tpt(m, 0, 0, &cx[0], &cy[0]); tpt(m, 1, 0, &cx[1], &cy[1]); tpt(m, 0, 1, &cx[2], &cy[2]); tpt(m, 1, 1, &cx[3], &cy[3]);
    float mnx = cx[0], mxx = cx[0], mny = cy[0], mxy = cy[0]; for (int i = 1; i < 4; i++) { if (cx[i] < mnx) mnx = cx[i]; if (cx[i] > mxx) mxx = cx[i]; if (cy[i] < mny) mny = cy[i]; if (cy[i] > mxy) mxy = cy[i]; }
    int x0 = (int)mnx, x1 = (int)mxx + 1, y0 = (int)mny, y1 = (int)mxy + 1; if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    float ia = m[3] / det, ib = -m[1] / det, ic = -m[2] / det, id = m[0] / det;
    int alpha = (int)(g->fa * 255);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        float dx = x + 0.5f - m[4], dy = y + 0.5f - m[5];
        float u = dx * ia + dy * ic, v = dx * ib + dy * id;
        if (u < 0 || u >= 1 || v < 0 || v >= 1) continue;
        int sx = (int)(u * w), sy = (int)((1 - v) * h); if (sx >= w) sx = w - 1; if (sy >= h) sy = h - 1; if (sy < 0) sy = 0;
        long i = (long)sy * w + sx; int a = al ? al[i] : 255;
        if (imask) blendpx(c, x, y, g->fc, a * alpha / 255); else blendpx(c, x, y, px[i] & 0xFFFFFF, a * alpha / 255);
    }
}
static u32 rgbf(float r, float g, float b) { int R = (int)(r * 255 + .5f), G = (int)(g * 255 + .5f), B = (int)(b * 255 + .5f); if (R < 0) R = 0; if (R > 255) R = 255; if (G < 0) G = 0; if (G > 255) G = 255; if (B < 0) B = 0; if (B > 255) B = 255; return (u32)(R << 16 | G << 8 | B); }
static u32 col_from(double *o, int n) {
    if (n >= 4) return rgbf((float)((1 - o[0]) * (1 - o[3])), (float)((1 - o[1]) * (1 - o[3])), (float)((1 - o[2]) * (1 - o[3])));
    if (n == 3) return rgbf((float)o[0], (float)o[1], (float)o[2]);
    if (n >= 1) return rgbf((float)o[0], (float)o[0], (float)o[0]);
    return 0;
}
// Contenido de la página (o de un Form XObject)
static u64 t_deadline;
static void run_content(struct cv *c, const uc *s, int L, struct pv *res, struct gs *g0, int depth) {
    if (depth > 6) return;
    struct gs st[32]; int sp = 0; struct gs g = *g0;
    struct pv *ops[64]; int nops = 0;
    float tm[6] = { 1, 0, 0, 1, 0, 0 }, tlm[6] = { 1, 0, 0, 1, 0, 0 };
    float cpx = 0, cpy = 0; npt = 0; ncont = 0;
    const uc *p = s, *e = s + L;
    int count = 0;
    while (p < e) {
        if ((++count & 1023) == 0 && vnow() > t_deadline) return;      // una página rarísima no cuelga el visor
        struct pv *v = parse_val(&p, e, 0); if (!v) break;
        if (v->t != V_OP) { if (nops < 64) ops[nops++] = v; continue; }
        const uc *o = v->s; int ol = v->sl;
        #define OP(x) (ol == (int)sizeof(x) - 1 && mem_eq(o, x, ol))
        #define N(i) (nops > (i) && R_(ops[i])->t == V_NUM ? (float)R_(ops[i])->num : 0.f)
        if (OP("q")) { if (sp < 32) st[sp++] = g; }
        else if (OP("Q")) { if (sp > 0) g = st[--sp]; }
        else if (OP("cm") && nops >= 6) { float m2[6] = { N(0), N(1), N(2), N(3), N(4), N(5) }; mmul(m2, g.m, g.m); }
        else if (OP("w")) g.lw = N(0);
        else if (OP("g")) g.fc = rgbf(N(0), N(0), N(0)); else if (OP("G")) g.sc = rgbf(N(0), N(0), N(0));
        else if (OP("rg")) g.fc = rgbf(N(0), N(1), N(2)); else if (OP("RG")) g.sc = rgbf(N(0), N(1), N(2));
        else if (OP("k")) { double q[4] = { N(0), N(1), N(2), N(3) }; g.fc = col_from(q, 4); } else if (OP("K")) { double q[4] = { N(0), N(1), N(2), N(3) }; g.sc = col_from(q, 4); }
        else if (OP("sc") || OP("scn") || OP("SC") || OP("SCN")) { double q[4]; int n = 0; for (int i = 0; i < nops && n < 4; i++) if (R_(ops[i])->t == V_NUM) q[n++] = R_(ops[i])->num; if (n) { u32 cc = col_from(q, n); if (o[0] == 's') g.fc = cc; else g.sc = cc; } }
        else if (OP("cs") || OP("CS")) { if (o[0] == 'c') g.fc = 0; else g.sc = 0; }
        else if (OP("gs") && nops) {                              // transparencia
            struct pv *gsd = R_(ops[0]), *E = R_(dget(res, "ExtGState"));
            if (E->t == V_DICT && gsd->t == V_NAME) for (int i = 0; i + 1 < E->n; i += 2) if (E->a[i]->sl == gsd->sl && mem_eq(E->a[i]->s, (const char *)gsd->s, gsd->sl)) { struct pv *x = R_(E->a[i + 1]); struct pv *ca = dget(x, "ca"), *CA = dget(x, "CA"); if (ca->t == V_NUM) g.fa = (float)ca->num; if (CA->t == V_NUM) g.sa = (float)CA->num; }
        }
        // caminos
        else if (OP("m")) { if (ncont < 512 && npt < MAXPT) { cstart[ncont++] = npt; } float x, y; tpt(g.m, N(0), N(1), &x, &y); if (npt < MAXPT) { PX_[npt] = x; PY_[npt] = y; npt++; } cpx = N(0); cpy = N(1); }
        else if (OP("l")) { float x, y; tpt(g.m, N(0), N(1), &x, &y); if (!ncont) cstart[ncont++] = npt; if (npt < MAXPT) { PX_[npt] = x; PY_[npt] = y; npt++; } cpx = N(0); cpy = N(1); }
        else if (OP("c") || OP("v") || OP("y")) {
            float x1 = N(0), y1 = N(1), x2 = N(2), y2 = N(3), x3 = N(4), y3 = N(5);
            if (OP("v")) { x3 = N(2); y3 = N(3); x2 = N(0); y2 = N(1); x1 = cpx; y1 = cpy; } else if (OP("y")) { x3 = N(2); y3 = N(3); x2 = x3; y2 = y3; }
            if (!ncont) cstart[ncont++] = npt;
            for (int k = 1; k <= 10; k++) { float t = k / 10.f, a = (1 - t) * (1 - t) * (1 - t), b = 3 * (1 - t) * (1 - t) * t, cc = 3 * (1 - t) * t * t, d = t * t * t;
                float x = a * cpx + b * x1 + cc * x2 + d * x3, y = a * cpy + b * y1 + cc * y2 + d * y3, X, Y; tpt(g.m, x, y, &X, &Y); if (npt < MAXPT) { PX_[npt] = X; PY_[npt] = Y; npt++; } }
            cpx = x3; cpy = y3;
        }
        else if (OP("re")) { float x = N(0), y = N(1), w = N(2), h = N(3), X, Y; if (ncont < 512) cstart[ncont++] = npt;
            float qx[4] = { x, x + w, x + w, x }, qy[4] = { y, y, y + h, y + h }; for (int k = 0; k < 4; k++) { tpt(g.m, qx[k], qy[k], &X, &Y); if (npt < MAXPT) { PX_[npt] = X; PY_[npt] = Y; npt++; } } cpx = x; cpy = y; }
        else if (OP("h")) { }
        else if (OP("f") || OP("F") || OP("f*") || OP("B") || OP("B*") || OP("b") || OP("b*")) { fill_poly(c, g.fc, o[ol - 1] == '*', (int)(g.fa * 255)); if (o[0] == 'B' || o[0] == 'b') goto stroke; npt = 0; ncont = 0; }
        else if (OP("S") || OP("s")) {
          stroke:;
            float lw = g.lw * (float)sqrt((double)(g.m[0] * g.m[0] + g.m[1] * g.m[1])); if (lw < 0.9f) lw = 0.9f;
            int n = npt; static float sx[MAXPT], sy2[MAXPT]; static int cs2[512]; int nc = ncont; for (int i = 0; i < n; i++) { sx[i] = PX_[i]; sy2[i] = PY_[i]; } for (int i = 0; i < nc; i++) cs2[i] = cstart[i];
            for (int ci = 0; ci < nc; ci++) { int a0 = cs2[ci], a1 = ci + 1 < nc ? cs2[ci + 1] : n;
                for (int i = a0; i + 1 < a1; i++) {
                    float dx = sx[i + 1] - sx[i], dy = sy2[i + 1] - sy2[i], l = (float)sqrt((double)(dx * dx + dy * dy)); if (l < 0.01f) continue;
                    float nx = -dy / l * lw / 2, ny = dx / l * lw / 2;
                    npt = 4; ncont = 1; cstart[0] = 0;
                    PX_[0] = sx[i] + nx; PY_[0] = sy2[i] + ny; PX_[1] = sx[i + 1] + nx; PY_[1] = sy2[i + 1] + ny; PX_[2] = sx[i + 1] - nx; PY_[2] = sy2[i + 1] - ny; PX_[3] = sx[i] - nx; PY_[3] = sy2[i] - ny;
                    fill_poly(c, g.sc, 0, (int)(g.sa * 255));
                } }
            npt = 0; ncont = 0;
        }
        else if (OP("n") || OP("W") || OP("W*")) { if (o[0] == 'n') { npt = 0; ncont = 0; } }
        // texto
        else if (OP("BT")) { for (int i = 0; i < 6; i++) tm[i] = tlm[i] = (i == 0 || i == 3) ? 1.f : 0.f; }
        else if (OP("Tf") && nops >= 2) {
            struct pv *nm = R_(ops[0]), *F = dget(res, "Font"); F = R_(F); g.f = 0;
            if (F->t == V_DICT && nm->t == V_NAME) for (int i = 0; i + 1 < F->n; i += 2) if (F->a[i]->sl == nm->sl && mem_eq(F->a[i]->s, (const char *)nm->s, nm->sl)) g.f = get_font(F->a[i + 1]);
            g.fs = N(1); }
        else if (OP("Tc")) g.tc = N(0); else if (OP("Tw")) g.tw = N(0); else if (OP("Tz")) g.th = N(0) / 100; else if (OP("TL")) g.tl = N(0); else if (OP("Ts")) g.rise = N(0);
        else if (OP("Td") || OP("TD")) { float t2[6] = { 1, 0, 0, 1, N(0), N(1) }; mmul(t2, tlm, tlm); for (int i = 0; i < 6; i++) tm[i] = tlm[i]; if (o[1] == 'D') g.tl = -N(1); }
        else if (OP("Tm") && nops >= 6) { float t2[6] = { N(0), N(1), N(2), N(3), N(4), N(5) }; for (int i = 0; i < 6; i++) tm[i] = tlm[i] = t2[i]; }
        else if (OP("T*")) { float t2[6] = { 1, 0, 0, 1, 0, -g.tl }; mmul(t2, tlm, tlm); for (int i = 0; i < 6; i++) tm[i] = tlm[i]; }
        else if (OP("Tj") || OP("'") || OP("\"") || OP("TJ")) {
            if (o[0] == '\'' || o[0] == '"') { float t2[6] = { 1, 0, 0, 1, 0, -g.tl }; mmul(t2, tlm, tlm); for (int i = 0; i < 6; i++) tm[i] = tlm[i]; if (o[0] == '"' && nops >= 3) { g.tw = N(0); g.tc = N(1); } }
            struct pv *arg = nops ? R_(ops[nops - 1]) : &NULLV;
            int na = arg->t == V_ARR ? arg->n : 1;
            for (int ai = 0; ai < na; ai++) {
                struct pv *x = arg->t == V_ARR ? R_(arg->a[ai]) : arg;
                if (x->t == V_NUM) { float t2[6] = { 1, 0, 0, 1, -(float)x->num / 1000 * g.fs * g.th, 0 }; mmul(t2, tm, tm); continue; }
                if (x->t != V_STR || !g.f) continue;
                int two = g.f->two;
                for (int i = 0; i + (two ? 1 : 0) < x->sl; i += two ? 2 : 1) {
                    int code = two ? (x->s[i] << 8 | x->s[i + 1]) : x->s[i];
                    float trm0[6] = { g.fs * g.th, 0, 0, g.fs, 0, g.rise }, trm[6]; mmul(trm0, tm, trm); mmul(trm, g.m, trm);
                    // el eje y de la página va hacia abajo: el tamaño de la letra sale del vector vertical
                    int cp = font_uni(g.f, code); if (!cp && !two) cp = code >= 32 ? code : 0;
                    float gw = font_w(g.f, code) / 1000;
                    draw_glyph(c, &g, cp, trm, gw);
                    float adv = (gw * g.fs + g.tc + (!two && code == 32 ? g.tw : 0)) * g.th;
                    float t2[6] = { 1, 0, 0, 1, adv, 0 }; mmul(t2, tm, tm);
                }
            }
        }
        // imágenes y formularios
        else if (OP("Do") && nops >= 1) {
            struct pv *nm = R_(ops[0]), *X = R_(dget(res, "XObject")), *xo = &NULLV;
            if (X->t == V_DICT && nm->t == V_NAME) for (int i = 0; i + 1 < X->n; i += 2) if (X->a[i]->sl == nm->sl && mem_eq(X->a[i]->s, (const char *)nm->s, nm->sl)) xo = R_(X->a[i + 1]);
            struct pv *stp = dget(xo, "Subtype");
            if (name_is(stp, "Image")) draw_image(c, &g, xo);
            else if (name_is(stp, "Form")) {
                int fl; const uc *fs = stream_data(xo, &fl, 0);
                if (fs) { struct gs g2 = g; struct pv *mx = dget(xo, "Matrix"); if (mx->t == V_ARR && mx->n >= 6) { float m2[6]; for (int i = 0; i < 6; i++) m2[i] = (float)numv(mx->a[i], i == 0 || i == 3); mmul(m2, g2.m, g2.m); }
                    struct pv *r2 = dget(xo, "Resources"); int sp_n = npt, sp_c = ncont; run_content(c, fs, fl, r2->t == V_DICT ? r2 : res, &g2, depth + 1); npt = sp_n; ncont = sp_c; npt = 0; ncont = 0; }
            }
        }
        else if (OP("BI")) {                                    // imagen dentro del contenido: se salta hasta EI
            while (p + 2 < e && !(is_ws(p[-1]) && p[0] == 'E' && p[1] == 'I' && is_ws(p[2]))) p++; p += 2;
        }
        nops = 0;
        #undef OP
        #undef N
    }
}
// Pinta la página pg con ancho W píxeles; devuelve el alto
static int pdf_render(int pg, u32 *px, int W, int H) {
    struct page *P = &PG[pg]; struct cv c = { px, W, H };
    for (long i = 0; i < (long)W * H; i++) px[i] = 0xFFFFFF;
    float pw = P->x1 - P->x0, ph = P->y1 - P->y0; int rot = P->rot == 90 || P->rot == 270;
    float s = W / (rot ? ph : pw);
    struct gs g; memset(&g, 0, sizeof g); g.fa = g.sa = 1; g.th = 1; g.lw = 1;
    // página -> píxeles (y hacia abajo), con el giro de /Rotate
    float base[6];
    if (P->rot == 90) { float b[6] = { 0, s, s, 0, -P->y0 * s, -P->x0 * s }; for (int i = 0; i < 6; i++) base[i] = b[i]; }
    else if (P->rot == 180) { float b[6] = { -s, 0, 0, s, P->x1 * s, -P->y0 * s }; for (int i = 0; i < 6; i++) base[i] = b[i]; }
    else if (P->rot == 270) { float b[6] = { 0, -s, -s, 0, P->y1 * s, P->x1 * s }; for (int i = 0; i < 6; i++) base[i] = b[i]; }
    else { float b[6] = { s, 0, 0, -s, -P->x0 * s, P->y1 * s }; for (int i = 0; i < 6; i++) base[i] = b[i]; }
    for (int i = 0; i < 6; i++) g.m[i] = base[i];
    t_deadline = vnow() + 8000000000ull;
    struct pv *cs = dget(P->dict, "Contents");
    struct pv *res = P->res ? P->res : &NULLV;
    if (cs->t == V_ARR) {                                   // varios flujos: se juntan (pueden partir operadores)
        int tot = 0; const uc *parts[256]; int pl[256]; int np = 0;
        for (int i = 0; i < cs->n && np < 256; i++) { int L; const uc *d = stream_data(cs->a[i], &L, 0); if (d) { parts[np] = d; pl[np] = L; tot += L + 1; np++; } }
        uc *all = aalloc(tot + 1); if (all) { int o = 0; for (int i = 0; i < np; i++) { memcpy(all + o, parts[i], (unsigned long)pl[i]); o += pl[i]; all[o++] = '\n'; } run_content(&c, all, o, res, &g, 0); }
    } else { int L; const uc *d = stream_data(cs, &L, 0); if (d) run_content(&c, d, L, res, &g, 0); }
    return H;
}

// ======================================================================================
// ZIP y XML (Office, LibreOffice)
// ======================================================================================
struct zent { const uc *name; int nl, method, csize, usize; long off; };
static struct zent *ZE; static int nze; static const uc *ZB; static int ZL;
static int zip_open(const uc *d, int n) {
    ZB = d; ZL = n; nze = 0; ZE = 0;
    int eocd = -1; for (int i = n - 22; i >= 0 && i >= n - 65557; i--) if (d[i] == 'P' && d[i + 1] == 'K' && d[i + 2] == 5 && d[i + 3] == 6) { eocd = i; break; }
    if (eocd < 0) return -1;
    int cnt = d[eocd + 10] | d[eocd + 11] << 8; long cd = (long)(d[eocd + 16] | d[eocd + 17] << 8 | d[eocd + 18] << 16 | (long)d[eocd + 19] << 24);
    ZE = aalloc(cnt * (int)sizeof(struct zent) + 16); if (!ZE) return -1;
    long p = cd;
    for (int i = 0; i < cnt && p + 46 <= n; i++) {
        if (!(d[p] == 'P' && d[p + 1] == 'K' && d[p + 2] == 1 && d[p + 3] == 2)) break;
        struct zent *z = &ZE[nze++];
        z->method = d[p + 10] | d[p + 11] << 8; z->csize = (int)(d[p + 20] | d[p + 21] << 8 | d[p + 22] << 16 | (u32)d[p + 23] << 24); z->usize = (int)(d[p + 24] | d[p + 25] << 8 | d[p + 26] << 16 | (u32)d[p + 27] << 24);
        int nl = d[p + 28] | d[p + 29] << 8, xl = d[p + 30] | d[p + 31] << 8, cl = d[p + 32] | d[p + 33] << 8;
        z->off = (long)(d[p + 42] | d[p + 43] << 8 | d[p + 44] << 16 | (long)d[p + 45] << 24); z->name = d + p + 46; z->nl = nl;
        p += 46 + nl + xl + cl;
    }
    return 0;
}
static int zname_is(const struct zent *z, const char *n) { int l = ustrlen(n); return z->nl == l && mem_eq(z->name, n, l); }
static const uc *zip_get(const struct zent *z, int *len) {
    long p = z->off; if (p + 30 > ZL) return 0;
    int nl = ZB[p + 26] | ZB[p + 27] << 8, xl = ZB[p + 28] | ZB[p + 29] << 8; const uc *s = ZB + p + 30 + nl + xl;
    if (s + z->csize > ZB + ZL) return 0;
    if (z->method == 0) { *len = z->csize; return s; }
    if (z->method == 8) { int ol = 0; uc *o = bz_inflate(s, z->csize, &ol, 0); if (!o) return 0; own(o); *len = ol; return o; }
    return 0;
}
static const uc *zip_file(const char *name, int *len) { for (int i = 0; i < nze; i++) if (zname_is(&ZE[i], name)) return zip_get(&ZE[i], len); return 0; }

// Documento de texto con forma (lo que sale de Word, PowerPoint, Excel...)
enum { BL_P, BL_H1, BL_H2, BL_TITLE, BL_ROW, BL_MONO, BL_NOTE };
struct block { char *t; int tl; u8 kind, bold, card; };   // card: empieza una tarjeta nueva (diapositiva / hoja)
static struct block *BK; static int nbk, bkcap;
static char *tb; static int tbl, tbcap;                 // el párrafo que se está juntando
static void tb_put(const char *s, int n) { if (tbl + n + 1 > tbcap) { int nc = tbcap ? tbcap * 2 : 1024; while (nc < tbl + n + 1) nc *= 2; char *q = realloc(tb, (unsigned long)nc); if (!q) return; tb = q; tbcap = nc; } memcpy(tb + tbl, s, (unsigned long)n); tbl += n; tb[tbl] = 0; }
static void tb_putc(int cp) { char b[4]; int l = 0; if (cp < 0x80) b[l++] = (char)cp; else if (cp < 0x800) { b[l++] = (char)(0xC0 | cp >> 6); b[l++] = (char)(0x80 | (cp & 63)); } else { b[l++] = (char)(0xE0 | cp >> 12); b[l++] = (char)(0x80 | ((cp >> 6) & 63)); b[l++] = (char)(0x80 | (cp & 63)); } tb_put(b, l); }
static void block_add(int kind, int bold, int card) {
    int empty = 1; for (int i = 0; i < tbl; i++) if (tb[i] != ' ' && tb[i] != '\t') { empty = 0; break; }
    if (empty && !card) { tbl = 0; return; }
    if (nbk + 1 > bkcap) { int nc = bkcap ? bkcap * 2 : 256; struct block *q = realloc(BK, (unsigned long)nc * sizeof *q); if (!q) return; BK = q; bkcap = nc; }
    struct block *b = &BK[nbk++]; b->t = aalloc(tbl + 1); if (b->t) { memcpy(b->t, tb ? tb : "", (unsigned long)tbl); b->t[tbl] = 0; } b->tl = tbl; b->kind = (u8)kind; b->bold = (u8)bold; b->card = (u8)card;
    tbl = 0;
}
static void blocks_reset(void) { free(BK); BK = 0; nbk = bkcap = 0; tbl = 0; }
// Entidades XML dentro de un texto
static void xml_text(const uc *s, int n) {
    for (int i = 0; i < n; i++) {
        if (s[i] == '&') { int j = i + 1; while (j < n && j - i < 10 && s[j] != ';') j++;
            if (j < n && s[j] == ';') { const uc *e = s + i + 1; int el = j - i - 1; int cp = 0;
                if (el == 3 && mem_eq(e, "amp", 3)) cp = '&'; else if (el == 2 && mem_eq(e, "lt", 2)) cp = '<'; else if (el == 2 && mem_eq(e, "gt", 2)) cp = '>';
                else if (el == 4 && mem_eq(e, "quot", 4)) cp = '"'; else if (el == 4 && mem_eq(e, "apos", 4)) cp = '\'';
                else if (el > 1 && e[0] == '#') { if (e[1] == 'x') { for (int k = 2; k < el; k++) cp = cp * 16 + hexd(e[k]); } else for (int k = 1; k < el; k++) cp = cp * 10 + e[k] - '0'; }
                if (cp > 0) { tb_putc(cp); i = j; continue; } } }
        tb_put((const char *)s + i, 1);
    }
}
// Recorre las etiquetas de un XML: cb(nombre, ln, atributos, al, cierre(0 abre, 1 cierra, 2 sola), texto antes)
static int tag_is(const uc *t, int tl, const char *n) { int l = ustrlen(n); return tl == l && mem_eq(t, n, l); }
static int attr_has(const uc *a, int al, const char *s) { int l = ustrlen(s); for (int i = 0; i + l <= al; i++) if (mem_eq(a + i, s, l)) return 1; return 0; }
static int attr_val(const uc *a, int al, const char *name, char *out, int max) {
    int l = ustrlen(name); for (int i = 0; i + l + 2 <= al; i++) if (mem_eq(a + i, name, l) && a[i + l] == '=' && (i == 0 || a[i - 1] == ' ')) { int q = a[i + l + 1], k = i + l + 2, o = 0; while (k < al && a[k] != q && o < max - 1) out[o++] = (char)a[k++]; out[o] = 0; return 1; }
    out[0] = 0; return 0;
}
// Word (docx) y LibreOffice (odt/odp/ods)
static void parse_wordml(const uc *x, int n, int odf, int card_per_page) {
    int in_t = 0, kind = BL_P, bold = 0, card_next = card_per_page == 2, in_tc = 0;
    const uc *p = x, *e = x + n;
    while (p < e) {
        const uc *lt = p; while (lt < e && *lt != '<') lt++;
        if (in_t && lt > p) xml_text(p, (int)(lt - p));
        if (lt >= e) break;
        const uc *gt = lt; while (gt < e && *gt != '>') gt++; if (gt >= e) break;
        const uc *t = lt + 1; int close = 0; if (*t == '/') { close = 1; t++; }
        const uc *te = t; while (te < gt && *te != ' ' && *te != '/' && *te != '\t' && *te != '\n') te++;
        int tl = (int)(te - t); const uc *at = te; int al = (int)(gt - te); int self = gt[-1] == '/';
        if (!odf) {
            if (tag_is(t, tl, "w:t")) in_t = !close && !self;
            else if (tag_is(t, tl, "w:p") && !self) { if (close) { if (in_tc) tb_put(" ", 1); else { block_add(kind, bold, card_next); card_next = 0; } kind = BL_P; bold = 0; } else if (!in_tc) { kind = BL_P; bold = 0; } }
            else if (tag_is(t, tl, "w:tc") && !self) { if (close) { in_tc--; tb_put("   |   ", 7); } else in_tc++; }
            else if (tag_is(t, tl, "w:tr") && !self && close) { while (tbl >= 7 && mem_eq((const uc *)tb + tbl - 7, "   |   ", 7)) tbl -= 7; block_add(BL_ROW, 0, card_next); card_next = 0; }
            else if (tag_is(t, tl, "w:pStyle")) { char v[64]; attr_val(at, al, "w:val", v, 64); if (v[0] == 'T' && v[1] == 'i') kind = BL_TITLE; else if ((v[0] == 'H' || v[0] == 'T') && (v[ustrlen(v) - 1] == '1')) kind = BL_H1; else if (v[0] == 'H' || (v[0] == 'T' && v[1] == 't')) kind = BL_H2; }
            else if (tag_is(t, tl, "w:b") && !close && !attr_has(at, al, "\"0\"") && !attr_has(at, al, "false")) bold = 1;
            else if (tag_is(t, tl, "w:tab")) tb_put("    ", 4);
            else if (tag_is(t, tl, "w:br") || tag_is(t, tl, "w:cr")) { if (attr_has(at, al, "page")) { block_add(kind, bold, card_next); card_next = 0; } else tb_put(" ", 1); }
        } else {
            if ((tag_is(t, tl, "text:p") || tag_is(t, tl, "text:h")) && !self) {
                if (close) { block_add(kind, bold, card_next); card_next = 0; } else { kind = tag_is(t, tl, "text:h") ? (attr_has(at, al, "level=\"1\"") ? BL_H1 : BL_H2) : BL_P; bold = 0; in_t = 1; }
                if (close) in_t = 0;
            }
            else if (tag_is(t, tl, "text:s")) tb_put(" ", 1);
            else if (tag_is(t, tl, "text:tab")) tb_put("    ", 4);
            else if (tag_is(t, tl, "text:line-break")) tb_put(" ", 1);
            else if (tag_is(t, tl, "draw:page") && !close) { card_next = 1; }
            else if (tag_is(t, tl, "table:table") && !close && card_per_page == 2) { char v[96]; attr_val(at, al, "table:name", v, 96); tbl = 0; tb_put(v, ustrlen(v)); block_add(BL_H1, 1, 1); }
            else if (tag_is(t, tl, "table:table-cell") && close && card_per_page == 2) tb_put("   |   ", 7);
            else if (tag_is(t, tl, "table:table-row") && close && card_per_page == 2) block_add(BL_ROW, 0, 0);
            if (card_per_page == 2 && (tag_is(t, tl, "text:p")) && close) { /* en hojas, el texto de la celda sigue en la fila */ }
        }
        p = gt + 1;
    }
}
// Hojas de ODS: el texto de las celdas no debe partir en bloques: se hace aparte
static void parse_ods(const uc *x, int n) {
    const uc *p = x, *e = x + n; int in_p = 0;
    while (p < e) {
        const uc *lt = p; while (lt < e && *lt != '<') lt++;
        if (in_p && lt > p) xml_text(p, (int)(lt - p));
        if (lt >= e) break;
        const uc *gt = lt; while (gt < e && *gt != '>') gt++; if (gt >= e) break;
        const uc *t = lt + 1; int close = 0; if (*t == '/') { close = 1; t++; }
        const uc *te = t; while (te < gt && *te != ' ' && *te != '/') te++; int tl = (int)(te - t); const uc *at = te; int al = (int)(gt - te);
        if (tag_is(t, tl, "table:table") && !close) { char v[96]; attr_val(at, al, "table:name", v, 96); tbl = 0; tb_put(v, ustrlen(v)); block_add(BL_H1, 1, 1); }
        else if (tag_is(t, tl, "text:p")) in_p = !close && gt[-1] != '/';
        else if (tag_is(t, tl, "table:table-cell") && close) tb_put("   |   ", 7);
        else if (tag_is(t, tl, "table:table-row") && close) { while (tbl >= 7 && mem_eq((const uc *)tb + tbl - 7, "   |   ", 7)) tbl -= 7; block_add(BL_ROW, 0, 0); }
        p = gt + 1;
    }
}
// PowerPoint: una tarjeta por diapositiva, el título grande
static void parse_slide(const uc *x, int n, int num) {
    const uc *p = x, *e = x + n; int in_t = 0, is_title = 0, is_sub = 0, first = 1;
    char hdr[32] = "Diapositiva "; char z[12]; ustrcat(hdr, itoa_u(z, (u64)num), 32); tbl = 0; tb_put(hdr, ustrlen(hdr)); block_add(BL_NOTE, 0, 1);
    while (p < e) {
        const uc *lt = p; while (lt < e && *lt != '<') lt++;
        if (in_t && lt > p) xml_text(p, (int)(lt - p));
        if (lt >= e) break;
        const uc *gt = lt; while (gt < e && *gt != '>') gt++; if (gt >= e) break;
        const uc *t = lt + 1; int close = 0; if (*t == '/') { close = 1; t++; }
        const uc *te = t; while (te < gt && *te != ' ' && *te != '/') te++; int tl = (int)(te - t); const uc *at = te; int al = (int)(gt - te);
        if (tag_is(t, tl, "p:sp") && !close) { is_title = 0; is_sub = 0; }
        else if (tag_is(t, tl, "p:ph")) { if (attr_has(at, al, "type=\"title\"") || attr_has(at, al, "type=\"ctrTitle\"")) is_title = 1; if (attr_has(at, al, "type=\"subTitle\"")) is_sub = 1; }
        else if (tag_is(t, tl, "a:t")) in_t = !close && gt[-1] != '/';
        else if (tag_is(t, tl, "a:p") && !close && gt[-1] != '/') { tbl = 0; if (!is_title && !is_sub) tb_put("\xE2\x80\xA2  ", 4); }
        else if (tag_is(t, tl, "a:p") && close) { if (tbl <= 4 && !is_title && !is_sub) tbl = 0; block_add(is_title ? BL_H1 : BL_P, is_title, 0); first = 0; }
        else if (tag_is(t, tl, "a:br")) tb_put(" ", 1);
        p = gt + 1;
    }
    (void)first;
}
// Excel: cadenas compartidas + hojas
static char **SS; static int nss;
static void parse_xlsx(void) {
    int L; const uc *s = zip_file("xl/sharedStrings.xml", &L); nss = 0; SS = 0;
    if (s) {
        int cnt = 0; for (int i = 0; i + 4 < L; i++) if (s[i] == '<' && s[i + 1] == 's' && s[i + 2] == 'i' && (s[i + 3] == '>' || s[i + 3] == ' ')) cnt++;
        SS = aalloc(cnt * (int)sizeof(char *) + 8);
        const uc *p = s, *e = s + L; int in_t = 0;
        while (p < e && SS) {
            const uc *lt = p; while (lt < e && *lt != '<') lt++;
            if (in_t && lt > p) xml_text(p, (int)(lt - p));
            if (lt >= e) break;
            const uc *gt = lt; while (gt < e && *gt != '>') gt++; if (gt >= e) break;
            const uc *t = lt + 1; int close = 0; if (*t == '/') { close = 1; t++; }
            const uc *te = t; while (te < gt && *te != ' ' && *te != '/') te++; int tl = (int)(te - t);
            if (tag_is(t, tl, "si")) { if (close && nss < cnt) { char *c = aalloc(tbl + 1); if (c) { memcpy(c, tb ? tb : "", (unsigned long)tbl); c[tbl] = 0; } SS[nss++] = c ? c : ""; tbl = 0; } else tbl = 0; }
            else if (tag_is(t, tl, "t")) in_t = !close && gt[-1] != '/';
            p = gt + 1;
        }
        tbl = 0;
    }
    for (int sh = 1; sh <= 30; sh++) {
        char nm[48] = "xl/worksheets/sheet"; char z[12]; ustrcat(nm, itoa_u(z, (u64)sh), 48); ustrcat(nm, ".xml", 48);
        int l; const uc *x = zip_file(nm, &l); if (!x) { if (sh > 1) break; else continue; }
        char hdr[32] = "Hoja "; ustrcat(hdr, itoa_u(z, (u64)sh), 32); tbl = 0; tb_put(hdr, ustrlen(hdr)); block_add(BL_H1, 1, 1);
        const uc *p = x, *e = x + l; int in_v = 0, is_s = 0, rows = 0; char vb[256]; int vl = 0;
        while (p < e && rows < 3000) {
            const uc *lt = p; while (lt < e && *lt != '<') lt++;
            if (in_v && lt > p) { for (const uc *q = p; q < lt && vl < 250; q++) vb[vl++] = (char)*q; }
            if (lt >= e) break;
            const uc *gt = lt; while (gt < e && *gt != '>') gt++; if (gt >= e) break;
            const uc *t = lt + 1; int close = 0; if (*t == '/') { close = 1; t++; }
            const uc *te = t; while (te < gt && *te != ' ' && *te != '/') te++; int tl = (int)(te - t); const uc *at = te; int al = (int)(gt - te);
            if (tag_is(t, tl, "c") && !close) { is_s = attr_has(at, al, "t=\"s\""); vl = 0; }
            else if ((tag_is(t, tl, "v") || tag_is(t, tl, "t")) ) { in_v = !close && gt[-1] != '/'; }
            else if (tag_is(t, tl, "c") && close) { vb[vl] = 0; if (is_s) { int k = 0; for (int i = 0; i < vl; i++) k = k * 10 + vb[i] - '0'; const char *sv = k >= 0 && k < nss ? SS[k] : ""; tb_put(sv, ustrlen(sv)); } else xml_text((const uc *)vb, vl); tb_put("   |   ", 7); vl = 0; }
            else if (tag_is(t, tl, "row") && close) { while (tbl >= 7 && mem_eq((const uc *)tb + tbl - 7, "   |   ", 7)) tbl -= 7; block_add(BL_ROW, 0, 0); rows++; }
            p = gt + 1;
        }
    }
}
static void parse_rtf(const uc *d, int n) {
    int depth = 0, skip_depth = -1;
    for (int i = 0; i < n; i++) {
        uc c = d[i];
        if (c == '{') { depth++; continue; } if (c == '}') { if (depth == skip_depth) skip_depth = -1; depth--; continue; }
        if (skip_depth >= 0) continue;
        if (c == '\\') {
            int j = i + 1; char w[32]; int wl = 0; while (j < n && ((d[j] >= 'a' && d[j] <= 'z') || (d[j] >= 'A' && d[j] <= 'Z')) && wl < 31) w[wl++] = (char)d[j++]; w[wl] = 0;
            if (!wl && j < n) { if (d[j] == '\'' && j + 2 < n) { int v = hexd(d[j + 1]) * 16 + hexd(d[j + 2]); tb_putc(v >= 128 && v < 160 ? WIN128[v - 128] : v); i = j + 2; continue; } if (d[j] == '*') skip_depth = depth; i = j; continue; }
            int num = 0, neg = 0, hasn = 0; if (j < n && d[j] == '-') { neg = 1; j++; } while (j < n && d[j] >= '0' && d[j] <= '9') { num = num * 10 + d[j++] - '0'; hasn = 1; } if (j < n && d[j] == ' ') j++;
            if (!ustrcmp_(w, "par") || !ustrcmp_(w, "line")) block_add(BL_P, 0, 0);
            else if (!ustrcmp_(w, "tab")) tb_put("    ", 4);
            else if (!ustrcmp_(w, "u") && hasn) { tb_putc(neg ? num + 65536 : num); if (j < n && d[j] == '?') j++; }
            else if (!ustrcmp_(w, "fonttbl") || !ustrcmp_(w, "colortbl") || !ustrcmp_(w, "stylesheet") || !ustrcmp_(w, "info") || !ustrcmp_(w, "pict")) skip_depth = depth;
            i = j - 1; continue;
        }
        if (c == '\r' || c == '\n') continue;
        tb_put((const char *)&d[i], 1);
    }
    block_add(BL_P, 0, 0);
}

// ======================================================================================
// La app
// ======================================================================================
#define PCACHE 4
struct pc { int page, w, h; u32 *px; u64 used; };
struct viewer {
    int node, kind, npages; char name[64], msg[160];
    float zoom;                                         // 1 = ajustar al ancho
    int scroll, total_h, lastw;
    int *ph;                                            // alto de cada página (px) al ancho actual
    struct pc cache[PCACHE];
    const uc *data; int size;
};
static struct viewer *V;
static void cache_clear(struct viewer *v) { for (int i = 0; i < PCACHE; i++) { free(v->cache[i].px); v->cache[i].px = 0; v->cache[i].page = -1; } }
static void doc_close(struct viewer *v) {
    cache_clear(v); free(v->ph); v->ph = 0; arena_free(); blocks_reset(); nfc = 0; npg = 0; nob = 0; OB = 0; PG = 0; nze = 0; v->npages = 0;
}

// Páginas de un documento de texto: las tarjetas son páginas; el texto seguido se parte cada tanto
static int *pg_first; static int npgt;                  // primer bloque de cada página (documentos de texto)
static int blk_px(int kind) { return kind == BL_TITLE ? 34 : kind == BL_H1 ? 27 : kind == BL_H2 ? 21 : kind == BL_NOTE ? 13 : kind == BL_ROW ? 14 : 16; }
// Coloca el texto de un bloque con letras de verdad, partiendo líneas; draw=0 solo mide
static int flow_block(struct cv *c, const struct block *b, int x0, int y, int wmax, int draw) {
    int px = blk_px(b->kind); int face = bf_face(b->kind == BL_ROW || b->kind == BL_MONO ? 2 : 0, b->bold || b->kind == BL_H1 || b->kind == BL_H2 || b->kind == BL_TITLE, 0);
    int asc, desc, lh; bf_metrics(face, px, &asc, &desc, &lh); lh = lh * 13 / 10 > px + 4 ? lh * 13 / 10 : px + 4;
    u32 col = b->kind == BL_NOTE ? 0x8A8F98 : b->kind == BL_H1 || b->kind == BL_TITLE ? 0x1A1C20 : 0x24262B;
    const char *t = b->t; int n = b->tl, i = 0; int lines = 0;
    while (i < n) {
        // cuántas letras caben en la línea (por palabras)
        int j = i, lastsp = -1; float wsum = 0;
        while (j < n) {
            int cp = (u8)t[j], k = 1; if (cp >= 0xF0) { cp = ((cp & 7) << 18) | ((t[j + 1] & 63) << 12) | ((t[j + 2] & 63) << 6) | (t[j + 3] & 63); k = 4; } else if (cp >= 0xE0) { cp = ((cp & 15) << 12) | ((t[j + 1] & 63) << 6) | (t[j + 2] & 63); k = 3; } else if (cp >= 0xC0) { cp = ((cp & 31) << 6) | (t[j + 1] & 63); k = 2; }
            const struct bglyph *g = bf_glyph(face, px, cp); float a = g ? g->adv64 / 64.f : px * 0.5f;
            if (wsum + a > wmax && j > i) break;
            if (cp == ' ') lastsp = j;
            wsum += a; j += k;
        }
        int end = j; if (j < n && lastsp > i) end = lastsp + 1;
        if (draw) {
            float xx = (float)x0; int base = y + asc;
            for (int q = i; q < end; ) {
                int cp = (u8)t[q], k = 1; if (cp >= 0xF0) { cp = ((cp & 7) << 18) | ((t[q + 1] & 63) << 12) | ((t[q + 2] & 63) << 6) | (t[q + 3] & 63); k = 4; } else if (cp >= 0xE0) { cp = ((cp & 15) << 12) | ((t[q + 1] & 63) << 6) | (t[q + 2] & 63); k = 3; } else if (cp >= 0xC0) { cp = ((cp & 31) << 6) | (t[q + 1] & 63); k = 2; }
                const struct bglyph *g = bf_glyph(face, px, cp);
                if (g) { if (g->bmp && cp > 32) for (int yy = 0; yy < g->h; yy++) for (int xxx = 0; xxx < g->w; xxx++) { int a = g->bmp[yy * g->w + xxx]; if (a) blendpx(c, (int)xx + g->xoff + xxx, base + g->yoff + yy, col, a); } xx += g->adv64 / 64.f; }
                q += k;
            }
        }
        y += lh; lines++; i = end; while (i < n && t[i] == ' ') i++;
        if (lines > 4000) break;
    }
    if (!n) y += lh;
    return y + (b->kind == BL_H1 || b->kind == BL_TITLE ? 10 : b->kind == BL_ROW ? 2 : 8);
}
#define DOC_W 760                                       // ancho de la hoja de texto (como un A4 en pantalla)
#define DOC_PAD 56
static void text_pages(void) {                          // trocea los bloques en páginas
    free(pg_first); pg_first = malloc((unsigned long)(nbk + 2) * sizeof(int)); npgt = 0; if (!pg_first) return;
    struct cv dummy = { 0, 0, 0 }; int y = DOC_PAD;
    for (int i = 0; i < nbk; i++) {
        int h = flow_block(&dummy, &BK[i], DOC_PAD, 0, DOC_W - 2 * DOC_PAD, 0);
        if (i == 0 || BK[i].card || y + h > DOC_W * 1414 / 1000 - DOC_PAD) { pg_first[npgt++] = i; y = DOC_PAD; }
        y += h;
    }
    if (!npgt) pg_first[npgt++] = 0;
    pg_first[npgt] = nbk;
}
static int text_page_h(int pg) {                        // alto de una página de texto (px a ancho DOC_W)
    struct cv dummy = { 0, 0, 0 }; int y = DOC_PAD;
    for (int i = pg_first[pg]; i < pg_first[pg + 1]; i++) y = flow_block(&dummy, &BK[i], DOC_PAD, y, DOC_W - 2 * DOC_PAD, 0);
    int card = BK && nbk && BK[pg_first[pg]].card;
    int minh = card ? DOC_W * 9 / 16 : DOC_W * 1414 / 1000;
    if (!card && pg + 1 < npgt) return minh;
    return y + DOC_PAD > minh ? y + DOC_PAD : minh;
}
static void text_render(int pg, u32 *px, int W, int H) {
    // se pinta a tamaño DOC_W y se escala al ancho pedido
    int h0 = text_page_h(pg);
    u32 *tmp = malloc((unsigned long)DOC_W * h0 * 4); if (!tmp) return;
    for (long i = 0; i < (long)DOC_W * h0; i++) tmp[i] = 0xFFFFFF;
    struct cv c = { tmp, DOC_W, h0 }; int y = DOC_PAD;
    for (int i = pg_first[pg]; i < pg_first[pg + 1]; i++) y = flow_block(&c, &BK[i], DOC_PAD, y, DOC_W - 2 * DOC_PAD, 1);
    for (int yy = 0; yy < H; yy++) { int sy = (int)((long)yy * h0 / H); if (sy >= h0) sy = h0 - 1; for (int xx = 0; xx < W; xx++) px[(long)yy * W + xx] = tmp[(long)sy * DOC_W + (long)xx * DOC_W / W]; }
    free(tmp);
}

static int page_w_px(struct viewer *v, int avail) { int w = (int)(avail * v->zoom); if (w > 3000) w = 3000; if (w < 200) w = 200; return w; }
static int page_h_for(struct viewer *v, int pg, int w) {
    if (v->kind == FK_PDF) { struct page *P = &PG[pg]; float pw = P->x1 - P->x0, ph = P->y1 - P->y0; if (P->rot == 90 || P->rot == 270) { float t = pw; pw = ph; ph = t; } return (int)(w * ph / pw); }
    return (int)((long)text_page_h(pg) * w / DOC_W);
}
static void relayout(struct viewer *v, int avail) {
    int w = page_w_px(v, avail); if (w == v->lastw && v->ph) return;
    free(v->ph); v->ph = malloc((unsigned long)(v->npages + 1) * sizeof(int)); v->total_h = 16; if (!v->ph) return;
    for (int i = 0; i < v->npages; i++) { v->ph[i] = page_h_for(v, i, w); v->total_h += v->ph[i] + 16; }
    v->lastw = w; cache_clear(v);
}
static u32 *page_px(struct viewer *v, int pg, int w, int h) {
    static u64 tick; tick++;
    for (int i = 0; i < PCACHE; i++) if (v->cache[i].px && v->cache[i].page == pg && v->cache[i].w == w && v->cache[i].h == h) { v->cache[i].used = tick; return v->cache[i].px; }
    int k = 0; for (int i = 1; i < PCACHE; i++) if (!v->cache[i].px || v->cache[i].used < v->cache[k].used) k = !v->cache[k].px ? k : i;
    for (int i = 0; i < PCACHE; i++) if (!v->cache[i].px) { k = i; break; }
    free(v->cache[k].px); v->cache[k].px = malloc((unsigned long)w * h * 4); if (!v->cache[k].px) return 0;
    if (v->kind == FK_PDF) pdf_render(pg, v->cache[k].px, w, h); else text_render(pg, v->cache[k].px, w, h);
    v->cache[k].page = pg; v->cache[k].w = w; v->cache[k].h = h; v->cache[k].used = tick;
    return v->cache[k].px;
}

static void load_doc(struct viewer *v, int node) {
    doc_close(v); v->node = node; v->scroll = 0; v->zoom = 1; v->lastw = 0; v->msg[0] = 0;
    struct fnode *f = fs_node(node); if (!f) { ustrcpy(v->msg, "El archivo ya no existe.", 160); return; }
    ustrcpy(v->name, f->name, 64); v->data = (const uc *)f->data; v->size = f->size; v->kind = file_kind(f);
    const uc *d = v->data; int n = v->size;
    if (!d || n <= 0) { ustrcpy(v->msg, "El archivo está vacío.", 160); return; }
    if (v->kind == FK_PDF) {
        if (pdf_open(d, n)) { ustrcpy(v->msg, "Bega no ha podido leer este PDF (puede estar dañado o protegido).", 160); return; }
        v->npages = npg; return;
    }
    if (v->kind >= FK_DOCX && v->kind <= FK_ZIP) {
        if (zip_open(d, n)) { ustrcpy(v->msg, "No es un archivo comprimido válido.", 160); return; }
        int L; const uc *x;
        if (v->kind == FK_DOCX) { x = zip_file("word/document.xml", &L); if (x) parse_wordml(x, L, 0, 0); }
        else if (v->kind == FK_PPTX) { for (int s = 1; s <= 500; s++) { char nm[48] = "ppt/slides/slide"; char z[12]; ustrcat(nm, itoa_u(z, (u64)s), 48); ustrcat(nm, ".xml", 48); x = zip_file(nm, &L); if (!x) break; parse_slide(x, L, s); } }
        else if (v->kind == FK_XLSX) parse_xlsx();
        else if (v->kind == FK_ODT || v->kind == FK_ODP) { x = zip_file("content.xml", &L); if (x) parse_wordml(x, L, 1, v->kind == FK_ODP); }
        else if (v->kind == FK_ODS) { x = zip_file("content.xml", &L); if (x) parse_ods(x, L); }
        else {                                            // ZIP: la lista
            tbl = 0; tb_put("Contenido del archivo comprimido", 32); block_add(BL_H1, 1, 0);
            for (int i = 0; i < nze && i < 3000; i++) { tbl = 0; tb_put((const char *)ZE[i].name, ZE[i].nl); char z[16]; tb_put("   ·   ", 7); const char *kb = itoa_u(z, (u64)((ZE[i].usize + 1023) / 1024)); tb_put(kb, ustrlen(kb)); tb_put(" KB", 3); block_add(BL_ROW, 0, 0); }
        }
        if (!nbk) { tbl = 0; const char *m = "Este documento no tiene texto que Bega sepa leer."; tb_put(m, ustrlen(m)); block_add(BL_P, 0, 0); }
    } else if (v->kind == FK_RTF) parse_rtf(d, n);
    else {
        tbl = 0; const char *m = "Bega todavía no sabe abrir este tipo de archivo"; tb_put(m, ustrlen(m)); block_add(BL_H1, 1, 0);
        char b[96] = "Ocupa "; char z[16]; ustrcat(b, itoa_u(z, (u64)((n + 1023) / 1024)), 96); ustrcat(b, " KB. Empieza así:", 96); tbl = 0; tb_put(b, ustrlen(b)); block_add(BL_P, 0, 0);
        tbl = 0; for (int i = 0; i < n && i < 256; i++) { const char *hx = "0123456789abcdef"; char h2[3] = { hx[d[i] >> 4], hx[d[i] & 15], ' ' }; tb_put(h2, 3); if (i % 16 == 15) block_add(BL_MONO, 0, 0); } block_add(BL_MONO, 0, 0);
    }
    text_pages(); v->npages = npgt;
}

void viewer_open(struct win *w) {
    if (!w->state) { struct viewer *v = w->state = ui_alloc(sizeof(struct viewer)); v->node = -1; v->zoom = 1; for (int i = 0; i < PCACHE; i++) v->cache[i].page = -1; }
    V = w->state;
}
#define VT_H 48
static void vbtn(Surf *s, int x, int y, int w, const char *t) { rrect(s, x, y, w, 30, 15, C_PANEL2, 255); text_c(s, &F16, x + w / 2, y + 6, t, C_TXT); }
static int cur_page(struct viewer *v) { int y = 16, mid = v->scroll + 200; for (int i = 0; i < v->npages; i++) { if (mid < y + v->ph[i] + 16) return i; y += v->ph[i] + 16; } return v->npages - 1; }
void viewer_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct viewer *v = w->state; if (!v) return;
    fill(s, x, y, ww, hh, C_BG);
    // barra
    fill(s, x, y, ww, VT_H, C_PANEL); fill(s, x, y + VT_H - 1, ww, 1, C_LINE);
    text(s, &B16, x + 16, y + 15, v->node >= 0 ? v->name : "Visor", C_TXT);
    if (v->npages > 0) {
        int bx = x + ww - 16 - 3 * 44 - 96;
        vbtn(s, bx, y + 9, 40, "−"); vbtn(s, bx + 44, y + 9, 40, "+"); vbtn(s, bx + 88, y + 9, 96, "Ajustar");
        char b[48], z[12]; ustrcpy(b, "Página ", 48); ustrcat(b, itoa_u(z, (u64)(v->ph ? cur_page(v) + 1 : 1)), 48); ustrcat(b, " de ", 48); ustrcat(b, itoa_u(z, (u64)v->npages), 48);
        text(s, &F16, bx - 16 - text_w(&F16, b), y + 15, b, C_TXT2);
    }
    int cy = y + VT_H, ch = hh - VT_H;
    if (v->node < 0) { text_c(s, &F16, x + ww / 2, cy + ch / 2 - 10, "Abre un archivo desde Archivos o desde una descarga.", C_TXT2); return; }
    if (v->msg[0] && v->npages <= 0) { text_c(s, &F16, x + ww / 2, cy + ch / 2 - 10, v->msg, C_TXT2); return; }
    relayout(v, ww - 48); if (!v->ph) return;
    int pw = v->lastw, maxs = v->total_h - ch; if (maxs < 0) maxs = 0; if (v->scroll > maxs) v->scroll = maxs; if (v->scroll < 0) v->scroll = 0;
    s_clip(s, x, cy, x + ww, cy + ch);
    int py = cy + 16 - v->scroll, px0 = x + (ww - pw) / 2; if (pw > ww - 16) px0 = x + 8;
    for (int i = 0; i < v->npages; i++) {
        int h = v->ph[i];
        if (py + h >= cy && py < cy + ch) {
            shadow(s, px0, py, pw, h, 2, 10, 60);
            u32 *pxs = page_px(v, i, pw, h);
            if (pxs) for (int yy = py > cy ? py : cy; yy < py + h && yy < cy + ch && yy < s->cy1; yy++) { u32 *dst = s->px + (long)yy * s->stride; const u32 *src = pxs + (long)(yy - py) * pw;
                for (int xx = px0 > s->cx0 ? px0 : s->cx0; xx < px0 + pw && xx < s->cx1; xx++) dst[xx] = src[xx - px0]; }
            else fill(s, px0, py, pw, h, 0xFFFFFF);
        }
        py += h + 16; if (py > cy + ch) break;
    }
    // barra de desplazamiento
    if (maxs > 0) { int th = ch * ch / v->total_h; if (th < 30) th = 30; int ty = cy + (int)((long)(ch - th) * v->scroll / maxs); rrect(s, x + ww - 8, ty, 5, th, 2, C_TXT3, 160); }
    s_noclip(s);
}
static void zoom_by(struct viewer *v, float f) { int mid = v->scroll; float old = v->zoom; v->zoom *= f; if (v->zoom < 0.3f) v->zoom = 0.3f; if (v->zoom > 3) v->zoom = 3; v->scroll = (int)(mid * v->zoom / old); }
void viewer_key(struct win *w, int cp, int code) {
    struct viewer *v = w->state; if (!v) return;
    int page = w->h - 38 - VT_H - 40;
    if (code == K_DOWN) v->scroll += 60; else if (code == K_UP) v->scroll -= 60;
    else if (code == 109 || cp == ' ') v->scroll += page; else if (code == 104) v->scroll -= page;
    else if (code == 102) v->scroll = 0; else if (code == 107) v->scroll = 1 << 28;
    else if (code == K_RIGHT && v->ph) { int y = 16, c = cur_page(v); for (int i = 0; i <= c && i < v->npages; i++) y += v->ph[i] + 16; v->scroll = y - 16; }
    else if (code == K_LEFT && v->ph) { int y = 16, c = cur_page(v) - 1; for (int i = 0; i < c; i++) y += v->ph[i] + 16; v->scroll = c >= 0 ? y - 16 : 0; }
    else if (cp == '+' || cp == '=') zoom_by(v, 1.25f); else if (cp == '-') zoom_by(v, 0.8f); else if (cp == '0') { v->zoom = 1; }
    else if (code == K_ESC) { extern void win_close(int); win_close(APP_VIEWER); return; }
    if (v->scroll < 0) v->scroll = 0;
    damage_win(w);
}
void viewer_click(struct win *w, int x, int y) {
    struct viewer *v = w->state; if (!v) return;
    if (y < VT_H && v->npages > 0) { int ww = w->w - 2, bx = ww - 16 - 3 * 44 - 96;
        if (x >= bx && x < bx + 40) zoom_by(v, 0.8f); else if (x >= bx + 44 && x < bx + 84) zoom_by(v, 1.25f); else if (x >= bx + 88 && x < bx + 184) v->zoom = 1; damage_win(w); }
}
void viewer_scroll(struct win *w, int d) { struct viewer *v = w->state; if (!v) return; v->scroll += d * 90; if (v->scroll < 0) v->scroll = 0; damage_win(w); }
void viewer_open_node(int node) {
    win_open(APP_VIEWER);
    if (V) { load_doc(V, node); }
}

// ======================================================================================
// Abrir cualquier archivo: cada uno con su app
// ======================================================================================
void file_open_node(int node) {
    struct fnode *f = fs_node(node); if (!f) return;
    int k = file_kind(f);
    if (k == FK_DIR) files_reveal(node);
    else if (k == FK_TEXT) editor_open_node(node);
    else if (k == FK_IMAGE) photos_open_node(node);
    else if (k == FK_AUDIO) music_open_node(node);
    else viewer_open_node(node);
}
#ifdef VIEWER_HOSTTEST
#include <stdio.h>
int vh_render(int pg, int W, const char *out) {
    struct viewer *v = V; if (!v) return -1; fprintf(stderr, "kind %d pages %d msg '%s'\n", v->kind, v->npages, v->msg); if (pg >= v->npages) return -1;
    int h = page_h_for(v, pg, W); u32 *px = page_px(v, pg, W, h); if (!px) return -1;
    FILE *f = fopen(out, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, h); for (long i = 0; i < (long)W * h; i++) { unsigned char c3[3] = { px[i] >> 16, px[i] >> 8, px[i] }; fwrite(c3, 1, 3, f); } fclose(f); return 0;
}
#endif
