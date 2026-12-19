#include "spectrum.h"
#include <math.h>
#include <string.h>

_Static_assert(AUDIO_BLOCK <= HOP && HOP <= FFT_N, "at most one FFT per input block");

void fft_init(fft_t *f)
{
    f->filled=0;
    for (int i=0;i<FFT_N/2;++i) {
        float angle=6.28318530718f*i/FFT_N;
        f->cosine[i]=cosf(angle);
        f->sine[i]=-sinf(angle);
        f->window[i]=0.5f-0.5f*f->cosine[i];
        f->window[i+FFT_N/2]=1.0f-f->window[i];
    }
}

// Pick the driven I2S slot by AC energy. Some boards duplicate the mono ADC.
static int active_slot(const fft_t *f)
{
    float energy[2]={0};
    for (int i=1;i<FFT_N;++i) {
        for (int ch=0;ch<2;++ch) {
            float diff=f->pcm[i][ch]-f->pcm[i-1][ch];
            energy[ch]+=diff*diff;
        }
    }
    return energy[1]>energy[0];
}

static void transform(fft_t *f, spectrum_t *out)
{
    int slot=active_slot(f);
    int32_t sum=0;
    for (int i=0;i<FFT_N;++i) sum+=f->pcm[i][slot];
    float mean=(float)sum/FFT_N;
    // Bit-reversed input, periodic Hann window, forward radix-2 butterflies.
    for (int i=0,j=0;i<FFT_N;++i) {
        f->re[j]=(f->pcm[i][slot]-mean)*f->window[i];
        f->im[j]=0;
        int bit=FFT_N/2;
        while (bit && (j&bit)) { j^=bit; bit>>=1; }
        j^=bit;
    }
    for (int n=2;n<=FFT_N;n*=2) {
        int half=n/2;
        for (int base=0;base<FFT_N;base+=n) {
            for (int j=0,k=0;j<half;++j,k+=FFT_N/n) {
                int a=base+j,b=a+half;
                float r=f->re[b]*f->cosine[k]-f->im[b]*f->sine[k];
                float t=f->re[b]*f->sine[k]+f->im[b]*f->cosine[k];
                f->re[b]=f->re[a]-r; f->im[b]=f->im[a]-t;
                f->re[a]+=r; f->im[a]+=t;
            }
        }
    }
    // Single-sided amplitude corrected for the Hann coherent gain of 1/2.
    const float gain=4.0f/(FFT_N*32768.0f);
    for (int i=0;i<BINS;++i) {
        float p=(f->re[i]*f->re[i]+f->im[i]*f->im[i])*gain*gain;
        if (!i || i==BINS-1) p*=0.25f;
        out->db10[i]=p<=1e-12f ? -1200 : p>=1 ? 0 : (int16_t)lroundf(100*log10f(p));
    }
}

bool fft_feed(fft_t *f, const int16_t input[][2], spectrum_t *out)
{
    int n=FFT_N-f->filled;
    if (n>AUDIO_BLOCK) n=AUDIO_BLOCK;
    memcpy(f->pcm+f->filled,input,n*sizeof *input);
    f->filled+=n;
    if (f->filled<FFT_N) return false;
    transform(f,out);
    memmove(f->pcm,f->pcm+HOP,(FFT_N-HOP)*sizeof *input);
    memcpy(f->pcm+FFT_N-HOP,input+n,(AUDIO_BLOCK-n)*sizeof *input);
    f->filled=FFT_N-HOP+AUDIO_BLOCK-n;
    return true;
}

void sound_push(sound_t *v, const spectrum_t *frame)
{
    levels_t *d=v->data;
    if (!d || v->paused || v->error) return;
    d->live=*frame;
    for (int k=0;k<BINS;++k) {
        int db=frame->db10[k];
        if (!d->count || !v->hold || db>d->peak.db10[k]) d->peak.db10[k]=db;
        d->history[d->head][k]=(uint8_t)((5-db)/10);
    }
    d->head=(d->head+1)%HISTORY;
    if (d->count<HISTORY) ++d->count;
}

int sound_peak(const sound_t *v)
{
    if (!v->data || !v->data->count) return -1;
    const int16_t *db=v->data->live.db10;
    int best=3; // exclude DC and bins below 20 Hz
    for (int i=4;i<=sound_end(v);++i) if (db[i]>db[best]) best=i;
    return db[best]>-1200 ? best : -1;
}

int sound_bin(const sound_t *v, int x)
{
    int width=sound_right(v)-PLOT_X;
    if (x<=PLOT_X) return 0;
    if (x>=sound_right(v)) return sound_end(v);
    return ((x-PLOT_X)*sound_end(v)+width/2)/width;
}
