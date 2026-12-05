#ifndef EX04_DSP_ROOM_H
#define EX04_DSP_ROOM_H
#include "dsp_spatial.h"
#include "../shared/RpeSpatialProtocol.h"
#define DSP_ROOM_RAMP 2205
#define DSP_ROOM_ER_SIZE 4096
#define DSP_ROOM_COMB_SIZE 2081
#define DSP_ROOM_AP_SIZE 223
#define DSP_ROOM_PRE_SIZE 1104
typedef struct {
    float gain, send, pole, targetGain, targetSend, targetPole;
    float stepGain, stepSend, stepPole, lowpass[2];
    int remaining;
} DspRoomSource;
typedef struct {
    float early[2][DSP_ROOM_ER_SIZE];
    float comb[2][4][DSP_ROOM_COMB_SIZE];
    float allpass[2][2][DSP_ROOM_AP_SIZE];
    float predelay[DSP_ROOM_PRE_SIZE];
    float direct[2][DSP_SPATIAL_MAX_BLOCK_FRAMES*2];
    float combLowpass[2][4], feedback[2][4];
    DspRoomSource source[2];
    int combIndex[2][4], apIndex[2][2], earlyIndex, preIndex;
    int preset, targetPreset, phase, phaseRemaining, tap[6], preLength, distance[2];
    float earlyGain, lateGain, damping, wet;
    uint32_t blockClips;
    int motionTick;
    int motionTracking;
    float motionLastDistance;
} DspRoomState;
typedef char DspRoomState_within_128KiB[(sizeof(DspRoomState) <= 128u*1024u) ? 1 : -1];
void dsp_room_reset(DspRoomState *s, int preset, int distanceA, int distanceB);
void dsp_room_configure(DspRoomState *s, int preset, int distanceA, int distanceB);
int dsp_room_process(DspRoomState *s, DspSpatialState *spatial,
        const int16_t *input, int16_t *output, int frames, int dual);
/* Mix already-rendered s->direct; motion distances are continuous units. */
int dsp_room_mix(DspRoomState *s, const int16_t *input, int16_t *output,
        int frames, int dual, const float *motionDistances);
int dsp_room_transition(const DspRoomState *s);
int dsp_room_tail_frames(int preset);
#endif
