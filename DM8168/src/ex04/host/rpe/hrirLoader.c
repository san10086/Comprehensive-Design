#include "hrirLoader.h"
#include "../audio/audioWav.h"
#include "../../shared/hrir_catalog.h"
#include <stdio.h>
#include <string.h>
static int loadEar(const char *root, int direction, char ear, int16_t *samples)
{
    char path[1024];
    audioWavFile wav;
    int index = hrir_direction_index(direction), ok, i;
    unsigned char raw[1024];
    if (index < 0) return -1;
    i = snprintf(path, sizeof(path), "%s/elev%d/%c%de%03da.wav", root,
            kHrirDirections[index].elevation, ear,
            kHrirDirections[index].elevation, kHrirDirections[index].azimuth);
    if (i < 0 || (size_t)i >= sizeof(path)) return -1;
    if (audioWavOpenRead(&wav, path) < 0) {
        fprintf(stderr, "HRIR open/format failed: %s\n", path); return -1;
    }
    ok = wav.sampleRate == 44100 && wav.channels == 1 && wav.bitDepth == 16 &&
            wav.blockAlign == 2 && wav.dataSize == 1024 &&
            fread(raw, 1, sizeof(raw), wav.fp) == sizeof(raw);
    audioWavClose(&wav);
    if (!ok) { fprintf(stderr, "HRIR requires 512 mono PCM16 samples: %s\n", path); return -1; }
    for (i = 0; i < 512; ++i)
        samples[i] = (int16_t)((unsigned)raw[2*i] | ((unsigned)raw[2*i+1] << 8));
    return 0;
}
/* Bilinear interpolation on the library's irregular azimuth rings.
 * Work one ear at a time; never allocate the full 710-direction library. */
int hrirLoadInterpolated(const char *root, float azimuth, float elevation, int16_t pair[2][512])
{
    int low=-1000,high=1000,codes[4],row,i,ear,k;
    float weights[4],vertical;
    int16_t samples[512];
    float sum[512];
    /* Ordered bounds also reject NaN/infinity without C99 libc predicates. */
    if(!root || !pair || !(azimuth>= -360.0f && azimuth<=360.0f) ||
            !(elevation>= -40.0001f && elevation<=90.0001f)) return -1;
    while(azimuth<0) azimuth+=360;
    while(azimuth>=360) azimuth-=360;
    for(i=0;i<HRIR_DIRECTION_COUNT;++i)
        if(fabs(elevation-kHrirDirections[i].elevation)<0.0001) {
            elevation=(float)kHrirDirections[i].elevation; break;
        }
    for(i=0;i<HRIR_DIRECTION_COUNT;++i) {
        int e=kHrirDirections[i].elevation;
        if(e<=elevation && e>low) low=e;
        if(e>=elevation && e<high) high=e;
    }
    if(low==-1000 || high==1000) return -1;
    vertical=low==high ? 0.0f : (elevation-low)/(high-low);
    for(row=0;row<2;++row) {
        int e=row ? high : low,left=-1,right=361,first=361,last=-1;
        float w;
        for(i=0;i<HRIR_DIRECTION_COUNT;++i) if(kHrirDirections[i].elevation==e) {
            int a=kHrirDirections[i].azimuth;
            if(a<first) first=a;
            if(a>last) last=a;
            if(a<=azimuth && a>left) left=a;
            if(a>azimuth && a<right) right=a;
        }
        if(first==361) return -1;
        if(left<0) left=last-360;
        if(right==361) right=first+360;
        w=(azimuth-left)/(right-left);
        codes[2*row]=HRIR_DIRECTION_CODE(e,(left+360)%360);
        codes[2*row+1]=HRIR_DIRECTION_CODE(e,right%360);
        weights[2*row]=(row ? vertical : 1-vertical)*(1-w);
        weights[2*row+1]=(row ? vertical : 1-vertical)*w;
    }
    for(ear=0;ear<2;++ear) {
        memset(sum,0,sizeof(sum));
        for(i=0;i<4;++i) if(weights[i]>0) {
            if(loadEar(root,codes[i],ear ? 'R' : 'L',samples)<0) return -1;
            for(k=0;k<512;++k) sum[k]+=weights[i]*samples[k];
        }
        for(k=0;k<512;++k) {
            int value=sum[k]>=0 ? (int)(sum[k]+0.5f) : -(int)(-sum[k]+0.5f);
            pair[ear][k]=(int16_t)(value>32767 ? 32767 : value< -32768 ? -32768 : value);
        }
    }
    return 0;
}
int hrirLoadMotionBank(RpeMotionBank *bank, const char *root)
{
    int a,trajectory;
    memset(bank,0,sizeof(*bank));
    bank->magic=RPE_MOTION_MAGIC; bank->version=RPE_SPATIAL_VERSION;
    bank->bytes=sizeof(*bank); bank->directions=MOTION_BANK_DIRECTIONS;
    for(a=0;a<MOTION_HORIZONTAL_DIRECTIONS;++a) if(loadEar(root,HRIR_DIRECTION_CODE(0,a*5),'L',bank->hrir[a][0])<0 ||
            loadEar(root,HRIR_DIRECTION_CODE(0,a*5),'R',bank->hrir[a][1])<0) return -1;
    for(trajectory=4;trajectory<=5;++trajectory) for(a=0;a<MOTION_FIXED_DIRECTIONS;++a) {
        float azimuth,elevation,distance;
        motion_fixed_point(trajectory,a*(360.0/MOTION_FIXED_DIRECTIONS),&azimuth,&elevation,&distance);
        if(hrirLoadInterpolated(root,azimuth,elevation,
                bank->hrir[motion_bank_offset(trajectory)+a])<0) return -1;
    }
    bank->checksum=rpe_motion_checksum(bank);
    return 0;
}
int hrirLoadConfig(RpeSpatialConfig *p, const char *root, int mode, int a, int b)
{
    int pairs = 0, source;
    if (!p || !root || !APP_ALGO_MODE_IS_VALID(mode)) return -1;
    if(APP_ALGO_MODE_IS_MOTION(mode)) { a=HRIR_DIRECTION_CODE(0,0); b=-1; }
    if (mode == APP_ALGO_MODE_SPATIAL_40E045)
        a = HRIR_DIRECTION_CODE(40,45);
    else if (mode == APP_ALGO_MODE_SPATIAL_60E250) a = HRIR_DIRECTION_CODE(60,250);
    else if (mode == APP_ALGO_MODE_DUAL_60_40) {
        a = HRIR_DIRECTION_CODE(60,250); b = HRIR_DIRECTION_CODE(40,45);
    }
    if (mode == APP_ALGO_MODE_DUAL || mode == APP_ALGO_MODE_DUAL_60_40 ||
            mode == APP_ALGO_MODE_ROOM_DUAL) pairs = 2;
    else if (mode == APP_ALGO_MODE_SPATIAL || mode == APP_ALGO_MODE_SPATIAL_40E045 ||
            mode == APP_ALGO_MODE_SPATIAL_60E250 ||
            mode == APP_ALGO_MODE_ROOM || APP_ALGO_MODE_IS_MOTION(mode)) pairs = 1;
    memset(p, 0, sizeof(*p));
    p->magic = RPE_SPATIAL_MAGIC; p->version = RPE_SPATIAL_VERSION;
    p->bytes = sizeof(*p); p->sampleRate = 44100; p->channels = 2;
    p->bitDepth = 16; p->taps = 512; p->mode = (uint32_t)mode;
    p->directionA = (uint32_t)a; p->directionB = (uint32_t)b; p->pairs = (uint32_t)pairs;
    p->roomPreset = RPE_ROOM_SMALL; p->distanceA = p->distanceB = 10;
    p->motion=motion_defaults();
    for (source = 0; source < pairs; ++source) {
        int direction = source ? b : a;
        if (loadEar(root, direction, 'L', p->hrir[source][0]) < 0 ||
                loadEar(root, direction, 'R', p->hrir[source][1]) < 0) return -1;
    }
    p->checksum = rpe_spatial_checksum(p);
    return 0;
}
