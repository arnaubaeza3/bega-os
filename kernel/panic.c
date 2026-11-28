// Bega OS — pánico, backtrace y protector de pila. Creado por Arnau.
#include "bega.h"

// ---------- Protector de pila (stack canary) ----------
// El compilador (-fstack-protector-strong) pone este valor secreto en la
// pila de las funciones con arrays, y lo comprueba al salir. Si un
// desbordamiento de buffer lo ha machacado -> pánico, en vez de dejar
// que un atacante tome el control saltando a donde quiera.
// El valor es aleatorio en cada arranque (arch_random).
u64 __stack_chk_guard = 0x595E9FBD94FDA766ull;

__attribute__((noreturn)) void __stack_chk_fail(void) {
    kpanic("Pila corrompida: desbordamiento de buffer detectado (stack canary)");
}

static volatile u32 panicking;

void kpanic_begin(void) {
    arch_irq_save();
    if (__atomic_exchange_n(&panicking, 1, __ATOMIC_SEQ_CST)) arch_halt(); // solo uno
    arch_send_halt_all();                 // parar los demás núcleos
    console_force_unlock();
    console_set_quiet(false);             // un pánico siempre se ve, aunque haya interfaz
    console_clear(0x7F1D1D);
    console_set_color(0xFFFFFF);
    kprintf("\n  *** BEGA KERNEL PANIC ***   (nucleo %u)\n\n", (u64)this_cpu()->id);
}

// Backtrace: seguir la cadena de "frame pointers" para ver qué funciones
// llevaron hasta el error. Cada marco guarda [anterior, dirección de
// retorno]. Las direcciones se traducen a nombres con:
//   llvm-addr2line -f -e build/bega-<arch> <dirección>
void kpanic_backtrace(u64 fp) {
    kprintf("\n  Llamadas (backtrace):\n");
    for (int i = 0; i < 12 && fp; i++) {
        if (fp < 0xffff800000000000ull || (fp & 7)) break;   // fuera del kernel
        u64 *frame = (u64 *)fp;
        if (!frame[1]) break;
        kprintf("    #%u  %p\n", (u64)i, frame[1]);
        if (frame[0] <= fp) break;                             // debe subir por la pila
        fp = frame[0];
    }
}

void kpanic(const char *what) {
    kpanic_begin();
    kprintf("  %s\n", what);
    kpanic_backtrace((u64)__builtin_frame_address(0));
    arch_halt();
}
