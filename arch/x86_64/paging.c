// Bega OS — formato de las tablas de páginas en x86_64. Creado por Arnau.
#include "bega.h"

#define P    (1ull << 0)    // presente
#define RW   (1ull << 1)    // escritura permitida
#define US   (1ull << 2)    // accesible desde modo usuario
#define PWT  (1ull << 3)    // con nuestra tabla PAT: índice 1 = write-combining
#define PCD  (1ull << 4)    // sin caché (MMIO)
#define PS   (1ull << 7)    // página grande
#define G    (1ull << 8)    // GLOBAL: sobrevive a los cambios de proceso en el TLB
#define NX   (1ull << 63)   // no ejecutable
#define SW_SHARED (1ull << 9)   // bit libre para el SO: página compartida (no se libera)
#define ADDR 0x000FFFFFFFFFF000ull

static bool nx_ok;
static u64 kernel_root;      // raíz original (la de Limine): la del kernel

static u64 rdmsr(u32 msr) {
    u32 lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((u64)hi << 32) | lo;
}

const char *arch_paging_check(void) {
    u64 cr4, cr3;
    __asm__ volatile("mov %%cr4, %0; mov %%cr3, %1" : "=r"(cr4), "=r"(cr3));
    if (cr4 & (1ull << 12)) return "paginacion de 5 niveles no soportada aun";
    nx_ok = rdmsr(0xC0000080) & (1ull << 11);
    kernel_root = cr3 & ADDR;
    return NULL;
}

u64 arch_page_root(void) { return kernel_root; }

// Las tablas intermedias de usuario llevan US: el permiso final lo decide la hoja
u64 arch_pte_table(u64 pa, bool user) { return (pa & ADDR) | P | RW | (user ? US : 0); }

u64 arch_pte_leaf(u64 pa, u32 f) {
    u64 e = (pa & ADDR) | P;
    if (f & VMM_USER) e |= US;      // páginas de programa: NO globales (son de cada proceso)
    else e |= G;                    // páginas del kernel: globales
    if (f & VMM_WRITE)  e |= RW;
    if (f & VMM_DEVICE) e |= PCD;
    if (f & VMM_WC)     e |= PWT;
    if (f & VMM_SHARED) e |= SW_SHARED;
    if (!(f & VMM_EXEC) && nx_ok) e |= NX;   // W^X
    return e;
}

bool arch_pte_valid(u64 e) { return e & P; }
bool arch_pte_is_block(u64 e, int lvl) { return (lvl == 1 || lvl == 2) && (e & PS); }
u64  arch_pte_addr(u64 e) { return e & ADDR; }
bool arch_pte_is_shared(u64 e) { return e & SW_SHARED; }

// Cambiar de proceso = cargar CR3. Esto vacía del TLB las traducciones
// NO globales (las del programa anterior) pero conserva las del kernel,
// que marcamos como globales: el kernel no "se enfría" al cambiar.
void arch_switch_space(u64 root, u16 asid) {
    (void)asid;
    struct cpu *c = this_cpu();
    u64 r = root ? root : kernel_root;
    if (c->cur_root == r) return;
    c->cur_root = r;
    __asm__ volatile("mov %0, %%cr3" :: "r"(r) : "memory");
}

void arch_flush_asid(u16 asid) { (void)asid; }   // CR3 ya vacía lo del proceso
