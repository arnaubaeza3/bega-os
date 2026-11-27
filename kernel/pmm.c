// Bega OS — PMM: gestor de memoria FÍSICA. Creado por Arnau.
//
// La RAM se reparte en páginas de 4 KiB. Un bitmap guarda 1 bit por
// página: 1 = ocupada, 0 = libre. Con 16 GiB son 4 millones de
// páginas y el bitmap ocupa solo 512 KiB.
//
// Optimizaciones:
//  - Se busca de 64 en 64: si una palabra de 64 bits no es todo 1,
//    hay una página libre dentro, y __builtin_ctzll (UNA instrucción
//    de CPU: tzcnt en x86, rbit+clz en ARM) dice cuál.
//  - "Next fit": recordamos dónde encontramos la última página libre
//    y empezamos a buscar desde ahí, no desde el principio.
#include "bega.h"
#include "limine.h"

static u64 *bitmap;
static u64 total_pages, usable_pages, free_pages, words, hint;
static spinlock_t lock;               // varios núcleos pueden pedir memoria a la vez

static inline void set_used(u64 page) { bitmap[page / 64] |=  (1ull << (page % 64)); }
static inline void set_free(u64 page) { bitmap[page / 64] &= ~(1ull << (page % 64)); }

// Liberar un rango [first, last): los bordes bit a bit y el centro de
// 64 en 64 (una escritura por cada 256 KiB de RAM en vez de 64).
static void free_range(u64 first, u64 last) {
    u64 n = last - first;
    while (first < last && first % 64) set_free(first++);
    for (; first + 64 <= last; first += 64) bitmap[first / 64] = 0;
    while (first < last) set_free(first++);
    free_pages += n; usable_pages += n;
}

void pmm_init(struct limine_memmap_response *mm) {
    // 1. ¿Hasta dónde llega la RAM utilizable?
    u64 top = 0;
    for (u64 i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];
        if (e->type == LIMINE_MEMMAP_USABLE && e->base + e->length > top)
            top = e->base + e->length;
    }
    total_pages = top / PAGE_SIZE;
    words = (total_pages + 63) / 64;
    u64 bytes = (words * 8 + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

    // 2. Guardar el bitmap en la primera zona libre donde quepa
    for (u64 i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];
        if (e->type == LIMINE_MEMMAP_USABLE && e->length >= bytes) {
            bitmap = phys_to_virt(e->base);
            break;
        }
    }
    if (!bitmap) kpanic("PMM: no hay sitio para el bitmap");

    // 3. Todo ocupado, y luego liberamos solo lo que es RAM usable
    memset(bitmap, 0xFF, words * 8);
    for (u64 i = 0; i < mm->entry_count; i++) {
        struct limine_memmap_entry *e = mm->entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE) continue;
        free_range(e->base / PAGE_SIZE, (e->base + e->length) / PAGE_SIZE);
    }
    // 4. Las páginas del propio bitmap y la página 0 no se reparten
    u64 bm_phys = (u64)bitmap - hhdm_offset;
    for (u64 p = 0; p < bytes / PAGE_SIZE; p++) { set_used(bm_phys / PAGE_SIZE + p); free_pages--; }
    if (!(bitmap[0] & 1)) { set_used(0); free_pages--; }
}

u64 pmm_alloc(void) {
    u64 f = arch_irq_save();
    spin_lock(&lock);
    for (u64 n = 0; n < words; n++) {
        u64 w = (hint + n) % words;
        if (bitmap[w] != ~0ull) {                 // hay algún 0 aquí
            u64 bit = __builtin_ctzll(~bitmap[w]); // primer 0, en 1 instrucción
            u64 page = w * 64 + bit;
            if (page >= total_pages) continue;
            bitmap[w] |= 1ull << bit;
            hint = w;
            free_pages--;
            spin_unlock(&lock); arch_irq_restore(f);
            return page * PAGE_SIZE;
        }
    }
    spin_unlock(&lock); arch_irq_restore(f);
    return 0;                                      // sin memoria
}

void pmm_free(u64 phys) {
    u64 page = phys / PAGE_SIZE;
    u64 f = arch_irq_save();
    spin_lock(&lock);
    if (page >= total_pages || !(bitmap[page / 64] & (1ull << (page % 64))))
        kpanic("PMM: se libera una pagina que no estaba ocupada");
    set_free(page);
    free_pages++;
    if (page / 64 < hint) hint = page / 64;        // reutilizar memoria baja
    spin_unlock(&lock); arch_irq_restore(f);
}

u64 pmm_free_pages(void)  { return free_pages; }
u64 pmm_total_pages(void) { return usable_pages; }
