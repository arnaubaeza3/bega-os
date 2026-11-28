// Bega OS — código específico de ARM64. Creado por Arnau.
#include "bega.h"

const char *arch_name(void) { return "aarch64 (ARM64)"; }

// En ARM cada placa pone el puerto serie en un sitio distinto: por ahora
// solo pantalla (se añadirá leyendo la tabla ACPI SPCR).
void arch_serial_putc(char c) { (void)c; }

struct frame { u64 x[31]; u64 elr, spsr, esr, far, type, sp_el0, pad; };

static const char *ec_name(u32 ec) {
    switch (ec) {
    case 0x00: return "Instruccion desconocida o privilegiada";
    case 0x07: return "Uso de FPU/SIMD (no permitido aun a programas)";
    case 0x15: return "Llamada al sistema (SVC)";
    case 0x18: return "Instruccion privilegiada (MSR/MRS)";
    case 0x20: case 0x21: return "Fallo al leer instruccion (page fault)";
    case 0x22: return "PC desalineado";
    case 0x24: case 0x25: return "Fallo de acceso a datos (page fault)";
    case 0x26: return "Pila desalineada";
    case 0x3C: return "Breakpoint (BRK)";
    default:   return "Otra";
    }
}

void arm_irq(void);

void arm_exception(struct frame *f) {
    u32 ec = (f->esr >> 26) & 0x3F, kind = f->type % 4;
    bool from_user = f->type >= 8;
    if (from_user && kind == 0) {
        if (ec == 0x15) {                         // svc: llamada al sistema
            arch_irq_enable();
            f->x[0] = (u64)syscall_dispatch(f->x[8], f->x[0], f->x[1], f->x[2], f->x[3]);
            arch_irq_save();
            return;
        }
        arch_irq_enable();                        // fallo de un PROGRAMA: muere solo él
        proc_kill(ec_name(ec), (ec == 0x24 || ec == 0x20) ? f->far : f->elr);
    }
    extern char copy_user_start[], copy_user_end[], copy_user_fixup[];
    if (!from_user && kind == 0 && (ec == 0x25 || ec == 0x24) &&
        f->elr >= (u64)copy_user_start && f->elr < (u64)copy_user_end) {
        f->elr = (u64)copy_user_fixup;    // puntero malo de un programa: error, no pánico
        return;
    }
    if (kind == 0 && ec == 0x3C) {
        kprintf("[ OK ] Excepcion %s capturada en %p, continuando\n", ec_name(ec), f->elr);
        f->elr += 4;
        return;
    }
    if (kind == 1) { arm_irq(); return; }
    static const char *kinds[] = { "Sincrona", "IRQ", "FIQ", "SError" };
    kpanic_begin();
    if ((ec == 0x24 || ec == 0x25) && kstack_is_guard(f->far))
        kprintf("  DESBORDAMIENTO DE PILA del kernel: se ha tocado la pagina de guarda.\n\n");
    kprintf("  Excepcion %s: %s\n", kinds[kind], ec_name(ec));
    kprintf("  ESR %x  (clase %x)\n\n", f->esr, (u64)ec);
    kprintf("  PC  %p  SPSR %x\n", f->elr, f->spsr);
    kprintf("  FAR %p  (direccion que fallo)\n", f->far);
    kprintf("  X0  %p  X1 %p  X2 %p\n", f->x[0], f->x[1], f->x[2]);
    kprintf("  LR  %p\n", f->x[30]);
    kpanic_backtrace(f->x[29]);
    arch_halt();
}

// Los vectores saltan aquí, ya en la pila de emergencia, si la pila de
// la tarea se ha desbordado.
__attribute__((noreturn)) void arm_stack_overflow(void) {
    u64 far, elr;
    __asm__ volatile("mrs %0, far_el1; mrs %1, elr_el1" : "=r"(far), "=r"(elr));
    kpanic_begin();
    kprintf("  DESBORDAMIENTO DE PILA del kernel detectado en la entrada de excepcion.\n");
    kprintf("  (Sin esta comprobacion, la CPU entraria en un bucle de fallos.)\n\n");
    kprintf("  PC %p   FAR %p\n", elr, far);
    arch_halt();
}

// ================= Seguridad =================
static bool has_pan, has_rndr;

const char *arch_security_report(void) {
    return has_pan ? (has_rndr ? "PXN/UXN WXN PAN RNDR" : "PXN/UXN WXN PAN")
                   : (has_rndr ? "PXN/UXN WXN RNDR" : "PXN/UXN WXN");
}

u64 arch_random(void) {
    if (has_rndr)
        for (int i = 0; i < 10; i++) {
            u64 v, nzcv;
            __asm__ volatile("mrs %0, S3_3_C2_C4_0; mrs %1, nzcv" : "=r"(v), "=r"(nzcv));
            if (!(nzcv & (1ull << 30))) return v;      // Z = 0 -> válido
        }
    u64 z = arch_cycles() + 0x9E3779B97F4A7C15ull;    // splitmix64
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static void security_enable(void) {
    u64 mmfr1, isar0, sctlr;
    __asm__ volatile("mrs %0, id_aa64mmfr1_el1; mrs %1, id_aa64isar0_el1" : "=r"(mmfr1), "=r"(isar0));
    has_pan  = ((mmfr1 >> 20) & 0xF) != 0;
    has_rndr = ((isar0 >> 60) & 0xF) != 0;
    // PAN: el kernel no puede tocar memoria de usuario por accidente
    if (has_pan) __asm__ volatile(".inst 0xd500419f" ::: "memory");   // msr pan, #1
    // WXN: el HARDWARE impone W^X: toda página escribible es no ejecutable
    // Permisos del propio núcleo, fijados por nosotros (no nos fiamos del
    // cargador: Limine dejaba escribible la parte del código más allá de
    // 64 KiB, y con WXN eso la volvía NO ejecutable):
    //   código: solo lectura + ejecutable | datos de solo lectura: ni escribir ni ejecutar
    { extern u64 *vmm_kernel_pte(u64 va); extern char __kernel_start[], __text_end[], __rodata_end[];
      for (u64 va = (u64)__kernel_start; va < (u64)__rodata_end; va += PAGE_SIZE) {
          u64 *e = vmm_kernel_pte(va);
          if (!e || !(*e & 1)) continue;
          *e |= 1ull << 7;                                         // solo lectura
          if (va < (u64)__text_end) *e &= ~(1ull << 53);           // ejecutable por el kernel
          else *e |= 1ull << 53;                                   // rodata: no ejecutable
      }
      __asm__ volatile("dsb ishst; tlbi vmalle1; dsb ish; isb" ::: "memory"); }
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= 1ull << 19 | 1ull << 4;      // WXN + comprobar alineación de la pila de los programas (EL0), como un chip real
    __asm__ volatile("msr sctlr_el1, %0; isb; tlbi vmalle1; dsb nsh; isb" :: "r"(sctlr) : "memory");
}

// ================= Inicialización =================
extern char bega_vectors[];
static struct cpu early_cpu;              // hasta que exista cpus[0]

void arch_init(void) {
    early_cpu.self = &early_cpu;
    __asm__ volatile("msr tpidr_el1, %0" :: "r"(&early_cpu));
    __asm__ volatile("msr vbar_el1, %0; isb" :: "r"(bega_vectors));
}

void arm_ttbr0_setup(void);

void arch_cpu_init(struct cpu *c) {
    c->self = c;
    if (!c->emergency_sp) c->emergency_sp = kstack_alloc();
    __asm__ volatile("msr tpidr_el1, %0" :: "r"(c));
    __asm__ volatile("msr vbar_el1, %0; isb" :: "r"(bega_vectors));
    security_enable();
    { extern void arch_mair_nc(void); arch_mair_nc(); }      // vídeo rápido (write-combining)
    arm_ttbr0_setup();
    // Los programas pueden leer el contador de tiempo (sin syscall)
    __asm__ volatile("msr cntkctl_el1, %0" :: "r"(2ull));
    // FPU/SIMD: permitida a los programas. El núcleo no la usa, y en cada cambio de
    // tarea guarda y repone los registros de cada programa (nadie ve restos de otro).
    __asm__ volatile("msr cpacr_el1, %0; isb" :: "r"(3ull << 20));
}

void arch_init_syscalls(void) { }
void arch_input_init(void) { }           // en ARM la entrada llega por virtio-input (PCI)
void arch_set_kstack(u64 top) { this_cpu()->kstack_top = top; }

// PAN: el kernel solo toca memoria de usuario con PAN apagado a propósito
void arch_user_access(bool allow) {
    if (!has_pan) return;
    if (allow) __asm__ volatile(".inst 0xd500409f" ::: "memory");   // msr pan, #0
    else       __asm__ volatile(".inst 0xd500419f" ::: "memory");   // msr pan, #1
}

void arch_start_ap(void *mp_info, struct cpu *c) {
    struct { u32 pid, res1; u64 mpidr, res; void *goto_addr; u64 extra; } *info = mp_info;
    extern void ap_entry(void);
    info->extra = (u64)c;
    __asm__ volatile("dsb sy" ::: "memory");
    __atomic_store_n(&info->goto_addr, (void *)ap_entry, __ATOMIC_SEQ_CST);
}

void arch_breakpoint(void) { __asm__ volatile("brk #0"); }
void arch_cpu_relax(void) { __asm__ volatile("yield"); }

u64 arch_cycles(void) {
    u64 v;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

u64 arch_irq_save(void) {
    u64 f; __asm__ volatile("mrs %0, daif; msr daifset, #2" : "=r"(f) :: "memory");
    return f;
}
void arch_irq_restore(u64 f) { if (!(f & (1 << 7))) __asm__ volatile("msr daifclr, #2" ::: "memory"); }
void arch_irq_enable(void) { __asm__ volatile("msr daifclr, #2" ::: "memory"); }
void arch_wait(void) { __asm__ volatile("wfi; msr daifclr, #2; isb; msr daifset, #2" ::: "memory"); }

u64 arch_stack_init(u64 top, void (*entry)(void)) {
    u64 *sp = (u64 *)top - 12;
    for (int i = 0; i < 12; i++) sp[i] = 0;
    sp[11] = (u64)entry;
    return (u64)sp;
}

void arch_halt(void) { for (;;) __asm__ volatile("msr daifset, #0xf; wfi"); }

// ================= Apagar / reiniciar =================
// PSCI: la interfaz estándar de ARM para hablar con el firmware. Según la
// tabla ACPI FADT se llama con "hvc" (hipervisor) o "smc" (monitor seguro).
void arch_power(bool reboot) {
    u64 fn = reboot ? 0x84000009ull : 0x84000008ull;      // SYSTEM_RESET / SYSTEM_OFF
    u8 *fadt = acpi_find("FACP");
    bool hvc = fadt && (*(u16 *)(fadt + 129) & 2);
    register u64 x0 __asm__("x0") = fn;
    if (hvc) __asm__ volatile("hvc #0" : "+r"(x0) :: "memory");
    else     __asm__ volatile("smc #0" : "+r"(x0) :: "memory");
    arch_halt();
}

// Reloj de tiempo real PL031 (el de la máquina "virt" de QEMU y UTM)
u64 arch_rtc_epoch(void) {
    static volatile u32 *rtc;
    if (!rtc) rtc = vmm_map_phys(0x09010000, PAGE_SIZE, VMM_DEVICE);
    u32 id = rtc[0xFE0 / 4] & 0xFF;               // PrimeCell ID: 0x31 = PL031
    return id == 0x31 ? rtc[0] : 0;
}
