// Bega OS — sonido: controlador Intel High Definition Audio (HDA) propio. Creado por Arnau.
//
// HDA es el sonido de casi todos los PC y el que emulan VMware y QEMU. Dos partes:
//   · el controlador (en PCI): colas CORB/RIRB para hablar con el "códec", y flujos DMA
//     que leen las muestras de la memoria mediante una lista de trozos (BDL);
//   · el códec: un grafo de "widgets" (convertidores DAC, mezcladores, selectores y
//     clavijas). Bega busca una clavija de salida (altavoz, auriculares o línea), sigue sus
//     conexiones hasta un DAC, quita los silencios y sube los amplificadores del camino.
// El sonido sale de un anillo de 64 KiB que la interfaz va rellenando; la tarjeta lo
// recorre en bucle. Detrás de lo escrito se deja silencio: si la interfaz se retrasa,
// se oye un hueco en vez de un eco.
#include "bega.h"

static spinlock_t alock;
#define LOCK()   u64 _f = arch_irq_save(); spin_lock(&alock)
#define UNLOCK() spin_unlock(&alock); arch_irq_restore(_f)

static volatile u8 *hda;
#define R8(o)  (*(volatile u8 *)(hda + (o)))
#define R16(o) (*(volatile u16 *)(hda + (o)))
#define R32(o) (*(volatile u32 *)(hda + (o)))
static u32 *corb; static u64 *rirb; static u64 corb_p, rirb_p;
static u16 corb_wp, rirb_rp;
static int have_audio, cad = -1;
static int dac = -1, pin = -1, path[8], npath;
static u32 sd;                                   // registros del flujo de salida
#define NBUF 16
#define RING (NBUF * PAGE_SIZE)
static u64 buf_p[NBUF]; static u8 *buf_v[NBUF];
static u64 bdl_p; static u32 *bdl;
static u32 wpos, running, rate = 48000, volume = 80;
static char codec_name[40];

static void wait_us(u64 us) { u64 e = arch_time_ns() + us * 1000; while (arch_time_ns() < e) arch_cpu_relax(); }
static u32 cmd(u32 nid, u32 verb, u32 payload) {         // una orden al códec y su respuesta
    u32 v = verb > 0xF ? ((u32)cad << 28) | (nid << 20) | (verb << 8) | (payload & 0xFF)
                       : ((u32)cad << 28) | (nid << 20) | (verb << 16) | (payload & 0xFFFF);
    corb_wp = (u16)((corb_wp + 1) & 255);
    corb[corb_wp] = v;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    R16(0x48) = corb_wp;
    u64 end = arch_time_ns() + 200000000ull;
    while ((R16(0x58) & 0xFF) == rirb_rp) { if (arch_time_ns() > end) return 0xFFFFFFFF; arch_cpu_relax(); }
    rirb_rp = (u16)((rirb_rp + 1) & 255);
    u32 r = (u32)rirb[rirb_rp];
    R8(0x5D) = 0x5;                                          // borrar el aviso de respuesta (si no, algunas tarjetas se paran)
    return r;
}
#define PARAM(n, p) cmd(n, 0xF00, p)
static int wtype(u32 n) { u32 c = PARAM(n, 0x09); return c == 0xFFFFFFFF ? 15 : (int)((c >> 20) & 0xF); }
static int conns(u32 n, int *out, int max) {              // lista de conexiones de un widget
    u32 len = PARAM(n, 0x0E); if (len == 0xFFFFFFFF) return 0;
    int lng = (len >> 7) & 1, cnt = (int)(len & 0x7F), k = 0;
    for (int i = 0; i < cnt && k < max; i += lng ? 2 : 4) {
        u32 r = cmd(n, 0xF02, (u32)i);
        for (int j = 0; j < (lng ? 2 : 4) && i + j < cnt && k < max; j++) out[k++] = (int)(lng ? (r >> (16 * j)) & 0xFFFF : (r >> (8 * j)) & 0xFF);
    }
    return k;
}
static int find_dac(int n, int depth) {                    // ¿se llega a un DAC desde n?
    if (depth > 4 || n <= 0 || n > 255) return -1;
    int t = wtype((u32)n);
    if (t == 0) { path[npath++] = n; return n; }
    int c[16]; int k = conns((u32)n, c, 16);
    for (int i = 0; i < k; i++) {
        int save = npath; path[npath++] = n;
        int d = find_dac(c[i], depth + 1);
        if (d >= 0) { if (t == 3 || (t == 4 && k > 1)) cmd((u32)n, 0x701, (u32)i); return d; }   // selector: esta entrada
        npath = save;
    }
    return -1;
}
static void set_amps(int n, int vol) {                     // sin silencio y con ganancia
    u32 wc = PARAM((u32)n, 0x09);
    u32 ocap = PARAM((u32)n, 0x12), icap = PARAM((u32)n, 0x0D);
    if (!ocap) ocap = PARAM(1, 0x12);
    u32 steps = (ocap >> 8) & 0x7F, off = ocap & 0x7F;
    u32 g = steps ? (u32)((steps * (u32)vol) / 100) : off; if (vol <= 0) g = 0;
    u32 mute = vol <= 0 ? 0x80 : 0;
    if (wc & 4) cmd((u32)n, 0x3, 0xB000 | mute | g);       // salida, izquierda y derecha (solo si tiene ese amplificador)
    u32 isteps = (icap >> 8) & 0x7F, ioff = icap & 0x7F;
    if (wc & 2) for (int i = 0; i < 4; i++) cmd((u32)n, 0x3, 0x7000 | (u32)(i << 8) | (isteps ? ioff : 0) | mute);   // entradas del mezclador
}
static int setup_codec(void) {
    PARAM(0, 0x00);                                          // la primera orden tras el reinicio a veces se pierde
    u32 sub = PARAM(0, 0x04); int start = (int)((sub >> 16) & 0xFF), cnt = (int)(sub & 0xFF);
    u32 vid = PARAM(0, 0x00);
    { const char *hx = "0123456789ABCDEF"; char *o = codec_name; const char *p = "codec "; while (*p) *o++ = *p++;
      for (int i = 7; i >= 0; i--) *o++ = hx[(vid >> (i * 4)) & 0xF]; *o = 0; }
    for (int f = start; f < start + cnt; f++) {
        if ((PARAM((u32)f, 0x05) & 0xFF) != 1) continue;   // grupo de audio
        cmd((u32)f, 0x705, 0);                              // encendido (D0)
        wait_us(10000);
        u32 ws = PARAM((u32)f, 0x04); int w0 = (int)((ws >> 16) & 0xFF), wn = (int)(ws & 0xFF);
        // preferencias: auriculares, altavoz, línea
        static const int pref[] = { 2, 1, 0 };
        for (int pi = 0; pi < 3 && dac < 0; pi++)
            for (int n = w0; n < w0 + wn && dac < 0; n++) {
                if (wtype((u32)n) != 4) continue;
                u32 pc = PARAM((u32)n, 0x0C); if (!(pc & (1 << 4))) continue;    // ¿puede sacar sonido?
                u32 cfg = cmd((u32)n, 0xF1C, 0);
                if ((cfg >> 30) == 1) continue;                                   // sin conectar
                if ((int)((cfg >> 20) & 0xF) != pref[pi] && !(pi == 2 && ((cfg >> 20) & 0xF) <= 2)) continue;
                npath = 0;
                int d = find_dac(n, 0);
                if (d >= 0) { dac = d; pin = n; }
            }
        if (dac < 0)                                        // última opción: cualquier DAC
            for (int n = w0; n < w0 + wn; n++) if (wtype((u32)n) == 0) { dac = n; break; }
        if (dac < 0) return 0;
        for (int n = w0; n < w0 + wn; n++) cmd((u32)n, 0x705, 0);
        for (int i = 0; i < npath; i++) set_amps(path[i], (int)volume);
        set_amps(dac, (int)volume);
        if (pin >= 0) {
            u32 cfg = cmd((u32)pin, 0xF1C, 0);
            cmd((u32)pin, 0x707, 0x40 | (((cfg >> 20) & 0xF) == 2 ? 0x80 : 0));   // salida activada (+ auriculares)
            if (PARAM((u32)pin, 0x0C) & (1 << 16)) cmd((u32)pin, 0x70C, 2);      // EAPD (amplificador externo)
        }
        return 1;
    }
    return 0;
}
static u16 fmt_of(u32 r) { return r == 44100 ? 0x4011 : 0x0011; }       // 16 bits, estéreo
static void stream_stop(void) {
    if (!sd) return;
    R8(sd) &= (u8)~2; wait_us(100);
    running = 0;
}
static void stream_start(void) {
    // reiniciar el flujo
    R8(sd) |= 1; u64 e = arch_time_ns() + 10000000; while (!(R8(sd) & 1) && arch_time_ns() < e) arch_cpu_relax();
    R8(sd) &= (u8)~1; e = arch_time_ns() + 10000000; while ((R8(sd) & 1) && arch_time_ns() < e) arch_cpu_relax();
    for (int i = 0; i < NBUF; i++) { bdl[i * 4] = (u32)buf_p[i]; bdl[i * 4 + 1] = (u32)(buf_p[i] >> 32); bdl[i * 4 + 2] = PAGE_SIZE; bdl[i * 4 + 3] = 0; }
    R32(sd + 0x18) = (u32)bdl_p; R32(sd + 0x1C) = (u32)(bdl_p >> 32);
    R32(sd + 0x08) = RING; R16(sd + 0x0C) = NBUF - 1;
    R16(sd + 0x12) = fmt_of(rate);
    R8(sd + 2) = (u8)(1 << 4);                                   // número de flujo 1
    cmd((u32)dac, 0x706, 0x10);                                  // el DAC escucha el flujo 1, canal 0
    cmd((u32)dac, 0x2, fmt_of(rate));
    R8(sd) |= 2;                                                 // en marcha
    running = 1;
}
static void hda_found(u32 b, u32 d, u32 f, u16 vendor, u16 device) {
    (void)vendor; (void)device;
    if (have_audio) return;
    if ((pci_read32(b, d, f, 0x08) >> 16) != 0x0403) return;      // multimedia / audio HD
    pci_write32(b, d, f, 0x04, pci_read32(b, d, f, 0x04) | 0x6);
    u32 lo = pci_read32(b, d, f, 0x10);
    u64 bar = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2) bar |= (u64)pci_read32(b, d, f, 0x14) << 32;
    if (!bar) return;
    hda = vmm_map_phys(bar, 0x4000, VMM_WRITE | VMM_DEVICE);
    // reiniciar el controlador
    R32(0x08) &= ~1u; u64 e = arch_time_ns() + 100000000; while ((R32(0x08) & 1) && arch_time_ns() < e) arch_cpu_relax();
    wait_us(1000);
    R32(0x08) |= 1; e = arch_time_ns() + 100000000; while (!(R32(0x08) & 1) && arch_time_ns() < e) arch_cpu_relax();
    if (!(R32(0x08) & 1)) return;
    wait_us(2000);
    u16 st = R16(0x0E);
    for (int i = 0; i < 15; i++) if (st & (1 << i)) { cad = i; break; }
    if (cad < 0) return;
    // colas CORB / RIRB
    corb_p = pmm_alloc(); rirb_p = pmm_alloc(); bdl_p = pmm_alloc();
    if (!corb_p || !rirb_p || !bdl_p) return;
    corb = phys_to_virt(corb_p); rirb = phys_to_virt(rirb_p); bdl = phys_to_virt(bdl_p);
    memset(corb, 0, PAGE_SIZE); memset(rirb, 0, PAGE_SIZE); memset(bdl, 0, PAGE_SIZE);
    R8(0x4C) = 0; R8(0x5C) = 0; wait_us(100);
    R32(0x40) = (u32)corb_p; R32(0x44) = (u32)(corb_p >> 32);
    R32(0x50) = (u32)rirb_p; R32(0x54) = (u32)(rirb_p >> 32);
    R8(0x4E) = (R8(0x4E) & ~3) | 2; R8(0x5E) = (R8(0x5E) & ~3) | 2;    // 256 entradas
    R16(0x4A) = 0x8000; e = arch_time_ns() + 10000000; while (!(R16(0x4A) & 0x8000) && arch_time_ns() < e) arch_cpu_relax();
    R16(0x4A) = 0; e = arch_time_ns() + 10000000; while ((R16(0x4A) & 0x8000) && arch_time_ns() < e) arch_cpu_relax();
    R16(0x48) = 0; corb_wp = 0;
    R16(0x58) = 0x8000; rirb_rp = 0; R16(0x5A) = 0xFF; R8(0x5D) = 0x5;
    R8(0x4C) = 2; R8(0x5C) = 2;                                   // en marcha
    wait_us(1000);
    if (!setup_codec()) { kprintf("[ -- ] Sonido: el códec no tiene una salida que Bega entienda\n"); return; }
    // flujo de salida: después de los de entrada
    u16 gcap = R16(0x00); u32 iss = (gcap >> 8) & 0xF, oss = (gcap >> 12) & 0xF;
    if (!oss) return;
    sd = 0x80 + iss * 0x20;
    for (int i = 0; i < NBUF; i++) { buf_p[i] = pmm_alloc(); if (!buf_p[i]) return; buf_v[i] = phys_to_virt(buf_p[i]); memset(buf_v[i], 0, PAGE_SIZE); }
    have_audio = 1;
}
void audio_init(void) {
    pci_foreach(hda_found);
    if (have_audio) { console_set_color(0x4ADE80); kprintf("[ OK ] "); console_set_color(0xE6E6E6); kprintf("Sonido: HD Audio (%s), salida %u -> DAC %u\n", codec_name, (u64)pin, (u64)dac); }
    else kprintf("[ -- ] Sonido: no hay tarjeta HD Audio\n");
}

// ---- Llamada al sistema: SYS_AUDIO(h, op, a, b) ----
enum { AU_INFO, AU_START, AU_WRITE, AU_STOP, AU_VOLUME };
struct audio_info { u32 present, rate, ring, freebytes, running, volume; char name[40]; };
static u32 play_pos(void) { u32 p = R32(sd + 0x04); return p % RING; }
static u32 lastp; static int queued;               // bytes escritos que la tarjeta aún no ha leído
static void track(void) {
    u32 p = play_pos(); queued -= (int)((p - lastp + RING) % RING); lastp = p;
    if (queued < 0) {                                  // nos hemos retrasado: silencio y escribir por delante
        for (int i = 0; i < NBUF; i++) memset(buf_v[i], 0, PAGE_SIZE);
        wpos = (p + 2048) % RING; queued = 0;
    }
}
static u32 free_space(void) { track(); int f = RING - 4096 - queued; return f < 0 ? 0 : (u32)f; }
static void ring_put(u32 at, const u8 *src, u32 n) {
    while (n) { u32 pg = at / PAGE_SIZE, o = at % PAGE_SIZE, k = PAGE_SIZE - o; if (k > n) k = n;
        if (src) memcpy(buf_v[pg] + o, src, k); else memset(buf_v[pg] + o, 0, k);
        at = (at + k) % RING; n -= k; if (src) src += k; }
}
long sys_audio(struct proc *p, u64 h, u64 op, u64 a, u64 b) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_AUDIO) return E_BADHANDLE;
    if (op == AU_INFO) {
        struct audio_info ai; memset(&ai, 0, sizeof ai);
        ai.present = (u32)have_audio; ai.rate = rate; ai.ring = RING; ai.running = running; ai.volume = volume;
        if (have_audio) { LOCK(); ai.freebytes = running ? free_space() : RING - 8; UNLOCK(); }
        memcpy(ai.name, codec_name, 40);
        return user_copy_out(p, a, &ai, sizeof ai) ? 0 : E_FAULT;
    }
    if (!have_audio) return E_NOSYS;
    if (!(p->handles[h].rights & R_WRITE)) return E_DENIED;
    if (op == AU_START) {
        LOCK();
        stream_stop();
        rate = a == 44100 ? 44100 : 48000;
        for (int i = 0; i < NBUF; i++) memset(buf_v[i], 0, PAGE_SIZE);
        wpos = 4096; queued = 4096; lastp = 0;              // un poco de silencio delante
        stream_start();
        UNLOCK();
        return 0;
    }
    if (op == AU_STOP) { LOCK(); stream_stop(); UNLOCK(); return 0; }
    if (op == AU_VOLUME) {
        volume = (u32)(a > 100 ? 100 : a);
        LOCK();
        for (int i = 0; i < npath; i++) set_amps(path[i], (int)volume);
        set_amps(dac, (int)volume);
        UNLOCK();
        return 0;
    }
    if (op == AU_WRITE) {
        if (!running) return E_NOSYS;
        if (b > RING) b = RING;
        u8 *tmp = kmalloc(RING); if (!tmp) return E_QUOTA;
        if (!user_copy_in(p, tmp, a, b)) { kfree(tmp); return E_FAULT; }
        long r;
        { LOCK();
          u32 fr = free_space(), n = (u32)b & ~3u; if (n > fr) n = fr & ~3u;
          ring_put(wpos, tmp, n);
          wpos = (wpos + n) % RING; queued += (int)n;
          ring_put(wpos, 0, 4096);                                 // silencio detrás (por si nos retrasamos)
          r = (long)n;
          UNLOCK(); }
        kfree(tmp);
        return r;
    }
    return E_NOSYS;
}
