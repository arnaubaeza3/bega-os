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
struct msg { int id; char *s; };
struct q { struct msg m[QN]; int head, n; };
static void q_push(struct q *q, int id, const char *s, int len) {
    if (q->n == QN) { free(q->m[q->head].s); q->head = (q->head + 1) % QN; q->n--; }
    struct msg *m = &q->m[(q->head + q->n) % QN];
    m->id = id; m->s = malloc((size_t)len + 1); if (m->s) { memcpy(m->s, s, (size_t)len); m->s[len] = 0; }
    q->n++;
}
static int q_pop(struct q *q, int *id, char *out, int max) {
    if (!q->n) return 0;
    struct msg *m = &q->m[q->head]; q->head = (q->head + 1) % QN; q->n--;
    if (id) *id = m->id;
    if (out && max > 0) { int k = 0; if (m->s) for (; m->s[k] && k < max - 1; k++) out[k] = m->s[k]; out[k] = 0; }
    free(m->s); return 1;
}
static struct q q_nav, q_notify, q_req, q_log;
static int nerrors;

// ---------------- funciones nativas para dom.js ----------------
static unsigned long long deadline;              // para cortar scripts que no terminan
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
static JSValue n_nav(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    (void)t; size_t l; const char *s = argc ? JS_ToCStringLen(c, &l, v[0]) : 0;
    if (s) { q_push(&q_nav, 0, s, (int)l); JS_FreeCString(c, s); } return JS_UNDEFINED;
}
static JSValue n_fetch(JSContext *c, JSValueConst t, int argc, JSValueConst *v) {
    // (id, url, método, cuerpo, cabeceras "Nombre: valor\r\n...") -> "MÉTODO\nURL\nCABECERAS\x01CUERPO"
    (void)t; if (argc < 2) return JS_UNDEFINED;
    int id = 0; JS_ToInt32(c, &id, v[0]);
    const char *u = JS_ToCString(c, v[1]), *m = argc > 2 ? JS_ToCString(c, v[2]) : 0, *b = argc > 3 ? JS_ToCString(c, v[3]) : 0, *h = argc > 4 ? JS_ToCString(c, v[4]) : 0;
    if (u) {
        size_t n = strlen(u) + (m ? strlen(m) : 3) + (b ? strlen(b) : 0) + (h ? strlen(h) : 0) + 8;
        char *s = malloc(n);
        if (s) { snprintf(s, n, "%s\n%s\n%s\x01%s", m && *m ? m : "GET", u, h ? h : "", b ? b : ""); q_push(&q_req, id, s, (int)strlen(s)); free(s); }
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
static void add_native(JSContext *ctx, const char *url) {
    JSValue g = JS_GetGlobalObject(ctx), b = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, b, "log", JS_NewCFunction(ctx, n_log, "log", 1));
    JS_SetPropertyStr(ctx, b, "now", JS_NewCFunction(ctx, n_now, "now", 0));
    JS_SetPropertyStr(ctx, b, "notify", JS_NewCFunction(ctx, n_notify, "notify", 1));
    JS_SetPropertyStr(ctx, b, "nav", JS_NewCFunction(ctx, n_nav, "nav", 1));
    JS_SetPropertyStr(ctx, b, "fetch", JS_NewCFunction(ctx, n_fetch, "fetch", 5));
    JS_SetPropertyStr(ctx, b, "cookies", JS_NewCFunction(ctx, n_cookies, "cookies", 0));
    JS_SetPropertyStr(ctx, b, "setcookie", JS_NewCFunction(ctx, n_setcookie, "setcookie", 1));
    JS_SetPropertyStr(ctx, b, "lsload", JS_NewCFunction(ctx, n_lsload, "lsload", 1));
    JS_SetPropertyStr(ctx, b, "lssave", JS_NewCFunction(ctx, n_lssave, "lssave", 2));
    JS_SetPropertyStr(ctx, b, "url", JS_NewString(ctx, url));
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
    for (int i = 0; i < 10000; i++) { int r = JS_ExecutePendingJob(rt, &c2); if (r <= 0) { if (r < 0) report(c2); break; } }
}
static JSValue call_global(JSContext *ctx, const char *fn, int argc, JSValueConst *argv) {
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, fn), r = JS_UNDEFINED;
    if (JS_IsFunction(ctx, f)) { r = JS_Call(ctx, f, g, argc, argv); if (JS_IsException(r)) { report(ctx); r = JS_UNDEFINED; } }
    JS_FreeValue(ctx, f); JS_FreeValue(ctx, g);
    return r;
}
static JSContext *new_ctx(JSRuntime **prt, const char *url, int with_dom) {
    JSRuntime *rt = JS_NewRuntime(); if (!rt) return 0;
    JS_SetMemoryLimit(rt, 256u << 20);
    JS_SetMaxStackSize(rt, 768u << 10);
    JS_SetInterruptHandler(rt, interrupt, 0);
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
    if (pctx) { JS_FreeContext(pctx); JS_FreeRuntime(prt); pctx = 0; prt = 0; }
    if (ssrc) { for (int i = 0; i < nscripts; i++) free(ssrc[i]); free(ssrc); ssrc = 0; }
    nscripts = 0;
    while (q_pop(&q_req, 0, 0, 0)) ;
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
    deadline = ui_mono_ns() + 3000000000ull;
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
    deadline = ui_mono_ns() + 1000000000ull;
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
    deadline = ui_mono_ns() + 2000000000ull;
    JSValue r = call_global(pctx, "__bega_click", 1, &a); JS_FreeValue(pctx, r);
    run_jobs(prt); deadline = 0;
}
void bjs_set_url(const char *url) {
    if (!pctx) return;
    JSValue g = JS_GetGlobalObject(pctx), b = JS_GetPropertyStr(pctx, g, "__bega");
    JS_SetPropertyStr(pctx, b, "url", JS_NewString(pctx, url));
    JS_FreeValue(pctx, b); JS_FreeValue(pctx, g);
}
int bjs_take_nav(char *url, int max) { return q_pop(&q_nav, 0, url, max); }
int bjs_take_notify(char *msg, int max) { return q_pop(&q_notify, 0, msg, max); }
int bjs_take_request(int *id, char *url, int max) { return q_pop(&q_req, id, url, max); }
int bjs_take_log(char *line, int max) { return q_pop(&q_log, 0, line, max); }
void bjs_request_done(int id, int status, const char *body, int len, const char *url) {
    if (!pctx) return;
    JSValue a[5] = { JS_NewInt32(pctx, id), JS_NewInt32(pctx, status), JS_NewStringLen(pctx, body ? body : "", body ? (size_t)len : 0),
                     JS_NewString(pctx, "{}"), JS_NewString(pctx, url ? url : "") };
    deadline = ui_mono_ns() + 2000000000ull;
    JSValue r = call_global(pctx, "__bega_net", 5, a); JS_FreeValue(pctx, r);
    for (int i = 0; i < 5; i++) JS_FreeValue(pctx, a[i]);
    run_jobs(prt); deadline = 0;
}
