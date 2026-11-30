// Bega OS — motor de páginas de Bega Web ("Bega Render"). Creado por Arnau.
//
// HTML -> árbol DOM -> estilos CSS (cascada completa) -> maquetación (bloques, líneas,
// flexbox, grid, tablas, posicionamiento) -> lista de dibujo -> píxeles.
#ifndef BEGA_RND_H
#define BEGA_RND_H
#include "ui.h"

// ---------- Árbol ----------
enum { N_ELEM = 1, N_TEXT = 2 };
struct rnode {
    int parent, first, last, next, prev;
    u8 type; u8 tag; u16 flags;
    int name;                       // nombre de la etiqueta (en el almacén de texto)
    int text, tlen;                 // texto (UTF-8) o, en elementos, primer atributo
    int attr, nattr;
    int st;                         // índice del estilo calculado (-1 = sin estilo)
    int idx_in_parent, nchild;
    // maquetación (relativa al padre)
    float x, y, w, h;               // caja de borde
    float sx, sy;                   // posición estática (para position:absolute)
    int link;                       // enlace al que pertenece (-1)
    int jsclick;                    // id de data-bega-click (-1)
    float scy;                      // desplazamiento propio (cajas con overflow:auto/scroll)
    int val;                        // valor editable de un campo (índice en vals) o -1
    int img;                        // imagen de la página (-1)
    float mn, mx;                   // ancho intrínseco mínimo / máximo (caché, < 0 = sin calcular)
    float m[4];                     // márgenes calculados (arriba, derecha, abajo, izquierda)
    int ffirst, flast;              // trozos de línea (texto, fondos de elementos en línea) de este bloque
    float base;                     // línea base (para alinear en línea)
};
// Trozo de una línea: texto, fondo de un elemento en línea o viñeta
enum { FR_TEXT, FR_RECT, FR_BULLET };
struct frag { int owner, next; u8 kind; float x, y, w, h, base; int node, off, len, st, link; };
enum { NF_PSEUDO = 1024, NF_RAW = 1, NF_ABS = 2, NF_FIXED = 4, NF_FLOATL = 8, NF_FLOATR = 16, NF_LAID = 32, NF_HIDDEN = 64, NF_BLOCKLVL = 128, NF_CLIP = 256, NF_REPLACED = 512, NF_HOVER = 2048 };
struct rattr { int name, val; };

// Etiquetas que el motor conoce por su nombre
enum { T_OTHER, T_HTML, T_HEAD, T_BODY, T_TITLE, T_META, T_LINK, T_STYLE, T_SCRIPT, T_NOSCRIPT, T_TEMPLATE,
       T_DIV, T_SPAN, T_P, T_A, T_IMG, T_BR, T_HR, T_UL, T_OL, T_LI, T_DL, T_DT, T_DD, T_TABLE, T_THEAD, T_TBODY,
       T_TFOOT, T_TR, T_TD, T_TH, T_CAPTION, T_COLGROUP, T_COL, T_FORM, T_INPUT, T_BUTTON, T_SELECT, T_OPTION, T_OPTGROUP,
       T_TEXTAREA, T_LABEL, T_H1, T_H2, T_H3, T_H4, T_H5, T_H6, T_PRE, T_CODE, T_B, T_STRONG, T_I, T_EM, T_SVG,
       T_IFRAME, T_VIDEO, T_AUDIO, T_SOURCE, T_PICTURE, T_CANVAS, T_NAV, T_HEADER, T_FOOTER, T_MAIN, T_SECTION,
       T_ARTICLE, T_ASIDE, T_FIGURE, T_FIGCAPTION, T_BLOCKQUOTE, T_CENTER, T_SMALL, T_SUP, T_SUB, T_WBR, T_BASE,
       T_PATH, T_CIRCLE, T_RECT, T_LINE, T_POLYGON, T_POLYLINE, T_ELLIPSE, T_G, T_USE, T_OBJECT, T_EMBED, T_PARAM,
       T_DETAILS, T_SUMMARY, T_DIALOG, T_FIELDSET, T_LEGEND, T_U, T_S, T_DEL, T_INS, T_MARK, T_ABBR, T_TIME, T_Q,
       T_KBD, T_SAMP, T_VAR, T_CITE, T_DFN, T_TT, T_FONT, T_BIG, T_NOBR, T_AREA, T_MAP, T_TRACK, T_DEFS, T_SYMBOL,
       T_CLIPPATH, T_LINEARGRADIENT, T_STOP, T_MASK, T_TEXT, T_TSPAN, T_FOREIGN, T_HGROUP, T_MENU, T_ADDRESS,
       T_COUNT };

// ---------- Estilo calculado ----------
struct len { float px, pct; u8 k; };      // k: 0 auto, 1 valor (px + % del contenedor), 2 none, 3 min/max/fit-content
enum { LK_AUTO, LK_VAL, LK_NONE, LK_FIT };
enum { D_NONE, D_BLOCK, D_INLINE, D_INLINE_BLOCK, D_FLEX, D_INLINE_FLEX, D_GRID, D_INLINE_GRID, D_LIST_ITEM,
       D_TABLE, D_TABLE_ROW, D_TABLE_CELL, D_TABLE_GROUP, D_TABLE_CAPTION, D_CONTENTS, D_INLINE_TABLE, D_TABLE_COL };
enum { P_STATIC, P_RELATIVE, P_ABSOLUTE, P_FIXED, P_STICKY };
enum { J_START, J_END, J_CENTER, J_BETWEEN, J_AROUND, J_EVENLY, J_STRETCH, J_BASELINE };
#define NTRACK 24
struct track { u8 k; float v; float mn; };   // k: 0 px, 1 %, 2 fr, 3 auto, 4 minmax(px, fr)
struct cstyle {
    u8 display, position, flt, clear, boxsz, ovf, vis, wsp;        // wsp: 0 normal, 1 nowrap, 2 pre, 3 pre-wrap, 4 pre-line
    u8 fdir, fwrap, jc, ai, as, ac, talign, valign;
    u8 ji, js;                             // justify-items / justify-self (rejilla); js 255 = auto                 // valign: 0 baseline, 1 middle, 2 top, 3 bottom, 4 sub, 5 super, 6 text-top
    u8 family, bold, italic, deco, ttrans, liststyle, object_fit, bgsize;   // deco: 1 subrayado, 2 tachado
    u8 bgrep, ntrack, bg_grad, has_shadow, ellipsis, cursorptr, order_set, gauto;
    u8 nrtrack, inherit_vis, textshadow, uasel, masked;
    short zindex; u8 zauto, opacity;      // opacity 0..255
    u8 bdblur;                           // backdrop-filter: blur(N px)
    float fsize, lh;                       // lh < 0: múltiplo (-x); 0 normal
    float lspace;
    u32 color, bg, bcol[4], shadow_col, grad0, grad1;
    float grad_angle;
    struct len width, height, minw, minh, maxw, maxh;
    struct len m[4], p[4], pos[4];         // arriba, derecha, abajo, izquierda
    float bw[4]; u8 bs[4];                 // ancho y estilo de borde (0 none)
    u8 rsq;                                // esquinas sin redondear (bits: 1 arriba-izq, 2 arriba-der, 4 abajo-der, 8 abajo-izq)
    float radius, shadow_x, shadow_y, shadow_blur, shadow_spread;
    float grow, shrink; struct len basis;
    float gap_r, gap_c; u8 gap_pct;
    int order;
    struct track tracks[NTRACK], rtracks[6];
    u32 areas[6][8]; u8 narows, nacols; u32 garea;      // grid-template-areas y grid-area: nombre
    short gcol_start, gcol_span, grow_start, grow_span;
    u32 lnames[17][2]; u32 gcol_sname, gcol_ename;      // nombres de líneas de la rejilla ([content-start]) y los que usa el hijo
    float tx, ty, txp, typ;                // translate: px y % de la propia caja
    int bgimg;                             // imagen de fondo (-1)
    float bgposx, bgposy;                  // 0..1
    float bgpx, bgpy; u8 bgp_px;           // posición del fondo en píxeles (sprites)
    int vars;                              // variables CSS heredadas (lista enlazada en el almacén)
    float indent, aspect;
    struct len bgsw, bgsh; u8 bgsz_len;                     // background-size con medidas ("0 1px", "100% 2px")
    int content, contentl;              // ::before / ::after: texto (-1 = sin contenido)
};
enum { O_VISIBLE, O_HIDDEN, O_SCROLL };

// ---------- Lista de dibujo ----------
enum { DI_RECT, DI_BORDER, DI_TEXT, DI_IMG, DI_FIELD, DI_SHADOW, DI_GRAD, DI_CLIP, DI_UNCLIP, DI_BULLET, DI_SVG, DI_CHECK, DI_CANVAS, DI_BACKDROP };
struct ditem {
    u8 kind, face, deco, fixed, rsq;
    short layer;
    float x, y, w, h;
    u32 col, col2;
    float r, bw;
    int a, b, c;                           // texto: desplazamiento/longitud/tamaño · imagen: id · campo: nodo
    int link, node;
    float uw;                              // ancho del subrayado (incluye el espacio)
};

// ---------- Estado del motor ----------
struct rnd {
    struct rnode *n; int nn, ncap;
    struct rattr *at; int nat, atcap;
    char *sp; int nsp, spcap;              // almacén de cadenas
    struct cstyle *cs; int ncs, cscap;
    struct ditem *d; int nd, dcap;
    struct frag *fr; int nfr, frcap;
    int root, body, html, nbase;
    float vw, vh;                          // ventana
    float page_h, page_w;
    u32 page_bg;
    char title[160];
    char base[300];
};
extern struct rnd R;

// HTML (rnd_html.c)
void rh_reset(void);
int  rh_parse(const char *h, int n);       // devuelve la raíz
int  rh_str(const char *s, int n);         // guarda una cadena, devuelve su posición
const char *rh_attr(int node, const char *name);
int  rh_tag_id(const char *name, int n);
const char *rh_tagname(int node);
int  rh_pseudo(int parent, int after, const char *txt, int len);
void rh_unpseudo(void);
int  rh_utf8(const char *s, int n, int *i);
// CSS (rnd_css.c)
void rc_reset(void);
void rc_viewport(float vw, float vh);
void rc_add_sheet(const char *css, int n, int ua);
void rc_compute_all(float vw, float vh);
int  rc_sheet_urls(char urls[][300], int max, void (*resolve)(const char *, char *));
float rc_lenv(const struct len *l, float base);
// Maquetación (rnd_layout.c)
void rl_layout(float vw, float vh);
int  rl_face(const struct cstyle *s);
float rl_text_w(int face, int px, const char *s, int n, float lsp);
// Dibujo (rnd_paint.c)
void rp_build(void);
void rp_draw(Surf *s, int ox, int oy, int scroll, int vh, int hover_link, int focus_node, int caret_on);
int  rp_hit(int x, int y, int scroll, int *node);
extern int rp_hit_dnode;
int  rp_node_at(int x, int y, int scroll);   // devuelve el enlace bajo el puntero (-1)
int  rp_find(const char *q, int dir, int *count, float *y);   // buscar en la página: 1 si hay; y = dónde
void rp_find_clear(void);
void rp_text(Surf *s, int face, int px, float x, int y, const char *t, int n, u32 col, float lsp);

// Puntos de conexión con web.c
int  web_img_slot(const char *url, int aw, int ah);      // imagen a descargar
int  web_img_size(int id, int *w, int *h);               // 1 si ya está decodificada
const u32 *web_img_scaled(int id, int w, int h);         // píxeles al tamaño pedido (caché)
int  web_new_link(const char *href);
void web_resolve(const char *href, char *out);
void web_resolve_base(const char *href, const char *base, char *out);   // relativa a otra dirección (una hoja de estilo)
// @font-face
#define RC_NFONT 24
struct rc_font { char url[300], fam[48]; unsigned char bold, italic; int famid, face, state; };
extern struct rc_font rc_fonts[RC_NFONT]; extern int rc_nfonts;
extern const char *rc_base;
void rc_fonts_reset(void);
int  rc_web_face(int family, int bold, int italic);
const char *web_field_value(int node);
const u32 *web_video(int node, int *w, int *h, int *state, int *pos, int *dur, const char **msg, int *kb);
#endif

extern int rc_has_hover;            // la página tiene reglas :hover
int web_checked(int node);
int web_select_opt(int node);        // <option> elegida (-1)
