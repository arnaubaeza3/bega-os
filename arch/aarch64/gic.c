// Bega OS — GIC (controlador de interrupciones de ARM) y Generic Timer.
// Creado por Arnau.
//
// La dirección del GIC no es fija: la leemos de la tabla ACPI MADT, así el
// mismo kernel funciona en QEMU, servidores ARM o placas con UEFI.
//   GICv2: distribuidor + interfaz de CPU por memoria (registros "banked":
//          cada núcleo ve los suyos en la misma dirección)
//   GICv3: distribuidor + un "redistribuidor" por núcleo + registros de sistema
//
// Interrupciones que usamos:
//   27 = timer virtual (privada de cada núcleo)
//    1 = SGI "replanifica" (un núcleo despierta a otro)
//    2 = SGI "para" (pánico)
#include "bega.h"

#define TIMER_INTID 27
#define SGI_RESCHED 1
#define SGI_HALT    2
#define OUR_IRQS    ((1u << TIMER_INTID) | (1u << SGI_RESCHED) | (1u << SGI_HALT))

static int gic_version;
static volatile u8 *gicd, *gicc;
static u64 freq, ns_mult, tick_mult;

// GICv3: redistribuidores encontrados (afinidad -> marco)
static struct { u32 aff; volatile u8 *rd; } rdists[MAX_CPUS];
static u32 nrdists;
static u8 cpuif_mask[MAX_CPUS];          // GICv2: bit de destino de cada núcleo

#define R32(base, off) (*(volatile u32 *)((base) + (off)))
#define ICC_SRE_EL1     "S3_0_C12_C12_5"
#define ICC_PMR_EL1     "S3_0_C4_C6_0"
#define ICC_IGRPEN1_EL1 "S3_0_C12_C12_7"
#define ICC_IAR1_EL1    "S3_0_C12_C12_0"
#define ICC_EOIR1_EL1   "S3_0_C12_C12_1"
#define ICC_SGI1R_EL1   "S3_0_C12_C11_5"

static u32 my_aff(void) {
    u64 m; __asm__ volatile("mrs %0, mpidr_el1" : "=r"(m));
    return (m & 0xFFFFFF) | (((m >> 32) & 0xFF) << 24);
}

static bool gic_find(void) {
    u8 *madt = acpi_find("APIC");
    if (!madt) return false;
    u32 len = *(u32 *)(madt + 4);
    u64 gicd_pa = 0, gicc_pa = 0, gicr_pa = 0, gicr_len = 0;
    for (u32 off = 44; off + 2 <= len && madt[off + 1]; off += madt[off + 1]) {
        u8 *e = madt + off;
        if (e[0] == 0x0B) {                            // GICC
            if (!gicc_pa) gicc_pa = *(u64 *)(e + 32);
            if (!gicr_pa && e[1] >= 76) gicr_pa = *(u64 *)(e + 60);
        } else if (e[0] == 0x0C) {                     // GICD
            gicd_pa = *(u64 *)(e + 8); gic_version = e[20];
        } else if (e[0] == 0x0E && !gicr_len) {        // rango de redistribuidores
            gicr_pa = *(u64 *)(e + 4); gicr_len = *(u32 *)(e + 12);
        }
    }
    if (!gicd_pa) return false;
    if (gic_version == 0) gic_version = gicr_pa ? 3 : 2;
    gicd = vmm_map_phys(gicd_pa, 0x10000, VMM_WRITE | VMM_DEVICE);
    if (gic_version >= 3) {
        if (!gicr_pa) return false;
        // Recorrer los redistribuidores UNA vez y apuntar de quién es cada uno
        for (u32 i = 0; i < MAX_CPUS; i++) {
            volatile u8 *rd = vmm_map_phys(gicr_pa, 0x20000, VMM_WRITE | VMM_DEVICE);
            u64 typer = *(volatile u64 *)(rd + 0x8);
            rdists[nrdists].aff = (u32)(typer >> 32);
            rdists[nrdists++].rd = rd;
            if (typer & (1 << 4)) break;                         // último
            gicr_pa += (typer & 2) ? 0x40000 : 0x20000;
            if (gicr_len && nrdists * 0x20000ull >= gicr_len) break;
        }
    } else {
        if (!gicc_pa) return false;
        gicc = vmm_map_phys(gicc_pa, 0x2000, VMM_WRITE | VMM_DEVICE);
    }
    return true;
}

// Configuración del GIC que cada núcleo hace para sí mismo
static void gic_cpu_init(void) {
    struct cpu *c = this_cpu();
    if (gic_version >= 3) {
        volatile u8 *rd = NULL;
        u32 aff = my_aff();
        for (u32 i = 0; i < nrdists; i++) if (rdists[i].aff == aff) rd = rdists[i].rd;
        if (!rd) return;
        R32(rd, 0x14) &= ~2u;                          // despertar (WAKER)
        while (R32(rd, 0x14) & 4) { }
        volatile u8 *sgi = rd + 0x10000;
        R32(sgi, 0x80) |= OUR_IRQS;                    // grupo 1
        for (int id = 0; id < 32; id++) if (OUR_IRQS & (1u << id)) sgi[0x400 + id] = 0x80;
        R32(sgi, 0x100) = OUR_IRQS;                    // activar
        u64 sre; __asm__ volatile("mrs %0, " ICC_SRE_EL1 : "=r"(sre));
        __asm__ volatile("msr " ICC_SRE_EL1 ", %0; isb" :: "r"(sre | 1));
        __asm__ volatile("msr " ICC_PMR_EL1 ", %0" :: "r"(0xF0ull));
        __asm__ volatile("msr " ICC_IGRPEN1_EL1 ", %0; isb" :: "r"(1ull));
    } else {
        for (int id = 0; id < 32; id++) if (OUR_IRQS & (1u << id)) gicd[0x400 + id] = 0x80;
        R32(gicd, 0x100) = OUR_IRQS;
        cpuif_mask[c->id] = gicd[0x800];               // mi bit de destino (banked)
        R32(gicc, 0x4) = 0xF0;
        R32(gicc, 0x0) = 1;
    }
    __asm__ volatile("msr cntv_ctl_el0, %0" :: "r"(0ull));
}

bool arch_timer_init(void) {
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    ns_mult   = (1000000000ull << 32) / freq;
    tick_mult = (freq << 32) / 1000000000ull;
    __asm__ volatile("msr cntv_ctl_el0, %0" :: "r"(0ull));
    if (!gic_find()) return false;
    if (gic_version >= 3) R32(gicd, 0x0) |= (1 << 4) | (1 << 1);   // ARE + grupo 1
    else R32(gicd, 0x0) = 1;
    gic_cpu_init();
    return true;
}

void arch_timer_cpu_init(void) { if (gicd) gic_cpu_init(); }

u64 arch_time_ns(void) {
    u64 t; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(t));
    return (u64)(((unsigned __int128)t * ns_mult) >> 32);
}

void arch_timer_oneshot(u64 ns) {
    if (ns == 0) { __asm__ volatile("msr cntv_ctl_el0, %0" :: "r"(0ull)); return; }
    u64 now; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(now));
    u64 t = (u64)(((unsigned __int128)ns * tick_mult) >> 32);
    __asm__ volatile("msr cntv_cval_el0, %0; msr cntv_ctl_el0, %1; isb"
                     :: "r"(now + (t ? t : 1)), "r"(1ull));
}

static void send_sgi(struct cpu *c, u32 sgi, bool all_but_me) {
    if (!gicd) return;
    if (gic_version >= 3) {
        u64 v = ((u64)sgi << 24);
        if (all_but_me) v |= 1ull << 40;                       // IRM
        else {
            u32 h = c->hw_id;                                  // aff3.aff2.aff1.aff0
            v |= ((u64)(h >> 24) << 48) | ((u64)((h >> 16) & 0xFF) << 32) |
                 ((u64)((h >> 8) & 0xFF) << 16) | (1u << (h & 0xF));
        }
        __asm__ volatile("dsb ishst; msr " ICC_SGI1R_EL1 ", %0; isb" :: "r"(v));
    } else {
        __asm__ volatile("dsb ishst" ::: "memory");
        R32(gicd, 0xF00) = all_but_me ? (1u << 24) | sgi
                                      : ((u32)cpuif_mask[c->id] << 16) | sgi;
    }
}

void arch_send_resched(struct cpu *c) { send_sgi(c, SGI_RESCHED, false); }
void arch_send_halt_all(void) { if (cpu_count > 1) send_sgi(NULL, SGI_HALT, true); }

// En ARM, "tlbi ...is" ya borra la traducción en TODOS los núcleos por
// hardware: no hacen falta IPIs (en x86 sí).
void arch_tlb_flush(u64 va) {
    __asm__ volatile("dsb ishst\n tlbi vaae1is, %0\n dsb ish\n isb" :: "r"(va >> 12) : "memory");
}

void arm_irq(void) {
    u32 iar;
    if (gic_version >= 3) { u64 v; __asm__ volatile("mrs %0, " ICC_IAR1_EL1 : "=r"(v)); iar = (u32)v; }
    else iar = R32(gicc, 0xC);
    u32 id = iar & 0x3FF;
    if (id >= 1020) return;                                   // espuria
    if (id == TIMER_INTID) __asm__ volatile("msr cntv_ctl_el0, %0" :: "r"(0ull));
    if (gic_version >= 3) __asm__ volatile("msr " ICC_EOIR1_EL1 ", %0; isb" :: "r"((u64)iar));
    else R32(gicc, 0x10) = iar;
    if (id == SGI_HALT) arch_halt();
    if (id == TIMER_INTID) timer_irq();
    if (id == SGI_RESCHED) this_cpu()->need_resched = true;
    irq_exit();
}
