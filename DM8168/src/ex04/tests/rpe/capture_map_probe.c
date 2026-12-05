#include "../../host/backend/captureMap.h"
#include <assert.h>
#include <limits.h>

int main(void)
{
    CaptureMap map;
    short pcm[]={1234,SHRT_MIN,SHRT_MAX,0,-1,1,-300,700,4321};
    short original[9];
    int i;
    if(captureMapInit(&map)<0) return 1;
    captureMapLog(&map);
    memcpy(original,pcm,sizeof(pcm));
    captureMapApply(&map,pcm,0);
    captureMapApply(&map,pcm,-2);
    captureMapApply(&map,NULL,17);
    assert(!memcmp(pcm,original,sizeof(pcm)));
    captureMapApply(&map,pcm,3);
    for(i=0;i<3;++i) {
        assert(pcm[2*i]==original[2*i+map.swap]);
        assert(pcm[2*i+1]==original[2*i+1-map.swap]);
    }
    /* A short read must not touch the unfilled capacity or guard sample. */
    assert(!memcmp(pcm+6,original+6,3*sizeof(short)));
    return 0;
}
