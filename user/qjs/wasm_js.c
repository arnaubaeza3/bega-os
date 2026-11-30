// Bega OS — WebAssembly para las páginas: enlace entre el intérprete (wasm.c) y QuickJS.
// Creado por Arnau.
//
// Lo nativo es poco: compilar, instanciar, llamar y las memorias/tablas/globales.
// El objeto WebAssembly que ve la página (Module, Instance, Memory, Table,
// Global, instantiate, instantiateStreaming…) lo monta dom.js encima.
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "quickjs.h"
#include "wasm.h"

static JSContext *wctx;
static int (*should_stop)(void);

// ---- Registro de cosas vivas (se suelta todo al cambiar de página) ----
#define MAXH 65536
static WModule *mods[4096]; static int nmods;
static WInst *insts[4096]; static int ninsts;
static WFuncInst *fns[MAXH]; static JSValue fnjs[MAXH]; static int nfns;     // funciones (de wasm y del anfitrión)
static WMem *memh[1024]; static JSValue membuf[1024]; static int nmemh;
static WTable *tabh[4096]; static int ntabh;
static WGlobal *globh[16384]; static int nglobh;
static JSValue *ext; static int next_, cext;                                // valores externref

void wasm_js_reset(void) {
    if (wctx) {
        for (int i = 0; i < nfns; i++) JS_FreeValue(wctx, fnjs[i]);
        for (int i = 0; i < nmemh; i++) if (!JS_IsUndefined(membuf[i])) { JS_DetachArrayBuffer(wctx, membuf[i]); JS_FreeValue(wctx, membuf[i]); }
        for (int i = 0; i < next_; i++) JS_FreeValue(wctx, ext[i]);
    }
    free(ext); ext = 0; next_ = cext = 0;
    nmods = ninsts = nfns = nmemh = ntabh = nglobh = 0;
    wasm_free_all();
    wctx = 0;
}

static int fn_handle(WFuncInst *f) {                    // número de la función (lo apunta en jsobj)
    if (f->jsobj) return (int)(intptr_t)f->jsobj - 1;
    if (nfns >= MAXH) return -1;
    fns[nfns] = f; fnjs[nfns] = JS_UNDEFINED; f->jsobj = (void *)(intptr_t)(nfns + 1); return nfns++;
}
static int mem_handle(WMem *m) { for (int i = 0; i < nmemh; i++) if (memh[i] == m) return i; if (nmemh >= 1024) return -1; memh[nmemh] = m; membuf[nmemh] = JS_UNDEFINED; return nmemh++; }
static int tab_handle(WTable *t) { for (int i = 0; i < ntabh; i++) if (tabh[i] == t) return i; if (ntabh >= 4096) return -1; tabh[ntabh] = t; return ntabh++; }
static int glob_handle(WGlobal *g) { for (int i = 0; i < nglobh; i++) if (globh[i] == g) return i; if (nglobh >= 16384) return -1; globh[nglobh] = g; return nglobh++; }

static void grow_hook(WMem *m) {                        // la memoria va a crecer (y quizá moverse): las vistas viejas se sueltan
    for (int i = 0; i < nmemh; i++) if (memh[i] == m && !JS_IsUndefined(membuf[i]) && wctx) { JS_DetachArrayBuffer(wctx, membuf[i]); JS_FreeValue(wctx, membuf[i]); membuf[i] = JS_UNDEFINED; }
}

static JSValue throw_wa(JSContext *c, const char *cls, const char *msg) {
    JSValue g = JS_GetGlobalObject(c), wa = JS_GetPropertyStr(c, g, "WebAssembly"), k = JS_GetPropertyStr(c, wa, cls);
    JSValue m = JS_NewString(c, msg), e = JS_IsFunction(c, k) ? JS_CallConstructor(c, k, 1, &m) : JS_NewError(c);
    if (!JS_IsFunction(c, k)) JS_SetPropertyStr(c, e, "message", JS_DupValue(c, m));
    JS_FreeValue(c, m); JS_FreeValue(c, k); JS_FreeValue(c, wa); JS_FreeValue(c, g);
    if (JS_IsException(e)) return e;
    return JS_Throw(c, e);
}

// ---- Valores: JS <-> celdas de 64 bits ----
static JSValue fn_js(JSContext *c, WFuncInst *f);
static int to_cell(JSContext *c, JSValueConst v, uint8_t t, uint64_t *out) {
    switch (t) {
    case WV_I32: { int32_t x; if (JS_ToInt32(c, &x, v)) return -1; *out = (uint32_t)x; return 0; }
    case WV_I64: { int64_t x; if (JS_ToBigInt64(c, &x, v)) return -1; *out = (uint64_t)x; return 0; }
    case WV_F32: { double d; if (JS_ToFloat64(c, &d, v)) return -1; float f = (float)d; uint32_t u; memcpy(&u, &f, 4); *out = u; return 0; }
    case WV_F64: { double d; if (JS_ToFloat64(c, &d, v)) return -1; memcpy(out, &d, 8); return 0; }
    case WV_FUNCREF: {
        if (JS_IsNull(v)) { *out = 0; return 0; }
        JSValue h = JS_GetPropertyStr(c, v, "__bega_wf"); int32_t k = -1;
        if (JS_IsNumber(h)) JS_ToInt32(c, &k, h); JS_FreeValue(c, h);
        if (k < 0 || k >= nfns) { JS_ThrowTypeError(c, "type incompatibility when transforming from/to JS"); return -1; }
        *out = (uint64_t)(uintptr_t)fns[k]; return 0; }
    case WV_EXTERNREF: {
        if (JS_IsNull(v)) { *out = 0; return 0; }
        if (next_ == cext) { int nc = cext ? cext * 2 : 256; JSValue *n = realloc(ext, sizeof(JSValue) * nc); if (!n) { JS_ThrowOutOfMemory(c); return -1; } ext = n; cext = nc; }
        ext[next_] = JS_DupValue(c, v); *out = (uint64_t)(++next_); return 0; }
    }
    JS_ThrowTypeError(c, "type incompatibility when transforming from/to JS"); return -1;
}
static JSValue from_cell(JSContext *c, uint64_t v, uint8_t t) {
    switch (t) {
    case WV_I32: return JS_NewInt32(c, (int32_t)(uint32_t)v);
    case WV_I64: return JS_NewBigInt64(c, (int64_t)v);
    case WV_F32: { float f; uint32_t u = (uint32_t)v; memcpy(&f, &u, 4); return JS_NewFloat64(c, (double)f); }
    case WV_F64: { double d; memcpy(&d, &v, 8); return JS_NewFloat64(c, d); }
    case WV_FUNCREF: return v ? fn_js(c, (WFuncInst *)(uintptr_t)v) : JS_NULL;
    case WV_EXTERNREF: return v && (int)v <= next_ ? JS_DupValue(c, ext[v - 1]) : JS_NULL;
    }
    return JS_UNDEFINED;
}

// ---- Llamar a una función de wasm desde JS ----
static JSValue call_wf(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *data) {
    (void)this_val; (void)magic;
    int32_t k; JS_ToInt32(c, &k, data[0]); if (k < 0 || k >= nfns) return JS_ThrowTypeError(c, "función de wasm ya liberada");
    WFuncInst *f = fns[k]; WType *t = f->type;
    uint64_t args[256], res[64]; if (t->np > 256 || t->nr > 64) return JS_ThrowRangeError(c, "demasiados parámetros");
    for (uint32_t i = 0; i < t->np; i++) { if (to_cell(c, i < (uint32_t)argc ? argv[i] : JS_UNDEFINED, t->p[i], &args[i])) return JS_EXCEPTION; }
    char err[256];
    int r = wasm_call(f, args, res, err, sizeof err);
    if (r == 2) return JS_EXCEPTION;                       // la excepción de JS sigue pendiente
    if (r) return strstr(err, "call stack") ? JS_ThrowRangeError(c, "Maximum call stack size exceeded") : throw_wa(c, strstr(err, "Compiling") ? "CompileError" : "RuntimeError", err);
    if (t->nr == 0) return JS_UNDEFINED;
    if (t->nr == 1) return from_cell(c, res[0], t->r[0]);
    JSValue a = JS_NewArray(c);
    for (uint32_t i = 0; i < t->nr; i++) JS_SetPropertyUint32(c, a, i, from_cell(c, res[i], t->r[i]));
    return a;
}
static JSValue fn_js(JSContext *c, WFuncInst *f) {
    if (f->host && !f->inst) { int k = fn_handle(f); if (k >= 0 && !JS_IsUndefined(fnjs[k])) return JS_DupValue(c, fnjs[k]); }
    int k = fn_handle(f); if (k < 0) return JS_ThrowRangeError(c, "demasiadas funciones de wasm");
    if (!JS_IsUndefined(fnjs[k])) return JS_DupValue(c, fnjs[k]);
    JSValue d = JS_NewInt32(c, k);
    JSValue fn = JS_NewCFunctionData(c, call_wf, (int)f->type->np, 0, 1, &d);
    char nm[16]; snprintf(nm, sizeof nm, "%u", f->idx);
    JS_DefinePropertyValueStr(c, fn, "name", JS_NewString(c, nm), JS_PROP_CONFIGURABLE);
    JS_DefinePropertyValueStr(c, fn, "__bega_wf", JS_NewInt32(c, k), 0);
    fnjs[k] = JS_DupValue(c, fn);
    return fn;
}
// ---- wasm llama a JS ----
static int host_call(WFuncInst *f, const uint64_t *a, uint64_t *res, void *ud) {
    (void)ud; JSContext *c = wctx; if (!c) return 1;
    int k = (int)(intptr_t)f->jsobj - 1;
    JSValue fn = k >= 0 && k < nfns ? fnjs[k] : JS_UNDEFINED;
    if (!JS_IsFunction(c, fn)) { JS_ThrowTypeError(c, "la función importada ya no existe"); return 1; }
    WType *t = f->type; JSValue av[64]; uint32_t n = t->np < 64 ? t->np : 64;
    for (uint32_t i = 0; i < n; i++) av[i] = from_cell(c, a[i], t->p[i]);
    JSValue r = JS_Call(c, fn, JS_UNDEFINED, (int)n, av);
    for (uint32_t i = 0; i < n; i++) JS_FreeValue(c, av[i]);
    if (JS_IsException(r)) return 1;
    int bad = 0;
    if (t->nr == 1) bad = to_cell(c, r, t->r[0], &res[0]);
    else if (t->nr > 1) {
        JSValue it = JS_GetPropertyStr(c, r, "length"); int32_t len = 0; JS_ToInt32(c, &len, it); JS_FreeValue(c, it);
        if ((uint32_t)len != t->nr) { JS_ThrowTypeError(c, "multi-return length mismatch"); bad = 1; }
        for (uint32_t i = 0; i < t->nr && !bad; i++) { JSValue v = JS_GetPropertyUint32(c, r, i); bad = to_cell(c, v, t->r[i], &res[i]); JS_FreeValue(c, v); }
    }
    JS_FreeValue(c, r);
    return bad ? 1 : 0;
}
static int stop_cb(void *ud) { (void)ud; return should_stop ? should_stop() : 0; }

// ---- Funciones nativas (B.wa_*) ----
static uint8_t *bytes_of(JSContext *c, JSValueConst v, size_t *n) {
    uint8_t *p = JS_GetArrayBuffer(c, n, v); if (p) return p;
    JS_FreeValue(c, JS_GetException(c));
    size_t off, len, bpe; JSValue ab = JS_GetTypedArrayBuffer(c, v, &off, &len, &bpe);
    if (JS_IsException(ab)) return 0;
    size_t tot; p = JS_GetArrayBuffer(c, &tot, ab); JS_FreeValue(c, ab);
    if (!p) return 0; *n = len; return p + off;
}
static const char *kind_s(int k) { return k == WK_FUNC ? "function" : k == WK_TABLE ? "table" : k == WK_MEM ? "memory" : k == WK_GLOBAL ? "global" : "tag"; }
static const char *vt_s(int t) { return t == WV_I32 ? "i32" : t == WV_I64 ? "i64" : t == WV_F32 ? "f32" : t == WV_F64 ? "f64" : t == WV_FUNCREF ? "anyfunc" : t == WV_EXTERNREF ? "externref" : "v128"; }

static JSValue n_compile(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {   // (bytes) -> nº de módulo o texto de error
    (void)t; if (argc < 1) return JS_UNDEFINED;
    wctx = c; size_t n = 0; uint8_t *p = bytes_of(c, v[0], &n);
    if (!p) { JS_FreeValue(c, JS_GetException(c)); return JS_NewString(c, "WebAssembly.Module(): Argument 0 must be a buffer source"); }
    char err[300]; WModule *m = wasm_parse(p, n, err, sizeof err);
    if (!m) return JS_NewString(c, err);
    if (nmods >= 4096) return JS_NewString(c, "demasiados módulos");
    mods[nmods] = m; return JS_NewInt32(c, nmods++);
}
static JSValue n_desc(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {      // (mod) -> {imports:[], exports:[]}
    (void)t; int32_t k; if (argc < 1 || JS_ToInt32(c, &k, v[0]) || k < 0 || k >= nmods) return JS_UNDEFINED;
    WModule *m = mods[k]; JSValue o = JS_NewObject(c), im = JS_NewArray(c), ex = JS_NewArray(c);
    for (uint32_t i = 0; i < wasm_nimports(m); i++) { WImport *x = wasm_import(m, i); JSValue e = JS_NewObject(c);
        JS_SetPropertyStr(c, e, "module", JS_NewString(c, x->mod)); JS_SetPropertyStr(c, e, "name", JS_NewString(c, x->name)); JS_SetPropertyStr(c, e, "kind", JS_NewString(c, kind_s(x->kind)));
        if (x->kind == WK_GLOBAL) { JS_SetPropertyStr(c, e, "vt", JS_NewString(c, vt_s(x->vt))); JS_SetPropertyStr(c, e, "mut", JS_NewBool(c, x->mut)); }
        JS_SetPropertyUint32(c, im, i, e); }
    for (uint32_t i = 0; i < wasm_nexports(m); i++) { WExport *x = wasm_export(m, i); JSValue e = JS_NewObject(c);
        JS_SetPropertyStr(c, e, "name", JS_NewString(c, x->name)); JS_SetPropertyStr(c, e, "kind", JS_NewString(c, kind_s(x->kind))); JS_SetPropertyUint32(c, ex, i, e); }
    JS_SetPropertyStr(c, o, "imports", im); JS_SetPropertyStr(c, o, "exports", ex);
    return o;
}
static JSValue n_custom(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {    // (mod, nombre) -> [ArrayBuffer]
    (void)t; int32_t k; if (argc < 2 || JS_ToInt32(c, &k, v[0]) || k < 0 || k >= nmods) return JS_UNDEFINED;
    const char *nm = JS_ToCString(c, v[1]); JSValue a = JS_NewArray(c); uint32_t j = 0;
    for (uint32_t i = 0; nm && i < wasm_ncustoms(mods[k]); i++) { WCustom *x = wasm_custom(mods[k], i); if (!strcmp(x->name, nm)) JS_SetPropertyUint32(c, a, j++, JS_NewArrayBufferCopy(c, x->p, x->n)); }
    if (nm) JS_FreeCString(c, nm);
    return a;
}
// (mod, [[tipo, valor], …]) -> [[nombre, tipo, número], …]   tipo: 'f' función JS, 'w' función de wasm, 'm', 't', 'g'
static JSValue n_inst(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; int32_t k; if (argc < 2 || JS_ToInt32(c, &k, v[0]) || k < 0 || k >= nmods) return JS_ThrowTypeError(c, "módulo no válido");
    wctx = c; wasm_grow_hook = grow_hook;
    WModule *m = mods[k]; uint32_t ni = wasm_nimports(m);
    WImportVal *iv = calloc(ni + 1, sizeof *iv); if (!iv) return JS_ThrowOutOfMemory(c);
    for (uint32_t i = 0; i < ni; i++) {
        JSValue e = JS_GetPropertyUint32(c, v[1], i), ty = JS_GetPropertyUint32(c, e, 0), val = JS_GetPropertyUint32(c, e, 1);
        const char *ts = JS_ToCString(c, ty); int32_t h = -1;
        if (ts && ts[0] == 'f' && JS_IsFunction(c, val)) {
            WImport *im = wasm_import(m, i); WType *ft = wasm_functype(m, im->type);
            WFuncInst *hf = wasm_host_func(ft, (void *)1); int hk = hf ? fn_handle(hf) : -1;
            if (hk >= 0) { fnjs[hk] = JS_DupValue(c, val); iv[i].func = hf; }
        } else if (ts) {
            JS_ToInt32(c, &h, val);
            if (ts[0] == 'w' && h >= 0 && h < nfns) iv[i].func = fns[h];
            else if (ts[0] == 'm' && h >= 0 && h < nmemh) iv[i].mem = memh[h];
            else if (ts[0] == 't' && h >= 0 && h < ntabh) iv[i].table = tabh[h];
            else if (ts[0] == 'g' && h >= 0 && h < nglobh) iv[i].global = globh[h];
        }
        if (ts) JS_FreeCString(c, ts); JS_FreeValue(c, ty); JS_FreeValue(c, val); JS_FreeValue(c, e);
    }
    char err[400]; WInst *in = wasm_instantiate(m, iv, host_call, stop_cb, 0, err, sizeof err); free(iv);
    if (!in) return throw_wa(c, "LinkError", err);
    int r = wasm_run_start(in, err, sizeof err);
    if (r == 2) return JS_EXCEPTION;
    if (r) return throw_wa(c, "RuntimeError", err);
    if (ninsts < 4096) insts[ninsts++] = in;
    JSValue out = JS_NewArray(c);
    for (uint32_t i = 0; i < wasm_nexports(m); i++) {
        WExport *x = wasm_export(m, i); JSValue e = JS_NewArray(c); int hh = -1;
        if (x->kind == WK_FUNC) hh = fn_handle(wasm_inst_func(in, x->idx));
        else if (x->kind == WK_MEM) hh = mem_handle(wasm_inst_mem(in, x->idx));
        else if (x->kind == WK_TABLE) hh = tab_handle(wasm_inst_table(in, x->idx));
        else if (x->kind == WK_GLOBAL) hh = glob_handle(wasm_inst_global(in, x->idx));
        JS_SetPropertyUint32(c, e, 0, JS_NewString(c, x->name)); JS_SetPropertyUint32(c, e, 1, JS_NewString(c, kind_s(x->kind))); JS_SetPropertyUint32(c, e, 2, JS_NewInt32(c, hh));
        if (x->kind == WK_GLOBAL) { WGlobal *g = wasm_inst_global(in, x->idx); JS_SetPropertyUint32(c, e, 3, JS_NewString(c, vt_s(g->vt))); JS_SetPropertyUint32(c, e, 4, JS_NewBool(c, g->mut)); }
        if (x->kind == WK_TABLE) { WTable *tb = wasm_inst_table(in, x->idx); JS_SetPropertyUint32(c, e, 3, JS_NewString(c, vt_s(tb->et))); }
        JS_SetPropertyUint32(c, out, i, e);
    }
    return out;
}
static JSValue n_fn(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {        // (nº) -> función JS
    (void)t; int32_t k; if (argc < 1 || JS_ToInt32(c, &k, v[0]) || k < 0 || k >= nfns) return JS_NULL;
    return fn_js(c, fns[k]);
}
static uint8_t vt_of(const char *s) { return !strcmp(s, "i32") ? WV_I32 : !strcmp(s, "i64") ? WV_I64 : !strcmp(s, "f32") ? WV_F32 : !strcmp(s, "f64") ? WV_F64 : (!strcmp(s, "anyfunc") || !strcmp(s, "funcref")) ? WV_FUNCREF : !strcmp(s, "externref") ? WV_EXTERNREF : 0; }
// Memoria: (orden, nº, a, b)   'n' nueva(ini, máx|-1) · 'b' buffer · 'g' crecer(delta) · 'p' páginas
static JSValue n_mem(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; wctx = c; wasm_grow_hook = grow_hook;
    const char *o = argc > 0 ? JS_ToCString(c, v[0]) : 0; if (!o) return JS_UNDEFINED;
    char op = o[0]; JS_FreeCString(c, o);
    int32_t k = -1, a = 0, b = -1; if (argc > 1) JS_ToInt32(c, &k, v[1]); if (argc > 2) JS_ToInt32(c, &a, v[2]); if (argc > 3) JS_ToInt32(c, &b, v[3]);
    if (op == 'n') { WMem *m = wasm_mem_new((uint32_t)a, b < 0 ? 65536 : (uint32_t)b, b >= 0); if (!m) return JS_ThrowRangeError(c, "WebAssembly.Memory(): could not allocate memory"); return JS_NewInt32(c, mem_handle(m)); }
    if (k < 0 || k >= nmemh) return JS_UNDEFINED;
    WMem *m = memh[k];
    if (op == 'b') {
        if (JS_IsUndefined(membuf[k])) membuf[k] = JS_NewArrayBuffer(c, m->data, (size_t)m->size, 0, 0, 0);
        return JS_DupValue(c, membuf[k]);
    }
    if (op == 'g') { int64_t r = wasm_mem_grow(m, (uint32_t)a); if (r < 0) return JS_ThrowRangeError(c, "WebAssembly.Memory.grow(): Maximum memory size exceeded"); grow_hook(m); return JS_NewInt32(c, (int32_t)r); }
    if (op == 'p') return JS_NewInt32(c, (int32_t)m->pages);
    return JS_UNDEFINED;
}
// Tabla: 'n' nueva(ini, máx|-1, tipo) · 'l' tamaño · 'G' get(i) · 'S' set(i, v) · 'g' grow(n, v)
static JSValue n_tab(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; wctx = c;
    const char *o = argc > 0 ? JS_ToCString(c, v[0]) : 0; if (!o) return JS_UNDEFINED; char op = o[0]; JS_FreeCString(c, o);
    int32_t k = -1, a = 0; if (argc > 1) JS_ToInt32(c, &k, v[1]); if (argc > 2) JS_ToInt32(c, &a, v[2]);
    if (op == 'n') { int32_t mx = -1; if (argc > 3) JS_ToInt32(c, &mx, v[3]); const char *ts = argc > 4 ? JS_ToCString(c, v[4]) : 0; uint8_t et = ts ? vt_of(ts) : WV_FUNCREF; if (ts) JS_FreeCString(c, ts);
        WTable *tb = wasm_table_new((uint32_t)a, mx < 0 ? 10000000 : (uint32_t)mx, mx >= 0, et ? et : WV_FUNCREF); if (!tb) return JS_ThrowRangeError(c, "WebAssembly.Table(): could not allocate table"); return JS_NewInt32(c, tab_handle(tb)); }
    if (k < 0 || k >= ntabh) return JS_UNDEFINED;
    WTable *tb = tabh[k];
    if (op == 'l') return JS_NewInt32(c, (int32_t)tb->n);
    if (op == 'G') { if ((uint32_t)a >= tb->n) return JS_ThrowRangeError(c, "WebAssembly.Table.get(): invalid address"); return from_cell(c, (uint64_t)(uintptr_t)tb->e[a], tb->et); }
    if (op == 'S' || op == 'g') {
        uint64_t cell = 0; if (argc > 3 && !JS_IsUndefined(v[3]) && to_cell(c, v[3], tb->et, &cell)) return JS_EXCEPTION;
        if (op == 'S') { if ((uint32_t)a >= tb->n) return JS_ThrowRangeError(c, "WebAssembly.Table.set(): invalid address"); tb->e[a] = (WFuncInst *)(uintptr_t)cell; return JS_UNDEFINED; }
        int64_t r = wasm_table_grow(tb, (uint32_t)a, (WFuncInst *)(uintptr_t)cell); if (r < 0) return JS_ThrowRangeError(c, "WebAssembly.Table.grow(): failed to grow table"); return JS_NewInt32(c, (int32_t)r);
    }
    return JS_UNDEFINED;
}
// Global: 'n' nueva(tipo, mutable, valor) · 'G' leer · 'S' escribir(valor) · 't' tipo
static JSValue n_glob(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; wctx = c;
    const char *o = argc > 0 ? JS_ToCString(c, v[0]) : 0; if (!o) return JS_UNDEFINED; char op = o[0]; JS_FreeCString(c, o);
    if (op == 'n') {
        const char *ts = argc > 1 ? JS_ToCString(c, v[1]) : 0; uint8_t vt = ts ? vt_of(ts) : 0; if (ts) JS_FreeCString(c, ts);
        if (!vt) return JS_ThrowTypeError(c, "WebAssembly.Global(): Descriptor property 'value' must be a WebAssembly type");
        WGlobal *g = calloc(1, sizeof *g); if (!g) return JS_ThrowOutOfMemory(c);   // vive lo que la página (se pierde poco)
        g->vt = vt; g->mut = argc > 2 && JS_ToBool(c, v[2]);
        if (argc > 3 && !JS_IsUndefined(v[3]) && to_cell(c, v[3], vt, &g->v)) return JS_EXCEPTION;
        return JS_NewInt32(c, glob_handle(g));
    }
    int32_t k = -1; if (argc > 1) JS_ToInt32(c, &k, v[1]); if (k < 0 || k >= nglobh) return JS_UNDEFINED;
    WGlobal *g = globh[k];
    if (op == 'G') return from_cell(c, g->v, g->vt);
    if (op == 'S') { if (!g->mut) return JS_ThrowTypeError(c, "WebAssembly.Global.value: Can't set the value of an immutable global."); uint64_t x; if (to_cell(c, argc > 2 ? v[2] : JS_UNDEFINED, g->vt, &x)) return JS_EXCEPTION; g->v = x; return JS_UNDEFINED; }
    if (op == 't') return JS_NewString(c, vt_s(g->vt));
    return JS_UNDEFINED;
}
// (tipos de parámetros, tipos de resultados, función JS) -> función de wasm (WebAssembly.Function / para tablas)
void wasm_js_init(JSContext *c, JSValue b, int (*stop)(void)) {
    should_stop = stop; wctx = c;
    JS_SetPropertyStr(c, b, "wa_compile", JS_NewCFunction(c, n_compile, "wa_compile", 1));
    JS_SetPropertyStr(c, b, "wa_desc", JS_NewCFunction(c, n_desc, "wa_desc", 1));
    JS_SetPropertyStr(c, b, "wa_custom", JS_NewCFunction(c, n_custom, "wa_custom", 2));
    JS_SetPropertyStr(c, b, "wa_inst", JS_NewCFunction(c, n_inst, "wa_inst", 2));
    JS_SetPropertyStr(c, b, "wa_fn", JS_NewCFunction(c, n_fn, "wa_fn", 1));
    JS_SetPropertyStr(c, b, "wa_mem", JS_NewCFunction(c, n_mem, "wa_mem", 4));
    JS_SetPropertyStr(c, b, "wa_tab", JS_NewCFunction(c, n_tab, "wa_tab", 5));
    JS_SetPropertyStr(c, b, "wa_glob", JS_NewCFunction(c, n_glob, "wa_glob", 4));
}
