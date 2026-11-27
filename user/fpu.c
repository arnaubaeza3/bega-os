// Intenta usar la FPU (prohibida a los programas hasta que Bega guarde
// sus registros entre procesos: si no, podría leer restos de otro).
#include "bega.h"
int main(void) {
    print("  [fpu] intento usar la FPU...\n");
#if defined(__x86_64__)
    __asm__ volatile("fldz");
#else
    __asm__ volatile(".inst 0x9e6703e0");   // fmov d0, xzr (codificada a mano)
#endif
    return 0;
}
