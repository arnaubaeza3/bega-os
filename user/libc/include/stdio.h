#ifndef _BEGA_STDIO_H
#define _BEGA_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct _bega_file FILE;
extern FILE *stdout, *stderr, *stdin;
int snprintf(char *b, size_t n, const char *f, ...); int vsnprintf(char *b, size_t n, const char *f, va_list ap);
int sprintf(char *b, const char *f, ...);
int printf(const char *f, ...); int fprintf(FILE *fp, const char *f, ...); int vfprintf(FILE *fp, const char *f, va_list ap);
int putchar(int c); int fputc(int c, FILE *fp); int fputs(const char *s, FILE *fp); int puts(const char *s);
size_t fwrite(const void *p, size_t s, size_t n, FILE *fp); int fflush(FILE *fp);
#define EOF (-1)
#endif
