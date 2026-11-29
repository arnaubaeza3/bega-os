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

// Más usuarios (además del de fábrica). La interfaz los guarda en el disco y se los
// vuelve a dar al llavero en cada arranque, ANTES del primer login. Crear o borrar uno
// exige la contraseña del administrador (el usuario de fábrica).
#define NUSERS 8
static struct { char name[32]; u8 salt[16], hash[32]; int used; } users[NUSERS];
static int logged_once;
u32 ui_restart_count;                                  // veces que el guardián ha relanzado la interfaz
static bool same_name(const char *a, const char *b) { for (; *a && *b; a++, b++) if ((*a | 0x20) != (*b | 0x20)) return false; return !*a && !*b; }
static bool admin_ok(const char *pw, u32 len) { u8 h[32]; kdf(CRED_SALT, 16, pw, len, CRED_ITERS, h); bool r = ct_equal(h, CRED_HASH, 32); memset(h, 0, 32); return r; }
static int user_find(const char *n) { for (int i = 0; i < NUSERS; i++) if (users[i].used && same_name(users[i].name, n)) return i; return -1; }
static void keyring_admin(char *req, long n) {             // [1][orden] ...
    char op = req[1]; char *p = req + 2, *end = req + n;
    char out[64]; out[0] = 'N'; out[1] = 'O'; long ol = 2;
    if (op == 'R') { out[0] = 'R'; out[1] = (char)(ui_restart_count > 255 ? 255 : ui_restart_count); }   // ¿se ha relanzado la interfaz?
    else if (op == 'L' && logged_once) {                     // tras relanzar la interfaz: solo confirmar los que ya conoce
        char *nm = p; while (p < end && *p) p++; p++;
        int k = end - p >= 48 ? user_find(nm) : -1;
        if (k >= 0 && !memcmp(users[k].salt, p, 16) && !memcmp(users[k].hash, p + 16, 32)) { out[0] = 'O'; out[1] = 'K'; }
    } else if (op == 'L') {                                  // LOAD: nombre\0 sal(16) hash(32)
        char *nm = p; while (p < end && *p) p++; p++;
        if (end - p >= 48 && p - nm > 1 && p - nm <= 32 && !same_name(nm, CRED_USER)) {
            int k = user_find(nm); if (k < 0) for (int i = 0; i < NUSERS; i++) if (!users[i].used) { k = i; break; }
            if (k >= 0) { memset(&users[k], 0, sizeof users[k]); memcpy(users[k].name, nm, (u64)(p - nm)); memcpy(users[k].salt, p, 16); memcpy(users[k].hash, p + 16, 32); users[k].used = 1; out[0] = 'O'; out[1] = 'K'; }
        }
    } else if (op == 'A' || op == 'D') {                     // ADD/DEL: clave_admin\0 nombre\0 [clave]
        char *ap = p; while (p < end && *p) p++; u32 al = (u32)(p - ap); p++;
        char *nm = p; while (p < end && *p) p++; u32 nl = (u32)(p - nm); p++;
        char *pw = p; u32 pl = p < end ? (u32)(end - p) : 0;
        if (nl >= 1 && nl < 32 && admin_ok(ap, al) && !same_name(nm, CRED_USER)) {
            int k = user_find(nm);
            if (op == 'D') { if (k >= 0) { memset(&users[k], 0, sizeof users[k]); out[0] = 'O'; out[1] = 'K'; } }
            else if (pl >= 1) {
                if (k < 0) for (int i = 0; i < NUSERS; i++) if (!users[i].used) { k = i; break; }
                if (k >= 0) {
                    u64 seed[4] = { arch_random(), arch_time_ns(), arch_random(), (u64)k };
                    u8 sh[32]; sha256(seed, sizeof seed, sh);
                    memset(&users[k], 0, sizeof users[k]); memcpy(users[k].name, nm, nl); memcpy(users[k].salt, sh, 16);
                    kdf(users[k].salt, 16, pw, pl, CRED_ITERS, users[k].hash); users[k].used = 1;
                    out[0] = 'O'; out[1] = 'K'; memcpy(out + 2, users[k].salt, 16); memcpy(out + 18, users[k].hash, 32); ol = 50;
                }
            }
        }
    }
    memset(req, 0, (u64)n);
    channel_kernel_send(keyring_end, out, (u64)ol);
}
static void keyring_task(void *arg) {
    (void)arg;
    char req[256];
    u32 fails = 0;
    for (;;) {
        long n = channel_kernel_recv(keyring_end, req, sizeof req - 1);
        if (n < 0) return;                         // la interfaz ha cerrado el canal
        req[n] = 0;
        if (n >= 2 && req[0] == 1) { keyring_admin(req, n); continue; }
        const char *user = req, *pw = req;
        while (*pw && pw < req + n) pw++;
        if (pw < req + n) pw++;                    // "usuario\0contraseña"
        u32 pwlen = (u32)(req + n - pw);
        u8 h[32];
        kdf(CRED_SALT, 16, pw, pwlen, CRED_ITERS, h);
        bool ok = ct_equal(h, CRED_HASH, 32);
        // el nombre se compara sin distinguir mayúsculas
        if (!same_name(user, CRED_USER)) {                  // ¿otro usuario?
            int k = user_find(user); ok = false;
            if (k >= 0) { kdf(users[k].salt, 16, pw, pwlen, CRED_ITERS, h); ok = ct_equal(h, users[k].hash, 32); }
        }
        memset(h, 0, 32);
        if (ok) logged_once = 1;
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
