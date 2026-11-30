// Bega OS — WebSocket para Bega Web (RFC 6455). Creado por Arnau.
//
// Cada conexión es una máquina de estados que avanza en cada vuelta del motor
// web: DNS -> TCP -> TLS -> saludo HTTP «Upgrade: websocket» -> marcos.
// Lo que llega se entrega a la página (dom.js) con un aviso por mensaje.
#include "ui.h"
#include "tls.h"
#include "fetch.h"
#include "ws.h"
void *malloc(unsigned long n); void free(void *p);

#define H_NET H_NET_
enum { W_FREE, W_RESOLVE, W_CONNECT, W_TLS, W_HS, W_OPEN, W_CLOSING, W_DONE };
#define WS_MAXMSG (16 * 1024 * 1024)

struct wsc {
    int st, id, sock, https, port, sent_close, close_code;
    char host[128], path[1536], protos[256], origin[192], key[32], close_reason[124];
    struct tls *tls;
    u8 *in; int inlen, incap;                  // bytes ya descifrados aún sin procesar
    u8 *msg; int msglen, msgcap, msgop;        // mensaje partido en varios marcos
    u8 *out; int outlen, outcap;               // marcos pendientes de enviar
    u64 t0;
};
static struct wsc W_[WS_MAX];

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (lower(a[i]) != lower(b[i])) return 0; return 1; }
static void mc(void *d, const void *s, int n) { u8 *a = d; const u8 *b = s; for (int i = 0; i < n; i++) a[i] = b[i]; }

// ---- SHA-1 y base64 (para comprobar Sec-WebSocket-Accept) ----
static u32 rol(u32 x, int n) { return x << n | x >> (32 - n); }
static void sha1(const u8 *m, int n, u8 out[20]) {
    u32 h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    int tot = ((n + 9 + 63) / 64) * 64; u8 blk[64]; u32 w[80];
    for (int o = 0; o < tot; o += 64) {
        for (int i = 0; i < 64; i++) { int p = o + i; blk[i] = p < n ? m[p] : p == n ? 0x80 : 0; }
        if (o + 64 == tot) { u64 bits = (u64)n * 8; for (int i = 0; i < 8; i++) blk[63 - i] = (u8)(bits >> (8 * i)); }
        for (int i = 0; i < 16; i++) w[i] = (u32)blk[4 * i] << 24 | (u32)blk[4 * i + 1] << 16 | (u32)blk[4 * i + 2] << 8 | blk[4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            u32 f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; } else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; } else { f = b ^ c ^ d; k = 0xca62c1d6; }
            u32 t = rol(a, 5) + f + e + k + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 5; i++) { out[4 * i] = (u8)(h[i] >> 24); out[4 * i + 1] = (u8)(h[i] >> 16); out[4 * i + 2] = (u8)(h[i] >> 8); out[4 * i + 3] = (u8)h[i]; }
}
static int b64(const u8 *d, int n, char *o) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int k = 0;
    for (int i = 0; i < n; i += 3) {
        u32 v = (u32)d[i] << 16 | (i + 1 < n ? (u32)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        o[k++] = T[v >> 18 & 63]; o[k++] = T[v >> 12 & 63]; o[k++] = i + 1 < n ? T[v >> 6 & 63] : '='; o[k++] = i + 2 < n ? T[v & 63] : '=';
    }
    o[k] = 0; return k;
}

static struct wsc *find(int id) { for (int i = 0; i < WS_MAX; i++) if (W_[i].st != W_FREE && W_[i].id == id) return &W_[i]; return 0; }
static void release(struct wsc *w) {
    if (w->sock >= 0) bega_net_close(H_NET, w->sock);
    w->sock = -1; w->st = W_FREE;
    free(w->in); free(w->msg); free(w->out); w->in = w->msg = w->out = 0; w->inlen = w->msglen = w->outlen = 0; w->incap = w->msgcap = w->outcap = 0;
}
static int grow(u8 **b, int *cap, int need) {
    if (need <= *cap) return 1;
    int nc = *cap ? *cap : 8192; while (nc < need) nc *= 2;
    u8 *n = malloc((unsigned long)nc); if (!n) return 0;
    if (*b) { mc(n, *b, *cap); free(*b); }
    *b = n; *cap = nc; return 1;
}
static int raw_send(struct wsc *w, const u8 *d, int n) {          // a la cola de salida (sin cifrar aún)
    if (!grow(&w->out, &w->outcap, w->outlen + n)) return -1;
    mc(w->out + w->outlen, d, n); w->outlen += n; return 0;
}
// Pasa la cola al socket (cifrando por trozos si es TLS). 0 = bien (aunque quede algo), -1 = error.
static int pump_out(struct wsc *w) {
    if (w->https) {
        for (;;) {
            while (w->tls->outlen) {
                i64 r = bega_net_send(H_NET, w->sock, w->tls->out, (u64)(w->tls->outlen > 4096 ? 4096 : w->tls->outlen));
                if (r < 0) return -1; if (r == 0) return 0;
                int k = (int)r; for (int i = k; i < w->tls->outlen; i++) w->tls->out[i - k] = w->tls->out[i];
                w->tls->outlen -= k;
            }
            if (!w->outlen || w->st < W_HS) return 0;
            int k = w->outlen > 8192 ? 8192 : w->outlen;
            if (tls_write(w->tls, w->out, k) < 0) return -1;
            for (int i = k; i < w->outlen; i++) w->out[i - k] = w->out[i];
            w->outlen -= k;
        }
    }
    while (w->outlen) {
        i64 r = bega_net_send(H_NET, w->sock, w->out, (u64)(w->outlen > 4096 ? 4096 : w->outlen));
        if (r < 0) return -1; if (r == 0) return 0;
        int k = (int)r; for (int i = k; i < w->outlen; i++) w->out[i - k] = w->out[i];
        w->outlen -= k;
    }
    return 0;
}
static int frame(struct wsc *w, int op, const u8 *d, int n) {      // los clientes siempre enmascaran
    u8 h[14]; int hl = 0; u8 mask[4];
    bega_net_random(H_NET, mask, 4);
    h[hl++] = (u8)(0x80 | op);
    if (n < 126) h[hl++] = (u8)(0x80 | n);
    else if (n < 65536) { h[hl++] = 0x80 | 126; h[hl++] = (u8)(n >> 8); h[hl++] = (u8)n; }
    else { h[hl++] = 0x80 | 127; for (int i = 7; i >= 0; i--) h[hl++] = (u8)((u64)n >> (8 * i)); }
    for (int i = 0; i < 4; i++) h[hl++] = mask[i];
    if (raw_send(w, h, hl) < 0) return -1;
    if (!grow(&w->out, &w->outcap, w->outlen + n)) return -1;
    for (int i = 0; i < n; i++) w->out[w->outlen + i] = d[i] ^ mask[i & 3];
    w->outlen += n; return 0;
}

static int parse_url(struct wsc *w, const char *u) {
    w->https = 0; w->port = 80;
    if (ieq(u, "wss://", 6)) { u += 6; w->https = 1; w->port = 443; }
    else if (ieq(u, "ws://", 5)) u += 5;
    else if (ieq(u, "https://", 8)) { u += 8; w->https = 1; w->port = 443; }
    else if (ieq(u, "http://", 7)) u += 7;
    else return 0;
    int i = 0; while (u[i] && u[i] != '/' && u[i] != ':' && u[i] != '?' && u[i] != '#' && i < 127) { w->host[i] = (char)lower(u[i]); i++; }
    w->host[i] = 0;
    if (u[i] == ':') { i++; int p = 0; while (u[i] >= '0' && u[i] <= '9') p = p * 10 + u[i++] - '0'; if (p > 0 && p < 65536) w->port = p; }
    int k = 0; if (u[i] != '/') w->path[k++] = '/';
    while (u[i] && u[i] != '#' && k < (int)sizeof w->path - 1) w->path[k++] = u[i++];
    w->path[k] = 0;
    return w->host[0] != 0;
}

int ws_open(int id, const char *url, const char *protos, const char *origin) {
    struct wsc *w = 0; for (int i = 0; i < WS_MAX; i++) if (W_[i].st == W_FREE) { w = &W_[i]; break; }
    if (!w) return -1;
    w->sock = -1; w->id = id; w->sent_close = 0; w->close_code = 1006; w->close_reason[0] = 0; w->msgop = 0;
    if (!parse_url(w, url)) return -1;
    ustrcpy(w->protos, protos ? protos : "", sizeof w->protos);
    ustrcpy(w->origin, origin ? origin : "", sizeof w->origin);
    if (w->https && !w->tls) { w->tls = ui_alloc(sizeof(struct tls)); if (!w->tls) return -1; }
    u8 r[16]; bega_net_random(H_NET, r, 16); b64(r, 16, w->key);
    w->t0 = bega_time() / 1000000;
    w->st = W_RESOLVE;
    return 0;
}
int ws_send(int id, int binary, const void *d, int n) {
    struct wsc *w = find(id); if (!w || w->st != W_OPEN) return -1;
    return frame(w, binary ? 2 : 1, d, n);
}
void ws_close(int id, int code, const char *reason) {
    struct wsc *w = find(id); if (!w) return;
    if (w->st < W_OPEN) { release(w); return; }                    // aún conectando: se corta sin más
    if (w->st == W_OPEN && !w->sent_close) {
        u8 b[127]; int n = 0;
        if (code) { b[n++] = (u8)(code >> 8); b[n++] = (u8)code; for (int i = 0; reason && reason[i] && n < 125; i++) b[n++] = (u8)reason[i]; }
        frame(w, 8, b, n); w->sent_close = 1; w->st = W_CLOSING; w->t0 = bega_time() / 1000000;
    }
}
void ws_close_all(void) { for (int i = 0; i < WS_MAX; i++) if (W_[i].st != W_FREE) release(&W_[i]); }
int ws_count(void) { int n = 0; for (int i = 0; i < WS_MAX; i++) if (W_[i].st != W_FREE) n++; return n; }

static void handshake_req(struct wsc *w) {
    static char q[4096]; const int M = sizeof q - 1; q[0] = 0;
    ustrcpy(q, "GET ", M); ustrcat(q, w->path, M); ustrcat(q, " HTTP/1.1\r\nHost: ", M); ustrcat(q, w->host, M);
    if ((w->https && w->port != 443) || (!w->https && w->port != 80)) { char n[12]; ustrcat(q, ":", M); ustrcat(q, itoa_u(n, (u64)w->port), M); }
    ustrcat(q, "\r\nUser-Agent: ", M); ustrcat(q, fetch_ua(w->host, w->path), M);
    ustrcat(q, "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nPragma: no-cache\r\nCache-Control: no-cache\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ", M); ustrcat(q, w->key, M);
    if (w->origin[0]) { ustrcat(q, "\r\nOrigin: ", M); ustrcat(q, w->origin, M); }
    if (w->protos[0]) { ustrcat(q, "\r\nSec-WebSocket-Protocol: ", M); ustrcat(q, w->protos, M); }
    ustrcat(q, "\r\nAccept-Language: es-ES,es;q=0.9", M);
    if (fetch_cookies) { char ck[1600]; ck[0] = 0; fetch_cookies(w->host, ck, sizeof ck); if (ck[0]) { ustrcat(q, "\r\nCookie: ", M); ustrcat(q, ck, M); } }
    ustrcat(q, "\r\n\r\n", M);
    int l = ustrlen(q);
    if (w->https) tls_write(w->tls, q, l);
    else raw_send(w, (const u8 *)q, l);
}
// Cabecera «nombre» de la respuesta del saludo (hasta he)
static int hval(const u8 *b, int he, const char *name, char *out, int max) {
    int nl = ustrlen(name);
    for (int i = 0; i + nl < he; i++) {
        if ((i == 0 || b[i - 1] == '\n') && ieq((const char *)b + i, name, nl) && b[i + nl] == ':') {
            int k = i + nl + 1; while (k < he && (b[k] == ' ' || b[k] == '\t')) k++;
            int o = 0; while (k < he && b[k] != '\r' && b[k] != '\n' && o < max - 1) out[o++] = (char)b[k++];
            out[o] = 0; return 1;
        }
    }
    out[0] = 0; return 0;
}
static void consume(struct wsc *w, int n) { for (int i = n; i < w->inlen; i++) w->in[i - n] = w->in[i]; w->inlen -= n; }

// Procesa lo recibido. Devuelve 0 si sigue, -1 si la conexión acabó (ya avisado).
static int process(struct wsc *w, ws_event_fn ev) {
    if (w->st == W_HS) {
        int he = -1; for (int i = 0; i + 3 < w->inlen; i++) if (w->in[i] == '\r' && w->in[i + 1] == '\n' && w->in[i + 2] == '\r' && w->in[i + 3] == '\n') { he = i; break; }
        if (he < 0) return w->inlen > 65536 ? (ev(w->id, WS_EV_ERROR, 0, 0, 0), -1) : 0;
        int code = 0; { int k = 0; while (k < he && w->in[k] != ' ') k++; k++; while (k < he && w->in[k] >= '0' && w->in[k] <= '9') code = code * 10 + w->in[k++] - '0'; }
        char acc[64], want[64], proto[128], ck[1200];
        hval(w->in, he, "Sec-WebSocket-Accept", acc, sizeof acc);
        { char cat[96]; ustrcpy(cat, w->key, 96); ustrcat(cat, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 96); u8 d[20]; sha1((const u8 *)cat, ustrlen(cat), d); b64(d, 20, want); }
        for (int i = 0; i + 11 < he; i++) if ((i == 0 || w->in[i - 1] == '\n') && ieq((const char *)w->in + i, "set-cookie:", 11)) {   // cookies del saludo
            int k = i + 11; while (k < he && w->in[k] == ' ') k++; int o = 0; while (k < he && w->in[k] != '\r' && o < (int)sizeof ck - 1) ck[o++] = (char)w->in[k++]; ck[o] = 0;
            if (fetch_setcookie) fetch_setcookie(w->host, ck); }
        if (code != 101 || ustrcmp_(acc, want)) { char nb[12]; logmsg("ws: saludo rechazado "); logmsg(itoa_u(nb, (u64)code)); logmsg(" "); logmsg(w->host); logmsg("\n"); ev(w->id, WS_EV_ERROR, 0, 0, code); return -1; }
        hval(w->in, he, "Sec-WebSocket-Protocol", proto, sizeof proto);
        consume(w, he + 4);
        w->st = W_OPEN;
        ev(w->id, WS_EV_OPEN, (const u8 *)proto, ustrlen(proto), 0);
    }
    while (w->inlen >= 2) {
        int fin = w->in[0] >> 7, op = w->in[0] & 15, masked = w->in[1] >> 7; u64 len = w->in[1] & 127; int p = 2;
        if (len == 126) { if (w->inlen < 4) return 0; len = (u64)w->in[2] << 8 | w->in[3]; p = 4; }
        else if (len == 127) { if (w->inlen < 10) return 0; len = 0; for (int i = 0; i < 8; i++) len = len << 8 | w->in[2 + i]; p = 10; }
        if (len > WS_MAXMSG) { ev(w->id, WS_EV_CLOSE, (const u8 *)"mensaje demasiado grande", 24, 1009); return -1; }
        u8 mk[4] = {0}; if (masked) { if (w->inlen < p + 4) return 0; mc(mk, w->in + p, 4); p += 4; }
        if (w->inlen < p + (int)len) { if (!grow(&w->in, &w->incap, p + (int)len)) return -1; return 0; }
        u8 *d = w->in + p; int n = (int)len;
        if (masked) for (int i = 0; i < n; i++) d[i] ^= mk[i & 3];
        if (op == 8) {                                            // cierre
            int code = n >= 2 ? d[0] << 8 | d[1] : 1005;
            if (!w->sent_close) { u8 b[2] = { (u8)(code >> 8), (u8)code }; frame(w, 8, b, n >= 2 ? 2 : 0); w->sent_close = 1; pump_out(w); }
            ev(w->id, WS_EV_CLOSE, n > 2 ? d + 2 : 0, n > 2 ? n - 2 : 0, code);
            consume(w, p + n); return -1;
        } else if (op == 9) { frame(w, 10, d, n); }               // ping -> pong
        else if (op == 10) { }
        else if (op == 0 || op == 1 || op == 2) {
            if (op) w->msgop = op;
            if (fin && op && !w->msglen) ev(w->id, op == 1 ? WS_EV_TEXT : WS_EV_BINARY, d, n, 0);
            else {
                if (w->msglen + n > WS_MAXMSG || !grow(&w->msg, &w->msgcap, w->msglen + n)) { ev(w->id, WS_EV_CLOSE, 0, 0, 1009); return -1; }
                mc(w->msg + w->msglen, d, n); w->msglen += n;
                if (fin) { ev(w->id, w->msgop == 1 ? WS_EV_TEXT : WS_EV_BINARY, w->msg, w->msglen, 0); w->msglen = 0; }
            }
        }
        consume(w, p + n);
    }
    return 0;
}

void ws_poll(ws_event_fn ev) {
    u64 now = bega_time() / 1000000;
    for (int i = 0; i < WS_MAX; i++) {
        struct wsc *w = &W_[i];
        if (w->st == W_FREE) continue;
        if (w->st < W_OPEN && now - w->t0 > 20000) { ev(w->id, WS_EV_ERROR, 0, 0, 0); release(w); continue; }
        if (w->st == W_CLOSING && now - w->t0 > 5000) { ev(w->id, WS_EV_CLOSE, 0, 0, 1006); release(w); continue; }
        if (w->st == W_RESOLVE) {
            i64 ip = bega_net_resolve(H_NET, w->host, (u64)ustrlen(w->host));
            if (ip == E_AGAIN) continue;
            if (ip < 0) { ev(w->id, WS_EV_ERROR, 0, 0, 0); release(w); continue; }
            i64 s = bega_net_connect(H_NET, (u32)ip, (u16)w->port);
            if (s == E_AGAIN) continue;
            if (s < 0) { if (fetch_pool_drop(1)) continue; ev(w->id, WS_EV_ERROR, 0, 0, 0); release(w); continue; }
            w->sock = (int)s; w->st = W_CONNECT; continue;
        }
        if (w->st == W_CONNECT) {
            i64 st = bega_net_state(H_NET, w->sock);
            if (st == 0) continue;
            if (st < 0) { ev(w->id, WS_EV_ERROR, 0, 0, 0); release(w); continue; }
            if (w->https) { u8 rnd[64]; bega_net_random(H_NET, rnd, 64); { extern u64 ui_wall_secs(void); w->tls->now = (i64)ui_wall_secs(); } tls_start(w->tls, w->host, rnd); w->st = W_TLS; }
            else { handshake_req(w); w->st = W_HS; }
        }
        int dead = 0;
        u8 b[4096];
        for (int k = 0; k < 64 && !dead; k++) {
            if (pump_out(w) < 0) { dead = 1; break; }
            if (w->st == W_TLS && tls_ready(w->tls)) {
                if (x509_host_ok(&w->tls->cert, w->host) == 0 || w->tls->cert.chain_ok < 0) { logmsg("ws: certificado no válido\n"); dead = 1; break; }
                handshake_req(w); w->st = W_HS; continue;
            }
            if (w->https && w->st >= W_HS) {
                int av = w->tls->applen;
                if (av) { if (!grow(&w->in, &w->incap, w->inlen + av)) { dead = 1; break; } w->inlen += tls_take_app(w->tls, w->in + w->inlen, av); }
                if (w->inlen && process(w, ev) < 0) { release(w); goto next; }
                if (w->tls->closed) { dead = 1; break; }
            }
            i64 r = bega_net_recv(H_NET, w->sock, b, sizeof b);
            if (r == E_AGAIN) break;
            if (r <= 0) { dead = 1; break; }
            if (w->https) { if (tls_feed(w->tls, b, (int)r) < 0) { dead = 1; break; } }
            else {
                if (!grow(&w->in, &w->incap, w->inlen + (int)r)) { dead = 1; break; }
                mc(w->in + w->inlen, b, (int)r); w->inlen += (int)r;
                if (process(w, ev) < 0) { release(w); goto next; }
            }
        }
        if (!dead && w->https && w->st >= W_HS && w->tls->applen) {
            if (grow(&w->in, &w->incap, w->inlen + w->tls->applen)) w->inlen += tls_take_app(w->tls, w->in + w->inlen, w->tls->applen);
            if (w->inlen && process(w, ev) < 0) { release(w); continue; }
        }
        if (!dead && pump_out(w) < 0) dead = 1;
        if (dead) {
            if (w->st == W_OPEN || w->st == W_CLOSING) ev(w->id, WS_EV_CLOSE, 0, 0, w->st == W_CLOSING ? 1000 : 1006);
            else ev(w->id, WS_EV_ERROR, 0, 0, 0);
            release(w);
        }
        next:;
    }
}
