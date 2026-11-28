// Bega OS — MP3 a PCM (minimp3, CC0). Todo en memoria: 16 bits, estéreo, 44100 o 48000 Hz.
#include <stdlib.h>
#include <string.h>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#include "minimp3.h"
#include "ext.h"

static short *pcm; static int nfr, rate_out;
static char err[80];
const char *bm_error(void) { return err; }
void bm_close(void) { free(pcm); pcm = 0; nfr = 0; }
// Devuelve 0 si va bien. *frames: muestras por canal, *rate: 44100 o 48000.
int bm_decode(const unsigned char *d, int len, const short **out, int *frames, int *rate) {
    bm_close(); err[0] = 0;
    static mp3dec_t dec; mp3dec_init(&dec);
    // saltar la etiqueta ID3v2
    if (len > 10 && d[0] == 'I' && d[1] == 'D' && d[2] == '3') {
        int sz = ((d[6] & 127) << 21) | ((d[7] & 127) << 14) | ((d[8] & 127) << 7) | (d[9] & 127);
        if (sz + 10 < len) { d += sz + 10; len -= sz + 10; }
    }
    int cap = 0, n = 0, hz = 0; short *raw = 0;
    short tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
    while (len > 0) {
        mp3dec_frame_info_t fi;
        int s = mp3dec_decode_frame(&dec, d, len, tmp, &fi);
        if (!fi.frame_bytes) break;
        d += fi.frame_bytes; len -= fi.frame_bytes;
        if (!s) continue;
        if (!hz) hz = fi.hz;
        if (n + s > 48000 * 60 * 20) break;                          // como mucho 20 minutos
        if (n + s > cap) { cap = (n + s) * 2 + 65536;
            short *nr = realloc(raw, (size_t)cap * 4); if (!nr) break; raw = nr; }
        for (int i = 0; i < s; i++) { short l = tmp[i * fi.channels], r = fi.channels > 1 ? tmp[i * fi.channels + 1] : l; raw[(n + i) * 2] = l; raw[(n + i) * 2 + 1] = r; }
        n += s;
    }
    if (!n || !hz) { free(raw); strcpy(err, "No es un MP3 que Bega sepa leer."); return -1; }
    if (hz == 44100 || hz == 48000) { pcm = raw; nfr = n; rate_out = hz; }
    else {                                                       // otras frecuencias: a 48 kHz (interpolación lineal)
        long long m = (long long)n * 48000 / hz;
        pcm = malloc((size_t)m * 4 + 4); if (!pcm) { free(raw); strcpy(err, "No hay memoria para el audio."); return -1; }
        for (long long i = 0; i < m; i++) {
            long long p = i * hz; int a = (int)(p / 48000), f = (int)(p % 48000), b = a + 1 < n ? a + 1 : a;
            for (int c = 0; c < 2; c++) pcm[i * 2 + c] = (short)((raw[a * 2 + c] * (48000 - f) + raw[b * 2 + c] * f) / 48000);
        }
        free(raw); nfr = (int)m; rate_out = 48000;
    }
    *out = pcm; *frames = nfr; *rate = rate_out; return 0;
}
