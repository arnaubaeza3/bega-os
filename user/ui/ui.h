// Bega OS — interfaz gráfica (bega-ui). Creado por Arnau.
#ifndef BEGA_UI_H
#define BEGA_UI_H
#define BEGA_NO_START
#include "bega.h"

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef int            i32;

// ---- Handles que recibe la interfaz al arrancar (ver kernel/kmain.c) ----
#define H_DISPLAY 0
#define H_INPUT   1
#define H_MEM     2
#define H_KEYRING 3
#define H_LOG     4
#define H_NET_    5           // red (solo la usa Bega Web)
#define H_DISK    6           // disco (archivos y ajustes)

// ---- Superficies y dibujo (gfx.c) ----
// Toda primitiva respeta el rectángulo de recorte (clip): así redibujar
// solo la zona que cambió cuesta en proporción a esa zona.
typedef struct { u32 *px; int w, h, stride; int cx0, cy0, cx1, cy1; } Surf;
// Letras con antialiasing (Inter): cada glifo es un mapa de opacidad
struct glyph { short adv, bx, by, w, h; unsigned int off; };
struct font { int h; const struct glyph *g; const u8 *a; };
extern const struct font F16, B16, B24, B32, L40, L64, MONO;

// ---- Estilo "Grafito": gris carbón, un solo tono claro, sin colores chillones ----
extern u32 ui_pal[8];                      // colores del tema (oscuro o claro)
#define C_BG     ui_pal[0]      // fondo
#define C_PANEL  ui_pal[1]      // paneles y ventanas
#define C_PANEL2 ui_pal[2]      // superficies elevadas, iconos
#define C_HOVER  ui_pal[3]      // selección
#define C_LINE   ui_pal[4]      // filos de 1 px
#define C_TXT    ui_pal[5]      // texto principal
#define C_TXT2   ui_pal[6]      // texto secundario
#define C_TXT3   ui_pal[7]      // pistas
#define C_ERR    0xF28B82      // errores (apagado)
void icon_ex(Surf *s, int kind, int x, int y, int n, int active);

void s_init(Surf *s, u32 *px, int w, int h, int stride);
void s_clip(Surf *s, int x0, int y0, int x1, int y1);
void s_noclip(Surf *s);
void fill(Surf *s, int x, int y, int w, int h, u32 c);
void blend(Surf *s, int x, int y, int w, int h, u32 c, int a);
void rrect(Surf *s, int x, int y, int w, int h, int r, u32 c, int a);
void rrect_line(Surf *s, int x, int y, int w, int h, int r, u32 c, int a);
void shadow(Surf *s, int x, int y, int w, int h, int r, int size, int a);
void vgrad(Surf *s, int x, int y, int w, int h, u32 c0, u32 c1);
void hgrad_rr(Surf *s, int x, int y, int w, int h, int r, u32 c0, u32 c1);
void blit(Surf *d, int dx, int dy, const Surf *src, int sx, int sy, int w, int h);
void blit_rr(Surf *d, int dx, int dy, const Surf *src, int sx, int sy, int w, int h, int r);
void blur(Surf *s, int radius, int passes, u32 *tmp);
int  text(Surf *s, const struct font *f, int x, int y, const char *utf8, u32 c);
int  text_w(const struct font *f, const char *utf8);
void text_c(Surf *s, const struct font *f, int cx, int y, const char *utf8, u32 c);
int  text_s(Surf *s, const struct font *f, int x, int y, const char *utf8, u32 c, int k);
u32  mix(u32 a, u32 b, int t);
void icon(Surf *s, int kind, int x, int y, int size);
void cursor_draw(Surf *s, int x, int y);
extern int ui_big_cursor, ui_contrast, ui_reduce_motion;   // accesibilidad
#define CURSOR_W (ui_big_cursor ? 24 : 12)
#define CURSOR_H (ui_big_cursor ? 38 : 19)
void ui_set_access(int contrast, int motion, int cursor);
void round_corners(Surf *s, int x, int y, int w, int h, int r, u32 bg);

// ---- Utilidades ----
int  ustrlen(const char *s);
int  ustrcmp_(const char *a, const char *b);
void ustrcpy(char *d, const char *s, int max);
void ustrcat(char *d, const char *s, int max);
char *itoa_u(char *buf, u64 v);
int  utf8_next(const char *s, int *i);       // siguiente código Latin-1
void utf8_put(char *buf, int *len, int max, int cp);
void utf8_backspace(char *buf, int *len);
void logmsg(const char *s);

// ---- Información del sistema ----
extern struct bega_info {
    char version[16], arch[24], user[32];
    u32  ncpu, nproc;
    u64  uptime_ns, boot_ns, mem_total, mem_free, switches, irqs;
    u64  idle_ns[16];
    u32  fb_w, fb_h, fb_pitch, pad;
    u64  epoch;
    i32  tz_min;
    char devices[512];
} info;
extern i64 h_sysinfo, h_power;
void info_refresh(void);
void clock_str(char *out, int with_seconds);
void date_str(char *out);
u64  ui_now_secs(void);

// ---- Ventanas y apps (main.c / apps.c) ----
enum { APP_TERMINAL, APP_MONITOR, APP_MEI, APP_ABOUT, APP_WEB, APP_FILES, APP_SETTINGS, APP_CALC, APP_CLOCK, APP_EDITOR, APP_MUSIC, APP_CALENDAR, APP_STORE, APP_SNAKE, APP_2048, APP_MINES, APP_BLOCKS, APP_WELCOME, APP_NOTES, APP_SOLITAIRE, APP_PHOTOS, APP_TTT, APP_PAINT, APP_BACKUP, APP_VIEWER, APP_COUNT };
struct win;
struct app {
    const char *name, *perms;              // nombre y permisos que usa (inspector)
    int w, h;
    void (*open)(struct win *);
    void (*draw)(struct win *, Surf *s, int x, int y, int w, int h);
    void (*key)(struct win *, int cp, int keycode);
    void (*tick)(struct win *);
    void (*click)(struct win *, int x, int y);   // coordenadas dentro del contenido
    void (*scroll)(struct win *, int d);
    void (*drag)(struct win *, int x, int y);    // arrastrar con el botón pulsado (dentro del contenido)
};
#ifndef TITLE_H
#define TITLE_H 38                       // alto de la barra de título de las ventanas
#endif
struct anim { u64 t0; int dur, dir; };
struct win {
    int app, x, y, w, h, open, minimized;
    int show_perms, closing;          // closing: 1 cerrándose, 2 minimizándose (animación de salida)
    int desk;                         // escritorio virtual (0..3)
    int snap, rx, ry, rw, rh;         // snap: 0 libre, 1 izquierda, 2 derecha, 3 maximizada; r*: tamaño antes de encajar
    struct anim an;
    void *state;
    int akind;                        // animación: 0 escala, 1 hacia/desde el Dock
    struct anim gan; int ax, ay, aw, ah;   // cambio de tamaño animado (maximizar, encajar): rectángulo de partida
};
extern const struct app apps[APP_COUNT];
void win_open(int app);
void win_close(int app);
void damage(int x, int y, int w, int h);
void damage_win(struct win *w);
extern int screen_w, screen_h;
extern u32 accent;
extern int ui_shift; extern int ui_theme, ui_accent;          // 0 oscuro, 1 claro; color de acento
void ui_set_theme(int theme, int acc);

// ---- Mei (asistente) ----
void mei_answer(const char *question, char *out, int max);
void mei_tick(void);                       // cada segundo: avisos vencidos
int  mei_next(char *out, int max);         // 0 nada, 1 nota, 2 aviso pendiente
void mei_say(const char *text);            // Mei escribe en su chat (si está abierto)
void notify(const char *title, const char *body);
int  mei_item(int i, char *out, int max, u64 *left);
// ---- Ajustes del escritorio (main.c) ----
extern int ui_wallpaper, ui_widgets_on;
void ui_set_wallpaper(int k);
void ui_set_widgets(int on);
void ui_system(int action);
int  calc_eval(const char *expr, char *out, int max);   // cuentas con decimales (apps2.c)                // 0 bloquear, 1 reposo, 2 reiniciar, 3 apagar

// ---- Apps ----
void term_open(struct win *w);
void term_draw(struct win *w, Surf *s, int x, int y, int ww, int hh);
void term_key(struct win *w, int cp, int keycode);
void mon_open(struct win *w);
void mon_draw(struct win *w, Surf *s, int x, int y, int ww, int hh);
void mon_tick(struct win *w); void mon_click(struct win *w, int x, int y);
void mei_open(struct win *w);
void mei_draw(struct win *w, Surf *s, int x, int y, int ww, int hh);
void mei_key(struct win *w, int cp, int keycode);
void about_draw(struct win *w, Surf *s, int x, int y, int ww, int hh);
void *ui_alloc(u64 size);
void files_open(struct win *w); void files_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void files_click(struct win *w, int x, int y); void files_scroll(struct win *w, int d);
void settings_open(struct win *w); void settings_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void settings_click(struct win *w, int x, int y); void settings_key(struct win *w, int cp, int code);
void editor_open(struct win *w); void editor_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void editor_key(struct win *w, int cp, int code); void editor_click(struct win *w, int x, int y); void editor_scroll(struct win *w, int d); void editor_open_node(int node);
void term_click(struct win *w, int x, int y); void term_scroll(struct win *w, int d);
void files_key(struct win *w, int cp, int code);
void music_key(struct win *w, int cp, int code);
void backup_open(struct win *w); void backup_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void backup_click(struct win *w, int x, int y); void backup_scroll(struct win *w, int d); void backup_key(struct win *w, int cp, int code); void backup_auto_tick(void);
void store_open(struct win *w); void store_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void store_click(struct win *w, int x, int y); void store_scroll(struct win *w, int d);
void ttt_open(struct win *w); void ttt_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void ttt_key(struct win *w, int cp, int code); void ttt_click(struct win *w, int x, int y);
void paint_open(struct win *w); void paint_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void paint_key(struct win *w, int cp, int code); void paint_click(struct win *w, int x, int y); void paint_drag(struct win *w, int x, int y);
void snake_open(struct win *w); void snake_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void snake_key(struct win *w, int cp, int code);
void g2048_open(struct win *w); void g2048_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void g2048_key(struct win *w, int cp, int code);
void mines_open(struct win *w); void mines_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void mines_key(struct win *w, int cp, int code); void mines_click(struct win *w, int x, int y);
void blocks_open(struct win *w); void blocks_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void blocks_key(struct win *w, int cp, int code);
void welcome_open(struct win *w); void welcome_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void welcome_key(struct win *w, int cp, int code); void welcome_click(struct win *w, int x, int y);
int app_installed(int a); int games_poll(void); int store_install_by_name(const char *n);
void cal_open(struct win *w); void cal_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void cal_key(struct win *w, int cp, int code); void cal_click(struct win *w, int x, int y); void cal_tick(void); int cal_today(char *out, int max);
void music_open(struct win *w); void music_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void music_click(struct win *w, int x, int y); void music_tick(struct win *w); void music_scroll(struct win *w, int d);
void calc_open(struct win *w); void calc_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void calc_click(struct win *w, int x, int y); void calc_key(struct win *w, int cp, int code);
void clock_open(struct win *w); void clock_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void clock_click(struct win *w, int x, int y); void clock_tick(struct win *w); void clock_key(struct win *w, int cp, int code);
void sol_open(struct win *w); void sol_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void sol_click(struct win *w, int x, int y); void sol_key(struct win *w, int cp, int code);
void viewer_open(struct win *w); void viewer_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void viewer_key(struct win *w, int cp, int code); void viewer_click(struct win *w, int x, int y); void viewer_scroll(struct win *w, int d);
void file_open_node(int node); int viewer_handles(int node); void viewer_open_node(int node); void photos_open_node(int node); void music_open_node(int node);
void photos_open(struct win *w); void photos_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void photos_key(struct win *w, int cp, int code); void photos_click(struct win *w, int x, int y); void photos_scroll(struct win *w, int d); void photos_tick(struct win *w);
void notes_open(struct win *w); void notes_draw(struct win *w, Surf *s, int x, int y, int ww, int hh); void notes_key(struct win *w, int cp, int code); void notes_click(struct win *w, int x, int y); void notes_scroll(struct win *w, int d);
void web_open(struct win *w);
void web_draw(struct win *w, Surf *s, int x, int y, int ww, int hh);
void web_key(struct win *w, int cp, int keycode);
void web_click(struct win *w, int x, int y);
void web_scroll(struct win *w, int d);
void web_hover(struct win *w, int x, int y);
int  web_poll(void);
const char *web_title(void);
void widgets_draw(Surf *s);
void widgets_tick(void);
int  widgets_poll(void);
int  widgets_click(int x, int y);

// Teclas (códigos estándar de Linux)
#define K_ESC 1
#define K_BACKSPACE 14
#define K_TAB 15
#define K_ENTER 28
#define K_UP 103
#define K_DOWN 108
#define K_LEFT 105
#define K_RIGHT 106
#endif
