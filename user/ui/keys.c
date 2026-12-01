// Bega OS — Llavero: contraseñas de las webs guardadas cifradas en ~/.claves. Creado por Arnau.
// La llave sale de la contraseña con la que entras en Bega (PBKDF2-HMAC-SHA256), así que el archivo
// solo se puede abrir dentro de tu sesión. Cifrado: AES-128-GCM (el mismo de TLS).
#include "ui.h"
#include "fs.h"
#include "tls.h"
#include "keys.h"

void tls_hmac(const u8 *key, int kl, const u8 *msg, int ml, u8 out[32]);
int  tls_gcm_open(const u8 key[16], const u8 iv[12], const u8 *aad, int al, u8 *d, int n, const u8 tag[16]);

#define KMAX 64
static struct cred { char host[64], user[KMAX], pass[KMAX]; } kc[KEYS_MAX];
static int nk, loaded, unlocked;
static u8 vkey[16];
static char vuser[32];
static u64 ivctr;

static void wipe(void *p, int n) { for (int i = 0; i < n; i++) ((volatile u8 *)p)[i] = 0; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

void keys_unlock(const char *user, const char *pw, int pwlen) {
    // PBKDF2(contraseña, "bega-claves:"+usuario, 20000 vueltas), un bloque
    u8 salt[64]; int sl = 0; const char *p = "bega-claves:";
    while (*p) salt[sl++] = (u8)*p++;
    for (int i = 0; user[i] && sl < 59; i++) salt[sl++] = (u8)user[i];
    salt[sl++] = 0; salt[sl++] = 0; salt[sl++] = 0; salt[sl++] = 1;
    u8 u[32], t[32];
    tls_hmac((const u8 *)pw, pwlen, salt, sl, u);
    for (int i = 0; i < 32; i++) t[i] = u[i];
    for (int r = 1; r < 20000; r++) { tls_hmac((const u8 *)pw, pwlen, u, 32, u); for (int i = 0; i < 32; i++) t[i] ^= u[i]; }
    for (int i = 0; i < 16; i++) vkey[i] = t[i];
    wipe(u, 32); wipe(t, 32);
    ustrcpy(vuser, user, 32);
    unlocked = 1; loaded = 0; nk = 0;
}
void keys_lock(void) { wipe(vkey, 16); wipe(kc, sizeof kc); nk = 0; loaded = 0; unlocked = 0; }
int  keys_ready(void) { return unlocked; }

static int vfile(int create) {
    int n = fs_lookup(fs_home(), ".claves");
    if (n < 0 && create) { int err; n = fs_create(fs_home(), ".claves", 0, &err); }
    return n;
}

static void load(void) {
    if (loaded || !unlocked) return;
    loaded = 1; nk = 0;
    int f = vfile(0); if (f < 0) return;
    struct fnode *fn = fs_node(f);
    if (!fn || fn->size < 4 + 12 + 16 || fn->data[0] != 'B' || fn->data[1] != 'G' || fn->data[2] != 'K' || fn->data[3] != '1') return;
    int n = fn->size - 32; if (n > KEYS_MAX * (64 + 2 * KMAX + 3)) return;
    static u8 buf[KEYS_MAX * (64 + 2 * KMAX + 3) + 1];
    const u8 *d = (const u8 *)fn->data;
    for (int i = 0; i < n; i++) buf[i] = d[32 + i];
    if (tls_gcm_open(vkey, d + 4, (const u8 *)"BGK1", 4, buf, n, d + 16)) { wipe(buf, n); return; }   // otra contraseña: no se abre
    int i = 0;
    while (i < n && nk < KEYS_MAX) {
        struct cred *c = &kc[nk]; char *dst[3] = { c->host, c->user, c->pass }; int cap[3] = { 64, KMAX, KMAX };
        for (int fld = 0; fld < 3; fld++) {
            int j = 0;
            while (i < n && buf[i] != '\t' && buf[i] != '\n') { if (j < cap[fld] - 1) dst[fld][j++] = (char)buf[i]; i++; }
            dst[fld][j] = 0;
            if (i < n && buf[i] == '\t' && fld < 2) i++;
        }
        while (i < n && buf[i] != '\n') i++;
        i++;
        if (c->host[0]) nk++;
    }
    wipe(buf, n);
}

static void save(void) {
    if (!unlocked) return;
    static u8 out[32 + KEYS_MAX * (64 + 2 * KMAX + 3)];
    int n = 32;
    for (int k = 0; k < nk; k++) {
        const char *s[3] = { kc[k].host, kc[k].user, kc[k].pass };
        for (int fld = 0; fld < 3; fld++) { for (const char *q = s[fld]; *q; q++) out[n++] = (u8)*q; out[n++] = fld < 2 ? '\t' : '\n'; }
    }
    out[0] = 'B'; out[1] = 'G'; out[2] = 'K'; out[3] = '1';
    // vector inicial nuevo cada vez: azar de la red + reloj + contador, mezclados
    u8 seed[64 + 16], h[32]; for (int i = 0; i < 64; i++) seed[i] = 0;
    bega_net_random(H_NET_, seed, 64);
    u64 t = bega_time(); ivctr++;
    for (int i = 0; i < 8; i++) { seed[64 + i] = (u8)(t >> (8 * i)); seed[72 + i] = (u8)(ivctr >> (8 * i)); }
    tls_hmac(vkey, 16, seed, sizeof seed, h);
    for (int i = 0; i < 12; i++) out[4 + i] = h[i];
    gcm_seal(vkey, out + 4, (const u8 *)"BGK1", 4, out + 32, n - 32, out + 16);
    int f = vfile(1);
    if (f >= 0) { fs_write(f, (const char *)out, n, 0); fs_mark_dirty(); }
    wipe(out, n);
}

static int find(const char *host, const char *user) {
    for (int k = 0; k < nk; k++) if (seq(kc[k].host, host) && (!user || seq(kc[k].user, user))) return k;
    return -1;
}
static int clean(const char *s, int max) {           // sin tabuladores ni saltos de línea, y que quepa
    int n = 0; for (; s[n]; n++) if (s[n] == '\t' || s[n] == '\n' || s[n] == '\r') return 0;
    return n > 0 && n < max;
}

int keys_get(const char *host, char *user, char *pass, int max) {
    load(); if (!unlocked) return 0;
    int k = 0; while (k < nk && !(seq(kc[k].host, host) && kc[k].pass[0])) k++;
    if (k >= nk) return 0;
    ustrcpy(user, kc[k].user, max); ustrcpy(pass, kc[k].pass, max);
    return 1;
}
int keys_known(const char *host, const char *user, const char *pass) {   // 2: igual, 1: mismo usuario con otra clave, 0: nuevo
    load(); int k = find(host, user); if (k < 0) return 0;
    return seq(kc[k].pass, pass) ? 2 : 1;
}
int keys_put(const char *host, const char *user, const char *pass) {
    load(); if (!unlocked) return -1;
    if (!clean(host, 64) || !clean(pass, KMAX) || (user[0] && !clean(user, KMAX))) return -2;
    int k = find(host, user);
    if (k < 0) {
        if (nk >= KEYS_MAX) return -3;
        k = nk++;
    }
    // la última usada, la primera: se rellena con ella
    struct cred c; ustrcpy(c.host, host, 64); ustrcpy(c.user, user, KMAX); ustrcpy(c.pass, pass, KMAX);
    for (int i = k; i > 0; i--) kc[i] = kc[i - 1];
    kc[0] = c; wipe(&c, sizeof c);
    save(); return 0;
}
int keys_count(void) { load(); return nk; }
int keys_item(int i, char *host, char *user, int max) {
    load(); if (i < 0 || i >= nk) return 0;
    ustrcpy(host, kc[i].host, max); ustrcpy(user, kc[i].user, max); return 1;
}
void keys_del(int i) {
    load(); if (i < 0 || i >= nk) return;
    for (int k = i; k + 1 < nk; k++) kc[k] = kc[k + 1];
    nk--; wipe(&kc[nk], sizeof kc[nk]); save();
}
// "Nunca para esta web": una entrada con la contraseña vacía no se rellena ni se vuelve a preguntar
int keys_never(const char *host) {
    load(); if (!unlocked || !clean(host, 64)) return 0;
    for (int k = 0; k < nk; k++) if (seq(kc[k].host, host) && !kc[k].pass[0] && seq(kc[k].user, "-")) return 1;
    return 0;
}
void keys_set_never(const char *host) {
    load(); if (!unlocked || !clean(host, 64) || nk >= KEYS_MAX) return;
    struct cred *c = &kc[nk++]; ustrcpy(c->host, host, 64); ustrcpy(c->user, "-", KMAX); c->pass[0] = 0;
    save();
}
