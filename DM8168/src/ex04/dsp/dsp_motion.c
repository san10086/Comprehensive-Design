#include "dsp_motion.h"
#include <string.h>
static float difference(float target, float current)
{
    float d=target-current;
    while(d>180.0f) d-=360.0f;
    while(d< -180.0f) d+=360.0f;
    return d;
}
void dsp_motion_reset(DspMotionState *s, const MotionConfig *c)
{
    memset(s,0,sizeof(*s)); s->config=*c;
    motion_point(c,0,&s->azimuth,&s->distance);
}
void dsp_motion_configure(DspMotionState *s, const MotionConfig *c)
{
    MotionConfig old=s->config, target=*c;
    int changed;
    /* Pause does not move the source; restart is an edge-triggered token. */
    old.paused=target.paused=0; old.restart=target.restart=0;
    changed=memcmp(&old,&target,sizeof(old))!=0 || c->restart!=s->config.restart;
    if(c->restart!=s->config.restart) s->phase=0;
    else s->phase=(uint32_t)((uint64_t)s->phase*motion_period_frames(c)/motion_period_frames(&s->config));
    s->config=*c; s->tickRemaining=0;
    if(changed) s->rampRemaining=2205;
}
void dsp_motion_generate(DspMotionState *s, int frames)
{
    int n;
    uint32_t period=motion_period_frames(&s->config);
    for(n=0;n<frames;++n) {
        if(!s->config.paused && !s->tickRemaining) {
            float az,d,denominator=(float)DSP_MOTION_TICK;
            motion_point(&s->config,(s->phase+DSP_MOTION_TICK)%period,&az,&d);
            if(s->rampRemaining>DSP_MOTION_TICK) denominator=(float)s->rampRemaining;
            s->stepAzimuth=difference(az,s->azimuth)/denominator;
            s->stepDistance=(d-s->distance)/denominator;
            s->tickRemaining=DSP_MOTION_TICK;
        }
        s->angles[n]=s->azimuth; s->distances[n]=s->distance;
        if(!s->config.paused) {
            s->azimuth+=s->stepAzimuth; s->distance+=s->stepDistance;
            if(s->azimuth>=360.0f) s->azimuth-=360.0f;
            if(s->azimuth<0.0f) s->azimuth+=360.0f;
            if(s->distance<1.0f) s->distance=1.0f;
            if(s->distance>8.0f) s->distance=8.0f;
            --s->tickRemaining;
            if(s->rampRemaining>0) --s->rampRemaining;
            if(++s->phase==period) s->phase=0;
        }
    }
}
