/* Task 2: one bounded audio pool, one RPE owner, independent datagram I/O.
 * The main thread never waits on DSP or a waveform consumer. */
#include "audioEngine.h"
#include "engineIo.h"
#include "../rpe/rpeDsp.h"
#include "../rpe/hrirCatalog.h"
#include "../backend/captureMap.h"
#include "../backend/motionOptions.h"
#include "../../shared/hrir_catalog.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#define SLOTS 4
#define FRAMES 1024
#define FADE 256
#define U64(x) ((unsigned long long)(x))
enum { FREE, READY, WORKING, DONE };
typedef struct {
    short input[FRAMES*2], output[FRAMES*2];
    int state, frames, written, tapped, epoch;
    uint64_t sequence, position, capturedAt;
} Block;
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t ready;
    Block pool[SLOTS];
    rpeDspConfig config;
    HrirCatalog *catalog;
    char hrirSet[HRIR_MAX_SET_NAME];
    CaptureMap captureMap;
    MotionConfig motion, nextMotion;
    uint32_t motionPhase;
    int initialized, stopping, fatal, exited, busy, pending, configResult;
    int mode, a, b, nextMode, nextA, nextB;
    int roomPreset, distanceA, distanceB, nextRoom, nextDistanceA, nextDistanceB;
    int transition, stopFrames;
    short stopOutput[2205*2];
    uint64_t clippedSamples;
    uint64_t configureCalls, configureUs, configureMaxUs, steadyMaxUs, steadyServiceMaxUs;
    uint64_t busySince, processed, processUs, maxUs, overBudget, resets, applied;
    uint64_t startUs, captureFrames, playbackFrames, pipelineMaxUs, serviceMaxUs, serviceOverBudget;
    uint64_t processedFrames, levelLeft, levelRight, levelFrames;
    uint64_t pendingLeft, pendingRight;
    unsigned int pendingFrames;
} Engine;
static volatile sig_atomic_t stopSignal;
static void stopHandler(int sig) { (void)sig; stopSignal = 1; }
static void beginCall(Engine *e)
{
    pthread_mutex_lock(&e->lock);
    e->busy = 1; e->busySince = engineIoNowUs();
    pthread_mutex_unlock(&e->lock);
}
static void endCall(Engine *e)
{
    pthread_mutex_lock(&e->lock); e->busy = 0; pthread_mutex_unlock(&e->lock);
}
static void *worker(void *arg)
{
    Engine *e = arg;
    uint64_t next = 0, expected = 0;
    int lastEpoch = 0, fade = 0, result, failed = 0, renderStop;
    short held[2] = {0,0}, last[2] = {0,0};
    beginCall(e); result = rpeDspInit(&e->config); endCall(e);
    pthread_mutex_lock(&e->lock);
    if (result < 0) { e->fatal = 1; failed = 1; }
    else e->initialized = 1;
    pthread_mutex_unlock(&e->lock);
    while (!failed) {
        Block *block;
        int change, mode, a, b, discontinuity, i, soft, wasTransition;
        RpeRenderConfig target;
        uint64_t started, elapsed, serviceStart;
        uint64_t levelLeft=0,levelRight=0;
        pthread_mutex_lock(&e->lock);
        block = &e->pool[next % SLOTS];
        while (block->state != READY && !e->stopping && !e->fatal)
            pthread_cond_wait(&e->ready, &e->lock);
        if (e->fatal || (block->state != READY && e->stopping)) {
            pthread_mutex_unlock(&e->lock); break;
        }
        block->state = WORKING;
        change = e->pending == 1 && !e->stopping;
        mode = e->nextMode; a = e->nextA; b = e->nextB;
        target.mode=mode; target.directionA=a; target.directionB=b;
        target.roomPreset=e->nextRoom; target.distanceA=e->nextDistanceA; target.distanceB=e->nextDistanceB;
        target.motion=e->nextMotion;
        soft=change && APP_ALGO_MODE_IS_ROOM(mode) && mode==e->mode && a==e->a && b==e->b;
        wasTransition=e->transition;
        if (change) e->pending = 2;
        discontinuity = block->position != expected || block->epoch != lastEpoch;
        pthread_mutex_unlock(&e->lock);
        serviceStart=engineIoNowUs();
        if (change || discontinuity) {
            beginCall(e);
            result = change ? rpeDspConfigure(&target) : rpeDspReset();
            if (!result && soft && discontinuity) result=rpeDspReset();
            endCall(e);
            pthread_mutex_lock(&e->lock);
            if (change) {
                uint64_t configUs=engineIoNowUs()-serviceStart;
                e->configureCalls++; e->configureUs+=configUs;
                if (configUs>e->configureMaxUs) e->configureMaxUs=configUs;
                e->configResult = result; e->pending = 3; e->applied = block->sequence;
                if (!result) {
                    e->mode = mode; e->a = a; e->b = b;
                    e->roomPreset=target.roomPreset; e->distanceA=target.distanceA; e->distanceB=target.distanceB;
                    e->motion=target.motion;
                    if(APP_ALGO_MODE_IS_MOTION(mode)) rpeDspMotionStatus(&e->motionPhase,&e->motion);
                }
            }
            if (result == -1) e->fatal = failed = 1;
            if (!result && (!soft || discontinuity)) {
                e->resets++; fade = FADE; held[0] = last[0]; held[1] = last[1];
            }
            pthread_mutex_unlock(&e->lock);
            if (failed) break;
            /* A rejected local HRIR leaves the old filter intact, but a gap
             * still requires its history to be reset. */
            if (result == -2 && discontinuity) {
                beginCall(e); result = rpeDspReset(); endCall(e);
                pthread_mutex_lock(&e->lock);
                if (result < 0) e->fatal = failed = 1;
                else { e->resets++; fade = FADE; held[0]=last[0]; held[1]=last[1]; }
                pthread_mutex_unlock(&e->lock);
                if (failed) break;
            }
        }
        started = engineIoNowUs(); beginCall(e);
        result = rpeDspProcessFrames(block->input,block->output,block->frames);
        endCall(e); elapsed = engineIoNowUs()-started;
        if (result == block->frames) {
            for (i=0; i<block->frames && fade>0; ++i, --fade) {
                int ear, weight = FADE-fade;
                for (ear=0; ear<2; ++ear)
                    block->output[2*i+ear] = (short)(((int)held[ear]*fade +
                            (int)block->output[2*i+ear]*weight)/FADE);
            }
            last[0]=block->output[2*(block->frames-1)];
            last[1]=block->output[2*(block->frames-1)+1];
            /* Complete PCM output, after startup fade. No sample tap, sqrt or
             * logarithm in the audio worker; publish bounded ~250 ms windows. */
            for(i=0;i<block->frames;++i) {
                int32_t left=block->output[2*i],right=block->output[2*i+1];
                levelLeft+=(uint64_t)(left*left);levelRight+=(uint64_t)(right*right);
            }
            expected=block->position+(uint64_t)block->frames; lastEpoch=block->epoch;
        }
        pthread_mutex_lock(&e->lock);
        if (result != block->frames) e->fatal = failed = 1;
        else {
            if(APP_ALGO_MODE_IS_MOTION(e->mode)) rpeDspMotionStatus(&e->motionPhase,&e->motion);
            e->transition=rpeDspRoomTransition(); e->clippedSamples+=rpeDspBlockClips();
            e->processed++; e->processUs+=elapsed;
            e->processedFrames+=(uint64_t)block->frames;
            if(change || discontinuity) {e->pendingLeft=e->pendingRight=0;e->pendingFrames=0;e->levelFrames=0;}
            e->pendingLeft+=levelLeft;e->pendingRight+=levelRight;e->pendingFrames+=(unsigned)block->frames;
            if(e->pendingFrames>=11025) {
                e->levelLeft=e->pendingLeft;e->levelRight=e->pendingRight;e->levelFrames=e->pendingFrames;
                e->pendingLeft=e->pendingRight=0;e->pendingFrames=0;
            }
            if (elapsed>e->maxUs) e->maxUs=elapsed;
            if (!change && !discontinuity && !wasTransition && !e->transition && elapsed>e->steadyMaxUs)
                e->steadyMaxUs=elapsed;
            if (elapsed*44100 > (uint64_t)block->frames*1000000) e->overBudget++;
            elapsed=engineIoNowUs()-serviceStart;
            if(elapsed>e->serviceMaxUs) e->serviceMaxUs=elapsed;
            if(!change && !discontinuity && !wasTransition && !e->transition && elapsed>e->steadyServiceMaxUs)
                e->steadyServiceMaxUs=elapsed;
            if(elapsed*44100>(uint64_t)block->frames*1000000) e->serviceOverBudget++;
            block->state=DONE; next++;
        }
        pthread_mutex_unlock(&e->lock);
    }
    /* The worker remains the only RPE owner. Publish the complete stop segment
     * once, then the main thread writes it after all accepted audio blocks. */
    pthread_mutex_lock(&e->lock);
    renderStop=!failed && !e->fatal && e->initialized && e->stopping && APP_ALGO_MODE_IS_ROOM(e->mode);
    pthread_mutex_unlock(&e->lock);
    if (renderStop) {
        short zero[FRAMES*2]={0};
        int offset=0, i;
        beginCall(e); result=rpeDspFreezeMotion(); endCall(e);
        if(result<0) failed=1;
        while (!failed && offset<2205) {
            int count=2205-offset;
            if (count>FRAMES) count=FRAMES;
            beginCall(e); result=rpeDspProcessFrames(zero,e->stopOutput+2*offset,count); endCall(e);
            if (result!=count) { failed=1; break; }
            pthread_mutex_lock(&e->lock);
            e->clippedSamples+=rpeDspBlockClips();
            pthread_mutex_unlock(&e->lock);
            offset+=count;
        }
        if (!failed) {
            for (i=0; i<2205; ++i) {
                e->stopOutput[2*i]=(short)((int)e->stopOutput[2*i]*(2204-i)/2204);
                e->stopOutput[2*i+1]=(short)((int)e->stopOutput[2*i+1]*(2204-i)/2204);
            }
            pthread_mutex_lock(&e->lock); e->stopFrames=2205; e->transition=0;
            if(APP_ALGO_MODE_IS_MOTION(e->mode)) rpeDspMotionStatus(&e->motionPhase,&e->motion);
            pthread_mutex_unlock(&e->lock);
        }
    }
    beginCall(e); result=rpeDspClose(); endCall(e);
    pthread_mutex_lock(&e->lock);
    if (result<0 || failed) e->fatal=1;
    e->exited=1;
    pthread_mutex_unlock(&e->lock);
    return NULL;
}
static int integer(const char *s, int low, int high, int *value)
{
    char *end; long n;
    if (!s || !*s) return -1;
    errno=0; n=strtol(s,&end,10);
    if (errno || *end || n<low || n>high) return -1;
    *value=(int)n; return 0;
}
static int validMode(const HrirCatalog *cat, int mode, int a, int b)
{
    if(APP_ALGO_MODE_IS_MOTION(mode)) return a==HRIR_DIRECTION_CODE(0,0) && b==-1;
    if (mode==APP_ALGO_MODE_SPATIAL || mode==APP_ALGO_MODE_ROOM) return hrirCatalogFind(cat, a)>=0 && b==-1;
    if (mode==APP_ALGO_MODE_DUAL || mode==APP_ALGO_MODE_ROOM_DUAL) return hrirCatalogFind(cat, a)>=0 && hrirCatalogFind(cat, b)>=0;
    return (mode==APP_ALGO_MODE_PASSTHROUGH || mode==APP_ALGO_MODE_SWAP_STEREO) &&
            a==-1 && b==-1;
}
static int motionNumbers(const char *text, int values[13])
{
    int i; const char *p=text;
    for(i=0;i<13;++i) {
        char *end; long value;
        while(*p==' ' || *p=='\t') ++p;
        errno=0; value=strtol(p,&end,10);
        if(end==p || errno || value<0 || value>2147483647L || (*end && *end!=' ' && *end!='\t')) return -1;
        values[i]=(int)value; p=end;
    }
    while(*p==' ' || *p=='\t') ++p;
    return *p ? -1 : 0;
}
static void describe(Engine *e, char *out, size_t size, const char *session,
        unsigned int id, int ok, const char *event, uint64_t captured,
        uint64_t dropped, uint64_t played, uint64_t waveDrops, uint64_t replyDrops,
        unsigned int capXruns, unsigned int pbXruns, int highWater)
{
    /* Caller holds the lock. Values are all bounded scalar fields. */
    snprintf(out,size,"{\"v\":1,\"session\":\"%s\",\"id\":%u,\"ok\":%s,\"event\":\"%s\","
        "\"state\":\"%s\",\"hrir\":\"%s\",\"capture_swap\":%d,\"mode\":%d,\"a\":%d,\"b\":%d,\"room\":%d,\"distance_a\":%d,\"distance_b\":%d,"
        "\"transition\":%d,\"clipped_samples\":%llu,\"stop_frames\":%d,\"applied_sequence\":%llu,"
        "\"captured\":%llu,\"processed\":%llu,\"played\":%llu,\"dropped\":%llu,"
        "\"wave_dropped\":%llu,\"reply_dropped\":%llu,\"capture_xruns\":%u,\"playback_xruns\":%u,"
        "\"queue_high_water\":%d,\"process_total_us\":%llu,\"process_max_us\":%llu,"
        "\"processed_frames\":%llu,\"level_energy_l\":%llu,\"level_energy_r\":%llu,\"level_frames\":%llu,"
        "\"over_budget\":%llu,\"history_resets\":%llu,\"elapsed_us\":%llu,"
        "\"capture_frames\":%llu,\"playback_frames\":%llu,\"input_to_write_max_us\":%llu,"
        "\"service_max_us\":%llu,\"service_over_budget\":%llu,"
        "\"configure_calls\":%llu,\"configure_total_us\":%llu,\"configure_max_us\":%llu,"
        "\"steady_max_us\":%llu,\"steady_service_max_us\":%llu,"
        "\"motion_type\":%d,\"motion_period\":%d,\"motion_radius\":%d,\"motion_extent\":%d,"
        "\"motion_offset\":%d,\"motion_near\":%d,\"motion_far\":%d,\"motion_bearing\":%d,"
        "\"motion_clockwise\":%d,\"motion_paused\":%d,\"motion_restart\":%d,\"motion_eccentricity\":%d,\"motion_phase\":%u}",
        session,id,ok?"true":"false",event,e->fatal?"failed":(!strcmp(event,"finished")?"stopped":(e->stopping?"stopping":
        (e->initialized?"running":"starting"))),e->hrirSet,e->captureMap.swap,e->mode,e->a,e->b,e->roomPreset,e->distanceA,e->distanceB,
        e->transition,U64(e->clippedSamples),e->stopFrames,U64(e->applied),
        U64(captured),U64(e->processed),U64(played),U64(dropped),U64(waveDrops),U64(replyDrops),
        capXruns,pbXruns,highWater,U64(e->processUs),U64(e->maxUs),
        U64(e->processedFrames),U64(e->levelLeft),U64(e->levelRight),U64(e->levelFrames),U64(e->overBudget),U64(e->resets),
        U64(engineIoNowUs()-e->startUs),U64(e->captureFrames),U64(e->playbackFrames),
        U64(e->pipelineMaxUs),U64(e->serviceMaxUs),U64(e->serviceOverBudget),
        U64(e->configureCalls),U64(e->configureUs),U64(e->configureMaxUs),
        U64(e->steadyMaxUs),U64(e->steadyServiceMaxUs),
        (int)e->motion.trajectory,(int)e->motion.periodMs,(int)e->motion.radius,(int)e->motion.extent,
        (int)e->motion.offset,(int)e->motion.nearDistance,(int)e->motion.farDistance,(int)e->motion.bearing,
        (int)e->motion.clockwise,(int)e->motion.paused,(int)e->motion.restart,(int)e->motion.eccentricity,(unsigned)e->motionPhase);
}
static void wavePacket(char *out, size_t size, const char *session, const Block *b)
{
    int i, count=(b->frames+15)/16;
    size_t used=(size_t)snprintf(out,size,"{\"v\":1,\"session\":\"%s\",\"sequence\":%llu,"
        "\"frame\":%llu,\"epoch\":%d,\"frames\":%d,\"rate\":44100,\"step\":16,\"count\":%d,\"pcm\":[",
        session,U64(b->sequence),U64(b->position),b->epoch,b->frames,count);
    for(i=0;i<count;++i) {
        int j=i*32;
        int n=snprintf(out+used,size-used,"%s%d,%d,%d,%d",i?",":"",
            b->input[j],b->input[j+1],b->output[j],b->output[j+1]);
        if(n<0 || (size_t)n>=size-used) { out[0]=0; return; }
        used+=(size_t)n;
    }
    snprintf(out+used,size-used,"]}");
}
int audioEngineMain(int argc, char **argv)
{
    Engine e;
    EngineIo *io;
    pthread_t thread;
    const char *socketPath="/tmp/ex04-engine.sock", *capture="default", *playback="default", *hrirSet=NULL;
    char hrirDir[1024];
    int seconds=0, timeoutMs=2000, startupTimeoutMs=15000, check=0, i, result=0, used=0, highWater=0, epoch=0;
    int timeoutReported=0, stopWritten=0;
    uint64_t submitted=0, consumed=0, captured=0, dropped=0, played=0;
    uint64_t position=0, waveDrops=0, replyDrops=0, start, lastRead, lastWrite, drainStart=0;
    unsigned int capXruns=0, pbXruns=0, pendingId=0;
    char session[64], wavePath[108]="", response[4096], request[512], wave[4096];
    EnginePeer pendingPeer;
    memset(&e,0,sizeof(e)); e.a=e.b=-1; e.mode=APP_ALGO_MODE_PASSTHROUGH;
    e.roomPreset=RPE_ROOM_SMALL; e.distanceA=e.distanceB=10;
    e.motion=motion_defaults();
    for(i=0;i<argc;++i) {
        const char *name=argv[i], *value;
        if(!strcmp(name,"--check")) { check=1; continue; }
        if(++i>=argc) goto usage;
        value=argv[i];
        if(!strcmp(name,"--socket")) socketPath=value;
        else if(!strcmp(name,"--capture")) capture=value;
        else if(!strcmp(name,"--playback")) playback=value;
        else if(!strcmp(name,"--seconds")) { if(integer(value,0,2147,&seconds)) goto usage; }
        else if(!strcmp(name,"--timeout-ms")) { if(integer(value,100,30000,&timeoutMs)) goto usage; }
        else if(!strcmp(name,"--startup-timeout-ms")) { if(integer(value,100,60000,&startupTimeoutMs)) goto usage; }
        else if(!strcmp(name,"--mode")) { if(integer(value,0,14,&e.mode)) goto usage; }
        else if(!strcmp(name,"--a")) { if(integer(value,0,200000,&e.a)) goto usage; }
        else if(!strcmp(name,"--b")) { if(integer(value,0,200000,&e.b)) goto usage; }
        else if(!strcmp(name,"--room")) { if(integer(value,0,2,&e.roomPreset)) goto usage; }
        else if(!strcmp(name,"--distance-a")) { if(integer(value,10,80,&e.distanceA)) goto usage; }
        else if(!strcmp(name,"--distance-b")) { if(integer(value,10,80,&e.distanceB)) goto usage; }
        else if(!strcmp(name,"--hrir")) hrirSet=value;
        else if(motion_option(&e.motion,name,value)<=0) goto usage;
    }
    e.catalog=(HrirCatalog *)malloc(sizeof(HrirCatalog));
    if(!e.catalog) return 1;
    if(hrirCatalogResolve(getenv("EX04_HRIR_ROOT"),hrirSet,hrirDir,sizeof(hrirDir),
            e.hrirSet,sizeof(e.hrirSet))<0 || hrirCatalogLoad(e.catalog,hrirDir)<0) {
        free(e.catalog);
        goto usage;
    }
    motion_canonicalize(&e.motion);
    if(APP_ALGO_MODE_IS_MOTION(e.mode)) { e.a=HRIR_DIRECTION_CODE(0,0); e.b=-1; }
    if(socketPath[0]!='/' || strlen(socketPath)>=108 || !*capture || !*playback ||
            !validMode(e.catalog,e.mode,e.a,e.b) || !motion_valid(&e.motion)) {
        free(e.catalog);
        goto usage;
    }
    if(captureMapInit(&e.captureMap)<0) { free(e.catalog); return 1; }
    captureMapLog(&e.captureMap);
    if(check) { printf("engine check PASS hrir=%s\n",e.hrirSet); free(e.catalog); return 0; }
    setvbuf(stdout,NULL,_IOLBF,0);
    stopSignal=0; signal(SIGINT,stopHandler); signal(SIGTERM,stopHandler);
    io=engineIoOpen(socketPath,capture,playback);
    if(!io) { free(e.catalog); return 1; }
    if(pthread_mutex_init(&e.lock,NULL)) { engineIoClose(io); free(e.catalog); return 1; }
    if(pthread_cond_init(&e.ready,NULL)) { pthread_mutex_destroy(&e.lock); engineIoClose(io); free(e.catalog); return 1; }
    e.config.remoteProcName="DSP"; e.config.hrirSet=hrirSet; e.config.frameBytes=4; e.config.bufferBytes=FRAMES*4;
    e.config.sampleRate=44100; e.config.channels=2; e.config.bitDepth=16;
    e.config.algorithmMode=e.mode; e.config.directionA=e.a; e.config.directionB=e.b;
    e.config.roomPreset=e.roomPreset; e.config.distanceA=e.distanceA; e.config.distanceB=e.distanceB;
    e.config.motion=e.motion;
    start=lastRead=lastWrite=engineIoNowUs();
    e.startUs=start;
    snprintf(session,sizeof(session),"%ld-%llu",(long)getpid(),U64(start));
    if(pthread_create(&thread,NULL,worker,&e)) {
        pthread_cond_destroy(&e.ready); pthread_mutex_destroy(&e.lock); engineIoClose(io); free(e.catalog); return 1;
    }
    printf("ENGINE_START session=%s socket=%s hrir=%s rate=44100 frames=1024 slots=4\n",session,socketPath,e.hrirSet);
    for(;;) {
        uint64_t now=engineIoNowUs();
        int initialized, stopping, fatal, exited, busy, pending, configResult;
        uint64_t busySince;
        pthread_mutex_lock(&e.lock);
        if(stopSignal || (seconds && now-start>=(uint64_t)seconds*1000000)) e.stopping=1;
        initialized=e.initialized; stopping=e.stopping; fatal=e.fatal; exited=e.exited;
        busy=e.busy; busySince=e.busySince; pending=e.pending; configResult=e.configResult;
        if(stopping || fatal) pthread_cond_signal(&e.ready);
        if(pending==3) {
            describe(&e,response,sizeof(response),session,pendingId,configResult==0,
                configResult==0?"applied":(configResult==-2?"hrir_rejected":"dsp_failed"),
                captured,dropped,played,waveDrops,replyDrops,capXruns,pbXruns,highWater);
            e.pending=0;
        }
        pthread_mutex_unlock(&e.lock);
        if(pending==3 && engineIoReply(io,&pendingPeer,response)<0) replyDrops++;
        if(busy && now>=busySince && now-busySince>(uint64_t)(initialized?timeoutMs:startupTimeoutMs)*1000) {
            /* RPE exposes no verified cancellation API. Never free live shared
             * buffers or join a hung call. The outer runner must stop firmware. */
            fprintf(stderr,"ENGINE_DSP_TIMEOUT session=%s phase=%s timeout_ms=%d recovery=runner_firmware_stop\n",
                    session,initialized?"running":"startup",initialized?timeoutMs:startupTimeoutMs);
            engineIoUnlink(io); fflush(NULL); _exit(124);
        }
        for(i=0;i<8;++i) {
            EnginePeer peer;
            char version[8], wanted[64], idText[16], command[16], extra[384]="";
            unsigned int id=0;
            int count,n=engineIoReceive(io,request,sizeof(request),&peer), ok=0, defer=0;
            const char *event="invalid_request";
            if(n==0) break;
            if(n<0) continue;
            count=sscanf(request,"%7s %63s %15s %15s %383[^\n]",version,wanted,idText,command,extra);
            if(count>=4) {
                int parsed;
                if(integer(idText,1,2147483647,&parsed)==0) id=(unsigned int)parsed;
            }
            pthread_mutex_lock(&e.lock);
            if(count>=4 && id && !strcmp(version,"v1")) {
                if(!strcmp(command,"hello") && !strcmp(wanted,"-") && count==4) { ok=1; event="hello"; }
                else if(strcmp(wanted,session)) event="stale_session";
                else if(!strcmp(command,"status") && count==4) { ok=1; event="status"; }
                else if(!strcmp(command,"stop") && count==4) {
                    e.stopping=1; pthread_cond_signal(&e.ready); ok=1; event="stop_accepted";
                }
                else if(!strcmp(command,"watch") && count==5 && extra[0]=='/' &&
                        strlen(extra)<sizeof(wavePath) && !strchr(extra,' ')) {
                    strcpy(wavePath,extra); ok=1; event="watching";
                }
                else if(!strcmp(command,"unwatch") && count==4) { wavePath[0]=0; ok=1; event="unwatched"; }
                else if(!strcmp(command,"set-motion") && count==5) {
                    int room, values[13]; MotionConfig m=motion_defaults();
                    if(!motionNumbers(extra,values)) {
                        room=values[0];
                        m.trajectory=values[1]; m.periodMs=values[2]; m.radius=values[3]; m.extent=values[4];
                        m.offset=values[5]; m.nearDistance=values[6]; m.farDistance=values[7];
                        m.bearing=values[8]; m.clockwise=values[9]; m.paused=values[10]; m.restart=values[11]; m.eccentricity=values[12];
                        motion_canonicalize(&m);
                        if(room>=0 && room<=2 && motion_valid(&m)) {
                            if(e.stopping || e.fatal || !e.initialized) event="not_running";
                            else if(e.pending) event="busy";
                            else {
                                e.nextMode=APP_ALGO_MODE_MOTION; e.nextA=HRIR_DIRECTION_CODE(0,0); e.nextB=-1;
                                e.nextRoom=room; e.nextDistanceA=e.nextDistanceB=10; e.nextMotion=m;
                                e.pending=1; pendingPeer=peer; pendingId=id; defer=1;
                            }
                        }
                    }
                }
                else if((!strcmp(command,"set") || !strcmp(command,"set-room")) && count==5) {
                    char m[16],a[16],b[16],r[16],x[16],y[16],tail[2];
                    int mode,da,db,room=1,distanceA=10,distanceB=10;
                    int isRoom=!strcmp(command,"set-room");
                    int fields=isRoom ? sscanf(extra,"%15s %15s %15s %15s %15s %15s %1s",m,a,b,r,x,y,tail) :
                            sscanf(extra,"%15s %15s %15s %1s",m,a,b,tail);
                    if(fields==(isRoom?6:3) &&
                            !integer(m,0,13,&mode) && !integer(a,-1,200000,&da) &&
                            !integer(b,-1,200000,&db) && validMode(e.catalog,mode,da,db) &&
                            (!!APP_ALGO_MODE_IS_ROOM(mode))==isRoom &&
                            (!isRoom || (!integer(r,0,2,&room) && !integer(x,10,80,&distanceA) &&
                             !integer(y,10,80,&distanceB)))) {
                        if(e.stopping || e.fatal || !e.initialized) event="not_running";
                        else if(e.pending) event="busy";
                        else {
                            e.nextMode=mode; e.nextA=da; e.nextB=db; e.pending=1;
                            e.nextRoom=room; e.nextDistanceA=distanceA; e.nextDistanceB=distanceB;
                            pendingPeer=peer; pendingId=id; defer=1;
                        }
                    }
                }
            }
            if(!defer) describe(&e,response,sizeof(response),session,id,ok,event,captured,dropped,
                    played,waveDrops,replyDrops,capXruns,pbXruns,highWater);
            pthread_mutex_unlock(&e.lock);
            if(!defer && engineIoReply(io,&peer,response)<0) replyDrops++;
        }
        pthread_mutex_lock(&e.lock);
        initialized=e.initialized; stopping=e.stopping; fatal=e.fatal; exited=e.exited;
        pthread_mutex_unlock(&e.lock);
        if(initialized && !stopping && !fatal) {
            short input[FRAMES*2];
            int n=engineIoRead(io,input,FRAMES);
            if(n==-2) { capXruns++; epoch++; lastRead=now; }
            else if(n<0 || n>FRAMES) { fprintf(stderr,"ENGINE_CAPTURE_FAILED\n"); fatal=1; }
            else if(n>0) {
                Block *b=&e.pool[submitted%SLOTS];
                captureMapApply(&e.captureMap,input,n);
                captured++; lastRead=now;
                pthread_mutex_lock(&e.lock);
                if(b->state!=FREE) { dropped++; epoch++; }
                else {
                    memcpy(b->input,input,(size_t)n*4); b->frames=n; b->written=b->tapped=0;
                    b->sequence=captured; b->position=position; b->epoch=epoch;
                    b->capturedAt=now;
                    b->state=READY; submitted++; used++;
                    if(used>highWater) highWater=used;
                    pthread_cond_signal(&e.ready);
                }
                pthread_mutex_unlock(&e.lock);
                position+=(uint64_t)n;
                e.captureFrames=position;
            }
            if(now-lastRead>(uint64_t)timeoutMs*1000 || capXruns>1000) {
                fprintf(stderr,"ENGINE_CAPTURE_TIMEOUT_OR_XRUN_LIMIT\n"); fatal=1;
            }
        } else if(!initialized) lastRead=lastWrite=now;
        if(used && !fatal) {
            Block *b=&e.pool[consumed%SLOTS]; int done;
            pthread_mutex_lock(&e.lock); done=b->state==DONE; pthread_mutex_unlock(&e.lock);
            if(done) {
                int n;
                if(!b->tapped) {
                    if(*wavePath) {
                        wavePacket(wave,sizeof(wave),session,b);
                        if(!*wave || engineIoWave(io,wavePath,wave)<0) waveDrops++;
                    }
                    b->tapped=1;
                }
                n=engineIoWrite(io,b->output+b->written*2,b->frames-b->written);
                if(n==-2) pbXruns++;
                else if(n<0 || n>b->frames-b->written) { fprintf(stderr,"ENGINE_PLAYBACK_FAILED\n"); fatal=1; }
                else if(n>0) {
                    b->written+=n; lastWrite=now;
                    if(b->written==b->frames) {
                        uint64_t latency=now-b->capturedAt;
                        if(latency>e.pipelineMaxUs) e.pipelineMaxUs=latency;
                        e.playbackFrames+=(uint64_t)b->frames;
                        pthread_mutex_lock(&e.lock); b->state=FREE; pthread_mutex_unlock(&e.lock);
                        consumed++; played++; used--;
                    }
                }
            }
            if(now-lastWrite>(uint64_t)timeoutMs*1000 || pbXruns>1000) {
                fprintf(stderr,"ENGINE_PLAYBACK_TIMEOUT_OR_XRUN_LIMIT\n"); fatal=1;
            }
        } else if(!used) lastWrite=now;
        if(fatal) {
            pthread_mutex_lock(&e.lock); e.fatal=1; e.stopping=1;
            pthread_cond_signal(&e.ready); pthread_mutex_unlock(&e.lock);
            if(exited) break;
        } else if(stopping && !used && exited && stopWritten<e.stopFrames) {
            int n=engineIoWrite(io,e.stopOutput+2*stopWritten,e.stopFrames-stopWritten);
            if(n==-2) pbXruns++;
            else if(n<0 || n>e.stopFrames-stopWritten) {
                pthread_mutex_lock(&e.lock); e.fatal=1; pthread_mutex_unlock(&e.lock);
                timeoutReported=1; break;
            } else if(n>0) { stopWritten+=n; e.playbackFrames+=(uint64_t)n; lastWrite=now; }
            if(!drainStart) drainStart=now;
            if(now-drainStart>(uint64_t)timeoutMs*1000) {
                pthread_mutex_lock(&e.lock); e.fatal=1; pthread_mutex_unlock(&e.lock);
                timeoutReported=1; break;
            }
            if(stopWritten==e.stopFrames) drainStart=0;
        } else if(stopping && !used && exited) {
            int drain=engineIoDrain(io);
            if(!drainStart) drainStart=now;
            if(drain==1) break;
            if(drain<0 || now-drainStart>(uint64_t)timeoutMs*1000) {
                pthread_mutex_lock(&e.lock); e.fatal=1; pthread_mutex_unlock(&e.lock);
                timeoutReported=1; break;
            }
        }
        engineIoSleep();
    }
    pthread_join(thread,NULL);
    pthread_mutex_lock(&e.lock);
    result=e.fatal?1:0;
    describe(&e,response,sizeof(response),session,0,!result,"finished",captured,dropped,played,
            waveDrops,replyDrops,capXruns,pbXruns,highWater);
    if(e.pending==1 || e.pending==2) {
        char canceled[2048];
        describe(&e,canceled,sizeof(canceled),session,pendingId,0,"canceled",captured,dropped,
                played,waveDrops,replyDrops,capXruns,pbXruns,highWater);
        if(engineIoReply(io,&pendingPeer,canceled)<0) replyDrops++;
    }
    pthread_mutex_unlock(&e.lock);
    if(timeoutReported) fprintf(stderr,"ENGINE_DRAIN_FAILED\n");
    printf("ENGINE_FINAL %s\n",response);
    engineIoClose(io); pthread_cond_destroy(&e.ready); pthread_mutex_destroy(&e.lock);
    free(e.catalog);
    return result;
usage:
    fprintf(stderr,"engine [--socket /tmp/ex04-engine.sock] [--capture default] [--playback default] "
        "[--seconds 0..2147] [--mode N] [--a CODE] [--b CODE] [--timeout-ms 100..30000] "
        "[--startup-timeout-ms 100..60000] [--room 0..2] [--distance-a 10..80] [--distance-b 10..80] [--hrir NAME] [--check]\n"
        "Motion: --mode 14 --trajectory circle|line|radial|tilted40|front-circle --period-ms 4000..60000\n"
        "--radius-tenths N --eccentricity-tenths 0..35 --extent-tenths N --offset-tenths N --near-tenths N --far-tenths N\n"
        "--bearing 0..359 --clockwise 0|1 --motion-paused 0|1 --restart N\n");
    return 2;
}
