// Bega OS — driver USB xHCI: teclado, ratón y tableta USB. Creado por Arnau.
//
// xHCI es el controlador USB de cualquier ordenador moderno (USB 1, 2 y 3).
// También es lo que usan UTM en el Mac y QEMU para conectar el teclado y
// el ratón a una máquina ARM64. Cómo funciona, en corto:
//   - El sistema y el controlador hablan por ANILLOS de mensajes de 16 bytes
//     (TRB) en memoria: uno de órdenes, uno de eventos (las respuestas) y
//     uno de transferencias por cada canal (endpoint) de cada dispositivo.
//   - Un bit de "ciclo" en cada TRB dice de quién es: así no hacen falta
//     cerrojos entre la CPU y el controlador.
//   - Para avisar al controlador se escribe en un "timbre" (doorbell).
// Por cada dispositivo: reset del puerto -> Enable Slot -> Address Device ->
// leer su descriptor -> SET_CONFIGURATION -> Configure Endpoint -> y dejar
// peticiones de lectura en su endpoint de interrupción. Cada informe HID que
// llega se traduce a eventos estándar (los mismos códigos que virtio/Linux).
//
// Igual que el driver virtio, revisa el anillo de eventos 100 veces por
// segundo y duerme entre medias (las interrupciones MSI vendrán después).
// Todo lo que llega del dispositivo se trata como no fiable: longitudes y
// descriptores se comprueban antes de usarlos.
#include "bega.h"

#define RING_TRBS 256
#define MAX_HID   8
#define NBUF      4                       // lecturas en vuelo por dispositivo

struct trb { u64 param; u32 status, ctrl; };
struct ring { struct trb *t; u64 phys; u32 idx, cycle; };

static volatile u8 *cap, *op, *rt;
static volatile u32 *db;
static u32 ctx_size, max_slots, max_ports;
static u64 *dcbaa;
static struct ring cmd;
static struct trb *ev; static u64 ev_phys; static u32 ev_idx, ev_cycle;
static int found_ctrl;

enum { HID_KBD = 1, HID_MOUSE, HID_TABLET };
struct hid {
    u32 slot, dci, kind, mps;
    struct ring tr;
    u8 *buf[NBUF]; u64 bphys[NBUF];
    u8 last[8];                           // último informe del teclado (para ver qué cambió)
    u32 last_btn;
    // Puntero descrito por su "report descriptor" (ratón, touchpad, tableta)
    int parsed, rid, abs;                 // rid: id de informe (0 = sin id); abs: posición absoluta
    struct field { u16 off, size; i32 min, max; } x, y, wheel, btn[3];
};
static struct hid hids[MAX_HID];
static int nhid;

// Registro legible de lo detectado (lo muestra el Monitor): ayuda a saber
// qué ve Bega en cada máquina, incluso sin teclado.
static char devlog[512]; static u32 dlen;
static void dl(const char *t) { while (*t && dlen < sizeof devlog - 1) devlog[dlen++] = *t++; devlog[dlen] = 0; }
static void dlx(u32 v, int digits) { char b[9]; for (int i = digits - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; } b[digits] = 0; dl(b); }
static void dld(u32 v) { char b[12]; int n = 0; do b[n++] = (char)('0' + v % 10); while ((v /= 10)); while (n) { char c[2] = { b[--n], 0 }; dl(c); } }
const char *input_devices_text(void) { return devlog; }

#define OP32(o)  (*(volatile u32 *)(op + (o)))
#define OP64(o)  (*(volatile u64 *)(op + (o)))
#define RT32(o)  (*(volatile u32 *)(rt + (o)))
#define RT64(o)  (*(volatile u64 *)(rt + (o)))

static void *page(u64 *phys) {
    u64 p = pmm_alloc();
    if (!p) return NULL;
    void *v = phys_to_virt(p);
    memset(v, 0, PAGE_SIZE);
    if (phys) *phys = p;
    return v;
}
static bool ring_init(struct ring *r) {
    r->t = page(&r->phys);
    if (!r->t) return false;
    r->idx = 0; r->cycle = 1;
    return true;
}
// Añadir un TRB. El último hueco es un TRB "Link" que vuelve al principio
// e invierte el bit de ciclo.
static u64 ring_push(struct ring *r, u64 param, u32 status, u32 ctrl) {
    struct trb *t = &r->t[r->idx];
    u64 at = r->phys + r->idx * 16;
    t->param = param; t->status = status;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    t->ctrl = (ctrl & ~1u) | r->cycle;                    // el ciclo, lo último
    if (++r->idx == RING_TRBS - 1) {
        struct trb *l = &r->t[r->idx];
        l->param = r->phys; l->status = 0;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        l->ctrl = (6u << 10) | 2u | r->cycle;             // Link + Toggle Cycle
        r->idx = 0; r->cycle ^= 1;
    }
    return at;
}
static void ring_db(u32 slot, u32 target) { __atomic_thread_fence(__ATOMIC_SEQ_CST); db[slot] = target; }

// ¿Hay un evento nuevo? (su bit de ciclo coincide con el que esperamos)
static struct trb *ev_peek(void) {
    struct trb *e = &ev[ev_idx];
    if ((e->ctrl & 1) != ev_cycle) return NULL;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return e;
}
static void ev_pop(void) {
    if (++ev_idx == RING_TRBS) { ev_idx = 0; ev_cycle ^= 1; }
    RT64(0x20 + 0x18) = (ev_phys + ev_idx * 16) | 8;      // ERDP (+ limpiar "ocupado")
}

static void handle_transfer(struct trb *e);

// Esperar el evento de finalización de un TRB concreto (orden o transferencia)
static bool wait_for(u64 trb_phys, u32 type, struct trb *out) {
    u64 end = arch_time_ns() + 500000000ull;              // 0,5 s como máximo
    while (arch_time_ns() < end) {
        struct trb *e = ev_peek();
        if (!e) { arch_cpu_relax(); continue; }
        struct trb c = *e;
        ev_pop();
        u32 t = (c.ctrl >> 10) & 0x3F;
        if (t == type && c.param == trb_phys) { if (out) *out = c; return true; }
        if (t == 32) handle_transfer(&c);                 // un informe de otro dispositivo
    }
    return false;
}
static bool command(u64 param, u32 ctrl, struct trb *out) {
    u64 at = ring_push(&cmd, param, 0, ctrl);
    ring_db(0, 0);
    struct trb c;
    if (!wait_for(at, 33, &c)) return false;
    if (out) *out = c;
    return ((c.status >> 24) & 0xFF) == 1;                // 1 = éxito
}

// ---- Contextos (32 o 64 bytes cada uno, según el controlador) ----
static u32 *ctx(void *base, int i) { return (u32 *)((u8 *)base + i * ctx_size); }

// Transferencia de control por el endpoint 0: SETUP [+ DATOS] + ESTADO
static int control(struct ring *r, u32 slot, u8 type, u8 req, u16 val, u16 idx, u16 len, u64 data) {
    u64 setup = type | (u64)req << 8 | (u64)val << 16 | (u64)idx << 32 | (u64)len << 48;
    bool in = type & 0x80;
    u32 trt = len ? (in ? 3 : 2) : 0;
    ring_push(r, setup, 8, (2u << 10) | (1u << 6) | (trt << 16));
    if (len) ring_push(r, data, len, (3u << 10) | (in ? 1u << 16 : 0));
    u64 st = ring_push(r, 0, 0, (4u << 10) | (1u << 5) | ((len && in) ? 0 : 1u << 16));
    ring_db(slot, 1);
    struct trb c;
    if (!wait_for(st, 32, &c)) return -1;
    u32 code = (c.status >> 24) & 0xFF;
    return (code == 1 || code == 13) ? 0 : -1;            // éxito o paquete corto
}

static void queue_read(struct hid *h, int i) {
    ring_push(&h->tr, h->bphys[i], h->mps, (1u << 10) | (1u << 5) | (1u << 2));   // Normal + IOC + ISP
}

// Tabla de uso HID -> código de tecla estándar (Linux)
static const u8 hid2key[0x66] = {
    0,0,0,0, 30,48,46,32,18,33,34,35,23,36,37,38,50,49,24,25,16,19,31,20,22,47,17,45,21,44,
    2,3,4,5,6,7,8,9,10,11, 28,1,14,15,57,12,13,26,27,43,43,39,40,41,51,52,53,58,
    59,60,61,62,63,64,65,66,67,68,87,88, 99,70,119,110,102,104,111,107,109,106,105,108,103,
    69,98,55,74,78,96,79,80,81,75,76,77,71,72,73,82,83,86,127 };
static const u16 modkey[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };

// ---- Lector del "report descriptor" HID ----
// Cada ratón USB describe cómo son sus informes: qué bits son los botones,
// cuáles la X y la Y, si son relativos (ratón) o absolutos (tableta,
// touchpad de una máquina virtual)... Es lo que leen Linux y Windows.
static void hid_parse(struct hid *h, const u8 *d, u32 len) {
    u32 page = 0, rsize = 0, rcount = 0, rid = 0, umin = 0, umax = 0, nus = 0, us[16];
    i32 lmin = 0, lmax = 0;
    u32 bits[256] = { 0 };                                // posición actual de cada id de informe
    int found_rid = -1;
    for (u32 i = 0; i < len; ) {
        u8 b = d[i++];
        if (b == 0xFE) { if (i + 1 < len) i += 2 + d[i]; continue; }   // item largo: saltar
        u32 sz = b & 3; if (sz == 3) sz = 4;
        if (i + sz > len) break;
        u32 v = 0; for (u32 k = 0; k < sz; k++) v |= (u32)d[i + k] << (8 * k);
        i32 sv = sz == 1 ? (int8_t)v : sz == 2 ? (int16_t)v : (i32)v;
        i += sz;
        u32 type = (b >> 2) & 3, tag = b >> 4;
        if (type == 1) {                                  // global
            if (tag == 0) page = v; else if (tag == 1) lmin = sv; else if (tag == 2) lmax = sz < 4 && sv < 0 && lmin >= 0 ? (i32)v : sv;
            else if (tag == 7) rsize = v; else if (tag == 8) rid = v & 0xFF; else if (tag == 9) rcount = v;
        } else if (type == 2) {                           // local
            if (tag == 0 && nus < 16) us[nus++] = sz == 4 ? (v & 0xFFFF) | 0 : v;
            else if (tag == 1) umin = v; else if (tag == 2) umax = v;
        } else if (type == 0) {                           // main
            if (tag == 8) {                               // Input
                for (u32 k = 0; k < rcount && k < 64; k++) {
                    u32 usage = nus ? us[k < nus ? k : nus - 1] : (umin + k <= umax ? umin + k : 0);
                    struct field f = { (u16)bits[rid], (u16)rsize, lmin, lmax };
                    if (!(v & 1)) {                       // no constante: datos de verdad
                        if (page == 9 && usage >= 1 && usage <= 3 && !h->btn[usage - 1].size) { h->btn[usage - 1] = f; }
                        else if (page == 1 && usage == 0x30 && !h->x.size) { h->x = f; h->abs = !(v & 4); found_rid = (int)rid; }
                        else if (page == 1 && usage == 0x31 && !h->y.size) h->y = f;
                        else if (page == 1 && usage == 0x38 && !h->wheel.size) h->wheel = f;
                    }
                    bits[rid] += rsize;
                }
            }
            nus = 0; umin = umax = 0;                     // los locales se borran tras cada main
        }
    }
    if (h->x.size && h->y.size && found_rid >= 0) { h->parsed = 1; h->rid = found_rid; }
}
static i32 getbits(const u8 *r, u32 len, struct field *f) {
    if (!f->size || f->size > 32 || (u32)(f->off + f->size + 7) / 8 > len) return 0;
    u32 v = 0;
    for (u32 b = 0; b < f->size; b++) {
        u32 p = f->off + b;
        if (r[p / 8] & (1 << (p % 8))) v |= 1u << b;
    }
    if (f->min < 0 && f->size < 32 && (v & (1u << (f->size - 1)))) v |= ~0u << f->size;   // con signo
    return (i32)v;
}

static void report(struct hid *h, const u8 *r, u32 len) {
    if (h->kind == HID_KBD) {
        if (len < 8) return;
        u8 diff = r[0] ^ h->last[0];
        for (int b = 0; b < 8; b++) if (diff & (1 << b)) input_report(EV_KEY, modkey[b], (r[0] >> b) & 1);
        for (int i = 2; i < 8; i++) {                     // soltadas: estaban y ya no
            u8 k = h->last[i]; if (k < 4 || k >= sizeof hid2key) continue;
            bool still = false; for (int j = 2; j < 8; j++) if (r[j] == k) still = true;
            if (!still && hid2key[k]) input_report(EV_KEY, hid2key[k], 0);
        }
        for (int i = 2; i < 8; i++) {                     // pulsadas: no estaban y ahora sí
            u8 k = r[i]; if (k < 4 || k >= sizeof hid2key) continue;
            bool was = false; for (int j = 2; j < 8; j++) if (h->last[j] == k) was = true;
            if (!was && hid2key[k]) input_report(EV_KEY, hid2key[k], 1);
        }
        memcpy(h->last, r, 8);
        return;
    }
    if (h->parsed) {                                      // formato descrito por el propio dispositivo
        if (h->rid) { if (!len || r[0] != h->rid) return; r++; len--; }
        u32 btn = 0;
        for (int b = 0; b < 3; b++) if (getbits(r, len, &h->btn[b])) btn |= 1u << b;
        i32 x = getbits(r, len, &h->x), y = getbits(r, len, &h->y);
        if (h->abs) {
            i32 xr = h->x.max - h->x.min, yr = h->y.max - h->y.min;
            if (xr > 0) input_report(EV_ABS, 0, (i32)((i64)(x - h->x.min) * 32767 / xr));
            if (yr > 0) input_report(EV_ABS, 1, (i32)((i64)(y - h->y.min) * 32767 / yr));
        } else {
            if (x) input_report(EV_REL, 0, x);
            if (y) input_report(EV_REL, 1, y);
        }
        i32 w = getbits(r, len, &h->wheel);
        if (w) input_report(EV_REL, 8, w);
        u32 ch = btn ^ h->last_btn;
        if (ch & 1) input_report(EV_KEY, BTN_LEFT, btn & 1);
        if (ch & 2) input_report(EV_KEY, BTN_RIGHT, (btn >> 1) & 1);
        if (ch & 4) input_report(EV_KEY, BTN_MIDDLE, (btn >> 2) & 1);
        h->last_btn = btn;
        return;
    }
    if (len < 3) return;
    u32 btn = r[0] & 7, ch = btn ^ h->last_btn;
    if (h->kind == HID_TABLET && len >= 5) {              // tableta: posición absoluta 0..32767
        input_report(EV_ABS, 0, r[1] | r[2] << 8);
        input_report(EV_ABS, 1, r[3] | r[4] << 8);
        if (len >= 6 && r[5]) input_report(EV_REL, 8, (int8_t)r[5]);
    } else {                                              // ratón: movimiento relativo
        if (r[1]) input_report(EV_REL, 0, (int8_t)r[1]);
        if (r[2]) input_report(EV_REL, 1, (int8_t)r[2]);
        if (len >= 4 && r[3]) input_report(EV_REL, 8, (int8_t)r[3]);
    }
    if (ch & 1) input_report(EV_KEY, BTN_LEFT, btn & 1);
    if (ch & 2) input_report(EV_KEY, BTN_RIGHT, (btn >> 1) & 1);
    if (ch & 4) input_report(EV_KEY, BTN_MIDDLE, (btn >> 2) & 1);
    h->last_btn = btn;
}

static void handle_transfer(struct trb *e) {
    u32 slot = e->ctrl >> 24, dci = (e->ctrl >> 16) & 0x1F, code = (e->status >> 24) & 0xFF;
    for (int i = 0; i < nhid; i++) {
        struct hid *h = &hids[i];
        if (h->slot != slot || h->dci != dci) continue;
        if (e->param < h->tr.phys || e->param >= h->tr.phys + PAGE_SIZE) return;   // no es nuestro
        struct trb *t = &h->tr.t[(e->param - h->tr.phys) / 16];
        for (int b = 0; b < NBUF; b++) {
            if (t->param != h->bphys[b]) continue;        // ¿qué lectura ha terminado?
            if (code == 1 || code == 13) {
                u32 got = h->mps - (e->status & 0xFFFFFF);
                report(h, h->buf[b], got > h->mps ? 0 : got);
            }
            queue_read(h, b);                             // volver a pedir con el mismo buffer
            ring_db(h->slot, h->dci);
            return;
        }
        return;
    }
}

// Configurar un dispositivo recién conectado en un puerto (1..max_ports)
static void delay_ms(u32 ms) { u64 end = arch_time_ns() + ms * 1000000ull; while (arch_time_ns() < end) arch_cpu_relax(); }
static void enumerate(u32 port, u32 route, u32 speed, u32 tt_slot, u32 tt_port, int depth);

// Puerto de la raíz: reset y velocidad; después, a enumerar
static void setup_device(u32 port) {
    volatile u32 *sc = (volatile u32 *)(op + 0x400 + 0x10 * (port - 1));
    if (!(*sc & 1)) return;                               // nada conectado
    if (!(*sc & 2)) {                                     // puerto sin activar: reset
        *sc = (*sc & 0x0E00C200) | (1u << 4);
        u64 end = arch_time_ns() + 200000000ull;
        while (!(*sc & (1u << 21)) && arch_time_ns() < end) arch_cpu_relax();
        *sc = (*sc & 0x0E00C200) | (1u << 21);            // limpiar "reset terminado"
        if (!(*sc & 2)) return;
    }
    dl("USB puerto "); dld(port);
    enumerate(port, 0, (*sc >> 10) & 0xF, 0, 0, 0);
}

// Un hub USB: encender sus puertos, resetear los que tengan algo y enumerar
// cada dispositivo. El xHCI necesita saber la "ruta" (route string): el
// puerto de cada hub por el que hay que pasar, 4 bits por nivel.
static void hub_setup(struct ring *ep0, u32 slot, void *in, u64 in_phys, u8 *d, u64 dphys,
                      u32 port, u32 route, u32 speed, u32 sc0, u32 sc1, u32 sc2, int depth) {
    if (control(ep0, slot, 0x80, 6, 0x0200, 0, 9, dphys)) return;
    if (control(ep0, slot, 0x00, 9, d[5], 0, 0, 0)) return;                 // SET_CONFIGURATION
    if (speed == 4 || control(ep0, slot, 0xA0, 6, 0x2900, 0, 9, dphys)) return;   // descriptor de hub
    u32 nports = d[2], pwr = d[5] * 2u;
    if (nports > 15) nports = 15;
    dl(" hub de "); dld(nports); dl(" puertos\n");
    memset(in, 0, PAGE_SIZE);                             // decirle al xHCI que es un hub
    ctx(in, 0)[1] = 1;
    ctx(in, 1)[0] = sc0 | (1u << 26);
    ctx(in, 1)[1] = sc1 | (nports << 24);
    ctx(in, 1)[2] = sc2;
    command(in_phys, (12u << 10) | (slot << 24), NULL);
    for (u32 p = 1; p <= nports; p++) control(ep0, slot, 0x23, 3, 8, (u16)p, 0, 0);   // encender
    delay_ms(pwr < 20 ? 20 : pwr + 20);
    for (u32 p = 1; p <= nports; p++) {
        if (control(ep0, slot, 0xA3, 0, 0, (u16)p, 4, dphys) || !(d[0] & 1)) continue;   // ¿hay algo?
        control(ep0, slot, 0x23, 3, 4, (u16)p, 0, 0);                    // reset del puerto
        u64 end = arch_time_ns() + 500000000ull;
        do { delay_ms(10); if (control(ep0, slot, 0xA3, 0, 0, (u16)p, 4, dphys)) break; }
        while (!(d[2] & 0x10) && arch_time_ns() < end);                     // esperar "reset terminado"
        control(ep0, slot, 0x23, 1, 20, (u16)p, 0, 0);                    // limpiar el aviso
        delay_ms(10);
        if (!(d[0] & 2)) continue;                                           // no quedó activado
        u32 st = d[0] | d[1] << 8;
        u32 cs = (st & (1u << 9)) ? 2 : (st & (1u << 10)) ? 3 : 1;         // lento / USB2 / USB1
        u32 tts = 0, ttp = 0;
        if (cs < 3 && speed == 3) { tts = slot; ttp = p; }                   // traductor del hub USB2
        else if (cs < 3) { tts = sc2 & 0xFF; ttp = (sc2 >> 8) & 0xFF; }
        dl("  hub puerto "); dld(p);
        enumerate(port, route | (p << (4 * depth)), cs, tts, ttp, depth + 1);
    }
}

static void enumerate(u32 port, u32 route, u32 speed, u32 tt_slot, u32 tt_port, int depth) {
    dl(speed == 4 ? " (USB3)" : speed == 3 ? " (USB2)" : speed == 2 ? " (lento)" : " (USB1)");
    u32 sc0 = route | (speed << 20), sc1 = port << 16, sc2 = tt_slot | (tt_port << 8);
    struct trb c;
    if (!command(0, 9u << 10, &c)) { dl(": sin slot\n"); return; }   // Enable Slot
    u32 slot = c.ctrl >> 24;
    if (!slot || slot > max_slots) return;

    u64 out_phys, in_phys;
    void *out = page(&out_phys), *in = page(&in_phys);
    struct ring ep0;
    if (!out || !in || !ring_init(&ep0)) return;
    dcbaa[slot] = out_phys;
    u32 mps0 = speed == 4 ? 512 : speed == 3 ? 64 : 8;
    ctx(in, 0)[1] = 3;                                    // añadir: contexto de slot + EP0
    ctx(in, 1)[0] = (1u << 27) | sc0;
    ctx(in, 1)[1] = sc1;
    ctx(in, 1)[2] = sc2;
    ctx(in, 2)[1] = (3u << 1) | (4u << 3) | (mps0 << 16); // control, 3 reintentos
    ctx(in, 2)[2] = (u32)ep0.phys | 1; ctx(in, 2)[3] = (u32)(ep0.phys >> 32);
    ctx(in, 2)[4] = 8;
    if (!command(in_phys, (11u << 10) | (slot << 24), NULL)) { dl(": fallo de direccion\n"); return; }   // Address Device

    u64 dphys; u8 *d = page(&dphys);
    if (!d) return;
    if (control(&ep0, slot, 0x80, 6, 0x0100, 0, 8, dphys)) return;     // descriptor (8 bytes)
    if (d[7] && d[7] != mps0 && speed < 4) {              // tamaño real del paquete de EP0
        ctx(in, 0)[1] = 2; ctx(in, 2)[1] = (3u << 1) | (4u << 3) | ((u32)d[7] << 16);
        command(in_phys, (13u << 10) | (slot << 24), NULL);            // Evaluate Context
    }
    if (!control(&ep0, slot, 0x80, 6, 0x0100, 0, 18, dphys)) {         // descriptor completo: fabricante y modelo
        dl(" "); dlx(d[8] | d[9] << 8, 4); dl(":"); dlx(d[10] | d[11] << 8, 4);
        if (d[4] == 9) {                                  // un hub: enumerar lo que cuelga de él
            if (depth < 4) hub_setup(&ep0, slot, in, in_phys, d, dphys, port, route, speed, sc0, sc1, sc2, depth);
            else dl(" hub (demasiado profundo)\n");
            return;
        }
    }
    if (control(&ep0, slot, 0x80, 6, 0x0200, 0, 9, dphys)) { dl(": sin configuracion\n"); return; }     // configuración
    u32 total = d[2] | d[3] << 8;
    if (total > PAGE_SIZE) total = PAGE_SIZE;
    if (total < 9 || control(&ep0, slot, 0x80, 6, 0x0200, 0, (u16)total, dphys)) return;
    u8 cfg_val = d[5];

    // Buscar interfaces HID con un endpoint de interrupción de entrada
    u32 kinds[4], eps[4], mpss[4], ivs[4], ifs[4], rdl[4], n = 0, cur_kind = 0, cur_if = 0, cur_rdl = 0;
    for (u32 i = 0; i + 2 <= total && n < 4; ) {
        u32 l = d[i], t = d[i + 1];
        if (l < 2 || i + l > total) break;
        if (t == 4 && l >= 9) {                           // interfaz
            cur_if = d[i + 2]; cur_kind = 0; cur_rdl = 0;
            dl(" [if"); dld(cur_if); dl(" "); dlx(d[i + 5], 2); dl("/"); dlx(d[i + 6], 2); dl("/"); dlx(d[i + 7], 2); dl("]");
            if (d[i + 5] == 3) cur_kind = d[i + 7] == 1 ? HID_KBD : d[i + 7] == 2 ? HID_MOUSE : HID_TABLET;
        } else if (t == 0x21 && l >= 9) { cur_rdl = d[i + 7] | d[i + 8] << 8;    // descriptor HID: tamaño del report descriptor
        } else if (t == 5 && l >= 7 && cur_kind && (d[i + 2] & 0x80) && (d[i + 3] & 3) == 3) {
            kinds[n] = cur_kind; eps[n] = d[i + 2] & 0xF; mpss[n] = (d[i + 4] | d[i + 5] << 8) & 0x7FF;
            ivs[n] = d[i + 6]; ifs[n] = cur_if; rdl[n] = cur_rdl; n++; cur_kind = 0;
        }
        i += l;
    }
    if (!n) { dl(": no es teclado ni raton\n"); return; }
    if (control(&ep0, slot, 0x00, 9, cfg_val, 0, 0, 0)) { dl(": fallo SET_CONFIGURATION\n"); return; }

    for (u32 k = 0; k < n && nhid < MAX_HID; k++) {
        struct hid *h = &hids[nhid];
        memset(h, 0, sizeof *h);
        if (kinds[k] != HID_KBD && rdl[k] && rdl[k] <= PAGE_SIZE) {            // ratón/touchpad: leer su descripción
            u64 rp; u8 *rd = page(&rp);
            if (rd && !control(&ep0, slot, 0x81, 6, 0x2200, (u16)ifs[k], (u16)rdl[k], rp)) hid_parse(h, rd, rdl[k]);
        }
        if (kinds[k] == HID_KBD || (!h->parsed && kinds[k] == HID_MOUSE))
            control(&ep0, slot, 0x21, 0x0B, 0, (u16)ifs[k], 0, 0);           // protocolo "boot" (formato fijo)
        control(&ep0, slot, 0x21, 0x0A, 0, (u16)ifs[k], 0, 0);           // SET_IDLE: solo cuando cambie algo
        h->slot = slot; h->kind = kinds[k]; h->dci = eps[k] * 2 + 1;
        h->mps = mpss[k] ? (mpss[k] > 64 ? 64 : mpss[k]) : 8;
        if (!ring_init(&h->tr)) return;
        // Intervalo en unidades de 125 µs (2^iv): FS/LS dan milisegundos, HS/SS ya viene en 2^(n-1)
        u32 iv = 3, ms = ivs[k] ? ivs[k] : 1;
        if (speed >= 3) iv = ivs[k] ? ivs[k] - 1 : 0;
        else { while ((1u << (iv - 3)) < ms && iv < 10) iv++; }
        memset(in, 0, PAGE_SIZE);
        ctx(in, 0)[1] = 1u | (1u << h->dci);
        u32 entries = h->dci;
        for (int j = 0; j < nhid; j++) if (hids[j].slot == slot && hids[j].dci > entries) entries = hids[j].dci;
        ctx(in, 1)[0] = (entries << 27) | sc0;
        ctx(in, 1)[1] = sc1;
        ctx(in, 1)[2] = sc2;
        u32 *epc = ctx(in, h->dci + 1);
        epc[0] = iv << 16;
        epc[1] = (3u << 1) | (7u << 3) | (h->mps << 16);  // interrupción de entrada
        epc[2] = (u32)h->tr.phys | 1; epc[3] = (u32)(h->tr.phys >> 32);
        epc[4] = h->mps | (h->mps << 16);
        if (!command(in_phys, (12u << 10) | (slot << 24), NULL)) { dl(" fallo-EP"); continue; }   // Configure Endpoint
        u64 bp; u8 *bpage = page(&bp);
        if (!bpage) return;
        for (int b = 0; b < NBUF; b++) { h->buf[b] = bpage + b * 64; h->bphys[b] = bp + b * 64; queue_read(h, b); }
        dl(h->kind == HID_KBD ? " teclado" : h->kind == HID_MOUSE ? (h->parsed ? (h->abs ? " raton(abs)" : " raton") : " raton(boot)") : (h->parsed && h->abs ? " tableta" : " puntero"));
        nhid++;
        ring_db(slot, h->dci);
    }
    dl("\n");
}

static void poll_task(void *arg) {
    (void)arg;
    for (;;) {
        struct trb *e;
        while ((e = ev_peek())) {
            struct trb c = *e;
            ev_pop();
            if (((c.ctrl >> 10) & 0x3F) == 32) handle_transfer(&c);
        }
        task_sleep(10);
    }
}

static void found(u32 b, u32 dv, u32 fn, u16 vendor, u16 device) {
    if (found_ctrl || (pci_read32(b, dv, fn, 0x08) >> 8) != 0x0C0330) return;   // USB xHCI
    pci_write32(b, dv, fn, 0x04, pci_read32(b, dv, fn, 0x04) | 0x6);       // memoria + bus master
    u32 lo = pci_read32(b, dv, fn, 0x10);
    u64 bar = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2) bar |= (u64)pci_read32(b, dv, fn, 0x14) << 32;
    if (!bar) return;
    cap = vmm_map_phys(bar, 0x10000, VMM_WRITE | VMM_DEVICE);
    u32 caplen = cap[0], hcs1 = *(volatile u32 *)(cap + 4), hcs2 = *(volatile u32 *)(cap + 8);
    u32 hcc1 = *(volatile u32 *)(cap + 0x10);
    op = cap + caplen;
    db = (volatile u32 *)(cap + (*(volatile u32 *)(cap + 0x14) & ~3u));
    rt = cap + (*(volatile u32 *)(cap + 0x18) & ~0x1Fu);
    max_slots = hcs1 & 0xFF; if (max_slots > 16) max_slots = 16;
    max_ports = hcs1 >> 24;
    ctx_size = (hcc1 & 4) ? 64 : 32;
    dl("Controlador USB "); dlx(vendor, 4); dl(":"); dlx(device, 4); dl(", "); dld(max_ports); dl(" puertos\n");

    // Si el firmware (BIOS/UEFI) aún controla el USB, pedírselo con educación
    for (u32 x = (hcc1 >> 16) << 2; x && x < 0x10000; ) {
        volatile u32 *xc = (volatile u32 *)(cap + x);
        if ((*xc & 0xFF) == 1) {
            *xc |= 1u << 24;
            u64 end = arch_time_ns() + 500000000ull;
            while ((*xc & (1u << 16)) && arch_time_ns() < end) arch_cpu_relax();
            xc[1] &= 0x1F1Eu;                             // sin SMI del firmware
        }
        u32 next = (*xc >> 8) & 0xFF;
        x = next ? x + next * 4 : 0;
    }

    OP32(0) &= ~1u;                                       // parar
    u64 end = arch_time_ns() + 100000000ull;
    while (!(OP32(4) & 1) && arch_time_ns() < end) arch_cpu_relax();
    OP32(0) |= 2;                                         // reset del controlador
    end = arch_time_ns() + 1000000000ull;
    while ((OP32(0) & 2 || OP32(4) & (1u << 11)) && arch_time_ns() < end) arch_cpu_relax();
    if (OP32(4) & (1u << 11)) { dl("El controlador USB no arranca\n"); return; }

    OP32(0x38) = max_slots;
    u64 dp; dcbaa = page(&dp);
    if (!dcbaa) return;
    u32 nsp = ((hcs2 >> 27) & 0x1F) | (((hcs2 >> 21) & 0x1F) << 5);       // páginas de trabajo
    if (nsp) {
        u64 sp; u64 *arr = page(&sp);
        for (u32 i = 0; i < nsp && i < 512; i++) page(&arr[i]);
        dcbaa[0] = sp;
    }
    OP64(0x30) = dp;
    if (!ring_init(&cmd)) return;
    OP64(0x18) = cmd.phys | 1;
    u64 erst_phys; u64 *erst = page(&erst_phys);
    ev = page(&ev_phys);
    if (!erst || !ev) return;
    erst[0] = ev_phys; erst[1] = RING_TRBS;
    ev_idx = 0; ev_cycle = 1;
    RT32(0x20 + 0x08) = 1;                                // ERSTSZ
    RT64(0x20 + 0x18) = ev_phys;                          // ERDP
    RT64(0x20 + 0x10) = erst_phys;                        // ERSTBA (lo último)
    OP32(0) |= 1;                                         // ¡en marcha!
    end = arch_time_ns() + 100000000ull;
    while ((OP32(4) & 1) && arch_time_ns() < end) arch_cpu_relax();
    found_ctrl = 1;

    end = arch_time_ns() + 50000000ull;                   // dar tiempo a detectar conexiones
    while (arch_time_ns() < end) arch_cpu_relax();
    for (u32 p = 1; p <= max_ports; p++) setup_device(p);
}

void xhci_init(void) {
    pci_foreach(found);
    if (nhid) task_create("usb", poll_task, NULL, 1, ANY_CPU);
}
int xhci_count(void) { return nhid; }
