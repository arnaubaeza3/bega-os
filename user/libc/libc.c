// Bega OS — biblioteca C mínima para los programas grandes (QuickJS). Creado por Arnau.
//
// Lo justo que necesita un motor de JavaScript: memoria dinámica (malloc/free), cadenas,
// printf, hora y división de 128 bits. Las funciones matemáticas (sin, pow, log...) vienen
// de musl (licencia MIT), en libc/math.
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>

void *ui_alloc(unsigned long long size);           // memoria de la interfaz (cuota del proceso)
void ui_yield(void);
static volatile int mlk;                            // malloc/free desde varios hilos
static void mlock(void) { int n = 0; while (__atomic_exchange_n(&mlk, 1, __ATOMIC_ACQUIRE)) { if (++n > 50) { ui_yield(); n = 0; } } }
static void munlock(void) { __atomic_store_n(&mlk, 0, __ATOMIC_RELEASE); }
unsigned long long ui_wall_secs(void);             // hora real (segundos UTC desde 1970)
long long ui_tz_secs(void);                        // diferencia con UTC de la hora local
unsigned long long ui_mono_ns(void);               // reloj desde el encendido
void logmsg(const char *s);

int errno;

// ======================= Memoria =======================
// Bloques con cabecera de 16 bytes. Tamaños pequeños: listas libres por clase (rápido y sin
// buscar). Grandes: lista de libres con el primero que quepa. La memoria se pide al sistema
// en trozos de 4 MiB (o más, si el bloque es enorme).
#define NCLS 24
static const unsigned cls_size[NCLS] = { 16, 32, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512, 640, 768, 1024,
                                         1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384 };
struct hdr { size_t size; size_t cls; };            // size = bytes útiles; cls = clase o 255 (grande)
struct fblk { struct fblk *next; };
static struct fblk *freel[NCLS];
struct big { struct big *next; size_t size; };      // libre grande: misma cabecera de 16 bytes (next ocupa el sitio de cls)
static struct big *bigfree;                         // ordenada por dirección, para poder juntar vecinos
static char *cur, *end;
static size_t total_sys;

static void big_put(struct big *b) {                // devuelve un bloque grande, juntándolo con los vecinos libres
    struct big *prev = 0, *n = bigfree;
    while (n && n < b) { prev = n; n = n->next; }
    if (n && (char *)b + 16 + b->size == (char *)n) { b->size += 16 + n->size; n = n->next; }   // con el de después
    b->next = n;
    if (prev && (char *)prev + 16 + prev->size == (char *)b) { prev->size += 16 + b->size; prev->next = b->next; }   // con el de antes
    else if (prev) prev->next = b; else bigfree = b;
}
static void *sys_more(size_t n) {
    if ((size_t)(end - cur) < n) {
        size_t chunk = n > (4u << 20) ? ((n + 65535) & ~(size_t)65535) : (4u << 20);
        char *p = ui_alloc(chunk);
        if (!p) return 0;
        if (end - cur >= 4096) { struct big *r = (struct big *)cur; r->size = (size_t)(end - cur) - 16; big_put(r); }   // el resto no se pierde
        cur = p; end = p + chunk; total_sys += chunk;
    }
    void *r = cur; cur += n; return r;
}
static int cls_of(size_t n) { for (int i = 0; i < NCLS; i++) if (n <= cls_size[i]) return i; return -1; }

static void *malloc_(size_t n);
void *malloc(size_t n) { mlock(); void *r = malloc_(n); munlock(); return r; }
static void *malloc_(size_t n) {
    if (!n) n = 1;
    n = (n + 15) & ~(size_t)15;
    int c = cls_of(n);
    struct hdr *h;
    if (c >= 0) {
        if (freel[c]) { h = (struct hdr *)freel[c] - 1; freel[c] = freel[c]->next; }
        else { h = sys_more(sizeof *h + cls_size[c]); if (!h) return 0; }
        h->size = cls_size[c]; h->cls = (size_t)c;
        return h + 1;
    }
    struct big **pp = &bigfree, **best = 0;                       // el más ajustado
    for (; *pp; pp = &(*pp)->next) if ((*pp)->size >= n && (!best || (*pp)->size < (*best)->size)) { best = pp; if ((*pp)->size == n) break; }
    if (best) {
        struct big *b = *best; *best = b->next;
        size_t sz = b->size;
        if (sz - n >= 4096 + 16) {                                // sobra: se parte y el resto vuelve a la lista
            struct big *r = (struct big *)((char *)b + 16 + n); r->size = sz - n - 16; big_put(r); sz = n;
        }
        h = (struct hdr *)b; h->size = sz; h->cls = 255; return h + 1;
    }
    h = sys_more(sizeof *h + n); if (!h) return 0;
    h->size = n; h->cls = 255; return h + 1;
}
static void free_(void *p);
void free(void *p) { if (!p) return; mlock(); free_(p); munlock(); }
static void free_(void *p) {
    if (!p) return;
    struct hdr *h = (struct hdr *)p - 1;
    if (h->cls < NCLS) { struct fblk *f = p; f->next = freel[h->cls]; freel[h->cls] = f; return; }
    struct big *b = (struct big *)h; size_t sz = h->size; b->size = sz; big_put(b);
}
size_t malloc_usable_size(void *p) { return p ? ((struct hdr *)p - 1)->size : 0; }
void *calloc(size_t a, size_t b) { size_t n = a * b; if (b && n / b != a) return 0; void *p = malloc(n); if (p) memset(p, 0, n); return p; }
void *realloc(void *p, size_t n) {
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    size_t old = malloc_usable_size(p);
    if (n <= old) return p;
    void *q = malloc(n); if (!q) return 0;
    memcpy(q, p, old); free(p); return q;
}
size_t bega_malloc_total(void) { return total_sys; }

// ======================= Cadenas =======================
void *memcpy(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if (n >= 16 && !(((uintptr_t)a | (uintptr_t)b) & 7)) {
        uint64_t *x = (uint64_t *)a; const uint64_t *y = (const uint64_t *)b;
        while (n >= 8) { *x++ = *y++; n -= 8; }
        a = (unsigned char *)x; b = (const unsigned char *)y;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if (a == b || !n) return d;
    if (a < b || a >= b + n) return memcpy(d, s, n);
    while (n--) a[n] = b[n];
    return d;
}
void *memset(void *d, int c, size_t n) {
    unsigned char *a = d;
    if (n >= 16 && !((uintptr_t)a & 7)) {
        uint64_t v = (unsigned char)c; v |= v << 8; v |= v << 16; v |= v << 32;
        uint64_t *x = (uint64_t *)a; while (n >= 8) { *x++ = v; n -= 8; } a = (unsigned char *)x;
    }
    while (n--) *a++ = (unsigned char)c;
    return d;
}
int memcmp(const void *a, const void *b, size_t n) { const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
void *memchr(const void *s, int c, size_t n) { const unsigned char *p = s; for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p; return 0; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
size_t strnlen(const char *s, size_t m) { size_t n = 0; while (n < m && s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) break; } return 0; }
int strcasecmp(const char *a, const char *b) { for (;; a++, b++) { int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b; if (x != y || !x) return x - y; } }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)); return r; }
char *strncpy(char *d, const char *s, size_t n) { size_t i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *h, const char *n) { size_t l = strlen(n); if (!l) return (char *)h; for (; *h; h++) if (!strncmp(h, n, l)) return (char *)h; return 0; }
char *strdup(const char *s) { size_t n = strlen(s) + 1; char *p = malloc(n); if (p) memcpy(p, s, n); return p; }
size_t strspn(const char *s, const char *a) { size_t n = 0; while (s[n] && strchr(a, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *r) { size_t n = 0; while (s[n] && !strchr(r, s[n])) n++; return n; }
char *strerror(int e) { (void)e; return "error"; }
int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
long long llabs(long long x) { return x < 0 ? -x : x; }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
char *getenv(const char *n) { (void)n; return 0; }
long long strtoll(const char *s, char **e, int b) {
    while (*s == ' ' || (*s >= 9 && *s <= 13)) s++;
    int neg = 0; if (*s == '-' || *s == '+') neg = *s++ == '-';
    if ((!b || b == 16) && s[0] == '0' && (s[1] | 32) == 'x') { s += 2; b = 16; }
    if (!b) b = s[0] == '0' ? 8 : 10;
    long long v = 0;
    for (;; s++) { int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) >= 'a' && (*s | 32) <= 'z' ? (*s | 32) - 'a' + 10 : 99; if (d >= b) break; v = v * b + d; }
    if (e) *e = (char *)s;
    return neg ? -v : v;
}
long strtol(const char *s, char **e, int b) { return (long)strtoll(s, e, b); }
unsigned long long strtoull(const char *s, char **e, int b) { return (unsigned long long)strtoll(s, e, b); }
unsigned long strtoul(const char *s, char **e, int b) { return (unsigned long)strtoll(s, e, b); }
static unsigned rnd = 12345;
int rand(void) { rnd = rnd * 1103515245 + 12345; return (int)((rnd >> 1) & RAND_MAX); }
void srand(unsigned s) { rnd = s; }
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {   // ordenación por inserción con huecos (Shell)
    char *b = base; char tmp[256];
    if (sz > sizeof tmp) return;
    for (size_t gap = n / 2; gap; gap /= 2)
        for (size_t i = gap; i < n; i++) {
            memcpy(tmp, b + i * sz, sz); size_t j = i;
            while (j >= gap && cmp(b + (j - gap) * sz, tmp) > 0) { memcpy(b + j * sz, b + (j - gap) * sz, sz); j -= gap; }
            memcpy(b + j * sz, tmp, sz);
        }
}

// ======================= printf =======================
struct out { char *b; size_t n, len; };
static void oc(struct out *o, char c) { if (o->len + 1 < o->n) o->b[o->len] = c; o->len++; }
static void os(struct out *o, const char *s, int prec) { for (int i = 0; s[i] && (prec < 0 || i < prec); i++) oc(o, s[i]); }
int vsnprintf(char *buf, size_t n, const char *f, va_list ap) {
    struct out o = { buf, n, 0 };
    for (; *f; f++) {
        if (*f != '%') { oc(&o, *f); continue; }
        f++;
        int left = 0, zero = 0, plus = 0, space = 0, width = 0, prec = -1, lng = 0;
        for (;; f++) { if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') plus = 1; else if (*f == ' ') space = 1; else if (*f == '#') ; else break; }
        if (*f == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } f++; } else while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = va_arg(ap, int); f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
        while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 'j' || *f == 't' || *f == 'L') { if (*f == 'l' || *f == 'z' || *f == 'j' || *f == 't') lng++; f++; }
        char tmp[64]; int tl = 0; const char *str = tmp; int sl;
        char c = *f;
        if (c == '%') { oc(&o, '%'); continue; }
        if (c == 'c') { tmp[0] = (char)va_arg(ap, int); tl = 1; sl = 1; }
        else if (c == 's') { str = va_arg(ap, const char *); if (!str) str = "(null)"; sl = (int)strlen(str); if (prec >= 0 && sl > prec) sl = prec; }
        else if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X' || c == 'p' || c == 'o') {
            unsigned long long v; int neg = 0;
            if (c == 'p') { v = (uintptr_t)va_arg(ap, void *); lng = 2; }
            else if (c == 'd' || c == 'i') { long long sv = lng >= 2 ? va_arg(ap, long long) : lng ? va_arg(ap, long) : va_arg(ap, int); if (sv < 0) { neg = 1; v = (unsigned long long)-sv; } else v = (unsigned long long)sv; }
            else v = lng >= 2 ? va_arg(ap, unsigned long long) : lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            unsigned base = c == 'x' || c == 'X' || c == 'p' ? 16 : c == 'o' ? 8 : 10;
            const char *dg = c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char r[32]; int rl = 0; do { r[rl++] = dg[v % base]; v /= base; } while (v);
            while (prec > rl && rl < 30) r[rl++] = '0';
            if (c == 'p') { r[rl++] = 'x'; r[rl++] = '0'; }
            if (neg) r[rl++] = '-'; else if (plus) r[rl++] = '+'; else if (space) r[rl++] = ' ';
            if (zero && !left) while (rl < width && rl < 60) r[rl++] = '0';
            for (int i = 0; i < rl; i++) tmp[i] = r[rl - 1 - i];
            tl = rl; sl = tl;
        } else if (c == 'f' || c == 'g' || c == 'e') {                    // solo para mensajes de depuración
            double d = va_arg(ap, double); if (prec < 0) prec = 6; if (prec > 9) prec = 9;
            int neg = d < 0; if (neg) d = -d;
            unsigned long long ip = (unsigned long long)d; double fr = d - (double)ip;
            char r[32]; int rl = 0; do { r[rl++] = (char)('0' + ip % 10); ip /= 10; } while (ip && rl < 20);
            if (neg) r[rl++] = '-';
            for (int i = 0; i < rl; i++) tmp[i] = r[rl - 1 - i];
            tl = rl;
            if (prec) { tmp[tl++] = '.'; for (int i = 0; i < prec; i++) { fr *= 10; int dd = (int)fr; tmp[tl++] = (char)('0' + dd); fr -= dd; } }
            sl = tl;
        } else { oc(&o, '%'); oc(&o, c); continue; }
        if (!left) for (int i = sl; i < width; i++) oc(&o, ' ');
        for (int i = 0; i < sl; i++) oc(&o, str[i]);
        if (left) for (int i = sl; i < width; i++) oc(&o, ' ');
    }
    if (o.n) o.b[o.len < o.n ? o.len : o.n - 1] = 0;
    return (int)o.len;
}
int snprintf(char *b, size_t n, const char *f, ...) { va_list ap; va_start(ap, f); int r = vsnprintf(b, n, f, ap); va_end(ap); return r; }
int sprintf(char *b, const char *f, ...) { va_list ap; va_start(ap, f); int r = vsnprintf(b, 1 << 20, f, ap); va_end(ap); return r; }
struct _bega_file { int fd; };
static struct _bega_file f_out = { 1 }, f_err = { 2 }, f_in = { 0 };
FILE *stdout = &f_out, *stderr = &f_err, *stdin = &f_in;
int vfprintf(FILE *fp, const char *f, va_list ap) { char b[512]; int r = vsnprintf(b, sizeof b, f, ap); (void)fp; logmsg(b); return r; }
int fprintf(FILE *fp, const char *f, ...) { va_list ap; va_start(ap, f); int r = vfprintf(fp, f, ap); va_end(ap); return r; }
int printf(const char *f, ...) { va_list ap; va_start(ap, f); int r = vfprintf(stdout, f, ap); va_end(ap); return r; }
int fputs(const char *s, FILE *fp) { (void)fp; logmsg(s); return 0; }
int puts(const char *s) { logmsg(s); logmsg("\n"); return 0; }
int fputc(int c, FILE *fp) { char b[2] = { (char)c, 0 }; (void)fp; logmsg(b); return c; }
int putchar(int c) { return fputc(c, stdout); }
size_t fwrite(const void *p, size_t s, size_t n, FILE *fp) { (void)p; (void)fp; return s * n; }
int fflush(FILE *fp) { (void)fp; return 0; }
void __bega_assert(const char *e, const char *f, int l) {
    char b[300]; snprintf(b, sizeof b, "bega-ui: fallo interno en %s:%d (%s)\n", f, l, e); logmsg(b);
    for (;;) ;
}
void abort(void) { logmsg("bega-ui: abort()\n"); for (;;) ; }
void exit(int c) { (void)c; abort(); }
int fesetround(int r) { (void)r; return 0; }
int fegetround(void) { return 0; }

// ======================= Hora =======================
int gettimeofday(struct timeval *tv, void *tz) {
    (void)tz;
    unsigned long long ns = ui_mono_ns(), w = ui_wall_secs();
    tv->tv_sec = (time_t)w; tv->tv_usec = (long)(ns / 1000 % 1000000);
    return 0;
}
time_t time(time_t *t) { time_t v = (time_t)ui_wall_secs(); if (t) *t = v; return v; }
int clock_gettime(int c, struct timespec *ts) {
    unsigned long long ns = ui_mono_ns();
    if (c == CLOCK_MONOTONIC) { ts->tv_sec = (time_t)(ns / 1000000000ull); ts->tv_nsec = (long)(ns % 1000000000ull); }
    else { ts->tv_sec = (time_t)ui_wall_secs(); ts->tv_nsec = (long)(ns % 1000000000ull); }
    return 0;
}
static int is_leap(long y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
struct tm *gmtime_r(const time_t *tp, struct tm *r) {
    long long t = *tp, days = t / 86400, rem = t % 86400;
    if (rem < 0) { rem += 86400; days--; }
    r->tm_hour = (int)(rem / 3600); r->tm_min = (int)(rem / 60 % 60); r->tm_sec = (int)(rem % 60);
    r->tm_wday = (int)((days + 4) % 7); if (r->tm_wday < 0) r->tm_wday += 7;
    long y = 1970;
    while (days < 0) { y--; days += 365 + is_leap(y); }
    while (days >= 365 + is_leap(y)) { days -= 365 + is_leap(y); y++; }
    r->tm_year = (int)(y - 1900); r->tm_yday = (int)days;
    static const int md[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int m = 0; while (days >= md[m] + (m == 1 && is_leap(y))) { days -= md[m] + (m == 1 && is_leap(y)); m++; }
    r->tm_mon = m; r->tm_mday = (int)days + 1; r->tm_isdst = 0; r->tm_gmtoff = 0; r->tm_zone = "UTC";
    return r;
}
struct tm *localtime_r(const time_t *tp, struct tm *r) {
    long long off = ui_tz_secs(); time_t t = *tp + off;
    gmtime_r(&t, r); r->tm_gmtoff = (long)off; r->tm_zone = "CET";
    return r;
}

// ======================= Enteros de 128 bits =======================
typedef unsigned __int128 u128;
u128 __udivti3(u128 a, u128 b) {
    if (!b) return 0;
    u128 q = 0, r = 0;
    for (int i = 127; i >= 0; i--) { r = (r << 1) | ((a >> i) & 1); if (r >= b) { r -= b; q |= (u128)1 << i; } }
    return q;
}
u128 __umodti3(u128 a, u128 b) { return a - __udivti3(a, b) * b; }
#if defined(__aarch64__)
double fma(double a, double b, double c) { double r; __asm__("fmadd %d0, %d1, %d2, %d3" : "=w"(r) : "w"(a), "w"(b), "w"(c)); return r; }
#endif
