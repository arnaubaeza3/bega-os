#ifndef _BEGA_ASSERT_H
#define _BEGA_ASSERT_H
void __bega_assert(const char *e, const char *f, int l) __attribute__((noreturn));
#ifdef NDEBUG
#define assert(x) ((void)0)
#else
#define assert(x) ((x) ? (void)0 : __bega_assert(#x, __FILE__, __LINE__))
#endif
#endif
