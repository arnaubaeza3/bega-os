// Bega OS — leer el certificado de una web (X.509 en DER). Creado por Arnau.
//
// Del certificado que manda el servidor sacamos: para qué nombres vale (SAN y CN),
// quién lo firmó (emisor) y entre qué fechas es válido. Con eso Bega Web
// comprueba que el certificado es de ESTA web y que no ha caducado.
// Desde 0.76 también lee la clave pública y la firma (x509_parse) para comprobar la cadena.
#include "x509.h"

// ---- DER: tipo, longitud, contenido ----
struct der { const u8 *p; int n; };
static int der_next(struct der *d, int *tag, struct der *in) {   // lee un elemento y avanza
    if (d->n < 2) return 0;
    int t = d->p[0], l = d->p[1], h = 2;
    if (l & 0x80) { int k = l & 0x7F; if (k < 1 || k > 3 || d->n < 2 + k) return 0; l = 0; for (int i = 0; i < k; i++) l = l << 8 | d->p[2 + i]; h = 2 + k; }
    if (l < 0 || h + l > d->n) return 0;
    *tag = t; in->p = d->p + h; in->n = l;
    d->p += h + l; d->n -= h + l;
    return 1;
}
static int oid_is(struct der o, const u8 *v, int n) { if (o.n != n) return 0; for (int i = 0; i < n; i++) if (o.p[i] != v[i]) return 0; return 1; }
static void copy_str(char *dst, int max, struct der s) { int k = 0; for (int i = 0; i < s.n && k < max - 1; i++) { u8 c = s.p[i]; dst[k++] = (char)(c >= 32 ? c : '?'); } dst[k] = 0; }

static const u8 OID_CN[] = { 0x55, 0x04, 0x03 }, OID_O[] = { 0x55, 0x04, 0x0A }, OID_SAN[] = { 0x55, 0x1D, 0x11 };
static void name_attr(struct der name, const u8 *oid, char *out, int max) {      // Name: SEQ de SET de SEQ{oid, valor}
    struct der set, atv, o, v; int t;
    while (der_next(&name, &t, &set)) {
        while (der_next(&set, &t, &atv)) {
            if (!der_next(&atv, &t, &o) || t != 0x06) continue;
            if (oid_is(o, oid, 3) && der_next(&atv, &t, &v)) { copy_str(out, max, v); return; }
        }
    }
}
static i64 days_from_civil(int y, int m, int d) { y -= m <= 2; i64 era = (y >= 0 ? y : y - 399) / 400; i64 yoe = y - era * 400;
    i64 doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy; return era * 146097 + doe - 719468; }
static int dig(const u8 *p, int n) { int v = 0; for (int i = 0; i < n; i++) { if (p[i] < '0' || p[i] > '9') return -1; v = v * 10 + p[i] - '0'; } return v; }
static i64 der_time(int tag, struct der s) {                       // UTCTime (AAMMDD...) o GeneralizedTime (AAAAMMDD...)
    int y, o;
    if (tag == 0x17 && s.n >= 12) { y = dig(s.p, 2); if (y < 0) return 0; y += y < 50 ? 2000 : 1900; o = 2; }
    else if (tag == 0x18 && s.n >= 14) { y = dig(s.p, 4); if (y < 0) return 0; o = 4; }
    else return 0;
    int mo = dig(s.p + o, 2), d = dig(s.p + o + 2, 2), h = dig(s.p + o + 4, 2), mi = dig(s.p + o + 6, 2), se = dig(s.p + o + 8, 2);
    if (mo < 1 || d < 1 || h < 0 || mi < 0 || se < 0) return 0;
    return days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se;
}

int x509_leaf(const u8 *der, int len, struct certinfo *ci) {
    for (int i = 0; i < (int)sizeof *ci; i++) ((u8 *)ci)[i] = 0;   // (también borra los datos de la cadena)
    struct der d = { der, len }, cert, tbs, x, val; int t;
    if (!der_next(&d, &t, &cert) || t != 0x30) return 0;
    if (!der_next(&cert, &t, &tbs) || t != 0x30) return 0;
    if (!der_next(&tbs, &t, &x)) return 0;
    if (t == 0xA0 && !der_next(&tbs, &t, &x)) return 0;            // versión (opcional) -> número de serie
    if (!der_next(&tbs, &t, &x)) return 0;                          // algoritmo de firma
    struct der issuer, subject, validity;
    if (!der_next(&tbs, &t, &issuer) || t != 0x30) return 0;
    if (!der_next(&tbs, &t, &validity) || t != 0x30) return 0;
    if (!der_next(&tbs, &t, &subject) || t != 0x30) return 0;
    struct der tm; int tt;
    if (der_next(&validity, &tt, &tm)) ci->not_before = der_time(tt, tm);
    if (der_next(&validity, &tt, &tm)) ci->not_after = der_time(tt, tm);
    name_attr(issuer, OID_O, ci->issuer, sizeof ci->issuer);
    if (!ci->issuer[0]) name_attr(issuer, OID_CN, ci->issuer, sizeof ci->issuer);
    name_attr(subject, OID_CN, ci->cn, sizeof ci->cn);
    if (!der_next(&tbs, &t, &x)) return 1;                          // clave pública
    while (der_next(&tbs, &t, &x)) {                                // [1] [2] [3]: buscamos las extensiones
        if (t != 0xA3) continue;
        struct der exts, ext, o;
        if (!der_next(&x, &t, &exts)) break;
        while (der_next(&exts, &t, &ext)) {
            if (!der_next(&ext, &t, &o) || !oid_is(o, OID_SAN, 3)) continue;
            if (!der_next(&ext, &t, &val)) continue;
            if (t == 0x01 && !der_next(&ext, &t, &val)) continue;    // "crítica" (opcional)
            if (t != 0x04) continue;
            struct der gn, names; if (!der_next(&val, &t, &names) || t != 0x30) continue;
            while (der_next(&names, &t, &gn)) {
                char tmp[256]; tmp[0] = 0;
                if (t == 0x82) copy_str(tmp, sizeof tmp, gn);                         // nombre (dNSName)
                else if (t == 0x87 && gn.n == 4) {                                     // dirección IPv4
                    char *o = tmp; int k = 0;
                    for (int i = 0; i < 4; i++) { int v = gn.p[i]; if (v >= 100) o[k++] = (char)('0' + v / 100); if (v >= 10) o[k++] = (char)('0' + v / 10 % 10); o[k++] = (char)('0' + v % 10); if (i < 3) o[k++] = '.'; }
                    o[k] = 0;
                }
                int L = 0; while (tmp[L]) L++;
                if (!L || ci->sanlen + L + 1 > CERT_SAN) continue;
                for (int i = 0; i <= L; i++) ci->san[ci->sanlen + i] = tmp[i];
                ci->sanlen += L + 1; ci->nnames++;
            }
        }
    }
    ci->parsed = 1;
    return 1;
}

static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int name_match(const char *pat, const char *host) {            // "*.ejemplo.com" vale para "www.ejemplo.com" (una etiqueta)
    if (pat[0] == '*' && pat[1] == '.') {
        const char *dot = host; while (*dot && *dot != '.') dot++;
        if (!*dot || dot == host) return 0;
        host = dot; pat++;
    }
    while (*pat && *host && lc(*pat) == lc(*host)) { pat++; host++; }
    return !*pat && !*host;
}
int x509_host_ok(const struct certinfo *ci, const char *host) {
    if (!ci->parsed) return -1;                                       // no se pudo leer: no sabemos
    for (int p = 0; p < ci->sanlen; ) { if (name_match(ci->san + p, host)) return 1; while (ci->san[p]) p++; p++; }
    if (!ci->nnames && ci->cn[0] && name_match(ci->cn, host)) return 1;   // certificados antiguos sin SAN
    return 0;
}

// ---- Certificado completo: parte firmada, firma, clave pública y nombres ----
#include "pki.h"
static const u8 OID_RSA[] = { 0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x01 }, OID_ECPUB[] = { 0x2A,0x86,0x48,0xCE,0x3D,0x02,0x01 };
static const u8 OID_P256[] = { 0x2A,0x86,0x48,0xCE,0x3D,0x03,0x01,0x07 }, OID_P384[] = { 0x2B,0x81,0x04,0x00,0x22 };
static const u8 OID_BC[] = { 0x55,0x1D,0x13 };
static void sigalg(struct der a, int *scheme, int *hash) {       // AlgorithmIdentifier -> esquema y hash
    struct der o; int t; *scheme = 0; *hash = 0;
    if (!der_next(&a, &t, &o) || t != 6) return;
    if (o.n == 9 && o.p[0] == 0x2A && o.p[7] == 0x01) {                                   // 1.2.840.113549.1.1.x
        int x = o.p[8];
        if (x == 11) { *scheme = S_PKCS1; *hash = H_SHA256; } else if (x == 12) { *scheme = S_PKCS1; *hash = H_SHA384; }
        else if (x == 13) { *scheme = S_PKCS1; *hash = H_SHA512; }
        else if (x == 10) { *scheme = S_PSS; *hash = H_SHA256;                             // RSASSA-PSS: el hash va en los parámetros
            struct der pr, f, h, ho; if (der_next(&a, &t, &pr) && t == 0x30 && der_next(&pr, &t, &f) && t == 0xA0 && der_next(&f, &t, &h) && der_next(&h, &t, &ho) && ho.n == 9) *hash = ho.p[8] == 2 ? H_SHA384 : ho.p[8] == 3 ? H_SHA512 : H_SHA256; }
    }
    // ecdsa-with-SHA256/384/512: 1.2.840.10045.4.3.2/3/4
    if (o.n == 8 && o.p[0] == 0x2A && o.p[1] == 0x86 && o.p[2] == 0x48 && o.p[3] == 0xCE && o.p[4] == 0x3D && o.p[5] == 0x04 && o.p[6] == 0x03) {
        *scheme = S_ECDSA; *hash = o.p[7] == 2 ? H_SHA256 : o.p[7] == 3 ? H_SHA384 : o.p[7] == 4 ? H_SHA512 : 0; if (!*hash) *scheme = 0; }
}
static void spki(struct der s, struct pubkey *k) {               // SubjectPublicKeyInfo
    struct der alg, bits, o, prm; int t; k->type = K_NONE;
    if (!der_next(&s, &t, &alg) || !der_next(&s, &t, &bits) || t != 3 || bits.n < 2) return;
    if (!der_next(&alg, &t, &o) || t != 6) return;
    bits.p++; bits.n--;                                           // bits sobrantes (0)
    if (oid_is(o, OID_RSA, 9)) {
        struct der seq, n, e; if (!der_next(&bits, &t, &seq) || t != 0x30 || !der_next(&seq, &t, &n) || t != 2 || !der_next(&seq, &t, &e) || t != 2) return;
        while (n.n > 1 && !n.p[0]) { n.p++; n.n--; } while (e.n > 1 && !e.p[0]) { e.p++; e.n--; }
        k->type = K_RSA; k->n = n.p; k->nlen = n.n; k->e = e.p; k->elen = e.n;
    } else if (oid_is(o, OID_ECPUB, 7) && der_next(&alg, &t, &prm) && t == 6) {
        k->curve = oid_is(prm, OID_P256, 8) ? 256 : oid_is(prm, OID_P384, 5) ? 384 : 0;
        if (k->curve) { k->type = K_EC; k->q = bits.p; k->qlen = bits.n; }
    }
}
int x509_spki(const u8 *der, int len, struct pubkey *k) {        // SubjectPublicKeyInfo suelto (el de una raíz)
    struct der d = { der, len }, s; int t; if (!der_next(&d, &t, &s) || t != 0x30) return 0; spki(s, k); return k->type != K_NONE;
}
int x509_parse(const u8 *der, int len, struct x509 *c) {
    for (int i = 0; i < (int)sizeof *c; i++) ((u8 *)c)[i] = 0;
    struct der d = { der, len }, cert, tbs, x, alg, sig; int t;
    if (!der_next(&d, &t, &cert) || t != 0x30) return 0;
    const u8 *tbs_start = cert.p;
    if (!der_next(&cert, &t, &tbs) || t != 0x30) return 0;
    c->tbs = tbs_start; c->tbslen = (int)(tbs.p + tbs.n - tbs_start);
    if (!der_next(&cert, &t, &alg) || t != 0x30) return 0;
    sigalg(alg, &c->sig_scheme, &c->sig_hash);
    if (!der_next(&cert, &t, &sig) || t != 3 || sig.n < 2) return 0;
    c->sig = sig.p + 1; c->siglen = sig.n - 1;
    if (!der_next(&tbs, &t, &x)) return 0;
    if (t == 0xA0 && !der_next(&tbs, &t, &x)) return 0;          // versión -> número de serie
    if (!der_next(&tbs, &t, &x)) return 0;                        // algoritmo
    struct der is, va, su, pk;
    const u8 *ip = tbs.p; if (!der_next(&tbs, &t, &is)) return 0; c->issuer = ip; c->issuerlen = (int)(is.p + is.n - ip);
    if (!der_next(&tbs, &t, &va)) return 0;
    const u8 *sp = tbs.p; if (!der_next(&tbs, &t, &su)) return 0; c->subject = sp; c->subjectlen = (int)(su.p + su.n - sp);
    const u8 *kp = tbs.p; if (!der_next(&tbs, &t, &pk) || t != 0x30) return 0;
    c->spki = kp; c->spkilen = (int)(pk.p + pk.n - kp);
    spki(pk, &c->key);
    while (der_next(&tbs, &t, &x)) {                              // extensiones: ¿es una autoridad (CA)?
        if (t != 0xA3) continue;
        struct der exts, ext, o, v; if (!der_next(&x, &t, &exts)) break;
        while (der_next(&exts, &t, &ext)) {
            if (!der_next(&ext, &t, &o) || !oid_is(o, OID_BC, 3)) continue;
            if (!der_next(&ext, &t, &v)) continue; if (t == 1 && !der_next(&ext, &t, &v)) continue;
            struct der bc, b; if (der_next(&v, &t, &bc) && t == 0x30 && der_next(&bc, &t, &b) && t == 1 && b.n == 1 && b.p[0]) c->is_ca = 1;
        }
    }
    return 1;
}
// ¿firmó «up» el certificado «c»? (mismo nombre de emisor y firma buena)
int x509_signed_by(const struct x509 *c, const struct x509 *up) {
    if (c->issuerlen != up->subjectlen) return 0;
    for (int i = 0; i < c->issuerlen; i++) if (c->issuer[i] != up->subject[i]) return 0;
    if (!c->sig_scheme || !c->sig_hash) return 0;
    u8 h[64]; pki_hash(c->sig_hash, c->tbs, c->tbslen, h);
    return pki_verify(&up->key, c->sig_scheme, c->sig_hash, h, c->sig, c->siglen);
}

// Nombre corto de quien es un certificado (CN; si no, organización)
void x509_who(const struct x509 *c, char *out, int max) {
    struct der n = { c->subject, c->subjectlen }, in; int t; out[0] = 0;
    if (!der_next(&n, &t, &in)) return;
    name_attr(in, OID_CN, out, max); if (!out[0]) name_attr(in, OID_O, out, max);
}
// La cadena que mandó el servidor: cada certificado firmado por el siguiente, los de en medio
// tienen que ser autoridades (CA) y todos tienen que estar en sus fechas (si sabemos la hora).
static i64 cert_time(const u8 *der, int len, int which) {
    struct der d = { der, len }, cert, tbs, x, va, tm; int t;
    if (!der_next(&d, &t, &cert) || !der_next(&cert, &t, &tbs) || !der_next(&tbs, &t, &x)) return 0;
    if (t == 0xA0 && !der_next(&tbs, &t, &x)) return 0;
    if (!der_next(&tbs, &t, &x) || !der_next(&tbs, &t, &x) || !der_next(&tbs, &t, &va)) return 0;
    if (!der_next(&va, &t, &tm)) return 0; if (which && !der_next(&va, &t, &tm)) return 0;
    return der_time(t, tm);
}
static struct root_ca uroots[8]; static int nuser;
void x509_user_roots(const struct root_ca *r, int n) { nuser = n > 8 ? 8 : n; for (int i = 0; i < nuser; i++) uroots[i] = r[i]; }
static int mcmp(const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) if (a[i] != b[i]) return 1; return 0; }
static void sset(char *d, int max, const char *s) { int k = 0; while (s[k] && k < max - 1) { d[k] = s[k]; k++; } d[k] = 0; }
// ¿Es «c» una raíz de confianza (misma clave) o la firmó una? Devuelve el índice de la raíz o -1.
static int by_root(const struct x509 *c) {
    for (int r = 0; r < NROOTS + nuser; r++) {
        const struct root_ca *R = r < NROOTS ? &ROOTS[r] : &uroots[r - NROOTS];
        int same = c->subjectlen == R->sl; for (int k = 0; same && k < R->sl; k++) if (c->subject[k] != R->subj[k]) same = 0;
        if (same) {                                               // el servidor mandó la raíz: tiene que ser la misma clave
            struct pubkey pk;
            if (x509_spki(R->spki, R->kl, &pk) && pk.type == c->key.type &&
                (pk.type == K_RSA ? pk.nlen == c->key.nlen && !mcmp(pk.n, c->key.n, pk.nlen) : pk.qlen == c->key.qlen && !mcmp(pk.q, c->key.q, pk.qlen))) return r;
            continue;
        }
        int iss = c->issuerlen == R->sl; for (int k = 0; iss && k < R->sl; k++) if (c->issuer[k] != R->subj[k]) iss = 0;
        if (!iss) continue;
        static struct x509 rc; for (int k = 0; k < (int)sizeof rc; k++) ((u8 *)&rc)[k] = 0;
        rc.subject = R->subj; rc.subjectlen = R->sl;
        if (x509_spki(R->spki, R->kl, &rc.key) && x509_signed_by(c, &rc)) return r;
    }
    return -1;
}
// La cadena que mandó el servidor, de la web hacia arriba. Como hacen los navegadores, no se fía del orden:
// para cada certificado busca entre los demás el que tiene por nombre su emisor y lo firmó de verdad (hay
// servidores que mandan el suyo dos veces, o las intermedias desordenadas). Sube así hasta uno que firma
// una raíz de confianza. Lo que sobre (raíces viejas, firmas cruzadas caducadas, repetidos) no cuenta.
void x509_chain(const u8 *buf, const int *off, const int *len, int n, i64 now, struct certinfo *ci) {
    static struct x509 c[8]; int ok[8], np = 0, used[8] = {0}, path[8];
    ci->nchain = 0; ci->chain_ok = 1; ci->chain_err[0] = 0; ci->trusted = 0; ci->root[0] = 0;
    for (int i = 0; i < n && i < 8; i++) { ok[i] = x509_parse(buf + off[i], len[i], &c[i]); np = i + 1; }
    if (!np || !ok[0]) { ci->chain_ok = -1; sset(ci->chain_err, 80, "No se puede leer el certificado"); return; }
    int cur = 0; used[0] = 1; path[0] = 0; int k = 1;
    for (;;) {
        int r = by_root(&c[cur]);
        if (r >= 0) { ci->trusted = 1; sset(ci->root, 48, r < NROOTS ? ROOTS[r].name : uroots[r - NROOTS].name); break; }
        if (k >= 8) break;
        int nxt = -1, named = 0;
        for (int j = 0; j < np && nxt < 0; j++) {
            if (used[j] || !ok[j]) continue;
            if (c[j].subjectlen != c[cur].issuerlen) continue;
            { int d = 0; for (int q = 0; q < c[j].subjectlen; q++) d |= c[j].subject[q] ^ c[cur].issuer[q]; if (d) continue; }
            named = 1;
            if (now > 1700000000) {                               // caducada o aún no válida: se busca otra
                i64 a = cert_time(buf + off[j], len[j], 0), b = cert_time(buf + off[j], len[j], 1);
                if ((b && now > b) || (a && now + 86400 < a)) continue;
            }
            if (!x509_signed_by(&c[cur], &c[j])) continue;
            nxt = j;
        }
        if (nxt < 0) {
            if (cur == 0 && named) { ci->chain_ok = -1; sset(ci->chain_err, 80, "La firma de la cadena no cuadra"); }
            break;
        }
        if (!c[nxt].is_ca) { ci->chain_ok = -2; sset(ci->chain_err, 80, "Un certificado intermedio no es una autoridad"); break; }
        used[nxt] = 1; path[k++] = nxt; cur = nxt;
    }
    for (int i = 0; i < k; i++) x509_who(&c[path[i]], ci->chain[i], 48);
    ci->nchain = k;
}
