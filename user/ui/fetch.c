// Bega OS — descargas en segundo plano para Bega Web (imágenes, estilos, scripts).
// Creado por Arnau.
//
// Igual que la página principal, pero varias a la vez y sin interfaz: cada
// descarga es una pequeña máquina de estados (DNS -> TCP -> TLS -> HTTP) que
// avanza un poco en cada fotograma sin bloquear nunca.
#include "ui.h"
#include "tls.h"
#include "fetch.h"
#include "img.h"

#define H_NET H_NET_
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (lower(a[i]) != lower(b[i])) return 0; return 1; }

enum { F_IDLE, F_RESOLVE, F_CONNECT, F_TLS, F_RECV, F_DONE, F_ERR };

static int parse(struct fetch *f, const char *u) {
    f->https = 0; f->port = 80;
    if (ieq(u, "http://", 7)) u += 7;
    else if (ieq(u, "https://", 8)) { u += 8; f->https = 1; f->port = 443; }
    else return 0;
    int i = 0; while (u[i] && u[i] != '/' && u[i] != ':' && u[i] != '?' && u[i] != '#' && i < 127) { f->host[i] = (char)lower(u[i]); i++; }
    f->host[i] = 0;
    if (u[i] == ':') { i++; int p = 0; while (u[i] >= '0' && u[i] <= '9') p = p * 10 + u[i++] - '0'; if (p > 0 && p < 65536) f->port = p; }
    while (u[i] && u[i] != '/' && u[i] != '?' && u[i] != '#') i++;
    int k = 0; if (u[i] != '/') f->path[k++] = '/';
    while (u[i] && u[i] != '#' && k < 4094) f->path[k++] = u[i++];
    f->path[k] = 0;
    return f->host[0] != 0;
}
static void close_sock(struct fetch *f) { if (f->sock >= 0) bega_net_close(H_NET, f->sock); f->sock = -1; }
static void fail(struct fetch *f) { close_sock(f); f->state = F_ERR; }

// ---- Conexiones abiertas para reaprovechar (keep-alive): evita repetir el saludo TLS ----
#define NPOOL 4
static struct pconn { char host[80]; int port, https, sock; u64 t; struct tls *t_; } pool[NPOOL];
static void pool_init(void) { static int ok; if (ok) return; ok = 1; for (int i = 0; i < NPOOL; i++) pool[i].sock = -1; }
static void park(struct fetch *f) {                  // guardar la conexión al terminar
    pool_init();
    int slot = -1; u64 oldest = ~0ull;
    for (int i = 0; i < NPOOL; i++) { if (pool[i].sock < 0) { slot = i; break; } if (pool[i].t < oldest) { oldest = pool[i].t; slot = i; } }
    struct pconn *p = &pool[slot];
    if (p->sock >= 0) bega_net_close(H_NET, p->sock);
    if (!p->t_) p->t_ = ui_alloc(sizeof(struct tls));
    if (!p->t_) { close_sock(f); return; }
    struct tls *tmp = p->t_; p->t_ = f->tls; f->tls = tmp;
    ustrcpy(p->host, f->host, 80); p->port = f->port; p->https = f->https; p->sock = f->sock; p->t = bega_time() / 1000000;
    f->sock = -1;
}
// Cerrar las conexiones en reserva que ya no sirven (viejas o cortadas); con all=1, también la más antigua aunque valga.
// Devuelve 1 si ha liberado alguna: así una conexión nueva nunca se queda sin hueco por culpa de la reserva.
int fetch_pool_drop(int all) {
    pool_init(); u64 now = bega_time() / 1000000; int freed = 0, old = -1;
    for (int i = 0; i < NPOOL; i++) { struct pconn *p = &pool[i]; if (p->sock < 0) continue;
        if (now - p->t > 12000 || bega_net_state(H_NET, p->sock) != 1) { bega_net_close(H_NET, p->sock); p->sock = -1; freed = 1; }
        else if (old < 0 || p->t < pool[old].t) old = i; }
    if (!freed && all && old >= 0) { bega_net_close(H_NET, pool[old].sock); pool[old].sock = -1; freed = 1; }
    return freed;
}
void (*fetch_cookies)(const char *host, char *out, int max);
void (*fetch_setcookie)(const char *host, const char *v);
#define REQMAX 12288
static char reqbuf[REQMAX];
// Enviar todo (el núcleo acepta como mucho 2 KB por llamada y lo que quepa en su búfer): sin esto, los POST
// largos por http:// se quedaban a medias y el servidor esperaba el resto para siempre
static int send_all(int sock, const char *p, int n) {
    unsigned long long t0 = bega_time();
    while (n > 0) {
        i64 r = bega_net_send(H_NET, sock, p, (u64)(n > 2048 ? 2048 : n));
        if (r < 0) return -1;
        if (r == 0) { if (bega_time() - t0 > 8000000000ull) return -1; bega_yield(); continue; }
        p += r; n -= (int)r;
    }
    return 0;
}

// Agente de usuario. Bega Web se presenta como Bega; para el reproductor de YouTube (que solo sirve
// su JavaScript moderno a navegadores que lo anuncian) usa el mismo texto que navigator.userAgent,
// como hacen otros navegadores con sus listas de compatibilidad por web.
#define UA_BEGA "Mozilla/5.0 (Bega OS) BegaWeb/1.2"
#define UA_FULL "Mozilla/5.0 (Bega OS; BegaWeb) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36"
static int ends(const char *h, const char *d) { int a = ustrlen(h), b = ustrlen(d); return a >= b && !ustrcmp_(h + a - b, d) && (a == b || h[a - b - 1] == '.'); }
const char *fetch_ua(const char *host, const char *path) {
    if (ends(host, "youtube.com") || ends(host, "youtube-nocookie.com") || ends(host, "googlevideo.com") || ends(host, "ytimg.com") || ends(host, "googleapis.com") || ends(host, "gstatic.com")) return UA_FULL;
    if (ends(host, "google.com") && path[0] == '/' && path[1] == 'j' && path[2] == 's' && path[3] == '/') return UA_FULL;
    return UA_BEGA;
}
static void build(struct fetch *f, char *q, int *rl) {
    const int M = REQMAX - 1;
    q[0] = 0;
    ustrcpy(q, f->method[0] ? f->method : "GET", M); ustrcat(q, " ", M); ustrcat(q, f->path, M); ustrcat(q, " HTTP/1.1\r\nHost: ", M); ustrcat(q, f->host, M);
    ustrcat(q, "\r\nUser-Agent: ", M); ustrcat(q, fetch_ua(f->host, f->path), M);
    ustrcat(q, "\r\nAccept: */*\r\nAccept-Encoding: gzip\r\nConnection: keep-alive\r\n", M);
    if (fetch_cookies) { char ck[1600]; ck[0] = 0; fetch_cookies(f->host, ck, sizeof ck); if (ck[0]) { ustrcat(q, "Cookie: ", M); ustrcat(q, ck, M); ustrcat(q, "\r\n", M); } }
    ustrcat(q, f->xhdr, M);
    int bl = f->pbody ? f->pblen : 0;
    if (f->method[0] && f->method[0] != 'G' && f->method[0] != 'H') { char n[16]; ustrcat(q, "Content-Length: ", M); ustrcat(q, itoa_u(n, (u64)bl), M); ustrcat(q, "\r\n", M); }
    ustrcat(q, "\r\n", M);
    int l = ustrlen(q);
    if (bl > 0) { if (l + bl > M) bl = M - l; for (int i = 0; i < bl; i++) q[l + i] = f->pbody[i]; l += bl; q[l] = 0; }
    *rl = l;
}
static int flush(struct fetch *f);
static int unpark(struct fetch *f) {                 // ¿hay una conexión abierta con ese servidor?
    pool_init();
    u64 now = bega_time() / 1000000;
    for (int i = 0; i < NPOOL; i++) {
        struct pconn *p = &pool[i];
        if (p->sock < 0 || p->port != f->port || p->https != f->https || ustrcmp_(p->host, f->host)) continue;
        if (now - p->t > 12000 || bega_net_state(H_NET, p->sock) != 1) { bega_net_close(H_NET, p->sock); p->sock = -1; continue; }
        struct tls *tmp = p->t_; p->t_ = f->tls; f->tls = tmp;
        f->sock = p->sock; p->sock = -1;
        char *req = reqbuf; int rl; build(f, req, &rl);
        if (f->https) { tls_write(f->tls, req, rl); if (flush(f) < 0) { close_sock(f); return 0; } }
        else if (send_all(f->sock, req, rl) < 0) { close_sock(f); return 0; }
        f->state = F_RECV; f->reused = 1;
        return 1;
    }
    return 0;
}

// data:[tipo][;base64],datos — no hay red: se decodifica aquí mismo (imágenes, scripts, hojas de estilo...)
static int b64v_(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1; }
static int hexv_(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int data_url(struct fetch *f, const char *url) {
    const char *p = url + 5, *comma = p; while (*comma && *comma != ',') comma++;
    if (!*comma) { f->state = F_ERR; return -1; }
    int b64 = 0, k = 0; f->ctype[0] = 0;
    for (const char *q = p; q < comma; q++) { if (q + 7 <= comma && ieq(q, ";base64", 7)) b64 = 1; }
    for (const char *q = p; q < comma && *q != ';' && k < 62; q++) f->ctype[k++] = *q; f->ctype[k] = 0;
    if (!f->ctype[0]) ustrcpy(f->ctype, "text/plain", 64);
    const char *d = comma + 1; int o = 0;
    if (b64) { unsigned acc = 0; int bits = 0; for (; *d && o < f->cap; d++) { int v = b64v_(*d); if (v < 0) continue; acc = acc << 6 | (unsigned)v; bits += 6; if (bits >= 8) { bits -= 8; f->buf[o++] = (u8)(acc >> bits); } } }
    else for (; *d && o < f->cap; d++) { if (*d == '%' && d[1] && d[2] && hexv_(d[1]) >= 0 && hexv_(d[2]) >= 0) { f->buf[o++] = (u8)(hexv_(d[1]) * 16 + hexv_(d[2])); d += 2; } else f->buf[o++] = (u8)*d; }
    f->buf[o] = 0; f->len = o; f->body = f->buf; f->blen = o; f->code = 200; f->state = F_DONE;
    return 0;
}
int fetch_start(struct fetch *f, const char *url) {
    if (!f->buf) { f->cap = FETCH_MAX; f->buf = ui_alloc(FETCH_MAX + 16); }
    if (url[0] == 'd' && url[1] == 'a' && url[2] == 't' && url[3] == 'a' && url[4] == ':') {   // sin red
        if (f->sock >= 0 && f->state != F_IDLE && f->state != F_DONE && f->state != F_ERR) close_sock(f);
        f->sock = -1; f->redirects = 0; f->reused = 0; if (!f->buf) { f->state = F_ERR; return -1; }
        return data_url(f, url);
    }
    if (!f->tls) f->tls = ui_alloc(sizeof(struct tls));
    if (f->sock >= 0 && f->state != F_IDLE && f->state != F_DONE && f->state != F_ERR) close_sock(f);
    f->sock = -1; f->len = 0; f->redirects = f->state == F_RECV ? f->redirects : 0; f->body = 0; f->blen = 0; f->reused = 0;
    if (!f->buf || !f->tls || !parse(f, url)) { f->state = F_ERR; return -1; }
    f->t0 = bega_time() / 1000000;
    if (unpark(f)) return 0;
    f->state = F_RESOLVE;
    return 0;
}
int fetch_busy(struct fetch *f) { return f->state > F_IDLE && f->state < F_DONE; }
int fetch_ok(struct fetch *f) { return f->state == F_DONE; }
void fetch_reset(struct fetch *f) { close_sock(f); f->state = F_IDLE; }

static int flush(struct fetch *f) {
    while (f->tls->outlen) {
        i64 r = bega_net_send(H_NET, f->sock, f->tls->out, (u64)(f->tls->outlen > 2048 ? 2048 : f->tls->outlen));
        if (r <= 0) return r < 0 ? -1 : 0;
        int k = (int)r;
        for (int i = k; i < f->tls->outlen; i++) f->tls->out[i - k] = f->tls->out[i];
        f->tls->outlen -= k;
    }
    return 0;
}
static int header_end(struct fetch *f) {
    for (int i = 0; i + 3 < f->len; i++) if (f->buf[i] == '\r' && f->buf[i + 1] == '\n' && f->buf[i + 2] == '\r' && f->buf[i + 3] == '\n') return i;
    return -1;
}
static int hdr(struct fetch *f, int he, const char *name, char *out, int max) {
    int nl = 0; while (name[nl]) nl++;
    for (int i = 0; i < he; i++) {
        if (f->buf[i] != '\n' || !ieq((char *)f->buf + i + 1, name, nl)) continue;
        int k = i + 1 + nl, m = 0; while (k < he && f->buf[k] == ' ') k++;
        while (k < he && f->buf[k] != '\r' && m < max - 1) out[m++] = (char)f->buf[k++];
        out[m] = 0; return 1;
    }
    return 0;
}
static int complete(struct fetch *f) {
    int he = header_end(f); if (he < 0) return 0;
    if (f->len >= 12 && (f->buf[9] == '1' || (f->buf[9] == '2' && f->buf[10] == '0' && f->buf[11] == '4') || (f->buf[9] == '3' && f->buf[10] == '0' && f->buf[11] == '4') || f->method[0] == 'H')) return 1;   // sin cuerpo
    char v[40]; int chunked = hdr(f, he, "transfer-encoding:", v, 40) && (lower(v[0]) == 'c');
    if (chunked) { int n = f->len; return n - he >= 9 && f->buf[n - 1] == '\n' && f->buf[n - 3] == '\n' && f->buf[n - 5] == '0' && f->buf[n - 6] == '\n'; }
    if (hdr(f, he, "content-length:", v, 40)) { int cl = 0; for (int i = 0; v[i] >= '0' && v[i] <= '9'; i++) cl = cl * 10 + v[i] - '0'; return f->len - he - 4 >= cl; }
    return 0;
}
// Respuesta completa: cabeceras, redirecciones, trozos y gzip
static void finish(struct fetch *f) {
    int he = header_end(f);
    { char cv[40]; int closing = he < 0 || (hdr(f, he, "connection:", cv, 40) && ieq(cv, "close", 5)) || (f->https && f->tls->closed) || !complete(f);
      if (!closing && f->sock >= 0) park(f); else close_sock(f); }
    if (he < 12) { f->state = F_ERR; return; }
    {   // con longitud conocida (Content-Length o por trozos) y sin llegar entera: es un error, no una página a medias
        char tv[40]; int framed = hdr(f, he, "content-length:", tv, 40) || (hdr(f, he, "transfer-encoding:", tv, 40) && lower(tv[0]) == 'c');
        int head = f->method[0] == 'H';
        if (framed && !head && !complete(f) && !(f->buf[9] == '3' || (f->buf[9] == '2' && f->buf[10] == '0' && f->buf[11] == '4'))) { f->state = F_ERR; return; }
    }
    f->code = (f->buf[9] - '0') * 100 + (f->buf[10] - '0') * 10 + (f->buf[11] - '0');
    if (fetch_setcookie)                                        // todas las Set-Cookie
        for (int i = 0; i < he; i++) if (f->buf[i] == '\n' && ieq((char *)f->buf + i + 1, "set-cookie:", 11)) {
            char cv[400]; int k = i + 12, m = 0; while (k < he && f->buf[k] == ' ') k++;
            while (k < he && f->buf[k] != '\r' && m < 399) cv[m++] = (char)f->buf[k++]; cv[m] = 0; fetch_setcookie(f->host, cv);
        }
    static char v[2048];
    if (f->code >= 300 && f->code < 400 && hdr(f, he, "location:", v, sizeof v)) {
        if (++f->redirects > 4) { f->state = F_ERR; return; }
        static char abs[2100];
        if (ieq(v, "http", 4)) { int i = 0; for (; v[i] && i < 2090; i++) abs[i] = v[i]; abs[i] = 0; }
        else {
            int k = 0; const char *sch = f->https ? "https://" : "http://";
            for (int i = 0; sch[i]; i++) abs[k++] = sch[i];
            if (v[0] == '/' && v[1] == '/') { k = 0; const char *s2 = f->https ? "https:" : "http:"; for (int i = 0; s2[i]; i++) abs[k++] = s2[i]; }
            else for (int i = 0; f->host[i]; i++) abs[k++] = f->host[i];
            for (int i = 0; v[i] && k < 2090; i++) abs[k++] = v[i];
            abs[k] = 0;
        }
        int rd = f->redirects;
        if (f->code != 307 && f->code != 308) { f->method[0] = 0; f->pbody = 0; f->pblen = 0; }   // tras un POST, la redirección va con GET
        fetch_start(f, abs); f->redirects = rd;
        return;
    }
    if (f->code >= 400) { f->state = F_ERR; return; }
    hdr(f, he, "content-type:", f->ctype, sizeof f->ctype);
    u8 *body = f->buf + he + 4; int bl = f->len - he - 4;
    if (hdr(f, he, "transfer-encoding:", v, 40) && lower(v[0]) == 'c') {
        int o = 0, i = 0;
        while (i < bl) {
            int sz = 0, any = 0;
            while (i < bl) { int c = lower(body[i]), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) break; sz = sz * 16 + d; i++; any = 1; if (sz > FETCH_MAX) break; }
            while (i < bl && body[i] != '\n') i++;
            i++;
            if (!any || sz == 0) break;
            if (sz > bl - i) sz = bl - i;
            for (int k = 0; k < sz; k++) body[o++] = body[i + k];
            i += sz + 2;
        }
        bl = o;
    }
    f->body = body; f->blen = bl;
    if (hdr(f, he, "content-encoding:", v, 40) && ieq(v, "gzip", 4)) {      // descomprimir (si cabe)
        int room = f->cap - (int)(body - f->buf) - bl;
        if (room > bl * 2) {
            u8 *dst = body + bl;
            int n = inflate_gzip(body, bl, dst, room);
            if (n < 0) { f->state = F_ERR; return; }
            f->body = dst; f->blen = n;
        }
    }
    f->state = F_DONE;
}

int fetch_poll(struct fetch *f) {
    if (!fetch_busy(f)) return 0;
    u64 now = bega_time() / 1000000;
    if (now - f->t0 > (f->cap > FETCH_MAX ? 240000u : 20000u)) { fail(f); return 0; }   // los vídeos tienen más tiempo
    if (f->state == F_RESOLVE) {
        i64 ip = bega_net_resolve(H_NET, f->host, (u64)ustrlen(f->host));
        if (ip == E_AGAIN) return 1;
        if (ip < 0) { fail(f); return 0; }
        i64 s = bega_net_connect(H_NET, (u32)ip, (u16)f->port);
        if (s == E_AGAIN) return 1;
        if (s < 0) { if (fetch_pool_drop(1)) return 1; fail(f); return 0; }     // sin hueco: soltar una de reserva y reintentar
        f->sock = (int)s; f->state = F_CONNECT; return 1;
    }
    char *req = reqbuf; int rl = 0;
    if (f->state == F_CONNECT) {
        i64 st = bega_net_state(H_NET, f->sock);
        if (st == 0) return 1;
        if (st < 0) { fail(f); return 0; }
        if (f->https) { u8 rnd[64]; bega_net_random(H_NET, rnd, 64); { extern u64 ui_wall_secs(void); f->tls->now = (i64)ui_wall_secs(); } tls_start(f->tls, f->host, rnd); f->state = F_TLS; flush(f); return 1; }
        build(f, req, &rl); if (send_all(f->sock, req, rl) < 0) { fail(f); return 0; } f->state = F_RECV; return 1;
    }
    u8 b[4096];
    for (int k = 0; k < 64; k++) {
        if (f->https && flush(f) < 0) { fail(f); return 0; }
        if (f->state == F_TLS && tls_ready(f->tls) && (x509_host_ok(&f->tls->cert, f->host) == 0 || f->tls->cert.chain_ok < 0)) { fail(f); return 0; }   // certificado de otra web
        if (f->state == F_TLS && tls_ready(f->tls)) { build(f, req, &rl); tls_write(f->tls, req, rl); flush(f); f->state = F_RECV; }
        if (f->https && f->state == F_RECV) {
            f->len += tls_take_app(f->tls, f->buf + f->len, f->cap - f->len);
            if (f->tls->closed) break;
        }
        if (f->state == F_RECV && complete(f)) break;
        if (f->len >= f->cap) { fail(f); return 0; }                 // demasiado grande
        i64 r = bega_net_recv(H_NET, f->sock, b, sizeof b);
        if (r == E_AGAIN) return 1;
        if (r <= 0) {
            if (f->https && f->state == F_RECV) f->len += tls_take_app(f->tls, f->buf + f->len, f->cap - f->len);
            if (f->state == F_RECV && f->len > 0) break;
            if (f->reused && f->len == 0) {                   // el servidor cerró la conexión guardada: otra nueva
                close_sock(f); f->reused = 0; f->state = F_RESOLVE; return 1; }
            fail(f); return 0;
        }
        if (f->https) { if (tls_feed(f->tls, b, (int)r) < 0) { fail(f); return 0; } }
        else { int room = f->cap - f->len; if ((int)r > room) r = room; for (int i = 0; i < r; i++) f->buf[f->len + i] = b[i]; f->len += (int)r; }
    }
    if (f->state == F_TLS) return 1;
    if (!complete(f) && !(f->https && f->tls->closed) && bega_net_state(H_NET, f->sock) == 1) return 1;
    finish(f);
    return fetch_busy(f);
}
