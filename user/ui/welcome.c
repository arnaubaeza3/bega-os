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
    { 21, "Tus fotos y tus cosas", { "Fotos: todas tus imágenes en una cuadrícula, pase de fotos y fondo.", "Archivos (con Papelera que restaura), Notas, Música, Agenda y Editor.", "La Tienda tiene juegos y apps: Tres en raya, Pizarra, Serpiente, 2048...", "Todo se guarda en el disco, con una copia de seguridad cada día (app Copias)." } },
    { 7,  "A tu gusto", { "Ajustes: fondo, tema claro, oscuro o automático (según la hora), acento,", "usuarios, bloqueo automático y Accesibilidad (alto contraste,", "menos movimiento, cursor grande). Centro de control (clic en la hora):", "red, sonido, brillo, no molestar, luz nocturna y avisos agrupados." } },
    { 2,  "Para curiosos", { "La Terminal entiende tuberías: «ls | buscar txt > lista.txt».", "Monitor: cada núcleo del procesador y las apps abiertas.", "Ctrl+L bloquea; en la pantalla de bloqueo ves tus avisos y la música.", "¡Disfruta de Bega!" } },
};
// Novedades de Bega 2.0: salen una vez al actualizar (y cuando se lo pides a Mei: «¿qué hay de nuevo?»)
static const struct page NV[] = {
    { 0,  "Esto es Bega 2.0", { "Desde la 1.0 han cambiado muchas cosas: un navegador de verdad,", "Mei con otra cara, animaciones con física, tienda, copias de seguridad...", "Te lo contamos en 8 páginas. Flechas o los botones para moverte.", "" } },
    { 5,  "Un navegador como los grandes", { "Bega Web ejecuta WebAssembly, módulos de JavaScript, WebSocket y canvas 2D,", "todo con código propio. YouTube con sus controles, Notion, Wikipedia,", "el Campus Virtual o GitHub se ven casi como en Chrome.", "Y las webs siguen tu tema claro u oscuro." } },
    { 3,  "Mei, con otra cara", { "Una esfera de luz que respira mientras escucha y late al pensar.", "Respuestas cortas y grandes en el centro. Entiende «eh», «oye», «porfa»", "y los números con letra. Si no sabe algo, lo busca en la web.", "Prueba: «instala tres en raya», «pon el brillo al 60», «haz una copia»." } },
    { 1,  "Todo se mueve mejor", { "Ventanas con física de muelle: abrir, minimizar al Dock, maximizar,", "cambiar de escritorio. Pantalla de entrada nueva, con fondo de cristal", "y un reloj grande. Interfaz a 144 Hz y el navegador en su propio hilo,", "así que la pantalla no se congela mientras carga una web." } },
    { 13, "Tienda nueva", { "Destacado, Juegos, Herramientas y De serie. «Obtener» instala en un momento", "y las apps que vienen de serie ahora también se pueden quitar.", "Nuevas: Tres en raya (no pierde nunca) y Pizarra para dibujar.", "" } },
    { 7,  "Claro de día, oscuro de noche", { "El tema puede cambiar solo según la hora, con un fundido suave.", "Centro de control nuevo (clic en la hora del Dock): red, no molestar,", "sonido, luz nocturna, brillo y volumen. Los avisos de la misma app", "se agrupan y se despliegan con un clic." } },
    { 24, "Tus archivos, a salvo", { "La app Copias guarda una copia de todo cada día, hasta 7.", "Recupera un archivo suelto, o vuelve a como estaba todo un día", "(antes de hacerlo, Bega guarda cómo estaba por si te arrepientes).", "" } },
    { 2,  "Más rápido y más sólido", { "Bega arranca hasta 4 veces más rápido y, al entrar, tus ventanas", "vuelven a estar donde las dejaste. Revisado con AddressSanitizer:", "sin fugas ni fallos de memoria en el navegador ni en WebAssembly.", "¡Gracias por usar Bega!" } },
};
#define NP 8
int welcome_mode;                                       // 0 guía de bienvenida, 1 novedades de la 2.0
struct wel { int p, mode; };
void welcome_open(struct win *w) { if (!w->state) w->state = ui_alloc(sizeof(struct wel)); struct wel *g = w->state; if (g) { g->p = 0; g->mode = welcome_mode; } welcome_mode = 0; }
void welcome_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct wel *g = w->state; if (!g) return;
    if (welcome_mode) { g->mode = welcome_mode; g->p = 0; welcome_mode = 0; }   // ya estaba abierta y se piden las novedades
    const struct page *p = g->mode ? &NV[g->p] : &P[g->p];
    fill(s, x, y, ww, hh, C_PANEL);
    icon(s, p->icon, x + ww / 2 - 36, y + 34, 72);
    text_c(s, &B24, x + ww / 2, y + 128, p->title, C_TXT);
    for (int i = 0; i < 4; i++) if (p->l[i][0]) text_c(s, &F16, x + ww / 2, y + 180 + i * 26, p->l[i], C_TXT2);
    for (int i = 0; i < NP; i++) rrect(s, x + ww / 2 - NP * 9 + i * 18, y + hh - 92, i == g->p ? 22 : 8, 8, 4, i == g->p ? C_TXT : C_HOVER, 255);
    int by = y + hh - 62;
    if (g->mode) text_c(s, &F16, x + ww / 2, y + 12, "Novedades", C_TXT3);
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
