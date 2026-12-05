#ifndef EX04_AUDIO_DSP_H
#define EX04_AUDIO_DSP_H
#ifdef EX04_USE_RPE
#include "../rpe/rpeDsp.h"
typedef rpeDspConfig audioDspConfig;
#define audioDspInit rpeDspInit
#define audioDspProcessFrames rpeDspProcessFrames
#define audioDspClose rpeDspClose
#define audioDspTailFrames rpeDspTailFrames
#else
#include "../syslink/syslinkDsp.h"
typedef syslinkDspConfig audioDspConfig;
#define audioDspInit syslinkDspInit
#define audioDspProcessFrames syslinkDspProcessFrames
#define audioDspClose syslinkDspClose
static inline int audioDspTailFrames(void) { return 0; }
#endif
#endif
