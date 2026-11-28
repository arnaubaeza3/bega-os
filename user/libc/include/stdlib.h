#ifndef _BEGA_STDLIB_H
#define _BEGA_STDLIB_H
#include <stddef.h>
#include <alloca.h>
void *malloc(size_t n); void free(void *p); void *calloc(size_t a, size_t b); void *realloc(void *p, size_t n);
size_t malloc_usable_size(void *p);
void abort(void) __attribute__((noreturn)); void exit(int c) __attribute__((noreturn));
int abs(int x); long labs(long x); long long llabs(long long x);
double strtod(const char *s, char **e); long strtol(const char *s, char **e, int b); unsigned long strtoul(const char *s, char **e, int b);
long long strtoll(const char *s, char **e, int b); unsigned long long strtoull(const char *s, char **e, int b);
int atoi(const char *s); char *getenv(const char *n);
void qsort(void *b, size_t n, size_t sz, int (*cmp)(const void *, const void *));
int rand(void); void srand(unsigned s);
#define RAND_MAX 2147483647
#define EXIT_FAILURE 1
#define EXIT_SUCCESS 0
#endif
