// Bega OS — comunicación entre programas: canales y memoria compartida.
// Creado por Arnau.
//
// CANAL: un objeto con dos extremos. Lo que se escribe en uno se lee en
// el otro. Cada extremo es un objeto distinto, con su handle y sus
// permisos (leer, escribir, transferir...).
//
// TRANSFERIR PERMISOS: un mensaje puede llevar handles. Al enviarlos se
// MUEVEN: desaparecen de la tabla del que envía y aparecen en la del que
// recibe. Es la única forma de "dar acceso" a algo en Bega, y por eso es
// fácil de auditar: no hay ningún otro camino.
//
// RENDIMIENTO — "call" con traspaso directo (técnica de L4/seL4):
// cuando un cliente llama a un servidor que ya está esperando, la CPU no
// pasa por las colas del planificador: salta del cliente al servidor en
// el mismo núcleo, con la caché todavía caliente.
//
// VMO (Virtual Memory Object): un bloque de páginas físicas que varios
// procesos pueden mapear a la vez. Así una app y el compositor de
// ventanas comparten la imagen de la ventana sin copiar ni un píxel.
#include "bega.h"

#define MSG_MAX   256
#define QUEUE_MAX 64
#define VMO_BASE  0x0000000200000000ull

struct msg {
    struct msg *next;
    u32 len, nh;
    struct handle h[2];
    u8 data[MSG_MAX];
};

struct channel;
struct endpoint {
    struct object obj;                  // ¡primero! (se usa como struct object)
    struct channel *ch;
    int side;
    struct msg *head, *tail;
    u32 count;
    struct waitq waiters;
};
struct channel {
    spinlock_t lock;
    struct endpoint *end[2];
};

static inline struct endpoint *peer_of(struct endpoint *e) { return e->ch->end[!e->side]; }

struct object *channel_pair(struct object **other) {
    struct channel *ch = kmalloc(sizeof *ch);
    struct endpoint *a = kmalloc(sizeof *a), *b = kmalloc(sizeof *b);
    if (!ch || !a || !b) { kfree(ch); kfree(a); kfree(b); return NULL; }
    *ch = (struct channel){ 0 };
    *a = (struct endpoint){ .obj = { .type = OBJ_CHANNEL, .refs = 1 }, .ch = ch, .side = 0 };
    *b = (struct endpoint){ .obj = { .type = OBJ_CHANNEL, .refs = 1 }, .ch = ch, .side = 1 };
    ch->end[0] = a; ch->end[1] = b;
    *other = &b->obj;
    return &a->obj;
}

static void free_msg(struct msg *m) {
    for (u32 i = 0; i < m->nh; i++) obj_put(m->h[i].obj);
    kfree(m);
}

// Último handle de un extremo cerrado: avisar al otro lado y limpiar
void channel_release(struct object *o) {
    struct endpoint *e = (struct endpoint *)o;
    struct channel *ch = e->ch;
    u64 f = arch_irq_save();
    spin_lock(&ch->lock);
    ch->end[e->side] = NULL;
    struct endpoint *peer = ch->end[!e->side];
    struct msg *pending = e->head;
    struct task *w, *wake[16]; int nw = 0;
    if (peer) while ((w = waitq_pop(&peer->waiters)) && nw < 16) wake[nw++] = w;   // les dirá E_CLOSED
    bool last = !peer;
    spin_unlock(&ch->lock);
    arch_irq_restore(f);
    for (int i = 0; i < nw; i++) task_wake(wake[i]);
    while (pending) { struct msg *n = pending->next; free_msg(pending); pending = n; }
    kfree(e);
    if (last) kfree(ch);
}

static struct endpoint *get_ep(struct proc *p, u64 h, u32 right, long *err) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_CHANNEL)
        { *err = E_BADHANDLE; return NULL; }
    if ((p->handles[h].rights & right) != right) { *err = E_DENIED; return NULL; }
    return (struct endpoint *)p->handles[h].obj;
}

long sys_channel_create(struct proc *p) {
    struct object *b, *a = channel_pair(&b);
    if (!a) return E_QUOTA;
    u32 r = R_READ | R_WRITE | R_XFER | R_DUP;
    int ha = handle_install(p, a, r), hb = ha < 0 ? -1 : handle_install(p, b, r);
    if (hb < 0) {
        if (ha >= 0) p->handles[ha] = (struct handle){ 0 };
        obj_put(a); obj_put(b);
        return E_QUOTA;
    }
    return ha | (hb << 8);
}

// Preparar un mensaje: copiar datos y SACAR los handles a transferir
static long build_msg(struct proc *p, u64 h, u64 buf, u64 len, u64 xfer, struct msg **out) {
    if (len > MSG_MAX) return E_QUOTA;
    struct msg *m = kmalloc(sizeof *m);
    if (!m) return E_QUOTA;
    m->len = (u32)len; m->nh = 0; m->next = NULL;
    if (!user_copy_in(p, m->data, buf, len)) { kfree(m); return E_FAULT; }
    for (int i = 0; i < 2; i++) {
        u64 x = (xfer >> (8 * i)) & 0xFF;
        if (!x) continue;
        u64 th = x - 1;
        if (th >= MAX_HANDLES || th == h || !p->handles[th].obj) { free_msg(m); return E_BADHANDLE; }
        if (!(p->handles[th].rights & R_XFER)) { free_msg(m); return E_DENIED; }
        m->h[m->nh++] = p->handles[th];
        p->handles[th] = (struct handle){ 0 };          // MOVIDO: ya no es suyo
    }
    *out = m;
    return 0;
}

// Entregar al otro extremo. Devuelve la tarea que esperaba (o NULL).
static long deliver(struct endpoint *e, struct msg *m, struct task **waiter) {
    struct channel *ch = e->ch;
    spin_lock(&ch->lock);
    struct endpoint *peer = peer_of(e);
    if (!peer) { spin_unlock(&ch->lock); return E_CLOSED; }
    if (peer->count >= QUEUE_MAX) { spin_unlock(&ch->lock); return E_QUOTA; }
    if (peer->tail) peer->tail->next = m; else peer->head = m;
    peer->tail = m; peer->count++;
    *waiter = waitq_pop(&peer->waiters);
    spin_unlock(&ch->lock);
    return 0;
}

long sys_send(struct proc *p, u64 h, u64 buf, u64 len, u64 xfer) {
    long err;
    struct endpoint *e = get_ep(p, h, R_WRITE, &err);
    if (!e) return err;
    struct msg *m;
    if ((err = build_msg(p, h, buf, len, xfer, &m))) return err;
    struct task *w = NULL;
    u64 f = arch_irq_save();
    err = deliver(e, m, &w);
    arch_irq_restore(f);
    if (err) { free_msg(m); return err; }
    if (w) task_wake(w);
    return 0;
}

// Esperar y recoger un mensaje del extremo e (bloquea sin gastar CPU)
static long take(struct proc *p, struct endpoint *e, u64 buf, u64 maxlen, bool nowait) {
    struct channel *ch = e->ch;
    for (;;) {
        u64 f = arch_irq_save();
        spin_lock(&ch->lock);
        struct msg *m = e->head;
        if (m) {
            e->head = m->next;
            if (!e->head) e->tail = NULL;
            e->count--;
            spin_unlock(&ch->lock);
            arch_irq_restore(f);
            long r = m->len < maxlen ? m->len : (long)maxlen;
            if (!user_copy_out(p, buf, m->data, (u64)r)) { free_msg(m); return E_FAULT; }
            for (u32 i = 0; i < m->nh; i++) {                // instalar los handles recibidos
                int slot = handle_install(p, m->h[i].obj, m->h[i].rights);
                if (slot < 0) obj_put(m->h[i].obj);           // tabla llena: se descarta
                else r |= (long)(slot + 1) << (16 + 8 * i);
            }
            kfree(m);
            return r;
        }
        if (!peer_of(e)) { spin_unlock(&ch->lock); arch_irq_restore(f); return E_CLOSED; }
        if (nowait) { spin_unlock(&ch->lock); arch_irq_restore(f); return E_AGAIN; }   // sin esperar: "no hay nada"
        task_block_prepare();
        waitq_push(&e->waiters, task_current());
        spin_unlock(&ch->lock);
        task_block_commit();
        arch_irq_restore(f);
    }
}

long sys_recv(struct proc *p, u64 h, u64 buf, u64 maxlen, u64 flags) {
    long err;
    struct endpoint *e = get_ep(p, h, R_READ, &err);
    if (!e) return err;
    return take(p, e, buf, maxlen > MSG_MAX ? MSG_MAX : maxlen, flags & 1);
}

// call = enviar + esperar la respuesta, con traspaso directo al servidor
long sys_call(struct proc *p, u64 h, u64 buf, u64 len) {
    long err;
    struct endpoint *e = get_ep(p, h, R_READ | R_WRITE, &err);
    if (!e) return err;
    struct msg *m;
    if ((err = build_msg(p, h, buf, len, 0, &m))) return err;
    struct channel *ch = e->ch;
    u64 f = arch_irq_save();
    spin_lock(&ch->lock);
    struct endpoint *peer = peer_of(e);
    if (!peer) { spin_unlock(&ch->lock); arch_irq_restore(f); free_msg(m); return E_CLOSED; }
    if (peer->tail) peer->tail->next = m; else peer->head = m;
    peer->tail = m; peer->count++;
    struct task *server = waitq_pop(&peer->waiters);
    bool must_wait = !e->head;
    if (must_wait) { task_block_prepare(); waitq_push(&e->waiters, task_current()); }
    spin_unlock(&ch->lock);
    if (must_wait && server) task_block_and_handoff(server);   // salto directo
    else {
        if (server) task_wake(server);
        if (must_wait) task_block_commit();
    }
    arch_irq_restore(f);
    return take(p, e, buf, MSG_MAX, false);
}

// ---------------- VMO: memoria compartida ----------------
struct vmo {
    struct object obj;
    u64 npages;
    bool owns;                         // false = memoria de hardware (framebuffer)
    u64 pages[];                       // direcciones físicas
};

struct object *vmo_from_phys(u64 phys, u64 size) {
    u64 n = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    struct vmo *v = kmalloc(sizeof *v + n * 8);
    if (!v) return NULL;
    v->obj = (struct object){ .type = OBJ_VMO, .refs = 1 };
    v->npages = n; v->owns = false;
    for (u64 i = 0; i < n; i++) v->pages[i] = (phys & ~(PAGE_SIZE - 1)) + i * PAGE_SIZE;
    return &v->obj;
}

void vmo_release(struct object *o) {
    struct vmo *v = (struct vmo *)o;
    // OJO: los procesos que lo tenían mapeado ya han muerto o cerrado el
    // handle; sus mapeos se marcaron como compartidos (no los liberan ellos)
    if (v->owns) for (u64 i = 0; i < v->npages; i++) pmm_free(v->pages[i]);
    kfree(v);
}

long sys_vmo_create(struct proc *p, u64 hmem, u64 size) {
    if (hmem >= MAX_HANDLES || !p->handles[hmem].obj || p->handles[hmem].obj->type != OBJ_MEMORY)
        return E_BADHANDLE;
    if (!(p->handles[hmem].rights & R_ALLOC)) return E_DENIED;
    struct object *mem = p->handles[hmem].obj;
    u64 n = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    if (!size || n > 65536) return E_QUOTA;
    if (__atomic_add_fetch(&mem->used, n * PAGE_SIZE, __ATOMIC_RELAXED) > mem->quota) {
        __atomic_sub_fetch(&mem->used, n * PAGE_SIZE, __ATOMIC_RELAXED);
        return E_QUOTA;                                    // la cuota también cuenta aquí
    }
    struct vmo *v = kmalloc(sizeof *v + n * 8);
    if (!v) return E_QUOTA;
    v->obj = (struct object){ .type = OBJ_VMO, .refs = 1 };
    v->npages = n; v->owns = true;
    for (u64 i = 0; i < n; i++) {
        v->pages[i] = pmm_alloc();
        memset(phys_to_virt(v->pages[i]), 0, PAGE_SIZE);   // nunca restos de otro
    }
    int hv = handle_install(p, &v->obj, R_READ | R_WRITE | R_MAP | R_XFER | R_DUP);
    if (hv < 0) { vmo_release(&v->obj); return E_QUOTA; }
    return hv;
}

long sys_vmo_map(struct proc *p, u64 h, u64 writable) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_VMO) return E_BADHANDLE;
    u32 need = R_MAP | (writable ? R_WRITE : 0);
    if ((p->handles[h].rights & need) != need) return E_DENIED;
    struct vmo *v = (struct vmo *)p->handles[h].obj;
    spin_lock(&p->mlock);
    if (p->nmaps >= 8) { spin_unlock(&p->mlock); return E_QUOTA; }
    // El mapeo guarda su PROPIA referencia: aunque el programa cierre el
    // handle, las páginas no se liberan mientras sigan mapeadas (evita un
    // "use-after-free", fallo de seguridad clásico)
    __atomic_add_fetch(&v->obj.refs, 1, __ATOMIC_RELAXED);
    p->maps[p->nmaps++] = &v->obj;
    u64 va = VMO_BASE + p->map_off;
    u32 fl = VMM_USER | VMM_SHARED | (writable ? VMM_WRITE : 0) | (v->owns ? 0 : VMM_WC);
    p->map_off += (v->npages + 1) * PAGE_SIZE;             // +1: hueco de guarda
    for (u64 i = 0; i < v->npages; i++)
        if (!vmm_map_in(p->root, va + i * PAGE_SIZE, v->pages[i], fl)) { spin_unlock(&p->mlock); return E_QUOTA; }
    spin_unlock(&p->mlock);
    return (long)va;
}

// ---------------- Envío desde el propio kernel ----------------
// Los drivers del kernel (teclado, ratón...) entregan sus datos por un
// canal normal: el programa que los recibe no sabe ni le importa si al
// otro lado hay un driver o otro programa.
long channel_kernel_send(struct object *ep, const void *data, u32 len) {
    if (!ep || ep->type != OBJ_CHANNEL || len > MSG_MAX) return E_BADHANDLE;
    struct msg *m = kmalloc(sizeof *m);
    if (!m) return E_QUOTA;
    m->len = len; m->nh = 0; m->next = NULL;
    memcpy(m->data, data, len);
    struct task *w = NULL;
    u64 f = arch_irq_save();
    long err = deliver((struct endpoint *)ep, m, &w);
    arch_irq_restore(f);
    if (err) { kfree(m); return err; }
    if (w) task_wake(w);
    return 0;
}

// Enviar desde el kernel CON handles (el kernel "entrega llaves")
long channel_kernel_send_h(struct object *ep, const void *data, u32 len, struct handle *hs, u32 nh) {
    if (!ep || ep->type != OBJ_CHANNEL || len > MSG_MAX || nh > 2) return E_BADHANDLE;
    struct msg *m = kmalloc(sizeof *m);
    if (!m) return E_QUOTA;
    m->len = len; m->nh = nh; m->next = NULL;
    memcpy(m->data, data, len);
    for (u32 i = 0; i < nh; i++) m->h[i] = hs[i];     // las referencias pasan al mensaje
    struct task *w = NULL;
    u64 f = arch_irq_save();
    long err = deliver((struct endpoint *)ep, m, &w);
    arch_irq_restore(f);
    if (err) { free_msg(m); return err; }
    if (w) task_wake(w);
    return 0;
}

// Recibir en el kernel (bloquea la tarea del kernel, sin gastar CPU)
long channel_kernel_recv(struct object *ep, void *buf, u32 max) {
    struct endpoint *e = (struct endpoint *)ep;
    struct channel *ch = e->ch;
    for (;;) {
        u64 f = arch_irq_save();
        spin_lock(&ch->lock);
        struct msg *m = e->head;
        if (m) {
            e->head = m->next;
            if (!e->head) e->tail = NULL;
            e->count--;
            spin_unlock(&ch->lock);
            arch_irq_restore(f);
            u32 n = m->len < max ? m->len : max;
            memcpy(buf, m->data, n);
            free_msg(m);                                 // handles recibidos: se sueltan
            return n;
        }
        if (!peer_of(e)) { spin_unlock(&ch->lock); arch_irq_restore(f); return E_CLOSED; }
        task_block_prepare();
        waitq_push(&e->waiters, task_current());
        spin_unlock(&ch->lock);
        task_block_commit();
        arch_irq_restore(f);
    }
}
