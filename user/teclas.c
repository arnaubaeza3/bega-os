// Muestra los eventos de teclado y ratón que le llegan por su canal.
#include "bega.h"
#define H_INPUT 0
#define H_CON   1
struct ev { unsigned short type, code; int value; };
static void out(const char *s) { bega_write(H_CON, s, slen(s)); }
int main(void) {
    struct ev evs[32];
    char num[24];
    for (;;) {
        i64 r = bega_recv(H_INPUT, evs, sizeof evs);
        if (r < 0) return (int)r;
        for (i64 i = 0; i < recv_len(r) / 8; i++) {
            struct ev *e = &evs[i];
            if (e->type == 1 && e->code < 0x100) {
                out("  [teclas] tecla "); out(fmt_int(num + 24, e->code));
                out(e->value ? " pulsada\n" : " soltada\n");
            } else if (e->type == 1) {
                out("  [teclas] boton raton "); out(fmt_int(num + 24, e->code - 0x110));
                out(e->value ? " pulsado\n" : " soltado\n");
            } else if (e->type == 2 || e->type == 3) {
                out(e->type == 2 ? "  [teclas] raton mueve " : "  [teclas] tableta posicion ");
                out(e->code == 0 ? "x=" : "y="); out(fmt_int(num + 24, e->value)); out("\n");
            }
        }
    }
}
