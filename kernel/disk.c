// Bega OS — disco: controlador NVMe propio. Creado por Arnau.
//
// NVMe es como hablan los discos SSD modernos (y el disco virtual de VMware en los
// Mac con chip M). Funciona con colas en memoria:
//   · cola de envío (SQ): Bega escribe órdenes de 64 bytes ("lee 16 sectores desde el 2048
//     y déjalos en esta página") y avisa al disco tocando un "timbre" (doorbell);
//   · cola de terminados (CQ): el disco escribe ahí una respuesta de 16 bytes por orden.
//     Un bit de "fase" que cambia en cada vuelta dice cuáles son nuevas.
// Hay una pareja de colas de administración (identificar el disco, crear colas) y otra
// para leer y escribir. Sin interrupciones: Bega espera la respuesta mirando la cola.
//
// Seguridad: los programas solo ven el disco con un permiso (handle) de tipo DISK, y el
// núcleo solo deja ESCRIBIR si el disco estaba vacío o ya es un disco de Bega: un disco
// con otro sistema u otros datos queda en solo lectura.
#include "bega.h"

static spinlock_t dlock;
#define LOCK()   u64 _f = arch_irq_save(); spin_lock(&dlock)
#define UNLOCK() spin_unlock(&dlock); arch_irq_restore(_f)

#define QN 64                                   // entradas por cola
static volatile u8 *nv;                         // registros del controlador
static u32 dstride;
static u32 *asq, *acq, *iosq, *iocq;            // colas (vistas como palabras de 32 bits)
static u64 asq_p, acq_p, iosq_p, iocq_p;
static u32 asq_t, acq_h, iosq_t, iocq_h; static u8 acq_ph = 1, iocq_ph = 1;
static u16 cid;
static u8 *bounce[2]; static u64 bounce_p[2];   // 2 páginas para los datos (8 KiB por orden)
static u64 nsectors; static u32 secsize = 512;
static int have_disk, writable;
static char model[41];

#define REG32(o) (*(volatile u32 *)(nv + (o)))
#define REG64(o) (*(volatile u64 *)(nv + (o)))

static void db(u32 idx, u32 v) { *(volatile u32 *)(nv + 0x1000 + idx * dstride) = v; }

// Envía una orden a una cola y espera su respuesta. Devuelve el estado (0 = bien).
static int submit(int io, const u32 cmd[16]) {
    u32 *sq = io ? iosq : asq, *cq = io ? iocq : acq;
    u32 *t = io ? &iosq_t : &asq_t, *h = io ? &iocq_h : &acq_h; u8 *ph = io ? &iocq_ph : &acq_ph;
    u16 id = ++cid;
    u32 *e = sq + *t * 16;
    for (int i = 0; i < 16; i++) e[i] = cmd[i];
    e[0] = (e[0] & 0xFFFF) | ((u32)id << 16);
    *t = (*t + 1) % QN;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    db(io ? 2 : 0, *t);                         // timbre de la cola de envío
    u64 end = arch_time_ns() + 5000000000ull;   // 5 s como mucho
    for (;;) {
        volatile u32 *c = cq + *h * 4;
        u32 dw3 = c[3];
        if (((dw3 >> 16) & 1) == *ph) {
            int st = (int)((dw3 >> 17) & 0x7FFF);
            *h = (*h + 1) % QN; if (!*h) *ph ^= 1;
            db(io ? 3 : 1, *h);                 // timbre de la cola de terminados
            if ((dw3 & 0xFFFF) == id) return st;
            continue;
        }
        if (arch_time_ns() > end) return -1;
        arch_cpu_relax();
    }
}

static int rw(int write, u64 lba, u32 n) {      // n sectores, que caben en las 2 páginas
    u32 c[16]; memset(c, 0, sizeof c);
    c[0] = write ? 0x01 : 0x02; c[1] = 1;
    *(u64 *)&c[6] = bounce_p[0];
    *(u64 *)&c[8] = n * secsize > PAGE_SIZE ? bounce_p[1] : 0;
    c[10] = (u32)lba; c[11] = (u32)(lba >> 32); c[12] = n - 1;
    return submit(1, c);
}

static int looks_empty_or_bega(void) {
    // Sector 0: si tiene la marca de Bega, es nuestro. Si no, los primeros 34 sectores
    // (donde van MBR y GPT) tienen que estar a cero para considerarlo vacío.
    if (rw(0, 0, 1)) return 0;
    if (!memcmp(bounce[0], "BEGADISK", 8)) return 1;
    for (u64 l = 0; l < 34; l += 16) {
        if (rw(0, l, 16)) return 0;
        for (u32 i = 0; i < 16 * secsize; i++) if (bounce[i / PAGE_SIZE][i % PAGE_SIZE]) return 0;
    }
    return 1;
}

static void nvme_found(u32 b, u32 d, u32 f, u16 vendor, u16 device) {
    (void)vendor; (void)device;
    if (have_disk) return;
    if ((pci_read32(b, d, f, 0x08) >> 8) != 0x010802) return;   // almacenamiento / NVM / NVMe
    pci_write32(b, d, f, 0x04, pci_read32(b, d, f, 0x04) | 0x6); // memoria + bus master
    u32 lo = pci_read32(b, d, f, 0x10);
    u64 bar = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2) bar |= (u64)pci_read32(b, d, f, 0x14) << 32;
    if (!bar) return;
    nv = vmm_map_phys(bar, 0x4000, VMM_WRITE | VMM_DEVICE);
    u64 cap = REG64(0x00);
    dstride = 4u << ((cap >> 32) & 0xF);
    u64 tmo = ((cap >> 24) & 0xFF) * 500000000ull + 1000000000ull;
    REG32(0x14) &= ~1u;                                         // apagar el controlador
    u64 end = arch_time_ns() + tmo;
    while ((REG32(0x1C) & 1) && arch_time_ns() < end) arch_cpu_relax();
    asq_p = pmm_alloc(); acq_p = pmm_alloc(); iosq_p = pmm_alloc(); iocq_p = pmm_alloc();
    bounce_p[0] = pmm_alloc(); bounce_p[1] = pmm_alloc();
    if (!asq_p || !acq_p || !iosq_p || !iocq_p || !bounce_p[0] || !bounce_p[1]) return;
    asq = phys_to_virt(asq_p); acq = phys_to_virt(acq_p); iosq = phys_to_virt(iosq_p); iocq = phys_to_virt(iocq_p);
    bounce[0] = phys_to_virt(bounce_p[0]); bounce[1] = phys_to_virt(bounce_p[1]);
    memset(asq, 0, PAGE_SIZE); memset(acq, 0, PAGE_SIZE); memset(iosq, 0, PAGE_SIZE); memset(iocq, 0, PAGE_SIZE);
    REG32(0x24) = ((QN - 1) << 16) | (QN - 1);
    REG64(0x28) = asq_p; REG64(0x30) = acq_p;
    REG32(0x14) = 1 | (6u << 16) | (4u << 20);                  // encender: páginas de 4 KiB, SQE 64 B, CQE 16 B
    end = arch_time_ns() + tmo;
    while (!(REG32(0x1C) & 1)) { if (arch_time_ns() > end || (REG32(0x1C) & 2)) { kprintf("[ !! ] Disco NVMe: no arranca\n"); return; } arch_cpu_relax(); }
    u32 c[16];
    // Identificar el controlador (modelo) y el espacio de nombres 1 (tamaño)
    memset(c, 0, sizeof c); c[0] = 0x06; *(u64 *)&c[6] = bounce_p[0]; c[10] = 1;
    if (submit(0, c)) return;
    for (int i = 0; i < 40; i++) { char ch = (char)bounce[0][24 + i]; model[i] = ch >= 32 && ch < 127 ? ch : ' '; }
    int ml = 40; while (ml && model[ml - 1] == ' ') ml--; model[ml] = 0;
    memset(c, 0, sizeof c); c[0] = 0x06; c[1] = 1; *(u64 *)&c[6] = bounce_p[0]; c[10] = 0;
    if (submit(0, c)) return;
    nsectors = *(u64 *)bounce[0];
    u8 fl = bounce[0][26] & 0xF;
    u32 lbaf = *(u32 *)(bounce[0] + 128 + 4 * fl);
    secsize = 1u << ((lbaf >> 16) & 0xFF);
    if (secsize < 512 || secsize > 4096 || !nsectors) return;
    // Colas de lectura/escritura (la 1): primero la de terminados, luego la de envío
    memset(c, 0, sizeof c); c[0] = 0x05; *(u64 *)&c[6] = iocq_p; c[10] = ((QN - 1) << 16) | 1; c[11] = 1;
    if (submit(0, c)) return;
    memset(c, 0, sizeof c); c[0] = 0x01; *(u64 *)&c[6] = iosq_p; c[10] = ((QN - 1) << 16) | 1; c[11] = (1u << 16) | 1;
    if (submit(0, c)) return;
    have_disk = 1;
    writable = looks_empty_or_bega();
}

void disk_init(void) {
    pci_foreach(nvme_found);
    if (have_disk) {
        console_set_color(0x4ADE80); kprintf("[ OK ] "); console_set_color(0xE6E6E6); kprintf("Disco: NVMe %s, %u MiB, sectores de %u B%s\n", model, nsectors * secsize >> 20, (u64)secsize,
                        writable ? "" : " (tiene otros datos: solo lectura)");
    } else kprintf("[ -- ] Disco: no hay disco NVMe\n");
}

// ---- Llamada al sistema: SYS_DISK(h, op, a, b, c) ----
enum { DISK_INFO, DISK_READ, DISK_WRITE };
struct disk_info { u64 sectors; u32 secsize, present, writable, pad; char model[48]; };

long sys_disk(struct proc *p, u64 h, u64 op, u64 lba, u64 ubuf, u64 count) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_DISK) return E_BADHANDLE;
    if (op == DISK_INFO) {
        struct disk_info di; memset(&di, 0, sizeof di);
        di.present = (u32)have_disk; di.writable = (u32)writable; di.sectors = nsectors; di.secsize = secsize;
        memcpy(di.model, model, 41);
        return user_copy_out(p, ubuf, &di, sizeof di) ? 0 : E_FAULT;
    }
    if (!have_disk) return E_NOSYS;
    if (op != DISK_READ && op != DISK_WRITE) return E_NOSYS;
    if (op == DISK_WRITE && !(p->handles[h].rights & R_WRITE)) return E_DENIED;
    if (op == DISK_READ && !(p->handles[h].rights & R_READ)) return E_DENIED;
    if (op == DISK_WRITE && !writable) return E_DENIED;
    if (!count || count > 4096 || lba + count > nsectors || lba + count < lba) return E_FAULT;
    u32 per = (2 * PAGE_SIZE) / secsize;
    u8 *tmp = kmalloc(2 * PAGE_SIZE); if (!tmp) return E_QUOTA;
    long r = 0;
    for (u64 done = 0; done < count && !r; ) {
        u32 n = (u32)(count - done < per ? count - done : per);
        u64 bytes = (u64)n * secsize, off = done * secsize;
        // la memoria del programa se copia FUERA del cerrojo (puede necesitar páginas)
        if (op == DISK_WRITE && !user_copy_in(p, tmp, ubuf + off, bytes)) { r = E_FAULT; break; }
        { LOCK();
          if (op == DISK_WRITE) {
              memcpy(bounce[0], tmp, bytes < PAGE_SIZE ? bytes : PAGE_SIZE);
              if (bytes > PAGE_SIZE) memcpy(bounce[1], tmp + PAGE_SIZE, bytes - PAGE_SIZE);
              if (rw(1, lba + done, n)) r = E_FAULT;
          } else {
              if (rw(0, lba + done, n)) r = E_FAULT;
              else { memcpy(tmp, bounce[0], bytes < PAGE_SIZE ? bytes : PAGE_SIZE); if (bytes > PAGE_SIZE) memcpy(tmp + PAGE_SIZE, bounce[1], bytes - PAGE_SIZE); }
          }
          UNLOCK(); }
        if (!r && op == DISK_READ && !user_copy_out(p, ubuf + off, tmp, bytes)) r = E_FAULT;
        done += n;
    }
    kfree(tmp);
    if (r) return r;
    return (long)count;
}
