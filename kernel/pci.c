// Bega OS — bus PCI Express (ECAM). Creado por Arnau.
// PCI es el bus donde cuelgan casi todos los dispositivos (discos, red,
// USB, virtio...). En PCI Express la configuración de cada dispositivo
// está en memoria ("ECAM"), y la tabla ACPI MCFG dice dónde.
#include "bega.h"

static u64 ecam_phys;
static u32 bus_start, bus_end;
static volatile u8 *bus_map[256];     // cada bus se mapea (1 MiB) solo si se usa

// VMware y los PC reales cuelgan dispositivos detrás de puentes PCI, en
// buses con números altos. En vez de mapear los 256 buses (256 MiB), se
// recorre el árbol desde el bus raíz siguiendo los puentes.
void pci_init(void) {
    u8 *mcfg = acpi_find("MCFG");
    if (!mcfg) return;
    ecam_phys = *(u64 *)(mcfg + 44);
    bus_start = mcfg[44 + 10];
    bus_end = mcfg[44 + 11];
}

static volatile u32 *cfg(u32 bus, u32 dev, u32 fn, u32 off) {
    if (!ecam_phys || bus < bus_start || bus > bus_end) return 0;
    if (!bus_map[bus]) bus_map[bus] = vmm_map_phys(ecam_phys + ((u64)(bus - bus_start) << 20), 1 << 20, VMM_WRITE | VMM_DEVICE);
    return (volatile u32 *)(bus_map[bus] + ((dev << 15) | (fn << 12) | (off & 0xFFC)));
}

u32 pci_read32(u32 bus, u32 dev, u32 fn, u32 off) { volatile u32 *p = cfg(bus, dev, fn, off); return p ? *p : 0xFFFFFFFF; }
void pci_write32(u32 bus, u32 dev, u32 fn, u32 off, u32 v) { volatile u32 *p = cfg(bus, dev, fn, off); if (p) *p = v; }

static void scan_bus(u32 b, pci_found_fn f, int depth) {
    for (u32 d = 0; d < 32; d++)
        for (u32 fn = 0; fn < 8; fn++) {
            u32 id = pci_read32(b, d, fn, 0);
            if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; else continue; }
            f(b, d, fn, (u16)id, (u16)(id >> 16));
            u32 hdr = (pci_read32(b, d, fn, 0x0C) >> 16) & 0xFF;
            if ((hdr & 0x7F) == 1 && depth < 8) {                    // puente: seguir a su bus
                u32 sec = (pci_read32(b, d, fn, 0x18) >> 8) & 0xFF;
                if (sec > b && sec <= bus_end) scan_bus(sec, f, depth + 1);
            }
            if (fn == 0 && !(hdr & 0x80)) break;                     // no multifunción
        }
}
void pci_foreach(pci_found_fn f) {
    if (!ecam_phys) return;
    scan_bus(bus_start, f, 0);
}
