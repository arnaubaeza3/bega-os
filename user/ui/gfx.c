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

extern const u8 f16_data[224][16], b16_data[224][16], b24_data[224][48], b32_data[224][64];
const struct font F16 = { 8, 16, 1, &f16_data[0][0] };
const struct font B16 = { 8, 16, 1, &b16_data[0][0] };
const struct font B24 = { 12, 24, 2, &b24_data[0][0] };
const struct font B32 = { 16, 32, 2, &b32_data[0][0] };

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

void fill(Surf *s, int x, int y, int w, int h, u32 c) {
    CLIPR(s, x, y, w, h, x0, y0, x1, y1);
    for (int yy = y0; yy < y1; yy++) { u32 *p = P(s, x0, yy); for (int xx = x0; xx < x1; xx++) *p++ = c; }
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
void shadow(Surf *s, int x, int y, int w, int h, int r, int size, int a) {
    for (int i = size; i > 0; i -= 2)
        rrect(s, x - i, y - i + size / 3, w + 2 * i, h + 2 * i, r + i, 0x000000, a * (size - i + 2) / (size * 4));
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
        u32 *dp = P(d, x0, yy);
        for (int xx = x0; xx < x1; xx++) *dp++ = *sp++;
    }
}

// Copiar con forma de rectángulo redondeado (para el efecto cristal)
void blit_rr(Surf *d, int dx, int dy, const Surf *src, int sx, int sy, int w, int h, int r) {
    const u8 *t = coverage(r);
    for (int yy = 0; yy < h; yy++) {
        int py = dy + yy;
        if (py < d->cy0 || py >= d->cy1) continue;
        for (int xx = 0; xx < w; xx++) {
            int px = dx + xx;
            if (px < d->cx0 || px >= d->cx1) continue;
            int a = 255;
            int ci = xx < r ? r - 1 - xx : xx >= w - r ? xx - (w - r) : -1;
            int cj = yy < r ? r - 1 - yy : yy >= h - r ? yy - (h - r) : -1;
            if (ci >= 0 && cj >= 0 && t) a = t[(r - 1 - cj) * r + (r - 1 - ci)];
            u32 c = src->px[(long)(sy + yy) * src->stride + sx + xx];
            u32 *p = P(d, px, py);
            *p = a >= 255 ? c : mix(*p, c, a);
        }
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
    (*i)++;                                           // otros: saltar (sin glifo)
    while ((s[*i] & 0xC0) == 0x80) (*i)++;
    return '?';
}

int text(Surf *s, const struct font *f, int x, int y, const char *str, u32 c) {
    int i = 0, cp, x0 = x;
    if (y >= s->cy1 || y + f->h <= s->cy0) {          // fuera del recorte: solo medir
        while ((cp = utf8_next(str, &i))) x += f->w;
        return x - x0;
    }
    int gsize = f->bpr * f->h;
    while ((cp = utf8_next(str, &i))) {
        if (cp < 32 || cp > 255) cp = '?';
        if (cp != ' ' && x + f->w > s->cx0 && x < s->cx1) {
            const u8 *g = f->data + (cp - 32) * gsize;
            for (int yy = 0; yy < f->h; yy++) {
                int py = y + yy;
                if (py < s->cy0 || py >= s->cy1) continue;
                for (int xx = 0; xx < f->w; xx++)
                    if (g[yy * f->bpr + xx / 8] & (0x80 >> (xx % 8))) {
                        int px = x + xx;
                        if (px >= s->cx0 && px < s->cx1) *P(s, px, py) = c;
                    }
            }
        }
        x += f->w;
    }
    return x - x0;
}
int text_w(const struct font *f, const char *str) { int i = 0, n = 0; while (utf8_next(str, &i)) n++; return n * f->w; }
void text_c(Surf *s, const struct font *f, int cx, int y, const char *str, u32 c) { text(s, f, cx - text_w(f, str) / 2, y, str, c); }

// ---------- Iconos (dibujados por código, sin imágenes) ----------
// 0 Bega, 1 Terminal, 2 Monitor, 3 Brisa, 4 Acerca de
void icon(Surf *s, int kind, int x, int y, int n) {
    static const u32 c0[] = { 0x8B7CF6, 0x334155, 0x0EA5E9, 0xA78BFA, 0x64748B };
    static const u32 c1[] = { 0x22D3EE, 0x0F172A, 0x22C55E, 0xF472B6, 0x334155 };
    int r = n / 4;
    for (int yy = 0; yy < n; yy += 2) {                   // degradado diagonal suave
        int ox0 = s->cy0, ox1 = s->cy1;
        if (s->cy0 < y + yy) s->cy0 = y + yy;
        if (s->cy1 > y + yy + 2) s->cy1 = y + yy + 2;
        if (s->cy0 < s->cy1) rrect(s, x, y, n, n, r, mix(c0[kind], c1[kind], yy * 255 / n), 255);
        s->cy0 = ox0; s->cy1 = ox1;
    }
    rrect_line(s, x, y, n, n, r, 0xFFFFFF, 40);
    int m = n / 2, u = n / 8 > 1 ? n / 8 : 1;
    u32 w = 0xFFFFFF;
    switch (kind) {
    case 0: text_c(s, n >= 64 ? &B32 : n >= 40 ? &B24 : &B16, x + m, y + m - (n >= 64 ? 16 : n >= 40 ? 12 : 8), "B", w); break;
    case 1: {                                             // ">_"
        int L = n / 6, x0 = x + n / 4, yc = y + m, h = u / 2;
        for (int i = 0; i <= L; i++) { fill(s, x0 + i, yc - L + i - h, u, u, w); fill(s, x0 + i, yc + L - i - h, u, u, w); }
        fill(s, x + n / 2 + u / 2, yc + L - h, n / 4, u, w); } break;
    case 2:                                               // barras
        for (int i = 0; i < 3; i++) { int hh = n / 6 + i * n / 7; fill(s, x + n / 4 + i * (n / 5), y + 3 * n / 4 - hh, n / 8 + 1, hh, w); } break;
    case 3:                                               // destello de 4 puntas
        for (int i = -n / 4; i <= n / 4; i++) {
            int t = (n / 4 - (i < 0 ? -i : i)) / 3 + 1;
            fill(s, x + m + i, y + m - t / 2, 1, t, w); fill(s, x + m - t / 2, y + m + i, t, 1, w);
        } break;
    case 4: rrect(s, x + m - u, y + n / 4, 2 * u, 2 * u, u, w, 255); fill(s, x + m - u, y + n / 4 + 3 * u, 2 * u, n / 3, w); break;
    }
}

// ---------- Cursor ----------
static const char *cursor_shape[CURSOR_H] = {
    "X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ",
    "X....X      ", "X.....X     ", "X......X    ", "X.......X   ", "X........X  ",
    "X.........X ", "X......XXXXX", "X...X..X    ", "X..XX..X    ", "X.X  X..X   ",
    "XX   X..X   ", "X     X..X  ", "      X..X  ", "       XX   " };
void cursor_draw(Surf *s, int x, int y) {
    for (int j = 0; j < CURSOR_H; j++)
        for (int i = 0; i < CURSOR_W; i++) {
            char c = cursor_shape[j][i];
            if (c == ' ') continue;
            int px = x + i, py = y + j;
            if (px >= 0 && py >= 0 && px < s->w && py < s->h) *P(s, px, py) = c == 'X' ? 0x111827 : 0xFFFFFF;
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
    else if (*len < max - 2) { buf[(*len)++] = (char)(0xC0 | (cp >> 6)); buf[(*len)++] = (char)(0x80 | (cp & 0x3F)); }
    buf[*len] = 0;
}
void utf8_backspace(char *buf, int *len) {
    if (!*len) return;
    (*len)--;
    while (*len && (buf[*len] & 0xC0) == 0x80) (*len)--;
    buf[*len] = 0;
}

// Texto ampliado (cada píxel de la fuente se pinta como un cuadrado)
int text_s(Surf *s, const struct font *f, int x, int y, const char *str, u32 c, int k) {
    int i = 0, cp, x0 = x, gsize = f->bpr * f->h;
    while ((cp = utf8_next(str, &i))) {
        if (cp < 32 || cp > 255) cp = '?';
        const u8 *g = f->data + (cp - 32) * gsize;
        for (int yy = 0; yy < f->h; yy++)
            for (int xx = 0; xx < f->w; xx++)
                if (g[yy * f->bpr + xx / 8] & (0x80 >> (xx % 8))) fill(s, x + xx * k, y + yy * k, k, k, c);
        x += f->w * k;
    }
    return x - x0;
}

// El compilador puede emitir llamadas a memset/memcpy (p. ej. al inicializar arrays)
void *memset(void *d, int c, unsigned long n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
