#include "fft_ola.h"
#include <math.h>
#include <string.h>

/* Iterative radix-2 decimation in time. Inverse scaling is fused into
 * PCM conversion so the overlap remains in unnormalized float units. */
static void transform(const FftOla *s, FftPair *v, int inverse)
{
    int i, j, width, half, step, base;
    for (i=0; i<FFT_N; ++i) {
        j=s->reverse[i];
        if (i<j) {
            FftPair tmp=v[i]; v[i]=v[j]; v[j]=tmp;
        }
    }
    for (width=2; width<=FFT_N; width*=2) {
        half=width/2;
        step=FFT_N/width;
        for (base=0; base<FFT_N; base+=width) {
            for (j=0; j<half; ++j) {
                FftPair a=v[base+j], b=v[base+j+half], w=s->twiddle[j*step];
                float wi=inverse ? -w.im : w.im;
                float r=b.re*w.re-b.im*wi, q=b.im*w.re+b.re*wi;
                v[base+j].re=a.re+r; v[base+j].im=a.im+q;
                v[base+j+half].re=a.re-r; v[base+j+half].im=a.im-q;
            }
        }
    }
}

void fft_ola_init(FftOla *s, const int16_t *left, const int16_t *right)
{
    int i, j, k, rev;
    memset(s,0,sizeof(*s));
    for (i=0; i<FFT_N; ++i) {
        rev=0; k=i;
        for (j=1; j<FFT_N; j*=2) { rev=2*rev+(k&1); k>>=1; }
        s->reverse[i]=(uint16_t)rev;
    }
    for (i=0; i<FFT_N/2; ++i) {
        double phase=-6.2831853071795864769*i/FFT_N;
        s->twiddle[i].re=(float)cos(phase);
        s->twiddle[i].im=(float)sin(phase);
    }
    /* For real mono x, x*(hL+i hR) gives both ears with one IFFT. */
    for (i=0; i<=FFT_TAIL; ++i) {
        s->filter[i].re=left[i]*(1.0f/32768);
        s->filter[i].im=right[i]*(1.0f/32768);
    }
    transform(s,s->filter,0);
}

static int16_t to_pcm(float x)
{
    float y=x*(1.0f/FFT_N);
    if (y>=32767.0f) return 32767;
    if (y<=-32768.0f) return -32768;
    return (int16_t)(int)(y>=0 ? y+0.5f : y-0.5f);
}

int fft_ola_process(FftOla *s, int16_t *pcm, int frames)
{
    int i;
    if (!s || !pcm || frames<1 || frames>1024) return -1;
    memset(s->x,0,sizeof(s->x));
    for (i=0; i<frames; ++i)
        s->x[i].re=(float)(((int)pcm[2*i]+pcm[2*i+1])/2);
    transform(s,s->x,0);
    for (i=0; i<FFT_N; ++i) {
        FftPair a=s->x[i], b=s->filter[i];
        s->x[i].re=a.re*b.re-a.im*b.im;
        s->x[i].im=a.re*b.im+a.im*b.re;
    }
    transform(s,s->x,1);
    /* Add before saving: even blocks shorter than 511 preserve old tail. */
    for (i=0; i<FFT_TAIL; ++i) {
        s->x[i].re+=s->overlap[i].re;
        s->x[i].im+=s->overlap[i].im;
    }
    memcpy(s->overlap,s->x+frames,sizeof(s->overlap));
    for (i=0; i<frames; ++i) {
        pcm[2*i]=to_pcm(s->x[i].re);
        pcm[2*i+1]=to_pcm(s->x[i].im);
    }
    return 0;
}
