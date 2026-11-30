// =============================================================
//  Bega OS — creado por Arnau
// =============================================================
#ifndef BEGA_H
#define BEGA_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t  i32;
typedef int64_t  i64;

#define BEGA_VERSION "2.0.7"
#define BEGA_AUTHOR  "Arnau"

#define MAX_CPUS     64
#define CACHE_LINE   64
#define PRIO_MAX     32               // 0 = máxima prioridad, 31 = mínima
#define HEAP_CLASSES 8

#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

// ================= Spinlocks (cerrojos entre núcleos) =================
// "Ticket lock": como la máquina de números de la carnicería. Cada núcleo
// coge un número y espera a que salga el suyo. Es JUSTO: nadie espera
// eternamente, a diferencia de un cerrojo simple donde gana el más rápido.
typedef struct { volatile u32 next, owner; } spinlock_t;
void arch_cpu_relax(void);            // "estoy esperando": pause / yield

static inline void spin_lock(spinlock_t *l) {
    u32 me = __atomic_fetch_add(&l->next, 1, __ATOMIC_RELAXED);
    while (__atomic_load_n(&l->owner, __ATOMIC_ACQUIRE) != me) arch_cpu_relax();
}
static inline void spin_unlock(spinlock_t *l) {
    __atomic_store_n(&l->owner, l->owner + 1, __ATOMIC_RELEASE);
}
static inline bool spin_trylock(spinlock_t *l) {
    u32 o = __atomic_load_n(&l->owner, __ATOMIC_RELAXED);
    u32 e = o;
    return __atomic_compare_exchange_n(&l->next, &e, o + 1, false,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

// ================= Datos por núcleo =================
// Cada núcleo tiene su estructura, alineada a una línea de caché (64 B)
// para que dos núcleos nunca peleen por la misma línea ("false sharing").
struct task;
struct free_obj;
struct cpu {
    // ¡No mover estos 5! El ensamblador usa sus posiciones (0, 8, 16, 24, 32).
    struct cpu  *self;                // la arquitectura lee esto en 1 instrucción
    u64          boot_sp;             // pila con la que arranca el núcleo
    u64          emergency_sp;        // pila para desbordamientos/doble fallo
    u64          kstack_top;          // pila de kernel de la tarea actual (syscalls)
    u64          user_sp_scratch;     // hueco para guardar la pila de usuario (x86)
    u64          cur_root;            // espacio de direcciones cargado ahora
    u32          id;                  // 0..n-1
    u32          hw_id;               // id de APIC (x86) / MPIDR (ARM)
    struct task *current, *idle, *zombie, *requeue;
    struct task *switched_from, *pending_wake, *handoff;
    // cola de tareas listas
    spinlock_t   rq_lock;
    struct task *head[PRIO_MAX], *tail[PRIO_MAX];
    u32          ready_mask;          // bit i = la cola i no está vacía
    u32          nr_ready;
    struct task *sleepers;            // ordenadas por hora de despertar
    u64          slice_end;
    u64          timer_deadline;      // cuándo saltará el reloj (0 = parado)
    volatile bool need_resched;
    volatile bool idle_now;
    volatile u64 tlb_request;         // petición de vaciar TLB (x86)
    // estadísticas
    u64          switches, timer_irqs, steals, handoffs;
    u64          idle_ns;             // tiempo dormido (para calcular el % de uso)
    volatile u64 idle_since;          // !=0 mientras duerme: un núcleo sin tick puede dormir minutos
    // caché de memoria propia: kmalloc sin cerrojos
    struct free_obj *free_list[HEAP_CLASSES];
} __attribute__((aligned(CACHE_LINE)));

extern struct cpu cpus[MAX_CPUS];
extern u32 cpu_count;

static inline struct cpu *this_cpu(void) {
    struct cpu *c;
#if defined(__x86_64__)
    __asm__ volatile("mov %%gs:0, %0" : "=r"(c));       // GS apunta a struct cpu
#elif defined(__aarch64__)
    __asm__ volatile("mrs %0, tpidr_el1" : "=r"(c));
#endif
    return c;
}

// ================= Interfaz que cada arquitectura implementa =================
const char *arch_name(void);
void arch_init(void);                 // CPU arranque: tablas, protecciones
void arch_cpu_init(struct cpu *c);    // por núcleo: per-CPU, tablas, protecciones
bool arch_timer_init(void);           // controlador de interrupciones + reloj (BSP)
void arch_timer_cpu_init(void);       // reloj de un núcleo secundario
void arch_timer_oneshot(u64 ns);      // interrumpir a ESTE núcleo en ns (0 = nunca)
u64  arch_time_ns(void);              // reloj monótono en nanosegundos
void arch_send_resched(struct cpu *c);// despertar a otro núcleo (IPI)
void arch_send_halt_all(void);        // parar los demás núcleos (pánico)
void arch_breakpoint(void);
void arch_serial_putc(char c);
u64  arch_cycles(void);
u64  arch_random(void);               // entropía hardware si existe
u64  arch_irq_save(void);
void arch_irq_restore(u64 flags);
void arch_irq_enable(void);
void arch_wait(void);
void arch_switch(u64 *save_sp, u64 new_sp);
u64  arch_stack_init(u64 top, void (*entry)(void));
void arch_start_ap(void *mp_info, struct cpu *c);   // arrancar otro núcleo
const char *arch_security_report(void);
__attribute__((noreturn)) void arch_halt(void);

// ---- Paginación ----
#define VMM_WRITE  (1u << 0)
#define VMM_EXEC   (1u << 1)
#define VMM_DEVICE (1u << 2)
#define VMM_USER   (1u << 3)          // accesible desde modo usuario
#define VMM_SHARED (1u << 4)          // página que NO es del proceso (VMO): no liberarla
#define VMM_WC     (1u << 5)          // "write-combining": vídeo rápido (escrituras en ráfaga)
u64  arch_page_root(void);            // raíz del kernel
u64  arch_pte_table(u64 phys, bool user);
u64  arch_pte_leaf(u64 phys, u32 flags);
bool arch_pte_valid(u64 pte);
bool arch_pte_is_block(u64 pte, int level);
bool arch_pte_is_shared(u64 pte);
u64  arch_pte_addr(u64 pte);
void arch_tlb_flush(u64 virt);        // en TODOS los núcleos
const char *arch_paging_check(void);
void arch_switch_space(u64 root, u16 asid);   // cargar el espacio de un proceso (0 = ninguno)
void arch_flush_asid(u16 asid);               // olvidar las traducciones de un proceso
void arch_set_kstack(u64 top);                // pila de kernel para entrar desde usuario
__attribute__((noreturn)) void arch_enter_user(u64 entry, u64 user_sp, u64 kstack_top);
void arch_user_access(bool allow);            // abrir/cerrar SMAP/PAN para copiar
void arch_init_syscalls(void);

// ================= Memoria =================
#define PAGE_SIZE 4096ull
extern u64 hhdm_offset;
static inline void *phys_to_virt(u64 p) { return (void *)(p + hhdm_offset); }

struct limine_memmap_response;
void pmm_init(struct limine_memmap_response *mm);
u64  pmm_alloc(void);
void pmm_free(u64 phys);
u64  pmm_free_pages(void);
u64  pmm_total_pages(void);

void  vmm_init_kernel_half(void);     // tablas compartidas por todos los procesos
u64   vmm_new_space(void);            // tabla raíz nueva para un proceso
void  vmm_free_space(u64 root);       // liberar todo lo de usuario de un espacio
bool  vmm_map_in(u64 root, u64 virt, u64 phys, u32 flags);
u64   vmm_translate_in(u64 root, u64 virt, bool need_user, bool need_write);
bool  vmm_map(u64 virt, u64 phys, u32 flags);
u64   vmm_unmap(u64 virt);
u64   vmm_translate(u64 virt);
void *vmm_map_phys(u64 phys, u64 len, u32 flags);

// Pilas del kernel: 16 KiB con una página de guarda SIN mapear debajo.
// Si una pila se desborda, la CPU da fallo al instante en vez de
// machacar en silencio la memoria de al lado.
#define KSTACK_SIZE  16384ull
#define KSTACK_SLOT  32768ull         // la pila ocupa la mitad alta del hueco
#define KSTACK_BASE  0xfffffc0000000000ull
u64  kstack_alloc(void);              // devuelve la cima
void kstack_free(u64 top);
bool kstack_is_guard(u64 addr);

void  heap_init(void);
void *kmalloc(size_t size);
void  kfree(void *p);

// ================= Procesos, objetos y permisos =================
// En Bega todo es un OBJETO, y un programa solo puede usar los objetos
// para los que tiene un HANDLE (asa): un número en su tabla privada que
// guarda a qué objeto apunta y con qué PERMISOS. Los permisos solo se
// pueden recortar (atenuar), nunca ampliar.
#define USER_TOP     0x0000800000000000ull   // fin de la mitad baja
#define MAX_HANDLES  16
enum obj_type { OBJ_CONSOLE = 1, OBJ_MEMORY = 2, OBJ_CHANNEL = 3, OBJ_VMO = 4,
                OBJ_SYSINFO = 5, OBJ_POWER = 6, OBJ_NET = 7, OBJ_DISK = 8, OBJ_AUDIO = 9 };
#define R_READ  (1u << 0)
#define R_WRITE (1u << 1)
#define R_DUP   (1u << 2)             // puede crear copias (con menos permisos)
#define R_ALLOC (1u << 3)             // puede pedir memoria de este objeto
#define R_XFER  (1u << 4)             // se puede enviar a otro proceso en un mensaje
#define R_MAP   (1u << 5)             // se puede mapear en memoria (VMO)
struct object { u32 type; volatile u32 refs; u64 quota, used; };
struct handle { struct object *obj; u32 rights; };
struct proc {
    u32 pid; u16 asid; const char *name;
    u64 root;                         // tabla de páginas propia
    u64 entry;                        // dónde empieza el programa
    u64 heap_off;                     // memoria ya dada con mem_alloc
    u64 map_off;                      // zona para mapear VMOs
    struct object *maps[8];           // VMOs mapeados: el mapeo los mantiene vivos
    u32 nmaps;
    struct handle handles[MAX_HANDLES];
    u32 color;
    volatile u32 nthreads;            // hilos vivos del proceso (comparten todo)
    volatile u32 dying;               // un hilo ha muerto por un fallo: mueren todos
    spinlock_t mlock;                 // mem_alloc / vmo_map desde varios hilos a la vez
};
void proc_release(struct proc *p);    // un hilo menos; el último libera el proceso
struct proc *proc_spawn(const char *name, const u8 *elf, u64 elf_len,
                        struct handle *give, u32 ngive, u32 color);
__attribute__((noreturn)) void proc_kill(const char *why, u64 addr);
void proc_destroy(struct proc *p);
struct object *obj_new(u32 type);
void obj_put(struct object *o);
extern struct object console_object;

// Llamadas al sistema de Bega (propias: nada de POSIX)
enum {
    SYS_EXIT = 0, SYS_WRITE, SYS_SLEEP, SYS_YIELD, SYS_TIME,
    SYS_MEM_ALLOC, SYS_HANDLE_DUP, SYS_HANDLE_CLOSE,
    SYS_CHANNEL_CREATE, SYS_SEND, SYS_RECV, SYS_CALL, SYS_VMO_CREATE, SYS_VMO_MAP,
    SYS_INFO, SYS_POWER, SYS_NET, SYS_DISK, SYS_AUDIO, SYS_THREAD,
    SYS_COUNT
};
#define E_BADHANDLE (-1)
#define E_DENIED    (-2)
#define E_QUOTA     (-3)
#define E_FAULT     (-4)
#define E_NOSYS     (-5)
#define E_CLOSED    (-6)              // el otro extremo del canal ya no existe
#define E_AGAIN     (-7)              // recibir sin esperar: no hay mensajes
long sys_channel_create(struct proc *p);
long sys_send(struct proc *p, u64 h, u64 buf, u64 len, u64 xfer);
long sys_recv(struct proc *p, u64 h, u64 buf, u64 maxlen, u64 flags);
long sys_call(struct proc *p, u64 h, u64 buf, u64 len);
long sys_vmo_create(struct proc *p, u64 hmem, u64 size);
long sys_vmo_map(struct proc *p, u64 h, u64 writable);
bool user_copy_in(struct proc *p, void *dst, u64 usrc, u64 len);
bool user_copy_out(struct proc *p, u64 udst, const void *src, u64 len);
int  handle_install(struct proc *p, struct object *o, u32 rights);
void channel_release(struct object *o);
void vmo_release(struct object *o);
struct object *channel_pair(struct object **other);
struct object *vmo_from_phys(u64 phys, u64 size);   // p.ej. el framebuffer
long channel_kernel_send_h(struct object *ep, const void *data, u32 len, struct handle *hs, u32 nh);
long channel_kernel_recv(struct object *ep, void *buf, u32 max);

// Información del sistema (la que ve el Monitor, "Acerca de"...)
struct bega_info {
    char version[16], arch[24], user[32];
    u32  ncpu, nproc;
    u64  uptime_ns, boot_ns, mem_total, mem_free, switches, irqs;
    u64  idle_ns[16];
    u32  fb_w, fb_h, fb_pitch, pad;
    u64  epoch;                       // hora real al arrancar (segundos desde 1970, UTC)
    i32  tz_min;                      // zona horaria (minutos)
    char devices[512];                // dispositivos de entrada detectados (texto, una línea por dispositivo)
};
const char *input_devices_text(void);
long sys_info(struct proc *p, u64 h, u64 buf);
long sys_power(struct proc *p, u64 h, u64 mode);
void net_init(void);
long sys_net(struct proc *p, u64 h, u64 opsock, u64 a, u64 b);
void disk_init(void);
long sys_disk(struct proc *p, u64 h, u64 op, u64 lba, u64 ubuf, u64 count);
long sys_audio(struct proc *p, u64 h, u64 op, u64 a, u64 b);
void audio_init(void);
const char *net_nic_name(void);
struct object *session_keyring(void);
void session_mark_ui_start(void);
extern volatile u32 live_procs;
extern u32 display_w, display_h, display_pitch;
void arch_power(bool reboot);
long syscall_dispatch(u64 num, u64 a0, u64 a1, u64 a2, u64 a3);

// ================= Tareas =================
typedef void (*task_fn)(void *arg);
#define ANY_CPU (-1)
struct task *task_create(const char *name, task_fn fn, void *arg, u32 prio, int cpu);
struct proc *task_proc(void);         // proceso de la tarea actual (o NULL)
struct task *task_current(void);
void task_block_prepare(void);        // marcar bloqueada (con el cerrojo del objeto cogido)
void task_block_commit(void);         // ceder la CPU hasta que la despierten
void task_wake(struct task *t);
void task_block_and_handoff(struct task *t);  // bloquearse y saltar directo a t
struct waitq { struct task *head, *tail; };
void waitq_push(struct waitq *q, struct task *t);
struct task *waitq_pop(struct waitq *q);
void task_set_proc(struct proc *p);
void task_yield(void);
void task_sleep(u64 ms);
__attribute__((noreturn)) void task_exit(void);
void sched_init_cpu(struct cpu *c);   // la tarea actual pasa a ser su "idle"
__attribute__((noreturn)) void sched_start(void);
void timer_irq(void);
void irq_exit(void);
u64  sched_total(int what);           // 0 = cambios, 1 = IRQ reloj, 2 = robos

// ================= Multinúcleo =================
void smp_init(void *mp_response);
void ap_main(struct cpu *c);          // primer C de cada núcleo secundario

// ================= Entrada (teclado/ratón) =================
// Formato estándar (el de Linux y virtio)
struct input_event { u16 type, code; i32 value; };
#define EV_SYN 0
#define EV_KEY 1                      // value: 1 pulsar, 0 soltar, 2 repetir
#define EV_REL 2                      // code 0 = x, 1 = y, 8 = rueda
#define EV_ABS 3                      // code 0 = x, 1 = y (0..32767)
#define BTN_LEFT   0x110
#define BTN_RIGHT  0x111
#define BTN_MIDDLE 0x112
void input_init(void);
void input_report(u16 type, u16 code, i32 value);
struct object *input_connect(void);
long channel_kernel_send(struct object *ep, const void *data, u32 len);
void arch_input_init(void);           // PS/2 en x86, nada en ARM

// ================= PCI y virtio =================
void pci_init(void);
u32  pci_read32(u32 bus, u32 dev, u32 fn, u32 off);
void pci_write32(u32 bus, u32 dev, u32 fn, u32 off, u32 v);
typedef void (*pci_found_fn)(u32 bus, u32 dev, u32 fn, u16 vendor, u16 device);
void pci_foreach(pci_found_fn f);
void virtio_input_init(void);
void xhci_init(void);
int  xhci_count(void);

// ================= ACPI =================
void *acpi_find(const char sig[4]);
void  acpi_init(u64 rsdp_addr);
void *acpi_map_table(u64 phys);

// ================= Pánico =================
__attribute__((noreturn)) void kpanic(const char *what);
void kpanic_begin(void);
void kpanic_backtrace(u64 fp);

// ================= Consola =================
void console_init(void);
void console_putc(char c);
void console_set_color(u32 rgb);
void console_draw_at(u64 col, u64 row, const char *s, u32 color);
u64  console_cols(void);
u64  console_row(void);
void console_clear(u32 bg);
void console_lock(void);
void console_unlock(void);
void console_force_unlock(void);
void console_set_quiet(bool q);
void splash_init(void);
void splash_progress(u32 pct);
u64  arch_rtc_epoch(void);            // segundos desde 1970 (UTC) al arrancar, 0 si no hay reloj
void console_putc_locked(char c);
void kprintf(const char *fmt, ...);

// ================= Utilidades =================
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
void *memmove(void *d, const void *s, size_t n);
int   memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int   strcmp(const char *a, const char *b);

// Paquete de programas (lo carga Limine como módulo; ver pkg.c)
u32       pkg_init(void);
const u8 *pkg_find(const char *name, u64 *len);
u64       pkg_bytes(void);

extern const u8 bega_font[95][16];

#endif
