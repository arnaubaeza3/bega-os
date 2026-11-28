// Bega OS — entrada (teclado, ratón, tableta). Creado por Arnau.
//
// Los drivers (PS/2, virtio-input...) llaman a input_report() con
// eventos en formato estándar (los mismos códigos que Linux/virtio:
// así un mismo programa entiende cualquier teclado). Los eventos se
// guardan en un anillo y una tarea del kernel los manda, en lotes, por
// un canal al programa que tenga el permiso de recibirlos (la interfaz).
#include "bega.h"

#define RING 256
static struct input_event ring[RING];
static u32 head, tail;
static spinlock_t lock;
static struct waitq waiters;
static struct object *out;            // nuestro extremo del canal
static u64 dropped;

void input_report(u16 type, u16 code, i32 value) {
    u64 f = arch_irq_save();
    spin_lock(&lock);
    if (head - tail < RING) ring[head++ % RING] = (struct input_event){ type, code, value };
    else dropped++;                    // anillo lleno: mejor perder que bloquear una IRQ
    struct task *w = waitq_pop(&waiters);
    spin_unlock(&lock);
    arch_irq_restore(f);
    if (w) task_wake(w);
}

static void input_task(void *arg) {
    (void)arg;
    struct input_event batch[16];
    for (;;) {
        u64 f = arch_irq_save();
        spin_lock(&lock);
        u32 n = 0;
        while (tail != head && n < 16) batch[n++] = ring[tail++ % RING];
        if (n == 0) {                  // nada: dormir hasta el próximo evento
            task_block_prepare();
            waitq_push(&waiters, task_current());
            spin_unlock(&lock);
            task_block_commit();
            arch_irq_restore(f);
            continue;
        }
        spin_unlock(&lock);
        arch_irq_restore(f);
        if (out) channel_kernel_send(out, batch, n * sizeof batch[0]);
    }
}

// Crea el canal de entrada y devuelve el extremo para el programa
struct object *input_connect(void) {
    struct object *user_end;
    out = channel_pair(&user_end);
    return user_end;
}

void input_init(void) {
    task_create("input", input_task, NULL, 1, ANY_CPU);
    pci_init();
    virtio_input_init();
}
