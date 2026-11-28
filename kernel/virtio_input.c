// Bega OS — driver virtio-input (teclado, ratón y tableta virtuales).
// Creado por Arnau.
//
// "virtio" es el estándar de dispositivos de las máquinas virtuales
// (QEMU, UTM en Mac, KVM, la nube...). El driver y el dispositivo se
// comunican por "virtqueues": anillos en memoria donde el driver deja
// buffers vacíos y el dispositivo los devuelve con eventos dentro.
//
// Este driver no usa interrupciones (necesitarían MSI y el ITS del GIC):
// revisa la cola 100 veces por segundo con una tarea que, mientras tanto,
// duerme. Cuesta casi nada y funciona igual en x86 y en ARM.
#include "bega.h"

#define QSIZE 64
#define MAX_DEV 4

struct vq_desc { u64 addr; u32 len; u16 flags, next; };
struct vq_avail { u16 flags, idx, ring[QSIZE]; };
struct vq_used_elem { u32 id, len; };
struct vq_used { u16 flags, idx; struct vq_used_elem ring[QSIZE]; };

struct vdev {
    volatile u8 *common;
    volatile u16 *notify;
    struct vq_desc *desc;
    struct vq_avail *avail;
    volatile struct vq_used *used;
    struct input_event *events;       // QSIZE eventos de 8 bytes
    u16 last_used;
};
static struct vdev devs[MAX_DEV];
static int ndevs;

#define C8(o)  (*(volatile u8  *)(d->common + (o)))
#define C16(o) (*(volatile u16 *)(d->common + (o)))
#define C32(o) (*(volatile u32 *)(d->common + (o)))
#define C64(o) (*(volatile u64 *)(d->common + (o)))

static u64 bar_addr(u32 b, u32 dv, u32 fn, u32 bar) {
    u32 lo = pci_read32(b, dv, fn, 0x10 + 4 * bar);
    u64 a = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2) a |= (u64)pci_read32(b, dv, fn, 0x14 + 4 * bar) << 32;   // 64 bits
    return a;
}

static void found(u32 b, u32 dv, u32 fn, u16 vendor, u16 device) {
    if (vendor != 0x1AF4 || device != 0x1052 || ndevs >= MAX_DEV) return;   // virtio 1.0 input
    struct vdev *d = &devs[ndevs];
    pci_write32(b, dv, fn, 0x04, pci_read32(b, dv, fn, 0x04) | 0x6);       // memoria + bus master
    u64 notify_base = 0; u32 notify_mul = 0;
    for (u32 cap = pci_read32(b, dv, fn, 0x34) & 0xFF; cap; ) {
        u32 h = pci_read32(b, dv, fn, cap);
        u32 type = (h >> 24) & 0xFF;
        // Solo nos interesan la configuración común (1) y la de avisos (2).
        // (La de tipo 5 no apunta a memoria: no hay que leer su BAR.)
        if ((h & 0xFF) == 0x09 && (type == 1 || type == 2)) {
            u32 bar = pci_read32(b, dv, fn, cap + 4) & 0xFF;
            u32 off = pci_read32(b, dv, fn, cap + 8), len = pci_read32(b, dv, fn, cap + 12);
            u64 a = bar_addr(b, dv, fn, bar);
            if (!a) return;                                                  // sin BAR asignado
            if (type == 1) d->common = vmm_map_phys(a + off, len, VMM_WRITE | VMM_DEVICE);
            if (type == 2) { notify_base = (u64)vmm_map_phys(a + off, len, VMM_WRITE | VMM_DEVICE);
                             notify_mul = pci_read32(b, dv, fn, cap + 16); }
        }
        cap = (h >> 8) & 0xFF;
    }
    if (!d->common || !notify_base) return;

    C8(0x14) = 0;                                    // reset
    C8(0x14) = 1 | 2;                                // ACKNOWLEDGE | DRIVER
    C32(0x08) = 1; C32(0x0C) = 1;                    // aceptar VIRTIO_F_VERSION_1 (bit 32)
    C32(0x08) = 0; C32(0x0C) = 0;
    C8(0x14) |= 8;                                   // FEATURES_OK
    if (!(C8(0x14) & 8)) return;

    C16(0x16) = 0;                                   // cola 0: eventos
    u16 qs = C16(0x18);
    if (qs == 0) return;
    if (qs > QSIZE) qs = QSIZE;
    C16(0x18) = qs;
    u64 pd = pmm_alloc(), pa = pmm_alloc(), pu = pmm_alloc(), pe = pmm_alloc();
    d->desc = phys_to_virt(pd); d->avail = phys_to_virt(pa);
    d->used = phys_to_virt(pu); d->events = phys_to_virt(pe);
    memset(d->desc, 0, PAGE_SIZE); memset(d->avail, 0, PAGE_SIZE);
    memset((void *)d->used, 0, PAGE_SIZE);
    for (u16 i = 0; i < qs; i++) {
        d->desc[i] = (struct vq_desc){ pe + i * 8, 8, 2 /* el dispositivo escribe */, 0 };
        d->avail->ring[i] = i;
    }
    d->avail->idx = qs;
    C64(0x20) = pd; C64(0x28) = pa; C64(0x30) = pu;
    u16 noff = C16(0x1E);
    C16(0x1C) = 1;                                   // activar la cola
    C8(0x14) |= 4;                                   // DRIVER_OK
    d->notify = (volatile u16 *)(notify_base + (u64)noff * notify_mul);
    *d->notify = 0;
    ndevs++;
}

static void poll_task(void *arg) {
    (void)arg;
    for (;;) {
        for (int i = 0; i < ndevs; i++) {
            struct vdev *d = &devs[i];
            bool any = false;
            while (d->last_used != d->used->idx) {
                __asm__ volatile("" ::: "memory");
                struct vq_used_elem e = d->used->ring[d->last_used % QSIZE];
                struct input_event ev = d->events[e.id % QSIZE];
                if (ev.type != EV_SYN) input_report(ev.type, ev.code, ev.value);
                d->avail->ring[d->avail->idx % QSIZE] = (u16)e.id;   // devolver el buffer
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
                d->avail->idx++;
                d->last_used++;
                any = true;
            }
            if (any) { __atomic_thread_fence(__ATOMIC_SEQ_CST); *d->notify = 0; }
        }
        task_sleep(10);
    }
}

void virtio_input_init(void) {
    pci_foreach(found);
    if (ndevs) task_create("virtio-in", poll_task, NULL, 1, ANY_CPU);
}

int virtio_input_count(void) { return ndevs; }
