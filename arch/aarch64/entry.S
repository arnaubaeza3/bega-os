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

.arch_extension fp
.arch_extension simd
// ---------------- FPU / NEON de los programas ----------------
// void arch_fpu_save(void *area /*x0*/), arch_fpu_restore(void *area): 32 registros q + FPCR/FPSR
.global arch_fpu_save
arch_fpu_save:
    stp     q0, q1, [x0, #0]
    stp     q2, q3, [x0, #32]
    stp     q4, q5, [x0, #64]
    stp     q6, q7, [x0, #96]
    stp     q8, q9, [x0, #128]
    stp     q10, q11, [x0, #160]
    stp     q12, q13, [x0, #192]
    stp     q14, q15, [x0, #224]
    stp     q16, q17, [x0, #256]
    stp     q18, q19, [x0, #288]
    stp     q20, q21, [x0, #320]
    stp     q22, q23, [x0, #352]
    stp     q24, q25, [x0, #384]
    stp     q26, q27, [x0, #416]
    stp     q28, q29, [x0, #448]
    stp     q30, q31, [x0, #480]
    mrs     x9, fpcr
    mrs     x10, fpsr
    add     x11, x0, #512
    stp     x9, x10, [x11]
    ret
.global arch_fpu_restore
arch_fpu_restore:
    ldp     q0, q1, [x0, #0]
    ldp     q2, q3, [x0, #32]
    ldp     q4, q5, [x0, #64]
    ldp     q6, q7, [x0, #96]
    ldp     q8, q9, [x0, #128]
    ldp     q10, q11, [x0, #160]
    ldp     q12, q13, [x0, #192]
    ldp     q14, q15, [x0, #224]
    ldp     q16, q17, [x0, #256]
    ldp     q18, q19, [x0, #288]
    ldp     q20, q21, [x0, #320]
    ldp     q22, q23, [x0, #352]
    ldp     q24, q25, [x0, #384]
    ldp     q26, q27, [x0, #416]
    ldp     q28, q29, [x0, #448]
    ldp     q30, q31, [x0, #480]
    add     x11, x0, #512
    ldp     x9, x10, [x11]
    msr     fpcr, x9
    msr     fpsr, x10
    ret
.global arch_fpu_init_state
arch_fpu_init_state:
    mov     x9, #0
    mov     x10, #64
1:  str     xzr, [x0, x9]
    add     x9, x9, #8
    subs    x10, x10, #1
    b.ne    1b
    add     x11, x0, #512
    stp     xzr, xzr, [x11]
    ret

// Pila del núcleo 0, con el mismo formato que las demás (hueco de 32 KiB,
// pila en la mitad alta): así la comprobación de desbordamiento de los
// vectores funciona igual para todas.
.bss
.balign 32768
boot_stack:
    .skip 32768
boot_stack_top:
