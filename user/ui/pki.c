// Bega OS — firmas digitales: SHA-384/512, números grandes, RSA (PKCS#1 v1.5 y PSS) y ECDSA (P-256 y P-384).
// Creado por Arnau.
//
// Con esto Bega Web comprueba que el servidor tiene de verdad la clave de su certificado
// (CertificateVerify de TLS 1.3) y que cada certificado de la cadena lo firmó el siguiente.
// Todo es aritmética de enteros: números de hasta 4096 bits en trozos de 32 bits y
// multiplicación de Montgomery para que las potencias y las curvas vayan rápidas.
#include "pki.h"

static void pcpy(void *d, const void *s, int n) { u8 *a = d; const u8 *b = s; while (n-- > 0) *a++ = *b++; }
static void pset(void *d, int v, int n) { u8 *a = d; while (n-- > 0) *a++ = (u8)v; }

// ======================= SHA-512 / SHA-384 =======================
static const u64 K5[80] = {
    0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
    0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
    0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL };
#define R64(x, n) ((x) >> (n) | (x) << (64 - (n)))
static void s5_block(u64 h[8], const u8 *p) {
    u64 w[80], a, b, c, d, e, f, g, k;
    for (int i = 0; i < 16; i++) { u64 v = 0; for (int j = 0; j < 8; j++) v = v << 8 | p[i * 8 + j]; w[i] = v; }
    for (int i = 16; i < 80; i++) { u64 s0 = R64(w[i - 15], 1) ^ R64(w[i - 15], 8) ^ (w[i - 15] >> 7), s1 = R64(w[i - 2], 19) ^ R64(w[i - 2], 61) ^ (w[i - 2] >> 6); w[i] = w[i - 16] + s0 + w[i - 7] + s1; }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; k = h[7];
    for (int i = 0; i < 80; i++) {
        u64 t1 = k + (R64(e, 14) ^ R64(e, 18) ^ R64(e, 41)) + ((e & f) ^ (~e & g)) + K5[i] + w[i];
        u64 t2 = (R64(a, 28) ^ R64(a, 34) ^ R64(a, 39)) + ((a & b) ^ (a & c) ^ (b & c));
        k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
}
void sha512_init(struct sha5 *s, int is384) {
    static const u64 I512[8] = { 0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL };
    static const u64 I384[8] = { 0xcbbb9d5dc1059ed8ULL,0x629a292a367cd507ULL,0x9159015a3070dd17ULL,0x152fecd8f70e5939ULL,0x67332667ffc00b31ULL,0x8eb44a8768581511ULL,0xdb0c2e0d64f98fa7ULL,0x47b5481dbefa4fa4ULL };
    for (int i = 0; i < 8; i++) s->h[i] = is384 ? I384[i] : I512[i];
    s->n = 0; s->len = 0; s->is384 = is384;
}
void sha512_add(struct sha5 *s, const void *d, int n) {
    const u8 *p = d; s->len += (u64)n;
    while (n > 0) { int k = 128 - s->n; if (k > n) k = n; pcpy(s->buf + s->n, p, k); s->n += k; p += k; n -= k; if (s->n == 128) { s5_block(s->h, s->buf); s->n = 0; } }
}
void sha512_done(struct sha5 *s, u8 *out) {
    u64 bits = s->len * 8; u8 one = 0x80, z = 0; sha512_add(s, &one, 1);
    while (s->n != 112) sha512_add(s, &z, 1);
    u8 l[16]; pset(l, 0, 8); for (int i = 0; i < 8; i++) l[8 + i] = (u8)(bits >> (56 - 8 * i));
    sha512_add(s, l, 16);
    int words = s->is384 ? 6 : 8;
    for (int i = 0; i < words; i++) for (int j = 0; j < 8; j++) out[i * 8 + j] = (u8)(s->h[i] >> (56 - 8 * j));
}
// SHA-256 está en tls.c (sha_init/add/done)
void pki_hash(int alg, const void *d, int n, u8 *out) {
    if (alg == H_SHA256) { struct sha s; sha_init(&s); sha_add(&s, d, n); sha_done(&s, out); }
    else { struct sha5 s; sha512_init(&s, alg == H_SHA384); sha512_add(&s, d, n); sha512_done(&s, out); }
}
int pki_hlen(int alg) { return alg == H_SHA256 ? 32 : alg == H_SHA384 ? 48 : 64; }

// ======================= números grandes =======================
// Limbos de 32 bits, el menos significativo primero. Montgomery: R = 2^(32·n).
#define BN 130
struct mont { int n; u32 m[BN], minv, r2[BN], one[BN]; };
static void bn_zero(u32 *a, int n) { for (int i = 0; i < n; i++) a[i] = 0; }
static int bn_from_be(u32 *a, int n, const u8 *b, int bl) {        // 0 si no cabe
    bn_zero(a, n);
    while (bl > 0 && !b[0]) { b++; bl--; }
    if (bl > n * 4) return 0;
    for (int i = 0; i < bl; i++) { int bit = (bl - 1 - i) * 8; a[bit / 32] |= (u32)b[i] << (bit % 32); }
    return 1;
}
static void bn_to_be(const u32 *a, int n, u8 *b, int bl) { for (int i = 0; i < bl; i++) { int bit = (bl - 1 - i) * 8; b[i] = bit / 32 < n ? (u8)(a[bit / 32] >> (bit % 32)) : 0; } }
static int bn_cmp(const u32 *a, const u32 *b, int n) { for (int i = n - 1; i >= 0; i--) if (a[i] != b[i]) return a[i] > b[i] ? 1 : -1; return 0; }
static u32 bn_sub(u32 *r, const u32 *a, const u32 *b, int n) { u64 br = 0; for (int i = 0; i < n; i++) { u64 t = (u64)a[i] - b[i] - br; r[i] = (u32)t; br = t >> 63; } return (u32)br; }
static u32 bn_add(u32 *r, const u32 *a, const u32 *b, int n) { u64 c = 0; for (int i = 0; i < n; i++) { u64 t = (u64)a[i] + b[i] + c; r[i] = (u32)t; c = t >> 32; } return (u32)c; }
static int bn_is_zero(const u32 *a, int n) { for (int i = 0; i < n; i++) if (a[i]) return 0; return 1; }
static void mod_add(const struct mont *M, u32 *r, const u32 *a, const u32 *b) { u32 c = bn_add(r, a, b, M->n); if (c || bn_cmp(r, M->m, M->n) >= 0) bn_sub(r, r, M->m, M->n); }
static void mod_sub(const struct mont *M, u32 *r, const u32 *a, const u32 *b) { if (bn_sub(r, a, b, M->n)) bn_add(r, r, M->m, M->n); }
static void mont_mul(const struct mont *M, u32 *r, const u32 *a, const u32 *b) {   // r = a·b·R⁻¹ mod m (CIOS)
    int n = M->n; u32 t[BN + 2]; for (int i = 0; i < n + 2; i++) t[i] = 0;
    for (int i = 0; i < n; i++) {
        u64 c = 0;
        for (int j = 0; j < n; j++) { u64 x = (u64)a[j] * b[i] + t[j] + c; t[j] = (u32)x; c = x >> 32; }
        u64 x = (u64)t[n] + c; t[n] = (u32)x; t[n + 1] = (u32)(x >> 32);
        u32 q = t[0] * M->minv; c = 0;
        x = (u64)q * M->m[0] + t[0]; c = x >> 32;
        for (int j = 1; j < n; j++) { x = (u64)q * M->m[j] + t[j] + c; t[j - 1] = (u32)x; c = x >> 32; }
        x = (u64)t[n] + c; t[n - 1] = (u32)x; t[n] = t[n + 1] + (u32)(x >> 32);
    }
    if (t[n] || bn_cmp(t, M->m, n) >= 0) bn_sub(t, t, M->m, n);
    for (int i = 0; i < n; i++) r[i] = t[i];
}
static int mont_init(struct mont *M, const u32 *m, int n) {
    if (n < 1 || n > BN || !(m[0] & 1)) return 0;
    while (n > 1 && !m[n - 1]) n--;
    M->n = n; for (int i = 0; i < n; i++) M->m[i] = m[i];
    u32 inv = 1; for (int i = 0; i < 5; i++) inv *= 2 - M->m[0] * inv;   // Newton: m·inv ≡ 1 (mod 2^32)
    M->minv = (u32)(0 - inv);
    u32 r[BN]; bn_zero(r, n); r[0] = 1;                                    // R² mod m, doblando 2·32·n veces
    for (int i = 0; i < 64 * n; i++) { u32 c = 0; for (int j = 0; j < n; j++) { u32 nc = r[j] >> 31; r[j] = r[j] << 1 | c; c = nc; } if (c || bn_cmp(r, M->m, n) >= 0) bn_sub(r, r, M->m, n); }
    for (int i = 0; i < n; i++) M->r2[i] = r[i];
    u32 o[BN]; bn_zero(o, n); o[0] = 1; mont_mul(M, M->one, o, M->r2);   // 1 en forma de Montgomery
    return 1;
}
static void to_mont(const struct mont *M, u32 *r, const u32 *a) { mont_mul(M, r, a, M->r2); }
static void from_mont(const struct mont *M, u32 *r, const u32 *a) { u32 o[BN]; bn_zero(o, M->n); o[0] = 1; mont_mul(M, r, a, o); }
static void mont_pow(const struct mont *M, u32 *r, const u32 *am, const u32 *e, int en) {   // r = a^e (todo en Montgomery)
    u32 acc[BN]; for (int i = 0; i < M->n; i++) acc[i] = M->one[i];
    int top = en * 32 - 1; while (top > 0 && !(e[top / 32] >> (top % 32) & 1)) top--;
    for (int b = top; b >= 0; b--) { mont_mul(M, acc, acc, acc); if (e[b / 32] >> (b % 32) & 1) mont_mul(M, acc, acc, am); }
    for (int i = 0; i < M->n; i++) r[i] = acc[i];
}
static void mont_inv(const struct mont *M, u32 *r, const u32 *am) {   // inverso por Fermat: a^(m-2), m primo
    u32 e[BN]; for (int i = 0; i < M->n; i++) e[i] = M->m[i]; u32 two[BN]; bn_zero(two, M->n); two[0] = 2; bn_sub(e, e, two, M->n);
    mont_pow(M, r, am, e, M->n);
}

// ======================= RSA =======================
static const u8 DI256[] = { 0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20 };
static const u8 DI384[] = { 0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30 };
static const u8 DI512[] = { 0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40 };
static int rsa_raw(const struct pubkey *k, const u8 *sig, int sl, u8 *em) {   // em = sig^e mod n (bytes, tamaño de n)
    static struct mont M; static u32 nn[BN], s[BN], sm[BN], r[BN], e[BN];
    int n = (k->nlen + 3) / 4; if (n > BN || sl != k->nlen) return 0;
    if (!bn_from_be(nn, n, k->n, k->nlen) || !mont_init(&M, nn, n)) return 0;
    if (!bn_from_be(s, M.n, sig, sl) || bn_cmp(s, M.m, M.n) >= 0) return 0;
    if (!bn_from_be(e, M.n, k->e, k->elen)) return 0;
    to_mont(&M, sm, s); mont_pow(&M, r, sm, e, M.n); from_mont(&M, r, r);
    bn_to_be(r, M.n, em, k->nlen);
    return 1;
}
static int rsa_pkcs1(const struct pubkey *k, int alg, const u8 *hash, const u8 *sig, int sl) {
    static u8 em[520]; if (k->nlen > 512 || !rsa_raw(k, sig, sl, em)) return 0;
    const u8 *di = alg == H_SHA256 ? DI256 : alg == H_SHA384 ? DI384 : DI512; int dl = 19, hl = pki_hlen(alg);
    int ps = k->nlen - 3 - dl - hl; if (ps < 8) return 0;
    u8 diff = em[0] | (em[1] ^ 1);
    for (int i = 0; i < ps; i++) diff |= em[2 + i] ^ 0xFF;
    diff |= em[2 + ps];
    for (int i = 0; i < dl; i++) diff |= em[3 + ps + i] ^ di[i];
    for (int i = 0; i < hl; i++) diff |= em[3 + ps + dl + i] ^ hash[i];
    return diff == 0;
}
static int bits_of(const u8 *b, int l) { while (l && !*b) { b++; l--; } if (!l) return 0; int x = *b, k = 0; while (x) { k++; x >>= 1; } return (l - 1) * 8 + k; }
static int rsa_pss(const struct pubkey *k, int alg, const u8 *mhash, const u8 *sig, int sl) {   // salt = largo del hash (como pide TLS 1.3)
    static u8 em[520]; if (k->nlen > 512 || !rsa_raw(k, sig, sl, em)) return 0;
    int hl = pki_hlen(alg), embits = bits_of(k->n, k->nlen) - 1, emlen = (embits + 7) / 8, off = k->nlen - emlen;
    if (off && em[0]) return 0;
    u8 *E = em + off;
    if (emlen < 2 * hl + 2 || E[emlen - 1] != 0xBC) return 0;
    int dbl = emlen - hl - 1; u8 *H = E + dbl;
    if (E[0] & (u8)(0xFF << (8 - (8 * emlen - embits)) & 0xFF) && (8 * emlen - embits)) return 0;
    for (int c = 0, done = 0; done < dbl; c++) {               // MGF1: DB = maskedDB xor MGF(H)
        u8 in[68], out[64]; pcpy(in, H, hl); in[hl] = (u8)(c >> 24); in[hl + 1] = (u8)(c >> 16); in[hl + 2] = (u8)(c >> 8); in[hl + 3] = (u8)c;
        pki_hash(alg, in, hl + 4, out);
        for (int i = 0; i < hl && done < dbl; i++) E[done++] ^= out[i];
    }
    if (8 * emlen - embits) E[0] &= (u8)(0xFF >> (8 * emlen - embits));
    int ps = dbl - hl - 1;
    for (int i = 0; i < ps; i++) if (E[i]) return 0;
    if (E[ps] != 1) return 0;
    u8 mp[8 + 64 + 64], hh[64]; pset(mp, 0, 8); pcpy(mp + 8, mhash, hl); pcpy(mp + 8 + hl, E + ps + 1, hl);
    pki_hash(alg, mp, 8 + 2 * hl, hh);
    u8 diff = 0; for (int i = 0; i < hl; i++) diff |= hh[i] ^ H[i];
    return diff == 0;
}

// ======================= ECDSA (P-256 y P-384) =======================
struct curve { int bytes; const u8 *p, *n, *b, *gx, *gy; };
static const u8 P256p[] = { 0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF };
static const u8 P256n[] = { 0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xBC,0xE6,0xFA,0xAD,0xA7,0x17,0x9E,0x84,0xF3,0xB9,0xCA,0xC2,0xFC,0x63,0x25,0x51 };
static const u8 P256b[] = { 0x5A,0xC6,0x35,0xD8,0xAA,0x3A,0x93,0xE7,0xB3,0xEB,0xBD,0x55,0x76,0x98,0x86,0xBC,0x65,0x1D,0x06,0xB0,0xCC,0x53,0xB0,0xF6,0x3B,0xCE,0x3C,0x3E,0x27,0xD2,0x60,0x4B };
static const u8 P256x[] = { 0x6B,0x17,0xD1,0xF2,0xE1,0x2C,0x42,0x47,0xF8,0xBC,0xE6,0xE5,0x63,0xA4,0x40,0xF2,0x77,0x03,0x7D,0x81,0x2D,0xEB,0x33,0xA0,0xF4,0xA1,0x39,0x45,0xD8,0x98,0xC2,0x96 };
static const u8 P256y[] = { 0x4F,0xE3,0x42,0xE2,0xFE,0x1A,0x7F,0x9B,0x8E,0xE7,0xEB,0x4A,0x7C,0x0F,0x9E,0x16,0x2B,0xCE,0x33,0x57,0x6B,0x31,0x5E,0xCE,0xCB,0xB6,0x40,0x68,0x37,0xBF,0x51,0xF5 };
static const u8 P384p[] = { 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFE,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF };
static const u8 P384n[] = { 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xC7,0x63,0x4D,0x81,0xF4,0x37,0x2D,0xDF,0x58,0x1A,0x0D,0xB2,0x48,0xB0,0xA7,0x7A,0xEC,0xEC,0x19,0x6A,0xCC,0xC5,0x29,0x73 };
static const u8 P384b[] = { 0xB3,0x31,0x2F,0xA7,0xE2,0x3E,0xE7,0xE4,0x98,0x8E,0x05,0x6B,0xE3,0xF8,0x2D,0x19,0x18,0x1D,0x9C,0x6E,0xFE,0x81,0x41,0x12,0x03,0x14,0x08,0x8F,0x50,0x13,0x87,0x5A,0xC6,0x56,0x39,0x8D,0x8A,0x2E,0xD1,0x9D,0x2A,0x85,0xC8,0xED,0xD3,0xEC,0x2A,0xEF };
static const u8 P384x[] = { 0xAA,0x87,0xCA,0x22,0xBE,0x8B,0x05,0x37,0x8E,0xB1,0xC7,0x1E,0xF3,0x20,0xAD,0x74,0x6E,0x1D,0x3B,0x62,0x8B,0xA7,0x9B,0x98,0x59,0xF7,0x41,0xE0,0x82,0x54,0x2A,0x38,0x55,0x02,0xF2,0x5D,0xBF,0x55,0x29,0x6C,0x3A,0x54,0x5E,0x38,0x72,0x76,0x0A,0xB7 };
static const u8 P384y[] = { 0x36,0x17,0xDE,0x4A,0x96,0x26,0x2C,0x6F,0x5D,0x9E,0x98,0xBF,0x92,0x92,0xDC,0x29,0xF8,0xF4,0x1D,0xBD,0x28,0x9A,0x14,0x7C,0xE9,0xDA,0x31,0x13,0xB5,0xF0,0xB8,0xC0,0x0A,0x60,0xB1,0xCE,0x1D,0x7E,0x81,0x9D,0x7A,0x43,0x1D,0x7C,0x90,0xEA,0x0E,0x5F };
static const struct curve C256 = { 32, P256p, P256n, P256b, P256x, P256y }, C384 = { 48, P384p, P384n, P384b, P384x, P384y };

#define EL 12                                                   // limbos de un elemento (hasta 384 bits)
struct pt { u32 x[EL], y[EL], z[EL]; };                          // jacobianas, en Montgomery; z = 0: infinito
static const struct mont *F;                                     // cuerpo de la curva en uso
static u32 A3[EL];                                               // a = -3 (Montgomery)
static void fm(u32 *r, const u32 *a, const u32 *b) { mont_mul(F, r, a, b); }
static void pdbl(struct pt *r, const struct pt *p) {             // 2P con a = -3
    int n = F->n; if (bn_is_zero(p->z, n)) { *r = *p; return; }
    u32 d[EL], g[EL], al[EL], be[EL], t[EL], u[EL];
    fm(d, p->z, p->z); fm(g, p->y, p->y);
    fm(be, p->x, g);
    mod_sub(F, t, p->x, d); mod_add(F, u, p->x, d); fm(al, t, u); mod_add(F, t, al, al); mod_add(F, al, al, t);   // α = 3(x-δ)(x+δ)
    struct pt q;
    fm(q.x, al, al); mod_add(F, t, be, be); mod_add(F, t, t, t); mod_add(F, u, t, t); mod_sub(F, q.x, q.x, u);    // x = α² - 8β
    mod_add(F, t, p->y, p->z); fm(q.z, t, t); mod_sub(F, q.z, q.z, g); mod_sub(F, q.z, q.z, d);                // z = (y+z)² - γ - δ
    mod_add(F, t, be, be); mod_add(F, t, t, t); mod_sub(F, t, t, q.x); fm(q.y, al, t);                         // y = α(4β - x) - 8γ²
    fm(u, g, g); mod_add(F, u, u, u); mod_add(F, u, u, u); mod_add(F, u, u, u); mod_sub(F, q.y, q.y, u);
    *r = q; (void)A3;
}
static void padd(struct pt *r, const struct pt *p, const struct pt *q) {
    int n = F->n;
    if (bn_is_zero(p->z, n)) { *r = *q; return; } if (bn_is_zero(q->z, n)) { *r = *p; return; }
    u32 z1[EL], z2[EL], u1[EL], u2[EL], s1[EL], s2[EL], h[EL], rr[EL], t[EL], h2[EL], h3[EL];
    fm(z1, p->z, p->z); fm(z2, q->z, q->z);
    fm(u1, p->x, z2); fm(u2, q->x, z1);
    fm(t, q->z, z2); fm(s1, p->y, t); fm(t, p->z, z1); fm(s2, q->y, t);
    mod_sub(F, h, u2, u1); mod_sub(F, rr, s2, s1);
    if (bn_is_zero(h, n)) { if (bn_is_zero(rr, n)) { pdbl(r, p); return; } bn_zero(r->x, n); bn_zero(r->y, n); bn_zero(r->z, n); return; }
    struct pt o;
    fm(h2, h, h); fm(h3, h2, h); fm(t, u1, h2);
    fm(o.x, rr, rr); mod_sub(F, o.x, o.x, h3); mod_sub(F, o.x, o.x, t); mod_sub(F, o.x, o.x, t);
    mod_sub(F, o.y, t, o.x); fm(o.y, rr, o.y); fm(t, s1, h3); mod_sub(F, o.y, o.y, t);
    fm(o.z, p->z, q->z); fm(o.z, o.z, h);
    *r = o;
}
static int ecdsa(const struct pubkey *k, const u8 *hash, int hl, const u8 *sig, int sl) {
    const struct curve *C = k->curve == 256 ? &C256 : k->curve == 384 ? &C384 : 0; if (!C) return 0;
    int B = C->bytes, n = B / 4;
    if (k->qlen != 1 + 2 * B || k->q[0] != 4) return 0;          // solo puntos sin comprimir
    // firma: SEQUENCE { INTEGER r, INTEGER s }
    const u8 *p = sig, *e = sig + sl; u8 rb[64], sb[64]; int rl, s2l;
    if (e - p < 2 || p[0] != 0x30) return 0; p += 2; if (sig[1] & 0x80) { if (sig[1] != 0x81) return 0; p++; }
    if (e - p < 2 || p[0] != 2) return 0; rl = p[1]; p += 2; if (rl > B + 1 || e - p < rl) return 0; pcpy(rb, p, rl); p += rl;
    if (e - p < 2 || p[0] != 2) return 0; s2l = p[1]; p += 2; if (s2l > B + 1 || e - p < s2l) return 0; pcpy(sb, p, s2l);
    static struct mont FP, FN; u32 t[EL], r[EL], s[EL], z[EL], u1[EL], u2[EL], one[EL];
    bn_from_be(t, n, C->p, B); mont_init(&FP, t, n);
    bn_from_be(t, n, C->n, B); mont_init(&FN, t, n);
    if (!bn_from_be(r, n, rb, rl) || !bn_from_be(s, n, sb, s2l)) return 0;
    if (bn_is_zero(r, n) || bn_is_zero(s, n) || bn_cmp(r, FN.m, n) >= 0 || bn_cmp(s, FN.m, n) >= 0) return 0;
    u8 hb[64]; int use = hl < B ? hl : B; pset(hb, 0, B); pcpy(hb + B - use, hash, use);   // el hash, cortado al tamaño de n
    bn_from_be(z, n, hb, B); if (bn_cmp(z, FN.m, n) >= 0) bn_sub(z, z, FN.m, n);
    u32 sm[EL], wm[EL]; to_mont(&FN, sm, s); mont_inv(&FN, wm, sm);                      // w = s⁻¹ mod n
    u32 zm[EL], rm[EL]; to_mont(&FN, zm, z); to_mont(&FN, rm, r);
    mont_mul(&FN, u1, zm, wm); from_mont(&FN, u1, u1);                                   // u1 = z·w, u2 = r·w
    mont_mul(&FN, u2, rm, wm); from_mont(&FN, u2, u2);
    F = &FP;
    struct pt G, Q, GQ, R; bn_zero(one, n); one[0] = 1;
    bn_from_be(t, n, C->gx, B); to_mont(F, G.x, t); bn_from_be(t, n, C->gy, B); to_mont(F, G.y, t); to_mont(F, G.z, one);
    if (!bn_from_be(t, n, k->q + 1, B) || bn_cmp(t, FP.m, n) >= 0) return 0; to_mont(F, Q.x, t);
    if (!bn_from_be(t, n, k->q + 1 + B, B) || bn_cmp(t, FP.m, n) >= 0) return 0; to_mont(F, Q.y, t);
    to_mont(F, Q.z, one);
    {   u32 l[EL], rr2[EL], bb[EL], tt[EL];                                              // ¿Q está en la curva? y² = x³ - 3x + b
        fm(l, Q.y, Q.y); fm(rr2, Q.x, Q.x); fm(rr2, rr2, Q.x);
        mod_sub(F, rr2, rr2, Q.x); mod_sub(F, rr2, rr2, Q.x); mod_sub(F, rr2, rr2, Q.x);
        bn_from_be(tt, n, C->b, B); to_mont(F, bb, tt); mod_add(F, rr2, rr2, bb);
        if (bn_cmp(l, rr2, n)) return 0; }
    padd(&GQ, &G, &Q);
    bn_zero(R.x, n); bn_zero(R.y, n); bn_zero(R.z, n);
    for (int bit = B * 8 - 1; bit >= 0; bit--) {                                         // u1·G + u2·Q (truco de Shamir)
        pdbl(&R, &R);
        int a = u1[bit / 32] >> (bit % 32) & 1, b = u2[bit / 32] >> (bit % 32) & 1;
        if (a && b) padd(&R, &R, &GQ); else if (a) padd(&R, &R, &G); else if (b) padd(&R, &R, &Q);
    }
    if (bn_is_zero(R.z, n)) return 0;
    u32 zi[EL], z2[EL], x[EL]; mont_inv(F, zi, R.z); fm(z2, zi, zi); fm(x, R.x, z2); from_mont(F, x, x);   // x afín
    if (bn_cmp(x, FN.m, n) >= 0) bn_sub(x, x, FN.m, n);
    return bn_cmp(x, r, n) == 0;
}

int pki_verify(const struct pubkey *k, int scheme, int alg, const u8 *hash, const u8 *sig, int sl) {
    if (k->type == K_RSA) return scheme == S_PSS ? rsa_pss(k, alg, hash, sig, sl) : rsa_pkcs1(k, alg, hash, sig, sl);
    if (k->type == K_EC) return ecdsa(k, hash, pki_hlen(alg), sig, sl);
    return 0;
}

// ---------- ECDH en P-256 / P-384 (para el intercambio de claves de TLS con servidores que no usan X25519) ----------
// out = k·P (x e y afines, big-endian). P = 0: el generador. Devuelve 0 si el punto no es de la curva o sale el infinito.
static int ec_mul(int curve, const u8 *k, const u8 *px, const u8 *py, u8 *ox, u8 *oy) {
    const struct curve *C = curve == 256 ? &C256 : curve == 384 ? &C384 : 0; if (!C) return 0;
    int B = C->bytes, n = B / 4;
    static struct mont FP; u32 t[EL], one[EL]; bn_from_be(t, n, C->p, B); mont_init(&FP, t, n); F = &FP;
    bn_zero(one, n); one[0] = 1;
    struct pt P, R; const u8 *X = px ? px : C->gx, *Y = px ? py : C->gy;
    if (!bn_from_be(t, n, X, B) || bn_cmp(t, FP.m, n) >= 0) return 0; to_mont(F, P.x, t);
    if (!bn_from_be(t, n, Y, B) || bn_cmp(t, FP.m, n) >= 0) return 0; to_mont(F, P.y, t);
    to_mont(F, P.z, one);
    {   u32 l[EL], r2[EL], bb[EL];                                              // ¿P está en la curva?
        fm(l, P.y, P.y); fm(r2, P.x, P.x); fm(r2, r2, P.x);
        mod_sub(F, r2, r2, P.x); mod_sub(F, r2, r2, P.x); mod_sub(F, r2, r2, P.x);
        bn_from_be(t, n, C->b, B); to_mont(F, bb, t); mod_add(F, r2, r2, bb);
        if (bn_cmp(l, r2, n)) return 0; }
    bn_zero(R.x, n); bn_zero(R.y, n); bn_zero(R.z, n);
    for (int i = 0; i < B * 8; i++) {                                           // doblar y sumar, bit a bit
        pdbl(&R, &R);
        if (k[i / 8] >> (7 - i % 8) & 1) padd(&R, &R, &P);
    }
    if (bn_is_zero(R.z, n)) return 0;
    u32 zi[EL], z2[EL], z3[EL], x[EL], y[EL];
    mont_inv(F, zi, R.z); fm(z2, zi, zi); fm(z3, z2, zi); fm(x, R.x, z2); fm(y, R.y, z3); from_mont(F, x, x); from_mont(F, y, y);
    bn_to_be(x, n, ox, B); if (oy) bn_to_be(y, n, oy, B);
    return 1;
}
int pki_ecdh_bytes(int group) { return group == 0x17 ? 32 : group == 0x18 ? 48 : 0; }
// Clave pública 04 || x || y a partir de la privada (que ya viene aleatoria y menor que n)
int pki_ecdh_pub(int group, const u8 *priv, u8 *pub) {
    int B = pki_ecdh_bytes(group); if (!B) return 0;
    pub[0] = 4; return ec_mul(B * 8, priv, 0, 0, pub + 1, pub + 1 + B) ? 1 + 2 * B : 0;
}
// Secreto común: la x de priv·(punto del otro). peer = 04 || x || y
int pki_ecdh_shared(int group, const u8 *priv, const u8 *peer, int pl, u8 *out) {
    int B = pki_ecdh_bytes(group); if (!B || pl != 1 + 2 * B || peer[0] != 4) return 0;
    return ec_mul(B * 8, priv, peer + 1, peer + 1 + B, out, 0) ? B : 0;
}
