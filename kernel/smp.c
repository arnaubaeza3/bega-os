// Bega OS — arranque multinúcleo. Creado por Arnau.
//
// Al encender, solo un núcleo funciona: el BSP ("bootstrap processor").
// Los demás (APs) esperan aparcados. Limine los deja preparados en modo
// 64 bits; para despertar a uno basta con escribir en su "goto_address"
// la función donde debe empezar. Le pasamos además su pila (con página
// de guarda) en "extra_argument".
#include "bega.h"
#include "limine.h"

struct cpu cpus[MAX_CPUS];
u32 cpu_count = 1;
static volatile u32 cpus_online = 1;

void smp_init(void *resp) {
    struct limine_mp_response *mp = resp;
    struct cpu *bsp = &cpus[0];
    if (!mp) return;
#if defined(__x86_64__)
    u64 bsp_hw = mp->bsp_lapic_id;
#else
    u64 bsp_hw = (mp->bsp_mpidr & 0xFFFFFF) | (((mp->bsp_mpidr >> 32) & 0xFF) << 24);
#endif
    bsp->hw_id = (u32)bsp_hw;
    for (u64 i = 0; i < mp->cpu_count && cpu_count < MAX_CPUS; i++) {
        struct limine_mp_info *info = mp->cpus[i];
#if defined(__x86_64__)
        u64 hw = info->lapic_id;
#else
        u64 hw = (info->mpidr & 0xFFFFFF) | (((info->mpidr >> 32) & 0xFF) << 24);
#endif
        if (hw == bsp_hw) continue;
        struct cpu *c = &cpus[cpu_count];
        c->self = c;
        c->id = cpu_count++;
        c->hw_id = (u32)hw;
        c->emergency_sp = kstack_alloc();
        // La pila de arranque de este núcleo será la de su tarea "idle"
        c->boot_sp = kstack_alloc();
        arch_start_ap(info, c);
    }
    // Esperar a que todos digan "presente" (máx. ~1 s)
    u64 deadline = arch_time_ns() + 1000000000ull;
    while (cpus_online < cpu_count && arch_time_ns() < deadline) arch_cpu_relax();
    if (cpus_online < cpu_count) cpu_count = cpus_online;   // ignorar los que no respondan
}

// Primer código C de cada núcleo secundario (con su pila ya puesta)
void ap_main(struct cpu *c) {
    arch_cpu_init(c);                 // tablas, per-CPU, protecciones
    sched_init_cpu(c);
    arch_timer_cpu_init();
    __atomic_fetch_add(&cpus_online, 1, __ATOMIC_RELEASE);
    sched_start();                    // a trabajar (o a dormir)
}
