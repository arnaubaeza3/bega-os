// Bega OS — sistema de archivos en memoria (BegaFS). Creado por Arnau.
#ifndef BEGA_FS_H
#define BEGA_FS_H
#include "ui.h"

#define FS_NAME 48
#define FS_MAXN 512
struct fnode {
    char name[FS_NAME];
    int parent, dir, used;          // parent: índice del padre (-1 en la raíz)
    char *data; int size, cap;      // contenido de los archivos
    u64 mtime;                      // segundos desde el encendido en que cambió
};
void fs_init(const char *user);
int  fs_root(void);
int  fs_home(void);
void fs_set_user(const char *user);                      // cambiar la carpeta personal (varios usuarios)
struct fnode *fs_node(int i);
int  fs_lookup(int cwd, const char *path);                 // -1 si no existe
int  fs_create(int cwd, const char *path, int dir, int *err); // devuelve el nodo (o el que ya había)
int  fs_write(int node, const char *data, int n, int append);
int  fs_remove(int node, int recursive);                   // 0 ok, -1 carpeta no vacía, -2 no se puede
int  fs_move(int node, int newparent, const char *newname);
int  fs_copy(int node, int newparent, const char *newname);
int  fs_children(int dir, int *out, int max);              // ordenados: carpetas primero, por nombre
void fs_path(int node, char *out, int max);
int  fs_split(int cwd, const char *path, int *parent, char *leaf);   // padre existente + último nombre
int  fs_count(int *files, int *dirs, int *bytes);
// Disco: los archivos y los ajustes se guardan solos (fs_tick, cada segundo, si algo cambió)
extern int fs_set[8];                 // 0: fondo de pantalla + 1, 1: widgets (1 apagados) + 1
int  fs_disk_status(char *out, int max);
int  fs_save(void);
void fs_mark_dirty(void);
void fs_tick(void);
int  cfg_get(const char *key, int def);     // ajustes con nombre en ~/.ajustes
void cfg_set(const char *key, int v);
// Copias de seguridad en el disco (1.23)
#define FS_NBACK 7
#define FS_PATHMAX 160
struct fs_backup { int slot, files; u64 time; u32 len, bytes; };
int  fs_backup_slots(void);                                 // cuántas caben (0 sin disco)
int  fs_backup_list(struct fs_backup *out);                 // de la más nueva a la más vieja
int  fs_backup_make(int avoid);                             // 0 bien
int  fs_backup_files(int k, char (*paths)[FS_PATHMAX], int *sizes, int max);
int  fs_backup_restore_all(int k);
int  fs_backup_restore_file(int k, const char *path, char *got, int gmax);
int  fs_backup_delete(int k);
#endif
