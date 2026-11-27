// Bega OS — tabla de vectores de excepción de ARM64.
// En ARM no hay una tabla de direcciones como la IDT de x86: hay una
// tabla de CÓDIGO de 16 entradas de 128 bytes (4 tipos x 4 orígenes).
// VBAR_EL1 apunta a ella y la CPU salta a la entrada adecuada.
//
// Marco que guardamos en la pila (38 x 8 bytes):
//   x0..x30 | elr | spsr | esr | far | tipo | sp_el0 | (relleno)

.macro VENTRY type
.balign 0x80
    sub     sp, sp, #(38 * 8)
    stp     x0, x1, [sp, #(0 * 8)]
    mov     x0, #\type
    b       exc_common
.endm

// Versión para excepciones DEL KERNEL: antes de tocar la pila comprueba
// que no se haya desbordado. Todas las pilas del kernel viven en la
// mitad alta de un hueco de 32 KiB, así que en una pila sana el bit 14
// de SP vale 1. Si vale 0, la pila se ha salido por abajo.
// Truco sin memoria ni registros libres: intercambiar SP y x0 con sumas.
.macro VENTRY_K type
.balign 0x80
    sub     sp, sp, #(38 * 8)
    add     sp, sp, x0          // sp = sp + x0
    sub     x0, sp, x0          // x0 = sp original
    tbz     x0, #14, 1f         // bit 14 a 0 -> desbordamiento
    sub     x0, sp, x0          // x0 = x0 original
    sub     sp, sp, x0          // sp = sp original
    stp     x0, x1, [sp, #(0 * 8)]
    mov     x0, #\type
    b       exc_common
1:  mrs     x0, tpidr_el1       // struct cpu *
    ldr     x0, [x0, #16]       // cpu->emergency_sp
    mov     sp, x0
    b       arm_stack_overflow
.endm

.text
.balign 0x800
.global bega_vectors
bega_vectors:
    // Desde EL1 usando SP_EL0
    VENTRY 0; VENTRY 1; VENTRY 2; VENTRY 3
    // Desde EL1 usando SP_EL1 (el caso normal del kernel)
    VENTRY_K 4; VENTRY_K 5; VENTRY_K 6; VENTRY_K 7
    // Desde EL0 (programas de usuario) en 64 bits
    VENTRY 8; VENTRY 9; VENTRY 10; VENTRY 11
    // Desde EL0 en 32 bits
    VENTRY 12; VENTRY 13; VENTRY 14; VENTRY 15
// tipo % 4: 0 = síncrona, 1 = IRQ, 2 = FIQ, 3 = SError

exc_common:
    stp     x2,  x3,  [sp, #(2 * 8)]
    stp     x4,  x5,  [sp, #(4 * 8)]
    stp     x6,  x7,  [sp, #(6 * 8)]
    stp     x8,  x9,  [sp, #(8 * 8)]
    stp     x10, x11, [sp, #(10 * 8)]
    stp     x12, x13, [sp, #(12 * 8)]
    stp     x14, x15, [sp, #(14 * 8)]
    stp     x16, x17, [sp, #(16 * 8)]
    stp     x18, x19, [sp, #(18 * 8)]
    stp     x20, x21, [sp, #(20 * 8)]
    stp     x22, x23, [sp, #(22 * 8)]
    stp     x24, x25, [sp, #(24 * 8)]
    stp     x26, x27, [sp, #(26 * 8)]
    stp     x28, x29, [sp, #(28 * 8)]
    mrs     x1, elr_el1             // dónde estaba la CPU
    stp     x30, x1,  [sp, #(30 * 8)]
    mrs     x1, spsr_el1            // su estado
    mrs     x2, esr_el1             // POR QUÉ saltó la excepción
    stp     x1,  x2,  [sp, #(32 * 8)]
    mrs     x1, far_el1             // dirección que falló (si aplica)
    stp     x1,  x0,  [sp, #(34 * 8)]
    mrs     x1, sp_el0              // pila del programa (si venimos de EL0)
    str     x1, [sp, #(36 * 8)]

    mov     x0, sp
    bl      arm_exception           // a C

    // C puede haber cambiado elr (p. ej. para saltar la instrucción)
    ldp     x30, x1,  [sp, #(30 * 8)]
    msr     elr_el1, x1
    ldr     x1, [sp, #(32 * 8)]
    msr     spsr_el1, x1
    ldr     x1, [sp, #(36 * 8)]
    msr     sp_el0, x1
    ldp     x0,  x1,  [sp, #(0 * 8)]
    ldp     x2,  x3,  [sp, #(2 * 8)]
    ldp     x4,  x5,  [sp, #(4 * 8)]
    ldp     x6,  x7,  [sp, #(6 * 8)]
    ldp     x8,  x9,  [sp, #(8 * 8)]
    ldp     x10, x11, [sp, #(10 * 8)]
    ldp     x12, x13, [sp, #(12 * 8)]
    ldp     x14, x15, [sp, #(14 * 8)]
    ldp     x16, x17, [sp, #(16 * 8)]
    ldp     x18, x19, [sp, #(18 * 8)]
    ldp     x20, x21, [sp, #(20 * 8)]
    ldp     x22, x23, [sp, #(22 * 8)]
    ldp     x24, x25, [sp, #(24 * 8)]
    ldp     x26, x27, [sp, #(26 * 8)]
    ldp     x28, x29, [sp, #(28 * 8)]
    add     sp, sp, #(38 * 8)
    eret                            // volver donde estábamos

// void arch_enter_user(entry, user_sp, kstack_top): primera entrada a EL0
.global arch_enter_user
arch_enter_user:
    mov     sp, x2                  // pila de kernel limpia (la usará al volver)
    msr     sp_el0, x1
    msr     elr_el1, x0
    msr     spsr_el1, xzr           // EL0t, interrupciones activas
    mov     x0, #0
    mov     x1, #0
    mov     x2, #0
    mov     x3, #0
    mov     x4, #0
    mov     x5, #0
    mov     x6, #0
    mov     x7, #0
    mov     x8, #0
    mov     x9, #0
    mov     x10, #0
    mov     x11, #0
    mov     x12, #0
    mov     x13, #0
    mov     x14, #0
    mov     x15, #0
    mov     x16, #0
    mov     x17, #0
    mov     x18, #0
    mov     x19, #0
    mov     x20, #0
    mov     x21, #0
    mov     x22, #0
    mov     x23, #0
    mov     x24, #0
    mov     x25, #0
    mov     x26, #0
    mov     x27, #0
    mov     x28, #0
    mov     x29, #0
    mov     x30, #0
    eret

// ---------------- Copias con memoria de usuario ----------------
// u64 copy_user(dst, src, n): 0 = bien, 1 = dirección de usuario no válida.
// Un fallo dentro de [copy_user_start, copy_user_end) salta a copy_user_fixup.
.global copy_user, copy_user_start, copy_user_end, copy_user_fixup
copy_user:
    cbz     x2, 2f
copy_user_start:
1:  ldrb    w3, [x1], #1
    strb    w3, [x0], #1
    subs    x2, x2, #1
    b.ne    1b
copy_user_end:
2:  mov     x0, #0
    ret
copy_user_fixup:
    mov     x0, #1
    ret
