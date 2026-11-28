#ifndef _BEGA_FENV_H
#define _BEGA_FENV_H
#define FE_TONEAREST 0
#define FE_DOWNWARD 1
#define FE_UPWARD 2
#define FE_TOWARDZERO 3
int fesetround(int r); int fegetround(void);
#endif
