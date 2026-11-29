// Bega OS — Bienvenida: una guía corta la primera vez que entras (y luego, desde el lanzador).
// Creado por Arnau.
#include "ui.h"
struct page { int icon; const char *title, *l[4]; };
static const struct page P[] = {
    { 0,  "Te damos la bienvenida a Bega", { "Un sistema operativo hecho desde cero: núcleo, ventanas,", "navegador, sonido y apps, todo escrito a mano.", "Esta guía son 8 pasos cortos. Flechas o los botones para moverte.", "" } },
    { 3,  "Busca y pregunta", { "Ctrl+Espacio (o la tecla Bega) abre el buscador: tus apps recientes,", "las demás, tus archivos por su nombre y cuentas al momento (12*7).", "Ctrl+M abre Mei: «¿qué tiempo hace?», «pon música», «100 km en millas»,", "«añade a la agenda mañana a las 10 dentista»..." } },
    { 3,  "Mei te conoce", { "Dile «recuerda que mi color favorito es el verde» y lo guarda.", "Luego: «¿cuál es mi color favorito?», «¿qué sabes de mí?».", "«Llámame...» para que te salude por tu nombre.", "Todo se queda en tu equipo; «olvida todo» lo borra." } },
    { 1,  "Ventanas y escritorios", { "Arrastra una ventana a un borde para encajarla a media pantalla.", "Alt+Tab cambia de ventana; Ctrl+Alt+flechas, de escritorio (hay 4).", "Clic derecho en el escritorio o en un título: menú con atajos.", "Ctrl+W cierra, Ctrl+T abre la Terminal, Ctrl+C / Ctrl+V copian y pegan." } },
    { 5,  "Navega por internet", { "Bega Web: pestañas, vídeos, marcadores (Ctrl+D), historial (Ctrl+H)", "y buscar en la página (Ctrl+F).", "El candado verde: Bega ha comprobado el certificado hasta una raíz de confianza.", "Si algo no cuadra, te avisa antes de abrir la web." } },
    { 21, "Tus fotos y tus cosas", { "Fotos: todas tus imágenes en una cuadrícula, pase de fotos y fondo.", "Archivos (con Papelera que restaura), Notas, Música, Agenda y Editor.", "La Tienda tiene juegos: Serpiente, 2048, Buscaminas, Bloques y Solitario.", "Todo se guarda en el disco si tu equipo tiene uno." } },
    { 7,  "A tu gusto", { "Ajustes: fondo, tema claro u oscuro, color de acento,", "usuarios, bloqueo automático y Accesibilidad (alto contraste,", "menos movimiento, cursor grande). Centro de control (clic en la hora):", "sonido, no molestar, luz nocturna y capturas." } },
    { 2,  "Para curiosos", { "La Terminal entiende tuberías: «ls | buscar txt > lista.txt».", "Monitor: cada núcleo del procesador y las apps abiertas.", "Ctrl+L bloquea; en la pantalla de bloqueo ves tus avisos y la música.", "¡Disfruta de Bega!" } },
};
#define NP 8
struct wel { int p; };
void welcome_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct wel)); ((struct wel *)w->state)->p = 0; }
void welcome_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct wel *g = w->state; if (!g) return;
    const struct page *p = &P[g->p];
    fill(s, x, y, ww, hh, C_PANEL);
    icon(s, p->icon, x + ww / 2 - 36, y + 34, 72);
    text_c(s, &B24, x + ww / 2, y + 128, p->title, C_TXT);
    for (int i = 0; i < 4; i++) if (p->l[i][0]) text_c(s, &F16, x + ww / 2, y + 180 + i * 26, p->l[i], C_TXT2);
    for (int i = 0; i < NP; i++) rrect(s, x + ww / 2 - NP * 9 + i * 18, y + hh - 92, i == g->p ? 22 : 8, 8, 4, i == g->p ? C_TXT : C_HOVER, 255);
    int by = y + hh - 62;
    if (g->p > 0) { rrect(s, x + 24, by, 120, 38, 19, C_PANEL2, 255); text_c(s, &B16, x + 84, by + 10, "Anterior", C_TXT); }
    rrect(s, x + ww - 144, by, 120, 38, 19, C_TXT, 255); text_c(s, &B16, x + ww - 84, by + 10, g->p == NP - 1 ? "Empezar" : "Siguiente", C_BG);
}
static void go(struct win *w, int d) {
    struct wel *g = w->state; if (!g) return;
    if (d > 0 && g->p == NP - 1) { win_close(APP_WELCOME); return; }
    g->p += d; if (g->p < 0) g->p = 0; if (g->p >= NP) g->p = NP - 1; damage_win(w);
}
void welcome_key(struct win *w, int cp, int code) { (void)cp; if (code == K_RIGHT || code == K_ENTER) go(w, 1); else if (code == K_LEFT) go(w, -1); else if (code == K_ESC) win_close(APP_WELCOME); }
void welcome_click(struct win *w, int x, int y) {
    int ww = w->w - 2, hh = w->h - 38 - 7, by = hh - 62;
    if (y >= by && y < by + 38) { if (x >= 24 && x < 144) go(w, -1); else if (x >= ww - 144 && x < ww - 24) go(w, 1); }
}
