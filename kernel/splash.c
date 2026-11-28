// Bega OS — pantalla de inicio. Creado por Arnau.
// Mientras el kernel arranca, en vez de texto técnico se ve el nombre del
// sistema y una barra de progreso. Todo se dibuja con enteros (sin FPU) y
// solo una vez: la barra solo repinta los píxeles que avanzan.
#include "bega.h"
#include "limine.h"

extern volatile struct limine_framebuffer_request fb_request;
extern const u8 font_big_data[95][64];

static u32 *fb;
static u64 W, H, pitch;
static u64 bar_x, bar_y, bar_w;
static u32 drawn;

#define BAR_H 4

static inline void px(u64 x, u64 y, u32 c) { ((u32 *)((u8 *)fb + y * pitch))[x] = c; }

static u32 mix(u32 a, u32 b, u32 t) {          // t en 0..255
    u32 r = ((a >> 16 & 255) * (255 - t) + (b >> 16 & 255) * t) / 255;
    u32 g = ((a >> 8 & 255) * (255 - t) + (b >> 8 & 255) * t) / 255;
    u32 bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255;
    return r << 16 | g << 8 | bl;
}

// Letra grande (16x32) ampliada "scale" veces
static void big_char(char c, u64 x0, u64 y0, u32 scale, u32 color) {
    const u8 *g = font_big_data[(c < 32 || c > 126) ? 0 : c - 32];
    for (u64 y = 0; y < 32; y++)
        for (u64 x = 0; x < 16; x++)
            if (g[y * 2 + x / 8] & (0x80 >> (x % 8)))
                for (u32 sy = 0; sy < scale; sy++)
                    for (u32 sx = 0; sx < scale; sx++)
                        px(x0 + x * scale + sx, y0 + y * scale + sy, color);
}

void splash_init(void) {
    if (!fb_request.response || !fb_request.response->framebuffer_count) return;
    struct limine_framebuffer *f = fb_request.response->framebuffers[0];
    if (f->bpp != 32) return;
    fb = f->address; W = f->width; H = f->height; pitch = f->pitch;
    // Fondo: degradado vertical noche + un halo violeta detrás del nombre
    u64 cx = W / 2, cy = H / 2 - 20, r2 = (H / 3) * (H / 3);
    for (u64 y = 0; y < H; y++) {
        u32 base = mix(0x0B0E1F, 0x142238, (u32)(y * 255 / H));
        u32 *row = (u32 *)((u8 *)fb + y * pitch);
        for (u64 x = 0; x < W; x++) {
            u64 dx = x > cx ? x - cx : cx - x, dy = y > cy ? y - cy : cy - y, d2 = dx * dx + dy * dy;
            row[x] = d2 < r2 ? mix(base, 0x3A2F7A, (u32)(90 - d2 * 90 / r2)) : base;
        }
    }
    const char *name = "Bega";
    u32 scale = H >= 700 ? 3 : 2;
    u64 tw = 4 * 16 * scale, x = (W - tw) / 2, y = cy - 16 * scale;
    for (int i = 0; name[i]; i++) big_char(name[i], x + i * 16 * scale, y, scale, 0xF5F3FF);
    bar_w = W / 5; bar_x = (W - bar_w) / 2; bar_y = y + 32 * scale + 40;
    for (u64 yy = 0; yy < BAR_H; yy++)
        for (u64 xx = 0; xx < bar_w; xx++) px(bar_x + xx, bar_y + yy, 0x2A2F4A);
}

// pct de 0 a 100. Solo pinta lo nuevo (degradado violeta -> cian).
void splash_progress(u32 pct) {
    if (!fb) return;
    u32 to = (u32)(bar_w * (pct > 100 ? 100 : pct) / 100);
    for (u32 xx = drawn; xx < to; xx++) {
        u32 c = mix(0x8B7CF6, 0x22D3EE, (u32)(xx * 255 / bar_w));
        for (u64 yy = 0; yy < BAR_H; yy++) px(bar_x + xx, bar_y + yy, c);
    }
    if (to > drawn) drawn = to;
}
