// Cliente: habla con el servidor "eco" por un canal, mide el IPC y le
// pasa permisos y memoria compartida dentro de los mensajes.
#include "bega.h"
#define H_CANAL 2
int main(void) {
    char buf[256], num[24];
    // 1) Una llamada normal
    const char *m = "hola eco, que tal?";
    u64 n = slen(m);
    for (u64 i = 0; i <= n; i++) buf[i] = m[i];
    i64 r = bega_call(H_CANAL, buf, n);
    print("  [cliente] envio \"hola eco, que tal?\" y me responde \"");
    bega_write(H_CONSOLE, buf, (u64)recv_len(r)); print("\"\n");

    // 2) Benchmark: 20.000 llamadas de ida y vuelta
    enum { N = 20000 };
    u64 t0 = bega_time();
    for (int i = 0; i < N; i++) { buf[0] = 'x'; bega_call(H_CANAL, buf, 1); }
    u64 per = (bega_time() - t0) / N;
    print("  [cliente] IPC ida y vuelta (call + respuesta): ");
    print(fmt_int(num + sizeof num, (i64)per)); print(" ns de media\n");

    // 3) Pasarle un permiso: copia de la consola, solo escritura, transferible
    i64 c = bega_handle_dup(H_CONSOLE, R_WRITE | R_XFER);
    bega_send(H_CANAL, "toma", 4, XFER1(c));
    bega_recv(H_CANAL, buf, sizeof buf);                // su respuesta

    // 4) Memoria compartida: crear un VMO, escribir y pasárselo
    {
        i64 v = bega_vmo_create(H_MEMORY, 4096);
        char *p = bega_vmo_map(v, 1);
        const char *s = "Hola desde la memoria del cliente (sin copias)";
        for (u64 i = 0; i <= slen(s); i++) p[i] = s[i];
        bega_send(H_CANAL, "vmo", 3, XFER1(v));
        bega_recv(H_CANAL, buf, sizeof buf);
    }

    return 0;
}
