#include "dsp_room.h"
#include <math.h>
#include <string.h>
#include <limits.h>

/* Prime, mutually different lengths at the fixed 44100-Hz sample rate. */
static const int combLength[2][4] = {{1499,1601,1867,2053},{1523,1627,1901,2081}};
static const int apLength[2][2] = {{211,73},{223,89}};
static const int earlyMs[3][6] = {{0,0,0,0,0,0},{7,11,17,23,31,43},{19,29,41,53,71,89}};
static const float weight[6] = {0.25f,0.20f,0.17f,0.15f,0.13f,0.10f};

static void room_preset(DspRoomState *s, int preset)
{
    int ear, k;
    float rt60 = preset == RPE_ROOM_HALL ? 1.5f : 0.45f;
    s->preset = preset;
    s->earlyGain = preset == RPE_ROOM_DRY ? 0.0f : (preset == RPE_ROOM_SMALL ? 0.18f : 0.25f);
    s->lateGain = preset == RPE_ROOM_DRY ? 0.0f : (preset == RPE_ROOM_SMALL ? 0.15f : 0.30f);
    s->damping = preset == RPE_ROOM_HALL ? 0.25f : 0.4f;
    s->preLength = preset == RPE_ROOM_HALL ? 1103 : 353;
    for (k=0; k<6; ++k) s->tap[k] = (earlyMs[preset][k]*44100+500)/1000;
    for (ear=0; ear<2; ++ear)
        for (k=0; k<4; ++k)
            s->feedback[ear][k] = (float)pow(10.0, -3.0*combLength[ear][k]/(44100.0*rt60));
}
static void room_clear_wet(DspRoomState *s)
{
    memset(s->early,0,sizeof(s->early));
    memset(s->comb,0,sizeof(s->comb));
    memset(s->allpass,0,sizeof(s->allpass));
    memset(s->predelay,0,sizeof(s->predelay));
    memset(s->combLowpass,0,sizeof(s->combLowpass));
    memset(s->combIndex,0,sizeof(s->combIndex));
    memset(s->apIndex,0,sizeof(s->apIndex));
    s->earlyIndex=s->preIndex=0;
}
static void source_target(DspRoomSource *s, float d, int immediate)
{
    float fc = 18000.0f-(d-1.0f)*(12000.0f/7.0f);
    double q = 2.0-cos(6.283185307179586*fc/44100.0);
    s->targetGain=1.0f/d; s->targetSend=1.0f/(float)sqrt(d);
    /* Solve |(1-p)/(1-p*exp(-jw))|^2=1/2 at the requested digital
     * cutoff; exp(-2*pi*fc/fs) is inaccurate near Nyquist (18 kHz). */
    s->targetPole=(float)(1.0/(q+sqrt(q*q-1.0)));
    s->remaining=immediate ? 0 : DSP_ROOM_RAMP;
    if (immediate) {
        s->gain=s->targetGain; s->send=s->targetSend; s->pole=s->targetPole;
    } else {
        s->stepGain=(s->targetGain-s->gain)/DSP_ROOM_RAMP;
        s->stepSend=(s->targetSend-s->send)/DSP_ROOM_RAMP;
        s->stepPole=(s->targetPole-s->pole)/DSP_ROOM_RAMP;
    }
}
void dsp_room_reset(DspRoomState *s, int preset, int a, int b)
{
    memset(s,0,sizeof(*s));
    room_preset(s,preset); s->targetPreset=preset; s->wet=1.0f;
    s->distance[0]=a; s->distance[1]=b;
    source_target(&s->source[0],a*0.1f,1); source_target(&s->source[1],b*0.1f,1);
}
void dsp_room_configure(DspRoomState *s, int preset, int a, int b)
{
    if (s->distance[0] != a) source_target(&s->source[0],a*0.1f,0);
    if (s->distance[1] != b) source_target(&s->source[1],b*0.1f,0);
    s->distance[0]=a; s->distance[1]=b;
    if (preset != s->targetPreset) {
        s->targetPreset=preset;
        /* A new target during a transition fades from the current wet level. */
        s->phase=1; s->phaseRemaining=DSP_ROOM_RAMP;
    }
}
int dsp_room_transition(const DspRoomState *s)
{
    return s->phase || (!s->motionTracking && (s->source[0].remaining || s->source[1].remaining));
}
int dsp_room_tail_frames(int preset)
{
    return preset == RPE_ROOM_DRY ? 511 :
            (preset == RPE_ROOM_HALL ? 141120 : 48510) + 511;
}
static float late_sample(DspRoomState *s, int ear, float input)
{
    int k;
    float sum=0.0f;
    for (k=0; k<4; ++k) {
        int p=s->combIndex[ear][k];
        float delayed=s->comb[ear][k][p];
        float low=(1.0f-s->damping)*delayed+s->damping*s->combLowpass[ear][k];
        if (low > -1.0e-20f && low < 1.0e-20f) low=0.0f;
        s->combLowpass[ear][k]=low;
        s->comb[ear][k][p]=input+s->feedback[ear][k]*low;
        s->combIndex[ear][k]=p+1==combLength[ear][k] ? 0 : p+1;
        sum+=delayed*0.25f;
    }
    for (k=0; k<2; ++k) {
        int p=s->apIndex[ear][k];
        float delayed=s->allpass[ear][k][p];
        float out=delayed-0.5f*sum;
        s->allpass[ear][k][p]=sum+0.5f*out; /* true allpass */
        s->apIndex[ear][k]=p+1==apLength[ear][k] ? 0 : p+1;
        sum=out;
    }
    return sum;
}
int dsp_room_process(DspRoomState *s, DspSpatialState *spatial,
        const int16_t *input, int16_t *output, int frames, int dual)
{
    if (dsp_spatial_process_float(spatial,input,frames,dual,s->direct[0],s->direct[1]) < 0) return -1;
    return dsp_room_mix(s,input,output,frames,dual,0);
}
int dsp_room_mix(DspRoomState *s, const int16_t *input, int16_t *output,
        int frames, int dual, const float *motionDistances)
{
    int n, src, ear, k, count=dual ? 2 : 1;
    float sourceWeight=dual ? 0.5f : 1.0f;
    s->motionTracking=motionDistances!=0;
    s->blockClips=0;
    for (n=0; n<frames; ++n) {
        float dry[2]={0,0}, early[2]={0,0}, send=0.0f, delayed=0.0f;
        if(motionDistances && s->motionTick++%64==0 && motionDistances[n]!=s->motionLastDistance) {
            source_target(&s->source[0],motionDistances[n],0);
            s->motionLastDistance=motionDistances[n];
        }
        if(s->motionTick>=64) s->motionTick=0;
        if (s->phase) {
            if (s->phase==1) s->wet*=((float)(s->phaseRemaining-1)/s->phaseRemaining);
            else s->wet=1.0f-(float)(s->phaseRemaining-1)/DSP_ROOM_RAMP;
            if (--s->phaseRemaining==0) {
                if (s->phase==1) {
                    room_clear_wet(s); room_preset(s,s->targetPreset);
                    s->wet=0.0f; s->phase=2; s->phaseRemaining=DSP_ROOM_RAMP;
                } else { s->wet=1.0f; s->phase=0; }
            }
        }
        /* Advance even the inactive source's parameter ramp, so a full single
         * source configuration cannot leave transition telemetry stuck on. */
        for (src=0; src<2; ++src) {
            DspRoomSource *d=&s->source[src];
            if (d->remaining) {
                d->gain+=d->stepGain; d->send+=d->stepSend; d->pole+=d->stepPole;
                if (--d->remaining==0) {
                    d->gain=d->targetGain; d->send=d->targetSend; d->pole=d->targetPole;
                }
            }
        }
        for (src=0; src<count; ++src) {
            DspRoomSource *d=&s->source[src];
            float mono=dual ? (float)input[2*n+src] :
                    (float)(((int32_t)input[2*n]+input[2*n+1])/2);
            for (ear=0; ear<2; ++ear) {
                float v=s->direct[src][2*n+ear];
                /* HRIR and the source lowpass commute for fixed coefficients.
                 * Filtering the unquantized FIR output retains the MPY2 kernel. */
                d->lowpass[ear]=(1.0f-d->pole)*v+d->pole*d->lowpass[ear];
                dry[ear]+=sourceWeight*d->gain*d->lowpass[ear];
            }
            if (s->preset != RPE_ROOM_DRY) {
                s->early[src][s->earlyIndex]=mono*d->send*sourceWeight;
                send+=mono*d->send*sourceWeight;
                for (k=0; k<6; ++k) {
                    float v=s->early[src][(s->earlyIndex-s->tap[k]+DSP_ROOM_ER_SIZE)%DSP_ROOM_ER_SIZE]*weight[k];
                    int side=(k+src)&1;
                    early[side]+=v*0.894427191f; early[1-side]+=v*0.447213595f;
                }
            }
        }
        if (s->preset != RPE_ROOM_DRY) {
            delayed=s->predelay[s->preIndex]; s->predelay[s->preIndex]=send;
            if (++s->preIndex==s->preLength) s->preIndex=0;
            s->earlyIndex=(s->earlyIndex+1)%DSP_ROOM_ER_SIZE;
        }
        for (ear=0; ear<2; ++ear) {
            float late=s->preset == RPE_ROOM_DRY ? 0.0f : late_sample(s,ear,delayed);
            float v=0.5f*(dry[ear]+s->wet*(s->earlyGain*early[ear]+s->lateGain*late));
            if (v>32767.0f) { v=32767.0f; ++s->blockClips; }
            else if (v< -32768.0f) { v= -32768.0f; ++s->blockClips; }
            output[2*n+ear]=(int16_t)(v>=0.0f ? v+0.5f : v-0.5f);
        }
    }
    return 0;
}
