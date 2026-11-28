// Bega OS — código específico de x86_64 (PCs Intel/AMD). Creado por Arnau.
#include "bega.h"

static inline void outb(u16 port, u8 v) { __asm__ volatile("outb %0, %1" :: "a"(v), "Nd"(port)); }
static inline u8 inb(u16 port) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }
static inline void io_wait(void) { outb(0x80, 0); }

static u64 rdmsr(u32 msr) {
    u32 lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((u64)hi << 32) | lo;
}
static void wrmsr(u32 msr, u64 v) {
    __asm__ volatile("wrmsr" :: "c"(msr), "a"((u32)v), "d"((u32)(v >> 32)));
}
static void cpuid(u32 leaf, u32 sub, u32 r[4]) {
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

const char *arch_name(void) { return "x86_64"; }
static volatile bool smp_active;

// ================= Puerto serie COM1 =================
#define COM1 0x3F8
static void serial_init(void) {
    outb(COM1 + 1, 0x00); outb(COM1 + 3, 0x80); outb(COM1 + 0, 0x01);
    outb(COM1 + 1, 0x00); outb(COM1 + 3, 0x03); outb(COM1 + 2, 0xC7);
}
void arch_serial_putc(char c) {
    for (int i = 0; i < 100000 && !(inb(COM1 + 5) & 0x20); i++) { }
    outb(COM1, (u8)c);
}

// ================= GDT + TSS por núcleo =================
// La TSS en 64 bits sirve para una cosa clave: las pilas IST. Son pilas
// de emergencia a las que la CPU salta SÍ O SÍ para ciertas excepciones.
// Si la pila de una tarea se desborda, el fallo no puede usar esa misma
// pila (está rota): sin IST, la CPU se reiniciaría (triple fault). Con
// IST, saltamos a una pila sana y mostramos un pánico claro.
struct __attribute__((packed)) tss {
    u32 res0; u64 rsp[3]; u64 res1; u64 ist[7]; u64 res2; u16 res3, iomap;
};
// Orden exigido por syscall/sysret: kernel código, kernel datos,
// usuario datos, usuario código.
//   0x00 nulo | 0x08 código kernel | 0x10 datos kernel
//   0x18 datos usuario | 0x20 código usuario | 0x28 TSS (2 entradas)
struct percpu_x86 {
    u64 gdt[7] __attribute__((aligned(16)));
    struct tss tss;
};
static struct percpu_x86 px[MAX_CPUS];

static void gdt_load(u64 *gdt, u16 entries, bool with_tss) {
    struct __attribute__((packed)) { u16 limit; u64 base; } gdtr = { entries * 8 - 1, (u64)gdt };
    __asm__ volatile(
        "lgdt %0\n"
        "mov $0x10, %%ax\n mov %%ax, %%ds\n mov %%ax, %%es\n mov %%ax, %%ss\n"
        "xor %%ax, %%ax\n mov %%ax, %%fs\n mov %%ax, %%gs\n"
        "pushq $0x08\n lea 1f(%%rip), %%rax\n pushq %%rax\n lretq\n"
        "1:" :: "m"(gdtr) : "rax", "memory");
    if (with_tss) __asm__ volatile("ltr %w0" :: "r"(0x28));
}

// Descriptores con el bit "accessed" ya puesto: la CPU no tiene que
// escribirlos (y pueden estar en memoria de solo lectura).
#define GDT_CODE 0x00AF9B000000FFFFull
#define GDT_DATA 0x00CF93000000FFFFull
#define GDT_UDATA 0x00CFF3000000FFFFull   // DPL 3 = modo usuario
#define GDT_UCODE 0x00AFFB000000FFFFull
static u64 boot_gdt[3] = { 0, GDT_CODE, GDT_DATA };

// ================= IDT =================
struct __attribute__((packed)) idt_entry {
    u16 off_lo, sel; u8 ist, attr; u16 off_mid; u32 off_hi, zero;
};
static struct idt_entry idt[48] __attribute__((aligned(16)));
extern const u64 isr_table[48];

static void idt_build(void) {
    for (int i = 0; i < 48; i++) {
        u64 a = isr_table[i];
        idt[i] = (struct idt_entry){ (u16)a, 0x08, 0, 0x8E, (u16)(a >> 16), (u32)(a >> 32), 0 };
    }
    idt[8].ist = 1;                    // doble fallo -> pila de emergencia
    idt[2].ist = 1;                    // NMI -> pila de emergencia
}
static void idt_load(void) {
    struct __attribute__((packed)) { u16 limit; u64 base; } idtr = { sizeof idt - 1, (u64)idt };
    __asm__ volatile("lidt %0" :: "m"(idtr));
}

// PIC 8259 antiguo: lo remapeamos (para que no choque con las
// excepciones) y lo dejamos mudo. Usamos el APIC.
static void pic_disable(void) {
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();
    outb(0x21, 32);   io_wait(); outb(0xA1, 40);   io_wait();
    outb(0x21, 4);    io_wait(); outb(0xA1, 2);    io_wait();
    outb(0x21, 1);    io_wait(); outb(0xA1, 1);    io_wait();
    outb(0x21, 0xFF); outb(0xA1, 0xFF);
}

// ================= Protecciones de seguridad de la CPU =================
static bool has_smep, has_smap, has_umip, has_rdrand;

static void security_enable(void) {
    u32 r[4];
    cpuid(1, 0, r);  has_rdrand = r[2] & (1u << 30);
    cpuid(7, 0, r);
    has_smep = r[1] & (1u << 7);
    has_smap = r[1] & (1u << 20);
    has_umip = r[2] & (1u << 2);
    u64 cr4; __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ull << 9) | (1ull << 10);   // OSFXSR + OSXMMEXCPT: SSE para los programas
    if (has_smep) cr4 |= 1ull << 20;   // SMEP: el kernel no ejecuta código de usuario
    if (has_smap) cr4 |= 1ull << 21;   // SMAP: el kernel no toca memoria de usuario sin querer
    if (has_umip) cr4 |= 1ull << 11;   // UMIP: los programas no leen tablas del kernel
    __asm__ volatile("mov %0, %%cr4" :: "r"(cr4));
    u64 cr0; __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    // WP: respetar "solo lectura" también en el kernel.
    // FPU/SSE: permitida a los programas (MP=1, EM=0, TS=0). El núcleo no la usa, y en cada
    // cambio de tarea guarda y repone los registros de cada programa (sin fugas entre ellos).
    cr0 = (cr0 | (1ull << 16) | (1ull << 1)) & ~((1ull << 2) | (1ull << 3));
    __asm__ volatile("mov %0, %%cr0" :: "r"(cr0));
}

const char *arch_security_report(void) {
    static char buf[96];
    char *p = buf;
    const char *items[] = { "NX", has_smep ? "SMEP" : 0, has_smap ? "SMAP" : 0,
                            has_umip ? "UMIP" : 0, "WP", has_rdrand ? "RDRAND" : 0 };
    for (unsigned i = 0; i < sizeof items / sizeof *items; i++) {
        if (!items[i]) continue;
        if (p != buf) *p++ = ' ';
        for (const char *s = items[i]; *s; ) *p++ = *s++;
    }
    *p = 0;
    return buf;
}

// Entropía: RDRAND (generador hardware) si existe; si no, mezclamos el
// contador de ciclos (peor, pero distinto en cada arranque).
u64 arch_random(void) {
    if (has_rdrand)
        for (int i = 0; i < 10; i++) {
            u64 v; u8 ok;
            __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok));
            if (ok) return v;
        }
    u64 z = arch_cycles() + 0x9E3779B97F4A7C15ull;          // splitmix64
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// ================= APIC local: reloj e interrupciones entre núcleos =================
#define LAPIC_ID      0x020
#define LAPIC_EOI     0x0B0
#define LAPIC_SVR     0x0F0
#define LAPIC_TPR     0x080
#define LAPIC_ICR_LO  0x300
#define LAPIC_ICR_HI  0x310
#define LAPIC_LVT_TMR 0x320
#define LAPIC_INIT    0x380
#define LAPIC_CUR     0x390
#define LAPIC_DIV     0x3E0
#define VEC_TIMER     32
#define VEC_RESCHED   33
#define VEC_TLB       34
#define VEC_HALT      35
#define VEC_SPURIOUS  47

static volatile u32 *lapic;
static u64 tsc_mult, lapic_mult;

static inline void lapic_w(u32 reg, u32 v) { lapic[reg / 4] = v; }
static inline u32  lapic_r(u32 reg) { return lapic[reg / 4]; }

static void calibrate(void) {
    outb(0x61, (inb(0x61) & 0xFD) | 1);
    outb(0x43, 0xB0);
    outb(0x42, 11932 & 0xFF); outb(0x42, 11932 >> 8);        // 10 ms
    u8 v = inb(0x61) & 0xFE; outb(0x61, v); outb(0x61, v | 1);
    lapic_w(LAPIC_INIT, 0xFFFFFFFF);
    u64 t0 = arch_cycles();
    while (!(inb(0x61) & 0x20)) { }
    u64 t1 = arch_cycles();
    u32 lapic_ticks = 0xFFFFFFFF - lapic_r(LAPIC_CUR);
    lapic_w(LAPIC_INIT, 0);
    u64 tsc_hz = (t1 - t0) * 100, lapic_hz = (u64)lapic_ticks * 100;
    tsc_mult   = (1000000000ull << 32) / tsc_hz;
    lapic_mult = (lapic_hz << 32) / 1000000000ull;
}

void arch_timer_cpu_init(void) {
    lapic_w(LAPIC_TPR, 0);
    lapic_w(LAPIC_SVR, 0x100 | VEC_SPURIOUS);
    lapic_w(LAPIC_DIV, 0x3);
    lapic_w(LAPIC_LVT_TMR, VEC_TIMER);           // one-shot
}

bool arch_timer_init(void) {
    u64 base = rdmsr(0x1B) & ~0xFFFull;
    lapic = vmm_map_phys(base, PAGE_SIZE, VMM_WRITE | VMM_DEVICE);
    arch_timer_cpu_init();
    lapic_w(LAPIC_LVT_TMR, 1 << 16);             // enmascarado mientras medimos
    calibrate();
    lapic_w(LAPIC_LVT_TMR, VEC_TIMER);
    return true;
}

u64 arch_time_ns(void) {
    return (u64)(((unsigned __int128)arch_cycles() * tsc_mult) >> 32);
}

void arch_timer_oneshot(u64 ns) {
    if (!lapic) return;
    if (ns == 0) { lapic_w(LAPIC_INIT, 0); return; }
    u64 t = (u64)(((unsigned __int128)ns * lapic_mult) >> 32);
    lapic_w(LAPIC_INIT, t == 0 ? 1 : (t > 0xFFFFFFFF ? 0xFFFFFFFF : (u32)t));
}

static void send_ipi(u32 apic_id, u32 vector) {
    while (lapic_r(LAPIC_ICR_LO) & (1 << 12)) arch_cpu_relax();   // envío anterior pendiente
    lapic_w(LAPIC_ICR_HI, apic_id << 24);
    lapic_w(LAPIC_ICR_LO, vector);
}

void arch_send_resched(struct cpu *c) { send_ipi(c->hw_id, VEC_RESCHED); }

void arch_send_halt_all(void) {
    if (!lapic || !smp_active) return;
    lapic_w(LAPIC_ICR_HI, 0);
    lapic_w(LAPIC_ICR_LO, VEC_HALT | (3u << 18));   // "a todos menos a mí"
}

// ---------- TLB shootdown ----------
// Cada núcleo tiene su propia caché de traducciones (TLB). Al quitar un
// mapeo, invlpg solo limpia la del núcleo actual: hay que pedir a los
// demás que limpien la suya (IPI) y esperar a que confirmen.
static spinlock_t tlb_lock;

static inline void tlb_service(void) {
    struct cpu *c = this_cpu();
    u64 req = c->tlb_request;
    if (req) {
        __asm__ volatile("invlpg (%0)" :: "r"(req & ~1ull) : "memory");
        __atomic_store_n(&c->tlb_request, 0, __ATOMIC_RELEASE);
    }
}

// Mientras un núcleo espera un cerrojo, atiende peticiones de TLB:
// así dos núcleos esperándose mutuamente nunca se bloquean.
void arch_cpu_relax(void) {
    __asm__ volatile("pause");
    if (smp_active) tlb_service();
}

void arch_tlb_flush(u64 va) {
    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
    if (!smp_active || cpu_count < 2) return;
    while (!spin_trylock(&tlb_lock)) arch_cpu_relax();
    struct cpu *me = this_cpu();
    for (u32 i = 0; i < cpu_count; i++) {
        if (&cpus[i] == me) continue;
        __atomic_store_n(&cpus[i].tlb_request, va | 1, __ATOMIC_RELEASE);
        send_ipi(cpus[i].hw_id, VEC_TLB);
    }
    for (u32 i = 0; i < cpu_count; i++)
        while (__atomic_load_n(&cpus[i].tlb_request, __ATOMIC_ACQUIRE)) arch_cpu_relax();
    spin_unlock(&tlb_lock);
}

// ================= Manejo de interrupciones =================
struct frame {
    u64 r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax;
    u64 vector, error, rip, cs, rflags, rsp, ss;
};

static const char *exc_names[32] = {
    "Division por cero", "Debug", "NMI", "Breakpoint", "Overflow",
    "Fuera de rango", "Instruccion invalida", "Uso de FPU (no permitido aun)", "Doble fallo",
    "?", "TSS invalido", "Segmento ausente", "Fallo de pila",
    "Proteccion general (instruccion privilegiada?)", "Fallo de pagina", "?", "Error FPU",
    "Alineacion", "Machine check", "Error SIMD", "Virtualizacion",
    "Control protection", "?", "?", "?", "?", "?", "?",
    "Hypervisor", "VMM", "Seguridad", "?" };

void x86_interrupt(struct frame *f) {
    switch (f->vector) {
    case VEC_TIMER:   lapic_w(LAPIC_EOI, 0); timer_irq(); irq_exit(); return;
    case VEC_RESCHED: lapic_w(LAPIC_EOI, 0); this_cpu()->need_resched = true; irq_exit(); return;
    case VEC_TLB:     lapic_w(LAPIC_EOI, 0); tlb_service(); return;
    case VEC_HALT:    arch_halt();
    case 36: { extern void ps2_kbd_irq(void); ps2_kbd_irq(); lapic_w(LAPIC_EOI, 0); irq_exit(); return; }
    case 37: { extern void ps2_mouse_irq(void); ps2_mouse_irq(); lapic_w(LAPIC_EOI, 0); irq_exit(); return; }
    case VEC_SPURIOUS: return;
    }
    if (f->vector >= 32) return;
    u64 cr2; __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    extern char copy_user_start[], copy_user_end[], copy_user_fixup[];
    if (f->vector == 14 && !(f->cs & 3) &&
        f->rip >= (u64)copy_user_start && f->rip < (u64)copy_user_end) {
        f->rip = (u64)copy_user_fixup;    // puntero malo de un programa: error, no pánico
        return;
    }
    if (f->cs & 3) {                  // ¡el fallo es de un PROGRAMA, no del kernel!
        arch_irq_enable();            // muere solo él; el sistema sigue
        proc_kill(exc_names[f->vector], f->vector == 14 ? cr2 : f->rip);
    }
    if (f->vector == 3) {
        kprintf("[ OK ] Excepcion #3 (%s) capturada en %p, continuando\n", exc_names[3], f->rip);
        return;
    }
    kpanic_begin();
    if ((f->vector == 14 && kstack_is_guard(cr2)) || (f->vector == 8 && kstack_is_guard(f->rsp)))
        kprintf("  DESBORDAMIENTO DE PILA del kernel: se ha tocado la pagina de guarda.\n"
                "  (Sin la guarda, esto habria corrompido memoria en silencio.)\n\n");
    kprintf("  Excepcion #%u: %s   (codigo de error %x)\n\n",
            f->vector, exc_names[f->vector], f->error);
    kprintf("  RIP %p  RSP %p  RFLAGS %x\n", f->rip, f->rsp, f->rflags);
    kprintf("  RAX %p  RBX %p  RCX %p\n", f->rax, f->rbx, f->rcx);
    kprintf("  RDX %p  RSI %p  RDI %p\n", f->rdx, f->rsi, f->rdi);
    if (f->vector == 14) kprintf("  Direccion que fallo (CR2): %p\n", cr2);
    if (f->vector != 8) kpanic_backtrace(f->rbp);
    arch_halt();
}

// ================= Inicialización =================
// Arranque temprano (núcleo 0, sin memoria aún): lo mínimo para que una
// excepción muestre un pánico en vez de reiniciar.
static struct cpu early_cpu;               // hasta que exista cpus[0]

void arch_init(void) {
    early_cpu.self = &early_cpu;
    wrmsr(0xC0000101, (u64)&early_cpu);
    serial_init();
    gdt_load(boot_gdt, 3, false);
    idt_build();
    idt_load();
    pic_disable();
}

// Completo, por núcleo (con memoria ya disponible)
void arch_cpu_init(struct cpu *c) {
    struct percpu_x86 *p = &px[c->id];
    if (!c->emergency_sp) c->emergency_sp = kstack_alloc();
    p->tss.ist[0] = c->emergency_sp;              // IST1
    p->tss.iomap = sizeof(struct tss);            // sin permisos de puertos
    u64 t = (u64)&p->tss, lim = sizeof(struct tss) - 1;
    p->gdt[0] = 0; p->gdt[1] = GDT_CODE; p->gdt[2] = GDT_DATA;
    p->gdt[3] = GDT_UDATA; p->gdt[4] = GDT_UCODE;
    p->gdt[5] = (lim & 0xFFFF) | ((t & 0xFFFFFF) << 16) | (0x89ull << 40) |
                ((lim >> 16 & 0xF) << 48) | ((t >> 24 & 0xFF) << 56);
    p->gdt[6] = t >> 32;
    gdt_load(p->gdt, 7, true);
    idt_load();
    c->self = c;
    wrmsr(0xC0000101, (u64)c);                    // GS base -> struct cpu
    // PAT: la entrada 1 pasa de "write-through" a "write-combining" (WC).
    // La memoria de vídeo con WC agrupa las escrituras en ráfagas: pintar
    // la pantalla es muchas veces más rápido que sin caché.
    wrmsr(0x277, (rdmsr(0x277) & ~0xFF00ull) | (0x01ull << 8));
    security_enable();
    arch_init_syscalls();
    if (c->id != 0) smp_active = true;
    if (lapic) arch_timer_cpu_init();
}

// ================= Modo usuario y llamadas al sistema =================
// "syscall" es la entrada rápida al kernel: no consulta la IDT ni guarda
// nada en memoria; salta directamente a la dirección de LSTAR. Es varias
// veces más rápida que una interrupción ("int 0x80" de los SO antiguos).
extern void syscall_entry(void);
void arch_init_syscalls(void) {
    wrmsr(0xC0000080, rdmsr(0xC0000080) | 1);              // EFER.SCE
    wrmsr(0xC0000081, (0x10ull << 48) | (0x08ull << 32));  // STAR: segmentos
    wrmsr(0xC0000082, (u64)syscall_entry);                 // LSTAR: entrada
    // FMASK: al entrar se apagan interrupciones, traza, dirección y AC
    // (AC apagado = SMAP activo dentro del kernel)
    wrmsr(0xC0000084, (1 << 9) | (1 << 8) | (1 << 10) | (1 << 18));
    wrmsr(0xC0000102, 0);                                  // GS de usuario = 0
}

// Pila de kernel que usará la CPU al entrar desde usuario (interrupción o syscall)
void arch_set_kstack(u64 top) {
    struct cpu *c = this_cpu();
    c->kstack_top = top;
    px[c->id].tss.rsp[0] = top;
}

// SMAP: el kernel solo puede tocar memoria de usuario dentro de stac/clac
void arch_user_access(bool allow) {
    if (!has_smap) return;
    if (allow) __asm__ volatile("stac" ::: "memory");
    else       __asm__ volatile("clac" ::: "memory");
}

void arch_start_ap(void *mp_info, struct cpu *c) {
    struct { u32 pid, lapic_id; u64 res; void *goto_addr; u64 extra; } *info = mp_info;
    extern void ap_entry(void);
    info->extra = (u64)c;
    __atomic_store_n(&info->goto_addr, (void *)ap_entry, __ATOMIC_SEQ_CST);
}

void arch_breakpoint(void) { __asm__ volatile("int3"); }

u64 arch_cycles(void) {
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
}

u64 arch_irq_save(void) {
    u64 f; __asm__ volatile("pushfq; pop %0; cli" : "=r"(f) :: "memory");
    return f;
}
void arch_irq_restore(u64 f) { if (f & (1 << 9)) __asm__ volatile("sti" ::: "memory"); }
void arch_irq_enable(void) { __asm__ volatile("sti" ::: "memory"); }
void arch_wait(void) { __asm__ volatile("sti; hlt; cli" ::: "memory"); }

u64 arch_stack_init(u64 top, void (*entry)(void)) {
    u64 *sp = (u64 *)top;
    *--sp = 0;
    *--sp = (u64)entry;
    for (int i = 0; i < 6; i++) *--sp = 0;
    return (u64)sp;
}

void arch_halt(void) { for (;;) __asm__ volatile("cli; hlt"); }

// ================= Apagar / reiniciar =================
// Reiniciar: el registro de reset del chipset (0xCF9) y, si no, el viejo
// truco del controlador de teclado. Apagar: ACPI. El valor "SLP_TYP" para
// apagar (estado S5) está dentro de la tabla DSDT, escrita en AML (un
// bytecode). En vez de un intérprete de AML entero, buscamos el paquete
// "_S5_" y leemos sus dos primeros números: el truco clásico de OSDev.
static inline void outw(u16 port, u16 v) { __asm__ volatile("outw %0, %1" :: "a"(v), "Nd"(port)); }
static inline u16 inw(u16 port) { u16 v; __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port)); return v; }

void arch_power(bool reboot) {
    arch_irq_save();
    if (reboot) {
        outb(0xCF9, 0x02); io_wait(); outb(0xCF9, 0x06);
        for (int i = 0; i < 100000 && (inb(0x64) & 2); i++) { }
        outb(0x64, 0xFE);
        arch_halt();
    }
    u8 *fadt = acpi_find("FACP");
    if (!fadt) arch_halt();
    u32 pm1a = *(u32 *)(fadt + 64), pm1b = *(u32 *)(fadt + 68);
    u32 smi_cmd = *(u32 *)(fadt + 48); u8 acpi_enable = fadt[52];
    u64 dsdt_pa = *(u32 *)(fadt + 40);
    if (*(u32 *)(fadt + 4) >= 148 && *(u64 *)(fadt + 140)) dsdt_pa = *(u64 *)(fadt + 140);
    u8 *dsdt = acpi_map_table(dsdt_pa);
    u32 len = *(u32 *)(dsdt + 4);
    u16 typa = 0, typb = 0;
    for (u32 i = 36; i + 8 < len; i++) {
        if (memcmp(dsdt + i, "_S5_", 4) || dsdt[i + 4] != 0x12) continue;
        u8 *q = dsdt + i + 5;
        q += ((*q & 0xC0) >> 6) + 2;               // saltar longitud y nº de elementos
        if (*q == 0x0A) q++;
        typa = (u16)(*q++ << 10);
        if (*q == 0x0A) q++;
        typb = (u16)(*q << 10);
        break;
    }
    if (smi_cmd && acpi_enable && !(inw(pm1a) & 1)) {        // ACPI aún no activo
        outb((u16)smi_cmd, acpi_enable);
        for (int i = 0; i < 1000000 && !(inw(pm1a) & 1); i++) { }
    }
    outw((u16)pm1a, typa | (1 << 13));
    if (pm1b) outw((u16)pm1b, typb | (1 << 13));
    arch_halt();
}

// Reloj de tiempo real (CMOS) del PC: fecha y hora al arrancar
static u8 cmos(u8 r) { outb(0x70, r); return inb(0x71); }
u64 arch_rtc_epoch(void) {
    while (cmos(0x0A) & 0x80) { }                  // esperar a que no se esté actualizando
    u8 s = cmos(0), mi = cmos(2), h = cmos(4), d = cmos(7), mo = cmos(8), y = cmos(9), b = cmos(0x0B);
    if (!(b & 4)) {                                // BCD -> binario
        s = (s & 15) + (s >> 4) * 10; mi = (mi & 15) + (mi >> 4) * 10;
        h = ((h & 15) + ((h & 0x70) >> 4) * 10) | (h & 0x80);
        d = (d & 15) + (d >> 4) * 10; mo = (mo & 15) + (mo >> 4) * 10; y = (y & 15) + (y >> 4) * 10;
    }
    if (!(b & 2) && (h & 0x80)) h = ((h & 0x7F) + 12) % 24;
    u64 Y = 2000 + y, M = mo, D = d;
    if (M <= 2) { Y--; M += 12; }                   // días desde 1970 (algoritmo civil)
    u64 days = 365 * Y + Y / 4 - Y / 100 + Y / 400 + (153 * (M - 3) + 2) / 5 + D - 719469;
    return days * 86400 + h * 3600 + mi * 60 + s;
}
