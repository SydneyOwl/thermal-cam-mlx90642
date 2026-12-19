#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { SAMPLE_HZ=16000, FFT_N=2048, BINS=FFT_N/2+1, AUDIO_BLOCK=160,
       HOP=SAMPLE_HZ/10, HISTORY=80, PLOT_X=29, PLOT_TOP=65, PLOT_BOTTOM=173 };
typedef struct {
    int16_t pcm[FFT_N][2];
    float re[FFT_N], im[FFT_N], window[FFT_N], cosine[FFT_N/2], sine[FFT_N/2];
    int filled;
} fft_t;
typedef struct { int16_t db10[BINS]; } spectrum_t;
typedef struct {
    spectrum_t live, peak;
    uint8_t history[HISTORY][BINS];
    unsigned head, count;
} levels_t;
typedef struct {
    levels_t *data;
    int span, cursor;
    bool water, hold, paused, choosing, four_seconds;
    const char *error;
} sound_t;

void fft_init(fft_t *f);
bool fft_feed(fft_t *f, const int16_t input[][2], spectrum_t *out);
void sound_push(sound_t *v, const spectrum_t *frame);
int sound_peak(const sound_t *v);
int sound_bin(const sound_t *v, int x);
static inline int sound_end(const sound_t *v) { return 64 << v->span; }
static inline int sound_right(const sound_t *v) { return v->water ? 282 : 311; }
static inline int bin_hz(int bin) { return (bin*SAMPLE_HZ + FFT_N/2)/FFT_N; }
