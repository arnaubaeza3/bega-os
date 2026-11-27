// Bega OS — entrada y cambio de contexto en ARM64. Creado por Arnau.

.text
// Primer código de Bega. Elegimos SP_EL1 como pila (SPSel = 1): así el
// kernel y sus excepciones usan siempre la pila de la tarea actual, y
// cada tarea tiene la suya.
.global _start
_start:
    msr     spsel, #1
    ldr     x0, =boot_stack_top
    mov     sp, x0
    mov     x29, #0
    bl      kmain
1:  msr     daifset, #0xf
    wfi
    b       1b

// Entrada de los núcleos secundarios: x0 = info, extra_argument en +32
.global ap_entry
ap_entry:
    msr     spsel, #1
    ldr     x1, [x0, #32]       // struct cpu *
    ldr     x2, [x1, #8]        // cpu->boot_sp
    mov     sp, x2
    mov     x29, #0
    mov     x0, x1
    bl      ap_main
2:  msr     daifset, #0xf
    wfi
    b       2b

// void arch_switch(u64 *save_sp /*x0*/, u64 new_sp /*x1*/)
// Solo los registros que la ABI de ARM64 obliga a conservar:
// x19-x28, x29 (frame pointer) y x30 (dirección de retorno).
.global arch_switch
arch_switch:
    sub     sp, sp, #96
    stp     x19, x20, [sp, #0]
    stp     x21, x22, [sp, #16]
    stp     x23, x24, [sp, #32]
    stp     x25, x26, [sp, #48]
    stp     x27, x28, [sp, #64]
    stp     x29, x30, [sp, #80]
    mov     x9, sp
    str     x9, [x0]            // guardar dónde se quedó esta tarea
    mov     sp, x1              // pasar a la pila de la otra
    ldp     x19, x20, [sp, #0]
    ldp     x21, x22, [sp, #16]
    ldp     x23, x24, [sp, #32]
    ldp     x25, x26, [sp, #48]
    ldp     x27, x28, [sp, #64]
    ldp     x29, x30, [sp, #80]
    add     sp, sp, #96
    ret                         // salta a x30: dentro de la otra tarea

// Pila del núcleo 0, con el mismo formato que las demás (hueco de 32 KiB,
// pila en la mitad alta): así la comprobación de desbordamiento de los
// vectores funciona igual para todas.
.bss
.balign 32768
boot_stack:
    .skip 32768
boot_stack_top:
