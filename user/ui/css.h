// Bega OS — CSS básico (Bega Web). Creado por Arnau.
#ifndef BEGA_CSS_H
#define BEGA_CSS_H
#ifndef CSS_HOST_TEST
#ifndef BEGA_NO_START
#define BEGA_NO_START
#endif
#include "bega.h"
#endif
enum { CS_HIDE = 1, CS_COLOR = 2, CS_BG = 4, CS_BOLD = 8, CS_ITALIC = 16, CS_SIZE = 32, CS_ALIGN = 64 };
struct cdecl {
    int set, order;
    int hide, bold, italic, size, align; u32 color, bg;     // align: 0 izq, 1 centro, 2 der; bg 0x1000000 = transparente
    int spec_hide, spec_bold, spec_italic, spec_size, spec_align, spec_color, spec_bg;
};
struct celem { char tag[12], id[32], cls[96]; };
void css_reset(void);
void css_add(const char *s, int n);
void css_decls(const char *s, int n, struct cdecl *d, int spec);
void css_compute(const struct celem *st, int depth, const char *inline_style, int il, struct cdecl *out);
int  css_count(void);
#endif
