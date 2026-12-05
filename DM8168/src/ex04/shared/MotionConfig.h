#ifndef EX04_MOTION_CONFIG_H
#define EX04_MOTION_CONFIG_H
#include <stdint.h>
#include <math.h>

#define MOTION_HORIZONTAL_DIRECTIONS 72
#define MOTION_FIXED_DIRECTIONS 24
#define MOTION_BANK_DIRECTIONS (MOTION_HORIZONTAL_DIRECTIONS+2*MOTION_FIXED_DIRECTIONS)
#define MOTION_FADE_FRAMES 2205

/* Distances are relative tenths, bearing is clockwise from front. */
typedef struct {
    int32_t trajectory, periodMs, radius, extent, offset, nearDistance, farDistance;
    int32_t bearing, clockwise, paused, restart;
    int32_t eccentricity; /* rearward circle-center offset, relative tenths */
} MotionConfig;

static inline MotionConfig motion_defaults(void)
{
    MotionConfig c = {1,12000,20,40,15,10,60,0,1,0,0,0};
    return c;
}
static inline int motion_valid(const MotionConfig *c)
{
    return c->trajectory>=1 && c->trajectory<=5 && c->periodMs>=4000 && c->periodMs<=60000 &&
        c->radius>=10 && c->radius<=80 && c->eccentricity>=0 && c->eccentricity<=35 &&
        (c->trajectory!=1 || (c->radius-c->eccentricity>=10 && c->radius+c->eccentricity<=80)) &&
        c->extent>=10 && c->extent<=70 &&
        c->offset>=10 && c->offset<=70 && c->extent*c->extent+c->offset*c->offset<=6400 &&
        c->nearDistance>=10 && c->farDistance<=80 && c->farDistance>=c->nearDistance &&
        c->bearing>=0 && c->bearing<=359 && (c->clockwise==0 || c->clockwise==1) &&
        (c->paused==0 || c->paused==1) && c->restart>=0;
}
/* Fixed 3-D tracks ignore dimensions/bearing/direction; keep controls canonical. */
static inline void motion_canonicalize(MotionConfig *c)
{
    if(c->trajectory==4 || c->trajectory==5) {
        MotionConfig fixed=motion_defaults();
        fixed.trajectory=c->trajectory; fixed.periodMs=c->periodMs;
        fixed.paused=c->paused; fixed.restart=c->restart; *c=fixed;
    }
}
static inline int motion_bank_offset(int trajectory)
{ return trajectory==4 ? MOTION_HORIZONTAL_DIRECTIONS :
        trajectory==5 ? MOTION_HORIZONTAL_DIRECTIONS+MOTION_FIXED_DIRECTIONS : 0; }
static inline int motion_bank_count(int trajectory)
{ return trajectory>=4 ? MOTION_FIXED_DIRECTIONS : MOTION_HORIZONTAL_DIRECTIONS; }
/* x right, y front, z up. Input is the angle around the fixed circle. */
static inline void motion_fixed_point(int trajectory, double degrees,
        float *azimuth, float *elevation, float *distance)
{
    double t=degrees*0.017453292519943295, x=2.0*sin(t), y,z;
    if(trajectory==4) {
        y=2.0*0.766044443118978*cos(t);
        z=2.0*0.6427876096865394*cos(t);
    } else { y=3.0; z=2.0*cos(t); }
    *azimuth=(float)(atan2(x,y)*57.29577951308232);
    if(*azimuth<0) *azimuth+=360.0f;
    if(*azimuth>=360) *azimuth=0;
    *elevation=(float)(atan2(z,sqrt(x*x+y*y))*57.29577951308232);
    *distance=(float)sqrt(x*x+y*y+z*z);
}
static inline uint32_t motion_period_frames(const MotionConfig *c)
{ return (uint32_t)c->periodMs*44100u/1000u; }
static inline void motion_point(const MotionConfig *c, uint32_t phase, float *azimuth, float *distance)
{
    double t=6.283185307179586*(double)phase/motion_period_frames(c);
    double a=c->bearing, d;
    if(c->trajectory>=4) {
        /* Fixed-track banks are indexed by circle phase, not azimuth. */
        a=t*57.29577951308232; d=c->trajectory==4 ? 2.0 : 3.605551275463989;
    } else if(c->trajectory==1) {
        a+=(c->clockwise ? 1.0 : -1.0)*t*57.29577951308232;
        d=c->radius*0.1;
        if(c->eccentricity) {
            double angle=(c->clockwise ? t : -t);
            double x=d*sin(angle), y=d*cos(angle)-c->eccentricity*0.1;
            a=c->bearing+atan2(x,y)*57.29577951308232;
            d=sqrt(x*x+y*y);
        }
    } else if(c->trajectory==2) {
        double x=-c->extent*0.1*cos(t), y=c->offset*0.1;
        a+=atan2(x,y)*57.29577951308232; d=sqrt(x*x+y*y);
    } else d=0.1*(c->nearDistance+(c->farDistance-c->nearDistance)*0.5*(1.0-cos(t)));
    while(a<0) a+=360.0;
    while(a>=360.0) a-=360.0;
    *azimuth=(float)a; *distance=(float)d;
    if(*azimuth>=360.0f) *azimuth=0.0f;
}
#endif
