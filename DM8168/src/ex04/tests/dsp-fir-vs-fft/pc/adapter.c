#include "../dsp/rpe/RpeSpatial.h"
#include "../host/rpe/hrirLoader.h"
static RpeSpatial renderer;
int prepare(int mode) {
    RpeSpatialConfig cfg;
    rpe_spatial_init(&renderer);
    if(hrirLoadConfig(&cfg,"assets/hrir/mit_kemar",mode,DSP_SPATIAL_DIRECTION_40E045,-1)<0) return -1;
    return rpe_spatial_configure(&renderer,&cfg,sizeof(cfg));
}
int render(const void *in,void *out,int frames) {
    return rpe_spatial_process(&renderer,in,out,frames*4);
}
