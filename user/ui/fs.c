// Bega OS — BegaFS: sistema de archivos en memoria para la Terminal y la app Archivos.
// Creado por Arnau.
//
// Carpetas y archivos de texto en un árbol (nodos con su padre). Vive en la memoria de la
// interfaz: es rápido y no necesita disco, pero se borra al apagar. Cuando Bega tenga
// controlador de disco, este mismo árbol se guardará en él.
#include "fs.h"

static struct fnode N[FS_MAXN];
static int root = -1, home = -1;
static char *pool; static int pool_used, pool_max;
static void mcpy(void *d, const void *s, u64 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }

static int eqs(const char *a, const char *b) { return !ustrcmp_(a, b); }
static int lowc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int cmpn(const char *a, const char *b) {                  // orden sin mayúsculas
    while (*a && lowc((u8)*a) == lowc((u8)*b)) { a++; b++; }
    return lowc((u8)*a) - lowc((u8)*b);
}
static char *palloc(int n) {
    if (!pool) { pool_max = 4 << 20; pool = ui_alloc((u64)pool_max); if (!pool) return 0; }
    n = (n + 15) & ~15;
    if (pool_used + n > pool_max) return 0;
    char *p = pool + pool_used; pool_used += n; return p;
}
static int new_node(const char *name, int parent, int dir) {
    for (int i = 0; i < FS_MAXN; i++) if (!N[i].used) {
        struct fnode *f = &N[i];
        f->used = 1; f->dir = dir; f->parent = parent; f->data = 0; f->size = f->cap = 0;
        ustrcpy(f->name, name, FS_NAME); f->mtime = ui_now_secs();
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
    root = new_node("", -1, 1);
    int h = new_node("home", root, 1);
    char u[FS_NAME]; int k = 0;
    for (; user[k] && k < FS_NAME - 1; k++) u[k] = (char)lowc((u8)user[k]);
    u[k] = 0; if (!k) ustrcpy(u, "usuario", FS_NAME);
    home = new_node(u, h, 1);
    int docs = new_node("Documentos", home, 1);
    new_node("Descargas", home, 1);
    new_node("Imágenes", home, 1);
    int sys = new_node("sistema", root, 1);
    put_file(home, "bienvenida.txt",
        "¡Bienvenido a Bega!\n\n"
        "Esta es tu carpeta personal. Prueba en la Terminal:\n"
        "  ls            ver lo que hay\n"
        "  cd Documentos entrar en una carpeta\n"
        "  eco hola > nota.txt   crear un archivo con texto\n"
        "  cat nota.txt  leerlo\n\n"
        "Ojo: de momento los archivos viven en la memoria y se borran al apagar.\n");
    put_file(docs, "ideas.txt", "Ideas para Bega:\n- Guardar los archivos en disco\n- Reproducir vídeo\n");
    put_file(sys, "version.txt", "Bega OS - creado por Arnau\n");
    put_file(sys, "LEEME.txt", "La carpeta /sistema es de solo lectura para tus programas.\n");
}
int fs_root(void) { return root; }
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
int fs_create(int cwd, const char *path, int dir, int *err) {
    int par; char leaf[FS_NAME]; *err = 0;
    if (!fs_split(cwd, path, &par, leaf)) { *err = 1; return -1; }
    int c = child(par, leaf);
    if (c >= 0) { if (N[c].dir != dir) *err = 2; return c; }
    if (read_only(par)) { *err = 3; return -1; }
    c = new_node(leaf, par, dir);
    if (c < 0) *err = 4;
    return c;
}
int fs_write(int node, const char *data, int n, int append) {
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
    f->mtime = ui_now_secs();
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
    N[node].used = 0;
    return 0;
}
int fs_move(int node, int np, const char *name) {
    if (node == root || node == home || read_only(node) || read_only(np) || N[node].parent == root) return -2;
    for (int i = np; i >= 0; i = N[i].parent) if (i == node) return -3;          // dentro de sí misma
    if (child(np, name) >= 0) return -1;
    N[node].parent = np; ustrcpy(N[node].name, name, FS_NAME); N[node].mtime = ui_now_secs();
    return 0;
}
int fs_copy(int node, int np, const char *name) {
    if (read_only(np)) return -2;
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
