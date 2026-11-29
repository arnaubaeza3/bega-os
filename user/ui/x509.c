// Bega OS — leer el certificado de una web (X.509 en DER). Creado por Arnau.
//
// Del certificado que manda el servidor sacamos: para qué nombres vale (SAN y CN),
// quién lo firmó (emisor) y entre qué fechas es válido. Con eso Bega Web
// comprueba que el certificado es de ESTA web y que no ha caducado.
// Lo que aún NO hace: comprobar la firma de toda la cadena hasta una raíz de confianza.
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
    for (int i = 0; i < (int)sizeof *ci; i++) ((u8 *)ci)[i] = 0;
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
                if (ci->nnames >= CERT_NAMES) break;
                if (t == 0x82) copy_str(ci->names[ci->nnames++], 64, gn);              // nombre (dNSName)
                else if (t == 0x87 && gn.n == 4) {                                     // dirección IPv4
                    char *o = ci->names[ci->nnames++]; int k = 0;
                    for (int i = 0; i < 4; i++) { int v = gn.p[i]; if (v >= 100) o[k++] = (char)('0' + v / 100); if (v >= 10) o[k++] = (char)('0' + v / 10 % 10); o[k++] = (char)('0' + v % 10); if (i < 3) o[k++] = '.'; }
                    o[k] = 0;
                }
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
    for (int i = 0; i < ci->nnames; i++) if (name_match(ci->names[i], host)) return 1;
    if (!ci->nnames && ci->cn[0] && name_match(ci->cn, host)) return 1;   // certificados antiguos sin SAN
    return 0;
}
