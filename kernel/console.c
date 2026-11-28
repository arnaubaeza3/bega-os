// Bega OS — consola gráfica. Creado por Arnau.
//
// El bootloader nos da un framebuffer: memoria donde cada píxel es un
// u32 0xRRGGBB. Escribir texto = pintar cada letra píxel a píxel.
//
// OPTIMIZACIÓN: en hardware real la memoria de vídeo es "write-combining":
// ESCRIBIR es rápido, pero LEER es 10-100 veces más lento. Por eso
// guardamos una copia del texto (letra + color de cada celda) en RAM, y
// al hacer scroll redibujamos desde la copia: solo escrituras.
//
// MULTINÚCLEO: un spinlock evita que dos núcleos mezclen sus letras, y
// kprintf lo coge una vez por línea completa, no por carácter.
#include "bega.h"
#include "limine.h"

extern volatile struct limine_framebuffer_request fb_request;

#define FW 8
#define FH 16
#define MAX_COLS 256
#define MAX_ROWS 128

struct cell { char c; u32 fg; };
static struct cell grid[MAX_ROWS][MAX_COLS];   // copia del texto en RAM

static u32 *fb;
static u64 fb_w, fb_h, fb_pitch;
static u64 cols, rows, cx, cy;
static u32 fg = 0xE6E6E6, bg = 0x101418;
static spinlock_t lock;
static u64 lock_flags;
static bool quiet;                 // modo normal: la pantalla es de la interfaz, el texto va al puerto serie

void console_set_quiet(bool q) { quiet = q; }

void console_lock(void)   { u64 f = arch_irq_save(); spin_lock(&lock); lock_flags = f; }
void console_unlock(void) { u64 f = lock_flags; spin_unlock(&lock); arch_irq_restore(f); }
void console_force_unlock(void) { lock.owner = lock.next; }   // solo para el pánico

void console_set_color(u32 rgb) { fg = rgb; }
u64 console_cols(void) { return cols; }
u64 console_row(void)  { return cy; }

static inline u32 *pixel_row(u64 y) { return (u32 *)((u8 *)fb + y * fb_pitch); }

static void fill_rows(u64 y0, u64 y1, u32 color) {
    for (u64 y = y0; y < y1; y++) {
        u32 *p = pixel_row(y);
        for (u64 x = 0; x < fb_w; x++) p[x] = color;
    }
}

static void draw_glyph(char c, u32 color, u64 col, u64 row) {
    const u8 *g = bega_font[(c < 32 || c > 126) ? '?' - 32 : c - 32];
    u32 *p = pixel_row(row * FH) + col * FW;
    u64 stride = fb_pitch / 4;
    for (u64 y = 0; y < FH; y++, p += stride) {
        u8 b = g[y];
        // desenrollado: 8 píxeles sin bucle interno
        p[0] = b & 0x80 ? color : bg; p[1] = b & 0x40 ? color : bg;
        p[2] = b & 0x20 ? color : bg; p[3] = b & 0x10 ? color : bg;
        p[4] = b & 0x08 ? color : bg; p[5] = b & 0x04 ? color : bg;
        p[6] = b & 0x02 ? color : bg; p[7] = b & 0x01 ? color : bg;
    }
}

void console_init(void) {
    if (!fb_request.response || fb_request.response->framebuffer_count == 0) return;
    struct limine_framebuffer *f = fb_request.response->framebuffers[0];
    if (f->bpp != 32) return;
    fb = f->address; fb_w = f->width; fb_h = f->height; fb_pitch = f->pitch;
    cols = fb_w / FW; rows = fb_h / FH;
    if (cols > MAX_COLS) cols = MAX_COLS;
    if (rows > MAX_ROWS) rows = MAX_ROWS;
    for (u64 r = 0; r < rows; r++) for (u64 c = 0; c < cols; c++) grid[r][c].c = ' ';
    fill_rows(0, fb_h, bg);
    cy = 1;                                    // fila 0 = barra de estado
}

void console_clear(u32 color) {
    if (!fb) return;
    bg = color;
    for (u64 r = 0; r < rows; r++) for (u64 c = 0; c < cols; c++) grid[r][c].c = ' ';
    fill_rows(0, fb_h, bg);
    cx = 0; cy = 1;
}

// Scroll: mover la copia en RAM y redibujar solo escribiendo.
// La fila 0 es la barra de estado: no se mueve.
static void scroll(void) {
    memmove(&grid[1], &grid[2], (rows - 2) * sizeof grid[0]);
    for (u64 c = 0; c < cols; c++) grid[rows - 1][c].c = ' ';
    for (u64 r = 1; r < rows; r++) {
        for (u64 c = 0; c < cols; c++) {
            struct cell *e = &grid[r][c];
            if (e->c == ' ') {                       // celda vacía: relleno rápido
                u32 *p = pixel_row(r * FH) + c * FW;
                for (u64 y = 0; y < FH; y++, p += fb_pitch / 4)
                    p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = bg;
            } else draw_glyph(e->c, e->fg, c, r);
        }
    }
    cy--;
}

void console_putc_locked(char c) {
    if (c == '\n') arch_serial_putc('\r');
    arch_serial_putc(c);
    if (!fb || quiet) return;
    if (c == '\n') { cx = 0; cy++; }
    else if (c == '\r') cx = 0;
    else {
        grid[cy][cx] = (struct cell){ c, fg };
        draw_glyph(c, fg, cx, cy);
        if (++cx >= cols) { cx = 0; cy++; }
    }
    if (cy >= rows) scroll();
}

void console_putc(char c) { console_lock(); console_putc_locked(c); console_unlock(); }

// Texto en posición fija sin mover el cursor (barra de estado, barras de progreso)
void console_draw_at(u64 col, u64 row, const char *s, u32 color) {
    if (!fb || quiet || row >= rows) return;
    console_lock();
    for (; *s && col < cols; s++, col++) {
        grid[row][col] = (struct cell){ *s, color };
        draw_glyph(*s, color, col, row);
    }
    console_unlock();
}
