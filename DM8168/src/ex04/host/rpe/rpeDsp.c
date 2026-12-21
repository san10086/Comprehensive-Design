#include "rpeDsp.h"
#include "hrirLoader.h"
#include "../../shared/hrir_catalog.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ti/Std.h>
#include <ti/xdais/dm/isphdec1.h>
#include <ti/syslink/utils/IHeap.h>
#include <ti/syslink/utils/Memory.h>
#include <ti/ipc/SharedRegion.h>
#include "ti/rpe.h"
#include "ti/system_utils.h"
#include "system_init.h"
static struct {
    int systemReady, rpeReady, configured, maxBytes, tail;
    Rpe_ClientHandle client;
    Rpe_CallDescHandle control, process;
    ISPHDEC1_Cmd *cmd;
    ISPHDEC1_DynamicParams *params;
    ISPHDEC1_Status *status;
    XDM1_SingleBufDesc *in, *out;
    ISPHDEC1_InArgs *args;
    ISPHDEC1_OutArgs *result;
    IHeap_Handle heap;
    void *input, *output;
    RpeSpatialConfig *packet;
    RpeSpatialConfig current;
    RpeMotionBank *motionBank;
    HrirCatalog *catalog;
    char hrirDir[1024];
    char hrirSet[HRIR_MAX_SET_NAME];
    uint32_t motionPhase;
    unsigned int blockClips;
    uint64_t clippedSamples;
    int transition;
} state;
int rpeDspClose(void)
{
    int result = 0;
    if (state.configured && APP_ALGO_MODE_IS_ROOM(state.current.mode))
        printf("ROOM_STATS clipped_samples=%llu transition=%d\n",
                (unsigned long long)state.clippedSamples,state.transition);
    /* Synchronous calls; descriptors belong to the client. Delete it before
     * releasing their buffers. The outer runner unloads firmware last. */
    if (state.client && Rpe_delete(state.client) != RPE_S_SUCCESS) result = -1;
    if (state.input) Memory_free(state.heap, state.input, RPE_SPATIAL_BLOCK_BYTES);
    if (state.output) Memory_free(state.heap, state.output, RPE_SPATIAL_BLOCK_BYTES);
    if (state.packet) Memory_free(state.heap, state.packet, sizeof(*state.packet));
    free(state.motionBank);
    free(state.catalog);
    if (state.rpeReady) Rpe_deinit();
    if (state.systemReady) System_procDeInit();
    memset(&state, 0, sizeof(state));
    return result;
}
static int control(int command)
{
    int rc;
    *state.cmd = command;
    state.params->size = sizeof(*state.params);
    state.status->size = sizeof(*state.status);
    state.status->extendedError = -1;
    rc = Rpe_control(state.control);
    fprintf(stderr, "RPE control: cmd=%d rc=%d extended=%d ack=%d version=%d pairs=%d buffers=%d/%d bytes=%d/%d\n",
            command, rc, (int)state.status->extendedError,
            (int)state.status->postFilter, (int)state.status->codecSelection,
            (int)state.status->packingType,
            (int)state.status->bufInfo.minNumInBufs, (int)state.status->bufInfo.minNumOutBufs,
            (int)state.status->bufInfo.minInBufSize[0], (int)state.status->bufInfo.minOutBufSize[0]);
    return rc == RPE_S_SUCCESS &&
            state.status->extendedError == 0 ? 0 : -1;
}
static int sendConfig(const RpeSpatialConfig *local)
{
    Ptr address = NULL;
    int result = -1, rc;
    state.packet = Memory_alloc(state.heap, sizeof(*state.packet), 128, NULL);
    fprintf(stderr, "RPE config: packet=%p bytes=%lu\n", (void *)state.packet,
            (unsigned long)sizeof(*state.packet));
    if (!state.packet) return -1;
    memcpy(state.packet, local, sizeof(*local));
    rc = Utils_translateLocalAdrToSystemAdr(state.packet, &address);
    fprintf(stderr, "RPE config: translate rc=%d system=%p expected_pairs=%u\n",
            rc, address, (unsigned)local->pairs);
    if (rc == RPE_S_SUCCESS && address) {
        state.status->data.buf = (XDAS_Int8 *)address;
        state.status->data.bufSize = sizeof(*state.packet);
        state.status->postFilter = 0;
        if (control(XDM_SETPARAMS) == 0 && state.status->postFilter == RPE_SPATIAL_ACK &&
                state.status->codecSelection == RPE_SPATIAL_VERSION &&
                state.status->packingType == (int)local->pairs) result = 0;
    }
    state.status->data.buf = NULL; state.status->data.bufSize = 0;
    Memory_free(state.heap, state.packet, sizeof(*state.packet)); state.packet = NULL;
    if (!result) {
        if(APP_ALGO_MODE_IS_MOTION(local->mode)) {
            if(!APP_ALGO_MODE_IS_MOTION(state.current.mode) || local->motion.restart!=state.current.motion.restart)
                state.motionPhase=0;
            else state.motionPhase=(uint32_t)((uint64_t)state.motionPhase*motion_period_frames(&local->motion)/
                    motion_period_frames(&state.current.motion));
        }
        state.current = *local;
        state.tail = APP_ALGO_MODE_IS_ROOM(local->mode) ?
                (local->roomPreset == RPE_ROOM_DRY ? 511 :
                 (local->roomPreset == RPE_ROOM_HALL ? 141120 : 48510)+511) :
                (local->pairs ? 511 : 0);
    }
    return result;
}
static int sendMotionBank(void)
{
    void *shared=Memory_alloc(state.heap,sizeof(RpeMotionBank),128,NULL);
    Ptr address=NULL;
    int result=-1;
    if(!shared) return -1;
    memcpy(shared,state.motionBank,sizeof(RpeMotionBank));
    if(Utils_translateLocalAdrToSystemAdr(shared,&address)==RPE_S_SUCCESS && address) {
        state.status->data.buf=(XDAS_Int8 *)address;
        state.status->data.bufSize=sizeof(RpeMotionBank);
        if(!control(XDM_SETPARAMS) && state.status->postFilter==RPE_SPATIAL_ACK &&
                state.status->codecSelection==RPE_SPATIAL_VERSION && state.status->packingType==MOTION_BANK_DIRECTIONS) result=0;
    }
    state.status->data.buf=NULL; state.status->data.bufSize=0;
    Memory_free(state.heap,shared,sizeof(RpeMotionBank));
    printf("MOTION_BANK directions=%d bytes=%lu checksum=%08x rc=%d\n",
        MOTION_BANK_DIRECTIONS,(unsigned long)sizeof(RpeMotionBank),(unsigned)state.motionBank->checksum,result);
    return result;
}
int rpeDspConfigure(const RpeRenderConfig *cfg)
{
    RpeSpatialConfig local;
    if (!state.configured || !cfg || !state.catalog) return -1;
    if (cfg->roomPreset < 0 || cfg->roomPreset > 2 || cfg->distanceA < 10 ||
            cfg->distanceA > 80 || cfg->distanceB < 10 || cfg->distanceB > 80) return -2;
    if(APP_ALGO_MODE_IS_MOTION(cfg->mode)) {
        if(!motion_valid(&cfg->motion) || !state.motionBank) return -2;
        local=state.current; local.mode=APP_ALGO_MODE_MOTION; local.pairs=1;
        local.directionA=HRIR_DIRECTION_CODE(0,0); local.directionB=(uint32_t)-1;
        memcpy(local.hrir[0],state.motionBank->hrir[0],sizeof(local.hrir[0]));
        memset(local.hrir[1],0,sizeof(local.hrir[1])); local.motion=cfg->motion;
    } else if (APP_ALGO_MODE_IS_ROOM(cfg->mode) && cfg->mode == (int)state.current.mode &&
            cfg->directionA == (int)state.current.directionA &&
            cfg->directionB == (int)state.current.directionB) local=state.current;
    else if (hrirLoadConfigCatalog(&local, state.hrirDir, state.catalog, cfg->mode,
                cfg->directionA, cfg->directionB) < 0) return -2;
    local.roomPreset=(uint32_t)cfg->roomPreset;
    local.distanceA=(uint32_t)cfg->distanceA; local.distanceB=(uint32_t)cfg->distanceB;
    local.checksum=rpe_spatial_checksum(&local);
    return sendConfig(&local);
}
int rpeDspInit(const rpeDspConfig *cfg)
{
    ISPHDEC1_Params params = {0};
    Rpe_Attributes attr = {0};
    SharedRegion_Entry region = {0};
    const char *stage = "validate-format";
    int rc;
    RpeSpatialConfig local;
    const char *root = getenv("EX04_HRIR_ROOT");
    fprintf(stderr, "RPE_INIT_DIAG_V1: entering initialization\n");
    if (state.systemReady || !cfg || cfg->frameBytes != 4 ||
            cfg->sampleRate != 44100 || cfg->channels != 2 || cfg->bitDepth != 16 ||
            cfg->bufferBytes <= 0 || cfg->bufferBytes > (int)RPE_SPATIAL_BLOCK_BYTES ||
            cfg->bufferBytes % 4) return -1;
    if (!root) root = "hrir";
    if (hrirCatalogResolve(root, cfg->hrirSet, state.hrirDir, sizeof(state.hrirDir),
                state.hrirSet, sizeof(state.hrirSet)) < 0)
        return -1;
    state.catalog = (HrirCatalog *)malloc(sizeof(HrirCatalog));
    if (!state.catalog || hrirCatalogLoad(state.catalog, state.hrirDir) < 0) {
        free(state.catalog); state.catalog = NULL; return -1;
    }
    if (hrirLoadConfigCatalog(&local, state.hrirDir, state.catalog,
                cfg->algorithmMode, cfg->directionA, cfg->directionB) < 0) {
        free(state.catalog); state.catalog = NULL; return -1;
    }
    if (APP_ALGO_MODE_IS_ROOM(cfg->algorithmMode)) {
        if (cfg->roomPreset < 0 || cfg->roomPreset > 2 || cfg->distanceA < 10 ||
                cfg->distanceA > 80 || cfg->distanceB < 10 || cfg->distanceB > 80) {
            free(state.catalog); state.catalog = NULL; return -1;
        }
        local.roomPreset=(uint32_t)cfg->roomPreset; local.distanceA=(uint32_t)cfg->distanceA;
        local.distanceB=(uint32_t)cfg->distanceB; local.checksum=rpe_spatial_checksum(&local);
    }
    if(APP_ALGO_MODE_IS_MOTION(cfg->algorithmMode)) {
        if(!motion_valid(&cfg->motion)) {
            free(state.catalog); state.catalog = NULL; return -1;
        }
        local.motion=cfg->motion; local.checksum=rpe_spatial_checksum(&local);
    }
    stage="preload-motion-bank";
    state.motionBank=(RpeMotionBank *)malloc(sizeof(RpeMotionBank));
    if(!state.motionBank || hrirLoadMotionBankCatalog(state.motionBank, state.hrirDir, state.catalog)<0) goto fail;
    state.maxBytes = cfg->bufferBytes;
    state.tail = local.pairs ? 511 : 0;
    stage = "System_procInit";
    fprintf(stderr, "RPE init: stage=%s begin\n", stage);
    System_procInit(); state.systemReady = 1;
    fprintf(stderr, "RPE init: stage=%s returned (void API)\n", stage);
    stage = "Rpe_init";
    rc = Rpe_init();
    fprintf(stderr, "RPE init: stage=%s rc=%d\n", stage, rc);
    if (rc != RPE_S_SUCCESS) goto fail;
    state.rpeReady = 1;
    params.size = sizeof(params);
    attr.priority = RPE_PROCESSING_PRIORITY_MEDIUM;
    attr.inBufCpuAccessMode = RPE_CPU_ACCESS_MODE_WRITE;
    attr.outBufCpuAccessMode = RPE_CPU_ACCESS_MODE_READ;
    stage = "Rpe_create";
    rc = Rpe_create(RPE_SPATIAL_COMPONENT, &attr, &params, &state.client);
    fprintf(stderr, "RPE init: stage=%s component=%s rc=%d client=%p params_size=%d\n",
            stage, RPE_SPATIAL_COMPONENT, rc, (void *)state.client, (int)params.size);
    if (rc != RPE_S_SUCCESS) goto fail;
    stage = "acquire-control";
    rc = Rpe_acquireCallDescriptor(state.client, RPE_CALL_DESC_CONTROL,
                &state.control, &state.cmd, &state.params, &state.status);
    fprintf(stderr, "RPE init: stage=%s rc=%d\n", stage, rc);
    if (rc != RPE_S_SUCCESS) goto fail;
    memset(state.params, 0, sizeof(*state.params));
    memset(state.status, 0, sizeof(*state.status));
    stage = "GETBUFINFO-handshake";
    fprintf(stderr, "RPE init: expected ack=%d version=%d block_bytes=%u\n",
            RPE_SPATIAL_ACK, (int)RPE_SPATIAL_VERSION, (unsigned)RPE_SPATIAL_BLOCK_BYTES);
    if (control(XDM_GETBUFINFO) < 0 || state.status->postFilter != RPE_SPATIAL_ACK ||
            state.status->codecSelection != RPE_SPATIAL_VERSION ||
            state.status->bufInfo.minNumInBufs != 1 || state.status->bufInfo.minNumOutBufs != 1 ||
            state.status->bufInfo.minInBufSize[0] != RPE_SPATIAL_BLOCK_BYTES ||
            state.status->bufInfo.minOutBufSize[0] != RPE_SPATIAL_BLOCK_BYTES) goto fail;
    stage = "acquire-process";
    rc = Rpe_acquireCallDescriptor(state.client, RPE_CALL_DESC_PROCESS,
                &state.process, &state.in, &state.out, &state.args, &state.result);
    fprintf(stderr, "RPE init: stage=%s rc=%d\n", stage, rc);
    if (rc != RPE_S_SUCCESS) goto fail;
    /* Nested control pointers are outside RPE's normal PCM cache management.
     * Require an uncached ARM mapping instead of sending stale coefficients. */
    stage = "SharedRegion_getEntry";
    rc = SharedRegion_getEntry(IPC_SR_FRAME_BUFFERS_ID, &region);
    fprintf(stderr, "RPE init: stage=%s id=%d rc=%d valid=%d cached=%d\n",
            stage, (int)IPC_SR_FRAME_BUFFERS_ID, rc, (int)region.isValid, (int)region.cacheEnable);
    if (rc < 0 || !region.isValid || region.cacheEnable) {
        fprintf(stderr, "RPE HRIR requires a valid uncached frame-buffer SharedRegion\n");
        goto fail;
    }
    stage = "SharedRegion_getHeap";
    state.heap = SharedRegion_getHeap(IPC_SR_FRAME_BUFFERS_ID);
    fprintf(stderr, "RPE init: stage=%s heap=%p\n", stage, (void *)state.heap);
    if (!state.heap) goto fail;
    stage = "allocate-PCM";
    state.input = Memory_alloc(state.heap, RPE_SPATIAL_BLOCK_BYTES, 128, NULL);
    state.output = Memory_alloc(state.heap, RPE_SPATIAL_BLOCK_BYTES, 128, NULL);
    fprintf(stderr, "RPE init: PCM input=%p output=%p bytes=%u\n",
            state.input, state.output, (unsigned)RPE_SPATIAL_BLOCK_BYTES);
    if (!state.input || !state.output) goto fail;
    stage = "configure-HRIR";
    if(sendMotionBank()<0) goto fail;
    if (sendConfig(&local) < 0) goto fail;
    state.configured = 1;
    printf("RPE configured: version=%u mode=%u A=%u B=%u pairs=%u checksum=%08x tail=%d\n",
            local.version, local.mode, local.directionA, local.directionB,
            local.pairs, local.checksum, state.tail);
    return 0;
fail:
    fprintf(stderr, "RPE initialization/configuration failed: stage=%s\n", stage);
    rpeDspClose();
    return -1;
}
int rpeDspReset(void) {
    state.transition=0; state.blockClips=0;
    state.motionPhase=0;
    return state.configured ? control(XDM_RESET) : -1;
}
int rpeDspTailFrames(void) { return state.configured ? state.tail : 0; }
int rpeDspRoomTransition(void) { return state.transition; }
unsigned int rpeDspBlockClips(void) { return state.blockClips; }
void rpeDspMotionStatus(uint32_t *phase, MotionConfig *config)
{ *phase=state.motionPhase; *config=state.current.motion; }
int rpeDspFreezeMotion(void)
{
    RpeSpatialConfig c=state.current;
    if(!APP_ALGO_MODE_IS_MOTION(c.mode)) return 0;
    c.motion.paused=1; c.checksum=rpe_spatial_checksum(&c);
    return sendConfig(&c);
}
int rpeDspProcessFrames(const void *input, void *output, int frames)
{
    int bytes;
    if (!state.configured || !input || !output || frames <= 0 ||
            frames > state.maxBytes/4) return -1;
    bytes = frames*4;
    memcpy(state.input, input, (size_t)bytes);
    memset(state.args, 0, sizeof(*state.args));
    memset(state.result, 0, sizeof(*state.result));
    state.args->size = sizeof(*state.args); state.result->size = sizeof(*state.result);
    state.result->extendedError = -1;
    state.in->buf = state.input; state.in->bufSize = bytes; state.in->accessMask = 0;
    state.out->buf = state.output; state.out->bufSize = bytes; state.out->accessMask = 0;
    if (Rpe_process(state.process) != RPE_S_SUCCESS || state.result->extendedError ||
            state.out->bufSize != bytes) return -1;
    state.transition=((uint16_t)state.result->dataSize & RPE_ROOM_TRANSITION) != 0;
    state.blockClips=(uint16_t)state.result->dataSize & RPE_ROOM_CLIP_MASK;
    state.clippedSamples+=state.blockClips;
    if(APP_ALGO_MODE_IS_MOTION(state.current.mode) && !state.current.motion.paused)
        state.motionPhase=(state.motionPhase+(uint32_t)frames)%motion_period_frames(&state.current.motion);
    memcpy(output, state.output, (size_t)bytes);
    return frames;
}
