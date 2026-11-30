// Bega OS — biblioteca para programas de usuario. Creado por Arnau.
// Los programas NO pueden tocar el hardware ni la memoria del kernel:
// solo pueden pedir cosas al kernel con estas llamadas al sistema, y
// solo sobre los objetos de los que tienen un handle.
#ifndef BEGA_USER_H
#define BEGA_USER_H

typedef unsigned long u64;
typedef long i64;
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

enum { SYS_EXIT = 0, SYS_WRITE, SYS_SLEEP, SYS_YIELD, SYS_TIME,
       SYS_MEM_ALLOC, SYS_HANDLE_DUP, SYS_HANDLE_CLOSE,
       SYS_CHANNEL_CREATE, SYS_SEND, SYS_RECV, SYS_CALL, SYS_VMO_CREATE, SYS_VMO_MAP,
       SYS_INFO, SYS_POWER, SYS_NET, SYS_DISK, SYS_AUDIO, SYS_THREAD };
#define E_BADHANDLE (-1)
#define E_DENIED    (-2)
#define E_QUOTA     (-3)
#define E_FAULT     (-4)
#define E_CLOSED    (-6)
#define E_AGAIN     (-7)
#define R_READ  1
#define R_WRITE 2
#define R_DUP   4
#define R_ALLOC 8
#define R_XFER  16
#define R_MAP   32

// Convención de arranque: qué handles da el kernel y en qué posición
#define H_CONSOLE 0
#define H_MEMORY  1

static inline i64 sc4(i64 n, i64 a0, i64 a1, i64 a2, i64 a3) {
#if defined(__x86_64__)
    register i64 r10 __asm__("r10") = a3;
    __asm__ volatile("syscall" : "+a"(n), "+D"(a0), "+S"(a1), "+d"(a2), "+r"(r10)
                     :: "rcx", "r11", "r8", "r9", "memory");
    return n;
#else
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
    return x0;
#endif
}
static inline i64 sc(i64 n, i64 a0, i64 a1, i64 a2) { return sc4(n, a0, a1, a2, 0); }

static inline __attribute__((noreturn)) void bega_exit(i64 code) { sc(SYS_EXIT, code, 0, 0); for (;;) {} }
static inline i64 bega_write(i64 h, const char *s, u64 n) { return sc(SYS_WRITE, h, (i64)s, (i64)n); }
static inline void bega_sleep(u64 ms) { sc(SYS_SLEEP, (i64)ms, 0, 0); }
static inline u64 bega_time(void) { return (u64)sc(SYS_TIME, 0, 0, 0); }
static inline void bega_yield(void) { sc(SYS_YIELD, 0, 0, 0); }
// Otro hilo en este mismo proceso (misma memoria): empieza en entry() con la pila que le des
static inline i64 bega_thread(void (*entry)(void), void *stack_top) { return sc(SYS_THREAD, (i64)entry, (i64)stack_top, 0); }
// Cerrojo entre hilos (el que espera cede el procesador)
typedef struct { volatile int v; } bega_lock_t;
static inline int  bega_trylock(bega_lock_t *l) { return !__atomic_exchange_n(&l->v, 1, __ATOMIC_ACQUIRE); }
static inline void bega_lock(bega_lock_t *l) { int n = 0; while (!bega_trylock(l)) { if (++n > 50) { bega_yield(); n = 0; } } }
static inline void bega_unlock(bega_lock_t *l) { __atomic_store_n(&l->v, 0, __ATOMIC_RELEASE); }
static inline i64 bega_mem_alloc(i64 h, u64 size) { return sc(SYS_MEM_ALLOC, h, (i64)size, 0); }
static inline i64 bega_handle_dup(i64 h, u64 rights) { return sc(SYS_HANDLE_DUP, h, (i64)rights, 0); }

// --- comunicación ---
// Enviar: "xfer" = handles a TRANSFERIR (se mueven al otro proceso)
#define XFER1(h)     ((u64)(h) + 1)
#define XFER2(a, b)  (((u64)(a) + 1) | (((u64)(b) + 1) << 8))
static inline i64 bega_send(i64 ch, const void *buf, u64 len, u64 xfer) { return sc4(SYS_SEND, ch, (i64)buf, (i64)len, (i64)xfer); }
// Recibir: devuelve longitud | (handle recibido + 1) << 16
static inline i64 bega_recv(i64 ch, void *buf, u64 max) { return sc(SYS_RECV, ch, (i64)buf, (i64)max); }
// Igual, pero sin esperar: si no hay mensajes devuelve E_AGAIN (para animar a 60 fps)
static inline i64 bega_recv_now(i64 ch, void *buf, u64 max) { return sc4(SYS_RECV, ch, (i64)buf, (i64)max, 1); }
static inline i64 recv_len(i64 r) { return r & 0xFFFF; }
static inline i64 recv_handle(i64 r) { return ((r >> 16) & 0xFF) - 1; }   // -1 = ninguno
// Llamada: envía buf y espera respuesta en el mismo buf (256 bytes)
static inline i64 bega_call(i64 ch, void *buf, u64 len) { return sc(SYS_CALL, ch, (i64)buf, (i64)len); }
static inline i64 bega_vmo_create(i64 hmem, u64 size) { return sc(SYS_VMO_CREATE, hmem, (i64)size, 0); }
static inline void *bega_vmo_map(i64 h, int writable) { return (void *)sc(SYS_VMO_MAP, h, writable, 0); }

// --- utilidades ---
static inline u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static inline i64 print(const char *s) { return bega_write(H_CONSOLE, s, slen(s)); }
static inline char *fmt_int(char *end, i64 v) {   // escribe hacia atrás
    int neg = v < 0; u64 u = neg ? (u64)-v : (u64)v;
    *--end = 0;
    do { *--end = '0' + u % 10; u /= 10; } while (u);
    if (neg) *--end = '-';
    return end;
}
static inline const char *err_name(i64 e) {
    switch (e) {
    case E_BADHANDLE: return "E_BADHANDLE (ese handle no existe)";
    case E_DENIED:    return "E_DENIED (permiso denegado)";
    case E_QUOTA:     return "E_QUOTA (cuota superada)";
    case E_FAULT:     return "E_FAULT (puntero invalido)";
    case E_CLOSED:    return "E_CLOSED (el otro extremo ya no existe)";
    default:          return "OK";
    }
}

#ifndef BEGA_NO_START
int main(void);
__attribute__((noreturn, used)) void _start(void) { bega_exit(main()); }
#endif

// ---- Red (solo con el permiso de red; todo sin esperar: E_AGAIN = "aún no") ----
struct bega_net_status { u8 mac[6], link, have_ip; u32 ip, mask, gw, dns; char nic[32]; };
enum { NET_STATUS, NET_RESOLVE, NET_CONNECT, NET_SEND, NET_RECV, NET_STATE, NET_CLOSE, NET_RANDOM };
static inline i64 bega_net_status(i64 h, struct bega_net_status *st) { return sc4(SYS_NET, h, NET_STATUS, (i64)st, 0); }
static inline i64 bega_net_resolve(i64 h, const char *name, u64 len) { return sc4(SYS_NET, h, NET_RESOLVE, (i64)name, (i64)len); }
static inline i64 bega_net_connect(i64 h, u32 ip, u16 port) { return sc4(SYS_NET, h, NET_CONNECT, ip, port); }
static inline i64 bega_net_send(i64 h, i64 s, const void *b, u64 n) { return sc4(SYS_NET, h, NET_SEND | s << 8, (i64)b, (i64)n); }
static inline i64 bega_net_recv(i64 h, i64 s, void *b, u64 n) { return sc4(SYS_NET, h, NET_RECV | s << 8, (i64)b, (i64)n); }
static inline i64 bega_net_state(i64 h, i64 s) { return sc4(SYS_NET, h, NET_STATE | s << 8, 0, 0); }   // 0 conectando, 1 abierta, 2 cerrada, <0 error
static inline i64 bega_net_random(i64 h, void *b, u64 n) { return sc4(SYS_NET, h, NET_RANDOM, (i64)b, (i64)n); }
// ---- Disco (handle DISK) ----
enum { DISK_INFO, DISK_READ, DISK_WRITE };
struct bega_disk_info { u64 sectors; u32 secsize, present, writable, pad; char model[48]; };
static inline i64 bega_disk_info(i64 h, struct bega_disk_info *di) { return sc4(SYS_DISK, h | (DISK_INFO << 16), 0, (i64)di, 0); }
static inline i64 bega_disk_read(i64 h, u64 lba, void *buf, u64 n) { return sc4(SYS_DISK, h | (DISK_READ << 16), (i64)lba, (i64)buf, (i64)n); }
static inline i64 bega_disk_write(i64 h, u64 lba, const void *buf, u64 n) { return sc4(SYS_DISK, h | (DISK_WRITE << 16), (i64)lba, (i64)buf, (i64)n); }
// Sonido (HD Audio): anillo de muestras de 16 bits en estéreo
enum { AU_INFO, AU_START, AU_WRITE, AU_STOP, AU_VOLUME };
struct bega_audio_info { u32 present, rate, ring, freebytes, running, volume; char name[40]; };
static inline i64 bega_audio_info(i64 h, struct bega_audio_info *ai) { return sc4(SYS_AUDIO, h | (AU_INFO << 16), (i64)ai, 0, 0); }
static inline i64 bega_audio_start(i64 h, u32 rate) { return sc4(SYS_AUDIO, h | (AU_START << 16), rate, 0, 0); }
static inline i64 bega_audio_write(i64 h, const void *pcm, u64 bytes) { return sc4(SYS_AUDIO, h | (AU_WRITE << 16), (i64)pcm, (i64)bytes, 0); }
static inline i64 bega_audio_stop(i64 h) { return sc4(SYS_AUDIO, h | (AU_STOP << 16), 0, 0, 0); }
static inline i64 bega_audio_volume(i64 h, u32 v) { return sc4(SYS_AUDIO, h | (AU_VOLUME << 16), v, 0, 0); }
static inline i64 bega_net_close(i64 h, i64 s) { return sc4(SYS_NET, h, NET_CLOSE | s << 8, 0, 0); }

#endif
