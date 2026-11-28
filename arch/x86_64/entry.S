// Bega OS — entrada y cambio de contexto en x86_64. Creado por Arnau.

.text
// Primer código de Bega: ponemos NUESTRA pila (64 KiB) y saltamos a C.
.global _start
_start:
    lea     boot_stack_top(%rip), %rsp
    xor     %ebp, %ebp
    call    kmain
1:  cli
    hlt
    jmp     1b

// Entrada de los núcleos secundarios. Limine llama a ap_entry(info) y
// en info->extra_argument (desplazamiento 24) va nuestra struct cpu.
.global ap_entry
ap_entry:
    mov     24(%rdi), %rax      // struct cpu *
    mov     8(%rax), %rsp       // cpu->boot_sp
    xor     %ebp, %ebp
    mov     %rax, %rdi
    call    ap_main
2:  cli
    hlt
    jmp     2b

// void arch_switch(u64 *save_sp /*rdi*/, u64 new_sp /*rsi*/)
//
// Cambio de contexto. Como es una LLAMADA a función, el compilador ya
// ha guardado los registros "volátiles" (rax, rcx, rdx, rsi, rdi,
// r8-r11). Solo hay que guardar los 6 que la ABI dice que debe
// conservar quien es llamado. Menos registros = cambio más rápido.
.global arch_switch
arch_switch:
    push    %rbp
    push    %rbx
    push    %r12
    push    %r13
    push    %r14
    push    %r15
    mov     %rsp, (%rdi)        // guardar dónde se quedó esta tarea
    mov     %rsi, %rsp          // pasar a la pila de la otra
    pop     %r15
    pop     %r14
    pop     %r13
    pop     %r12
    pop     %rbx
    pop     %rbp
    ret                         // "volver" dentro de la otra tarea

// ---------------- FPU / SSE de los programas ----------------
// void arch_fpu_save(void *area /*rdi*/), arch_fpu_restore(void *area): 512 bytes alineados a 16
.global arch_fpu_save
arch_fpu_save:
    fxsave64 (%rdi)
    ret
.global arch_fpu_restore
arch_fpu_restore:
    fxrstor64 (%rdi)
    ret
// void arch_fpu_init_state(void *area): estado inicial limpio (redondeo al más cercano)
.global arch_fpu_init_state
arch_fpu_init_state:
    fninit
    sub     $8, %rsp
    movl    $0x1F80, (%rsp)
    ldmxcsr (%rsp)
    add     $8, %rsp
    fxsave64 (%rdi)
    ret

// ---------------- Llamadas al sistema ----------------
// ABI de Bega en x86: rax = número, rdi/rsi/rdx/r10 = argumentos,
// rax = resultado. rcx y r11 los usa la CPU (dirección y flags de vuelta).
.global syscall_entry
syscall_entry:
    swapgs                          // GS -> struct cpu del kernel
    mov     %rsp, %gs:32            // guardar pila de usuario
    mov     %gs:24, %rsp            // pila de kernel de esta tarea
    pushq   %gs:32
    push    %rcx                    // RIP de vuelta
    push    %r11                    // RFLAGS de vuelta
    push    %rbx                    // alinear a 16 (y conservarlo)
    sti                             // las syscalls se pueden interrumpir
    // syscall_dispatch(num, a0, a1, a2, a3): reordenar a la ABI de C
    mov     %r10, %r8               // a3
    mov     %rdx, %rcx              // a2
    mov     %rsi, %rdx              // a1
    mov     %rdi, %rsi              // a0
    mov     %rax, %rdi              // num
    call    syscall_dispatch
    cli
    pop     %rbx
    pop     %r11
    pop     %rcx
    pop     %rsp                    // pila de usuario
    // No devolver basura del kernel en los registros: fuga de información
    xor     %edx, %edx
    xor     %esi, %esi
    xor     %edi, %edi
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    xor     %r10d, %r10d
    swapgs
    sysretq

// ---------------- Copias con memoria de usuario ----------------
// u64 copy_user(dst, src, n): 0 = bien, 1 = la dirección de usuario no era válida.
// Si la copia provoca un fallo de página, el manejador ve que el fallo
// ocurrió DENTRO de [copy_user_start, copy_user_end) y, en vez de un
// pánico, continúa en copy_user_fixup, que devuelve error. (Técnica de
// Linux: "exception table". Más rápido que comprobar página a página.)
.global copy_user, copy_user_start, copy_user_end, copy_user_fixup
copy_user:
    mov     %rdx, %rcx
copy_user_start:
    rep movsb
copy_user_end:
    xor     %eax, %eax
    ret
copy_user_fixup:
    mov     $1, %eax
    ret

// void arch_enter_user(entry, user_sp, kstack_top): primera entrada
.global arch_enter_user
arch_enter_user:
    mov     %rdx, %rsp              // pila de kernel limpia
    pushq   $0x1B                   // SS usuario (0x18 | 3)
    push    %rsi                    // RSP usuario
    pushq   $0x202                  // RFLAGS: interrupciones activas
    pushq   $0x23                   // CS usuario (0x20 | 3)
    push    %rdi                    // RIP = entrada del programa
    xor     %eax, %eax
    xor     %ebx, %ebx
    xor     %ecx, %ecx
    xor     %edx, %edx
    xor     %esi, %esi
    xor     %edi, %edi
    xor     %ebp, %ebp
    xor     %r8d, %r8d
    xor     %r9d, %r9d
    xor     %r10d, %r10d
    xor     %r11d, %r11d
    xor     %r12d, %r12d
    xor     %r13d, %r13d
    xor     %r14d, %r14d
    xor     %r15d, %r15d
    swapgs                          // GS de usuario
    iretq

.bss
.balign 16
boot_stack:
    .skip 65536
boot_stack_top:
