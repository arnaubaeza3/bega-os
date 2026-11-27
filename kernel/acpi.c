// Bega OS — lector mínimo de ACPI. Creado por Arnau.
// ACPI son unas tablas que deja el firmware (BIOS/UEFI) en memoria y
// que describen el hardware: dónde está el controlador de
// interrupciones, cuántos núcleos hay... Es lo que permite que el
// MISMO kernel funcione en máquinas distintas sin cambiar nada.
#include "bega.h"

struct __attribute__((packed)) sdt_header {
    char sig[4]; u32 length; u8 rev, checksum;
    char oem[6], oem_table[8]; u32 oem_rev, creator, creator_rev;
};

static struct sdt_header *xsdt;
static bool use_xsdt;

static struct sdt_header *map_table(u64 phys) {
    struct sdt_header *h = vmm_map_phys(phys, sizeof *h, 0);
    return vmm_map_phys(phys, h->length, 0);   // ya sabemos el tamaño
}

void acpi_init(u64 rsdp) {
    if (rsdp >= hhdm_offset) rsdp -= hhdm_offset;    // por si viene virtual
    u8 *r = vmm_map_phys(rsdp, 36, 0);
    if (memcmp(r, "RSD PTR ", 8)) return;
    if (r[15] >= 2 && *(u64 *)(r + 24)) {             // ACPI 2.0+: XSDT (64 bits)
        xsdt = map_table(*(u64 *)(r + 24)); use_xsdt = true;
    } else {
        xsdt = map_table(*(u32 *)(r + 16));
    }
}

void *acpi_find(const char sig[4]) {
    if (!xsdt) return NULL;
    u64 n = (xsdt->length - sizeof *xsdt) / (use_xsdt ? 8 : 4);
    u8 *entries = (u8 *)(xsdt + 1);
    for (u64 i = 0; i < n; i++) {
        u64 phys = use_xsdt ? *(u64 *)(entries + i * 8) : *(u32 *)(entries + i * 4);
        struct sdt_header *h = vmm_map_phys(phys, sizeof *h, 0);
        if (!memcmp(h->sig, sig, 4)) return map_table(phys);
    }
    return NULL;
}
