// Bega OS — BegaFS: sistema de archivos en memoria para la Terminal y la app Archivos.
// Creado por Arnau.
//
// Carpetas y archivos de texto en un árbol (nodos con su padre). Vive en la memoria de la
// interfaz: es rápido y no necesita disco, pero se borra al apagar. Cuando Bega tenga
// controlador de disco, este mismo árbol se guardará en él.
#include "fs.h"
// Los archivos se tocan desde la interfaz y desde el hilo del navegador: escribir, crear y guardar van con cerrojo
static bega_lock_t FSL;

static struct fnode N[FS_MAXN];
static int root = -1, home = -1;
static int dirty; int fs_set[8];          // ajustes guardados junto a los archivos
static int fs_load(void);
static char *pool; static int pool_used, pool_max;
static void mcpy(void *d, const void *s, u64 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
static int mcmp_(const void *a, const void *b, int n) { const u8 *x = a, *y = b; for (int i = 0; i < n; i++) if (x[i] != y[i]) return 1; return 0; }

static int eqs(const char *a, const char *b) { return !ustrcmp_(a, b); }
static int lowc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int cmpn(const char *a, const char *b) {                  // orden sin mayúsculas
    while (*a && lowc((u8)*a) == lowc((u8)*b)) { a++; b++; }
    return lowc((u8)*a) - lowc((u8)*b);
}
// Memoria de los archivos: trozos de 4 MiB que se piden según hace falta (hasta 96 MiB en total)
static long pool_total;
static char *palloc(int n) {
    n = (n + 15) & ~15;
    if (!pool || pool_used + n > pool_max) {
        long want = n > (4 << 20) ? n : (4 << 20);
        if (pool_total + want > (96l << 20)) return 0;
        char *p = ui_alloc((u64)want); if (!p) return 0;
        pool = p; pool_max = (int)want; pool_used = 0; pool_total += want;
    }
    char *p = pool + pool_used; pool_used += n; return p;
}
static int new_node(const char *name, int parent, int dir) {
    for (int i = 0; i < FS_MAXN; i++) if (!N[i].used) {
        struct fnode *f = &N[i];
        f->used = 1; f->dir = dir; f->parent = parent; f->data = 0; f->size = f->cap = 0;
        ustrcpy(f->name, name, FS_NAME); f->mtime = ui_now_secs(); dirty = 1;
        return i;
    }
    return -1;
}
static int child(int dir, const char *name) {
    for (int i = 0; i < FS_MAXN; i++) if (N[i].used && N[i].parent == dir && eqs(N[i].name, name)) return i;
    return -1;
}
static void put_file(int dir, const char *name, const char *text) {
    int f = new_node(name, dir, 0); if (f >= 0) fs_write(f, text, ustrlen(text), 0);
}
void fs_init(const char *user) {
    if (root >= 0) return;
    if (fs_load()) return;                      // había archivos guardados en el disco
    root = new_node("", -1, 1);
    int h = new_node("home", root, 1);
    char u[FS_NAME]; int k = 0;
    for (; user[k] && k < FS_NAME - 1; k++) u[k] = (char)lowc((u8)user[k]);
    u[k] = 0; if (!k) ustrcpy(u, "usuario", FS_NAME);
    home = new_node(u, h, 1);
    int docs = new_node("Documentos", home, 1);
    new_node("Descargas", home, 1);
    new_node("Imágenes", home, 1);
    new_node("Música", home, 1);
    int sys = new_node("sistema", root, 1);
    put_file(home, "bienvenida.txt",
        "¡Bienvenido a Bega!\n\n"
        "Esta es tu carpeta personal. Prueba en la Terminal:\n"
        "  ls            ver lo que hay\n"
        "  cd Documentos entrar en una carpeta\n"
        "  eco hola > nota.txt   crear un archivo con texto\n"
        "  cat nota.txt  leerlo\n\n"
        "Si Bega tiene un disco, todo se guarda solo y sigue ahí al reiniciar.\n");
    put_file(docs, "ideas.txt", "Ideas para Bega:\n- Guardar los archivos en disco\n- Reproducir vídeo\n");
    put_file(sys, "version.txt", "Bega OS - creado por Arnau\n");
    put_file(sys, "LEEME.txt", "La carpeta /sistema es de solo lectura para tus programas.\n");
}
int fs_root(void) { return root; }
void fs_set_user(const char *user) {                       // carpeta personal de quien entra
    if (root < 0) return;
    int h = fs_lookup(root, "home"); if (h < 0) h = new_node("home", root, 1);
    char u[FS_NAME]; int k = 0;
    for (; user[k] && k < FS_NAME - 1; k++) u[k] = (char)lowc((u8)user[k]);
    u[k] = 0; if (!k) return;
    int d = fs_lookup(h, u);
    if (d < 0) {
        d = new_node(u, h, 1); if (d < 0) return;
        new_node("Documentos", d, 1); new_node("Descargas", d, 1); new_node("Imágenes", d, 1); new_node("Música", d, 1);
        put_file(d, "bienvenida.txt", "¡Bienvenido a Bega!\n\nEsta es tu carpeta personal: solo tú la ves al entrar con tu usuario.\n");
        dirty = 1;
    }
    home = d;
}
int fs_home(void) { return home; }
struct fnode *fs_node(int i) { return i >= 0 && i < FS_MAXN && N[i].used ? &N[i] : 0; }

// Recorre una ruta ("/a/b", "a/b", "..", "~/x") desde cwd
int fs_lookup(int cwd, const char *p) {
    int cur = cwd < 0 ? root : cwd;
    if (*p == '/') { cur = root; p++; }
    else if (*p == '~') { cur = home; p++; if (*p == '/') p++; }
    while (*p) {
        char part[FS_NAME]; int k = 0;
        while (*p && *p != '/' && k < FS_NAME - 1) part[k++] = *p++;
        part[k] = 0; while (*p == '/') p++;
        if (!k || eqs(part, ".")) continue;
        if (eqs(part, "..")) { if (N[cur].parent >= 0) cur = N[cur].parent; continue; }
        if (!N[cur].dir) return -1;
        cur = child(cur, part);
        if (cur < 0) return -1;
    }
    return cur;
}
int fs_split(int cwd, const char *path, int *parent, char *leaf) {
    char dir[256]; int n = ustrlen(path);
    while (n > 1 && path[n - 1] == '/') n--;
    int s = n; while (s > 0 && path[s - 1] != '/') s--;
    int k = 0; for (int i = s; i < n && k < FS_NAME - 1; i++) leaf[k++] = path[i]; leaf[k] = 0;
    if (s == 0) { *parent = cwd < 0 ? root : cwd; }
    else { int m = s < 255 ? s : 255; for (int i = 0; i < m; i++) dir[i] = path[i]; dir[m] = 0; *parent = fs_lookup(cwd, dir); }
    return *parent >= 0 && N[*parent].dir && leaf[0] && !eqs(leaf, ".") && !eqs(leaf, "..");
}
static int read_only(int node) {                                  // /sistema y lo que contiene
    for (int i = node; i >= 0; i = N[i].parent) if (N[i].parent == root && eqs(N[i].name, "sistema")) return 1;
    return 0;
}
static int fs_create_(int cwd, const char *path, int dir, int *err);
int fs_create(int cwd, const char *path, int dir, int *err) { bega_lock(&FSL); int r = fs_create_(cwd, path, dir, err); bega_unlock(&FSL); return r; }
static int fs_create_(int cwd, const char *path, int dir, int *err) {
    int par; char leaf[FS_NAME]; *err = 0;
    if (!fs_split(cwd, path, &par, leaf)) { *err = 1; return -1; }
    int c = child(par, leaf);
    if (c >= 0) { if (N[c].dir != dir) *err = 2; return c; }
    if (read_only(par)) { *err = 3; return -1; }
    c = new_node(leaf, par, dir);
    if (c < 0) *err = 4;
    return c;
}
static int fs_write_(int node, const char *data, int n, int append);
int fs_write(int node, const char *data, int n, int append) { bega_lock(&FSL); int r = fs_write_(node, data, n, append); bega_unlock(&FSL); return r; }
static int fs_write_(int node, const char *data, int n, int append) {
    struct fnode *f = fs_node(node); if (!f || f->dir) return -1;
    int need = (append ? f->size : 0) + n;
    if (need + 1 > f->cap) {
        int cap = need + 1 < 256 ? 256 : (need + 1) * 3 / 2;
        char *d = palloc(cap); if (!d) return -1;
        if (append && f->size) mcpy(d, f->data, (u64)f->size);
        f->data = d; f->cap = cap;
    }
    int at = append ? f->size : 0;
    mcpy(f->data + at, data, (u64)n); f->size = at + n; f->data[f->size] = 0;
    f->mtime = ui_now_secs(); dirty = 1;
    return 0;
}
int fs_remove(int node, int rec) {
    if (node == root || node == home || node < 0 || read_only(node) || N[node].parent == root) return -2;
    if (N[node].dir) {
        for (int i = 0; i < FS_MAXN; i++) if (N[i].used && N[i].parent == node) {
            if (!rec) return -1;
            int r = fs_remove(i, 1); if (r) return r;
        }
    }
    N[node].used = 0; dirty = 1;
    return 0;
}
int fs_move(int node, int np, const char *name) {
    if (node == root || node == home || read_only(node) || read_only(np) || N[node].parent == root) return -2;
    for (int i = np; i >= 0; i = N[i].parent) if (i == node) return -3;          // dentro de sí misma
    if (child(np, name) >= 0) return -1;
    N[node].parent = np; ustrcpy(N[node].name, name, FS_NAME); N[node].mtime = ui_now_secs(); dirty = 1;
    return 0;
}
int fs_copy(int node, int np, const char *name) {
    if (read_only(np)) return -2;
    if (N[node].dir) for (int i = np; i >= 0; i = N[i].parent) if (i == node) return -3;   // una carpeta dentro de sí misma
    if (child(np, name) >= 0) return -1;
    int c = new_node(name, np, N[node].dir); if (c < 0) return -4;
    if (!N[node].dir) { if (N[node].size) fs_write(c, N[node].data, N[node].size, 0); return 0; }
    for (int i = 0; i < FS_MAXN; i++) if (N[i].used && N[i].parent == node && i != c) fs_copy(i, c, N[i].name);
    return 0;
}
int fs_children(int dir, int *out, int max) {
    int n = 0;
    for (int i = 0; i < FS_MAXN && n < max; i++) if (N[i].used && N[i].parent == dir) out[n++] = i;
    for (int i = 1; i < n; i++) {                                    // ordenar: carpetas, luego nombre
        int v = out[i], j = i - 1;
        while (j >= 0 && ((N[out[j]].dir < N[v].dir) || (N[out[j]].dir == N[v].dir && cmpn(N[out[j]].name, N[v].name) > 0))) { out[j + 1] = out[j]; j--; }
        out[j + 1] = v;
    }
    return n;
}
void fs_path(int node, char *out, int max) {
    int chain[32], n = 0;
    for (int i = node; i >= 0 && i != root && n < 32; i = N[i].parent) chain[n++] = i;
    out[0] = 0;
    if (!n) { ustrcpy(out, "/", max); return; }
    while (n--) { ustrcat(out, "/", max); ustrcat(out, N[chain[n]].name, max); }
}
int fs_count(int *files, int *dirs, int *bytes) {
    *files = *dirs = *bytes = 0;
    for (int i = 0; i < FS_MAXN; i++) if (N[i].used) { if (N[i].dir) (*dirs)++; else { (*files)++; *bytes += N[i].size; } }
    return pool_used;
}

// ======================= Guardar en el disco =======================
// Formato BegaFS en disco (todo en bytes, vale para sectores de 512 o 4096):
//   byte 0        "BEGADISK" + versión: marca de disco de Bega
//   1 MiB y 9 MiB dos copias ("ranuras") de hasta 8 MiB cada una. Se escribe siempre en la
//                 ranura más vieja y su cabecera al final: si se va la luz a mitad, la otra
//                 copia sigue intacta. Cabecera: "BEGAFS01", generación, longitud, suma.
//   Contenido:    ajustes, y luego cada carpeta/archivo (índice, padre, tipo, nombre, datos).
static struct bega_disk_info di; static int disk_state = -1;      // -1 sin mirar, 0 no hay, 1 sí
static u64 gen; static int slot;
static u8 *dbuf; static int dbuf_max, dbuf_have;   // dbuf_max: lo más que puede llegar a medir; dbuf_have: lo pedido
// El búfer del disco crece cuando hace falta (antes se pedían 95 MiB al arrancar, y eso se notaba)
static int dbuf_need(u32 n) {
    if ((long)n + 4096 <= dbuf_have) return 1;
    if ((long)n + 4096 > dbuf_max) return 0;
    long want = dbuf_have * 2; if (want < (long)n + 4096) want = (long)n + 4096; if (want < (4 << 20)) want = 4 << 20; if (want > dbuf_max) want = dbuf_max;
    u8 *b = ui_alloc((u64)want); if (!b) return 0;
    for (int i = 0; i < 4096 && i < dbuf_have; i++) b[i] = dbuf[i];
    dbuf = b; dbuf_have = (int)want; return 1;
}
static u32 fs_packed_size(void) { u32 p = 36; for (int i = 0; i < FS_MAXN; i++) if (N[i].used) p += 12 + (u32)ustrlen(N[i].name) + (N[i].dir ? 0 : (u32)N[i].size); return p; }
static u32 SLOT_BYTES = 8u << 20;                 // discos de 256 MiB o más: 96 MiB por copia
static u64 slot_lba(int s) { return (u64)((1u << 20) + (u32)s * SLOT_BYTES) / di.secsize; }
static u32 fsum(const u8 *p, u32 n) { u32 h = 2166136261u; for (u32 i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
static void w32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u32 r32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static int disk_ready(void) {
    if (disk_state >= 0) return disk_state;
    disk_state = 0;
    if (bega_disk_info(H_DISK, &di) < 0 || !di.present || di.secsize < 512 || di.secsize > 4096) return 0;
    if (di.sectors * di.secsize < (32u << 20)) return 0;                // menos de 32 MiB: no
    if ((u64)di.sectors * di.secsize >= (256ull << 20)) SLOT_BYTES = 96u << 20;
    if (!dbuf) { dbuf_max = (int)(SLOT_BYTES <= (8u << 20) ? (6u << 20) : SLOT_BYTES - (1u << 20)); dbuf_have = 64 << 10; dbuf = ui_alloc((u64)dbuf_have); }
    if (!dbuf) return 0;
    disk_state = 1;
    return 1;
}
int fs_disk_status(char *out, int max) {           // texto para Ajustes / Archivos
    if (!disk_ready()) { ustrcpy(out, "Sin disco: los archivos se borran al apagar.", max); return 0; }
    char n[24]; ustrcpy(out, "Disco ", max); ustrcat(out, di.model[0] ? di.model : "NVMe", max); ustrcat(out, ", ", max);
    ustrcat(out, itoa_u(n, di.sectors * di.secsize >> 20), max); ustrcat(out, " MiB", max);
    ustrcat(out, di.writable ? ": se guarda todo" : ": tiene otros datos, solo lectura", max);
    return di.writable ? 2 : 1;
}
static int dread(u64 lba, u8 *b, u64 n) { while (n) { u64 k = n > 2048 ? 2048 : n; if (bega_disk_read(H_DISK, lba, b, k) < 0) return -1; lba += k; b += k * di.secsize; n -= k; } return 0; }
static int dwrite(u64 lba, const u8 *b, u64 n) { while (n) { u64 k = n > 2048 ? 2048 : n; if (bega_disk_write(H_DISK, lba, b, k) < 0) return -1; lba += k; b += k * di.secsize; n -= k; } return 0; }
static int fs_unpack(const u8 *b, u32 blen, int with_set) {    // de bytes al árbol (al arrancar o al restaurar una copia)
    if (blen < 36 || mcmp_(b, "SET1", 4)) return 0;
    char hn[FS_NAME]; hn[0] = 0; if (home >= 0 && N[home].used) ustrcpy(hn, N[home].name, FS_NAME);
    for (int i = 0; i < FS_MAXN; i++) N[i].used = 0;
    if (with_set) for (int i = 0; i < 8; i++) fs_set[i] = (int)r32(b + 4 + 4 * i);
    u32 p = 36; root = home = -1;
    while (p + 12 <= blen) {
        int idx = (int)(r32(b + p) & 0xFFFF), par = (int)(r32(b + p) >> 16) - 1, dir = b[p + 4], nl = b[p + 5];
        u32 sz = r32(b + p + 8); p += 12;
        if (idx >= FS_MAXN || nl >= FS_NAME || p + nl + sz > blen) break;
        struct fnode *f = &N[idx];
        f->used = 1; f->dir = dir; f->parent = par; f->data = 0; f->size = f->cap = 0; f->mtime = 0;
        mcpy(f->name, b + p, (u64)nl); f->name[nl] = 0; p += nl;
        if (sz) { f->cap = (int)sz + 1 < 256 ? 256 : (int)sz + 1; f->data = palloc(f->cap); if (f->data) { mcpy(f->data, b + p, sz); f->size = (int)sz; f->data[sz] = 0; } }
        p += sz;
        if (par < 0) root = idx;
    }
    if (root < 0) return 0;
    for (int i = 0; i < FS_MAXN; i++) if (N[i].used && N[i].parent >= 0 && N[N[i].parent].parent == root && !ustrcmp_(N[N[i].parent].name, "home") && (!hn[0] || !ustrcmp_(N[i].name, hn))) { home = i; break; }
    if (home < 0) for (int i = 0; i < FS_MAXN; i++) if (N[i].used && N[i].parent >= 0 && N[N[i].parent].parent == root && !ustrcmp_(N[N[i].parent].name, "home")) { home = i; break; }
    if (home < 0) home = root;
    return 1;
}
static int fs_load(void) {
    if (!disk_ready()) return 0;
    if (bega_disk_read(H_DISK, 0, dbuf, 1) < 0 || mcmp_(dbuf, "BEGADISK", 8)) return 0;
    u64 best = 0; int bs = -1; u32 blen = 0, bsum = 0;
    for (int s = 0; s < 2; s++) {
        if (bega_disk_read(H_DISK, slot_lba(s), dbuf, 1) < 0 || mcmp_(dbuf, "BEGAFS01", 8)) continue;
        u64 g = (u64)r32(dbuf + 8) | (u64)r32(dbuf + 12) << 32; u32 len = r32(dbuf + 16);
        if (len > (u32)dbuf_max - 512 || g <= best) continue;
        best = g; bs = s; blen = len; bsum = r32(dbuf + 20);
    }
    if (bs < 0) return 0;
    u64 secs = (blen + di.secsize - 1) / di.secsize;
    if (!dbuf_need((u32)(secs * di.secsize))) return 0;
    if (dread(slot_lba(bs) + 1, dbuf, secs) < 0 || fsum(dbuf, blen) != bsum) return 0;
    if (!fs_unpack(dbuf, blen, 1)) return 0;
    gen = best; slot = bs ^ 1; dirty = 0;
    return 1;
}
static u32 fs_pack(u8 *b, u32 max) {                           // el árbol entero en bytes (0 si no cabe)
    u32 p = 0;
    mcpy(b, "SET1", 4); for (int i = 0; i < 8; i++) w32(b + 4 + 4 * i, (u32)fs_set[i]); p = 36;
    for (int i = 0; i < FS_MAXN; i++) if (N[i].used) {
        struct fnode *f = &N[i]; int nl = ustrlen(f->name); u32 sz = f->dir ? 0 : (u32)f->size;
        if (p + 12 + (u32)nl + sz > max) return 0;
        w32(b + p, (u32)i | (u32)(f->parent + 1) << 16); b[p + 4] = (u8)f->dir; b[p + 5] = (u8)nl; b[p + 6] = b[p + 7] = 0; w32(b + p + 8, sz); p += 12;
        mcpy(b + p, f->name, (u64)nl); p += (u32)nl;
        if (sz) { mcpy(b + p, f->data, sz); p += sz; }
    }
    return p;
}
static int fs_save_(void);
int fs_save(void) { bega_lock(&FSL); int r = fs_save_(); bega_unlock(&FSL); return r; }
static int fs_save_(void) {
    if (!disk_ready() || !di.writable || root < 0) return -1;
    if (!dbuf_need(fs_packed_size() + 8192)) return -2;
    u8 *b = dbuf + 0; u32 p = fs_pack(b, (u32)dbuf_have - 4096);   // contenido (la cabecera va aparte)
    if (!p) return -2;                                           // no cabe
    u32 secs = (p + di.secsize - 1) / di.secsize;
    for (u32 i = p; i < secs * di.secsize; i++) b[i] = 0;
    // marca de disco (solo la primera vez)
    static int marked;
    if (!marked) {
        static u8 sb[4096]; for (int i = 0; i < 4096; i++) sb[i] = 0;
        mcpy(sb, "BEGADISK", 8); w32(sb + 8, 1); mcpy(sb + 16, "Bega OS - creado por Arnau", 26);
        if (bega_disk_read(H_DISK, 0, sb, 1) >= 0 && mcmp_(sb, "BEGADISK", 8)) {
            for (int i = 0; i < 4096; i++) sb[i] = 0;
            mcpy(sb, "BEGADISK", 8); w32(sb + 8, 1); mcpy(sb + 16, "Bega OS - creado por Arnau", 26);
            if (bega_disk_write(H_DISK, 0, sb, 1) < 0) return -3;
        }
        marked = 1;
    }
    if (dwrite(slot_lba(slot) + 1, b, secs) < 0) return -3;
    static u8 hd[4096]; for (int i = 0; i < 4096; i++) hd[i] = 0;
    gen++;
    mcpy(hd, "BEGAFS01", 8); w32(hd + 8, (u32)gen); w32(hd + 12, (u32)(gen >> 32)); w32(hd + 16, p); w32(hd + 20, fsum(b, p));
    if (bega_disk_write(H_DISK, slot_lba(slot), hd, 1) < 0) return -3;
    slot ^= 1; dirty = 0;
    return 0;
}
void fs_mark_dirty(void) { dirty = 1; }

// ======================= Copias de seguridad (1.23) =======================
// Detrás de las dos ranuras de trabajo hay hasta 7 ranuras de copia, del mismo tamaño. Cada una:
//   sector 0  "BEGACP01", hora (segundos), longitud, suma, nº de archivos, bytes de archivos
//   sector 1… el árbol entero, en el mismo formato que la ranura de trabajo
// Una copia nueva va a la ranura libre o a la más vieja. Restaurar comprueba la suma antes de tocar nada.
static u64 bk_lba(int k) { return (u64)((1u << 20) + 2ull * SLOT_BYTES + (u64)k * SLOT_BYTES) / di.secsize; }
int fs_backup_slots(void) {
    if (!disk_ready() || !di.writable) return 0;
    u64 start = (1u << 20) + 2ull * SLOT_BYTES, total = (u64)di.sectors * di.secsize;
    if (total <= start) return 0;
    u64 n = (total - start) / SLOT_BYTES; return n > FS_NBACK ? FS_NBACK : (int)n;
}
int fs_backup_list(struct fs_backup *out) {                   // las copias que hay, de la más nueva a la más vieja
    int ns = fs_backup_slots(), n = 0; static u8 hb[4096];
    bega_lock(&FSL);
    for (int k = 0; k < ns; k++) {
        if (bega_disk_read(H_DISK, bk_lba(k), hb, 1) < 0 || mcmp_(hb, "BEGACP01", 8)) continue;
        struct fs_backup *b = &out[n++]; b->slot = k; b->time = (u64)r32(hb + 8) | (u64)r32(hb + 12) << 32;
        b->len = r32(hb + 16); b->files = (int)r32(hb + 24); b->bytes = r32(hb + 28);
    }
    bega_unlock(&FSL);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && out[j].time > out[j - 1].time; j--) { struct fs_backup t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}
int fs_backup_make(int avoid) {                               // hacer una copia ahora. avoid: ranura que no se puede pisar (-1 ninguna)
    int ns = fs_backup_slots(); if (!ns) return -1;
    struct fs_backup L[FS_NBACK]; int n = fs_backup_list(L);
    int used[FS_NBACK] = { 0 }; for (int i = 0; i < n; i++) used[L[i].slot] = 1;
    int k = -1; for (int i = 0; i < ns; i++) if (!used[i] && i != avoid) { k = i; break; }
    if (k < 0) for (int i = n - 1; i >= 0; i--) if (L[i].slot != avoid) { k = L[i].slot; break; }   // la más vieja
    if (k < 0) return -1;
    bega_lock(&FSL);
    if (!dbuf_need(fs_packed_size() + 8192)) { bega_unlock(&FSL); return -2; }
    u32 p = fs_pack(dbuf, (u32)dbuf_have - 4096); if (!p || p > SLOT_BYTES - 4096) { bega_unlock(&FSL); return -2; }
    int files = 0; u32 bytes = 0; for (int i = 0; i < FS_MAXN; i++) if (N[i].used && !N[i].dir && N[i].name[0] != '.') { files++; bytes += (u32)N[i].size; }
    u32 secs = (p + di.secsize - 1) / di.secsize; for (u32 i = p; i < secs * di.secsize; i++) dbuf[i] = 0;
    static u8 hd[4096]; for (int i = 0; i < 4096; i++) hd[i] = 0;
    int r = 0;
    if (bega_disk_write(H_DISK, bk_lba(k), hd, 1) < 0) r = -3;          // primero se anula la vieja: nunca queda una a medias
    if (!r && dwrite(bk_lba(k) + 1, dbuf, secs) < 0) r = -3;
    u64 t = ui_now_secs();
    mcpy(hd, "BEGACP01", 8); w32(hd + 8, (u32)t); w32(hd + 12, (u32)(t >> 32)); w32(hd + 16, p); w32(hd + 20, fsum(dbuf, p)); w32(hd + 24, (u32)files); w32(hd + 28, bytes);
    if (!r && bega_disk_write(H_DISK, bk_lba(k), hd, 1) < 0) r = -3;
    bega_unlock(&FSL);
    return r;
}
static int bk_read(int k, u32 *len) {                         // leer una copia a dbuf y comprobarla (con el cerrojo puesto)
    static u8 hb[4096];
    if (k < 0 || k >= fs_backup_slots()) return 0;
    if (bega_disk_read(H_DISK, bk_lba(k), hb, 1) < 0 || mcmp_(hb, "BEGACP01", 8)) return 0;
    u32 l = r32(hb + 16), sum = r32(hb + 20); if (l > (u32)dbuf_max - 512 || l > SLOT_BYTES) return 0;
    if (!dbuf_need(l + di.secsize)) return 0;
    if (dread(bk_lba(k) + 1, dbuf, (l + di.secsize - 1) / di.secsize) < 0 || fsum(dbuf, l) != sum) return 0;
    *len = l; return 1;
}
int fs_backup_files(int k, char (*paths)[FS_PATHMAX], int *sizes, int max) {   // qué archivos hay en una copia (rutas completas)
    bega_lock(&FSL); u32 l; if (!bk_read(k, &l)) { bega_unlock(&FSL); return -1; }
    static short par[FS_MAXN]; static char nm[FS_MAXN][FS_NAME]; static char isd[FS_MAXN], has[FS_MAXN]; static int sz[FS_MAXN];
    for (int i = 0; i < FS_MAXN; i++) has[i] = 0;
    u32 p = 36;
    while (p + 12 <= l) {
        int idx = (int)(r32(dbuf + p) & 0xFFFF), pa = (int)(r32(dbuf + p) >> 16) - 1, nl = dbuf[p + 5]; u32 z = r32(dbuf + p + 8);
        if (idx >= FS_MAXN || nl >= FS_NAME || p + 12 + nl + z > l) break;
        has[idx] = 1; par[idx] = (short)pa; isd[idx] = (char)dbuf[p + 4]; sz[idx] = (int)z; mcpy(nm[idx], dbuf + p + 12, (u64)nl); nm[idx][nl] = 0;
        p += 12 + nl + z;
    }
    bega_unlock(&FSL);
    int n = 0;
    for (int i = 0; i < FS_MAXN && n < max; i++) if (has[i] && !isd[i] && nm[i][0] != '.') {     // los ocultos (.ajustes…) no se listan
        int chain[32], c = 0, j = i; while (j >= 0 && j < FS_MAXN && has[j] && par[j] >= 0 && c < 32) { chain[c++] = j; j = par[j]; }
        char *o = paths[n]; o[0] = 0; for (int q = c - 1; q >= 0; q--) { ustrcat(o, "/", FS_PATHMAX); ustrcat(o, nm[chain[q]], FS_PATHMAX); }
        if (sizes) sizes[n] = sz[i]; n++;
    }
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && cmpn(paths[j], paths[j - 1]) < 0; j--) {   // en orden
        char t[FS_PATHMAX]; ustrcpy(t, paths[j], FS_PATHMAX); ustrcpy(paths[j], paths[j - 1], FS_PATHMAX); ustrcpy(paths[j - 1], t, FS_PATHMAX);
        if (sizes) { int z = sizes[j]; sizes[j] = sizes[j - 1]; sizes[j - 1] = z; } }
    return n;
}
int fs_backup_restore_all(int k) {                            // volver a como estaba todo. Antes guarda el estado de ahora
    if (!fs_backup_slots()) return -1;
    { u32 l; bega_lock(&FSL); int ok = bk_read(k, &l); bega_unlock(&FSL); if (!ok) return -2; }
    fs_backup_make(k);                                        // «antes de restaurar» (sin pisar la que vamos a usar)
    bega_lock(&FSL); u32 l; int r = -2;
    if (bk_read(k, &l)) { int keep[8]; for (int i = 0; i < 8; i++) keep[i] = fs_set[i];
        r = fs_unpack(dbuf, l, 0) ? 0 : -2; for (int i = 0; i < 8; i++) fs_set[i] = keep[i]; }
    bega_unlock(&FSL);
    if (!r) { dirty = 1; fs_save(); }
    return r;
}
int fs_backup_restore_file(int k, const char *path, char *got, int gmax) {   // recuperar un archivo suelto; got: dónde quedó
    bega_lock(&FSL); u32 l; if (!bk_read(k, &l)) { bega_unlock(&FSL); return -2; }
    static short par[FS_MAXN]; static char nm[FS_MAXN][FS_NAME]; static char has[FS_MAXN]; static u32 off[FS_MAXN], sz[FS_MAXN];
    for (int i = 0; i < FS_MAXN; i++) has[i] = 0;
    u32 p = 36;
    while (p + 12 <= l) {
        int idx = (int)(r32(dbuf + p) & 0xFFFF), pa = (int)(r32(dbuf + p) >> 16) - 1, nl = dbuf[p + 5]; u32 z = r32(dbuf + p + 8);
        if (idx >= FS_MAXN || nl >= FS_NAME || p + 12 + nl + z > l) break;
        has[idx] = 1; par[idx] = (short)pa; mcpy(nm[idx], dbuf + p + 12, (u64)nl); nm[idx][nl] = 0; off[idx] = p + 12 + nl; sz[idx] = z;
        p += 12 + nl + z;
    }
    int hit = -1;
    for (int i = 0; i < FS_MAXN && hit < 0; i++) if (has[i]) {
        char o[FS_PATHMAX]; int chain[32], c = 0, j = i; while (j >= 0 && j < FS_MAXN && has[j] && par[j] >= 0 && c < 32) { chain[c++] = j; j = par[j]; }
        o[0] = 0; for (int q = c - 1; q >= 0; q--) { ustrcat(o, "/", FS_PATHMAX); ustrcat(o, nm[chain[q]], FS_PATHMAX); }
        if (eqs(o, path)) hit = i;
    }
    if (hit < 0) { bega_unlock(&FSL); return -3; }
    // las carpetas que falten, se crean; si el archivo existe, el recuperado va al lado con otro nombre
    char dir[FS_PATHMAX], leaf[FS_NAME]; ustrcpy(dir, path, FS_PATHMAX); int e = ustrlen(dir); while (e > 0 && dir[e - 1] != '/') e--;
    ustrcpy(leaf, dir + e, FS_NAME); dir[e > 1 ? e - 1 : 1] = 0;
    int d = root; char part[FS_NAME]; int q = 1;
    while (dir[q - 1] && dir[q]) { int z = 0; while (dir[q] && dir[q] != '/') { if (z < FS_NAME - 1) part[z++] = dir[q]; q++; } part[z] = 0; if (dir[q] == '/') q++;
        if (!z) break; int c = child(d, part); if (c < 0) c = new_node(part, d, 1); if (c < 0) { bega_unlock(&FSL); return -4; } d = c; }
    char name[FS_NAME]; ustrcpy(name, leaf, FS_NAME);
    if (child(d, name) >= 0) {
        char base[FS_NAME], ext[16]; ustrcpy(base, leaf, FS_NAME); ext[0] = 0; int dt = ustrlen(base); while (dt > 0 && base[dt - 1] != '.') dt--;
        if (dt > 1 && ustrlen(base) - dt < 12) { ustrcpy(ext, base + dt - 1, 16); base[dt - 1] = 0; }
        for (int v = 1; v < 50; v++) { char nb[8]; ustrcpy(name, base, FS_NAME); ustrcat(name, v == 1 ? " (recuperado)" : " (recuperado ", FS_NAME);
            if (v > 1) { ustrcat(name, itoa_u(nb, (u64)v), FS_NAME); ustrcat(name, ")", FS_NAME); } ustrcat(name, ext, FS_NAME); if (child(d, name) < 0) break; }
    }
    int f = new_node(name, d, 0); int r = -4;
    if (f >= 0) r = fs_write_(f, (const char *)dbuf + off[hit], (int)sz[hit], 0);
    if (got) { got[0] = 0; char t[FS_PATHMAX]; int pc[32], c = 0, j = f; while (j >= 0 && N[j].parent >= 0 && c < 32) { pc[c++] = j; j = N[j].parent; }
        for (int i = c - 1; i >= 0; i--) { ustrcat(got, "/", gmax); ustrcat(got, N[pc[i]].name, gmax); } (void)t; }
    bega_unlock(&FSL);
    return r;
}
int fs_backup_delete(int k) {
    if (k < 0 || k >= fs_backup_slots()) return -1;
    static u8 hd[4096]; for (int i = 0; i < 4096; i++) hd[i] = 0;
    bega_lock(&FSL); int r = bega_disk_write(H_DISK, bk_lba(k), hd, 1) < 0 ? -3 : 0; bega_unlock(&FSL); return r;
}
void fs_tick(void) { if (dirty && root >= 0) fs_save(); }

// ---- Ajustes con nombre: ~/.ajustes, una línea «clave=número» por ajuste ----
static int cfg_file(int create) { int h = fs_home(), e, f = fs_lookup(h, ".ajustes"); if (f < 0 && create) f = fs_create(h, ".ajustes", 0, &e); return f; }
static int cfg_find(struct fnode *f, const char *key, int *ls, int *le) {
    int kl = 0; while (key[kl]) kl++;
    for (int i = 0; i < f->size; ) { int j = i; while (j < f->size && f->data[j] != '\n') j++;
        if (j - i > kl && f->data[i + kl] == '=') { int k = 0; while (k < kl && f->data[i + k] == key[k]) k++; if (k == kl) { *ls = i; *le = j; return 1; } }
        i = j + 1; }
    return 0;
}
int cfg_get(const char *key, int def) {
    int fn = cfg_file(0); if (fn < 0) return def; struct fnode *f = &N[fn]; int a, b;
    if (!f->data || !cfg_find(f, key, &a, &b)) return def;
    int i = a; while (f->data[i] != '=') i++; i++; int neg = 0, v = 0; if (f->data[i] == '-') { neg = 1; i++; }
    while (i < b && f->data[i] >= '0' && f->data[i] <= '9') v = v * 10 + f->data[i++] - '0';
    return neg ? -v : v;
}
void cfg_set(const char *key, int v) {
    int fn = cfg_file(1); if (fn < 0) return; struct fnode *f = &N[fn];
    static char buf[2048]; int n = 0, a = -1, b = -1;
    if (f->data && cfg_find(f, key, &a, &b)) { for (int i = 0; i < a && n < 1900; i++) buf[n++] = f->data[i]; }
    else { for (int i = 0; f->data && i < f->size && n < 1900; i++) buf[n++] = f->data[i]; if (n && buf[n - 1] != '\n') buf[n++] = '\n'; }
    for (int i = 0; key[i] && n < 1950; i++) buf[n++] = key[i];
    buf[n++] = '='; if (v < 0) { buf[n++] = '-'; v = -v; }
    char d[12]; int k = 0; do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v); while (k) buf[n++] = d[--k];
    if (a >= 0) { buf[n++] = '\n'; for (int i = b + 1; i < f->size && n < 2040; i++) buf[n++] = f->data[i]; }
    else buf[n++] = '\n';
    fs_write(fn, buf, n, 0); fs_mark_dirty();
}
