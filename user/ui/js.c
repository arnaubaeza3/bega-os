// Bega OS — «BegaScript»: un intérprete de JavaScript propio, pequeño. Creado por Arnau.
//
// Qué entiende:
//   var/let/const, function (también anónimas y flecha), return, if/else,
//   while, do-while, for(;;), for...of / for...in, break/continue, try/catch, throw,
//   objetos {a:1}, arrays [1,2], ., [], llamadas, new Date(), operadores
//   aritméticos, de comparación, lógicos, ?:, ++/--, +=..., typeof, template `${}`.
//   Librería: console.log, Math (floor, ceil, round, max, min, abs, random, pow),
//   parseInt, String, Number, JSON.stringify; cadenas (length, toUpperCase,
//   toLowerCase, indexOf, includes, slice, substring, split, trim, replace,
//   charAt, startsWith, endsWith, repeat); arrays (push, pop, length, join,
//   indexOf, includes, slice, map, filter, forEach, reverse); Object.keys.
//   Página: document.write, document.title, document.getElementById(id) con
//   innerHTML/textContent, alert.
// Límites honestos: los números son ENTEROS (Bega todavía no deja usar la unidad
// de coma flotante a los programas), no hay prototipos ni clases, ni eventos,
// ni temporizadores, y hay un tope de pasos para que un bucle infinito no
// congele la interfaz. Las webs grandes (YouTube, Gmail...) necesitan mucho más.
#include "js.h"

// ---------------- memoria: una zona que se vacía en cada ejecución ----------------
#define POOL (10 * 1024 * 1024)
static u8 pool[POOL]; static long used; static int oom;
static void *jalloc(long n) {
    n = (n + 7) & ~7L;
    if (used + n > POOL) { oom = 1; return 0; }
    void *p = pool + used; used += n;
    u8 *b = p; for (long i = 0; i < n; i++) b[i] = 0;
    return p;
}
static int ncmp(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (a[i] != b[i]) return 1; return 0; }
static int jslen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void mcpy(void *d, const void *s, long n) { u8 *a = d; const u8 *b = s; while (n-- > 0) *a++ = *b++; }

// ---------------- valores ----------------
enum { V_UNDEF, V_NULL, V_BOOL, V_NUM, V_STR, V_OBJ, V_FUNC, V_NAT };
struct jstr { int len; char c[1]; };
struct prop { struct jstr *k; struct val *v; };
typedef struct val { int t; union { long long n; struct jstr *s; struct jobj *o; struct jfun *f; struct jnat *x; }; } val;
struct jobj { int n, cap; struct jstr **k; val *v; int arr; val *a; int alen, acap; int host; };
struct node;
struct env { struct env *up; int n, cap; struct jstr **k; val *v; };
struct jfun { struct node *params, *body; struct env *clo; int uargs; };
struct jnat { int id; val self; };

static val U = { V_UNDEF };
static val mknum(long long n) { val v = { V_NUM }; v.n = n; return v; }
static val mkbool(int b) { val v = { V_BOOL }; v.n = b != 0; return v; }
static struct jstr *jstr(const char *s, int n) {
    if (n < 0) n = 0;
    struct jstr *j = jalloc((long)sizeof(struct jstr) + n + 1);
    if (!j) { static struct jstr e; return &e; }
    j->len = n; mcpy(j->c, s, n); j->c[n] = 0; return j;
}
static val mkstr(const char *s, int n) { val v = { V_STR }; v.s = jstr(s, n); return v; }
static val mkcstr(const char *s) { return mkstr(s, jslen(s)); }
static struct jobj *newobj(int arr) { struct jobj *o = jalloc(sizeof *o); if (o) o->arr = arr; return o; }
static val mkobj(struct jobj *o) { val v = { V_OBJ }; v.o = o; if (!o) v.t = V_NULL; return v; }
static int seqs(struct jstr *a, const char *b) { int l = jslen(b); if (a->len != l) return 0; for (int i = 0; i < l; i++) if (a->c[i] != b[i]) return 0; return 1; }
static int seqj(struct jstr *a, struct jstr *b) { if (a->len != b->len) return 0; for (int i = 0; i < a->len; i++) if (a->c[i] != b->c[i]) return 0; return 1; }

// errores y control de flujo
enum { F_NONE, F_RET, F_BRK, F_CONT, F_THROW };
static int flow; static val flowv; static long steps, max_steps;
static char errmsg[160];
static void throw_err(const char *m) {
    if (flow == F_THROW) return;
    flow = F_THROW; flowv = mkcstr(m);
    int i = 0; for (; m[i] && i < 150; i++) errmsg[i] = m[i]; errmsg[i] = 0;
}

static void oset(struct jobj *o, struct jstr *k, val v) {
    if (!o) return;
    for (int i = 0; i < o->n; i++) if (seqj(o->k[i], k)) { o->v[i] = v; return; }
    if (o->n == o->cap) {
        int nc = o->cap ? o->cap * 2 : 8;
        struct jstr **nk = jalloc((long)nc * sizeof *nk); val *nv = jalloc((long)nc * sizeof *nv);
        if (!nk || !nv) return;
        mcpy(nk, o->k, (long)o->n * sizeof *nk); mcpy(nv, o->v, (long)o->n * sizeof *nv);
        o->k = nk; o->v = nv; o->cap = nc;
    }
    o->k[o->n] = k; o->v[o->n] = v; o->n++;
}
static val *oget(struct jobj *o, struct jstr *k) {
    if (!o) return 0;
    for (int i = 0; i < o->n; i++) if (seqj(o->k[i], k)) return &o->v[i];
    return 0;
}
static void apush(struct jobj *o, val v) {
    if (!o) return;
    if (o->alen == o->acap) {
        int nc = o->acap ? o->acap * 2 : 8; val *na = jalloc((long)nc * sizeof *na);
        if (!na) return;
        mcpy(na, o->a, (long)o->alen * sizeof *na); o->a = na; o->acap = nc;
    }
    o->a[o->alen++] = v;
}

// ---------------- conversión a texto / número / booleano ----------------
static char nbuf[32];
static const char *numtxt(long long n) {
    char t[24]; int k = 0, neg = n < 0; unsigned long long u = neg ? (unsigned long long)(-n) : (unsigned long long)n;
    do { t[k++] = (char)('0' + u % 10); u /= 10; } while (u);
    int i = 0; if (neg) nbuf[i++] = '-'; while (k) nbuf[i++] = t[--k]; nbuf[i] = 0; return nbuf;
}
struct sb { char *p; int n, cap; };
static void sbadd(struct sb *b, const char *s, int n) {
    if (b->n + n + 1 > b->cap) {
        int nc = (b->cap ? b->cap * 2 : 64); while (nc < b->n + n + 1) nc *= 2;
        char *np = jalloc(nc); if (!np) return;
        mcpy(np, b->p, b->n); b->p = np; b->cap = nc;
    }
    mcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
static void tostr_sb(struct sb *b, val v, int depth, int json);
static struct jstr *tostr(val v) {
    if (v.t == V_STR) return v.s;
    struct sb b = { 0, 0, 0 }; tostr_sb(&b, v, 0, 0);
    return jstr(b.p ? b.p : "", b.n);
}
static void tostr_sb(struct sb *b, val v, int depth, int json) {
    switch (v.t) {
    case V_UNDEF: sbadd(b, json ? "null" : "undefined", json ? 4 : 9); break;
    case V_NULL: sbadd(b, "null", 4); break;
    case V_BOOL: sbadd(b, v.n ? "true" : "false", v.n ? 4 : 5); break;
    case V_NUM: { const char *t = numtxt(v.n); sbadd(b, t, jslen(t)); } break;
    case V_STR: if (json) sbadd(b, "\"", 1); sbadd(b, v.s->c, v.s->len); if (json) sbadd(b, "\"", 1); break;
    case V_FUNC: case V_NAT: sbadd(b, "function", 8); break;
    case V_OBJ:
        if (depth > 4) { sbadd(b, "...", 3); break; }
        if (v.o->arr) { if (json) sbadd(b, "[", 1); for (int i = 0; i < v.o->alen; i++) { if (i) sbadd(b, ",", 1); tostr_sb(b, v.o->a[i], depth + 1, json); } if (json) sbadd(b, "]", 1); }
        else if (!json && v.o->host) sbadd(b, "[object HTMLElement]", 20);
        else if (!json) sbadd(b, "[object Object]", 15);
        else { sbadd(b, "{", 1); for (int i = 0; i < v.o->n; i++) { if (i) sbadd(b, ",", 1); sbadd(b, "\"", 1); sbadd(b, v.o->k[i]->c, v.o->k[i]->len); sbadd(b, "\":", 2); tostr_sb(b, v.o->v[i], depth + 1, 1); } sbadd(b, "}", 1); }
        break;
    }
}
static long long tonum(val v) {
    if (v.t == V_NUM || v.t == V_BOOL) return v.n;
    if (v.t == V_STR) {
        const char *p = v.s->c; int neg = 0; long long n = 0;
        while (*p == ' ') p++;
        if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
        while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
        return neg ? -n : n;
    }
    return 0;
}
static int truthy(val v) {
    switch (v.t) { case V_UNDEF: case V_NULL: return 0; case V_BOOL: case V_NUM: return v.n != 0; case V_STR: return v.s->len > 0; default: return 1; }
}
static int strict_eq(val a, val b) {
    if (a.t != b.t) return 0;
    switch (a.t) { case V_UNDEF: case V_NULL: return 1; case V_BOOL: case V_NUM: return a.n == b.n; case V_STR: return seqj(a.s, b.s);
                   case V_OBJ: return a.o == b.o; case V_FUNC: return a.f == b.f; default: return a.x == b.x; }
}
static int loose_eq(val a, val b) {
    if ((a.t == V_UNDEF || a.t == V_NULL) && (b.t == V_UNDEF || b.t == V_NULL)) return 1;
    if (a.t == b.t) return strict_eq(a, b);
    if ((a.t == V_NUM || a.t == V_BOOL || a.t == V_STR) && (b.t == V_NUM || b.t == V_BOOL || b.t == V_STR)) return tonum(a) == tonum(b);
    return 0;
}

// ---------------- analizador léxico ----------------
enum { T_EOF, T_NUM, T_STR, T_TPL, T_ID, T_OP };
struct tok { int t, len; const char *p; long long n; struct jstr *s; int nl; };
static struct tok *tk; static int ntk, pos;
static int is_id(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$' || c >= 0x80; }
static const char *ops3[] = { "===", "!==", "**=", "...", ">>>", "<<=", ">>=", 0 };
static const char *ops2[] = { "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "=>", "?.", "??", "<<", ">>", "**", "|=", "&=", 0 };
static int lex(const char *s, int n) {
    int cap = n / 2 + 16; if (cap > 200000) cap = 200000;
    tk = jalloc((long)cap * sizeof *tk); ntk = 0; if (!tk) return -1;
    int i = 0, nl = 0;
    while (i < n) {
        char c = s[i];
        if (c == '\n') { nl = 1; i++; continue; }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || (u8)c == 0xC2) { i++; continue; }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') { while (i < n && s[i] != '\n') i++; continue; }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        if (c == '<' && i + 3 < n && s[i + 1] == '!' && s[i + 2] == '-' && s[i + 3] == '-') { while (i < n && s[i] != '\n') i++; continue; }
        if (ntk >= cap - 1) return -1;
        struct tok *t = &tk[ntk]; t->p = s + i; t->nl = nl; nl = 0;
        if (c >= '0' && c <= '9') {
            long long v = 0;
            if (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X')) { i += 2; while (i < n) { int d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : (s[i] | 32) >= 'a' && (s[i] | 32) <= 'f' ? (s[i] | 32) - 'a' + 10 : -1; if (d < 0) break; v = v * 16 + d; i++; } }
            else { while (i < n && s[i] >= '0' && s[i] <= '9') v = v * 10 + (s[i++] - '0'); if (i < n && s[i] == '.') { i++; while (i < n && s[i] >= '0' && s[i] <= '9') i++; } if (i < n && (s[i] == 'e' || s[i] == 'E')) { i++; if (s[i] == '-' || s[i] == '+') i++; int e = 0; while (i < n && s[i] >= '0' && s[i] <= '9') e = e * 10 + s[i++] - '0'; while (e-- > 0 && v < 1000000000000000LL) v *= 10; } }
            t->t = T_NUM; t->n = v; t->len = (int)(s + i - t->p); ntk++; continue;
        }
        if (c == '"' || c == '\'' || c == '`') {
            char q = c; i++;
            struct sb b = { 0, 0, 0 };
            while (i < n && s[i] != q) {
                if (s[i] == '\\' && i + 1 < n) {
                    char e = s[i + 1]; i += 2;
                    if (e == 'n') sbadd(&b, "\n", 1); else if (e == 't') sbadd(&b, "\t", 1); else if (e == 'r') {}
                    else if (e == 'u' && i + 4 <= n) { int cp = 0; for (int k = 0; k < 4; k++) { char h = s[i + k]; cp = cp * 16 + (h >= '0' && h <= '9' ? h - '0' : (h | 32) - 'a' + 10); } i += 4;
                        char u[3]; if (cp < 0x80) { u[0] = (char)cp; sbadd(&b, u, 1); } else if (cp < 0x800) { u[0] = (char)(0xC0 | cp >> 6); u[1] = (char)(0x80 | (cp & 63)); sbadd(&b, u, 2); } else sbadd(&b, "?", 1); }
                    else if (e == 'x' && i + 2 <= n) { int cp = 0; for (int k = 0; k < 2; k++) { char h = s[i + k]; cp = cp * 16 + (h >= '0' && h <= '9' ? h - '0' : (h | 32) - 'a' + 10); } i += 2; char u = (char)cp; sbadd(&b, &u, 1); }
                    else if (e == '\n') {}
                    else sbadd(&b, &e, 1);
                    continue;
                }
                sbadd(&b, s + i, 1); i++;
            }
            i++;
            t->t = q == '`' ? T_TPL : T_STR; t->s = jstr(b.p ? b.p : "", b.n); t->len = (int)(s + i - t->p); ntk++; continue;
        }
        if (is_id((u8)c)) { while (i < n && is_id((u8)s[i])) i++; t->t = T_ID; t->len = (int)(s + i - t->p); t->s = jstr(t->p, t->len); ntk++; continue; }
        // expresiones regulares: no soportadas; se saltan como cadena vacía si aparecen tras ( , = :
        if (c == '/' && ntk > 0 && tk[ntk - 1].t == T_OP && tk[ntk - 1].len == 1 && (tk[ntk - 1].p[0] == '(' || tk[ntk - 1].p[0] == ',' || tk[ntk - 1].p[0] == '=' || tk[ntk - 1].p[0] == ':' || tk[ntk - 1].p[0] == '[' || tk[ntk - 1].p[0] == '!' || tk[ntk - 1].p[0] == '&' || tk[ntk - 1].p[0] == '|')) {
            i++; while (i < n && s[i] != '/' && s[i] != '\n') { if (s[i] == '\\') i++; else if (s[i] == '[') { while (i < n && s[i] != ']') i++; } i++; }
            i++; while (i < n && is_id((u8)s[i])) i++;
            t->t = T_STR; t->s = jstr("", 0); t->len = (int)(s + i - t->p); ntk++; continue;
        }
        int l = 1;
        for (int k = 0; ops3[k]; k++) if (i + 3 <= n && s[i] == ops3[k][0] && s[i + 1] == ops3[k][1] && s[i + 2] == ops3[k][2]) { l = 3; break; }
        if (l == 1) for (int k = 0; ops2[k]; k++) if (i + 2 <= n && s[i] == ops2[k][0] && s[i + 1] == ops2[k][1]) { l = 2; break; }
        t->t = T_OP; t->len = l; i += l; ntk++;
    }
    tk[ntk].t = T_EOF; tk[ntk].p = s + n; tk[ntk].len = 0; tk[ntk].nl = 1;
    return 0;
}

// ---------------- árbol sintáctico ----------------
enum { N_NUM, N_STR, N_TPL, N_ID, N_ARR, N_OBJ, N_FUNC, N_CALL, N_NEW, N_MEMBER, N_INDEX, N_ASSIGN, N_BIN, N_LOGIC, N_UNARY,
       N_UPDATE, N_COND, N_SEQ, N_VAR, N_IF, N_WHILE, N_DO, N_FOR, N_FORIN, N_RET, N_BRK, N_CONT, N_BLOCK, N_EXPR, N_TRY, N_THROW,
       N_TRUE, N_FALSE, N_NULL, N_UNDEF, N_THIS, N_EMPTY, N_TYPEOF, N_SWITCH, N_CASE };
struct node { int k, op, pre; long long n; struct jstr *s; struct node *a, *b, *c, *d, *next; };
static struct node *mk(int k) { struct node *x = jalloc(sizeof *x); if (!x) { static struct node dummy; dummy.k = N_EMPTY; return &dummy; } x->k = k; return x; }
static int perr; static struct node *cur_fn;
static int isop(const char *o) { struct tok *t = &tk[pos]; int l = jslen(o); return t->t == T_OP && t->len == l && !ncmp(t->p, o, l); }
static int isid(const char *o) { struct tok *t = &tk[pos]; return t->t == T_ID && seqs(t->s, o); }
static int eat(const char *o) { if (isop(o)) { pos++; return 1; } return 0; }
static void expect(const char *o) { if (!eat(o)) { if (!perr) { perr = 1; int i = 0; const char *m = "sintaxis no soportada cerca de: "; for (; m[i]; i++) errmsg[i] = m[i]; for (int k = 0; k < tk[pos].len && k < 30 && i < 150; k++) errmsg[i++] = tk[pos].p[k]; errmsg[i] = 0; } pos = ntk; } }
static struct node *expr(void);
static struct node *assign(void);
static struct node *stmt(void);
static struct node *block_body(void) {               // { ... }
    struct node *b = mk(N_BLOCK), **tail = &b->a;
    expect("{");
    while (!isop("}") && tk[pos].t != T_EOF && !perr) { struct node *s = stmt(); *tail = s; tail = &s->next; if (s->k == N_VAR || (s->k == N_BLOCK && s->op == 1)) b->pre = 1; }
    expect("}");
    return b;
}
static struct node *params(void) {                    // (a, b = 1, ...rest)
    struct node *h = 0, **tail = &h;
    expect("(");
    while (!isop(")") && tk[pos].t != T_EOF && !perr) {
        eat("...");
        if (isop("{") || isop("[")) { int d = 0; do { if (isop("{") || isop("[")) d++; if (isop("}") || isop("]")) d--; pos++; } while (d > 0 && tk[pos].t != T_EOF); continue; }
        struct node *p = mk(N_ID); p->s = tk[pos].s; pos++;
        if (eat("=")) p->a = assign();
        *tail = p; tail = &p->next;
        if (!eat(",")) break;
    }
    expect(")");
    return h;
}
static struct node *func_rest(void) {                 // tras "function [nombre]"
    struct node *f = mk(N_FUNC), *outer = cur_fn; cur_fn = f;
    if (tk[pos].t == T_ID) { f->s = tk[pos].s; pos++; }
    f->a = params(); f->b = block_body();
    cur_fn = outer;
    return f;
}
static int arrow_ahead(void) {                        // ¿(a, b) => ... ?
    if (tk[pos].t == T_ID && tk[pos + 1].t == T_OP && tk[pos + 1].len == 2 && tk[pos + 1].p[0] == '=' && tk[pos + 1].p[1] == '>') return 1;
    if (!isop("(")) return 0;
    int d = 0, i = pos;
    for (; i < ntk; i++) { if (tk[i].t == T_OP && tk[i].len == 1 && tk[i].p[0] == '(') d++; if (tk[i].t == T_OP && tk[i].len == 1 && tk[i].p[0] == ')') { d--; if (!d) break; } }
    return i + 1 < ntk && tk[i + 1].t == T_OP && tk[i + 1].len == 2 && tk[i + 1].p[0] == '=' && tk[i + 1].p[1] == '>';
}
static struct node *arrow(void) {
    struct node *f = mk(N_FUNC);
    if (tk[pos].t == T_ID) { struct node *p = mk(N_ID); p->s = tk[pos].s; pos++; f->a = p; }
    else f->a = params();
    expect("=>");
    if (isop("{")) f->b = block_body();
    else { struct node *r = mk(N_RET); r->a = assign(); struct node *b = mk(N_BLOCK); b->a = r; f->b = b; }
    return f;
}
static struct node *primary(void) {
    struct tok *t = &tk[pos];
    if (t->t == T_NUM) { pos++; struct node *x = mk(N_NUM); x->n = t->n; return x; }
    if (t->t == T_STR) { pos++; struct node *x = mk(N_STR); x->s = t->s; return x; }
    if (t->t == T_TPL) {                                  // `hola ${nombre}`
        pos++;
        struct node *x = mk(N_TPL), **tail = &x->a;
        struct jstr *s = t->s; int i = 0, st = 0;
        while (i <= s->len) {
            if (i == s->len || (s->c[i] == '$' && i + 1 < s->len && s->c[i + 1] == '{')) {
                struct node *lit = mk(N_STR); lit->s = jstr(s->c + st, i - st); *tail = lit; tail = &lit->next;
                if (i == s->len) break;
                int d = 1, j = i + 2; while (j < s->len && d) { if (s->c[j] == '{') d++; else if (s->c[j] == '}') d--; j++; }
                // analizar la expresión interior con un léxico propio
                struct tok *otk = tk; int ontk = ntk, opos = pos;
                if (lex(s->c + i + 2, j - 1 - (i + 2)) == 0) { pos = 0; struct node *e = expr(); *tail = e; tail = &e->next; }
                tk = otk; ntk = ontk; pos = opos;
                i = j; st = j; continue;
            }
            i++;
        }
        return x;
    }
    if (t->t == T_ID) {
        if (seqs(t->s, "function")) { pos++; return func_rest(); }
        if (seqs(t->s, "true")) { pos++; return mk(N_TRUE); }
        if (seqs(t->s, "false")) { pos++; return mk(N_FALSE); }
        if (seqs(t->s, "null")) { pos++; return mk(N_NULL); }
        if (seqs(t->s, "undefined")) { pos++; return mk(N_UNDEF); }
        if (seqs(t->s, "this")) { pos++; return mk(N_THIS); }
        if (seqs(t->s, "new")) {
            pos++; struct node *x = mk(N_NEW); x->a = primary();
            while (eat(".")) { struct node *m = mk(N_MEMBER); m->a = x->a; m->s = tk[pos].s; pos++; x->a = m; }
            if (isop("(")) { pos++; struct node **tail = &x->b; while (!isop(")") && !perr && tk[pos].t != T_EOF) { struct node *e = assign(); *tail = e; tail = &e->next; if (!eat(",")) break; } expect(")"); }
            return x;
        }
        if (arrow_ahead()) return arrow();
        pos++; struct node *x = mk(N_ID); x->s = t->s;
        if (cur_fn && seqs(t->s, "arguments")) cur_fn->op = 1;      // esta función usa "arguments"
        return x;
    }
    if (isop("(")) {
        if (arrow_ahead()) return arrow();
        pos++; struct node *e = expr(); expect(")"); return e;
    }
    if (isop("[")) {
        pos++; struct node *x = mk(N_ARR), **tail = &x->a;
        while (!isop("]") && !perr && tk[pos].t != T_EOF) { eat("..."); struct node *e = assign(); *tail = e; tail = &e->next; if (!eat(",")) break; }
        expect("]"); return x;
    }
    if (isop("{")) {
        pos++; struct node *x = mk(N_OBJ), **tail = &x->a;
        while (!isop("}") && !perr && tk[pos].t != T_EOF) {
            struct node *p = mk(N_STR);
            if (tk[pos].t == T_NUM) { p->s = jstr(numtxt(tk[pos].n), jslen(numtxt(tk[pos].n))); pos++; }
            else if (isop("[")) { pos++; struct node *k = assign(); expect("]"); p->s = k->k == N_STR ? k->s : jstr("?", 1); }
            else { p->s = tk[pos].s ? tk[pos].s : jstr("", 0); pos++; }
            if (isop("(")) { struct node *f = mk(N_FUNC); f->a = params(); f->b = block_body(); p->a = f; }   // método corto
            else if (eat(":")) p->a = assign();
            else { struct node *id = mk(N_ID); id->s = p->s; p->a = id; }
            *tail = p; tail = &p->next;
            if (!eat(",")) break;
        }
        expect("}"); return x;
    }
    expect("una expresión");
    return mk(N_UNDEF);
}
static struct node *postfix(void) {
    struct node *x = primary();
    for (;;) {
        if (isop(".") || isop("?.")) { pos++; if (isop("(")) continue; struct node *m = mk(N_MEMBER); m->a = x; m->s = tk[pos].s ? tk[pos].s : jstr("", 0); pos++; x = m; continue; }
        if (isop("[")) { pos++; struct node *m = mk(N_INDEX); m->a = x; m->b = expr(); expect("]"); x = m; continue; }
        if (isop("(")) {
            pos++; struct node *c = mk(N_CALL), **tail = &c->b; c->a = x;
            while (!isop(")") && !perr && tk[pos].t != T_EOF) { eat("..."); struct node *e = assign(); *tail = e; tail = &e->next; if (!eat(",")) break; }
            expect(")"); x = c; continue;
        }
        if (tk[pos].t == T_TPL) { struct node *c = mk(N_CALL); c->a = x; c->b = primary(); x = c; continue; }
        if ((isop("++") || isop("--")) && !tk[pos].nl) { struct node *u = mk(N_UPDATE); u->op = tk[pos].p[0]; u->a = x; pos++; x = u; continue; }
        return x;
    }
}
static struct node *unary(void) {
    if (isop("!") || isop("-") || isop("+") || isop("~")) { struct node *u = mk(N_UNARY); u->op = tk[pos].p[0]; pos++; u->a = unary(); return u; }
    if (isop("++") || isop("--")) { struct node *u = mk(N_UPDATE); u->op = tk[pos].p[0]; u->pre = 1; pos++; u->a = unary(); return u; }
    if (isid("typeof")) { pos++; struct node *u = mk(N_TYPEOF); u->a = unary(); return u; }
    if (isid("void") || isid("delete")) { pos++; struct node *u = mk(N_UNARY); u->op = 'v'; u->a = unary(); return u; }
    return postfix();
}
static int prec(int *op) {                              // precedencia del operador binario actual
    struct tok *t = &tk[pos];
    if (t->t == T_ID) { if (seqs(t->s, "instanceof") || seqs(t->s, "in")) { *op = 'I'; return 7; } return 0; }
    if (t->t != T_OP) return 0;
    char a = t->p[0], b = t->len > 1 ? t->p[1] : 0, c = t->len > 2 ? t->p[2] : 0;
    if (t->len == 2 && a == '|' && b == '|') { *op = 'o'; return 1; }
    if (t->len == 2 && a == '?' && b == '?') { *op = 'q'; return 1; }
    if (t->len == 2 && a == '&' && b == '&') { *op = 'a'; return 2; }
    if (t->len == 1 && a == '|') { *op = '|'; return 3; }
    if (t->len == 1 && a == '^') { *op = '^'; return 4; }
    if (t->len == 1 && a == '&') { *op = '&'; return 5; }
    if (t->len == 3 && a == '=' && c == '=') { *op = 'E'; return 6; }
    if (t->len == 3 && a == '!' && c == '=') { *op = 'N'; return 6; }
    if (t->len == 2 && a == '=' && b == '=') { *op = 'e'; return 6; }
    if (t->len == 2 && a == '!' && b == '=') { *op = 'n'; return 6; }
    if (t->len == 1 && a == '<') { *op = '<'; return 7; }
    if (t->len == 1 && a == '>') { *op = '>'; return 7; }
    if (t->len == 2 && a == '<' && b == '=') { *op = 'l'; return 7; }
    if (t->len == 2 && a == '>' && b == '=') { *op = 'g'; return 7; }
    if (t->len == 2 && a == '<' && b == '<') { *op = 'L'; return 8; }
    if (t->len == 2 && a == '>' && b == '>') { *op = 'R'; return 8; }
    if (t->len == 1 && (a == '+' || a == '-')) { *op = a; return 9; }
    if (t->len == 1 && (a == '*' || a == '/' || a == '%')) { *op = a; return 10; }
    if (t->len == 2 && a == '*' && b == '*') { *op = 'P'; return 11; }
    return 0;
}
static struct node *binary(int minp) {
    struct node *l = unary();
    for (;;) {
        int op, p = prec(&op);
        if (!p || p < minp) return l;
        pos++;
        struct node *r = binary(p + 1);
        struct node *b = mk(op == 'o' || op == 'a' || op == 'q' ? N_LOGIC : N_BIN); b->op = op; b->a = l; b->b = r; l = b;
    }
}
static struct node *assign(void) {
    struct node *l = binary(1);
    if (isop("?")) { pos++; struct node *c = mk(N_COND); c->a = l; c->b = assign(); expect(":"); c->c = assign(); return c; }
    struct tok *t = &tk[pos];
    if (t->t == T_OP && t->p[t->len - 1] == '=' && !(t->len == 2 && (t->p[0] == '=' || t->p[0] == '!' || t->p[0] == '<' || t->p[0] == '>')) && !(t->len == 3)) {
        struct node *a = mk(N_ASSIGN); a->op = t->len == 1 ? '=' : t->p[0]; pos++;
        a->a = l; a->b = assign(); return a;
    }
    return l;
}
static struct node *expr(void) {
    struct node *e = assign();
    if (isop(",")) { struct node *s = mk(N_SEQ), **tail = &s->a; *tail = e; tail = &e->next; while (eat(",")) { struct node *x = assign(); *tail = x; tail = &x->next; } return s; }
    return e;
}
static void semi(void) { eat(";"); }
static struct node *vardecl(void) {                    // var a = 1, b;
    struct node *h = 0, **tail = &h;
    do {
        if (isop("{") || isop("[")) {                        // destructuración: no soportada, se salta
            int d = 0; do { if (isop("{") || isop("[")) d++; if (isop("}") || isop("]")) d--; pos++; } while (d > 0 && tk[pos].t != T_EOF);
            if (eat("=")) assign();
            continue;
        }
        struct node *v = mk(N_VAR); v->s = tk[pos].s; pos++;
        if (eat("=")) v->a = assign();
        *tail = v; tail = &v->next;
    } while (eat(","));
    struct node *b = mk(N_BLOCK); b->a = h; b->op = 1;    // op=1: no crea ámbito nuevo
    return b;
}
static struct node *stmt(void) {
    if (perr) { pos = ntk; return mk(N_EMPTY); }
    steps++;
    if (isop("{")) return block_body();
    if (eat(";")) return mk(N_EMPTY);
    if (isid("var") || isid("let") || isid("const")) { pos++; struct node *d = vardecl(); semi(); return d; }
    if (isid("function")) { pos++; struct node *f = func_rest(); struct node *v = mk(N_VAR); v->s = f->s; v->a = f; v->op = 1; return v; }
    if (isid("async")) { pos++; return stmt(); }
    if (isid("if")) { pos++; struct node *x = mk(N_IF); expect("("); x->a = expr(); expect(")"); x->b = stmt(); if (isid("else")) { pos++; x->c = stmt(); } return x; }
    if (isid("while")) { pos++; struct node *x = mk(N_WHILE); expect("("); x->a = expr(); expect(")"); x->b = stmt(); return x; }
    if (isid("do")) { pos++; struct node *x = mk(N_DO); x->b = stmt(); if (isid("while")) pos++; expect("("); x->a = expr(); expect(")"); semi(); return x; }
    if (isid("for")) {
        pos++; expect("(");
        int decl = isid("var") || isid("let") || isid("const");
        if (decl && tk[pos + 1].t == T_ID && tk[pos + 2].t == T_ID && (seqs(tk[pos + 2].s, "of") || seqs(tk[pos + 2].s, "in"))) {
            struct node *x = mk(N_FORIN); x->s = tk[pos + 1].s; x->op = seqs(tk[pos + 2].s, "of"); pos += 3;
            x->a = expr(); expect(")"); x->b = stmt(); return x;
        }
        struct node *x = mk(N_FOR);
        if (!isop(";")) { if (decl) { pos++; x->a = vardecl(); } else { struct node *e = mk(N_EXPR); e->a = expr(); x->a = e; } }
        expect(";");
        if (!isop(";")) x->b = expr();
        expect(";");
        if (!isop(")")) x->c = expr();
        expect(")"); x->d = stmt(); return x;
    }
    if (isid("return")) { pos++; struct node *x = mk(N_RET); if (!isop(";") && !isop("}") && !tk[pos].nl) x->a = expr(); semi(); return x; }
    if (isid("break")) { pos++; if (tk[pos].t == T_ID && !tk[pos].nl) pos++; semi(); return mk(N_BRK); }
    if (isid("continue")) { pos++; if (tk[pos].t == T_ID && !tk[pos].nl) pos++; semi(); return mk(N_CONT); }
    if (isid("throw")) { pos++; struct node *x = mk(N_THROW); x->a = expr(); semi(); return x; }
    if (isid("try")) {
        pos++; struct node *x = mk(N_TRY); x->a = block_body();
        if (isid("catch")) { pos++; if (eat("(")) { if (tk[pos].t == T_ID) { x->s = tk[pos].s; pos++; } expect(")"); } x->b = block_body(); }
        if (isid("finally")) { pos++; x->c = block_body(); }
        return x;
    }
    if (isid("switch")) {
        pos++; struct node *x = mk(N_SWITCH); expect("("); x->a = expr(); expect(")"); expect("{");
        struct node **tail = &x->b;
        while (!isop("}") && !perr && tk[pos].t != T_EOF) {
            struct node *c = mk(N_CASE);
            if (isid("case")) { pos++; c->a = expr(); } else { if (isid("default")) pos++; c->op = 1; }
            expect(":");
            struct node **st = &c->b;
            while (!isid("case") && !isid("default") && !isop("}") && !perr && tk[pos].t != T_EOF) { struct node *s = stmt(); *st = s; st = &s->next; }
            *tail = c; tail = &c->next;
        }
        expect("}"); return x;
    }
    if (isid("class") || isid("import") || isid("export")) { perr = 1; const char *m = "clases y módulos aún no soportados"; int i = 0; for (; m[i]; i++) errmsg[i] = m[i]; errmsg[i] = 0; pos = ntk; return mk(N_EMPTY); }
    struct node *x = mk(N_EXPR); x->a = expr(); semi();
    if (!perr && tk[pos].t != T_EOF && !tk[pos].nl && !isop("}") && tk[pos - 1].t != T_OP) expect(";");
    return x;
}

// ---------------- entorno ----------------
static struct env *global; static struct jobj *gobj_document, *gobj_math, *gobj_console, *gobj_json, *gobj_object;
static struct env *newenv(struct env *up) { struct env *e = jalloc(sizeof *e); if (e) e->up = up; return e; }
static void def(struct env *e, struct jstr *k, val v) {
    if (!e) return;
    for (int i = 0; i < e->n; i++) if (seqj(e->k[i], k)) { e->v[i] = v; return; }
    if (e->n == e->cap) {
        int nc = e->cap ? e->cap * 2 : 4;
        struct jstr **nk = jalloc((long)nc * sizeof *nk); val *nv = jalloc((long)nc * sizeof *nv);
        if (!nk || !nv) return;
        mcpy(nk, e->k, (long)e->n * sizeof *nk); mcpy(nv, e->v, (long)e->n * sizeof *nv);
        e->k = nk; e->v = nv; e->cap = nc;
    }
    e->k[e->n] = k; e->v[e->n] = v; e->n++;
}
static val *lookup(struct env *e, struct jstr *k) {
    for (; e; e = e->up) for (int i = 0; i < e->n; i++) if (seqj(e->k[i], k)) return &e->v[i];
    return 0;
}

// ---------------- la página ----------------
static struct js_host *host;
static val mknat(int id, val self) { val v = { V_NAT }; v.x = jalloc(sizeof(struct jnat)); if (v.x) { v.x->id = id; v.x->self = self; } return v; }
enum { NA_LOG = 1, NA_WRITE, NA_GETEL, NA_ALERT, NA_FLOOR, NA_CEIL, NA_ROUND, NA_MAX, NA_MIN, NA_ABS, NA_RANDOM, NA_POW,
       NA_PARSEINT, NA_STRING, NA_NUMBER, NA_STRINGIFY, NA_KEYS, NA_DATE_YEAR, NA_DATE_MONTH, NA_DATE_DAY, NA_DATE_HOURS, NA_DATE_MIN,
       NA_DATE_NOW, NA_ISARRAY, NA_QUERY, NA_SETTIMEOUT, NA_ADDEVENT,
       NA_S_UPPER = 100, NA_S_LOWER, NA_S_INDEXOF, NA_S_INCLUDES, NA_S_SLICE, NA_S_SUBSTRING, NA_S_SPLIT, NA_S_TRIM, NA_S_REPLACE,
       NA_S_CHARAT, NA_S_STARTS, NA_S_ENDS, NA_S_REPEAT, NA_S_TOSTRING,
       NA_A_PUSH = 200, NA_A_POP, NA_A_JOIN, NA_A_INDEXOF, NA_A_INCLUDES, NA_A_SLICE, NA_A_MAP, NA_A_FILTER, NA_A_FOREACH, NA_A_REVERSE, NA_A_SHIFT };
static val call(val f, val self, val *args, int n);

static val element(const char *id, int n) {
    struct jobj *o = newobj(0); if (!o) return U;
    o->host = 1;
    oset(o, jstr("id", 2), mkstr(id, n));
    return mkobj(o);
}
// La web cambia un elemento: se guarda el cambio para rehacer el HTML
static void host_set(struct jobj *el, struct jstr *prop, val v) {
    val *id = oget(el, jstr("id", 2));
    if (!id || id->t != V_STR || !host) return;
    int text = seqs(prop, "textContent") || seqs(prop, "innerText");
    if (!text && !seqs(prop, "innerHTML")) return;
    struct jstr *s = tostr(v);
    if (host->nedits < JS_MAXEDITS) {
        struct js_edit *e = &host->edits[host->nedits++];
        int k = 0; for (; k < id->s->len && k < 63; k++) e->id[k] = id->s->c[k]; e->id[k] = 0;
        e->html = s->c; e->len = s->len; e->text = text;
    }
}

// ---------------- evaluación ----------------
static val eval(struct node *x, struct env *e, val self);
static void exec(struct node *x, struct env *e, val self);
static val getprop(val o, struct jstr *k) {
    if (o.t == V_STR) {
        if (seqs(k, "length")) return mknum(o.s->len);
        static const char *sm[] = { "toUpperCase", "toLowerCase", "indexOf", "includes", "slice", "substring", "split", "trim", "replace", "charAt", "startsWith", "endsWith", "repeat", "toString", 0 };
        for (int i = 0; sm[i]; i++) if (seqs(k, sm[i])) return mknat(NA_S_UPPER + i, o);
        return U;
    }
    if (o.t == V_NUM && seqs(k, "toString")) return mknat(NA_S_TOSTRING, o);
    if (o.t != V_OBJ) { if (o.t == V_UNDEF || o.t == V_NULL) { char m[96] = "no se puede leer «"; int l = jslen(m); for (int i = 0; i < k->len && l < 80; i++) m[l++] = k->c[i]; m[l] = 0; mcpy(m + l, "» de undefined", 16); throw_err(m); } return U; }
    if (o.o->arr) {
        if (seqs(k, "length")) return mknum(o.o->alen);
        static const char *am[] = { "push", "pop", "join", "indexOf", "includes", "slice", "map", "filter", "forEach", "reverse", "shift", 0 };
        for (int i = 0; am[i]; i++) if (seqs(k, am[i])) return mknat(NA_A_PUSH + i, o);
        long long idx = 0; int num = k->len > 0; for (int i = 0; i < k->len; i++) { if (k->c[i] < '0' || k->c[i] > '9') { num = 0; break; } idx = idx * 10 + k->c[i] - '0'; }
        if (num) return idx < o.o->alen ? o.o->a[idx] : U;
    }
    val *v = oget(o.o, k);
    if (v) return *v;
    if (o.o->host && (seqs(k, "innerHTML") || seqs(k, "textContent"))) return mkcstr("");
    if (o.o->host && seqs(k, "addEventListener")) return mknat(NA_ADDEVENT, o);
    if (o.o->host && seqs(k, "style")) { struct jobj *st = newobj(0); oset(o.o, k, mkobj(st)); return mkobj(st); }
    if (seqs(k, "hasOwnProperty")) return mknat(NA_KEYS, o);
    return U;
}
static void setprop(val o, struct jstr *k, val v) {
    if (o.t != V_OBJ) { if (o.t == V_UNDEF || o.t == V_NULL) throw_err("no se puede escribir en undefined"); return; }
    if (o.o->arr) {
        long long idx = 0; int num = k->len > 0; for (int i = 0; i < k->len; i++) { if (k->c[i] < '0' || k->c[i] > '9') { num = 0; break; } idx = idx * 10 + k->c[i] - '0'; }
        if (num && idx < 1000000) { while (o.o->alen <= idx && !oom) apush(o.o, U); if (idx < o.o->alen) o.o->a[idx] = v; return; }
        if (seqs(k, "length")) { long long l = tonum(v); if (l < o.o->alen && l >= 0) o.o->alen = (int)l; return; }
    }
    if (o.o == gobj_document && seqs(k, "title") && host) { struct jstr *s = tostr(v); int i = 0; for (; i < s->len && i < 119; i++) host->title[i] = s->c[i]; host->title[i] = 0; return; }
    if (o.o->host) host_set(o.o, k, v);
    oset(o.o, k, v);
}
static struct jstr *keyof(val k) { return tostr(k); }
static val ref_get(struct node *x, struct env *e, val self) { return eval(x, e, self); }
static void ref_set(struct node *x, struct env *e, val self, val v) {
    if (x->k == N_ID) { val *p = lookup(e, x->s); if (p) *p = v; else def(global, x->s, v); }
    else if (x->k == N_MEMBER) { val o = eval(x->a, e, self); if (flow) return; setprop(o, x->s, v); }
    else if (x->k == N_INDEX) { val o = eval(x->a, e, self); if (flow) return; val k = eval(x->b, e, self); if (flow) return; setprop(o, keyof(k), v); }
}
static val arith(int op, val a, val b) {
    if (op == '+') {
        if (a.t == V_STR || b.t == V_STR || a.t == V_OBJ || b.t == V_OBJ) {
            struct jstr *x = tostr(a), *y = tostr(b);
            struct jstr *r = jstr("", 0); r = jalloc((long)sizeof(struct jstr) + x->len + y->len + 1);
            if (!r) return mkcstr("");
            r->len = x->len + y->len; mcpy(r->c, x->c, x->len); mcpy(r->c + x->len, y->c, y->len); r->c[r->len] = 0;
            val v = { V_STR }; v.s = r; return v;
        }
        return mknum(tonum(a) + tonum(b));
    }
    long long p = tonum(a), q = tonum(b);
    switch (op) {
    case '-': return mknum(p - q); case '*': return mknum(p * q);
    case '/': if (!q) return mknum(0); return mknum(p / q);
    case '%': if (!q) return mknum(0); return mknum(p % q);
    case 'P': { long long r = 1; for (long long i = 0; i < q && i < 63; i++) r *= p; return mknum(r); }
    case '|': return mknum(p | q); case '&': return mknum(p & q); case '^': return mknum(p ^ q);
    case 'L': return mknum(p << (q & 63)); case 'R': return mknum(p >> (q & 63));
    }
    return U;
}
static int compare(val a, val b) {                      // <0, 0, >0
    if (a.t == V_STR && b.t == V_STR) { int n = a.s->len < b.s->len ? a.s->len : b.s->len; for (int i = 0; i < n; i++) if (a.s->c[i] != b.s->c[i]) return (u8)a.s->c[i] - (u8)b.s->c[i]; return a.s->len - b.s->len; }
    long long p = tonum(a), q = tonum(b); return p < q ? -1 : p > q;
}
static val eval(struct node *x, struct env *e, val self) {
    if (flow || !x) return U;
    if (++steps > max_steps) { throw_err("demasiados pasos (¿bucle infinito?)"); return U; }
    if (oom) { throw_err("sin memoria para el script"); return U; }
    switch (x->k) {
    case N_NUM: return mknum(x->n);
    case N_STR: { val v = { V_STR }; v.s = x->s; return v; }
    case N_TRUE: return mkbool(1); case N_FALSE: return mkbool(0); case N_NULL: { val v = { V_NULL }; return v; }
    case N_UNDEF: return U; case N_THIS: return self;
    case N_TPL: { struct sb b = { 0, 0, 0 }; for (struct node *p = x->a; p; p = p->next) { val v = eval(p, e, self); struct jstr *s = tostr(v); sbadd(&b, s->c, s->len); } return mkstr(b.p ? b.p : "", b.n); }
    case N_ID: { val *p = lookup(e, x->s); if (p) return *p; char m[96] = ""; int l = 0; for (int i = 0; i < x->s->len && l < 60; i++) m[l++] = x->s->c[i]; mcpy(m + l, " no está definido", 19); throw_err(m); return U; }
    case N_ARR: { struct jobj *o = newobj(1); for (struct node *p = x->a; p; p = p->next) { val v = eval(p, e, self); if (flow) return U; apush(o, v); } return mkobj(o); }
    case N_OBJ: { struct jobj *o = newobj(0); for (struct node *p = x->a; p; p = p->next) { val v = eval(p->a, e, self); if (flow) return U; oset(o, p->s, v); } return mkobj(o); }
    case N_FUNC: { val v = { V_FUNC }; v.f = jalloc(sizeof(struct jfun)); if (v.f) { v.f->params = x->a; v.f->body = x->b; v.f->clo = e; v.f->uargs = x->op; } return v; }
    case N_MEMBER: { val o = eval(x->a, e, self); if (flow) return U; return getprop(o, x->s); }
    case N_INDEX: { val o = eval(x->a, e, self); if (flow) return U; val k = eval(x->b, e, self); if (flow) return U;
                    if (o.t == V_OBJ && o.o->arr && k.t == V_NUM) return k.n >= 0 && k.n < o.o->alen ? o.o->a[k.n] : U;
                    if (o.t == V_STR && k.t == V_NUM) return k.n >= 0 && k.n < o.s->len ? mkstr(o.s->c + k.n, 1) : U;
                    return getprop(o, keyof(k)); }
    case N_CALL: case N_NEW: {
        val fself = U, f;
        if (x->k == N_NEW && x->a->k == N_ID && seqs(x->a->s, "Date")) {                       // new Date()
            struct jobj *d = newobj(0);
            oset(d, jstr("getFullYear", 11), mknat(NA_DATE_YEAR, U)); oset(d, jstr("getMonth", 8), mknat(NA_DATE_MONTH, U));
            oset(d, jstr("getDate", 7), mknat(NA_DATE_DAY, U)); oset(d, jstr("getHours", 8), mknat(NA_DATE_HOURS, U));
            oset(d, jstr("getMinutes", 10), mknat(NA_DATE_MIN, U)); oset(d, jstr("getTime", 7), mknat(NA_DATE_NOW, U));
            return mkobj(d);
        }
        if (x->k == N_NEW && x->a->k == N_ID && (seqs(x->a->s, "Array") || seqs(x->a->s, "Object"))) return mkobj(newobj(seqs(x->a->s, "Array")));
        if (x->a->k == N_MEMBER) { fself = eval(x->a->a, e, self); if (flow) return U; f = getprop(fself, x->a->s); }
        else if (x->a->k == N_INDEX) { fself = eval(x->a->a, e, self); if (flow) return U; val k = eval(x->a->b, e, self); if (flow) return U; f = getprop(fself, keyof(k)); }
        else f = eval(x->a, e, self);
        if (flow) return U;
        val args[16]; int n = 0;
        for (struct node *p = x->b; p && n < 16; p = p->next) { args[n++] = eval(p, e, self); if (flow) return U; }
        if (x->k == N_NEW && f.t == V_FUNC) { struct jobj *o = newobj(0); val ov = mkobj(o); call(f, ov, args, n); if (flow == F_RET) flow = F_NONE; return ov; }
        if (f.t != V_FUNC && f.t != V_NAT) {
            char m[96] = "no es una función: "; int l = jslen(m);
            struct node *nm = x->a; struct jstr *s = nm->k == N_MEMBER || nm->k == N_ID ? nm->s : 0;
            if (s) for (int i = 0; i < s->len && l < 90; i++) m[l++] = s->c[i];
            m[l] = 0; throw_err(m); return U;
        }
        return call(f, fself, args, n);
    }
    case N_ASSIGN: {
        val v = eval(x->b, e, self); if (flow) return U;
        if (x->op != '=') { val old = ref_get(x->a, e, self); if (flow) return U; v = arith(x->op == '*' && 0 ? 'P' : x->op, old, v); }
        ref_set(x->a, e, self, v); return v;
    }
    case N_UPDATE: {
        val old = ref_get(x->a, e, self); if (flow) return U;
        val nv = mknum(tonum(old) + (x->op == '+' ? 1 : -1));
        ref_set(x->a, e, self, nv); return x->pre ? nv : mknum(tonum(old));
    }
    case N_LOGIC: {
        val a = eval(x->a, e, self); if (flow) return U;
        if (x->op == 'o') return truthy(a) ? a : eval(x->b, e, self);
        if (x->op == 'a') return truthy(a) ? eval(x->b, e, self) : a;
        return (a.t == V_UNDEF || a.t == V_NULL) ? eval(x->b, e, self) : a;
    }
    case N_BIN: {
        val a = eval(x->a, e, self); if (flow) return U; val b = eval(x->b, e, self); if (flow) return U;
        switch (x->op) {
        case 'E': return mkbool(strict_eq(a, b)); case 'N': return mkbool(!strict_eq(a, b));
        case 'e': return mkbool(loose_eq(a, b)); case 'n': return mkbool(!loose_eq(a, b));
        case '<': return mkbool(compare(a, b) < 0); case '>': return mkbool(compare(a, b) > 0);
        case 'l': return mkbool(compare(a, b) <= 0); case 'g': return mkbool(compare(a, b) >= 0);
        case 'I': if (b.t == V_OBJ && a.t == V_STR) return mkbool(oget(b.o, a.s) != 0); return mkbool(0);
        }
        return arith(x->op, a, b);
    }
    case N_UNARY: {
        val a = eval(x->a, e, self); if (flow) return U;
        if (x->op == '!') return mkbool(!truthy(a));
        if (x->op == '-') return mknum(-tonum(a));
        if (x->op == '+') return mknum(tonum(a));
        if (x->op == '~') return mknum(~tonum(a));
        return U;
    }
    case N_TYPEOF: {
        val a = U; if (x->a->k == N_ID) { val *p = lookup(e, x->a->s); if (p) a = *p; } else { a = eval(x->a, e, self); if (flow) return U; }
        static const char *tn[] = { "undefined", "object", "boolean", "number", "string", "object", "function", "function" };
        return mkcstr(tn[a.t]);
    }
    case N_COND: { val c = eval(x->a, e, self); if (flow) return U; return truthy(c) ? eval(x->b, e, self) : eval(x->c, e, self); }
    case N_SEQ: { val v = U; for (struct node *p = x->a; p; p = p->next) { v = eval(p, e, self); if (flow) return U; } return v; }
    }
    return U;
}
static void hoist(struct node *b, struct env *e) {        // las funciones se pueden usar antes de declararlas
    for (struct node *s = b; s; s = s->next)
        if (s->k == N_VAR && s->op == 1 && s->a && s->a->k == N_FUNC) { val f = eval(s->a, e, U); def(e, s->s, f); }
}
static void exec(struct node *x, struct env *e, val self) {
    if (flow || !x) return;
    if (++steps > max_steps) { throw_err("demasiados pasos (¿bucle infinito?)"); return; }
    switch (x->k) {
    case N_EMPTY: return;
    case N_EXPR: eval(x->a, e, self); return;
    case N_VAR: { if (x->op == 1 && x->a && x->a->k == N_FUNC) { if (!lookup(e, x->s)) def(e, x->s, eval(x->a, e, self)); return; }
                  val v = x->a ? eval(x->a, e, self) : U; if (flow) return; def(e, x->s, v); return; }
    case N_BLOCK: { struct env *ne = (x->op == 1 || !x->pre) ? e : newenv(e); if (x->op != 1) hoist(x->a, ne); for (struct node *s = x->a; s && !flow; s = s->next) exec(s, ne, self); return; }
    case N_IF: { val c = eval(x->a, e, self); if (flow) return; if (truthy(c)) exec(x->b, e, self); else if (x->c) exec(x->c, e, self); return; }
    case N_WHILE: case N_DO: {
        int first = x->k == N_DO;
        for (;;) {
            if (!first) { val c = eval(x->a, e, self); if (flow || !truthy(c)) return; }
            first = 0;
            exec(x->b, e, self);
            if (flow == F_BRK) { flow = F_NONE; return; }
            if (flow == F_CONT) flow = F_NONE;
            if (flow) return;
        }
    }
    case N_FOR: {
        struct env *ne = newenv(e);
        if (x->a) exec(x->a, ne, self);
        for (;;) {
            if (flow) return;
            if (x->b) { val c = eval(x->b, ne, self); if (flow || !truthy(c)) return; }
            exec(x->d, ne, self);
            if (flow == F_BRK) { flow = F_NONE; return; }
            if (flow == F_CONT) flow = F_NONE;
            if (flow) return;
            if (x->c) eval(x->c, ne, self);
        }
    }
    case N_FORIN: {
        val o = eval(x->a, e, self); if (flow) return;
        struct env *ne = newenv(e);
        int n = o.t == V_OBJ ? (o.o->arr ? o.o->alen : o.o->n) : o.t == V_STR ? o.s->len : 0;
        for (int i = 0; i < n; i++) {
            val v;
            if (o.t == V_STR) v = x->op ? mkstr(o.s->c + i, 1) : mknum(i);
            else if (o.o->arr) v = x->op ? o.o->a[i] : mkcstr(numtxt(i));
            else { val kv = { V_STR }; kv.s = o.o->k[i]; v = x->op ? o.o->v[i] : kv; }
            def(ne, x->s, v);
            exec(x->b, ne, self);
            if (flow == F_BRK) { flow = F_NONE; return; }
            if (flow == F_CONT) flow = F_NONE;
            if (flow) return;
        }
        return;
    }
    case N_RET: { val v = x->a ? eval(x->a, e, self) : U; if (flow) return; flow = F_RET; flowv = v; return; }
    case N_BRK: flow = F_BRK; return;
    case N_CONT: flow = F_CONT; return;
    case N_THROW: { val v = eval(x->a, e, self); if (flow) return; flow = F_THROW; flowv = v; struct jstr *s = tostr(v); int i = 0; for (; i < s->len && i < 150; i++) errmsg[i] = s->c[i]; errmsg[i] = 0; return; }
    case N_TRY: {
        exec(x->a, e, self);
        if (flow == F_THROW && x->b) {
            if (steps > max_steps) return;                       // el tope de pasos no se puede atrapar
            val err = flowv; flow = F_NONE;
            struct env *ne = newenv(e); if (x->s) { struct jobj *eo = newobj(0); oset(eo, jstr("message", 7), err); def(ne, x->s, err.t == V_STR ? mkobj(eo) : err); }
            exec(x->b, ne, self);
        }
        if (x->c) { int f = flow; val fv = flowv; flow = F_NONE; exec(x->c, e, self); if (!flow) { flow = f; flowv = fv; } }
        return;
    }
    case N_SWITCH: {
        val v = eval(x->a, e, self); if (flow) return;
        int on = 0; struct env *ne = newenv(e);
        for (int pass = 0; pass < 2 && !on; pass++)
            for (struct node *c = x->b; c; c = c->next) {
                if (!on) { if (pass == 0 && !c->op) { val cv = eval(c->a, e, self); if (flow) return; if (strict_eq(v, cv)) on = 1; } else if (pass == 1 && c->op) on = 1; }
                if (on) { for (struct node *s = c->b; s && !flow; s = s->next) exec(s, ne, self); if (flow == F_BRK) { flow = F_NONE; return; } if (flow) return; }
            }
        return;
    }
    }
}

static val call(val f, val self, val *args, int n) {
    if (f.t == V_FUNC) {
        struct env *ne = newenv(f.f->clo);
        int i = 0;
        for (struct node *p = f.f->params; p; p = p->next, i++) {
            val v = i < n ? args[i] : U;
            if (v.t == V_UNDEF && p->a) v = eval(p->a, ne, self);
            def(ne, p->s, v);
        }
        if (f.f->uargs) { struct jobj *ao = newobj(1); for (int k = 0; k < n; k++) apush(ao, args[k]); def(ne, jstr("arguments", 9), mkobj(ao)); }
        hoist(f.f->body->a, ne);
        for (struct node *s = f.f->body->a; s && !flow; s = s->next) exec(s, ne, self);
        if (flow == F_RET) { flow = F_NONE; return flowv; }
        if (flow == F_BRK || flow == F_CONT) flow = F_NONE;
        return U;
    }
    if (f.t != V_NAT || !f.x) return U;
    val s = f.x->self, a0 = n > 0 ? args[0] : U, a1 = n > 1 ? args[1] : U;
    switch (f.x->id) {
    case NA_LOG: {
        struct sb b = { 0, 0, 0 };
        for (int i = 0; i < n; i++) { if (i) sbadd(&b, " ", 1); tostr_sb(&b, args[i], 0, args[i].t == V_OBJ); }
        if (host && b.p) { int room = JS_OUTMAX - host->outlen - 2; int k = b.n < room ? b.n : room; if (k > 0) { mcpy(host->out + host->outlen, b.p, k); host->outlen += k; host->out[host->outlen++] = '\n'; host->out[host->outlen] = 0; } }
        return U;
    }
    case NA_WRITE: if (host) for (int i = 0; i < n; i++) { struct jstr *t = tostr(args[i]); if (host->wlen + t->len < JS_WRITEMAX) { mcpy(host->wbuf + host->wlen, t->c, t->len); host->wlen += t->len; host->wbuf[host->wlen] = 0; } } return U;
    case NA_ALERT: if (host) { struct jstr *t = tostr(a0); int i = 0; for (; i < t->len && i < 150; i++) host->alert[i] = t->c[i]; host->alert[i] = 0; } return U;
    case NA_GETEL: { struct jstr *id = tostr(a0); return element(id->c, id->len); }
    case NA_QUERY: { struct jstr *q = tostr(a0); if (q->len > 1 && q->c[0] == '#') return element(q->c + 1, q->len - 1); val nv = { V_NULL }; return nv; }
    case NA_SETTIMEOUT: if (a0.t == V_FUNC) { call(a0, U, 0, 0); if (flow == F_RET) flow = F_NONE; } return mknum(1);   // se ejecuta ya (sin esperar)
    case NA_ADDEVENT: { struct jstr *ev = tostr(a0); if ((seqs(ev, "DOMContentLoaded") || seqs(ev, "load")) && a1.t == V_FUNC) { call(a1, U, 0, 0); if (flow == F_RET) flow = F_NONE; } return U; }
    case NA_FLOOR: case NA_CEIL: case NA_ROUND: return mknum(tonum(a0));
    case NA_ABS: { long long v = tonum(a0); return mknum(v < 0 ? -v : v); }
    case NA_MAX: case NA_MIN: { if (!n) return mknum(0); long long r = tonum(args[0]); for (int i = 1; i < n; i++) { long long v = tonum(args[i]); if (f.x->id == NA_MAX ? v > r : v < r) r = v; } return mknum(r); }
    case NA_RANDOM: { static unsigned long long st = 88172645463325252ull; st ^= st << 13; st ^= st >> 7; st ^= st << 17; return mknum((long long)(st % 2)); }
    case NA_POW: return arith('P', a0, a1);
    case NA_PARSEINT: case NA_NUMBER: return mknum(tonum(a0));
    case NA_STRING: { val v = { V_STR }; v.s = tostr(a0); return v; }
    case NA_STRINGIFY: { struct sb b = { 0, 0, 0 }; tostr_sb(&b, a0, 0, 1); return mkstr(b.p ? b.p : "", b.n); }
    case NA_KEYS: { struct jobj *r = newobj(1); if (a0.t == V_OBJ) { if (a0.o->arr) for (int i = 0; i < a0.o->alen; i++) apush(r, mkcstr(numtxt(i))); else for (int i = 0; i < a0.o->n; i++) { val k = { V_STR }; k.s = a0.o->k[i]; apush(r, k); } } return mkobj(r); }
    case NA_ISARRAY: return mkbool(a0.t == V_OBJ && a0.o->arr);
    case NA_DATE_YEAR: return mknum(host ? host->year : 2026);
    case NA_DATE_MONTH: return mknum(host ? host->month - 1 : 0);
    case NA_DATE_DAY: return mknum(host ? host->day : 1);
    case NA_DATE_HOURS: return mknum(host ? host->hour : 0);
    case NA_DATE_MIN: return mknum(host ? host->minute : 0);
    case NA_DATE_NOW: return mknum(host ? host->epoch_ms : 0);
    }
    if (f.x->id >= NA_S_UPPER && f.x->id < NA_A_PUSH) {          // métodos de cadenas
        struct jstr *t = s.t == V_STR ? s.s : tostr(s); int L = t->len;
        switch (f.x->id) {
        case NA_S_TOSTRING: { val v = { V_STR }; v.s = t; return v; }
        case NA_S_UPPER: case NA_S_LOWER: { val v = mkstr(t->c, L); for (int i = 0; i < L; i++) { char c = v.s->c[i]; if (f.x->id == NA_S_UPPER && c >= 'a' && c <= 'z') v.s->c[i] = (char)(c - 32); if (f.x->id == NA_S_LOWER && c >= 'A' && c <= 'Z') v.s->c[i] = (char)(c + 32); } return v; }
        case NA_S_INDEXOF: case NA_S_INCLUDES: case NA_S_STARTS: case NA_S_ENDS: {
            struct jstr *q = tostr(a0); int found = -1;
            if (f.x->id == NA_S_STARTS) return mkbool(q->len <= L && !ncmp(t->c, q->c, q->len));
            if (f.x->id == NA_S_ENDS) return mkbool(q->len <= L && !ncmp(t->c + L - q->len, q->c, q->len));
            for (int i = 0; i + q->len <= L; i++) if (!ncmp(t->c + i, q->c, q->len)) { found = i; break; }
            return f.x->id == NA_S_INDEXOF ? mknum(found) : mkbool(found >= 0);
        }
        case NA_S_SLICE: case NA_S_SUBSTRING: {
            long long a = n > 0 ? tonum(a0) : 0, b = n > 1 ? tonum(a1) : L;
            if (f.x->id == NA_S_SLICE) { if (a < 0) a += L; if (b < 0) b += L; } else if (a > b) { long long t2 = a; a = b; b = t2; }
            if (a < 0) a = 0; if (b > L) b = L; if (a > b) a = b;
            return mkstr(t->c + a, (int)(b - a));
        }
        case NA_S_CHARAT: { long long i = tonum(a0); return i >= 0 && i < L ? mkstr(t->c + i, 1) : mkcstr(""); }
        case NA_S_TRIM: { int a = 0, b = L; while (a < b && (t->c[a] == ' ' || t->c[a] == '\n' || t->c[a] == '\t')) a++; while (b > a && (t->c[b - 1] == ' ' || t->c[b - 1] == '\n' || t->c[b - 1] == '\t')) b--; return mkstr(t->c + a, b - a); }
        case NA_S_REPEAT: { struct sb b = { 0, 0, 0 }; long long k = tonum(a0); for (long long i = 0; i < k && i < 10000; i++) sbadd(&b, t->c, L); return mkstr(b.p ? b.p : "", b.n); }
        case NA_S_SPLIT: {
            struct jobj *r = newobj(1); struct jstr *sep = tostr(a0);
            if (!sep->len) { for (int i = 0; i < L; i++) apush(r, mkstr(t->c + i, 1)); return mkobj(r); }
            int st = 0; for (int i = 0; i + sep->len <= L; ) { if (!ncmp(t->c + i, sep->c, sep->len)) { apush(r, mkstr(t->c + st, i - st)); i += sep->len; st = i; } else i++; }
            apush(r, mkstr(t->c + st, L - st)); return mkobj(r);
        }
        case NA_S_REPLACE: {
            struct jstr *q = tostr(a0), *w = tostr(a1);
            for (int i = 0; q->len && i + q->len <= L; i++) if (!ncmp(t->c + i, q->c, q->len)) {
                struct sb b = { 0, 0, 0 }; sbadd(&b, t->c, i); sbadd(&b, w->c, w->len); sbadd(&b, t->c + i + q->len, L - i - q->len); return mkstr(b.p ? b.p : "", b.n);
            }
            val v = { V_STR }; v.s = t; return v;
        }
        }
        return U;
    }
    if (s.t != V_OBJ || !s.o->arr) return U;                     // métodos de arrays
    struct jobj *o = s.o;
    switch (f.x->id) {
    case NA_A_PUSH: for (int i = 0; i < n; i++) apush(o, args[i]); return mknum(o->alen);
    case NA_A_POP: return o->alen ? o->a[--o->alen] : U;
    case NA_A_SHIFT: { if (!o->alen) return U; val v = o->a[0]; for (int i = 1; i < o->alen; i++) o->a[i - 1] = o->a[i]; o->alen--; return v; }
    case NA_A_JOIN: { struct jstr *sep = n ? tostr(a0) : jstr(",", 1); struct sb b = { 0, 0, 0 }; for (int i = 0; i < o->alen; i++) { if (i) sbadd(&b, sep->c, sep->len); if (o->a[i].t != V_UNDEF && o->a[i].t != V_NULL) { struct jstr *t = tostr(o->a[i]); sbadd(&b, t->c, t->len); } } return mkstr(b.p ? b.p : "", b.n); }
    case NA_A_INDEXOF: case NA_A_INCLUDES: { int f2 = -1; for (int i = 0; i < o->alen; i++) if (strict_eq(o->a[i], a0)) { f2 = i; break; } return f.x->id == NA_A_INDEXOF ? mknum(f2) : mkbool(f2 >= 0); }
    case NA_A_SLICE: { long long a = n > 0 ? tonum(a0) : 0, b = n > 1 ? tonum(a1) : o->alen; if (a < 0) a += o->alen; if (b < 0) b += o->alen; if (a < 0) a = 0; if (b > o->alen) b = o->alen; struct jobj *r = newobj(1); for (long long i = a; i < b; i++) apush(r, o->a[i]); return mkobj(r); }
    case NA_A_REVERSE: for (int i = 0, j = o->alen - 1; i < j; i++, j--) { val t = o->a[i]; o->a[i] = o->a[j]; o->a[j] = t; } return s;
    case NA_A_MAP: case NA_A_FILTER: case NA_A_FOREACH: {
        struct jobj *r = newobj(1);
        for (int i = 0; i < o->alen && !flow; i++) {
            val av[3] = { o->a[i], mknum(i), s };
            val v = call(a0, U, av, 3);
            if (flow) break;
            if (f.x->id == NA_A_MAP) apush(r, v); else if (f.x->id == NA_A_FILTER && truthy(v)) apush(r, o->a[i]);
        }
        return f.x->id == NA_A_FOREACH ? U : mkobj(r);
    }
    }
    return U;
}

// ---------------- entrada ----------------
static void setup(void) {
    used = 0; oom = 0; flow = 0; steps = 0; errmsg[0] = 0;
    global = newenv(0);
    gobj_console = newobj(0); oset(gobj_console, jstr("log", 3), mknat(NA_LOG, U));
    oset(gobj_console, jstr("error", 5), mknat(NA_LOG, U)); oset(gobj_console, jstr("warn", 4), mknat(NA_LOG, U)); oset(gobj_console, jstr("info", 4), mknat(NA_LOG, U));
    def(global, jstr("console", 7), mkobj(gobj_console));
    gobj_document = newobj(0);
    oset(gobj_document, jstr("write", 5), mknat(NA_WRITE, U)); oset(gobj_document, jstr("writeln", 7), mknat(NA_WRITE, U));
    oset(gobj_document, jstr("getElementById", 14), mknat(NA_GETEL, U)); oset(gobj_document, jstr("querySelector", 13), mknat(NA_QUERY, U));
    oset(gobj_document, jstr("addEventListener", 16), mknat(NA_ADDEVENT, U));
    oset(gobj_document, jstr("title", 5), mkcstr(host ? host->title : ""));
    oset(gobj_document, jstr("body", 4), element("__body", 6));
    oset(gobj_document, jstr("documentElement", 15), element("__html", 6));
    def(global, jstr("document", 8), mkobj(gobj_document));
    struct jobj *win = newobj(0); oset(win, jstr("document", 8), mkobj(gobj_document)); oset(win, jstr("addEventListener", 16), mknat(NA_ADDEVENT, U));
    def(global, jstr("window", 6), mkobj(win)); def(global, jstr("self", 4), mkobj(win)); def(global, jstr("globalThis", 10), mkobj(win));
    def(global, jstr("alert", 5), mknat(NA_ALERT, U));
    def(global, jstr("print", 5), mknat(NA_LOG, U));                    // print("hola"), como en Python
    def(global, jstr("setTimeout", 10), mknat(NA_SETTIMEOUT, U)); def(global, jstr("requestAnimationFrame", 21), mknat(NA_SETTIMEOUT, U));
    gobj_math = newobj(0);
    static const char *mn[] = { "floor", "ceil", "round", "max", "min", "abs", "random", "pow", 0 };
    static const int mi[] = { NA_FLOOR, NA_CEIL, NA_ROUND, NA_MAX, NA_MIN, NA_ABS, NA_RANDOM, NA_POW };
    for (int i = 0; mn[i]; i++) oset(gobj_math, jstr(mn[i], jslen(mn[i])), mknat(mi[i], U));
    oset(gobj_math, jstr("PI", 2), mknum(3));
    def(global, jstr("Math", 4), mkobj(gobj_math));
    def(global, jstr("parseInt", 8), mknat(NA_PARSEINT, U)); def(global, jstr("parseFloat", 10), mknat(NA_PARSEINT, U));
    def(global, jstr("String", 6), mknat(NA_STRING, U)); def(global, jstr("Number", 6), mknat(NA_NUMBER, U));
    gobj_json = newobj(0); oset(gobj_json, jstr("stringify", 9), mknat(NA_STRINGIFY, U)); def(global, jstr("JSON", 4), mkobj(gobj_json));
    gobj_object = newobj(0); oset(gobj_object, jstr("keys", 4), mknat(NA_KEYS, U)); def(global, jstr("Object", 6), mkobj(gobj_object));
    struct jobj *arr = newobj(0); oset(arr, jstr("isArray", 7), mknat(NA_ISARRAY, U)); def(global, jstr("Array", 5), mkobj(arr));
    struct jobj *dt = newobj(0); oset(dt, jstr("now", 3), mknat(NA_DATE_NOW, U)); def(global, jstr("Date", 4), mkobj(dt));
    def(global, jstr("NaN", 3), mknum(0)); def(global, jstr("Infinity", 8), mknum(0x7FFFFFFFFFFFFFFFLL));
}
static int run_src(const char *src, int n, struct js_host *h, int keep) {
    host = h;
    if (!keep || !global) setup();
    max_steps = steps + (h && h->max_steps ? h->max_steps : 2000000);
    flow = F_NONE; perr = 0;
    if (lex(src, n)) { const char *m = "programa demasiado grande"; int i = 0; for (; m[i]; i++) errmsg[i] = m[i]; errmsg[i] = 0; return -1; }
    pos = 0;
    struct node *prog = mk(N_BLOCK), **tail = &prog->a;
    while (tk[pos].t != T_EOF && !perr) { struct node *s = stmt(); *tail = s; tail = &s->next; }
    if (perr) return -1;
    prog->op = 1;
    hoist(prog->a, global);
    exec(prog, global, U);
    if (flow == F_THROW) return -1;
    flow = F_NONE;
    return 0;
}
// Ejecutar un script de la página. 0 bien; <0 error (mensaje en js_error())
int js_run(const char *src, int n, struct js_host *h, int keep_globals) { return run_src(src, n, h, keep_globals); }
const char *js_error(void) { return errmsg; }

// Calculadora/consola: evaluar una expresión y devolver su valor como texto
int js_eval(const char *src, char *out, int max, struct js_host *h) {
    host = h; setup(); max_steps = 2000000; flow = F_NONE; perr = 0;
    if (lex(src, jslen(src))) { mcpy(out, "error", 6); return -1; }
    pos = 0;
    struct node *prog = mk(N_BLOCK), **tail = &prog->a, *last = 0;
    while (tk[pos].t != T_EOF && !perr) { struct node *s = stmt(); *tail = s; tail = &s->next; last = s; }
    if (perr) { int i = 0; for (; errmsg[i] && i < max - 1; i++) out[i] = errmsg[i]; out[i] = 0; return -1; }
    hoist(prog->a, global);
    val result = U;
    for (struct node *s = prog->a; s && !flow; s = s->next) {
        if (s == last && s->k == N_EXPR) result = eval(s->a, global, U);
        else exec(s, global, U);
    }
    if (flow == F_THROW) { const char *p = "Error: "; int i = 0; for (; p[i]; i++) out[i] = p[i]; for (int k = 0; errmsg[k] && i < max - 1; k++) out[i++] = errmsg[k]; out[i] = 0; return -1; }
    struct sb b = { 0, 0, 0 }; tostr_sb(&b, result, 0, result.t == V_OBJ || result.t == V_STR);
    int i = 0; for (; b.p && i < b.n && i < max - 1; i++) out[i] = b.p[i]; out[i] = 0;
    return 0;
}
