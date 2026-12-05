/* Production room core tests; synthetic HRIR isolates room behaviour. */
#include "../../dsp/rpe/RpeSpatial.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void packet(RpeSpatialConfig *p, int dual, int preset, int a, int b)
{
    int s;
    memset(p,0,sizeof(*p)); p->magic=RPE_SPATIAL_MAGIC; p->version=RPE_SPATIAL_VERSION;
    p->bytes=sizeof(*p); p->sampleRate=44100; p->channels=2; p->bitDepth=16; p->taps=512;
    p->mode=dual ? APP_ALGO_MODE_ROOM_DUAL : APP_ALGO_MODE_ROOM; p->pairs=dual ? 2 : 1;
    p->directionA=HRIR_DIRECTION_CODE(0,0); p->directionB=dual ? HRIR_DIRECTION_CODE(0,90) : (uint32_t)-1;
    p->roomPreset=(uint32_t)preset; p->distanceA=(uint32_t)a; p->distanceB=(uint32_t)b;
    for (s=0; s<(dual?2:1); ++s) p->hrir[s][0][0]=p->hrir[s][1][0]=32767;
    p->checksum=rpe_spatial_checksum(p);
}
static void config(RpeSpatial *r,RpeSpatialConfig *p)
{
    p->checksum=rpe_spatial_checksum(p); assert(rpe_spatial_configure(r,p,sizeof(*p))==0);
}
static void selftest(void)
{
    RpeSpatial *r=calloc(1,sizeof(*r)), *other=calloc(1,sizeof(*other));
    RpeSpatialConfig p,bad;
    int16_t input[2048]={0}, output[2048], saved[2048];
    int i, k;
    assert(r && other); rpe_spatial_init(r); rpe_spatial_init(other);
    assert(sizeof(DspRoomState)<=131072);
    packet(&p,1,2,10,40); config(r,&p); config(other,&p);
    for(i=0;i<1024;++i) { input[2*i]=3000; input[2*i+1]=-1000; }
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(rpe_spatial_process(other,input,saved,sizeof(input))==1024);
    assert(!memcmp(output,saved,sizeof(output)));
    {
        DspRoomSource b=r->room.source[1];
        float last=r->room.direct[0][2046];
        int index=r->room.earlyIndex;
        p.distanceA=80; config(r,&p);
        assert(!memcmp(&b,&r->room.source[1],sizeof(b)));
        assert(r->room.earlyIndex==index && r->room.direct[0][2046]==last);
        assert(r->spatial.sourceA.samples[511]==3000);
        assert(r->room.source[0].remaining==2205);
        assert(rpe_spatial_process(r,input,output,4)==1);
        assert(output[0]>saved[2046]-20 && output[0]<saved[2046]+20);
        assert(r->room.source[0].remaining==2204);
        for(i=0;i<3;++i) assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
        assert(!dsp_room_transition(&r->room));
        assert(fabs(r->room.source[0].gain-0.125f)<1e-6);
    }
    p.roomPreset=1; config(r,&p);
    for(i=0;i<4;++i) assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(r->room.phase==2 && r->room.preset==1);
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(!dsp_room_transition(&r->room));
    /* Reject fully checksummed invalid parameters without changing state. */
    for(i=0;i<5;++i) {
        bad=p;
        if(i==0) bad.roomPreset=3;
        if(i==1) bad.distanceA=9;
        if(i==2) bad.distanceB=81;
        if(i==3) bad.version=1;
        if(i==4) bad.pairs=1;
        bad.checksum=rpe_spatial_checksum(&bad);
        assert(rpe_spatial_configure(r,&bad,sizeof(bad))<0);
        assert(!memcmp(&r->config,&p,sizeof(p)));
    }
    /* A discontinuity/reset resets all room and FIR state deterministically. */
    assert(rpe_spatial_reset(r)==0); config(other,&p); assert(rpe_spatial_reset(other)==0);
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(rpe_spatial_process(other,input,saved,sizeof(input))==1024);
    assert(!memcmp(output,saved,sizeof(output)));
    /* No intermediate clipping: opposite sources cancel before final PCM16. */
    packet(&p,1,0,10,10);
    for(i=0;i<512;++i) for(k=0;k<2;++k) p.hrir[0][k][i]=p.hrir[1][k][i]=32767;
    config(r,&p);
    for(i=0;i<1024;++i) { input[2*i]=32767; input[2*i+1]=-32767; }
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    for(i=0;i<2048;++i) assert(output[i]==0);
    assert(r->room.blockClips==0);
    for(i=0;i<1024;++i) input[2*i+1]=32767;
    assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(r->room.blockClips>0);
    /* Measure the actual -3 dB cutoff, including a near-Nyquist 18-kHz case;
     * this catches the common but inaccurate exp(-2*pi*fc/fs) mapping. */
    for(k=0;k<2;++k) {
        int block, distance=k ? 80 : 10;
        double inputEnergy=0.0, outputEnergy=0.0, fc=k ? 6000.0 : 18000.0;
        double scale=0.5/(distance/10.0)*(32767.0/32768.0), ratio;
        packet(&p,0,0,distance,10); config(r,&p); assert(rpe_spatial_reset(r)==0);
        for(block=0;block<4;++block) {
            for(i=0;i<1024;++i) input[2*i]=input[2*i+1]=
                    (int16_t)(5000.0*sin(6.283185307179586*fc*(block*1024+i)/44100.0));
            assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
            if(block>=2) for(i=0;i<1024;++i) {
                inputEnergy+=(double)input[2*i]*input[2*i];
                outputEnergy+=(double)output[2*i]*output[2*i];
            }
        }
        ratio=sqrt(outputEnergy/inputEnergy)/scale;
        assert(fabs(ratio-sqrt(0.5))<0.005);
    }
    p.distanceB=80; config(r,&p);
    for(i=0;i<3;++i) assert(rpe_spatial_process(r,input,output,sizeof(input))==1024);
    assert(!dsp_room_transition(&r->room));
    free(r); free(other);
    printf("ROOM core PASS: state_bytes=%lu, independent sources, smoothing, wet transition, reject, reset, cancellation, clipping\n",
            (unsigned long)sizeof(DspRoomState));
}
/* Optional raw render for an independent Python reference and partition tests.
 * The synthetic FIR is a unit impulse. Input is deterministic and finite. */
int main(int argc,char **argv)
{
    RpeSpatial *r;
    RpeSpatialConfig p;
    FILE *f;
    int16_t input[2048], output[2048];
    int total, offset=0, dual, preset, a,b,chunk;
    if (argc==1) { selftest(); return 0; }
    assert(argc==8);
    dual=atoi(argv[2]); preset=atoi(argv[3]); a=atoi(argv[4]); b=atoi(argv[5]);
    total=atoi(argv[6]); chunk=atoi(argv[7]); assert(total>0 && chunk>=1 && chunk<=1024);
    r=calloc(1,sizeof(*r)); assert(r); rpe_spatial_init(r);
    packet(&p,dual,preset,a,b); config(r,&p);
    f=fopen(argv[1],"wb"); assert(f);
    while(offset<total) {
        int n,count=total-offset;
        if(count>chunk) count=chunk;
        for(n=0;n<count;++n) {
            int t=offset+n;
            /* Early impulse plus a short non-periodic burst, then silence. */
            input[2*n]=t==0 ? 24000 : (t<317 ? (int16_t)((t*7919)%12001-6000) : 0);
            input[2*n+1]=t==7 ? -20000 : (t<229 ? (int16_t)((t*3571)%9001-4500) : 0);
        }
        assert(rpe_spatial_process(r,input,output,(size_t)count*4)==count);
        assert(fwrite(output,4,(size_t)count,f)==(size_t)count);
        offset+=count;
    }
    assert(!fclose(f)); free(r); return 0;
}
