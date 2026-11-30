// Bega OS — vistas propias para webs que solo funcionan con JavaScript completo. Creado por Arnau.
//
// Algunas webs mandan una página vacía y la montan entera con JavaScript (YouTube) o
// tienen un diseño pensado para otra cosa (DuckDuckGo Lite). Para ellas, Bega lee los
// datos que vienen dentro de la página y escribe su propio HTML, limpio y rápido:
//   · Bega Buscar: resultados de búsqueda con un diseño claro, al estilo de los buscadores grandes.
//   · YouTube: buscar vídeos (miniatura, título, canal, duración, visitas) y la ficha de cada vídeo.
// No se ejecuta nada de la web: solo se leen sus datos.
#include "sites.h"

// ---------------- utilidades ----------------
struct sb { char *p; int n, max; };
static void put(struct sb *b, const char *s) { while (*s && b->n < b->max - 1) b->p[b->n++] = *s++; b->p[b->n] = 0; }
static void putn(struct sb *b, const char *s, int n) { for (int i = 0; i < n && b->n < b->max - 1; i++) b->p[b->n++] = s[i]; b->p[b->n] = 0; }
static void put_esc(struct sb *b, const char *s) {               // texto dentro del HTML
    for (; *s; s++) {
        if (*s == '<') put(b, "&lt;"); else if (*s == '>') put(b, "&gt;");
        else if (*s == '&') put(b, "&amp;"); else if (*s == '"') put(b, "&quot;");
        else putn(b, s, 1);
    }
}
static int slen_(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int lowc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int find(const char *h, int n, int from, const char *t) {
    int tl = slen_(t);
    for (int i = from < 0 ? 0 : from; i + tl <= n; i++) {
        if (h[i] != t[0]) continue;
        int k = 1; while (k < tl && h[i + k] == t[k]) k++;
        if (k == tl) return i;
    }
    return -1;
}
static int has(const char *s, const char *t) { return find(s, slen_(s), 0, t) >= 0; }
static int pfx_(const char *s, const char *p) { while (*p) if (lowc(*s++) != lowc(*p++)) return 0; return 1; }
static int hexv(int c) { c = lowc(c); return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static void put_utf8(char *o, int *k, int max, unsigned cp) {
    if (*k + 4 >= max) return;
    if (cp < 0x80) o[(*k)++] = (char)cp;
    else if (cp < 0x800) { o[(*k)++] = (char)(0xC0 | cp >> 6); o[(*k)++] = (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { o[(*k)++] = (char)(0xE0 | cp >> 12); o[(*k)++] = (char)(0x80 | (cp >> 6 & 63)); o[(*k)++] = (char)(0x80 | (cp & 63)); }
    else { o[(*k)++] = (char)(0xF0 | cp >> 18); o[(*k)++] = (char)(0x80 | (cp >> 12 & 63)); o[(*k)++] = (char)(0x80 | (cp >> 6 & 63)); o[(*k)++] = (char)(0x80 | (cp & 63)); }
}
// Parámetro de una URL (?a=b&c=d), con %xx y + decodificados
static int qparam(const char *url, const char *name, char *out, int max) {
    int nl = slen_(name);
    for (int i = 0; url[i]; i++) {
        if ((url[i] == '?' || url[i] == '&') && find(url + i + 1, nl, 0, name) == 0 && url[i + 1 + nl] == '=') {
            int k = 0; const char *p = url + i + 2 + nl;
            while (*p && *p != '&' && k < max - 1) {
                if (*p == '+') { out[k++] = ' '; p++; }
                else if (*p == '%' && hexv(p[1]) >= 0 && hexv(p[2]) >= 0) { out[k++] = (char)(hexv(p[1]) * 16 + hexv(p[2])); p += 3; }
                else out[k++] = *p++;
            }
            out[k] = 0; return 1;
        }
    }
    out[0] = 0; return 0;
}
static void urlenc_(struct sb *b, const char *s) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') putn(b, s, 1);
        else if (c == ' ') put(b, "+");
        else { char x[4] = { '%', "0123456789ABCDEF"[c >> 4], "0123456789ABCDEF"[c & 15], 0 }; put(b, x); }
    }
}
// Cadena JSON que empieza justo después de la comilla de apertura en h[i]
static int json_str(const char *h, int n, int i, char *o, int max) {
    int k = 0;
    while (i < n && h[i] != '"') {
        if (h[i] == '\\' && i + 1 < n) {
            char c = h[i + 1]; i += 2;
            if (c == 'n') { if (k < max - 1) o[k++] = '\n'; }
            else if (c == 't' || c == 'r') { if (k < max - 1) o[k++] = ' '; }
            else if (c == 'u' && i + 4 <= n) {
                unsigned cp = 0; for (int j = 0; j < 4; j++) cp = cp * 16 + (unsigned)(hexv(h[i + j]) < 0 ? 0 : hexv(h[i + j])); i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= n && h[i] == '\\' && h[i + 1] == 'u') {
                    unsigned lo = 0; for (int j = 0; j < 4; j++) lo = lo * 16 + (unsigned)(hexv(h[i + 2 + j]) < 0 ? 0 : hexv(h[i + 2 + j]));
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6;
                }
                put_utf8(o, &k, max, cp);
            } else if (k < max - 1) o[k++] = c;
        } else { if (k < max - 1) o[k++] = h[i]; i++; }
    }
    o[k] = 0;
    return i;
}
// Busca "clave" entre from y to y lee la primera cadena "text"/"simpleText" que le sigue
static int json_text_after(const char *h, int n, int from, int to, const char *key, char *o, int max) {
    o[0] = 0;
    int i = find(h, to < n ? to : n, from, key); if (i < 0) return 0;
    int lim = i + 600 < to ? i + 600 : to;
    int a = find(h, lim, i, "\"text\":\""), b = find(h, lim, i, "\"simpleText\":\"");
    int p = a < 0 ? b : b < 0 ? a : (a < b ? a : b);
    if (p < 0) return 0;
    p = p == a ? a + 8 : b + 14;
    json_str(h, n, p, o, max);
    return o[0] != 0;
}
// Quita etiquetas y deja el texto (para títulos de DuckDuckGo con <b>)
static void strip_tags(const char *s, int n, char *o, int max) {
    int k = 0, in = 0;
    for (int i = 0; i < n && k < max - 1; i++) {
        if (s[i] == '<') in = 1; else if (s[i] == '>') in = 0;
        else if (!in) { if ((s[i] == '\n' || s[i] == '\r' || s[i] == '\t') ) { if (k && o[k - 1] != ' ') o[k++] = ' '; } else if (!(s[i] == ' ' && k && o[k - 1] == ' ')) o[k++] = s[i]; }
    }
    while (k && o[k - 1] == ' ') k--;
    int st = 0; while (o[st] == ' ') st++;
    for (int i = 0; i + st <= k; i++) o[i] = o[i + st];
    o[k - st < 0 ? 0 : k - st] = 0;
}
static void amp_fix(char *s) {                                   // &amp; → &
    int k = 0; for (int i = 0; s[i]; ) { if (pfx_(s + i, "&amp;")) { s[k++] = '&'; i += 5; } else s[k++] = s[i++]; } s[k] = 0;
}

// ---------------- estilo común ----------------
static void head(struct sb *b, const char *title, const char *extra_css) {
    put(b, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>"); put_esc(b, title);
    put(b, "</title><style>body{background:#ffffff;color:#202124}"
           ".u{color:#4d5156;font-size:14px}.s{color:#4d5156}.n{color:#70757a;font-size:14px}"
           "a{color:#1a0dab}h3{color:#1a0dab}.foot{color:#70757a;font-size:14px}");
    if (extra_css) put(b, extra_css);
    put(b, "</style></head><body>");
}

// ---------------- Bega Buscar (resultados de DuckDuckGo Lite) ----------------
static int ddg(const char *path, const char *h, int n, struct sb *b) {
    char q[200]; qparam(path, "q", q, sizeof q);
    if (find(h, n, 0, "result-link") < 0 && find(h, n, 0, "No results") < 0 && find(h, n, 0, "No more results") < 0) return -1;
    char t[220]; t[0] = 0; { struct sb tb = { t, 0, 220 }; put(&tb, q); put(&tb, " - Bega Buscar"); }
    head(b, t, "body{margin:0;font-family:Arial,Helvetica,sans-serif}"
               ".top{display:flex;align-items:center;gap:30px;padding:22px 32px 18px;border-bottom:1px solid #ebebeb}"
               ".logo{font-size:30px;font-weight:bold;text-decoration:none;letter-spacing:-1px}"
               ".top form{flex:1;max-width:690px}"
               ".top input{width:100%;box-sizing:border-box;height:46px;border:1px solid #dfe1e5;border-radius:24px;padding:0 22px;font-size:16px;box-shadow:0 1px 6px rgba(32,33,36,.28);color:#202124}"
               ".res{max-width:660px;margin-left:190px;padding:22px 0 40px}"
               ".r{margin-bottom:30px}.u{color:#202124;font-size:14px;line-height:22px}"
               ".r a{text-decoration:none}.r h3{margin:2px 0 4px;font-size:20px;line-height:26px;font-weight:normal;color:#1a0dab}"
               ".s{color:#4d5156;font-size:14px;line-height:22px}.foot{margin:0 0 30px 190px;max-width:660px}");
    put(b, "<div class=\"top\"><a class=\"logo\" href=\"bega:inicio\"><span style=\"color:#4285f4\">B</span><span style=\"color:#ea4335\">e</span>"
           "<span style=\"color:#fbbc05\">g</span><span style=\"color:#34a853\">a</span><span style=\"color:#5f6368;font-weight:normal\"> Buscar</span></a>");
    put(b, "<form action=\"https://lite.duckduckgo.com/lite/\"><input type=\"text\" name=\"q\" placeholder=\"Buscar en la web\" value=\""); put_esc(b, q); put(b, "\"></form></div><div class=\"res\">");
    int cnt = 0, i = 0;
    while ((i = find(h, n, i, "class='result-link'")) >= 0) {
        int a0 = i; while (a0 > 0 && !(h[a0] == '<' && h[a0 + 1] == 'a')) a0--;
        int te = find(h, n, i, "</a>"); if (te < 0) break;
        int gt = i; while (gt < te && h[gt] != '>') gt++;
        // ¿anuncio? DuckDuckGo marca las filas patrocinadas
        int row = a0; int k2 = 0; while (row > 0 && k2 < 400) { row--; k2++; }
        int sponsored = find(h, a0, row, "sponsored") >= 0;
        char href[600]; int hp = find(h, gt, a0, "href=\"");
        href[0] = 0;
        if (hp >= 0) { hp += 6; int k = 0; while (hp < gt && h[hp] != '"' && k < 599) href[k++] = h[hp++]; href[k] = 0; amp_fix(href); }
        char url[400]; if (!qparam(href, "uddg", url, sizeof url)) { int k = 0; const char *s = href; if (s[0] == '/' && s[1] == '/') { url[0] = 0; struct sb ub = { url, 0, 400 }; put(&ub, "https:"); put(&ub, s); } else { while (s[k] && k < 399) { url[k] = s[k]; k++; } url[k] = 0; } }
        char title[300]; strip_tags(h + gt + 1, te - gt - 1, title, sizeof title);
        int ss = find(h, n, te, "result-snippet"), nx = find(h, n, te, "class='result-link'");
        char snip[700]; snip[0] = 0;
        if (ss >= 0 && (nx < 0 || ss < nx)) { int s0 = ss; while (s0 < n && h[s0] != '>') s0++; int s1 = find(h, n, s0, "</td>"); if (s1 > 0) { int L = s1 - s0 - 1; if (L > 900) L = 900; char raw[1000]; for (int k = 0; k < L; k++) raw[k] = h[s0 + 1 + k]; raw[L] = 0; struct sb sn = { snip, 0, 700 }; (void)sn; strip_tags(raw, L, snip, sizeof snip); } }
        int lt = find(h, n, te, "class='link-text'");
        char disp[200]; disp[0] = 0;
        if (lt >= 0 && (nx < 0 || lt < nx)) { int s0 = lt; while (s0 < n && h[s0] != '>') s0++; int s1 = find(h, n, s0, "</span>"); if (s1 > 0) strip_tags(h + s0 + 1, s1 - s0 - 1, disp, sizeof disp); }
        i = te;
        if (sponsored || !title[0]) continue;
        cnt++;
        put(b, "<div class=\"r\"><div class=\"u\">"); put(b, disp[0] ? disp : url); put(b, "</div><a href=\""); put_esc(b, url); put(b, "\"><h3>");
        put(b, title); put(b, "</h3></a><div class=\"s\">"); put(b, snip); put(b, "</div></div>");
    }
    if (!cnt) { put(b, "<p>No hay resultados para <b>"); put_esc(b, q); put(b, "</b>. Prueba con otras palabras.</p>"); }
    put(b, "</div><p class=\"foot\">Bega Buscar · resultados de DuckDuckGo, sin rastreo.</p>");
    put(b, "</body></html>");
    return b->n;
}

// ---------------- YouTube ----------------
// Lo que ya sabemos de los vídeos que salieron en una búsqueda: si YouTube no deja abrir
// la página del vídeo (a veces pide un captcha), Bega enseña la ficha con estos datos.
#define YTC 40
static struct { char id[16], title[200], ch[80], meta[120]; } ytc[YTC]; static int ytc_n, ytc_next;
static void yt_remember(const char *id, const char *title, const char *ch, const char *meta) {
    int slot = -1;
    for (int i = 0; i < ytc_n; i++) if (has(ytc[i].id, id) && slen_(ytc[i].id) == slen_(id)) slot = i;
    if (slot < 0) { if (ytc_n < YTC) slot = ytc_n++; else { slot = ytc_next; ytc_next = (ytc_next + 1) % YTC; } }
    struct sb a = { ytc[slot].id, 0, 16 }; put(&a, id);
    struct sb b = { ytc[slot].title, 0, 200 }; put(&b, title);
    struct sb c = { ytc[slot].ch, 0, 80 }; put(&c, ch);
    struct sb d = { ytc[slot].meta, 0, 120 }; put(&d, meta);
}
static const char *YT_CSS =
    "body{margin:0;background:#fff;color:#0f0f0f;font-family:Roboto,Arial,sans-serif}a{color:#0f0f0f;text-decoration:none}"
    ".top{display:flex;align-items:center;height:56px;padding:0 16px;border-bottom:1px solid #e5e5e5;background:#fff}"
    ".logo{display:flex;align-items:center;font-size:20px;font-weight:bold;letter-spacing:-1px;color:#0f0f0f;width:220px}"
    ".play{display:block;width:29px;height:20px;margin-right:4px}"
    ".sr{flex:1;display:flex;justify-content:center}.side{display:flex;justify-content:flex-end;min-width:150px}"
    ".login{display:flex;align-items:center;gap:6px;border:1px solid #d3d3d3;border-radius:18px;padding:5px 14px 5px 8px;color:#065fd4;font-weight:500;font-size:14px;text-decoration:none;white-space:nowrap}.sr form{display:flex;width:100%;max-width:600px}"
    ".sr input{flex:1;height:40px;padding:0 16px;border:1px solid #ccc;border-radius:40px 0 0 40px;font-size:16px;background:#fff}"
    ".sr button{width:64px;height:42px;border:1px solid #d3d3d3;border-left:0;border-radius:0 40px 40px 0;background:#f8f8f8;font-size:15px;color:#0f0f0f}"
    ".side{width:220px}.chips{display:flex;flex-wrap:wrap;gap:12px;padding:16px 24px}"
    ".chip{background:#f2f2f2;border-radius:8px;padding:6px 12px;font-size:14px;font-weight:500}.chip.on{background:#0f0f0f;color:#fff}"
    ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(300px,1fr));gap:40px 16px;padding:8px 24px 24px}"
    ".th{position:relative;display:block;border-radius:12px;overflow:hidden;background:#e5e5e5;aspect-ratio:16/9}"
    ".th img{display:block;width:100%;height:100%;object-fit:cover}"
    ".dur{position:absolute;right:8px;bottom:8px;background:rgba(0,0,0,.8);color:#fff;font-size:12px;font-weight:500;padding:1px 4px;border-radius:4px}"
    ".info{display:flex;gap:12px;margin-top:12px}.av{flex:none;width:36px;height:36px;border-radius:50%;background:#ff0033;color:#fff;font-weight:bold;font-size:16px;text-align:center;line-height:36px}"
    ".tt{font-size:16px;font-weight:500;line-height:22px;color:#0f0f0f;display:block;max-height:44px;overflow:hidden}"
    ".ch{color:#606060;font-size:14px;line-height:20px}.empty{padding:80px 24px;text-align:center;color:#606060;font-size:16px}"
    ".hello{font-size:24px;color:#0f0f0f;margin-bottom:8px}"
    ".w{max-width:1000px;padding:24px}.big{display:block;position:relative;border-radius:12px;overflow:hidden;background:#000;aspect-ratio:16/9}"
    ".big img{position:absolute;left:0;top:0;width:100%;height:100%;object-fit:cover;opacity:.75}"
    ".pbtn{position:absolute;left:50%;top:50%;width:68px;height:48px;margin:-24px 0 0 -34px}"
    ".note{position:absolute;left:0;right:0;bottom:16px;text-align:center;color:#fff;font-size:14px}"
    ".vt{font-size:20px;font-weight:bold;margin:12px 0 8px;line-height:28px}"
    ".desc{background:#f2f2f2;border-radius:12px;padding:12px;font-size:14px;line-height:20px;margin-top:12px}"
    ".foot{color:#909090;font-size:12px;padding:8px 24px 24px}"
    ".wp{display:flex;gap:24px;padding:24px 24px 0;max-width:1720px;margin:0 auto;align-items:flex-start}.main{flex:1;min-width:0}.rel{width:400px;flex:none}"
    "@media (max-width:1016px){.wp{display:block}.rel{width:auto;margin-top:24px}}"
    "#bega-frame{position:relative;width:100%;aspect-ratio:16/9;border-radius:12px;overflow:hidden;background:#000}"
    "#bega-frame>#player,#bega-frame .html5-video-player{position:absolute!important;left:0!important;top:0!important;width:100%!important;height:100%!important}"
    "html{overflow:visible!important;background:#fff!important}body{background:#fff!important;color:#0f0f0f!important;position:static!important;width:auto!important;height:auto!important;overflow:visible!important;font-family:Roboto,Arial,sans-serif!important;font-size:14px!important}"
    ".rh{font-size:16px;font-weight:bold;margin:0 0 12px}.ri{display:flex;gap:8px;margin-bottom:10px}.ri .th{width:168px;flex:none;border-radius:8px}"
    ".ri .tt{font-size:14px;line-height:20px;max-height:40px}.ri .ch{font-size:12px;line-height:18px}.ri .dur{right:4px;bottom:4px}"
    ".sec{font-size:20px;font-weight:bold;padding:8px 24px 0}";
static void yt_header(struct sb *b, const char *q) {
    put(b, "<div class=\"top\"><a class=\"logo\" href=\"https://www.youtube.com/\"><svg class=\"play\" viewBox=\"0 0 29 20\"><rect width=\"29\" height=\"20\" rx=\"6\" fill=\"#ff0033\"/><polygon points=\"12,6 19,10 12,14\" fill=\"#fff\"/></svg>YouTube</a>");
    put(b, "<div class=\"sr\"><form action=\"https://www.youtube.com/results\"><input type=\"text\" name=\"search_query\" placeholder=\"Buscar\" value=\""); put_esc(b, q);
    put(b, "\"><button type=\"submit\">Buscar</button></form></div><div class=\"side\"><a class=\"login\" href=\"https://accounts.google.com/ServiceLogin?service=youtube&amp;continue=https%3A%2F%2Fwww.youtube.com%2F\"><svg viewBox=\"0 0 24 24\" width=\"22\" height=\"22\"><circle cx=\"12\" cy=\"12\" r=\"11\" fill=\"none\" stroke=\"#065fd4\" stroke-width=\"1.6\"/><circle cx=\"12\" cy=\"9.5\" r=\"3.6\" fill=\"#065fd4\"/><path d=\"M5.5 19c1.4-3 3.8-4.4 6.5-4.4s5.1 1.4 6.5 4.4\" fill=\"#065fd4\"/></svg>Iniciar sesión</a></div></div>");
}
static const char *YT_TOPICS[] = { "Todo", "Música", "Videojuegos", "Noticias", "Deportes", "Tecnología", "Ciencia", "Humor", "Cocina", "Programación", 0 };
static void yt_chips(struct sb *b, const char *q) {
    put(b, "<div class=\"chips\">");
    for (int i = 0; YT_TOPICS[i]; i++) {
        int on = i ? (slen_(q) == slen_(YT_TOPICS[i]) && has(q, YT_TOPICS[i])) : !q[0];
        put(b, on ? "<a class=\"chip on\" href=\"" : "<a class=\"chip\" href=\"");
        if (i) { put(b, "https://www.youtube.com/results?search_query="); urlenc_(b, YT_TOPICS[i]); } else put(b, "https://www.youtube.com/");
        put(b, "\">"); put(b, YT_TOPICS[i]); put(b, "</a>");
    }
    put(b, "</div>");
}
static void yt_initial(struct sb *b, const char *name) {          // la letra del canal, en el círculo
    char c[8] = "?"; int k = 0;
    if (name[0]) { c[k++] = name[0]; if ((unsigned char)name[0] >= 0xC0) while (k < 4 && ((unsigned char)name[k] & 0xC0) == 0x80) { c[k] = name[k]; k++; } c[k] = 0; }
    put_esc(b, c);
}
// Vídeos relacionados (columna de la derecha): formato nuevo (lockupViewModel) y antiguo (compactVideoRenderer)
#define NREL 40
static char last_watch[16], last_rel[NREL][16]; static int last_watch_n;
static struct { char id[16], title[200], ch[80], meta[80]; } wl[12]; static int nwl;     // vistos recientemente
static void mcpy_(void *d, const void *s, int n) { char *a = d; const char *c = s; while (n-- > 0) *a++ = *c++; }
static void wl_add(const char *id, const char *t, const char *c, const char *m) {
    int j = 0; for (int i = 0; i < nwl; i++) if (!(has(wl[i].id, id) && slen_(wl[i].id) == slen_(id))) { if (j != i) mcpy_(&wl[j], &wl[i], sizeof wl[0]); j++; }
    nwl = j; if (nwl == 12) nwl--;
    for (int i = nwl; i > 0; i--) mcpy_(&wl[i], &wl[i - 1], sizeof wl[0]);
    struct sb a = { wl[0].id, 0, 16 }; put(&a, id); struct sb bt = { wl[0].title, 0, 200 }; put(&bt, t); struct sb c2 = { wl[0].ch, 0, 80 }; put(&c2, c); struct sb d = { wl[0].meta, 0, 80 }; put(&d, m); nwl++;
}
static struct { char id[16], title[200], ch[80], meta[80], len[16]; } rel[NREL]; static int nrel;
static int yt_collect(const char *h, int n, const char *key, int keyl);
static void yt_related(const char *h, int n);
static void yt_card(struct sb *b, const char *id, const char *title, const char *ch, const char *meta, const char *len, int small);
static int yt_results(const char *path, const char *h, int n, struct sb *b) {
    char q[200]; qparam(path, "search_query", q, sizeof q);
    char bh[16] = ""; qparam(path, "bega", bh, sizeof bh);
    int as_home = bh[0] == 'i';                                    // inicio sin historial: tendencias
    if (as_home) {
        head(b, "YouTube", YT_CSS); yt_header(b, ""); yt_chips(b, "");
        put(b, "<div class=\"sec\">Para empezar</div><div class=\"grid\">");
        static char saved[sizeof rel]; int savedn = nrel; mcpy_(saved, rel, sizeof rel); nrel = 0;
        yt_collect(h, n, "\"videoRenderer\":{\"videoId\":\"", 28); yt_related(h, n);
        for (int j = 0; j < nrel; j++) { yt_card(b, rel[j].id, rel[j].title, rel[j].ch, rel[j].meta, rel[j].len, 0); yt_remember(rel[j].id, rel[j].title, rel[j].ch, rel[j].meta); }
        int got = nrel; mcpy_(rel, saved, sizeof rel); nrel = savedn;
        put(b, "</div>");
        if (!got) put(b, "<div class=\"empty\"><div class=\"hello\">Busca algo para empezar</div>Escribe arriba o toca un tema.</div>");
        put(b, "<p class=\"foot\">Vista de YouTube de Bega: sin anuncios ni rastreadores.</p></body></html>");
        return b->n;
    }
    char t[220]; t[0] = 0; { struct sb tb = { t, 0, 220 }; put(&tb, q); put(&tb, " - YouTube"); }
    head(b, t, YT_CSS); yt_header(b, q); yt_chips(b, q); put(b, "<div class=\"grid\">");
    int i = 0, cnt = 0;
    while (cnt < 30 && (i = find(h, n, i, "\"videoRenderer\":{\"videoId\":\"")) >= 0) {
        char id[24]; int p = json_str(h, n, i + 28, id, sizeof id);
        int end = find(h, n, p, "\"videoRenderer\":{"); if (end < 0) end = n;
        char title[300], ch[120], len[24], views[80], when[60];
        json_text_after(h, n, p, end, "\"title\":{", title, sizeof title);
        json_text_after(h, n, p, end, "\"ownerText\":{", ch, sizeof ch);
        json_text_after(h, n, p, end, "\"lengthText\":{", len, sizeof len);
        json_text_after(h, n, p, end, "\"viewCountText\":{", views, sizeof views);
        json_text_after(h, n, p, end, "\"publishedTimeText\":{", when, sizeof when);
        i = p;
        if (!id[0] || !title[0]) continue;
        cnt++;
        put(b, "<div><a class=\"th\" href=\"https://www.youtube.com/watch?v="); put(b, id); put(b, "\"><img src=\"https://i.ytimg.com/vi/"); put(b, id);
        put(b, "/mqdefault.jpg\" width=\"320\" height=\"180\" alt=\"\">");
        if (len[0]) { put(b, "<span class=\"dur\">"); put_esc(b, len); put(b, "</span>"); }
        put(b, "</a><div class=\"info\"><div class=\"av\">"); yt_initial(b, ch); put(b, "</div><div><a class=\"tt\" href=\"https://www.youtube.com/watch?v="); put(b, id);
        put(b, "\">"); put_esc(b, title); put(b, "</a><div class=\"ch\">"); put_esc(b, ch); put(b, "</div><div class=\"ch\">");
        put_esc(b, views);
        if (when[0]) { if (views[0]) put(b, " · "); put_esc(b, when); }
        put(b, "</div></div></div></div>");
        char meta[120]; struct sb mb = { meta, 0, 120 }; put(&mb, views); if (when[0]) { put(&mb, " · "); put(&mb, when); } if (len[0]) { put(&mb, " · "); put(&mb, len); }
        yt_remember(id, title, ch, meta);
    }
    if (cnt < 6) {                                               // formato nuevo (lockupViewModel)
        static char saved[sizeof rel]; int savedn = nrel; mcpy_(saved, rel, sizeof rel);
        nrel = 0; yt_related(h, n);
        for (int j = 0; j < nrel; j++) { yt_card(b, rel[j].id, rel[j].title, rel[j].ch, rel[j].meta, rel[j].len, 0); yt_remember(rel[j].id, rel[j].title, rel[j].ch, rel[j].meta); cnt++; }
        mcpy_(rel, saved, sizeof rel); nrel = savedn;
    }
    put(b, "</div>");
    if (!cnt) put(b, "<div class=\"empty\">YouTube no ha devuelto vídeos para esta búsqueda.</div>");
    put(b, "<p class=\"foot\">Vista de YouTube de Bega: sin anuncios ni rastreadores.</p></body></html>");
    return b->n;
}
static void rel_add(const char *id, const char *t, const char *c, const char *m, const char *l) {
    if (nrel >= NREL || !id[0] || !t[0]) return;
    for (int i = 0; i < nrel; i++) if (has(rel[i].id, id) && slen_(rel[i].id) == slen_(id)) return;
    struct sb a = { rel[nrel].id, 0, 16 }; put(&a, id); struct sb bt = { rel[nrel].title, 0, 200 }; put(&bt, t);
    struct sb c2 = { rel[nrel].ch, 0, 80 }; put(&c2, c); struct sb d = { rel[nrel].meta, 0, 80 }; put(&d, m); struct sb e = { rel[nrel].len, 0, 16 }; put(&e, l);
    nrel++;
}
static void yt_related(const char *h, int n) {                       // añade a rel[] (no lo vacía)
    int i = 0;
    while (nrel < NREL && (i = find(h, n, i, "\"lockupViewModel\":{")) >= 0) {
        int end = find(h, n, i + 18, "\"lockupViewModel\":{"); if (end < 0) end = i + 30000 < n ? i + 30000 : n;
        int st = i; i += 18;
        if (find(h, end, st, "LOCKUP_CONTENT_TYPE_VIDEO") < 0) continue;
        char id[16] = "", t[200] = "", c[80] = "", m[80] = "", l[16] = "", tmp[80]; int k;
        if ((k = find(h, end, st, "\"contentId\":\"")) >= 0) json_str(h, n, k + 13, id, sizeof id);
        if ((k = find(h, end, st, "\"lockupMetadataViewModel\":{\"title\":{\"content\":\"")) >= 0) json_str(h, n, k + 47, t, sizeof t);
        if ((k = find(h, end, st, "\"thumbnailBadgeViewModel\":{")) >= 0 && (k = find(h, end, k, "\"text\":\"")) >= 0) json_str(h, n, k + 8, l, sizeof l);
        int r = find(h, end, st, "\"metadataRows\":[");
        if (r >= 0) {
            int parts = 0, q = r;
            while (parts < 3 && (q = find(h, end, q, "\"text\":{\"content\":\"")) >= 0) {
                json_str(h, n, q + 19, tmp, sizeof tmp); q += 19;
                if (parts == 0) { struct sb x = { c, 0, 80 }; put(&x, tmp); }
                else { struct sb x = { m, slen_(m), 80 }; if (m[0]) put(&x, " · "); put(&x, tmp); }
                parts++;
            }
        }
        rel_add(id, t, c, m, l);
    }
    i = 0;
    while (nrel < NREL && (i = find(h, n, i, "\"compactVideoRenderer\":{\"videoId\":\"")) >= 0) {
        char id[16] = "", t[200] = "", c[80] = "", v[60] = "", w[40] = "", l[16] = "", m[80] = "";
        int p = json_str(h, n, i + 36, id, sizeof id);
        int end = find(h, n, p, "\"compactVideoRenderer\":{"); if (end < 0) end = n;
        json_text_after(h, n, p, end, "\"title\":{", t, sizeof t);
        json_text_after(h, n, p, end, "\"longBylineText\":{", c, sizeof c);
        json_text_after(h, n, p, end, "\"shortViewCountText\":{", v, sizeof v);
        json_text_after(h, n, p, end, "\"publishedTimeText\":{", w, sizeof w);
        json_text_after(h, n, p, end, "\"lengthText\":{", l, sizeof l);
        { struct sb x = { m, 0, 80 }; put(&x, v); if (w[0]) { if (v[0]) put(&x, " · "); put(&x, w); } }
        rel_add(id, t, c, m, l); i = p;
    }
}
static void yt_card(struct sb *b, const char *id, const char *title, const char *ch, const char *meta, const char *len, int small) {
    put(b, small ? "<div class=\"ri\">" : "<div>");
    put(b, "<a class=\"th\" href=\"https://www.youtube.com/watch?v="); put(b, id); put(b, "\"><img src=\"https://i.ytimg.com/vi/"); put(b, id);
    put(b, small ? "/mqdefault.jpg\" width=\"168\" height=\"94\" alt=\"\">" : "/mqdefault.jpg\" width=\"320\" height=\"180\" alt=\"\">");
    if (len && len[0]) { put(b, "<span class=\"dur\">"); put_esc(b, len); put(b, "</span>"); }
    put(b, "</a><div class=\"info\""); put(b, small ? " style=\"margin-top:0\">" : ">");
    if (!small) { put(b, "<div class=\"av\">"); yt_initial(b, ch); put(b, "</div>"); }
    put(b, "<div><a class=\"tt\" href=\"https://www.youtube.com/watch?v="); put(b, id); put(b, "\">"); put_esc(b, title);
    put(b, "</a><div class=\"ch\">"); put_esc(b, ch); put(b, "</div><div class=\"ch\">"); put_esc(b, meta); put(b, "</div></div></div></div>");
}
static int yt_watch(const char *path, const char *h, int n, struct sb *b) {
    char id[24]; qparam(path, "v", id, sizeof id);
    char title[300] = "", author[120] = "", desc[3000] = "", views[24] = "", secs[16] = "";
    int vd = find(h, n, 0, "\"videoDetails\":{");
    if (vd >= 0) {
        int end = vd + 20000 < n ? vd + 20000 : n, k;
        if ((k = find(h, end, vd, "\"title\":\"")) >= 0) json_str(h, n, k + 9, title, sizeof title);
        if ((k = find(h, end, vd, "\"author\":\"")) >= 0) json_str(h, n, k + 10, author, sizeof author);
        if ((k = find(h, end, vd, "\"shortDescription\":\"")) >= 0) json_str(h, n, k + 20, desc, sizeof desc);
        if ((k = find(h, end, vd, "\"viewCount\":\"")) >= 0) json_str(h, n, k + 13, views, sizeof views);
        if ((k = find(h, end, vd, "\"lengthSeconds\":\"")) >= 0) json_str(h, n, k + 17, secs, sizeof secs);
    }
    int cached = -1;
    if (!title[0]) for (int i = 0; i < ytc_n; i++) if (slen_(ytc[i].id) == slen_(id) && has(ytc[i].id, id)) cached = i;
    if (cached >= 0) {
        struct sb a = { title, 0, 300 }; put(&a, ytc[cached].title);
        struct sb c = { author, 0, 120 }; put(&c, ytc[cached].ch);
        struct sb d = { desc, 0, 3000 }; put(&d, ytc[cached].meta);
    }
    if (!title[0]) {                                             // sin datos: usar el título de la página
        int a = find(h, n, 0, "<title>"), e = a >= 0 ? find(h, n, a, "</title>") : -1;
        if (a >= 0 && e > a) strip_tags(h + a + 7, e - a - 7, title, sizeof title);
        if (!title[0]) { struct sb tb = { title, 0, 300 }; put(&tb, "Vídeo de YouTube"); }
    }
    nrel = 0; yt_related(h, n);
    head(b, title, YT_CSS); yt_header(b, ""); put(b, "<div class=\"wp\"><div class=\"main\">");
    // El reproductor oficial de YouTube (la página /embed) va en un marco: Bega lo une con esta página y
    // ejecuta su JavaScript. Mientras llega (o si no se puede), se ve la miniatura y se puede abrir aparte.
    if (id[0]) { put(b, "<div id=\"bega-frame\" data-bega-frame=\"https://www.youtube.com/embed/"); put(b, id); put(b, "?autoplay=1\"><!--bega-frame--><a class=\"big\" href=\"https://www.youtube.com/embed/"); put(b, id); put(b, "?autoplay=1\">"); }
    else put(b, "<div class=\"big\">");
    if (id[0]) { put(b, "<img src=\"https://i.ytimg.com/vi/"); put(b, id); put(b, "/hqdefault.jpg\" alt=\"\">"); }
    put(b, "<svg class=\"pbtn\" viewBox=\"0 0 68 48\"><rect width=\"68\" height=\"48\" rx=\"14\" fill=\"#ff0033\"/><polygon points=\"27,14 45,24 27,34\" fill=\"#fff\"/></svg><div class=\"note\">Pulsa para verlo con el reproductor de YouTube</div>");
    put(b, id[0] ? "</a><!--/bega-frame--></div>" : "</div>");
    put(b, "<div class=\"vt\">"); put_esc(b, title); put(b, "</div><div class=\"info\" style=\"margin-top:0\"><div class=\"av\">"); yt_initial(b, author);
    put(b, "</div><div><b style=\"font-size:16px\">"); put_esc(b, author); put(b, "</b><div class=\"ch\">");
    int any = 0;
    if (views[0]) {                                              // 1234567 → 1.234.567
        char f[40]; int L = slen_(views), k = 0;
        for (int j = 0; j < L && k < 36; j++) { f[k++] = views[j]; if ((L - j - 1) % 3 == 0 && j < L - 1) f[k++] = '.'; } f[k] = 0;
        put(b, f); put(b, " visualizaciones"); any = 1;
    }
    if (secs[0]) {
        int s = 0; for (int j = 0; secs[j]; j++) s = s * 10 + secs[j] - '0';
        char d[24]; struct sb db = { d, 0, 24 }; char x[12]; int m = s / 60, hh = m / 60; m %= 60; s %= 60;
        put(&db, any ? " · " : ""); if (hh) { int q = 0; char y[8]; int v = hh; do { y[q++] = (char)('0' + v % 10); v /= 10; } while (v); while (q) putn(&db, &y[--q], 1); put(&db, ":"); }
        x[0] = (char)('0' + m / 10); x[1] = (char)('0' + m % 10); x[2] = ':'; x[3] = (char)('0' + s / 10); x[4] = (char)('0' + s % 10); x[5] = 0;
        put(&db, hh || m >= 10 ? x : x + 1); put(b, d);
    }
    put(b, "</div></div></div>");
    if (desc[0]) {
        put(b, "<div class=\"desc\">");
        for (int j = 0; desc[j]; j++) {
            if (desc[j] == '\n') put(b, "<br>");
            else if (desc[j] == '<') put(b, "&lt;"); else if (desc[j] == '>') put(b, "&gt;"); else if (desc[j] == '&') put(b, "&amp;");
            else putn(b, desc + j, 1);
        }
        put(b, "</div>");
    }
    put(b, "</div><div class=\"rel\">");
    if (nrel) put(b, "<div class=\"rh\">Relacionados</div>");
    for (int i = 0; i < nrel; i++) { yt_card(b, rel[i].id, rel[i].title, rel[i].ch, rel[i].meta, rel[i].len, 1); yt_remember(rel[i].id, rel[i].title, rel[i].ch, rel[i].meta); }
    put(b, "</div></div><p class=\"foot\">Vista de YouTube de Bega: sin anuncios ni rastreadores.</p></body></html>");
    if (id[0] && title[0]) wl_add(id, title, author, "");
    if (id[0]) { last_watch_n = 0; for (int i = 0; i < nrel && i < NREL; i++) { struct sb x = { last_rel[i], 0, 16 }; put(&x, rel[i].id); last_watch_n++; } struct sb y = { last_watch, 0, 16 }; put(&y, id); }
    return b->n;
}
// Cualquier otra página de YouTube (canales, listas, vídeos de un canal, shorts...): una cuadrícula con los vídeos que traiga
static int yt_collect(const char *h, int n, const char *key, int keyl) {   // videoRenderer y parecidos -> rel[]
    int i = 0;
    while (nrel < NREL && (i = find(h, n, i, key)) >= 0) {
        char id[16] = "", t[200] = "", c[80] = "", v[60] = "", w[40] = "", l[16] = "", m[80] = "";
        int p = json_str(h, n, i + keyl, id, sizeof id);
        int end = find(h, n, p, key); if (end < 0) end = p + 20000 < n ? p + 20000 : n;
        json_text_after(h, n, p, end, "\"title\":{", t, sizeof t);
        if (!t[0]) json_text_after(h, n, p, end, "\"headline\":{", t, sizeof t);
        json_text_after(h, n, p, end, "\"ownerText\":{", c, sizeof c);
        if (!c[0]) json_text_after(h, n, p, end, "\"shortBylineText\":{", c, sizeof c);
        json_text_after(h, n, p, end, "\"viewCountText\":{", v, sizeof v);
        if (!v[0]) json_text_after(h, n, p, end, "\"shortViewCountText\":{", v, sizeof v);
        json_text_after(h, n, p, end, "\"publishedTimeText\":{", w, sizeof w);
        json_text_after(h, n, p, end, "\"lengthText\":{", l, sizeof l);
        { struct sb x = { m, 0, 80 }; put(&x, v); if (w[0]) { if (v[0]) put(&x, " · "); put(&x, w); } }
        rel_add(id, t, c, m, l); i = p;
    }
    return nrel;
}
static int yt_list(const char *path, const char *h, int n, struct sb *b) {
    char title[200] = "";
    int k = find(h, n, 0, "\"channelMetadataRenderer\":{\"title\":\"");
    if (k >= 0) json_str(h, n, k + 36, title, sizeof title);
    if (!title[0] && (k = find(h, n, 0, "<title>")) >= 0) { int e = find(h, n, k, "</title>"); if (e > k) strip_tags(h + k + 7, e - k - 7, title, sizeof title); }
    if (!title[0]) { struct sb tb = { title, 0, 200 }; put(&tb, "YouTube"); }
    static char saved[sizeof rel]; int savedn = nrel; mcpy_(saved, rel, sizeof rel);
    nrel = 0;
    yt_collect(h, n, "\"videoRenderer\":{\"videoId\":\"", 28);
    yt_collect(h, n, "\"gridVideoRenderer\":{\"videoId\":\"", 32);
    yt_collect(h, n, "\"playlistVideoRenderer\":{\"videoId\":\"", 36);
    yt_collect(h, n, "\"reelItemRenderer\":{\"videoId\":\"", 31);
    yt_related(h, n);                      // (añade también los «lockup» del formato nuevo)
    head(b, title, YT_CSS); yt_header(b, ""); 
    put(b, "<div class=\"sec\">"); put_esc(b, title); put(b, "</div><div class=\"grid\">");
    for (int i = 0; i < nrel; i++) { yt_card(b, rel[i].id, rel[i].title, rel[i].ch, rel[i].meta, rel[i].len, 0); yt_remember(rel[i].id, rel[i].title, rel[i].ch, rel[i].meta); }
    put(b, "</div>");
    if (!nrel) put(b, "<div class=\"empty\">Esta página de YouTube no trae vídeos que Bega sepa leer.</div>");
    put(b, "<p class=\"foot\">Vista de YouTube de Bega: sin anuncios ni rastreadores.</p></body></html>");
    mcpy_(rel, saved, sizeof rel); nrel = savedn;
    (void)path;
    return b->n;
}
// Lo visto y los recomendados se guardan (web.c los escribe en un archivo) para que el inicio no salga vacío
int sites_yt_save(char *out, int max) {
    struct sb b = { out, 0, max }; out[0] = 0;
    for (int i = 0; i < nwl; i++) { put(&b, "W\t"); put(&b, wl[i].id); put(&b, "\t"); put(&b, wl[i].title); put(&b, "\t"); put(&b, wl[i].ch); put(&b, "\n"); }
    for (int i = 0; i < nrel; i++) { put(&b, "R\t"); put(&b, rel[i].id); put(&b, "\t"); put(&b, rel[i].title); put(&b, "\t"); put(&b, rel[i].ch); put(&b, "\t"); put(&b, rel[i].meta); put(&b, "\t"); put(&b, rel[i].len); put(&b, "\n"); }
    return b.n;
}
void sites_yt_load(const char *s, int n) {
    int i = 0; nwl = 0; int nr = 0;
    while (i < n) {
        char f[6][200]; int nf = 0, k = 0; f[0][0] = 0;
        while (i < n && s[i] != '\n') { if (s[i] == '\t') { f[nf][k] = 0; if (nf < 5) nf++; k = 0; } else if (k < 198) f[nf][k++] = s[i]; i++; }
        f[nf][k] = 0; i++;
        if (f[0][0] == 'W' && nf >= 3 && nwl < 12) { struct sb a = { wl[nwl].id, 0, 16 }; put(&a, f[1]); struct sb c = { wl[nwl].title, 0, 200 }; put(&c, f[2]); struct sb d = { wl[nwl].ch, 0, 80 }; put(&d, f[3]); wl[nwl].meta[0] = 0; nwl++; }
        if (f[0][0] == 'R' && nf >= 5 && nr < NREL) { nrel = nr; rel_add(f[1], f[2], f[3], f[4], f[5]); nr = nrel; }
    }
    nrel = nr;
}
int sites_yt_has(void) { return nwl > 0 || nrel > 0; }
static int yt_home(const char *h, int n, struct sb *b) {
    head(b, "YouTube", YT_CSS); yt_header(b, ""); yt_chips(b, "");
    int any = 0;
    // 1) lo que trae la portada de YouTube (si trae algo: sin sesión suele venir vacía)
    static char saved[sizeof rel]; int savedn = nrel; mcpy_(saved, rel, sizeof rel);
    yt_related(h, n);
    if (nrel) { put(b, "<div class=\"grid\">"); for (int i = 0; i < nrel; i++) yt_card(b, rel[i].id, rel[i].title, rel[i].ch, rel[i].meta, rel[i].len, 0); put(b, "</div>"); any = 1; }
    mcpy_(rel, saved, sizeof rel); nrel = savedn;
    // 2) seguir viendo y recomendados a partir de lo último que has visto
    if (nwl) {
        put(b, "<div class=\"sec\">Vistos recientemente</div><div class=\"grid\">");
        for (int i = 0; i < nwl && i < 8; i++) yt_card(b, wl[i].id, wl[i].title, wl[i].ch, wl[i].meta, "", 0);
        put(b, "</div>"); any = 1;
    }
    if (nrel && !any) {}
    if (nrel) {
        put(b, "<div class=\"sec\">Recomendados</div><div class=\"grid\">");
        for (int i = 0; i < nrel; i++) yt_card(b, rel[i].id, rel[i].title, rel[i].ch, rel[i].meta, rel[i].len, 0);
        put(b, "</div>"); any = 1;
    }
    if (!any) put(b, "<div class=\"empty\"><div class=\"hello\">Busca algo para empezar</div>Escribe arriba o toca un tema. Cuando veas vídeos, aquí aparecerán los recomendados.</div>");
    put(b, "<p class=\"foot\">Vista de YouTube de Bega: sin anuncios ni rastreadores.</p></body></html>");
    return b->n;
}


// ---------------- Wikipedia: solo el artículo ----------------
static int wikipedia(const char *host, const char *path, const char *h, int n, struct sb *b) {
    int c0 = find(h, n, 0, "id=\"mw-content-text\""); if (c0 < 0) return -1;
    while (c0 > 0 && h[c0] != '<') c0--;
    int c1 = find(h, n, c0, "class=\"printfooter\""); if (c1 < 0) c1 = find(h, n, c0, "id=\"catlinks\""); if (c1 < 0) c1 = n;
    while (c1 > c0 && h[c1] != '<') c1--;
    char title[200] = ""; int t0 = find(h, n, 0, "id=\"firstHeading\"");
    if (t0 >= 0) { int g = t0; while (g < n && h[g] != '>') g++; int e = find(h, n, g, "</h1>"); if (e > g) strip_tags(h + g + 1, e - g - 1, title, sizeof title); }
    if (!title[0]) { struct sb tb = { title, 0, 200 }; put(&tb, "Wikipedia"); }
    char lang[8] = "es"; { int k = 0; while (host[k] && host[k] != '.' && k < 6) { lang[k] = host[k]; k++; } lang[k] = 0; }
    head(b, title, ".mw-editsection{display:none}.reference{display:none}.navbox{display:none}.noprint{display:none}"
                   ".mw-empty-elt{display:none}.metadata{display:none}.ambox{display:none}.sistersitebox{display:none}"
                   ".navbox-styles{display:none}.mw-references-wrap{color:#54595d}.reflist{color:#54595d}h2{color:#202122}h3{color:#202122}"
                   ".wtop{color:#54595d;font-size:14px}a{color:#3366cc}");
    put(b, "<p class=\"wtop\"><b>Wikipedia</b> · La enciclopedia libre</p>");
    put(b, "<form action=\"https://"); put(b, host); put(b, "/w/index.php\"><input type=\"text\" name=\"search\" value=\"\" placeholder=\"Buscar en Wikipedia\"></form>");
    put(b, "<h1>"); put_esc(b, title); put(b, "</h1>");
    int len = c1 - c0; if (len > b->max - b->n - 400) len = b->max - b->n - 400;
    if (len > 0) putn(b, h + c0, len);
    put(b, "<hr><p class=\"wtop\">Texto de Wikipedia, disponible bajo licencia CC BY-SA. Vista limpia de Bega.</p></body></html>");
    (void)path; (void)lang;
    return b->n;
}
int site_transform(const char *host, const char *path, const char *body, int bl, char *out, int max) {
    struct sb b = { out, 0, max }; out[0] = 0;
    if (has(host, "duckduckgo.com") && (pfx_(path, "/lite") || pfx_(path, "/html"))) return ddg(path, body, bl, &b);
    if (0 && has(host, "wikipedia.org")) return wikipedia(host, path, body, bl, &b);   // ya no hace falta: Bega Render dibuja Wikipedia tal cual
    int yt = !slen_(host) ? 0 : (has(host, "youtube.com") && !has(host, "music.") && !has(host, "studio."));
    if (has(host, "google.") && pfx_(path, "/sorry") && has(path, "youtube.com%2Fwatch") ) {   // YouTube pidió un captcha
        char cont[300]; qparam(path, "continue", cont, sizeof cont);
        int q = find(cont, slen_(cont), 0, "/watch"); if (q >= 0) return yt_watch(cont + q, body, 0, &b);
    }
    if (has(host, "google.") && pfx_(path, "/sorry") && has(path, "youtube.com/watch")) {
        char cont[300]; qparam(path, "continue", cont, sizeof cont);
        int q = find(cont, slen_(cont), 0, "/watch"); if (q >= 0) return yt_watch(cont + q, body, 0, &b);
    }
    if (yt) {
        if (pfx_(path, "/results")) return yt_results(path, body, bl, &b);
        if (pfx_(path, "/watch")) return yt_watch(path, body, bl, &b);
        if (path[0] == 0 || !slen_(path) || (path[0] == '/' && (path[1] == 0 || path[1] == '?'))) return yt_home(body, bl, &b);
        if (pfx_(path, "/shorts/")) {                               // un short: como un vídeo normal
            char w[60] = "/watch?v="; int k = 9; for (int i = 8; path[i] && path[i] != '?' && path[i] != '/' && k < 40; i++) w[k++] = path[i]; w[k] = 0;
            return yt_watch(w, body, bl, &b);
        }
        if (pfx_(path, "/@") || pfx_(path, "/channel/") || pfx_(path, "/c/") || pfx_(path, "/user/") || pfx_(path, "/playlist") || pfx_(path, "/feed/") || pfx_(path, "/hashtag/"))
            return yt_list(path, body, bl, &b);
    }
    return -1;
}

// Base64 de URL (a1aHR0cHM6Ly9...) → texto
int site_unwrap_bing(const char *url, char *out, int max) {
    if (!has(url, "bing.com/ck/a")) return 0;
    char u[600]; if (!qparam(url, "u", u, sizeof u) || u[0] != 'a' || u[1] != '1') return 0;
    int k = 0, bits = 0; unsigned acc = 0;
    for (const char *p = u + 2; *p && k < max - 1; p++) {
        int c = *p, v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : (c == '-' || c == '+') ? 62 : (c == '_' || c == '/') ? 63 : -1;
        if (v < 0) break;
        acc = acc << 6 | (unsigned)v; bits += 6;
        if (bits >= 8) { bits -= 8; out[k++] = (char)(acc >> bits & 255); }
    }
    out[k] = 0;
    return pfx_(out, "http");
}
