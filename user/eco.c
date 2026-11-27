// Servidor "eco": recibe mensajes por su canal y responde.
// NO tiene permiso para escribir en pantalla... hasta que alguien se lo
// pase dentro de un mensaje.
#include "bega.h"
#define H_CANAL 0
int main(void) {
    char buf[256];
    i64 console = -1;
    for (;;) {
        i64 r = bega_recv(H_CANAL, buf, sizeof buf);
        if (r < 0) return (int)r;                       // canal cerrado: fin
        i64 n = recv_len(r), h = recv_handle(r);
        if (h >= 0 && console < 0 && bega_write(h, "", 0) >= 0) {
            console = h;                                // ¡me han dado la consola!
            const char *t = "  [eco] Me han pasado el permiso de la consola en un mensaje: ya puedo escribir!\n";
            bega_write(console, t, slen(t));
        } else if (h >= 0) {                            // un VMO: memoria compartida
            const char *mem = bega_vmo_map(h, 0);
            if ((i64)mem > 0 && console >= 0) {
                const char *t = "  [eco] Leo la memoria compartida que me han pasado: \"";
                bega_write(console, t, slen(t));
                bega_write(console, mem, slen(mem));
                bega_write(console, "\"\n", 2);
            }
        }
        for (i64 i = 0; i < n; i++) if (buf[i] >= 'a' && buf[i] <= 'z') buf[i] -= 32;   // a mayúsculas
        bega_send(H_CANAL, buf, (u64)n, 0);
    }
}
