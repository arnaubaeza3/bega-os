// Bega OS — procesos, cargador ELF y objetos. Creado por Arnau.
//
// Un PROCESO es: un espacio de direcciones propio (su mitad baja de la
// memoria virtual) + una tabla de handles (sus permisos) + una tarea.
// Lo que no está en su tabla de handles, para él NO EXISTE: no hay
// ningún "nombre global" (rutas, ids...) con el que pedir otra cosa.
#include "bega.h"

#define USER_BASE   0x0000000000400000ull   // donde se cargan los programas
#define USER_STACK  0x00007FFFFFF00000ull   // cima de la pila del programa
#define USTACK_SIZE (1024 * 1024)            // 1 MiB: JavaScript (QuickJS) usa la pila para el análisis y las llamadas
#define USER_HEAP   0x0000000010000000ull   // memoria pedida con mem_alloc

static volatile u32 next_pid = 1;

// ---------------- Objetos ----------------
struct object console_object = { .type = OBJ_CONSOLE, .refs = 1 };

struct object *obj_new(u32 type) {
    struct object *o = kmalloc(sizeof *o);
    if (o) *o = (struct object){ .type = type, .refs = 1 };
    return o;
}

// Contador de referencias: el objeto vive mientras alguien tenga un handle
void obj_put(struct object *o) {
    if (!o || o == &console_object) return;
    if (__atomic_sub_fetch(&o->refs, 1, __ATOMIC_ACQ_REL) != 0) return;
    switch (o->type) {                    // el último handle se ha cerrado
    case OBJ_CHANNEL: channel_release(o); break;
    case OBJ_VMO:     vmo_release(o); break;
    default:          kfree(o); break;
    }
}

// Meter un objeto en la tabla de handles del proceso (primer hueco libre)
int handle_install(struct proc *p, struct object *o, u32 rights) {
    for (int i = 0; i < MAX_HANDLES; i++)
        if (!p->handles[i].obj) { p->handles[i] = (struct handle){ o, rights }; return i; }
    return -1;
}

// ---------------- Cargador ELF ----------------
// ELF es el formato estándar de ejecutable. Validamos TODO antes de
// fiarnos: un ejecutable mal formado no debe poder engañar al kernel.
struct __attribute__((packed)) elf64_ehdr {
    u8 ident[16]; u16 type, machine; u32 version;
    u64 entry, phoff, shoff; u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct __attribute__((packed)) elf64_phdr {
    u32 type, flags; u64 offset, vaddr, paddr, filesz, memsz, align;
};
#define PT_LOAD 1
#define PF_X 1
#define PF_W 2

static bool load_elf(struct proc *p, const u8 *elf, u64 len, u64 *entry) {
    const struct elf64_ehdr *h = (const void *)elf;
    if (len < sizeof *h || memcmp(h->ident, "\x7f" "ELF", 4) || h->ident[4] != 2) return false;
#if defined(__x86_64__)
    if (h->machine != 62) return false;               // EM_X86_64
#else
    if (h->machine != 183) return false;              // EM_AARCH64
#endif
    if (h->phentsize != sizeof(struct elf64_phdr) ||
        h->phoff > len || h->phnum > 32 || h->phoff + (u64)h->phnum * sizeof(struct elf64_phdr) > len)
        return false;
    for (u32 i = 0; i < h->phnum; i++) {
        const struct elf64_phdr *ph = (const void *)(elf + h->phoff + i * sizeof *ph);
        if (ph->type != PT_LOAD) continue;
        // Seguridad: el segmento tiene que caer entero en la mitad de usuario
        if (ph->filesz > ph->memsz || ph->offset > len || ph->filesz > len - ph->offset ||
            ph->vaddr < USER_BASE || ph->memsz > USER_TOP || ph->vaddr > USER_TOP - ph->memsz)
            return false;
        if ((ph->flags & PF_W) && (ph->flags & PF_X)) return false;   // W^X también aquí
        u32 fl = VMM_USER | ((ph->flags & PF_W) ? VMM_WRITE : 0) | ((ph->flags & PF_X) ? VMM_EXEC : 0);
        u64 start = ph->vaddr & ~(PAGE_SIZE - 1), end = (ph->vaddr + ph->memsz + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        for (u64 va = start; va < end; va += PAGE_SIZE) {
            u64 pa = pmm_alloc();
            if (!pa) return false;
            u8 *dst = phys_to_virt(pa);
            memset(dst, 0, PAGE_SIZE);
            // copiar la parte del fichero que cae en esta página (por la HHDM:
            // el kernel nunca toca direcciones de usuario aquí)
            u64 seg_lo = ph->vaddr, seg_hi = ph->vaddr + ph->filesz;
            u64 lo = va > seg_lo ? va : seg_lo, hi = va + PAGE_SIZE < seg_hi ? va + PAGE_SIZE : seg_hi;
            if (lo < hi) memcpy(dst + (lo - va), elf + ph->offset + (lo - seg_lo), hi - lo);
            if (!vmm_map_in(p->root, va, pa, fl)) return false;
        }
    }
    *entry = h->entry;
    return h->entry >= USER_BASE && h->entry < USER_TOP;
}

// ---------------- Crear y destruir procesos ----------------
static void proc_main(void *arg) {
    struct proc *p = arg;
    task_set_proc(p);                       // cargar su espacio de direcciones
    u64 f = arch_irq_save();
    u64 top = this_cpu()->kstack_top;
    arch_irq_restore(f);
    // x86: al entrar en una función la pila debe acabar en 8 (como tras un CALL).
    // ARM: el procesador EXIGE la pila alineada a 16 en todo momento (en un
    // chip Apple real, si no lo está, salta "pila desalineada" al instante).
#if defined(__x86_64__)
    arch_enter_user(p->entry, USER_STACK - 8, top);
#else
    arch_enter_user(p->entry, USER_STACK - 16, top);
#endif
}

struct proc *proc_spawn(const char *name, const u8 *elf, u64 elf_len,
                        struct handle *give, u32 ngive, u32 color) {
    struct proc *p = kmalloc(sizeof *p);
    if (!p) return NULL;
    memset(p, 0, sizeof *p);
    p->pid = __atomic_fetch_add(&next_pid, 1, __ATOMIC_RELAXED);
    p->asid = (u16)(p->pid % 255 + 1);
    p->name = name; p->color = color;
    p->root = vmm_new_space();
    arch_flush_asid(p->asid);               // por si el ASID se usó antes
    u64 entry;
    if (!p->root || !load_elf(p, elf, elf_len, &entry)) {
        kprintf("[ !! ] '%s': ejecutable no valido, no se carga\n", name);
        if (p->root) vmm_free_space(p->root);
        kfree(p);
        return NULL;
    }
    // Pila del programa (la página de debajo queda SIN mapear: guarda)
    for (u64 va = USER_STACK - USTACK_SIZE; va < USER_STACK; va += PAGE_SIZE) {
        u64 pa = pmm_alloc();
        memset(phys_to_virt(pa), 0, PAGE_SIZE);
        vmm_map_in(p->root, va, pa, VMM_USER | VMM_WRITE);
    }
    // Handles que le damos: SOLO estos (y en la misma posición)
    for (u32 i = 0; i < ngive && i < MAX_HANDLES; i++) {
        p->handles[i] = give[i];
        if (give[i].obj) __atomic_add_fetch(&give[i].obj->refs, 1, __ATOMIC_RELAXED);
    }
    p->entry = entry; p->nthreads = 1;
    __atomic_add_fetch(&live_procs, 1, __ATOMIC_RELAXED);
    task_create(name, proc_main, p, 8, ANY_CPU);
    return p;
}

void proc_release(struct proc *p) { if (__atomic_sub_fetch(&p->nthreads, 1, __ATOMIC_ACQ_REL) == 0) proc_destroy(p); }
void proc_destroy(struct proc *p) {
    __atomic_sub_fetch(&live_procs, 1, __ATOMIC_RELAXED);
    { extern struct proc *ui_proc; extern volatile int ui_died;       // ¿era la interfaz? que el guardián la relance
      if (p == ui_proc) { ui_proc = 0; ui_died = 1; } }
    for (int i = 0; i < MAX_HANDLES; i++) obj_put(p->handles[i].obj);
    vmm_free_space(p->root);                 // no libera las páginas compartidas
    arch_flush_asid(p->asid);
    for (u32 i = 0; i < p->nmaps; i++) obj_put(p->maps[i]);   // ahora sí, soltar los VMOs
    kfree(p);
}

// Un programa ha hecho algo ilegal: muere SOLO él, el sistema sigue.
void proc_kill(const char *why, u64 addr) {
    struct proc *p = task_proc();
    p->dying = 1;                             // sus otros hilos terminan en su próxima llamada al sistema
    console_set_color(0xF87171);
    kprintf("[KILL] '%s' (pid %u) eliminado: %s en %p\n", p->name, (u64)p->pid, why, addr);
    console_set_color(0xE6E6E6);
    task_exit();
}

// ---------------- Memoria de usuario: nunca fiarse de un puntero ----------------
// Si un programa pasa la dirección del kernel (para intentar leer secretos)
// o basura, la syscall falla con E_FAULT en vez de leer lo que no debe o
// de colgar el kernel.
u64 copy_user(void *dst, const void *src, u64 n);
static inline bool user_range_valid(u64 a, u64 len) { return a < USER_TOP && len <= USER_TOP - a; }

bool user_copy_in(struct proc *p, void *dst, u64 usrc, u64 len) {
    (void)p;
    if (!user_range_valid(usrc, len)) return false;
    if (!len) return true;
    arch_user_access(true);
    u64 r = copy_user(dst, (const void *)usrc, len);
    arch_user_access(false);
    return r == 0;
}
bool user_copy_out(struct proc *p, u64 udst, const void *src, u64 len) {
    (void)p;
    if (!user_range_valid(udst, len)) return false;
    if (!len) return true;
    arch_user_access(true);
    u64 r = copy_user((void *)udst, src, len);
    arch_user_access(false);
    return r == 0;
}

// ---------------- Llamadas al sistema ----------------
static struct handle *get_handle(struct proc *p, u64 h, u32 type, u32 right, long *err) {
    if (h >= MAX_HANDLES || !p->handles[h].obj) { *err = E_BADHANDLE; return NULL; }
    struct handle *hd = &p->handles[h];
    if (hd->obj->type != type) { *err = E_BADHANDLE; return NULL; }
    if ((hd->rights & right) != right) { *err = E_DENIED; return NULL; }
    return hd;
}

static long sys_write(struct proc *p, u64 h, u64 buf, u64 len) {
    long err;
    if (!get_handle(p, h, OBJ_CONSOLE, R_WRITE, &err)) return err;
    if (len > 4096) len = 4096;
    if (!user_range_valid(buf, len)) return E_FAULT;
    char tmp[129];
    console_set_color(p->color);
    for (u64 done = 0; done < len; ) {
        u64 n = len - done > 128 ? 128 : len - done;
        if (!user_copy_in(p, tmp, buf + done, n)) { console_set_color(0xE6E6E6); return done ? (long)done : E_FAULT; }
        tmp[n] = 0;
        for (u64 i = 0; i < n; i++) if (tmp[i] == 0) tmp[i] = ' ';
        kprintf("%s", tmp);
        done += n;
    }
    console_set_color(0xE6E6E6);
    return (long)len;
}

static long sys_mem_alloc(struct proc *p, u64 h, u64 size) {
    long err;
    struct handle *hd = get_handle(p, h, OBJ_MEMORY, R_ALLOC, &err);
    if (!hd) return err;
    u64 pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    struct object *m = hd->obj;
    if (size == 0 || pages > (1u << 20) ||
        __atomic_add_fetch(&m->used, pages * PAGE_SIZE, __ATOMIC_RELAXED) > m->quota) {
        if (size && pages <= (1u << 20)) __atomic_sub_fetch(&m->used, pages * PAGE_SIZE, __ATOMIC_RELAXED);
        return E_QUOTA;                     // cuota del objeto memoria superada
    }
    spin_lock(&p->mlock);                     // otro hilo del proceso puede estar pidiendo memoria a la vez
    u64 va = USER_HEAP + p->heap_off;
    p->heap_off += pages * PAGE_SIZE;
    for (u64 i = 0; i < pages; i++) {
        u64 pa = pmm_alloc();
        if (!pa) { spin_unlock(&p->mlock); return E_QUOTA; }
        memset(phys_to_virt(pa), 0, PAGE_SIZE);   // nunca dar datos de otro proceso
        vmm_map_in(p->root, va + i * PAGE_SIZE, pa, VMM_USER | VMM_WRITE);
    }
    spin_unlock(&p->mlock);
    return (long)va;
}

static long sys_handle_dup(struct proc *p, u64 h, u64 rights) {
    if (h >= MAX_HANDLES || !p->handles[h].obj) return E_BADHANDLE;
    struct handle *src = &p->handles[h];
    if (!(src->rights & R_DUP)) return E_DENIED;
    for (u32 i = 0; i < MAX_HANDLES; i++)
        if (!p->handles[i].obj) {
            p->handles[i].obj = src->obj;
            p->handles[i].rights = src->rights & (u32)rights;   // ATENUAR: nunca más permisos
            __atomic_add_fetch(&src->obj->refs, 1, __ATOMIC_RELAXED);
            return i;
        }
    return E_QUOTA;
}

static long sys_handle_close(struct proc *p, u64 h) {
    if (h >= MAX_HANDLES || !p->handles[h].obj) return E_BADHANDLE;
    obj_put(p->handles[h].obj);
    p->handles[h] = (struct handle){ 0 };
    return 0;
}

// ---------------- Hilos: otra tarea en el MISMO proceso (misma memoria y handles) ----------------
struct thread_start { struct proc *p; u64 entry, sp; };
static void thread_main(void *arg) {
    struct thread_start ts = *(struct thread_start *)arg; kfree(arg);
    task_set_proc(ts.p);
    u64 f = arch_irq_save(); u64 top = this_cpu()->kstack_top; arch_irq_restore(f);
#if defined(__x86_64__)
    arch_enter_user(ts.entry, ts.sp - 8, top);
#else
    arch_enter_user(ts.entry, ts.sp, top);
#endif
}
static long sys_thread(struct proc *p, u64 entry, u64 stack_top) {
    if (entry < 0x400000 || entry >= USER_TOP || stack_top < 0x10000 || stack_top >= USER_TOP) return E_FAULT;
    if (p->nthreads >= 8) return E_QUOTA;
    struct thread_start *ts = kmalloc(sizeof *ts); if (!ts) return E_QUOTA;
    ts->p = p; ts->entry = entry; ts->sp = stack_top & ~15ull;
    __atomic_add_fetch(&p->nthreads, 1, __ATOMIC_ACQ_REL);
    task_create(p->name, thread_main, ts, 8, ANY_CPU);
    return 0;
}

long syscall_dispatch(u64 num, u64 a0, u64 a1, u64 a2, u64 a3) {
    struct proc *p = task_proc();
    if (p->dying) task_exit();                // otro hilo de este proceso ha muerto: este también
    switch (num) {
    case SYS_EXIT:
        console_set_color(0x9CA3AF);
        kprintf("[ -- ] '%s' (pid %u) ha terminado con codigo %d\n", p->name, (u64)p->pid, (long)a0);
        console_set_color(0xE6E6E6);
        p->dying = 1;                         // salir = salir todo el proceso
        task_exit();
    case SYS_WRITE:        return sys_write(p, a0, a1, a2);
    case SYS_SLEEP:        task_sleep(a0 > 3600000 ? 3600000 : a0); return 0;
    case SYS_YIELD:        task_yield(); return 0;
    case SYS_TIME:         return (long)arch_time_ns();
    case SYS_MEM_ALLOC:    return sys_mem_alloc(p, a0, a1);
    case SYS_HANDLE_DUP:   return sys_handle_dup(p, a0, a1);
    case SYS_HANDLE_CLOSE: return sys_handle_close(p, a0);
    case SYS_CHANNEL_CREATE: return sys_channel_create(p);
    case SYS_SEND:         return sys_send(p, a0, a1, a2, a3);
    case SYS_RECV:         return sys_recv(p, a0, a1, a2, a3);
    case SYS_CALL:         return sys_call(p, a0, a1, a2);
    case SYS_VMO_CREATE:   return sys_vmo_create(p, a0, a1);
    case SYS_VMO_MAP:      return sys_vmo_map(p, a0, a1);
    case SYS_INFO:         return sys_info(p, a0, a1);
    case SYS_POWER:        return sys_power(p, a0, a1);
    case SYS_NET:          return sys_net(p, a0, a1, a2, a3);
    case SYS_DISK:         return sys_disk(p, a0 & 0xFFFF, a0 >> 16, a1, a2, a3);
    case SYS_AUDIO:        return sys_audio(p, a0 & 0xFFFF, a0 >> 16, a1, a2);
    case SYS_THREAD:       return sys_thread(p, a0, a1);
    default:               return E_NOSYS;
    }
}
