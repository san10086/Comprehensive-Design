#ifndef EX04_RPE_SPATIAL_H
#define EX04_RPE_SPATIAL_H
#include "../../shared/RpeSpatialProtocol.h"
#include "../dsp_spatial.h"
#include "../dsp_room.h"
#include "../dsp_motion.h"
#include "../fft_ola.h"
typedef struct {
    DspSpatialState spatial;
    DspRoomState room;
    RpeSpatialConfig config;
    DspMotionState motion;
    union {
        int16_t motionBank[MOTION_BANK_DIRECTIONS][2][512];
        FftOla fft;
    } work;  /* Mutually exclusive in this file-mode experiment. */
    int motionReady, motionFadeRemaining;
    int configured;
    uint32_t blocks;
} RpeSpatial;
typedef char RpeSpatial_within_384KiB[(sizeof(RpeSpatial)<=384u*1024u) ? 1 : -1];
int rpe_spatial_motion_bank(RpeSpatial *self, const RpeMotionBank *bank);
void rpe_spatial_init(RpeSpatial *self);
int rpe_spatial_configure(RpeSpatial *self, const void *packet, size_t bytes);
int rpe_spatial_reset(RpeSpatial *self);
int rpe_spatial_process(RpeSpatial *self, const void *input, void *output,
        size_t bytes);
#endif
