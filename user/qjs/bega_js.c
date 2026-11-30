// Bega OS — puente entre la interfaz y QuickJS. Creado por Arnau.
//
// Bega Web usa QuickJS (de Fabrice Bellard y Charlie Gordon, licencia MIT): un motor de
// JavaScript completo (ES2023: clases, promesas, async/await, módulos, expresiones regulares,
// JSON, Proxy, BigInt...). Encima, dom.js da a las páginas el "navegador": document, eventos,
// temporizadores, fetch... Este archivo une las dos cosas con la interfaz de Bega.
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "quickjs.h"
#include "bjs.h"
#include "dom_js.h"

unsigned long long ui_mono_ns(void);
size_t bega_malloc_total(void);

// ---------------- colas de mensajes hacia la interfaz ----------------
#define QN 64
struct msg { int id, len; char *s; };
struct q { struct msg m[QN]; int head, n; };
static void q_push(struct q *q, int id, const char *s, int len) {
    if (q->n == QN) { free(q->m[q->head].s); q->head = (q->head + 1) % QN; q->n--; }
    struct msg *m = &q->m[(q->head + q->n) % QN];
    m->id = id; m->len = len; m->s = malloc((size_t)len + 1); if (m->s) { memcpy(m->s, s, (size_t)len); m->s[len] = 0; }
    q->n++;
}
static int q_pop(struct q *q, int *id, char *out, int max) {
    if (!q->n) return 0;
    struct msg *m = &q->m[q->head]; q->head = (q->head + 1) % QN; q->n--;
    if (id) *id = m->id;
    if (out && max > 0) { int k = 0; if (m->s) for (; m->s[k] && k < max - 1; k++) out[k] = m->s[k]; out[k] = 0; }
    free(m->s); return 1;
}
static int q_pop_bin(struct q *q, int *id, char *out, int max, int *len) {
    if (!q->n) return 0;
    struct msg *m = &q->m[q->head]; q->head = (q->head + 1) % QN; q->n--;
    if (id) *id = m->id;
    int n = m->len; if (n > max - 1) n = max - 1; if (n < 0) n = 0;
    if (m->s) memcpy(out, m->s, (size_t)n); out[n] = 0; *len = n;
    free(m->s); return 1;
}
void wasm_js_init(JSContext *c, JSValue b, int (*stop)(void)); void wasm_js_reset(void);
void canvas_js_init(JSContext *c, JSValue b); void canvas_reset(void);
static int deadline_passed(void);
static struct q q_nav, q_notify, q_req, q_log, q_ws;
static int nerrors;

// ---------------- funciones nativas para dom.js ----------------
static unsigned long long deadline;              // para cortar scripts que no terminan
static int deadline_passed(void) { return deadline && ui_mono_ns() > deadline; }
static int interrupt(JSRuntime *rt, void *op) { (void)rt; (void)op; return deadline && ui_mono_ns() > deadline; }
static JSValue n_log(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; size_t l; const char *s = argc ? JS_ToCStringLen(c, &l, v[0]) : 0;
    if (s) { if (!strncmp(s, "Error", 5) || !strncmp(s, "\xe2\x9c\x96", 3)) nerrors++; q_push(&q_log, 0, s, (int)l); JS_FreeCString(c, s); }
    return JS_UNDEFINED;
}
static JSValue n_now(JSContext *c, JSValueConst t, int argc, JSValueConst *v) { (void)t; (void)argc; (void)v; return JS_NewFloat64(c, (double)(ui_mono_ns() / 1000) / 1000.0); }
static JSValue n_notify(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; size_t l; const char *s = argc ? JS_ToCStringLen(c, &l, v[0]) : 0;
    if (s) { q_push(&q_notify, 0, s, (int)l); JS_FreeCString(c, s); } return JS_UNDEFINED;
}
// navegar con un formulario POST (form.submit() desde JavaScript): "\x01" url "\x02" cuerpo
static JSValue n_navpost(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; if (argc < 2) return JS_UNDEFINED;
    size_t ul, bl; const char *u = JS_ToCStringLen(c, &ul, v[0]), *b = JS_ToCStringLen(c, &bl, v[1]);
    if (u && b) { char *m = malloc(ul + bl + 3); if (m) { m[0] = 1; memcpy(m + 1, u, ul); m[1 + ul] = 2; memcpy(m + 2 + ul, b, bl); q_push(&q_nav, 0, m, (int)(ul + bl + 2)); free(m); } }
    if (u) JS_FreeCString(c, u); if (b) JS_FreeCString(c, b); return JS_UNDEFINED;
}
static JSValue n_nav(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; size_t l; const char *s = argc ? JS_ToCStringLen(c, &l, v[0]) : 0;
    if (s) { q_push(&q_nav, 0, s, (int)l); JS_FreeCString(c, s); } return JS_UNDEFINED;
}
static const unsigned char *bytes_of(JSContext *c, JSValueConst v, size_t *n);
static JSValue n_fetch(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    // (id, url, método, cuerpo, cabeceras "Nombre: valor\r\n...") -> "MÉTODO\nURL\nCABECERAS\x01CUERPO"
    (void)t; if (argc < 2) return JS_UNDEFINED;
    int id = 0; JS_ToInt32(c, &id, v[0]);
    const char *u = JS_ToCString(c, v[1]), *m = argc > 2 ? JS_ToCString(c, v[2]) : 0, *b = argc > 3 ? JS_ToCString(c, v[3]) : 0, *h = argc > 4 ? JS_ToCString(c, v[4]) : 0;
    size_t bn = 0; const unsigned char *bb = 0;
    if (argc > 5 && !JS_IsUndefined(v[5]) && !JS_IsNull(v[5])) bb = bytes_of(c, v[5], &bn);    // cuerpo binario
    if (u) {
        size_t n = strlen(u) + (m ? strlen(m) : 3) + (bb ? bn : b ? strlen(b) : 0) + (h ? strlen(h) : 0) + 8;
        char *s = malloc(n);
        if (s) {
            int k = snprintf(s, n, "%s\n%s\n%s\x01", m && *m ? m : "GET", u, h ? h : "");
            if (bb) { memcpy(s + k, bb, bn); k += (int)bn; } else if (b) { size_t l = strlen(b); memcpy(s + k, b, l); k += (int)l; }
            q_push(&q_req, id, s, k); free(s);
        }
    }
    if (u) JS_FreeCString(c, u); if (m) JS_FreeCString(c, m); if (b) JS_FreeCString(c, b); if (h) JS_FreeCString(c, h);
    return JS_UNDEFINED;
}
void web_cookie_get(char *out, int max); void web_cookie_set(const char *v);
int web_ls_load(const char *origin, char *out, int max); void web_ls_save(const char *origin, const char *json, int len);
static JSValue n_cookies(JSContext *c, JSValueConst t, int argc, JSValueConst *v) { (void)t; (void)argc; (void)v; char b[1600]; web_cookie_get(b, sizeof b); return JS_NewString(c, b); }
static JSValue n_setcookie(JSContext *c, JSValueConst t, int argc, JSValueConst *v) { (void)t; if (argc < 1) return JS_UNDEFINED; const char *s = JS_ToCString(c, v[0]); if (s) { web_cookie_set(s); JS_FreeCString(c, s); } return JS_UNDEFINED; }
static JSValue n_lsload(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; if (argc < 1) return JS_NewString(c, "");
    const char *o = JS_ToCString(c, v[0]); if (!o) return JS_NewString(c, "");
    char *b = malloc(512 * 1024 + 1); JSValue r = JS_NewString(c, "");
    if (b) { int n = web_ls_load(o, b, 512 * 1024); JS_FreeValue(c, r); r = JS_NewStringLen(c, b, (size_t)n); free(b); }
    JS_FreeCString(c, o); return r;
}
static JSValue n_lssave(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; if (argc < 2) return JS_UNDEFINED;
    const char *o = JS_ToCString(c, v[0]); size_t l; const char *j = JS_ToCStringLen(c, &l, v[1]);
    if (o && j) web_ls_save(o, j, (int)l);
    if (o) JS_FreeCString(c, o); if (j) JS_FreeCString(c, j);
    return JS_UNDEFINED;
}
// ---- vídeo por streaming (MediaSource): el reproductor está en web.c y video.c ----
void web_mse_open(void); int web_mse_append(int kind, const unsigned char *d, long n);
void web_media_cmd(const char *cmd, double v); int web_media_state(double *o);
void bv_mse_remove(int kind, double s, double e); void bv_mse_abort(int kind); void bv_mse_offset(int kind, double sec);
int  bv_mse_buffered(int kind, int *ms_pairs, int max);
static const unsigned char *bytes_of(JSContext *c, JSValueConst v, size_t *n) {
    size_t off = 0, len = 0, bpe = 0; uint8_t *p = JS_GetArrayBuffer(c, n, v);
    if (p) return p;
    JS_FreeValue(c, JS_GetException(c));
    JSValue ab = JS_GetTypedArrayBuffer(c, v, &off, &len, &bpe);
    if (JS_IsException(ab)) { JS_FreeValue(c, JS_GetException(c)); *n = 0; return 0; }
    size_t tot; p = JS_GetArrayBuffer(c, &tot, ab); JS_FreeValue(c, ab);
    if (!p || off + len > tot) { *n = 0; return 0; }
    *n = len; return p + off;
}

// ---------------- Módulos ES: el código lo descarga dom.js y se guarda aquí hasta compilarlo ----------------
struct modsrc { struct modsrc *next; char *url; char *src; size_t len; };
static struct modsrc *mods;
static void mods_free(void) { while (mods) { struct modsrc *n = mods->next; free(mods->url); free(mods->src); free(mods); mods = n; } }
static JSValue n_mod_put(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; if (argc < 2) return JS_UNDEFINED;
    const char *u = JS_ToCString(c, v[0]); size_t l; const char *s = JS_ToCStringLen(c, &l, v[1]);
    if (u && s) {
        struct modsrc *m = mods; while (m && strcmp(m->url, u)) m = m->next;
        if (!m) { m = calloc(1, sizeof *m); if (m) { m->url = strdup(u); m->next = mods; mods = m; } }
        if (m && !m->src) { m->src = malloc(l + 1); if (m->src) { memcpy(m->src, s, l); m->src[l] = 0; m->len = l; } }
    }
    if (u) JS_FreeCString(c, u); if (s) JS_FreeCString(c, s);
    return JS_UNDEFINED;
}
static char *mod_norm(JSContext *c, const char *base, const char *name, void *op) {
    (void)op; JSValue a[2] = { JS_NewString(c, base ? base : ""), JS_NewString(c, name) };
    JSValue g = JS_GetGlobalObject(c), f = JS_GetPropertyStr(c, g, "__bega_modres"), r = JS_UNDEFINED;
    if (JS_IsFunction(c, f)) r = JS_Call(c, f, g, 2, a);
    JS_FreeValue(c, f); JS_FreeValue(c, g); JS_FreeValue(c, a[0]); JS_FreeValue(c, a[1]);
    if (JS_IsException(r)) return 0;
    const char *s = JS_IsString(r) ? JS_ToCString(c, r) : 0; char *o;
    if (s) { o = js_strdup(c, s); JS_FreeCString(c, s); } else o = js_strdup(c, name);
    JS_FreeValue(c, r); return o;
}
static JSModuleDef *mod_load(JSContext *c, const char *name, void *op) {
    (void)op; struct modsrc *m = mods; while (m && strcmp(m->url, name)) m = m->next;
    if (!m || !m->src) { JS_ThrowReferenceError(c, "no se pudo cargar el módulo %s", name); return 0; }
    JSValue f = JS_Eval(c, m->src, m->len, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(m->src); m->src = 0; m->len = 0;
    if (JS_IsException(f)) return 0;
    JSModuleDef *d = JS_VALUE_GET_PTR(f);
    JSValue meta = JS_GetImportMeta(c, d);
    if (!JS_IsException(meta)) { JS_SetPropertyStr(c, meta, "url", JS_NewString(c, name)); JS_SetPropertyStr(c, meta, "resolve", JS_UNDEFINED); }
    JS_FreeValue(c, meta);
    JS_FreeValue(c, f);
    return d;
}
static JSValue n_mod_load(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {   // (base, url) -> promesa con el namespace
    (void)t; if (argc < 2) return JS_UNDEFINED;
    const char *b = JS_ToCString(c, v[0]), *u = JS_ToCString(c, v[1]);
    JSValue r = b && u ? JS_LoadModule(c, b, u) : JS_UNDEFINED;
    if (b) JS_FreeCString(c, b); if (u) JS_FreeCString(c, u);
    return r;
}
static JSValue n_ws(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {     // (orden, id, a, b): WebSocket hacia el C
    (void)t; if (argc < 2) return JS_UNDEFINED;
    const char *cmd = JS_ToCString(c, v[0]); int id = 0; JS_ToInt32(c, &id, v[1]);
    if (!cmd) return JS_UNDEFINED;
    if (cmd[0] == 'o') {                       // abrir: url, protocolos
        const char *u = argc > 2 ? JS_ToCString(c, v[2]) : 0, *pr = argc > 3 ? JS_ToCString(c, v[3]) : 0;
        size_t ul = u ? strlen(u) : 0, pl = pr ? strlen(pr) : 0; char *m = malloc(ul + pl + 3);
        if (m) { m[0] = 'o'; memcpy(m + 1, u ? u : "", ul); m[1 + ul] = '\n'; memcpy(m + 2 + ul, pr ? pr : "", pl); q_push(&q_ws, id, m, (int)(ul + pl + 2)); free(m); }
        if (u) JS_FreeCString(c, u); if (pr) JS_FreeCString(c, pr);
    } else if (cmd[0] == 't' && argc > 2) {    // texto
        size_t l; const char *d = JS_ToCStringLen(c, &l, v[2]);
        if (d) { char *m = malloc(l + 1); if (m) { m[0] = 't'; memcpy(m + 1, d, l); q_push(&q_ws, id, m, (int)l + 1); free(m); } JS_FreeCString(c, d); }
    } else if (cmd[0] == 'b' && argc > 2) {    // binario (ArrayBuffer)
        size_t l; uint8_t *d = JS_GetArrayBuffer(c, &l, v[2]);
        if (!d) JS_FreeValue(c, JS_GetException(c));
        char *m = malloc(l + 1); if (m) { m[0] = 'b'; if (d) memcpy(m + 1, d, l); q_push(&q_ws, id, m, (int)l + 1); free(m); }
    } else if (cmd[0] == 'c') {                // cerrar: código, motivo
        int code = 0; if (argc > 2) JS_ToInt32(c, &code, v[2]);
        const char *r = argc > 3 ? JS_ToCString(c, v[3]) : 0; char m[160]; snprintf(m, sizeof m, "c%d\n%.120s", code, r ? r : "");
        q_push(&q_ws, id, m, (int)strlen(m)); if (r) JS_FreeCString(c, r);
    }
    JS_FreeCString(c, cmd);
    return JS_UNDEFINED;
}
static JSValue n_run(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {   // (código, nombre): como eval global, pero con el nombre del script en los errores
    (void)t; if (argc < 1) return JS_UNDEFINED;
    size_t l; const char *s = JS_ToCStringLen(c, &l, v[0]); if (!s) return JS_EXCEPTION;
    const char *n = argc > 1 ? JS_ToCString(c, v[1]) : 0;
    JSValue r = JS_Eval(c, s, l, n && *n ? n : "<script>", JS_EVAL_TYPE_GLOBAL);
    JS_FreeCString(c, s); if (n) JS_FreeCString(c, n);
    return r;
}
static JSValue n_mse_open(JSContext *c, JSValueConst t, int argc, JSValueConst *v) { (void)t; (void)argc; (void)v; web_mse_open(); return JS_NewInt32(c, 1); }
static JSValue n_mse_append(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; if (argc < 2) return JS_NewInt32(c, -1);
    int k = 0; JS_ToInt32(c, &k, v[0]); size_t n; const unsigned char *p = bytes_of(c, v[1], &n);
    if (!p) return JS_NewInt32(c, -1);
    return JS_NewInt32(c, web_mse_append(k, p, (long)n));
}
static JSValue n_mse_op(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {     // (op, kind, a, b)
    (void)t; if (argc < 2) return JS_UNDEFINED;
    const char *op = JS_ToCString(c, v[0]); int k = 0; JS_ToInt32(c, &k, v[1]);
    double a = 0, b = 0; if (argc > 2) JS_ToFloat64(c, &a, v[2]); if (argc > 3) JS_ToFloat64(c, &b, v[3]);
    JSValue r = JS_UNDEFINED;
    if (op) {
        if (!strcmp(op, "remove")) bv_mse_remove(k, a, b);
        else if (!strcmp(op, "abort")) bv_mse_abort(k);
        else if (!strcmp(op, "offset")) bv_mse_offset(k, a);
        else if (!strcmp(op, "buffered")) {
            int pr[64]; int n = bv_mse_buffered(k, pr, 32); r = JS_NewArray(c);
            for (int i = 0; i < 2 * n; i++) JS_SetPropertyUint32(c, r, (uint32_t)i, JS_NewFloat64(c, pr[i] / 1000.0));
        }
        JS_FreeCString(c, op);
    }
    return r;
}
static JSValue n_media(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {      // (orden, valor) -> estado
    (void)t;
    if (argc > 0 && JS_IsString(v[0])) { const char *cmd = JS_ToCString(c, v[0]); double x = 0; if (argc > 1) JS_ToFloat64(c, &x, v[1]); if (cmd) { web_media_cmd(cmd, x); JS_FreeCString(c, cmd); } }
    double o[8]; int on = web_media_state(o); if (!on) return JS_NULL;
    JSValue r = JS_NewArray(c);
    for (int i = 0; i < 8; i++) JS_SetPropertyUint32(c, r, (uint32_t)i, JS_NewFloat64(c, o[i]));
    return r;
}
static char page_referrer[300]; static int view_w = 1280, view_h = 800;
void bjs_set_viewport(int w, int h) { if (w > 100 && h > 100) { view_w = w; view_h = h; } }
void bjs_set_referrer(const char *r) { snprintf(page_referrer, sizeof page_referrer, "%s", r ? r : ""); }
static void add_native(JSContext *ctx, const char *url) {
    JSValue g = JS_GetGlobalObject(ctx), b = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, b, "log", JS_NewCFunction(ctx, n_log, "log", 1));
    JS_SetPropertyStr(ctx, b, "now", JS_NewCFunction(ctx, n_now, "now", 0));
    JS_SetPropertyStr(ctx, b, "notify", JS_NewCFunction(ctx, n_notify, "notify", 1));
    JS_SetPropertyStr(ctx, b, "nav", JS_NewCFunction(ctx, n_nav, "nav", 1));
    JS_SetPropertyStr(ctx, b, "navpost", JS_NewCFunction(ctx, n_navpost, "navpost", 2));
    JS_SetPropertyStr(ctx, b, "fetch", JS_NewCFunction(ctx, n_fetch, "fetch", 6));
    JS_SetPropertyStr(ctx, b, "cookies", JS_NewCFunction(ctx, n_cookies, "cookies", 0));
    JS_SetPropertyStr(ctx, b, "setcookie", JS_NewCFunction(ctx, n_setcookie, "setcookie", 1));
    JS_SetPropertyStr(ctx, b, "lsload", JS_NewCFunction(ctx, n_lsload, "lsload", 1));
    JS_SetPropertyStr(ctx, b, "lssave", JS_NewCFunction(ctx, n_lssave, "lssave", 2));
    JS_SetPropertyStr(ctx, b, "mse_open", JS_NewCFunction(ctx, n_mse_open, "mse_open", 0));
    JS_SetPropertyStr(ctx, b, "mse_append", JS_NewCFunction(ctx, n_mse_append, "mse_append", 2));
    JS_SetPropertyStr(ctx, b, "mse", JS_NewCFunction(ctx, n_mse_op, "mse", 4));
    JS_SetPropertyStr(ctx, b, "media", JS_NewCFunction(ctx, n_media, "media", 2));
    JS_SetPropertyStr(ctx, b, "run", JS_NewCFunction(ctx, n_run, "run", 2));
    JS_SetPropertyStr(ctx, b, "ws", JS_NewCFunction(ctx, n_ws, "ws", 4));
    wasm_js_init(ctx, b, deadline_passed); canvas_js_init(ctx, b);
    JS_SetPropertyStr(ctx, b, "mod_put", JS_NewCFunction(ctx, n_mod_put, "mod_put", 2));
    JS_SetPropertyStr(ctx, b, "mod_load", JS_NewCFunction(ctx, n_mod_load, "mod_load", 2));
    JS_SetPropertyStr(ctx, b, "url", JS_NewString(ctx, url));
    JS_SetPropertyStr(ctx, b, "referrer", JS_NewString(ctx, page_referrer));
    { extern int rnd_prefers_dark; JS_SetPropertyStr(ctx, b, "dark", JS_NewInt32(ctx, rnd_prefers_dark)); } JS_SetPropertyStr(ctx, b, "vw", JS_NewInt32(ctx, view_w)); JS_SetPropertyStr(ctx, b, "vh", JS_NewInt32(ctx, view_h));
    JS_SetPropertyStr(ctx, g, "__bega", b);
    JS_FreeValue(ctx, g);
}
static void report(JSContext *ctx) {
    JSValue e = JS_GetException(ctx);
    const char *s = JS_ToCString(ctx, e);
    char line[400]; snprintf(line, sizeof line, "Error: %s", s ? s : "?");
    if (JS_IsObject(e)) {
        JSValue st = JS_GetPropertyStr(ctx, e, "stack");
        const char *ss = JS_ToCString(ctx, st);
        if (ss && *ss) { int n = (int)strlen(line); snprintf(line + n, sizeof line - (size_t)n, " %.*s", 200, ss); }
        if (ss) JS_FreeCString(ctx, ss);
        JS_FreeValue(ctx, st);
    }
    q_push(&q_log, 0, line, (int)strlen(line)); nerrors++;
    if (s) JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, e);
}
static void run_jobs(JSRuntime *rt) {
    JSContext *c2;
    for (int i = 0; i < 10000; i++) { int r = JS_ExecutePendingJob(rt, &c2); if (r < 0) { report(c2); continue; } if (r == 0) break; }   // un trabajo que falla no para los demás
}
static JSValue call_global(JSContext *ctx, const char *fn, int argc, JSValueConst *argv) {
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, fn), r = JS_UNDEFINED;
    if (JS_IsFunction(ctx, f)) { r = JS_Call(ctx, f, g, argc, argv); if (JS_IsException(r)) { report(ctx); r = JS_UNDEFINED; } }
    JS_FreeValue(ctx, f); JS_FreeValue(ctx, g);
    return r;
}
static void on_reject(JSContext *c, JSValueConst p, JSValueConst reason, int handled, void *op) {   // promesas rechazadas sin catch
    (void)p; (void)op; if (handled) return;
    JSValue js = JS_IsObject(reason) && !JS_IsError(c, reason) ? JS_JSONStringify(c, reason, JS_UNDEFINED, JS_UNDEFINED) : JS_UNDEFINED;
    if (JS_IsException(js)) { JS_FreeValue(c, JS_GetException(c)); js = JS_UNDEFINED; }
    const char *m = JS_IsString(js) ? JS_ToCString(c, js) : JS_ToCString(c, reason); JS_FreeValue(c, js); JSValue st = JS_IsObject(reason) ? JS_GetPropertyStr(c, reason, "stack") : JS_UNDEFINED;
    const char *s = JS_IsString(st) ? JS_ToCString(c, st) : 0;
    char b[700]; snprintf(b, sizeof b, "Error (promesa): %s%s%.400s", m ? m : "?", s ? "\n" : "", s ? s : "");
    q_push(&q_log, 0, b, (int)strlen(b));
    if (m) JS_FreeCString(c, m); if (s) JS_FreeCString(c, s); JS_FreeValue(c, st);
}
static JSContext *new_ctx(JSRuntime **prt, const char *url, int with_dom) {
    JSRuntime *rt = JS_NewRuntime(); if (!rt) return 0;
    JS_SetMemoryLimit(rt, 320u << 20);
    JS_SetMaxStackSize(rt, 768u << 10);
    JS_SetInterruptHandler(rt, interrupt, 0);
    JS_SetHostPromiseRejectionTracker(rt, on_reject, 0);
    JS_SetModuleLoaderFunc(rt, mod_norm, mod_load, 0);
    JSContext *ctx = JS_NewContext(rt); if (!ctx) { JS_FreeRuntime(rt); return 0; }
    add_native(ctx, url);
    if (with_dom) {
        JSValue r = JS_Eval(ctx, dom_js, dom_js_len, "dom.js", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(r)) report(ctx);
        JS_FreeValue(ctx, r);
    }
    *prt = rt;
    return ctx;
}

// ---------------- Terminal ----------------
static JSRuntime *trt; static JSContext *tctx;
void bjs_term_eval(const char *code, char *out, int max) {
    out[0] = 0;
    if (!tctx) {
        tctx = new_ctx(&trt, "about:terminal", 0);
        if (!tctx) { snprintf(out, (size_t)max, "No hay memoria para JavaScript"); return; }
        const char *pre = "globalThis.console={log:(...a)=>__bega.log(a.map(x=>typeof x==='string'?x:(()=>{try{return JSON.stringify(x)}catch(e){return String(x)}})()).join(' '))};"
                          "console.info=console.warn=console.error=console.log;globalThis.print=console.log;";
        JSValue r = JS_Eval(tctx, pre, strlen(pre), "<terminal>", JS_EVAL_TYPE_GLOBAL); JS_FreeValue(tctx, r);
    }
    deadline = ui_mono_ns() + 3000000000ull;
    JSValue r = JS_Eval(tctx, code, strlen(code), "<terminal>", JS_EVAL_TYPE_GLOBAL);
    run_jobs(trt);
    deadline = 0;
    int k = 0; char line[300];
    while (q_pop(&q_log, 0, line, sizeof line)) { k += snprintf(out + k, (size_t)(max - k > 0 ? max - k : 0), "%s\n", line); if (k >= max) break; }
    if (JS_IsException(r)) {
        JSValue e = JS_GetException(tctx); const char *s = JS_ToCString(tctx, e);
        snprintf(out + (k < max ? k : max - 1), (size_t)(max - k > 0 ? max - k : 1), "%s%s", s ? s : "Error", ui_mono_ns() > 0 && s && strstr(s, "interrupted") ? " (más de 3 s)" : "");
        if (s) JS_FreeCString(tctx, s); JS_FreeValue(tctx, e);
    } else if (!JS_IsUndefined(r)) {
        JSValue j = JS_IsString(r) ? JS_DupValue(tctx, r) : JS_JSONStringify(tctx, r, JS_UNDEFINED, JS_UNDEFINED);
        const char *s = JS_IsUndefined(j) || JS_IsException(j) ? JS_ToCString(tctx, r) : JS_ToCString(tctx, j);
        if (JS_IsException(j)) { JSValue e = JS_GetException(tctx); JS_FreeValue(tctx, e); }
        snprintf(out + (k < max ? k : max - 1), (size_t)(max - k > 0 ? max - k : 1), "%s", s ? s : "");
        if (s) JS_FreeCString(tctx, s);
        JS_FreeValue(tctx, j);
    } else if (k > 0) out[k - 1] = 0;
    JS_FreeValue(tctx, r);
}

// ---------------- Páginas ----------------
static JSRuntime *prt; static JSContext *pctx;
static int nscripts; static char **ssrc;
void bjs_page_end(void) {
    if (pctx) { wasm_js_reset(); canvas_reset(); JS_FreeContext(pctx); JS_FreeRuntime(prt); pctx = 0; prt = 0; }
    mods_free();
    if (ssrc) { for (int i = 0; i < nscripts; i++) free(ssrc[i]); free(ssrc); ssrc = 0; }
    nscripts = 0;
    while (q_pop(&q_req, 0, 0, 0)) ;
    while (q_pop(&q_ws, 0, 0, 0)) ;
    while (q_pop(&q_nav, 0, 0, 0)) ;
    nerrors = 0;
}
int bjs_active(void) { return pctx != 0; }
int bjs_errors(void) { return nerrors; }
unsigned long long bjs_heap_bytes(void) { return bega_malloc_total(); }
int bjs_page_begin(const char *html, int len, const char *url) {
    bjs_page_end();
    while (q_pop(&q_log, 0, 0, 0)) ;
    pctx = new_ctx(&prt, url, 1);
    if (!pctx) return -1;
    deadline = ui_mono_ns() + 4000000000ull;
    JSValue h = JS_NewStringLen(pctx, html, (size_t)len);
    JSValue r = call_global(pctx, "__bega_load", 1, &h);
    JS_FreeValue(pctx, h);
    deadline = 0;
    // lista de scripts: [{src, defer}, ...]
    const char *js = JS_ToCString(pctx, r);
    JS_FreeValue(pctx, r);
    if (!js) return 0;
    int n = 0; for (const char *p = js; *p; p++) if (*p == '{') n++;
    ssrc = calloc((size_t)(n ? n : 1), sizeof(char *)); nscripts = n;
    int i = 0;
    for (const char *p = js; *p && i < n; p++) if (*p == '{') {
        const char *q = strstr(p, "\"src\":\""); if (!q) { i++; continue; }
        q += 7; const char *e = q; while (*e && *e != '"') { if (*e == '\\' && e[1]) e++; e++; }
        int l = (int)(e - q); ssrc[i] = malloc((size_t)l + 1); if (ssrc[i]) { memcpy(ssrc[i], q, (size_t)l); ssrc[i][l] = 0; }
        i++;
    }
    JS_FreeCString(pctx, js);
    return n;
}
int bjs_script_src(int i, char *url, int max) {
    if (i < 0 || i >= nscripts || !ssrc || !ssrc[i] || !ssrc[i][0]) return 0;
    snprintf(url, (size_t)max, "%s", ssrc[i]); return 1;
}
static void run_script(int i, JSValue code) {
    JSValue a[2] = { JS_NewInt32(pctx, i), code };
    deadline = ui_mono_ns() + 60000000000ull;
    JSValue r = call_global(pctx, "__bega_run", 2, a);
    JS_FreeValue(pctx, r); JS_FreeValue(pctx, a[0]);
    run_jobs(prt);
    deadline = 0;
}
void bjs_script_run_inline(int i) {
    if (!pctx) return;
    JSValue a = JS_NewInt32(pctx, i), code = call_global(pctx, "__bega_inline", 1, &a);
    run_script(i, code); JS_FreeValue(pctx, code);
}
void bjs_script_run_code(int i, const char *code, int len) {
    if (!pctx) return;
    JSValue c = JS_NewStringLen(pctx, code, (size_t)len);
    run_script(i, c); JS_FreeValue(pctx, c);
}
void bjs_page_ready(void) {
    if (!pctx) return;
    deadline = ui_mono_ns() + 3000000000ull;
    JSValue r = call_global(pctx, "__bega_ready", 0, 0); JS_FreeValue(pctx, r);
    run_jobs(prt); deadline = 0;
}
void bjs_tick(void) {
    if (!pctx) return;
    deadline = ui_mono_ns() + 4000000000ull;
    JSValue now = JS_NewFloat64(pctx, (double)(ui_mono_ns() / 1000) / 1000.0);
    JSValue r = call_global(pctx, "__bega_tick", 1, &now); JS_FreeValue(pctx, r);
    run_jobs(prt); deadline = 0;
}
int bjs_dirty(void) {
    if (!pctx) return 0;
    JSValue r = call_global(pctx, "__bega_dirty", 0, 0);
    int d = JS_ToBool(pctx, r); JS_FreeValue(pctx, r); return d;
}
char *bjs_page_html(int *len) {
    *len = 0; if (!pctx) return 0;
    JSValue r = call_global(pctx, "__bega_html", 0, 0);
    if (!JS_IsString(r)) { JS_FreeValue(pctx, r); return 0; }   // si falla, se queda la versión anterior
    size_t l; const char *s = JS_ToCStringLen(pctx, &l, r);
    char *out = 0;
    if (s) { out = malloc(l + 1); if (out) { memcpy(out, s, l); out[l] = 0; *len = (int)l; } JS_FreeCString(pctx, s); }
    JS_FreeValue(pctx, r);
    return out;
}
void bjs_free(void *p) { free(p); }
void bjs_click(int id) {
    if (!pctx) return;
    JSValue a = JS_NewInt32(pctx, id);
    deadline = ui_mono_ns() + 10000000000ull;   // lo que hace la página al pulsar puede tardar (Moodle, en un PC lento): no se corta
    JSValue r = call_global(pctx, "__bega_click", 1, &a); JS_FreeValue(pctx, r);
    run_jobs(prt); deadline = 0;
}
void bjs_set_boxes(const float *f, int n, int scroll) {        // dónde ha quedado cada elemento (nid, x, y, w, h)
    if (!pctx) return;
    JSValue a[2] = { JS_NewArrayBufferCopy(pctx, (const uint8_t *)f, (size_t)n * sizeof(float)), JS_NewInt32(pctx, scroll) };
    deadline = ui_mono_ns() + 2000000000ull;
    JSValue r = call_global(pctx, "__bega_boxes", 2, a); JS_FreeValue(pctx, r); JS_FreeValue(pctx, a[0]);
    deadline = 0;
}
int bjs_pointer(const char *kind, int nid, int x, int y, int cid) {   // 0 nada, 1 la página lo ha cancelado, 2 hecho
    if (!pctx) return 0;
    JSValue a[5] = { JS_NewString(pctx, kind), JS_NewInt32(pctx, nid), JS_NewInt32(pctx, x), JS_NewInt32(pctx, y), JS_NewInt32(pctx, cid) };
    deadline = ui_mono_ns() + (kind[0] == 'm' || kind[0] == 'l' ? 2000000000ull : 10000000000ull);   // pasar el ratón: 2 s; un clic: hasta 10 s
    JSValue r = call_global(pctx, "__bega_pointer", 5, a); int32_t v = 0; JS_ToInt32(pctx, &v, r); JS_FreeValue(pctx, r); JS_FreeValue(pctx, a[0]);
    run_jobs(prt); deadline = 0;
    return v;
}
int bjs_key(int nid, const char *key, const char *val) {   // tecla en un campo: 0 hecho, 1 la página la ha cancelado, 2 Intro ya enviado por la página
    if (!pctx) return 0;
    JSValue a[3] = { JS_NewInt32(pctx, nid), JS_NewString(pctx, key), val ? JS_NewString(pctx, val) : JS_NULL };
    deadline = ui_mono_ns() + 10000000000ull;
    JSValue r = call_global(pctx, "__bega_key", 3, a); int32_t v = 0; JS_ToInt32(pctx, &v, r); JS_FreeValue(pctx, r); JS_FreeValue(pctx, a[1]); JS_FreeValue(pctx, a[2]);
    run_jobs(prt); deadline = 0;
    return v;
}
void bjs_exit_fs(void) { if (!pctx) return; deadline = ui_mono_ns() + 2000000000ull; JSValue r = call_global(pctx, "__bega_exit_fs", 0, 0); JS_FreeValue(pctx, r); run_jobs(prt); deadline = 0; }
void bjs_set_url(const char *url) {
    if (!pctx) return;
    JSValue g = JS_GetGlobalObject(pctx), b = JS_GetPropertyStr(pctx, g, "__bega");
    JS_SetPropertyStr(pctx, b, "url", JS_NewString(pctx, url));
    JS_FreeValue(pctx, b); JS_FreeValue(pctx, g);
}
int bjs_take_nav(char *url, int max) { return q_pop(&q_nav, 0, url, max); }
int bjs_take_notify(char *msg, int max) { return q_pop(&q_notify, 0, msg, max); }
int bjs_take_request(int *id, char *url, int max) { return q_pop(&q_req, id, url, max); }
int bjs_take_request_bin(int *id, char *buf, int max, int *len) { return q_pop_bin(&q_req, id, buf, max, len); }
int bjs_take_ws(int *id, char *buf, int max, int *len) { return q_pop_bin(&q_ws, id, buf, max, len); }
void bjs_ws_event(int id, int kind, const unsigned char *d, int n, int code) {
    if (!pctx) return;
    JSValue data = kind == 3 ? JS_NewArrayBufferCopy(pctx, d ? d : (const uint8_t *)"", d ? (size_t)n : 0) : JS_NewStringLen(pctx, d ? (const char *)d : "", d ? (size_t)n : 0);
    JSValue a[4] = { JS_NewInt32(pctx, id), JS_NewInt32(pctx, kind), data, JS_NewInt32(pctx, code) };
    deadline = ui_mono_ns() + 5000000000ull;
    JSValue r = call_global(pctx, "__bega_ws", 4, a); JS_FreeValue(pctx, r);
    for (int i = 0; i < 4; i++) JS_FreeValue(pctx, a[i]);
    run_jobs(prt); deadline = 0;
}
int bjs_take_log(char *line, int max) { return q_pop(&q_log, 0, line, max); }
void bjs_request_done2(int id, int status, const char *body, int len, const char *url, const char *hdrs) {
    if (!pctx) return;
    // el cuerpo va como texto y también como bytes (ArrayBuffer), para los vídeos y demás binarios
    JSValue a[6] = { JS_NewInt32(pctx, id), JS_NewInt32(pctx, status), JS_NewStringLen(pctx, body ? body : "", body ? (size_t)len : 0),
                     JS_NewString(pctx, hdrs && hdrs[0] ? hdrs : "{}"), JS_NewString(pctx, url ? url : ""),
                     JS_NewArrayBufferCopy(pctx, (const uint8_t *)(body ? body : ""), body ? (size_t)len : 0) };
    deadline = ui_mono_ns() + 10000000000ull;
    JSValue r = call_global(pctx, "__bega_net", 6, a); JS_FreeValue(pctx, r);
    for (int i = 0; i < 6; i++) JS_FreeValue(pctx, a[i]);
    run_jobs(prt); deadline = 0;
}
void bjs_request_done(int id, int status, const char *body, int len, const char *url) { bjs_request_done2(id, status, body, len, url, 0); }
// Evalúa código en la página (consola de depuración): el resultado va como texto.
void bjs_page_eval(const char *code, char *out, int max) {
    out[0] = 0; if (!pctx) return;
    deadline = ui_mono_ns() + 3000000000ull;
    JSValue r = JS_Eval(pctx, code, strlen(code), "<consola>", JS_EVAL_TYPE_GLOBAL);
    run_jobs(prt); deadline = 0;
    if (JS_IsException(r)) { JSValue e = JS_GetException(pctx); const char *s = JS_ToCString(pctx, e); JSValue st = JS_GetPropertyStr(pctx, e, "stack"); const char *t = JS_IsString(st) ? JS_ToCString(pctx, st) : 0;
        snprintf(out, (size_t)max, "%s\n%s", s ? s : "Error", t ? t : ""); if (s) JS_FreeCString(pctx, s); if (t) JS_FreeCString(pctx, t); JS_FreeValue(pctx, st); JS_FreeValue(pctx, e); }
    else { const char *s = JS_ToCString(pctx, r); snprintf(out, (size_t)max, "%s", s ? s : ""); if (s) JS_FreeCString(pctx, s); }
    JS_FreeValue(pctx, r);
}
