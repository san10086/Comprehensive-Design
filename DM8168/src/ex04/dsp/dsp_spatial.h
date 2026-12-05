#ifndef DSP_SPATIAL_H
#define DSP_SPATIAL_H

#include <stdint.h>
#include "../shared/hrir_catalog.h"

#define DSP_SPATIAL_SAMPLE_RATE       44100
#define DSP_SPATIAL_HRIR_LENGTH       512
#define DSP_SPATIAL_HISTORY_LENGTH    (DSP_SPATIAL_HRIR_LENGTH - 1)
#define DSP_SPATIAL_MAX_BLOCK_FRAMES  1024

#define DSP_SPATIAL_DIRECTION_40E045  HRIR_DIRECTION_CODE(40, 45)
#define DSP_SPATIAL_DIRECTION_60E250  HRIR_DIRECTION_CODE(60, 250)

typedef struct {
    /* A 512-sample prefix includes one guard before the 511-sample history. */
    int16_t samples[DSP_SPATIAL_HRIR_LENGTH + DSP_SPATIAL_MAX_BLOCK_FRAMES];
    int16_t reversed[2][DSP_SPATIAL_HRIR_LENGTH];
} DspSpatialFir;

typedef struct {
    /* The int/float members give the whole state at least 4-byte alignment;
     * each FIR occupies 5120 bytes, keeping both coefficient pairs aligned. */
    DspSpatialFir sourceA;
    DspSpatialFir sourceB;
    int preparedDirection;
    int preparedSecondDirection;
    int preparedDual;
} DspSpatialState;

void dsp_spatial_reset(DspSpatialState *state);

/* Prepare instance-owned reversed Q15 taps from natural-order PCM16 HRIR.
 * No pointer is retained. Configuration starts a new convolution. */
int dsp_spatial_load_hrir(DspSpatialState *state, int directionA,
        int directionB, const int16_t *leftA, const int16_t *rightA,
        const int16_t *leftB, const int16_t *rightB);

/* Unrounded, unsaturated per-source binaural output in PCM sample units.
 * Coefficients must already be loaded; outA/outB each hold frames*2 floats. */
int dsp_spatial_process_float(DspSpatialState *state, const int16_t *pcm,
        int frames, int dual, float *outA, float *outB);

/*
 * Convert an interleaved stereo PCM16 block to binaural stereo in-place using
 * Q15 FIR convolution (C674x MPY2 with wide accumulation). Channels are averaged to
 * mono before convolution. The state must persist between consecutive blocks.
 */
int dsp_spatial_process_inplace(DspSpatialState *state, int16_t *stereoPcm,
        int frameCount, int direction);

/* Reversed Q15 bank, interpolated by normalized circle position 0..360.
 * Horizontal bank: 72 azimuths; fixed 3-D banks: 24 circle phases.
 * All filters share the same input history; optional 50-ms bank crossfade. */
int dsp_spatial_process_motion_float(DspSpatialState *state, const int16_t *pcm,
        int frames, const int16_t bank[][2][512], int directions, const float *position, float *out,
        int *fadeRemaining, int advanceFade);

/*
 * Treat input left as source A at 60e250 and input right as source B at
 * 40e045. Render both independent sources to one binaural stereo output.
 */
int dsp_spatial_process_dual_inplace(DspSpatialState *state,
        int16_t *stereoPcm, int frameCount);

/* Generic dual renderer; directions use HRIR_DIRECTION_CODE(elevation, azimuth). */
int dsp_spatial_process_dual_directions_inplace(DspSpatialState *state,
        int16_t *stereoPcm, int frameCount, int directionA, int directionB);

#endif
