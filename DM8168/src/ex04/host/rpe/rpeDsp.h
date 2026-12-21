#ifndef EX04_RPE_DSP_H
#define EX04_RPE_DSP_H
#include "../../shared/RpeSpatialProtocol.h"
typedef struct {
    const char *remoteProcName;
    const char *hrirSet;
    int frameBytes, bufferBytes, sampleRate, channels, bitDepth;
    int algorithmMode, ringSlots, directionA, directionB;
    int roomPreset, distanceA, distanceB;
    MotionConfig motion;
} rpeDspConfig;
int rpeDspInit(const rpeDspConfig *cfg);
int rpeDspProcessFrames(const void *input, void *output, int frames);
/* -2: local HRIR rejected before touching DSP; -1: transport/ACK failed. */
int rpeDspConfigure(const RpeRenderConfig *config);
int rpeDspReset(void);
int rpeDspTailFrames(void);
int rpeDspRoomTransition(void);
unsigned int rpeDspBlockClips(void);
void rpeDspMotionStatus(uint32_t *phase, MotionConfig *config);
int rpeDspFreezeMotion(void);
int rpeDspClose(void);
#endif
