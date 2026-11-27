// Bega OS — kprintf y funciones de memoria.
// No hay libc en un kernel: lo básico lo escribimos nosotros.
#include "bega.h"
#include <stdarg.h>

// memcpy/memset: los usa el compilador por su cuenta, así que tienen que
// ser rápidos.
//  - x86: "rep movsb / rep stosb". En CPUs modernas (bit ERMS) el propio
//    procesador lo convierte en copias de 32-64 bytes por ciclo: más
//    rápido que cualquier bucle escrito a mano.
//  - ARM: bucle de 16 bytes por vuelta (ldp/stp de 2 registros).
#if defined(__x86_64__)
void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    return r;
}
void *memset(void *d, int c, size_t n) {
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}
#else
void *memcpy(void *d, const void *s, size_t n) {
    u8 *dp = d; const u8 *sp = s;
    if ((((uintptr_t)dp | (uintptr_t)sp) & 7) == 0)
        for (; n >= 16; n -= 16, dp += 16, sp += 16) {
            u64 a = ((const u64 *)sp)[0], b = ((const u64 *)sp)[1];
            ((u64 *)dp)[0] = a; ((u64 *)dp)[1] = b;
        }
    while (n--) *dp++ = *sp++;
    return d;
}
void *memset(void *d, int c, size_t n) {
    u8 *p = d;
    u64 v = 0x0101010101010101ull * (u8)c;
    while (n && ((uintptr_t)p & 7)) { *p++ = (u8)c; n--; }
    for (; n >= 16; n -= 16, p += 16) { ((u64 *)p)[0] = v; ((u64 *)p)[1] = v; }
    while (n--) *p++ = (u8)c;
    return d;
}
#endif

void *memmove(void *d, const void *s, size_t n) {
    if (d <= s || (u8 *)d >= (const u8 *)s + n) return memcpy(d, s, n);
    u8 *dp = (u8 *)d + n; const u8 *sp = (const u8 *)s + n;
    while (n--) *--dp = *--sp;
    return d;
}

int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}

static void puts_(const char *s) { while (*s) console_putc_locked(*s++); }

static void put_num(u64 n, int base, int width) {
    char buf[24]; int i = 0;
    do { buf[i++] = "0123456789abcdef"[n % base]; n /= base; } while (n);
    while (i < width) buf[i++] = '0';
    while (i--) console_putc_locked(buf[i]);
}

// %s %c %d %u %x %p %%   (y %2u, %4x... con relleno de ceros)
void kprintf(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    console_lock();                   // la línea entera sale junta, sin mezclarse
    for (; *fmt; fmt++) {
        if (*fmt != '%') { console_putc_locked(*fmt); continue; }
        int w = 0;
        while (*++fmt >= '0' && *fmt <= '9') w = w * 10 + (*fmt - '0');
        switch (*fmt) {
        case 's': puts_(va_arg(ap, const char *)); break;
        case 'c': console_putc_locked((char)va_arg(ap, int)); break;
        case 'd': { long v = va_arg(ap, long);
                    if (v < 0) { console_putc_locked('-'); v = -v; }
                    put_num((u64)v, 10, w); break; }
        case 'u': put_num(va_arg(ap, u64), 10, w); break;
        case 'p': puts_("0x"); put_num(va_arg(ap, u64), 16, 16); break;
        case 'x': put_num(va_arg(ap, u64), 16, w); break;
        case '%': console_putc_locked('%'); break;
        }
    }
    console_unlock();
    va_end(ap);
}
