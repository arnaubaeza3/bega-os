// Bega OS — «Bega Web»: el navegador propio. Creado por Arnau.
//
// Todo está hecho aquí, sin bibliotecas:
//   URL -> DNS (pila de red del núcleo) -> TCP -> TLS 1.3 propio si es https
//   (tls.c) -> HTTP/1.1 (cabeceras, "chunked", redirecciones) -> lector de HTML ->
//   maquetación en una columna de lectura -> dibujo con las letras del escritorio.
// Nada bloquea: en cada fotograma se pregunta a la red "¿hay algo nuevo?", así la
// interfaz sigue a 60 fps mientras carga.
//
// Ideas propias:
//   * Lectura primero: el texto se coloca en una columna cómoda (como un libro),
//     sin anuncios, scripts ni estilos que la rompan.
//   * Índice automático: si la página tiene apartados, un panel permite saltar a ellos.
//   * Tiempo de lectura estimado y aviso claro del nivel de seguridad.
//   * Inicio con accesos directos y búsqueda instantánea.
// Límites honestos: sin imágenes ni JavaScript (las webs que solo funcionan con
// JavaScript, como la búsqueda de Google, se resuelven por otra vía) y el
// certificado del servidor aún no se comprueba.
#include "ui.h"
#include "tls.h"
#include "img.h"
#include "fetch.h"
#include "css.h"
#include "sites.h"
#include "bjs.h"
#include "rnd.h"
#include "../ext/ext.h"
#include "fs.h"
#include "ws.h"
void *malloc(unsigned long n); void free(void *p);
void rp_svg_reset(void);
static void rm_render(const char *h, int n, int level);
static void dl_start(const char *url, const char *name); static void dl_save(const char *name, const char *data, int len); static void dl_page(void);
static int dd_node; static void dd_draw(Surf *s, int ox, int oy); static int dd_click(int px, int py); static void dd_open(int node, int x, int y); static int box_scroll(int d);
static int RM;                                    // la página se dibuja con Bega Render (diseño original)
static int finding, findl, findn; static char findq[64];   // Ctrl+F: buscar en la página
static int rm_focus = -1, rm_fnid, rm_hold, rm_parsed; static unsigned long rm_hold_t; static int rm_laid_w;
static int sheets_pending(void);
static void clamp_scroll(void);
static void urlenc(char *dst, int max, const char *src);
static void set_cookie(const char *v);
static void resolve_href(const char *href, char *out);

#define H_NET H_NET_
#define UMAX     2048           // largo máximo de una dirección (las de los inicios de sesión pasan de 1000)
#define PMAX     16384          // cuerpo de un formulario POST
#define RAWMAX   (1536 * 1024)
#define POOLMAX  (1536 * 1024)
#define NITEMS   90000
#define NLINKS   4000
#define HREFMAX  (256 * 1024)
#define NOUT     64
#define TOOL_H   56
#define MARGIN   32
#define COLW     720
#define SEARCH   "https://lite.duckduckgo.com/lite/?q="

static void mcpy(void *d, const void *s, int n) { u8 *a = d; const u8 *b = s; while (n-- > 0) *a++ = *b++; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (lower(a[i]) != lower(b[i])) return 0; return 1; }
static int pfx(const char *s, const char *p) { int n = ustrlen(p); return ieq(s, p, n); }
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }
int ustrcmp_(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (u8)*a - (u8)*b; }
static int has_sub(const char *h, const char *n) { int l = ustrlen(n); for (; *h; h++) if (ieq(h, n, l)) return 1; return 0; }

// ---------------- Estado ----------------
enum { L_IDLE, L_RESOLVE, L_CONNECT, L_TLS, L_RECV };
enum { IT_TEXT, IT_BULLET, IT_HR, IT_FIELD, IT_QUOTE, IT_IMG, IT_BOX };
enum { ST_NORMAL, ST_BOLD, ST_H1, ST_H2, ST_H3, ST_PRE, ST_LINK, ST_DIM };
struct item { int x, y, w; short h; u8 kind, style; int link, off, len; u32 col; };
struct outl { int y, level; char t[64]; };

static struct web {
    char url[UMAX]; int urllen, editing, ucaret, usel;   // usel: todo seleccionado (al escribir se sustituye)
    char title[120], status[120];
    int home;                                     // página de inicio propia
    int lstate, sock, redirects, https; u64 t0;
    char host[80]; int port; char path[UMAX];
    char *raw; int rawlen;
    struct tls *tls; char req[PMAX + UMAX + 4096]; int reqlen;
    char post[PMAX]; int postlen;                 // cuerpo de un formulario POST pendiente
    char hidden[700]; int form_post;              // campos ocultos del formulario y si va por POST
    int secure_page;                              // la página mostrada llegó cifrada
    char *pool; int poollen;
    struct item *it; int nit;
    char *hrefs; int hreflen; int link_off[NLINKS]; int nlinks;
    struct outl out[NOUT]; int nout, show_out;
    struct { int y; char t[360]; } sum[4]; int nsum, show_sum;   // resumen automático de Mei
    int reader, can_read; u32 page_bg; char *raw_body; int raw_bl, raw_plain;                         // modo lectura: solo el contenido principal
    int words;
    int page_h, scroll, width, vh, hover, starget, sanim;
    char form_action[UMAX], form_name[40], field[120], fph[80]; int fieldlen, has_field, field_focus;
    char hist[24][UMAX]; int nhist, fwd;
    char notice[160];
    char jsinfo[40];                              // "JS 3/5": scripts ejecutados / encontrados                             // aviso de Bega sobre la página (p. ej. Google)
    struct win *w;
} *W;

// ---------------- Imágenes de la página ----------------
#define NIMG 400
#define NFZ 6                                     // descargas a la vez
struct pimg { char url[300]; int aw, ah, state, w, h, pw, ph, tries; u32 *px; u32 *spx; int sw, sh; char *durl; int ratio_only; };   // durl: imagen data: (larga)   // state: 0 en cola, 1 bajando, 2 lista, 3 fallo
static struct pimg imgs[NIMG]; static int nimgs;
static long img_bytes;                            // memoria usada por las imágenes de la página
static struct sheet { char url[1100]; int state, tries; char *txt; int len; } sheets[72];
static int nsheets;
static struct fetch fz[NFZ]; static int fz_img[NFZ] = { -1, -1, -1, -1, -1, -1 }, fz_sheet[NFZ] = { -1, -1, -1, -1, -1, -1 };
static int relayout_pending, restyle_pending; static u64 last_relayout;
static void imgs_reset(void) {
    for (int k = 0; k < NFZ; k++) { fetch_reset(&fz[k]); fz_img[k] = -1; fz_sheet[k] = -1; }
    for (int i = 0; i < nimgs; i++) { if (imgs[i].px) free(imgs[i].px); if (imgs[i].spx) free(imgs[i].spx); imgs[i].px = imgs[i].spx = 0; }
    nimgs = 0; nsheets = 0; relayout_pending = 0; restyle_pending = 0; img_arena_reset(); img_bytes = 0;
}
static int img_slot(const char *url, int aw, int ah) {
    for (int i = 0; i < nimgs; i++) if (!ustrcmp_(imgs[i].url, url)) return i;
    if (nimgs >= NIMG) return -1;
    struct pimg *m = &imgs[nimgs]; ustrcpy(m->url, url, 300); m->aw = aw; m->ah = ah; m->state = 0; m->tries = 0; m->px = 0; m->spx = 0; m->sw = m->sh = 0; m->durl = 0; m->ratio_only = 0;
    return nimgs++;
}
// Imágenes «data:image/png;base64,...» (iconos pequeños, muy comunes): se guardan enteras y se decodifican sin red
static int img_slot_data(const char *d, int len, int aw, int ah) {
    if (len < 16 || has_sub(d, "image/svg")) return -1;
    u32 h = 2166136261u; for (int i = 0; i < len; i++) h = (h ^ (u8)d[i]) * 16777619u;
    char key[40] = "data:#"; char hx[12]; int k = 0; for (int sh = 28; sh >= 0; sh -= 4) hx[k++] = "0123456789abcdef"[(h >> sh) & 15]; hx[k] = 0; ustrcat(key, hx, 40);
    for (int i = 0; i < nimgs; i++) if (!ustrcmp_(imgs[i].url, key)) return i;
    if (nimgs >= NIMG) return -1;
    char *cp = img_arena_alloc((u64)len + 1); if (!cp) return -1;
    mcpy(cp, d, len); cp[len] = 0;
    int id = img_slot(key, aw, ah); if (id >= 0) imgs[id].durl = cp;
    return id;
}
int web_img_slot_data(const char *d, int len, int aw, int ah) { return img_slot_data(d, len, aw, ah); }
static void wdamage(void) { if (W && W->w) damage_win(W->w); }
static void kc_js_fill(void); static void kc_offer(const char *user, const char *pass); static void kc_user_seen(const char *user); static void kc_fill_native(void);
static void tdamage(void) { if (W && W->w) damage(W->w->x, W->w->y, W->w->w, 38 + TOOL_H + 6); }   // solo la barra

// ---------------- Maquetación ----------------
static const struct font *fnt(int st) {
    switch (st) { case ST_BOLD: return &B16; case ST_H1: return &B32; case ST_H2: return &B24;
                  case ST_H3: return &B16; case ST_PRE: return &MONO; default: return &F16; }
}
static int line_h(int st) { return st == ST_H1 ? 46 : st == ST_H2 ? 36 : st == ST_PRE ? 19 : 27; }

static struct lay { int x, y, lh, pend_space, left, right, at_line_start, col0; } L;
static int cur_link = -1, cur_out = -1;
// ---- Diseño original (CSS): pila de elementos abiertos con su estilo ----
static int dmode;                                   // 1 = colores y formato de la página
#define NST 64
static struct celem cel[NST];
static struct est { u32 col; int bold, italic, size, align, box; } est[NST];
static int nst, line_first;
#define DTEXT 0x202124
#define DLINK 0x1A0DAB

static void newline(void) {
    if (dmode && nst && !L.at_line_start && est[nst - 1].align && line_first < W->nit) {   // centrar / alinear a la derecha
        int free = L.right - L.x; if (free > 0) {
            int dx = est[nst - 1].align == 1 ? free / 2 : free;
            for (int i = line_first; i < W->nit; i++) if (W->it[i].kind != IT_BOX) W->it[i].x += dx;
        }
    }
    if (!L.at_line_start) L.y += L.lh;
    L.x = L.left; L.lh = 27; L.at_line_start = 1; L.pend_space = 0;
}
static void vgap(int g) { newline(); if (W->nit) L.y += g; }
static struct item *add_item(int kind, int st, int x, int y, int w, int h) {
    if (W->nit >= NITEMS) return 0;
    if (L.at_line_start && kind != IT_BOX) line_first = W->nit;
    struct item *t = &W->it[W->nit++];
    t->kind = (u8)kind; t->style = (u8)st; t->x = x; t->y = y; t->w = w; t->h = (short)h;
    t->link = cur_link; t->off = W->poollen; t->len = 0;
    t->col = dmode ? (nst ? est[nst - 1].col : DTEXT) | 0xFF000000u : 0;
    return t;
}
static void put_word(const char *s, int n, int st) {
    if (n <= 0 || W->poollen + n + 1 >= POOLMAX) return;
    const struct font *f = fnt(st);
    char tmp[256]; if (n > 250) n = 250;
    mcpy(tmp, s, n); tmp[n] = 0;
    int ww = text_w(f, tmp), sp = L.pend_space && !L.at_line_start ? text_w(f, " ") : 0;
    if (!L.at_line_start && L.x + sp + ww > L.right) { newline(); sp = 0; }
    int lh = line_h(st); if (lh > L.lh) L.lh = lh;
    struct item *t = add_item(IT_TEXT, st, L.x + sp, L.y, ww, lh);
    if (!t) return;
    mcpy(W->pool + W->poollen, tmp, n + 1); t->len = n; W->poollen += n + 1;
    L.x += sp + ww; L.at_line_start = 0; L.pend_space = 0;
    W->words++;
    if (cur_out >= 0) {                                   // texto del apartado para el índice
        char *o = W->out[cur_out].t; int ol = ustrlen(o);
        if (ol && ol < 60) o[ol++] = ' ';
        for (int i = 0; i < n && ol < 62; i++) o[ol++] = tmp[i];
        o[ol] = 0;
    }
}

// ---------------- HTML ----------------
struct ent { const char *n; int cp; };
static const struct ent ents[] = {
    {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",' '},{"copy",169},{"reg",174},
    {"aacute",225},{"eacute",233},{"iacute",237},{"oacute",243},{"uacute",250},{"ntilde",241},{"uuml",252},
    {"Aacute",193},{"Eacute",201},{"Iacute",205},{"Oacute",211},{"Uacute",218},{"Ntilde",209},{"ccedil",231},
    {"agrave",224},{"egrave",232},{"ograve",242},{"iexcl",161},{"iquest",191},{"laquo",171},{"raquo",187},
    {"middot",183},{"deg",176},{"euro",0x20AC},{"hellip",0x2026},{"mdash",'-'},{"ndash",'-'},{"rsquo",'\''},
    {"lsquo",'\''},{"ldquo",'"'},{"rdquo",'"'},{"bull",183},{"times",215},{0,0} };
static int latin(int cp, char *out) {
    int n = 0;
    if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) cp = '\'';
    else if (cp == 0x201C || cp == 0x201D || cp == 0x201E) cp = '"';
    else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) cp = '-';
    else if (cp == 0x2022 || cp == 0x25CF || cp == 0x2027) cp = 183;
    else if (cp == 0x20AC) { out[0] = 'E'; out[1] = 'U'; out[2] = 'R'; return 3; }
    else if (cp == 0x2026) { out[0] = out[1] = out[2] = '.'; return 3; }
    else if (cp == 0xA0 || cp == 0x200B || cp == 0xFEFF || cp == 0x200E || cp == 0x200F) cp = ' ';
    else if (cp == 0x203A || cp == 0x276F) cp = 187;
    if (cp > 255) cp = '?';
    if (cp < 32) cp = ' ';
    if (cp < 0x80) out[n++] = (char)cp;
    else { out[n++] = (char)(0xC0 | (cp >> 6)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
    return n;
}

static struct hs {
    int bold, head, pre, skip, in_title, li_depth, ol_n[8], ol_d[8], italic, quote, hide, jl_depth; char hide_tag[16], jl_tag[16];
    char word[260]; int wl;
} H;
static int style_now(void) {
    if (H.pre) return ST_PRE;
    if (dmode && nst) {                                  // tamaño y grosor según el CSS
        struct est *e = &est[nst - 1];
        if (e->size >= 28) return ST_H1;
        if (e->size >= 21) return ST_H2;
        if (e->bold || e->size >= 18) return ST_BOLD;
        return ST_NORMAL;
    }
    if (H.head == 1) return ST_H1;
    if (H.head == 2) return ST_H2;
    if (H.head >= 3) return ST_H3;
    if (cur_link >= 0) return ST_LINK;
    if (H.bold) return ST_BOLD;
    if (H.italic || H.quote) return ST_DIM;
    return ST_NORMAL;
}
static void flush_word(void) { if (H.wl) { put_word(H.word, H.wl, style_now()); H.wl = 0; } }
static int attr(const char *tag, int tl, const char *name, char *out, int max);
static int rmode;                                   // modo lectura activo en esta maquetación
static const char *clutter[] = { "nav", "menu", "toolbar", "sidebar", "footer", "cookie", "noprint", "portlet",
                                 "dropdown", "breadcrumb", "banner", "advert", "promo", "social", "share", "related",
                                 "indicator", "catlinks", "mw-editsection", "skip", 0 };
// En diseño original solo se quitan menús desplegables y piezas que la página
// esconde con JavaScript (Bega no lo ejecuta todavía, así que saldrían abiertas)
static const char *jsonly[] = { "dropdown", "vector-menu", "portlet", "sidebar", "skip", "toolbar", "cookie", "noprint",
                                 "indicator", "catlinks", "mw-editsection", "vector-pinnable", "modal", "popup", "overlay",
                                 "sr-only", "visually-hidden", "visuallyhidden", "screen-reader", "mw-jump-link", "a11y-hidden", "offscreen", 0 };
static int aria_hidden(const char *t, int tl) { char v[12]; return attr(t, tl, "aria-hidden", v, sizeof v) && ieq(v, "true", 4); }
// atributo HTML «hidden» (sin valor o con valor): el elemento no se muestra
static int has_hidden(const char *t, int tl) {
    char q = 0;
    for (int i = 1; i + 6 <= tl; i++) {
        char c = t[i];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') { q = c; continue; }
        if (is_sp(t[i - 1]) && ieq(t + i, "hidden", 6)) {
            char e = i + 6 < tl ? t[i + 6] : ' ';
            if (is_sp(e) || e == '=' || e == '/' || e == '>') return 1;
        }
    }
    return 0;
}
static int is_jsonly(const char *t, int tl) {
    char v[200], w[200];
    attr(t, tl, "class", v, sizeof v); attr(t, tl, "id", w, sizeof w);
    for (int i = 0; jsonly[i]; i++) if (has_sub(v, jsonly[i]) || has_sub(w, jsonly[i])) return 1;
    return 0;
}
static int is_clutter(const char *t, int tl) {
    char v[200], w[200];
    attr(t, tl, "class", v, sizeof v); attr(t, tl, "id", w, sizeof w);
    for (int i = 0; clutter[i]; i++) if (has_sub(v, clutter[i]) || has_sub(w, clutter[i])) return 1;
    return 0;
}
static void text_cp(int cp) {
    if (H.skip || H.hide) return;
    if (H.in_title) {
        int tl = ustrlen(W->title);
        if (is_sp(cp)) { if (tl && W->title[tl - 1] != ' ' && tl < 110) { W->title[tl] = ' '; W->title[tl + 1] = 0; } return; }
        char b[4]; int n = latin(cp, b);
        if (tl + n < 110) { mcpy(W->title + tl, b, n); W->title[tl + n] = 0; }
        return;
    }
    if (H.pre) {
        if (cp == '\n') { flush_word(); if (L.lh < line_h(ST_PRE)) L.lh = line_h(ST_PRE); L.at_line_start = 0; newline(); return; }
        if (cp == '\t') { for (int i = 0; i < 4; i++) text_cp(' '); return; }
        if (cp == ' ') { flush_word(); L.x += text_w(&MONO, " "); L.at_line_start = 0; return; }
    } else if (is_sp(cp)) { flush_word(); L.pend_space = 1; return; }
    char b[4]; int n = latin(cp, b);
    if (H.wl + n >= 250) flush_word();
    mcpy(H.word + H.wl, b, n); H.wl += n;
}
static int attr(const char *tag, int tl, const char *name, char *out, int max) {
    int nl = ustrlen(name);
    for (int i = 0; i + nl < tl; i++) {
        if (!ieq(tag + i, name, nl) || (i && !is_sp(tag[i - 1]))) continue;
        int j = i + nl; while (j < tl && is_sp(tag[j])) j++;
        if (j >= tl || tag[j] != '=') continue;
        j++; while (j < tl && is_sp(tag[j])) j++;
        char q = (tag[j] == '"' || tag[j] == '\'') ? tag[j++] : 0;
        int k = 0;
        while (j < tl && (q ? tag[j] != q : !is_sp(tag[j]) && tag[j] != '>') && k < max - 1) {
            if (tag[j] == '&' && ieq(tag + j, "&amp;", 5)) { out[k++] = '&'; j += 5; continue; }
            out[k++] = tag[j++];
        }
        out[k] = 0; return 1;
    }
    out[0] = 0; return 0;
}
static int new_link(const char *href) {
    int n = ustrlen(href);
    if (W->nlinks >= NLINKS || W->hreflen + n + 1 >= HREFMAX) return -1;
    W->link_off[W->nlinks] = W->hreflen;
    mcpy(W->hrefs + W->hreflen, href, n + 1); W->hreflen += n + 1;
    return W->nlinks++;
}
static void set_left(int l) { L.left = l; if (L.at_line_start) L.x = l; }
static void put_text_item(int x, const char *b, int st) {      // texto suelto (números de lista)
    int bw = text_w(&F16, b), n = ustrlen(b);
    if (W->poollen + n + 1 >= POOLMAX) return;
    struct item *it = add_item(IT_TEXT, st, x - bw, L.y, bw, 27);
    if (!it) return;
    mcpy(W->pool + W->poollen, b, n + 1); it->len = n; W->poollen += n + 1; it->link = -1;
}

static int is_void(const char *n) {
    static const char *v[] = { "br", "img", "input", "hr", "meta", "link", "area", "base", "col", "embed", "source", "track", "wbr", "param", "!doctype", 0 };
    for (int i = 0; v[i]; i++) if (!ustrcmp_(n, v[i])) return 1;
    return 0;
}
static int is_block(const char *n) {
    static const char *v[] = { "div", "section", "header", "footer", "nav", "main", "article", "aside", "table", "td", "th", "ul", "ol",
                               "form", "center", "p", "h1", "h2", "h3", "h4", "h5", "h6", "li", "blockquote", "pre", "figure", 0 };
    for (int i = 0; v[i]; i++) if (!ustrcmp_(n, v[i])) return 1;
    return 0;
}
// Abrir un elemento: calcular su estilo (heredando del padre). 1 = está oculto
static int css_push(const char *nm, const char *t, int tl) {
    if (nst >= NST) return 0;
    struct est *p = nst ? &est[nst - 1] : 0, *e = &est[nst];
    struct celem *c = &cel[nst];
    ustrcpy(c->tag, nm, 12);
    attr(t, tl, "id", c->id, sizeof c->id);
    attr(t, tl, "class", c->cls, sizeof c->cls);
    nst++;
    char sty[400]; int sl = attr(t, tl, "style", sty, sizeof sty) ? ustrlen(sty) : 0;
    struct cdecl d; css_compute(cel, nst, sty, sl, &d);
    if ((d.set & CS_HIDE) && d.hide) { nst--; return 1; }
    e->col = p ? p->col : DTEXT; e->bold = p ? p->bold : 0; e->italic = p ? p->italic : 0;
    e->size = p ? p->size : 16; e->align = p ? p->align : 0; e->box = -1;
    if (!ustrcmp_(nm, "h1")) { e->size = 32; e->bold = 1; } else if (!ustrcmp_(nm, "h2")) { e->size = 24; e->bold = 1; }
    else if (!ustrcmp_(nm, "h3")) { e->size = 19; e->bold = 1; } else if (nm[0] == 'h' && nm[1] >= '4' && nm[1] <= '6' && !nm[2]) e->bold = 1;
    else if (!ustrcmp_(nm, "b") || !ustrcmp_(nm, "strong") || !ustrcmp_(nm, "th")) e->bold = 1;
    else if (!ustrcmp_(nm, "center")) e->align = 1;
    else if (!ustrcmp_(nm, "a")) e->col = DLINK;
    else if (!ustrcmp_(nm, "small")) e->size = 13;
    if (d.set & CS_COLOR) e->col = d.color;
    if (d.set & CS_BOLD) e->bold = d.bold;
    if (d.set & CS_ITALIC) e->italic = d.italic;
    if (d.set & CS_SIZE) e->size = d.size;
    if (d.set & CS_ALIGN) e->align = d.align;
    { char al[12]; if (attr(t, tl, "align", al, 12) && (al[0] == 'c' || al[0] == 'C')) e->align = 1; }
    if ((d.set & CS_BG) && d.bg != 0x1000000) {
        if (!ustrcmp_(nm, "body") || !ustrcmp_(nm, "html")) W->page_bg = d.bg;
        else if (is_block(nm) && d.bg != W->page_bg) {          // caja con fondo de color
            newline();
            struct item *b = add_item(IT_BOX, ST_NORMAL, L.col0 - 12, L.y, L.right - L.col0 + 24, 0);
            if (b) { b->col = d.bg | 0xFF000000u; b->link = -1; e->box = W->nit - 1; L.y += 8; }
        }
    }
    return 0;
}
static void css_pop(const char *nm) {
    int k = nst - 1; while (k >= 0 && k >= nst - 12 && ustrcmp_(cel[k].tag, nm)) k--;
    if (k < 0 || k < nst - 12) return;
    for (int i = nst - 1; i >= k; i--) if (est[i].box >= 0 && est[i].box < W->nit) {
        newline(); L.y += 8;
        struct item *b = &W->it[est[i].box]; int h = L.y - b->y; b->h = (short)(h > 32000 ? 32000 : h);
    }
    nst = k;
}

static void tag(const char *t, int tl) {
    int close = 0;
    if (tl && t[0] == '/') { close = 1; t++; tl--; }
    char nm[16]; int n = 0;
    while (n < tl && n < 15 && !is_sp(t[n]) && t[n] != '/' && t[n] != '>') { nm[n] = (char)lower(t[n]); n++; }
    nm[n] = 0;
#define IS(x) (!ustrcmp_(nm, x))
    if (H.hide) {                                          // dentro de un menú o barra: se salta entero
        if (IS(H.hide_tag)) { if (close) H.hide--; else if (tl && t[tl - 1] != '/') H.hide++; }
        return;
    }
    // elementos con clic de JavaScript (data-bega-click los pone el DOM de Bega): se pulsan como enlaces
    if (H.jl_depth && IS(H.jl_tag) && !is_void(nm)) {
        if (close) { if (--H.jl_depth == 0) { flush_word(); cur_link = -1; L.x += 14; } } else H.jl_depth++;
    } else if (!close && !H.skip && cur_link < 0 && !IS("a") && !is_void(nm)) {
        char v[12];
        if (attr(t, tl, "data-bega-click", v, sizeof v)) {
            char h[24] = "bega-click:"; ustrcat(h, v, 24);
            flush_word(); cur_link = new_link(h); ustrcpy(H.jl_tag, nm, 16); H.jl_depth = 1;
            if (!L.at_line_start) L.x += 14;                    // sitio para el fondo del botón
            L.pend_space = 0;
        }
    }
    if (dmode && !close && !H.skip && (IS("div") || IS("ul") || IS("section") || IS("nav") || IS("span") || IS("label") || IS("input") || IS("a") || IS("li") || IS("p"))
        && (is_jsonly(t, tl) || ((IS("span") || IS("div") || IS("a")) && aria_hidden(t, tl)))) {
        flush_word(); if (!IS("input") && !IS("label")) { H.hide = 1; ustrcpy(H.hide_tag, nm, 16); } return;
    }
    if (rmode && !close && !H.skip && (IS("nav") || IS("aside") || IS("footer") ||
        ((IS("div") || IS("ul") || IS("section") || IS("span") || IS("table") || IS("header")) && is_clutter(t, tl)))) {
        flush_word(); H.hide = 1; ustrcpy(H.hide_tag, nm, 16); return;
    }
    if (IS("button") && (H.jl_depth || (close && !H.skip))) { if (!close) { flush_word(); } else { flush_word(); L.pend_space = 1; } if (!(close && H.skip)) return; }
    if (IS("script") || IS("style") || IS("noscript") || IS("svg") || IS("template") || IS("select") || IS("button") || IS("textarea")) {
        if (close) { if (H.skip) H.skip--; } else H.skip++;
        return;
    }
    if (IS("title")) { H.in_title = !close; return; }
    if (H.skip) return;
    flush_word();
    if (!close && !is_void(nm) && (tl == 0 || t[tl - 1] != '/') && has_hidden(t, tl)) { H.hide = 1; ustrcpy(H.hide_tag, nm, 16); return; }
    if (dmode) {
        if (close) css_pop(nm);
        else if (!is_void(nm) && (tl == 0 || t[tl - 1] != '/') && css_push(nm, t, tl)) { H.hide = 1; ustrcpy(H.hide_tag, nm, 16); return; }
    }
    if (IS("br")) { newline(); return; }
    if (IS("p") || IS("div") || IS("section") || IS("article") || IS("header") || IS("footer") || IS("nav") ||
        IS("table") || IS("tr") || IS("form") || IS("center") || IS("main") || IS("dl") || IS("dt") || IS("figure") ||
        IS("aside") || IS("figcaption") || IS("details") || IS("summary")) {
        vgap(IS("p") ? 14 : IS("tr") || IS("dt") ? 2 : 6); return;
    }
    if (IS("blockquote") || IS("dd")) {
        vgap(8);
        if (close) { H.quote = H.quote ? H.quote - 1 : 0; set_left(L.left - 24); }
        else { H.quote++; set_left(L.left + 24); add_item(IT_QUOTE, ST_NORMAL, L.left - 16, L.y, 3, 27); }
        if (L.left < L.col0) set_left(L.col0);
        return;
    }
    if (IS("td") || IS("th")) { if (!close) L.pend_space = 1; if (IS("th")) H.bold = !close; return; }
    if (n == 2 && nm[0] == 'h' && nm[1] >= '1' && nm[1] <= '6') {
        int lv = nm[1] - '0';
        vgap(close ? 10 : (lv <= 2 ? 26 : 18));
        H.head = close ? 0 : lv;
        if (close) cur_out = -1;
        else if (lv <= 3 && W->nout < NOUT && cur_link < 0) {
            cur_out = W->nout++; W->out[cur_out].y = L.y; W->out[cur_out].level = lv; W->out[cur_out].t[0] = 0;
        }
        return;
    }
    if (IS("b") || IS("strong")) { H.bold += close ? -1 : 1; if (H.bold < 0) H.bold = 0; return; }
    if (IS("i") || IS("em") || IS("small") || IS("cite")) { H.italic += close ? -1 : 1; if (H.italic < 0) H.italic = 0; return; }
    if (IS("pre")) { vgap(10); H.pre = !close; return; }
    if (IS("ul") || IS("ol")) {
        vgap(close ? 8 : 4);
        if (close) { if (H.li_depth) H.li_depth--; }
        else if (H.li_depth < 7) { H.li_depth++; H.ol_d[H.li_depth] = IS("ol"); H.ol_n[H.li_depth] = 0; }
        set_left(L.col0 + H.li_depth * 26);
        return;
    }
    if (IS("li")) {
        if (close) return;
        int empty = W->nit && W->it[W->nit - 1].kind == IT_BULLET && L.at_line_start;   // <li> anterior vacío
        if (empty) W->nit--;
        newline(); if (!empty) L.y += 4;
        int d = H.li_depth ? H.li_depth : 1;
        set_left(L.col0 + d * 26);
        if (H.ol_d[d]) { char b[12]; itoa_u(b, (u64)++H.ol_n[d]); ustrcat(b, ".", 12); put_text_item(L.left - 8, b, ST_DIM); }
        else { struct item *it = add_item(IT_BULLET, ST_NORMAL, L.left - 15, L.y + 11, 5, 5); if (it) it->link = -1; }
        return;
    }
    if (IS("hr")) { vgap(10); add_item(IT_HR, ST_NORMAL, L.col0, L.y, L.right - L.col0, 1); L.y += 12; return; }
    if (IS("a")) {
        if (close) { cur_link = -1; return; }
        char href[400];
        if (attr(t, tl, "href", href, sizeof href) && href[0] && !pfx(href, "javascript:") && !pfx(href, "mailto:")) cur_link = new_link(href);
        return;
    }
    if (IS("img") && !close) {
        char src[400], v[16]; int aw = 0, ah = 0;
        if (attr(t, tl, "width", v, 16)) for (int i = 0; v[i] >= '0' && v[i] <= '9'; i++) aw = aw * 10 + v[i] - '0';
        if (attr(t, tl, "height", v, 16)) for (int i = 0; v[i] >= '0' && v[i] <= '9'; i++) ah = ah * 10 + v[i] - '0';
        if ((aw && aw <= 2) || (ah && ah <= 2)) return;            // píxeles espía
        if (attr(t, tl, "src", src, sizeof src) && src[0] && !pfx(src, "data:")) {
            char abs[UMAX]; resolve_href(src, abs);
            int id = img_slot(abs, aw, ah);
            int maxw = L.right - L.col0;
            int w = 0, h = 0;
            if (id >= 0 && imgs[id].state == 2) { w = imgs[id].w; h = imgs[id].h; if (aw && ah) { w = aw; h = ah; } if (w > maxw) { h = h * maxw / w; w = maxw; } if (h > 900) { w = w * 900 / h; h = 900; } }
            else if (id >= 0 && imgs[id].state != 3 && aw && ah) { w = aw; h = ah; if (w > maxw) { h = h * maxw / w; w = maxw; } }
            if (w && h) {
                struct item *it;
                if (w > maxw / 2) {                                    // imagen grande: en su propia línea
                    flush_word(); newline();
                    it = add_item(IT_IMG, ST_NORMAL, L.col0, L.y, w, h);
                    L.y += h + 10; L.at_line_start = 1; L.x = L.left;
                } else {
                    if (!L.at_line_start && L.x + w > L.right) newline();
                    it = add_item(IT_IMG, ST_NORMAL, L.x, L.y, w, h);
                    L.x += w + 6; L.at_line_start = 0; if (h + 4 > L.lh) L.lh = h + 4;
                }
                if (it) it->off = id;
                return;
            }
        }
        char alt[120];
        // Imagen que no se puede dibujar (SVG, formato raro): si es un enlace, su texto alternativo
        // hace de texto del enlace; si es decorativa, no se enseña nada.
        if (cur_link >= 0 && attr(t, tl, "alt", alt, sizeof alt) && alt[0]) {
            char b[140]; ustrcpy(b, alt, 140);
            int st = ST_LINK;
            int i = 0, s0 = 0;
            for (;; i++) if (!b[i] || b[i] == ' ') { put_word(b + s0, i - s0, st); L.pend_space = 1; if (!b[i]) break; s0 = i + 1; }
        }
        return;
    }
    if (IS("input") && !close && !W->has_field) {
        char ty[20], nmv[40];
        attr(t, tl, "type", ty, sizeof ty);
        if (ty[0] && !ieq(ty, "text", 4) && !ieq(ty, "search", 6)) return;
        if (!attr(t, tl, "name", nmv, sizeof nmv)) return;
        W->has_field = 1; ustrcpy(W->form_name, nmv, 40);
        if (!attr(t, tl, "placeholder", W->fph, sizeof W->fph)) W->fph[0] = 0;
        if (!W->form_action[0]) ustrcpy(W->form_action, "?", UMAX);
        char val[120]; if (attr(t, tl, "value", val, sizeof val)) { ustrcpy(W->field, val, 120); W->fieldlen = ustrlen(W->field); }
        int fw = L.right - L.col0 < 420 ? L.right - L.col0 : 420;
        if (L.x + fw > L.right) newline();
        add_item(IT_FIELD, ST_NORMAL, L.x + 2, L.y, fw, 36);
        L.x += fw + 14; L.lh = 46; L.at_line_start = 0;
        return;
    }
}
static void scan_form(const char *h, int n) {
    for (int i = 0; i + 5 < n; i++) {
        if (h[i] == '<' && ieq(h + i + 1, "form", 4)) {
            int j = i; while (j < n && h[j] != '>') j++;
            char act[UMAX], meth[12]; attr(h + i + 1, j - i - 1, "action", act, sizeof act);
            ustrcpy(W->form_action, act[0] ? act : "?", UMAX);
            W->form_post = attr(h + i + 1, j - i - 1, "method", meth, 12) && (meth[0] == 'p' || meth[0] == 'P');
            W->hidden[0] = 0;                                         // campos ocultos de ese formulario
            int e = j; while (e + 6 < n && !(h[e] == '<' && h[e + 1] == '/' && ieq(h + e + 2, "form", 4))) e++;
            for (int k = j; k < e; k++) if (h[k] == '<' && ieq(h + k + 1, "input", 5)) {
                int z = k; while (z < e && h[z] != '>') z++;
                char ty[16], nm[48], val[160];
                if (attr(h + k + 1, z - k - 1, "type", ty, 16) && ieq(ty, "hidden", 6) && attr(h + k + 1, z - k - 1, "name", nm, 48)) {
                    attr(h + k + 1, z - k - 1, "value", val, 160);
                    if (ustrlen(W->hidden) + ustrlen(nm) + ustrlen(val) * 3 + 4 < 690) {
                        if (W->hidden[0]) ustrcat(W->hidden, "&", 700);
                        ustrcat(W->hidden, nm, 700); ustrcat(W->hidden, "=", 700); urlenc(W->hidden, 700, val);
                    }
                }
            }
            return;
        }
    }
}
static int utf8_ok(const char *s, int n) {
    for (int i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c < 0x80) continue;
        int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
        if (k < 0 || i + k >= n) return 0;
        for (int j = 1; j <= k; j++) if (((u8)s[i + j] & 0xC0) != 0x80) return 0;
        i += k;
    }
    return 1;
}
static void reset_page(void) {
    RM = 0;
    W->nit = 0; W->poollen = 0; W->nlinks = 0; W->hreflen = 0; W->has_field = 0; W->title[0] = 0;
    W->form_action[0] = 0; W->field[0] = 0; W->fieldlen = 0; W->field_focus = 0; W->hover = -1;
    W->nout = 0; W->show_out = 0; W->nsum = -1; W->show_sum = 0; W->words = 0; W->scroll = 0; W->home = 0;
}
static void put_sentence(const char *s, int st) {
    int s0 = 0;
    for (int i = 0;; i++) if (!s[i] || s[i] == ' ') { put_word(s + s0, i - s0, st); L.pend_space = 1; if (!s[i]) break; s0 = i + 1; }
}
static void layout_html(const char *h, int n, int plain) {
    reset_page();
    for (int i = 0; i < (int)sizeof H; i++) ((u8 *)&H)[i] = 0;
    cur_link = -1; cur_out = -1;
    int cw = W->width - 2 * MARGIN; if (cw > (dmode ? 960 : COLW)) cw = dmode ? 960 : COLW;
    nst = 0; line_first = 0; W->page_bg = dmode ? 0xFFFFFF : 0x1A1A1D;
    L.col0 = (W->width - cw) / 2; L.right = L.col0 + cw;
    L.left = L.col0; L.x = L.col0; L.y = TOOL_H + 30; L.lh = 27; L.at_line_start = 1; L.pend_space = 0;
    if (W->notice[0]) {                               // aviso de Bega sobre esta página
        add_item(IT_QUOTE, ST_NORMAL, L.col0, L.y, 3, 54);
        set_left(L.col0 + 16); put_sentence(W->notice, ST_DIM);
        set_left(L.col0); vgap(22);
    }
    if (plain) H.pre = 1; else scan_form(h, n);
    int utf = utf8_ok(h, n);
    for (int i = 0; i < n; ) {
        u8 c = (u8)h[i];
        if (!plain && c == '<') {
            if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') {
                int j = i + 4; while (j + 2 < n && !(h[j] == '-' && h[j + 1] == '-' && h[j + 2] == '>')) j++;
                i = j + 3; continue;
            }
            int j = i + 1; char q = 0;
            while (j < n && (q || h[j] != '>')) { if (q && h[j] == q) q = 0; else if (!q && (h[j] == '"' || h[j] == '\'') && j > i + 1 && h[j - 1] == '=') q = h[j]; j++; }
            if (H.skip) { if (h[i + 1] == '/') tag(h + i + 1, j - i - 1); }
            else if (h[i + 1] != '!' && h[i + 1] != '?') tag(h + i + 1, j - i - 1);
            i = j + 1; continue;
        }
        if (!plain && c == '&') {
            int j = i + 1, cp = -2;
            if (j < n && h[j] == '#') {
                j++; int hex = j < n && (h[j] == 'x' || h[j] == 'X'); if (hex) j++;
                int v = 0, d = 0;
                while (j < n && d < 7) { int ch = h[j], dv = ch >= '0' && ch <= '9' ? ch - '0' : hex && lower(ch) >= 'a' && lower(ch) <= 'f' ? lower(ch) - 'a' + 10 : -1;
                                         if (dv < 0) break; v = v * (hex ? 16 : 10) + dv; j++; d++; }
                if (d) cp = v;
            } else {
                for (const struct ent *e = ents; e->n; e++) {
                    int l = ustrlen(e->n);
                    if (j + l <= n) { int ok = 1; for (int k = 0; k < l; k++) if (h[j + k] != e->n[k]) ok = 0;
                                      if (ok) { cp = e->cp; j += l; break; } }
                }
            }
            if (cp != -2) { if (j < n && h[j] == ';') j++; text_cp(cp); i = j; continue; }
            text_cp('&'); i++; continue;
        }
        int cp = c, adv = 1;
        if (utf && c >= 0xC0) {
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            cp = c & (0x3F >> k);
            for (int j = 1; j <= k && i + j < n; j++) cp = cp << 6 | (h[i + j] & 0x3F);
            adv = k + 1;
        }
        text_cp(cp); i += adv;
    }
    flush_word(); newline();
    int bottom = TOOL_H + 40;
    for (int i = 0; i < W->nit; i++) if (W->it[i].y + W->it[i].h > bottom) bottom = W->it[i].y + W->it[i].h;
    W->page_h = bottom + 60;
    int k = 0; for (int i = 0; i < W->nout; i++) if (W->out[i].t[0]) W->out[k++] = W->out[i];
    W->nout = k;
}
static void show_html(const char *h) { layout_html(h, ustrlen(h), 0); }
// Modo lectura: si la página marca su contenido principal (<main> o role="main"),
// se muestra solo eso; menús, cabeceras y pies se quedan fuera. Un botón lo alterna.
static int find_ci(const char *h, int n, int from, const char *w) {
    int l = ustrlen(w);
    for (int i = from; i + l <= n; i++) if (ieq(h + i, w, l)) return i;
    return -1;
}
static void css_collect(char *h, int n) {               // <style> de la página + hojas externas ya descargadas
    css_reset();
    for (int i = 0; i < nsheets; i++) if (sheets[i].state == 2) css_add(sheets[i].txt, sheets[i].len);
    for (int a = 0; (a = find_ci(h, n, a, "<style")) >= 0; ) {
        int b = find_ci(h, n, a, ">"); if (b < 0) break;
        int c = find_ci(h, n, b, "</style"); if (c < 0) break;
        css_add(h + b + 1, c - b - 1); a = c + 7;
    }
    for (int a = 0; nsheets < 8 && (a = find_ci(h, n, a, "<link")) >= 0; a += 5) {   // hojas externas: a la cola
        int b = find_ci(h, n, a, ">"); if (b < 0) break;
        char rel[40], href[400];
        if (!attr(h + a + 1, b - a - 1, "rel", rel, 40) || !has_sub(rel, "stylesheet")) continue;
        if (!attr(h + a + 1, b - a - 1, "href", href, 400) || !href[0]) continue;
        char abs[UMAX]; resolve_href(href, abs);
        int dup = 0; for (int i = 0; i < nsheets; i++) if (!ustrcmp_(sheets[i].url, abs)) dup = 1;
        if (!dup) { ustrcpy(sheets[nsheets].url, abs, 300); sheets[nsheets].state = 0; sheets[nsheets].tries = 0; nsheets++; }
    }
}
static void layout_page(char *h, int n, int plain) {
    W->can_read = !plain;
    dmode = !W->reader && !plain;
    if (dmode) {
        int keep_t = W->title[0]; char t[120]; ustrcpy(t, W->title, 120);
        reset_page(); if (keep_t) ustrcpy(W->title, t, 120);
        RM = 1; dmode = 0; W->can_read = 1;
        rm_parsed = 0; rm_render(h, n, 2);
        if (sheets_pending()) { rm_hold = 1; rm_hold_t = bega_time() / 1000000; }
        return;
    }
    RM = 0;
    if (!plain) {
        int a = find_ci(h, n, 0, "<main"), b = -1;
        if (a < 0) { a = find_ci(h, n, 0, "role=\"main\""); while (a > 0 && h[a] != '<') a--; }
        if (a >= 0) { int k = a; while ((k = find_ci(h, n, k + 1, "</main>")) >= 0) b = k; }
        if (a > 0) {
            W->can_read = 1;
            if (W->reader) {
                rmode = 1;
                char title[120]; title[0] = 0;                    // el título está fuera de <main>
                int t0 = find_ci(h, a, 0, "<title");
                if (t0 >= 0) { int t1 = find_ci(h, a, t0, ">"), t2 = find_ci(h, a, t0, "</title>");
                               if (t1 > 0 && t2 > t1) { int k = 0; for (int i = t1 + 1; i < t2 && k < 118; i++) title[k++] = h[i] == '\n' ? ' ' : h[i]; title[k] = 0; } }
                layout_html(h + a, (b > a ? b : n) - a, 0);
                if (title[0] && !W->title[0]) {
                    static char tb[160]; ustrcpy(tb, "<title>", 160); ustrcat(tb, title, 160); ustrcat(tb, "</title>", 160);
                    for (int i = 0; tb[i]; i++) { if (tb[i] == '&' && tb[i+1] == 'a' && tb[i+2] == 'm' && tb[i+3] == 'p' && tb[i+4] == ';') { int j = i + 1; while (tb[j + 4]) { tb[j] = tb[j + 4]; j++; } tb[j] = 0; } }
                    int k = 7; int m = 0; while (tb[k] && tb[k] != '<' && m < 118) W->title[m++] = tb[k++]; W->title[m] = 0;
                }
                W->can_read = 1; rmode = 0;
                return;
            }
        }
    }
    int cr = W->can_read;
    rmode = W->reader && !plain;                       // sin <main>: página entera, sin menús
    layout_html(h, n, plain);
    rmode = 0;
    W->can_read = cr;
}
static void show_error(const char *title, const char *msg, const char *extra_link, const char *extra_text) {
    static char b[2048];
    ustrcpy(b, "<title>", 2048); ustrcat(b, title, 2048); ustrcat(b, "</title><h1>", 2048); ustrcat(b, title, 2048);
    ustrcat(b, "</h1><p>", 2048); ustrcat(b, msg, 2048); ustrcat(b, "</p>", 2048);
    if (extra_link) { ustrcat(b, "<p><a href=\"", 2048); ustrcat(b, extra_link, 2048); ustrcat(b, "\">", 2048);
                      ustrcat(b, extra_text, 2048); ustrcat(b, "</a></p>", 2048); }
    ustrcat(b, "<p><a href=\"bega:inicio\">Volver al inicio</a></p>", 2048);
    W->notice[0] = 0; W->secure_page = 0; W->can_read = 0;
    show_html(b);
}

// ---------------- URL ----------------
static void set_status(const char *s) { if (ustrcmp_(s, W->status)) { ustrcpy(W->status, s, 120); tdamage(); } }
static int parse_url(const char *u) {
    W->https = 0; W->port = 80;
    if (pfx(u, "http://")) u += 7;
    else if (pfx(u, "https://")) { u += 8; W->https = 1; W->port = 443; }
    else if (pfx(u, "bega:") || !*u) return 0;
    int i = 0; while (u[i] && u[i] != '/' && u[i] != ':' && u[i] != '?' && u[i] != '#' && i < 79) { W->host[i] = (char)lower(u[i]); i++; }
    W->host[i] = 0;
    if (u[i] == ':') { i++; int p = 0; while (u[i] >= '0' && u[i] <= '9') p = p * 10 + u[i++] - '0'; if (p > 0 && p < 65536) W->port = p; }
    while (u[i] && u[i] != '/' && u[i] != '?' && u[i] != '#') i++;
    int k = 0;
    if (u[i] != '/') W->path[k++] = '/';
    while (u[i] && u[i] != '#' && k < UMAX - 4) { char c = u[i++]; if (c == ' ') { W->path[k++] = '%'; W->path[k++] = '2'; c = '0'; } W->path[k++] = c; }
    W->path[k] = 0;
    return W->host[0] ? 1 : 0;
}
static void origin(char *out) {
    ustrcpy(out, W->https ? "https://" : "http://", UMAX); ustrcat(out, W->host, UMAX);
    if (W->port != (W->https ? 443 : 80)) { char b[8]; ustrcat(out, ":", UMAX); ustrcat(out, itoa_u(b, (u64)W->port), UMAX); }
}
static void current_url(char *out) { origin(out); ustrcat(out, W->path, UMAX); }
static void resolve_href_n(const char *href, char *out, int max) {
    if (pfx(href, "http://") || pfx(href, "https://") || pfx(href, "bega:")) { ustrcpy(out, href, max); return; }
    if (href[0] == '/' && href[1] == '/') { ustrcpy(out, W->https ? "https:" : "http:", max); ustrcat(out, href, max); return; }
    origin(out);
    if (href[0] == '/') { ustrcat(out, href, max); return; }
    char dir[UMAX]; ustrcpy(dir, W->path, UMAX);
    for (int i = 0; dir[i]; i++) if (dir[i] == '?') { dir[i] = 0; break; }
    if (href[0] == '?') { ustrcat(out, dir, max); ustrcat(out, href, max); return; }
    int e = ustrlen(dir); while (e > 0 && dir[e - 1] != '/') e--; dir[e] = 0;
    while (pfx(href, "./")) href += 2;
    while (pfx(href, "../")) { href += 3; if (e > 1) { e--; while (e > 0 && dir[e - 1] != '/') e--; dir[e] = 0; } }
    ustrcat(out, dir, max); ustrcat(out, href, max);
}
static void resolve_href(const char *href, char *out) { resolve_href_n(href, out, UMAX); }
static void urlenc(char *dst, int max, const char *src) {
    int k = ustrlen(dst);
    for (int i = 0; src[i] && k < max - 4; i++) {
        u8 c = (u8)src[i];
        if (c == ' ') dst[k++] = '+';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') dst[k++] = (char)c;
        else { const char *hx = "0123456789ABCDEF"; dst[k++] = '%'; dst[k++] = hx[c >> 4]; dst[k++] = hx[c & 15]; }
    }
    dst[k] = 0;
}
static int query_param(const char *path, const char *name, char *out, int max) {
    int nl = ustrlen(name);
    for (int i = 0; path[i]; i++) {
        if ((path[i] == '?' || path[i] == '&') && ieq(path + i + 1, name, nl) && path[i + 1 + nl] == '=') {
            int k = 0; const char *p = path + i + 2 + nl;
            while (*p && *p != '&' && k < max - 1) {
                if (*p == '+') { out[k++] = ' '; p++; }
                else if (*p == '%' && p[1] && p[2]) { int v = 0; for (int j = 1; j <= 2; j++) { int c = lower(p[j]); v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c - '0'); } out[k++] = (char)v; p += 3; }
                else out[k++] = *p++;
            }
            out[k] = 0; return 1;
        }
    }
    return 0;
}

// ---------------- JavaScript de la página (QuickJS + DOM de Bega) ----------------
// La página se dibuja primero tal cual llega; luego se ejecutan sus <script> en orden (los
// externos se descargan uno a uno) y, cada vez que el JavaScript cambia el DOM, se vuelve a
// dibujar con el HTML nuevo. Temporizadores, promesas, fetch y clics siguen funcionando.
static struct {
    int active, n, next, ready, fetching, relayout, ran, failed;
    struct fetch f;
#define JREQ_MAX (12 << 20)
#define NRQ 4                                     // peticiones de la página a la vez (como un navegador)
    struct jrq { struct fetch rf; int id, busy; char url[4096]; char body[64 * 1024]; } rq[NRQ];
    char *html; int hlen;
    u64 last_layout, t_start;
    int frame; char frame_url[600]; char *outer; int outer_len;   // página de Bega con un marco (el reproductor de YouTube)
} J;
#define BEGA_APP_REFERER "https://io.github.arnaubaeza3.bega/"
static int yt_embed(const char *host, const char *path);
static void mse_close(void);
// Consola: últimas líneas que ha escrito la página (console.log, errores)
#define NCON 60
static char con_l[NCON][180]; static int con_n, con_h;
static void con_add(const char *s) {
    char *d = con_l[(con_h + con_n) % NCON]; int k = 0;
    for (; s[k] && k < 178; k++) d[k] = s[k] == '\n' ? ' ' : s[k]; d[k] = 0;
    if (con_n < NCON) con_n++; else con_h = (con_h + 1) % NCON;
}
static int data_file(const char *name, int create);
static int js_gen;                                  // cambia con cada página (descargas de scripts por adelantado)
static void js_stop(void) {
    con_n = con_h = 0; js_gen++;
    mse_close();
    ws_close_all();
    if (J.active || bjs_active()) bjs_page_end();
    fetch_reset(&J.f); for (int i = 0; i < NRQ; i++) { fetch_reset(&J.rq[i].rf); J.rq[i].busy = 0; }
    if (J.html) { bjs_free(J.html); J.html = 0; }
    J.active = 0; J.n = J.next = J.ready = J.fetching = J.relayout = J.ran = J.failed = 0; J.frame = 0; J.frame_url[0] = 0; J.f.xhdr[0] = 0;
}
static char status_base[80];
static void js_status(void) {
    char b[12];
    ustrcpy(W->jsinfo, "JS ", 40); ustrcat(W->jsinfo, itoa_u(b, (u64)J.ran), 40); ustrcat(W->jsinfo, "/", 40); ustrcat(W->jsinfo, itoa_u(b, (u64)J.n), 40);
    int e = bjs_errors(); if (e) { ustrcat(W->jsinfo, " · ", 40); ustrcat(W->jsinfo, itoa_u(b, (u64)e), 40); ustrcat(W->jsinfo, e == 1 ? " error" : " errores", 40); }
    if (status_base[0] && W->lstate == L_IDLE) { char st[130]; ustrcpy(st, status_base, 130); ustrcat(st, " · ", 130); ustrcat(st, W->jsinfo, 130); set_status(st); }
}
static void js_begin(const char *body, int bl) {
    js_stop();
    char url[UMAX]; current_url(url);
    bjs_set_referrer(yt_embed(W->host, W->path) ? BEGA_APP_REFERER : "");
    if (W->w) bjs_set_viewport(W->w->w - 2, W->w->h - 38 - TOOL_H);
    int n = bjs_page_begin(body, bl, url);
    if (n <= 0) { if (n == 0) bjs_page_end(); return; }
    J.active = 1; J.n = n; J.t_start = bega_time() / 1000000;
    js_status();
}
// ---- Un marco dentro de una vista de Bega (p. ej. el reproductor de YouTube dentro de la página del vídeo) ----
// Bega descarga la página del marco y la une con la de fuera en un solo documento: su <head> va
// primero (y luego el nuestro, que manda) y su <body> se coloca donde estaba el marco. El JavaScript
// de la página del marco funciona como si estuviera sola (su dirección es la del marco).
static int frame_part(const char *h, int n, const char *tag, int *a, int *b) {   // contenido de <tag ...> ... </tag>
    char o[16] = "<", c[16] = "</"; ustrcat(o, tag, 16); ustrcat(c, tag, 16);
    int i = find_ci(h, n, 0, o); if (i < 0) return 0;
    while (i < n && h[i] != '>') i++; if (i >= n) return 0;
    int e = find_ci(h, n, i, c); if (e < 0) e = n;
    *a = i + 1; *b = e; return 1;
}
static void js_frame_start(const char *outer, int ol, const char *src) {
    js_stop();
    if (!J.outer) J.outer = ui_alloc(800 * 1024); if (!J.outer || ol >= 800 * 1024) return;
    mcpy(J.outer, outer, ol); J.outer[ol] = 0; J.outer_len = ol;
    ustrcpy(J.frame_url, src, sizeof J.frame_url);
    ustrcpy(J.f.xhdr, (pfx(src, "https://www.youtube.com/embed/") || pfx(src, "https://www.youtube-nocookie.com/embed/")) ? "Referer: " BEGA_APP_REFERER "\r\n" : "", sizeof J.f.xhdr);
    if (fetch_start(&J.f, src) != 0) { J.f.xhdr[0] = 0; return; }
    J.frame = 1; J.active = 1; J.n = 0;
}
static int js_frame_poll(void) {                         // 1 mientras se descarga el marco
    if (fetch_poll(&J.f)) return 1;
    J.frame = 0; J.f.xhdr[0] = 0;
    if (!fetch_ok(&J.f) || J.f.blen <= 0) { logmsg("marco: no se pudo descargar\n"); fetch_reset(&J.f); J.active = 0; return 0; }
    const char *I = (const char *)J.f.body; int il = J.f.blen; const char *O = J.outer; int ol = J.outer_len;
    int ih0, ih1, ib0, ib1, oh0, oh1, ob0, ob1;
    if (!frame_part(I, il, "head", &ih0, &ih1)) ih0 = ih1 = 0;
    if (!frame_part(I, il, "body", &ib0, &ib1)) { ib0 = ih1; ib1 = il; }
    if (!frame_part(O, ol, "head", &oh0, &oh1)) oh0 = oh1 = 0;
    if (!frame_part(O, ol, "body", &ob0, &ob1)) { fetch_reset(&J.f); J.active = 0; return 0; }
    int m0 = find_ci(O, ol, 0, "<!--bega-frame-->"), m1 = m0 >= 0 ? find_ci(O, ol, m0, "<!--/bega-frame-->") : -1;
    if (m0 < 0 || m1 < 0) { fetch_reset(&J.f); J.active = 0; return 0; }
    int bt0 = find_ci(O, ol, 0, "<body");                 // la etiqueta <body ...> de fuera, con sus atributos
    int cap = ol + il + 256; static char *M; static int mcap;      // (el búfer se reutiliza)
    if (!M || mcap < cap) { int nc = cap < (2 << 20) ? (2 << 20) : cap; M = ui_alloc((u64)nc + 16); mcap = M ? nc : 0; }
    if (!M) { fetch_reset(&J.f); J.active = 0; return 0; }
    int k = 0;
#define PUT(p, l) do { int l_ = (l); if (l_ > 0 && k + l_ < cap) { mcpy(M + k, p, l_); k += l_; } } while (0)
    PUT("<!DOCTYPE html><html><head>", 27);
    PUT(I + ih0, ih1 - ih0); PUT(O + oh0, oh1 - oh0);
    PUT("</head>", 7);
    PUT(O + bt0, ob0 - bt0);                               // <body ...>
    PUT(O + ob0, m0 - ob0);                                // lo de fuera, hasta el marco
    PUT(I + ib0, ib1 - ib0);                               // el marco
    PUT(O + m1, ob1 - m1);                                 // el resto
    PUT("</body></html>", 14);
#undef PUT
    M[k] = 0;
    fetch_reset(&J.f);
    bjs_set_referrer(BEGA_APP_REFERER);
    if (W->w) bjs_set_viewport(W->w->w - 2, W->w->h - 38 - TOOL_H);
    int n = bjs_page_begin(M, k, J.frame_url);
    if (n <= 0) { if (n == 0) bjs_page_end(); J.active = 0; return 0; }
    J.active = 1; J.n = n; J.next = 0; J.t_start = bega_time() / 1000000; J.relayout = 1; J.last_layout = 0;
    js_status();
    return 0;
}
static void go(const char *u0, int push);
static void relayout_keep(const char *h, int n) {          // volver a maquetar sin perder la posición
    int sc = W->scroll, so = W->show_out, ss = W->show_sum; char t[120]; ustrcpy(t, W->title, 120);
    W->raw_body = (char *)h; W->raw_bl = n;
    layout_page((char *)h, n, W->raw_plain);
    if (!W->title[0]) ustrcpy(W->title, t, 120);
    W->scroll = sc; W->show_out = so; W->show_sum = ss;
    int maxs = W->page_h - W->vh; if (W->scroll > maxs) W->scroll = maxs > 0 ? maxs : 0;
    relayout_pending = 0; wdamage();
}
// ---- La maquetación de Bega, vista desde el JavaScript ----
// Tras cada maquetación se le pasa a la página dónde ha quedado cada elemento (data-bega-n): así
// getBoundingClientRect, offsetWidth, ResizeObserver... dan medidas reales, como en Chrome.
#define JBOX_MAX 80000
static float *jb_ax, *jb_ay, *jb_buf; static int *jb_nid; static int jb_n, jb_k, jb_scroll;   // por nodo: posición absoluta y nid
static void js_send_boxes(void) {
    if (!J.active || !RM) return;
    if (!jb_ax) { jb_ax = ui_alloc(sizeof(float) * JBOX_MAX); jb_ay = ui_alloc(sizeof(float) * JBOX_MAX); jb_buf = ui_alloc(sizeof(float) * 5 * JBOX_MAX); jb_nid = ui_alloc(sizeof(int) * JBOX_MAX); if (!jb_ax || !jb_ay || !jb_buf || !jb_nid) return; }
    int nn = R.nn < JBOX_MAX ? R.nn : JBOX_MAX, k = 0; jb_n = nn;
    for (int i = 0; i < nn; i++) {
        struct rnode *n = &R.n[i]; int p = n->parent;
        float px = 0, py = 0; if (p >= 0 && p < i) { px = jb_ax[p]; py = jb_ay[p] - R.n[p].scy; }
        jb_ax[i] = px + n->x; jb_ay[i] = py + n->y; jb_nid[i] = 0;
        if (n->type != N_ELEM) continue;
        const char *a = rh_attr(i, "data-bega-n"); if (!a) continue;
        int id = 0; for (; *a >= '0' && *a <= '9'; a++) id = id * 10 + *a - '0';
        jb_nid[i] = id;
        int hid = (n->flags & NF_HIDDEN) || n->st < 0 || R.cs[n->st].display == D_NONE;
        float *o = jb_buf + k * 5; o[0] = (float)id; o[1] = jb_ax[i]; o[2] = jb_ay[i]; o[3] = hid ? 0 : n->w; o[4] = hid ? 0 : n->h; k++;
    }
    jb_k = k; jb_scroll = W->scroll;
    bjs_set_boxes(jb_buf, k * 5, W->scroll);
}
// El elemento de la página bajo el puntero (el último en orden del documento que lo contiene: el de encima)
static int js_node_at2(int x, int y, int link);
static int js_node_at(int x, int y) { return js_node_at2(x, y, -1); }
// link >= 0: el enlace que se ve bajo el ratón (lo que está pintado encima). Se busca primero dentro de él: las
// cajas sin fondo de más abajo en la página (columnas laterales de Moodle, por ejemplo) no le roban el clic
static int js_node_at2(int x, int y, int link) {
    if (!jb_ax) return -1;
    if (link >= 0 && rp_hit_dnode >= 0 && rp_hit_dnode < R.nn && rp_hit_dnode < jb_n) {   // lo que de verdad se ha pulsado: el enlace en línea, no la caja de fuera
        for (int p = rp_hit_dnode; p >= 0; p = R.n[p].parent) if (R.n[p].type == N_ELEM && p < jb_n && jb_nid[p]) return p;
    }
    if (link >= 0) { int r = js_node_at2(x, y, -2 - link); if (r >= 0) return r; }
    float dx = (float)x, dy = (float)(y + W->scroll);
    for (int i = jb_n - 1; i >= 0; i--) {
        if (!jb_nid[i] || i >= R.nn) continue;
        if (link <= -2 && R.n[i].link != -2 - link) continue;
        struct rnode *n = &R.n[i];
        if ((n->flags & NF_HIDDEN) || n->w <= 0 || n->h <= 0 || n->st < 0) continue;
        if (R.cs[n->st].display == D_NONE || R.cs[n->st].vis) continue;
        float ax = jb_ax[i], ay = jb_ay[i];
        if (n->flags & NF_FIXED) ay -= 0;                         // (fijas: aproximado)
        if (dx >= ax && dx < ax + n->w && dy >= ay && dy < ay + n->h) {
            // dentro de una caja que recorta (overflow:hidden) y fuera de ella: no cuenta
            int ok = 1; for (int p = n->parent; p >= 0 && ok; p = R.n[p].parent) if ((R.n[p].flags & NF_CLIP) && p < jb_n) { if (dx < jb_ax[p] || dx >= jb_ax[p] + R.n[p].w || dy < jb_ay[p] || dy >= jb_ay[p] + R.n[p].h) ok = 0; }
            if (ok) return i;
        }
    }
    return -1;
}
static int js_fs; static volatile int js_fs_req = -1, open_req = -1;   // open_req: archivo que hay que abrir (lo pide el motor, lo hace la interfaz)   // la página está en pantalla completa (y lo que hay que pedirle a la ventana)
int web_node_rect(int node, int *x, int *y, int *w, int *h) {     // caja de un nodo en la ventana (para redibujar solo eso)
    if (node < 0 || node >= R.nn) return 0;
    float ax = 0, ay = 0;
    for (int p = node; p >= 0; p = R.n[p].parent) { ax += R.n[p].x; ay += R.n[p].y; if (p != node) ay -= R.n[p].scy; }
    *x = (int)ax; *y = (int)ay - W->scroll; *w = (int)R.n[node].w + 1; *h = (int)R.n[node].h + 1;
    if (*y < 0) { *h += *y; *y = 0; }
    return *w > 0 && *h > 0;
}
static int js_poll(void) {
    if (!J.active) return 0;
    if (J.frame) { if (js_frame_poll()) return 1; if (!J.active) return 0; }
    if (jb_k && J.html && jb_scroll != W->scroll && J.ready) { jb_scroll = W->scroll; bjs_set_boxes(jb_buf, jb_k * 5, W->scroll); }   // se ha desplazado la página
    u64 now = bega_time() / 1000000; int busy = 1;
    // 1) scripts en orden. Los externos se descargan de 6 en 6 por adelantado (como Chrome) y se
    //    ejecutan en orden; como mucho ~8 ms de trabajo por fotograma para que la interfaz siga fluida.
#define NPF 6
    static struct { struct fetch f; int idx, st, gen; } PF[NPF];       // st: 0 libre, 1 descargando
    for (int q = 0; q < NPF; q++) if (PF[q].st && PF[q].gen != js_gen) { fetch_reset(&PF[q].f); PF[q].st = 0; }   // de otra página
    for (int k = 0, i = J.next; i < J.n && k < 14; i++, k++) {          // empezar las próximas descargas
        int have = 0, fre = -1; for (int q = 0; q < NPF; q++) { if (PF[q].st && PF[q].idx == i) have = 1; if (!PF[q].st && fre < 0) fre = q; }
        if (have) continue; if (fre < 0) break;
        static char u2[512 * 1024]; if (!bjs_script_src(i, u2, sizeof u2)) continue;     // (grande: hay scripts «data:» de cientos de KB)
        if (fetch_start(&PF[fre].f, u2) == 0) { PF[fre].idx = i; PF[fre].st = 1; PF[fre].gen = js_gen; }
    }
    for (int q = 0; q < NPF; q++) if (PF[q].st == 1 && PF[q].idx >= J.next) fetch_poll(&PF[q].f);
    while (J.next < J.n && bega_time() / 1000000 - now < 8) {
        char url[400];
        if (bjs_script_src(J.next, url, sizeof url)) {
            int q = 0; for (; q < NPF; q++) if (PF[q].st && PF[q].idx == J.next) break;
            if (q == NPF) break;                                          // aún no ha empezado (en el siguiente fotograma)
            if (fetch_busy(&PF[q].f)) break;                              // sigue descargando
            { char nb[16]; logmsg("js-src: "); logmsg(url); logmsg(fetch_ok(&PF[q].f) ? " ok " : " FALLO "); logmsg(itoa_u(nb, (u64)PF[q].f.blen)); logmsg("\n"); }
            if (fetch_ok(&PF[q].f) && PF[q].f.blen > 0) { bjs_script_run_code(J.next, (const char *)PF[q].f.body, PF[q].f.blen); J.ran++; } else J.failed++;
            fetch_reset(&PF[q].f); PF[q].st = 0; J.next++;
        } else { bjs_script_run_inline(J.next); J.ran++; J.next++; }
        js_status(); tdamage();
    }
    if (J.next >= J.n && !J.ready) { bjs_page_ready(); J.ready = 1; kc_js_fill(); js_status(); tdamage(); }
    // 2) temporizadores y promesas
    if (J.ready) bjs_tick();
    { int bjs_canvas_dirty(void); static u64 cvt; if (now - cvt >= 6 && W && W->w && bjs_canvas_dirty()) { cvt = now; damage(W->w->x, W->w->y + 38 + TOOL_H, W->w->w, W->w->h - 38 - TOOL_H); } }   // <canvas> que se ha dibujado
    { static char ln[UMAX]; static int nl; while (bjs_take_log(ln, sizeof ln)) { con_add(ln); if (nl++ < 400) { logmsg("js: "); logmsg(ln); logmsg("\n"); } } }   // al registro del sistema y a la consola
    // 3) peticiones de red de la página (fetch / XMLHttpRequest), de una en una
    for (int si = 0; si < NRQ; si++) {
        struct jrq *q = &J.rq[si];
        if (!q->busy) {
            static char rq[80 * 1024]; int rqn = 0;
            if (!bjs_take_request_bin(&q->id, rq, sizeof rq, &rqn)) continue;
            // "MÉTODO\nURL\nCabeceras (Nombre: valor\r\n...)\x01CUERPO"
            char *m = rq, *u = m; while (*u && *u != '\n') u++; if (*u) *u++ = 0;
            char *h = u; while (*h && *h != '\n') h++; if (*h) *h++ = 0;
            char *b = h; while (*b && *b != 1) b++; if (*b) *b++ = 0;
            ustrcpy(q->url, u, sizeof q->url);
            int bl = (int)(rq + rqn - b); if (bl < 0) bl = 0; if (bl > (int)sizeof q->body - 1) bl = (int)sizeof q->body - 1; mcpy(q->body, b, bl); q->body[bl] = 0;
            ustrcpy(q->rf.method, (m[0] && m[0] != 'G') ? m : "", 8);
            q->rf.pbody = q->rf.method[0] ? q->body : 0; q->rf.pblen = q->rf.method[0] ? bl : 0;
            { int hl2 = ustrlen(h); if (hl2 < (int)sizeof q->rf.xhdr) ustrcpy(q->rf.xhdr, h, sizeof q->rf.xhdr);
              else { int cut = (int)sizeof q->rf.xhdr - 1; while (cut > 1 && !(h[cut - 2] == '\r' && h[cut - 1] == '\n')) cut--; mcpy(q->rf.xhdr, h, cut); q->rf.xhdr[cut] = 0; } }   // sin partir una cabecera
            if (!has_sub(h, "Referer:") && ustrlen(q->rf.xhdr) + ustrlen(W->host) + 24 < (int)sizeof q->rf.xhdr) {   // como Chrome: el origen de la página (o del marco)
                char org[160];
                if (J.frame_url[0]) { int k = 0; const char *u = J.frame_url; int sl = 0; for (; u[k] && k < 150; k++) { org[k] = u[k]; if (u[k] == '/' && ++sl == 3) { k++; break; } } org[k] = 0; if (sl < 3) ustrcat(org, "/", 160); }
                else { ustrcpy(org, W->https ? "https://" : "http://", 160); ustrcat(org, W->host, 160); ustrcat(org, "/", 160); }
                ustrcat(q->rf.xhdr, "Referer: ", sizeof q->rf.xhdr); ustrcat(q->rf.xhdr, org, sizeof q->rf.xhdr); ustrcat(q->rf.xhdr, "\r\n", sizeof q->rf.xhdr); }
            if (!q->rf.buf) { q->rf.buf = ui_alloc((u64)JREQ_MAX + 16); if (q->rf.buf) q->rf.cap = JREQ_MAX; }   // trozos de vídeo de varios MB
            if (fetch_start(&q->rf, q->url) == 0) q->busy = 1;
            else { logmsg("net: no arranca "); { char su[120]; ustrcpy(su, q->url, 120); logmsg(su); } logmsg("\n"); bjs_request_done(q->id, 0, 0, 0, q->url); }
        } else if (!fetch_poll(&q->rf)) {
            int ok = fetch_ok(&q->rf);
            char hj[120]; ustrcpy(hj, "{\"content-type\":\"", 120); int hl = ustrlen(hj);
            for (int i = 0; q->rf.ctype[i] && hl < 110; i++) if (q->rf.ctype[i] != '"' && q->rf.ctype[i] != '\\') hj[hl++] = q->rf.ctype[i];
            hj[hl] = 0; ustrcat(hj, "\"}", 120);
            { char nb[16]; logmsg("net: "); logmsg(q->rf.method[0] ? q->rf.method : "GET"); logmsg(ok ? " " : " FALLO "); logmsg(itoa_u(nb, (u64)(ok ? q->rf.code : 0))); logmsg(" "); logmsg(itoa_u(nb, (u64)(ok ? q->rf.blen : q->rf.len))); logmsg(" "); char su[120]; ustrcpy(su, q->url, 120); logmsg(su); logmsg("\n"); }
            if (!ok && q->rf.len > 0 && q->rf.buf) { char hb[160]; int k = 0; for (; k < 150 && k < q->rf.len; k++) { char c = (char)q->rf.buf[k]; hb[k] = c == '\r' ? '|' : c == '\n' ? ' ' : c; } hb[k] = 0; logmsg("net:   respuesta: "); logmsg(hb); logmsg("\n"); }
            q->busy = 0;
            bjs_request_done2(q->id, ok ? (q->rf.code ? q->rf.code : 200) : 0, ok ? (const char *)q->rf.body : 0, ok ? q->rf.blen : 0, q->url, hj);
            fetch_reset(&q->rf);
        }
    }
    // 3b) WebSocket: órdenes de la página y lo que llega de los servidores
    {
        static char wb[256 * 1024]; int wid, wl;
        while (bjs_take_ws(&wid, wb, sizeof wb, &wl)) {
            if (wb[0] == 'o') {                                   // 'o' url \n protocolos \n origen
                char *u = wb + 1, *p = u; while (*p && *p != '\n') p++; if (*p) *p++ = 0;
                char *o = p; while (*o && *o != '\n') o++; if (*o) *o++ = 0;
                { logmsg("ws: abrir "); char su[160]; ustrcpy(su, u, 160); logmsg(su); logmsg("\n"); }
                if (ws_open(wid, u, p, o) < 0) bjs_ws_event(wid, WS_EV_ERROR, 0, 0, 0);
            } else if (wb[0] == 't' || wb[0] == 'b') ws_send(wid, wb[0] == 'b', wb + 1, wl - 1);
            else if (wb[0] == 'c') { int code = 0; char *p = wb + 1; while (*p >= '0' && *p <= '9') code = code * 10 + *p++ - '0'; if (*p == '\n') p++; ws_close(wid, code, p); }
        }
        if (ws_count()) { ws_poll(bjs_ws_event); busy = 1; }
    }
    // 4) lo que pide la página: navegar, avisos
    char msg[160];
    while (bjs_take_notify(msg, sizeof msg)) {
        if (msg[0] == 1 && msg[1] == 'c' && (msg[2] == 'r' || msg[2] == 'u') && msg[3] == ':') {   // el llavero: contraseña enviada / usuario escrito
            char u[64]; int a = 4, b = 0; while (msg[a] && msg[a] != 2 && b < 63) u[b++] = msg[a++]; u[b] = 0;
            if (msg[2] == 'r' && msg[a] == 2) kc_offer(u, msg + a + 1); else if (msg[2] == 'u') kc_user_seen(u);
            for (int z = 0; z < (int)sizeof msg; z++) ((volatile char *)msg)[z] = 0;
        } else if (msg[0] == 1 && msg[1] == 'f' && msg[2] == 's') {            // pantalla completa: la ventana entera para el vídeo
            js_fs = msg[4] == '1'; js_fs_req = js_fs; J.relayout = 1; J.last_layout = 0;
        } else { ustrcpy(W->notice, "La página dice: ", 160); ustrcat(W->notice, msg, 160); J.relayout = 1; }
    }
    static char nav[UMAX + PMAX + 4];
    if (bjs_take_nav(nav, sizeof nav)) {
        if (nav[0] == 1) {                                  // form.submit() con method=post: la dirección y el cuerpo
            char u[UMAX]; int k = 1, j = 0; while (nav[k] && nav[k] != 2 && j < UMAX - 1) u[j++] = nav[k++]; u[j] = 0;
            const char *body = nav[k] == 2 ? nav + k + 1 : "";
            go(u, 1); ustrcpy(W->post, body, PMAX); W->postlen = ustrlen(W->post); return 1;
        }
        char u[UMAX]; ustrcpy(u, nav, UMAX); go(u, 1); return 1; }
    // 5) si el DOM cambió, volver a dibujar (como mucho 4 veces por segundo)
    if (bjs_dirty()) J.relayout = 1;
    // volver a maquetar cuesta: si la página cambia sin parar (relojes, barras de progreso), se espera
    // al menos 4 veces lo que tardó la última vez, para que el resto del sistema no vaya a tirones
    static u64 lay_cost;
    if (J.relayout && now - J.last_layout > (250 > lay_cost * 4 ? 250 : lay_cost * 4)) {
        J.relayout = 0; u64 tl0 = bega_time() / 1000000;
        int n; char *h = bjs_page_html(&n);
        if (h) { if (J.html) bjs_free(J.html); J.html = h; J.hlen = n; relayout_keep(h, n); js_send_boxes(); }
        u64 t1 = bega_time() / 1000000; lay_cost = t1 - tl0; J.last_layout = t1;
    }
    return busy;
}

// ---------------- Bega Render: la página con su diseño original ----------------
// Hoja de estilos del navegador (la misma idea que la de Chrome): lo que una página
// sin CSS espera tener.
static const char UA_CSS[] =
    "[data-bega-fs]{position:fixed!important;left:0!important;top:0!important;width:100vw!important;height:100vh!important;max-width:none!important;max-height:none!important;margin:0!important;z-index:2147483647!important;background:#000!important;transform:none!important}"
    "html,address,blockquote,body,center,dialog,div,figure,figcaption,footer,form,header,hr,legend,listing,main,p,plaintext,pre,"
    "search,xmp,article,aside,h1,h2,h3,h4,h5,h6,hgroup,nav,section,dir,dd,dl,dt,menu,ol,ul,details,summary,fieldset,optgroup{display:block}"
    "head,script,style,template,title,meta,link,noscript,base,datalist,param,area,source,track,[hidden],input[type=hidden],dialog:not([open]){display:none}"
    "body{margin:8px}li{display:list-item}table{display:table;border-spacing:2px;box-sizing:border-box}caption{display:table-caption;text-align:center}"
    "thead,tbody,tfoot{display:table-row-group;vertical-align:middle}tr{display:table-row}td,th{display:table-cell;padding:1px}"
    "th{font-weight:bold;text-align:center}col,colgroup{display:table-column}"
    "h1{font-size:2em;margin:.67em 0;font-weight:bold}h2{font-size:1.5em;margin:.83em 0;font-weight:bold}h3{font-size:1.17em;margin:1em 0;font-weight:bold}"
    "h4{margin:1.33em 0;font-weight:bold}h5{font-size:.83em;margin:1.67em 0;font-weight:bold}h6{font-size:.67em;margin:2.33em 0;font-weight:bold}"
    "p,dl,pre,listing,xmp,plaintext{margin:1em 0}blockquote,figure{margin:1em 40px}ul,ol,menu,dir{margin:1em 0;padding-left:40px}"
    "ol{list-style-type:decimal}ul{list-style-type:disc}ul ul,ol ul{list-style-type:circle}ul ul ul,ol ul ul,ul ol ul{list-style-type:square}"
    "ul ul,ol ol,ul ol,ol ul{margin:0}dd{margin-left:40px}b,strong{font-weight:bold}i,em,cite,var,dfn,address{font-style:italic}"
    "u,ins{text-decoration:underline}s,strike,del{text-decoration:line-through}small{font-size:smaller}big{font-size:larger}"
    "sub{vertical-align:sub;font-size:smaller}sup{vertical-align:super;font-size:smaller}"
    "a[href]{color:#0000EE;text-decoration:underline;cursor:pointer}"
    "pre,code,kbd,samp,tt,listing,xmp,plaintext{font-family:monospace}pre,listing,xmp,plaintext{white-space:pre}code,kbd,samp,tt{font-size:.8125em}pre{font-size:13px}"
    "hr{margin:.5em auto;border:1px solid #c0c0c0;border-bottom-color:#eeeeee}mark{background:yellow;color:black}center{text-align:center}"
    "center>table,center>div>table{margin-left:auto;margin-right:auto}nobr{white-space:nowrap}fieldset{margin:0 2px;padding:.35em .75em .625em;border:2px solid #c0c0c0}legend{padding:0 2px}"
    "input,select,textarea,button{display:inline-block;font:13.333px sans-serif;color:#000000;letter-spacing:normal;text-align:start}"
    "input{padding:1px 2px;border:1px solid #767676;border-radius:2px;background:#ffffff}"
    "input[type=checkbox],input[type=radio]{margin:3px 3px 3px 4px;border:0;padding:0;background:transparent}"
    "input[type=submit],input[type=button],input[type=reset],button{padding:1px 6px;border:1px solid #767676;border-radius:3px;background:#efefef;text-align:center;cursor:pointer}"
    "select{border:1px solid #767676;border-radius:3px;background:#ffffff;padding:1px 0}"
    "textarea{border:1px solid #767676;padding:2px;font-family:monospace;background:#ffffff}"
    "iframe{border:2px solid #c8c8c8}img{border:0}video{object-fit:contain}"
    "details:not([open])>:not(summary){display:none}audio:not([controls]){display:none}"
    "table[border]:not([border=\"0\"]){border:1px solid #808080}table[border]:not([border=\"0\"]) td,table[border]:not([border=\"0\"]) th{border:1px solid #808080}"
    "html[data-bega-quirks] table{text-align:left;white-space:normal;line-height:normal;font-size:medium;font-weight:normal;font-style:normal}";

// Valores de los campos que el usuario escribe
struct fval { int node; char v[256]; int len; };
static struct fval fvals[32]; static int nfvals;
static struct fval *fv_get(int node, int create) {
    for (int i = 0; i < nfvals; i++) if (fvals[i].node == node) return &fvals[i];
    if (!create || nfvals >= 32) return 0;
    struct fval *f = &fvals[nfvals++]; f->node = node;
    const char *v = rh_attr(node, "value"); f->v[0] = 0;
    if (R.n[node].tag == T_TEXTAREA) { int t = R.n[node].first; if (t >= 0 && R.n[t].type == N_TEXT) { int l = R.n[t].tlen < 255 ? R.n[t].tlen : 255; mcpy(f->v, R.sp + R.n[t].text, l); f->v[l] = 0; } }
    else if (v) ustrcpy(f->v, v, 256);
    f->len = ustrlen(f->v);
    return f;
}
const char *web_field_value(int node) {
    struct fval *f = fv_get(node, 0); if (f) return f->v;
    if (R.n[node].tag == T_TEXTAREA) return 0;
    return rh_attr(node, "value");
}
// Casillas, botones de opción y desplegables: lo que ha elegido el usuario
static struct { int node, on; } chk[96]; static int nchk;
static struct { int node, opt; } selv[48]; static int nselv;
int web_checked(int node) {
    for (int i = 0; i < nchk; i++) if (chk[i].node == node) return chk[i].on;
    return rh_attr(node, "checked") != 0;
}
static void set_checked(int node, int on) {
    for (int i = 0; i < nchk; i++) if (chk[i].node == node) { chk[i].on = on; return; }
    if (nchk < 96) { chk[nchk].node = node; chk[nchk].on = on; nchk++; }
}
static int is_opt(int c) { return R.n[c].type == N_ELEM && R.n[c].tag == T_OPTION; }
static int select_opts(int node, int *out, int max) {         // también dentro de <optgroup>
    int k = 0;
    for (int c = R.n[node].first; c >= 0 && k < max; c = R.n[c].next) {
        if (is_opt(c)) out[k++] = c;
        else if (R.n[c].type == N_ELEM) for (int g = R.n[c].first; g >= 0 && k < max; g = R.n[g].next) if (is_opt(g)) out[k++] = g;
    }
    return k;
}
int web_select_opt(int node) {
    for (int i = 0; i < nselv; i++) if (selv[i].node == node) return selv[i].opt;
    int o[64]; int k = select_opts(node, o, 64), sel = k ? o[0] : -1;
    for (int i = 0; i < k; i++) if (rh_attr(o[i], "selected")) { sel = o[i]; break; }
    return sel;
}
static void set_select(int node, int opt) {
    for (int i = 0; i < nselv; i++) if (selv[i].node == node) { selv[i].opt = opt; return; }
    if (nselv < 48) { selv[nselv].node = node; selv[nselv].opt = opt; nselv++; }
}
int web_new_link(const char *href) { return new_link(href); }
void web_resolve(const char *href, char *out) { resolve_href(href, out); }
void web_resolve_base(const char *href, const char *base, char *out) {
    if (!base || !base[0] || pfx(href, "http://") || pfx(href, "https://")) { resolve_href(href, out); return; }
    if (href[0] == '/' && href[1] == '/') { ustrcpy(out, pfx(base, "https:") ? "https:" : "http:", UMAX); ustrcat(out, href, UMAX); return; }
    char b[UMAX]; ustrcpy(b, base, UMAX);
    int q = 0; while (b[q] && b[q] != '?' && b[q] != '#') q++; b[q] = 0;
    int hs = 0; { const char *p = b; int sl = 0; for (int i = 0; p[i]; i++) if (p[i] == '/') { sl++; if (sl == 3) { hs = i; break; } } if (!hs) hs = ustrlen(b); }
    if (href[0] == '/') { b[hs] = 0; ustrcpy(out, b, UMAX); ustrcat(out, href, UMAX); return; }
    int ls = ustrlen(b); while (ls > hs && b[ls - 1] != '/') ls--; if (ls <= hs) { b[hs] = '/'; ls = hs + 1; } b[ls] = 0;   // carpeta de la hoja
    const char *h = href;
    for (;;) {
        if (h[0] == '.' && h[1] == '/') { h += 2; continue; }
        if (h[0] == '.' && h[1] == '.' && h[2] == '/') { h += 3; int l = ustrlen(b) - 1; while (l > hs && b[l - 1] != '/') l--; if (l > hs) b[l] = 0; continue; }
        break;
    }
    ustrcpy(out, b, UMAX); ustrcat(out, h, UMAX);
}
// ---- Letras de la página (@font-face): se bajan de una en una y se vuelve a maquetar ----
static struct fetch FF; static int ff_idx = -1;
static int fonts_poll(void) {
    if (!RM) return 0;
    if (ff_idx < 0) {
        for (int i = 0; i < rc_nfonts; i++) if (rc_fonts[i].state == 0) { rc_fonts[i].state = 1; if (fetch_start(&FF, rc_fonts[i].url) == 0) { ff_idx = i; return 1; } rc_fonts[i].state = 3; }
        return 0;
    }
    if (fetch_poll(&FF)) return 1;
    struct rc_font *F = &rc_fonts[ff_idx];
    if (ff_idx < rc_nfonts && fetch_ok(&FF) && FF.blen > 0) {
        int f = bf_add(FF.body, FF.blen);
        if (f >= 0) { for (int i = 0; i < rc_nfonts; i++) if (!ustrcmp_(rc_fonts[i].url, F->url)) { rc_fonts[i].face = f; rc_fonts[i].state = 2; } relayout_pending = 1; }
        else F->state = 3;
    } else if (ff_idx < rc_nfonts) F->state = 3;
    ff_idx = -1; fetch_reset(&FF);
    return 1;
}
static int field_editable(int n) {
    if (n < 0 || R.n[n].type != N_ELEM) return 0;
    if (R.n[n].tag == T_TEXTAREA) return 1;
    if (R.n[n].tag != T_INPUT) return 0;
    const char *t = rh_attr(n, "type");
    return !t || !t[0] || pfx(t, "text") || pfx(t, "search") || pfx(t, "email") || pfx(t, "password") || pfx(t, "url") || pfx(t, "tel") || pfx(t, "number");
}
// Elige la URL de una imagen: src, o las de carga diferida (data-src...) y srcset
// Ancho al que se va a ver la imagen según el atributo sizes: "(max-width: 640px) 100vw, 360px"
static int sizes_px(const char *sz, int vw) {
    if (!sz) return vw;
    while (*sz) {
        while (*sz == ' ' || *sz == ',') sz++;
        if (!*sz) break;
        const char *e = sz; int dep = 0; while (*e && (*e != ',' || dep)) { if (*e == '(') dep++; if (*e == ')') dep--; e++; }
        const char *v = sz; int ok = 1;
        if (*v == '(') {                                             // condición: solo max-width / min-width en px
            const char *c = v; while (c < e && (*c < '0' || *c > '9')) c++;
            int n = 0; while (c < e && *c >= '0' && *c <= '9') n = n * 10 + *c++ - '0';
            int ismax = 0; for (const char *q = v; q + 9 <= e; q++) if (pfx(q, "max-width")) { ismax = 1; break; }
            ok = ismax ? vw <= n : vw >= n;
            while (v < e && *v != ')') v++;
            if (v < e) v++;
            while (v < e && *v == ' ') v++;
        }
        if (ok) {
            int n = 0; const char *c = v; while (c < e && *c >= '0' && *c <= '9') n = n * 10 + *c++ - '0';
            if (c < e && pfx(c, "vw")) return vw * n / 100;
            if (c < e && pfx(c, "px") && n > 0) return n;
            if (pfx(v, "calc(") || pfx(v, "min(") || pfx(v, "max(")) return vw;
            return n > 0 ? n : vw;
        }
        sz = e;
    }
    return vw;
}
// De un srcset ("a.webp 480w, b.webp 960w, c.webp 1600w" o "a.jpg 1x, b.jpg 2x") la más pequeña que llegue a need px
static int srcset_pick(const char *ss, int need, char *out, int max) {
    int best_w = 0, have = 0; char cand[UMAX];
    int fall_w = 0;                                                  // si ninguna llega: la mayor
    while (ss && *ss) {
        while (*ss == ' ' || *ss == ',' || *ss == '\n') ss++;
        if (!*ss) break;
        int k = 0; while (ss[k] && ss[k] != ' ' && !(ss[k] == ',' && (ss[k + 1] == ' ' || !ss[k + 1])) && k < 299) { cand[k] = ss[k]; k++; } cand[k] = 0;
        ss += k; while (*ss == ' ') ss++;
        int w = 0; const char *d = ss; while (*d >= '0' && *d <= '9') w = w * 10 + *d++ - '0';
        if (*d == 'x' || *d == '.') w = w ? w * 1000 : 1000;         // densidades: 1x < 2x (no conocemos el ancho)
        else if (*d != 'w') w = 1000;                              // sin descriptor: 1x
        while (*ss && *ss != ',') ss++;
        if (!k || pfx(cand, "data:")) continue;
        int dens = w >= 1000 && *d != 'w';
        int fits = dens ? w >= 1000 : w >= need;
        if (fits && (!have || w < best_w)) { ustrcpy(out, cand, max); best_w = w; have = 1; }
        if (!have && w > fall_w) { ustrcpy(out, cand, max); fall_w = w; }
    }
    return have || fall_w;
}
static int pick_src(int n, char *out) {
    static const char *A[] = { "src", "data-src", "data-lazy-src", "data-original", "data-lazy", "data-url", 0 };
    const char *best = 0;
    for (int i = 0; A[i]; i++) { const char *v = rh_attr(n, A[i]); if (v && v[0] && !pfx(v, "data:") && !has_sub(v, "blank.gif") && !has_sub(v, "spacer.gif")) { best = v; break; } }
    char tmp[UMAX];
    const char *ss = rh_attr(n, "srcset"); if (!ss) ss = rh_attr(n, "data-srcset");
    if (!ss && R.n[n].parent >= 0 && R.n[R.n[n].parent].tag == T_PICTURE)
        for (int c = R.n[R.n[n].parent].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && R.n[c].tag == T_SOURCE) {
            const char *ty = rh_attr(c, "type"); if (ty && (has_sub(ty, "avif") || has_sub(ty, "jxl"))) continue;
            if (rh_attr(c, "media")) continue;
            ss = rh_attr(c, "srcset"); if (ss) break; }
    if (ss) {                                                        // la versión del tamaño justo: menos bytes, carga antes
        int vw = W && W->width > 200 ? W->width : 1100;
        if (srcset_pick(ss, sizes_px(rh_attr(n, "sizes"), vw), tmp, sizeof tmp)) best = tmp;
    }
    if (!best) return 0;
    (void)0;
    resolve_href(best, out);
    return 1;
}
static int node_nid(int n) { const char *a = rh_attr(n, "data-bega-n"); int id = 0; if (a) for (; *a >= '0' && *a <= '9'; a++) id = id * 10 + *a - '0'; return id; }
static int field_editable(int n);
static void rm_set_focus(int n) { rm_focus = n; rm_fnid = n >= 0 && J.active ? node_nid(n) : 0; }
static void rm_assign(void) {
    nfvals = 0; rm_focus = -1; nchk = 0; nselv = 0;
    for (int i = 0; i < R.nn; i++) {
        struct rnode *r = &R.n[i];
        int own = -1;
        if (r->type == N_ELEM) {
            int t = r->tag;
            if (t == T_A) {
                const char *h = rh_attr(i, "href");
                if (h && h[0] && !pfx(h, "javascript:") && !pfx(h, "mailto:") && !pfx(h, "tel:")) own = new_link(h);
            }
            const char *jc = rh_attr(i, "data-bega-click");
            if (jc && own < 0) { char h[24] = "bega-click:"; ustrcat(h, jc, 24); own = new_link(h); r->jsclick = 0; for (int k = 0; jc[k] >= '0' && jc[k] <= '9'; k++) r->jsclick = r->jsclick * 10 + jc[k] - '0'; }
            if (own < 0 && ((t == T_INPUT && (pfx(rh_attr(i, "type") ? rh_attr(i, "type") : "", "submit") || pfx(rh_attr(i, "type") ? rh_attr(i, "type") : "", "image"))) ||
                            (t == T_BUTTON && !(rh_attr(i, "type") && (pfx(rh_attr(i, "type"), "button") || pfx(rh_attr(i, "type"), "reset")))))) {
                int f = r->parent; while (f >= 0 && R.n[f].tag != T_FORM) f = R.n[f].parent;
                if (f >= 0) { char h[32] = "bega-submit:"; char b[12]; ustrcat(h, itoa_u(b, (u64)i), 32); own = new_link(h); }
            }
            if (t == T_IMG) { char u[UMAX]; const char *sv = rh_attr(i, "src");
                if (sv && pfx(sv, "data:image/") && !rh_attr(i, "data-src") && !rh_attr(i, "srcset")) { r->img = img_slot_data(sv, ustrlen(sv), 0, 0); }
                else if (pick_src(i, u)) { const char *wa = rh_attr(i, "width"), *ha = rh_attr(i, "height"); int aw = 0, ah = 0;
                if (wa) for (int k = 0; wa[k] >= '0' && wa[k] <= '9'; k++) aw = aw * 10 + wa[k] - '0';
                if (ha) for (int k = 0; ha[k] >= '0' && ha[k] <= '9'; k++) ah = ah * 10 + ha[k] - '0';
                if (!((aw && aw <= 2) || (ah && ah <= 2))) r->img = img_slot(u, aw, ah); } }
            if (t == T_VIDEO) { const char *p = rh_attr(i, "poster"); if (p && p[0]) { char u[UMAX]; resolve_href(p, u); r->img = img_slot(u, 0, 0); } }
            if (t == T_IFRAME) {
                const char *src = rh_attr(i, "src"); if (!src) src = rh_attr(i, "data-src");
                if (src && has_sub(src, "youtube") && has_sub(src, "/embed/")) {
                    const char *id = src; for (const char *q = src; *q; q++) if (q[0] == '/' && q[1] == 'e' && pfx(q, "/embed/")) id = q + 7;
                    char u[UMAX] = "https://www.youtube.com/watch?v="; int k = ustrlen(u); while (*id && *id != '?' && *id != '&' && k < 298) u[k++] = *id++; u[k] = 0;
                    own = new_link(u);
                    char th[UMAX] = "https://i.ytimg.com/vi/"; int z = ustrlen(th); for (int q = 32; u[q] && z < 280; q++) th[z++] = u[q]; th[z] = 0; ustrcat(th, "/hqdefault.jpg", UMAX);
                    r->img = img_slot(th, 0, 0);
                }
            }
        }
        r->link = own >= 0 ? own : (r->parent >= 0 ? R.n[r->parent].link : -1);
    }
    if (rm_fnid) {                                   // la página ha cambiado (JavaScript): el campo con el foco lo sigue teniendo
        for (int i = 0; i < R.nn; i++) if (R.n[i].type == N_ELEM && node_nid(i) == rm_fnid) { if (field_editable(i)) rm_focus = i; break; }
        if (rm_focus < 0) rm_fnid = 0;
    }
}
static void rm_styles(void) {
    rc_viewport(W->width > 200 ? (float)W->width : 1100.0f, W->vh - TOOL_H > 200 ? (float)(W->vh - TOOL_H) : 700.0f);
    rc_reset();
    rc_add_sheet(UA_CSS, (int)sizeof UA_CSS - 1, 1);
    for (int i = 0; i < R.nn; i++) {
        struct rnode *r = &R.n[i];
        if (r->type != N_ELEM) continue;
        if (r->tag == T_STYLE) {
            const char *media = rh_attr(i, "media"); if (media && (pfx(media, "print") || pfx(media, "speech"))) continue;
            int t = r->first; if (t >= 0 && R.n[t].type == N_TEXT) { rc_base = 0; rc_add_sheet(R.sp + R.n[t].text, R.n[t].tlen, 0); }
        } else if (r->tag == T_LINK) {
            const char *rel = rh_attr(i, "rel"), *href = rh_attr(i, "href"), *media = rh_attr(i, "media");
            if (!rel || !href || !href[0] || !has_sub(rel, "stylesheet") || has_sub(rel, "alternate")) continue;
            if (media && (pfx(media, "print") || pfx(media, "speech"))) continue;
            char abs[1100]; resolve_href_n(href, abs, 1100);
            int k = -1; for (int j = 0; j < nsheets; j++) if (!ustrcmp_(sheets[j].url, abs)) k = j;
            if (k < 0 && nsheets < 72) { k = nsheets++; ustrcpy(sheets[k].url, abs, 1100); sheets[k].state = 0; }
            if (k >= 0 && sheets[k].state == 2) { rc_base = sheets[k].url; rc_add_sheet(sheets[k].txt, sheets[k].len, 0); rc_base = 0; }
        }
    }
}
static int sheets_pending(void) { for (int i = 0; i < nsheets; i++) if (sheets[i].state < 2) return 1; return 0; }
static u32 rgb_of(u32 c) { return c & 0xFFFFFF; }
static void rm_export(void) {                          // texto para el resumen, índice y título
    W->nit = 0; W->poollen = 0; W->nout = 0; W->words = 0;
    for (int i = 0; i < R.nn; i++) {
        struct rnode *r = &R.n[i];
        if (r->type != N_ELEM || r->st < 0) continue;
        int t = r->tag;
        if ((t == T_H1 || t == T_H2 || t == T_H3) && W->nout < NOUT && R.cs[r->st].display != D_NONE) {
            float y = 0; for (int p = i; p >= 0 && p != R.root; p = R.n[p].parent) y += R.n[p].y;
            struct outl *o = &W->out[W->nout]; o->y = (int)y + TOOL_H; o->level = t - T_H1 + 1; o->t[0] = 0;
            int ol = 0;
            for (int k = i + 1; k < R.nn && ol < 60; k++) {
                int p = k; while (p >= 0 && p != i) p = R.n[p].parent; if (p != i) break;
                if (R.n[k].type == N_TEXT && !(R.n[k].flags & NF_RAW)) for (int z = 0; z < R.n[k].tlen && ol < 60; z++) { char c = R.sp[R.n[k].text + z]; if (c == '\n' || c == '\t') c = ' '; if (c == ' ' && (!ol || o->t[ol - 1] == ' ')) continue; o->t[ol++] = c; }
            }
            while (ol && o->t[ol - 1] == ' ') ol--;
            o->t[ol] = 0;
            if (ol) W->nout++;
        }
    }
    for (int i = 0; i < R.nd && W->nit < NITEMS; i++) {
        struct ditem *d = &R.d[i]; if (d->kind != DI_TEXT || d->fixed) continue;
        int n = d->b; if (n <= 0 || W->poollen + n + 1 >= POOLMAX) continue;
        struct item *t = &W->it[W->nit++];
        t->kind = IT_TEXT; t->style = ST_NORMAL; t->x = (int)d->x; t->y = (int)(d->y - d->r) + TOOL_H; t->w = (int)d->w; t->h = (short)d->h;
        t->link = -1; t->off = W->poollen; t->len = n; t->col = 0;
        mcpy(W->pool + W->poollen, R.sp + d->col2, n); W->pool[W->poollen + n] = 0; W->poollen += n + 1;
        W->words++;
    }
}
static void rm_layout_paint(void) {
    float vw = W->width > 200 ? (float)W->width : 1100.0f, vh = W->vh - TOOL_H > 200 ? (float)(W->vh - TOOL_H) : 700.0f;
    rm_laid_w = W->width;
    rl_layout(vw, vh);
    rp_build();
    // color de fondo de la página: el de <html> o, si no tiene, el de <body>
    u32 bg = 0xFFFFFF;
    if (R.cs && R.n[R.html].st >= 0) {
        u32 hb = R.cs[R.n[R.html].st].bg, bb = R.cs[R.n[R.body].st].bg;
        if (hb >> 24) bg = rgb_of(hb); else if (bb >> 24) bg = rgb_of(bb);
    }
    W->page_bg = bg;
    W->page_h = (int)R.page_h + TOOL_H;
    rm_export();
    W->nsum = -1;
}
// Huella de las hojas de estilo de la página (y del tamaño de la ventana, por las @media): si al cambiar el
// JavaScript algo de la página siguen siendo las mismas, no se vuelven a leer (en Moodle o GitHub, cientos de KB)
static u64 sty_sig; static void *sty_win;
static u64 fnv64(u64 h, const void *p, int n) { const u8 *b = p; for (int i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull; return h; }
static u64 styles_sig(void) {
    u64 h = 14695981039346656037ull; int vw = W->width, vh = W->vh; h = fnv64(h, &vw, 4); h = fnv64(h, &vh, 4);
    for (int i = 0; i < R.nn; i++) {
        struct rnode *r = &R.n[i]; if (r->type != N_ELEM) continue;
        if (r->tag == T_STYLE) { const char *media = rh_attr(i, "media"); if (media) h = fnv64(h, media, ustrlen(media)); int t = r->first; if (t >= 0 && R.n[t].type == N_TEXT) h = fnv64(h, R.sp + R.n[t].text, R.n[t].tlen); h = fnv64(h, "|s", 2); }
        else if (r->tag == T_LINK) {
            const char *rel = rh_attr(i, "rel"), *href = rh_attr(i, "href"), *media = rh_attr(i, "media");
            if (!rel || !href || !has_sub(rel, "stylesheet")) continue;
            h = fnv64(h, rel, ustrlen(rel)); h = fnv64(h, href, ustrlen(href)); if (media) h = fnv64(h, media, ustrlen(media));
            char abs[1100]; resolve_href_n(href, abs, 1100);
            for (int j = 0; j < nsheets; j++) if (!ustrcmp_(sheets[j].url, abs)) { h = fnv64(h, &sheets[j].state, 4); h = fnv64(h, &sheets[j].len, 4); }
            h = fnv64(h, "|l", 2);
        }
    }
    return h | 1;
}
static void rm_render(const char *h, int n, int level) {   // 2: leer HTML + estilos + maquetar · 1: estilos + maquetar · 0: maquetar
    if (level >= 2 || !rm_parsed) { rp_svg_reset(); W->nlinks = 0; W->hreflen = 0; rh_parse(h, n); rm_assign(); kc_fill_native(); rm_parsed = 1; if (R.title[0]) ustrcpy(W->title, R.title, 120); }
    if (level >= 1) {
        u64 sg = styles_sig();
        if (sg != sty_sig || sty_win != W) {                     // estilos nuevos (o página nueva): se leen de cero
            if (level >= 2) { rc_fonts_reset(); bf_web_reset(); fetch_reset(&FF); ff_idx = -1; }
            rm_styles(); sty_sig = sg; sty_win = W;
        }
        float vw = W->width > 200 ? (float)W->width : 1100.0f, vh = W->vh - TOOL_H > 200 ? (float)(W->vh - TOOL_H) : 700.0f;
        rc_compute_all(vw, vh);
    }
    rm_layout_paint();
    restyle_pending = 0; relayout_pending = 0;
}
static void rm_relayout(int level) {
    int sc = W->scroll, so = W->show_out, ss = W->show_sum;
    rm_render(0, 0, level);
    W->scroll = sc; W->show_out = so; W->show_sum = ss;
    int maxs = W->page_h - W->vh; if (W->scroll > maxs) W->scroll = maxs > 0 ? maxs : 0;
    wdamage();
}
// Mientras llegan las hojas de estilo, la página espera (hasta 3 s) para no verse sin diseño
static int rm_hold_poll(int busy) {
    (void)busy;
    if (!rm_hold) return 0;
    if (sheets_pending() && bega_time() / 1000000 - rm_hold_t < 3000) return 1;
    rm_hold = 0; rm_relayout(1); return 1;
}
// ---------------- Llavero: guardar y rellenar contraseñas (keys.c) ----------------
#include "keys.h"
static struct { int ask; char host[80], user[64], pass[64]; } KC;
static char ku_last[64], ku_host[80];                // usuario escrito en un paso anterior (entradas en dos pasos)
static void kc_wipe(void) { for (int i = 0; i < (int)sizeof KC; i++) ((volatile char *)&KC)[i] = 0; }
static void kc_offer(const char *user, const char *pass) {
    if (!W || !keys_ready() || !pass[0] || !W->host[0] || ustrlen(pass) >= 64) return;
    if (!user[0] && ku_last[0] && !ustrcmp_(ku_host, W->host)) user = ku_last;
    if (keys_never(W->host)) return;
    int k = keys_known(W->host, user, pass);
    if (k == 2) { keys_put(W->host, user, pass); return; }       // ya estaba: solo pasa a ser la primera
    kc_wipe(); KC.ask = k ? 2 : 1;
    ustrcpy(KC.host, W->host, 80); ustrcpy(KC.user, user, 64); ustrcpy(KC.pass, pass, 64);
    wdamage();
}
static void kc_user_seen(const char *user) { if (W && user[0]) { ustrcpy(ku_last, user, 64); ustrcpy(ku_host, W->host, 80); } }
static int kc_userish(const char *s) {
    static const char *w[] = { "user", "login", "mail", "usuari", "nom", "account", "ident", "niu", "dni", 0 };
    if (!s) return 0; for (int i = 0; w[i]; i++) if (has_sub(s, w[i])) return 1; return 0;
}
static int kc_textish(int i) {
    const char *t = rh_attr(i, "type"); if (!t || !t[0]) return 1;
    return pfx(t, "text") || pfx(t, "email") || pfx(t, "tel");
}
// formulario enviado sin JavaScript: ¿lleva una contraseña?
static void kc_scan_form(int f) {
    int pwn = -1, un = -1, anyu = -1;
    for (int i = f + 1; i < R.nn; i++) {
        int p = i; while (p >= 0 && p != f) p = R.n[p].parent; if (p != f) break;
        if (R.n[i].type != N_ELEM || R.n[i].tag != T_INPUT) continue;
        const char *t = rh_attr(i, "type"), *v = web_field_value(i);
        if (!v || !v[0]) continue;
        if (t && pfx(t, "password")) { if (pwn < 0) pwn = i; }
        else if (kc_textish(i)) { if (anyu < 0) anyu = i; if (un < 0 && (kc_userish(rh_attr(i, "name")) || kc_userish(rh_attr(i, "id")) || kc_userish(rh_attr(i, "autocomplete")))) un = i; }
    }
    if (un < 0) un = anyu;
    char u[64]; u[0] = 0; if (un >= 0) ustrcpy(u, web_field_value(un), 64);
    if (pwn >= 0) kc_offer(u, web_field_value(pwn)); else kc_user_seen(u);
}
// páginas sin JavaScript: rellenar los campos vacíos
static void kc_fill_native(void) {
    if (!W || J.active || !keys_ready() || !W->host[0]) return;
    char u[64], p[64]; if (!keys_get(W->host, u, p, 64)) return;
    int pwn = -1, npw = 0, un = -1, prev = -1;
    for (int i = 0; i < R.nn; i++) {
        if (R.n[i].type != N_ELEM || R.n[i].tag != T_INPUT || rh_attr(i, "disabled") || rh_attr(i, "readonly")) continue;
        const char *t = rh_attr(i, "type");
        if (t && pfx(t, "password")) { npw++; if (pwn < 0) { pwn = i; if (un < 0) un = prev; } }
        else if (kc_textish(i)) { prev = i; if (un < 0 && (kc_userish(rh_attr(i, "name")) || kc_userish(rh_attr(i, "id")) || kc_userish(rh_attr(i, "autocomplete")))) un = i; }
    }
    if (npw > 1) pwn = -1;                                        // alta o cambio de contraseña: no tocar
    if (pwn >= 0) { struct fval *f = fv_get(pwn, 1); if (f && !f->v[0]) { ustrcpy(f->v, p, 256); f->len = ustrlen(f->v); } }
    if (un >= 0 && u[0]) { struct fval *f = fv_get(un, 1); if (f && !f->v[0]) { ustrcpy(f->v, u, 256); f->len = ustrlen(f->v); } }
    for (int i = 0; i < 64; i++) ((volatile char *)p)[i] = 0;
}
static void kc_jsesc(char *o, int *n, int max, const char *s) {
    static const char hx[] = "0123456789abcdef";
    o[(*n)++] = '"';
    for (; *s && *n < max - 8; s++) {
        u8 c = (u8)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80) { if (c >= 0x80) { /* UTF-8 tal cual */ } o[(*n)++] = (char)c; }
        else { o[(*n)++] = '\\'; o[(*n)++] = 'x'; o[(*n)++] = hx[c >> 4]; o[(*n)++] = hx[c & 15]; }
    }
    o[(*n)++] = '"';
}
static void kc_js_fill(void) {
    if (!W || !J.active || J.frame || !keys_ready() || !W->host[0]) return;
    char u[64], p[64]; if (!keys_get(W->host, u, p, 64)) return;
    char code[400]; int n = 0; const char *h = "__bega_fill&&__bega_fill(";
    while (*h) code[n++] = *h++;
    kc_jsesc(code, &n, 380, u); code[n++] = ','; kc_jsesc(code, &n, 380, p); code[n++] = ')'; code[n] = 0;
    char o[64]; bjs_page_eval(code, o, sizeof o);
    for (int i = 0; i < (int)sizeof code; i++) ((volatile char *)code)[i] = 0;
    for (int i = 0; i < 64; i++) ((volatile char *)p)[i] = 0;
}

static void rm_submit(int node, int submitter) {
    int f = node; while (f >= 0 && !(R.n[f].type == N_ELEM && R.n[f].tag == T_FORM)) f = R.n[f].parent;
    if (f < 0) return;
    kc_scan_form(f);
    const char *a = rh_attr(f, "action"), *m = rh_attr(f, "method");
    char act[UMAX]; resolve_href(a && a[0] ? a : W->path, act);
    int post = m && (m[0] == 'p' || m[0] == 'P');
    if (!post) for (int i = 0; act[i]; i++) if (act[i] == '?') { act[i] = 0; break; }
    static char data[PMAX]; data[0] = 0;
    for (int i = f + 1; i < R.nn; i++) {
        int p = i; while (p >= 0 && p != f) p = R.n[p].parent; if (p != f) break;
        struct rnode *r = &R.n[i]; if (r->type != N_ELEM) continue;
        const char *nm = rh_attr(i, "name"); if (!nm || !nm[0] || rh_attr(i, "disabled")) continue;
        const char *val = 0; char tmp[256];
        if (r->tag == T_INPUT) {
            const char *t = rh_attr(i, "type"); if (!t) t = "text";
            if (pfx(t, "checkbox") || pfx(t, "radio")) { if (!web_checked(i)) continue; val = rh_attr(i, "value"); if (!val) val = "on"; }
            else if (pfx(t, "submit") || pfx(t, "image") || pfx(t, "button") || pfx(t, "reset")) { if (i != submitter) continue; val = rh_attr(i, "value"); if (!val) val = ""; }
            else if (pfx(t, "file")) continue;
            else val = web_field_value(i);
        } else if (r->tag == T_TEXTAREA) val = web_field_value(i);
        else if (r->tag == T_SELECT) {
            int sel = web_select_opt(i);
            if (sel >= 0) { val = rh_attr(sel, "value"); if (!val) { int t = R.n[sel].first; tmp[0] = 0; if (t >= 0 && R.n[t].type == N_TEXT) { int l = R.n[t].tlen < 255 ? R.n[t].tlen : 255; mcpy(tmp, R.sp + R.n[t].text, l); tmp[l] = 0; } val = tmp; } }
        } else if (r->tag == T_BUTTON) { if (i != submitter) continue; val = rh_attr(i, "value"); if (!val) val = ""; }
        else continue;
        if (!val) val = "";
        if (ustrlen(data) + ustrlen(nm) + ustrlen(val) * 3 + 4 >= PMAX - 4) break;
        if (data[0]) ustrcat(data, "&", PMAX);
        urlenc(data, PMAX, nm); ustrcat(data, "=", PMAX); urlenc(data, PMAX, val);
    }
    if (post) { go(act, 1); ustrcpy(W->post, data, PMAX); W->postlen = ustrlen(W->post); }
    else { ustrcat(act, "?", UMAX); ustrcat(act, data, UMAX); go(act, 1); }
}

// ---------------- Vídeo (MP4 H.264) ----------------
static bega_lock_t VL;                                  // todo lo de video.c (lo usa también el hilo del vídeo)
#define VMAX (96 << 20)
static struct { int node, state, w, h, n, dur, tpause, aud, afr, arate, va; struct fetch f; u64 t0; const u32 *frame; const short *pcm; char msg[110]; } V = { .node = -1 };
void snd_stop(void); void snd_play(const short *pcm, int frames, int rate, int from); int snd_pos(void); int snd_done(void);
void snd_pause(void); void snd_resume(void); int snd_present(void);
enum { V_NONE, V_LOAD, V_PLAY, V_PAUSE, V_ERR, V_END };
void web_audio_stop(void) { if (V.aud) { snd_stop(); bm_close(); V.pcm = 0; V.aud = 0; V.node = -1; V.state = V_NONE; } }
static void vid_stop(void) { mse_close(); fetch_reset(&V.f); if (V.va) snd_stop(); V.va = 0; bega_lock(&VL); bv_close(); bega_unlock(&VL); if (V.aud) { snd_stop(); bm_close(); V.pcm = 0; } V.aud = 0; V.node = -1; V.state = V_NONE; V.frame = 0; }
static int vid_src(int node, char *out) {
    const char *s = rh_attr(node, "src");
    if (!s || !s[0]) for (int c = R.n[node].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && R.n[c].tag == T_SOURCE) {
        const char *t = rh_attr(c, "type"), *u = rh_attr(c, "src"); if (!u) continue;
        if ((t && (has_sub(t, "mp4") || has_sub(t, "mpeg"))) || has_sub(u, ".mp4") || has_sub(u, ".mp3")) { s = u; break; }
        if (!s) s = u;
    }
    if (!s || !s[0] || pfx(s, "blob:")) return 0;
    resolve_href(s, out); return 1;
}
static int vclock(u64 now) { return V.va ? snd_pos() : (int)(now - V.t0); }   // con sonido, manda la tarjeta
static void vid_begin(u64 now) {                                       // empezar a reproducir (con sonido si lo hay)
    const short *pcm; int fr, rate;
    V.va = snd_present() && bv_audio(&pcm, &fr, &rate);
    if (V.va) { web_audio_stop(); snd_stop(); snd_play(pcm, fr, rate, 0); }
    V.state = V_PLAY; V.t0 = now;
}
static int is_mse_node(int node);
void web_media_cmd(const char *cmd, double v);
static void vid_click(int node) {
    u64 now = bega_time() / 1000000;
    if (is_mse_node(node)) { int p; double o[10]; extern int web_media_state(double *); web_media_state(o); p = o[1] > 0; web_media_cmd(p ? "play" : "pause", 0); return; }
    if (V.node == node) {
        if (V.aud) {                                         // audio: el reloj lo lleva la tarjeta de sonido
            if (V.state == V_PLAY) { snd_pause(); V.state = V_PAUSE; }
            else if (V.state == V_PAUSE) { snd_resume(); V.state = V_PLAY; }
            else if (V.state == V_END && V.pcm) { snd_play(V.pcm, V.afr, V.arate, 0); V.state = V_PLAY; }
            return;
        }
        if (V.state == V_PLAY) { V.tpause = vclock(now); if (V.va) snd_pause(); V.state = V_PAUSE; return; }
        if (V.state == V_PAUSE) { V.t0 = now - (u64)V.tpause; if (V.va) snd_resume(); V.state = V_PLAY; return; }
        if (V.state == V_END && V.f.body) {                  // otra vez desde el principio
            if (V.va) snd_stop();
            if (!bv_open(V.f.body, V.f.blen, &V.w, &V.h, &V.n, &V.dur)) vid_begin(now);
            return;
        }
        if (V.state == V_LOAD) return;
    }
    vid_stop(); V.node = node; V.aud = R.n[node].tag == T_AUDIO;
    if (V.aud) snd_stop();                                    // por si suena la app Música (comparten el decodificador)
    if (V.aud && !snd_present()) { V.state = V_ERR; ustrcpy(V.msg, "Este equipo no tiene una tarjeta de sonido que Bega conozca.", 110); return; }
    char url[UMAX];
    if (!vid_src(node, url)) { V.state = V_ERR; ustrcpy(V.msg, "Este vídeo no tiene una dirección que Bega pueda abrir (usa streaming).", 110); return; }
    if (!V.f.buf) { V.f.buf = ui_alloc((u64)VMAX + 16); V.f.cap = VMAX; }
    if (!V.f.buf || fetch_start(&V.f, url)) { V.state = V_ERR; ustrcpy(V.msg, "No se pudo empezar la descarga del vídeo.", 110); return; }
    V.state = V_LOAD;
}
static int mse_poll(void);
static int vid_poll(void) {
    if (mse_poll()) return 1;
    if (V.state == V_LOAD) {
        if (fetch_poll(&V.f)) { static u64 last; u64 n2 = bega_time() / 1000000; if (n2 - last > 250) { last = n2; wdamage(); } return 1; }
        if (fetch_ok(&V.f) && V.f.blen > 0 && V.aud) {
            if (!bm_decode((const unsigned char *)V.f.body, V.f.blen, &V.pcm, &V.afr, &V.arate)) {
                V.dur = (int)((long)V.afr * 1000 / V.arate); snd_play(V.pcm, V.afr, V.arate, 0); V.state = V_PLAY;
            } else { V.state = V_ERR; ustrcpy(V.msg, bm_error(), 110); }
        } else if (fetch_ok(&V.f) && V.f.blen > 0) {
            if (!bv_open(V.f.body, V.f.blen, &V.w, &V.h, &V.n, &V.dur)) vid_begin(bega_time() / 1000000);
            else { V.state = V_ERR; ustrcpy(V.msg, bv_error(), 110); }
        } else { V.state = V_ERR; ustrcpy(V.msg, V.f.len >= V.f.cap ? "El vídeo es demasiado grande (más de 96 MB)." : "No se pudo descargar el vídeo.", 110); }
        wdamage(); return 1;
    }
    if (V.state == V_PLAY && V.aud) {
        static u64 last; u64 now = bega_time() / 1000000;
        if (snd_done()) { V.state = V_END; wdamage(); return 1; }
        if (now - last >= 250) { last = now; wdamage(); }
        return 1;
    }
    if (V.state == V_PLAY) {
        static u64 last; u64 now = bega_time() / 1000000;
        if (now - last < 15) return 1;
        last = now;
        int t = vclock(now), done; V.frame = bv_at(t, &done);
        if (done && (V.va ? snd_done() : t >= V.dur)) V.state = V_END;
        if (W && W->w) damage(W->w->x, W->w->y + 38 + TOOL_H, W->w->w, W->w->h - 38 - TOOL_H);
        return 1;
    }
    return 0;
}
// Para el dibujo: la imagen actual del vídeo de ese nodo
static const u32 *mse_video(int *w, int *h, int *state, int *pos, int *dur);
const u32 *web_video(int node, int *w, int *h, int *state, int *pos, int *dur, const char **msg, int *kb) {
    if (is_mse_node(node)) { *msg = ""; *kb = 0; return mse_video(w, h, state, pos, dur); }
    *state = V.node == node ? V.state : V_NONE;
    *w = V.w; *h = V.h; *msg = V.msg; *dur = V.dur; *kb = V.f.len / 1024;
    u64 now = bega_time() / 1000000;
    if (V.aud) { *pos = V.state == V_END ? V.dur : (V.state == V_PLAY || V.state == V_PAUSE) ? snd_pos() : 0; return 0; }
    *pos = V.state == V_PLAY ? vclock(now) : V.state == V_PAUSE ? V.tpause : V.state == V_END ? V.dur : 0;
    return V.node == node && V.state >= V_PLAY && V.state != V_ERR ? V.frame : 0;
}

// ---------------- Vídeo por streaming (MSE) ----------------
static void mzero(void *p, int n) { unsigned char *q = p; while (n--) *q++ = 0; }
// La página (YouTube, por ejemplo) mete los trozos de vídeo y sonido con MediaSource; aquí está el
// reproductor: el reloj (lo lleva la tarjeta de sonido si hay audio), las esperas cuando faltan
// datos, los saltos y la imagen del <video src="blob:bega-mse-...">.
void snd_feed(const short *pcm, int frames, int shift);
static struct { int on, paused, waiting, ended, va, arate, frames, w, h, dur, node, seq; double pos, a_t0; u64 t0; const u32 *frame; } M;
static int is_mse_node(int node) {
    if (!M.on || node < 0 || node >= R.nn || R.n[node].tag != T_VIDEO) return 0;
    const char *s = rh_attr(node, "src"); return s && pfx(s, "blob:bega-mse");
}
// ---- La imagen del vídeo se decodifica en OTRO procesador (un hilo aparte) ----
// Así la interfaz no se para mientras se decodifica H.264: este hilo va decodificando hasta el
// instante que le pide la interfaz y deja la última imagen en uno de dos búferes; la interfaz
// solo la copia a la pantalla. Todo lo de video.c se toca con el cerrojo VL.
static volatile int vw_started, vw_on, vw_target, vw_cur = -1, vw_seq, vw_pw, vw_ph;
static u32 *vw_pub[2];
#define VW_MAXPX (1920 * 1088)
static void vw_main(void) {
    int last_pts = -1;
    for (;;) {
        bega_lock(&VL);
        if (!vw_on || !bv_mse_has(1)) { bega_unlock(&VL); last_pts = -1; bega_sleep(4); continue; }
        int done, more = 0;
        bv_at_n(vw_target, &done, 1, &more);
        int pts = bv_pts(), w = 0, h = 0; bv_mse_size(&w, &h);
        if (pts != last_pts && bv_frame_ready() && w > 0 && h > 0 && w * h <= VW_MAXPX) {
            const u32 *f = (const u32 *)bv_frame();
            int k = vw_cur < 0 ? 0 : 1 - vw_cur;
            if (f && vw_pub[k]) { for (long i = 0, n = (long)w * h; i < n; i++) vw_pub[k][i] = f[i]; vw_pw = w; vw_ph = h; __atomic_store_n(&vw_cur, k, __ATOMIC_RELEASE); vw_seq++; }
            last_pts = pts;
        }
        bega_unlock(&VL);
        if (more) bega_yield(); else bega_sleep(2);
    }
}
static void vw_start(void) {
    if (vw_started) return;
    vw_pub[0] = ui_alloc((u64)VW_MAXPX * 4); vw_pub[1] = ui_alloc((u64)VW_MAXPX * 4);
    char *st = ui_alloc(1 << 20);
    if (!vw_pub[0] || !vw_pub[1] || !st) return;
    if (bega_thread(vw_main, st + (1 << 20)) == 0) vw_started = 1;
}
static void mse_close(void) { if (!M.on) return; bega_lock(&VL); vw_on = 0; vw_cur = -1; if (M.va) snd_stop(); bv_close(); bega_unlock(&VL); mzero(&M, sizeof M); }
void web_mse_open(void) { vid_stop(); vw_start(); bega_lock(&VL); bv_mse_open(); vw_cur = -1; bega_unlock(&VL); mzero(&M, sizeof M); M.on = 1; M.paused = 1; M.t0 = bega_time() / 1000000; }
int web_mse_append(int kind, const unsigned char *d, long n) { if (!M.on) return -1; bega_lock(&VL); int r = bv_mse_append(kind, d, n); bega_unlock(&VL); M.ended = 0; return r; }
static double mse_now(u64 now) {                                       // posición en ms
    if (M.va) return M.a_t0 + snd_pos();
    if (M.paused || M.waiting) return M.pos;
    return M.pos + (double)(now - M.t0);
}
static void media_cmd_(const char *cmd, double v);
void web_media_cmd(const char *cmd, double v) { if (!M.on) return; if (!ustrcmp_(cmd, "close")) { mse_close(); wdamage(); return; } bega_lock(&VL); media_cmd_(cmd, v); bega_unlock(&VL); }
static void media_cmd_(const char *cmd, double v) {
    u64 now = bega_time() / 1000000;
    if (!ustrcmp_(cmd, "play")) {
        if (M.ended) { M.ended = 0; bv_mse_seek(0); M.pos = 0; if (M.va) { snd_stop(); M.va = 0; } }
        if (M.paused) { M.paused = 0; M.t0 = now; if (M.va && !M.waiting) snd_resume(); }
    } else if (!ustrcmp_(cmd, "pause")) {
        if (!M.paused) { M.pos = mse_now(now); M.paused = 1; if (M.va) snd_pause(); }
    } else if (!ustrcmp_(cmd, "seek")) {
        if (M.va) { snd_stop(); M.va = 0; }
        bv_mse_seek(v); M.pos = v * 1000; M.t0 = now; M.ended = 0; M.waiting = 1;
    } else if (!ustrcmp_(cmd, "eos")) bv_mse_eos((int)v);
    else if (!ustrcmp_(cmd, "duration")) bv_mse_set_duration(v);
    wdamage();
}
// [tiempo s, en pausa, ancho, alto, esperando, terminado, duración s, hay imagen]
int web_media_state(double *o) {
    u64 now = bega_time() / 1000000;
    o[0] = M.on ? mse_now(now) / 1000.0 : 0; o[1] = M.paused; o[2] = M.w; o[3] = M.h; o[4] = M.waiting; o[5] = M.ended;
    o[6] = M.on ? M.dur / 1000.0 : 0; o[7] = M.frame != 0;
    return M.on;
}
static int mse_poll_(u64 now);
static int mse_poll(void) {
    if (!M.on) return 0;
    static u64 last; u64 now = bega_time() / 1000000;
    if (now - last < 15) return 1;
    if (!bega_trylock(&VL)) return 1;                                 // el otro hilo está decodificando: luego
    last = now;
    int r = mse_poll_(now); bega_unlock(&VL); return r;
}
static int mse_poll_(u64 now) {
    // sonido: se decodifica lo que va llegando y se le da a la tarjeta
    int has_a = bv_mse_has(2) && snd_present();
    const short *pcm; int fr = 0, rate = 0; double t0 = 0;
    int ha = has_a && bv_mse_audio(&pcm, &fr, &rate, &t0);
    if (ha) {
        if (!M.va) {
            int from = (int)((M.pos - t0) * rate / 1000); if (from < 0) from = 0; if (from > fr) from = fr;
            web_audio_stop(); snd_stop(); snd_play(pcm, fr, rate, from); snd_feed(pcm, fr, 0);
            M.va = 1; M.arate = rate; M.a_t0 = t0;
            if (M.paused || M.waiting) snd_pause();
        } else {
            snd_feed(pcm, fr, 0); M.a_t0 = t0;
            int played = snd_pos();                                   // ya sonado: quitar lo viejo (más de 20 s)
            if (played > 40000) { int sh = (played - 20000) * rate / 1000; bv_mse_audio_trim(sh); bv_mse_audio(&pcm, &fr, &rate, &t0); snd_feed(pcm, fr, sh); M.a_t0 = t0; }
        }
    }
    double t = mse_now(now);
    int done = 0;
    (void)done;
    if (bv_mse_has(1)) {                                              // la imagen la decodifica el otro hilo
        vw_target = (int)t + 10; vw_on = 1;
        int c = __atomic_load_n(&vw_cur, __ATOMIC_ACQUIRE);
        if (c >= 0) { M.frame = vw_pub[c]; M.w = vw_pw; M.h = vw_ph; }
    }
    M.dur = bv_duration();
    // ¿faltan datos para seguir?
    int need = 0;
    if (bv_mse_has(1) && bv_mse_waiting()) need = 1;
    if (has_a && !M.va) need = 1;
    if (M.va && ha) { double end = M.a_t0 + (double)fr * 1000.0 / (M.arate ? M.arate : 1); if (end - t < 120 && !bv_mse_eos_on()) need = 1; }
    if (!bv_mse_has(1) && !has_a) need = 1;
    int dur = bv_duration();
    double aend = M.va && ha ? M.a_t0 + (double)fr * 1000.0 / (M.arate ? M.arate : 1) : 1e18;
    if (bv_mse_eos_on() && ((dur > 0 && t >= dur - 60) || t >= aend - 30)) { if (!M.ended) { M.ended = 1; M.pos = dur; if (!M.paused) { M.paused = 1; if (M.va) snd_pause(); } } need = 0; }
    if (need && !M.waiting) { M.pos = t; M.waiting = 1; if (M.va && !M.paused) snd_pause(); }
    else if (!need && M.waiting) { M.waiting = 0; M.pos = t; M.t0 = now; if (M.va && !M.paused) snd_resume(); }
    if (vw_seq != M.seq && W && W->w) {                               // imagen nueva: se redibuja solo el vídeo
        M.seq = vw_seq;
        int nd = M.node; if (nd < 0 || nd >= R.nn || !is_mse_node(nd)) { nd = -1; for (int i = 0; i < R.nn; i++) if (is_mse_node(i)) { nd = i; break; } M.node = nd; }
        extern int web_node_rect(int node, int *x, int *y, int *w, int *h);
        int rx, ry, rw, rh;
        if (nd >= 0 && web_node_rect(nd, &rx, &ry, &rw, &rh)) damage(W->w->x + rx - 2, W->w->y + 38 + TOOL_H + ry - 2, rw + 4, rh + 4);
        else damage(W->w->x, W->w->y + 38 + TOOL_H, W->w->w, W->w->h - 38 - TOOL_H);
    }
    return 1;
}
static const u32 *mse_video(int *w, int *h, int *state, int *pos, int *dur) {
    u64 now = bega_time() / 1000000;
    *w = M.w; *h = M.h; *pos = (int)mse_now(now); *dur = M.dur;
    *state = M.ended ? V_END : M.paused ? V_PAUSE : V_PLAY;               // la espera la enseña la propia página (su rueda de carga)
    return M.frame;
}

// ---------------- Carga ----------------
static void stop_load(void) {
    if (W->lstate >= L_CONNECT && W->sock >= 0) bega_net_close(H_NET, W->sock);
    W->lstate = L_IDLE; W->sock = -1;
}
static void start_load(void) {
    js_stop();
    W->lstate = L_RESOLVE; W->sock = -1; W->rawlen = 0; W->t0 = bega_time() / 1000000; W->raw_body = 0;
    imgs_reset(); sty_sig = 0;
    char s[120] = "Buscando "; ustrcat(s, W->host, 120); ustrcat(s, "...", 120); set_status(s);
}
static void hist_push(const char *u) {
    if (W->nhist && !ustrcmp_(W->hist[W->nhist - 1], u)) return;
    if (W->nhist == 24) { for (int i = 1; i < 24; i++) ustrcpy(W->hist[i - 1], W->hist[i], UMAX); W->nhist--; }
    ustrcpy(W->hist[W->nhist++], u, UMAX); W->fwd = 0;
}

// Los buscadores envuelven sus resultados en una página intermedia que salta con JavaScript
// (duckduckgo.com/l/?uddg=..., google.com/url?q=...). Bega va directamente al destino.
static int str_has(const char *s, const char *t) { int n = ustrlen(t); for (; *s; s++) if (ieq(s, t, n)) return 1; return 0; }
static void unwrap_redirect(char *u) {
    for (int round = 0; round < 3; round++) {
        char t[UMAX]; t[0] = 0;
        if (str_has(u, "duckduckgo.com/l/")) query_param(u, "uddg", t, UMAX);
        else if (str_has(u, "bing.com/ck/a")) site_unwrap_bing(u, t, UMAX);
        else if (str_has(u, "google.") && str_has(u, "/url?")) { if (!query_param(u, "q", t, UMAX)) query_param(u, "url", t, UMAX); }
        if (!(pfx(t, "http://") || pfx(t, "https://"))) return;
        ustrcpy(u, t, UMAX);
    }
}
// <meta http-equiv="refresh" content="0; url=..."> en las primeras líneas de la página.
// Lo que va dentro de <noscript> es para navegadores SIN JavaScript: Bega lo tiene, así que se salta
// (el login de Microsoft, por ejemplo, lleva ahí una redirección a «/jsdisabled»). Igual con <script> y <template>.
static int meta_refresh(const char *b, int n, char *out) {
    if (n > 20000) n = 20000;
    static const char *const SKIP[3] = { "noscript", "script", "template" };
    for (int i = 0; i + 10 < n; i++) {
        if (b[i] != '<') continue;
        int sk = -1; for (int k = 0; k < 3; k++) { int l = ustrlen(SKIP[k]); if (i + 1 + l < n && ieq(b + i + 1, SKIP[k], l) && (b[i + 1 + l] == '>' || b[i + 1 + l] == ' ' || b[i + 1 + l] == '\t' || b[i + 1 + l] == '\n' || b[i + 1 + l] == '\r')) { sk = k; break; } }
        if (sk >= 0) {                                       // saltar hasta su </...>
            int l = ustrlen(SKIP[sk]), j = i + 1 + l;
            while (j + 2 + l < n && !(b[j] == '<' && b[j + 1] == '/' && ieq(b + j + 2, SKIP[sk], l))) j++;
            i = j; continue;
        }
        if (!ieq(b + i + 1, "meta", 4)) continue;
        int e = i; while (e < n && b[e] != '>') e++;
        char he[24], ct[UMAX];
        if (attr(b + i + 1, e - i - 1, "http-equiv", he, 24) && ieq(he, "refresh", 7) && attr(b + i + 1, e - i - 1, "content", ct, UMAX)) {
            for (int k = 0; ct[k]; k++) if (ieq(ct + k, "url=", 4)) {
                const char *v = ct + k + 4; while (*v == '\'' || *v == '"' || *v == ' ') v++;
                ustrcpy(out, v, UMAX); int l = ustrlen(out); while (l && (out[l - 1] == '\'' || out[l - 1] == '"' || out[l - 1] == ' ')) out[--l] = 0;
                return l > 0;
            }
        }
        i = e;
    }
    return 0;
}

// ---------------- Pestañas, historial y marcadores ----------------
// Cada pestaña guarda su dirección, su historial y por dónde ibas. Solo la pestaña de delante
// tiene la página montada en memoria; al volver a otra, se vuelve a cargar (como hace Chrome
// con las pestañas "dormidas") y se recupera la posición.
#define NTABS 10
struct tab { char title[64]; int scroll, nhist, fwd; char hist[24][UMAX]; };
static struct tab *tabs; static int ntabs, ctab, pend_scroll = -1;
#define NHIS 300
#define NMARK 60
struct hent { char url[300], title[64]; };
static struct hent *his, *marks; static int nhis, nmarks, lists_loaded;
static void go(const char *u0, int push);
static void start_edit(void);
static int list_file(const char *name, int create) {
    int h = fs_home(); int n = fs_lookup(h, name);
    if (n < 0 && create) { int err; n = fs_create(h, name, 0, &err); }
    return n;
}
static void list_load(const char *name, struct hent *L_, int *n, int max) {
    *n = 0; int f = list_file(name, 0); struct fnode *fn = f >= 0 ? fs_node(f) : 0;
    if (!fn || !fn->data) return;
    const char *d = fn->data; int len = fn->size, i = 0;
    while (i < len && *n < max) {
        struct hent *e = &L_[*n]; int k = 0;
        while (i < len && d[i] != '\t' && d[i] != '\n') { if (k < 299) e->url[k++] = d[i]; i++; } e->url[k] = 0;
        k = 0; if (i < len && d[i] == '\t') { i++; while (i < len && d[i] != '\n') { if (k < 63) e->title[k++] = d[i]; i++; } } e->title[k] = 0;
        if (i < len) i++;
        if (e->url[0]) (*n)++;
    }
}
static void list_save(const char *name, struct hent *L_, int n) {
    int f = list_file(name, 1); if (f < 0) return;
    static char buf[NHIS * 370]; int o = 0;
    for (int i = 0; i < n; i++) {
        int a = ustrlen(L_[i].url), b = ustrlen(L_[i].title); if (o + a + b + 3 >= (int)sizeof buf) break;
        mcpy(buf + o, L_[i].url, a); o += a; buf[o++] = '\t'; mcpy(buf + o, L_[i].title, b); o += b; buf[o++] = '\n';
    }
    fs_write(f, buf, o, 0); fs_mark_dirty();
}
static void lists_init(void) {
    if (lists_loaded) return; lists_loaded = 1;
    his = ui_alloc(sizeof(struct hent) * NHIS); marks = ui_alloc(sizeof(struct hent) * NMARK);
    tabs = ui_alloc(sizeof(struct tab) * NTABS); ntabs = 1; ctab = 0;
    list_load(".historial-web", his, &nhis, NHIS); list_load(".marcadores-web", marks, &nmarks, NMARK);
    { int f = data_file(".youtube-bega", 0); struct fnode *n = f >= 0 ? fs_node(f) : 0; if (n && n->data && n->size) sites_yt_load(n->data, n->size); }   // lo visto en YouTube
}
static void copy_title(char *dst, const char *t) { int k = 0; for (; t[k] && k < 63; k++) dst[k] = (t[k] == '\t' || t[k] == '\n') ? ' ' : t[k]; dst[k] = 0; if (k == 63) { int c = 60; while (c > 0 && (dst[c] & 0xC0) == 0x80) c--; dst[c] = 0; ustrcat(dst, "...", 64); } }
static void his_add(const char *url, const char *title) {   // lo más nuevo, primero; sin repetidos
    if (!his || pfx(url, "bega:")) return;
    int j = 0; for (int i = 0; i < nhis; i++) if (ustrcmp_(his[i].url, url)) { if (j != i) his[j] = his[i]; j++; }
    nhis = j; if (nhis == NHIS) nhis--;
    for (int i = nhis; i > 0; i--) his[i] = his[i - 1];
    ustrcpy(his[0].url, url, 300); copy_title(his[0].title, title); nhis++;
    list_save(".historial-web", his, nhis);
}
static int mark_find(const char *url) { for (int i = 0; i < nmarks; i++) if (!ustrcmp_(marks[i].url, url)) return i; return -1; }
static int mark_toggle(void) {                                 // 1 guardado, 0 quitado, -1 no se puede
    if (W->home || pfx(W->url, "bega:")) return -1;
    char cu[UMAX]; current_url(cu);
    int i = mark_find(cu);
    if (i >= 0) { for (; i + 1 < nmarks; i++) marks[i] = marks[i + 1]; nmarks--; list_save(".marcadores-web", marks, nmarks); return 0; }
    if (nmarks == NMARK) return -1;
    ustrcpy(marks[nmarks].url, cu, 300); copy_title(marks[nmarks].title, W->title); nmarks++;
    list_save(".marcadores-web", marks, nmarks); return 1;
}
static void html_esc(char *b, int max, const char *t) {
    for (; *t; t++) { if (*t == '<') ustrcat(b, "&lt;", max); else if (*t == '&') ustrcat(b, "&amp;", max); else if (*t == '"') ustrcat(b, "&quot;", max);
        else { int l = ustrlen(b); if (l + 1 < max) { b[l] = *t; b[l + 1] = 0; } } }
}
static void list_page(int history) {
    static char b[NHIS * 800];
    int max = (int)sizeof b;
    ustrcpy(b, "<html><head><title>", max); ustrcat(b, history ? "Historial" : "Marcadores", max);
    ustrcat(b, "</title><style>body{background:#f6f7f9;font-family:sans-serif;margin:0;color:#202124}.w{max-width:760px;margin:0 auto;padding:28px 20px}"
               "h1{font-size:28px;margin:0 0 6px}.s{color:#5f6368;font-size:14px;margin-bottom:22px}.r{display:block;background:#fff;border-radius:12px;padding:12px 16px;margin:0 0 8px;text-decoration:none;border:1px solid #e3e5e8}"
               ".t{color:#1a0dab;font-size:16px}.u{color:#188038;font-size:13px;margin-top:3px}.e{color:#5f6368;padding:40px 0;text-align:center}</style></head><body><div class=\"w\"><h1>", max);
    ustrcat(b, history ? "Historial" : "Marcadores", max); ustrcat(b, "</h1><div class=\"s\">", max);
    ustrcat(b, history ? "Las páginas que has abierto, de la más reciente a la más antigua. Se guardan en tu carpeta (.historial-web)."
                       : "Tus páginas guardadas. Ctrl+D en una página la guarda o la quita.", max);
    ustrcat(b, "</div>", max);
    struct hent *L_ = history ? his : marks; int n = history ? nhis : nmarks;
    if (!n) ustrcat(b, history ? "<div class=\"e\">Todavía no has visitado ninguna página.</div>" : "<div class=\"e\">Aún no tienes marcadores. Abre una página y pulsa Ctrl+D.</div>", max);
    for (int i = 0; i < n; i++) {
        if (ustrlen(b) + 900 >= max) break;
        ustrcat(b, "<a class=\"r\" href=\"", max); html_esc(b, max, L_[i].url); ustrcat(b, "\"><div class=\"t\">", max);
        html_esc(b, max, L_[i].title[0] ? L_[i].title : L_[i].url); ustrcat(b, "</div><div class=\"u\">", max); html_esc(b, max, L_[i].url); ustrcat(b, "</div></a>", max);
    }
    ustrcat(b, "</div></body></html>", max);
    W->raw_body = b; W->raw_bl = ustrlen(b); W->raw_plain = 0; layout_page(b, W->raw_bl, 0);
    ustrcpy(W->title, history ? "Historial" : "Marcadores", 120);
}
static void tab_save(void) {
    struct tab *t = &tabs[ctab];
    copy_title(t->title, W->home ? "Nueva pestaña" : W->title[0] ? W->title : W->url);
    t->scroll = W->scroll; t->nhist = W->nhist; t->fwd = W->fwd;
    for (int i = 0; i < W->nhist + W->fwd && i < 24; i++) ustrcpy(t->hist[i], W->hist[i], UMAX);
}
static void tab_show(int i) {
    ctab = i; struct tab *t = &tabs[i];
    W->nhist = t->nhist; W->fwd = t->fwd;
    for (int k = 0; k < t->nhist + t->fwd && k < 24; k++) ustrcpy(W->hist[k], t->hist[k], UMAX);
    if (!W->nhist) { go("bega:inicio", 1); W->editing = 1; W->url[0] = 0; W->urllen = 0; }
    else { int f = W->fwd; char u[UMAX]; ustrcpy(u, W->hist[W->nhist - 1], UMAX); go(u, 0); W->fwd = f; pend_scroll = t->scroll; }
    wdamage();
}
static void tab_new(void) {
    if (ntabs >= NTABS) return;
    tab_save(); tabs[ntabs].nhist = 0; tabs[ntabs].fwd = 0; tabs[ntabs].scroll = 0; ustrcpy(tabs[ntabs].title, "Nueva pestaña", 64);
    ntabs++; tab_show(ntabs - 1);
}
static void tab_close(int i) {
    if (ntabs == 1) { tabs[0].nhist = 0; tabs[0].fwd = 0; tab_show(0); return; }
    if (i != ctab) tab_save();
    for (int k = i; k + 1 < ntabs; k++) tabs[k] = tabs[k + 1];
    ntabs--;
    if (i == ctab) tab_show(i < ntabs ? i : ntabs - 1);
    else { if (i < ctab) ctab--; wdamage(); }
}
static void tab_switch(int i) { if (i == ctab || i < 0 || i >= ntabs) return; tab_save(); tab_show(i); }
// Barra de pestañas (en la barra de título de la ventana, como Chrome)
static void tabs_geom(int maxw, int *tw) { int w = (maxw - 44) / (ntabs ? ntabs : 1); if (w > 230) w = 230; if (w < 60) w = 60; *tw = w; }
void web_draw_tabs(Surf *s, int x, int y, int maxw, int act) {
    if (!W || !tabs) return;
    int tw; tabs_geom(maxw, &tw);
    for (int i = 0; i < ntabs; i++) {
        int tx = x + i * (tw + 4), cur = i == ctab;
        if (cur) rrect(s, tx, y + 5, tw, 28, 9, C_HOVER, 255);
        else if (i + 1 != ctab && i + 1 < ntabs) fill(s, tx + tw + 1, y + 12, 1, 14, C_LINE);
        char tt[96]; ustrcpy(tt, cur ? (W->home ? "Nueva pestaña" : W->title[0] ? W->title : "Cargando...") : tabs[i].title, 96);
        if (cur && W->lstate != L_IDLE) rrect(s, tx + 10, y + 15, 8, 8, 4, 0x8AB4F8, 255);
        int tx0 = tx + (cur && W->lstate != L_IDLE ? 24 : 12);
        while (ustrlen(tt) > 4 && text_w(&F16, tt) > tw - (tx0 - tx) - 26) { int l = ustrlen(tt); int c = l - 4; while (c > 0 && (tt[c] & 0xC0) == 0x80) c--; tt[c] = 0; ustrcat(tt, "...", 96); }
        text(s, &F16, tx0, y + 10, tt, cur ? (act ? C_TXT : C_TXT2) : C_TXT3);
        int cx = tx + tw - 18, cy = y + 15;                              // cerrar
        u32 xc = cur ? C_TXT2 : C_TXT3;
        for (int k = 0; k < 8; k++) { fill(s, cx + k, cy + k, 1, 1, xc); fill(s, cx + k, cy + 7 - k, 1, 1, xc); }
    }
    int px = x + ntabs * (tw + 4) + 6;                                    // nueva pestaña
    if (ntabs < NTABS) { fill(s, px + 4, y + 18, 13, 2, C_TXT2); fill(s, px + 9, y + 13, 2, 12, C_TXT2); }
}
static int webi_tabs_click(int rx, int maxw) {          // rx relativo al comienzo de la barra; 1 si era una pestaña
    if (!W || !tabs || rx < 0) return 0;
    int tw; tabs_geom(maxw, &tw);
    int i = rx / (tw + 4);
    if (i < ntabs) { int ox = rx - i * (tw + 4); if (ox >= tw) return 0;
        if (ox >= tw - 24) tab_close(i); else tab_switch(i); return 1; }
    int px = ntabs * (tw + 4) + 6;
    if (rx >= px && rx < px + 24 && ntabs < NTABS) { tab_new(); return 1; }
    return 0;
}
static int webi_shortcut(int code) {                    // atajos con Ctrl en el navegador
    if (!W || !tabs) return 0;
    if (code == 20) { tab_new(); return 1; }                                   // Ctrl+T
    if (code == 17) { tab_close(ctab); return 1; }                             // Ctrl+W
    if (code == 15) { if (ntabs > 1) tab_switch((ctab + 1) % ntabs); return 1; }   // Ctrl+Tab
    if (code == 35) { go("bega:historial", 1); return 1; }                     // Ctrl+H
    if (code == 48) { go("bega:marcadores", 1); return 1; }                    // Ctrl+B
    if (code == 33 && RM && !W->home) { finding = 1; findq[0] = 0; findl = 0; findn = 0; rp_find_clear(); wdamage(); return 1; }   // Ctrl+F: buscar en la página
    if (code == 32) {                                                          // Ctrl+D
        int r = mark_toggle();
        set_status(r == 1 ? "Guardada en marcadores" : r == 0 ? "Quitada de marcadores" : "Esta página no se puede guardar");
        return 1;
    }
    return 0;
}
static void start_edit(void);
static void host_except(const char *h);
static void go(const char *u0, int push) {
    vid_stop();
    char u[UMAX]; ustrcpy(u, u0, UMAX);
    int n = ustrlen(u); while (n && is_sp(u[n - 1])) u[--n] = 0;
    unwrap_redirect(u);                                   // enlaces de buscador que solo redirigen
    const char *p = u; while (is_sp(*p)) p++;
    W->editing = 0; W->notice[0] = 0; W->postlen = 0; finding = 0; rp_find_clear();
    if (pfx(p, "bega:confiar:")) {                                          // «Continuar de todos modos»
        const char *url = p + 13; char h[80]; int i = 0; const char *q = pfx(url, "https://") ? url + 8 : url;
        while (q[i] && q[i] != '/' && q[i] != ':' && i < 79) { h[i] = (char)lower(q[i]); i++; } h[i] = 0;
        host_except(h); go(url, 0); return;
    }
    if (pfx(p, "bega:historial") || pfx(p, "bega:marcadores")) {           // páginas propias
        stop_load(); reset_page(); W->home = 0; W->secure_page = 0; W->can_read = 0; W->scroll = 0;
        ustrcpy(W->url, p[5] == 'h' ? "bega:historial" : "bega:marcadores", UMAX); W->urllen = ustrlen(W->url); W->host[0] = 0;
        if (push) hist_push(W->url);
        list_page(p[5] == 'h'); set_status(""); wdamage(); return;
    }
    if (!*p || pfx(p, "bega:")) {
        stop_load(); reset_page(); W->home = 1; W->secure_page = 0; W->can_read = 0;
        ustrcpy(W->url, "bega:inicio", UMAX); W->urllen = ustrlen(W->url); W->host[0] = 0;
        ustrcpy(W->title, "Inicio", 120); set_status("");
        if (push) hist_push(W->url);
        wdamage(); return;
    }
    char q[UMAX];
    int dot = 0, space = 0;
    for (int i = 0; p[i]; i++) { if (p[i] == '.' || p[i] == ':' || p[i] == '/') dot = 1; if (p[i] == ' ') space = 1; }
    if (!dot || space) { ustrcpy(q, SEARCH, UMAX); urlenc(q, UMAX, p); p = q; }      // palabras: buscar
    else if (!pfx(p, "http://") && !pfx(p, "https://")) { ustrcpy(q, "https://", UMAX); ustrcat(q, p, UMAX); p = q; }
    if (!parse_url(p)) { show_error("Dirección no válida", "No entiendo esa dirección.", 0, 0); wdamage(); return; }
    // La búsqueda de Google ya solo da resultados con JavaScript: se hace la misma en DuckDuckGo
    if (has_sub(W->host, "google.") && pfx(W->path, "/search")) {
        char term[200];
        if (query_param(W->path, "q", term, sizeof term)) {
            ustrcpy(q, SEARCH, UMAX); urlenc(q, UMAX, term); parse_url(q);
        }
    }
    stop_load(); W->redirects = 0;
    current_url(W->url); W->urllen = ustrlen(W->url);
    if (push) hist_push(W->url);
    // YouTube sin historial: su portada viene vacía; Bega pide las tendencias y las enseña como inicio
    if ((!ustrcmp_(W->host, "www.youtube.com") || !ustrcmp_(W->host, "youtube.com") || !ustrcmp_(W->host, "m.youtube.com")) && (!W->path[0] || !ustrcmp_(W->path, "/")) && !sites_yt_has())
        ustrcpy(W->path, "/results?search_query=m%C3%BAsica&bega=inicio", sizeof W->path);
    start_load();
    wdamage();
}
static void back(void) {
    if (W->nhist < 2) return;
    W->nhist--;
    char u[UMAX]; ustrcpy(u, W->hist[W->nhist - 1], UMAX);
    int f = W->fwd + 1; go(u, 0); W->fwd = f;
}
static void forward(void) {
    if (!W->fwd || W->nhist >= 24) return;
    W->nhist++;
    char u[UMAX]; ustrcpy(u, W->hist[W->nhist - 1], UMAX);
    int f = W->fwd - 1; go(u, 0); W->fwd = f;
}

static int header_end(void) {
    for (int i = 0; i + 3 < W->rawlen; i++) if (W->raw[i] == '\r' && W->raw[i + 1] == '\n' && W->raw[i + 2] == '\r' && W->raw[i + 3] == '\n') return i;
    return -1;
}
// Respuesta completa sin esperar al cierre: Content-Length cumplido o último trozo recibido
static int response_complete(void) {
    char *r = W->raw; int n = W->rawlen, he = header_end();
    if (he < 0) return 0;
    int cl = -1, chunked = 0;
    for (int i = 0; i < he; i++) {
        if (r[i] != '\n') continue;
        const char *l = r + i + 1;
        if (ieq(l, "content-length:", 15)) { cl = 0; const char *p = l + 15; while (*p == ' ') p++; while (*p >= '0' && *p <= '9') cl = cl * 10 + *p++ - '0'; }
        if (ieq(l, "transfer-encoding:", 18)) { const char *p = l + 18; while (p < r + he && *p != '\r') { if (ieq(p, "chunked", 7)) chunked = 1; p++; } }
    }
    int code = 0; { int i = 9; while (i < he && r[i] >= '0' && r[i] <= '9') code = code * 10 + r[i++] - '0'; }
    if (code == 204 || code == 304) return 1;
    if (chunked) return n - he >= 9 && r[n - 1] == '\n' && r[n - 2] == '\r' && r[n - 3] == '\n' && r[n - 4] == '\r' && r[n - 5] == '0' && (r[n - 6] == '\n');
    if (cl >= 0) return n - he - 4 >= cl;
    return 0;
}

static void finish(void) {
    char *r = W->raw; int n = W->rawlen, he = header_end();
    if (he < 0 || !pfx(r, "HTTP/")) { show_error("Respuesta no válida", "El servidor no ha respondido con HTTP.", 0, 0); set_status("Error"); return; }
    int code = 0; { int i = 5; while (i < he && r[i] != ' ') i++; while (i < he && r[i] == ' ') i++; while (i < he && r[i] >= '0' && r[i] <= '9') code = code * 10 + r[i++] - '0'; }
    int chunked = 0, plain = 0, html = 1, gz = 0; char loc[UMAX]; loc[0] = 0; char ctype[60]; ctype[0] = 0;
    int attach = 0; char dname[64]; dname[0] = 0;
    for (int i = 0; i < he; i++) {
        if (r[i] != '\n') continue;
        const char *l = r + i + 1; int ll = 0; while (l + ll < r + he && l[ll] != '\r') ll++;
        if (ll > 11 && ieq(l, "set-cookie:", 11)) { char cv[400]; int k = 11, m = 0; while (k < ll && l[k] == ' ') k++; while (k < ll && m < 399) cv[m++] = l[k++]; cv[m] = 0; set_cookie(cv); }
        if (ll > 20 && ieq(l, "content-disposition:", 20)) {
            for (int k = 20; k + 10 <= ll; k++) if (ieq(l + k, "attachment", 10)) attach = 1;
            for (int k = 20; k + 9 <= ll; k++) if (ieq(l + k, "filename=", 9)) { k += 9; if (l[k] == '"') k++; int m = 0; while (k < ll && l[k] != '"' && l[k] != ';' && m < 62) { char c = l[k++]; dname[m++] = (c == '/' || c == '\\') ? '_' : c; } dname[m] = 0; break; }
        }
        if (ll > 17 && ieq(l, "content-encoding:", 17)) { int k = 17; while (k < ll && l[k] == ' ') k++; if (ieq(l + k, "gzip", 4)) gz = 1; }
        if (ll > 9 && ieq(l, "location:", 9)) { int k = 9; while (k < ll && l[k] == ' ') k++; int m = 0; while (k < ll && m < 298) loc[m++] = l[k++]; loc[m] = 0; }
        if (ll > 18 && ieq(l, "transfer-encoding:", 18)) for (int k = 18; k + 7 <= ll; k++) if (ieq(l + k, "chunked", 7)) chunked = 1;
        if (ll > 13 && ieq(l, "content-type:", 13)) {
            int k = 13; while (k < ll && l[k] == ' ') k++; int m = 0; while (k < ll && m < 58 && l[k] != ';') ctype[m++] = (char)lower(l[k++]); ctype[m] = 0;
            html = pfx(ctype, "text/html") || pfx(ctype, "application/xhtml");
            plain = (pfx(ctype, "text/") || pfx(ctype, "application/json")) && !html;
        }
    }
    if (code >= 300 && code < 400 && loc[0]) {
        if (++W->redirects > 8) { show_error("Demasiadas redirecciones", "La web redirige en bucle.", 0, 0); set_status("Error"); return; }
        char abs[UMAX]; resolve_href(loc, abs);
        int rd = W->redirects; char nt[160]; ustrcpy(nt, W->notice, 160);
        W->postlen = 0; W->post[0] = 0;                        // tras un POST, la redirección es un GET
        parse_url(abs); current_url(W->url); W->urllen = ustrlen(W->url);
        if (W->nhist) ustrcpy(W->hist[W->nhist - 1], W->url, UMAX);
        start_load(); W->redirects = rd; ustrcpy(W->notice, nt, 160);
        return;
    }
    char *body = r + he + 4; int bl = n - he - 4;
    if (chunked) {
        int o = 0, i = 0;
        while (i < bl) {
            int sz = 0, any = 0;
            while (i < bl) { int c = lower(body[i]), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) break; sz = sz * 16 + d; i++; any = 1; if (sz > RAWMAX) break; }
            while (i < bl && body[i] != '\n') i++;
            i++;
            if (!any || sz == 0) break;
            if (sz > bl - i) sz = bl - i;
            for (int k = 0; k < sz; k++) body[o++] = body[i + k];
            i += sz + 2;
        }
        bl = o;
    }
    if (gz) {                                               // página comprimida: descomprimir en la zona de memoria de la página
        u8 *dst = img_arena_alloc((u64)8 << 20);
        int m = dst ? inflate_gzip((u8 *)body, bl, dst, (8 << 20) - 1) : -1;
        if (m < 0) { show_error("Página comprimida dañada", "No se pudo descomprimir la respuesta (gzip).", 0, 0); set_status("Error"); return; }
        dst[m] = 0; body = (char *)dst; bl = m;
    }
    W->postlen = 0;
    int own_view = 0;
    if (html && bl > 0) {                                    // vistas propias de Bega (buscador, YouTube)
        int cap = 768 * 1024; char *dst = (char *)img_arena_alloc((u64)cap);
        int m = dst ? site_transform(W->host, W->path, body, bl, dst, cap) : -1;
        if (m > 0) {
            body = dst; bl = m; own_view = 1;
            if (has_sub(W->path, "bega=inicio")) { ustrcpy(W->path, "/", sizeof W->path); current_url(W->url); W->urllen = ustrlen(W->url); if (W->nhist) ustrcpy(W->hist[W->nhist - 1], W->url, UMAX); }
            if (has_sub(W->host, "youtube.com") && (pfx(W->path, "/watch") || pfx(W->path, "/shorts/"))) {   // guardar lo visto
                static char yb[16000]; int n = sites_yt_save(yb, sizeof yb);
                int f = data_file(".youtube-bega", 1); if (f >= 0 && n > 0) { fs_write(f, yb, n, 0); fs_mark_dirty(); }
            }
        }
    }
    if (html && bl > 0 && W->redirects < 8) {              // redirección con <meta refresh>
        char mr[UMAX];
        if (meta_refresh(body, bl, mr)) {
            char abs[UMAX], cur[UMAX]; resolve_href(mr, abs); unwrap_redirect(abs); current_url(cur);
            if (!ustrcmp_(abs, cur)) goto no_refresh;
            int rd = ++W->redirects; char nt[160]; ustrcpy(nt, W->notice, 160);
            parse_url(abs); current_url(W->url); W->urllen = ustrlen(W->url);
            if (W->nhist) ustrcpy(W->hist[W->nhist - 1], W->url, UMAX);
            start_load(); W->redirects = rd; ustrcpy(W->notice, nt, 160);
            return;
        }
    }
no_refresh:
    W->jsinfo[0] = 0;
    js_stop();
    if (html && bl > 0 && !own_view && find_ci(body, bl, 0, "<script") >= 0) js_begin(body, bl);   // JavaScript (QuickJS)
    else if (html && bl > 0 && own_view) {                   // vista de Bega con un marco: se une con la página del marco
        int fi = find_ci(body, bl, 0, "data-bega-frame=\"");
        if (fi >= 0) { char fu[600]; int k = 0; fi += 17; while (fi < bl && body[fi] != '"' && k < 598) fu[k++] = body[fi++]; fu[k] = 0; js_frame_start(body, bl, fu); }
    }
    W->secure_page = W->https;
    int is_video = (pfx(ctype, "video/mp4") || pfx(ctype, "video/quicktime")) && !attach;
    int is_audio = (pfx(ctype, "audio/mpeg") || pfx(ctype, "audio/mp3")) && !attach;
    if (is_audio) {
        char cur[UMAX]; current_url(cur);
        static char ap[1400]; char *name = cur; for (char *q = cur; *q; q++) if (*q == '/') name = q + 1;
        ustrcpy(ap, "<html><head><title>", 1400); ustrcat(ap, name, 1400);
        ustrcat(ap, "</title></head><body style=\"margin:0;background:linear-gradient(160deg,#101826,#1d1030);height:100vh;font-family:sans-serif;color:#fff\">"
            "<div style=\"max-width:520px;margin:0 auto;padding-top:22vh;text-align:center\"><div style=\"width:120px;height:120px;margin:0 auto 22px;border-radius:28px;background:#7c5cff;font-size:34px;font-weight:bold;line-height:120px\">MP3</div>"
            "<div style=\"font-size:22px;font-weight:bold;margin-bottom:6px\">", 1400);
        ustrcat(ap, name, 1400);
        ustrcat(ap, "</div><div style=\"color:#a9b1c7;font-size:14px;margin-bottom:26px\">Audio MP3</div><audio controls data-bega-auto style=\"width:100%\" src=\"", 1400);
        ustrcat(ap, cur, 1400); ustrcat(ap, "\"></audio></div></body></html>", 1400);
        W->raw_body = ap; W->raw_bl = ustrlen(ap); W->raw_plain = 0; layout_page(ap, W->raw_bl, 0);
        for (int i = 0; i < R.nn; i++) if (R.n[i].type == N_ELEM && R.n[i].tag == T_AUDIO && rh_attr(i, "data-bega-auto")) { vid_click(i); break; }
    } else
    if (is_video) {
        char cur[UMAX]; current_url(cur);
        static char vp[900]; char *name = cur; for (char *q = cur; *q; q++) if (*q == '/') name = q + 1;
        ustrcpy(vp, "<html><head><title>", 900); ustrcat(vp, name, 900);
        ustrcat(vp, "</title></head><body style=\"margin:0;background:#000\"><video data-bega-auto style=\"display:block;width:100%;height:100vh;object-fit:contain\" src=\"", 900);
        ustrcat(vp, cur, 900); ustrcat(vp, "\"></video></body></html>", 900);
        W->raw_body = vp; W->raw_bl = ustrlen(vp); W->raw_plain = 0; layout_page(vp, W->raw_bl, 0);
        for (int i = 0; i < R.nn; i++) if (R.n[i].type == N_ELEM && R.n[i].tag == T_VIDEO && rh_attr(i, "data-bega-auto")) { vid_click(i); break; }
    } else
    if (pfx(ctype, "image/") && !attach) {                     // visor de imágenes
        char cur[UMAX]; current_url(cur);
        static char ip[1400]; char *name = cur; for (char *q = cur; *q; q++) if (*q == '/') name = q + 1;
        ustrcpy(ip, "<html><head><title>", 1400); html_esc(ip, 1400, name);
        ustrcat(ip, "</title></head><body style=\"margin:0;background:#0e0e10;min-height:100vh;display:flex;align-items:center;justify-content:center\">"
                    "<img style=\"max-width:100%;max-height:100vh;display:block\" src=\"", 1400);
        html_esc(ip, 1400, cur); ustrcat(ip, "\"></body></html>", 1400);
        W->raw_body = ip; W->raw_bl = ustrlen(ip); W->raw_plain = 0; layout_page(ip, W->raw_bl, 0);
    } else
    if (attach || (!html && !plain && ctype[0])) {             // descarga: a la carpeta Descargas
        char cur[UMAX]; current_url(cur);
        if (!dname[0]) { const char *nm = cur; for (const char *q = cur; *q && *q != '?' && *q != '#'; q++) if (*q == '/') nm = q + 1;
            int m = 0; while (nm[m] && nm[m] != '?' && nm[m] != '#' && m < 62) { dname[m] = nm[m]; m++; } dname[m] = 0; }
        if (!dname[0]) ustrcpy(dname, "descarga", 64);
        if (W->rawlen >= RAWMAX - 1) dl_start(cur, dname);          // no cabía entero: se vuelve a bajar aparte
        else dl_save(dname, body, bl);
        dl_page();
    } else { W->title[0] = 0; W->raw_body = body; W->raw_bl = bl; W->raw_plain = plain; layout_page(body, bl, plain); }   // (el título de la página anterior no se queda)
    if (!W->title[0]) ustrcpy(W->title, W->host, 120);
    { char cu[UMAX]; current_url(cu); if (code < 400) his_add(cu, W->title); }
    char s[120], b[24]; u64 ms = bega_time() / 1000000 - W->t0;
    if (code >= 400) { ustrcpy(s, "Error ", 120); ustrcat(s, itoa_u(b, (u64)code), 120); }
    else {
        int mins = (W->words + 100) / 220;
        s[0] = 0;
        if (mins >= 1) { ustrcat(s, itoa_u(b, (u64)mins), 120); ustrcat(s, " min de lectura · ", 120); }
        ustrcat(s, itoa_u(b, ms), 120); ustrcat(s, " ms", 120);
        ustrcpy(status_base, s, 80);
        if (W->jsinfo[0]) { ustrcat(s, " · ", 120); ustrcat(s, W->jsinfo, 120); }
    }
    set_status(s);
    wdamage();
}

// Enviar todo (el núcleo acepta como mucho 2 KB por llamada y lo que quepa en su búfer): sin esto, los POST
// largos por http:// se quedaban a medias y el servidor esperaba el resto para siempre
static int send_all(int sock, const char *p, int n) {
    unsigned long long t0 = bega_time();
    while (n > 0) {
        i64 r = bega_net_send(H_NET, sock, p, (u64)(n > 2048 ? 2048 : n));
        if (r < 0) return -1;
        if (r == 0) { if (bega_time() - t0 > 8000000000ull) return -1; bega_yield(); continue; }
        p += r; n -= (int)r;
    }
    return 0;
}
static int flush_out(void) {                         // enviar lo que TLS tenga pendiente
    while (W->tls->outlen) {
        i64 r = bega_net_send(H_NET, W->sock, W->tls->out, (u64)(W->tls->outlen > 2048 ? 2048 : W->tls->outlen));
        if (r <= 0) return r < 0 ? -1 : 0;
        int k = (int)r;
        for (int i = k; i < W->tls->outlen; i++) W->tls->out[i - k] = W->tls->out[i];
        W->tls->outlen -= k;
    }
    return 0;
}
// ---- Cookies: lo que la web pide recordar, por dominio ----
// Las que traen fecha de caducidad (Expires / Max-Age) se guardan en tu carpeta y
// sobreviven a los reinicios, como en Chrome; las de sesión se olvidan al apagar.
#define NCK 160
static struct ck { char dom[64], name[48], val[240]; u8 persist; } jar[NCK]; static int njar, jar_loaded;
static int dom_match(const char *host, const char *dom) {
    int hl = ustrlen(host), dl = ustrlen(dom);
    if (dl > hl) return 0;
    if (!ustrcmp_(host + hl - dl, dom)) return dl == hl || host[hl - dl - 1] == '.';
    return 0;
}
static int data_file(const char *name, int create) {          // ~/.datos-web/<name>
    int h = fs_home(), err; int d = fs_lookup(h, ".datos-web");
    if (d < 0) { if (!create) return -1; d = fs_create(h, ".datos-web", 1, &err); if (d < 0) return -1; }
    int f = fs_lookup(d, name);
    if (f < 0 && create) f = fs_create(d, name, 0, &err);
    return f;
}
static void jar_save(void) {
    static char b[NCK * 360]; int o = 0;
    for (int c = 0; c < njar; c++) if (jar[c].persist) {
        int a = ustrlen(jar[c].dom), n = ustrlen(jar[c].name), v = ustrlen(jar[c].val);
        if (o + a + n + v + 4 >= (int)sizeof b) break;
        mcpy(b + o, jar[c].dom, a); o += a; b[o++] = '\t'; mcpy(b + o, jar[c].name, n); o += n; b[o++] = '\t'; mcpy(b + o, jar[c].val, v); o += v; b[o++] = '\n';
    }
    int f = data_file("cookies", 1); if (f >= 0) { fs_write(f, b, o, 0); fs_mark_dirty(); }
}
static void jar_load(void) {
    if (jar_loaded) return; jar_loaded = 1;
    int f = data_file("cookies", 0); struct fnode *fn = f >= 0 ? fs_node(f) : 0;
    if (!fn || !fn->data) return;
    const char *d = fn->data; int len = fn->size, i = 0;
    while (i < len && njar < NCK) {
        struct ck *c = &jar[njar]; char *dst[3] = { c->dom, c->name, c->val }; int mx[3] = { 63, 47, 239 };
        for (int k = 0; k < 3; k++) { int m = 0; while (i < len && d[i] != '\t' && d[i] != '\n') { if (m < mx[k]) dst[k][m++] = d[i]; i++; } dst[k][m] = 0; if (i < len && d[i] == '\t') i++; }
        if (i < len && d[i] == '\n') i++;
        if (c->dom[0] && c->name[0]) { c->persist = 1; njar++; }
    }
}
static void set_cookie_for(const char *host, const char *v) {   // "nombre=valor; Domain=.x.com; Path=/; ..."
    jar_load();
    char name[48], val[240], dom[64]; int i = 0, k = 0, persist = 0, gone = 0;
    while (v[i] == ' ') i++;
    while (v[i] && v[i] != '=' && v[i] != ';' && k < 47) name[k++] = v[i++]; name[k] = 0;
    if (v[i] != '=' || !k) return;
    i++; k = 0; while (v[i] && v[i] != ';' && k < 239) val[k++] = v[i++]; val[k] = 0;
    ustrcpy(dom, host, 64);
    for (; v[i]; i++) if (v[i] == ';') { int j = i + 1; while (v[j] == ' ') j++;
        if (ieq(v + j, "domain=", 7)) { j += 7; if (v[j] == '.') j++; int m = 0; while (v[j] && v[j] != ';' && m < 63) dom[m++] = (char)lower(v[j++]); dom[m] = 0; }
        else if (ieq(v + j, "expires=", 8)) persist = 1;
        else if (ieq(v + j, "max-age=", 8)) { persist = 1; if (v[j + 8] == '0' || v[j + 8] == '-') gone = 1; } }
    if (!dom_match(host, dom)) return;                // una web no puede poner cookies a otra
    int slot = -1;
    for (int c = 0; c < njar; c++) if (!ustrcmp_(jar[c].dom, dom) && !ustrcmp_(jar[c].name, name)) slot = c;
    if (gone) { if (slot >= 0) { int was = jar[slot].persist; jar[slot] = jar[--njar]; if (was) jar_save(); } return; }
    if (slot < 0) { if (njar < NCK) slot = njar++; else slot = 0; }
    int was = slot < njar && jar[slot].persist;
    ustrcpy(jar[slot].dom, dom, 64); ustrcpy(jar[slot].name, name, 48); ustrcpy(jar[slot].val, val, 240); jar[slot].persist = (u8)persist;
    if (persist || was) jar_save();
}
static void set_cookie(const char *v) { set_cookie_for(W->host, v); }
static void cookies_for(const char *host, char *out, int max) {
    jar_load(); out[0] = 0;
    if (has_sub(host, "youtube.com")) ustrcat(out, "SOCS=CAI", max);       // rechazar cookies opcionales (sin muro de consentimiento)
    for (int c = 0; c < njar; c++) if (dom_match(host, jar[c].dom) && ustrlen(out) + ustrlen(jar[c].name) + ustrlen(jar[c].val) + 4 < max) {
        if (out[0]) ustrcat(out, "; ", max); ustrcat(out, jar[c].name, max); ustrcat(out, "=", max); ustrcat(out, jar[c].val, max);
    }
}
// Para el JavaScript de la página (document.cookie) y para fetch.c
void web_cookie_get(char *out, int max) { if (W) cookies_for(W->host, out, max); else out[0] = 0; }
void web_cookie_set(const char *v) { if (W && W->host[0]) set_cookie_for(W->host, v); }
// localStorage: un archivo por web en ~/.datos-web (se guarda solo)
int web_ls_load(const char *origin, char *out, int max) {
    char nm[90] = "ls-"; int k = 3; for (const char *p = origin; *p && k < 88; p++) nm[k++] = (*p == '/' || *p == ':') ? '_' : *p; nm[k] = 0;
    int f = data_file(nm, 0); struct fnode *fn = f >= 0 ? fs_node(f) : 0;
    if (!fn || !fn->data || fn->size <= 0 || fn->size >= max) { out[0] = 0; return 0; }
    mcpy(out, fn->data, fn->size); out[fn->size] = 0; return fn->size;
}
void web_ls_save(const char *origin, const char *json, int len) {
    char nm[90] = "ls-"; int k = 3; for (const char *p = origin; *p && k < 88; p++) nm[k++] = (*p == '/' || *p == ':') ? '_' : *p; nm[k] = 0;
    if (len > 512 * 1024) return;                                   // como mucho 512 KB por web
    int f = data_file(nm, 1); if (f >= 0) { fs_write(f, json, len, 0); fs_mark_dirty(); }
}
static int yt_embed(const char *host, const char *path) {
    return (!ustrcmp_(host, "www.youtube.com") || !ustrcmp_(host, "youtube.com") || !ustrcmp_(host, "www.youtube-nocookie.com")) && pfx(path, "/embed/");
}
static void build_req(void) {
    char *q = W->req; int M = sizeof W->req;
    ustrcpy(q, W->postlen ? "POST " : "GET ", M); ustrcat(q, W->path, M); ustrcat(q, " HTTP/1.1\r\nHost: ", M); ustrcat(q, W->host, M);
    int embed = yt_embed(W->host, W->path);
    ustrcat(q, "\r\nUser-Agent: ", M); ustrcat(q, embed ? fetch_ua(W->host, W->path) : "Mozilla/5.0 (Bega OS) BegaWeb/1.2", M);
    ustrcat(q, "\r\nAccept: text/html,text/plain;q=0.9,*/*;q=0.5\r\n"
               "Accept-Language: es-ES,es;q=0.9,en;q=0.7\r\nAccept-Encoding: gzip\r\nConnection: close\r\n", M);
    // YouTube pide que quien muestra su reproductor se identifique con la cabecera Referer; las apps
    // de escritorio usan https://<id de la app>. El de Bega Web es io.github.arnaubaeza3.bega.
    if (embed) ustrcat(q, "Referer: " BEGA_APP_REFERER "\r\n", M);
    { char ck[1600]; cookies_for(W->host, ck, sizeof ck); if (ck[0] && ustrlen(q) + ustrlen(ck) + 16 < M) { ustrcat(q, "Cookie: ", M); ustrcat(q, ck, M); ustrcat(q, "\r\n", M); } }
    if (W->postlen) {
        char n[12]; ustrcat(q, "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: ", M); ustrcat(q, itoa_u(n, (u64)W->postlen), M);
        ustrcat(q, "\r\n\r\n", M); ustrcat(q, W->post, M);
    } else ustrcat(q, "\r\n", M);
    W->reqlen = ustrlen(q);
}
static int fail_load(const char *title, const char *msg) { stop_load(); show_error(title, msg, 0, 0); set_status("Error"); wdamage(); return 0; }
// Raíces que el usuario añade a mano: certificados (.der, .crt o .pem) en ~/.raices
static int b64v(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; }
void load_user_roots(void) {
    static u8 der[8][2048]; static struct root_ca r[8]; static char nm[8][48]; int n = 0;
    int d = fs_lookup(fs_home(), ".raices"); if (d < 0) { x509_user_roots(r, 0); return; }
    int k[16]; int nk = fs_children(d, k, 16);
    for (int i = 0; i < nk && n < 8; i++) {
        struct fnode *f = fs_node(k[i]); if (!f || f->dir || !f->data) continue;
        int len = 0;
        if (f->size > 10 && f->data[0] == '-') {                  // PEM: base64 entre las líneas -----
            int i0 = 0; while (i0 < f->size && f->data[i0] != '\n') i0++;
            int acc = 0, bits = 0;
            for (int j = i0; j < f->size && f->data[j] != '-' && len < 2048; j++) { int v = b64v((u8)f->data[j]); if (v < 0) continue; acc = acc << 6 | v; bits += 6; if (bits >= 8) { bits -= 8; der[n][len++] = (u8)(acc >> bits); } }
        } else { len = f->size < 2048 ? f->size : 0; for (int j = 0; j < len; j++) der[n][j] = (u8)f->data[j]; }
        static struct x509 c; if (!len || !x509_parse(der[n], len, &c) || !c.spki) continue;
        x509_who(&c, nm[n], 48);
        r[n].name = nm[n]; r[n].subj = c.subject; r[n].sl = c.subjectlen; r[n].spki = c.spki; r[n].kl = c.spkilen; n++;
    }
    x509_user_roots(r, n);
}
// Webs sin verificar que el usuario decidió abrir igualmente (hasta apagar)
static char exc_hosts[8][80]; static int nexc;
static int host_excepted(const char *h) { for (int i = 0; i < nexc; i++) if (!ustrcmp_(exc_hosts[i], h)) return 1; return 0; }
static void host_except(const char *h) { if (host_excepted(h)) return; ustrcpy(exc_hosts[nexc % 8], h, 80); nexc++; if (nexc > 8) nexc = 8; }
int  web_exceptions(const char **out) { for (int i = 0; i < nexc; i++) out[i] = exc_hosts[i]; return nexc; }   // para Ajustes
void web_forget_exceptions(void) { nexc = 0; }
// Identidad de la web: el certificado tiene que ser para este nombre y estar en sus fechas.
static struct certinfo page_cert;                      // el de la página mostrada (para el candado)
static int cert_panel;                                 // 1: panel del certificado abierto
static int con_panel, st_x0 = -1, st_x1 = -1;           // consola de la página (al pulsar «JS ... · N errores»)
static int cert_check(void) {
    struct certinfo *c = &W->tls->cert;
    int ok = x509_host_ok(c, W->host);
    if (ok == 0) {
        char m[300] = "Has pedido "; ustrcat(m, W->host, 300); ustrcat(m, ", pero el servidor presenta un certificado para ", 300);
        ustrcat(m, c->nnames ? c->san : c->cn, 300);
        ustrcat(m, ". Podría ser alguien haciéndose pasar por la web, así que Bega no la abre.", 300);
        return fail_load("Este certificado no es de esta web", m);
    }
    if (c->chain_ok < 0) {                                    // la cadena que mandó el servidor no se sostiene
        char m[300]; ustrcpy(m, c->chain_err, 300); ustrcat(m, ". Un certificado bueno viene firmado por una autoridad; este no lo está bien, así que Bega no abre la web.", 300);
        return fail_load("La cadena de certificados no cuadra", m);
    }
    if (!c->trusted && !host_excepted(W->host)) {                // ninguna autoridad de confianza la respalda
        static char link[320]; ustrcpy(link, "bega:confiar:", 320); ustrcat(link, W->url, 320);
        char m[400] = "Bega no puede comprobar que esta conexión con "; ustrcat(m, W->host, 400);
        { char z[8]; ustrcat(m, " sea de fiar: su certificado no lo respalda ninguna de las ", 400); ustrcat(m, itoa_u(z, (u64)NROOTS), 400); }
        ustrcat(m, " autoridades raíz que conoce. Puede ser una web de pruebas, una red que intercepta el tráfico o alguien haciéndose pasar por ella. No escribas contraseñas ni datos de pago.", 400);
        stop_load(); show_error("No se puede verificar esta web", m, link, "Continuar de todos modos (no recomendado)"); set_status("Sin verificar"); wdamage(); return 0;
    }
    extern u64 ui_wall_secs(void); u64 now = ui_wall_secs();
    if (ok > 0 && now > 1700000000ull) {                       // solo si conocemos la hora de verdad
        if (c->not_after && (i64)now > c->not_after) return fail_load("Certificado caducado", "El certificado de esta web ya no es válido (ha caducado). Puede ser un descuido del sitio o un engaño: Bega no la abre.");
        if (c->not_before && (i64)now + 86400 < c->not_before) return fail_load("Certificado aún no válido", "El certificado de esta web todavía no ha empezado a valer. Revisa la fecha y la hora de tu equipo.");
    }
    page_cert = *c;
    return 1;
}

// Imagen descargada -> píxeles al tamaño en que se va a mostrar (en la zona de imágenes)
// Tamaño al que se dibuja la imagen en la página (0 si aún no se sabe)
static void img_disp(int id, int *dw, int *dh) {
    *dw = *dh = 0;
    if (!RM) return;
    for (int k = 0; k < R.nd; k++) { struct ditem *d = &R.d[k];
        if (d->kind == DI_IMG && d->b == id) { if ((int)d->w > *dw) *dw = (int)(d->w + 0.99f); if ((int)d->h > *dh) *dh = (int)(d->h + 0.99f); } }
}
// Reduce con media de cada bloque (se ve bien aunque se reduzca mucho)
static u32 *img_shrink(const u32 *px, int w, int h, int tw, int th) {
    u32 *q = malloc((unsigned long)tw * th * 4); if (!q) return 0;
    if (tw == w && th == h) { for (long i = 0; i < (long)w * h; i++) q[i] = px[i]; return q; }
    for (int y = 0; y < th; y++) {
        int y0 = (int)((long)y * h / th), y1 = (int)((long)(y + 1) * h / th); if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < tw; x++) {
            int x0 = (int)((long)x * w / tw), x1 = (int)((long)(x + 1) * w / tw); if (x1 <= x0) x1 = x0 + 1;
            u32 a = 0, r = 0, g = 0, b = 0, n = 0;
            int sx = (x1 - x0 + 3) / 4, sy = (y1 - y0 + 3) / 4;      // como mucho 4x4 muestras por píxel
            for (int yy = y0; yy < y1; yy += sy) for (int xx = x0; xx < x1; xx += sx) { u32 p = px[(long)yy * w + xx]; a += p >> 24; r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; n++; }
            q[(long)y * tw + x] = (a / n) << 24 | (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
    return q;
}
// Guarda los píxeles al tamaño en que se ven (no al original): una portada con 80 fotos grandes
// ocuparía cientos de MB. w/h siguen siendo el tamaño original (es el que usa la maquetación).
static void img_store(int id, const u32 *px, int w, int h) {
    struct pimg *m = &imgs[id];
    int dw, dh; img_disp(id, &dw, &dh);
    float sc = 1;
    if (dw > 0 && dh > 0) { float a = (float)dw / w, b = (float)dh / h; sc = a > b ? a : b; if (sc < 0.02f) sc = 0.02f; }
    else if (w > 1600) sc = 1600.0f / w;
    if (h * sc > 2400) sc = 2400.0f / h;
    if (sc > 1) sc = 1;
    int tw = (int)(w * sc + 0.5f), th = (int)(h * sc + 0.5f); if (tw < 1) tw = 1; if (th < 1) th = 1;
    u32 *q = img_shrink(px, w, h, tw, th);
    if (!q) { m->state = 3; return; }
    m->px = q; m->pw = tw; m->ph = th; m->w = w; m->h = h; m->state = 2; img_bytes += (long)tw * th * 4;
    relayout_pending = 1;
}
static int has_sub_n(const char *h, int n, const char *x) { int l = 0; while (x[l]) l++; for (int i = 0; i + l <= n; i++) { int k = 0; while (k < l && h[i + k] == x[k]) k++; if (k == l) return 1; } return 0; }
// SVG (logos e iconos): se dibuja con el mismo pintor que los <svg> de la página, al tamaño en que se va a ver
int rp_svg_size(const char *t, int n, float *w, float *h); int rp_svg_raster(const char *t, int n, int w, int h, u32 *px);
static int img_svg(int id, const char *t, int n) {
    int k = 0; while (k < n && k < 512 && (t[k] == ' ' || t[k] == '\n' || t[k] == '\r' || t[k] == '\t' || (u8)t[k] == 0xEF || (u8)t[k] == 0xBB || (u8)t[k] == 0xBF)) k++;
    if (k >= n || t[k] != '<' || !has_sub_n(t, n < 4096 ? n : 4096, "<svg")) return 0;
    float w, h; int sr = rp_svg_size(t, n, &w, &h); if (!sr || w <= 0 || h <= 0) return 0;
    struct pimg *m = &imgs[id]; m->ratio_only = sr == 2;
    int dw, dh; img_disp(id, &dw, &dh);
    float sc = 2;                                              // sin tamaño conocido: al doble para que no se vea borroso
    if (dw > 0 && dh > 0) { float a = dw / w, b = dh / h; sc = a > b ? a : b; }
    int pw = (int)(w * sc + 0.5f), ph = (int)(h * sc + 0.5f);
    while ((pw > 2000 || ph > 2000) && sc > 0.05f) { sc *= 0.7f; pw = (int)(w * sc + 0.5f); ph = (int)(h * sc + 0.5f); }
    if (pw < 1) pw = 1; if (ph < 1) ph = 1;
    u32 *px = malloc((unsigned long)pw * ph * 4); if (!px) return 0;
    if (!rp_svg_raster(t, n, pw, ph, px)) { free(px); return 0; }
    m->px = px; m->pw = pw; m->ph = ph; m->w = (int)(w + 0.5f); m->h = (int)(h + 0.5f); m->state = 2; img_bytes += (long)pw * ph * 4;
    relayout_pending = 1;
    return 1;
}
static void img_ready(int id, struct fetch *f) {
    struct pimg *m = &imgs[id];
    int w = 0, h = 0, alpha = 0; unsigned *px = 0;
    if (img_bytes > (300l << 20)) { m->state = 3; return; }
    if (bimg_decode(f->body, f->blen, &w, &h, &alpha, &px) || !px || w <= 0 || h <= 0) {
        // formato que stb no lee: el decodificador propio de Bega
        u64 mark = img_arena_mark(); struct image im;
        if (px) bimg_free(px);
        if (img_decode(f->body, f->blen, &im) || !im.px || im.w <= 0) { img_arena_back(mark); if (!img_svg(id, (const char *)f->body, f->blen)) m->state = 3; return; }
        img_store(id, im.px, im.w, im.h);
        img_arena_back(mark);
        return;
    }
    img_store(id, px, w, h);
    bimg_free(px);
}
int web_img_slot(const char *url, int aw, int ah) { return img_slot(url, aw, ah); }
// <canvas>.drawImage: los píxeles de una imagen por su dirección (si aún no está, se pide)
const u32 *bjs_img_px(const char *url, int *w, int *h) {
    if (!url || !url[0]) return 0;
    int id = -1;
    if (url[0] == 'd' && url[1] == 'a' && url[2] == 't' && url[3] == 'a' && url[4] == ':') id = img_slot_data(url, ustrlen(url), 0, 0);
    else { for (int i = 0; i < nimgs; i++) if (!ustrcmp_(imgs[i].url, url)) { id = i; break; } if (id < 0 && ustrlen(url) < 290) id = img_slot(url, 0, 0); }
    if (id < 0 || imgs[id].state != 2 || !imgs[id].px) return 0;
    *w = imgs[id].pw; *h = imgs[id].ph; return imgs[id].px;
}
int web_img_ratio_only(int id) { return id >= 0 && id < nimgs && imgs[id].ratio_only; }
int web_img_size(int id, int *w, int *h) { if (id < 0 || id >= nimgs || imgs[id].state != 2) return 0; *w = imgs[id].w; *h = imgs[id].h; return 1; }
const u32 *web_img_scaled(int id, int w, int h) {         // píxeles al tamaño pedido (se guarda el último)
    if (id < 0 || id >= nimgs || imgs[id].state != 2 || w <= 0 || h <= 0) return 0;
    struct pimg *m = &imgs[id];
    if (w == m->pw && h == m->ph) return m->px;
    if (m->spx && m->sw == w && m->sh == h) return m->spx;
    if ((long)w * h > 3000l * 3000) return 0;
    if (m->spx) { free(m->spx); img_bytes -= (long)m->sw * m->sh * 4; }
    u32 *o = malloc((unsigned long)w * h * 4); m->spx = o; m->sw = w; m->sh = h;
    if (!o) return 0;
    img_bytes += (long)w * h * 4;
    if (w >= m->pw && h >= m->ph) {                         // ampliar: bilineal (como Chrome), sin escalones
        int pw = m->pw, ph = m->ph;
        for (int y = 0; y < h; y++) {
            int fy = (int)(((long)(2 * y + 1) * ph * 128) / h) - 128; if (fy < 0) fy = 0;   // en 1/256 de píxel
            int y0 = fy >> 8, y1 = y0 + 1 < ph ? y0 + 1 : y0; u32 wy = (u32)(fy & 255);
            const u32 *r0 = m->px + (long)y0 * pw, *r1 = m->px + (long)y1 * pw; u32 *d = o + (long)y * w;
            for (int x = 0; x < w; x++) {
                int fx = (int)(((long)(2 * x + 1) * pw * 128) / w) - 128; if (fx < 0) fx = 0;
                int x0 = fx >> 8, x1 = x0 + 1 < pw ? x0 + 1 : x0; u32 wx = (u32)(fx & 255);
                u32 p[4] = { r0[x0], r0[x1], r1[x0], r1[x1] }, wt[4] = { (256 - wx) * (256 - wy), wx * (256 - wy), (256 - wx) * wy, wx * wy };
                u32 A = 0, R = 0, G = 0, Bc = 0;
                for (int k = 0; k < 4; k++) { u32 al = (p[k] >> 24) * wt[k] >> 8; A += al; R += (p[k] >> 16 & 255) * al; G += (p[k] >> 8 & 255) * al; Bc += (p[k] & 255) * al; }
                d[x] = A ? (A >> 8) << 24 | (R / A) << 16 | (G / A) << 8 | (Bc / A) : 0;
            }
        }
        return o;
    }
    for (int y = 0; y < h; y++) {
        int sy0 = (int)((long)y * m->ph / h), sy1 = (int)((long)(y + 1) * m->ph / h); if (sy1 <= sy0) sy1 = sy0 + 1;
        for (int x = 0; x < w; x++) {
            int sx0 = (int)((long)x * m->pw / w), sx1 = (int)((long)(x + 1) * m->pw / w); if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 - sx0 == 1 && sy1 - sy0 == 1) { o[(long)y * w + x] = m->px[(long)sy0 * m->pw + sx0]; continue; }
            u32 a = 0, r = 0, g = 0, b = 0, n = 0;
            int sty = (sy1 - sy0) > 4 ? (sy1 - sy0) / 4 : 1, stx = (sx1 - sx0) > 4 ? (sx1 - sx0) / 4 : 1;
            for (int yy = sy0; yy < sy1; yy += sty) for (int xx = sx0; xx < sx1; xx += stx) {
                u32 p = m->px[(long)yy * m->pw + xx], al = p >> 24;
                a += al; r += (p >> 16 & 255) * al; g += (p >> 8 & 255) * al; b += (p & 255) * al; n++;
            }
            o[(long)y * w + x] = a ? (a / n) << 24 | (r / a) << 16 | (g / a) << 8 | (b / a) : 0;
        }
    }
    return o;
}
// Qué imagen pedir ahora: las que están en pantalla, luego las más cercanas hacia abajo y al final
// las de arriba o las que no se dibujan (ocultas). Así la parte visible sale antes en páginas con muchas.
static int img_pick(void) {
    static int pr[NIMG]; int any = 0;
    for (int i = 0; i < nimgs; i++) { pr[i] = imgs[i].state == 0 ? 0x7FFFFFFF : -1; if (!imgs[i].state) any = 1; }
    if (!any) return -1;
    if (RM) {
        float top = (float)W->scroll, bot = top + (float)(W->vh > 0 ? W->vh : 800);
        for (int k = 0; k < R.nd; k++) {
            struct ditem *d = &R.d[k];
            if (d->kind != DI_IMG || d->b < 0 || d->b >= nimgs || pr[d->b] < 0) continue;
            float y0 = d->fixed ? top + d->y : d->y, y1 = y0 + d->h; int dist;
            if (d->w < 1 || d->h < 1) continue;
            if (y1 < top) dist = 400000 + (int)(top - y1);
            else if (y0 > bot) dist = (int)(y0 - bot) + 1;
            else dist = 0;
            if (dist < pr[d->b]) pr[d->b] = dist;
        }
    }
    int best = -1;
    for (int i = 0; i < nimgs; i++) if (pr[i] >= 0 && (best < 0 || pr[i] < pr[best])) best = i;
    return best;
}
static int imgs_poll(void) {
    int busy = 0;
    for (int k = 0; k < NFZ; k++) {
        if (fz_sheet[k] >= 0) {                                    // hoja de estilos externa
            if (fetch_poll(&fz[k])) { busy = 1; continue; }
            struct sheet *sh = &sheets[fz_sheet[k]]; fz_sheet[k] = -1;
            sh->state = !fetch_ok(&fz[k]) && ++sh->tries < 3 ? 0 : 3;     // falló: se vuelve a pedir (hasta 3 veces)
            if (fetch_ok(&fz[k]) && fz[k].blen > 0) {
                sh->txt = img_arena_alloc((u64)fz[k].blen + 1);
                if (sh->txt) { for (int i = 0; i < fz[k].blen; i++) sh->txt[i] = (char)fz[k].body[i]; sh->len = fz[k].blen; sh->state = 2; relayout_pending = 1; restyle_pending = 1; }
            }
            fetch_reset(&fz[k]);
        }
        if (fz_img[k] < 0) {
            int started = 0;
            for (int i = 0; i < nsheets; i++) if (sheets[i].state == 0) {
                sheets[i].state = 1;
                if (fetch_start(&fz[k], sheets[i].url) == 0) { fz_sheet[k] = i; busy = 1; started = 1; } else sheets[i].state = 3;
                break;
            }
            if (started) continue;
        }
        if (fz_img[k] >= 0) {
            if (fetch_poll(&fz[k])) { busy = 1; continue; }
            int id = fz_img[k]; fz_img[k] = -1;
            if (id < nimgs) { if (fetch_ok(&fz[k])) img_ready(id, &fz[k]); else imgs[id].state = ++imgs[id].tries < 2 ? 0 : 3; }
            fetch_reset(&fz[k]);
        }
        if (fz_sheet[k] >= 0 || fz_img[k] >= 0) continue;
        int i = img_pick();                                         // la siguiente: primero las que se ven
        if (i >= 0) {
            imgs[i].state = 1;
            if (fetch_start(&fz[k], imgs[i].durl ? imgs[i].durl : imgs[i].url) == 0) { fz_img[k] = i; busy = 1; }
            else imgs[i].state = 3;
        }
    }
    u64 now = bega_time() / 1000000;
    if (RM && rm_hold_poll(busy)) return 1;
    if (relayout_pending && W->raw_body && (now - last_relayout > 350 || !busy)) {    // recolocar con las imágenes nuevas
        if (RM) rm_relayout(restyle_pending ? 1 : 0); else relayout_keep(W->raw_body, W->raw_bl);
        js_send_boxes();
        last_relayout = now; return 1;
    }
    if (0) {
        int sc = W->scroll, so = W->show_out, ss = W->show_sum; char t[120]; ustrcpy(t, W->title, 120);
        layout_page(W->raw_body, W->raw_bl, W->raw_plain);
        if (!W->title[0]) ustrcpy(W->title, t, 120);
        W->scroll = sc; W->show_out = so; W->show_sum = ss;
        int maxs = W->page_h - W->vh; if (W->scroll > maxs) W->scroll = maxs > 0 ? maxs : 0;
        relayout_pending = 0; last_relayout = now; wdamage();
    }
    return busy || relayout_pending;
}


// ---------------- Resumen automático (Mei) ----------------
// Resumen extractivo: puntúa cada frase por cuántas palabras importantes de la página
// contiene (frecuencia, sin palabras vacías) y se queda con las 4 mejores, en su orden.
static const char *STOPW[] = { "para","como","pero","este","esta","estos","estas","that","this","with","from","have","they","sobre",
    "entre","cuando","donde","desde","hasta","también","porque","según","otros","otras","todo","todos","puede","pueden","sido","será",
    "están","tiene","tienen","their","there","which","were","been","more","also","than","into","what","about","your","will","would",
    "ser","una","unos","unas","del","los","las","que","por","con","sus","más","fue","son","the","and","for","está","hace","cada","muy", 0 };
static int sw_norm(const char *w, int n, char *o) {         // minúsculas, sin signos al principio/final
    int a = 0, b = n;
    while (a < b && !((w[a] >= 'a' && w[a] <= 'z') || (w[a] >= 'A' && w[a] <= 'Z') || (u8)w[a] >= 0x80 || (w[a] >= '0' && w[a] <= '9'))) a++;
    while (b > a && !((w[b-1] >= 'a' && w[b-1] <= 'z') || (w[b-1] >= 'A' && w[b-1] <= 'Z') || (u8)w[b-1] >= 0x80 || (w[b-1] >= '0' && w[b-1] <= '9'))) b--;
    int k = 0; for (int i = a; i < b && k < 31; i++) o[k++] = (char)lower(w[i]); o[k] = 0;
    return k;
}
static int sw_stop(const char *w) { for (int i = 0; STOPW[i]; i++) if (!ustrcmp_(w, STOPW[i])) return 1; return 0; }
static u32 sw_hash(const char *w) { u32 h = 2166136261u; while (*w) h = (h ^ (u8)*w++) * 16777619u; return h; }
#define SWH 2048
static u32 swk[SWH]; static u16 swc[SWH];
static int sw_slot(u32 h) { int i = (int)(h & (SWH - 1)); for (int n = 0; n < SWH; n++, i = (i + 1) & (SWH - 1)) if (!swk[i] || swk[i] == h) return i; return -1; }
static int sw_ok(const struct item *t) { return t->kind == IT_TEXT && (t->style == ST_NORMAL || t->style == ST_BOLD || t->style == ST_LINK); }
static void build_summary(void) {
    W->nsum = 0;
    for (int i = 0; i < SWH; i++) { swk[i] = 0; swc[i] = 0; }
    char w[32];
    for (int i = 0; i < W->nit; i++) {
        struct item *t = &W->it[i]; if (!sw_ok(t)) continue;
        if (sw_norm(W->pool + t->off, t->len, w) < 4 || sw_stop(w)) continue;
        u32 h = sw_hash(w); if (!h) h = 1; int k = sw_slot(h); if (k < 0) continue;
        swk[k] = h; if (swc[k] < 60000) swc[k]++;
    }
    struct { int a, b, sc, y; } best[4]; int nb = 0;
    int a = -1, nw = 0, sc = 0, prev_y = 0, idx = 0, bad = 0;
    for (int i = 0; i <= W->nit; i++) {
        struct item *t = i < W->nit ? &W->it[i] : 0;
        int ok = t && sw_ok(t);
        int brk = !ok || (a >= 0 && (t->y - prev_y > 40 || t->y < prev_y));
        if (brk && a >= 0) {                            // cierra la frase anterior sin punto
            nw = 0; a = -1; sc = 0; bad = 0;
        }
        if (!ok) continue;
        if (a < 0) { a = i; nw = 0; sc = 0; }
        prev_y = t->y; nw++;
        if (sw_norm(W->pool + t->off, t->len, w) >= 4 && !sw_stop(w)) {
            int k = sw_slot(sw_hash(w) ? sw_hash(w) : 1); if (k >= 0 && swc[k] > 1) sc += swc[k] > 12 ? 12 : swc[k];
        }
        if (t->len >= 7 && ieq(W->pool + t->off, "[imagen", 7)) bad = 1;
        char last = t->len ? W->pool[t->off + t->len - 1] : 0;
        if (last == '.' || last == '!' || last == '?') {
            char f = W->pool[W->it[a].off];
            int cap = (f >= 'A' && f <= 'Z') || (f >= '0' && f <= '9') || (u8)f >= 0xC2 || f == '"';
            if (nw >= 10 && nw <= 60 && cap && !bad) {
                int s2 = sc * 100 / (nw + 10); if (idx < 5) s2 = s2 * 3 / 2; idx++;
                int pos = nb < 4 ? nb++ : -1;
                if (pos < 0) { int m = 0; for (int j = 1; j < 4; j++) if (best[j].sc < best[m].sc) m = j; if (best[m].sc < s2) pos = m; }
                if (pos >= 0) { best[pos].a = a; best[pos].b = i; best[pos].sc = s2; best[pos].y = W->it[a].y; }
            }
            a = -1; bad = 0;
        }
    }
    for (int i = 0; i < nb; i++) for (int j = i + 1; j < nb; j++) if (best[j].y < best[i].y) { __typeof__(best[0]) x = best[i]; best[i] = best[j]; best[j] = x; }
    for (int i = 0; i < nb; i++) {
        char *o = W->sum[i].t; int n = 0;
        int cite = 0;
        for (int k = best[i].a; k <= best[i].b; k++) {
            struct item *t = &W->it[k]; if (t->kind != IT_TEXT) continue;
            const char *p = W->pool + t->off; char c0 = p[0];
            if (c0 == '[' ) { cite = !(t->len > 1 && p[t->len - 1] == ']'); continue; }   // referencias [6], [nota 1]
            if (cite) { if (p[t->len - 1] == ']') cite = 0; continue; }
            if (n + t->len + 2 >= 356) { o[n++] = '.'; o[n++] = '.'; o[n++] = '.'; break; }
            int glue = c0 == ',' || c0 == '.' || c0 == ';' || c0 == ':' || c0 == ')' || c0 == '!' || c0 == '?';
            if (n && !glue && o[n - 1] != '(') o[n++] = ' ';
            for (int c = 0; c < t->len; c++) o[n++] = p[c];
        }
        o[n] = 0; W->sum[i].y = best[i].y;
    }
    W->nsum = nb;
}
// texto con saltos de línea dentro de un ancho; devuelve la altura usada (o solo la mide si s == 0)
static int wrap_text(Surf *s, int x, int y, int w, const char *t, u32 col) {
    char line[200]; int ln = 0, h = 0; const char *p = t; line[0] = 0;
    while (*p) {
        while (*p == ' ') p++;
        const char *q = p; while (*q && *q != ' ') q++;
        int wl = (int)(q - p); if (!wl) break;
        char tryl[200]; ustrcpy(tryl, line, 200); tryl[ln < 200 ? ln : 199] = 0;
        int tl = ln; if (tl && tl < 198) tryl[tl++] = ' ';
        for (int i = 0; i < wl && tl < 198; i++) tryl[tl++] = p[i]; tryl[tl] = 0;
        if (ln && text_w(&F16, tryl) > w) { if (s) text(s, &F16, x, y + h, line, col); h += 22; ln = 0; line[0] = 0; continue; }
        ustrcpy(line, tryl, 200); ln = tl; p = q;
    }
    if (ln) { if (s) text(s, &F16, x, y + h, line, col); h += 22; }
    return h;
}
static int scroll_anim(void);
static void smooth_by(int px);

// ---------------- Descargas ----------------
// Lo que Bega Web no muestra (zip, pdf, programas...) va a la carpeta Descargas.
#define DLMAX (64 << 20)
static struct { struct fetch f; char name[64], saved[64]; int state, kb, node; u64 t_end; } DL;      // state: 0 nada, 1 bajando, 2 hecha, 3 error
static void dl_save(const char *name, const char *data, int len) {
    int h = fs_home(), err; int d = fs_lookup(h, "Descargas"); if (d < 0) d = fs_create(h, "Descargas", 1, &err);
    char nm[64]; ustrcpy(nm, name, 64);
    for (int k = 1; d >= 0 && fs_lookup(d, nm) >= 0 && k < 100; k++) {   // "foto.png" -> "foto (2).png"
        char base[64], ext[24] = ""; ustrcpy(base, name, 64);
        int dot = -1; for (int i = 0; base[i]; i++) if (base[i] == '.') dot = i;
        if (dot > 0) { ustrcpy(ext, base + dot, 24); base[dot] = 0; }
        char nb[16]; base[40] = 0; ustrcpy(nm, base, 64); ustrcat(nm, " (", 64); ustrcat(nm, itoa_u(nb, (u64)(k + 1)), 64); ustrcat(nm, ")", 64); ustrcat(nm, ext, 64);
    }
    int f = d >= 0 ? fs_create(d, nm, 0, &err) : -1;
    if (f < 0 || fs_write(f, data, len, 0) < 0) { DL.state = 3; ustrcpy(DL.saved, name, 64); }
    else { DL.state = 2; ustrcpy(DL.saved, nm, 64); DL.kb = len / 1024; DL.node = f; fs_mark_dirty(); char m[96]; ustrcpy(m, nm, 96); ustrcat(m, " · en Descargas", 96); notify("Descarga completada", m);
        extern int viewer_auto(int); if (viewer_auto(f)) open_req = f; }   // PDF, Word, PowerPoint...: se abre solo, como en Chrome
    DL.t_end = bega_time() / 1000000; wdamage();
    if (W && !ustrcmp_(W->title, "Descarga") && DL.f.state) dl_page();      // la página de la descarga se actualiza
}
static void dl_start(const char *url, const char *name) {
    fetch_reset(&DL.f);
    if (!DL.f.buf) { DL.f.buf = ui_alloc((u64)DLMAX + 16); DL.f.cap = DLMAX; }
    ustrcpy(DL.name, name, 64); DL.kb = 0;
    if (!DL.f.buf || fetch_start(&DL.f, url)) { DL.state = 3; DL.t_end = bega_time() / 1000000; return; }
    DL.state = 1;
}
static int dl_poll(void) {
    if (DL.state != 1) { if (DL.state >= 2 && bega_time() / 1000000 - DL.t_end > 9000) { DL.state = 0; wdamage(); } return 0; }
    if (fetch_poll(&DL.f)) { int kb = DL.f.len / 1024; if (kb / 256 != DL.kb / 256) wdamage(); DL.kb = kb; return 1; }
    if (fetch_ok(&DL.f) && DL.f.blen > 0) dl_save(DL.name, (const char *)DL.f.body, DL.f.blen);
    else { DL.state = 3; ustrcpy(DL.saved, DL.name, 64); DL.t_end = bega_time() / 1000000; }
    wdamage(); return 1;
}
static void dl_page(void) {
    static char b[1200];
    ustrcpy(b, "<html><head><title>Descarga</title><style>body{background:#f6f7f9;font-family:sans-serif;color:#202124}.c{max-width:520px;margin:18vh auto;background:#fff;border:1px solid #e3e5e8;border-radius:16px;padding:28px;text-align:center}"
               "h1{font-size:22px;margin:0 0 8px}p{color:#5f6368}</style></head><body><div class=\"c\"><h1>", 1200);
    ustrcat(b, DL.state == 1 ? "Descargando..." : DL.state == 2 ? "Descargado" : "No se pudo descargar", 1200);
    ustrcat(b, "</h1><p>", 1200); html_esc(b, 1200, DL.state == 1 ? DL.name : DL.saved);
    ustrcat(b, "</p><p>Se guarda en tu carpeta <b>Descargas</b> (ábrela con la app Archivos).</p>", 1200);
    if (DL.state == 2) { char z[16]; ustrcat(b, "<p><a style=\"display:inline-block;background:#1a73e8;color:#fff;text-decoration:none;padding:10px 22px;border-radius:20px\" href=\"bega-open:", 1200); ustrcat(b, itoa_u(z, (u64)DL.node), 1200); ustrcat(b, "\">Abrir</a></p>", 1200); }
    ustrcat(b, "</div></body></html>", 1200);
    W->raw_body = b; W->raw_bl = ustrlen(b); W->raw_plain = 0; layout_page(b, W->raw_bl, 0);
}
static void dl_draw(Surf *s, int x, int y, int ww, int hh) {       // aviso abajo, como en Chrome
    if (!DL.state) return;
    char t[140], nb[16];
    if (DL.state == 1) { ustrcpy(t, "Descargando ", 140); ustrcat(t, DL.name, 140); ustrcat(t, "  ·  ", 140); ustrcat(t, itoa_u(nb, (u64)DL.kb), 140); ustrcat(t, " KB", 140); }
    else if (DL.state == 2) { ustrcpy(t, DL.saved, 140); ustrcat(t, "  ·  guardado en Descargas", 140); }
    else { ustrcpy(t, "No se pudo descargar ", 140); ustrcat(t, DL.saved, 140); }
    int tw = text_w(&F16, t) + 56, bx = x + 16, by = y + hh - 58;
    if (tw > ww - 32) tw = ww - 32;
    shadow(s, bx, by, tw, 42, 12, 16, 90);
    rrect(s, bx, by, tw, 42, 12, C_PANEL2, 255);
    u32 ic = DL.state == 3 ? C_ERR : DL.state == 2 ? 0x4ADE80 : 0x8AB4F8;
    fill(s, bx + 17, by + 12, 2, 13, ic); for (int k = 0; k < 6; k++) fill(s, bx + 13 + k, by + 20 + k, 10 - 2 * k, 1, ic); fill(s, bx + 12, by + 29, 12, 2, ic);
    text(s, &F16, bx + 36, by + 12, t, C_TXT);
}
static int webi_poll(void) {
    if (W && pend_scroll >= 0 && W->lstate == L_IDLE && !rm_hold && W->page_h > 0) { W->scroll = pend_scroll; pend_scroll = -1; clamp_scroll(); wdamage(); }
    if (!W) return 0;
    int an = scroll_anim();
    int db = dl_poll();
    if (W->lstate == L_IDLE && !W->home) { int jb = js_poll(); int vb = vid_poll(); return imgs_poll() | an | jb | vb | db | fonts_poll(); }
    if (W->lstate == L_IDLE) return db;
    u64 now = bega_time() / 1000000;
    tdamage();                                          // la barra de progreso se mueve
    if (now - W->t0 > 25000) return fail_load("Tiempo agotado", "La web no ha respondido en 25 segundos. Comprueba la red en el Monitor o prueba otra dirección.");
    if (W->lstate == L_RESOLVE) {
        struct bega_net_status st;
        if (bega_net_status(H_NET, &st) < 0 || st.nic[0] == 'n')
            return fail_load("Sin tarjeta de red", "Bega no ha encontrado una tarjeta de red compatible (Intel e1000/e1000e). "
                             "En VMware: adaptador de red en NAT y, con la VM apagada, ethernet0.virtualDev = \"e1000e\" en el archivo .vmx.");
        if (!st.have_ip) { set_status("Esperando dirección IP..."); return 1; }
        i64 ip = bega_net_resolve(H_NET, W->host, (u64)ustrlen(W->host));
        if (ip == E_AGAIN) return 1;
        if (ip < 0) { char m[200] = "No se encuentra el servidor "; ustrcat(m, W->host, 200); ustrcat(m, ". Revisa la dirección.", 200);
                      return fail_load("Web no encontrada", m); }
        i64 s = bega_net_connect(H_NET, (u32)ip, (u16)W->port);
        if (s == E_AGAIN) return 1;
        if (s < 0) { extern int fetch_pool_drop(int all); if (fetch_pool_drop(1)) return 1;   // soltar una conexión en reserva y reintentar
            return fail_load("Demasiadas conexiones", "Bega tiene abiertas todas las conexiones que admite. Espera unos segundos y vuelve a cargar la página."); }
        W->sock = (int)s; W->lstate = L_CONNECT;
        char m[120] = "Conectando con "; ustrcat(m, W->host, 120); ustrcat(m, "...", 120); set_status(m);
        return 1;
    }
    if (W->lstate == L_CONNECT) {
        i64 st = bega_net_state(H_NET, W->sock);
        if (st == 0) return 1;
        if (st < 0) return fail_load("Conexión rechazada", "El servidor no acepta la conexión.");
        build_req();
        if (W->https) {
            u8 rnd[64]; bega_net_random(H_NET, rnd, 64);
            { extern u64 ui_wall_secs(void); W->tls->now = (i64)ui_wall_secs(); }
            load_user_roots();
            tls_start(W->tls, W->host, rnd);
            W->lstate = L_TLS; set_status("Cifrando la conexión...");
            flush_out();
            return 1;
        }
        if (send_all(W->sock, W->req, W->reqlen) < 0) return fail_load("Conexión cortada", "No se pudo enviar la petición al servidor.");
        W->lstate = L_RECV; set_status("Descargando...");
        return 1;
    }
    u8 buf[4096];
    for (int k = 0; k < 96; k++) {
        if (W->https && flush_out() < 0) return fail_load("Conexión cortada", "Se ha perdido la conexión con el servidor.");
        if (W->lstate == L_TLS && tls_ready(W->tls)) {
            if (!cert_check()) return 0;                      // ¿el certificado es de esta web y está vigente?
            tls_write(W->tls, W->req, W->reqlen); flush_out();
            W->lstate = L_RECV; set_status("Descargando...");
        }
        if (W->https && W->lstate == L_RECV) {               // pasar lo descifrado a la respuesta
            W->rawlen += tls_take_app(W->tls, (u8 *)W->raw + W->rawlen, RAWMAX - 1 - W->rawlen);
            if (W->tls->closed) break;
        }
        if (W->lstate == L_RECV && response_complete()) break;
        if (W->rawlen >= RAWMAX - 1) break;
        i64 r = bega_net_recv(H_NET, W->sock, buf, sizeof buf);
        if (r == E_AGAIN) {
            if (W->lstate == L_RECV) { char m[60], b[16]; ustrcpy(m, "Descargando... ", 60); ustrcat(m, itoa_u(b, (u64)(W->rawlen / 1024)), 60); ustrcat(m, " KB", 60); set_status(m); }
            return 1;
        }
        if (r <= 0) {                                        // el servidor ha cerrado
            if (W->https && W->lstate == L_RECV) W->rawlen += tls_take_app(W->tls, (u8 *)W->raw + W->rawlen, RAWMAX - 1 - W->rawlen);
            if (W->rawlen > 0) break;
            if (W->lstate == L_TLS)
                return fail_load("Conexión cifrada rechazada", "El servidor ha cerrado la conexión durante el saludo cifrado. Puede que solo admita cifrados que Bega aún no tiene (Bega habla TLS 1.3 y TLS 1.2 con ECDHE X25519, P-256 y P-384, AES-128-GCM y ChaCha20-Poly1305).");
            return fail_load("Conexión cortada", "El servidor ha cerrado la conexión sin responder.");
        }
        if (W->https) {
            if (tls_feed(W->tls, buf, (int)r) < 0) {
                char m[200] = "No se pudo mantener la conexión cifrada: "; ustrcat(m, W->tls->err, 200); ustrcat(m, ".", 200);
                return fail_load("Error de cifrado", m);
            }
        } else {
            int room = RAWMAX - 1 - W->rawlen; if ((int)r > room) r = room;
            mcpy(W->raw + W->rawlen, buf, (int)r); W->rawlen += (int)r;
        }
    }
    if (W->lstate == L_TLS) return 1;
    if (!response_complete() && !(W->https && W->tls->closed) && W->rawlen < RAWMAX - 1 && bega_net_state(H_NET, W->sock) == 1) return 1;
    bega_net_close(H_NET, W->sock); W->sock = -1; W->lstate = L_IDLE;
    W->raw[W->rawlen] = 0;
    finish();
    wdamage();
    return W->lstate != L_IDLE;
}

// ---------------- Inicio propio ----------------
struct tile { const char *name, *sub, *url; char mono; };
static const struct tile tiles[] = {
    { "Wikipedia", "La enciclopedia", "https://es.wikipedia.org/", 'W' },
    { "DuckDuckGo", "Buscador privado", "https://lite.duckduckgo.com/lite/", 'D' },
    { "Google", "Página principal", "https://www.google.com/", 'G' },
    { "Hacker News", "Tecnología", "https://news.ycombinator.com/", 'Y' },
    { "68k.news", "Noticias ligeras", "http://68k.news/", 'N' },
    { "FrogFind", "Cualquier web, simple", "http://frogfind.com/", 'F' },
    { "El tiempo", "Previsión en texto", "https://wttr.in/?T&lang=es", 'T' },
    { "La primera web", "CERN, 1991", "http://info.cern.ch/hypertext/WWW/TheProject.html", 'C' },
};
#define NTILES 8
static void home_layout(int ww, int hh, int *cols, int *tw, int *th, int *gx, int *gy, int *sx, int *sy, int *sw) {
    *cols = ww > 860 ? 4 : 2; *tw = 180; *th = 104;
    int gw = *cols * *tw + (*cols - 1) * 16;
    *gx = (ww - gw) / 2; *sw = gw; *sx = *gx;
    int rows = (NTILES + *cols - 1) / *cols;
    int total = 70 + 48 + 36 + rows * (*th + 16);
    *sy = TOOL_H + (hh - TOOL_H - total) / 2 + 70; if (*sy < TOOL_H + 90) *sy = TOOL_H + 90;
    *gy = *sy + 48 + 36;
}
// ---- Autocompletar la barra (como Chrome): lo que ya has visitado y tus marcadores ----
#define NAC 6
static struct { char url[300]; char title[64]; int mark; } acl[NAC];
static int acn, acsel = -1, ac_supp, ac_bx, ac_by, ac_bw, ac_home;    // ac_supp: no completar (tras borrar)
static char ac_comp[300];                                       // lo que se completa detrás del cursor (seleccionado)
static const char *ac_strip(const char *u) { if (pfx(u, "https://")) u += 8; else if (pfx(u, "http://")) u += 7; if (pfx(u, "www.")) u += 4; return u; }
static int ac_ipfx(const char *s, const char *p) { for (; *p; s++, p++) if (lower((u8)*s) != lower((u8)*p)) return 0; return 1; }
static int ac_ihas(const char *s, const char *t) { if (!*t) return 0; for (; *s; s++) if (ac_ipfx(s, t)) return 1; return 0; }
static void ac_push(const char *url, const char *title, int mark) {
    if (acn >= NAC) return;
    for (int i = 0; i < acn; i++) if (!ustrcmp_(acl[i].url, url)) return;
    ustrcpy(acl[acn].url, url, 300); ustrcpy(acl[acn].title, title, 64); acl[acn].mark = mark; acn++;
}
static void ac_update(void) {
    acn = 0; acsel = -1; ac_comp[0] = 0;
    if (!W || !W->editing || W->usel || !W->urllen || !his) return;
    const char *ts = ac_strip(W->url);
    if (!*ts) return;
    // 1) la dirección más corta que empieza por lo escrito: es la que se completa en la barra
    int best = -1, bestm = 0, bl = 1 << 30;
    for (int i = 0; i < nmarks; i++) { const char *u = ac_strip(marks[i].url); if (ac_ipfx(u, ts) && ustrlen(u) < bl) { best = i; bestm = 1; bl = ustrlen(u); } }
    for (int i = 0; i < nhis; i++) { const char *u = ac_strip(his[i].url); if (ac_ipfx(u, ts) && ustrlen(u) < bl) { best = i; bestm = 0; bl = ustrlen(u); } }
    if (best >= 0) {
        // como Chrome: si lo escrito es el principio del dominio, se completa solo el dominio
        const char *u = bestm ? marks[best].url : his[best].url, *su = ac_strip(u);
        int hl = 0; while (su[hl] && su[hl] != '/') hl++;
        int tl = ustrlen(ts);
        if (tl < hl && !bestm) {
            char root[300]; int k = (int)(su - u); mcpy(root, u, k + hl); root[k + hl] = 0; ustrcat(root, "/", 300);
            int known = 0; for (int i = 0; i < nhis && !known; i++) if (!ustrcmp_(his[i].url, root)) known = 1;
            if (known) ac_push(root, "", 0); else ac_push(u, his[best].title, 0);
        } else ac_push(u, bestm ? marks[best].title : his[best].title, bestm);
    }
    // 2) el resto: lo que empieza por lo escrito y, después, lo que lo contiene (dirección o título)
    for (int pass = 0; pass < 2 && acn < NAC; pass++) {
        for (int i = 0; i < nmarks && acn < NAC; i++) { const char *u = ac_strip(marks[i].url); if (pass ? (ac_ihas(u, ts) || ac_ihas(marks[i].title, ts)) : ac_ipfx(u, ts)) ac_push(marks[i].url, marks[i].title, 1); }
        for (int i = 0; i < nhis && acn < NAC; i++) { const char *u = ac_strip(his[i].url); if (pass ? (ac_ihas(u, ts) || ac_ihas(his[i].title, ts)) : ac_ipfx(u, ts)) ac_push(his[i].url, his[i].title, 0); }
    }
    if (acn && !ac_supp && W->ucaret >= W->urllen) {
        const char *u = ac_strip(acl[0].url);
        if (ac_ipfx(u, ts)) ustrcpy(ac_comp, u + ustrlen(ts), 300);
        { int l = ustrlen(ac_comp); if (l == 1 && ac_comp[0] == '/') ac_comp[0] = 0; else if (l > 1 && ac_comp[l - 1] == '/') { int sl = 0; for (int i = 0; i < l - 1; i++) if (ac_comp[i] == '/') sl = 1; if (!sl) ac_comp[l - 1] = 0; } }
    }
}
static void ac_clear(void) { acn = 0; acsel = -1; ac_comp[0] = 0; ac_supp = 0; }
// Lo que hay que abrir al pulsar Intro: la sugerencia elegida, lo completado o lo escrito
static void ac_target(char *u) {
    if (acsel >= 0 && acsel < acn) { ustrcpy(u, acl[acsel].url, UMAX); return; }
    if (ac_comp[0] && acn) { ustrcpy(u, acl[0].url, UMAX); return; }
    ustrcpy(u, W->url, UMAX);
}
static void ac_draw(Surf *s, int x, int y) {
    if (!W || !W->editing || !acn) return;
    int px = x + ac_bx, py = y + ac_by, pw = ac_bw, rh = 44, ph = acn * rh + 12;
    rrect(s, px + 3, py + 6, pw, ph, 14, 0x000000, 90); rrect(s, px, py, pw, ph, 14, C_PANEL, 255); rrect_line(s, px, py, pw, ph, 14, 0xFFFFFF, 30);
    for (int i = 0; i < acn; i++) {
        int ry = py + 6 + i * rh;
        if (i == acsel) rrect(s, px + 6, ry, pw - 12, rh, 10, C_HOVER, 255);
        int ix = px + 22, iy = ry + rh / 2;
        if (acl[i].mark) {                                         // estrella: marcador
            for (int k = 0; k < 7; k++) { fill(s, ix - k, iy - 6 + k * 2, 2 * k + 1, 2, C_TXT2); }
        } else {                                                   // reloj: historial
            rrect_line(s, ix - 7, iy - 7, 14, 14, 7, C_TXT2, 255); fill(s, ix, iy - 4, 1, 5, C_TXT2); fill(s, ix, iy, 4, 1, C_TXT2);
        }
        char t[64]; ustrcpy(t, acl[i].title[0] ? acl[i].title : ac_strip(acl[i].url), 64);
        char u[300]; ustrcpy(u, ac_strip(acl[i].url), 300);
        int tw = text_w(&F16, t), avail = pw - 60;
        if (tw > avail) { int k = ustrlen(t); while (k > 3 && text_w(&F16, t) > avail) { t[--k] = 0; t[k - 1] = t[k - 2] = t[k - 3] = '.'; } tw = text_w(&F16, t); }
        text(s, &F16, px + 42, ry + 13, t, C_TXT);
        if (acl[i].title[0] && tw + 40 < avail) {
            char d[300] = " — "; ustrcat(d, u, 300); int k = ustrlen(d);
            while (k > 6 && text_w(&F16, d) > avail - tw) { d[--k] = 0; d[k - 1] = d[k - 2] = d[k - 3] = '.'; }
            text(s, &F16, px + 42 + tw, ry + 13, d, 0x8AB4F8);
        }
    }
}
static int ac_hit(int x, int y) {
    if (!W || !W->editing || !acn) return -1;
    if (x < ac_bx || x >= ac_bx + ac_bw || y < ac_by + 6) return -1;
    int i = (y - ac_by - 6) / 44; return i < acn ? i : -1;
}
static void draw_home(Surf *s, int x, int y, int ww, int hh) {
    int cols, tw, th, gx, gy, sx, sy, sw;
    home_layout(ww, hh, &cols, &tw, &th, &gx, &gy, &sx, &sy, &sw);
    char hi[80]; mei_answer("hola", hi, 80);
    for (int i = 0; hi[i]; i++) if (hi[i] == ',' || hi[i] == '.' || hi[i] == '!') { hi[i] = 0; break; }
    text_c(s, &B32, x + ww / 2, y + sy - 70, hi, C_TXT);
    rrect(s, x + sx, y + sy, sw, 48, 24, C_PANEL2, 255);                 // búsqueda grande
    rrect_line(s, x + sx, y + sy, sw, 48, 24, W->editing ? C_TXT2 : 0xFFFFFF, W->editing ? 255 : 26);
    { int cx = x + sx + 24, cy = y + sy + 22;                            // lupa
      rrect_line(s, cx - 7, cy - 7, 14, 14, 7, C_TXT2, 255); rrect_line(s, cx - 6, cy - 6, 12, 12, 6, C_TXT2, 255);
      for (int i = 0; i < 6; i++) fill(s, cx + 5 + i, cy + 5 + i, 2, 2, C_TXT2); }
    ac_bx = sx; ac_by = sy + 52; ac_bw = sw; ac_home = 1;
    if (W->editing && W->urllen) {
        text(s, &F16, x + sx + 48, y + sy + 14, W->url, C_TXT);
        if (ac_comp[0]) { int ux = x + sx + 48 + text_w(&F16, W->url); rrect(s, ux, y + sy + 12, text_w(&F16, ac_comp) + 2, 22, 4, 0x3B6FD4, 255); text(s, &F16, ux + 1, y + sy + 14, ac_comp, C_TXT); }
        else fill(s, x + sx + 49 + text_w(&F16, W->url), y + sy + 15, 1, 18, C_TXT);
    } else {
        text(s, &F16, x + sx + 48, y + sy + 14, "Busca en la web o escribe una dirección", C_TXT3);
        if (W->editing) fill(s, x + sx + 48, y + sy + 15, 1, 18, C_TXT);
    }
    for (int i = 0; i < NTILES; i++) {
        int tx = x + gx + (i % cols) * (tw + 16), ty = y + gy + (i / cols) * (th + 16);
        int hov = W->hover == 1000 + i;
        rrect(s, tx, ty, tw, th, 14, hov ? C_HOVER : C_PANEL2, 255);
        rrect_line(s, tx, ty, tw, th, 14, 0xFFFFFF, hov ? 40 : 18);
        rrect(s, tx + 16, ty + 16, 32, 32, 16, hov ? C_TXT : C_HOVER, 255);
        char m[2] = { tiles[i].mono, 0 };
        text_c(s, &B16, tx + 32, ty + 23, m, hov ? C_BG : C_TXT);
        text(s, &B16, tx + 16, ty + 58, tiles[i].name, C_TXT);
        text(s, &F16, tx + 16, ty + 78, tiles[i].sub, C_TXT3);
    }
    text_c(s, &F16, x + ww / 2, y + hh - 34, "Ctrl+T pestaña nueva  ·  Ctrl+D guardar en marcadores  ·  Ctrl+B marcadores  ·  Ctrl+H historial", C_TXT3);
}
static int home_hit(int px, int py) {
    int cols, tw, th, gx, gy, sx, sy, sw;
    home_layout(W->width, W->vh, &cols, &tw, &th, &gx, &gy, &sx, &sy, &sw);
    if (px >= sx && px < sx + sw && py >= sy && py < sy + 48) return 999;
    for (int i = 0; i < NTILES; i++) {
        int tx = gx + (i % cols) * (tw + 16), ty = gy + (i / cols) * (th + 16);
        if (px >= tx && px < tx + tw && py >= ty && py < ty + th) return 1000 + i;
    }
    return -1;
}

// ---------------- App ----------------
void web_open(struct win *w) {
    if (!W) {
        W = ui_alloc(sizeof *W);
        W->raw = ui_alloc(RAWMAX + 16); W->pool = ui_alloc(POOLMAX); W->tls = ui_alloc(sizeof(struct tls));
        W->it = ui_alloc(sizeof(struct item) * NITEMS); W->hrefs = ui_alloc(HREFMAX);
        W->w = w; W->width = w->w - 2; W->vh = w->h - 45; W->sock = -1; W->reader = 0;
        lists_init();
        fetch_cookies = cookies_for; fetch_setcookie = set_cookie_for;
        go("bega:inicio", 1);
        W->editing = 1; W->url[0] = 0; W->urllen = 0;
    }
    W->w = w;
}
const char *web_title(void) { return W && W->title[0] && !W->home ? W->title : "Bega Web"; }

#define LINKC 0x8AB4F8
static u32 style_color(int st) {
    switch (st) { case ST_LINK: return LINKC; case ST_DIM: return 0xB4B4BC; case ST_H1: case ST_H2: case ST_H3: return C_TXT;
                  default: return 0xE2E2E6; }
}
static int first_visible(int top) {                  // los elementos van ordenados por altura
    int lo = 0, hi = W->nit;
    while (lo < hi) { int m = (lo + hi) / 2; if (W->it[m].y + 60 < top) lo = m + 1; else hi = m; }
    return lo;
}
static void lock_icon(Surf *s, int x, int y, u32 c, int closed) {
    rrect(s, x, y + 6, 11, 9, 2, c, 255);
    rrect_line(s, x + 2, y, 7, 10, 3, c, 255);
    if (!closed) fill(s, x + 6, y + 2, 4, 5, C_PANEL2);
}
static void tb_button(Surf *s, int x, int y, int kind, int enabled) {
    u32 c = enabled ? C_TXT : C_TXT3;
    if (kind == 0) { int ax = x + 10, ay = y + 16; for (int i = 0; i < 6; i++) { fill(s, ax + i, ay - i, 2, 1, c); fill(s, ax + i, ay + i, 2, 1, c); } fill(s, ax + 1, ay, 12, 2, c); }
    else if (kind == 1) { int ax = x + 22, ay = y + 16; for (int i = 0; i < 6; i++) { fill(s, ax - i, ay - i, 2, 1, c); fill(s, ax - i, ay + i, 2, 1, c); } fill(s, ax - 11, ay, 12, 2, c); }
    else if (W->lstate != L_IDLE) { for (int i = 0; i < 11; i++) { fill(s, x + 11 + i, y + 11 + i, 2, 1, c); fill(s, x + 21 - i, y + 11 + i, 2, 1, c); } }
    else { rrect_line(s, x + 9, y + 9, 15, 15, 7, c, 255); rrect_line(s, x + 10, y + 10, 13, 13, 6, c, 255);
           fill(s, x + 18, y + 7, 7, 6, C_PANEL); fill(s, x + 19, y + 8, 6, 2, c); fill(s, x + 23, y + 8, 2, 6, c); }
}

static void vbar_draw(Surf *s, int x, int vy0);
static int vbar_click(int x, int y);
static void webi_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    (void)w;
    if (!W) return;
    W->width = ww; W->vh = hh;
    int vy0 = y + TOOL_H;
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1;
    if (s->cy1 > vy0) {
        s_clip(s, ox0, vy0 > oy0 ? vy0 : oy0, ox1, oy1);
        int light = !W->home && ((W->page_bg >> 16 & 255) + (W->page_bg >> 8 & 255) + (W->page_bg & 255)) > 384;
        fill(s, x, vy0, ww, hh - TOOL_H, W->home ? 0x1A1A1D : (RM && rm_hold) ? 0xFFFFFF : W->page_bg);
        if (W->home) draw_home(s, x, y, ww, hh);
        else {
            if (RM) {
                if (rm_laid_w && ww != rm_laid_w && !rm_hold) { int sc = W->scroll; rm_render(0, 0, 1); W->scroll = sc; clamp_scroll(); }   // ventana con otro ancho
                if (!rm_hold) { rp_draw(s, x, vy0, W->scroll, hh - TOOL_H, W->hover, rm_focus, (bega_time() / 500000000) & 1 ? 1 : 1); vbar_draw(s, x, vy0); }
                dd_draw(s, x, y);
                dl_draw(s, x, y, ww, hh);
            } else {
            int off = y - W->scroll;
            int top = s->cy0 - off, bot = s->cy1 - off;
            for (int i = first_visible(top - 1500); i < W->nit; i++) {
                struct item *t = &W->it[i];
                if (t->y > bot) break;
                if (t->y + t->h < top) continue;
                int ix = x + t->x, iy = t->y + off;
                if (t->kind == IT_TEXT) {
                    const struct font *f = fnt(t->style);
                    u32 c = t->col ? t->col & 0xFFFFFF : style_color(t->link >= 0 ? ST_LINK : t->style);
                    int dy = t->style == ST_PRE ? 0 : (t->h - f->h) / 2;
                    if (t->link >= 0 && W->hrefs[W->link_off[t->link]] == 'b' && pfx(W->hrefs + W->link_off[t->link], "bega-click:")) {
                        // botón de JavaScript: fondo de botón (las palabras seguidas del mismo botón se unen)
                        int prev = i > 0 && W->it[i - 1].kind == IT_TEXT && W->it[i - 1].link == t->link && W->it[i - 1].y == t->y;
                        if (!prev) {
                            int j = i; while (j + 1 < W->nit && W->it[j + 1].kind == IT_TEXT && W->it[j + 1].link == t->link && W->it[j + 1].y == t->y) j++;
                            u32 bg = t->link == W->hover ? (light ? 0xD2E3FC : 0x3A3F4A) : (light ? 0xE8EAED : 0x2C2E33);
                            rrect(s, ix - 10, iy + dy - 6, W->it[j].x + W->it[j].w - t->x + 20, f->h + 12, 9, bg, 255);
                        }
                        c = light ? 0x1A73E8 : 0x8AB4F8;
                    }
                    text(s, f, ix, iy + dy, W->pool + t->off, c);
                    if (t->link >= 0 && t->link == W->hover) fill(s, ix, iy + dy + f->h, t->w, 1, c);
                } else if (t->kind == IT_BULLET) rrect(s, ix, iy, 5, 5, 3, t->col ? t->col & 0xFFFFFF : C_TXT3, 255);
                else if (t->kind == IT_BOX) { if (t->h > 0) rrect(s, ix, iy, t->w, t->h, 8, t->col & 0xFFFFFF, 255); }
                else if (t->kind == IT_HR) fill(s, ix, iy, t->w, 1, light ? 0xDADCE0 : C_LINE);
                else if (t->kind == IT_QUOTE) fill(s, ix, iy, 3, t->h, 0x4A4A52);
                else if (t->kind == IT_IMG) {
                    struct pimg *m = t->off >= 0 && t->off < nimgs ? &imgs[t->off] : 0;
                    const u32 *ip = m && m->state == 2 ? web_img_scaled(t->off, t->w, t->h) : 0;
                    if (ip) { Surf src; s_init(&src, (u32 *)ip, t->w, t->h, t->w); blit(s, ix, iy, &src, 0, 0, t->w, t->h); }
                    else { rrect(s, ix, iy, t->w, t->h, 8, 0x26262A, 255); if (t->w > 40 && t->h > 30) rrect_line(s, ix + t->w / 2 - 10, iy + t->h / 2 - 8, 20, 16, 3, C_TXT3, 255); }
                    if (t->link >= 0 && t->link == W->hover) rrect_line(s, ix - 2, iy - 2, t->w + 4, t->h + 4, 6, LINKC, 255);
                }
                else if (t->kind == IT_FIELD) {
                    u32 fb = light ? 0xFFFFFF : C_PANEL2, ft = light ? 0x202124 : C_TXT, fl = light ? (W->field_focus ? 0x5F6368 : 0xDFE1E5) : (W->field_focus ? C_TXT2 : 0x3A3A40);
                    rrect(s, ix, iy, t->w, 36, 18, fl, 255); rrect(s, ix + 1, iy + 1, t->w - 2, 34, 17, fb, 255);
                    if (W->fieldlen) text(s, &F16, ix + 16, iy + 9, W->field, ft);
                    else text(s, &F16, ix + 16, iy + 9, W->fph[0] ? W->fph : "Escribe y pulsa Intro", light ? 0x80868B : C_TXT3);
                    if (W->field_focus) fill(s, ix + 17 + text_w(&F16, W->field), iy + 10, 1, 17, ft);
                }
            }
            }
            if (W->page_h > hh) {
                int vh = hh - TOOL_H, total = W->page_h - TOOL_H, th = vh * vh / total; if (th < 30) th = 30;
                int maxs = W->page_h - hh; int ty = vy0 + (vh - th) * W->scroll / (maxs > 0 ? maxs : 1);
                rrect(s, x + ww - 8, ty + 2, 4, th - 4, 2, 0x4A4A52, 255);
            }
            if (W->show_out && W->nout) {                            // panel del índice
                int pw = 240, px = x + 12, py = vy0 + 12, ph = 52 + W->nout * 28;
                if (ph > hh - TOOL_H - 24) ph = hh - TOOL_H - 24;
                shadow(s, px, py, pw, ph, 12, 16, 90);
                rrect(s, px, py, pw, ph, 12, C_PANEL, 255);
                rrect_line(s, px, py, pw, ph, 12, 0xFFFFFF, 22);
                text(s, &B16, px + 16, py + 14, "Índice", C_TXT);
                int cur = -1; for (int i = 0; i < W->nout; i++) if (W->out[i].y <= W->scroll + TOOL_H + 80) cur = i;
                for (int i = 0; i < W->nout && 44 + i * 28 + 26 < ph; i++) {
                    char t[44]; ustrcpy(t, W->out[i].t, 40);
                    int ind = (W->out[i].level - 1) * 12, tx = px + 16 + ind;
                    while (ustrlen(t) > 4 && text_w(&F16, t) > pw - 32 - ind) { t[ustrlen(t) - 4] = 0; ustrcat(t, "...", 44); }
                    if (i == cur) rrect(s, px + 8, py + 44 + i * 28, pw - 16, 26, 7, C_HOVER, 255);
                    text(s, &F16, tx, py + 48 + i * 28, t, i == cur ? C_TXT : C_TXT2);
                }
            }
            if (W->show_sum && W->nsum < 0) build_summary();          // la página se volvió a maquetar
            if (W->show_sum && W->nsum > 0) {                        // panel del resumen
                int pw = 360, px = x + ww - pw - 20, py = vy0 + 12, ph = 52;
                for (int i = 0; i < W->nsum; i++) ph += wrap_text(0, 0, 0, pw - 48, W->sum[i].t, 0) + 12;
                if (ph > hh - TOOL_H - 24) ph = hh - TOOL_H - 24;
                shadow(s, px, py, pw, ph, 12, 16, 90);
                rrect(s, px, py, pw, ph, 12, C_PANEL, 255);
                rrect_line(s, px, py, pw, ph, 12, 0xFFFFFF, 22);
                text(s, &B16, px + 16, py + 14, "Resumen de Mei", C_TXT);
                int cy = py + 48;
                for (int i = 0; i < W->nsum && cy < py + ph - 22; i++) {
                    fill(s, px + 18, cy + 8, 4, 4, C_TXT3);
                    cy += wrap_text(s, px + 32, cy, pw - 48, W->sum[i].t, C_TXT2) + 12;
                }
            } else if (W->show_sum && W->nsum == 0) {
                int pw = 360, px = x + ww - pw - 20, py = vy0 + 12;
                rrect(s, px, py, pw, 80, 12, C_PANEL, 255);
                text(s, &B16, px + 16, py + 14, "Resumen de Mei", C_TXT);
                text(s, &F16, px + 16, py + 44, "Esta página no tiene frases para resumir.", C_TXT3);
            }
        }
        s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
    }
    // ---- barra de herramientas ----
    fill(s, x, y, ww, TOOL_H, C_PANEL);
    fill(s, x, y + TOOL_H - 1, ww, 1, C_LINE);
    tb_button(s, x + 10, y + 12, 0, W->nhist > 1);
    tb_button(s, x + 44, y + 12, 1, W->fwd > 0);
    tb_button(s, x + 78, y + 12, 2, 1);
    int outw = W->nout >= 3 && !W->home ? 78 : 0, rdw = W->can_read && !W->home ? 86 : 0, smw = W->words >= 120 && !W->home ? 96 : 0;
    int bx = x + 118, bw = ww - 118 - 12 - (outw ? outw + 8 : 0) - (rdw ? rdw + 8 : 0) - (smw ? smw + 8 : 0);
    rrect(s, bx, y + 10, bw, 36, 18, W->editing && !W->home ? C_HOVER : C_PANEL2, 255);
    if (W->editing && !W->home) rrect_line(s, bx, y + 10, bw, 36, 18, C_TXT2, 255);
    if (!W->home) { ac_bx = bx - x; ac_by = 50; ac_bw = bw; ac_home = 0; }
    if (W->lstate != L_IDLE) {                                       // progreso: una luz que recorre la barra
        u64 t = bega_time() / 1000000; int span = bw - 36, seg = span / 4, p = (int)(t * 3 / 4 % (u64)(span + seg)) - seg;
        int a = p < 0 ? 0 : p, b = p + seg > span ? span : p + seg;
        if (b > a) fill(s, bx + 18 + a, y + 44, b - a, 2, C_TXT2);
    }
    int tx = bx + 16;
    int bpage = !W->editing && !W->home && pfx(W->url, "bega:");
    if (!W->editing && !W->home && !bpage) { lock_icon(s, tx, y + 20, !W->secure_page ? C_ERR : page_cert.trusted ? 0x4ADE80 : 0xF5A524, W->secure_page); tx += 20; }
    int status_w = W->status[0] && !W->editing ? text_w(&F16, W->status) + 18 : 0;
    int maxw = bw - (tx - bx) - 18 - status_w;
    if (W->editing && !W->home) {
        // si no cabe, se desplaza para que se vea el cursor
        int cpos = W->ucaret > W->urllen ? W->urllen : W->ucaret; const char *sh = W->url;
        char pre[UMAX]; for (;;) { int k = (int)(W->url + cpos - sh); if (k < 0) k = 0; mcpy(pre, sh, k); pre[k] = 0; if (text_w(&F16, pre) <= maxw - 4 || !*sh) break; sh++; while (((u8)*sh & 0xC0) == 0x80) sh++; }
        char vis[UMAX]; int vl = 0; for (const char *q = sh; *q && vl < 298; q++) vis[vl++] = *q; vis[vl] = 0; while (vl > 0 && text_w(&F16, vis) > maxw) vis[--vl] = 0;
        if (!W->urllen) text(s, &F16, tx, y + 19, "Busca o escribe una dirección", C_TXT3);
        else { if (W->usel) rrect(s, tx - 2, y + 17, text_w(&F16, vis) + 4, 22, 4, 0x3B6FD4, 255); text(s, &F16, tx, y + 19, vis, C_TXT); }
        if (ac_comp[0] && !W->usel && sh == W->url) {               // lo que se completaría, seleccionado
            int vw0 = text_w(&F16, vis); char cv[UMAX]; ustrcpy(cv, ac_comp, UMAX); int k = ustrlen(cv);
            while (k > 0 && vw0 + text_w(&F16, cv) > maxw) cv[--k] = 0;
            if (k) { rrect(s, tx + vw0, y + 17, text_w(&F16, cv) + 2, 22, 4, 0x3B6FD4, 255); text(s, &F16, tx + vw0 + 1, y + 19, cv, C_TXT); }
        } else
        if (!W->usel) fill(s, tx + 1 + text_w(&F16, pre), y + 20, 1, 17, C_TXT);
    } else if (W->home) {
        text(s, &F16, tx, y + 19, "Inicio", C_TXT2);
    } else if (bpage) {
        text(s, &F16, tx, y + 19, W->url, C_TXT2);
    } else {                                                         // dominio destacado, el resto apagado
        char host[90]; ustrcpy(host, pfx(W->host, "www.") ? W->host + 4 : W->host, 90);
        int hw = text_w(&F16, host);
        text(s, &F16, tx, y + 19, host, C_TXT);
        char rest[UMAX]; ustrcpy(rest, W->path, UMAX);
        if (!ustrcmp_(rest, "/")) rest[0] = 0;
        int k = ustrlen(rest); while (k > 3 && text_w(&F16, rest) > maxw - hw - 4) { rest[--k] = 0; rest[k - 1] = rest[k - 2] = rest[k - 3] = '.'; }
        text(s, &F16, tx + hw, y + 19, rest, C_TXT3);
    }
    if (status_w) { text(s, &F16, bx + bw - status_w, y + 19, W->status, has_sub(W->status, "error") ? 0xF5A524 : C_TXT3); st_x0 = bx + bw - status_w - x; st_x1 = bx + bw - x; } else st_x0 = st_x1 = -1;
    if (rdw) {
        int rx = bx + bw + 8;
        rrect(s, rx, y + 10, rdw, 36, 18, W->reader ? C_TXT : C_PANEL2, 255);
        text_c(s, &F16, rx + rdw / 2, y + 19, "Lectura", W->reader ? C_BG : C_TXT);
    }
    if (outw) {
        int ox = bx + bw + 8 + (rdw ? rdw + 8 : 0);
        rrect(s, ox, y + 10, outw, 36, 18, W->show_out ? C_TXT : C_PANEL2, 255);
        text_c(s, &F16, ox + outw / 2, y + 19, "Índice", W->show_out ? C_BG : C_TXT);
    }
    if (smw) {
        int sx = bx + bw + 8 + (rdw ? rdw + 8 : 0) + (outw ? outw + 8 : 0);
        rrect(s, sx, y + 10, smw, 36, 18, W->show_sum ? C_TXT : C_PANEL2, 255);
        text_c(s, &F16, sx + smw / 2, y + 19, "Resumen", W->show_sum ? C_BG : C_TXT);
    }
    if (finding) {                                                 // barra de «buscar en la página»
        int fw = 460, fx = x + ww - fw - 16, fy = y + TOOL_H + 8;
        s_clip(s, ox0, oy0, ox1, oy1);
        rrect(s, fx + 2, fy + 4, fw, 44, 14, 0x000000, 80); rrect(s, fx, fy, fw, 44, 14, C_PANEL, 255); rrect_line(s, fx, fy, fw, 44, 14, 0xFFFFFF, 40);
        char b[140] = "Buscar: "; ustrcat(b, findq, 140); ustrcat(b, "_", 140);
        text(s, &F16, fx + 14, fy + 13, b, C_TXT);
        char r[48]; char z[8];
        if (!findl) ustrcpy(r, "Intro · Mayús+Intro · Esc", 48);
        else if (!findn) ustrcpy(r, "No aparece", 48);
        else { ustrcpy(r, itoa_u(z, (u64)findn), 48); ustrcat(r, findn == 1 ? " resultado" : " resultados", 48); }
        text(s, &F16, fx + fw - 14 - text_w(&F16, r), fy + 13, r, findl && !findn ? C_ERR : C_TXT3);
    }
    if (KC.ask) {                                                  // «¿Guardar la contraseña?»
        int kw = 420, kx = x + w->w - kw - 16, ky = y + TOOL_H + 8 + (finding ? 52 : 0);
        s_clip(s, ox0, oy0, ox1, oy1);
        rrect(s, kx + 2, ky + 4, kw, 132, 16, 0x000000, 90); rrect(s, kx, ky, kw, 132, 16, C_PANEL, 255); rrect_line(s, kx, ky, kw, 132, 16, 0xFFFFFF, 40);
        text(s, &B16, kx + 18, ky + 14, KC.ask == 2 ? "¿Actualizar la contraseña guardada?" : "¿Guardar la contraseña?", C_TXT);
        char b[160]; ustrcpy(b, KC.host, 160); ustrcat(b, " · ", 160); ustrcat(b, KC.user[0] ? KC.user : "(sin usuario)", 160);
        int k = ustrlen(b); while (k > 3 && text_w(&F16, b) > kw - 36) { b[--k] = 0; b[k - 1] = b[k - 2] = b[k - 3] = '.'; }
        text(s, &F16, kx + 18, ky + 40, b, C_TXT2);
        text(s, &F16, kx + 18, ky + 60, "Se guarda cifrada con tu contraseña de Bega", C_TXT3);
        rrect(s, kx + kw - 118, ky + 88, 100, 32, 16, C_TXT, 255); text_c(s, &B16, kx + kw - 68, ky + 95, "Guardar", C_BG);
        rrect(s, kx + kw - 226, ky + 88, 100, 32, 16, C_PANEL2, 255); text_c(s, &F16, kx + kw - 176, ky + 95, "Ahora no", C_TXT);
        if (KC.ask == 1) { rrect(s, kx + 18, ky + 88, 90, 32, 16, C_PANEL2, 255); text_c(s, &F16, kx + 63, ky + 95, "Nunca", C_TXT2); }
    }
    if (W->editing && acn) { s_clip(s, ox0, oy0, ox1, oy1); ac_draw(s, x, y); }
    if (con_panel) {                                                 // consola de la página
        int pw = 720, rows = con_n < 22 ? (con_n ? con_n : 1) : 22, ph = 56 + rows * 20, px = x + w->w - pw - 20, py = y + TOOL_H + 6;
        s_clip(s, ox0, oy0, ox1, oy1);
        rrect(s, px + 3, py + 5, pw, ph, 14, 0x000000, 90); rrect(s, px, py, pw, ph, 14, C_PANEL, 255); rrect_line(s, px, py, pw, ph, 14, 0xFFFFFF, 30);
        text(s, &B16, px + 18, py + 14, "Consola de la página", C_TXT);
        if (!con_n) text(s, &F16, px + 18, py + 44, "La página no ha escrito nada.", C_TXT3);
        for (int i = 0; i < rows; i++) {
            const char *l = con_l[(con_h + con_n - rows + i) % NCON]; char b[180]; ustrcpy(b, l, 180);
            int k = ustrlen(b); while (k > 3 && text_w(&F16, b) > pw - 36) { b[--k] = 0; b[k - 1] = b[k - 2] = b[k - 3] = '.'; }
            text(s, &F16, px + 18, py + 44 + i * 20, b, pfx(l, "Error") || pfx(l, "\xe2\x9c\x96") ? 0xF87171 : C_TXT2);
        }
    }
    if (cert_panel && W->secure_page && page_cert.parsed) {        // panel del certificado (bajo el candado)
        const struct certinfo *c = &page_cert; int px = x + 110, py = y + TOOL_H + 6, pw = 440, ph = 236 + (c->nchain > 1 ? (c->nchain - 1) * 22 : 0);
        s_clip(s, ox0, oy0, ox1, oy1);
        rrect(s, px + 3, py + 5, pw, ph, 16, 0x000000, 90); rrect(s, px, py, pw, ph, 16, C_PANEL, 255); rrect_line(s, px, py, pw, ph, 16, 0xFFFFFF, 30);
        u32 col = c->trusted ? 0x4ADE80 : 0xF5A524;
        lock_icon(s, px + 20, py + 20, col, 1);
        text(s, &B16, px + 42, py + 18, c->trusted ? "Conexión segura" : "Conexión cifrada, sin verificar", C_TXT);
        int ly = py + 52; char b[160];
        ustrcpy(b, "Web: ", 160); ustrcat(b, c->nnames ? c->san : c->cn, 160); if (c->nnames > 1) { char z[8]; ustrcat(b, " (y ", 160); ustrcat(b, itoa_u(z, (u64)(c->nnames - 1)), 160); ustrcat(b, " más)", 160); }
        text(s, &F16, px + 20, ly, b, C_TXT2); ly += 24;
        ustrcpy(b, "Emitido por: ", 160); ustrcat(b, c->issuer[0] ? c->issuer : "?", 160); text(s, &F16, px + 20, ly, b, C_TXT2); ly += 24;
        if (c->not_after) { extern void civil_date(i64, char *, int); char d1[24], d2[24]; civil_date(c->not_before / 86400, d1, 24); civil_date(c->not_after / 86400, d2, 24);
            ustrcpy(b, "Válido del ", 160); ustrcat(b, d1, 160); ustrcat(b, " al ", 160); ustrcat(b, d2, 160); text(s, &F16, px + 20, ly, b, C_TXT2); ly += 24; }
        ustrcpy(b, "Clave: ", 160); ustrcat(b, c->keydesc[0] ? c->keydesc : "?", 160); ustrcat(b, " · firma del saludo comprobada", 160); text(s, &F16, px + 20, ly, b, C_TXT2); ly += 30;
        text(s, &B16, px + 20, ly, "Cadena", C_TXT); ly += 24;
        for (int i = 0; i < c->nchain; i++) { char z[4]; ustrcpy(b, itoa_u(z, (u64)(i + 1)), 160); ustrcat(b, ". ", 160); ustrcat(b, c->chain[i], 160); text(s, &F16, px + 28, ly, b, C_TXT2); ly += 22; }
        if (c->trusted) { ustrcpy(b, "Raíz de confianza: ", 160); ustrcat(b, c->root, 160); text(s, &F16, px + 28, ly, b, 0x4ADE80); }
        else text(s, &F16, px + 28, ly, "Ninguna raíz de confianza la respalda.", 0xF5A524);
    }
}

static void clamp_scroll(void) {
    W->sanim = 0;
    int maxs = W->page_h - W->vh;
    if (W->scroll > maxs) W->scroll = maxs;
    if (W->scroll < 0) W->scroll = 0;
}
static void webi_scroll(struct win *w, int d) {
    if (!W || W->home) return;
    (void)w; if (dd_node >= 0) { dd_node = -1; wdamage(); }
    if (box_scroll(-d * 80)) return;
    smooth_by(-d * 96);
}
static void smooth_by(int px) {
    if (!W->sanim) W->starget = W->scroll;           // desplazamiento suave: fijamos el destino
    W->starget += px;
    int maxs = W->page_h - W->vh; if (W->starget > maxs) W->starget = maxs; if (W->starget < 0) W->starget = 0;
    if (W->starget != W->scroll) W->sanim = 1;
}
static int scroll_anim(void) {                        // un paso por fotograma, frenando al llegar
    if (!W->sanim || !W->w) return 0;
    static u64 last; u64 now = bega_time() / 1000000;
    if (now - last < 15) return 1;                    // un paso por fotograma (60 por segundo)
    last = now;
    int d = W->starget - W->scroll, st = d / 4;
    if (st == 0) st = d > 0 ? 1 : -1;
    if (d > -3 && d < 3) st = d;
    W->scroll += st;
    if (W->scroll == W->starget) W->sanim = 0;
    damage(W->w->x, W->w->y + 38 + TOOL_H, W->w->w, W->w->h - 38 - TOOL_H);
    return 1;
}
static void submit_field(void) {
    char act[UMAX]; resolve_href(W->form_action[0] && W->form_action[0] != '?' ? W->form_action : W->path, act);
    for (int i = 0; act[i]; i++) if (act[i] == '?') { act[i] = 0; break; }
    static char data[PMAX]; data[0] = 0;
    if (W->hidden[0]) { ustrcpy(data, W->hidden, 1024); ustrcat(data, "&", 1024); }
    ustrcat(data, W->form_name, 1024); ustrcat(data, "=", 1024); urlenc(data, 1024, W->field);
    if (W->form_post) {                                     // POST: los datos van en el cuerpo
        go(act, 1);
        ustrcpy(W->post, data, PMAX); W->postlen = ustrlen(W->post);
    } else { ustrcat(act, "?", UMAX); ustrcat(act, data, UMAX); go(act, 1); }
}
static void start_edit(void) { W->editing = 1; W->url[0] = 0; W->urllen = 0; W->field_focus = 0; W->ucaret = 0; W->usel = 0; ac_clear(); }
// Clic en la barra: se puede editar la dirección actual (seleccionada entera, como en Chrome)
static void start_edit_keep(void) {
    W->editing = 1; W->field_focus = 0;
    if (W->nhist && !W->home) ustrcpy(W->url, W->hist[W->nhist - 1], UMAX); else W->url[0] = 0;
    W->urllen = ustrlen(W->url); W->ucaret = W->urllen; W->usel = W->urllen > 0; ac_clear();
}
static void url_key(int cp, int code) {
    char *b = W->url; int n = W->urllen;
    if (code == K_UP || code == K_DOWN) {                       // elegir una sugerencia
        if (acn) { acsel = code == K_DOWN ? (acsel + 1 >= acn ? 0 : acsel + 1) : (acsel <= 0 ? acn - 1 : acsel - 1); }
        return;
    }
    if (ac_comp[0] && (code == K_RIGHT || code == 107)) {        // aceptar lo completado
        ustrcpy(b, W->url, UMAX); char full[UMAX]; ustrcpy(full, acl[0].url, UMAX); ustrcpy(b, full, UMAX);
        W->urllen = ustrlen(b); W->ucaret = W->urllen; W->usel = 0; ac_supp = 1; ac_update(); return;
    }
    if (ac_comp[0] && (code == K_BACKSPACE || code == 111)) { ac_comp[0] = 0; ac_supp = 1; return; }   // como Chrome: borra solo lo sugerido
    if (code == K_BACKSPACE || code == 111) ac_supp = 1; else if (cp >= 32) ac_supp = 0;
    if (W->usel && (code == K_BACKSPACE || code == 111 || cp >= 32)) { b[0] = 0; n = 0; W->ucaret = 0; W->usel = 0; if (code == K_BACKSPACE || code == 111) { W->urllen = 0; return; } }
    W->usel = 0;
    int c = W->ucaret; if (c > n) c = n;
    if (code == K_LEFT) { if (c > 0) { c--; while (c > 0 && ((u8)b[c] & 0xC0) == 0x80) c--; } }
    else if (code == K_RIGHT) { if (c < n) { c++; while (c < n && ((u8)b[c] & 0xC0) == 0x80) c++; } }
    else if (code == 102) c = 0;                              // Inicio
    else if (code == 107) c = n;                              // Fin
    else if (code == K_BACKSPACE) { if (c > 0) { int a = c - 1; while (a > 0 && ((u8)b[a] & 0xC0) == 0x80) a--; for (int i = c; i <= n; i++) b[a + i - c] = b[i]; n -= c - a; c = a; } }
    else if (code == 111) { if (c < n) { int e = c + 1; while (e < n && ((u8)b[e] & 0xC0) == 0x80) e++; for (int i = e; i <= n; i++) b[c + i - e] = b[i]; n -= e - c; } }   // Supr
    else if (cp >= 32) {
        char u[4]; int l = 0; if (cp < 0x80) u[l++] = (char)cp; else if (cp < 0x800) { u[l++] = (char)(0xC0 | cp >> 6); u[l++] = (char)(0x80 | (cp & 63)); } else { u[l++] = (char)(0xE0 | cp >> 12); u[l++] = (char)(0x80 | ((cp >> 6) & 63)); u[l++] = (char)(0x80 | (cp & 63)); }
        if (n + l < 290) { for (int i = n; i >= c; i--) b[i + l] = b[i]; for (int i = 0; i < l; i++) b[c + i] = u[i]; n += l; c += l; }
    }
    b[n] = 0; W->urllen = n; W->ucaret = c;
    ac_update();
}

static void find_go(int dir) {
    float yy; int c;
    if (rp_find(findq, dir, &c, &yy)) { W->scroll = (int)yy - W->vh / 3; clamp_scroll(); }
    findn = c; wdamage();
}
static void webi_key(struct win *w, int cp, int code) {
    if (code == 64 && !finding) { start_edit(); wdamage(); return; }       // F6: a la barra de direcciones (como Chrome)
    if (!W) return;
    if (finding) {                                              // escribiendo lo que se busca en la página
        extern int ui_shift;
        if (code == K_ESC) { finding = 0; rp_find_clear(); }
        else if (code == K_ENTER) find_go(ui_shift ? -1 : 1);
        else if (code == K_BACKSPACE) { utf8_backspace(findq, &findl); find_go(0); }
        else if (cp >= 32) { utf8_put(findq, &findl, 60, cp); find_go(0); }
        damage_win(w); return;
    }
    if (RM && rm_focus >= 0 && !W->editing) {
        struct fval *f = fv_get(rm_focus, 1);
        int nid = J.active && J.ready ? node_nid(rm_focus) : 0;
        if (f && nid) {                                   // campo de una página con JavaScript: la tecla también es para ella
            char old[256]; int ol = f->len; mcpy(old, f->v, sizeof old);
            char kb[8]; const char *key = 0; int ta = R.n[rm_focus].tag == T_TEXTAREA;
            if (code == K_ENTER) { key = "Enter"; if (ta) utf8_put(f->v, &f->len, 250, '\n'); }
            else if (code == K_ESC) key = "Escape";
            else if (code == K_BACKSPACE) { key = "Backspace"; utf8_backspace(f->v, &f->len); }
            else if (cp >= 32) { int l = 0; if (cp < 0x80) kb[l++] = (char)cp; else if (cp < 0x800) { kb[l++] = (char)(0xC0 | cp >> 6); kb[l++] = (char)(0x80 | (cp & 63)); } else { kb[l++] = (char)(0xE0 | cp >> 12); kb[l++] = (char)(0x80 | ((cp >> 6) & 63)); kb[l++] = (char)(0x80 | (cp & 63)); } kb[l] = 0; key = kb; utf8_put(f->v, &f->len, 250, cp); }
            if (key) {
                int r = bjs_key(nid, key, (code == K_ESC || (code == K_ENTER && !ta)) ? 0 : f->v);
                if (r == 1) { mcpy(f->v, old, sizeof old); f->len = ol; }          // la página ha cancelado la tecla
                if (code == K_ESC) rm_set_focus(-1);
                J.relayout = 1; J.last_layout = 0; damage_win(w); return;
            }
        }
        if (f) {
            if (code == K_ENTER) { if (R.n[rm_focus].tag == T_TEXTAREA) utf8_put(f->v, &f->len, 250, '\n'); else rm_submit(rm_focus, -1); }
            else if (code == K_ESC) rm_set_focus(-1);
            else if (code == K_BACKSPACE) utf8_backspace(f->v, &f->len);
            else if (cp >= 32) utf8_put(f->v, &f->len, 250, cp);
            damage_win(w); return;
        }
    }
    if (js_fs && code == K_ESC && !W->editing) { bjs_exit_fs(); J.relayout = 1; J.last_layout = 0; damage_win(w); return; }   // salir de la pantalla completa
    if (W->editing && code != K_ENTER && code != K_ESC) { url_key(cp, code); damage_win(w); return; }
    if (W->editing || W->field_focus) {
        char *b = W->editing ? W->url : W->field; int *len = W->editing ? &W->urllen : &W->fieldlen;
        int max = W->editing ? 290 : 110;
        if (code == K_ENTER) { if (W->editing) { char u[UMAX]; ac_target(u); ac_clear(); go(u, 1); } else submit_field(); }
        else if (code == K_ESC) {
            W->editing = 0; W->field_focus = 0; ac_clear();
            if (W->nhist) { ustrcpy(W->url, W->hist[W->nhist - 1], UMAX); W->urllen = ustrlen(W->url); }
        }
        else if (code == K_BACKSPACE) utf8_backspace(b, len);
        else if (cp >= 32) utf8_put(b, len, max, cp);
        damage_win(w); return;
    }
    int vh = W->vh - TOOL_H;
    if (code == K_DOWN) { smooth_by(96); return; }
    else if (code == K_UP) { smooth_by(-96); return; }
    else if (code == 109 || code == 57) { smooth_by(vh - 60); return; }
    else if (code == 104) { smooth_by(-(vh - 60)); return; }
    else if (code == 102) W->scroll = 0;
    else if (code == 107) W->scroll = 1 << 30;
    else if (code == K_BACKSPACE) { back(); return; }
    else if (cp >= 32) { start_edit(); url_key(cp, 0); }
    clamp_scroll(); damage_win(w);
}
static int hit_item(int x, int y) {
    int py = y + W->scroll;
    for (int i = first_visible(py - 60); i < W->nit; i++) {
        struct item *t = &W->it[i];
        if (t->y > py + 40) break;              // margen: viñetas e iconos van algo más abajo que su texto
        if (x >= t->x - 2 && x < t->x + t->w + 2 && py >= t->y && py < t->y + t->h) return i;
    }
    return -1;
}
static void webi_click(struct win *w, int x, int y) {
    if (!W) return;
    if (KC.ask) {                                                    // botones del «¿Guardar la contraseña?»
        int kw = 420, kx = w->w - kw - 16, ky = TOOL_H + 8 + (finding ? 52 : 0);
        if (x >= kx && x < kx + kw && y >= ky && y < ky + 132) {
            if (y >= ky + 88 && y < ky + 120) {
                if (x >= kx + kw - 118 && x < kx + kw - 18) { keys_put(KC.host, KC.user, KC.pass); kc_wipe(); set_status("Contraseña guardada"); }
                else if (x >= kx + kw - 226 && x < kx + kw - 126) kc_wipe();
                else if (KC.ask == 1 && x >= kx + 18 && x < kx + 108) { keys_set_never(KC.host); kc_wipe(); }
            }
            damage_win(w); return;
        }
    }
    if (con_panel && !(y < TOOL_H && x >= st_x0 && x < st_x1)) { con_panel = 0; wdamage(); if (y >= TOOL_H) return; }
    if (cert_panel && !(y < TOOL_H && x >= 126 && x < 158)) { cert_panel = 0; wdamage(); if (y >= TOOL_H) return; }
    { int ah = ac_hit(x, y); if (ah >= 0) { char u[UMAX]; ustrcpy(u, acl[ah].url, UMAX); ac_clear(); go(u, 1); damage_win(w); return; } }
    if (y < TOOL_H) {
        int outw = W->nout >= 3 && !W->home ? 78 : 0, rdw = W->can_read && !W->home ? 86 : 0, smw = W->words >= 120 && !W->home ? 96 : 0;
        int bw = W->width - 118 - 12 - (outw ? outw + 8 : 0) - (rdw ? rdw + 8 : 0) - (smw ? smw + 8 : 0);
        int sx = 118 + bw + 8 + (rdw ? rdw + 8 : 0) + (outw ? outw + 8 : 0);
        if (x >= 10 && x < 42) back();
        else if (x >= 44 && x < 76) forward();
        else if (x >= 78 && x < 110) {
            if (W->lstate != L_IDLE) { stop_load(); set_status("Detenida"); }
            else if (W->nhist) { char u[UMAX]; ustrcpy(u, W->hist[W->nhist - 1], UMAX); go(u, 0); }
        }
        else if (rdw && x >= 118 + bw + 8 && x < 118 + bw + 8 + rdw) {       // alternar modo lectura
            W->reader = !W->reader;
            if (W->raw_body) { char t[120]; ustrcpy(t, W->title, 120); layout_page(W->raw_body, W->raw_bl, W->raw_plain); if (!W->title[0]) ustrcpy(W->title, t, 120); }
        }
        else if (smw && x >= sx) { if (W->nsum < 0) build_summary(); W->show_sum = !W->show_sum; }
        else if (outw && x >= 118 + bw + 8 + (rdw ? rdw + 8 : 0)) W->show_out = !W->show_out;
        else if (x >= 126 && x < 158 && !W->editing && !W->home && W->secure_page && page_cert.parsed) { cert_panel = !cert_panel; wdamage(); }   // candado: panel del certificado
        else if (st_x0 >= 0 && x >= st_x0 && x < st_x1 && !W->editing) { con_panel = !con_panel; wdamage(); }   // «JS ... · errores»: consola
        else if (x >= 118 && !W->editing) start_edit_keep();
        else if (x >= 118 && W->editing) W->usel = 0;
        damage_win(w); return;
    }
    if (W->home) {
        int h = home_hit(x, y);
        if (h == 999) { if (!W->editing) start_edit(); }
        else if (h >= 1000) go(tiles[h - 1000].url, 1);
        else W->editing = 0;
        damage_win(w); return;
    }
    if (W->editing) { W->editing = 0; if (W->nhist) { ustrcpy(W->url, W->hist[W->nhist - 1], UMAX); W->urllen = ustrlen(W->url); } }
    if (W->show_out && W->nout && x >= 12 && x < 252 && y >= TOOL_H + 12) {   // índice
        int i = (y - TOOL_H - 12 - 44) / 28;
        if (i >= 0 && i < W->nout) { W->scroll = W->out[i].y - TOOL_H - 24; clamp_scroll(); }
        damage_win(w); return;
    }
    if (RM) {
        if (dd_click(x, y)) return;
        int node = -1; int l = rp_hit(x, y - TOOL_H, W->scroll, &node);
        int js_done = 0;
        if (J.active && J.ready && vbar_click(x, y - TOOL_H)) { damage_win(w); return; }   // controles de Bega del vídeo
        if (J.active && J.ready) {                                      // el ratón, para el JavaScript de la página
            int jn = js_node_at2(x, y - TOOL_H, l);
            if (jn >= 0) {
                int cid = 0; if (l >= 0) { const char *hr = W->hrefs + W->link_off[l]; if (pfx(hr, "bega-click:")) for (const char *q = hr + 11; *q >= '0' && *q <= '9'; q++) cid = cid * 10 + *q - '0'; }
                int r = bjs_pointer("click", jb_nid[jn], x, y - TOOL_H, cid);
                J.relayout = 1; J.last_layout = 0;
                if (r == 1 || (r == 2 && l >= 0)) { if (field_editable(node)) rm_set_focus(node); damage_win(w); return; }   // como en Chrome: aunque la página cancele el clic, el campo recibe el foco
                if (r) js_done = 1;
            }
        }
        if (node >= 0 && R.n[node].tag == T_SELECT && !rh_attr(node, "disabled")) { dd_open(node, x, y); damage_win(w); return; }
        if (node >= 0 && R.n[node].tag == T_INPUT && !rh_attr(node, "disabled")) {
            const char *ty = rh_attr(node, "type");
            if (ty && (ty[0] == 'c' || ty[0] == 'r')) {                    // casilla / opción
                if (ty[0] == 'c') set_checked(node, !web_checked(node));
                else {                                                     // las demás del mismo grupo se apagan
                    const char *nm = rh_attr(node, "name");
                    if (nm) for (int k = 0; k < R.nn; k++) if (k != node && R.n[k].type == N_ELEM && R.n[k].tag == T_INPUT) { const char *t2 = rh_attr(k, "type"), *n2 = rh_attr(k, "name"); if (t2 && t2[0] == 'r' && n2 && !ustrcmp_(n2, nm) && web_checked(k)) set_checked(k, 0); }
                    set_checked(node, 1);
                }
                if (rc_has_hover) rm_relayout(1); else rp_build();
                damage_win(w); return;
            }
        }
        if (node >= 0 && (R.n[node].tag == T_VIDEO || R.n[node].tag == T_AUDIO)) {
            // vídeos que lleva la propia página (streaming, MediaSource): el clic es para su JavaScript
            char vu[UMAX]; int own = !is_mse_node(node) && vid_src(node, vu);
            if (js_done && !own) { damage_win(w); return; }                // el reproductor de la página ya lo ha recibido
            if (own || l < 0) { if (own || is_mse_node(node)) vid_click(node); damage_win(w); return; }
        }
        rm_set_focus(field_editable(node) ? node : -1);
        if (node >= 0 && R.n[node].tag == T_INPUT && rh_attr(node, "type") && (rh_attr(node, "type")[0] == 's' || rh_attr(node, "type")[0] == 'i') && l < 0) rm_submit(node, node);
        if (l >= 0) {
            const char *href = W->hrefs + W->link_off[l];
            if (pfx(href, "bega-open:")) { int id = 0; for (const char *q = href + 10; *q >= '0' && *q <= '9'; q++) id = id * 10 + *q - '0'; open_req = id; damage_win(w); return; }   // «Abrir» de una descarga
            if (pfx(href, "bega-click:")) { int id = 0; for (const char *q = href + 11; *q >= '0' && *q <= '9'; q++) id = id * 10 + *q - '0';
                bjs_click(id); J.relayout = 1; J.last_layout = 0; damage_win(w); return; }
            if (pfx(href, "bega-submit:")) { int nd = 0; for (const char *q = href + 12; *q >= '0' && *q <= '9'; q++) nd = nd * 10 + *q - '0'; rm_submit(nd, nd); damage_win(w); return; }
            if (href[0] == '#') {                                  // ancla dentro de la página
                int tgt = -1; for (int k = 0; k < R.nn && tgt < 0; k++) { const char *id = rh_attr(k, "id"); if (!id) id = R.n[k].tag == T_A ? rh_attr(k, "name") : 0; if (id && !ustrcmp_(id, href + 1)) tgt = k; }
                float yy = 0; if (tgt >= 0) for (int p = tgt; p >= 0 && p != R.root; p = R.n[p].parent) yy += R.n[p].y;
                W->scroll = (int)yy; clamp_scroll(); damage_win(w); return;
            }
            char abs[UMAX]; resolve_href(href, abs); go(abs, 1);
        }
        damage_win(w); return;
    }
    int i = hit_item(x, y);
    W->field_focus = i >= 0 && W->it[i].kind == IT_FIELD;
    if (i >= 0 && W->it[i].link >= 0) {
        char abs[UMAX]; const char *href = W->hrefs + W->link_off[W->it[i].link];
        if (pfx(href, "bega-open:")) { int id = 0; for (const char *q = href + 10; *q >= '0' && *q <= '9'; q++) id = id * 10 + *q - '0'; open_req = id; damage_win(w); return; }
        if (pfx(href, "bega-click:")) {                           // elemento con JavaScript: se lo decimos a la página
            int id = 0; for (const char *q = href + 11; *q >= '0' && *q <= '9'; q++) id = id * 10 + *q - '0';
            bjs_click(id); J.relayout = 1; J.last_layout = 0; damage_win(w); return;
        }
        if (href[0] == '#') { W->scroll = 0; damage_win(w); return; }
        resolve_href(href, abs); go(abs, 1);
    }
    damage_win(w);
}

// ---- Lo que hay bajo el ratón: cajas que se desplazan, :hover y desplegables ----
#define S(x_) (&R.cs[R.n[x_].st])
static int mouse_x = -1, mouse_y = -1, hover_node = -1; static u64 hover_t;
// ---- Controles de Bega para los vídeos por streaming (por si los de la web no se ven) ----
// Al pasar el ratón por encima de un vídeo MSE (YouTube...), abajo aparece una barra: reproducir/pausa,
// tiempo, barra de progreso (se puede pulsar para saltar) y pantalla completa. Todo se le pide al
// JavaScript de la página (video.play(), currentTime...), así la web se entera y pide los datos que falten.
static int vbar_on, vbar_x, vbar_y, vbar_w, vbar_h;     // rectángulo del vídeo en la ventana (sin la barra de herramientas)
#define VBAR_H 44
static void vbar_draw(Surf *s, int x, int vy0) {
    if (!vbar_on || !M.on) return;
    int bx = x + vbar_x, by = vy0 + vbar_y + vbar_h - VBAR_H, bw = vbar_w;
    for (int i = 0; i < VBAR_H; i++) rrect(s, bx, by + i, bw, 1, 0, 0x000000, 40 + i * 140 / VBAR_H);
    double o[10]; web_media_state(o);
    int paused = o[1] > 0, cx = bx + 14, cy = by + VBAR_H / 2 + 2;
    if (paused) { for (int k = 0; k < 14; k++) { int h = 16 - k * 16 / 14; fill(s, cx + k, cy - h / 2, 1, h, 0xFFFFFF); } }
    else { fill(s, cx + 1, cy - 8, 5, 16, 0xFFFFFF); fill(s, cx + 10, cy - 8, 5, 16, 0xFFFFFF); }
    char b[48], nb[16]; int a = (int)o[0], z = (int)o[6]; b[0] = 0;
    ustrcat(b, itoa_u(nb, (u64)(a / 60)), 48); ustrcat(b, a % 60 < 10 ? ":0" : ":", 48); ustrcat(b, itoa_u(nb, (u64)(a % 60)), 48);
    if (z > 0 && z < 2000000) { ustrcat(b, " / ", 48); ustrcat(b, itoa_u(nb, (u64)(z / 60)), 48); ustrcat(b, z % 60 < 10 ? ":0" : ":", 48); ustrcat(b, itoa_u(nb, (u64)(z % 60)), 48); }
    text(s, &F16, cx + 28, cy - 9, b, 0xFFFFFF);
    int p0 = cx + 36 + text_w(&F16, b) + 12, p1 = bx + bw - 54;
    if (p1 - p0 > 40 && z > 0) {
        rrect(s, p0, cy - 2, p1 - p0, 4, 2, 0xFFFFFF, 90);
        int f = (int)((long)(p1 - p0) * (a > z ? z : a) / z);
        rrect(s, p0, cy - 2, f > 2 ? f : 2, 4, 2, 0xFF0033, 255);
        rrect(s, p0 + f - 6, cy - 6, 12, 12, 6, 0xFF0033, 255);
    }
    int fx = bx + bw - 36;                                           // pantalla completa: cuatro esquinas
    fill(s, fx, cy - 8, 6, 2, 0xFFFFFF); fill(s, fx, cy - 8, 2, 6, 0xFFFFFF); fill(s, fx + 12, cy - 8, 6, 2, 0xFFFFFF); fill(s, fx + 16, cy - 8, 2, 6, 0xFFFFFF);
    fill(s, fx, cy + 6, 6, 2, 0xFFFFFF); fill(s, fx, cy + 2, 2, 6, 0xFFFFFF); fill(s, fx + 12, cy + 6, 6, 2, 0xFFFFFF); fill(s, fx + 16, cy + 2, 2, 6, 0xFFFFFF);
}
static void vbar_hover(int x, int y) {                // y sin la barra de herramientas
    int on = 0;
    if (M.on) {
        int nd = M.node; if (nd < 0 || nd >= R.nn || !is_mse_node(nd)) { nd = -1; for (int i = 0; i < R.nn; i++) if (is_mse_node(i)) { nd = i; break; } M.node = nd; }
        int rx, ry, rw, rh;
        if (nd >= 0 && web_node_rect(nd, &rx, &ry, &rw, &rh) && rw > 160 && rh > 90 && x >= rx && x < rx + rw && y >= ry && y < ry + rh) { on = 1; vbar_x = rx; vbar_y = ry; vbar_w = rw; vbar_h = rh; }
    }
    if (on != vbar_on && W && W->w) { vbar_on = on; damage(W->w->x + vbar_x, W->w->y + 38 + TOOL_H + vbar_y + vbar_h - VBAR_H - 2, vbar_w + 2, VBAR_H + 4); }
    vbar_on = on;
}
static int vbar_click(int x, int y) {                 // 1 si el clic era de la barra
    if (!vbar_on || !M.on || y < vbar_y + vbar_h - VBAR_H || y >= vbar_y + vbar_h || x < vbar_x || x >= vbar_x + vbar_w) return 0;
    char o[64]; int cx = vbar_x + 14;
    const char *pick = "(document.querySelector('video[src^=\"blob:bega-mse\"]')||document.querySelector('video'))";
    char js[600];
    if (x < cx + 24) { ustrcpy(js, "(function(v){if(!v)return;if(v.paused)v.play();else v.pause();})", 600); ustrcat(js, "(", 600); ustrcat(js, pick, 600); ustrcat(js, ")", 600); }
    else if (x >= vbar_x + vbar_w - 44) { ustrcpy(js, "(function(v){if(!v)return;if(document.fullscreenElement){document.exitFullscreen();return;}var p=v.closest('.html5-video-player')||v.parentNode;(p||v).requestFullscreen();})(", 600); ustrcat(js, pick, 600); ustrcat(js, ")", 600); }
    else {                                             // saltar en la barra de progreso
        double st[10]; web_media_state(st); int z = (int)st[6]; if (z <= 0) return 1;
        char b[48], nb[16]; int a = (int)st[0]; b[0] = 0;
        ustrcat(b, itoa_u(nb, (u64)(a / 60)), 48); ustrcat(b, a % 60 < 10 ? ":0" : ":", 48); ustrcat(b, itoa_u(nb, (u64)(a % 60)), 48);
        ustrcat(b, " / ", 48); ustrcat(b, itoa_u(nb, (u64)(z / 60)), 48); ustrcat(b, z % 60 < 10 ? ":0" : ":", 48); ustrcat(b, itoa_u(nb, (u64)(z % 60)), 48);
        int p0 = cx + 36 + text_w(&F16, b) + 12, p1 = vbar_x + vbar_w - 54; if (p1 <= p0) return 1;
        int t = (int)((long)z * (x - p0) / (p1 - p0)); if (t < 0) t = 0; if (t > z - 1) t = z - 1;
        ustrcpy(js, "(function(v){if(v)v.currentTime=", 600); ustrcat(js, itoa_u(nb, (u64)t), 600); ustrcat(js, ";})(", 600); ustrcat(js, pick, 600); ustrcat(js, ")", 600);
    }
    bjs_page_eval(js, o, sizeof o); J.relayout = 1; J.last_layout = 0; wdamage();
    return 1;
}

static void node_abs(int n, float *ax, float *ay) {           // posición en la página
    float x = 0, y = 0;
    for (int p = n; p >= 0; p = R.n[p].parent) { x += R.n[p].x; y += R.n[p].y; int q = R.n[p].parent; if (q >= 0 && R.n[q].st >= 0 && S(q)->ovf == O_SCROLL) y -= R.n[q].scy; }
    *ax = x; *ay = y;
}
static int node_at_r(int n, float ox, float oy, float px, float py) {
    struct rnode *r = &R.n[n];
    if (r->type != N_ELEM || r->st < 0) return -1;
    const struct cstyle *s = S(n);
    if (s->display == D_NONE || (r->flags & NF_FIXED)) return -1;
    float x = ox + r->x, y = oy + r->y;
    int inside = px >= x && px < x + r->w && py >= y && py < y + r->h;
    if (s->ovf && !inside) return -1;
    float cy = s->ovf == O_SCROLL ? y - r->scy : y;
    int best = -1;
    for (int c = r->first; c >= 0; c = R.n[c].next) { int h = node_at_r(c, x, cy, px, py); if (h >= 0) best = h; }
    if (best >= 0) return best;
    return inside && s->display != D_INLINE ? n : (inside ? n : -1);
}
static int node_at(int px, int py) { if (!RM || R.html < 0) return -1; return node_at_r(R.html, 0, 0, (float)px, (float)py); }
static float content_bottom(int n) {
    float m = 0;
    for (int c = R.n[n].first; c >= 0; c = R.n[c].next) if (R.n[c].type == N_ELEM && R.n[c].st >= 0 && S(c)->display != D_NONE && !(R.n[c].flags & NF_ABS)) { float b = R.n[c].y + R.n[c].h; if (b > m) m = b; }
    for (int f = R.n[n].ffirst; f >= 0; f = R.fr[f].next) { float b = R.fr[f].y + R.fr[f].h; if (b > m) m = b; }
    return m;
}
static int box_scroll(int d) {                                 // rueda sobre una caja con overflow: auto
    if (!RM || mouse_y < TOOL_H) return 0;
    int n = node_at(mouse_x, mouse_y - TOOL_H + W->scroll);
    for (; n >= 0 && n != R.body && n != R.html; n = R.n[n].parent) {
        if (R.n[n].st < 0 || S(n)->ovf != O_SCROLL) continue;
        const struct cstyle *s = S(n);
        float pb = rc_lenv(&s->p[2], R.n[n].w);
        float maxs = content_bottom(n) + pb - R.n[n].h; if (maxs < 1) continue;
        float ns = R.n[n].scy + d; if (ns < 0) ns = 0; if (ns > maxs) ns = maxs;
        if (ns == R.n[n].scy) continue;                        // ya está al final: que siga la de fuera
        R.n[n].scy = ns; rp_build(); wdamage(); return 1;
    }
    return 0;
}
static void hover_update(void) {                               // :hover de verdad (vuelve a calcular estilos)
    if (!RM || !rc_has_hover || rm_hold || W->home) return;
    int n = mouse_y >= TOOL_H ? node_at(mouse_x, mouse_y - TOOL_H + W->scroll) : -1;
    while (n >= 0 && (R.n[n].flags & NF_PSEUDO)) n = R.n[n].parent;
    if (hover_node >= R.nn) hover_node = -1;
    if (n == hover_node) return;
    u64 now = bega_time() / 1000000; if (now - hover_t < 40) return;
    hover_t = now;
    for (int p = hover_node; p >= 0; p = R.n[p].parent) R.n[p].flags &= (u16)~NF_HOVER;
    for (int p = n; p >= 0; p = R.n[p].parent) R.n[p].flags |= NF_HOVER;
    hover_node = n;
    // guardar los desplazamientos propios de las cajas (la maquetación los conserva en el nodo)
    rm_relayout(1);
}
// Desplegable abierto de un <select>
static int dd_node = -1; static int dd_x, dd_y, dd_n, dd_opts[64], dd_hl = -1;
static void dd_open(int node, int x, int y) { dd_node = node; dd_x = x; dd_y = y; dd_n = select_opts(node, dd_opts, 64); dd_hl = -1; if (!dd_n) dd_node = -1; }
static int dd_w(void) {
    int w = 160;
    for (int i = 0; i < dd_n; i++) { int t = R.n[dd_opts[i]].first; if (t >= 0 && R.n[t].type == N_TEXT) { char b[120]; int l = R.n[t].tlen < 119 ? R.n[t].tlen : 119; mcpy(b, R.sp + R.n[t].text, l); b[l] = 0; int tw = text_w(&F16, b) + 32; if (tw > w) w = tw; } }
    return w > 460 ? 460 : w;
}
static void dd_geom(int *x, int *y, int *w, int *h) {
    *w = dd_w(); *h = dd_n * 28 + 8; if (*h > 28 * 14 + 8) *h = 28 * 14 + 8;
    *x = dd_x; *y = dd_y + 6;
    if (*x + *w > W->width - 8) *x = W->width - 8 - *w; if (*x < 4) *x = 4;
    if (*y + *h > W->vh - 8) *y = dd_y - *h - 24; if (*y < TOOL_H) *y = TOOL_H;
}
static void dd_draw(Surf *s, int ox, int oy) {
    if (dd_node < 0) return;
    int x, y, w, h; dd_geom(&x, &y, &w, &h); x += ox; y += oy;
    shadow(s, x, y, w, h, 10, 18, 90);
    rrect(s, x, y, w, h, 10, 0xFFFFFF, 255); rrect_line(s, x, y, w, h, 10, 0xC4C7C5, 255);
    int cur = web_select_opt(dd_node);
    for (int i = 0; i < dd_n && i < 14; i++) {
        int iy = y + 4 + i * 28;
        if (i == dd_hl) rrect(s, x + 4, iy, w - 8, 28, 6, 0xE8F0FE, 255);
        int t = R.n[dd_opts[i]].first; char b[120]; b[0] = 0;
        if (t >= 0 && R.n[t].type == N_TEXT) { int l = R.n[t].tlen < 119 ? R.n[t].tlen : 119; mcpy(b, R.sp + R.n[t].text, l); b[l] = 0; }
        char *bb = b; while (*bb == ' ' || *bb == '\n' || *bb == '\t') bb++;
        if (dd_opts[i] == cur) rrect(s, x + 10, iy + 11, 6, 6, 3, 0x0B57D0, 255);
        text(s, &F16, x + 24, iy + 5, bb, dd_opts[i] == cur ? 0x0B57D0 : 0x202124);
    }
}
static int dd_click(int px, int py) {                          // 1 si el clic era del desplegable
    if (dd_node < 0) return 0;
    int x, y, w, h; dd_geom(&x, &y, &w, &h);
    if (px >= x && px < x + w && py >= y && py < y + h) { int i = (py - y - 4) / 28; if (i >= 0 && i < dd_n) { set_select(dd_node, dd_opts[i]); if (rc_has_hover) rm_relayout(1); else rp_build(); } }
    dd_node = -1; wdamage(); return 1;
}
static void webi_hover(struct win *w, int x, int y) {
    if (!W) return;
    mouse_x = x; mouse_y = y;
    if (dd_node >= 0) { int dx, dy, dw, dh; dd_geom(&dx, &dy, &dw, &dh); int hl = x >= dx && x < dx + dw && y >= dy + 4 ? (y - dy - 4) / 28 : -1; if (hl >= dd_n) hl = -1; if (hl != dd_hl) { dd_hl = hl; wdamage(); } return; }
    if (RM && !W->home) hover_update();
    if (RM && !W->home && y >= TOOL_H) vbar_hover(x, y - TOOL_H);
    if (RM && !W->home && J.active && J.ready && y >= TOOL_H) {            // mousemove para la página (como mucho ~12 veces por segundo)
        static u64 last_mv; static int last_n = -2; u64 t = bega_time() / 1000000;
        int jn = js_node_at(x, y - TOOL_H);
        if (jn != last_n || t - last_mv > 80) {
            if (jn >= 0) bjs_pointer("move", jb_nid[jn], x, y - TOOL_H, 0); else if (last_n >= 0) bjs_pointer("leave", 0, x, y - TOOL_H, 0);
            last_n = jn; last_mv = t; if (bjs_dirty()) J.relayout = 1;
        }
    }
    int l;
    if (W->home) l = y >= TOOL_H ? home_hit(x, y) : -1;
    else if (RM) { int nd; l = y >= TOOL_H && !rm_hold ? rp_hit(x, y - TOOL_H, W->scroll, &nd) : -1; }
    else { int i = y >= TOOL_H ? hit_item(x, y) : -1; l = i >= 0 ? W->it[i].link : -1; }
    if (l != W->hover) {
        W->hover = l;
        damage(w->x, w->y + 38 + TOOL_H, w->w, w->h - 38 - TOOL_H);
    }
}
// Para Mei: abrir una dirección o una búsqueda en Bega Web
static bega_lock_t WL;
void web_goto(const char *u) { extern void win_open(int a); win_open(APP_WEB); bega_lock(&WL); if (W) { go(u, 1); W->editing = 0; } bega_unlock(&WL); }
void civil_date(i64 days, char *out, int max) {           // días desde 1970 -> "12/03/2027"
    i64 z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    i64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    i64 mp = (5 * doy + 2) / 153; int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9), y = (int)(yoe + era * 400 + (m <= 2));
    char n[12]; out[0] = 0; if (d < 10) ustrcat(out, "0", max); ustrcat(out, itoa_u(n, (u64)d), max); ustrcat(out, m < 10 ? "/0" : "/", max);
    ustrcat(out, itoa_u(n, (u64)m), max); ustrcat(out, "/", max); ustrcat(out, itoa_u(n, (u64)y), max);
}
int web_copy(char *out, int max) { if (!W || W->home || !W->url[0]) return 0; ustrcpy(out, W->url, max); return ustrlen(out); }   // Ctrl+C: la dirección


// ================= El motor del navegador, en su propio hilo =================
// Todo lo del navegador (cargar, JavaScript, maquetar, imágenes, vídeo) lo hace este hilo con el
// cerrojo WL. La interfaz solo lo toma un momento para dibujar o pasarle el ratón y el teclado;
// si el motor está ocupado (un script largo, una maquetación grande), la interfaz enseña la última
// imagen de la página y guarda los clics y las teclas para dárselos en cuanto termine. Así el ratón,
// las ventanas y las animaciones van fluidos aunque la web sea pesada.
static volatile int eng_started, eng_busy, eng_pending_fs = -1;
static struct { int kind, a, b, c; } EQ[256]; static volatile int eq_h, eq_t;   // clics, teclas y rueda pendientes
static void eq_push(int k, int a, int b, int c) { int n = (eq_t + 1) % 256; if (n == eq_h) return; EQ[eq_t].kind = k; EQ[eq_t].a = a; EQ[eq_t].b = b; EQ[eq_t].c = c; eq_t = n; }
static void eq_run(void) {
    while (eq_h != eq_t) {
        int k = EQ[eq_h].kind, a = EQ[eq_h].a, b = EQ[eq_h].b, c = EQ[eq_h].c; eq_h = (eq_h + 1) % 256;
        if (!W || !W->w) continue;
        if (k == 1) webi_click(W->w, a, b); else if (k == 2) webi_key(W->w, a, b); else if (k == 3) webi_scroll(W->w, a);
        (void)c;
    }
}
static void eng_main(void) {
    for (;;) {
        bega_lock(&WL);
        eq_run();
        int b = W ? webi_poll() : 0;
        bega_unlock(&WL);
        eng_busy = b;
        if (b) bega_sleep(1); else bega_sleep(5);
    }
}
static void eng_start(void) {
    if (eng_started) return;
    char *st = ui_alloc(8 << 20);                       // QuickJS y la recursión de WebAssembly usan bastante pila
    if (st && bega_thread(eng_main, st + (8 << 20)) == 0) eng_started = 1;
}
void win_fullscreen(int app, int on);
int web_poll(void) {
    if (!eng_started) { if (!W) return 0; eng_start(); if (!eng_started) { int r = 0; bega_lock(&WL); r = webi_poll(); bega_unlock(&WL); return r; } }
    if (js_fs_req >= 0) { int v = js_fs_req; js_fs_req = -1; win_fullscreen(APP_WEB, v); }   // pantalla completa (lo pide el motor)
    if (open_req >= 0) { int v = open_req; open_req = -1; file_open_node(v); }               // abrir una descarga (en el Visor, Fotos...)
    return eng_busy;
}
// Última imagen de la página, para cuando el motor está ocupado
static u32 *pc_px; static int pc_w, pc_h, pc_ok;
void web_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    int cx0 = s->cx0 > x ? s->cx0 : x, cy0 = s->cy0 > y ? s->cy0 : y, cx1 = s->cx1 < x + ww ? s->cx1 : x + ww, cy1 = s->cy1 < y + hh ? s->cy1 : y + hh;
    if (bega_trylock(&WL)) {
        webi_draw(w, s, x, y, ww, hh);
        bega_unlock(&WL);
        if (!pc_px) pc_px = ui_alloc((u64)s->w * s->h * 4);
        if (pc_px) {
            if (pc_w != ww || pc_h != hh) { pc_w = ww; pc_h = hh; pc_ok = 0; }
            for (int yy = cy0; yy < cy1; yy++) { u32 *src = s->px + (long)yy * s->stride, *dst = pc_px + (long)(yy - y) * ww; for (int xx = cx0; xx < cx1; xx++) dst[xx - x] = src[xx]; }
            if (cx0 <= x && cy0 <= y && cx1 >= x + ww && cy1 >= y + hh) pc_ok = 1;   // tenemos la ventana entera
        }
        return;
    }
    // el motor está trabajando: la última imagen (y vuelta a intentarlo en el siguiente fotograma)
    if (pc_px && pc_w == ww && pc_h == hh) {
        for (int yy = cy0; yy < cy1; yy++) { u32 *dst = s->px + (long)yy * s->stride, *src = pc_px + (long)(yy - y) * ww; for (int xx = cx0; xx < cx1; xx++) dst[xx] = src[xx - x]; }
    } else fill(s, x, y, ww, hh, 0x1A1A1D);
    if (w) damage(cx0, cy0, cx1 - cx0, cy1 - cy0);
}
// si el motor está ocupado, a la cola; si no, primero lo que esperaba en la cola (en orden) y luego esto:
// así las teclas nunca se adelantan unas a otras (antes «https://» podía salir «https/ww/»)
void web_click(struct win *w, int x, int y) { if (bega_trylock(&WL)) { eq_run(); webi_click(w, x, y); bega_unlock(&WL); } else eq_push(1, x, y, 0); }
void web_key(struct win *w, int cp, int code) { if (bega_trylock(&WL)) { eq_run(); webi_key(w, cp, code); bega_unlock(&WL); } else eq_push(2, cp, code, 0); }
void web_scroll(struct win *w, int d) { if (bega_trylock(&WL)) { eq_run(); webi_scroll(w, d); bega_unlock(&WL); } else eq_push(3, d, 0, 0); }
void web_hover(struct win *w, int x, int y) { if (bega_trylock(&WL)) { webi_hover(w, x, y); bega_unlock(&WL); } }
int web_tabs_click(int rx, int maxw) { bega_lock(&WL); int r = webi_tabs_click(rx, maxw); bega_unlock(&WL); return r; }
int web_shortcut(int code) { bega_lock(&WL); int r = webi_shortcut(code); bega_unlock(&WL); return r; }
