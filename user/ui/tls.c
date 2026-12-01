// Bega OS — TLS 1.3 propio para Bega Web (HTTPS). Creado por Arnau.
//
// Lo necesario para hablar cifrado con las webs de hoy, escrito desde cero:
//   X25519            acuerdo de claves (curva de Bernstein): cliente y servidor
//                     llegan al mismo secreto sin enviarlo nunca por la red
//   SHA-256 / HMAC / HKDF   huellas y derivación de todas las claves de la sesión
//   ChaCha20-Poly1305 cifrado + sello de autenticidad de cada registro
//                     (si alguien cambia un solo bit por el camino, se detecta)
// Orden de una conexión:
//   ClientHello (nuestra clave pública) -> ServerHello (la suya) -> secreto común ->
//   el resto del saludo ya va cifrado (certificado, firma, Finished) ->
//   nuestro Finished -> datos de la web cifrados.
// Identidad del servidor: se lee su certificado (x509.c) y Bega Web comprueba que
// es para ESTA web y que no ha caducado. Límite honesto: aún NO se comprueba la
// firma de la cadena hasta una raíz de confianza.
#include "tls.h"
#include "pki.h"

static void tcpy(void *d, const void *s, int n) { u8 *a = d; const u8 *b = s; while (n-- > 0) *a++ = *b++; }
static void tset(void *d, int v, int n) { u8 *a = d; while (n-- > 0) *a++ = (u8)v; }
static u32 le32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static void st32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }

// ===================== SHA-256 =====================
static const u32 K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(u32 h[8], const u8 *p) {
    u32 w[64];
    for (int i = 0; i < 16; i++) w[i] = (u32)p[4*i] << 24 | (u32)p[4*i+1] << 16 | (u32)p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        u32 s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        u32 s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        u32 t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
        u32 t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
void sha_init(struct sha *s) {
    static const u32 iv[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    tcpy(s->h, iv, 32); s->n = 0; s->len = 0;
}
void sha_add(struct sha *s, const void *d, int n) {
    const u8 *p = d;
    s->len += (u64)n;
    while (n > 0) {
        int k = 64 - s->n; if (k > n) k = n;
        tcpy(s->buf + s->n, p, k); s->n += k; p += k; n -= k;
        if (s->n == 64) { sha_block(s->h, s->buf); s->n = 0; }
    }
}
void sha_done(const struct sha *s0, u8 out[32]) {    // no modifica s0: se puede seguir añadiendo
    struct sha s = *s0;
    u64 bits = s.len * 8;
    u8 pad = 0x80; sha_add(&s, &pad, 1);
    u8 z = 0; while (s.n != 56) sha_add(&s, &z, 1);
    u8 l[8]; for (int i = 0; i < 8; i++) l[i] = (u8)(bits >> (56 - 8 * i));
    sha_add(&s, l, 8);
    for (int i = 0; i < 8; i++) { out[4*i] = (u8)(s.h[i] >> 24); out[4*i+1] = (u8)(s.h[i] >> 16); out[4*i+2] = (u8)(s.h[i] >> 8); out[4*i+3] = (u8)s.h[i]; }
}
static void sha256(const void *d, int n, u8 out[32]) { struct sha s; sha_init(&s); sha_add(&s, d, n); sha_done(&s, out); }

static void hmac(const u8 *key, int kl, const u8 *msg, int ml, u8 out[32]) {
    u8 k[64], t[32]; tset(k, 0, 64);
    if (kl > 64) { sha256(key, kl, k); } else tcpy(k, key, kl);
    struct sha s; u8 pad[64];
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha_init(&s); sha_add(&s, pad, 64); sha_add(&s, msg, ml); sha_done(&s, t);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha_init(&s); sha_add(&s, pad, 64); sha_add(&s, t, 32); sha_done(&s, out);
}
static void hkdf_extract(const u8 *salt, int sl, const u8 *ikm, int il, u8 out[32]) { hmac(salt, sl, ikm, il, out); }
static void hkdf_label(const u8 secret[32], const char *label, const u8 *ctx, int cl, u8 *out, int len) {
    u8 info[100]; int n = 0, ll = 0; while (label[ll]) ll++;
    info[n++] = (u8)(len >> 8); info[n++] = (u8)len;
    info[n++] = (u8)(6 + ll); tcpy(info + n, "tls13 ", 6); n += 6; tcpy(info + n, label, ll); n += ll;
    info[n++] = (u8)cl; tcpy(info + n, ctx, cl); n += cl;
    u8 t[32]; int done = 0; u8 c = 1, buf[140]; int bl = 0;
    while (done < len) {                         // HKDF-Expand
        int m = 0;
        if (done) { tcpy(buf, t, 32); m = 32; }
        tcpy(buf + m, info, n); m += n; buf[m++] = c++;
        hmac(secret, 32, buf, m, t);
        int k = len - done < 32 ? len - done : 32;
        tcpy(out + done, t, k); done += k; (void)bl;
    }
}

// ===================== X25519 (estilo TweetNaCl) =====================
typedef long long gf[16];
static const gf C121665 = { 0xDB41, 1 };
static void car(gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        long long c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c << 16;
    }
}
static void sel(gf p, gf q, int b) {
    long long c = ~(long long)(b - 1);
    for (int i = 0; i < 16; i++) { long long t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
}
static void pack(u8 *o, const gf n) {
    gf m, t;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    car(t); car(t); car(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i-1] >> 16) & 1); m[i-1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2*i] = (u8)(t[i] & 0xff); o[2*i+1] = (u8)(t[i] >> 8); }
}
static void unpack(gf o, const u8 *n) { for (int i = 0; i < 16; i++) o[i] = n[2*i] + ((long long)n[2*i+1] << 8); o[15] &= 0x7fff; }
static void fA(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void fZ(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void fM(gf o, const gf a, const gf b) {
    long long t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i+j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i+16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car(o); car(o);
}
static void fS(gf o, const gf a) { fM(o, a, a); }
static void finv(gf o, const gf in) {
    gf c; for (int a = 0; a < 16; a++) c[a] = in[a];
    for (int a = 253; a >= 0; a--) { fS(c, c); if (a != 2 && a != 4) fM(c, c, in); }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}
void x25519(u8 q[32], const u8 n[32], const u8 p[32]) {
    u8 z[32]; gf x, a, b, c, d, e, f;
    for (int i = 0; i < 31; i++) z[i] = n[i];
    z[31] = (n[31] & 127) | 64; z[0] &= 248;
    unpack(x, p);
    for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
    a[0] = d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        sel(a, b, r); sel(c, d, r);
        fA(e, a, c); fZ(a, a, c); fA(c, b, d); fZ(b, b, d);
        fS(d, e); fS(f, a); fM(a, c, a); fM(c, b, e);
        fA(e, a, c); fZ(a, a, c); fS(b, a); fZ(c, d, f);
        fM(a, c, C121665); fA(a, a, d); fM(c, c, a); fM(a, d, f);
        fM(d, b, x); fS(b, e);
        sel(a, b, r); sel(c, d, r);
    }
    finv(c, c); fM(a, a, c); pack(q, a);
}

// ===================== ChaCha20 + Poly1305 =====================
#define QR(a, b, c, d) a += b; d ^= a; d = d << 16 | d >> 16; c += d; b ^= c; b = b << 12 | b >> 20; \
                       a += b; d ^= a; d = d << 8 | d >> 24;  c += d; b ^= c; b = b << 7 | b >> 25;
static void chacha_block(const u8 key[32], u32 ctr, const u8 nonce[12], u8 out[64]) {
    u32 s[16], x[16];
    s[0] = 0x61707865; s[1] = 0x3320646e; s[2] = 0x79622d32; s[3] = 0x6b206574;
    for (int i = 0; i < 8; i++) s[4 + i] = le32(key + 4 * i);
    s[12] = ctr; s[13] = le32(nonce); s[14] = le32(nonce + 4); s[15] = le32(nonce + 8);
    for (int i = 0; i < 16; i++) x[i] = s[i];
    for (int i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]) QR(x[1], x[5], x[9], x[13]) QR(x[2], x[6], x[10], x[14]) QR(x[3], x[7], x[11], x[15])
        QR(x[0], x[5], x[10], x[15]) QR(x[1], x[6], x[11], x[12]) QR(x[2], x[7], x[8], x[13]) QR(x[3], x[4], x[9], x[14])
    }
    for (int i = 0; i < 16; i++) st32(out + 4 * i, x[i] + s[i]);
}
static void chacha_xor(const u8 key[32], u32 ctr, const u8 nonce[12], u8 *d, int n) {
    u8 ks[64];
    for (int o = 0; o < n; o += 64, ctr++) {
        chacha_block(key, ctr, nonce, ks);
        int k = n - o < 64 ? n - o : 64;
        for (int i = 0; i < k; i++) d[o + i] ^= ks[i];
    }
}
struct poly { u32 r[5], s[4], h[5]; };
static void poly_init(struct poly *p, const u8 key[32]) {
    p->r[0] = le32(key) & 0x3ffffff;           p->r[1] = (le32(key + 3) >> 2) & 0x3ffff03;
    p->r[2] = (le32(key + 6) >> 4) & 0x3ffc0ff; p->r[3] = (le32(key + 9) >> 6) & 0x3f03fff;
    p->r[4] = (le32(key + 12) >> 8) & 0x00fffff;
    for (int i = 0; i < 4; i++) p->s[i] = le32(key + 16 + 4 * i);
    for (int i = 0; i < 5; i++) p->h[i] = 0;
}
static void poly_blocks(struct poly *p, const u8 *m, int n) {     // n múltiplo de 16 (se rellena con ceros)
    u32 r0 = p->r[0], r1 = p->r[1], r2 = p->r[2], r3 = p->r[3], r4 = p->r[4];
    u32 s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
    u32 h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4];
    for (int o = 0; o < n; o += 16) {
        u8 b[16]; int k = n - o < 16 ? n - o : 16;
        tcpy(b, m + o, k); tset(b + k, 0, 16 - k);
        h0 += le32(b) & 0x3ffffff;        h1 += (le32(b + 3) >> 2) & 0x3ffffff;
        h2 += (le32(b + 6) >> 4) & 0x3ffffff; h3 += (le32(b + 9) >> 6) & 0x3ffffff;
        h4 += (le32(b + 12) >> 8) | (1u << 24);
        u64 d0 = (u64)h0 * r0 + (u64)h1 * s4 + (u64)h2 * s3 + (u64)h3 * s2 + (u64)h4 * s1;
        u64 d1 = (u64)h0 * r1 + (u64)h1 * r0 + (u64)h2 * s4 + (u64)h3 * s3 + (u64)h4 * s2;
        u64 d2 = (u64)h0 * r2 + (u64)h1 * r1 + (u64)h2 * r0 + (u64)h3 * s4 + (u64)h4 * s3;
        u64 d3 = (u64)h0 * r3 + (u64)h1 * r2 + (u64)h2 * r1 + (u64)h3 * r0 + (u64)h4 * s4;
        u64 d4 = (u64)h0 * r4 + (u64)h1 * r3 + (u64)h2 * r2 + (u64)h3 * r1 + (u64)h4 * r0;
        u32 c;
        c = (u32)(d0 >> 26); h0 = (u32)d0 & 0x3ffffff; d1 += c;
        c = (u32)(d1 >> 26); h1 = (u32)d1 & 0x3ffffff; d2 += c;
        c = (u32)(d2 >> 26); h2 = (u32)d2 & 0x3ffffff; d3 += c;
        c = (u32)(d3 >> 26); h3 = (u32)d3 & 0x3ffffff; d4 += c;
        c = (u32)(d4 >> 26); h4 = (u32)d4 & 0x3ffffff; h0 += c * 5;
        c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;
    }
    p->h[0] = h0; p->h[1] = h1; p->h[2] = h2; p->h[3] = h3; p->h[4] = h4;
}
static void poly_finish(struct poly *p, u8 mac[16]) {
    u32 h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4], c;
    c = h1 >> 26; h1 &= 0x3ffffff; h2 += c; c = h2 >> 26; h2 &= 0x3ffffff; h3 += c;
    c = h3 >> 26; h3 &= 0x3ffffff; h4 += c; c = h4 >> 26; h4 &= 0x3ffffff; h0 += c * 5;
    c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;
    u32 g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    u32 g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    u32 g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    u32 g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    u32 g4 = h4 + c - (1u << 26);
    u32 mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask; mask = ~mask;
    h0 = (h0 & mask) | g0; h1 = (h1 & mask) | g1; h2 = (h2 & mask) | g2; h3 = (h3 & mask) | g3; h4 = (h4 & mask) | g4;
    h0 = h0 | (h1 << 26); h1 = (h1 >> 6) | (h2 << 20); h2 = (h2 >> 12) | (h3 << 14); h3 = (h3 >> 18) | (h4 << 8);
    u64 f = (u64)h0 + p->s[0]; h0 = (u32)f;
    f = (u64)h1 + p->s[1] + (f >> 32); h1 = (u32)f;
    f = (u64)h2 + p->s[2] + (f >> 32); h2 = (u32)f;
    f = (u64)h3 + p->s[3] + (f >> 32); h3 = (u32)f;
    st32(mac, h0); st32(mac + 4, h1); st32(mac + 8, h2); st32(mac + 12, h3);
}
static void aead_tag(const u8 key[32], const u8 nonce[12], const u8 *aad, int al, const u8 *ct, int cl, u8 tag[16]) {
    u8 pk[64]; chacha_block(key, 0, nonce, pk);
    struct poly p; poly_init(&p, pk);
    poly_blocks(&p, aad, al);                         // (relleno a 16 incluido)
    poly_blocks(&p, ct, cl);
    u8 l[16]; for (int i = 0; i < 8; i++) { l[i] = (u8)((u64)al >> (8 * i)); l[8 + i] = (u8)((u64)cl >> (8 * i)); }
    poly_blocks(&p, l, 16);
    poly_finish(&p, tag);
}
// Pública para la prueba en el ordenador de desarrollo
void aead_seal(const u8 key[32], const u8 nonce[12], const u8 *aad, int al, u8 *d, int n, u8 tag[16]) {
    chacha_xor(key, 1, nonce, d, n);
    aead_tag(key, nonce, aad, al, d, n, tag);
}
static int aead_open(const u8 key[32], const u8 nonce[12], const u8 *aad, int al, u8 *d, int n, const u8 tag[16]) {
    u8 t[16]; aead_tag(key, nonce, aad, al, d, n, t);
    u8 diff = 0; for (int i = 0; i < 16; i++) diff |= t[i] ^ tag[i];
    if (diff) return -1;
    chacha_xor(key, 1, nonce, d, n);
    return 0;
}

// ===================== AES-128-GCM =====================
// El otro cifrado de TLS 1.3 que admiten casi todos los servidores. AES con
// tablas (cliente: no guarda secretos de larga duración) y GHASH bit a bit.
static const u8 SB[256] = {
0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16 };
static u8 xt(u8 x) { return (u8)(x << 1 ^ (x & 0x80 ? 0x1b : 0)); }
static void aes_expand(const u8 key[16], u8 rk[176]) {
    tcpy(rk, key, 16); u8 rc = 1;
    for (int i = 16; i < 176; i += 4) {
        u8 t[4]; tcpy(t, rk + i - 4, 4);
        if (i % 16 == 0) { u8 a = t[0]; t[0] = SB[t[1]] ^ rc; t[1] = SB[t[2]]; t[2] = SB[t[3]]; t[3] = SB[a]; rc = xt(rc); }
        for (int k = 0; k < 4; k++) rk[i + k] = rk[i - 16 + k] ^ t[k];
    }
}
static void aes_enc(const u8 rk[176], const u8 in[16], u8 out[16]) {
    u8 s[16]; for (int i = 0; i < 16; i++) s[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 10; r++) {
        u8 t[16];
        for (int i = 0; i < 16; i++) t[i] = SB[s[(i + 4 * (i % 4)) % 16]];     // SubBytes + ShiftRows
        if (r < 10) for (int c = 0; c < 4; c++) {
            u8 *q = t + 4 * c, a0 = q[0], a1 = q[1], a2 = q[2], a3 = q[3], x = a0 ^ a1 ^ a2 ^ a3;
            q[0] ^= x ^ xt(a0 ^ a1); q[1] ^= x ^ xt(a1 ^ a2); q[2] ^= x ^ xt(a2 ^ a3); q[3] ^= x ^ xt(a3 ^ a0);
        }
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ rk[16 * r + i];
    }
    tcpy(out, s, 16);
}
static u64 be64(const u8 *p) { u64 v = 0; for (int i = 0; i < 8; i++) v = v << 8 | p[i]; return v; }
static void gmul(u64 *xh, u64 *xl, u64 hh, u64 hl) {          // X = X·H en GF(2^128)
    u64 zh = 0, zl = 0, vh = hh, vl = hl, a = *xh, b = *xl;
    for (int i = 0; i < 128; i++) {
        u64 bit = i < 64 ? (a >> (63 - i)) & 1 : (b >> (127 - i)) & 1;
        if (bit) { zh ^= vh; zl ^= vl; }
        u64 lsb = vl & 1; vl = vl >> 1 | vh << 63; vh >>= 1;
        if (lsb) vh ^= 0xE100000000000000ull;
    }
    *xh = zh; *xl = zl;
}
static void ghash_blocks(u64 *xh, u64 *xl, u64 hh, u64 hl, const u8 *d, int n) {
    for (int o = 0; o < n; o += 16) {
        u8 b[16]; int k = n - o < 16 ? n - o : 16; tcpy(b, d + o, k); tset(b + k, 0, 16 - k);
        *xh ^= be64(b); *xl ^= be64(b + 8); gmul(xh, xl, hh, hl);
    }
}
static void gcm_ctr(const u8 rk[176], const u8 iv[12], u32 ctr, u8 *d, int n) {
    u8 cb[16], ks[16]; tcpy(cb, iv, 12);
    for (int o = 0; o < n; o += 16, ctr++) {
        cb[12] = (u8)(ctr >> 24); cb[13] = (u8)(ctr >> 16); cb[14] = (u8)(ctr >> 8); cb[15] = (u8)ctr;
        aes_enc(rk, cb, ks);
        int k = n - o < 16 ? n - o : 16; for (int i = 0; i < k; i++) d[o + i] ^= ks[i];
    }
}
static void gcm_tag(const u8 rk[176], const u8 iv[12], const u8 *aad, int al, const u8 *ct, int cl, u8 tag[16]) {
    u8 z[16], h[16]; tset(z, 0, 16); aes_enc(rk, z, h);
    u64 hh = be64(h), hl = be64(h + 8), xh = 0, xl = 0;
    ghash_blocks(&xh, &xl, hh, hl, aad, al);
    ghash_blocks(&xh, &xl, hh, hl, ct, cl);
    xh ^= (u64)al * 8; xl ^= (u64)cl * 8; gmul(&xh, &xl, hh, hl);
    u8 j0[16], e[16]; tcpy(j0, iv, 12); j0[12] = j0[13] = j0[14] = 0; j0[15] = 1; aes_enc(rk, j0, e);
    for (int i = 0; i < 8; i++) { tag[i] = (u8)(xh >> (56 - 8 * i)) ^ e[i]; tag[8 + i] = (u8)(xl >> (56 - 8 * i)) ^ e[8 + i]; }
}
void gcm_seal(const u8 key[16], const u8 iv[12], const u8 *aad, int al, u8 *d, int n, u8 tag[16]) {
    u8 rk[176]; aes_expand(key, rk);
    gcm_ctr(rk, iv, 2, d, n); gcm_tag(rk, iv, aad, al, d, n, tag);
}
static int gcm_open(const u8 key[16], const u8 iv[12], const u8 *aad, int al, u8 *d, int n, const u8 tag[16]) {
    u8 rk[176], t[16]; aes_expand(key, rk);
    gcm_tag(rk, iv, aad, al, d, n, t);
    u8 diff = 0; for (int i = 0; i < 16; i++) diff |= t[i] ^ tag[i];
    if (diff) return -1;
    gcm_ctr(rk, iv, 2, d, n); return 0;
}
// para el llavero (keys.c)
int tls_gcm_open(const u8 key[16], const u8 iv[12], const u8 *aad, int al, u8 *d, int n, const u8 tag[16]) { return gcm_open(key, iv, aad, al, d, n, tag); }
void tls_hmac(const u8 *key, int kl, const u8 *msg, int ml, u8 out[32]) { hmac(key, kl, msg, ml, out); }

// ===================== TLS 1.3 (y 1.2 más abajo) =====================
enum { TS_HELLO, TS_HANDSHAKE, TS_APP, TS_ERR = -1 };

static void fail(struct tls *t, const char *m) {
    if (t->state != TS_ERR) { int i = 0; for (; m[i] && i < 95; i++) t->err[i] = m[i]; t->err[i] = 0; }
    t->state = TS_ERR;
}
static int keylen = 32;                                       // 32 ChaCha20, 16 AES-128
static void keys(const u8 secret[32], u8 key[32], u8 iv[12]) {
    hkdf_label(secret, "key", 0, 0, key, keylen);
    hkdf_label(secret, "iv", 0, 0, iv, 12);
}
static void out_raw(struct tls *t, const u8 *p, int n) {
    if (t->outlen + n > TLS_OUTMAX) { fail(t, "salida llena"); return; }
    tcpy(t->out + t->outlen, p, n); t->outlen += n;
}
// Cifrar y poner en cola un registro: inner = datos || tipo
static void send_rec12(struct tls *t, int type, const u8 *d, int n) {      // TLS 1.2 con AES-128-GCM: nonce explícito y AAD
    while (n >= 0) {
        int k = n > 16000 ? 16000 : n, cl = 8 + k + 16;
        if (t->outlen + 5 + cl > TLS_OUTMAX) { fail(t, "salida llena"); return; }
        u8 *p = t->out + t->outlen; p[0] = (u8)type; p[1] = 3; p[2] = 3; p[3] = (u8)(cl >> 8); p[4] = (u8)cl;
        u8 nonce[12], aad[13]; tcpy(nonce, t->wiv, 4);
        for (int i = 0; i < 8; i++) { u8 b = (u8)(t->wseq >> (56 - 8 * i)); nonce[4 + i] = b; p[5 + i] = b; aad[i] = b; }
        aad[8] = (u8)type; aad[9] = 3; aad[10] = 3; aad[11] = (u8)(k >> 8); aad[12] = (u8)k;
        tcpy(p + 13, d, k); gcm_seal(t->wkey, nonce, aad, 13, p + 13, k, p + 13 + k);
        t->wseq++; t->outlen += 5 + cl; d += k; n -= k;
        if (n == 0) break;
    }
}
static void send_rec(struct tls *t, int type, const u8 *d, int n) {
    if (t->v12) { send_rec12(t, type, d, n); return; }
    while (n >= 0) {
        int k = n > 16000 ? 16000 : n;
        u8 hdr[5]; int cl = k + 1 + 16;
        hdr[0] = 23; hdr[1] = 3; hdr[2] = 3; hdr[3] = (u8)(cl >> 8); hdr[4] = (u8)cl;
        if (t->outlen + 5 + cl > TLS_OUTMAX) { fail(t, "salida llena"); return; }
        u8 *p = t->out + t->outlen;
        tcpy(p, hdr, 5); tcpy(p + 5, d, k); p[5 + k] = (u8)type;
        u8 nonce[12]; tcpy(nonce, t->wiv, 12);
        for (int i = 0; i < 8; i++) nonce[4 + i] ^= (u8)(t->wseq >> (56 - 8 * i));
        if (t->suite == 0x1301) gcm_seal(t->wkey, nonce, hdr, 5, p + 5, k + 1, p + 5 + k + 1);
        else aead_seal(t->wkey, nonce, hdr, 5, p + 5, k + 1, p + 5 + k + 1);
        t->wseq++; t->outlen += 5 + cl;
        d += k; n -= k;
        if (n == 0) break;
    }
}

// ClientHello. Se manda una vez, o dos si el servidor pide otro tipo de clave (HelloRetryRequest)
static void send_hello(struct tls *t, const u8 *cookie, int ckl) {
    static u8 m[1200]; int n = 0, hl = 0; const char *host = t->host; while (host[hl] && hl < 127) hl++;
    m[n++] = 1; n += 3;                                   // ClientHello (longitud al final)
    m[n++] = 3; m[n++] = 3;
    tcpy(m + n, t->crand, 32); n += 32;                   // aleatorio
    m[n++] = 32; tcpy(m + n, t->sid, 32); n += 32;        // id de sesión (compatibilidad)
    m[n++] = 0; m[n++] = 8; m[n++] = 0x13; m[n++] = 0x03; m[n++] = 0x13; m[n++] = 0x01;  // TLS 1.3: ChaCha20-Poly1305 y AES-128-GCM
    m[n++] = 0xC0; m[n++] = 0x2B; m[n++] = 0xC0; m[n++] = 0x2F;                         // TLS 1.2: ECDHE (ECDSA o RSA) con AES-128-GCM
    m[n++] = 1; m[n++] = 0;                               // sin compresión
    int el = n; n += 2;
    // server_name
    m[n++] = 0; m[n++] = 0; m[n++] = (u8)((hl + 5) >> 8); m[n++] = (u8)(hl + 5);
    m[n++] = (u8)((hl + 3) >> 8); m[n++] = (u8)(hl + 3); m[n++] = 0; m[n++] = (u8)(hl >> 8); m[n++] = (u8)hl;
    tcpy(m + n, host, hl); n += hl;
    // supported_groups: X25519, P-256 y P-384 (los servidores de Microsoft, por ejemplo, no usan X25519)
    static const u8 grp[] = { 0, 10, 0, 8, 0, 6, 0, 0x1d, 0, 0x17, 0, 0x18 };
    tcpy(m + n, grp, sizeof grp); n += sizeof grp;
    // signature_algorithms
    static const u8 sig[] = { 0, 13, 0, 18, 0, 16, 4, 3, 8, 4, 4, 1, 5, 3, 8, 5, 5, 1, 8, 6, 6, 1 };
    tcpy(m + n, sig, sizeof sig); n += sizeof sig;
    // supported_versions: TLS 1.3 y, si no, 1.2
    static const u8 ver[] = { 0, 43, 0, 5, 4, 3, 4, 3, 3 };
    tcpy(m + n, ver, sizeof ver); n += sizeof ver;
    static const u8 x12[] = { 0, 11, 0, 2, 1, 0,   0, 23, 0, 0,   0xff, 1, 0, 1, 0 };   // puntos sin comprimir, extended master secret, renegociación segura
    tcpy(m + n, x12, sizeof x12); n += sizeof x12;
    // ALPN: http/1.1
    static const u8 alpn[] = { 0, 16, 0, 11, 0, 9, 8, 'h', 't', 't', 'p', '/', '1', '.', '1' };
    tcpy(m + n, alpn, sizeof alpn); n += sizeof alpn;
    // cookie (solo en el segundo saludo, si el servidor la mandó)
    if (cookie && ckl > 0 && ckl < 600) { m[n++] = 0; m[n++] = 44; m[n++] = (u8)((ckl + 2) >> 8); m[n++] = (u8)(ckl + 2); m[n++] = (u8)(ckl >> 8); m[n++] = (u8)ckl; tcpy(m + n, cookie, ckl); n += ckl; }
    // key_share: nuestra clave pública del grupo en uso
    const u8 *kp = t->group == 0x1d ? t->pub : t->ecpub; int kl = t->group == 0x1d ? 32 : t->ecpl;
    m[n++] = 0; m[n++] = 51; m[n++] = (u8)((kl + 6) >> 8); m[n++] = (u8)(kl + 6); m[n++] = (u8)((kl + 4) >> 8); m[n++] = (u8)(kl + 4);
    m[n++] = 0; m[n++] = (u8)t->group; m[n++] = (u8)(kl >> 8); m[n++] = (u8)kl;
    tcpy(m + n, kp, kl); n += kl;
    int ext = n - el - 2; m[el] = (u8)(ext >> 8); m[el + 1] = (u8)ext;
    int bl = n - 4; m[1] = (u8)(bl >> 16); m[2] = (u8)(bl >> 8); m[3] = (u8)bl;
    sha_add(&t->tr, m, n);
    u8 hdr[5] = { 22, 3, 1, (u8)(n >> 8), (u8)n };
    out_raw(t, hdr, 5); out_raw(t, m, n);
}
static int ec_keygen(struct tls *t, int group) {              // clave efímera de P-256 / P-384, sacada del aleatorio del arranque
    int B = pki_ecdh_bytes(group); if (!B) return 0;
    u8 a[33], h[32]; tcpy(a, t->priv, 32);
    a[32] = 1; sha256(a, 33, h); tcpy(t->ecpriv, h, 32);
    a[32] = 2; sha256(a, 33, h); tcpy(t->ecpriv + 32, h, 16);
    t->group = group; t->ecpl = pki_ecdh_pub(group, t->ecpriv, t->ecpub);
    return t->ecpl > 0;
}
static int shared_secret(struct tls *t, int group, const u8 *peer, int pl, u8 *out) {   // largo del secreto (0 si no vale)
    if (group == 0x1d) { if (pl != 32) return 0; x25519(out, t->priv, peer); u8 acc = 0; for (int i = 0; i < 32; i++) acc |= out[i]; return acc ? 32 : 0; }
    if (group != t->group || !t->ecpl) return 0;
    return pki_ecdh_shared(group, t->ecpriv, peer, pl, out);
}

void tls_start(struct tls *t, const char *host, const u8 rnd[64]) {
    t->suite = 0; t->state = TS_HELLO; t->outlen = t->inlen = t->hslen = t->applen = 0; t->closed = 0; t->err[0] = 0;
    t->rseq = t->wseq = 0; t->cert_seen = 0; t->cert.parsed = 0; t->cv_ok = 0; t->ncert = 0;
    t->v12 = t->ems = t->renc = t->creq = 0; t->hrr = 0; t->group = 0x1d; t->ecpl = 0; t->sk12_ok = 0;
    { int i = 0; while (host[i] && i < 127) { t->host[i] = host[i]; i++; } t->host[i] = 0; }
    tcpy(t->priv, rnd, 32);
    static const u8 base[32] = { 9 };
    x25519(t->pub, t->priv, base);
    tcpy(t->crand, rnd + 32, 32);
    for (int i = 0; i < 32; i++) t->sid[i] = rnd[i] ^ 0x5A;
    sha_init(&t->tr);
    send_hello(t, 0, 0);
}

// ===================== TLS 1.2 (para servidores que aún no hablan 1.3, como el login de Microsoft) =====================
static void prf(const u8 *sec, int sl, const char *label, const u8 *seed, int seedl, u8 *out, int len) {   // P_SHA256
    u8 ls[200]; int ll = 0; while (label[ll]) { ls[ll] = (u8)label[ll]; ll++; } tcpy(ls + ll, seed, seedl); int lsl = ll + seedl;
    u8 a[32], buf[232], o[32]; hmac(sec, sl, ls, lsl, a);
    for (int done = 0; done < len; ) {
        tcpy(buf, a, 32); tcpy(buf + 32, ls, lsl); hmac(sec, sl, buf, 32 + lsl, o);
        int k = len - done < 32 ? len - done : 32; tcpy(out + done, o, k); done += k;
        hmac(sec, sl, a, 32, a);
    }
}
static void out_hs(struct tls *t, const u8 *m, int n) {                 // mensaje de saludo en claro (antes de cifrar)
    sha_add(&t->tr, m, n); u8 hdr[5] = { 22, 3, 3, (u8)(n >> 8), (u8)n }; out_raw(t, hdr, 5); out_raw(t, m, n);
}
static void tls12_done(struct tls *t, const u8 *sk) {                  // ServerHelloDone: nuestra clave, secretos y Finished
    if (t->creq) { static const u8 ec[] = { 11, 0, 0, 3, 0, 0, 0 }; out_hs(t, ec, 7); }   // nos piden certificado: no tenemos
    const u8 *kp = t->group == 0x1d ? t->pub : t->ecpub; int kl = t->group == 0x1d ? 32 : t->ecpl;
    u8 cke[5 + 97]; cke[0] = 16; cke[1] = 0; cke[2] = 0; cke[3] = (u8)(kl + 1); cke[4] = (u8)kl; tcpy(cke + 5, kp, kl);
    out_hs(t, cke, 5 + kl);
    u8 pms[48]; int pl = shared_secret(t, t->group, sk, t->sk12len, pms);
    if (!pl) { fail(t, "clave del servidor no válida"); return; }
    u8 h[32]; sha_done(&t->tr, h);
    if (t->ems) prf(pms, pl, "extended master secret", h, 32, t->ms, 48);
    else { u8 sd[64]; tcpy(sd, t->crand, 32); tcpy(sd + 32, t->srand, 32); prf(pms, pl, "master secret", sd, 64, t->ms, 48); }
    u8 sd[64], kb[40]; tcpy(sd, t->srand, 32); tcpy(sd + 32, t->crand, 32); prf(t->ms, 48, "key expansion", sd, 64, kb, 40);
    tcpy(t->wkey, kb, 16); tcpy(t->rkey, kb + 16, 16); tcpy(t->wiv, kb + 32, 4); tcpy(t->riv, kb + 36, 4);
    static const u8 ccs[6] = { 20, 3, 3, 0, 1, 1 }; out_raw(t, ccs, 6);
    u8 fin[16]; fin[0] = 20; fin[1] = 0; fin[2] = 0; fin[3] = 12; prf(t->ms, 48, "client finished", h, 32, fin + 4, 12);
    sha_add(&t->tr, fin, 16);
    t->wseq = 0; send_rec12(t, 22, fin, 16);
}
static void handshake12(struct tls *t, const u8 *m, int n) {
    int type = m[0];
    if (type == 11 && !t->cert_seen) {                                  // Certificate (formato 1.2: sin extensiones)
        t->cert_seen = 1; t->ncert = 0; int used = 0, p = 7;
        while (p + 3 <= n && t->ncert < 8) {
            int l = m[p] << 16 | m[p + 1] << 8 | m[p + 2]; if (p + 3 + l > n) break;
            if (used + l <= (int)sizeof t->chain) { tcpy(t->chain + used, m + p + 3, l); t->coff[t->ncert] = used; t->clen[t->ncert] = l; t->ncert++; used += l; }
            if (t->ncert == 1) x509_leaf(m + p + 3, l, &t->cert);
            p += 3 + l;
        }
        sha_add(&t->tr, m, n); return;
    }
    if (type == 12) {                                                   // ServerKeyExchange: su clave, firmada con la del certificado
        if (n < 4 + 4 + 32 + 4 || !t->ncert) { fail(t, "ServerKeyExchange roto"); return; }
        const u8 *p = m + 4;
        int g = p[1] << 8 | p[2], kl = p[3];
        if (p[0] != 3 || !((g == 0x1d && kl == 32) || (g == 0x17 && kl == 65) || (g == 0x18 && kl == 97)) || 4 + 4 + kl + 4 > n) { fail(t, "el servidor quiere una curva que Bega no ofrece"); return; }
        if (g != 0x1d && !ec_keygen(t, g)) { fail(t, "no se pudo crear la clave"); return; }
        t->group = g; tcpy(t->sk12, p + 4, kl); t->sk12len = kl; t->sk12_ok = 1;
        int plen = 4 + kl; const u8 *q = p + plen;
        int scheme = q[0] << 8 | q[1], sl = q[2] << 8 | q[3]; if (4 + plen + 4 + sl > n) { fail(t, "firma rota"); return; }
        int alg = 0, sch = 0;
        switch (scheme) { case 0x0401: alg = H_SHA256; sch = S_PKCS1; break; case 0x0501: alg = H_SHA384; sch = S_PKCS1; break; case 0x0601: alg = H_SHA512; sch = S_PKCS1; break;
            case 0x0804: alg = H_SHA256; sch = S_PSS; break; case 0x0805: alg = H_SHA384; sch = S_PSS; break; case 0x0806: alg = H_SHA512; sch = S_PSS; break;
            case 0x0403: alg = H_SHA256; sch = S_ECDSA; break; case 0x0503: alg = H_SHA384; sch = S_ECDSA; break; }
        static struct x509 lc; if (!alg || !x509_parse(t->chain + t->coff[0], t->clen[0], &lc)) { fail(t, "certificado con una clave que Bega no sabe comprobar"); return; }
        if ((sch == S_ECDSA) != (lc.key.type == K_EC)) { fail(t, "la firma no casa con la clave del certificado"); return; }
        static u8 content[64 + 4 + 97]; u8 dg[64];
        tcpy(content, t->crand, 32); tcpy(content + 32, t->srand, 32); tcpy(content + 64, p, plen);
        pki_hash(alg, content, 64 + plen, dg);
        if (!pki_verify(&lc.key, sch, alg, dg, q + 4, sl)) { fail(t, "el servidor no demuestra tener la clave de su certificado"); return; }
        t->cv_ok = 1;
        {   char *d = t->cert.keydesc; int k = 0; const char *a = lc.key.type == K_EC ? "ECDSA P-" : "RSA ";
            while (*a) d[k++] = *a++;
            int bits = lc.key.type == K_EC ? lc.key.curve : lc.key.nlen * 8; char nb[8]; int z = 0; do { nb[z++] = (char)('0' + bits % 10); bits /= 10; } while (bits);
            while (z) d[k++] = nb[--z]; d[k] = 0; }
        x509_chain(t->chain, t->coff, t->clen, t->ncert, t->now, &t->cert);
        sha_add(&t->tr, m, n); return;
    }
    if (type == 13) { t->creq = 1; sha_add(&t->tr, m, n); return; }   // CertificateRequest
    if (type == 14) {                                                   // ServerHelloDone
        sha_add(&t->tr, m, n);
        if (!t->cv_ok || !t->sk12_ok) { fail(t, "el servidor no firmó el saludo"); return; }
        tls12_done(t, t->sk12); return;
    }
    if (type == 20) {                                                   // Finished del servidor (ya cifrado)
        if (!t->renc) { fail(t, "Finished sin cifrar"); return; }
        u8 h[32], want[12]; sha_done(&t->tr, h); prf(t->ms, 48, "server finished", h, 32, want, 12);
        if (n != 16) { fail(t, "Finished roto"); return; }
        u8 diff = 0; for (int i = 0; i < 12; i++) diff |= want[i] ^ m[4 + i];
        if (diff) { fail(t, "el saludo cifrado no cuadra"); return; }
        t->state = TS_APP; return;
    }
    if (t->state == TS_APP) return;                                     // HelloRequest y similares: se ignoran
    sha_add(&t->tr, m, n);                                              // CertificateStatus y otros
}

static void handshake_msg(struct tls *t, const u8 *m, int n) {
    if (t->v12 && t->state != TS_HELLO) { handshake12(t, m, n); return; }
    int type = m[0];
    if (t->state == TS_HELLO) {
        if (type != 2) { fail(t, "saludo inesperado"); return; }
        const u8 *p = m + 4, *e = m + n;
        static const u8 hrr[32] = { 0xCF,0x21,0xAD,0x74,0xE5,0x9A,0x61,0x11,0xBE,0x1D,0x8C,0x02,0x1E,0x65,0xB8,0x91,
                                    0xC2,0xA2,0x11,0x16,0x7A,0xBB,0x8C,0x5E,0x07,0x9E,0x09,0xE2,0xC8,0xA8,0x33,0x9C };
        if (e - p < 38) { fail(t, "ServerHello corto"); return; }
        int same = 1; for (int i = 0; i < 32; i++) if (p[2 + i] != hrr[i]) same = 0;
        if (same) {                                                       // HelloRetryRequest: quiere otra curva (P-256 o P-384)
            if (t->hrr) { fail(t, "el servidor pide otro tipo de clave dos veces"); return; }
            const u8 *q = p + 34; q += 1 + q[0]; if (e - q < 5) { fail(t, "HelloRetryRequest corto"); return; }
            q += 3; int el = q[0] << 8 | q[1]; q += 2; if (q + el > e) { fail(t, "extensiones rotas"); return; }
            int g = 0; const u8 *ck = 0; int ckl = 0;
            while (el >= 4) { int et = q[0] << 8 | q[1], ln = q[2] << 8 | q[3]; if (ln + 4 > el) break;
                if (et == 51 && ln == 2) g = q[4] << 8 | q[5];
                if (et == 44 && ln >= 2) { ckl = q[4] << 8 | q[5]; ck = q + 6; if (ckl + 2 > ln) ckl = 0; }
                q += 4 + ln; el -= 4 + ln; }
            if (g != 0x17 && g != 0x18) { fail(t, "el servidor pide un tipo de clave que Bega no tiene"); return; }
            u8 h1[32], mh[36]; sha_done(&t->tr, h1);                     // el primer saludo pasa a ser solo su huella
            sha_init(&t->tr); mh[0] = 254; mh[1] = 0; mh[2] = 0; mh[3] = 32; tcpy(mh + 4, h1, 32); sha_add(&t->tr, mh, 36);
            sha_add(&t->tr, m, n);
            if (!ec_keygen(t, g)) { fail(t, "no se pudo crear la clave"); return; }
            t->hrr = 1; send_hello(t, ck, ckl); return;
        }
        p += 34; p += 1 + p[0];
        if (e - p < 5) { fail(t, "ServerHello corto"); return; }
        int cs = p[0] << 8 | p[1];
        if (cs == 0xC02B || cs == 0xC02F) {                                  // TLS 1.2
            static const u8 dg[8] = { 'D','O','W','N','G','R','D',1 };      // ¿alguien nos ha bajado de 1.3 a la fuerza?
            int dn = 1; for (int i = 0; i < 8; i++) if (m[4 + 2 + 24 + i] != dg[i]) dn = 0;
            if (dn) { fail(t, "alguien intenta rebajar la seguridad de la conexión"); return; }
            tcpy(t->srand, m + 6, 32);
            t->v12 = 1; t->suite = cs; t->sk12_ok = 0;
            p += 3; int el = e - p >= 2 ? (p[0] << 8 | p[1]) : 0; p += 2;
            while (el >= 4 && p + 4 <= e) { int et = p[0] << 8 | p[1], ln = p[2] << 8 | p[3]; if (et == 23) t->ems = 1; if (et == 43) { fail(t, "ServerHello raro"); return; } p += 4 + ln; el -= 4 + ln; }
            sha_add(&t->tr, m, n);
            t->state = TS_HANDSHAKE; return;
        }
        if (p[0] != 0x13 || (p[1] != 0x03 && p[1] != 0x01)) { fail(t, "el servidor no admite nuestros cifrados"); return; }
        t->suite = 0x1300 | p[1]; keylen = t->suite == 0x1301 ? 16 : 32;
        p += 3;
        int el = p[0] << 8 | p[1]; p += 2;
        if (p + el > e) { fail(t, "extensiones rotas"); return; }
        const u8 *sk = 0; int v13 = 0, skg = 0, skl = 0;
        while (el >= 4) {
            int et = p[0] << 8 | p[1], ln = p[2] << 8 | p[3];
            if (ln + 4 > el) break;
            if (et == 43 && ln == 2 && p[4] == 3 && p[5] == 4) v13 = 1;
            if (et == 51 && ln >= 4) { skg = p[4] << 8 | p[5]; skl = p[6] << 8 | p[7]; if (skl + 4 <= ln) sk = p + 8; }
            p += 4 + ln; el -= 4 + ln;
        }
        if (!v13) { fail(t, "el servidor no habla TLS 1.3"); return; }
        if (!sk) { fail(t, "sin clave del servidor"); return; }
        sha_add(&t->tr, m, n);
        if (skg != t->group) { fail(t, "el servidor usa una clave que no le ofrecimos"); return; }
        u8 shared[48], zero[32], early[32], der[32], empty[32], h[32];
        int shl = shared_secret(t, skg, sk, skl, shared);
        if (!shl) { fail(t, "clave del servidor no válida"); return; }
        tset(zero, 0, 32);
        hkdf_extract(zero, 32, zero, 32, early);
        sha256(0, 0, empty);
        hkdf_label(early, "derived", empty, 32, der, 32);
        hkdf_extract(der, 32, shared, shl, t->hs);
        sha_done(&t->tr, h);
        hkdf_label(t->hs, "c hs traffic", h, 32, t->chs, 32);
        hkdf_label(t->hs, "s hs traffic", h, 32, t->shs, 32);
        keys(t->shs, t->rkey, t->riv); keys(t->chs, t->wkey, t->wiv);
        t->rseq = t->wseq = 0;
        t->state = TS_HANDSHAKE;
        return;
    }
    if (t->state == TS_HANDSHAKE) {
        if (type == 11 && !t->cert_seen) {                     // Certificate: guardar la cadena y leer el de la web
            t->cert_seen = 1; t->ncert = 0; int used = 0;
            if (n > 8) { int cl = m[4], p = 5 + cl + 3;
                while (p + 3 <= n && t->ncert < 8) {
                    int l = m[p] << 16 | m[p + 1] << 8 | m[p + 2]; if (p + 3 + l > n) break;
                    if (used + l <= (int)sizeof t->chain) { tcpy(t->chain + used, m + p + 3, l); t->coff[t->ncert] = used; t->clen[t->ncert] = l; t->ncert++; used += l; }
                    if (t->ncert == 1) x509_leaf(m + p + 3, l, &t->cert);
                    p += 3 + l; if (p + 2 > n) break; p += 2 + (m[p] << 8 | m[p + 1]);          // extensiones del certificado
                } }
        }
        if (type == 15) {                                      // CertificateVerify: ¿tiene de verdad la clave?
            if (n < 8 || !t->ncert) { fail(t, "falta el certificado"); return; }
            int scheme = m[4] << 8 | m[5], sl = m[6] << 8 | m[7]; if (8 + sl > n) { fail(t, "CertificateVerify roto"); return; }
            int alg = 0, sch = 0;
            if (scheme == 0x0403) { alg = H_SHA256; sch = S_ECDSA; } else if (scheme == 0x0503) { alg = H_SHA384; sch = S_ECDSA; }
            else if (scheme == 0x0804) { alg = H_SHA256; sch = S_PSS; } else if (scheme == 0x0805) { alg = H_SHA384; sch = S_PSS; } else if (scheme == 0x0806) { alg = H_SHA512; sch = S_PSS; }
            static struct x509 lc; if (!x509_parse(t->chain + t->coff[0], t->clen[0], &lc) || !alg) { fail(t, "certificado con una clave que Bega no sabe comprobar"); return; }
            if ((sch == S_ECDSA) != (lc.key.type == K_EC) || (sch == S_ECDSA && lc.key.curve != (alg == H_SHA256 ? 256 : 384))) { fail(t, "la firma no casa con la clave del certificado"); return; }
            static u8 content[64 + 34 + 32]; u8 th[32], dg[64];
            tset(content, 0x20, 64); tcpy(content + 64, "TLS 1.3, server CertificateVerify", 33); content[97] = 0;
            sha_done(&t->tr, th); tcpy(content + 98, th, 32);
            pki_hash(alg, content, 130, dg);
            if (!pki_verify(&lc.key, sch, alg, dg, m + 8, sl)) { fail(t, "el servidor no demuestra tener la clave de su certificado"); return; }
            t->cv_ok = 1;
            {   char *d = t->cert.keydesc; int k = 0; const char *a = lc.key.type == K_EC ? "ECDSA P-" : "RSA ";      // para el panel del candado
                while (*a) d[k++] = *a++;
                int bits = lc.key.type == K_EC ? lc.key.curve : lc.key.nlen * 8; char nb[8]; int q = 0; do { nb[q++] = (char)('0' + bits % 10); bits /= 10; } while (bits);
                while (q) d[k++] = nb[--q]; d[k] = 0; }
            x509_chain(t->chain, t->coff, t->clen, t->ncert, t->now, &t->cert);    // y la cadena: cada uno firmado por el siguiente
        }
        if (type != 20) { sha_add(&t->tr, m, n); return; }
        if (!t->cv_ok) { fail(t, "el servidor no firmó el saludo"); return; }
        u8 fk[32], h[32], want[32];                           // Finished del servidor
        hkdf_label(t->shs, "finished", 0, 0, fk, 32);
        sha_done(&t->tr, h); hmac(fk, 32, h, 32, want);
        if (n != 36) { fail(t, "Finished roto"); return; }
        u8 diff = 0; for (int i = 0; i < 32; i++) diff |= want[i] ^ m[4 + i];
        if (diff) { fail(t, "el saludo cifrado no cuadra"); return; }
        sha_add(&t->tr, m, n);
        sha_done(&t->tr, h);                                  // hasta el Finished del servidor
        u8 der[32], empty[32], zero[32], master[32], cap[32], sap[32];
        sha256(0, 0, empty); tset(zero, 0, 32);
        hkdf_label(t->hs, "derived", empty, 32, der, 32);
        hkdf_extract(der, 32, zero, 32, master);
        hkdf_label(master, "c ap traffic", h, 32, cap, 32);
        hkdf_label(master, "s ap traffic", h, 32, sap, 32);
        u8 cf[36]; cf[0] = 20; cf[1] = 0; cf[2] = 0; cf[3] = 32;   // nuestro Finished
        hkdf_label(t->chs, "finished", 0, 0, fk, 32);
        hmac(fk, 32, h, 32, cf + 4);
        send_rec(t, 22, cf, 36);
        keylen = t->suite == 0x1301 ? 16 : 32;
        keys(sap, t->rkey, t->riv); keys(cap, t->wkey, t->wiv);
        t->rseq = t->wseq = 0;
        t->state = TS_APP;
        return;
    }
    // TS_APP: billetes de sesión y similares: se ignoran
}

static void hs_data(struct tls *t, const u8 *d, int n) {
    if (t->hslen + n > TLS_HSMAX) { fail(t, "saludo demasiado grande"); return; }
    tcpy(t->hs_buf + t->hslen, d, n); t->hslen += n;
    while (t->hslen >= 4 && t->state != TS_ERR) {
        int l = t->hs_buf[1] << 16 | t->hs_buf[2] << 8 | t->hs_buf[3];
        if (l + 4 > TLS_HSMAX) { fail(t, "mensaje enorme"); return; }
        if (t->hslen < l + 4) break;
        handshake_msg(t, t->hs_buf, l + 4);
        int r = t->hslen - (l + 4);
        for (int i = 0; i < r; i++) t->hs_buf[i] = t->hs_buf[l + 4 + i];
        t->hslen = r;
    }
}

static void record(struct tls *t, int type, u8 *body, int n, const u8 hdr[5]);
static void record12(struct tls *t, int type, u8 *body, int n, const u8 hdr[5]) {
    if (type == 20) { if (t->state != TS_HANDSHAKE || t->renc) { fail(t, "ChangeCipherSpec inesperado"); return; } t->renc = 1; t->rseq = 0; return; }
    if (t->renc) {                                                      // descifrar: explícito(8) || cifrado || sello(16)
        if (n < 24) { fail(t, "registro corto"); return; }
        u8 nonce[12], aad[13]; int l = n - 24; tcpy(nonce, t->riv, 4); tcpy(nonce + 4, body, 8);
        for (int i = 0; i < 8; i++) aad[i] = (u8)(t->rseq >> (56 - 8 * i));
        aad[8] = (u8)type; aad[9] = 3; aad[10] = 3; aad[11] = (u8)(l >> 8); aad[12] = (u8)l;
        if (gcm_open(t->rkey, nonce, aad, 13, body + 8, l, body + 8 + l)) { fail(t, "datos alterados (sello no válido)"); return; }
        t->rseq++; body += 8; n = l;
    }
    if (type == 21) {
        if (n >= 2 && body[1] == 0) { t->closed = 1; return; }
        char msg[40] = "alerta del servidor "; int k = 20; int v = n >= 2 ? body[1] : 0;
        if (v >= 100) msg[k++] = (char)('0' + v / 100); if (v >= 10) msg[k++] = (char)('0' + v / 10 % 10); msg[k++] = (char)('0' + v % 10); msg[k] = 0;
        fail(t, msg); return;
    }
    if (type == 22) { hs_data(t, body, n); return; }
    if (type == 23) {
        if (t->state != TS_APP) { fail(t, "datos antes de tiempo"); return; }
        if (t->applen + n > TLS_APPMAX) { fail(t, "datos sin leer"); return; }
        tcpy(t->app + t->applen, body, n); t->applen += n; return;
    }
    fail(t, "registro inesperado"); (void)hdr;
}
static void record(struct tls *t, int type, u8 *body, int n, const u8 hdr[5]) {
    if (t->v12) { record12(t, type, body, n, hdr); return; }
    if (type == 20) return;                                   // ChangeCipherSpec: compatibilidad
    if (type == 21) {
        if (n >= 2 && body[1] == 0) { t->closed = 1; return; }
        char m[40] = "alerta del servidor "; int k = 20; int v = n >= 2 ? body[1] : 0;
        if (v >= 100) m[k++] = (char)('0' + v / 100); if (v >= 10) m[k++] = (char)('0' + v / 10 % 10); m[k++] = (char)('0' + v % 10); m[k] = 0;
        fail(t, m); return;
    }
    if (type == 22 && t->state == TS_HELLO) { hs_data(t, body, n); return; }
    if (type != 23 || t->state == TS_HELLO) { fail(t, "registro inesperado"); return; }
    if (n < 17) { fail(t, "registro corto"); return; }
    u8 nonce[12]; tcpy(nonce, t->riv, 12);
    for (int i = 0; i < 8; i++) nonce[4 + i] ^= (u8)(t->rseq >> (56 - 8 * i));
    if (t->suite == 0x1301 ? gcm_open(t->rkey, nonce, hdr, 5, body, n - 16, body + n - 16) : aead_open(t->rkey, nonce, hdr, 5, body, n - 16, body + n - 16)) { fail(t, "datos alterados (sello no válido)"); return; }
    t->rseq++;
    int l = n - 16;
    while (l > 0 && body[l - 1] == 0) l--;                    // quitar relleno
    if (l == 0) { fail(t, "registro vacío"); return; }
    int inner = body[--l];
    if (inner == 22) hs_data(t, body, l);
    else if (inner == 23) {
        if (t->state != TS_APP) { fail(t, "datos antes de tiempo"); return; }
        if (t->applen + l > TLS_APPMAX) { fail(t, "datos sin leer"); return; }
        tcpy(t->app + t->applen, body, l); t->applen += l;
    } else if (inner == 21) record(t, 21, body, l, hdr);
}

int tls_feed(struct tls *t, const u8 *d, int n) {
    if (t->state == TS_ERR) return -1;
    if (t->inlen + n > TLS_INMAX) { fail(t, "entrada llena"); return -1; }
    tcpy(t->in + t->inlen, d, n); t->inlen += n;
    while (t->inlen >= 5 && t->state != TS_ERR) {
        int l = t->in[3] << 8 | t->in[4];
        if (l > 16384 + 256) { fail(t, "registro demasiado grande"); break; }
        if (t->inlen < 5 + l) break;
        u8 hdr[5]; tcpy(hdr, t->in, 5);
        record(t, hdr[0], t->in + 5, l, hdr);
        int r = t->inlen - (5 + l);
        for (int i = 0; i < r; i++) t->in[i] = t->in[5 + l + i];
        t->inlen = r;
    }
    return t->state == TS_ERR ? -1 : 0;
}
int tls_ready(struct tls *t) { return t->state == TS_APP; }
int tls_write(struct tls *t, const void *d, int n) {
    if (t->state != TS_APP) return -1;
    send_rec(t, 23, d, n);
    return t->state == TS_ERR ? -1 : n;
}
int tls_take_app(struct tls *t, u8 *dst, int max) {
    int k = t->applen < max ? t->applen : max;
    tcpy(dst, t->app, k);
    for (int i = k; i < t->applen; i++) t->app[i - k] = t->app[i];
    t->applen -= k;
    return k;
}
