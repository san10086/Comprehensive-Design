#ifndef EX04_MOTION_OPTIONS_H
#define EX04_MOTION_OPTIONS_H
#include "../../shared/MotionConfig.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Return index+1, 0 for unknown name, -1 for an invalid value. */
static inline int motion_option(MotionConfig *c, const char *name, const char *value)
{
    static const char *names[]={"--trajectory","--period-ms","--radius-tenths","--extent-tenths",
        "--offset-tenths","--near-tenths","--far-tenths","--bearing","--clockwise","--motion-paused","--restart","--eccentricity-tenths"};
    int32_t *fields[]={&c->trajectory,&c->periodMs,&c->radius,&c->extent,&c->offset,
        &c->nearDistance,&c->farDistance,&c->bearing,&c->clockwise,&c->paused,&c->restart,&c->eccentricity};
    int i; char *end; long n;
    for(i=0;i<12;++i) if(!strcmp(name,names[i])) {
        if(i==0) {
            if(!strcmp(value,"circle")) { c->trajectory=1; return 1; }
            if(!strcmp(value,"line")) { c->trajectory=2; return 1; }
            if(!strcmp(value,"radial")) { c->trajectory=3; return 1; }
            if(!strcmp(value,"tilted40")) { c->trajectory=4; return 1; }
            if(!strcmp(value,"front-circle")) { c->trajectory=5; return 1; }
        }
        errno=0; n=strtol(value,&end,10);
        if(!*value || *end || errno || n<0 || n>2147483647L) return -1;
        *fields[i]=(int32_t)n; return i+1;
    }
    return 0;
}
#endif
