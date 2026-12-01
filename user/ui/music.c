// Bega OS — Música: tus MP3 (carpeta Música, Descargas...) con lista, pausa y siguiente. Creado por Arnau.
#include "ui.h"
#include "fs.h"
int bm_decode(const unsigned char *d, int len, const short **out, int *frames, int *rate);
void bm_close(void);
void snd_stop(void); void snd_play(const short *pcm, int frames, int rate, int from); int snd_pos(void); int snd_done(void);
void snd_pause(void); void snd_resume(void); int snd_state(void); int snd_present(void);
void web_audio_stop(void);
#define NT 120
struct mus { int nodes[NT], n, cur, playing, frames, rate, scroll, shuffle, repeat; const short *pcm; char msg[80]; int view, nall, nfav; };   // view: 0 todas, 1 favoritas   // repeat: 0 no, 1 la lista, 2 la canción
static int ends_mp3(const char *n) { int l = ustrlen(n); return l > 4 && n[l - 4] == '.' && (n[l - 3] | 32) == 'm' && (n[l - 2] | 32) == 'p' && n[l - 1] == '3'; }
static void scan(struct mus *m, int dir, int depth) {
    int k[160]; int n = fs_children(dir, k, 160);
    for (int i = 0; i < n && m->n < NT; i++) { struct fnode *f = fs_node(k[i]); if (!f) continue;
        if (f->dir) { if (depth < 3) scan(m, k[i], depth + 1); } else if (ends_mp3(f->name)) m->nodes[m->n++] = k[i]; }
}
// Favoritas: ~/.favoritas, un nombre de canción por línea
static int fav_node(void) { int h = fs_home(), e, f = fs_lookup(h, ".favoritas"); if (f < 0) f = fs_create(h, ".favoritas", 0, &e); return f; }
static int is_fav(const char *nm) {
    struct fnode *f = fs_node(fav_node()); if (!f || !f->data) return 0;
    int l = ustrlen(nm);
    for (int i = 0; i + l <= f->size; ) { int j = i; while (j < f->size && f->data[j] != '\n') j++;
        if (j - i == l) { int k = 0; while (k < l && f->data[i + k] == nm[k]) k++; if (k == l) return 1; }
        i = j + 1; }
    return 0;
}
static void fav_toggle(const char *nm) {
    int fn = fav_node(); struct fnode *f = fs_node(fn); if (!f) return;
    static char buf[4096]; int n = 0, l = ustrlen(nm), had = 0;
    for (int i = 0; i < f->size; ) { int j = i; while (j < f->size && f->data[j] != '\n') j++;
        int same = j - i == l; for (int k = 0; same && k < l; k++) if (f->data[i + k] != nm[k]) same = 0;
        if (same) had = 1; else if (j > i && n + (j - i) + 1 < 4000) { for (int k = i; k < j; k++) buf[n++] = f->data[k]; buf[n++] = '\n'; }
        i = j + 1; }
    if (!had && n + l + 1 < 4000) { for (int k = 0; k < l; k++) buf[n++] = nm[k]; buf[n++] = '\n'; }
    fs_write(fn, buf, n, 0); fs_mark_dirty();
}
static void rescan(struct mus *m) {
    int h = fs_home(), e; if (fs_lookup(h, "Música") < 0) fs_create(h, "Música", 1, &e);
    int curnode = m->cur >= 0 && m->cur < m->n ? m->nodes[m->cur] : -1;
    m->n = 0; scan(m, h, 0); m->nall = m->n;
    int k = 0; for (int i = 0; i < m->n; i++) { struct fnode *f = fs_node(m->nodes[i]); int fv = f && is_fav(f->name); if (m->view == 0 || fv) m->nodes[k++] = m->nodes[i]; }
    if (m->view == 1) m->n = k;
    m->nfav = 0; for (int i = 0; i < m->nall && m->view == 0; i++) { struct fnode *f = fs_node(m->nodes[i]); if (f && is_fav(f->name)) m->nfav++; }
    if (m->view == 1) m->nfav = m->n;
    m->cur = -1; for (int i = 0; i < m->n; i++) if (m->nodes[i] == curnode) m->cur = i;
}
static struct mus *M;
void music_open(struct win *w) { if (!w->state) { struct mus *m = w->state = ui_alloc(sizeof(struct mus)); m->cur = -1; } M = w->state; rescan(w->state); }
static void play(struct mus *m, int i) {
    if (i < 0 || i >= m->n) return;
    if (!snd_present()) { ustrcpy(m->msg, "Este equipo no tiene una tarjeta de sonido que Bega conozca.", 80); return; }
    struct fnode *f = fs_node(m->nodes[i]); if (!f || !f->data) return;
    web_audio_stop(); snd_stop();
    const short *pcm; int fr, rate;
    if (bm_decode((const unsigned char *)f->data, f->size, &pcm, &fr, &rate)) { ustrcpy(m->msg, "No se puede leer este MP3.", 80); m->playing = 0; return; }
    m->cur = i; m->frames = fr; m->rate = rate; m->playing = 1; m->msg[0] = 0; m->pcm = pcm;
    snd_play(pcm, fr, rate, 0);
}
void music_play_node(int node) {                        // desde Archivos
    extern void win_open(int a);
    win_open(APP_MUSIC);
    extern const struct app apps[]; (void)apps;
}
void music_open_node(int node) {                        // abrir un MP3: la Música, sonando esa canción
    extern void win_open(int a);
    win_open(APP_MUSIC); struct mus *m = M; if (!m) return;
    int i = 0; while (i < m->n && m->nodes[i] != node) i++;
    if (i == m->n) { if (m->n >= NT) return; m->nodes[m->n++] = node; }
    play(m, i);
}
static void tm(char *b, int ms) { char n[16]; int s = ms / 1000; b[0] = 0; ustrcat(b, itoa_u(n, (u64)(s / 60)), 16); ustrcat(b, s % 60 < 10 ? ":0" : ":", 16); ustrcat(b, itoa_u(n, (u64)(s % 60)), 16); }
#define ROW 40
static void star(Surf *s, int x, int y, u32 c, int full) {     // estrella de 5 puntas, 20 px
    static const char *SH[10] = { "    #     ", "   ###    ", "   ###    ", "##########", " ######## ", "  ######  ", "  ######  ", " ###  ### ", " ##    ## ", "#        #" };
    static const char *SO[10] = { "    #     ", "   # #    ", "   # #    ", "###   ### ", " #     #  ", "  #   #   ", "  # # #   ", " # #  # # ", " ##    ## ", "#        #" };
    for (int r = 0; r < 10; r++) for (int k = 0; k < 10; k++) if ((full ? SH : SO)[r][k] == '#') fill(s, x + k * 2, y + r * 2, 2, 2, c);
}
void music_draw(struct win *w, Surf *s, int x, int y, int ww, int hh) {
    struct mus *m = w->state; if (!m) return;
    fill(s, x, y, ww, hh, C_PANEL);
    // portada y controles
    int cx = x + 24, cy = y + 24;
    rrect(s, cx, cy, 120, 120, 22, accent == C_TXT ? 0x7C5CFF : accent, 255);
    for (int k = 0; k < 4; k++) { int hb = 18 + ((k * 37 + (m->playing && snd_state() == 1 ? (int)(bega_time() / 150000000) * 13 : 0)) % 40); fill(s, cx + 30 + k * 16, cy + 92 - hb, 9, hb, 0xFFFFFF); }
    struct fnode *cf = m->cur >= 0 ? fs_node(m->nodes[m->cur]) : 0;
    text(s, &B24, cx + 144, cy + 8, cf ? cf->name : "Música", C_TXT);
    text(s, &F16, cx + 144, cy + 44, cf ? (snd_state() == 1 ? "Sonando" : "En pausa") : "Elige una canción de la lista", C_TXT2);
    // barra
    int pos = cf ? (snd_state() ? snd_pos() : 0) : 0, dur = cf && m->rate ? (int)((long)m->frames * 1000 / m->rate) : 0;
    int bx = cx + 144, bw = ww - (bx - x) - 24, by = cy + 78;
    rrect(s, bx, by, bw, 6, 3, C_PANEL2, 255);
    if (dur > 0) { int f = (int)((long)bw * (pos > dur ? dur : pos) / dur); if (f > 0) rrect(s, bx, by, f, 6, 3, C_TXT, 255); }
    char a[16], b[16]; tm(a, pos); tm(b, dur); text(s, &F16, bx, by + 12, a, C_TXT3); text(s, &F16, bx + bw - text_w(&F16, b), by + 12, b, C_TXT3);
    // botones: anterior, play/pausa, siguiente
    int px = bx, py = cy + 104;
    rrect(s, px, py, 40, 32, 16, C_PANEL2, 255); text_c(s, &B16, px + 20, py + 7, "|<", C_TXT);
    rrect(s, px + 48, py, 56, 32, 16, C_TXT, 255); text_c(s, &B16, px + 76, py + 7, snd_state() == 1 ? "||" : ">", C_BG);
    rrect(s, px + 112, py, 40, 32, 16, C_PANEL2, 255); text_c(s, &B16, px + 132, py + 7, ">|", C_TXT);
    rrect(s, px + 170, py, 92, 32, 16, m->shuffle ? C_TXT : C_PANEL2, 255); text_c(s, &F16, px + 216, py + 7, "Aleatorio", m->shuffle ? C_BG : C_TXT);
    rrect(s, px + 270, py, 110, 32, 16, m->repeat ? C_TXT : C_PANEL2, 255); text_c(s, &F16, px + 325, py + 7, m->repeat == 2 ? "Repetir: una" : m->repeat ? "Repetir: todo" : "Repetir", m->repeat ? C_BG : C_TXT);
    if (m->msg[0]) text(s, &F16, px, py + 40, m->msg, C_ERR);
    // lista
    int ly = y + 176; fill(s, x, ly - 8, ww, 1, C_LINE);
    {   char t1[32] = "Todas (", t2[32] = "Favoritas (", z[12];
        ustrcat(t1, itoa_u(z, (u64)(m->view ? m->nall : m->n)), 32); ustrcat(t1, ")", 32); ustrcat(t2, itoa_u(z, (u64)m->nfav), 32); ustrcat(t2, ")", 32);
        rrect(s, x + 24, ly, 110, 28, 14, m->view == 0 ? C_TXT : C_PANEL2, 255); text_c(s, &F16, x + 79, ly + 5, t1, m->view == 0 ? C_BG : C_TXT);
        rrect(s, x + 142, ly, 130, 28, 14, m->view == 1 ? C_TXT : C_PANEL2, 255); text_c(s, &F16, x + 207, ly + 5, t2, m->view == 1 ? C_BG : C_TXT);
        text(s, &F16, x + 290, ly + 5, "Pulsa la estrella para guardar una canción en Favoritas.", C_TXT3);
        ly += 40; }
    if (!m->n && m->view == 1) { text(s, &F16, x + 24, ly + 10, "Aún no tienes favoritas. Vuelve a «Todas» y pulsa la estrella de una canción.", C_TXT3); return; }
    if (!m->n) { text(s, &F16, x + 24, ly + 10, "No hay MP3 en tu carpeta. Descarga alguno con Bega Web (se guardan en Descargas)", C_TXT3);
                 text(s, &F16, x + 24, ly + 32, "o ponlos en la carpeta Música.", C_TXT3); return; }
    int rows = (hh - (ly - y)) / ROW;   // (ly ya incluye las pestañas)
    if (m->scroll > m->n - rows) m->scroll = m->n - rows; if (m->scroll < 0) m->scroll = 0;
    for (int i = m->scroll; i < m->n && i - m->scroll < rows; i++) {
        int ry = ly + (i - m->scroll) * ROW; struct fnode *f = fs_node(m->nodes[i]); if (!f) continue;
        if (i == m->cur) rrect(s, x + 12, ry, ww - 24, ROW - 4, 10, C_HOVER, 255);
        char n[8]; itoa_u(n, (u64)(i + 1)); text(s, &F16, x + 28, ry + 9, n, C_TXT3);
        text(s, &F16, x + 60, ry + 9, f->name, i == m->cur ? C_TXT : C_TXT2);
        char kb[24], z[16]; ustrcpy(kb, itoa_u(z, (u64)(f->size / 1024)), 24); ustrcat(kb, " KB", 24);
        text(s, &F16, x + ww - 64 - text_w(&F16, kb), ry + 9, kb, C_TXT3);
        star(s, x + ww - 44, ry + 8, is_fav(f->name) ? 0xFFC107 : C_TXT3, is_fav(f->name));
    }
}
static u32 mrng;
static int next_of(struct mus *m) {                     // la siguiente: en orden o al azar; -1 si se acaba la lista
    if (!m->n) return -1;
    if (m->shuffle && m->n > 1) { if (!mrng) mrng = (u32)bega_time() | 1; int k; do { mrng ^= mrng << 13; mrng ^= mrng >> 17; mrng ^= mrng << 5; k = (int)(mrng % (u32)m->n); } while (k == m->cur); return k; }
    if (m->cur + 1 < m->n) return m->cur + 1;
    return m->repeat == 1 ? 0 : -1;
}
static void seek(struct mus *m, int ms) {               // saltar a un punto de la canción
    if (m->cur < 0 || !m->pcm || !m->rate) return;
    long f = (long)ms * m->rate / 1000; if (f < 0) f = 0; if (f >= m->frames) f = m->frames - 1;
    int paused = snd_state() == 2; snd_stop(); snd_play(m->pcm, m->frames, m->rate, (int)f); if (paused) snd_pause(); m->playing = 1;
}
void music_key(struct win *w, int cp, int code) {
    struct mus *m = w->state; if (!m) return;
    if (cp == ' ') { if (snd_state() == 1) snd_pause(); else if (snd_state() == 2) snd_resume(); else if (m->n) play(m, m->cur < 0 ? 0 : m->cur); }
    else if (code == K_RIGHT) seek(m, snd_pos() + 10000);
    else if (code == K_LEFT) seek(m, snd_pos() - 10000);
    else if (code == K_DOWN || code == K_UP) { int k = code == K_DOWN ? next_of(m) : (m->cur > 0 ? m->cur - 1 : 0); if (k >= 0) play(m, k); }
    damage_win(w);
}
void music_click(struct win *w, int x, int y) {
    struct mus *m = w->state; if (!m) return;
    int bx = 24 + 144, py = 24 + 104, ww = w->w - 2, bw = ww - bx - 24, by = 24 + 78;
    if (y >= by - 6 && y < by + 14 && x >= bx && x < bx + bw && m->cur >= 0 && m->rate) {   // clic en la barra: saltar ahí
        seek(m, (int)((long)(x - bx) * ((long)m->frames * 1000 / m->rate) / bw)); damage_win(w); return;
    }
    if (y >= py && y < py + 32) {
        if (x >= bx && x < bx + 40) play(m, m->cur > 0 ? m->cur - 1 : 0);
        else if (x >= bx + 48 && x < bx + 104) { if (snd_state() == 1) snd_pause(); else if (snd_state() == 2) snd_resume(); else play(m, m->cur < 0 ? 0 : m->cur); }
        else if (x >= bx + 112 && x < bx + 152) { int k = next_of(m); play(m, k >= 0 ? k : 0); }
        else if (x >= bx + 170 && x < bx + 262) m->shuffle = !m->shuffle;
        else if (x >= bx + 270 && x < bx + 380) m->repeat = (m->repeat + 1) % 3;
    } else if (y >= 176 && y < 204) {
        int v = x >= 24 && x < 134 ? 0 : x >= 142 && x < 272 ? 1 : -1;
        if (v >= 0 && v != m->view) { m->view = v; m->scroll = 0; rescan(m); }
    } else if (y >= 216) { int i = m->scroll + (y - 216) / ROW;
        if (i >= 0 && i < m->n) { if (x >= ww - 56) { struct fnode *f = fs_node(m->nodes[i]); if (f) { fav_toggle(f->name); rescan(m); } } else play(m, i); } }
    damage_win(w);
}
void music_tick(struct win *w) {
    struct mus *m = w->state; if (!m) return;
    if (m->playing && m->cur >= 0 && snd_state() == 0 && snd_done()) {
        if (m->repeat == 2) play(m, m->cur);
        else { int k = next_of(m); if (k >= 0) play(m, k); else m->playing = 0; } }
    damage_win(w);
}
void music_scroll(struct win *w, int d) { struct mus *m = w->state; if (m) { m->scroll -= d; damage_win(w); } }
// Para Mei: 0 reproducir/seguir, 1 pausa, 2 siguiente. Devuelve 0 si no hay canciones.
int ui_win_open(int a);
int music_cmd(int c) {
    extern void win_open(int a); extern void win_close(int a); extern int ui_focused(void); extern void ui_raise(int a);
    int prev = ui_focused(), opened = 0;
    if (!M || !ui_win_open(APP_MUSIC)) { win_open(APP_MUSIC); opened = 1; }   // se abre detrás: quien lo pidió (Mei) sigue delante
    struct mus *m = M; if (!m) return 0;
    int r = 1;
    if (c == 1) { if (snd_state() == 1) snd_pause(); }
    else {
        if (!m->n) rescan(m);
        if (!m->n) r = 0;
        else if (c == 0) { if (snd_state() == 2) snd_resume(); else if (snd_state() != 1) play(m, m->cur < 0 ? 0 : m->cur); }
        else { int k = next_of(m); play(m, k >= 0 ? k : 0); }
    }
    if (opened) { if (!r) win_close(APP_MUSIC); if (prev >= 0 && prev != APP_MUSIC) ui_raise(prev); }
    return r;
}
int music_now(char *name, int max, int *pos, int *len) {
    struct mus *m = M; if (!m || m->cur < 0 || m->cur >= m->n) return 0;
    int st = snd_state(); if (st != 1 && st != 2) return 0;
    struct fnode *f = fs_node(m->nodes[m->cur]); if (!f) return 0;
    ustrcpy(name, f->name, max); int l = ustrlen(name); if (l > 4) name[l - 4] = 0;
    *pos = snd_pos(); *len = m->rate ? (int)((long)m->frames * 1000 / m->rate) : 0;
    return st;
}
int music_shuffle(int on) { if (!M) { extern void win_open(int a); win_open(APP_MUSIC); } if (M) M->shuffle = on; return 1; }
