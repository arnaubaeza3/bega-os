// Bega OS — formato de las tablas de páginas en ARM64. Creado por Arnau.
// Mitad alta (kernel): TTBR1_EL1. Mitad baja (programa): TTBR0_EL1.
#include "bega.h"

#define VALID   (1ull << 0)
#define TABLE   (1ull << 1)
#define PAGE    (1ull << 1)
#define AP_EL0  (1ull << 6)     // accesible desde modo usuario
#define AP_RO   (1ull << 7)     // solo lectura
#define SH_IN   (3ull << 8)
#define AF      (1ull << 10)
#define NG      (1ull << 11)    // no global: ligada al ASID de un proceso
#define PXN     (1ull << 53)    // el kernel no puede ejecutarla
#define UXN     (1ull << 54)    // el usuario no puede ejecutarla
#define SW_SHARED (1ull << 55)  // bit libre para el SO: página compartida (no se libera)
#define ADDR    0x0000FFFFFFFFF000ull

static u64 attr_normal, attr_device, attr_nc, kernel_root;
static u64 empty_root;          // tabla vacía para cuando no hay proceso

const char *arch_paging_check(void) {
    u64 tcr, mair;
    __asm__ volatile("mrs %0, tcr_el1; mrs %1, mair_el1" : "=r"(tcr), "=r"(mair));
    if (((tcr >> 30) & 3) != 2) return "TTBR1 no usa paginas de 4 KiB";
    if (((tcr >> 16) & 63) != 16) return "TTBR1 no usa direcciones de 48 bits";
    int normal = -1, device = -1;
    for (int i = 0; i < 8; i++) {
        u8 a = (mair >> (i * 8)) & 0xFF;
        if (a == 0xFF && normal < 0) normal = i;
        if (a == 0x00 && device < 0) device = i;
    }
    if (normal < 0) return "MAIR sin memoria normal con cache";
    attr_normal = (u64)normal << 2;
    attr_device = (u64)(device < 0 ? normal : device) << 2;
    u64 t1; __asm__ volatile("mrs %0, ttbr1_el1" : "=r"(t1));
    kernel_root = t1 & ADDR;
    return NULL;
}

// Memoria de vídeo "write-combining" (Normal sin caché, atributo 0x44): las
// escrituras se agrupan en ráfagas. Antes la pantalla se mapeaba como memoria de
// DISPOSITIVO: cada píxel era una escritura suelta que esperaba al bus, y en una
// máquina virtual (VMware en Mac) eso dejaba la interfaz a muy pocos fps.
// Si el cargador no dejó ese tipo en MAIR, se usa una ranura libre. Cada núcleo
// tiene su propio MAIR, así que se llama en todos.
void arch_mair_nc(void) {
    u64 mair; __asm__ volatile("mrs %0, mair_el1" : "=r"(mair));
    int idx = -1, dev = -1;
    for (int i = 0; i < 8; i++) { u8 a = (mair >> (i * 8)) & 0xFF; if (a == 0x44) { idx = i; break; } if (a == 0x00 && dev < 0) dev = i; }
    if (idx < 0) {
        for (int i = 7; i >= 0; i--) if (((mair >> (i * 8)) & 0xFF) == 0x00 && i != dev) { idx = i; break; }
        if (idx < 0) return;                                    // sin hueco: se queda como estaba
        mair = (mair & ~(0xFFull << (idx * 8))) | (0x44ull << (idx * 8));
        __asm__ volatile("msr mair_el1, %0; isb; tlbi vmalle1; dsb ish; isb" :: "r"(mair) : "memory");
    }
    attr_nc = 1ull << 63 | (u64)idx << 2;
}

u64 arch_page_root(void) { return kernel_root; }

u64 arch_pte_table(u64 pa, bool user) {
    (void)user;
    __asm__ volatile("dsb ishst" ::: "memory");
    return (pa & ADDR) | VALID | TABLE;
}

u64 arch_pte_leaf(u64 pa, u32 f) {
    u64 e = (pa & ADDR) | VALID | PAGE | AF | SH_IN;
    if (f & VMM_WC) e |= (attr_nc >> 63) ? (attr_nc & 0x1C) : attr_device;   // vídeo
    else e |= (f & VMM_DEVICE) ? attr_device : attr_normal;
    if (!(f & VMM_WRITE)) e |= AP_RO;
    if (f & VMM_SHARED) e |= SW_SHARED;
    if (f & VMM_USER) {
        e |= AP_EL0 | NG | PXN;                 // el kernel NUNCA ejecuta código de usuario
        if (!(f & VMM_EXEC)) e |= UXN;
    } else {
        e |= UXN;
        if (!(f & VMM_EXEC)) e |= PXN;
    }
    return e;
}

bool arch_pte_valid(u64 e) { return e & VALID; }
bool arch_pte_is_block(u64 e, int lvl) { return lvl > 0 && (e & 3) == 1; }
u64  arch_pte_addr(u64 e) { return e & ADDR; }
bool arch_pte_is_shared(u64 e) { return e & SW_SHARED; }

// Activar la traducción de la mitad baja (TTBR0) con páginas de 4 KiB,
// 48 bits y ASIDs de 16 bits (si la CPU los tiene). Lo hace cada núcleo.
void arm_ttbr0_setup(void) {
    if (!empty_root) {
        empty_root = pmm_alloc();
        memset(phys_to_virt(empty_root), 0, PAGE_SIZE);
    }
    u64 tcr, mmfr0;
    __asm__ volatile("mrs %0, tcr_el1; mrs %1, id_aa64mmfr0_el1" : "=r"(tcr), "=r"(mmfr0));
    tcr &= ~(0x3Full | (1ull << 7) | (0xFFull << 8) | (3ull << 14) | (1ull << 22));
    tcr |= 16;                         // T0SZ = 16 -> 48 bits
    tcr |= (1ull << 8) | (1ull << 10) | (3ull << 12);   // caché WB, inner shareable
    if (((mmfr0 >> 4) & 0xF) == 2) tcr |= 1ull << 36;    // ASIDs de 16 bits
    __asm__ volatile("msr ttbr0_el1, %0; msr tcr_el1, %1; isb; tlbi vmalle1; dsb nsh; isb"
                     :: "r"(empty_root), "r"(tcr) : "memory");
    this_cpu()->cur_root = empty_root;
}

// Cambiar de proceso: TTBR0 = su tabla + su ASID. Gracias al ASID, las
// traducciones de cada proceso conviven en el TLB etiquetadas: cambiar
// de proceso NO obliga a vaciarlo.
void arch_switch_space(u64 root, u16 asid) {
    struct cpu *c = this_cpu();
    u64 r = root ? root : empty_root;
    if (c->cur_root == r) return;
    c->cur_root = r;
    __asm__ volatile("msr ttbr0_el1, %0; isb" :: "r"(r | ((u64)asid << 48)) : "memory");
}

// Al morir un proceso, sus traducciones (con su ASID) se borran en todos los núcleos
void arch_flush_asid(u16 asid) {
    __asm__ volatile("dsb ishst; tlbi aside1is, %0; dsb ish; isb" :: "r"((u64)asid << 48) : "memory");
}
