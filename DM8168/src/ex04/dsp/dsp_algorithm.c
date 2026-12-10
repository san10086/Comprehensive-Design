#include "dsp_algorithm.h"
#include "AudioAlgo.h"

int dsp_process_audio(int16_t *pData, int numSamples, int mode)
{
    int i;

    if ((pData == 0) || (numSamples <= 0)) {
        return -1;
    }

    switch (mode) {
        case AUDIO_ALGO_MODE_PASSTHROUGH:
            break;

        case AUDIO_ALGO_MODE_SWAP_STEREO:
            for (i = 0; i < numSamples; i++) {
                int16_t left = pData[2 * i];
                int16_t right = pData[(2 * i) + 1];

                pData[2 * i] = right;
                pData[(2 * i) + 1] = left;
            }
            break;

        default:
            return -1;
    }

    return 0;
}
