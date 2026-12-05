#ifndef EX04_DSP_MOTION_H
#define EX04_DSP_MOTION_H
#include "../shared/MotionConfig.h"
#define DSP_MOTION_DIRECTIONS 72
#define DSP_MOTION_TICK 64
typedef struct {
    MotionConfig config;
    uint32_t phase;
    int tickRemaining, rampRemaining;
    float azimuth, distance, stepAzimuth, stepDistance;
    float angles[1024], distances[1024];
} DspMotionState;
void dsp_motion_reset(DspMotionState *s, const MotionConfig *c);
void dsp_motion_configure(DspMotionState *s, const MotionConfig *c);
void dsp_motion_generate(DspMotionState *s, int frames);
#endif
