// Bega OS — WebAssembly: intérprete propio (MVP + extensiones habituales). Creado por Arnau.
//
// Qué hay: tipos con varios resultados, extensión de signo, conversiones con
// saturación, memoria en bloque (copy/fill/init), tipos de referencia (funcref,
// externref, table.get/set/grow/size/fill), llamadas en cola (return_call).
// Qué no (por ahora): SIMD (v128), hilos/atómicos, excepciones, varias memorias.
#include "wasm.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int32_t i32; typedef int64_t i64;

// ---------------- Memoria: todo se apunta para poder soltarlo de golpe ----------------
typedef struct Blk { struct Blk *next; } Blk;
static Blk *blks;
static void *wa(size_t n) { Blk *b = calloc(1, sizeof(Blk) + n); if (!b) return 0; b->next = blks; blks = b; return b + 1; }
static void *wa_dup(const void *p, size_t n) { void *d = wa(n ? n : 1); if (d && n) memcpy(d, p, n); return d; }
typedef struct MemList { struct MemList *next; WMem *m; } MemList;
static MemList *mems;
void wasm_free_all(void) {
    while (mems) { MemList *n = mems->next; free(mems->m->data); mems = n; }   // los nodos están en blks
    while (blks) { Blk *n = blks->next; free(blks); blks = n; }
}

// ---------------- Lectura del binario ----------------
typedef struct { const u8 *p, *e; int bad; } Rd;
static u8 rb(Rd *r) { if (r->p >= r->e) { r->bad = 1; return 0; } return *r->p++; }
static u64 ruleb(Rd *r, int bits) { u64 v = 0; int s = 0; for (;;) { u8 b = rb(r); if (r->bad) return 0; if (s < 64) v |= (u64)(b & 0x7F) << s; s += 7; if (!(b & 0x80)) break; if (s > bits + 7) { r->bad = 1; return 0; } } return v; }
static i64 rsleb(Rd *r, int bits) { u64 v = 0; int s = 0; u8 b; do { b = rb(r); if (r->bad) return 0; if (s < 64) v |= (u64)(b & 0x7F) << s; s += 7; if (s > bits + 7) { r->bad = 1; return 0; } } while (b & 0x80); if (s < 64 && (b & 0x40)) v |= ~(u64)0 << s; return (i64)v; }   // sin desplazar con signo (comportamiento indefinido en C)
static u32 ru32(Rd *r) { return (u32)ruleb(r, 32); }
static char *rname(Rd *r) { u32 n = ru32(r); if (r->bad || (u64)(r->e - r->p) < n) { r->bad = 1; return 0; } char *s = wa(n + 1); if (!s) { r->bad = 1; return 0; } memcpy(s, r->p, n); s[n] = 0; r->p += n; return s; }

typedef struct WFunc { u32 type; const u8 *body; u32 blen; struct Ins *code; u32 ncode, nlocals, maxh; u8 *ltypes; int state; } WFunc;
typedef struct WElem { u8 mode; u32 table; const u8 *offexpr; u32 n; const u8 **items; u32 *fidx; u8 et; } WElem;   // mode 0 activo, 1 pasivo, 2 declarativo
typedef struct WData { u8 mode; u32 mem; const u8 *offexpr; const u8 *p; u32 n; } WData;
typedef struct WGDef { u8 vt, mut; const u8 *init; } WGDef;
typedef struct WTDef { u8 et; u32 min, max; int hasmax; } WTDef;

struct WModule {
    u8 *bytes; size_t nbytes;
    WType *types; u32 ntypes;
    WImport *imports; u32 nimports, nifunc, nitab, nimem, niglob;
    WFunc *funcs; u32 nfuncs;               // definidas aquí
    WTDef *tables; u32 ntables;
    WTDef *mems; u32 nmems;
    WGDef *globals; u32 nglobals;
    WExport *exports; u32 nexports;
    u32 start; int hasstart;
    WElem *elems; u32 nelems;
    WData *datas; u32 ndatas;
    WCustom *customs; u32 ncustoms;
};
struct WInst {
    WModule *m;
    WFuncInst **funcs; u32 nf;
    WTable **tables; u32 nt;
    WMem **mems; u32 nm;
    WGlobal **globals; u32 ng;
    u8 *edrop, *ddrop;
    WHostCall hc; WShouldStop ss; void *ud;
};

static int is_vt(u8 t) { return t == WV_I32 || t == WV_I64 || t == WV_F32 || t == WV_F64 || t == WV_V128 || t == WV_FUNCREF || t == WV_EXTERNREF; }
WType *wasm_type_new(const u8 *p, u32 np, const u8 *r, u32 nr) { WType *t = wa(sizeof *t); if (!t) return 0; t->np = np; t->nr = nr; t->p = wa_dup(p, np); t->r = wa_dup(r, nr); return t; }
int wasm_type_eq(const WType *a, const WType *b) { return a->np == b->np && a->nr == b->nr && !memcmp(a->p, b->p, a->np) && !memcmp(a->r, b->r, a->nr); }

// expresión constante: se salta hasta «end» (se evalúa al instanciar)
static const u8 *skip_const(Rd *r) {
    const u8 *s = r->p;
    for (int k = 0; k < 64 && !r->bad; k++) {
        u8 op = rb(r);
        switch (op) {
        case 0x0B: return s;
        case 0x41: rsleb(r, 32); break; case 0x42: rsleb(r, 64); break;
        case 0x43: r->p += 4; break; case 0x44: r->p += 8; break;
        case 0x23: case 0xD2: ru32(r); break;
        case 0xD0: rb(r); break;
        case 0x6A: case 0x6B: case 0x6C: case 0x7C: case 0x7D: case 0x7E: break;   // const extendida
        default: r->bad = 1; return 0;
        }
        if (r->p > r->e) { r->bad = 1; return 0; }
    }
    r->bad = 1; return 0;
}
static void limits(Rd *r, u32 *min, u32 *max, int *hasmax) {
    u8 f = rb(r); *min = ru32(r); *hasmax = f & 1; *max = *hasmax ? ru32(r) : 0xFFFFFFFFu;
    if (f & 4) r->bad = 1;                // memory64: no
}

WModule *wasm_parse(const u8 *bytes, size_t n, char *err, int errmax) {
    #define FAIL(msg) do { snprintf(err, (size_t)errmax, "%s", msg); return 0; } while (0)
    if (n < 8 || memcmp(bytes, "\0asm", 4)) FAIL("WebAssembly.Module(): expected magic word 00 61 73 6d");
    if (bytes[4] != 1 || bytes[5] || bytes[6] || bytes[7]) FAIL("WebAssembly.Module(): expected version 01 00 00 00");
    WModule *m = wa(sizeof *m); if (!m) FAIL("sin memoria");
    m->bytes = wa_dup(bytes, n); m->nbytes = n;
    Rd r = { m->bytes + 8, m->bytes + n, 0 };
    u32 *ftypes = 0; u32 nft = 0;
    while (r.p < r.e) {
        u8 id = rb(&r); u32 sz = ru32(&r);
        if (r.bad || (u64)(r.e - r.p) < sz) FAIL("WebAssembly.Module(): sección truncada");
        Rd s = { r.p, r.p + sz, 0 }; r.p += sz;
        switch (id) {
        case 0: { char *nm = rname(&s); if (!nm) break; WCustom *c = wa(sizeof(WCustom) * (m->ncustoms + 1)); if (m->ncustoms) memcpy(c, m->customs, sizeof(WCustom) * m->ncustoms);
                  c[m->ncustoms].name = nm; c[m->ncustoms].p = s.p; c[m->ncustoms].n = (u32)(s.e - s.p); m->customs = c; m->ncustoms++; break; }
        case 1: { m->ntypes = ru32(&s); m->types = wa(sizeof(WType) * (m->ntypes + 1));
                  for (u32 i = 0; i < m->ntypes && !s.bad; i++) {
                      u8 f = rb(&s); if (f != 0x60) FAIL("WebAssembly.Module(): tipo no admitido (GC/rec)");
                      u32 np = ru32(&s); if (np > 10000 || (u64)(s.e - s.p) < np) FAIL("tipo mal formado"); const u8 *pp = s.p; s.p += np;
                      u32 nr = ru32(&s); if (nr > 10000 || (u64)(s.e - s.p) < nr) FAIL("tipo mal formado"); const u8 *pr = s.p; s.p += nr;
                      for (u32 k = 0; k < np; k++) if (!is_vt(pp[k])) FAIL("tipo de valor desconocido");
                      for (u32 k = 0; k < nr; k++) if (!is_vt(pr[k])) FAIL("tipo de valor desconocido");
                      m->types[i].np = np; m->types[i].nr = nr; m->types[i].p = wa_dup(pp, np); m->types[i].r = wa_dup(pr, nr);
                  } break; }
        case 2: { m->nimports = ru32(&s); m->imports = wa(sizeof(WImport) * (m->nimports + 1));
                  for (u32 i = 0; i < m->nimports && !s.bad; i++) {
                      WImport *im = &m->imports[i]; im->mod = rname(&s); im->name = rname(&s); im->kind = rb(&s);
                      if (im->kind == WK_FUNC) { im->type = ru32(&s); if (im->type >= m->ntypes) FAIL("importación con tipo inexistente"); m->nifunc++; }
                      else if (im->kind == WK_TABLE) { im->vt = rb(&s); limits(&s, &im->min, &im->max, &im->hasmax); m->nitab++; }
                      else if (im->kind == WK_MEM) { u8 f = *s.p; if (f & 2) FAIL("WebAssembly.Module(): memoria compartida (hilos) no admitida todavía"); limits(&s, &im->min, &im->max, &im->hasmax); m->nimem++; }
                      else if (im->kind == WK_GLOBAL) { im->vt = rb(&s); im->mut = rb(&s); m->niglob++; }
                      else FAIL("WebAssembly.Module(): tipo de importación no admitido");
                  } break; }
        case 3: { nft = ru32(&s); if (nft > 1000000) FAIL("demasiadas funciones"); ftypes = wa(sizeof(u32) * (nft + 1)); for (u32 i = 0; i < nft; i++) { ftypes[i] = ru32(&s); if (ftypes[i] >= m->ntypes) FAIL("función con tipo inexistente"); } break; }
        case 4: { m->ntables = ru32(&s); m->tables = wa(sizeof(WTDef) * (m->ntables + 1)); for (u32 i = 0; i < m->ntables && !s.bad; i++) { if (*s.p == 0x40) FAIL("tabla con inicializador no admitida"); m->tables[i].et = rb(&s); limits(&s, &m->tables[i].min, &m->tables[i].max, &m->tables[i].hasmax); } break; }
        case 5: { m->nmems = ru32(&s); m->mems = wa(sizeof(WTDef) * (m->nmems + 1)); for (u32 i = 0; i < m->nmems && !s.bad; i++) { if (*s.p & 2) FAIL("WebAssembly.Module(): memoria compartida (hilos) no admitida todavía"); limits(&s, &m->mems[i].min, &m->mems[i].max, &m->mems[i].hasmax); } break; }
        case 6: { m->nglobals = ru32(&s); m->globals = wa(sizeof(WGDef) * (m->nglobals + 1)); for (u32 i = 0; i < m->nglobals && !s.bad; i++) { m->globals[i].vt = rb(&s); m->globals[i].mut = rb(&s); m->globals[i].init = skip_const(&s); } break; }
        case 7: { m->nexports = ru32(&s); m->exports = wa(sizeof(WExport) * (m->nexports + 1)); for (u32 i = 0; i < m->nexports && !s.bad; i++) { m->exports[i].name = rname(&s); m->exports[i].kind = rb(&s); m->exports[i].idx = ru32(&s); } break; }
        case 8: m->start = ru32(&s); m->hasstart = 1; break;
        case 9: { m->nelems = ru32(&s); m->elems = wa(sizeof(WElem) * (m->nelems + 1));
                  for (u32 i = 0; i < m->nelems && !s.bad; i++) {
                      WElem *e = &m->elems[i]; u32 fl = ru32(&s); e->et = WV_FUNCREF;
                      e->mode = (fl & 1) ? ((fl & 2) ? 2 : 1) : 0;
                      if (!(fl & 1)) { e->table = (fl & 2) ? ru32(&s) : 0; e->offexpr = skip_const(&s); }
                      int exprs = fl & 4;
                      if (fl & 3) { if (exprs) e->et = rb(&s); else rb(&s); }      // elemkind / reftype
                      e->n = ru32(&s); if (e->n > 10000000) FAIL("segmento demasiado grande");
                      if (exprs) { e->items = wa(sizeof(u8 *) * (e->n + 1)); for (u32 k = 0; k < e->n && !s.bad; k++) e->items[k] = skip_const(&s); }
                      else { e->fidx = wa(sizeof(u32) * (e->n + 1)); for (u32 k = 0; k < e->n; k++) e->fidx[k] = ru32(&s); }
                  } break; }
        case 10: { u32 nb = ru32(&s); if (nb != nft) FAIL("WebAssembly.Module(): el número de cuerpos no coincide con el de funciones");
                   m->nfuncs = nb; m->funcs = wa(sizeof(WFunc) * (nb + 1));
                   for (u32 i = 0; i < nb && !s.bad; i++) { u32 bs = ru32(&s); if ((u64)(s.e - s.p) < bs) FAIL("cuerpo truncado"); m->funcs[i].type = ftypes[i]; m->funcs[i].body = s.p; m->funcs[i].blen = bs; s.p += bs; }
                   break; }
        case 11: { m->ndatas = ru32(&s); m->datas = wa(sizeof(WData) * (m->ndatas + 1));
                   for (u32 i = 0; i < m->ndatas && !s.bad; i++) {
                       WData *d = &m->datas[i]; u32 fl = ru32(&s);
                       if (fl == 1) d->mode = 1; else { d->mode = 0; d->mem = fl == 2 ? ru32(&s) : 0; d->offexpr = skip_const(&s); }
                       d->n = ru32(&s); if ((u64)(s.e - s.p) < d->n) FAIL("datos truncados"); d->p = s.p; s.p += d->n;
                   } break; }
        case 12: ru32(&s); break;   // data count
        case 13: FAIL("WebAssembly.Module(): excepciones de wasm no admitidas todavía");
        default: FAIL("WebAssembly.Module(): sección desconocida");
        }
        if (s.bad) FAIL("WebAssembly.Module(): sección mal formada");
    }
    if (r.bad) FAIL("WebAssembly.Module(): binario mal formado");
    if (nft && !m->funcs) FAIL("WebAssembly.Module(): faltan los cuerpos de las funciones");
    if (m->nimem + m->nmems > 1) FAIL("WebAssembly.Module(): varias memorias no admitidas");
    return m;
    #undef FAIL
}
void wasm_module_free(WModule *m) { (void)m; }
uint32_t wasm_nimports(WModule *m) { return m->nimports; } WImport *wasm_import(WModule *m, uint32_t i) { return &m->imports[i]; }
uint32_t wasm_nexports(WModule *m) { return m->nexports; } WExport *wasm_export(WModule *m, uint32_t i) { return &m->exports[i]; }
uint32_t wasm_ncustoms(WModule *m) { return m->ncustoms; } WCustom *wasm_custom(WModule *m, uint32_t i) { return &m->customs[i]; }
WType *wasm_functype(WModule *m, uint32_t t) { return t < m->ntypes ? &m->types[t] : 0; }
WType *wasm_func_type_of(WModule *m, uint32_t f) {
    if (f < m->nifunc) { u32 k = 0; for (u32 i = 0; i < m->nimports; i++) if (m->imports[i].kind == WK_FUNC) { if (k == f) return &m->types[m->imports[i].type]; k++; } return 0; }
    f -= m->nifunc; return f < m->nfuncs ? &m->types[m->funcs[f].type] : 0;
}
uint8_t wasm_global_vt(WModule *m, uint32_t g, uint8_t *mut) {
    if (g < m->niglob) { u32 k = 0; for (u32 i = 0; i < m->nimports; i++) if (m->imports[i].kind == WK_GLOBAL) { if (k == g) { *mut = m->imports[i].mut; return m->imports[i].vt; } k++; } return 0; }
    g -= m->niglob; if (g >= m->nglobals) return 0; *mut = m->globals[g].mut; return m->globals[g].vt;
}

// ---------------- Memorias, tablas y funciones del anfitrión ----------------
WMem *wasm_mem_new(uint32_t pages, uint32_t max, int hasmax) {
    if (pages > 65536 || (hasmax && max > 65536) || (hasmax && max < pages)) return 0;
    WMem *m = wa(sizeof *m); MemList *l = wa(sizeof *l); if (!m || !l) return 0;
    m->size = (u64)pages * 65536; m->pages = pages; m->max = hasmax ? max : 65536; m->hasmax = hasmax;
    m->data = calloc(1, m->size ? m->size : 1); if (!m->data) return 0;
    l->m = m; l->next = mems; mems = l;
    return m;
}
void (*wasm_grow_hook)(WMem *m);               // el anfitrión suelta sus vistas de la memoria vieja (ArrayBuffer)
int64_t wasm_mem_grow(WMem *m, uint32_t d) {
    u32 old = m->pages; if (!d) return old;
    if (wasm_grow_hook) wasm_grow_hook(m);
    if ((u64)old + d > m->max || (u64)old + d > 32768) return -1;     // como mucho 2 GB
    u64 ns = (u64)(old + d) * 65536;
    u8 *n = realloc(m->data, ns); if (!n) return -1;
    memset(n + m->size, 0, ns - m->size);
    m->data = n; m->size = ns; m->pages = old + d;
    return old;
}
WTable *wasm_table_new(uint32_t n, uint32_t max, int hasmax, uint8_t et) {
    if (n > 10000000) return 0;
    WTable *t = wa(sizeof *t); if (!t) return 0;
    t->n = n; t->max = hasmax ? max : 10000000; t->hasmax = hasmax; t->et = et;
    t->e = calloc(n ? n : 1, sizeof(WFuncInst *)); if (!t->e) return 0;
    { MemList *l = wa(sizeof *l); WMem *fake = wa(sizeof *fake); if (l && fake) { fake->data = (u8 *)t->e; l->m = fake; l->next = mems; mems = l; t->e = (WFuncInst **)fake->data; } }
    return t;
}
int64_t wasm_table_grow(WTable *t, uint32_t d, WFuncInst *init) {
    u32 old = t->n; if ((u64)old + d > t->max) return -1;
    // la tabla vieja la libera wasm_free_all; aquí se hace otra
    WFuncInst **n = calloc((size_t)old + d + 1, sizeof(WFuncInst *)); if (!n) return -1;
    memcpy(n, t->e, sizeof(WFuncInst *) * old); for (u32 i = old; i < old + d; i++) n[i] = init;
    { MemList *l = wa(sizeof *l); WMem *fake = wa(sizeof *fake); if (l && fake) { fake->data = (u8 *)n; l->m = fake; l->next = mems; mems = l; } }
    t->e = n; t->n = old + d; return old;
}
WFuncInst *wasm_host_func(WType *t, void *host) { WFuncInst *f = wa(sizeof *f); if (!f) return 0; f->type = wasm_type_new(t->p, t->np, t->r, t->nr); f->host = host; return f; }

// ---------------- Traducción a instrucciones decodificadas ----------------
typedef struct Ins { u16 op; u16 x; u32 a; u64 b; } Ins;
enum {
    OP_BR_UNLESS = 0x200,   // salto si el valor es 0 (if): a = destino
    OP_JMP,                 // salto sin más (else): a = destino
    OP_BRX,                 // br con movimiento: a destino, b = aridad<<32 | altura
    OP_BRX_IF,
    OP_BRT,                 // br_table: a = n, le siguen n+1 OP_BRX
    OP_RET,
    OP_CALLX,               // a = función
    OP_CALLI,               // a = tipo, x = tabla
    OP_SELECT,
    OP_LOCAL_GET, OP_LOCAL_SET, OP_LOCAL_TEE,
    OP_GLOBAL_GET, OP_GLOBAL_SET,
    OP_CONST,               // b = valor
    OP_FC = 0x300,          // 0xFC nn -> OP_FC + nn
};

typedef struct Ctl { u8 kind; u32 h; u32 np, nr; u32 start; u32 *patch; u32 npatch, cpatch; u32 if_ins; int unreach; } Ctl;   // kind: 0 bloque, 1 bucle, 2 if, 3 función
typedef struct Cmp { Ins *c; u32 n, cap; Ctl *ctl; u32 nctl, cctl; u32 h, maxh; int bad; char err[96]; } Cmp;
static u32 emit(Cmp *c, u16 op, u16 x, u32 a, u64 b) {
    if (c->n == c->cap) { u32 nc = c->cap ? c->cap * 2 : 256; Ins *n = realloc(c->c, sizeof(Ins) * nc); if (!n) { c->bad = 1; return 0; } c->c = n; c->cap = nc; }
    c->c[c->n].op = op; c->c[c->n].x = x; c->c[c->n].a = a; c->c[c->n].b = b; return c->n++;
}
static void push_ctl(Cmp *c, u8 kind, u32 np, u32 nr) {
    if (c->nctl == c->cctl) { u32 nc = c->cctl ? c->cctl * 2 : 32; Ctl *n = realloc(c->ctl, sizeof(Ctl) * nc); if (!n) { c->bad = 1; return; } c->ctl = n; c->cctl = nc; }
    Ctl *t = &c->ctl[c->nctl++]; memset(t, 0, sizeof *t); t->kind = kind; t->np = np; t->nr = nr; t->h = c->h - np; t->start = c->n;
    if (c->h < np) c->bad = 1;
}
static void add_patch(Cmp *c, Ctl *t, u32 ins) {
    if (t->npatch == t->cpatch) { u32 nc = t->cpatch ? t->cpatch * 2 : 8; u32 *n = realloc(t->patch, sizeof(u32) * nc); if (!n) { c->bad = 1; return; } t->patch = n; t->cpatch = nc; }
    t->patch[t->npatch++] = ins;
}
static void adj(Cmp *c, int pop, int push) {
    if (c->nctl && c->ctl[c->nctl - 1].unreach) { if ((int)c->h - pop < (int)c->ctl[c->nctl - 1].h) c->h = c->ctl[c->nctl - 1].h; else c->h -= pop; c->h += push; }
    else { if ((int)c->h < pop) { c->bad = 1; snprintf(c->err, sizeof c->err, "pila de operandos vacía"); return; } c->h = c->h - pop + push; }
    if (c->h > c->maxh) c->maxh = c->h;
}
static void set_unreach(Cmp *c) { Ctl *t = &c->ctl[c->nctl - 1]; t->unreach = 1; c->h = t->h; }
// destino de una rama a la etiqueta «depth»
static void emit_br(Cmp *c, u16 op, u32 depth) {
    if (depth >= c->nctl) { c->bad = 1; return; }
    Ctl *t = &c->ctl[c->nctl - 1 - depth];
    u32 ar = t->kind == 1 ? t->np : t->nr;
    u32 i = emit(c, op, 0, 0, (u64)ar << 32 | t->h);
    if (t->kind == 1) c->c[i].a = t->start; else add_patch(c, t, i);
}
static int blocktype(Rd *r, WModule *m, u32 *np, u32 *nr) {
    if (r->p < r->e && *r->p == 0x40) { r->p++; *np = 0; *nr = 0; return 1; }
    if (r->p < r->e && is_vt(*r->p)) { r->p++; *np = 0; *nr = 1; return 1; }
    i64 t = rsleb(r, 33); if (r->bad || t < 0 || (u64)t >= m->ntypes) return 0;
    *np = m->types[t].np; *nr = m->types[t].nr; return 1;
}

static int compile(WModule *m, WFunc *f, char *err, int errmax) {
    Rd r = { f->body, f->body + f->blen, 0 };
    WType *ft = &m->types[f->type];
    // variables locales
    u32 ngroups = ru32(&r); u64 nl = ft->np;
    const u8 *save = r.p;
    for (u32 i = 0; i < ngroups && !r.bad; i++) { nl += ru32(&r); rb(&r); }
    if (r.bad || nl > 50000) { snprintf(err, (size_t)errmax, "Compiling function failed: demasiadas variables locales"); return 0; }
    f->nlocals = (u32)nl; f->ltypes = wa(nl + 1); memcpy(f->ltypes, ft->p, ft->np);
    r.p = save; { u32 k = ft->np; for (u32 i = 0; i < ngroups; i++) { u32 cnt = ru32(&r); u8 t = rb(&r); if (t == WV_V128) { snprintf(err, (size_t)errmax, "Compiling function failed: SIMD (v128) no admitido todavía"); return 0; } for (u32 j = 0; j < cnt; j++) f->ltypes[k++] = t; } }
    Cmp c; memset(&c, 0, sizeof c);
    push_ctl(&c, 3, 0, ft->nr);
    u32 nfun = m->nifunc + m->nfuncs, nglob = m->niglob + m->nglobals;
    while (!c.bad && !r.bad && c.nctl) {
        if (r.p >= r.e) { c.bad = 1; break; }
        u8 op = rb(&r);
        switch (op) {
        case 0x00: emit(&c, 0x00, 0, 0, 0); set_unreach(&c); break;
        case 0x01: break;
        case 0x02: case 0x03: { u32 np, nr; if (!blocktype(&r, m, &np, &nr)) { c.bad = 1; break; } push_ctl(&c, op == 0x02 ? 0 : 1, np, nr); break; }
        case 0x04: { u32 np, nr; if (!blocktype(&r, m, &np, &nr)) { c.bad = 1; break; } adj(&c, 1, 0); u32 i = emit(&c, OP_BR_UNLESS, 0, 0, 0); push_ctl(&c, 2, np, nr); c.ctl[c.nctl - 1].if_ins = i + 1; break; }
        case 0x05: { Ctl *t = &c.ctl[c.nctl - 1]; if (t->kind != 2) { c.bad = 1; break; }
                     u32 j = emit(&c, OP_JMP, 0, 0, 0); add_patch(&c, t, j);
                     c.c[t->if_ins - 1].a = c.n; t->if_ins = 0;            // el if salta aquí si es falso
                     c.h = t->h + t->np; t->unreach = 0; t->kind = 0; break; }  // ahora es un bloque normal
        case 0x0B: { Ctl *t = &c.ctl[c.nctl - 1];
                     if (t->kind == 2 && t->if_ins) c.c[t->if_ins - 1].a = c.n;   // if sin else
                     for (u32 k = 0; k < t->npatch; k++) c.c[t->patch[k]].a = c.n;
                     free(t->patch);
                     c.h = t->h + t->nr; if (c.h > c.maxh) c.maxh = c.h;
                     if (t->kind == 3) emit(&c, OP_RET, 0, 0, 0);
                     c.nctl--; break; }
        case 0x0C: { u32 d = ru32(&r); emit_br(&c, OP_BRX, d); set_unreach(&c); break; }
        case 0x0D: { u32 d = ru32(&r); adj(&c, 1, 0); emit_br(&c, OP_BRX_IF, d); break; }
        case 0x0E: { u32 n = ru32(&r); if (n > 1000000) { c.bad = 1; break; } adj(&c, 1, 0); emit(&c, OP_BRT, 0, n, 0); for (u32 k = 0; k <= n && !r.bad; k++) emit_br(&c, OP_BRX, ru32(&r)); set_unreach(&c); break; }
        case 0x0F: emit(&c, OP_RET, 0, 0, 0); set_unreach(&c); break;
        case 0x10: case 0x12: { u32 fi = ru32(&r); if (fi >= nfun) { c.bad = 1; break; } WType *t = wasm_func_type_of(m, fi); adj(&c, (int)t->np, (int)t->nr); emit(&c, OP_CALLX, 0, fi, 0); if (op == 0x12) { emit(&c, OP_RET, 0, 0, 0); set_unreach(&c); } break; }
        case 0x11: case 0x13: { u32 ti = ru32(&r), tb = ru32(&r); if (ti >= m->ntypes) { c.bad = 1; break; } WType *t = &m->types[ti]; adj(&c, (int)t->np + 1, (int)t->nr); emit(&c, OP_CALLI, (u16)tb, ti, 0); if (op == 0x13) { emit(&c, OP_RET, 0, 0, 0); set_unreach(&c); } break; }
        case 0x1A: adj(&c, 1, 0); emit(&c, 0x1A, 0, 0, 0); break;
        case 0x1B: adj(&c, 3, 1); emit(&c, OP_SELECT, 0, 0, 0); break;
        case 0x1C: { u32 n = ru32(&r); for (u32 k = 0; k < n; k++) rb(&r); adj(&c, 3, 1); emit(&c, OP_SELECT, 0, 0, 0); break; }
        case 0x20: { u32 i = ru32(&r); if (i >= f->nlocals) { c.bad = 1; break; } adj(&c, 0, 1); emit(&c, OP_LOCAL_GET, 0, i, 0); break; }
        case 0x21: { u32 i = ru32(&r); if (i >= f->nlocals) { c.bad = 1; break; } adj(&c, 1, 0); emit(&c, OP_LOCAL_SET, 0, i, 0); break; }
        case 0x22: { u32 i = ru32(&r); if (i >= f->nlocals) { c.bad = 1; break; } emit(&c, OP_LOCAL_TEE, 0, i, 0); adj(&c, 1, 1); break; }
        case 0x23: { u32 i = ru32(&r); if (i >= nglob) { c.bad = 1; break; } adj(&c, 0, 1); emit(&c, OP_GLOBAL_GET, 0, i, 0); break; }
        case 0x24: { u32 i = ru32(&r); if (i >= nglob) { c.bad = 1; break; } adj(&c, 1, 0); emit(&c, OP_GLOBAL_SET, 0, i, 0); break; }
        case 0x25: { u32 t = ru32(&r); adj(&c, 1, 1); emit(&c, 0x25, 0, t, 0); break; }
        case 0x26: { u32 t = ru32(&r); adj(&c, 2, 0); emit(&c, 0x26, 0, t, 0); break; }
        case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: { u32 al = ru32(&r); if (al & 0x40) { c.bad = 1; break; } u64 off = ruleb(&r, 32); adj(&c, 1, 1); emit(&c, op, 0, 0, off); break; }
        case 0x36: case 0x37: case 0x38: case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D: case 0x3E: { u32 al = ru32(&r); if (al & 0x40) { c.bad = 1; break; } u64 off = ruleb(&r, 32); adj(&c, 2, 0); emit(&c, op, 0, 0, off); break; }
        case 0x3F: rb(&r); adj(&c, 0, 1); emit(&c, 0x3F, 0, 0, 0); break;
        case 0x40: rb(&r); adj(&c, 1, 1); emit(&c, 0x40, 0, 0, 0); break;
        case 0x41: { i32 v = (i32)rsleb(&r, 32); adj(&c, 0, 1); emit(&c, OP_CONST, 0, 0, (u64)(u32)v); break; }
        case 0x42: { i64 v = rsleb(&r, 64); adj(&c, 0, 1); emit(&c, OP_CONST, 0, 0, (u64)v); break; }
        case 0x43: { u32 v; if (r.e - r.p < 4) { c.bad = 1; break; } memcpy(&v, r.p, 4); r.p += 4; adj(&c, 0, 1); emit(&c, OP_CONST, 0, 0, v); break; }
        case 0x44: { u64 v; if (r.e - r.p < 8) { c.bad = 1; break; } memcpy(&v, r.p, 8); r.p += 8; adj(&c, 0, 1); emit(&c, OP_CONST, 0, 0, v); break; }
        case 0x45: case 0x50: case 0x67: case 0x68: case 0x69: case 0x79: case 0x7A: case 0x7B:
        case 0x8B: case 0x8C: case 0x8D: case 0x8E: case 0x8F: case 0x90: case 0x91:
        case 0x99: case 0x9A: case 0x9B: case 0x9C: case 0x9D: case 0x9E: case 0x9F:
        case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC4: case 0xD1:
            adj(&c, 1, 1); emit(&c, op, 0, 0, 0); break;
        case 0xD0: rb(&r); adj(&c, 0, 1); emit(&c, OP_CONST, 0, 0, 0); break;
        case 0xD2: { u32 fi = ru32(&r); if (fi >= nfun) { c.bad = 1; break; } adj(&c, 0, 1); emit(&c, 0xD2, 0, fi, 0); break; }
        case 0xFC: {
            u32 sub = ru32(&r);
            switch (sub) {
            case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: adj(&c, 1, 1); emit(&c, OP_FC + sub, 0, 0, 0); break;
            case 8: { u32 d = ru32(&r); rb(&r); if (d >= m->ndatas) { c.bad = 1; break; } adj(&c, 3, 0); emit(&c, OP_FC + 8, 0, d, 0); break; }
            case 9: { u32 d = ru32(&r); adj(&c, 0, 0); emit(&c, OP_FC + 9, 0, d, 0); break; }
            case 10: rb(&r); rb(&r); adj(&c, 3, 0); emit(&c, OP_FC + 10, 0, 0, 0); break;
            case 11: rb(&r); adj(&c, 3, 0); emit(&c, OP_FC + 11, 0, 0, 0); break;
            case 12: { u32 e = ru32(&r), t = ru32(&r); adj(&c, 3, 0); emit(&c, OP_FC + 12, (u16)t, e, 0); break; }
            case 13: { u32 e = ru32(&r); emit(&c, OP_FC + 13, 0, e, 0); break; }
            case 14: { u32 t1 = ru32(&r), t2 = ru32(&r); adj(&c, 3, 0); emit(&c, OP_FC + 14, (u16)t1, t2, 0); break; }
            case 15: { u32 t = ru32(&r); adj(&c, 2, 1); emit(&c, OP_FC + 15, 0, t, 0); break; }
            case 16: { u32 t = ru32(&r); adj(&c, 0, 1); emit(&c, OP_FC + 16, 0, t, 0); break; }
            case 17: { u32 t = ru32(&r); adj(&c, 3, 0); emit(&c, OP_FC + 17, 0, t, 0); break; }
            default: snprintf(c.err, sizeof c.err, "instrucción 0xFC %u no admitida", sub); c.bad = 1;
            }
            break; }
        case 0xFD: snprintf(c.err, sizeof c.err, "SIMD (v128) no admitido todavía"); c.bad = 1; break;
        case 0xFE: snprintf(c.err, sizeof c.err, "atómicos (hilos) no admitidos todavía"); c.bad = 1; break;
        default:
            if ((op >= 0x46 && op <= 0x4F) || (op >= 0x51 && op <= 0x66) || (op >= 0x6A && op <= 0x78) || (op >= 0x7C && op <= 0x8A) || (op >= 0x92 && op <= 0x98) || (op >= 0xA0 && op <= 0xA6)) { adj(&c, 2, 1); emit(&c, op, 0, 0, 0); }
            else if (op >= 0xA7 && op <= 0xBF) { adj(&c, 1, 1); emit(&c, op, 0, 0, 0); }
            else { snprintf(c.err, sizeof c.err, "instrucción 0x%02x desconocida", op); c.bad = 1; }
        }
    }
    for (u32 i = 0; i < c.nctl; i++) free(c.ctl[i].patch);
    free(c.ctl);
    if (c.bad || r.bad) { snprintf(err, (size_t)errmax, "Compiling function #%u failed: %s", (unsigned)(f - m->funcs) + m->nifunc, c.err[0] ? c.err : "cuerpo mal formado"); free(c.c); return 0; }
    f->code = wa_dup(c.c, sizeof(Ins) * c.n); f->ncode = c.n; f->maxh = c.maxh + 4; free(c.c);
    return f->code != 0;
}

// ---------------- Intérprete ----------------
#define VSTACK (1u << 20)                     // 1M celdas (8 MB)
static u64 *vstack; static u32 depth;
static char *stack_base;                       // pila nativa al entrar en wasm (para no agotarla con recursión)
#define WASM_NSTACK (4u << 20)
static char *terr; static int terrmax;
static int trap(const char *m) { if (terr) snprintf(terr, (size_t)terrmax, "%s", m); return 1; }

static inline float  f32_of(u64 v) { float f; u32 x = (u32)v; memcpy(&f, &x, 4); return f; }
static inline u64    of_f32(float f) { u32 x; memcpy(&x, &f, 4); return x; }
static inline double f64_of(u64 v) { double d; memcpy(&d, &v, 8); return d; }
static inline u64    of_f64(double d) { u64 x; memcpy(&x, &d, 8); return x; }
static int isnan_d(double d) { return d != d; }
static double w_trunc(double x) { if (isnan_d(x) || x == 0 || !(x < 4503599627370496.0 && x > -4503599627370496.0)) return x; double t = (double)(i64)x; if (t == 0 && x < 0) return -0.0; return t; }
static double w_floor(double x) { double t = w_trunc(x); return (t > x) ? t - 1 : t; }
static double w_ceil(double x) { double t = w_trunc(x); if (t < x) t += 1; if (t == 0 && x < 0) return -0.0; return t; }
static double w_nearest(double x) {
    if (isnan_d(x) || x == 0 || !(x < 4503599627370496.0 && x > -4503599627370496.0)) return x;
    volatile double big = 4503599627370496.0; double r = x > 0 ? (x + big) - big : (x - big) + big;
    if (r == 0 && x < 0) return -0.0; return r;
}
static float w_nearestf(float x) {
    if (x != x || x == 0 || !(x < 8388608.0f && x > -8388608.0f)) return x;
    volatile float big = 8388608.0f; float r = x > 0 ? (x + big) - big : (x - big) + big;
    if (r == 0 && x < 0) return -0.0f; return r;
}
static double w_sqrt(double x) { return __builtin_sqrt(x); }
static float w_sqrtf(float x) { return (float)__builtin_sqrt((double)x); }   // redondear la raíz en double a float es exacto
static double w_min(double a, double b) { if (isnan_d(a) || isnan_d(b)) return a + b; if (a == 0 && b == 0) { u64 x = of_f64(a) | of_f64(b); return f64_of(x); } return a < b ? a : b; }
static double w_max(double a, double b) { if (isnan_d(a) || isnan_d(b)) return a + b; if (a == 0 && b == 0) { u64 x = of_f64(a) & of_f64(b); return f64_of(x); } return a > b ? a : b; }
static float w_minf(float a, float b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return f32_of(of_f32(a) | of_f32(b)); return a < b ? a : b; }
static float w_maxf(float a, float b) { if (a != a || b != b) return a + b; if (a == 0 && b == 0) return f32_of(of_f32(a) & of_f32(b)); return a > b ? a : b; }
static u32 rotl32(u32 x, u32 n) { n &= 31; return n ? x << n | x >> (32 - n) : x; }
static u32 rotr32(u32 x, u32 n) { n &= 31; return n ? x >> n | x << (32 - n) : x; }
static u64 rotl64(u64 x, u64 n) { n &= 63; return n ? x << n | x >> (64 - n) : x; }
static u64 rotr64(u64 x, u64 n) { n &= 63; return n ? x >> n | x << (64 - n) : x; }

static int eval_const(WInst *in, const u8 *p, u64 *out) {
    Rd r = { p, in->m->bytes + in->m->nbytes, 0 }; u64 st[16]; int sp = 0;
    for (;;) {
        u8 op = rb(&r); if (r.bad) return 0;
        switch (op) {
        case 0x0B: if (sp < 1) return 0; *out = st[sp - 1]; return 1;
        case 0x41: st[sp++] = (u32)(i32)rsleb(&r, 32); break;
        case 0x42: st[sp++] = (u64)rsleb(&r, 64); break;
        case 0x43: { u32 v; memcpy(&v, r.p, 4); r.p += 4; st[sp++] = v; break; }
        case 0x44: { u64 v; memcpy(&v, r.p, 8); r.p += 8; st[sp++] = v; break; }
        case 0x23: { u32 g = ru32(&r); if (g >= in->ng) return 0; st[sp++] = in->globals[g]->v; break; }
        case 0xD0: rb(&r); st[sp++] = 0; break;
        case 0xD2: { u32 f = ru32(&r); if (f >= in->nf) return 0; st[sp++] = (u64)(uintptr_t)in->funcs[f]; break; }
        case 0x6A: sp--; st[sp - 1] = (u32)((u32)st[sp - 1] + (u32)st[sp]); break;
        case 0x6B: sp--; st[sp - 1] = (u32)((u32)st[sp - 1] - (u32)st[sp]); break;
        case 0x6C: sp--; st[sp - 1] = (u32)((u32)st[sp - 1] * (u32)st[sp]); break;
        case 0x7C: sp--; st[sp - 1] = st[sp - 1] + st[sp]; break;
        case 0x7D: sp--; st[sp - 1] = st[sp - 1] - st[sp]; break;
        case 0x7E: sp--; st[sp - 1] = st[sp - 1] * st[sp]; break;
        default: return 0;
        }
        if (sp >= 15 || sp < 0) return 0;
    }
}

static int invoke(WFuncInst *fi, u64 *fp);

// ejecuta la función definida f con su marco en fp (parámetros ya en fp[0..np)).
static u64 *vtop;                             // por encima de aquí la pila de valores está libre (llamadas wasm -> JS -> wasm)
static __attribute__((noinline)) int compile_once(WModule *m, WFunc *f) {     // primera llamada: traducir el código
    char e[160]; if (!compile(m, f, e, sizeof e)) { f->state = 2; trap(e); return 1; } f->state = 1; return 0;
}
static int exec1(WInst *in, WFunc *f, u64 *fp) {
    WType *ft = &in->m->types[f->type];
    if (f->state == 0) { if (compile_once(in->m, f)) return 1; }
    else if (f->state == 2) return trap("función que no se pudo compilar");
    { char here; if (fp + f->nlocals + f->maxh + 16 > vstack + VSTACK || depth > 20000 || (stack_base && (unsigned long)(stack_base - &here) > WASM_NSTACK)) return trap("Maximum call stack size exceeded"); }
    for (u32 i = ft->np; i < f->nlocals; i++) fp[i] = 0;
    u64 *ob = fp + f->nlocals, *sp = ob;
    vtop = ob + f->maxh;
    const Ins *code = f->code, *pc = code;
    WMem *mem = in->nm ? in->mems[0] : 0;
    u8 *mb = mem ? mem->data : 0; u64 ms = mem ? mem->size : 0;
    u32 tick = 0;
    depth++;
    #define TRAP(m) do { depth--; return trap(m); } while (0)
    #define RELOAD() do { if (mem) { mb = mem->data; ms = mem->size; } } while (0)
    #define EA(sz) u64 ea = (u64)(u32)sp[-1] + pc->b; if (ea + (sz) > ms) TRAP("memory access out of bounds");
    #define EA2(sz) u64 ea = (u64)(u32)sp[-2] + pc->b; if (ea + (sz) > ms) TRAP("memory access out of bounds");
    #define BIN32(expr) { u32 b = (u32)sp[-1], a = (u32)sp[-2]; sp--; sp[-1] = (u32)(expr); break; }
    #define BIN64(expr) { u64 b = sp[-1], a = sp[-2]; sp--; sp[-1] = (u64)(expr); break; }
    #define CMP32(expr) { u32 b = (u32)sp[-1], a = (u32)sp[-2]; sp--; sp[-1] = (expr) ? 1 : 0; break; }
    #define CMP64(expr) { u64 b = sp[-1], a = sp[-2]; sp--; sp[-1] = (expr) ? 1 : 0; break; }
    #define FBIN32(expr) { float b = f32_of(sp[-1]), a = f32_of(sp[-2]); sp--; sp[-1] = of_f32(expr); break; }
    #define FBIN64(expr) { double b = f64_of(sp[-1]), a = f64_of(sp[-2]); sp--; sp[-1] = of_f64(expr); break; }
    #define FCMP32(expr) { float b = f32_of(sp[-1]), a = f32_of(sp[-2]); sp--; sp[-1] = (expr) ? 1 : 0; break; }
    #define FCMP64(expr) { double b = f64_of(sp[-1]), a = f64_of(sp[-2]); sp--; sp[-1] = (expr) ? 1 : 0; break; }
    #define FUN32(expr) { float a = f32_of(sp[-1]); sp[-1] = of_f32(expr); break; }
    #define FUN64(expr) { double a = f64_of(sp[-1]); sp[-1] = of_f64(expr); break; }
    for (;;) {
        switch (pc->op) {
        case 0x00: TRAP("unreachable");
        case OP_BR_UNLESS: if ((u32)*--sp == 0) { pc = code + pc->a; continue; } break;
        case OP_JMP: pc = code + pc->a; continue;
        case OP_BRX_IF: if ((u32)*--sp == 0) break; /* fallthrough */
        case OP_BRX: {
            u32 ar = (u32)(pc->b >> 32), h = (u32)pc->b; u64 *dst = ob + h;
            if (dst != sp - ar) memmove(dst, sp - ar, (size_t)ar * 8);
            sp = dst + ar;
            if (pc->a <= (u32)(pc - code) && ++tick > 100000) { tick = 0; if (in->ss && in->ss(in->ud)) TRAP("interrupted"); }
            pc = code + pc->a; continue; }
        case OP_BRT: { u32 n = pc->a, i = (u32)*--sp; if (i > n) i = n; pc = pc + 1 + i;
            u32 ar = (u32)(pc->b >> 32), h = (u32)pc->b; u64 *dst = ob + h;
            if (dst != sp - ar) memmove(dst, sp - ar, (size_t)ar * 8);
            sp = dst + ar;
            if (pc->a <= (u32)(pc - code) && ++tick > 100000) { tick = 0; if (in->ss && in->ss(in->ud)) TRAP("interrupted"); }
            pc = code + pc->a; continue; }
        case OP_RET: { u32 nr = ft->nr; if (nr) memmove(fp, sp - nr, (size_t)nr * 8); depth--; return 0; }
        case OP_CALLX: {
            WFuncInst *cf = in->funcs[pc->a]; u32 np = cf->type->np;
            int r = invoke(cf, sp - np); if (r) { depth--; return r; }
            sp = sp - np + cf->type->nr; RELOAD(); break; }
        case OP_CALLI: {
            WTable *t = pc->x < in->nt ? in->tables[pc->x] : 0; u32 i = (u32)*--sp;
            if (!t || i >= t->n) TRAP("table index is out of bounds");
            WFuncInst *cf = t->e[i]; if (!cf) TRAP("null function or function signature mismatch");
            WType *want = &in->m->types[pc->a];
            if (cf->type != want && !wasm_type_eq(cf->type, want)) TRAP("null function or function signature mismatch");
            u32 np = want->np; int r = invoke(cf, sp - np); if (r) { depth--; return r; }
            sp = sp - np + want->nr; RELOAD(); break; }
        case 0x1A: sp--; break;
        case OP_SELECT: { u32 c = (u32)sp[-1]; sp -= 2; if (!c) sp[-1] = sp[0]; break; }
        case OP_LOCAL_GET: *sp++ = fp[pc->a]; break;
        case OP_LOCAL_SET: fp[pc->a] = *--sp; break;
        case OP_LOCAL_TEE: fp[pc->a] = sp[-1]; break;
        case OP_GLOBAL_GET: *sp++ = in->globals[pc->a]->v; break;
        case OP_GLOBAL_SET: in->globals[pc->a]->v = *--sp; break;
        case 0x25: { WTable *t = pc->a < in->nt ? in->tables[pc->a] : 0; u32 i = (u32)sp[-1]; if (!t || i >= t->n) TRAP("table index is out of bounds"); sp[-1] = (u64)(uintptr_t)t->e[i]; break; }
        case 0x26: { WTable *t = pc->a < in->nt ? in->tables[pc->a] : 0; u32 i = (u32)sp[-2]; if (!t || i >= t->n) TRAP("table index is out of bounds"); t->e[i] = (WFuncInst *)(uintptr_t)sp[-1]; sp -= 2; break; }
        case 0x28: { EA(4) u32 v; memcpy(&v, mb + ea, 4); sp[-1] = v; break; }
        case 0x29: { EA(8) u64 v; memcpy(&v, mb + ea, 8); sp[-1] = v; break; }
        case 0x2A: { EA(4) u32 v; memcpy(&v, mb + ea, 4); sp[-1] = v; break; }
        case 0x2B: { EA(8) u64 v; memcpy(&v, mb + ea, 8); sp[-1] = v; break; }
        case 0x2C: { EA(1) sp[-1] = (u32)(i32)(int8_t)mb[ea]; break; }
        case 0x2D: { EA(1) sp[-1] = mb[ea]; break; }
        case 0x2E: { EA(2) int16_t v; memcpy(&v, mb + ea, 2); sp[-1] = (u32)(i32)v; break; }
        case 0x2F: { EA(2) u16 v; memcpy(&v, mb + ea, 2); sp[-1] = v; break; }
        case 0x30: { EA(1) sp[-1] = (u64)(i64)(int8_t)mb[ea]; break; }
        case 0x31: { EA(1) sp[-1] = mb[ea]; break; }
        case 0x32: { EA(2) int16_t v; memcpy(&v, mb + ea, 2); sp[-1] = (u64)(i64)v; break; }
        case 0x33: { EA(2) u16 v; memcpy(&v, mb + ea, 2); sp[-1] = v; break; }
        case 0x34: { EA(4) i32 v; memcpy(&v, mb + ea, 4); sp[-1] = (u64)(i64)v; break; }
        case 0x35: { EA(4) u32 v; memcpy(&v, mb + ea, 4); sp[-1] = v; break; }
        case 0x36: case 0x38: { EA2(4) u32 v = (u32)sp[-1]; memcpy(mb + ea, &v, 4); sp -= 2; break; }
        case 0x37: case 0x39: { EA2(8) u64 v = sp[-1]; memcpy(mb + ea, &v, 8); sp -= 2; break; }
        case 0x3A: case 0x3C: { EA2(1) mb[ea] = (u8)sp[-1]; sp -= 2; break; }
        case 0x3B: case 0x3D: { EA2(2) u16 v = (u16)sp[-1]; memcpy(mb + ea, &v, 2); sp -= 2; break; }
        case 0x3E: { EA2(4) u32 v = (u32)sp[-1]; memcpy(mb + ea, &v, 4); sp -= 2; break; }
        case 0x3F: *sp++ = mem ? mem->pages : 0; break;
        case 0x40: { i64 r = mem ? wasm_mem_grow(mem, (u32)sp[-1]) : -1; sp[-1] = (u32)(i32)r; RELOAD(); break; }
        case OP_CONST: *sp++ = pc->b; break;
        case 0x45: sp[-1] = (u32)sp[-1] == 0; break;
        case 0x46: CMP32(a == b) case 0x47: CMP32(a != b) case 0x48: CMP32((i32)a < (i32)b) case 0x49: CMP32(a < b)
        case 0x4A: CMP32((i32)a > (i32)b) case 0x4B: CMP32(a > b) case 0x4C: CMP32((i32)a <= (i32)b) case 0x4D: CMP32(a <= b)
        case 0x4E: CMP32((i32)a >= (i32)b) case 0x4F: CMP32(a >= b)
        case 0x50: sp[-1] = sp[-1] == 0; break;
        case 0x51: CMP64(a == b) case 0x52: CMP64(a != b) case 0x53: CMP64((i64)a < (i64)b) case 0x54: CMP64(a < b)
        case 0x55: CMP64((i64)a > (i64)b) case 0x56: CMP64(a > b) case 0x57: CMP64((i64)a <= (i64)b) case 0x58: CMP64(a <= b)
        case 0x59: CMP64((i64)a >= (i64)b) case 0x5A: CMP64(a >= b)
        case 0x5B: FCMP32(a == b) case 0x5C: FCMP32(a != b) case 0x5D: FCMP32(a < b) case 0x5E: FCMP32(a > b) case 0x5F: FCMP32(a <= b) case 0x60: FCMP32(a >= b)
        case 0x61: FCMP64(a == b) case 0x62: FCMP64(a != b) case 0x63: FCMP64(a < b) case 0x64: FCMP64(a > b) case 0x65: FCMP64(a <= b) case 0x66: FCMP64(a >= b)
        case 0x67: { u32 a = (u32)sp[-1]; sp[-1] = a ? (u32)__builtin_clz(a) : 32; break; }
        case 0x68: { u32 a = (u32)sp[-1]; sp[-1] = a ? (u32)__builtin_ctz(a) : 32; break; }
        case 0x69: sp[-1] = (u32)__builtin_popcount((u32)sp[-1]); break;
        case 0x6A: BIN32(a + b) case 0x6B: BIN32(a - b) case 0x6C: BIN32(a * b)
        case 0x6D: { i32 b = (i32)sp[-1], a = (i32)sp[-2]; if (!b) TRAP("divide by zero"); if (a == INT32_MIN && b == -1) TRAP("divide result unrepresentable"); sp--; sp[-1] = (u32)(a / b); break; }
        case 0x6E: { u32 b = (u32)sp[-1], a = (u32)sp[-2]; if (!b) TRAP("divide by zero"); sp--; sp[-1] = a / b; break; }
        case 0x6F: { i32 b = (i32)sp[-1], a = (i32)sp[-2]; if (!b) TRAP("remainder by zero"); sp--; sp[-1] = (b == -1) ? 0 : (u32)(a % b); break; }
        case 0x70: { u32 b = (u32)sp[-1], a = (u32)sp[-2]; if (!b) TRAP("remainder by zero"); sp--; sp[-1] = a % b; break; }
        case 0x71: BIN32(a & b) case 0x72: BIN32(a | b) case 0x73: BIN32(a ^ b)
        case 0x74: BIN32(a << (b & 31)) case 0x75: BIN32((u32)((i32)a >> (b & 31))) case 0x76: BIN32(a >> (b & 31))
        case 0x77: BIN32(rotl32(a, b)) case 0x78: BIN32(rotr32(a, b))
        case 0x79: { u64 a = sp[-1]; sp[-1] = a ? (u64)__builtin_clzll(a) : 64; break; }
        case 0x7A: { u64 a = sp[-1]; sp[-1] = a ? (u64)__builtin_ctzll(a) : 64; break; }
        case 0x7B: sp[-1] = (u64)__builtin_popcountll(sp[-1]); break;
        case 0x7C: BIN64(a + b) case 0x7D: BIN64(a - b) case 0x7E: BIN64(a * b)
        case 0x7F: { i64 b = (i64)sp[-1], a = (i64)sp[-2]; if (!b) TRAP("divide by zero"); if (a == INT64_MIN && b == -1) TRAP("divide result unrepresentable"); sp--; sp[-1] = (u64)(a / b); break; }
        case 0x80: { u64 b = sp[-1], a = sp[-2]; if (!b) TRAP("divide by zero"); sp--; sp[-1] = a / b; break; }
        case 0x81: { i64 b = (i64)sp[-1], a = (i64)sp[-2]; if (!b) TRAP("remainder by zero"); sp--; sp[-1] = (b == -1) ? 0 : (u64)(a % b); break; }
        case 0x82: { u64 b = sp[-1], a = sp[-2]; if (!b) TRAP("remainder by zero"); sp--; sp[-1] = a % b; break; }
        case 0x83: BIN64(a & b) case 0x84: BIN64(a | b) case 0x85: BIN64(a ^ b)
        case 0x86: BIN64(a << (b & 63)) case 0x87: BIN64((u64)((i64)a >> (b & 63))) case 0x88: BIN64(a >> (b & 63))
        case 0x89: BIN64(rotl64(a, b)) case 0x8A: BIN64(rotr64(a, b))
        case 0x8B: sp[-1] = (u32)sp[-1] & 0x7FFFFFFFu; break;
        case 0x8C: sp[-1] = (u32)sp[-1] ^ 0x80000000u; break;
        case 0x8D: FUN32((float)w_ceil(a)) case 0x8E: FUN32((float)w_floor(a)) case 0x8F: FUN32((float)w_trunc(a)) case 0x90: FUN32(w_nearestf(a)) case 0x91: FUN32(w_sqrtf(a))
        case 0x92: FBIN32(a + b) case 0x93: FBIN32(a - b) case 0x94: FBIN32(a * b) case 0x95: FBIN32(a / b) case 0x96: FBIN32(w_minf(a, b)) case 0x97: FBIN32(w_maxf(a, b))
        case 0x98: { u32 b = (u32)sp[-1], a = (u32)sp[-2]; sp--; sp[-1] = (a & 0x7FFFFFFFu) | (b & 0x80000000u); break; }
        case 0x99: sp[-1] &= 0x7FFFFFFFFFFFFFFFull; break;
        case 0x9A: sp[-1] ^= 0x8000000000000000ull; break;
        case 0x9B: FUN64(w_ceil(a)) case 0x9C: FUN64(w_floor(a)) case 0x9D: FUN64(w_trunc(a)) case 0x9E: FUN64(w_nearest(a)) case 0x9F: FUN64(w_sqrt(a))
        case 0xA0: FBIN64(a + b) case 0xA1: FBIN64(a - b) case 0xA2: FBIN64(a * b) case 0xA3: FBIN64(a / b) case 0xA4: FBIN64(w_min(a, b)) case 0xA5: FBIN64(w_max(a, b))
        case 0xA6: { u64 b = sp[-1], a = sp[-2]; sp--; sp[-1] = (a & 0x7FFFFFFFFFFFFFFFull) | (b & 0x8000000000000000ull); break; }
        case 0xA7: sp[-1] = (u32)sp[-1]; break;
        case 0xA8: { float a = f32_of(sp[-1]); if (a != a) TRAP("float unrepresentable in integer range"); if (!(a >= -2147483648.0f && a < 2147483648.0f)) TRAP("float unrepresentable in integer range"); sp[-1] = (u32)(i32)a; break; }
        case 0xA9: { float a = f32_of(sp[-1]); if (a != a) TRAP("float unrepresentable in integer range"); if (!(a > -1.0f && a < 4294967296.0f)) TRAP("float unrepresentable in integer range"); sp[-1] = (u32)a; break; }
        case 0xAA: { double a = f64_of(sp[-1]); if (a != a) TRAP("float unrepresentable in integer range"); if (!(a > -2147483649.0 && a < 2147483648.0)) TRAP("float unrepresentable in integer range"); sp[-1] = (u32)(i32)a; break; }
        case 0xAB: { double a = f64_of(sp[-1]); if (a != a) TRAP("float unrepresentable in integer range"); if (!(a > -1.0 && a < 4294967296.0)) TRAP("float unrepresentable in integer range"); sp[-1] = (u32)a; break; }
        case 0xAC: sp[-1] = (u64)(i64)(i32)sp[-1]; break;
        case 0xAD: sp[-1] = (u32)sp[-1]; break;
        case 0xAE: { float a = f32_of(sp[-1]); if (a != a || !(a >= -9223372036854775808.0f && a < 9223372036854775808.0f)) TRAP("float unrepresentable in integer range"); sp[-1] = (u64)(i64)a; break; }
        case 0xAF: { float a = f32_of(sp[-1]); if (a != a || !(a > -1.0f && a < 18446744073709551616.0f)) TRAP("float unrepresentable in integer range"); sp[-1] = (u64)a; break; }
        case 0xB0: { double a = f64_of(sp[-1]); if (a != a || !(a >= -9223372036854775808.0 && a < 9223372036854775808.0)) TRAP("float unrepresentable in integer range"); sp[-1] = (u64)(i64)a; break; }
        case 0xB1: { double a = f64_of(sp[-1]); if (a != a || !(a > -1.0 && a < 18446744073709551616.0)) TRAP("float unrepresentable in integer range"); sp[-1] = (u64)a; break; }
        case 0xB2: sp[-1] = of_f32((float)(i32)sp[-1]); break;
        case 0xB3: sp[-1] = of_f32((float)(u32)sp[-1]); break;
        case 0xB4: sp[-1] = of_f32((float)(i64)sp[-1]); break;
        case 0xB5: sp[-1] = of_f32((float)sp[-1]); break;
        case 0xB6: sp[-1] = of_f32((float)f64_of(sp[-1])); break;
        case 0xB7: sp[-1] = of_f64((double)(i32)sp[-1]); break;
        case 0xB8: sp[-1] = of_f64((double)(u32)sp[-1]); break;
        case 0xB9: sp[-1] = of_f64((double)(i64)sp[-1]); break;
        case 0xBA: sp[-1] = of_f64((double)sp[-1]); break;
        case 0xBB: sp[-1] = of_f64((double)f32_of(sp[-1])); break;
        case 0xBC: case 0xBE: sp[-1] = (u32)sp[-1]; break;
        case 0xBD: case 0xBF: break;
        case 0xC0: sp[-1] = (u32)(i32)(int8_t)sp[-1]; break;
        case 0xC1: sp[-1] = (u32)(i32)(int16_t)sp[-1]; break;
        case 0xC2: sp[-1] = (u64)(i64)(int8_t)sp[-1]; break;
        case 0xC3: sp[-1] = (u64)(i64)(int16_t)sp[-1]; break;
        case 0xC4: sp[-1] = (u64)(i64)(i32)sp[-1]; break;
        case 0xD1: sp[-1] = sp[-1] == 0; break;
        case 0xD2: *sp++ = (u64)(uintptr_t)in->funcs[pc->a]; break;
        // conversiones con saturación
        case OP_FC + 0: { float a = f32_of(sp[-1]); sp[-1] = (u32)(a != a ? 0 : a <= -2147483648.0f ? INT32_MIN : a >= 2147483648.0f ? INT32_MAX : (i32)a); break; }
        case OP_FC + 1: { float a = f32_of(sp[-1]); sp[-1] = (a != a || a <= -1.0f) ? 0 : a >= 4294967296.0f ? 0xFFFFFFFFu : (u32)a; break; }
        case OP_FC + 2: { double a = f64_of(sp[-1]); sp[-1] = (u32)(a != a ? 0 : a <= -2147483649.0 ? INT32_MIN : a >= 2147483648.0 ? INT32_MAX : (i32)a); break; }
        case OP_FC + 3: { double a = f64_of(sp[-1]); sp[-1] = (a != a || a <= -1.0) ? 0 : a >= 4294967296.0 ? 0xFFFFFFFFu : (u32)a; break; }
        case OP_FC + 4: { float a = f32_of(sp[-1]); sp[-1] = (u64)(a != a ? 0 : a < -9223372036854775808.0f ? INT64_MIN : a >= 9223372036854775808.0f ? INT64_MAX : (i64)a); break; }
        case OP_FC + 5: { float a = f32_of(sp[-1]); sp[-1] = (a != a || a <= -1.0f) ? 0 : a >= 18446744073709551616.0f ? ~0ull : (u64)a; break; }
        case OP_FC + 6: { double a = f64_of(sp[-1]); sp[-1] = (u64)(a != a ? 0 : a < -9223372036854775808.0 ? INT64_MIN : a >= 9223372036854775808.0 ? INT64_MAX : (i64)a); break; }
        case OP_FC + 7: { double a = f64_of(sp[-1]); sp[-1] = (a != a || a <= -1.0) ? 0 : a >= 18446744073709551616.0 ? ~0ull : (u64)a; break; }
        case OP_FC + 8: { u32 n = (u32)sp[-1], s = (u32)sp[-2], d = (u32)sp[-3]; sp -= 3; WData *dd = &in->m->datas[pc->a]; u32 dl = in->ddrop[pc->a] ? 0 : dd->n;
            if ((u64)s + n > dl || (u64)d + n > ms) TRAP("memory access out of bounds"); if (n) memcpy(mb + d, dd->p + s, n); break; }
        case OP_FC + 9: if (pc->a < in->m->ndatas) in->ddrop[pc->a] = 1; break;
        case OP_FC + 10: { u32 n = (u32)sp[-1], s = (u32)sp[-2], d = (u32)sp[-3]; sp -= 3; if ((u64)s + n > ms || (u64)d + n > ms) TRAP("memory access out of bounds"); if (n) memmove(mb + d, mb + s, n); break; }
        case OP_FC + 11: { u32 n = (u32)sp[-1], v = (u32)sp[-2], d = (u32)sp[-3]; sp -= 3; if ((u64)d + n > ms) TRAP("memory access out of bounds"); if (n) memset(mb + d, (int)(u8)v, n); break; }
        case OP_FC + 12: { u32 n = (u32)sp[-1], s = (u32)sp[-2], d = (u32)sp[-3]; sp -= 3; WElem *e = &in->m->elems[pc->a]; WTable *t = pc->x < in->nt ? in->tables[pc->x] : 0; u32 el = in->edrop[pc->a] ? 0 : e->n;
            if (!t || (u64)s + n > el || (u64)d + n > t->n) TRAP("table index is out of bounds");
            for (u32 k = 0; k < n; k++) { u64 v = 0; if (e->fidx) v = (u64)(uintptr_t)in->funcs[e->fidx[s + k]]; else eval_const(in, e->items[s + k], &v); t->e[d + k] = (WFuncInst *)(uintptr_t)v; } break; }
        case OP_FC + 13: if (pc->a < in->m->nelems) in->edrop[pc->a] = 1; break;
        case OP_FC + 14: { u32 n = (u32)sp[-1], s = (u32)sp[-2], d = (u32)sp[-3]; sp -= 3; WTable *td = pc->x < in->nt ? in->tables[pc->x] : 0, *ts = pc->a < in->nt ? in->tables[pc->a] : 0;
            if (!td || !ts || (u64)s + n > ts->n || (u64)d + n > td->n) TRAP("table index is out of bounds"); memmove(td->e + d, ts->e + s, sizeof(WFuncInst *) * n); break; }
        case OP_FC + 15: { WTable *t = pc->a < in->nt ? in->tables[pc->a] : 0; u32 n = (u32)sp[-1]; WFuncInst *v = (WFuncInst *)(uintptr_t)sp[-2]; sp--; sp[-1] = (u32)(i32)(t ? wasm_table_grow(t, n, v) : -1); break; }
        case OP_FC + 16: { WTable *t = pc->a < in->nt ? in->tables[pc->a] : 0; *sp++ = t ? t->n : 0; break; }
        case OP_FC + 17: { u32 n = (u32)sp[-1], d = (u32)sp[-3]; WFuncInst *v = (WFuncInst *)(uintptr_t)sp[-2]; sp -= 3; WTable *t = pc->a < in->nt ? in->tables[pc->a] : 0;
            if (!t || (u64)d + n > t->n) TRAP("table index is out of bounds"); for (u32 k = 0; k < n; k++) t->e[d + k] = v; break; }
        default: TRAP("instrucción interna desconocida");
        }
        pc++;
    }
    #undef TRAP
}

static int exec(WInst *in, WFunc *f, u64 *fp) { u64 *save = vtop; int r = exec1(in, f, fp); vtop = save; return r; }
static __attribute__((noinline)) int invoke_host(WFuncInst *fi, u64 *fp) {   // aparte: sus búferes no engordan cada llamada wasm
    {
        WInst *owner = fi->inst; (void)owner;
        u64 args[64], res[16]; u32 np = fi->type->np, nr = fi->type->nr;
        if (np > 64 || nr > 16) return trap("demasiados parámetros");
        memcpy(args, fp, (size_t)np * 8);
        extern WHostCall wasm_hc_global; extern void *wasm_hc_ud;
        if (!wasm_hc_global) return trap("función importada sin anfitrión");
        if (wasm_hc_global(fi, args, res, wasm_hc_ud)) return 2;
        memcpy(fp, res, (size_t)nr * 8);
        return 0;
    }
}
static int invoke(WFuncInst *fi, u64 *fp) {
    if (fi->host) return invoke_host(fi, fp);
    WInst *in = fi->inst;
    return exec(in, &in->m->funcs[fi->idx - in->m->nifunc], fp);
}
WHostCall wasm_hc_global; void *wasm_hc_ud;

int wasm_call(WFuncInst *f, const uint64_t *args, uint64_t *res, char *err, int errmax) {
    if (!vstack) { vstack = calloc(VSTACK, 8); if (!vstack) { snprintf(err, (size_t)errmax, "sin memoria"); return 1; } }
    u64 *fp = vtop ? vtop : vstack;                // las llamadas anidadas se apilan encima de las que siguen vivas
    u32 np = f->type->np, nr = f->type->nr;
    if (fp + np + nr + 64 > vstack + VSTACK) { snprintf(err, (size_t)errmax, "Maximum call stack size exceeded"); return 1; }
    if (np) memcpy(fp, args, (size_t)np * 8);
    char here0, *sb = stack_base; if (!vtop) stack_base = &here0;   // la llamada de fuera marca la base de la pila
    char *se = terr; int sm = terrmax; terr = err; terrmax = errmax; err[0] = 0;
    u64 *save = vtop; vtop = fp + (np > nr ? np : nr);
    int r = invoke(f, fp);
    vtop = save; terr = se; terrmax = sm; stack_base = sb;
    if (!r && nr) memcpy(res, fp, (size_t)nr * 8);
    return r;
}

// ---------------- Instanciar ----------------
WInst *wasm_instantiate(WModule *m, WImportVal *iv, WHostCall hc, WShouldStop ss, void *ud, char *err, int errmax) {
    #define LFAIL(msg) do { snprintf(err, (size_t)errmax, "%s", msg); return 0; } while (0)
    WInst *in = wa(sizeof *in); if (!in) LFAIL("sin memoria");
    in->m = m; in->hc = hc; in->ss = ss; in->ud = ud; wasm_hc_global = hc; wasm_hc_ud = ud;
    in->nf = m->nifunc + m->nfuncs; in->funcs = wa(sizeof(void *) * (in->nf + 1));
    in->nt = m->nitab + m->ntables; in->tables = wa(sizeof(void *) * (in->nt + 1));
    in->nm = m->nimem + m->nmems; in->mems = wa(sizeof(void *) * (in->nm + 1));
    in->ng = m->niglob + m->nglobals; in->globals = wa(sizeof(void *) * (in->ng + 1));
    in->edrop = wa(m->nelems + 1); in->ddrop = wa(m->ndatas + 1);
    u32 kf = 0, kt = 0, km = 0, kg = 0;
    for (u32 i = 0; i < m->nimports; i++) {
        WImport *im = &m->imports[i]; char e[300];
        switch (im->kind) {
        case WK_FUNC: if (!iv[i].func) { snprintf(e, sizeof e, "WebAssembly.Instance(): Import #%u \"%s\" \"%s\": function import requires a callable", i, im->mod, im->name); LFAIL(e); }
            if (!iv[i].func->host && !wasm_type_eq(iv[i].func->type, &m->types[im->type])) { snprintf(e, sizeof e, "WebAssembly.Instance(): Import #%u \"%s\" \"%s\": imported function does not match the expected type", i, im->mod, im->name); LFAIL(e); }
            if (iv[i].func->host && !iv[i].func->inst) { WFuncInst *h = wasm_host_func(&m->types[im->type], iv[i].func->host); h->jsobj = iv[i].func->jsobj; in->funcs[kf++] = h; }
            else in->funcs[kf++] = iv[i].func;
            break;
        case WK_TABLE: if (!iv[i].table) { snprintf(e, sizeof e, "WebAssembly.Instance(): Import #%u \"%s\" \"%s\": table import requires a WebAssembly.Table", i, im->mod, im->name); LFAIL(e); }
            if (iv[i].table->n < im->min) LFAIL("WebAssembly.Instance(): table import is smaller than declared"); in->tables[kt++] = iv[i].table; break;
        case WK_MEM: if (!iv[i].mem) { snprintf(e, sizeof e, "WebAssembly.Instance(): Import #%u \"%s\" \"%s\": memory import must be a WebAssembly.Memory object", i, im->mod, im->name); LFAIL(e); }
            if (iv[i].mem->pages < im->min) LFAIL("WebAssembly.Instance(): memory import has fewer pages than declared"); in->mems[km++] = iv[i].mem; break;
        case WK_GLOBAL: if (!iv[i].global) { snprintf(e, sizeof e, "WebAssembly.Instance(): Import #%u \"%s\" \"%s\": global import must be a number, valid Wasm reference, or WebAssembly.Global object", i, im->mod, im->name); LFAIL(e); }
            in->globals[kg++] = iv[i].global; break;
        }
    }
    for (u32 i = 0; i < m->nfuncs; i++) { WFuncInst *f = wa(sizeof *f); f->inst = in; f->idx = m->nifunc + i; f->type = &m->types[m->funcs[i].type]; in->funcs[kf++] = f; }
    for (u32 i = 0; i < m->ntables; i++) { WTable *t = wasm_table_new(m->tables[i].min, m->tables[i].max, m->tables[i].hasmax, m->tables[i].et); if (!t) LFAIL("WebAssembly.Instance(): Out of memory: Cannot allocate Wasm table"); in->tables[kt++] = t; }
    for (u32 i = 0; i < m->nmems; i++) { WMem *mm = wasm_mem_new(m->mems[i].min, m->mems[i].max, m->mems[i].hasmax); if (!mm) LFAIL("WebAssembly.Instance(): Out of memory: Cannot allocate Wasm memory for new instance"); in->mems[km++] = mm; }
    for (u32 i = 0; i < m->nglobals; i++) { WGlobal *g = wa(sizeof *g); g->vt = m->globals[i].vt; g->mut = m->globals[i].mut; in->globals[kg++] = g; if (!eval_const(in, m->globals[i].init, &g->v)) LFAIL("WebAssembly.Instance(): expresión constante no válida"); }
    // segmentos activos: tablas y memoria
    for (u32 i = 0; i < m->nelems; i++) {
        WElem *e = &m->elems[i];
        if (e->mode == 2) { in->edrop[i] = 1; continue; }
        if (e->mode != 0) continue;
        u64 off; if (!eval_const(in, e->offexpr, &off)) LFAIL("WebAssembly.Instance(): desplazamiento no válido");
        WTable *t = e->table < in->nt ? in->tables[e->table] : 0;
        if (!t || (u64)(u32)off + e->n > t->n) LFAIL("WebAssembly.Instance(): table index is out of bounds");
        for (u32 k = 0; k < e->n; k++) { u64 v = 0; if (e->fidx) { if (e->fidx[k] >= in->nf) LFAIL("función inexistente en un segmento"); v = (u64)(uintptr_t)in->funcs[e->fidx[k]]; } else eval_const(in, e->items[k], &v); t->e[(u32)off + k] = (WFuncInst *)(uintptr_t)v; }
        in->edrop[i] = 1;
    }
    for (u32 i = 0; i < m->ndatas; i++) {
        WData *d = &m->datas[i]; if (d->mode != 0) continue;
        u64 off; if (!eval_const(in, d->offexpr, &off)) LFAIL("WebAssembly.Instance(): desplazamiento no válido");
        WMem *mm = in->nm ? in->mems[0] : 0;
        if (!mm || (u64)(u32)off + d->n > mm->size) LFAIL("WebAssembly.Instance(): data segment is out of bounds");
        memcpy(mm->data + (u32)off, d->p, d->n); in->ddrop[i] = 1;
    }
    return in;
    #undef LFAIL
}
int wasm_run_start(WInst *in, char *err, int errmax) {
    if (!in->m->hasstart) return 0;
    if (in->m->start >= in->nf) { snprintf(err, (size_t)errmax, "función start inexistente"); return 1; }
    u64 res[1]; return wasm_call(in->funcs[in->m->start], 0, res, err, errmax);
}
WFuncInst *wasm_inst_func(WInst *in, uint32_t i) { return i < in->nf ? in->funcs[i] : 0; }
WMem *wasm_inst_mem(WInst *in, uint32_t i) { return i < in->nm ? in->mems[i] : 0; }
WTable *wasm_inst_table(WInst *in, uint32_t i) { return i < in->nt ? in->tables[i] : 0; }
WGlobal *wasm_inst_global(WInst *in, uint32_t i) { return i < in->ng ? in->globals[i] : 0; }
