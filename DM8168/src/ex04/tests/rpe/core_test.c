#include "../../dsp/rpe/RpeSpatial.h"
#include "../../host/rpe/hrirLoader.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int rounded(int v) { return v >= 0 ? (v+2)/4 : -((-v+2)/4); }
int main(int argc, char **argv)
{
    RpeSpatial *one = calloc(1, sizeof(*one)), *two = calloc(1, sizeof(*two));
    RpeSpatialConfig packet, bad;
    int16_t input[2048] = {0}, output[2048], saved[1024];
    int i, k, maximum = 0;
    const int chunks[] = {1,17,3,127,364};
    assert(argc == 2 && one && two);
    rpe_spatial_init(one); rpe_spatial_init(two);
    assert(rpe_spatial_process(one, input, output, 4) < 0);
    for (i = 0; i < HRIR_DIRECTION_COUNT; ++i) {
        int position = 0;
        assert(hrirLoadConfig(&packet, argv[1], APP_ALGO_MODE_SPATIAL,
                    kHrirDirections[i].code, -1) == 0);
        assert(rpe_spatial_configure(one, &packet, sizeof(packet)) == 0);
        for (k=0; k<512; ++k) {
            saved[2*k] = (int16_t)rounded(packet.hrir[0][0][k]);
            saved[2*k+1] = (int16_t)rounded(packet.hrir[0][1][k]);
        }
        /* Caller memory is immediately reusable after the configuration ACK. */
        memset(&packet, 0xa5, sizeof(packet));
        for (k=0; k<5; ++k) {
            int n, count = chunks[k];
            memset(input, 0, sizeof(input));
            if (position == 0) input[0] = input[1] = 8192;
            assert(rpe_spatial_process(one, input, output, (size_t)count*4) == count);
            for (n=0; n<2*count; ++n) {
                int error = abs(output[n]-saved[2*position+n]);
                assert(error <= 2); if (error > maximum) maximum = error;
            }
            position += count;
        }
        assert(position == 512);
    }
    assert(hrirLoadConfig(&packet, argv[1], APP_ALGO_MODE_SPATIAL, kHrirDirections[0].code, -1) == 0);
    assert(rpe_spatial_configure(one, &packet, sizeof(packet)) == 0);
    assert(rpe_spatial_configure(two, &packet, sizeof(packet)) == 0);
    memset(input, 0, sizeof(input)); input[0]=input[1]=8192;
    assert(rpe_spatial_process(one, input, output, 2048) == 512);
    memcpy(saved, output, sizeof(saved));
    assert(rpe_spatial_reset(one) == 0);
    memcpy(output, input, 2048);
    assert(rpe_spatial_process(one, output, output, 2048) == 512);
    assert(!memcmp(saved, output, sizeof(saved)));
    assert(rpe_spatial_process(two, input, output, 2048) == 512);
    assert(!memcmp(saved, output, sizeof(saved)));
    assert(rpe_spatial_configure(one, NULL, sizeof(packet)) < 0);
    assert(rpe_spatial_configure(one, &packet, sizeof(packet)-1) < 0);
    for (i=0; i<10; ++i) {
        bad=packet;
        switch(i) {
        case 0: ++bad.magic; break; case 1: ++bad.version; break;
        case 2: --bad.bytes; break; case 3: bad.sampleRate=48000; break;
        case 4: bad.channels=1; break; case 5: bad.bitDepth=24; break;
        case 6: bad.taps=511; break; case 7: bad.mode=999; break;
        case 8: bad.directionA=360u*181u; break; case 9: bad.pairs=3; break;
        }
        bad.checksum=rpe_spatial_checksum(&bad);
        assert(rpe_spatial_configure(one, &bad, sizeof(bad)) < 0);
    }
    {
        const int retired[] = {2,3,4,5,6,7,8,9};
        int j;
        for (j=0; j<(int)(sizeof(retired)/sizeof(retired[0])); ++j) {
            assert(hrirLoadConfig(&bad, argv[1], retired[j], -1, -1) < 0);
            assert(hrirLoadConfig(&bad, argv[1], APP_ALGO_MODE_PASSTHROUGH, -1, -1) == 0);
            bad.mode=(uint32_t)retired[j];
            bad.checksum=rpe_spatial_checksum(&bad);
            assert(rpe_spatial_configure(one, &bad, sizeof(bad)) < 0);
        }
    }
    bad=packet; bad.directionA=(uint32_t)HRIR_DIRECTION_CODE(-75,0);
    bad.checksum=rpe_spatial_checksum(&bad);
    assert(rpe_spatial_configure(one, &bad, sizeof(bad)) == 0);
    assert(rpe_spatial_configure(one, &packet, sizeof(packet)) == 0);
    bad=packet; ++bad.hrir[0][0][0];
    assert(rpe_spatial_configure(one, &bad, sizeof(bad)) < 0);
    assert(rpe_spatial_process(one, input, output, 0) < 0);
    assert(rpe_spatial_process(one, input, output, 3) < 0);
    assert(rpe_spatial_process(one, input, output, 4100) < 0);
    assert(rpe_spatial_reset(one) == 0);
    assert(rpe_spatial_process(one, input, output, 2048) == 512);
    assert(!memcmp(saved, output, sizeof(saved)));
    free(one); free(two);
    printf("RPE core PASS: 710 runtime HRIR directions, variable blocks, caller-buffer reuse, reset, instance isolation, malformed packets; max impulse error=%d LSB\n", maximum);
    return 0;
}
