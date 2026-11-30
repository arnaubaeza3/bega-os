// Bega OS — kmain: punto de entrada común a todas las arquitecturas.
// Creado por Arnau.
#include "bega.h"
#include "limine.h"

// ================= Peticiones al bootloader (protocolo Limine) =================
__attribute__((used, section(".limine_requests")))
static volatile u64 limine_base_revision[] = LIMINE_BASE_REVISION(3);
__attribute__((used, section(".limine_requests")))
volatile struct limine_framebuffer_request fb_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_bootloader_info_request boot_info = {
    .id = LIMINE_BOOTLOADER_INFO_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_mp_request mp_request = {
    .id = LIMINE_MP_REQUEST_ID, .revision = 0, .flags = 0 };
__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_cmdline_request cmdline_request = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID, .revision = 0 };
__attribute__((used, section(".limine_requests_start")))
static volatile u64 req_start[] = LIMINE_REQUESTS_START_MARKER;
__attribute__((used, section(".limine_requests_end")))
static volatile u64 req_end[] = LIMINE_REQUESTS_END_MARKER;

u64 hhdm_offset;
extern u64 __stack_chk_guard;

static const char *logo[] = {
    " ____                 ",
    "| __ )  ___  __ _  __ _ ",
    "|  _ \\ / _ \\/ _` |/ _` |",
    "| |_) |  __/ (_| | (_| |",
    "|____/ \\___|\\__, |\\__,_|",
    "            |___/   OS  ",
};

static void ok(const char *msg) {
    console_set_color(0x4ADE80); kprintf("[ OK ] ");
    console_set_color(0xE6E6E6); kprintf("%s", msg);
}

// ================= Pruebas de memoria =================
static void memory_selftest(void) {
    u64 pa = pmm_alloc(), va = 0xffffff7f00000000ull;
    if (!vmm_map(va, pa, VMM_WRITE)) kpanic("VMM: no se pudo mapear");
    if (vmm_translate(va + 0x123) != pa + 0x123) kpanic("VMM: traduccion incorrecta");
    *(volatile u64 *)va = 0xBE6A;
    if (*(volatile u64 *)phys_to_virt(pa) != 0xBE6A) kpanic("VMM: la pagina no apunta donde debe");
    pmm_free(vmm_unmap(va));
    ok(""); kprintf("Memoria virtual: tablas de 4 niveles OK\n");

    enum { N = 10000 };
    void **v = kmalloc(N * sizeof(void *));
    u64 t = arch_cycles();
    for (int i = 0; i < N; i++) v[i] = kmalloc(64);
    u64 t_alloc = arch_cycles() - t;
    for (int i = 0; i < N; i++) *(u64 *)v[i] = (u64)i;
    for (int i = 0; i < N; i++) if (*(u64 *)v[i] != (u64)i) kpanic("heap: datos corruptos");
    t = arch_cycles();
    for (int i = 0; i < N; i++) kfree(v[i]);
    u64 t_free = arch_cycles() - t;
    void *again = kmalloc(64);
    if (again != v[N - 1]) kpanic("heap: no reutiliza memoria liberada");
    kfree(again);
    kfree(v);
    ok(""); kprintf("Heap por nucleo: kmalloc %u, kfree %u ciclos/op (sin cerrojos)\n",
                    t_alloc / N, t_free / N);
}

// ================= Pruebas de seguridad (make TEST=n) =================
// Provocan a propósito el fallo que cada protección debe atrapar.
#ifndef BEGA_TEST
#define BEGA_TEST 0
#endif
__attribute__((noinline)) static u64 recurse(u64 n) {
    volatile u8 buf[512];
    buf[0] = (u8)n;
    return n == ~0ull ? 0 : recurse(n + 1) + buf[0];   // en la práctica, desborda la pila
}
__attribute__((noinline)) static void smash(volatile int i) {
    volatile char buf[16];
    for (int k = 0; k < 64 + i; k++) buf[k] = 'A';   // escribe fuera del array
}
static void security_test(void *arg) {
    (void)arg;
    task_sleep(300);
    if (BEGA_TEST == 1) { void *p = kmalloc(32); kfree(p); kfree(p); }
    if (BEGA_TEST == 2) recurse(0);
    if (BEGA_TEST == 3) smash(0);
    if (BEGA_TEST == 4) kfree((void *)0xffffff0000000123ull);
}

// ================= Tareas de demostración =================
static volatile bool bench_done;

static void monitor(void *arg) {
    (void)arg;
    u64 last = 0;
    for (;;) {
        task_sleep(1000);
        u64 s = arch_time_ns() / 1000000000ull, irqs = sched_total(1), d = irqs - last;
        last = irqs;
        char buf[64], *p = buf;
        for (const char *a = "uptime "; *a; ) *p++ = *a++;
        *p++ = '0' + s / 600 % 6; *p++ = '0' + s / 60 % 10; *p++ = ':';
        *p++ = '0' + s % 60 / 10; *p++ = '0' + s % 10;
        for (const char *a = "  nucleos "; *a; ) *p++ = *a++;
        *p++ = '0' + cpu_count / 10 % 10; *p++ = '0' + cpu_count % 10;
        for (const char *a = "  IRQ reloj/s "; *a; ) *p++ = *a++;
        char num[20]; int n = 0;
        do { num[n++] = '0' + d % 10; d /= 10; } while (d);
        while (n < 4) num[n++] = ' ';
        while (n) *p++ = num[--n];
        *p = 0;
        console_draw_at(console_cols() - 47, 0, buf, 0xFBBF24);
    }
}

static void echo(void *arg) { (void)arg; while (!bench_done) task_yield(); }

// Trabajo de cálculo "de verdad" (un hash), imposible de saltarse para el compilador
static volatile u64 work_left, work_sink;
static void worker(void *arg) {
    u64 h = (u64)arg + 1;
    for (u64 i = 0; i < 40000000; i++) h = (h ^ (h >> 29)) * 0xBF58476D1CE4E5B9ull + i;
    work_sink += h;
    __atomic_sub_fetch(&work_left, 1, __ATOMIC_SEQ_CST);
}
static u64 run_workers(u32 n) {
    work_left = n;
    u64 t = arch_time_ns();
    for (u32 i = 0; i < n; i++) task_create("calc", worker, (void *)(u64)i, 10, ANY_CPU);
    while (work_left) task_sleep(5);
    return arch_time_ns() - t;
}

// ================= Programas de usuario (etapa 6) =================
// Los programas viven FUERA del núcleo, en el paquete que trae el cargador.
static struct proc *spawnp(const char *name, const char *prog, struct handle *give, int n, u32 color) {
    u64 len;
    const u8 *elf = pkg_find(prog, &len);
    if (!elf) { kprintf("[FALLO] Falta el programa '%s' en el paquete\n", prog); return NULL; }
    return proc_spawn(name, elf, len, give, n, color);
}

static void launch_programs(void) {
    kprintf("\n[ -- ] Programas en MODO USUARIO (cada uno solo ve los handles que se le dan):\n");
    struct object *mem = obj_new(OBJ_MEMORY);
    mem->quota = 64 * 1024;                                   // 64 KiB para el intruso
    struct handle con = { &console_object, R_WRITE | R_DUP };
    struct handle give_hola[] = { con };
    struct handle give_intruso[] = { con, { mem, R_ALLOC } };
    struct handle give_bench[] = { con };

    spawnp("hola", "hola", give_hola, 1, 0x67E8F9);
    task_sleep(1100);
    spawnp("mudo", "mudo", NULL, 0, 0xFFFFFF);         // SIN ningun handle
    task_sleep(300);
    spawnp("intruso", "intruso", give_intruso, 2, 0xFBBF24);
    obj_put(mem);                                             // ya solo lo tiene el intruso
    task_sleep(800);
    spawnp("fpu", "fpu", give_bench, 1, 0xFBBF24);
    task_sleep(400);
    spawnp("privilegiado", "privilegiado", give_bench, 1, 0xFBBF24);
    task_sleep(400);
    spawnp("bench", "bench", give_bench, 1, 0xA78BFA);
    task_sleep(1500);

    // ---- Etapa 7: dos programas que se hablan por un canal ----
    kprintf("\n[ -- ] IPC: 'eco' (sin permiso de pantalla) y 'cliente' unidos por un canal:\n");
    struct object *end_b, *end_a = channel_pair(&end_b);
    struct object *mem2 = obj_new(OBJ_MEMORY);
    mem2->quota = 64 * 1024;
    struct handle give_eco[] = { { end_b, R_READ | R_WRITE } };
    struct handle give_cli[] = { { &console_object, R_WRITE | R_DUP | R_XFER }, { mem2, R_ALLOC },
                                 { end_a, R_READ | R_WRITE } };
    spawnp("eco", "eco", give_eco, 1, 0x34D399);
    spawnp("cliente", "cliente", give_cli, 3, 0x67E8F9);
    obj_put(end_a); obj_put(end_b); obj_put(mem2);           // ya solo los tienen ellos
    task_sleep(3000);
    ok(""); kprintf("Traspasos directos de CPU en el IPC: %u\n", sched_total(3));
    kprintf("\n  Etapa 7 completada: canales, permisos que viajan en mensajes y memoria compartida.\n");
    // ---- Etapa 8: teclado y ratón ----
    { extern int virtio_input_count(void);
      kprintf("\n[ -- ] Entrada (%u virtio, %u USB): pulsa teclas o mueve el raton (programa 'teclas'):\n",
              (u64)virtio_input_count(), (u64)xhci_count()); }
    struct handle give_teclas[] = { { input_connect(), R_READ }, { &console_object, R_WRITE } };
    spawnp("teclas", "teclas", give_teclas, 2, 0xF0ABFC);
    obj_put(give_teclas[0].obj);

}

// ================= Interfaz gráfica =================
u32 display_w, display_h, display_pitch;
extern volatile struct limine_framebuffer_request fb_request;
void ui_tick_start(void);

// El guardián: si la interfaz se cae (un fallo en una app, en una web...), el núcleo
// sigue vivo y la vuelve a arrancar en la pantalla de login. Tus archivos están en el
// disco y las sesiones no se heredan: hay que volver a entrar.
struct proc *ui_proc; volatile int ui_died;
extern u32 ui_restart_count;
static void spawn_ui(void) {
    struct limine_framebuffer *f = fb_request.response->framebuffers[0];
    // La pantalla es un VMO: memoria que la interfaz mapea y pinta directamente
    struct object *disp = vmo_from_phys((u64)f->address - hhdm_offset, f->pitch * f->height);
    struct object *mem = obj_new(OBJ_MEMORY);
    {   // interfaz + navegador con JavaScript: 448 MiB como mínimo y, si hay RAM, hasta la mitad (máx. 1,5 GiB)
        u64 half = pmm_total_pages() * PAGE_SIZE / 2;
        mem->quota = half > (1536ull << 20) ? (1536ull << 20) : half > (448ull << 20) ? half : (448ull << 20);
    }
    // Lo ÚNICO que recibe la interfaz antes del login:
    struct handle give[] = {
        { disp, R_MAP | R_WRITE },          // 0: pantalla
        { input_connect(), R_READ },        // 1: teclado y ratón
        { mem, R_ALLOC },                   // 2: memoria (con cuota)
        { session_keyring(), R_READ | R_WRITE },   // 3: canal con el llavero (login)
        { &console_object, R_WRITE },       // 4: registro (puerto serie)
        { obj_new(OBJ_NET), R_READ | R_WRITE },    // 5: red (navegador)
        { obj_new(OBJ_DISK), R_READ | R_WRITE },   // 6: disco (archivos y ajustes)
        { obj_new(OBJ_AUDIO), R_READ | R_WRITE },  // 7: sonido
    };
    ui_proc = spawnp("bega-ui", "ui", give, 8, 0xFFFFFF);
    obj_put(give[5].obj); obj_put(give[6].obj); obj_put(give[7].obj);
    for (int i = 0; i < 4; i++) obj_put(give[i].obj);
}
static void ui_guard(void *arg) {
    (void)arg;
    u64 recent[4] = { 0 };
    for (;;) {
        task_sleep(200);
        if (!ui_died) continue;
        ui_died = 0;
        u64 now = arch_time_ns();
        if (recent[0] && now - recent[0] < 60000000000ull) {          // 4 caídas en un minuto: algo grave, no insistir
            console_set_color(0xF87171); kprintf("[GUARD] la interfaz falla una y otra vez; no se vuelve a arrancar\n"); console_set_color(0xE6E6E6);
            return;
        }
        for (int i = 0; i < 3; i++) recent[i] = recent[i + 1];
        recent[3] = now;
        ui_restart_count++;
        console_set_color(0xFBBF24); kprintf("[GUARD] la interfaz se ha caido: se vuelve a arrancar (%u)\n", (u64)ui_restart_count); console_set_color(0xE6E6E6);
        task_sleep(300);
        spawn_ui();
    }
}
static void launch_ui(void) {
    struct limine_framebuffer *f = fb_request.response->framebuffers[0];
    display_w = (u32)f->width; display_h = (u32)f->height; display_pitch = (u32)f->pitch;
    session_mark_ui_start();
    spawn_ui();
    ui_tick_start();
    task_create("guardian", ui_guard, NULL, 6, ANY_CPU);
}

static void bench(void *arg) {
    (void)arg;
    // 1) cambio de contexto: bench y eco fijados en el núcleo 0
    enum { N = 20000 };
    u64 t0 = arch_time_ns(), c0 = arch_cycles();
    for (int i = 0; i < N; i++) task_yield();
    u64 ns = arch_time_ns() - t0, cyc = arch_cycles() - c0;
    bench_done = true;
    u64 per = ns * 10 / (2 * N);
    ok(""); kprintf("Cambio de contexto: %u.%u ns (%u ciclos/ticks)\n", per / 10, per % 10, cyc / (2 * N));

    // 2) escalado: el mismo trabajo con 1 tarea y con una por núcleo
    kprintf("[ -- ] Escalado multinucleo: 1 tarea de calculo vs %u en paralelo...\n", (u64)cpu_count);
    u64 t1 = run_workers(1);
    u64 tn = run_workers(cpu_count);
    u64 speed = t1 * cpu_count * 100 / tn;      // x100
    ok(""); kprintf("Con %u nucleos: %u.%ux de rendimiento (1 tarea %u ms, %u tareas %u ms)\n",
                    (u64)cpu_count, speed / 100, speed % 100 / 10, t1 / 1000000,
                    (u64)cpu_count, tn / 1000000);
    ok(""); kprintf("Robos de trabajo entre nucleos: %u\n", sched_total(2));
    launch_programs();
}

// ================= Arranque =================
// kmain no lleva protector de pila: cambia el valor secreto mientras corre.
__attribute__((no_stack_protector)) void kmain(void) {
    arch_init();
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) arch_halt();
    console_init();
    // Modo detallado: textos técnicos + todas las pruebas. Normal: pantalla de inicio.
    bool verbose = false;
    if (cmdline_request.response && cmdline_request.response->cmdline)
        for (const char *c = cmdline_request.response->cmdline; *c; c++)
            if (!memcmp(c, "detallado", 9)) verbose = true;
    if (!verbose) { console_set_quiet(true); splash_init(); }

    console_set_color(0x60A5FA);
    for (unsigned i = 0; i < sizeof logo / sizeof *logo; i++) kprintf("  %s\n", logo[i]);
    console_set_color(0xE6E6E6);
    kprintf("\n  Bega OS v%s - %s\n", BEGA_VERSION, arch_name());
    console_set_color(0x9CA3AF); kprintf("  Creado por %s\n\n", BEGA_AUTHOR);
    console_set_color(0xE6E6E6);

    if (boot_info.response)
        kprintf("[ -- ] Cargado por %s %s\n", boot_info.response->name, boot_info.response->version);

    // ---- Memoria ----
    if (!memmap_request.response || !hhdm_request.response) kpanic("Sin mapa de memoria");
    hhdm_offset = hhdm_request.response->offset;
    const char *why = arch_paging_check();
    if (why) kpanic(why);
    pmm_init(memmap_request.response);
    vmm_init_kernel_half();
    splash_progress(20);
    ok(""); kprintf("Memoria fisica: %u MiB libres de %u MiB\n",
                    pmm_free_pages() * PAGE_SIZE >> 20, pmm_total_pages() * PAGE_SIZE >> 20);

    // ---- Núcleo 0 completo: per-CPU, TSS, protecciones ----
    cpus[0].self = &cpus[0];
    arch_cpu_init(&cpus[0]);
    __stack_chk_guard = arch_random();          // secreto distinto en cada arranque
    heap_init();
    memory_selftest();
    {
        u32 n = pkg_init();
        if (n) kprintf("[ OK ] Paquete de programas: %u programas (%u KiB), fuera del nucleo\n", n, (u32)(pkg_bytes() >> 10));
        else kprintf("[ !! ] No se encontro el paquete de programas (bega-*.pkg)\n");
    }
    splash_progress(35);
    sched_init_cpu(&cpus[0]);
    arch_breakpoint();

    // ---- Interrupciones, reloj y resto de núcleos ----
    if (rsdp_request.response) acpi_init((u64)rsdp_request.response->address);
    bool timer = arch_timer_init();
    splash_progress(50);
    if (!timer) kprintf("[ !! ] Sin controlador de interrupciones: un solo nucleo, cooperativo\n");
    if (timer) smp_init(mp_request.response);
    splash_progress(70);
    input_init();                               // virtio-input (PCI) + tarea de entrada
    arch_input_init();                          // PS/2 en x86
    { extern int virtio_input_count(void);
      ok(""); kprintf("Entrada: %u virtio-input, %u USB (xHCI)%s\n", (u64)virtio_input_count(),
                      (u64)xhci_count(), arch_name()[0] == 'x' ? " + PS/2" : ""); }
    disk_init();                                // disco NVMe
    audio_init();                               // sonido HD Audio
    net_init();                                 // tarjeta de red + pila TCP/IP
    if (net_nic_name()) { ok(""); kprintf("Red: %s, pila TCP/IP propia (DHCP, DNS, TCP)\n", net_nic_name()); }
    else kprintf("[ -- ] Red: no hay tarjeta compatible (e1000/e1000e)\n");
    ok(""); kprintf("%u nucleos en marcha, colas por nucleo + robo de trabajo, sin tick\n",
                    (u64)cpu_count);
    ok(""); kprintf("Protecciones: %s, canario de pila, pilas con guarda, heap verificado\n",
                    arch_security_report());

    splash_progress(90);
    if (BEGA_TEST) task_create("test", security_test, NULL, 1, ANY_CPU);
    else if (verbose) {
        task_create("monitor", monitor, NULL, 0, ANY_CPU);
        task_create("bench", bench, NULL, 2, 0);
        task_create("eco", echo, NULL, 2, 0);
    } else {
        splash_progress(100);
        launch_ui();
    }
    sched_start();                              // kmain pasa a ser la tarea ociosa del núcleo 0
}
