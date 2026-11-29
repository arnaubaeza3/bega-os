// Bega OS — Música: tus MP3 (carpeta Música, Descargas...) con lista, pausa y siguiente. Creado por Arnau.
#include "ui.h"
#include "fs.h"
int bm_decode(const unsigned char *d, int len, const short **out, int *frames, int *rate);
void bm_close(void);
void snd_stop(void); void snd_play(const short *pcm, int frames, int rate, int from); int snd_pos(void); int snd_done(void);
void snd_pause(void); void snd_resume(void); int snd_state(void); int snd_present(void);
void web_audio_stop(void);
#define NT 120
struct mus { int nodes[NT], n, cur, playing, frames, rate, scroll; char msg[80]; };
static int ends_mp3(const char *n) { int l = ustrlen(n); return l > 4 && n[l - 4] == '.' && (n[l - 3] | 32) == 'm' && (n[l - 2] | 32) == 'p' && n[l - 1] == '3'; }
static void scan(struct mus *m, int dir, int depth) {
    int k[160]; int n = fs_children(dir, k, 160);
    for (int i = 0; i < n && m->n < NT; i++) { struct fnode *f = fs_node(k[i]); if (!f) continue;
        if (f->dir) { if (depth < 3) scan(m, k[i], depth + 1); } else if (ends_mp3(f->name)) m->nodes[m->n++] = k[i]; }
}
static void rescan(struct mus *m) {
    int h = fs_home(), e; if (fs_lookup(h, "Música") < 0) fs_create(h, "Música", 1, &e);
    m->n = 0; scan(m, h, 0);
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
    m->cur = i; m->frames = fr; m->rate = rate; m->playing = 1; m->msg[0] = 0;
    snd_play(pcm, fr, rate, 0);
}
void music_play_node(int node) {                        // desde Archivos
    extern void win_open(int a);
    win_open(APP_MUSIC);
    extern const struct app apps[]; (void)apps;
}
static void tm(char *b, int ms) { char n[16]; int s = ms / 1000; b[0] = 0; ustrcat(b, itoa_u(n, (u64)(s / 60)), 16); ustrcat(b, s % 60 < 10 ? ":0" : ":", 16); ustrcat(b, itoa_u(n, (u64)(s % 60)), 16); }
#define ROW 40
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
    if (m->msg[0]) text(s, &F16, px + 170, py + 7, m->msg, C_ERR);
    // lista
    int ly = y + 176; fill(s, x, ly - 8, ww, 1, C_LINE);
    if (!m->n) { text(s, &F16, x + 24, ly + 10, "No hay MP3 en tu carpeta. Descarga alguno con Bega Web (se guardan en Descargas)", C_TXT3);
                 text(s, &F16, x + 24, ly + 32, "o ponlos en la carpeta Música.", C_TXT3); return; }
    int rows = (hh - (ly - y)) / ROW;
    if (m->scroll > m->n - rows) m->scroll = m->n - rows; if (m->scroll < 0) m->scroll = 0;
    for (int i = m->scroll; i < m->n && i - m->scroll < rows; i++) {
        int ry = ly + (i - m->scroll) * ROW; struct fnode *f = fs_node(m->nodes[i]); if (!f) continue;
        if (i == m->cur) rrect(s, x + 12, ry, ww - 24, ROW - 4, 10, C_HOVER, 255);
        char n[8]; itoa_u(n, (u64)(i + 1)); text(s, &F16, x + 28, ry + 9, n, C_TXT3);
        text(s, &F16, x + 60, ry + 9, f->name, i == m->cur ? C_TXT : C_TXT2);
        char kb[24], z[16]; ustrcpy(kb, itoa_u(z, (u64)(f->size / 1024)), 24); ustrcat(kb, " KB", 24);
        text(s, &F16, x + ww - 28 - text_w(&F16, kb), ry + 9, kb, C_TXT3);
    }
}
void music_click(struct win *w, int x, int y) {
    struct mus *m = w->state; if (!m) return;
    int bx = 24 + 144, py = 24 + 104;
    if (y >= py && y < py + 32) {
        if (x >= bx && x < bx + 40) play(m, m->cur > 0 ? m->cur - 1 : 0);
        else if (x >= bx + 48 && x < bx + 104) { if (snd_state() == 1) snd_pause(); else if (snd_state() == 2) snd_resume(); else play(m, m->cur < 0 ? 0 : m->cur); }
        else if (x >= bx + 112 && x < bx + 152) play(m, m->cur + 1 < m->n ? m->cur + 1 : 0);
    } else if (y >= 176) { int i = m->scroll + (y - 176) / ROW; if (i >= 0 && i < m->n) play(m, i); }
    damage_win(w);
}
void music_tick(struct win *w) {
    struct mus *m = w->state; if (!m) return;
    if (m->playing && m->cur >= 0 && snd_state() == 0 && snd_done()) { if (m->cur + 1 < m->n) play(m, m->cur + 1); else m->playing = 0; }
    damage_win(w);
}
void music_scroll(struct win *w, int d) { struct mus *m = w->state; if (m) { m->scroll -= d; damage_win(w); } }
// Para Mei: 0 reproducir/seguir, 1 pausa, 2 siguiente. Devuelve 0 si no hay canciones.
int music_cmd(int c) {
    extern void win_open(int a);
    if (!M) win_open(APP_MUSIC);
    struct mus *m = M; if (!m) return 0;
    if (c == 1) { if (snd_state() == 1) snd_pause(); return 1; }
    if (!m->n) rescan(m);
    if (!m->n) return 0;
    if (c == 0) { if (snd_state() == 2) snd_resume(); else if (snd_state() != 1) play(m, m->cur < 0 ? 0 : m->cur); }
    else play(m, m->cur + 1 < m->n ? m->cur + 1 : 0);
    return 1;
}
