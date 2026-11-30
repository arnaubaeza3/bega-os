// Bega OS — WebAssembly: intérprete propio. Creado por Arnau.
//
// El módulo se lee entero (tipos, funciones, memoria, tablas, globales, segmentos)
// y cada función se traduce, la primera vez que se llama, a una lista de
// instrucciones ya decodificadas con los saltos resueltos. Así el bucle del
// intérprete no tiene que leer LEB128 ni buscar el final de cada bloque.
#ifndef BEGA_WASM_H
#define BEGA_WASM_H
#include <stdint.h>
#include <stddef.h>

enum { WV_I32 = 0x7F, WV_I64 = 0x7E, WV_F32 = 0x7D, WV_F64 = 0x7C, WV_V128 = 0x7B, WV_FUNCREF = 0x70, WV_EXTERNREF = 0x6F };
enum { WK_FUNC = 0, WK_TABLE = 1, WK_MEM = 2, WK_GLOBAL = 3, WK_TAG = 4 };

typedef struct WType { uint32_t np, nr; uint8_t *p, *r; } WType;

typedef struct WImport { char *mod, *name; uint8_t kind; uint32_t type; uint8_t vt, mut; uint32_t min, max; int hasmax; } WImport;
typedef struct WExport { char *name; uint8_t kind; uint32_t idx; } WExport;
typedef struct WCustom { char *name; const uint8_t *p; uint32_t n; } WCustom;

struct WInst; struct WModule;
typedef struct WFuncInst {
    struct WInst *inst;          // dueña (NULL si es una función del anfitrión, p. ej. JavaScript)
    uint32_t idx;                // índice dentro del módulo de la dueña
    WType *type;
    void *host;                  // función del anfitrión
    void *jsobj;                 // objeto JS que la representa (lo usa el enlace con QuickJS)
} WFuncInst;

typedef struct WMem { uint8_t *data; uint64_t size; uint32_t pages, max; int hasmax; void *jsbuf; void *owner_js; } WMem;
typedef struct WTable { WFuncInst **e; uint32_t n, max; int hasmax; uint8_t et; } WTable;
typedef struct WGlobal { uint64_t v; uint8_t vt, mut; } WGlobal;

typedef struct WModule WModule;
typedef struct WInst WInst;

// El anfitrión: llamar a una función importada (args/res en celdas de 64 bits). 0 = bien; si no, error (excepción de JS pendiente).
typedef int (*WHostCall)(WFuncInst *f, const uint64_t *args, uint64_t *res, void *ud);
// ¿hay que cortar? (bucles infinitos): se pregunta de vez en cuando
typedef int (*WShouldStop)(void *ud);

WModule *wasm_parse(const uint8_t *bytes, size_t n, char *err, int errmax);   // NULL si no es válido
void     wasm_module_free(WModule *m);
uint32_t wasm_nimports(WModule *m); WImport *wasm_import(WModule *m, uint32_t i);
uint32_t wasm_nexports(WModule *m); WExport *wasm_export(WModule *m, uint32_t i);
uint32_t wasm_ncustoms(WModule *m); WCustom *wasm_custom(WModule *m, uint32_t i);
WType   *wasm_functype(WModule *m, uint32_t typeidx);
WType   *wasm_func_type_of(WModule *m, uint32_t funcidx);   // tipo de la función nº funcidx (importadas incluidas)
uint8_t  wasm_global_vt(WModule *m, uint32_t gidx, uint8_t *mut);

// Importaciones ya resueltas por el anfitrión, en el orden del módulo
typedef struct WImportVal { WFuncInst *func; WMem *mem; WTable *table; WGlobal *global; } WImportVal;
WInst   *wasm_instantiate(WModule *m, WImportVal *imports, WHostCall hc, WShouldStop ss, void *ud, char *err, int errmax);
int      wasm_run_start(WInst *in, char *err, int errmax);    // ejecuta la función start (si hay); 0 bien, 1 trampa, 2 excepción del anfitrión
WFuncInst *wasm_inst_func(WInst *in, uint32_t idx);
WMem    *wasm_inst_mem(WInst *in, uint32_t idx);
WTable  *wasm_inst_table(WInst *in, uint32_t idx);
WGlobal *wasm_inst_global(WInst *in, uint32_t idx);

// Llamar a una función (de wasm o del anfitrión). 0 bien, 1 trampa (mensaje en err), 2 excepción del anfitrión.
int wasm_call(WFuncInst *f, const uint64_t *args, uint64_t *res, char *err, int errmax);

WMem    *wasm_mem_new(uint32_t pages, uint32_t max, int hasmax);
int64_t  wasm_mem_grow(WMem *m, uint32_t delta);     // páginas anteriores o -1
extern void (*wasm_grow_hook)(WMem *m);            // se llama antes de agrandar (la memoria puede moverse)
WTable  *wasm_table_new(uint32_t n, uint32_t max, int hasmax, uint8_t et);
int64_t  wasm_table_grow(WTable *t, uint32_t delta, WFuncInst *init);
WFuncInst *wasm_host_func(WType *t, void *host);     // función del anfitrión con ese tipo (el tipo se copia)
WType   *wasm_type_new(const uint8_t *p, uint32_t np, const uint8_t *r, uint32_t nr);
int      wasm_type_eq(const WType *a, const WType *b);

// Para soltar todo al cambiar de página
void wasm_free_all(void);
#endif
