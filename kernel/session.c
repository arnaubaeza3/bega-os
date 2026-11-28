// Bega OS — sesión: login, información del sistema y energía. Creado por Arnau.
//
// "EL LOGIN ENTREGA LAS LLAVES"
// La interfaz arranca SIN permisos de sesión: puede dibujar la pantalla de
// login y leer el teclado, y nada más. Envía usuario + contraseña al
// "llavero" (esta tarea del kernel) por un canal. Solo si son correctos,
// el llavero le responde con los handles de la sesión DENTRO del mensaje:
// el de información del sistema y el de apagar/reiniciar. Sin login no hay
// nada que robar, porque esos permisos todavía no existen en la interfaz.
#include "bega.h"
#include "credentials.h"

void sha256(const void *data, u64 len, u8 out[32]);
void kdf(const u8 *salt, u32 saltlen, const char *pw, u32 pwlen, u32 iters, u8 out[32]);
bool ct_equal(const u8 *a, const u8 *b, u32 n);

static struct object *keyring_end;
static u64 ui_start_ns;
volatile u32 live_procs;

#include "limine.h"
// Hora del firmware en el arranque (UEFI GetTime / reloj de la BIOS): existe
// en cualquier máquina, también en VMware, Parallels o un PC real.
__attribute__((used, section(".limine_requests")))
static volatile struct limine_date_at_boot_request date_request = {
    .id = LIMINE_DATE_AT_BOOT_REQUEST_ID, .revision = 0 };

static u64 boot_epoch; static int fw_local;    // fw_local: el firmware ya da la hora LOCAL
void session_mark_ui_start(void) {
    ui_start_ns = arch_time_ns();
    u64 e = arch_rtc_epoch();                                // reloj propio de la máquina, si lo conocemos
    if (e) boot_epoch = e - ui_start_ns / 1000000000ull;     // hora real del "instante 0"
    else if (date_request.response && date_request.response->timestamp > 0)
        boot_epoch = (u64)date_request.response->timestamp, fw_local = 1;  // si no, la del firmware (UEFI suele guardarla en hora local)
}

// Un "tic" por segundo para la interfaz (reloj, monitor). Va por el mismo
// canal que el teclado: la interfaz solo tiene que esperar en un sitio.
static void ui_tick(void *arg) {
    (void)arg;
    for (;;) { task_sleep(1000); input_report(0x20, 0, 0); }
}
void ui_tick_start(void) { task_create("ui-tick", ui_tick, NULL, 4, ANY_CPU); }

static void keyring_task(void *arg) {
    (void)arg;
    char req[256];
    u32 fails = 0;
    for (;;) {
        long n = channel_kernel_recv(keyring_end, req, sizeof req - 1);
        if (n < 0) return;                         // la interfaz ha cerrado el canal
        req[n] = 0;
        const char *user = req, *pw = req;
        while (*pw && pw < req + n) pw++;
        if (pw < req + n) pw++;                    // "usuario\0contraseña"
        u32 pwlen = (u32)(req + n - pw);
        u8 h[32];
        kdf(CRED_SALT, 16, pw, pwlen, CRED_ITERS, h);
        bool ok = ct_equal(h, CRED_HASH, 32);
        // el nombre se compara sin distinguir mayúsculas
        const char *a = user, *b = CRED_USER;
        for (; *a && *b; a++, b++) if ((*a | 0x20) != (*b | 0x20)) ok = false;
        if (*a || *b) ok = false;
        memset(req, 0, sizeof req);                // borrar la contraseña de la memoria
        if (ok) {
            fails = 0;
            struct handle keys[2] = {
                { obj_new(OBJ_SYSINFO), R_READ },
                { obj_new(OBJ_POWER),   R_WRITE },
            };
            channel_kernel_send_h(keyring_end, "OK", 2, keys, 2);
        } else {
            // Cada fallo seguido duplica la espera: 0,5 s, 1 s, 2 s... hasta 8 s.
            // Adivinar por fuerza bruta se vuelve inviable.
            u32 wait = 500u << (fails < 4 ? fails : 4);
            fails++;
            task_sleep(wait);
            char msg[8] = "NO";
            channel_kernel_send(keyring_end, msg, 2);
        }
    }
}

struct object *session_keyring(void) {
    struct object *ui_end;
    keyring_end = channel_pair(&ui_end);
    task_create("llavero", keyring_task, NULL, 3, ANY_CPU);
    return ui_end;
}

// ---------------- Información del sistema ----------------
long sys_info(struct proc *p, u64 h, u64 buf) {
    if (h >= MAX_HANDLES || !p->handles[h].obj) return E_BADHANDLE;
    struct object *o = p->handles[h].obj;
    struct bega_info info;
    memset(&info, 0, sizeof info);
    // Sin el permiso de sistema, solo se ve lo básico de la pantalla
    if (o->type == OBJ_SYSINFO) {
        if (!(p->handles[h].rights & R_READ)) return E_DENIED;
        info.ncpu = cpu_count;
        info.nproc = live_procs;
        info.uptime_ns = arch_time_ns();
        info.boot_ns = ui_start_ns;
        info.mem_total = pmm_total_pages() * PAGE_SIZE;
        info.mem_free = pmm_free_pages() * PAGE_SIZE;
        info.switches = sched_total(0);
        info.irqs = sched_total(1);
        for (u32 i = 0; i < cpu_count && i < 16; i++) {
            // Sin tick, un núcleo dormido no actualiza nada hasta que despierta:
            // sumamos también el sueño en curso.
            u64 since = cpus[i].idle_since, now = arch_time_ns();
            info.idle_ns[i] = cpus[i].idle_ns + (since && now > since ? now - since : 0);
        }
        const char *u = CRED_USER;
        for (int i = 0; u[i] && i < 31; i++) info.user[i] = u[i];
    } else if (o->type != OBJ_VMO) return E_BADHANDLE;
    const char *v = BEGA_VERSION, *ar = arch_name();
    for (int i = 0; v[i] && i < 15; i++) info.version[i] = v[i];
    for (int i = 0; ar[i] && i < 23; i++) info.arch[i] = ar[i];
    info.fb_w = display_w; info.fb_h = display_h; info.fb_pitch = display_pitch;
    info.epoch = boot_epoch; info.tz_min = fw_local ? 0 : BEGA_TZ_MIN;      // la hora no es secreta
    { const char *d = input_devices_text(); u32 i = 0;
      for (; d[i] && i < sizeof info.devices - 1; i++) info.devices[i] = d[i];
      info.devices[i] = 0; }
    return user_copy_out(p, buf, &info, sizeof info) ? 0 : E_FAULT;
}

long sys_power(struct proc *p, u64 h, u64 mode) {
    if (h >= MAX_HANDLES || !p->handles[h].obj || p->handles[h].obj->type != OBJ_POWER) return E_BADHANDLE;
    if (!(p->handles[h].rights & R_WRITE)) return E_DENIED;
    arch_power(mode == 1);
    return 0;
}
