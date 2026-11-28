// Bega OS — planificador multinúcleo. Creado por Arnau.
//
// DISEÑO
// - CADA NÚCLEO tiene su propia cola de tareas (32 prioridades + mapa de
//   bits -> elegir es O(1) con __builtin_ctz). Así los núcleos casi
//   nunca compiten por un cerrojo común: escala con el número de núcleos.
// - Las tareas se quedan en "su" núcleo (sus datos siguen en la caché).
// - ROBO DE TRABAJO: un núcleo que se queda sin nada le quita una tarea
//   al núcleo más cargado antes de ponerse a dormir.
// - Si una tarea se encola en un núcleo dormido o que ejecuta algo
//   menos importante, se le avisa con una IPI (interrupción entre núcleos).
//
// SIN TICK: cada núcleo programa su reloj solo para cuando hace falta
// (fin de turno o la próxima tarea dormida que despierta).
//
// DETALLE IMPORTANTE (condición de carrera evitada): la tarea que deja la
// CPU NO se vuelve a encolar antes del cambio de contexto, porque otro
// núcleo podría robarla y ejecutarla mientras aún estamos guardando sus
// registros. Se encola DESPUÉS, ya desde la pila de la tarea nueva
// (finish_switch).
#include "bega.h"

#define SLICE_NS 10000000ull          // turno de 10 ms

enum state { READY, RUNNING, SLEEPING, BLOCKED, DEAD };

struct task {
    u64 sp;                           // lo único que hace falta para reanudarla
    struct task *next;
    enum state state;
    u32 prio;
    struct cpu *cpu;                  // núcleo al que pertenece
    bool pinned;                      // no se puede robar
    u64 wake_ns;
    task_fn fn; void *arg;
    u64 stack_top;
    const char *name;
    struct proc *proc;                // NULL = tarea del kernel
    volatile bool on_cpu;             // aún corriendo (o guardando registros) en un núcleo
    u8 *fpu;                          // registros de FPU/SIMD guardados (NULL: no los usa)
};
void arch_fpu_save(void *a); void arch_fpu_restore(void *a); void arch_fpu_init_state(void *a);
static u8 fpu_template[528] __attribute__((aligned(64))); static bool fpu_template_ok;
static u8 *fpu_area_new(void) {
    u8 *raw = kmalloc(528 + 64); if (!raw) return NULL;
    u8 *a = (u8 *)(((u64)raw + 63) & ~63ull);
    if (!fpu_template_ok) { arch_fpu_init_state(fpu_template); fpu_template_ok = true; }
    memcpy(a, fpu_template, 528);
    return a;
}

// ---------------- colas (con el cerrojo de esa cola cogido) ----------------
static void rq_push(struct cpu *c, struct task *t) {
    t->state = READY; t->next = NULL; t->cpu = c;
    if (c->tail[t->prio]) c->tail[t->prio]->next = t;
    else c->head[t->prio] = t;
    c->tail[t->prio] = t;
    c->ready_mask |= 1u << t->prio;
    c->nr_ready++;
}

static struct task *rq_pop(struct cpu *c, u32 prio) {
    struct task *t = c->head[prio];
    c->head[prio] = t->next;
    if (!c->head[prio]) { c->tail[prio] = NULL; c->ready_mask &= ~(1u << prio); }
    c->nr_ready--;
    return t;
}

// Encolar en el núcleo c y avisarle si hace falta
static void enqueue(struct cpu *c, struct task *t) {
    spin_lock(&c->rq_lock);
    rq_push(c, t);
    struct task *cur = c->current;
    bool preempt = c->idle_now || !cur || cur == c->idle || t->prio < cur->prio;
    spin_unlock(&c->rq_lock);
    if (!preempt) return;
    if (c == this_cpu()) c->need_resched = true;
    else arch_send_resched(c);
}

// Robar una tarea al núcleo más cargado (que no sea pinned)
static struct task *steal(struct cpu *me) {
    struct cpu *victim = NULL;
    u32 best = 0;
    for (u32 i = 0; i < cpu_count; i++)          // lectura sin cerrojo: es una pista
        if (&cpus[i] != me && cpus[i].nr_ready > best) { best = cpus[i].nr_ready; victim = &cpus[i]; }
    if (!victim || !spin_trylock(&victim->rq_lock)) return NULL;
    struct task *t = NULL;
    u32 mask = victim->ready_mask;
    while (mask) {
        u32 p = __builtin_ctz(mask);
        mask &= mask - 1;
        // primera tarea robable de esa prioridad
        struct task **pp = &victim->head[p], *prev = NULL;
        while (*pp && (*pp)->pinned) { prev = *pp; pp = &(*pp)->next; }
        if (!*pp) continue;
        t = *pp;
        *pp = t->next;
        if (victim->tail[p] == t) victim->tail[p] = prev;
        if (!victim->head[p]) victim->ready_mask &= ~(1u << p);
        victim->nr_ready--;
        break;
    }
    spin_unlock(&victim->rq_lock);
    if (t) { t->cpu = me; me->steals++; }
    return t;
}

// ---------------- reloj sin tick ----------------
// REPROGRAMACIÓN PEREZOSA: tocar el hardware del reloj es caro (y en una
// máquina virtual, carísimo). Si el reloj ya va a saltar ANTES de cuando
// hace falta, no se toca: como mucho habrá una interrupción de más,
// inofensiva. Así un cambio de tarea normal no escribe en el reloj.
static void timer_reprogram(struct cpu *c) {
    u64 next = ~0ull;
    if (c->sleepers) next = c->sleepers->wake_ns;
    if (c->current != c->idle && (c->ready_mask & (1u << c->current->prio)) && c->slice_end < next)
        next = c->slice_end;
    if (next == ~0ull) return;                               // nada pendiente
    u64 now = arch_time_ns();
    if (c->timer_deadline > now && c->timer_deadline <= next) return;  // ya saltará a tiempo
    c->timer_deadline = next;
    arch_timer_oneshot(next > now ? next - now : 1);
}

void timer_irq(void) {
    struct cpu *c = this_cpu();
    c->timer_irqs++;
    c->timer_deadline = 0;
    u64 now = arch_time_ns();
    while (c->sleepers && c->sleepers->wake_ns <= now) {     // despertar
        struct task *t = c->sleepers;
        c->sleepers = t->next;
        enqueue(c, t);
    }
    if (c->current != c->idle && now >= c->slice_end &&
        (c->ready_mask & (1u << c->current->prio)))
        c->need_resched = true;                              // se acabó el turno
    if (!c->need_resched) timer_reprogram(c);
}

// ---------------- cambio de tarea ----------------
static void finish_switch(void) {
    struct cpu *c = this_cpu();
    // La tarea anterior ya está guardada del todo: a partir de aquí otro
    // núcleo la puede ejecutar. Si alguien la despertó mientras se estaba
    // yendo, la encolamos ahora (despertar diferido).
    spin_lock(&c->rq_lock);
    struct task *prev = c->switched_from;
    c->switched_from = NULL;
    struct task *wake = NULL;
    if (prev) {
        prev->on_cpu = false;
        if (prev->state == READY && prev != c->requeue && c->pending_wake == prev) wake = prev;
    }
    c->pending_wake = NULL;
    spin_unlock(&c->rq_lock);
    if (wake) enqueue(c, wake);
    if (c->requeue) { struct task *t = c->requeue; c->requeue = NULL; enqueue(c, t); }
    if (c->zombie) {
        struct task *z = c->zombie;
        c->zombie = NULL;
        // Su espacio ya no está cargado aquí (lo cambiamos al saltar a la tarea
        // nueva), así que se puede liberar sin peligro
        if (z->proc) proc_destroy(z->proc);
        kstack_free(z->stack_top);
        kfree(z);
    }
}

// Llamar con interrupciones desactivadas. rotate = ceder el turno.
static void schedule(bool rotate) {
    struct cpu *c = this_cpu();
    struct task *prev = c->current;
    c->need_resched = false;
    spin_lock(&c->rq_lock);
    // "READY" aquí = alguien la despertó justo antes de bloquearse: sigue viva
    bool runnable = (prev->state == RUNNING || prev->state == READY) && prev != c->idle;
    u32 best = c->ready_mask ? (u32)__builtin_ctz(c->ready_mask) : PRIO_MAX;
    struct task *next = NULL;
    if (c->handoff) {                                 // traspaso directo (IPC)
        next = c->handoff;
        c->handoff = NULL;
    } else if (runnable && (prev->prio < best || (prev->prio == best && !rotate)))
        next = prev;                                  // sigue la misma
    else if (best < PRIO_MAX)
        next = rq_pop(c, best);
    if (!next && runnable) next = prev;
    if (next == prev) { prev->state = RUNNING; spin_unlock(&c->rq_lock); timer_reprogram(c); return; }
    if (!next) {
        spin_unlock(&c->rq_lock);
        next = steal(c);
        spin_lock(&c->rq_lock);
    }
    if (!next) next = c->idle;
    if (next == prev) { prev->state = RUNNING; spin_unlock(&c->rq_lock); timer_reprogram(c); return; }

    if (runnable) { prev->state = READY; c->requeue = prev; }   // se encola DESPUÉS del cambio
    prev->on_cpu = true;
    c->switched_from = prev;
    next->state = RUNNING;
    next->on_cpu = true;
    next->cpu = c;
    c->current = next;
    spin_unlock(&c->rq_lock);
    // Espacio de direcciones y pila de kernel de la tarea nueva. Las tareas
    // del kernel no tienen espacio propio: se carga el del kernel (así ningún
    // núcleo se queda con la tabla de un proceso que ya ha muerto).
    arch_switch_space(next->proc ? next->proc->root : 0, next->proc ? next->proc->asid : 0);
    arch_set_kstack(next->stack_top);
    c->slice_end = arch_time_ns() + SLICE_NS;
    c->switches++;
    timer_reprogram(c);
    if (prev->fpu) arch_fpu_save(prev->fpu);          // registros de FPU de cada tarea
    if (next->fpu) arch_fpu_restore(next->fpu);
    arch_switch(&prev->sp, next->sp);                 // <- prev se congela aquí
    finish_switch();                                  // ...y se reanuda aquí
}

void irq_exit(void) {
    struct cpu *c = this_cpu();
    if (c->need_resched && c->current) schedule(true);
}

static void task_start(void) {
    finish_switch();
    arch_irq_enable();
    struct task *t = this_cpu()->current;
    t->fn(t->arg);
    task_exit();
}

static u32 rr_next;

struct task *task_create(const char *name, task_fn fn, void *arg, u32 prio, int cpu) {
    struct task *t = kmalloc(sizeof *t);
    if (!t) return NULL;
    t->stack_top = kstack_alloc();
    t->sp = arch_stack_init(t->stack_top, task_start);
    t->fn = fn; t->arg = arg; t->name = name; t->proc = NULL;
    t->fpu = fpu_area_new();
    t->prio = prio < PRIO_MAX ? prio : PRIO_MAX - 1;
    t->pinned = cpu >= 0;
    struct cpu *target;
    if (cpu >= 0 && (u32)cpu < cpu_count) target = &cpus[cpu];
    else {                                     // el núcleo menos cargado
        target = &cpus[__atomic_fetch_add(&rr_next, 1, __ATOMIC_RELAXED) % cpu_count];
        for (u32 i = 0; i < cpu_count; i++)
            if (cpus[i].nr_ready + (cpus[i].current != cpus[i].idle) <
                target->nr_ready + (target->current != target->idle)) target = &cpus[i];
    }
    u64 f = arch_irq_save();
    enqueue(target, t);
    arch_irq_restore(f);
    return t;
}

// ---------------- Bloquear y despertar (colas de espera) ----------------
// El caso difícil: el núcleo A bloquea una tarea y, a la vez, el núcleo B
// la despierta. Si B la encolara mientras A aún está guardando sus
// registros, un tercer núcleo podría ejecutarla con la pila a medias.
// Solución: si la tarea sigue "on_cpu", B solo la marca y es A quien la
// encola al terminar el cambio (finish_switch).
struct task *task_current(void) { return this_cpu()->current; }

void waitq_push(struct waitq *q, struct task *t) {
    t->next = NULL;
    if (q->tail) q->tail->next = t; else q->head = t;
    q->tail = t;
}
struct task *waitq_pop(struct waitq *q) {
    struct task *t = q->head;
    if (t) { q->head = t->next; if (!q->head) q->tail = NULL; }
    return t;
}

void task_block_prepare(void) { this_cpu()->current->state = BLOCKED; }

void task_block_commit(void) {
    u64 f = arch_irq_save();
    schedule(false);
    arch_irq_restore(f);
}

void task_wake(struct task *t) {
    struct cpu *c = t->cpu;
    u64 f = arch_irq_save();
    spin_lock(&c->rq_lock);
    if (t->state != BLOCKED) { spin_unlock(&c->rq_lock); arch_irq_restore(f); return; }
    t->state = READY;
    bool still_there = (c->current == t) || t->on_cpu;
    if (still_there && c->current != t) c->pending_wake = t;   // se está yendo: la encola su núcleo
    spin_unlock(&c->rq_lock);
    if (!still_there) enqueue(c, t);
    arch_irq_restore(f);
}

// Traspaso directo (L4): la tarea actual se bloquea y la CPU salta YA a
// "t" sin pasar por las colas. Si "t" aún no se ha ido del todo de otro
// núcleo, se hace un despertar normal.
void task_block_and_handoff(struct task *t) {
    u64 f = arch_irq_save();
    struct cpu *me = this_cpu();
    struct cpu *tc = t->cpu;
    bool direct = false;
    spin_lock(&tc->rq_lock);
    if (t->state == BLOCKED && !t->on_cpu && tc->current != t) { t->state = READY; direct = true; }
    spin_unlock(&tc->rq_lock);
    if (direct) {
        t->cpu = me;
        me->handoff = t;
        me->handoffs++;
    } else task_wake(t);
    schedule(false);
    arch_irq_restore(f);
}

struct proc *task_proc(void) { return this_cpu()->current->proc; }

void task_set_proc(struct proc *p) {
    u64 f = arch_irq_save();
    struct cpu *c = this_cpu();
    c->current->proc = p;
    arch_switch_space(p->root, p->asid);
    arch_set_kstack(c->current->stack_top);
    arch_irq_restore(f);
}

void task_yield(void) {
    u64 f = arch_irq_save();
    schedule(true);
    arch_irq_restore(f);
}

void task_sleep(u64 ms) {
    u64 f = arch_irq_save();
    struct cpu *c = this_cpu();
    struct task *t = c->current;
    t->wake_ns = arch_time_ns() + ms * 1000000ull;
    t->state = SLEEPING;
    struct task **pp = &c->sleepers;                  // lista ordenada
    while (*pp && (*pp)->wake_ns <= t->wake_ns) pp = &(*pp)->next;
    t->next = *pp; *pp = t;
    schedule(true);
    arch_irq_restore(f);
}

void task_exit(void) {
    arch_irq_save();
    struct cpu *c = this_cpu();
    c->current->state = DEAD;
    c->zombie = c->current;           // su pila se libera desde la siguiente tarea
    schedule(true);
    for (;;) { }
}

void sched_init_cpu(struct cpu *c) {
    struct task *idle = kmalloc(sizeof *idle);
    *idle = (struct task){ .state = RUNNING, .prio = PRIO_MAX, .name = "idle",
                           .cpu = c, .pinned = true };
    c->idle = c->current = idle;
}

void sched_start(void) {
    struct cpu *c = this_cpu();
    for (;;) {
        u64 f = arch_irq_save();
        schedule(true);               // ¿hay algo (propio o robado)?
        c->idle_now = true;
        if (!c->ready_mask && !c->need_resched) {
            u64 t0 = arch_time_ns();
            c->idle_since = t0;
            arch_wait();                                        // dormir de verdad
            c->idle_since = 0;
            c->idle_ns += arch_time_ns() - t0;                  // para el % de uso de CPU
        }
        c->idle_now = false;
        arch_irq_restore(f);
    }
}

u64 sched_total(int what) {
    u64 s = 0;
    for (u32 i = 0; i < cpu_count; i++)
        s += what == 0 ? cpus[i].switches : what == 1 ? cpus[i].timer_irqs :
             what == 2 ? cpus[i].steals : cpus[i].handoffs;
    return s;
}
