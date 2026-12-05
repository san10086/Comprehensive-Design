/* Geometry and streaming checks use the production trajectory implementation. */
#include "../../dsp/dsp_motion.h"
#include "../../shared/RpeSpatialProtocol.h"
#include "../../host/backend/motionOptions.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static float angle_error(float a, float b)
{
    float d=a-b;
    while(d>180) d-=360;
    while(d< -180) d+=360;
    return (float)fabs(d);
}
static void point(MotionConfig *c, unsigned quarter, float wantAngle, float wantDistance)
{
    float a,d;
    motion_point(c,motion_period_frames(c)*quarter/4,&a,&d);
    assert(angle_error(a,wantAngle)<0.0001f && fabs(d-wantDistance)<0.0001);
}
static void geometry(void)
{
    MotionConfig c=motion_defaults();
    int radius,offset,i;
    float a,d;
    assert(motion_valid(&c) && c.eccentricity==0);
    point(&c,0,0,2); point(&c,1,90,2); point(&c,2,180,2); point(&c,3,270,2);
    c.radius=30; c.eccentricity=10;
    assert(motion_valid(&c));
    point(&c,0,0,2); point(&c,1,108.434949f,(float)sqrt(10.0));
    point(&c,2,180,4); point(&c,3,251.565051f,(float)sqrt(10.0));
    c.clockwise=0; point(&c,1,251.565051f,(float)sqrt(10.0));
    c.bearing=90; point(&c,0,90,2); point(&c,2,270,4);
    /* Exhaust all advertised size combinations, including rejected extrema. */
    for(radius=10;radius<=80;++radius) for(offset=0;offset<=35;++offset) {
        c=motion_defaults(); c.radius=radius; c.eccentricity=offset;
        assert(!!motion_valid(&c)==(radius-offset>=10 && radius+offset<=80));
        if(!motion_valid(&c)) continue;
        for(i=0;i<36;++i) {
            double radians,x,y;
            motion_point(&c,motion_period_frames(&c)*(unsigned)i/36,&a,&d);
            assert(a>=0 && a<360 && d>=0.99999f && d<=8.00001f);
            radians=a*0.017453292519943295;
            x=d*sin(radians); y=d*cos(radians)+offset*0.1;
            assert(fabs(sqrt(x*x+y*y)-radius*0.1)<0.00001);
        }
    }
    c=motion_defaults(); c.eccentricity=-1; assert(!motion_valid(&c));
    c.eccentricity=2147483647; assert(!motion_valid(&c));
    c=motion_defaults(); c.trajectory=2;
    motion_point(&c,123456,&a,&d);
    c.eccentricity=35; /* Inactive circle dimensions do not change a line. */
    assert(motion_valid(&c));
    { float otherA,otherD; motion_point(&c,123456,&otherA,&otherD); assert(a==otherA && d==otherD); }
    c.trajectory=3; point(&c,0,0,1); point(&c,2,0,6);
}
static void streaming(void)
{
    MotionConfig c=motion_defaults();
    DspMotionState one,two;
    int block,i;
    c.radius=30; c.eccentricity=10; c.periodMs=4000;
    dsp_motion_reset(&one,&c); dsp_motion_reset(&two,&c);
    for(block=0;block<180;++block) {
        float angles[1024],distances[1024];
        dsp_motion_generate(&one,1024);
        memcpy(angles,one.angles,sizeof(angles)); memcpy(distances,one.distances,sizeof(distances));
        for(i=0;i<1024;i+=17) {
            int n=1024-i<17 ? 1024-i : 17,k;
            dsp_motion_generate(&two,n);
            for(k=0;k<n;++k) {
                assert(angles[i+k]==two.angles[k] && distances[i+k]==two.distances[k]);
                assert(two.distances[k]>=1 && two.distances[k]<=8);
            }
        }
        assert(one.phase==two.phase); /* Includes the full-circle seam. */
    }
    {
        uint32_t phase=one.phase;
        float a=one.azimuth,d=one.distance;
        c.eccentricity=5; dsp_motion_configure(&one,&c);
        assert(one.phase==phase && one.azimuth==a && one.distance==d && one.rampRemaining==2205);
        dsp_motion_generate(&one,1); assert(one.angles[0]==a && one.distances[0]==d);
        c.paused=1; dsp_motion_configure(&one,&c);
        phase=one.phase; a=one.azimuth; d=one.distance;
        dsp_motion_generate(&one,100);
        assert(one.phase==phase && one.azimuth==a && one.distance==d);
        c.eccentricity=10; dsp_motion_configure(&one,&c); dsp_motion_generate(&one,100);
        assert(one.phase==phase && one.azimuth==a && one.distance==d);
        c.paused=0; c.restart=1; dsp_motion_configure(&one,&c);
        assert(one.phase==0 && one.azimuth==a && one.distance==d);
        dsp_motion_generate(&one,1); assert(one.angles[0]==a && one.distances[0]==d);
    }
}
static void wire_and_options(void)
{
    MotionConfig c=motion_defaults();
    RpeSpatialConfig packet;
    uint32_t checksum;
    assert(sizeof(MotionConfig)==48 && sizeof(packet)==4204 && RPE_SPATIAL_VERSION==5);
    memset(&packet,0,sizeof(packet)); checksum=rpe_spatial_checksum(&packet);
    packet.motion.eccentricity=10; assert(checksum!=rpe_spatial_checksum(&packet));
    assert(motion_option(&c,"--eccentricity-tenths","10")==12 && c.eccentricity==10);
    assert(motion_option(&c,"--eccentricity-tenths","-1")<0);
    assert(motion_option(&c,"--eccentricity-tenths","1.0")<0);
    assert(motion_option(&c,"--eccentricity-tenths","2147483648")<0);
    assert(motion_option(&c,"--eccentricity-tenths","10junk")<0);
}
int main(void)
{
    geometry(); streaming(); wire_and_options();
    puts("MOTION_ECCENTRIC_PASS: circle geometry, all size bounds, rotation, reverse, zero offset, streaming seam, pause/edit/restart, wire v5 and CLI");
    return 0;
}
