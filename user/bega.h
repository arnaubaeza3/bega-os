// Bega OS — biblioteca para programas de usuario. Creado por Arnau.
// Los programas NO pueden tocar el hardware ni la memoria del kernel:
// solo pueden pedir cosas al kernel con estas llamadas al sistema, y
// solo sobre los objetos de los que tienen un handle.
#ifndef BEGA_USER_H
#define BEGA_USER_H

typedef unsigned long u64;
typedef long i64;

enum { SYS_EXIT = 0, SYS_WRITE, SYS_SLEEP, SYS_YIELD, SYS_TIME,
       SYS_MEM_ALLOC, SYS_HANDLE_DUP, SYS_HANDLE_CLOSE };
#define E_BADHANDLE (-1)
#define E_DENIED    (-2)
#define E_QUOTA     (-3)
#define E_FAULT     (-4)
#define R_READ  1
#define R_WRITE 2
#define R_DUP   4
#define R_ALLOC 8

// Convención de arranque: qué handles da el kernel y en qué posición
#define H_CONSOLE 0
#define H_MEMORY  1

static inline i64 sc(i64 n, i64 a0, i64 a1, i64 a2) {
#if defined(__x86_64__)
    register i64 r10 __asm__("r10") = 0;
    __asm__ volatile("syscall" : "+a"(n), "+D"(a0), "+S"(a1), "+d"(a2), "+r"(r10)
                     :: "rcx", "r11", "r8", "r9", "memory");
    return n;
#else
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return x0;
#endif
}

static inline __attribute__((noreturn)) void bega_exit(i64 code) { sc(SYS_EXIT, code, 0, 0); for (;;) {} }
static inline i64 bega_write(i64 h, const char *s, u64 n) { return sc(SYS_WRITE, h, (i64)s, (i64)n); }
static inline void bega_sleep(u64 ms) { sc(SYS_SLEEP, (i64)ms, 0, 0); }
static inline u64 bega_time(void) { return (u64)sc(SYS_TIME, 0, 0, 0); }
static inline i64 bega_mem_alloc(i64 h, u64 size) { return sc(SYS_MEM_ALLOC, h, (i64)size, 0); }
static inline i64 bega_handle_dup(i64 h, u64 rights) { return sc(SYS_HANDLE_DUP, h, (i64)rights, 0); }

// --- utilidades ---
static inline u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static inline i64 print(const char *s) { return bega_write(H_CONSOLE, s, slen(s)); }
static inline char *fmt_int(char *end, i64 v) {   // escribe hacia atrás
    int neg = v < 0; u64 u = neg ? (u64)-v : (u64)v;
    *--end = 0;
    do { *--end = '0' + u % 10; u /= 10; } while (u);
    if (neg) *--end = '-';
    return end;
}
static inline const char *err_name(i64 e) {
    switch (e) {
    case E_BADHANDLE: return "E_BADHANDLE (ese handle no existe)";
    case E_DENIED:    return "E_DENIED (permiso denegado)";
    case E_QUOTA:     return "E_QUOTA (cuota superada)";
    case E_FAULT:     return "E_FAULT (puntero invalido)";
    default:          return "OK";
    }
}

int main(void);
__attribute__((noreturn, used)) void _start(void) { bega_exit(main()); }

#endif
