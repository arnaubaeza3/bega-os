// Bega OS — heap del kernel: kmalloc / kfree. Creado por Arnau.
//
// Asignador "slab" por clases de tamaño (16 ... 2048 bytes).
//
// RENDIMIENTO
//  - CADA NÚCLEO tiene su propia lista de trozos libres por clase: el
//    camino normal de kmalloc/kfree no toca ningún cerrojo ni compite
//    con otros núcleos. Solo al quedarse sin trozos se coge una página
//    nueva (con cerrojo).
//  - O(1): sacar/meter el primero de una lista. LIFO: lo último liberado
//    se reutiliza antes porque sigue en la caché de la CPU.
//  - Sin cabecera por objeto: la clase se guarda una vez por página.
//
// SEGURIDAD
//  - kfree comprueba que el puntero sea del heap y esté alineado a un
//    trozo real: un puntero basura produce un pánico claro en vez de
//    corromper la memoria.
//  - Detección de DOBLE LIBERACIÓN: al liberar se escribe una marca de
//    64 bits en el trozo; si se libera otra vez y la marca sigue ahí,
//    pánico. (Una de las vulnerabilidades más explotadas en los SO.)
//  - Tamaños absurdos (> 1 GiB) se rechazan: evita desbordamientos de
//    enteros al calcular páginas.
#include "bega.h"

#define HEAP_BASE  0xffffff0000000000ull
#define BIG        0xFFFFFFFFu
#define FREE_MAGIC 0xDEADBE6AF4EEB10Cull
#define MAX_ALLOC  (1ull << 30)

struct page_hdr { u32 cls; u32 npages; u64 magic; };   // 16 bytes
struct free_obj { struct free_obj *next; u64 magic; };
#define PAGE_MAGIC 0xB16A0B16A0B16A0Bull

static const u32 class_size[HEAP_CLASSES] = { 16, 32, 64, 128, 256, 512, 1024, 2048 };
static u64 heap_top = HEAP_BASE;
static spinlock_t lock;

static void *get_pages(u64 n) {
    u64 va = __atomic_fetch_add(&heap_top, n * PAGE_SIZE, __ATOMIC_RELAXED);
    for (u64 i = 0; i < n; i++) {
        u64 pa = pmm_alloc();
        if (!pa || !vmm_map(va + i * PAGE_SIZE, pa, VMM_WRITE)) return NULL;
    }
    return (void *)va;
}

static inline int class_of(size_t n) {
    // Sin bucle: la clase sale del logaritmo en base 2 (1 instrucción: clz)
    if (n <= 16) return 0;
    int c = 64 - __builtin_clzll(n - 1) - 4;   // 17..32 -> 1, 33..64 -> 2 ...
    return c < HEAP_CLASSES ? c : -1;
}

static bool refill(struct cpu *cpu, int c) {
    spin_lock(&lock);
    struct page_hdr *h = get_pages(1);
    spin_unlock(&lock);
    if (!h) return false;
    h->cls = (u32)c; h->npages = 1; h->magic = PAGE_MAGIC;
    u8 *p = (u8 *)(h + 1), *end = (u8 *)h + PAGE_SIZE;
    for (; p + class_size[c] <= end; p += class_size[c]) {
        struct free_obj *o = (struct free_obj *)p;
        o->next = cpu->free_list[c];
        o->magic = FREE_MAGIC;
        cpu->free_list[c] = o;
    }
    return true;
}

void heap_init(void) { }

void *kmalloc(size_t n) {
    if (unlikely(n == 0 || n > MAX_ALLOC)) return NULL;
    int c = class_of(n);
    if (unlikely(c < 0)) {                         // grande: páginas enteras
        u64 np = (n + sizeof(struct page_hdr) + PAGE_SIZE - 1) / PAGE_SIZE;
        u64 f = arch_irq_save();
        spin_lock(&lock);
        struct page_hdr *h = get_pages(np);
        spin_unlock(&lock);
        arch_irq_restore(f);
        if (!h) return NULL;
        h->cls = BIG; h->npages = (u32)np; h->magic = PAGE_MAGIC;
        return h + 1;
    }
    // Interrupciones fuera = esta tarea no puede cambiar de núcleo a mitad
    u64 f = arch_irq_save();
    struct cpu *cpu = this_cpu();
    if (unlikely(!cpu->free_list[c]) && !refill(cpu, c)) { arch_irq_restore(f); return NULL; }
    struct free_obj *o = cpu->free_list[c];
    cpu->free_list[c] = o->next;
    arch_irq_restore(f);
    o->magic = 0;                                  // ya no está libre
    return o;
}

void kfree(void *ptr) {
    if (!ptr) return;
    u64 a = (u64)ptr;
    struct page_hdr *h = (struct page_hdr *)(a & ~(PAGE_SIZE - 1));
    if (unlikely(a < HEAP_BASE || a >= heap_top || h->magic != PAGE_MAGIC))
        kpanic("kfree: puntero que no es del heap");
    if (h->cls == BIG) {
        if ((u64)(h + 1) != a) kpanic("kfree: puntero en mitad de un bloque");
        u64 n = h->npages;
        h->magic = 0;
        for (u64 i = 0; i < n; i++) pmm_free(vmm_unmap((u64)h + i * PAGE_SIZE));
        return;
    }
    if (unlikely(h->cls >= HEAP_CLASSES || (a - (u64)(h + 1)) % class_size[h->cls]))
        kpanic("kfree: puntero desalineado (no es el inicio de un bloque)");
    struct free_obj *o = ptr;
    if (unlikely(o->magic == FREE_MAGIC)) kpanic("kfree: DOBLE LIBERACION detectada");
    o->magic = FREE_MAGIC;
    u64 f = arch_irq_save();
    struct cpu *cpu = this_cpu();
    o->next = cpu->free_list[h->cls];
    cpu->free_list[h->cls] = o;
    arch_irq_restore(f);
}
