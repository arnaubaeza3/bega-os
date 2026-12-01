// Bega OS — biblioteca gráfica de la interfaz. Creado por Arnau.
//
// Solo enteros (los programas aún no usan FPU). Técnicas:
//  - Recorte (clip) en TODAS las primitivas: redibujar una zona pequeña
//    cuesta poco, aunque la escena entera tenga muchos elementos.
//  - Esquinas redondeadas con antialiasing: la cobertura de cada píxel de
//    esquina se calcula una vez por radio (4x4 submuestras) y se guarda.
//  - Desenfoque por "caja" separable con sumas acumuladas: coste fijo por
//    píxel, da igual el radio. 3 pasadas ≈ desenfoque gaussiano.
#include "ui.h"

// Las fuentes (Inter con antialiasing) están en fonts.c, generadas con tools/ttf2aa.py

void s_init(Surf *s, u32 *px, int w, int h, int stride) {
    s->px = px; s->w = w; s->h = h; s->stride = stride;
    s_noclip(s);
}
void s_noclip(Surf *s) { s->cx0 = 0; s->cy0 = 0; s->cx1 = s->w; s->cy1 = s->h; }
void s_clip(Surf *s, int x0, int y0, int x1, int y1) {
    s->cx0 = x0 < 0 ? 0 : x0; s->cy0 = y0 < 0 ? 0 : y0;
    s->cx1 = x1 > s->w ? s->w : x1; s->cy1 = y1 > s->h ? s->h : y1;
}

static inline u32 *P(Surf *s, int x, int y) { return s->px + (long)y * s->stride + x; }

// Mezcla a->b con t (0..255). (x*257+256)>>16 ≈ x/255 sin dividir.
u32 mix(u32 a, u32 b, int t) {
    u32 it = 255 - t;
    u32 rb = ((a & 0xFF00FF) * it + (b & 0xFF00FF) * t + 0x800080) >> 8 & 0xFF00FF;
    u32 g  = ((a & 0x00FF00) * it + (b & 0x00FF00) * t + 0x008000) >> 8 & 0x00FF00;
    return rb | g;
}

#define CLIPR(s, x, y, w, h, X0, Y0, X1, Y1) \
    int X0 = x < s->cx0 ? s->cx0 : x, Y0 = y < s->cy0 ? s->cy0 : y; \
    int X1 = x + w > s->cx1 ? s->cx1 : x + w, Y1 = y + h > s->cy1 ? s->cy1 : y + h; \
    if (X0 >= X1 || Y0 >= Y1) return

// Copiar y rellenar de 2 en 2 píxeles (64 bits) y 8 por vuelta: la memoria de
// vídeo recibe escrituras grandes y seguidas, mucho más rápidas que de 4 en 4 bytes.
static void copy_px(u32 *d, const u32 *s, int n) {
    if (n > 0 && ((unsigned long)d & 4)) { *d++ = *s++; n--; }
    if (((unsigned long)s & 4) == 0) {
        u64 *d8 = (u64 *)d; const u64 *s8 = (const u64 *)s;
        while (n >= 8) { u64 a = s8[0], b = s8[1], c = s8[2], e = s8[3]; d8[0] = a; d8[1] = b; d8[2] = c; d8[3] = e; d8 += 4; s8 += 4; n -= 8; }
        while (n >= 2) { *d8++ = *s8++; n -= 2; }
        d = (u32 *)d8; s = (const u32 *)s8;
    }
    while (n-- > 0) *d++ = *s++;
}
static void fill_px(u32 *d, u32 c, int n) {
    if (n > 0 && ((unsigned long)d & 4)) { *d++ = c; n--; }
    u64 cc = (u64)c << 32 | c, *d8 = (u64 *)d;
    while (n >= 8) { d8[0] = cc; d8[1] = cc; d8[2] = cc; d8[3] = cc; d8 += 4; n -= 8; }
    while (n >= 2) { *d8++ = cc; n -= 2; }
    d = (u32 *)d8;
    if (n) *d = c;
}
void fill(Surf *s, int x, int y, int w, int h, u32 c) {
    CLIPR(s, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) fill_px(P(s, x0, yy), c, x1 - x0);
}

void blend(Surf *s, int x, int y, int w, int h, u32 c, int a) {
    if (a >= 255) { fill(s, x, y, w, h, c); return; }
    if (a <= 0) return;
    CLIPR(s, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) { u32 *p = P(s, x0, yy); for (int xx = x0; xx < x1; xx++, p++) *p = mix(*p, c, a); }
}

// ---------- Esquinas redondeadas con antialiasing ----------
static u8 cov_pool[60000];
static int cov_used;
static u8 *cov[80];
static const u8 *coverage(int r) {
    if (r >= 80) r = 79;
    if (cov[r]) return cov[r];
    if (cov_used + r * r > (int)sizeof cov_pool) return 0;
    u8 *t = cov_pool + cov_used; cov_used += r * r;
    // centro del círculo en (r, r); píxel (i,j) de la esquina superior izquierda
    int R2 = r * r * 64;                              // en unidades de 1/8 de píxel
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int dx = (i * 8 + sx * 2 + 1) - r * 8, dy = (j * 8 + sy * 2 + 1) - r * 8;
                    if (dx * dx + dy * dy <= R2) in++;
                }
            t[j * r + i] = (u8)(in * 255 / 16);
        }
    return cov[r] = t;
}

static inline void plot(Surf *s, int x, int y, u32 c, int a) {
    if (x < s->cx0 || y < s->cy0 || x >= s->cx1 || y >= s->cy1 || a <= 0) return;
    u32 *p = P(s, x, y); *p = a >= 255 ? c : mix(*p, c, a);
}

void rrect(Surf *s, int x, int y, int w, int h, int r, u32 c, int a) {
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r <= 0) { blend(s, x, y, w, h, c, a); return; }
    const u8 *t = coverage(r);
    blend(s, x + r, y, w - 2 * r, r, c, a);               // franja superior
    blend(s, x, y + r, w, h - 2 * r, c, a);               // centro
    blend(s, x + r, y + h - r, w - 2 * r, r, c, a);       // franja inferior
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int k = t ? t[j * r + i] * a / 255 : a;
            plot(s, x + i, y + j, c, k);
            plot(s, x + w - 1 - i, y + j, c, k);
            plot(s, x + i, y + h - 1 - j, c, k);
            plot(s, x + w - 1 - i, y + h - 1 - j, c, k);
        }
}

// Borde de 1 px (para el "filo" del cristal)
void rrect_line(Surf *s, int x, int y, int w, int h, int r, u32 c, int a) {
    blend(s, x + r, y, w - 2 * r, 1, c, a);
    blend(s, x + r, y + h - 1, w - 2 * r, 1, c, a);
    blend(s, x, y + r, 1, h - 2 * r, c, a);
    blend(s, x + w - 1, y + r, 1, h - 2 * r, c, a);
    const u8 *t = coverage(r), *ti = r > 1 ? coverage(r - 1) : 0;
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int o = t ? t[j * r + i] : 255;
            int in = (ti && i >= 1 && j >= 1) ? ti[(j - 1) * (r - 1) + (i - 1)] : 0;
            int k = (o - in) * a / 255;
            if (k <= 0) continue;
            plot(s, x + i, y + j, c, k); plot(s, x + w - 1 - i, y + j, c, k);
            plot(s, x + i, y + h - 1 - j, c, k); plot(s, x + w - 1 - i, y + h - 1 - j, c, k);
        }
}

// Sombra suave: capas que se van ensanchando con muy poca opacidad
// Sombra suave con forma de rectángulo redondeado. Solo se pinta el ANILLO de
// fuera: lo de dentro lo tapa la ventana. Antes se apilaban ~13 rectángulos
// semitransparentes del tamaño de la ventana (millones de mezclas por fotograma);
// ahora cada píxel del borde se calcula una vez, según su distancia a la forma.
static int isq(int v) { if (v <= 0) return 0; int r = v < 64 ? 4 : v < 1024 ? 16 : 64; for (int i = 0; i < 6; i++) r = (r + v / r) / 2; while (r * r > v) r--; while ((r + 1) * (r + 1) <= v) r++; return r; }
void shadow(Surf *s, int x, int y, int w, int h, int r, int size, int a) {
    if (size <= 0 || a <= 0) return;
    if (size > 96) size = 96;
    int oy = size / 3, sy = y + oy;                       // la sombra cae un poco hacia abajo
    int X0 = x - size, Y0 = sy - size, X1 = x + w + size, Y1 = sy + h + size;
    if (X0 < s->cx0) X0 = s->cx0;
    if (Y0 < s->cy0) Y0 = s->cy0;
    if (X1 > s->cx1) X1 = s->cx1;
    if (Y1 > s->cy1) Y1 = s->cy1;
    if (X0 >= X1 || Y0 >= Y1) return;
    int lut[97];
    for (int d = 0; d <= size; d++) { int q = size - d; lut[d] = a * q * q / (size * size) * 7 / 10; }
    for (int yy = Y0; yy < Y1; yy++) {
        int py = yy - sy;
        int dy = py < r ? r - py : py >= h - r ? py - (h - r - 1) : 0;
        int covered = yy >= y + r && yy < y + h - r;          // filas donde la ventana tapa todo su ancho
        u32 *row = P(s, 0, yy);
        for (int xx = X0; xx < X1; xx++) {
            if (covered && xx >= x && xx < x + w) { xx = x + w - 1; continue; }
            int px = xx - x;
            int dx = px < r ? r - px : px >= w - r ? px - (w - r - 1) : 0;
            int d = (dx && dy) ? isq(dx * dx + dy * dy) - r : (dx > dy ? dx : dy) - r;
            if (d >= size) continue;
            int al = lut[d < 0 ? 0 : d];
            if (al <= 0) continue;
            u32 c = row[xx], k = (u32)(256 - al);
            row[xx] = ((c & 0xFF00FF) * k >> 8 & 0xFF00FF) | ((c & 0x00FF00) * k >> 8 & 0x00FF00);
        }
    }
}

void vgrad(Surf *s, int x, int y, int w, int h, u32 c0, u32 c1) {
    CLIPR(s, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        u32 c = mix(c0, c1, (yy - y) * 255 / (h > 1 ? h - 1 : 1));
        u32 *p = P(s, x0, yy);
        for (int xx = x0; xx < x1; xx++) *p++ = c;
    }
}

void hgrad_rr(Surf *s, int x, int y, int w, int h, int r, u32 c0, u32 c1) {
    // franjas verticales de 2 px con el color del degradado, recortadas a la forma
    for (int xx = 0; xx < w; xx += 2) {
        u32 c = mix(c0, c1, xx * 255 / (w > 1 ? w : 1));
        int ox0 = s->cx0, ox1 = s->cx1;
        if (s->cx0 < x + xx) s->cx0 = x + xx;
        if (s->cx1 > x + xx + 2) s->cx1 = x + xx + 2;
        if (s->cx0 < s->cx1) rrect(s, x, y, w, h, r, c, 255);
        s->cx0 = ox0; s->cx1 = ox1;
    }
}

void blit(Surf *d, int dx, int dy, const Surf *src, int sx, int sy, int w, int h) {
    CLIPR(d, dx, dy, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) {
        const u32 *sp = src->px + (long)(sy + yy - dy) * src->stride + (sx + x0 - dx);
        copy_px(P(d, x0, yy), sp, x1 - x0);
    }
}

// Copiar con forma de rectángulo redondeado (para el efecto cristal)
void blit_rr(Surf *d, int dx, int dy, const Surf *src, int sx, int sy, int w, int h, int r) {
    const u8 *t = coverage(r);
    int ya = d->cy0 - dy, yb = d->cy1 - dy, xa = d->cx0 - dx, xb = d->cx1 - dx;      // recorte, en coordenadas del rectángulo
    if (ya < 0) ya = 0; if (yb > h) yb = h; if (xa < 0) xa = 0; if (xb > w) xb = w;
    if (ya >= yb || xa >= xb) return;
    for (int yy = ya; yy < yb; yy++) {
        const u32 *sp = src->px + (long)(sy + yy) * src->stride + sx;
        u32 *row = P(d, dx, dy + yy);
        int cj = yy < r ? r - 1 - yy : yy >= h - r ? yy - (h - r) : -1;
        if (cj < 0 || !t) { copy_px(row + xa, sp + xa, xb - xa); continue; }   // fila sin esquinas: copia directa
        int m0 = r > xa ? r : xa, m1 = w - r < xb ? w - r : xb;                    // tramo central de la fila
        for (int xx = xa; xx < (m0 < xb ? m0 : xb); xx++) { int a = t[(r - 1 - cj) * r + xx]; row[xx] = a >= 255 ? sp[xx] : mix(row[xx], sp[xx], a); }
        if (m1 > m0) copy_px(row + m0, sp + m0, m1 - m0);
        for (int xx = (m1 > xa ? m1 : xa); xx < xb; xx++) { int ci = xx - (w - r); int a = t[(r - 1 - cj) * r + (r - 1 - ci)]; row[xx] = a >= 255 ? sp[xx] : mix(row[xx], sp[xx], a); }
    }
}

// Desenfoque de caja separable (coste fijo por píxel)
static void blur_line(u32 *p, int n, int step, int r, u32 *tmp) {
    for (int i = 0; i < n; i++) tmp[i] = p[(long)i * step];
    u32 sr = 0, sg = 0, sb = 0;
    int win = 2 * r + 1;
    for (int i = -r; i <= r; i++) {
        u32 c = tmp[i < 0 ? 0 : i >= n ? n - 1 : i];
        sr += c >> 16 & 255; sg += c >> 8 & 255; sb += c & 255;
    }
    for (int i = 0; i < n; i++) {
        p[(long)i * step] = (sr / win) << 16 | (sg / win) << 8 | (sb / win);
        u32 out = tmp[i - r < 0 ? 0 : i - r], in = tmp[i + r + 1 >= n ? n - 1 : i + r + 1];
        sr += (in >> 16 & 255) - (out >> 16 & 255);
        sg += (in >> 8 & 255) - (out >> 8 & 255);
        sb += (in & 255) - (out & 255);
    }
}
void blur(Surf *s, int r, int passes, u32 *tmp) {
    for (int k = 0; k < passes; k++) {
        for (int y = 0; y < s->h; y++) blur_line(P(s, 0, y), s->w, 1, r, tmp);
        for (int x = 0; x < s->w; x++) blur_line(P(s, x, 0), s->h, s->stride, r, tmp);
    }
}

// ---------- Texto ----------
int utf8_next(const char *s, int *i) {
    unsigned char c = (unsigned char)s[*i];
    if (!c) return 0;
    if (c < 0x80) { (*i)++; return c; }
    if ((c & 0xE0) == 0xC0 && s[*i + 1]) {
        int cp = ((c & 0x1F) << 6) | (s[*i + 1] & 0x3F);
        *i += 2; return cp;
    }
    if ((c & 0xF0) == 0xE0 && s[*i + 1] && s[*i + 2]) {     // tres bytes: «…», «—», comillas tipográficas
        int cp = ((c & 0x0F) << 12) | ((s[*i + 1] & 0x3F) << 6) | (s[*i + 2] & 0x3F);
        *i += 3; return cp;
    }
    (*i)++;                                           // otros: saltar (sin glifo)
    while ((s[*i] & 0xC0) == 0x80) (*i)++;
    return '?';
}

// Texto suave: cada píxel del glifo dice cuánto tapa (0..255) y se mezcla
// con lo que hay debajo. Fuera del recorte solo se mide.
static const struct glyph *gl(const struct font *f, int cp) {
    if (cp > 255) cp = cp == 0x2013 || cp == 0x2014 || cp == 0x2212 ? '-' : cp == 0x2018 || cp == 0x2019 ? '\'' : cp == 0x201C || cp == 0x201D ? '"' : cp == 0x2022 ? 0xB7 : '?';   // tipografía que la fuente no tiene
    if (cp < 32) cp = '?';
    return &f->g[cp - 32];
}
int text(Surf *s, const struct font *f, int x, int y, const char *str, u32 c) {
    int i = 0, cp, x0 = x;
    int vis = !(y >= s->cy1 || y + f->h <= s->cy0);
    int rep = 0;
    while (rep || (cp = utf8_next(str, &i))) {
        if (cp == 0x2026) { if (!rep) rep = 3; cp = '.'; }       // «…» se dibuja como tres puntos
        if (rep) rep--;
        const struct glyph *g = gl(f, cp);
        if (vis && g->w && x + g->bx + g->w > s->cx0 && x + g->bx < s->cx1) {
            const u8 *a = f->a + g->off;
            for (int yy = 0; yy < g->h; yy++) {
                int py = y + g->by + yy;
                if (py < s->cy0 || py >= s->cy1) continue;
                u32 *row = s->px + (long)py * s->stride;
                for (int xx = 0; xx < g->w; xx++) {
                    int px = x + g->bx + xx, al = a[yy * g->w + xx];
                    if (!al || px < s->cx0 || px >= s->cx1) continue;
                    row[px] = al == 255 ? c : mix(row[px], c, al);
                }
            }
        }
        x += g->adv;
    }
    return x - x0;
}
int text_w(const struct font *f, const char *str) {
    int i = 0, cp, w = 0;
    while ((cp = utf8_next(str, &i))) w += cp == 0x2026 ? 3 * gl(f, '.')->adv : gl(f, cp)->adv;
    return w;
}
void text_c(Surf *s, const struct font *f, int cx, int y, const char *str, u32 c) { text(s, f, cx - text_w(f, str) / 2, y, str, c); }

// ---------- Iconos (dibujados por código, sin imágenes) ----------
// 0 Bega, 1 Terminal, 2 Monitor, 3 Mei, 4 Acerca de
static int isqrt(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
// Iconos monocromos: cuadrado gris con un trazo claro (o invertido si está activo)
void icon_ex(Surf *s, int kind, int x, int y, int n, int active) {
    u32 bg = active ? C_TXT : C_PANEL2, w = active ? C_BG : C_TXT;
    int r = n * 28 / 100;
    rrect(s, x, y, n, n, r, bg, 255);
    if (!active) rrect_line(s, x, y, n, n, r, 0xFFFFFF, 18);
    int m = n / 2, u = n / 14 > 1 ? n / 14 : 1;
    switch (kind) {
    case 0: {                                             // la "B" de Bega
        const struct font *f = n >= 56 ? &B32 : n >= 34 ? &B24 : &B16;
        text_c(s, f, x + m, y + (n - f->h) / 2, "B", w); } break;
    case 1: {                                             // ">_"
        int L = n / 7, x0 = x + n * 30 / 100, yc = y + m;
        for (int i = 0; i <= L; i++) { fill(s, x0 + i, yc - L + i, u + 1, u, w); fill(s, x0 + i, yc + L - i, u + 1, u, w); }
        fill(s, x + n * 52 / 100, yc + L, n / 5, u, w); } break;
    case 2:                                               // tres barras
        for (int i = 0; i < 3; i++) {
            int hh = n / 7 + i * n / 8, bw = u * 2 + 1;
            rrect(s, x + n * 30 / 100 + i * (n * 16 / 100), y + n * 70 / 100 - hh, bw, hh, bw / 2, w, 255);
        } break;
    case 3: {                                             // destello de 4 puntas (Mei)
        int L = n * 30 / 100, sL = isqrt(L * 256);
        for (int dy = -L; dy <= L; dy++) {
            int sy = isqrt((dy < 0 ? -dy : dy) * 256), hx = (sL - sy) * (sL - sy) / 256;
            fill(s, x + m - hx, y + m + dy, 2 * hx + 1, 1, w);
        } } break;
    case 4:                                               // "i"
        rrect(s, x + m - u, y + n * 27 / 100, 2 * u + 1, 2 * u + 1, u, w, 255);
        rrect(s, x + m - u, y + n * 27 / 100 + 3 * u + 1, 2 * u + 1, n * 34 / 100, u, w, 255); break;
    case 5: {                                             // globo (Bega Web)
        int R = n * 29 / 100;
        for (int k = 0; k <= u / 2; k++) rrect_line(s, x + m - R + k, y + m - R + k, 2 * (R - k), 2 * (R - k), R - k, w, 255);
        for (int k = 0; k <= u / 2; k++) rrect_line(s, x + m - R / 2 + k, y + m - R + k, R - 2 * k, 2 * (R - k), R / 2 - k, w, 255);
        fill(s, x + m - R, y + m - u / 2, 2 * R, u, w);
        fill(s, x + m - u / 2, y + m - R, u, 2 * R, w); } break;
    case 6: {                                             // carpeta (Archivos)
        int fw = n * 50 / 100, fh = n * 34 / 100, fx = x + m - fw / 2, fy = y + m - fh / 2 + n / 20;
        rrect(s, fx, fy - n / 12, fw * 45 / 100, n / 8, n / 20 + 1, w, 255);
        rrect(s, fx, fy, fw, fh, n / 16 + 1, w, 255); } break;
    case 7: {                                             // engranaje (Ajustes)
        int R = n * 24 / 100, r = n * 10 / 100;
        rrect(s, x + m - R, y + m - R, 2 * R, 2 * R, R, w, 255);
        for (int k = 0; k < 4; k++) {
            int dx = k == 0 ? 0 : k == 1 ? R : k == 2 ? 0 : -R, dy = k == 0 ? -R : k == 1 ? 0 : k == 2 ? R : 0;
            rrect(s, x + m + dx - u * 2, y + m + dy - u * 2, u * 4 + 1, u * 4 + 1, u, w, 255);
        }
        rrect(s, x + m - r, y + m - r, 2 * r + 1, 2 * r + 1, r, bg, 255); } break;
    case 8: {                                             // calculadora
        int cw = n * 40 / 100, ch = n * 54 / 100, cx = x + m - cw / 2, cy = y + m - ch / 2;
        rrect_line(s, cx, cy, cw, ch, n / 14 + 1, w, 255); rrect_line(s, cx + 1, cy + 1, cw - 2, ch - 2, n / 14, w, 255);
        fill(s, cx + cw / 5, cy + ch / 5, cw * 3 / 5, u + 1, w);
        for (int r2 = 0; r2 < 2; r2++) for (int k = 0; k < 2; k++) fill(s, cx + cw / 4 + k * cw / 3, cy + ch / 2 + r2 * ch / 5, u + 1, u + 1, w); } break;
    case 9: {                                             // reloj
        int R = n * 28 / 100;
        for (int k = 0; k <= u / 2; k++) rrect_line(s, x + m - R + k, y + m - R + k, 2 * (R - k), 2 * (R - k), R - k, w, 255);
        fill(s, x + m - u / 2, y + m - R * 6 / 10, u + 1, R * 6 / 10 + 1, w);
        fill(s, x + m, y + m - u / 2, R / 2, u + 1, w); } break;
    case 13: {                                            // tienda: una bolsa
        int L = n * 26 / 100; rrect_line(s, x + m - L, y + m - L / 2, 2 * L, L * 3 / 2 + u, u * 2, w, 255); rrect_line(s, x + m - L + 1, y + m - L / 2 + 1, 2 * L - 2, L * 3 / 2 + u - 2, u * 2, w, 255);
        int R = L / 2; for (int k = 0; k <= u / 2; k++) rrect_line(s, x + m - R + k, y + m - L + k - R / 2, 2 * (R - k), 2 * R, R - k, w, 255); } break;
    case 14: {                                            // serpiente: tres bloques y una manzana
        int b = n / 7; for (int i = 0; i < 3; i++) rrect(s, x + m - b * 2 + i * (b + 1), y + m + b / 2, b, b, b / 3, w, 255);
        rrect(s, x + m + b * 2 - b, y + m + b / 2 - (b + 1), b, b, b / 3, w, 255);
        rrect(s, x + m - b * 2, y + m - b * 2, b, b, b / 2, 0xF28B82, 255); } break;
    case 15: {                                            // 2048: cuatro fichas
        int b = n * 18 / 100; for (int i = 0; i < 4; i++) rrect(s, x + m - b - 1 + (i & 1) * (b + 2), y + m - b - 1 + (i >> 1) * (b + 2), b, b, b / 4, i == 3 ? 0xE0A03A : w, 255); } break;
    case 16: {                                            // buscaminas: una mina
        int R = n / 7; rrect(s, x + m - R, y + m - R, 2 * R + 1, 2 * R + 1, R, w, 255);
        fill(s, x + m - R * 3 / 2, y + m, R * 3 + 1, u + 1, w); fill(s, x + m, y + m - R * 3 / 2, u + 1, R * 3 + 1, w); } break;
    case 17: {                                            // bloques: una T y una pieza
        int b = n / 7; for (int i = 0; i < 3; i++) rrect(s, x + m - b * 3 / 2 + i * (b + 1) - b / 2, y + m - b, b, b, b / 4, w, 255);
        rrect(s, x + m - b / 2, y + m + 1, b, b, b / 4, w, 255);
        rrect(s, x + m - b / 2 + b + 1, y + m + b + 2, b, b, b / 4, 0x4FC3F7, 255); } break;
    case 22: {                                            // tres en raya: rejilla con una X y una O
        int g0 = x + n * 28 / 100, g1 = x + n * 72 / 100, h0 = y + n * 28 / 100, h1 = y + n * 72 / 100, a = (g1 - g0) / 3;
        fill(s, g0 + a, h0, u, h1 - h0, w); fill(s, g0 + 2 * a, h0, u, h1 - h0, w); fill(s, g0, h0 + a, g1 - g0, u, w); fill(s, g0, h0 + 2 * a, g1 - g0, u, w);
        for (int k = 2; k < a - 2; k++) { fill(s, g0 + k, h0 + k, u, u, w); fill(s, g0 + a - k, h0 + k, u, u, w); }
        rrect_line(s, g0 + 2 * a + 3, h0 + 2 * a + 3, a - 5, a - 5, (a - 5) / 2, w, 255); } break;
    case 23: {                                            // pizarra: un pincel en diagonal y una gota de color
        int L = n * 46 / 100, x0 = x + n * 30 / 100, y0 = y + n * 70 / 100;
        for (int k = 0; k < L; k++) fill(s, x0 + k, y0 - k, u + 2, u + 2, w);
        rrect(s, x0 - u * 2, y0 - u, u * 4 + 2, u * 4 + 2, u * 2 + 1, w, 255);
        rrect(s, x + n * 62 / 100, y + n * 60 / 100, n / 7, n / 7, n / 14, 0xE5484D, 255); } break;
    case 25: {                                            // visor: una hoja con la esquina doblada y renglones
        int L = n * 24 / 100, T = n * 30 / 100; rrect_line(s, x + m - L, y + m - T, 2 * L, 2 * T, u * 2, w, 255);
        for (int i = 0; i < 3; i++) fill(s, x + m - L / 2, y + m - T / 3 + i * T / 3, L + (i == 2 ? -L / 3 : 0), u + 1, w);
        rrect(s, x + m + L / 3, y + m - T - u, L * 2 / 3 + u, L * 2 / 3, u, 0xE5484D, 255); } break;
    case 24: {                                            // copias: un reloj con una flecha que vuelve atrás
        int R = n * 26 / 100; rrect_line(s, x + m - R, y + m - R, 2 * R, 2 * R, R, w, 255); rrect_line(s, x + m - R + 1, y + m - R + 1, 2 * R - 2, 2 * R - 2, R - 1, w, 255);
        fill(s, x + m - u / 2, y + m - R * 6 / 10, u, R * 6 / 10, w); fill(s, x + m - u / 2, y + m - u / 2, R / 2, u, w);
        { int ax = x + m - R, ay = y + m - R / 6; for (int k = 0; k <= R / 3; k++) fill(s, ax - k, ay - R / 3 + k, 2 * k + u, u, w); }   // punta de flecha sobre el borde
        rrect(s, x + m + R * 5 / 10, y + m + R * 5 / 10, n / 7, n / 7, n / 14, 0x34C27A, 255); } break;
    case 21: {                                            // fotos: un marco con una montaña y el sol
        int L = n * 30 / 100; rrect_line(s, x + m - L, y + m - L + u, 2 * L, 2 * L - 2 * u, u * 2, w, 255);
        int by = y + m + L - 2 * u;
        for (int i = 0; i < L; i++) { int hw = i * 9 / 10; fill(s, x + m - L / 3 - hw, by - L + i, 2 * hw + 1, 1, w); }
        for (int i = 0; i < L * 2 / 3; i++) { int hw = i; fill(s, x + m + L / 3 - hw, by - L * 2 / 3 + i, 2 * hw + 1 > L ? L : 2 * hw + 1, 1, w); }
        rrect(s, x + m + L / 3, y + m - L / 2, n / 9, n / 9, n / 18, 0xFFD54F, 255); } break;
    case 20: {                                            // solitario: dos cartas, una con un corazón
        int cw = n * 30 / 100, chh = n * 42 / 100;
        rrect_line(s, x + m - cw + n / 12, y + m - chh / 2 - n / 14, cw, chh, n / 16, w, 160);
        rrect(s, x + m - cw / 2 + n / 14, y + m - chh / 2 + n / 20, cw, chh, n / 16, w, 255);
        int hx = x + m + n / 14, hy = y + m + n / 20, r = n / 14;
        rrect(s, hx - r - r / 2, hy - r, r + 1, r + 1, r / 2, 0xE53935, 255); rrect(s, hx - r / 2 + 1, hy - r, r + 1, r + 1, r / 2, 0xE53935, 255);
        for (int i = 0; i < r + 2; i++) fill(s, hx - r - r / 2 + i, hy - r / 2 + i, 2 * (r + 2 - i) - 2 > 0 ? 2 * (r + 1) - 2 * i + r / 2 : 1, 1, 0xE53935); } break;
    case 19: {                                            // notas: una hoja con renglones y la esquina doblada
        int L = n * 26 / 100; rrect_line(s, x + m - L, y + m - L - u, 2 * L, 2 * L + 2 * u, u * 2, w, 255);
        for (int i = 0; i < 3; i++) fill(s, x + m - L / 2 - u, y + m - L / 2 + i * L / 2, L + 2 * u - (i == 2 ? L / 2 : 0), u + 1, w);
        fill(s, x + m + L - L / 2, y + m + L - L / 2 + u, L / 2, L / 2, 0xFFD54F); } break;
    case 18: {                                            // bienvenida: una estrella de cuatro puntas
        int R = n * 30 / 100; for (int i = 0; i <= R; i++) { int t = (R - i) / 3 + 1; fill(s, x + m - t / 2, y + m - i, t, 1, w); fill(s, x + m - t / 2, y + m + i, t, 1, w); fill(s, x + m - i, y + m - t / 2, 1, t, w); fill(s, x + m + i, y + m - t / 2, 1, t, w); } } break;
    case 12: {                                            // agenda: hoja de calendario
        int L = n * 30 / 100; rrect_line(s, x + m - L, y + m - L + u, 2 * L, 2 * L - u, u * 2, w, 255);
        fill(s, x + m - L, y + m - L + u, 2 * L, n / 10, w);
        for (int i = 0; i < 3; i++) for (int j = 0; j < 2; j++) fill(s, x + m - L + L / 3 + i * L / 2, y + m + j * L / 2, u + 1, u + 1, w); } break;
    case 11: {                                            // música: una corchea
        int R = n / 9; rrect(s, x + m - n / 6 - R, y + m + n / 8 - R, 2 * R + 2, 2 * R, R, w, 255);
        fill(s, x + m - n / 6 + R - u, y + m - n / 4, u + 1, n / 4 + n / 8, w);
        for (int i = 0; i < n / 6; i++) fill(s, x + m - n / 6 + R - u + i, y + m - n / 4 + i / 2, 1, u + 1, w); } break;
    case 10: {                                            // editor: </>
        int L = n / 8, yc = y + m;
        for (int i = 0; i <= L; i++) { fill(s, x + m - n / 6 - i, yc - L + i, u + 1, u, w); fill(s, x + m - n / 6 - L + i - L, yc + i, u + 1, u, w); }
        for (int i = 0; i <= L; i++) { fill(s, x + m + n / 6 + i, yc - L + i, u + 1, u, w); fill(s, x + m + n / 6 + L - i + L, yc + i, u + 1, u, w); }
        for (int i = 0; i < n / 3; i++) fill(s, x + m + n / 12 - i / 3, y + m - n / 6 + i, u + 1, 1, w); } break;
    }
}
void icon(Surf *s, int kind, int x, int y, int n) { icon_ex(s, kind, x, y, n, 0); }

// ---------- Cursor ----------
static const char *cursor_shape[19] = {
    "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ",
    "X....X      ", "X.....X     ", "X......X    ", "X.......X   ", "X........X  ",
    "X.........X ", "X......XXXXX", "X...X..X    ", "X..XX..X    ", "X.X  X..X   ",
    "XX   X..X   ", "X     X..X  ", "      X..X  ", "       XX   " };
void cursor_draw(Surf *s, int x, int y) {
    int k = ui_big_cursor ? 2 : 1;                                 // cursor grande (Accesibilidad): el doble
    for (int j = 0; j < 19; j++)
        for (int i = 0; i < 12; i++) {
            char c = cursor_shape[j][i];
            if (c == ' ') continue;
            for (int b = 0; b < k; b++) for (int a = 0; a < k; a++) {
                int px = x + i * k + a, py = y + j * k + b;
                if (px >= 0 && py >= 0 && px < s->w && py < s->h) *P(s, px, py) = c == 'X' ? 0x0B0B0C : 0xF4F4F5; }
        }
}

// ---------- Cadenas ----------
int ustrlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
void ustrcpy(char *d, const char *s, int max) { int i = 0; for (; s[i] && i < max - 1; i++) d[i] = s[i]; d[i] = 0; }
void ustrcat(char *d, const char *s, int max) { int n = ustrlen(d); ustrcpy(d + n, s, max - n); }
char *itoa_u(char *buf, u64 v) {
    char t[24]; int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    int i = 0; while (n) buf[i++] = t[--n]; buf[i] = 0;
    return buf;
}
void utf8_put(char *buf, int *len, int max, int cp) {
    if (cp < 0x80) { if (*len < max - 1) buf[(*len)++] = (char)cp; }
    else if (cp < 0x800) { if (*len < max - 2) { buf[(*len)++] = (char)(0xC0 | (cp >> 6)); buf[(*len)++] = (char)(0x80 | (cp & 0x3F)); } }
    else if (cp < 0x10000 && *len < max - 3) { buf[(*len)++] = (char)(0xE0 | (cp >> 12)); buf[(*len)++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[(*len)++] = (char)(0x80 | (cp & 0x3F)); }
    buf[*len] = 0;
}
void utf8_backspace(char *buf, int *len) {
    if (!*len) return;
    (*len)--;
    while (*len && (buf[*len] & 0xC0) == 0x80) (*len)--;
    buf[*len] = 0;
}

// Texto ampliado (cada píxel de la fuente se pinta como un cuadrado)
int text_s(Surf *s, const struct font *f, int x, int y, const char *str, u32 c, int k) { (void)k; return text(s, f, x, y, str, c); }

// El compilador puede emitir llamadas a memset/memcpy (p. ej. al inicializar arrays)

// Redondear las esquinas de algo ya pintado (una foto, un degradado): fuera del radio se pinta el fondo
void round_corners(Surf *s, int x, int y, int w, int h, int r, u32 bg) {
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
        int dx = r - i, dy = r - j; int d2 = dx * dx + dy * dy, R2 = r * r; if (d2 <= R2) continue;
        int al = d2 >= (r + 1) * (r + 1) ? 255 : 160;           // un poco suave en el borde
        int px[4] = { x + i, x + w - 1 - i, x + i, x + w - 1 - i }, py[4] = { y + j, y + j, y + h - 1 - j, y + h - 1 - j };
        for (int k = 0; k < 4; k++) if (px[k] >= s->cx0 && px[k] < s->cx1 && py[k] >= s->cy0 && py[k] < s->cy1) {
            u32 *p = s->px + (long)py[k] * s->stride + px[k]; *p = al == 255 ? bg : mix(*p, bg, al); }
    }
}
