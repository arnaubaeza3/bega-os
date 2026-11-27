// Bega OS — VMM: memoria VIRTUAL (paginación). Creado por Arnau.
//
// Cada dirección virtual de 48 bits se parte en 4 índices de 9 bits
// + 12 bits de desplazamiento dentro de la página:
//
//   | nivel 3 | nivel 2 | nivel 1 | nivel 0 | desplazamiento |
//   |  9 bits |  9 bits |  9 bits |  9 bits |    12 bits     |
//
// La CPU baja por 4 tablas de 512 entradas hasta la página física.
// x86_64 y ARM64 hacen exactamente esto; solo cambia cómo se codifica
// cada entrada (eso va en arch/). Por eso este fichero sirve para las dos.
#include "bega.h"

#define IDX(va, lvl) (((va) >> (12 + 9 * (lvl))) & 511)

static u64 *table(u64 phys) { return phys_to_virt(phys); }
static spinlock_t lock;               // las tablas del kernel son compartidas

// Baja por las tablas de la raíz "root". Si create=true, crea las que falten.
static u64 *walk(u64 root, u64 va, bool create, bool user) {
    u64 *t = table(root);
    for (int lvl = 3; lvl > 0; lvl--) {
        u64 *e = &t[IDX(va, lvl)];
        if (!arch_pte_valid(*e)) {
            if (!create) return NULL;
            u64 np = pmm_alloc();
            if (!np) return NULL;
            memset(table(np), 0, PAGE_SIZE);
            *e = arch_pte_table(np, user);
        } else if (arch_pte_is_block(*e, lvl)) {
            return NULL;      // página grande de Limine: no la partimos
        }
        t = table(arch_pte_addr(*e));
    }
    return &t[IDX(va, 0)];
}

// Mapear una página nueva NO necesita avisar a otros núcleos: la CPU no
// guarda en el TLB las traducciones que "no existen".
bool vmm_map_in(u64 root, u64 va, u64 pa, u32 flags) {
    u64 f = arch_irq_save();
    spin_lock(&lock);
    u64 *e = walk(root, va, true, flags & VMM_USER);
    if (e) *e = arch_pte_leaf(pa, flags);
    spin_unlock(&lock); arch_irq_restore(f);
    return e != NULL;
}

bool vmm_map(u64 va, u64 pa, u32 flags) { return vmm_map_in(arch_page_root(), va, pa, flags); }

// Desmapear SÍ: cualquier núcleo puede tener la traducción vieja en su
// TLB. arch_tlb_flush la borra en todos (en ARM con una instrucción
// "broadcast"; en x86 con IPIs: "TLB shootdown").
u64 vmm_unmap(u64 va) {
    u64 f = arch_irq_save();
    spin_lock(&lock);
    u64 *e = walk(arch_page_root(), va, false, false), pa = 0;
    if (e && arch_pte_valid(*e)) { pa = arch_pte_addr(*e); *e = 0; }
    spin_unlock(&lock);
    if (pa) arch_tlb_flush(va);
    arch_irq_restore(f);
    return pa;
}

// Traducir comprobando permisos: es lo que usan las syscalls para no
// fiarse NUNCA de un puntero que venga de un programa.
u64 vmm_translate_in(u64 root, u64 va, bool need_user, bool need_write) {
    u64 f = arch_irq_save();
    spin_lock(&lock);
    u64 *e = walk(root, va, false, false), r = 0;
    if (e && arch_pte_valid(*e)) {
        u64 pte = *e;
        bool ok = true;
        if (need_user || need_write) {
            // comprobar el permiso pidiendo a la arquitectura una entrada
            // de referencia con esos permisos y comparando sus bits clave
            u64 want = arch_pte_leaf(0, (need_user ? VMM_USER : 0) | (need_write ? VMM_WRITE : 0));
            u64 user_bits = arch_pte_leaf(0, VMM_USER) ^ arch_pte_leaf(0, 0);
            u64 ro_bits = arch_pte_leaf(0, VMM_WRITE) ^ arch_pte_leaf(0, 0);
            if (need_user && (pte & user_bits) != (want & user_bits)) ok = false;
            if (need_write && (pte & ro_bits) != (want & ro_bits)) ok = false;
        }
        if (ok) r = arch_pte_addr(pte) | (va & (PAGE_SIZE - 1));
    }
    spin_unlock(&lock); arch_irq_restore(f);
    return r;
}

u64 vmm_translate(u64 va) { return vmm_translate_in(arch_page_root(), va, false, false); }

// ---------------- Espacios de direcciones ----------------
// Mitad alta (kernel) = la misma para todos; mitad baja = de cada proceso.
// En x86 las dos mitades cuelgan de la MISMA raíz: por eso creamos ya las
// 256 tablas del kernel. Así cada proceso copia esos 256 punteros una vez
// y cualquier mapeo futuro del kernel aparece en todos automáticamente.
// (En ARM no hace falta: TTBR1 = kernel y TTBR0 = proceso, por separado.)
void vmm_init_kernel_half(void) {
#if defined(__x86_64__)
    u64 *root = table(arch_page_root());
    for (int i = 256; i < 512; i++)
        if (!arch_pte_valid(root[i])) {
            u64 np = pmm_alloc();
            memset(table(np), 0, PAGE_SIZE);
            root[i] = arch_pte_table(np, false);
        }
#endif
}

u64 vmm_new_space(void) {
    u64 r = pmm_alloc();
    if (!r) return 0;
    memset(table(r), 0, PAGE_SIZE);
#if defined(__x86_64__)
    memcpy((u64 *)table(r) + 256, (u64 *)table(arch_page_root()) + 256, 256 * 8);
#endif
    return r;
}

// Liberar páginas y tablas de la mitad baja (recursivo por niveles)
static void free_level(u64 tab, int lvl) {
    u64 *t = table(tab);
    for (int i = 0; i < 512; i++) {
        if (!arch_pte_valid(t[i])) continue;
        u64 pa = arch_pte_addr(t[i]);
        if (lvl > 0) free_level(pa, lvl - 1);
        else if (!arch_pte_is_shared(t[i])) pmm_free(pa);   // lo compartido es del VMO
    }
    pmm_free(tab);
}

void vmm_free_space(u64 root) {
    u64 *t = table(root);
    for (int i = 0; i < 256; i++)
        if (arch_pte_valid(t[i])) free_level(arch_pte_addr(t[i]), 2);
    pmm_free(root);
}

// Zona virtual para hardware (MMIO) y tablas del firmware: así no
// dependemos de cómo haya mapeado Limine esas direcciones.
#define PHYS_WINDOW 0xfffffe0000000000ull
static u64 window_top = PHYS_WINDOW;

void *vmm_map_phys(u64 pa, u64 len, u32 flags) {
    u64 start = pa & ~(PAGE_SIZE - 1);
    u64 end = (pa + len + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    u64 va = __atomic_fetch_add(&window_top, end - start, __ATOMIC_RELAXED);
    for (u64 p = start; p < end; p += PAGE_SIZE)
        if (!vmm_map(va + (p - start), p, flags)) kpanic("VMM: map_phys");
    return (void *)(va + (pa - start));
}

// ---------------- Pilas del kernel con página de guarda ----------------
//   hueco de 32 KiB:  [ sin mapear 12 KiB | GUARDA 4 KiB | pila 16 KiB ]
// La pila crece hacia abajo; si se pasa, toca la guarda -> fallo de
// página inmediato -> pánico con mensaje claro. Las pilas liberadas se
// reutilizan (lista de huecos libres).
static spinlock_t kstack_lock;
static u64 kstack_next = KSTACK_BASE;
static u64 kstack_free_list[256];
static u32 kstack_nfree;

u64 kstack_alloc(void) {
    u64 f = arch_irq_save();
    spin_lock(&kstack_lock);
    u64 slot = kstack_nfree ? kstack_free_list[--kstack_nfree]
                            : (kstack_next += KSTACK_SLOT) - KSTACK_SLOT;
    spin_unlock(&kstack_lock); arch_irq_restore(f);
    for (u64 off = KSTACK_SLOT - KSTACK_SIZE; off < KSTACK_SLOT; off += PAGE_SIZE) {
        u64 pa = pmm_alloc();
        if (!pa || !vmm_map(slot + off, pa, VMM_WRITE)) kpanic("sin memoria para pilas");
    }
    return slot + KSTACK_SLOT;
}

void kstack_free(u64 top) {
    u64 slot = top - KSTACK_SLOT;
    for (u64 off = KSTACK_SLOT - KSTACK_SIZE; off < KSTACK_SLOT; off += PAGE_SIZE)
        pmm_free(vmm_unmap(slot + off));
    u64 f = arch_irq_save();
    spin_lock(&kstack_lock);
    if (kstack_nfree < 256) kstack_free_list[kstack_nfree++] = slot;
    spin_unlock(&kstack_lock); arch_irq_restore(f);
}

bool kstack_is_guard(u64 a) {
    if (a < KSTACK_BASE || a >= kstack_next) return false;
    return ((a - KSTACK_BASE) % KSTACK_SLOT) < KSTACK_SLOT - KSTACK_SIZE;
}
