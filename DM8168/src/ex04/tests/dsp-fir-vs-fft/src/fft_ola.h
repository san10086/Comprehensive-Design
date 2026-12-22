#ifndef EX04_FFT_OLA_H
#define EX04_FFT_OLA_H
#include <stdint.h>
/* Linear convolution: 1024 + 512 - 1 <= 2048. */
#define FFT_N 2048
#define FFT_TAIL 511
typedef struct { float re, im; } FftPair;
typedef struct {
    FftPair x[FFT_N], filter[FFT_N], twiddle[FFT_N/2], overlap[FFT_TAIL];
    uint16_t reverse[FFT_N];
} FftOla;
void fft_ola_init(FftOla *s, const int16_t *left, const int16_t *right);
int fft_ola_process(FftOla *s, int16_t *pcm, int frames);
#endif
