// Un programa malicioso que intenta saltarse las protecciones de Bega.
#include "bega.h"
static void check(const char *what, i64 r) {
    print("  [intruso] "); print(what); print(" -> "); print(err_name(r)); print("\n");
}
int main(void) {
    // 1) Copiar el handle de la consola quitándole el permiso de escribir,
    //    y luego intentar escribir con la copia
    i64 h = bega_handle_dup(H_CONSOLE, R_READ);
    check("escribir con una copia SIN permiso de escritura", bega_write(h, "x", 1));
    // 2) Intentar AMPLIAR permisos: copia de la copia pidiendo escritura
    check("ampliar permisos de una copia", bega_handle_dup(h, R_READ | R_WRITE | R_DUP));
    // 3) Usar un handle que nunca le dieron
    check("usar un handle inventado (7)", bega_write(7, "x", 1));
    // 4) Pedir más memoria de la que permite su cuota (64 KiB)
    i64 m = bega_mem_alloc(H_MEMORY, 32768);
    check("pedir 32 KiB de memoria", m > 0 ? 0 : m);
    check("pedir otros 64 KiB (supera la cuota)", bega_mem_alloc(H_MEMORY, 65536));
    // 5) Pedir al kernel que imprima SU PROPIA memoria (robar secretos)
    check("leer memoria del kernel via syscall", bega_write(H_CONSOLE, (const char *)0xffffffff80000000ul, 16));
    // 6) Pasar un puntero a memoria que no existe (el kernel no debe caerse)
    check("pasar un puntero a memoria inexistente", bega_write(H_CONSOLE, (const char *)0x1000, 16));
    // 7) Leer la memoria del kernel directamente
    print("  [intruso] y ahora leo la memoria del kernel directamente...\n");
    volatile u64 *kernel = (volatile u64 *)0xffffffff80000000ul;
    return (int)*kernel;
}
