// Bega OS — reproducción de sonido en la interfaz (alimenta el anillo del controlador HD Audio)
#include "ui.h"
#define H_AUDIO 7
static const short *P; static int PN, PR, fed, state, have = -1, live;     // live: el búfer va creciendo (MSE)     // state: 0 parado, 1 sonando, 2 pausa
static short chime[48000 * 2 * 7 / 10];
static bega_lock_t SL;                       // la interfaz y el hilo del navegador usan el sonido a la vez
int snd_present(void) {
    if (have < 0) { struct bega_audio_info ai; have = bega_audio_info(H_AUDIO, &ai) == 0 && ai.present; }
    return have;
}
static int buffered(void) {                 // muestras (por canal) que aún están en el anillo
    struct bega_audio_info ai; if (bega_audio_info(H_AUDIO, &ai)) return 0;
    int b = (int)(ai.ring - 4096 - ai.freebytes) / 4; return b < 0 ? 0 : b;
}
void snd_stop(void) { bega_lock(&SL); if (state && snd_present()) bega_audio_stop(H_AUDIO); state = 0; P = 0; PN = 0; fed = 0; live = 0; bega_unlock(&SL); }
// MSE: el sonido sigue llegando; shift = muestras quitadas del principio del búfer
void snd_feed(const short *pcm, int frames, int shift) { bega_lock(&SL); P = pcm; PN = frames; fed -= shift; if (fed < 0) fed = 0; live = 1; bega_unlock(&SL); }
void snd_play(const short *pcm, int frames, int rate, int from) {
    if (!snd_present()) return;
    bega_lock(&SL);
    P = pcm; PN = frames; PR = rate; fed = from < 0 ? 0 : from > frames ? frames : from; live = 0;
    bega_audio_start(H_AUDIO, (u32)rate); state = 1;
    bega_unlock(&SL);
}
int snd_pos(void) {                          // posición en milisegundos
    if (!P || !PR) return 0;
    int f = fed - (state == 1 ? buffered() : 0); if (f < 0) f = 0;
    return (int)((long)f * 1000 / PR);
}
int snd_done(void) { return !live && P && fed >= PN && (state != 1 || buffered() < 64); }
void snd_pause(void) {
    bega_lock(&SL);
    if (state == 1) { fed -= buffered(); if (fed < 0) fed = 0; bega_audio_stop(H_AUDIO); state = 2; }
    bega_unlock(&SL);
}
void snd_resume(void) { bega_lock(&SL); if (state == 2 && P) { bega_audio_start(H_AUDIO, (u32)PR); state = 1; } bega_unlock(&SL); }
int snd_state(void) { return state; }
void snd_volume(int v) { if (snd_present()) bega_audio_volume(H_AUDIO, (u32)v); }
static int snd_poll_(void);
int snd_poll(void) { if (!bega_trylock(&SL)) return 0; int r = snd_poll_(); bega_unlock(&SL); return r; }
static int snd_poll_(void) {
    if (state != 1 || !P) return 0;
    if (fed >= PN) { if (live) return 0; if (buffered() < 64) { bega_audio_stop(H_AUDIO); state = 0; } return 0; }
    struct bega_audio_info ai; if (bega_audio_info(H_AUDIO, &ai)) return 0;
    int room = (int)ai.freebytes / 4 - 256;
    if (room < 1024) return 0;
    int n = PN - fed; if (n > room) n = room;
    i64 w = bega_audio_write(H_AUDIO, P + (long)fed * 2, (u64)n * 4);
    if (w > 0) fed += (int)(w / 4);
    return 0;
}
// Seno aproximado (parábola), fase 0..65535
static int sn(u32 ph) {
    int x = (int)(ph & 0xFFFF) - 32768;                  // -π..π  →  -32768..32767
    int y = (int)((long)x * (32768 - (x < 0 ? -x : x)) >> 13);   // 4x(1-|x|)
    return -y;
}
// Sonido de bienvenida: dos notas suaves
void snd_chime(void) {
    if (!snd_present() || state == 1) return;
    int N = (int)(sizeof chime / 4);
    static const int f1 = 659, f2 = 988;
    u32 p1 = 0, p2 = 0;
    for (int i = 0; i < N; i++) {
        int t = i, e1 = t < 600 ? t * 32 / 600 : 32 * (N - t) / N, e2 = 0;
        if (t >= 6000) { int u = t - 6000; e2 = u < 600 ? u * 32 / 600 : 32 * (N - t) / (N - 6000); }
        p1 += (u32)(f1 * 65536 / 48000); p2 += (u32)(f2 * 65536 / 48000);
        int v = (sn(p1) * e1 + sn(p2) * e2) / 32 / 5;
        chime[i * 2] = chime[i * 2 + 1] = (short)v;
    }
    snd_play(chime, N, 48000, 0);
}
