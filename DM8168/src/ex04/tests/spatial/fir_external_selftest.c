/* Independent natural-order scalar reference for runtime HRIR mode. */
#include "../../dsp/dsp_spatial.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BODY 4097
#define TOTAL (BODY + 511)
static int16_t input[2*TOTAL], actual[2*TOTAL], h[2][2][512];

static int16_t reference(int frame, int ear, int dual)
{
    int k;
    int64_t sum = 0, divisor = dual ? 65536 : 32768;
    for (k = 0; k < 512 && k <= frame; ++k) {
        int pos = frame-k;
        if (dual) {
            sum += (int64_t)input[2*pos]*h[0][ear][k];
            sum += (int64_t)input[2*pos+1]*h[1][ear][k];
        } else {
            int mono = ((int32_t)input[2*pos]+input[2*pos+1])/2;
            sum += (int64_t)mono*h[0][ear][k];
        }
    }
    sum = sum >= 0 ? (sum+divisor/2)/divisor : -((-sum+divisor/2)/divisor);
    return (int16_t)(sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum);
}

static void scenario(int dual, int pattern)
{
    DspSpatialState state;
    const int chunks[] = {1, 2, 17, 511, 1024, 73};
    uint32_t rng = 0x12345678u;
    int n, s, ear, k, offset = 0, chunk = 0;
    for (s = 0; s < 2; ++s) for (ear = 0; ear < 2; ++ear)
        for (k = 0; k < 512; ++k) {
            rng = rng*1664525u+1013904223u;
            h[s][ear][k] = pattern == 0 ? (int16_t)(rng >> 16) :
                    pattern == 1 ? -32768 : (ear == 0 ? 32767 : -32768);
        }
    memset(input, 0, sizeof(input));
    for (n = 0; n < BODY; ++n) for (ear = 0; ear < 2; ++ear) {
        rng = rng*1664525u+1013904223u;
        input[2*n+ear] = pattern == 0 ? (int16_t)(rng >> 16) :
                pattern == 1 ? -32768 : (ear == 0 ? 32767 : -24576);
    }
    memcpy(actual, input, sizeof(input));
    assert(dsp_spatial_load_hrir(&state, 123, 456, h[0][0], h[0][1],
                dual ? h[1][0] : NULL, dual ? h[1][1] : NULL) == 0);
    assert(((uintptr_t)state.sourceA.reversed & 3u) == 0);
    assert(((uintptr_t)state.sourceB.reversed & 3u) == 0);
    while (offset < TOTAL) {
        int count = chunks[chunk++ % 6];
        if (count > TOTAL-offset) count = TOTAL-offset;
        if (dual) assert(dsp_spatial_process_dual_directions_inplace(&state,
                    actual+2*offset, count, 123, 456) == 0);
        else assert(dsp_spatial_process_inplace(&state,
                    actual+2*offset, count, 123) == 0);
        offset += count;
    }
    for (n = 0; n < TOTAL; ++n) for (ear = 0; ear < 2; ++ear) {
        int expected = reference(n, ear, dual);
        if (actual[2*n+ear] != expected) {
            fprintf(stderr, "FIR mismatch dual=%d pattern=%d frame=%d ear=%d: %d != %d\n",
                    dual, pattern, n, ear, actual[2*n+ear], expected);
            assert(0);
        }
    }
    assert(dsp_spatial_process_inplace(&state, actual, 0, 123) < 0);
    assert(dsp_spatial_process_inplace(&state, actual, 1025, 123) < 0);
    assert(dsp_spatial_process_inplace(&state, actual, 1, 789) < 0);
    dsp_spatial_reset(&state);
    assert(dsp_spatial_process_inplace(&state, actual, 1, 123) < 0);
    assert(dsp_spatial_load_hrir(&state, 123, 456, h[0][0], h[0][1], h[1][0], NULL) < 0);
    /* Configuration owns its taps and clears previous history. */
    memset(h, 0, sizeof(h)); h[0][0][0] = h[0][1][0] = 16384;
    assert(dsp_spatial_load_hrir(&state, 123, -1, h[0][0], h[0][1], NULL, NULL) == 0);
    memset(h, 0xa5, sizeof(h));
    actual[0] = actual[1] = -1;
    assert(dsp_spatial_process_inplace(&state, actual, 1, 123) == 0);
    assert(actual[0] == -1 && actual[1] == -1);
    actual[0] = actual[1] = 1;
    assert(dsp_spatial_process_inplace(&state, actual, 1, 123) == 0);
    assert(actual[0] == 1 && actual[1] == 1);
}

int main(void)
{
    int dual, pattern;
    for (dual = 0; dual < 2; ++dual)
        for (pattern = 0; pattern < 3; ++pattern) scenario(dual, pattern);
    printf("FIR external PASS: scalar int64 exact, random/full-scale/cancellation, "
            "variable blocks + 511 tail, reset, tap ownership; state_bytes=%lu\n",
            (unsigned long)sizeof(DspSpatialState));
    return 0;
}
