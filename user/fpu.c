// Usa la FPU: Bega guarda y repone sus registros en cada cambio de proceso,
// así que ningún programa puede leer restos de otro.
#include "bega.h"
int main(void) {
    print("  [fpu] uso la FPU (sus registros se guardan entre procesos)...\n");
#if defined(__x86_64__)
    __asm__ volatile("fldz; fstp %st(0)");
#else
    __asm__ volatile(".inst 0x9e6703e0");   // fmov d0, xzr (codificada a mano)
#endif
    print("  [fpu] bien\n");
    return 0;
}
