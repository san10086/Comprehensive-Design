#include "RpeSpatial.h"
#include <string.h>
int rpe_spatial_motion_bank(RpeSpatial *self, const RpeMotionBank *bank)
{
    int a,e,k;
    if(!self || (self->configured && self->config.mode==APP_ALGO_MODE_SPATIAL) || !bank || bank->magic!=RPE_MOTION_MAGIC || bank->version!=RPE_SPATIAL_VERSION ||
            bank->bytes!=sizeof(*bank) || bank->directions!=MOTION_BANK_DIRECTIONS || bank->checksum!=rpe_motion_checksum(bank)) return -1;
    for(a=0;a<MOTION_BANK_DIRECTIONS;++a) for(e=0;e<2;++e) for(k=0;k<512;++k)
        self->work.motionBank[a][e][k]=bank->hrir[a][e][511-k];
    self->motionReady=1;
    return 0;
}
void rpe_spatial_init(RpeSpatial *self)
{
    memset(self, 0, sizeof(*self));
    dsp_spatial_reset(&self->spatial);
}
int rpe_spatial_reset(RpeSpatial *self)
{
    const RpeSpatialConfig *c = &self->config;
    self->blocks = 0; self->motionFadeRemaining=0;
    if (!self->configured) return -1;
    dsp_room_reset(&self->room, (int)c->roomPreset, (int)c->distanceA, (int)c->distanceB);
    if(APP_ALGO_MODE_IS_MOTION(c->mode)) {
        dsp_motion_reset(&self->motion,&c->motion);
        dsp_room_reset(&self->room,(int)c->roomPreset,(int)(self->motion.distance*10.0f+0.5f),10);
    }
    if (c->mode==APP_ALGO_MODE_SPATIAL) {
        self->motionReady=0;
        fft_ola_init(&self->work.fft,c->hrir[0][0],c->hrir[0][1]);
        return 0;
    }
    if (!c->pairs) { dsp_spatial_reset(&self->spatial); return 0; }
    return dsp_spatial_load_hrir(&self->spatial, (int)c->directionA,
            (int)c->directionB, c->hrir[0][0], c->hrir[0][1],
            c->pairs == 2 ? c->hrir[1][0] : 0,
            c->pairs == 2 ? c->hrir[1][1] : 0);
}
int rpe_spatial_configure(RpeSpatial *self, const void *packet, size_t bytes)
{
    const RpeSpatialConfig *c = (const RpeSpatialConfig *)packet;
    int dual, spatial, preserve, bankChange;
    if (!self || !packet || bytes != sizeof(*c)) return -1;
    if (c->magic != RPE_SPATIAL_MAGIC || c->version != RPE_SPATIAL_VERSION ||
            c->bytes != sizeof(*c) || c->sampleRate != 44100 ||
            c->channels != 2 || c->bitDepth != 16 || c->taps != 512 ||
            c->checksum != rpe_spatial_checksum(c)) return -1;
    dual = c->mode == APP_ALGO_MODE_DUAL || c->mode == APP_ALGO_MODE_DUAL_60_40 ||
            c->mode == APP_ALGO_MODE_ROOM_DUAL;
    spatial = dual || c->mode == APP_ALGO_MODE_SPATIAL ||
            c->mode == APP_ALGO_MODE_SPATIAL_40E045 ||
            c->mode == APP_ALGO_MODE_SPATIAL_60E250 ||
            c->mode == APP_ALGO_MODE_ROOM || APP_ALGO_MODE_IS_MOTION(c->mode);
    if (!APP_ALGO_MODE_IS_VALID(c->mode)) return -1;
    if(APP_ALGO_MODE_IS_MOTION(c->mode) && (!self->motionReady || !motion_valid(&c->motion))) return -1;
    if (c->roomPreset > RPE_ROOM_HALL || c->distanceA < 10 || c->distanceA > 80 ||
            c->distanceB < 10 || c->distanceB > 80) return -1;
    if (c->pairs != (uint32_t)(spatial ? (dual ? 2 : 1) : 0)) return -1;
    if (spatial && (hrir_direction_index((int)c->directionA) < 0 ||
            (dual && hrir_direction_index((int)c->directionB) < 0))) return -1;
    if (c->mode == APP_ALGO_MODE_SPATIAL_40E045 &&
            c->directionA != DSP_SPATIAL_DIRECTION_40E045) return -1;
    if (c->mode == APP_ALGO_MODE_SPATIAL_60E250 &&
            c->directionA != DSP_SPATIAL_DIRECTION_60E250) return -1;
    if (c->mode == APP_ALGO_MODE_DUAL_60_40 &&
            (c->directionA != DSP_SPATIAL_DIRECTION_60E250 ||
             c->directionB != DSP_SPATIAL_DIRECTION_40E045)) return -1;
    preserve = self->configured && APP_ALGO_MODE_IS_ROOM(c->mode) &&
            c->mode == self->config.mode && c->directionA == self->config.directionA &&
            c->directionB == self->config.directionB &&
            !memcmp(c->hrir, self->config.hrir, sizeof(c->hrir));
    bankChange=preserve && APP_ALGO_MODE_IS_MOTION(c->mode) &&
        (motion_bank_offset(c->motion.trajectory)!=motion_bank_offset(self->config.motion.trajectory) ||
         (c->motion.trajectory>=4 && c->motion.restart!=self->config.motion.restart));
    if(bankChange) {
        int count=motion_bank_count(self->config.motion.trajectory);
        int base=motion_bank_offset(self->config.motion.trajectory), ear,k;
        float position=self->motion.azimuth*(count/360.0f);
        int a=(int)position%count, b=(a+1)%count;
        float blend=position-(int)position;
        float fade=self->motionFadeRemaining/(float)MOTION_FADE_FRAMES;
        /* Freeze the audible filter, including any interrupted crossfade.
         * Reuse the motion FIR's otherwise inactive coefficients; no new bank. */
        for(ear=0;ear<2;++ear) for(k=0;k<512;++k) {
            float v=(1-blend)*self->work.motionBank[base+a][ear][k]+blend*self->work.motionBank[base+b][ear][k];
            v=fade*self->spatial.sourceA.reversed[ear][k]+(1-fade)*v;
            self->spatial.sourceA.reversed[ear][k]=(int16_t)(v>=0 ? v+0.5f : v-0.5f);
        }
    }
    if (preserve) dsp_room_configure(&self->room, (int)c->roomPreset,
            APP_ALGO_MODE_IS_MOTION(c->mode) ? self->room.distance[0] : (int)c->distanceA,
            (int)c->distanceB);
    if(preserve && APP_ALGO_MODE_IS_MOTION(c->mode)) {
        dsp_motion_configure(&self->motion,&c->motion);
        if(bankChange) {
            float target,d;
            motion_point(&c->motion,self->motion.phase,&target,&d);
            self->motion.azimuth=target;
            self->motionFadeRemaining=MOTION_FADE_FRAMES;
        }
    }
    memcpy(&self->config, c, sizeof(*c));
    self->configured = 1;
    return preserve ? 0 : rpe_spatial_reset(self);
}
int rpe_spatial_process(RpeSpatial *self, const void *input, void *output,
        size_t bytes)
{
    int frames, i, result = 0;
    int16_t *pcm = (int16_t *)output;
    uint32_t mode;
    if (!self || !self->configured || !input || !output || !bytes ||
            bytes > RPE_SPATIAL_BLOCK_BYTES || bytes % 4) return -1;
    frames = (int)(bytes / 4);
    mode = self->config.mode;
    if (input != output) memcpy(output, input, bytes);
    if (APP_ALGO_MODE_IS_MOTION(mode)) {
        dsp_motion_generate(&self->motion,frames);
        result=dsp_spatial_process_motion_float(&self->spatial,pcm,frames,self->work.motionBank+motion_bank_offset(self->config.motion.trajectory),
                motion_bank_count(self->config.motion.trajectory),self->motion.angles,self->room.direct[0],
                &self->motionFadeRemaining,!self->config.motion.paused);
        if(!result) result=dsp_room_mix(&self->room,pcm,pcm,frames,0,self->motion.distances);
    } else if (APP_ALGO_MODE_IS_ROOM(mode))
        result = dsp_room_process(&self->room, &self->spatial, pcm, pcm, frames,
                mode == APP_ALGO_MODE_ROOM_DUAL);
    else if (self->config.pairs == 2)
        result = dsp_spatial_process_dual_directions_inplace(&self->spatial,
                pcm, frames, (int)self->config.directionA, (int)self->config.directionB);
    else if (mode == APP_ALGO_MODE_SPATIAL)
        result = fft_ola_process(&self->work.fft,pcm,frames);
    else if (self->config.pairs == 1)
        result = dsp_spatial_process_inplace(&self->spatial, pcm, frames,
                (int)self->config.directionA);
    else if (mode == APP_ALGO_MODE_SWAP_STEREO) {
        for (i = 0; i < frames; ++i) {
            int16_t tmp = pcm[2*i]; pcm[2*i] = pcm[2*i+1]; pcm[2*i+1] = tmp;
        }
    } else if (mode == APP_ALGO_MODE_SPEED2) {
        int produced = (frames + 1) / 2;
        for (i = 0; i < produced; ++i) {
            pcm[2*i] = pcm[4*i]; pcm[2*i+1] = pcm[4*i+1];
        }
        memset(pcm + 2*produced, 0, (size_t)(frames-produced)*4);
    } else if (mode != APP_ALGO_MODE_PASSTHROUGH) {
        return -1;
    }
    if (result < 0) return -1;
    ++self->blocks;
    return frames;
}
