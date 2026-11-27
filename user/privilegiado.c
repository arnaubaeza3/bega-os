// Intenta apagar las interrupciones de la CPU: una instrucción que solo
// puede ejecutar el kernel. Si pudiera, colgaría el ordenador entero.
#include "bega.h"
int main(void) {
    print("  [privilegiado] intento desactivar las interrupciones de la CPU...\n");
#if defined(__x86_64__)
    __asm__ volatile("cli");
#else
    __asm__ volatile("msr daifset, #2");
#endif
    return 0;
}
