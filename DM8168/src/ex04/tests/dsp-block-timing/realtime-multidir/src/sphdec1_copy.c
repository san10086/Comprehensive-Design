/* 
 * Copyright (c) 2011, Texas Instruments Incorporated
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * *  Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * *  Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * *  Neither the name of Texas Instruments Incorporated nor the names of
 *    its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * 
 */

/* EX04 ISPHDEC1 adapter; preserve the SDK's registered function-table name. */
#include <xdc/std.h>
#include <ti/xdais/dm/isphdec1.h>
#include <ti/xdais/dm/ispeech1_pcm.h>
#include <ti/sysbios/hal/Cache.h>
#include <string.h>
#include "RpeSpatial.h"
#include <xdc/runtime/Types.h>
#include <xdc/runtime/Timestamp.h>
#include "block_time.h"
typedef struct { IALG_Obj alg; RpeSpatial renderer; } SpatialObject;
extern ISPHDEC1_Fxns SPHDEC1COPY_TI_ISPHDEC1COPY;
extern IALG_Fxns SPHDEC1COPY_TI_IALG;
ISPHDEC1_Params SPHDEC1COPY_TI_PARAMS = {
    sizeof(ISPHDEC1_Params), ISPEECH1_PCM_COMPAND_DEFAULT, 0, 0, 0, 0, NULL
};
Int SPHDEC1COPY_TI_alloc(const IALG_Params *params, IALG_Fxns **parent,
        IALG_MemRec mem[])
{
    (void)params; (void)parent;
    mem[0].size = sizeof(SpatialObject); mem[0].alignment = 128;
    mem[0].space = IALG_EXTERNAL; mem[0].attrs = IALG_PERSIST;
    return 1;
}
Int SPHDEC1COPY_TI_free(IALG_Handle handle, IALG_MemRec mem[])
{
    SPHDEC1COPY_TI_alloc(NULL, NULL, mem);
    mem[0].base = handle;
    return 1;
}
Int SPHDEC1COPY_TI_initObj(IALG_Handle handle, const IALG_MemRec mem[],
        IALG_Handle parent, const IALG_Params *params)
{
    (void)mem; (void)parent; (void)params;
    rpe_spatial_init(&((SpatialObject *)handle)->renderer);
    return IALG_EOK;
}
XDAS_Int32 SPHDEC1COPY_TI_process(ISPHDEC1_Handle handle,
        XDM1_SingleBufDesc *in, XDM1_SingleBufDesc *out,
        ISPHDEC1_InArgs *args, ISPHDEC1_OutArgs *result)
{
    int frames;
    xdc_runtime_Types_FreqHz freq;
    uint32_t t0, t1;
    if (!handle || !in || !out || !args || !result) return ISPHDEC1_EFAIL;
    result->extendedError = 1; result->dataSize = 0;
    if (args->size != sizeof(*args) || result->size != sizeof(*result) ||
            in->bufSize <= 0 || out->bufSize < in->bufSize) return ISPHDEC1_EFAIL;
    /* DSP timestamps bracket only one render call, including its PCM copy. */
    Timestamp_getFreq(&freq);
    t0 = Timestamp_get32();
    frames = rpe_spatial_process(&((SpatialObject *)handle)->renderer,
            in->buf, out->buf, (size_t)in->bufSize);
    t1 = Timestamp_get32();
    if (frames < 0) return ISPHDEC1_EFAIL;
    XDM_CLEARACCESSMODE_WRITE(in->accessMask); XDM_SETACCESSMODE_READ(in->accessMask);
    XDM_CLEARACCESSMODE_READ(out->accessMask); XDM_SETACCESSMODE_WRITE(out->accessMask);
    /* PCM length is out->bufSize. dataSize carries block telemetry (v2/v3). */
    if (APP_ALGO_MODE_IS_ROOM(((SpatialObject *)handle)->renderer.config.mode)) {
        DspRoomState *room = &((SpatialObject *)handle)->renderer.room;
        result->dataSize = (XDAS_Int16)(room->blockClips |
                ((dsp_room_transition(room) || (APP_ALGO_MODE_IS_MOTION(((SpatialObject *)handle)->renderer.config.mode) &&
                !((SpatialObject *)handle)->renderer.motion.config.paused &&
                (((SpatialObject *)handle)->renderer.motion.rampRemaining>0 ||
                 ((SpatialObject *)handle)->renderer.motionFadeRemaining>0))) ? RPE_ROOM_TRANSITION : 0));
    }
    /* spatial40 has no room telemetry. Keep the PCM buffer unchanged. */
    if (((SpatialObject *)handle)->renderer.config.mode == APP_ALGO_MODE_SPATIAL_40E045 ||
            ((SpatialObject *)handle)->renderer.config.mode == APP_ALGO_MODE_SPATIAL)
        result->dataSize = (XDAS_Int16)(freq.hi ? 0 : block_time_code(t0, t1, freq.lo));
    out->bufSize = frames * 4;
    result->extendedError = 0;
    return ISPHDEC1_EOK;
}
XDAS_Int32 SPHDEC1COPY_TI_control(ISPHDEC1_Handle handle, ISPHDEC1_Cmd cmd,
        ISPHDEC1_DynamicParams *params, ISPHDEC1_Status *status)
{
    SpatialObject *obj = (SpatialObject *)handle;
    if (!obj || !params || !status || params->size != sizeof(*params) ||
            status->size != sizeof(*status)) return ISPHDEC1_EFAIL;
    status->extendedError = 1;
    XDM_CLEARACCESSMODE_READ(status->data.accessMask);
    XDM_CLEARACCESSMODE_WRITE(status->data.accessMask);
    if (cmd == XDM_GETBUFINFO || cmd == XDM_GETSTATUS) {
        status->bufInfo.minNumInBufs = status->bufInfo.minNumOutBufs = 1;
        status->bufInfo.minInBufSize[0] = RPE_SPATIAL_BLOCK_BYTES;
        status->bufInfo.minOutBufSize[0] = RPE_SPATIAL_BLOCK_BYTES;
        status->packingType = 0x5254; /* timing firmware marker */
        status->postFilter = RPE_SPATIAL_ACK;
        status->codecSelection = RPE_SPATIAL_VERSION;
    } else if (cmd == XDM_SETPARAMS) {
        status->postFilter = 0;
        if(status->data.buf && status->data.bufSize==sizeof(RpeMotionBank)) {
            Cache_inv(status->data.buf,sizeof(RpeMotionBank),Cache_Type_ALL,TRUE);
            if(rpe_spatial_motion_bank(&obj->renderer,(const RpeMotionBank *)status->data.buf)<0)
                return ISPHDEC1_EFAIL;
            XDM_SETACCESSMODE_READ(status->data.accessMask);
            status->postFilter=RPE_SPATIAL_ACK; status->codecSelection=RPE_SPATIAL_VERSION;
            status->packingType=MOTION_BANK_DIRECTIONS; status->extendedError=0;
            return ISPHDEC1_EOK;
        }
        if (!status->data.buf || status->data.bufSize != sizeof(RpeSpatialConfig))
            return ISPHDEC1_EFAIL;
        /* This nested pointer is a system address, outside RPE's PCM cache
         * management. ARM requires an uncached mapping; invalidate DSP here. */
        Cache_inv(status->data.buf, sizeof(RpeSpatialConfig), Cache_Type_ALL, TRUE);
        if (rpe_spatial_configure(&obj->renderer, status->data.buf,
                    (size_t)status->data.bufSize) < 0) return ISPHDEC1_EFAIL;
        XDM_SETACCESSMODE_READ(status->data.accessMask);
        status->postFilter = RPE_SPATIAL_ACK;
        status->codecSelection = RPE_SPATIAL_VERSION;
        status->packingType = (XDAS_Int16)obj->renderer.config.pairs;
    } else if (cmd == XDM_RESET) {
        if (rpe_spatial_reset(&obj->renderer) < 0) return ISPHDEC1_EFAIL;
    } else if (cmd == XDM_SETDEFAULT) rpe_spatial_init(&obj->renderer);
    else return ISPHDEC1_EFAIL;
    status->extendedError = 0;
    return ISPHDEC1_EOK;
}
#define SPATIAL_IALG \
    &SPHDEC1COPY_TI_IALG, NULL, SPHDEC1COPY_TI_alloc, NULL, NULL, \
    SPHDEC1COPY_TI_free, SPHDEC1COPY_TI_initObj, NULL, NULL
ISPHDEC1_Fxns SPHDEC1COPY_TI_ISPHDEC1COPY = {
    { SPATIAL_IALG }, SPHDEC1COPY_TI_process, SPHDEC1COPY_TI_control
};
#ifdef __TI_COMPILER_VERSION__
#if defined(__TI_ELFABI__) || defined(__TI_EABI_SUPPORT__)
asm("SPHDEC1COPY_TI_IALG .set SPHDEC1COPY_TI_ISPHDEC1COPY");
#else
asm("_SPHDEC1COPY_TI_IALG .set _SPHDEC1COPY_TI_ISPHDEC1COPY");
#endif
#else
IALG_Fxns SPHDEC1COPY_TI_IALG = { SPATIAL_IALG };
#endif
