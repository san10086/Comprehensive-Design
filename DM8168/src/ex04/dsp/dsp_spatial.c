#include "dsp_spatial.h"

#include <limits.h>
#include <string.h>

#ifndef EX04_EXTERNAL_HRIR
#include "dsp_spatial_coefficients.inc"
#endif

/* TI CGT builds the board-tested C674x MPY2 kernel. The host compiler path
 * is for numerical regression only, not evidence of target performance. */
#ifdef __TI_COMPILER_VERSION__
#include <c6x.h>
typedef __int40_t SpatialWide;
#else
typedef int64_t SpatialWide;
#endif

static int16_t spatial_quantize(int64_t value, unsigned shift)
{
    int64_t half = (int64_t)1 << (shift - 1u);
    int64_t rounded = value >= 0 ? (value + half) >> shift :
            -(((-value) + half) >> shift);
    return (int16_t)(rounded > INT16_MAX ? INT16_MAX :
            rounded < INT16_MIN ? INT16_MIN : rounded);
}

static void spatial_prepare_fir(DspSpatialFir *fir,
        const int16_t *left, const int16_t *right)
{
    int k;
    memset(fir->samples, 0, sizeof(fir->samples));
    for (k = 0; k < DSP_SPATIAL_HRIR_LENGTH; ++k) {
        fir->reversed[0][k] = left[DSP_SPATIAL_HRIR_LENGTH - 1 - k];
        fir->reversed[1][k] = right[DSP_SPATIAL_HRIR_LENGTH - 1 - k];
    }
}

/* Four independent 40-bit lanes per ear, 128 products/lane, bounded by 2^37.
 * Combining in 64 bits covers a 512-tap sum of +2^39 and two sources of +2^40.
 * x may be halfword aligned; only coefficient loads require word alignment. */
static inline void spatial_dot_pair(const int16_t *restrict x,
        const int16_t *restrict hl, const int16_t *restrict hr,
        int64_t *left, int64_t *right)
{
    SpatialWide l0=0, l1=0, l2=0, l3=0, r0=0, r1=0, r2=0, r3=0;
    int k;
#ifdef __TI_COMPILER_VERSION__
    _nassert(((uintptr_t)hl & 3u) == 0u);
    _nassert(((uintptr_t)hr & 3u) == 0u);
#pragma MUST_ITERATE(128, 128, 128)
#endif
    for (k = 0; k < DSP_SPATIAL_HRIR_LENGTH; k += 4) {
#ifdef __TI_COMPILER_VERSION__
        int x0 = (int)_mem4_const(x+k);
        int x1 = (int)_mem4_const(x+k+2);
        long long a = _mpy2ll(x0, (int)_amem4_const(hl+k));
        long long b = _mpy2ll(x1, (int)_amem4_const(hl+k+2));
        long long c = _mpy2ll(x0, (int)_amem4_const(hr+k));
        long long d = _mpy2ll(x1, (int)_amem4_const(hr+k+2));
        l0 += (int)_loll(a); l1 += (int)_hill(a);
        l2 += (int)_loll(b); l3 += (int)_hill(b);
        r0 += (int)_loll(c); r1 += (int)_hill(c);
        r2 += (int)_loll(d); r3 += (int)_hill(d);
#else
        l0 += (int32_t)x[k]*hl[k]; l1 += (int32_t)x[k+1]*hl[k+1];
        l2 += (int32_t)x[k+2]*hl[k+2]; l3 += (int32_t)x[k+3]*hl[k+3];
        r0 += (int32_t)x[k]*hr[k]; r1 += (int32_t)x[k+1]*hr[k+1];
        r2 += (int32_t)x[k+2]*hr[k+2]; r3 += (int32_t)x[k+3]*hr[k+3];
#endif
    }
    *left = (int64_t)l0+l1+l2+l3;
    *right = (int64_t)r0+r1+r2+r3;
}

static void spatial_keep_history(DspSpatialFir *fir, int frames)
{
    memmove(fir->samples, fir->samples + frames,
            DSP_SPATIAL_HRIR_LENGTH * sizeof(fir->samples[0]));
}

#ifndef EX04_EXTERNAL_HRIR
static int spatial_prepare_direction(DspSpatialState *state, int direction)
{
    int index = hrir_direction_index(direction);
    if (index < 0) return -1;
    spatial_prepare_fir(&state->sourceA,
            kHrirCoefficients[index][0], kHrirCoefficients[index][1]);
    state->preparedDirection = direction;
    state->preparedDual = 0;
    return 0;
}

static int spatial_prepare_dual(DspSpatialState *state, int a, int b)
{
    int ia = hrir_direction_index(a);
    int ib = hrir_direction_index(b);
    if (ia < 0 || ib < 0) return -1;
    spatial_prepare_fir(&state->sourceA,
            kHrirCoefficients[ia][0], kHrirCoefficients[ia][1]);
    spatial_prepare_fir(&state->sourceB,
            kHrirCoefficients[ib][0], kHrirCoefficients[ib][1]);
    state->preparedDirection = a;
    state->preparedSecondDirection = b;
    state->preparedDual = 1;
    return 0;
}
#else
static int spatial_prepare_direction(DspSpatialState *state, int direction)
{
    (void)state; (void)direction;
    return -1; /* RPE requires an explicit coefficient configuration. */
}
static int spatial_prepare_dual(DspSpatialState *state, int a, int b)
{
    (void)state; (void)a; (void)b;
    return -1;
}
#endif

void dsp_spatial_reset(DspSpatialState *state)
{
    if (state != 0) {
        memset(state, 0, sizeof(*state));
        state->preparedDirection = -1;
        state->preparedSecondDirection = -1;
    }
}

int dsp_spatial_load_hrir(DspSpatialState *state, int directionA,
        int directionB, const int16_t *leftA, const int16_t *rightA,
        const int16_t *leftB, const int16_t *rightB)
{
    if (!state || !leftA || !rightA || directionA < 0 ||
            ((leftB == 0) != (rightB == 0)) || (leftB && directionB < 0))
        return -1;
    dsp_spatial_reset(state);
    spatial_prepare_fir(&state->sourceA, leftA, rightA);
    if (leftB) spatial_prepare_fir(&state->sourceB, leftB, rightB);
    state->preparedDirection = directionA;
    state->preparedSecondDirection = directionB;
    state->preparedDual = leftB != 0;
    return 0;
}

int dsp_spatial_process_inplace(DspSpatialState *state, int16_t *pcm,
        int frames, int direction)
{
    int n;
    DspSpatialFir *fir;
    if (!state || !pcm || frames < 1 || frames > DSP_SPATIAL_MAX_BLOCK_FRAMES)
        return -1;
    if (((state->preparedDirection != direction) || state->preparedDual) &&
            spatial_prepare_direction(state, direction) < 0) return -1;
    fir = &state->sourceA;
    for (n = 0; n < frames; ++n)
        fir->samples[DSP_SPATIAL_HRIR_LENGTH+n] =
                (int16_t)(((int32_t)pcm[2*n] + pcm[2*n+1]) / 2);
    for (n = 0; n < frames; ++n) {
        int64_t left, right;
        spatial_dot_pair(fir->samples+n+1, fir->reversed[0], fir->reversed[1],
                &left, &right);
        pcm[2*n] = spatial_quantize(left, 15u);
        pcm[2*n+1] = spatial_quantize(right, 15u);
    }
    spatial_keep_history(fir, frames);
    return 0;
}

int dsp_spatial_process_float(DspSpatialState *state, const int16_t *pcm,
        int frames, int dual, float *outA, float *outB)
{
    int n, source;
    if (!state || !pcm || !outA || (dual && !outB) || frames < 1 ||
            frames > DSP_SPATIAL_MAX_BLOCK_FRAMES ||
            state->preparedDirection < 0 || !!state->preparedDual != !!dual) return -1;
    for (source = 0; source < (dual ? 2 : 1); ++source) {
        DspSpatialFir *fir = source ? &state->sourceB : &state->sourceA;
        float *out = source ? outB : outA;
        for (n = 0; n < frames; ++n)
            fir->samples[DSP_SPATIAL_HRIR_LENGTH+n] = dual ? pcm[2*n+source] :
                    (int16_t)(((int32_t)pcm[2*n] + pcm[2*n+1]) / 2);
        for (n = 0; n < frames; ++n) {
            int64_t left, right;
            spatial_dot_pair(fir->samples+n+1, fir->reversed[0], fir->reversed[1], &left, &right);
            out[2*n] = (float)left * (1.0f/32768.0f);
            out[2*n+1] = (float)right * (1.0f/32768.0f);
        }
        spatial_keep_history(fir, frames);
    }
    return 0;
}

int dsp_spatial_process_motion_float(DspSpatialState *state, const int16_t *pcm,
        int frames, const int16_t bank[][2][512], int directions, const float *position, float *out,
        int *fadeRemaining, int advanceFade)
{
    DspSpatialFir *fir=&state->sourceA;
    int n;
    if(frames<1 || frames>DSP_SPATIAL_MAX_BLOCK_FRAMES || directions<2) return -1;
    for(n=0;n<frames;++n) fir->samples[512+n]=(int16_t)(((int32_t)pcm[2*n]+pcm[2*n+1])/2);
    for(n=0;n<frames;++n) {
        float index=position[n]*(directions/360.0f);
        int a=(int)index, b;
        float mix;
        int64_t al,ar,bl,br;
        if(a>=directions) a=0;
        b=(a+1)%directions; mix=index-(int)index;
        spatial_dot_pair(fir->samples+n+1,bank[a][0],bank[a][1],&al,&ar);
        spatial_dot_pair(fir->samples+n+1,bank[b][0],bank[b][1],&bl,&br);
        out[2*n]=((1.0f-mix)*(float)al+mix*(float)bl)*(1.0f/32768.0f);
        out[2*n+1]=((1.0f-mix)*(float)ar+mix*(float)br)*(1.0f/32768.0f);
        if(fadeRemaining && *fadeRemaining>0) {
            float oldWeight=*fadeRemaining/2205.0f;
            spatial_dot_pair(fir->samples+n+1,fir->reversed[0],fir->reversed[1],&al,&ar);
            out[2*n]=oldWeight*(float)al*(1.0f/32768.0f)+(1-oldWeight)*out[2*n];
            out[2*n+1]=oldWeight*(float)ar*(1.0f/32768.0f)+(1-oldWeight)*out[2*n+1];
            if(advanceFade) --*fadeRemaining;
        }
    }
    spatial_keep_history(fir,frames);
    return 0;
}

int dsp_spatial_process_dual_inplace(DspSpatialState *state,
        int16_t *pcm, int frames)
{
    return dsp_spatial_process_dual_directions_inplace(state, pcm, frames,
            DSP_SPATIAL_DIRECTION_60E250, DSP_SPATIAL_DIRECTION_40E045);
}

int dsp_spatial_process_dual_directions_inplace(DspSpatialState *state,
        int16_t *pcm, int frames, int directionA, int directionB)
{
    int n;
    DspSpatialFir *a, *b;
    if (!state || !pcm || frames < 1 || frames > DSP_SPATIAL_MAX_BLOCK_FRAMES)
        return -1;
    if ((!state->preparedDual || state->preparedDirection != directionA ||
            state->preparedSecondDirection != directionB) &&
            spatial_prepare_dual(state, directionA, directionB) < 0) return -1;
    a = &state->sourceA;
    b = &state->sourceB;
    /* Save both input channels before overwriting the interleaved buffer. */
    for (n = 0; n < frames; ++n) {
        a->samples[DSP_SPATIAL_HRIR_LENGTH+n] = pcm[2*n];
        b->samples[DSP_SPATIAL_HRIR_LENGTH+n] = pcm[2*n+1];
    }
    for (n = 0; n < frames; ++n) {
        int64_t al, ar, bl, br;
        spatial_dot_pair(a->samples+n+1, a->reversed[0], a->reversed[1], &al, &ar);
        spatial_dot_pair(b->samples+n+1, b->reversed[0], b->reversed[1], &bl, &br);
        /* Equal weights, one final rounding/saturation after mixing.
         * Clipping either source first would corrupt cancellation/headroom. */
        pcm[2*n] = spatial_quantize(al+bl, 16u);
        pcm[2*n+1] = spatial_quantize(ar+br, 16u);
    }
    spatial_keep_history(a, frames);
    spatial_keep_history(b, frames);
    return 0;
}
