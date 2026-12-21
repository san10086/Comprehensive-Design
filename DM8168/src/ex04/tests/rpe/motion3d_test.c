#include "../../dsp/rpe/RpeSpatial.h"
#include "../../host/rpe/hrirLoader.h"
#include "../../host/backend/motionOptions.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void geometry(void)
{
    int track,i;
    MotionConfig c=motion_defaults();
    assert(motion_option(&c,"--trajectory","tilted40")==1 && c.trajectory==4);
    assert(motion_option(&c,"--trajectory","front-circle")==1 && c.trajectory==5);
    c.radius=80; c.eccentricity=35; c.bearing=180; c.clockwise=0;
    c.periodMs=8000; c.paused=1; c.restart=7; motion_canonicalize(&c);
    assert(c.radius==20 && c.eccentricity==0 && c.bearing==0 && c.clockwise==1);
    assert(c.periodMs==8000 && c.paused==1 && c.restart==7 && motion_valid(&c));
    for(track=4;track<=5;++track) for(i=0;i<720;++i) {
        float az,el,d;
        double x,y,z,a,e;
        motion_fixed_point(track,i*0.5,&az,&el,&d);
        a=az*0.017453292519943295; e=el*0.017453292519943295;
        x=d*cos(e)*sin(a); y=d*cos(e)*cos(a); z=d*sin(e);
        assert(el>= -40.0001f && el<=40.0001f && az>=0 && az<360);
        if(track==4) {
            assert(fabs(d-2)<0.00001 && fabs(z-y*tan(0.6981317007977318))<0.00001);
        } else {
            assert(y>0 && fabs(y-3)<0.00001 && fabs(x*x+z*z-4)<0.00002);
        }
    }
    for(track=4;track<=5;++track) {
        float az,el,d;
        motion_fixed_point(track,0,&az,&el,&d);
        assert(az==0 && fabs(el-(track==4 ? 40 : 33.6900675))<0.0001);
        motion_fixed_point(track,90,&az,&el,&d); assert(fabs(el)<0.0001);
        motion_fixed_point(track,180,&az,&el,&d);
        assert(fabs(el-(track==4 ? -40 : -33.6900675))<0.0001);
        motion_fixed_point(track,270,&az,&el,&d); assert(fabs(el)<0.0001);
    }
}
static void config(RpeSpatialConfig *p,const RpeMotionBank *bank,int trajectory)
{
    memset(p,0,sizeof(*p));
    p->magic=RPE_SPATIAL_MAGIC; p->version=RPE_SPATIAL_VERSION; p->bytes=sizeof(*p);
    p->sampleRate=44100; p->channels=2; p->bitDepth=16; p->taps=512;
    p->mode=APP_ALGO_MODE_MOTION; p->pairs=1; p->directionA=HRIR_DIRECTION_CODE(0,0);
    p->directionB=(uint32_t)-1; p->distanceA=p->distanceB=10;
    p->motion=motion_defaults(); p->motion.trajectory=trajectory;
    memcpy(p->hrir[0],bank->hrir[0],sizeof(p->hrir[0]));
    p->checksum=rpe_spatial_checksum(p);
}
static void loader(const char *root,RpeMotionBank *bank)
{
    HrirCatalog *cat=malloc(sizeof(*cat));
    RpeSpatialConfig direct,corners[4];
    int16_t pair[2][512];
    int i,ear,k,upperEl=0;
    assert(cat && hrirCatalogLoad(cat,root)==0);
    assert(hrirLoadMotionBank(bank,root)==0);
    assert(bank->directions==120 && bank->bytes==245780 && bank->checksum==rpe_motion_checksum(bank));
    for(i=0;i<4;++i) {
        int elevation=i==0 ? 40 : i==2 ? -40 : 0;
        int code=HRIR_DIRECTION_CODE(elevation,i*90);
        if(hrirCatalogFind(cat,code)>=0) {
            assert(hrirLoadConfig(&direct,root,APP_ALGO_MODE_SPATIAL,code,-1)==0);
            assert(!memcmp(bank->hrir[72+i*6],direct.hrir[0],sizeof(pair)));
        }
    }
    assert(hrirLoadInterpolated(root,0,(float)(cat->minElevation-5),pair)<0);
    assert(hrirLoadInterpolated(root,0,(float)(cat->maxElevation+5),pair)<0);
    assert(hrirLoadInterpolated(root,NAN,0,pair)<0);
    for(i=0;i<cat->count;++i) if(cat->directions[i].elevation>0) { upperEl=cat->directions[i].elevation; break; }
    assert(upperEl>0);
    assert(hrirLoadInterpolated(root,2.5f,(float)upperEl*0.5f,pair)==0);
    for(i=0;i<4;++i) assert(hrirLoadConfig(&corners[i],root,APP_ALGO_MODE_SPATIAL,
                HRIR_DIRECTION_CODE(i/2*upperEl,i%2*5),-1)==0);
    for(ear=0;ear<2;++ear) for(k=0;k<512;++k) {
        int sum=0,want;
        for(i=0;i<4;++i) sum+=corners[i].hrir[0][ear][k];
        want=sum>=0 ? (sum+2)/4 : -((-sum+2)/4);
        assert(pair[ear][k]==want);
    }
    assert(memcmp(bank->hrir[72],bank->hrir[0],sizeof(pair)));
    assert(memcmp(bank->hrir[96],bank->hrir[0],sizeof(pair)));
    free(cat);
}
static void partition(const RpeMotionBank *bank)
{
    RpeSpatial *one=calloc(1,sizeof(*one)),*two=calloc(1,sizeof(*two));
    RpeSpatialConfig p;
    int16_t input[2048],out[2048],split[2048];
    int t,block,n;
    assert(one && two);
    for(n=0;n<2048;++n) input[n]=(int16_t)((n*37)%6000-3000);
    for(t=4;t<=5;++t) {
        rpe_spatial_init(one); rpe_spatial_init(two);
        assert(!rpe_spatial_motion_bank(one,bank) && !rpe_spatial_motion_bank(two,bank));
        config(&p,bank,t); p.motion.periodMs=4000; p.checksum=rpe_spatial_checksum(&p);
        assert(!rpe_spatial_configure(one,&p,sizeof(p)) && !rpe_spatial_configure(two,&p,sizeof(p)));
        for(block=0;block<174;++block) {
            assert(rpe_spatial_process(one,input,out,sizeof(input))==1024);
            for(n=0;n<1024;n+=17) {
                int count=1024-n<17 ? 1024-n : 17;
                assert(rpe_spatial_process(two,input+2*n,split+2*n,(size_t)count*4)==count);
            }
            assert(!memcmp(out,split,sizeof(out)));
        }
        assert(one->motion.phase==two->motion.phase);
    }
    free(one); free(two);
}
static void transitions(void)
{
    RpeSpatial *r=calloc(1,sizeof(*r));
    RpeMotionBank *bank=calloc(1,sizeof(*bank));
    RpeSpatialConfig p,saved;
    int16_t input[2048],output[2048],history[512],frozen[2][512];
    uint32_t phase;
    int i,e;
    assert(r && bank);
    bank->magic=RPE_MOTION_MAGIC; bank->version=RPE_SPATIAL_VERSION;
    bank->bytes=sizeof(*bank); bank->directions=MOTION_BANK_DIRECTIONS;
    for(i=0;i<MOTION_BANK_DIRECTIONS;++i) for(e=0;e<2;++e)
        bank->hrir[i][e][0]=(int16_t)(i<72 ? 16384 : i<96 ? 8192 : 4096);
    bank->checksum=rpe_motion_checksum(bank);
    rpe_spatial_init(r); assert(!rpe_spatial_motion_bank(r,bank)); config(&p,bank,1);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)));
    for(i=0;i<2048;++i) input[i]=1000;
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    memcpy(history,r->spatial.sourceA.samples,sizeof(history)); phase=r->motion.phase;
    p.motion.trajectory=4; p.motion.paused=1; p.checksum=rpe_spatial_checksum(&p);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)) && r->motionFadeRemaining==2205);
    assert(!memcmp(history,r->spatial.sourceA.samples,sizeof(history)) && r->motion.phase==phase);
    memcpy(frozen,r->spatial.sourceA.reversed,sizeof(frozen));
    assert(rpe_spatial_process(r,input,output,400)==100);
    assert(r->motionFadeRemaining==2205 && r->motion.phase==phase);
    p.motion.trajectory=5; p.checksum=rpe_spatial_checksum(&p);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)));
    assert(!memcmp(frozen,r->spatial.sourceA.reversed,sizeof(frozen)));
    p.motion.paused=0; p.checksum=rpe_spatial_checksum(&p);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)));
    assert(rpe_spatial_process(r,input,output,400)==100 && r->motionFadeRemaining==2105);
    p.motion.trajectory=4; p.checksum=rpe_spatial_checksum(&p);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)) && r->motionFadeRemaining==2205);
    assert(r->spatial.sourceA.reversed[0][511]>4096 && r->spatial.sourceA.reversed[0][511]<16384);
    for(i=0;i<3;++i) assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(r->motionFadeRemaining==0);
    p.motion.restart=1; p.checksum=rpe_spatial_checksum(&p);
    assert(!rpe_spatial_configure(r,&p,sizeof(p)) && r->motion.phase==0 && r->motionFadeRemaining==2205);
    saved=r->config; p.version=4; p.checksum=rpe_spatial_checksum(&p);
    assert(rpe_spatial_configure(r,&p,sizeof(p))<0 && !memcmp(&saved,&r->config,sizeof(saved)));
    free(bank); free(r);
}
int main(int argc,char **argv)
{
    RpeMotionBank *bank=malloc(sizeof(*bank));
    assert(argc==2 && bank && RPE_SPATIAL_VERSION==5 && sizeof(RpeSpatial)<=384u*1024u);
    geometry(); loader(argv[1],bank); partition(bank); transitions(); free(bank);
    printf("MOTION_3D_PASS: fixed circles, real HRIR interpolation, 120-node bank, stream partition/seam, paused and interrupted crossfades, v5 rejection; renderer_bytes=%lu bank_bytes=%lu\n",
            (unsigned long)sizeof(RpeSpatial),(unsigned long)sizeof(RpeMotionBank));
    return 0;
}
