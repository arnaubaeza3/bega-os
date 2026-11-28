// Bega OS — bus PCI Express (ECAM). Creado por Arnau.
// PCI es el bus donde cuelgan casi todos los dispositivos (discos, red,
// USB, virtio...). En PCI Express la configuración de cada dispositivo
// está en memoria ("ECAM"), y la tabla ACPI MCFG dice dónde.
#include "bega.h"

static volatile u8 *ecam;
static u32 bus_start, bus_end;

#define BUSES_MAPPED 4

void pci_init(void) {
    u8 *mcfg = acpi_find("MCFG");
    if (!mcfg) return;
    u64 base = *(u64 *)(mcfg + 44);
    bus_start = mcfg[44 + 10];
    bus_end = mcfg[44 + 11];
    if (bus_end - bus_start + 1 > BUSES_MAPPED) bus_end = bus_start + BUSES_MAPPED - 1;
    // 1 MiB por bus (32 dispositivos x 8 funciones x 4 KiB)
    ecam = vmm_map_phys(base + ((u64)bus_start << 20), (u64)(bus_end - bus_start + 1) << 20,
                        VMM_WRITE | VMM_DEVICE);
}

static volatile u32 *cfg(u32 bus, u32 dev, u32 fn, u32 off) {
    return (volatile u32 *)(ecam + (((u64)(bus - bus_start) << 20) | (dev << 15) | (fn << 12) | (off & 0xFFC)));
}

u32 pci_read32(u32 bus, u32 dev, u32 fn, u32 off) { return ecam ? *cfg(bus, dev, fn, off) : 0xFFFFFFFF; }
void pci_write32(u32 bus, u32 dev, u32 fn, u32 off, u32 v) { if (ecam) *cfg(bus, dev, fn, off) = v; }

void pci_foreach(pci_found_fn f) {
    if (!ecam) return;
    for (u32 b = bus_start; b <= bus_end; b++)
        for (u32 d = 0; d < 32; d++)
            for (u32 fn = 0; fn < 8; fn++) {
                u32 id = pci_read32(b, d, fn, 0);
                if ((id & 0xFFFF) == 0xFFFF) { if (fn == 0) break; else continue; }
                f(b, d, fn, (u16)id, (u16)(id >> 16));
                if (fn == 0 && !(pci_read32(b, d, 0, 0x0C) & (0x80 << 16))) break;   // no multifunción
            }
}
