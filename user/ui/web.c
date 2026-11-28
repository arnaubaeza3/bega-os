// Bega OS — «Bega Web»: el navegador propio. Creado por Arnau.
//
// Todo está hecho aquí, sin bibliotecas:
//   URL -> DNS (lo resuelve la pila de red del núcleo) -> conexión TCP ->
//   petición HTTP/1.1 -> respuesta (cabeceras, "chunked", redirecciones) ->
//   lectura del HTML -> maquetación (palabras que se reparten en líneas) ->
//   dibujo con las mismas letras Inter del escritorio.
// Nada bloquea: cada fotograma se pregunta a la red "¿hay algo nuevo?", así
// la interfaz sigue a 60 fps mientras carga una página.
// Límites honestos: sin HTTPS (cifrado TLS) todavía, sin imágenes, sin JavaScript
// ni CSS. Para las webs https se ofrece leerlas a través de FrogFind.
#include "ui.h"

#define H_NET H_NET_
#define RAWMAX   (1536 * 1024)      // respuesta HTTP completa
#define POOLMAX  (1536 * 1024)       // texto ya maquetado
#define NITEMS   90000
#define NLINKS   3000
#define HREFMAX  (192 * 1024)
#define TOOL_H   52
#define MARGIN   28

static void mcpy(void *d, const void *s, int n) { u8 *a = d; const u8 *b = s; while (n-- > 0) *a++ = *b++; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b, int n) { for (int i = 0; i < n; i++) if (lower(a[i]) != lower(b[i])) return 0; return 1; }
static int pfx(const char *s, const char *p) { int n = ustrlen(p); return ieq(s, p, n); }
int ustrcmp_(const char *a, const char *b);
static int is_sp(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; }

// ---------------- Estado del navegador ----------------
enum { L_IDLE, L_RESOLVE, L_CONNECT, L_SEND, L_RECV };
enum { IT_TEXT, IT_BULLET, IT_HR, IT_FIELD };
enum { ST_NORMAL, ST_BOLD, ST_H1, ST_H2, ST_H3, ST_PRE, ST_LINK, ST_DIM };
struct item { int x, y, w; u8 kind, style; short h; int link, off, len; };

static struct web {
    char url[300];                  // lo que se ve/edita en la barra
    int urllen, editing;
    char title[120];
    char status[120];
    // carga
    int lstate, sock, redirects; u64 t0;
    char host[80]; int port; char path[400];
    char *raw; int rawlen;
    // página maquetada
    char *pool; int poollen;
    struct item *it; int nit;
    char *hrefs; int hreflen; int link_off[NLINKS]; int nlinks;
    int page_h, scroll, width, vh;
    int hover;
    // formulario (un campo de texto por página, p. ej. el buscador de FrogFind)
    char form_action[300], form_name[40], field[120]; int fieldlen, has_field, field_focus;
    // historial
    char hist[16][300]; int nhist;
    struct win *w;
} *W;

static const char *HOME =
    "<title>Inicio</title><h1>Bega Web</h1>"
    "<p>El navegador propio de Bega OS. Escribe una dirección arriba, o palabras para buscar.</p>"
    "<h2>Para empezar</h2><ul>"
    "<li><a href=\"http://frogfind.com/\">FrogFind</a> <i>- buscador que adapta cualquier web, también las https</i></li>"
    "<li><a href=\"http://68k.news/\">68k.news</a> <i>- noticias de actualidad en formato ligero</i></li>"
    "<li><a href=\"http://info.cern.ch/hypertext/WWW/TheProject.html\">La primera web de la historia</a> <i>- CERN, 1991</i></li>"
    "<li><a href=\"http://neverssl.com/\">NeverSSL</a> <i>- web de prueba sin cifrado</i></li>"
    "</ul><h2>Cómo funciona</h2>"
    "<p>Todo lo hace Bega: el driver de la tarjeta de red, DHCP, DNS, TCP, HTTP y la lectura del HTML. "
    "Las webs se piden sin cifrar (http). El cifrado HTTPS llegará en una versión futura.</p>"
    "<p>Atajos: rueda o flechas para desplazarte, Retroceso para volver atrás, Esc para salir de la barra.</p>";

// ---------------- Maquetación ----------------
static const struct font *fnt(int st) {
    switch (st) { case ST_BOLD: return &B16; case ST_H1: return &B32; case ST_H2: return &B24;
                  case ST_H3: return &B16; case ST_PRE: return &MONO; default: return &F16; }
}
static int line_h(int st) { return st == ST_H1 ? 44 : st == ST_H2 ? 34 : st == ST_PRE ? 18 : 23; }

static struct lay { int x, y, lh, pend_space, left, at_line_start; } L;
static int cur_link = -1;

static void newline(void) {
    if (!L.at_line_start) { L.y += L.lh; }
    L.x = L.left; L.lh = 23; L.at_line_start = 1; L.pend_space = 0;
}
static void vgap(int g) { newline(); if (W->nit) L.y += g; }
static struct item *add_item(int kind, int st, int x, int y, int w, int h) {
    if (W->nit >= NITEMS) return 0;
    struct item *t = &W->it[W->nit++];
    t->kind = (u8)kind; t->style = (u8)st; t->x = x; t->y = y; t->w = w; t->h = (short)h;
    t->link = cur_link; t->off = W->poollen; t->len = 0;
    return t;
}
static void put_word(const char *s, int n, int st) {
    if (n <= 0 || W->poollen + n + 1 >= POOLMAX) return;
    const struct font *f = fnt(st);
    char tmp[256]; if (n > 250) n = 250;
    mcpy(tmp, s, n); tmp[n] = 0;
    int ww = text_w(f, tmp), sp = L.pend_space && !L.at_line_start ? text_w(f, " ") : 0;
    int right = W->width - MARGIN;
    if (!L.at_line_start && L.x + sp + ww > right) { newline(); sp = 0; }
    int lh = line_h(st); if (lh > L.lh) L.lh = lh;
    struct item *t = add_item(IT_TEXT, st, L.x + sp, L.y, ww, lh);
    if (!t) return;
    mcpy(W->pool + W->poollen, tmp, n + 1); t->len = n; W->poollen += n + 1;
    L.x += sp + ww; L.at_line_start = 0; L.pend_space = 0;
}

// ---------------- HTML ----------------
struct ent { const char *n; int cp; };
static const struct ent ents[] = {
    {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",' '},{"copy",169},{"reg",174},
    {"aacute",225},{"eacute",233},{"iacute",237},{"oacute",243},{"uacute",250},{"ntilde",241},{"uuml",252},
    {"Aacute",193},{"Eacute",201},{"Iacute",205},{"Oacute",211},{"Uacute",218},{"Ntilde",209},{"ccedil",231},
    {"agrave",224},{"egrave",232},{"ograve",242},{"iexcl",161},{"iquest",191},{"laquo",171},{"raquo",187},
    {"middot",183},{"deg",176},{"euro",'E'},{"hellip",-1},{"mdash",'-'},{"ndash",'-'},{"rsquo",'\''},
    {"lsquo",'\''},{"ldquo",'"'},{"rdquo",'"'},{"bull",183},{"times",215},{0,0} };
// Código Unicode -> algo que nuestras letras (Latin-1) sepan dibujar
static int latin(int cp, char *out) {
    int n = 0;
    if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) cp = '\'';
    else if (cp == 0x201C || cp == 0x201D || cp == 0x201E) cp = '"';
    else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) cp = '-';
    else if (cp == 0x2022 || cp == 0x25CF) cp = 183;
    else if (cp == 0x20AC) { out[0] = 'E'; out[1] = 'U'; out[2] = 'R'; return 3; }
    else if (cp == 0x2026 || cp == -1) { out[0] = out[1] = out[2] = '.'; return 3; }
    else if (cp == 0xA0 || cp == 0x200B || cp == 0xFEFF) cp = ' ';
    if (cp > 255) cp = '?';
    if (cp < 32) cp = ' ';
    if (cp < 0x80) out[n++] = (char)cp;
    else { out[n++] = (char)(0xC0 | (cp >> 6)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
    return n;
}

static struct hs {
    int bold, head, pre, skip, in_title, li_depth, ol_n[8], ol_d[8], italic;
    char word[260]; int wl;
} H;
static int style_now(void) {
    if (H.pre) return ST_PRE;
    if (H.head == 1) return ST_H1; if (H.head == 2) return ST_H2; if (H.head >= 3) return ST_H3;
    if (cur_link >= 0) return ST_LINK;
    if (H.bold) return ST_BOLD;
    if (H.italic) return ST_DIM;
    return ST_NORMAL;
}
static void flush_word(void) {
    if (H.wl) { put_word(H.word, H.wl, style_now()); H.wl = 0; }
}
static void text_cp(int cp) {                     // un carácter de texto
    if (H.skip) return;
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

static void tag(const char *t, int tl) {        // t = contenido entre < y >
    int close = 0;
    if (tl && t[0] == '/') { close = 1; t++; tl--; }
    char nm[16]; int n = 0;
    while (n < tl && n < 15 && !is_sp(t[n]) && t[n] != '/' && t[n] != '>') { nm[n] = (char)lower(t[n]); n++; }
    nm[n] = 0;
#define IS(x) (!ustrcmp_(nm, x))
    if (IS("script") || IS("style") || IS("noscript") || IS("svg") || IS("template") || IS("select")) {
        if (close) { if (H.skip) H.skip--; } else H.skip++;
        return;
    }
    if (IS("title")) { H.in_title = !close; return; }
    if (H.skip) return;
    flush_word();
    if (IS("br")) { newline(); return; }
    if (IS("p") || IS("div") || IS("section") || IS("article") || IS("header") || IS("footer") || IS("nav") ||
        IS("table") || IS("tr") || IS("form") || IS("center") || IS("main") || IS("dl") || IS("dt") || IS("figure") || IS("aside")) {
        vgap(IS("p") ? 10 : IS("tr") || IS("dt") ? 0 : 4); return;
    }
    if (IS("blockquote") || IS("dd")) { vgap(6); if (close) L.left -= 28; else L.left += 28; if (L.left < MARGIN) L.left = MARGIN; L.x = L.left; return; }
    if (IS("td") || IS("th")) { if (!close) L.pend_space = 1; if (IS("th")) H.bold = !close; return; }
    if (n == 2 && nm[0] == 'h' && nm[1] >= '1' && nm[1] <= '6') {
        vgap(close ? 8 : 16);
        H.head = close ? 0 : nm[1] - '0';
        return;
    }
    if (IS("b") || IS("strong")) { H.bold += close ? -1 : 1; if (H.bold < 0) H.bold = 0; return; }
    if (IS("i") || IS("em") || IS("small") || IS("cite")) { H.italic += close ? -1 : 1; if (H.italic < 0) H.italic = 0; return; }
    if (IS("pre")) { vgap(8); H.pre = !close; return; }
    if (IS("ul") || IS("ol")) {
        vgap(close ? 6 : 4);
        if (close) { if (H.li_depth) H.li_depth--; }
        else if (H.li_depth < 7) { H.li_depth++; H.ol_d[H.li_depth] = IS("ol"); H.ol_n[H.li_depth] = 0; }
        L.left = MARGIN + H.li_depth * 26; L.x = L.left;
        return;
    }
    if (IS("li")) {
        if (close) return;
        newline(); L.y += 3;
        int d = H.li_depth ? H.li_depth : 1;
        L.left = MARGIN + d * 26; L.x = L.left;
        if (H.ol_d[d]) { char b[12]; itoa_u(b, (u64)++H.ol_n[d]); ustrcat(b, ".", 12);
                         put_word(b, ustrlen(b), ST_NORMAL); L.pend_space = 1; }
        else add_item(IT_BULLET, ST_NORMAL, L.left - 14, L.y + 9, 5, 5);
        return;
    }
    if (IS("hr")) { vgap(8); add_item(IT_HR, ST_NORMAL, MARGIN, L.y, W->width - 2 * MARGIN, 1); L.y += 10; return; }
    if (IS("a")) {
        if (close) { cur_link = -1; return; }
        char href[400];
        if (attr(t, tl, "href", href, sizeof href) && href[0] && !pfx(href, "javascript:") && !pfx(href, "mailto:")) cur_link = new_link(href);
        return;
    }
    if (IS("img") && !close) {
        char alt[120];
        if (attr(t, tl, "alt", alt, sizeof alt) && alt[0]) {
            char b[140] = "[imagen: "; ustrcat(b, alt, 130); ustrcat(b, "]", 140);
            int st = cur_link >= 0 ? ST_LINK : ST_DIM;
            int i = 0, s0 = 0;
            for (;; i++) if (!b[i] || b[i] == ' ') { put_word(b + s0, i - s0, st); L.pend_space = 1; if (!b[i]) break; s0 = i + 1; }
        }
        return;
    }
    if (IS("form") && !close) return;
    if (IS("input") && !close && !W->has_field) {
        char ty[20], nmv[40];
        attr(t, tl, "type", ty, sizeof ty);
        if (ty[0] && !ieq(ty, "text", 4) && !ieq(ty, "search", 6)) return;
        if (!attr(t, tl, "name", nmv, sizeof nmv)) return;
        W->has_field = 1; ustrcpy(W->form_name, nmv, 40);
        if (!W->form_action[0]) ustrcpy(W->form_action, "?", 300);
        if (L.x + 300 > W->width - MARGIN) newline();
        add_item(IT_FIELD, ST_NORMAL, L.x + 4, L.y, 300, 32);
        L.x += 316; L.lh = 40; L.at_line_start = 0;
        return;
    }
}
int ustrcmp_(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (u8)*a - (u8)*b; }

// Recordar la acción del primer formulario (antes del campo)
static void scan_form(const char *h, int n) {
    for (int i = 0; i + 5 < n; i++) {
        if (h[i] == '<' && ieq(h + i + 1, "form", 4)) {
            int j = i; while (j < n && h[j] != '>') j++;
            char act[300]; attr(h + i + 1, j - i - 1, "action", act, sizeof act);
            ustrcpy(W->form_action, act[0] ? act : "?", 300);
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

static void layout_html(const char *h, int n, int plain) {
    W->nit = 0; W->poollen = 0; W->nlinks = 0; W->hreflen = 0; W->has_field = 0; W->title[0] = 0;
    W->form_action[0] = 0; W->field[0] = 0; W->fieldlen = 0; W->field_focus = 0; W->hover = -1;
    for (int i = 0; i < (int)sizeof H; i++) ((u8 *)&H)[i] = 0;
    cur_link = -1;
    L.left = MARGIN; L.x = MARGIN; L.y = TOOL_H + 22; L.lh = 23; L.at_line_start = 1; L.pend_space = 0;
    if (plain) H.pre = 1; else scan_form(h, n);
    int utf = utf8_ok(h, n);
    for (int i = 0; i < n; ) {
        u8 c = (u8)h[i];
        if (!plain && c == '<') {
            if (i + 3 < n && h[i + 1] == '!' && h[i + 2] == '-' && h[i + 3] == '-') {   // comentario
                int j = i + 4; while (j + 2 < n && !(h[j] == '-' && h[j + 1] == '-' && h[j + 2] == '>')) j++;
                i = j + 3; continue;
            }
            int j = i + 1; char q = 0;
            while (j < n && (q || h[j] != '>')) { if (q && h[j] == q) q = 0; else if (!q && (h[j] == '"' || h[j] == '\'') && j > i + 1 && h[j - 1] == '=') q = h[j]; j++; }
            if (H.skip) {                               // dentro de <script>: solo buscar su cierre
                if (h[i + 1] == '/') tag(h + i + 1, j - i - 1);
            } else if (h[i + 1] != '!' && h[i + 1] != '?') tag(h + i + 1, j - i - 1);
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
    int bottom = TOOL_H + 40;                            // hasta el último elemento (si se cortó por tamaño)
    for (int i = 0; i < W->nit; i++) if (W->it[i].y + W->it[i].h > bottom) bottom = W->it[i].y + W->it[i].h;
    W->page_h = bottom + 40;
    W->scroll = 0;
}
static void show_html(const char *h) { layout_html(h, ustrlen(h), 0); }
static void show_error(const char *title, const char *msg, const char *extra_link, const char *extra_text) {
    static char b[2048];
    ustrcpy(b, "<title>", 2048); ustrcat(b, title, 2048); ustrcat(b, "</title><h1>", 2048); ustrcat(b, title, 2048);
    ustrcat(b, "</h1><p>", 2048); ustrcat(b, msg, 2048); ustrcat(b, "</p>", 2048);
    if (extra_link) { ustrcat(b, "<p><a href=\"", 2048); ustrcat(b, extra_link, 2048); ustrcat(b, "\">", 2048);
                      ustrcat(b, extra_text, 2048); ustrcat(b, "</a></p>", 2048); }
    ustrcat(b, "<p><a href=\"bega:inicio\">Volver al inicio</a></p>", 2048);
    show_html(b);
}

// ---------------- URL y HTTP ----------------
static void set_status(const char *s) { ustrcpy(W->status, s, 120); if (W->w) damage_win(W->w); }

// Rellena host/port/path. 0 = esquema no soportado
static int parse_url(const char *u) {
    if (pfx(u, "http://")) u += 7;
    else if (pfx(u, "https://")) return -1;
    else if (ustrlen(u) > 0 && !pfx(u, "bega:")) { /* sin esquema: http */ }
    else return 0;
    int i = 0; while (u[i] && u[i] != '/' && u[i] != ':' && u[i] != '?' && u[i] != '#' && i < 79) { W->host[i] = (char)lower(u[i]); i++; }
    W->host[i] = 0; W->port = 80;
    if (u[i] == ':') { i++; int p = 0; while (u[i] >= '0' && u[i] <= '9') p = p * 10 + u[i++] - '0'; if (p > 0 && p < 65536) W->port = p; }
    while (u[i] && u[i] != '/' && u[i] != '?' && u[i] != '#') i++;
    int k = 0;
    if (u[i] != '/') W->path[k++] = '/';
    while (u[i] && u[i] != '#' && k < 398) { char c = u[i++]; if (c == ' ') { W->path[k++] = '%'; W->path[k++] = '2'; c = '0'; } W->path[k++] = c; }
    W->path[k] = 0;
    return W->host[0] ? 1 : 0;
}
static void current_url(char *out) {
    ustrcpy(out, "http://", 300); ustrcat(out, W->host, 300);
    if (W->port != 80) { char b[8]; ustrcat(out, ":", 300); ustrcat(out, itoa_u(b, (u64)W->port), 300); }
    ustrcat(out, W->path, 300);
}
// Enlace relativo -> dirección completa
static void resolve_href(const char *href, char *out) {
    if (pfx(href, "http://") || pfx(href, "https://") || pfx(href, "bega:")) { ustrcpy(out, href, 300); return; }
    if (href[0] == '/' && href[1] == '/') { ustrcpy(out, "http:", 300); ustrcat(out, href, 300); return; }
    ustrcpy(out, "http://", 300); ustrcat(out, W->host, 300);
    if (W->port != 80) { char b[8]; ustrcat(out, ":", 300); ustrcat(out, itoa_u(b, (u64)W->port), 300); }
    if (href[0] == '/') { ustrcat(out, href, 300); return; }
    char dir[400]; ustrcpy(dir, W->path, 400);
    if (href[0] == '?') { for (int i = 0; dir[i]; i++) if (dir[i] == '?') { dir[i] = 0; break; } ustrcat(out, dir, 300); ustrcat(out, href, 300); return; }
    for (int i = 0; dir[i]; i++) if (dir[i] == '?') { dir[i] = 0; break; }
    int e = ustrlen(dir); while (e > 0 && dir[e - 1] != '/') e--; dir[e] = 0;
    while (pfx(href, "./")) href += 2;
    while (pfx(href, "../")) { href += 3; if (e > 1) { e--; while (e > 0 && dir[e - 1] != '/') e--; dir[e] = 0; } }
    ustrcat(out, dir, 300); ustrcat(out, href, 300);
}

static void stop_load(void) {
    if (W->lstate >= L_CONNECT && W->sock >= 0) bega_net_close(H_NET, W->sock);
    W->lstate = L_IDLE; W->sock = -1;
}

static void go(const char *u, int push);
static void start_load(void) {
    W->lstate = L_RESOLVE; W->sock = -1; W->rawlen = 0; W->t0 = bega_time() / 1000000;
    char s[120] = "Buscando "; ustrcat(s, W->host, 120); ustrcat(s, "...", 120); set_status(s);
}

static void go(const char *u0, int push) {
    char u[300]; ustrcpy(u, u0, 300);
    int n = ustrlen(u); while (n && is_sp(u[n - 1])) u[--n] = 0;
    const char *p = u; while (is_sp(*p)) p++;
    if (!*p || pfx(p, "bega:")) {
        stop_load(); show_html(HOME); ustrcpy(W->url, "bega:inicio", 300); W->urllen = ustrlen(W->url);
        W->host[0] = 0; set_status("");
    } else {
        // Palabras sueltas (sin punto ni esquema): buscar con FrogFind
        int dot = 0, space = 0; for (int i = 0; p[i]; i++) { if (p[i] == '.' || p[i] == ':' || p[i] == '/') dot = 1; if (p[i] == ' ') space = 1; }
        char q[300];
        if (!dot || space) {
            ustrcpy(q, "http://frogfind.com/?q=", 300); int k = ustrlen(q);
            for (int i = 0; p[i] && k < 290; i++) {
                u8 c = (u8)p[i];
                if (c == ' ') q[k++] = '+';
                else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') q[k++] = (char)c;
                else { const char *hx = "0123456789ABCDEF"; q[k++] = '%'; q[k++] = hx[c >> 4]; q[k++] = hx[c & 15]; }
            }
            q[k] = 0; p = q;
        }
        int r = parse_url(p);
        if (r < 0) {
            stop_load();
            char via[300] = "http://frogfind.com/read.php?a="; ustrcat(via, p, 300);
            show_error("Web cifrada (HTTPS)",
                "Esta web solo funciona con cifrado HTTPS (TLS), y Bega Web todavía no lo incluye: es la siguiente gran pieza. "
                "Mientras tanto puedes leerla a través de FrogFind, que la descarga y la envía sin cifrar y simplificada.",
                via, "Abrir esta página a través de FrogFind");
            ustrcpy(W->url, p, 300); W->urllen = ustrlen(W->url);
            set_status("Sin HTTPS");
        } else if (!r) { show_error("Dirección no válida", "No entiendo esa dirección.", 0, 0); return; }
        else {
            stop_load(); W->redirects = 0;
            current_url(W->url); W->urllen = ustrlen(W->url);
            start_load();
        }
    }
    if (push) {
        if (W->nhist == 16) { for (int i = 1; i < 16; i++) ustrcpy(W->hist[i - 1], W->hist[i], 300); W->nhist--; }
        ustrcpy(W->hist[W->nhist++], W->url, 300);
    }
    W->editing = 0;
    if (W->w) damage_win(W->w);
}

static void back(void) {
    if (W->nhist < 2) return;
    W->nhist--;
    char u[300]; ustrcpy(u, W->hist[W->nhist - 1], 300);
    go(u, 0);
}

// Respuesta completa: interpretar cabeceras y cuerpo
static void finish(void) {
    char *r = W->raw; int n = W->rawlen;
    int he = -1;
    for (int i = 0; i + 3 < n; i++) if (r[i] == '\r' && r[i + 1] == '\n' && r[i + 2] == '\r' && r[i + 3] == '\n') { he = i; break; }
    if (he < 0 || !pfx(r, "HTTP/")) { show_error("Respuesta no válida", "El servidor no ha respondido con HTTP.", 0, 0); set_status("Error"); return; }
    int code = 0; { int i = 5; while (i < he && r[i] != ' ') i++; while (i < he && r[i] == ' ') i++; while (i < he && r[i] >= '0' && r[i] <= '9') code = code * 10 + r[i++] - '0'; }
    int chunked = 0, plain = 0, html = 1; char loc[300]; loc[0] = 0; char ctype[60]; ctype[0] = 0;
    for (int i = 0; i < he; i++) {
        if (r[i] != '\n') continue;
        const char *l = r + i + 1; int ll = 0; while (l + ll < r + he && l[ll] != '\r') ll++;
        if (ll > 9 && ieq(l, "location:", 9)) { int k = 9; while (k < ll && l[k] == ' ') k++; int m = 0; while (k < ll && m < 298) loc[m++] = l[k++]; loc[m] = 0; }
        if (ll > 18 && ieq(l, "transfer-encoding:", 18)) for (int k = 18; k + 7 <= ll; k++) if (ieq(l + k, "chunked", 7)) chunked = 1;
        if (ll > 13 && ieq(l, "content-type:", 13)) {
            int k = 13; while (k < ll && l[k] == ' ') k++; int m = 0; while (k < ll && m < 58 && l[k] != ';') ctype[m++] = (char)lower(l[k++]); ctype[m] = 0;
            html = pfx(ctype, "text/html") || pfx(ctype, "application/xhtml");
            plain = pfx(ctype, "text/") && !html;
        }
    }
    if (code >= 300 && code < 400 && loc[0]) {
        if (++W->redirects > 6) { show_error("Demasiadas redirecciones", "La web redirige en bucle.", 0, 0); set_status("Error"); return; }
        char abs[300]; resolve_href(loc, abs);
        if (pfx(abs, "https://")) { int rd = W->redirects; go(abs, 0); W->redirects = rd; if (W->nhist) ustrcpy(W->hist[W->nhist - 1], W->url, 300); return; }
        parse_url(abs); current_url(W->url); W->urllen = ustrlen(W->url);
        if (W->nhist) ustrcpy(W->hist[W->nhist - 1], W->url, 300);
        int rd = W->redirects; start_load(); W->redirects = rd;
        return;
    }
    char *body = r + he + 4; int bl = n - he - 4;
    if (chunked) {                                    // quitar los tamaños de cada trozo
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
    if (!html && !plain && ctype[0]) {
        char msg[200] = "Bega Web todavía no muestra este tipo de contenido: "; ustrcat(msg, ctype, 200); ustrcat(msg, ".", 200);
        show_error("Archivo no compatible", msg, 0, 0);
    } else layout_html(body, bl, plain);
    if (!W->title[0]) ustrcpy(W->title, W->host, 120);
    char s[120]; u64 ms = bega_time() / 1000000 - W->t0;
    if (code >= 400) { ustrcpy(s, "Error ", 120); char b[12]; ustrcat(s, itoa_u(b, (u64)code), 120); }
    else { char b[24]; ustrcpy(s, itoa_u(b, (u64)(n / 1024 + 1)), 120); ustrcat(s, " KB en ", 120); ustrcat(s, itoa_u(b, ms), 120); ustrcat(s, " ms", 120); }
    set_status(s);
}

// Llamada en cada fotograma: avanza la carga. 1 = sigue ocupada
int web_poll(void) {
    if (!W || W->lstate == L_IDLE) return 0;
    u64 now = bega_time() / 1000000;
    if (now - W->t0 > 20000) {
        stop_load();
        show_error("Tiempo agotado", "La web no ha respondido en 20 segundos. Comprueba la conexión de red (Monitor) o prueba otra dirección.", 0, 0);
        set_status("Tiempo agotado"); return 0;
    }
    if (W->lstate == L_RESOLVE) {
        struct bega_net_status st;
        if (bega_net_status(H_NET, &st) < 0 || st.nic[0] == 'n') {
            stop_load(); show_error("Sin tarjeta de red", "Bega no ha encontrado una tarjeta de red compatible (Intel e1000/e1000e). "
                                    "En VMware: Configuración > Adaptador de red, y en el archivo .vmx ethernet0.virtualDev = \"e1000e\".", 0, 0);
            set_status("Sin red"); return 0;
        }
        if (!st.have_ip) { set_status("Esperando dirección IP (DHCP)..."); return 1; }
        i64 ip = bega_net_resolve(H_NET, W->host, (u64)ustrlen(W->host));
        if (ip == E_AGAIN) return 1;
        if (ip < 0) {
            stop_load(); char m[200] = "No se encuentra el servidor "; ustrcat(m, W->host, 200); ustrcat(m, ". Revisa la dirección.", 200);
            show_error("Web no encontrada", m, 0, 0); set_status("No encontrada"); return 0;
        }
        i64 s = bega_net_connect(H_NET, (u32)ip, (u16)W->port);
        if (s == E_AGAIN) return 1;
        if (s < 0) { stop_load(); show_error("Sin conexión", "No quedan conexiones libres.", 0, 0); return 0; }
        W->sock = (int)s; W->lstate = L_CONNECT;
        char m[120] = "Conectando con "; ustrcat(m, W->host, 120); ustrcat(m, "...", 120); set_status(m);
        return 1;
    }
    if (W->lstate == L_CONNECT) {
        i64 st = bega_net_state(H_NET, W->sock);
        if (st == 0) return 1;
        if (st < 0) { stop_load(); show_error("Conexión rechazada", "El servidor no acepta la conexión.", 0, 0); set_status("Error"); return 0; }
        static char req[700];
        ustrcpy(req, "GET ", 700); ustrcat(req, W->path, 700); ustrcat(req, " HTTP/1.1\r\nHost: ", 700); ustrcat(req, W->host, 700);
        ustrcat(req, "\r\nUser-Agent: BegaWeb/0.16 (Bega OS)\r\nAccept: text/html,text/plain;q=0.9,*/*;q=0.5\r\n"
                     "Accept-Language: es,en;q=0.8\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n", 700);
        bega_net_send(H_NET, W->sock, req, (u64)ustrlen(req));
        W->lstate = L_RECV; set_status("Descargando...");
        return 1;
    }
    if (W->lstate == L_RECV) {
        int done = 0;
        for (int k = 0; k < 128; k++) {
            if (W->rawlen >= RAWMAX - 1) break;
            int room = RAWMAX - 1 - W->rawlen; if (room > 4096) room = 4096;
            i64 r = bega_net_recv(H_NET, W->sock, W->raw + W->rawlen, (u64)room);
            if (r == E_AGAIN) {
                char m[60], b[16]; ustrcpy(m, "Descargando... ", 60); ustrcat(m, itoa_u(b, (u64)(W->rawlen / 1024)), 60); ustrcat(m, " KB", 60);
                if (ustrcmp_(m, W->status)) set_status(m);
                return 1;
            }
            if (r < 0) {
                stop_load();
                if (W->rawlen > 0) { finish(); return W->lstate != L_IDLE; }
                show_error("Conexión cortada", "Se ha perdido la conexión con el servidor.", 0, 0); set_status("Error"); return 0;
            }
            if (r == 0) { done = 1; break; }          // el servidor ha terminado
            W->rawlen += (int)r;
        }
        if (!done && W->rawlen < RAWMAX - 1) return 1;    // queda más: seguir en el próximo fotograma
        bega_net_close(H_NET, W->sock); W->sock = -1; W->lstate = L_IDLE;
        W->raw[W->rawlen] = 0;
        finish();
        if (W->w) damage_win(W->w);
        return W->lstate != L_IDLE;
    }
    return 0;
}

// ---------------- App: abrir, dibujar, teclas, ratón ----------------
void web_open(struct win *w) {
    if (!W) {
        W = ui_alloc(sizeof *W);
        W->raw = ui_alloc(RAWMAX); W->pool = ui_alloc(POOLMAX);
        W->it = ui_alloc(sizeof(struct item) * NITEMS); W->hrefs = ui_alloc(HREFMAX);
        W->w = w; W->width = w->w - 2; W->vh = w->h - 45; W->sock = -1;
        go("bega:inicio", 1);
        W->editing = 1; W->url[0] = 0; W->urllen = 0;
    }
    W->w = w;
}

#define LINKC 0x9CC3FF
static u32 style_color(int st) {
    switch (st) { case ST_LINK: return LINKC; case ST_DIM: return C_TXT2; case ST_H1: case ST_H2: case ST_H3: return C_TXT;
                  default: return 0xD9D9DE; }
}

void web_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    (void)w;
    if (!W) return;
    if (W->width != ww) { W->width = ww; }
    // ---- página ----
    int vy0 = y + TOOL_H, vh = hh - TOOL_H;
    fill(s, x, vy0, ww, vh, 0x1A1A1D);
    int ox0 = s->cx0, oy0 = s->cy0, ox1 = s->cx1, oy1 = s->cy1;
    s_clip(s, ox0, vy0 > oy0 ? vy0 : oy0, ox1, oy1);
    W->vh = hh;
    int off = y - W->scroll;                     // los items guardan y con la barra incluida
    for (int i = 0; i < W->nit; i++) {
        struct item *t = &W->it[i];
        int iy = t->y + off;
        if (iy > y + hh || iy + t->h < vy0) continue;
        int ix = x + t->x;
        if (t->kind == IT_TEXT) {
            const struct font *f = fnt(t->style);
            u32 c = style_color(t->link >= 0 ? ST_LINK : t->style);
            int dy = t->style == ST_PRE ? 0 : (t->h - f->h) / 2;
            text(s, f, ix, iy + dy, W->pool + t->off, c);
            if (t->link >= 0 && t->link == W->hover) fill(s, ix, iy + dy + f->h - 1, t->w, 1, c);
        } else if (t->kind == IT_BULLET) rrect(s, ix, iy, 5, 5, 3, C_TXT2, 255);
        else if (t->kind == IT_HR) fill(s, ix, iy, t->w, 1, C_LINE);
        else if (t->kind == IT_FIELD) {
            rrect(s, ix, iy, t->w, 32, 8, C_PANEL2, 255);
            rrect_line(s, ix, iy, t->w, 32, 8, W->field_focus ? C_TXT2 : 0xFFFFFF, W->field_focus ? 255 : 30);
            if (W->fieldlen) text(s, &F16, ix + 12, iy + 7, W->field, C_TXT);
            else text(s, &F16, ix + 12, iy + 7, "Escribe y pulsa Intro", C_TXT3);
            if (W->field_focus) fill(s, ix + 13 + text_w(&F16, W->field), iy + 8, 1, 17, C_TXT);
        }
    }
    // barra de desplazamiento
    if (W->page_h > hh) {
        int total = W->page_h - TOOL_H, th = vh * vh / total; if (th < 30) th = 30;
        int maxs = W->page_h - TOOL_H - vh; int ty = vy0 + (vh - th) * W->scroll / (maxs > 0 ? maxs : 1);
        rrect(s, x + ww - 8, ty + 2, 4, th - 4, 2, 0x55555C, 255);
    }
    s->cx0 = ox0; s->cy0 = oy0; s->cx1 = ox1; s->cy1 = oy1;
    // ---- barra de herramientas ----
    fill(s, x, y, ww, TOOL_H, C_PANEL);
    fill(s, x, y + TOOL_H - 1, ww, 1, C_LINE);
    int can_back = W->nhist > 1;
    rrect(s, x + 12, y + 10, 32, 32, 9, C_PANEL2, 255);       // atrás: flecha
    { u32 c = can_back ? C_TXT : C_TXT3; int ax = x + 22, ay = y + 26;
      for (int i = 0; i < 6; i++) { fill(s, ax + i, ay - i, 2, 1, c); fill(s, ax + i, ay + i, 2, 1, c); }
      fill(s, ax + 1, ay, 12, 2, c); }
    int bx = x + 52, bw = ww - 52 - 14;
    rrect(s, bx, y + 10, bw, 32, 9, W->editing ? C_PANEL2 : 0x252529, 255);
    if (W->editing) rrect_line(s, bx, y + 10, bw, 32, 9, C_TXT2, 255);
    int busy = W->lstate != L_IDLE;
    if (busy) {                                                // barra de progreso fina bajo la dirección
        u64 t = bega_time() / 1000000; int seg = bw / 4, p = (int)(t / 4 % (u64)(bw + seg)) - seg;
        int a = p < 0 ? 0 : p, b = p + seg > bw ? bw : p + seg;
        if (b > a) fill(s, bx + a, y + 40, b - a, 2, C_TXT2);
    }
    const char *shown = W->url;
    int tx = bx + 14, maxw = bw - 28 - (W->status[0] && !W->editing ? text_w(&F16, W->status) + 16 : 0);
    if (!W->editing && pfx(shown, "http://")) shown += 7;
    // recortar por la izquierda si no cabe
    while (*shown && text_w(&F16, shown) > maxw) shown++;
    if (W->editing && !W->urllen) text(s, &F16, tx, y + 17, "Busca o escribe una dirección", C_TXT3);
    else text(s, &F16, tx, y + 17, shown, W->editing ? C_TXT : C_TXT2);
    if (W->editing) fill(s, tx + 1 + text_w(&F16, shown), y + 18, 1, 17, C_TXT);
    else if (W->status[0]) text(s, &F16, bx + bw - 14 - text_w(&F16, W->status), y + 17, W->status, C_TXT3);
}

static void clamp_scroll(void) {
    int maxs = W->page_h - W->vh;
    if (W->scroll > maxs) W->scroll = maxs;
    if (W->scroll < 0) W->scroll = 0;
}
void web_scroll(struct win *w, int d) {
    if (!W) return;
    W->scroll -= d * 60; clamp_scroll(); damage_win(w);
}

static void submit_field(void) {
    char act[300]; resolve_href(W->form_action[0] && W->form_action[0] != '?' ? W->form_action : W->path, act);
    for (int i = 0; act[i]; i++) if (act[i] == '?') { act[i] = 0; break; }
    ustrcat(act, "?", 300); ustrcat(act, W->form_name, 300); ustrcat(act, "=", 300);
    int k = ustrlen(act);
    for (int i = 0; W->field[i] && k < 290; i++) {
        u8 c = (u8)W->field[i];
        if (c == ' ') act[k++] = '+';
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') act[k++] = (char)c;
        else { const char *hx = "0123456789ABCDEF"; act[k++] = '%'; act[k++] = hx[c >> 4]; act[k++] = hx[c & 15]; }
    }
    act[k] = 0;
    go(act, 1);
}

void web_key(struct win *w, int cp, int code) {
    if (!W) return;
    if (W->editing || W->field_focus) {
        char *b = W->editing ? W->url : W->field; int *len = W->editing ? &W->urllen : &W->fieldlen;
        int max = W->editing ? 290 : 110;
        if (code == K_ENTER) { if (W->editing) { char u[300]; ustrcpy(u, W->url, 300); go(u, 1); } else submit_field(); }
        else if (code == K_ESC) { W->editing = 0; W->field_focus = 0; if (W->nhist) { ustrcpy(W->url, W->hist[W->nhist - 1], 300); W->urllen = ustrlen(W->url); } }
        else if (code == K_BACKSPACE) utf8_backspace(b, len);
        else if (cp >= 32) utf8_put(b, len, max, cp);
        damage_win(w); return;
    }
    int vh = W->vh - TOOL_H;
    if (code == K_DOWN) W->scroll += 60;
    else if (code == K_UP) W->scroll -= 60;
    else if (code == 109 || code == 57) W->scroll += vh - 40;      // Av Pág / espacio
    else if (code == 104) W->scroll -= vh - 40;                   // Re Pág
    else if (code == 102) W->scroll = 0;                          // Inicio
    else if (code == 107) W->scroll = 1 << 30;                    // Fin
    else if (code == K_BACKSPACE) { back(); return; }
    else if (cp >= 32) { W->editing = 1; W->url[0] = 0; W->urllen = 0; utf8_put(W->url, &W->urllen, 290, cp); }
    clamp_scroll(); damage_win(w);
}

static int hit_item(int x, int y) {
    int py = y + W->scroll;
    for (int i = 0; i < W->nit; i++) {
        struct item *t = &W->it[i];
        if (x >= t->x - 2 && x < t->x + t->w + 2 && py >= t->y && py < t->y + t->h) return i;
    }
    return -1;
}
void web_click(struct win *w, int x, int y) {
    if (!W) return;
    if (y < TOOL_H) {
        if (x >= 12 && x < 44) back();
        else if (x >= 52) { if (!W->editing) { W->editing = 1; W->url[0] = 0; W->urllen = 0; } W->field_focus = 0; }
        damage_win(w); return;
    }
    W->editing = 0;
    if (W->nhist) { ustrcpy(W->url, W->hist[W->nhist - 1], 300); W->urllen = ustrlen(W->url); }
    int i = hit_item(x, y);
    W->field_focus = i >= 0 && W->it[i].kind == IT_FIELD;
    if (i >= 0 && W->it[i].link >= 0) {
        char abs[300]; const char *href = W->hrefs + W->link_off[W->it[i].link];
        if (href[0] == '#') { W->scroll = 0; damage_win(w); return; }
        resolve_href(href, abs); go(abs, 1); W->scroll = 0;
    }
    damage_win(w);
}
// El ratón pasa por encima: subrayar el enlace
void web_hover(struct win *w, int x, int y) {
    if (!W) return;
    int i = y >= TOOL_H ? hit_item(x, y) : -1;
    int l = i >= 0 ? W->it[i].link : -1;
    if (l != W->hover) { W->hover = l; damage_win(w); }
}
int web_hover_link(void) { return W && W->hover >= 0; }
