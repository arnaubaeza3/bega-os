// Bega OS — vídeo: lector de MP4 propio (normal y por fragmentos) + decodificador H.264 propio
// (avc*.c) + audio AAC propio (aac.c). Creado por Arnau.
//
// Un MP4 son cajas anidadas. En "moov" está la descripción de las pistas (vídeo H.264 con su
// avcC, audio AAC con su esds) y, en los MP4 normales, las tablas de muestras (dónde está cada
// fotograma y cuándo se muestra). En los MP4 por fragmentos (los del streaming) las muestras
// vienen después, en parejas moof (índice) + mdat (datos).
// Los fotogramas se decodifican en orden de decodificación y salen en orden de presentación.
#include <stdlib.h>
#include <string.h>
#include "avc.h"
#include "aac.h"
#include "ext.h"

struct blk { unsigned char *p; long n; int refs; struct blk *next; };      // segmentos añadidos (MSE)
struct samp { const unsigned char *p; int size; long long dts, cts; unsigned char sync, cfg; struct blk *b; };
struct trk {
    int id, type, ts;                                   // type: 1 vídeo, 2 audio
    unsigned char cfg[1024]; int cfglen, nlen;
    struct samp *s; int n, cap;
    long long next_dts; unsigned def_dur, def_size, def_flags;
    long long elst;                                     // desplazamiento de la lista de ediciones (en unidades del track)
};
static struct trk TV, TA;
static struct blk *blocks;
#define VNONE (-(1LL << 62))
// MSE (Media Source Extensions): la página va añadiendo trozos de MP4 por fragmentos, el vídeo y el
// sonido por separado (cada SourceBuffer es un "kind": 1 vídeo, 2 audio).
static int mse, mse_force, mse_eos, mse_wait, need_idr;
static struct blk *cur_blk; static long long cur_off_ms;
static long long vlast = VNONE, alast = VNONE; static int afrom;               // última muestra entregada al decodificador
static double a_t0;                                            // ms del primer sonido que queda en apcm
static long long seek_v = -1, seek_a = -1; static int force_first, dur_set;
static unsigned char *pend[2]; static long pend_n[2], pend_cap[2];   // trozos a medias de cada SourceBuffer
#define NVCFG 8
static struct { unsigned char c[1024]; int len, nlen; } vcfg[NVCFG]; static int nvcfg, cur_vcfg, fed_vcfg = -1;
static struct avcdec *dec;
static unsigned *frame_buf; static int vw, vh, frame_dirty;
static unsigned char *yuv, *ynext; static int yw, yh, nw, nh, have_next; static long long ypts = -1, npts; static int y709, n709, nomore;
static int next_sample, flushed;
static int dur_ms;
static short *apcm; static int afr, acap, arate, adecoded;      // audio decodificado (estéreo)
static char err[110];
const char *bv_error(void) { return err; }
static void seterr(const char *m) { int i = 0; while (m[i] && i < 108) { err[i] = m[i]; i++; } err[i] = 0; }

static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned long long be64(const unsigned char *p) { return (unsigned long long)be32(p) << 32 | be32(p + 4); }
struct buf { const unsigned char *d; long n; };
static int box(struct buf b, long at, long end, long *size, long *body, char t[5]) {
    if (at + 8 > end) return 0;
    unsigned long long sz = be32(b.d + at); long hdr = 8;
    memcpy(t, b.d + at + 4, 4); t[4] = 0;
    if (sz == 1) { if (at + 16 > end) return 0; sz = be64(b.d + at + 8); hdr = 16; }
    else if (sz == 0) sz = (unsigned long long)(end - at);
    if (sz < (unsigned long long)hdr || at + (long)sz > end) return 0;
    *size = (long)sz; *body = at + hdr; return 1;
}
static long find(struct buf b, long at, long end, const char *name, long *bend) {   // cuerpo de la primera caja "name"
    long sz, bd; char t[5];
    while (box(b, at, end, &sz, &bd, t)) { if (!memcmp(t, name, 4)) { *bend = at + sz; return bd; } at += sz; }
    return -1;
}
static void add_sample(struct trk *t, const unsigned char *p, int size, long long dts, long long cts, int sync) {
    if (t->n >= t->cap) { int nc = t->cap ? t->cap * 2 : 1024; void *q = realloc(t->s, sizeof(struct samp) * (size_t)nc); if (!q) return; t->s = q; t->cap = nc; }
    if (cur_off_ms) { long long o = cur_off_ms * t->ts / 1000; dts += o; cts += o; }
    struct samp *s = &t->s[t->n++]; s->p = p; s->size = size; s->dts = dts; s->cts = cts; s->sync = (unsigned char)sync;
    s->b = cur_blk; if (cur_blk) cur_blk->refs++; s->cfg = (unsigned char)(t == &TV ? cur_vcfg : 0);
}
static long long ms(struct trk *t, long long v) { return t->ts ? (v - t->elst) * 1000 / t->ts : v; }
static double msd(struct trk *t, long long v) { return t->ts ? (double)(v - t->elst) * 1000.0 / t->ts : (double)v; }

// ---------------- moov ----------------
static long find_desc(const unsigned char *p, long n, int tag, long *dlen) {
    long i = 0;
    while (i + 2 < n) {
        int tg = p[i++]; long len = 0; int k = 0;
        do { len = len << 7 | (p[i] & 0x7F); } while ((p[i++] & 0x80) && ++k < 4 && i < n);
        if (tg == tag) { *dlen = len; return i; }
        if (tg == 3) { i += 2; int f = p[i++]; if (f & 0x80) i += 2; if (f & 0x40) i += 1 + p[i]; if (f & 0x20) i += 2; continue; }
        if (tg == 4) { i += 13; continue; }
        i += len;
    }
    return -1;
}
static void parse_trak(struct buf b, long tb, long te) {
    long e, me, mb = find(b, tb, te, "mdia", &me); if (mb < 0) return;
    long hb = find(b, mb, me, "hdlr", &e); if (hb < 0) return;
    int type = !memcmp(b.d + hb + 8, "vide", 4) ? 1 : !memcmp(b.d + hb + 8, "soun", 4) ? 2 : 0;
    if (!type || (mse_force && type != mse_force)) return;
    struct trk *t = type == 1 ? &TV : &TA;
    if (t->type && !mse) return;                                    // ya hay una pista de este tipo
    long kb = find(b, tb, te, "tkhd", &e); if (kb >= 0) t->id = (int)be32(b.d + kb + (b.d[kb] == 1 ? 20 : 12));
    long db = find(b, mb, me, "mdhd", &e); if (db < 0) return;
    t->ts = (int)(b.d[db] == 1 ? be32(b.d + db + 20) : be32(b.d + db + 12)); if (t->ts <= 0) t->ts = 1000;
    {   long ee, eb = find(b, tb, te, "edts", &ee);                  // lista de ediciones: el vídeo empieza en media_time
        if (eb >= 0) { long le, lb = find(b, eb, ee, "elst", &le);
            if (lb >= 0 && be32(b.d + lb + 4) >= 1) { int v = b.d[lb]; long long mt = v == 1 ? (long long)be64(b.d + lb + 16) : (int)be32(b.d + lb + 12);
                if (mt == -1 && be32(b.d + lb + 4) >= 2) mt = v == 1 ? (long long)be64(b.d + lb + 16 + 20) : (int)be32(b.d + lb + 12 + 12);
                if (mt > 0 && !mse) t->elst = mt; } } }
    long ie, ib = find(b, mb, me, "minf", &ie); if (ib < 0) return;
    long se, sb = find(b, ib, ie, "stbl", &se); if (sb < 0) return;
    long dse, dsb = find(b, sb, se, "stsd", &dse); if (dsb < 0) return;
    long esz, eb; char et[5]; long e0 = dsb + 8;
    if (!box(b, e0, dse, &esz, &eb, et)) return;
    if (type == 1) {
        if (memcmp(et, "avc1", 4) && memcmp(et, "avc3", 4)) { if (!err[0]) { seterr("El vídeo no es H.264 (es "); int l = (int)strlen(err); memcpy(err + l, et, 4); err[l + 4] = ')'; err[l + 5] = '.'; err[l + 6] = 0; } return; }
        long ce, cb = find(b, eb + 78, e0 + esz, "avcC", &ce); if (cb < 0) return;
        int l = (int)(ce - cb); if (l > (int)sizeof t->cfg) l = sizeof t->cfg;
        memcpy(t->cfg, b.d + cb, (size_t)l); t->cfglen = l; t->nlen = (b.d[cb + 4] & 3) + 1;
        if (mse && (!nvcfg || vcfg[cur_vcfg].len != l || memcmp(vcfg[cur_vcfg].c, t->cfg, (size_t)l))) {   // otra calidad
            cur_vcfg = nvcfg < NVCFG ? nvcfg++ : (cur_vcfg + 1) % NVCFG;
            memcpy(vcfg[cur_vcfg].c, t->cfg, (size_t)l); vcfg[cur_vcfg].len = l; vcfg[cur_vcfg].nlen = t->nlen;
        }
    } else {
        if (memcmp(et, "mp4a", 4)) return;
        int ver = (int)be16(b.d + eb + 8); long inner = eb + 28 + (ver == 1 ? 16 : ver == 2 ? 36 : 0);
        long ee, esb = find(b, inner, e0 + esz, "esds", &ee); if (esb < 0) return;
        long asl, k = find_desc(b.d + esb + 4, ee - esb - 4, 5, &asl); if (k < 0) return;
        if (asl > (long)sizeof t->cfg) asl = sizeof t->cfg;
        memcpy(t->cfg, b.d + esb + 4 + k, (size_t)asl); t->cfglen = (int)asl;
    }
    t->type = type;
    // tablas de muestras (MP4 normal)
    long ze, zb = find(b, sb, se, "stsz", &ze); if (zb < 0) return;
    int fixed = (int)be32(b.d + zb + 4), n = (int)be32(b.d + zb + 8);
    if (n <= 0 || n > 4000000) return;
    long ce2, cob = find(b, sb, se, "stco", &ce2); int co64 = 0;
    if (cob < 0) { cob = find(b, sb, se, "co64", &ce2); co64 = 1; }
    long sce, scb = find(b, sb, se, "stsc", &sce);
    long tte, ttb = find(b, sb, se, "stts", &tte), cte, ctb = find(b, sb, se, "ctts", &cte), sse, ssb = find(b, sb, se, "stss", &sse);
    if (cob < 0 || scb < 0) return;
    int nchunk = (int)be32(b.d + cob + 4), nsc = (int)be32(b.d + scb + 4);
    int s = 0, sti = 0, stleft = 0, stdl = 0, cti = 0, ctleft = 0, ctv = 0, ssi = 0, nss = ssb >= 0 ? (int)be32(b.d + ssb + 4) : 0, ctver = ctb >= 0 ? b.d[ctb] : 0;
    long long dts = 0;
    for (int c = 0; c < nchunk && s < n; c++) {
        int per = 1;
        for (int q = 0; q < nsc; q++) { int fc = (int)be32(b.d + scb + 8 + 12l * q); if (fc - 1 <= c) per = (int)be32(b.d + scb + 12 + 12l * q); else break; }
        long off = co64 ? (long)be64(b.d + cob + 8 + 8l * c) : (long)be32(b.d + cob + 8 + 4l * c);
        for (int q = 0; q < per && s < n; q++, s++) {
            int sz = fixed ? fixed : (int)be32(b.d + zb + 12 + 4l * s);
            if (ttb >= 0 && !stleft && sti < (int)be32(b.d + ttb + 4)) { stleft = (int)be32(b.d + ttb + 8 + 8l * sti); stdl = (int)be32(b.d + ttb + 12 + 8l * sti); sti++; }
            if (ctb >= 0 && !ctleft && cti < (int)be32(b.d + ctb + 4)) { ctleft = (int)be32(b.d + ctb + 8 + 8l * cti); unsigned v = be32(b.d + ctb + 12 + 8l * cti); ctv = ctver ? (int)v : (int)(v & 0x7FFFFFFF); cti++; }
            int sync = 1;
            if (ssb >= 0) { while (ssi < nss && (int)be32(b.d + ssb + 8 + 4l * ssi) < s + 1) ssi++; sync = ssi < nss && (int)be32(b.d + ssb + 8 + 4l * ssi) == s + 1; }
            if (off >= 0 && off + sz <= b.n) add_sample(t, b.d + off, sz, dts, dts + ctv, sync);
            off += sz; dts += stdl ? stdl : 1;
            if (stleft) stleft--;
            if (ctleft) ctleft--;
        }
    }
    t->next_dts = dts;
}
static void parse_moov(struct buf b, long mb, long me) {
    long sz, bd; char t[5];
    for (long at = mb; box(b, at, me, &sz, &bd, t); at += sz) {
        if (!memcmp(t, "trak", 4)) parse_trak(b, bd, at + sz);
        if (!memcmp(t, "mvex", 4)) {                                 // valores por defecto de los fragmentos
            long s2, b2; char t2[5];
            for (long a2 = bd; box(b, a2, at + sz, &s2, &b2, t2); a2 += s2) if (!memcmp(t2, "trex", 4)) {
                int id = (int)be32(b.d + b2 + 4); struct trk *k = mse_force ? (mse_force == 1 ? &TV : &TA) : id == TV.id ? &TV : id == TA.id ? &TA : 0;
                if (k) { k->def_dur = be32(b.d + b2 + 12); k->def_size = be32(b.d + b2 + 16); k->def_flags = be32(b.d + b2 + 20); }
            }
        }
    }
}
// ---------------- moof ----------------
static void parse_moof(struct buf b, long moof_at, long mb, long me) {
    long sz, bd; char t[5];
    for (long at = mb; box(b, at, me, &sz, &bd, t); at += sz) {
        if (memcmp(t, "traf", 4)) continue;
        long tfe, tf = find(b, bd, at + sz, "tfhd", &tfe); if (tf < 0) continue;
        unsigned fl = be32(b.d + tf) & 0xFFFFFF; int id = (int)be32(b.d + tf + 4); long p = tf + 8;
        struct trk *k = mse_force ? (mse_force == 1 ? &TV : &TA) : id == TV.id ? &TV : id == TA.id ? &TA : 0; if (!k || !k->type) continue;
        long long base = moof_at; unsigned dd = k->def_dur, ds = k->def_size, dfl = k->def_flags;
        if (fl & 1) { base = (long long)be64(b.d + p); p += 8; }
        if (fl & 2) p += 4;
        if (fl & 8) { dd = be32(b.d + p); p += 4; }
        if (fl & 0x10) { ds = be32(b.d + p); p += 4; }
        if (fl & 0x20) { dfl = be32(b.d + p); p += 4; }
        long dte, dtb = find(b, bd, at + sz, "tfdt", &dte);
        if (dtb >= 0) k->next_dts = b.d[dtb] == 1 ? (long long)be64(b.d + dtb + 4) : be32(b.d + dtb + 4);
        long s2, b2; char t2[5]; long long dataoff_prev = -1;
        for (long a2 = bd; box(b, a2, at + sz, &s2, &b2, t2); a2 += s2) {
            if (memcmp(t2, "trun", 4)) continue;
            int ver = b.d[b2]; unsigned tf2 = be32(b.d + b2) & 0xFFFFFF; int cnt = (int)be32(b.d + b2 + 4); long q = b2 + 8;
            long long off = dataoff_prev >= 0 ? dataoff_prev : base;
            if (tf2 & 1) { off = base + (int)be32(b.d + q); q += 4; }
            unsigned first = dfl; int hasfirst = 0;
            if (tf2 & 4) { first = be32(b.d + q); q += 4; hasfirst = 1; }
            for (int i = 0; i < cnt && q <= a2 + s2; i++) {
                unsigned du = dd, si = ds, f = dfl; int co = 0;
                if (tf2 & 0x100) { du = be32(b.d + q); q += 4; }
                if (tf2 & 0x200) { si = be32(b.d + q); q += 4; }
                if (tf2 & 0x400) { f = be32(b.d + q); q += 4; } else if (i == 0 && hasfirst) f = first;
                if (tf2 & 0x800) { unsigned v = be32(b.d + q); co = ver ? (int)v : (int)(v & 0x7FFFFFFF); q += 4; }
                int sync = !(f & 0x10000);
                if (off >= 0 && off + (long long)si <= b.n) add_sample(k, b.d + off, (int)si, k->next_dts, k->next_dts + co, sync);
                off += si; k->next_dts += du;
            }
            dataoff_prev = off;
        }
    }
}
static int parse_buffer(struct buf b) {                               // moov y/o moof+mdat
    long sz, bd; char t[5]; int any = 0;
    for (long at = 0; box(b, at, b.n, &sz, &bd, t); at += sz) {
        if (!memcmp(t, "moov", 4)) { parse_moov(b, bd, at + sz); any = 1; }
        else if (!memcmp(t, "moof", 4)) { parse_moof(b, at, bd, at + sz); any = 1; }
    }
    return any;
}

// ---------------- vídeo ----------------
static void send_cfg(const unsigned char *c, int n) {                  // SPS y PPS del avcC
    if (!dec || n < 7) return;
    int p = 6;
    int ns = c[5] & 31;
    unsigned char tmp[1100]; int o = 0;
    for (int i = 0; i < ns && p + 2 <= n; i++) { int l = (int)be16(c + p); if (p + 2 + l > n || o + 4 + l > (int)sizeof tmp) break; tmp[o++] = 0; tmp[o++] = 0; tmp[o++] = 1; memcpy(tmp + o, c + p + 2, (size_t)l); o += l; p += 2 + l; }
    if (p < n) { int np = c[p++];
        for (int i = 0; i < np && p + 2 <= n; i++) { int l = (int)be16(c + p); if (p + 2 + l > n || o + 4 + l > (int)sizeof tmp) break; tmp[o++] = 0; tmp[o++] = 0; tmp[o++] = 1; memcpy(tmp + o, c + p + 2, (size_t)l); o += l; p += 2 + l; } }
    avc_decode(dec, tmp, o, 0, 0);
}
static void start_decoder(void) {
    if (dec) avc_free(dec);
    dec = avc_new(); flushed = 0; ypts = -1; have_next = 0; nomore = 0;
    send_cfg(TV.cfg, TV.cfglen); fed_vcfg = cur_vcfg;
}
static int feed_next(void);
static int take_frame(void) {                                         // la siguiente imagen decodificada -> ynext
    struct avcframe f;
    if (!avc_get(dec, &f)) return 0;
    if (f.w != nw || f.h != nh || !ynext) { free(ynext); nw = f.w; nh = f.h; ynext = malloc((size_t)nw * nh * 3 / 2); if (!ynext) return 0; }
    for (int y = 0; y < nh; y++) memcpy(ynext + (long)y * nw, f.y + (long)y * f.ystride, (size_t)nw);
    for (int y = 0; y < nh / 2; y++) { memcpy(ynext + (long)nw * nh + (long)y * (nw / 2), f.u + (long)y * f.cstride, (size_t)nw / 2); memcpy(ynext + (long)nw * nh * 5 / 4 + (long)y * (nw / 2), f.v + (long)y * f.cstride, (size_t)nw / 2); }
    npts = f.pts; n709 = f.bt709; have_next = 1;
    return 1;
}
static int fetch_next(void) {                                         // decodifica hasta tener la siguiente imagen
    while (!have_next) { if (take_frame()) return 1; int r = feed_next(); if (r < 0) { mse_wait = 1; return 0; } if (!r) { nomore = 1; return 0; } }
    return 1;
}
static void promote(void) {                                           // la siguiente pasa a ser la actual
    unsigned char *t = yuv; yuv = ynext; ynext = t;
    int tw = yw, th = yh; yw = nw; yh = nh; nw = tw; nh = th;
    ypts = npts; y709 = n709; have_next = 0; frame_dirty = 1;
}
static void to_rgb(void) {
    if (!yuv) return;
    if (yw != vw || yh != vh || !frame_buf) { free(frame_buf); vw = yw; vh = yh; frame_buf = malloc((size_t)vw * vh * 4); if (!frame_buf) return; }
    const unsigned char *U = yuv + (long)yw * yh, *V = U + (long)(yw / 2) * (yh / 2);
    int cr = y709 ? 459 : 409, cgu = y709 ? 55 : 100, cgv = y709 ? 136 : 208, cb = y709 ? 541 : 516;
    for (int y = 0; y < yh; y++) {
        const unsigned char *Y = yuv + (long)y * yw, *u = U + (long)(y / 2) * (yw / 2), *v = V + (long)(y / 2) * (yw / 2);
        unsigned *o = frame_buf + (long)y * vw;
        for (int x = 0; x < yw; x++) {
            int c = 298 * (Y[x] - 16) + 128, d = u[x >> 1] - 128, e = v[x >> 1] - 128;
            int r = (c + cr * e) >> 8, g = (c - cgu * d - cgv * e) >> 8, b = (c + cb * d) >> 8;
            r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
            o[x] = (unsigned)r << 16 | (unsigned)g << 8 | (unsigned)b;
        }
    }
    frame_dirty = 0;
}
static int feed_next(void) {
    if (next_sample >= TV.n) {
        if (mse && !mse_eos) return -1;                               // esperando más datos de la página
        if (!flushed) { avc_flush(dec); flushed = 1; return 1; } return 0; }
    struct samp *s = &TV.s[next_sample++];
    int nlen = TV.nlen;
    if (mse) {
        vlast = s->dts;
        if (need_idr) { if (!s->sync) return 1; need_idr = 0; }
        if (s->cfg != fed_vcfg && s->cfg < nvcfg) { send_cfg(vcfg[s->cfg].c, vcfg[s->cfg].len); fed_vcfg = s->cfg; }
        if (s->cfg < nvcfg) nlen = vcfg[s->cfg].nlen;
    }
    avc_decode(dec, s->p, s->size, nlen, ms(&TV, s->cts));
    return 1;
}
static void resolve_seek_v(void);
// Imagen del instante t (en ms). Avanza decodificando lo necesario (sin convertir las que se saltan).
static const unsigned *at_n(int t_ms, int *done, int maxn);
const unsigned *bv_at(int t_ms, int *done) { return at_n(t_ms, done, 600); }
// Como bv_at, pero decodifica como mucho maxn imágenes (para hacerlo a trozos desde otro hilo).
// Devuelve 1 en *more si aún va por detrás de t.
int bv_pts(void) { return (int)ypts; }
const unsigned *bv_frame(void) { if (frame_dirty) to_rgb(); return frame_buf; }
int bv_frame_ready(void) { return frame_buf && !frame_dirty; }
const unsigned *bv_at_n(int t_ms, int *done, int maxn, int *more) {
    const unsigned *r = at_n(t_ms, done, maxn);
    *more = dec && !mse_wait && !nomore && (!have_next || npts <= t_ms) && seek_v < 0 && ypts < t_ms - 40;
    return r;
}

static const unsigned *at_n(int t_ms, int *done, int maxn) {
    *done = 0; mse_wait = 0;
    if (mse && seek_v >= 0) resolve_seek_v();
    if (mse && seek_v >= 0) { mse_wait = 1; return frame_buf; }
    if (!dec) { *done = !mse; return frame_buf; }
    int guard = 0;
    for (; guard < maxn; guard++) {
        if (!fetch_next()) break;
        if (npts > t_ms && yuv && !force_first) break;
        promote(); force_first = 0;
    }
    if (frame_dirty && (guard < maxn || maxn >= 600 || ypts >= t_ms - 60)) to_rgb();   // si aún va por detrás, no se convierte
    *done = nomore && !have_next;
    return frame_buf;
}
// ---------------- audio ----------------
static void decode_audio(int upto) {
    if (!TA.type || TA.cfglen <= 0) return;
    if (!adecoded) { if (baac_config(TA.cfg, TA.cfglen)) { TA.type = 0; return; } arate = baac_rate(); adecoded = 0; }
    for (; adecoded < upto && adecoded < TA.n; adecoded++) {
        if (afr + 1024 > acap) { int nc = acap ? acap * 2 : 1024 * 64; void *q = realloc(apcm, (size_t)nc * 4); if (!q) return; apcm = q; acap = nc; }
        short tmp[2048]; int r = baac_decode(TA.s[adecoded].p, TA.s[adecoded].size, tmp);
        if (r <= 0) continue;
        int ch = baac_channels();
        for (int i = 0; i < r; i++) { apcm[(long)(afr + i) * 2] = tmp[i * ch]; apcm[(long)(afr + i) * 2 + 1] = tmp[i * ch + ch - 1]; }
        afr += r;
    }
}
int bv_audio(const short **pcm, int *frames, int *rate) {
    decode_audio(TA.n);
    if (!apcm || !afr) return 0;
    *pcm = apcm; *frames = afr; *rate = arate; return 1;
}

// ---------------- abrir / cerrar ----------------
static void reset_all(void) {
    if (dec) { avc_free(dec); dec = 0; }
    free(TV.s); free(TA.s); memset(&TV, 0, sizeof TV); memset(&TA, 0, sizeof TA);
    while (blocks) { struct blk *n = blocks->next; free(blocks->p); free(blocks); blocks = n; }
    free(frame_buf); frame_buf = 0; vw = vh = 0; free(yuv); yuv = 0; free(ynext); ynext = 0; yw = yh = nw = nh = 0; ypts = -1; have_next = 0; nomore = 0;
    free(apcm); apcm = 0; afr = acap = 0; adecoded = 0; arate = 0;
    next_sample = 0; flushed = 0; dur_ms = 0; frame_dirty = 0;
    mse = mse_force = mse_eos = mse_wait = need_idr = 0; cur_blk = 0; cur_off_ms = 0;
    vlast = alast = VNONE; afrom = 0; a_t0 = 0; nvcfg = 0; cur_vcfg = 0; fed_vcfg = -1; seek_v = seek_a = -1; force_first = 0;
    pend_n[0] = pend_n[1] = 0; dur_set = 0;
}
void bv_close(void) { reset_all(); }
static int finish_open(int *w, int *h, int *nframes, int *dms) {
    if (!TV.type) { if (!err[0]) seterr(TA.type ? "El MP4 solo tiene sonido." : "El MP4 no tiene pista de vídeo."); return -1; }
    if (!TV.n) { seterr("El vídeo no tiene fotogramas."); return -1; }
    start_decoder(); if (!dec) { seterr("Sin memoria para el decodificador."); return -1; }
    long long last = 0; for (int i = 0; i < TV.n; i++) { long long c = ms(&TV, TV.s[i].cts); if (c > last) last = c; }
    dur_ms = (int)last + 40;
    // primera imagen, para saber el tamaño
    if (fetch_next()) promote();
    if (!yuv) { const char *e = avc_error(dec); seterr(e && e[0] ? e : "No se pudo decodificar el vídeo."); return -1; }
    to_rgb();
    *w = yw; *h = yh; *nframes = TV.n; *dms = dur_ms;
    return 0;
}
int bv_open(const unsigned char *d, long n, int *w, int *h, int *nframes, int *dms) {
    reset_all(); err[0] = 0;
    struct buf b = { d, n };
    if (!parse_buffer(b)) { seterr("No es un MP4 válido."); return -1; }
    return finish_open(w, h, nframes, dms);
}
int bv_duration(void) { return dur_ms; }

// ---------------- MSE ----------------
// Cada appendBuffer trae un trozo cualquiera del MP4: se guardan las cajas enteras y lo que
// queda a medias espera al siguiente trozo. moof + mdat van juntos en un bloque (las muestras
// apuntan dentro); el moov de inicio solo aporta la configuración de la pista.
static void blk_unref(struct blk *b) {
    if (!b || --b->refs > 0) return;
    for (struct blk **p = &blocks; *p; p = &(*p)->next) if (*p == b) { *p = b->next; break; }
    free(b->p); free(b);
}
static long long first_after(struct trk *t, long long d) {          // índice de la primera muestra con dts > d
    int lo = 0, hi = t->n;
    while (lo < hi) { int m = (lo + hi) / 2; if (t->s[m].dts > d) hi = m; else lo = m + 1; }
    return lo;
}
static void fix_positions(void) {
    next_sample = (int)first_after(&TV, vlast);
    afrom = (int)first_after(&TA, alast);
}
static int cmp_samp(const void *a, const void *b) { long long x = ((const struct samp *)a)->dts, y = ((const struct samp *)b)->dts; return x < y ? -1 : x > y; }
// Las muestras nuevas (desde old) pueden ir antes de las que había o pisarlas (otra calidad del
// mismo tramo): las viejas de ese tramo se quitan, y también las que dependían de ellas.
static void merge(struct trk *t, int old) {
    int nn = t->n - old; if (nn <= 0) return;
    qsort(t->s + old, (size_t)nn, sizeof(struct samp), cmp_samp);
    long long lo = t->s[old].dts, hi = t->s[t->n - 1].dts;
    if (!old || t->s[old - 1].dts < lo) return;                      // lo normal: van detrás
    struct samp *o = malloc(sizeof(struct samp) * (size_t)t->cap); if (!o) return;
    int k = 0, drop = 0;
    for (int i = 0; i < old; i++) {
        struct samp *x = &t->s[i];
        if (x->dts >= lo && x->dts <= hi) { blk_unref(x->b); drop = 1; continue; }
        if (x->dts > hi && drop && !x->sync) { blk_unref(x->b); continue; }
        if (x->dts > hi) drop = 0;
        o[k++] = *x;
    }
    // mezcla ordenada de las viejas que quedan (o[0..k)) con las nuevas
    struct samp *r = malloc(sizeof(struct samp) * (size_t)t->cap); if (!r) { free(o); return; }
    int i = 0, j = old, m = 0;
    while (i < k || j < t->n) r[m++] = (j >= t->n || (i < k && o[i].dts < t->s[j].dts)) ? o[i++] : t->s[j++];
    free(o); free(t->s); t->s = r; t->n = m;
    if (t == &TV && vlast >= lo && vlast <= hi) need_idr = 1;       // el decodificador iba por el tramo cambiado
}
static int mse_parse(int kind, unsigned char *d, long n) {
    struct blk *b = malloc(sizeof *b); if (!b) { free(d); return -1; }
    b->p = d; b->n = n; b->refs = 1; b->next = blocks; blocks = b;   // ref provisional mientras se lee
    struct trk *t = kind == 1 ? &TV : &TA; int old = t->n;
    mse_force = kind; cur_blk = b;
    struct buf bb = { d, n }; parse_buffer(bb);
    mse_force = 0; cur_blk = 0;
    merge(t, old); fix_positions();
    blk_unref(b);
    return 0;
}
void bv_mse_open(void) { reset_all(); err[0] = 0; mse = 1; }
int bv_mse_active(void) { return mse; }
void bv_mse_offset(int kind, double sec) { (void)kind; cur_off_ms = (long long)(sec * 1000); }
int bv_mse_append(int kind, const unsigned char *data, long n) {
    if (!mse || kind < 1 || kind > 2) return -1;
    int q = kind - 1;
    if (pend_n[q] + n > pend_cap[q]) { long nc = (pend_n[q] + n) * 2 + 65536; void *p = realloc(pend[q], (size_t)nc); if (!p) return -1; pend[q] = p; pend_cap[q] = nc; }
    memcpy(pend[q] + pend_n[q], data, (size_t)n); pend_n[q] += n;
    struct buf b = { pend[q], pend_n[q] };
    long at = 0, sz, bd; char ty[5]; int any = 0;
    while (at < b.n) {
        if (at + 8 > b.n) break;
        unsigned long long s32 = be32(b.d + at);
        if (s32 == 1 && at + 16 > b.n) break;
        if (!box(b, at, b.n, &sz, &bd, ty)) {
            unsigned long long want = s32 == 1 ? be64(b.d + at + 8) : s32;
            if (want < 8 || want > (1ull << 31)) { pend_n[q] = 0; seterr("Trozo de MP4 no válido."); return -1; }
            break;                                                    // caja a medias: esperar
        }
        long take = sz;
        if (!memcmp(ty, "moof", 4)) {                                 // el mdat que la sigue tiene que estar entero
            long s2, b2; char t2[5]; long at2 = at + sz; int ok = 0;
            while (box(b, at2, b.n, &s2, &b2, t2)) { at2 += s2; if (!memcmp(t2, "mdat", 4)) { ok = 1; break; } }
            if (!ok) break;
            take = at2 - at;
        }
        if (!memcmp(ty, "moov", 4) || !memcmp(ty, "moof", 4)) {
            unsigned char *c = malloc((size_t)take); if (!c) return -1;
            memcpy(c, b.d + at, (size_t)take);
            mse_parse(kind, c, take); any = 1;
        }
        at += take;
    }
    if (at) { memmove(pend[q], pend[q] + at, (size_t)(pend_n[q] - at)); pend_n[q] -= at; }
    if (kind == 1 && TV.type && !dec) start_decoder();
    (void)any; return 0;
}
static void drop_range(struct trk *t, long long s_ms, long long e_ms) {
    int k = 0, drop = 0;
    for (int i = 0; i < t->n; i++) {
        struct samp *x = &t->s[i]; long long c = ms(t, x->dts);
        if (c >= s_ms && c < e_ms) { blk_unref(x->b); drop = 1; continue; }
        if (c >= e_ms && drop && !x->sync) { blk_unref(x->b); continue; }
        if (c >= e_ms) drop = 0;
        t->s[k++] = *x;
    }
    t->n = k;
}
void bv_mse_remove(int kind, double s, double e) {
    if (!mse) return;
    drop_range(kind == 1 ? &TV : &TA, (long long)(s * 1000), e > 1e12 ? (1LL << 60) : (long long)(e * 1000));
    fix_positions();
}
void bv_mse_abort(int kind) { if (kind >= 1 && kind <= 2) pend_n[kind - 1] = 0; }
// Tramos que hay (en ms): [inicio, fin] por parejas. Un hueco de más de 250 ms corta el tramo.
int bv_mse_buffered(int kind, int *out, int max) {
    struct trk *t = kind == 1 ? &TV : &TA; int n = 0;
    if (!t->n || !t->ts) return 0;
    long long rs = 0, re = 0, pd = 0;
    for (int i = 0; i < t->n; i++) {
        long long d = ms(t, t->s[i].dts), c = ms(t, t->s[i].cts);
        long long du = i + 1 < t->n ? ms(t, t->s[i + 1].dts) - d : pd;
        if (du > 250 || du < 0) du = pd; if (du <= 0) du = kind == 1 ? 33 : 23;
        if (i == 0) { rs = c; re = c + du; }
        else if (d - ms(t, t->s[i - 1].dts) > 250) { if (n < max) { out[2 * n] = (int)rs; out[2 * n + 1] = (int)re; n++; } rs = c; re = c + du; }
        else { if (c < rs) rs = c; if (c + du > re) re = c + du; }
        pd = du;
    }
    if (n < max) { out[2 * n] = (int)rs; out[2 * n + 1] = (int)re; n++; }
    return n;
}
void bv_mse_eos(int on) { mse_eos = on; if (on && TV.n) { long long l = 0; for (int i = 0; i < TV.n; i++) { long long c = ms(&TV, TV.s[i].cts); if (c > l) l = c; } if (!dur_set) dur_ms = (int)l + 40; } }
void bv_mse_set_duration(double sec) { dur_ms = sec > 2e9 ? 2000000000 : (int)(sec * 1000); dur_set = 1; }
int bv_mse_eos_on(void) { return mse_eos; }
int bv_mse_waiting(void) { return mse_wait || seek_v >= 0; }
int bv_mse_size(int *w, int *h) { *w = yw; *h = yh; return yuv != 0; }
static void resolve_seek_v(void) {
    if (!TV.n) return;
    long long t = seek_v; int pick = -1;
    for (int i = 0; i < TV.n; i++) if (TV.s[i].sync) { if (ms(&TV, TV.s[i].cts) <= t + 1) pick = i; else { if (pick < 0 && ms(&TV, TV.s[i].cts) - t < 600) pick = i; break; } }
    if (pick < 0) return;                                            // aún no hay datos de ese instante
    // y que el tramo llegue hasta t
    int last = TV.n - 1; if (ms(&TV, TV.s[last].dts) < t && !mse_eos) return;
    start_decoder(); next_sample = pick; vlast = TV.s[pick].dts - 1; need_idr = 0; force_first = 1;
    seek_v = -1;
}
// ---- sonido en MSE: se decodifica a medida que llega ----
static int resolve_seek_a(void) {
    if (!TA.n) return 0;
    long long t = seek_a; int pick = -1;
    for (int i = 0; i < TA.n; i++) { if (ms(&TA, TA.s[i].cts) <= t + 1) pick = i; else { if (pick < 0 && ms(&TA, TA.s[i].cts) - t < 600) pick = i; break; } }
    if (pick < 0) return 0;
    afr = 0; adecoded = 0; alast = TA.s[pick].dts - 1; afrom = pick; a_t0 = msd(&TA, TA.s[pick].cts);
    seek_a = -1; return 1;
}
void bv_mse_seek(double sec) {
    long long t = (long long)(sec * 1000); if (t < 0) t = 0;
    seek_v = TV.type ? t : -1; seek_a = TA.type ? t : -1;
    afr = 0; adecoded = 0;                                           // el sonido se vuelve a decodificar desde ahí
    resolve_seek_v(); resolve_seek_a();
}
// Devuelve el sonido decodificado hasta ahora (estéreo) y el ms de su primera muestra.
int bv_mse_audio(const short **pcm, int *frames, int *rate, double *t0) {
    if (!TA.type || TA.cfglen <= 0) return 0;
    if (seek_a >= 0 && !resolve_seek_a()) return 0;
    if (!arate) { if (baac_config(TA.cfg, TA.cfglen)) { TA.type = 0; return 0; } arate = baac_rate(); }
    if (afr == 0 && !adecoded) { baac_config(TA.cfg, TA.cfglen); if (afrom < TA.n) a_t0 = msd(&TA, TA.s[afrom].cts); adecoded = 1; }
    for (int guard = 0; afrom < TA.n && guard < 400; guard++) {
        struct samp *s = &TA.s[afrom];
        // hueco en el sonido: se rellena con silencio para no perder la sincronía
        if (afr > 0) { double expect = a_t0 + (double)afr * 1000.0 / arate, at = msd(&TA, s->cts);
            if (at - expect > 60) { int gap = (int)((at - expect) * arate / 1000); if (gap > arate * 3) gap = arate * 3;
                if (afr + gap > acap) { int nc = (afr + gap) * 2; void *q = realloc(apcm, (size_t)nc * 4); if (!q) return 0; apcm = q; acap = nc; }
                memset(apcm + (long)afr * 2, 0, (size_t)gap * 4); afr += gap; } }
        if (afr + 2048 > acap) { int nc = acap ? acap * 2 : 1024 * 256; void *q = realloc(apcm, (size_t)nc * 4); if (!q) return 0; apcm = q; acap = nc; }
        short tmp[4096]; int r = baac_decode(s->p, s->size, tmp);
        alast = s->dts; afrom++;
        if (r <= 0) continue;
        if (afr == 0) a_t0 = msd(&TA, s->cts);
        int ch = baac_channels();
        for (int i = 0; i < r; i++) { apcm[(long)(afr + i) * 2] = tmp[i * ch]; apcm[(long)(afr + i) * 2 + 1] = tmp[i * ch + ch - 1]; }
        afr += r;
    }
    if (!afr) return 0;
    *pcm = apcm; *frames = afr; *rate = arate; *t0 = a_t0; return 1;
}
// Quita del principio el sonido ya reproducido (para no llenar la memoria en vídeos largos).
void bv_mse_audio_trim(int frames) {
    if (frames <= 0 || frames > afr) return;
    memmove(apcm, apcm + (long)frames * 2, (size_t)(afr - frames) * 4); afr -= frames;
    a_t0 += (double)frames * 1000.0 / arate;
}
int bv_mse_has(int kind) { return kind == 1 ? TV.type != 0 : TA.type != 0; }
