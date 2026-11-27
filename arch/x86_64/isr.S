// Bega OS — puntos de entrada de interrupciones en x86_64.
// Cuando llega una interrupción, la CPU guarda RIP, CS, RFLAGS, RSP
// y SS y salta aquí. Nosotros guardamos el resto de registros, para
// que el código interrumpido no note nada, y llamamos a C.

.macro ISR_NOERR n          // la CPU no apila código de error: ponemos 0
isr\n:
    pushq $0
    pushq $\n
    jmp isr_common
.endm
.macro ISR_ERR n            // la CPU ya apiló un código de error
isr\n:
    pushq $\n
    jmp isr_common
.endm

.text
ISR_NOERR 0;  ISR_NOERR 1;  ISR_NOERR 2;  ISR_NOERR 3
ISR_NOERR 4;  ISR_NOERR 5;  ISR_NOERR 6;  ISR_NOERR 7
ISR_ERR   8;  ISR_NOERR 9;  ISR_ERR   10; ISR_ERR   11
ISR_ERR   12; ISR_ERR   13; ISR_ERR   14; ISR_NOERR 15
ISR_NOERR 16; ISR_ERR   17; ISR_NOERR 18; ISR_NOERR 19
ISR_NOERR 20; ISR_ERR   21; ISR_NOERR 22; ISR_NOERR 23
ISR_NOERR 24; ISR_NOERR 25; ISR_NOERR 26; ISR_NOERR 27
ISR_NOERR 28; ISR_ERR   29; ISR_ERR   30; ISR_NOERR 31
// 32-47: interrupciones de hardware (IRQ 0-15 del PIC)
ISR_NOERR 32; ISR_NOERR 33; ISR_NOERR 34; ISR_NOERR 35
ISR_NOERR 36; ISR_NOERR 37; ISR_NOERR 38; ISR_NOERR 39
ISR_NOERR 40; ISR_NOERR 41; ISR_NOERR 42; ISR_NOERR 43
ISR_NOERR 44; ISR_NOERR 45; ISR_NOERR 46; ISR_NOERR 47

isr_common:
    // Si venimos de modo usuario (CS con nivel 3), cambiar GS al del kernel
    testb $3, 24(%rsp)
    jz 1f
    swapgs
1:  push %rax; push %rbx; push %rcx; push %rdx; push %rsi; push %rdi; push %rbp
    push %r8;  push %r9;  push %r10; push %r11; push %r12; push %r13; push %r14; push %r15
    cld                         // la ABI de C exige dirección de copia hacia delante
    mov %rsp, %rdi              // 1er argumento: puntero a los registros guardados
    call x86_interrupt
    pop %r15; pop %r14; pop %r13; pop %r12; pop %r11; pop %r10; pop %r9; pop %r8
    pop %rbp; pop %rdi; pop %rsi; pop %rdx; pop %rcx; pop %rbx; pop %rax
    add $16, %rsp               // quitar nº de vector y código de error
    testb $3, 8(%rsp)           // ¿volvemos a modo usuario?
    jz 2f
    swapgs
2:  iretq                       // volver exactamente donde estábamos

// Tabla con la dirección de cada entrada, para rellenar la IDT desde C
.section .rodata
.global isr_table
isr_table:
.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47
    .quad isr\n
.endr
