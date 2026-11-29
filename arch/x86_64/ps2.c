// Bega OS — teclado y ratón PS/2 + IOAPIC (x86_64). Creado por Arnau.
//
// PS/2 es el puerto de teclado/ratón de siempre. En los PCs actuales con
// USB, la BIOS/UEFI lo emula, así que sigue funcionando casi en todas partes.
// Sus interrupciones llegan por el IOAPIC, que reparte las IRQs de los
// dispositivos entre los núcleos. Su dirección y las excepciones de
// cableado ("overrides") vienen en la tabla ACPI MADT.
#include "bega.h"

static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0, %1" :: "a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p)); return v; }

#define VEC_KBD   36
#define VEC_MOUSE 37

static volatile u32 *ioapic;
static u32 ioapic_gsi_base;
static struct { u8 src; u32 gsi; u16 flags; } isos[16];
static int nisos;

static void ioapic_w(u32 reg, u32 v) { ioapic[0] = reg; ioapic[4] = v; }

static bool ioapic_find(void) {
    u8 *madt = acpi_find("APIC");
    if (!madt) return false;
    u32 len = *(u32 *)(madt + 4);
    for (u32 off = 44; off + 2 <= len && madt[off + 1]; off += madt[off + 1]) {
        u8 *e = madt + off;
        if (e[0] == 1 && !ioapic) {
            ioapic = vmm_map_phys(*(u32 *)(e + 4), PAGE_SIZE, VMM_WRITE | VMM_DEVICE);
            ioapic_gsi_base = *(u32 *)(e + 8);
        } else if (e[0] == 2 && nisos < 16) {
            isos[nisos].src = e[3]; isos[nisos].gsi = *(u32 *)(e + 4); isos[nisos].flags = *(u16 *)(e + 8);
            nisos++;
        }
    }
    return ioapic != NULL;
}

// Llevar la IRQ "isa" (0-15) al vector "vec" del núcleo 0
static void ioapic_route(u32 isa, u32 vec) {
    u32 gsi = isa, lo = vec;
    for (int i = 0; i < nisos; i++)
        if (isos[i].src == isa) {
            gsi = isos[i].gsi;
            if ((isos[i].flags & 3) == 3) lo |= 1u << 13;        // activa en nivel bajo
            if (((isos[i].flags >> 2) & 3) == 3) lo |= 1u << 15; // por nivel
        }
    u32 pin = gsi - ioapic_gsi_base;
    ioapic_w(0x10 + 2 * pin + 1, cpus[0].hw_id << 24);
    ioapic_w(0x10 + 2 * pin, lo);
}

static u8 psize = 3;                                // bytes por paquete del ratón
static void wait_write(void) { for (int i = 0; i < 100000 && (inb(0x64) & 2); i++) { } }
static void wait_read(void)  { for (int i = 0; i < 100000 && !(inb(0x64) & 1); i++) { } }
static void ctrl_cmd(u8 c) { wait_write(); outb(0x64, c); }
static void mouse_cmd(u8 c) { ctrl_cmd(0xD4); wait_write(); outb(0x60, c); wait_read(); inb(0x60); }

void arch_input_init(void) {
    if (!ioapic_find()) return;
    ctrl_cmd(0xAD); ctrl_cmd(0xA7);                  // apagar ambos puertos
    for (int i = 0; i < 16 && (inb(0x64) & 1); i++) inb(0x60);   // vaciar
    ctrl_cmd(0x20); wait_read();
    u8 conf = inb(0x60);
    conf |= 0x03;                                    // IRQ de teclado y ratón
    conf |= 0x40;                                    // traducción a "set 1" (= códigos Linux)
    ctrl_cmd(0x60); wait_write(); outb(0x60, conf);
    ctrl_cmd(0xAE); ctrl_cmd(0xA8);                  // encender ambos puertos
    mouse_cmd(0xF6);                                 // ratón: valores por defecto
    // rueda (IntelliMouse): frecuencias 200, 100, 80 y preguntar el tipo; 3 = paquetes de 4 bytes
    mouse_cmd(0xF3); mouse_cmd(200); mouse_cmd(0xF3); mouse_cmd(100); mouse_cmd(0xF3); mouse_cmd(80);
    ctrl_cmd(0xD4); wait_write(); outb(0x60, 0xF2); wait_read(); inb(0x60); wait_read();
    if (inb(0x60) == 3) psize = 4;
    mouse_cmd(0xF4);                                 // activar
    ioapic_route(1, VEC_KBD);
    ioapic_route(12, VEC_MOUSE);
}

// El "set 1" de PS/2 coincide con los códigos de tecla de Linux para casi
// todas las teclas. Las extendidas (prefijo E0) se traducen aquí.
static u16 ext_key(u8 sc) {
    switch (sc) {
    case 0x48: return 103; case 0x50: return 108; case 0x4B: return 105; case 0x4D: return 106;
    case 0x1C: return 96;  case 0x1D: return 97;  case 0x38: return 100; case 0x47: return 102;
    case 0x4F: return 107; case 0x49: return 104; case 0x51: return 109; case 0x52: return 110;
    case 0x53: return 111; case 0x5B: return 125; case 0x5C: return 126; case 0x35: return 98; case 0x37: return 99;
    default:   return 0;
    }
}

static bool e0;
void ps2_kbd_irq(void) {
    u8 sc = inb(0x60);
    if (sc == 0xE0) { e0 = true; return; }
    u16 key = e0 ? ext_key(sc & 0x7F) : (sc & 0x7F);
    e0 = false;
    if (key) input_report(EV_KEY, key, (sc & 0x80) ? 0 : 1);
}

static u8 pkt[4], npkt, buttons;
void ps2_mouse_irq(void) {
    u8 b = inb(0x60);
    if (npkt == 0 && !(b & 0x08)) return;            // resincronizar
    pkt[npkt++] = b;
    if (npkt < psize) return;
    npkt = 0;
    if (psize == 4) { int z = (int)(signed char)(u8)(pkt[3] << 4) >> 4; if (z) input_report(EV_REL, 8, -z); }   // rueda
    int dx = pkt[1] - ((pkt[0] & 0x10) ? 256 : 0);
    int dy = pkt[2] - ((pkt[0] & 0x20) ? 256 : 0);
    if (dx) input_report(EV_REL, 0, dx);
    if (dy) input_report(EV_REL, 1, -dy);             // PS/2: Y hacia arriba
    u8 nb = pkt[0] & 7;
    for (int i = 0; i < 3; i++)
        if ((nb ^ buttons) & (1 << i))
            input_report(EV_KEY, i == 0 ? BTN_LEFT : i == 1 ? BTN_RIGHT : BTN_MIDDLE, (nb >> i) & 1);
    buttons = nb;
}
