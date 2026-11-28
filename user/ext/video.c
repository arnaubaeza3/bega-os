// Bega OS — vídeo: lector de MP4 propio + decodificador H.264 (h264bsd, Apache 2.0). Creado por Arnau.
//
// Del MP4 se leen las cajas moov/trak/mdia/minf/stbl de la pista de vídeo: avcC (SPS/PPS),
// stts (tiempos), stsc/stsz/stco/co64 (dónde está cada fotograma). Cada fotograma (NAL con
// longitud delante) se pasa a "Annex B" (00 00 00 01) y se le da al decodificador.
#include <stdlib.h>
#include <string.h>
#include "../h264/h264bsd_decoder.h"
#include "ext.h"

static const unsigned char *D; static long DN;
static storage_t *dec;
static unsigned *frame_buf; static int vw, vh;
static int nlen = 4;                                   // bytes de la longitud de cada NAL
static struct smp { long off; int size; int pts; } *S; static int ns, nsp;
static unsigned char *sps[4], *pps[4]; static int spsl[4], ppsl[4], nsps, npps;
static int timescale, dur_ms, profile;
static int next_sample;
static unsigned char *annexb; static long annexcap;
static char err[96];
const char *bv_error(void) { return err; }

static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned long long be64(const unsigned char *p) { return (unsigned long long)be32(p) << 32 | be32(p + 4); }
static int box(long at, long end, long *size, long *body, char t[5]) {       // cabecera de una caja
    if (at + 8 > end) return 0;
    unsigned long long sz = be32(D + at); long hdr = 8;
    memcpy(t, D + at + 4, 4); t[4] = 0;
    if (sz == 1) { if (at + 16 > end) return 0; sz = be64(D + at + 8); hdr = 16; }
    else if (sz == 0) sz = (unsigned long long)(end - at);
    if (sz < (unsigned long long)hdr || at + (long)sz > end) return 0;
    *size = (long)sz; *body = at + hdr; return 1;
}
static long find(long at, long end, const char *name) {
    long sz, b; char t[5];
    while (box(at, end, &sz, &b, t)) { if (!memcmp(t, name, 4)) return at; at += sz; }
    return -1;
}
static long body_of(long at, long *end) { long sz, b; char t[5]; if (at < 0 || !box(at, DN, &sz, &b, t)) return -1; *end = at + sz; return b; }

static int parse_trak(long tb, long te) {
    long me, mb = body_of(find(tb, te, "mdia"), &me); if (mb < 0) return 0;
    long he, hb = body_of(find(mb, me, "hdlr"), &he); if (hb < 0 || memcmp(D + hb + 8, "vide", 4)) return 0;
    long de, db = body_of(find(mb, me, "mdhd"), &de); if (db < 0) return 0;
    int v = D[db];
    timescale = (int)(v == 1 ? be32(D + db + 20) : be32(D + db + 12));
    unsigned long long du = v == 1 ? be64(D + db + 24) : be32(D + db + 16);
    if (timescale <= 0) timescale = 1000;
    dur_ms = (int)(du * 1000 / (unsigned long long)timescale);
    long ie, ib = body_of(find(mb, me, "minf"), &ie); if (ib < 0) return 0;
    long se, sb = body_of(find(ib, ie, "stbl"), &se); if (sb < 0) return 0;
    // stsd -> avc1 -> avcC
    long dse, dsb = body_of(find(sb, se, "stsd"), &dse); if (dsb < 0) return 0;
    long e0 = dsb + 8; long esz, eb; char et[5];
    if (!box(e0, dse, &esz, &eb, et)) return 0;
    if (memcmp(et, "avc1", 4) && memcmp(et, "avc3", 4)) { strcpy(err, "El vídeo no es H.264 (es "); strcat(err, et); strcat(err, ")."); return -1; }
    long ce, cb = body_of(find(eb + 78, e0 + esz, "avcC"), &ce); if (cb < 0) { strcpy(err, "Falta la configuración H.264 (avcC)."); return -1; }
    profile = D[cb + 1]; nlen = (D[cb + 4] & 3) + 1;
    int n = D[cb + 5] & 31; long p = cb + 6; nsps = 0;
    for (int i = 0; i < n && p + 2 <= ce; i++) { int l = (int)be16(D + p); if (nsps < 4) { sps[nsps] = (unsigned char *)D + p + 2; spsl[nsps++] = l; } p += 2 + l; }
    n = D[p++]; npps = 0;
    for (int i = 0; i < n && p + 2 <= ce; i++) { int l = (int)be16(D + p); if (npps < 4) { pps[npps] = (unsigned char *)D + p + 2; ppsl[npps++] = l; } p += 2 + l; }
    // tamaños
    long ze, zb = body_of(find(sb, se, "stsz"), &ze); if (zb < 0) return 0;
    int fixed = (int)be32(D + zb + 4); ns = (int)be32(D + zb + 8);
    if (ns <= 0 || ns > 200000) return 0;
    S = calloc((size_t)ns, sizeof *S); if (!S) return 0;
    for (int i = 0; i < ns; i++) S[i].size = fixed ? fixed : (int)be32(D + zb + 12 + 4l * i);
    // trozos (chunks)
    long ce2, cob = body_of(find(sb, se, "stco"), &ce2); int co64 = 0;
    if (cob < 0) { cob = body_of(find(sb, se, "co64"), &ce2); co64 = 1; }
    if (cob < 0) return 0;
    int nchunk = (int)be32(D + cob + 4);
    long sce, scb = body_of(find(sb, se, "stsc"), &sce); if (scb < 0) return 0;
    int nsc = (int)be32(D + scb + 4);
    int s = 0;
    for (int c = 0; c < nchunk && s < ns; c++) {
        int per = 1;
        for (int k = 0; k < nsc; k++) { int fc = (int)be32(D + scb + 8 + 12l * k); if (fc - 1 <= c) per = (int)be32(D + scb + 12 + 12l * k); else break; }
        long off = co64 ? (long)be64(D + cob + 8 + 8l * c) : (long)be32(D + cob + 8 + 4l * c);
        for (int k = 0; k < per && s < ns; k++) { S[s].off = off; off += S[s].size; s++; }
    }
    // tiempos
    long te2, ttb = body_of(find(sb, se, "stts"), &te2);
    long t = 0; s = 0;
    if (ttb >= 0) { int ne = (int)be32(D + ttb + 4);
        for (int k = 0; k < ne && s < ns; k++) { int cnt = (int)be32(D + ttb + 8 + 8l * k), dl = (int)be32(D + ttb + 12 + 8l * k);
            for (int z = 0; z < cnt && s < ns; z++) { S[s].pts = (int)(t * 1000 / timescale); t += dl; s++; } } }
    for (; s < ns; s++) S[s].pts = s * 40;
    return 1;
}
static int feed(const unsigned char *data, long len) {             // al decodificador; 1 si sale una imagen
    unsigned char *p = (unsigned char *)data; unsigned rest = (unsigned)len; int got = 0, guard = 0;
    while (rest > 0 && guard++ < 10000) {
        unsigned rb = 0;
        unsigned r = h264bsdDecode(dec, p, rest, 0, &rb);
#ifdef VDBG
        { extern int printf(const char *, ...); printf("dec r=%u rb=%u rest=%u\n", r, rb, rest); }
#endif
        if (r == H264BSD_PIC_RDY) {
            unsigned pid, idr, nerr;
            unsigned *px = h264bsdNextOutputPictureBGRA(dec, &pid, &idr, &nerr);
            if (px) {
                unsigned W = h264bsdPicWidth(dec) * 16, H = h264bsdPicHeight(dec) * 16;
                unsigned cf, cl, cw, ct, chh; h264bsdCroppingParams(dec, &cf, &cl, &cw, &ct, &chh);
                if (!cf) { cl = 0; ct = 0; cw = W; chh = H; }
                if ((int)cw != vw || (int)chh != vh || !frame_buf) { free(frame_buf); vw = (int)cw; vh = (int)chh; frame_buf = malloc((size_t)vw * vh * 4); }
                if (frame_buf) for (int y = 0; y < vh; y++) { const unsigned *src = px + (long)(y + ct) * W + cl; unsigned *dst = frame_buf + (long)y * vw;
                    for (int x = 0; x < vw; x++) dst[x] = src[x] & 0xFFFFFF; }
                got = 1;
            }
        } else if (r == H264BSD_ERROR || r == H264BSD_PARAM_SET_ERROR || r == H264BSD_MEMALLOC_ERROR) {
            if (rb == 0) break;
        }
        if (r == H264BSD_HDRS_RDY && rb == 0) continue;           // cabeceras listas: otra vez con lo mismo
        if (rb == 0 || rb > rest) break;
        p += rb; rest -= rb;
    }
    return got;
}
static int feed_sample(int i) {
    if (i < 0 || i >= ns || S[i].off + S[i].size > DN) return 0;
    long need = S[i].size * 2 + 64;
    if (need > annexcap) { free(annexb); annexb = malloc((size_t)need); annexcap = annexb ? need : 0; if (!annexb) return 0; }
    long o = 0; const unsigned char *p = D + S[i].off, *e = p + S[i].size;
    while (p + nlen <= e) {
        unsigned l = 0; for (int k = 0; k < nlen; k++) l = l << 8 | p[k];
        p += nlen; if (p + l > e) break;
        annexb[o++] = 0; annexb[o++] = 0; annexb[o++] = 0; annexb[o++] = 1;
        memcpy(annexb + o, p, l); o += l; p += l;
    }
    return feed(annexb, o);
}
void bv_close(void) {
    if (dec) { h264bsdShutdown(dec); h264bsdFree(dec); dec = 0; }
    free(S); S = 0; ns = 0; free(frame_buf); frame_buf = 0; vw = vh = 0; D = 0; DN = 0;
}
int bv_open(const unsigned char *d, long n, int *w, int *h, int *nframes, int *dms) {
    bv_close(); err[0] = 0;
    D = d; DN = n;
    long me, mb = body_of(find(0, n, "moov"), &me);
    if (mb < 0) { strcpy(err, find(0, n, "moof") >= 0 ? "Vídeo por fragmentos (streaming): aún no se puede." : "No es un MP4 válido (no tiene moov)."); return -1; }
    int ok = 0;
    for (long at = mb; at < me; ) {
        long sz, b; char t[5]; if (!box(at, me, &sz, &b, t)) break;
        if (!memcmp(t, "trak", 4)) { int r = parse_trak(b, at + sz); if (r < 0) return -1; if (r > 0) { ok = 1; break; } }
        at += sz;
    }
    if (!ok || !ns) { if (!err[0]) strcpy(err, "El MP4 no tiene pista de vídeo."); return -1; }
    dec = h264bsdAlloc(); if (!dec || h264bsdInit(dec, 1)) { strcpy(err, "Sin memoria para el decodificador."); return -1; }
    unsigned char hdr[600]; long o = 0;
    for (int i = 0; i < nsps; i++) if (o + spsl[i] + 4 < 600) { hdr[o++] = 0; hdr[o++] = 0; hdr[o++] = 0; hdr[o++] = 1; memcpy(hdr + o, sps[i], (size_t)spsl[i]); o += spsl[i]; }
    for (int i = 0; i < npps; i++) if (o + ppsl[i] + 4 < 600) { hdr[o++] = 0; hdr[o++] = 0; hdr[o++] = 0; hdr[o++] = 1; memcpy(hdr + o, pps[i], (size_t)ppsl[i]); o += ppsl[i]; }
    feed(hdr, o);
    next_sample = 0;
    // primer fotograma, para saber el tamaño
    for (int k = 0; k < 8 && !frame_buf && next_sample < ns; k++) feed_sample(next_sample++);
    if (!frame_buf) { if (profile != 66) strcpy(err, "Este vídeo usa un perfil H.264 (Main/High) que Bega aún no decodifica; solo Baseline."); else strcpy(err, "No se pudo decodificar el vídeo."); return -1; }
    *w = vw; *h = vh; *nframes = ns; *dms = dur_ms ? dur_ms : S[ns - 1].pts + 40;
    return 0;
}
// Avanza hasta el fotograma cuyo tiempo es <= t_ms. Devuelve la imagen actual.
const unsigned *bv_at(int t_ms, int *done) {
    while (next_sample < ns && S[next_sample].pts <= t_ms) feed_sample(next_sample++);
    *done = next_sample >= ns;
    return frame_buf;
}
int bv_profile(void) { return profile; }
