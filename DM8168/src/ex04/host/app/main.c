/*
 * main.c
 *
 * ARM audio entry point. Transport is selected by host/backend/audioDsp.h;
 * final offline builds define EX04_USE_RPE.
 */

/* EZSDK GNU90 rules need the C99 stdio declarations for snprintf. */
#ifndef _ISOC99_SOURCE
#define _ISOC99_SOURCE 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <pthread.h>
#include <errno.h>
#include <sys/stat.h>

#include "../../shared/AppCommon.h"
#include "../../shared/hrir_catalog.h"
#ifdef EX04_USE_RPE
#include "../rpe/hrirCatalog.h"
#endif
#include "../audio/audioConfig.h"
#include "../audio/audioCapture.h"
#include "../audio/audioPlayback.h"
#include "../audio/audioWav.h"
#include "../backend/audioDsp.h"
#include "../backend/captureMap.h"
#include "../backend/motionOptions.h"
#ifdef EX04_ENGINE
#include "../engine/audioEngine.h"
#ifdef EX04_ENGINE_CLI
#include "../engine/engineCli.h"
#endif
#endif

#define APP_FRAME_BYTES 4
#define APP_DEFAULT_AUDIO_SECONDS 5
#define APP_AUDIO_ASYNC_BLOCKS 4

typedef struct {
    short *inPcm;
    short *outPcm;
    int    frameCount;
    int    payloadBytes;
} audioAsyncBlock;

typedef struct audioPipelineContext audioPipelineContext;

static void fillPcm(short *pcm, int sampleCount, int round);
static int verifyPassthrough(short *inPcm, short *outPcm, int byteCount);
static int verifyAlgorithmOutput(int algorithmMode, short *inPcm,
        short *outPcm, int frameCount);
static void dumpBytes(const char *label, short *pcm, int byteCount);
static int runSmokeTest(const char *remoteProcName, int algorithmMode);
static int runAudioPipeline(const char *remoteProcName, int durationSec,
        const char *outFileName, int algorithmMode, int directionA, int directionB);
static int runRecordPipeline(const char *fileName, int durationSec);
static int runFilePipeline(const char *remoteProcName, const char *fileName,
        const char *outFileName, int algorithmMode, int directionA, int directionB);
static int audioPipelineCallback(short *pcmData, int frameCount, void *userData);
static int recordCallback(short *pcmData, int frameCount, void *userData);
static int audioAsyncStart(audioPipelineContext *ctx, int blockBytes);
static void audioAsyncStop(audioPipelineContext *ctx);
static int audioAsyncSubmit(audioPipelineContext *ctx, short *pcmData,
        int frameCount, int payloadBytes);
static void *audioAsyncWorker(void *arg);
static void audioAsyncAbort(audioPipelineContext *ctx, int activeIndex);
static void audioAsyncReturnReadyBlocks(audioPipelineContext *ctx);
static void audioAsyncQueuePush(int *queue, int *tail, int *count, int value);
static int audioAsyncQueuePop(int *queue, int *head, int *count);
static void handleSignal(int signum);
static void printUsage(const char *prog);
static int parseAlgorithmMode(const char *text, int *algorithmMode);
static int parseDurationSec(const char *text, int *durationSec);
static const char *algorithmModeName(int algorithmMode);
static int isAppMode(const char *text);
static int parseNamedOptions(int argc, char **argv, int argi, const char *mode,
        const char **input, const char **output, int *seconds, int *algorithm,
        int *directionA, int *directionB);

typedef struct audioPipelineContext {
    int    outBytes;
    int    frameBytes;
    int    blocks;
    int    status;
    int    asyncReady;
    int    workerStarted;
    int    stopping;
    int    droppedBlocks;
    audioAsyncBlock blocksPool[APP_AUDIO_ASYNC_BLOCKS];
    int    freeQueue[APP_AUDIO_ASYNC_BLOCKS];
    int    readyQueue[APP_AUDIO_ASYNC_BLOCKS];
    int    freeHead;
    int    freeTail;
    int    freeCount;
    int    readyHead;
    int    readyTail;
    int    readyCount;
    pthread_t worker;
    pthread_mutex_t lock;
    pthread_cond_t freeCond;
    pthread_cond_t readyCond;
    int    pbReady;
    int    saveOutput;
    audioConfig pbCfg;
    audioWavFile wav;
} audioPipelineContext;

typedef struct {
    audioWavFile wav;
    int          blocks;
    int          status;
    int          frameBytes;
} recordPipelineContext;

static volatile sig_atomic_t gStopRequested = 0;
/* Named file/audio CLI options; one pipeline runs in this process. */
static int gRoomPreset = 1, gDistanceA = 10, gDistanceB = 10;
static const char *gHrirSet = NULL;
static CaptureMap gCaptureMap;
static MotionConfig gMotion;
#ifdef EX04_USE_RPE
static int directionAvailable(int code)
{
    char dir[1024], setName[HRIR_MAX_SET_NAME];
    HrirCatalog *cat = (HrirCatalog *)malloc(sizeof(HrirCatalog));
    int ok = 0;
    if (!cat) return 0;
    if (hrirCatalogResolve(getenv("EX04_HRIR_ROOT"), gHrirSet, dir, sizeof(dir),
                setName, sizeof(setName)) == 0 &&
            hrirCatalogLoad(cat, dir) == 0 &&
            hrirCatalogFind(cat, code) >= 0) {
        ok = 1;
    }
    free(cat);
    return ok;
}
#endif

int main(int argc, char *argv[])
{
    const char *remoteProcName = "DSP";
    const char *mode = "smoke";
    const char *modeArg = NULL;
    const char *modeArg2 = NULL;
    int         argi = 1;
    int         durationSec = APP_DEFAULT_AUDIO_SECONDS;
    int         algorithmMode = APP_ALGO_MODE_PASSTHROUGH;
    int         audioAlgorithmSet = 0;
    int         parsedAlgorithmMode = 0;
    int         directionA = -1;
    int         directionB = -1;
    int         checkOnly = 0;
    int         scan;
    gMotion=motion_defaults();

#ifdef EX04_ENGINE
#ifdef EX04_ENGINE_CLI
    if (argc>1 && strcmp(argv[1],"engine-ctl")==0)
        return engineControlMain(argc-2,argv+2);
    if (argc>1 && strcmp(argv[1],"engine-tap")==0)
        return engineTapMain(argc-2,argv+2);
#endif
    if (argc>1 && strcmp(argv[1],"engine")==0)
        return audioEngineMain(argc-2,argv+2);
    if (argc>2 && strcmp(argv[1],"DSP")==0 && strcmp(argv[2],"engine")==0)
        return audioEngineMain(argc-3,argv+3);
#endif

    for (scan = 1; scan < argc; scan++) {
        if (strcmp(argv[scan], "--check") == 0) {
            int move;
            if (checkOnly) return (1);
            checkOnly = 1;
            for (move = scan; move < argc - 1; move++) argv[move] = argv[move + 1];
            argc--;
            scan--;
        }
    }
    if ((argc == 2) && ((strcmp(argv[1], "--help") == 0) ||
            (strcmp(argv[1], "-h") == 0))) {
        printUsage(argv[0]);
        return (0);
    }

    /* Flush pipe logs promptly and install cooperative stop before init. */
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGINT, handleSignal);
    printf("main: control ready\n");

    if ((argi < argc) && !isAppMode(argv[argi])) {
        if (argv[argi][0] == '-') {
            printUsage(argv[0]);
            return (1);
        }
        remoteProcName = argv[argi++];
    }

    if (argi < argc) {
        if (!isAppMode(argv[argi])) {
            printUsage(argc > 0 ? argv[0] : "app_host");
            return (1);
        }
        mode = argv[argi++];
    }

    if (strcmp(mode, "hrir-sets") == 0) {
        if (argi != argc) return (1);
#ifdef EX04_USE_RPE
        {
            char names[32][HRIR_MAX_SET_NAME];
            int count = hrirCatalogListSets(getenv("EX04_HRIR_ROOT"), names, 32);
            if (count < 0) return (1);
            printf("HRIR sets: %d\n", count);
            for (scan = 0; scan < count; scan++) {
                printf("%s\n", names[scan]);
            }
        }
#else
        printf("HRIR sets: 1\nmit_kemar\n");
#endif
        return (0);
    }

    if (strcmp(mode, "directions") == 0) {
        if (argi + 2 == argc && strcmp(argv[argi], "--hrir") == 0) {
            gHrirSet = argv[argi + 1];
            argi += 2;
        }
        if (argi != argc) return (1);
#ifdef EX04_USE_RPE
        {
            char dir[1024], setName[HRIR_MAX_SET_NAME];
            HrirCatalog *cat = (HrirCatalog *)malloc(sizeof(HrirCatalog));
            if (!cat) return (1);
            if (hrirCatalogResolve(getenv("EX04_HRIR_ROOT"), gHrirSet, dir, sizeof(dir),
                        setName, sizeof(setName)) < 0 ||
                    hrirCatalogLoad(cat, dir) < 0) {
                free(cat);
                fprintf(stderr, "main: HRIR catalog unavailable\n");
                return (1);
            }
            printf("HRIR directions: %d (elevation, azimuth, code)\n", cat->count);
            for (scan = 0; scan < cat->count; scan++) {
                printf("%d %d %d\n", cat->directions[scan].elevation,
                        cat->directions[scan].azimuth, cat->directions[scan].code);
            }
            free(cat);
        }
#else
        if (gHrirSet && strcmp(gHrirSet, "mit_kemar") != 0) return (1);
        printf("HRIR directions: %d (elevation, azimuth, code)\n", HRIR_DIRECTION_COUNT);
        for (scan = 0; scan < HRIR_DIRECTION_COUNT; scan++) {
            printf("%d %d %d\n", kHrirDirections[scan].elevation,
                    kHrirDirections[scan].azimuth, kHrirDirections[scan].code);
        }
#endif
        return (0);
    }

    if ((argi < argc) && (strncmp(argv[argi], "--", 2) != 0)) {
        for (scan = argi; scan < argc; scan++) {
            if (strncmp(argv[scan], "--", 2) == 0) {
                printf("main: do not mix positional arguments with named options\n");
                return (1);
            }
        }
    }
    if ((argi < argc) && (strncmp(argv[argi], "--", 2) == 0)) {
        const char *input = NULL;
        const char *output = NULL;
        if (parseNamedOptions(argc, argv, argi, mode, &input, &output,
                &durationSec, &algorithmMode, &directionA, &directionB) < 0) {
            printUsage(argv[0]);
            return (1);
        }
        modeArg = (strcmp(mode, "file") == 0) ? input : output;
        modeArg2 = output;
        argi = argc;
    }
    else if (strcmp(mode, "smoke") == 0) {
        if (argi < argc) {
            if (parseAlgorithmMode(argv[argi++], &algorithmMode) < 0) {
                printUsage(argc > 0 ? argv[0] : "app_host");
                return (1);
            }
        }
    }
    else if (strcmp(mode, "audio") == 0) {
        if (argi < argc) {
            if (parseDurationSec(argv[argi], &durationSec) == 0) {
                argi++;
            }
            else if ((argv[argi][0] != '\0') &&
                    (strspn(argv[argi], "0123456789") == strlen(argv[argi]))) {
                printf("main: seconds must be in range 0..2147\n");
                return (1);
            }
        }

        while (argi < argc) {
            if (parseAlgorithmMode(argv[argi], &parsedAlgorithmMode) == 0) {
                if (audioAlgorithmSet != 0) {
                    printUsage(argc > 0 ? argv[0] : "app_host");
                    return (1);
                }
                algorithmMode = parsedAlgorithmMode;
                audioAlgorithmSet = 1;
                argi++;
            }
            else if (modeArg == NULL) {
                modeArg = argv[argi++];
            }
            else {
                printUsage(argc > 0 ? argv[0] : "app_host");
                return (1);
            }
        }
    }
    else if (strcmp(mode, "record") == 0) {
        if (argi >= argc) {
            printUsage(argc > 0 ? argv[0] : "app_host");
            return (1);
        }
        modeArg = argv[argi++];
        if (argi < argc) {
            if (parseDurationSec(argv[argi++], &durationSec) < 0) {
                printUsage(argc > 0 ? argv[0] : "app_host");
                return (1);
            }
        }
    }
    else if (strcmp(mode, "file") == 0) {
        if (argi >= argc) {
            printUsage(argc > 0 ? argv[0] : "app_host");
            return (1);
        }
        modeArg = argv[argi++];
        if (argi < argc) {
            if (parseAlgorithmMode(argv[argi], &algorithmMode) == 0) {
                argi++;
            }
            else {
                modeArg2 = argv[argi++];
                if (argi < argc) {
                    if (parseAlgorithmMode(argv[argi++],
                            &algorithmMode) < 0) {
                        printUsage(argc > 0 ? argv[0] : "app_host");
                        return (1);
                    }
                }
            }
        }
    }

    if (argi != argc) {
        printUsage(argc > 0 ? argv[0] : "app_host");
        return (1);
    }

    if (durationSec < 0) {
        durationSec = 0;
    }

    if ((strcmp(mode, "smoke") == 0) &&
            ((algorithmMode == APP_ALGO_MODE_SPATIAL) ||
             (algorithmMode == APP_ALGO_MODE_DUAL) || APP_ALGO_MODE_IS_ROOM(algorithmMode))) {
        printf("main: spatial modes require 44100-Hz file or audio mode\n");
        return (1);
    }
    if (APP_ALGO_MODE_IS_MOTION(algorithmMode) && !motion_valid(&gMotion)) return 1;
    if (APP_ALGO_MODE_IS_ROOM(algorithmMode)) {
        if (!strcmp(mode,"audio") && modeArg != NULL) {
            fprintf(stderr,"main: realtime room output uses engine playback; use file mode to save a WAV\n");
            return 1;
        }
#ifndef EX04_USE_RPE
        printf("main: room modes require the RPE backend\n");
        return 1;
#else
        if ((!APP_ALGO_MODE_IS_MOTION(algorithmMode) && !directionAvailable(directionA)) ||
                (algorithmMode == APP_ALGO_MODE_ROOM_DUAL && !directionAvailable(directionB))) return 1;
#endif
    }

    /* Realtime room audio delegates to the engine, which resolves its mapping.
     * The preflight-only path must still validate before the runner loads DSP. */
    if ((!strcmp(mode, "record") || !strcmp(mode, "audio")) &&
            (!APP_ALGO_MODE_IS_ROOM(algorithmMode) || checkOnly)) {
        if (captureMapInit(&gCaptureMap) < 0) return 1;
        captureMapLog(&gCaptureMap);
    }

    if (checkOnly) {
        printf("check PASS: mode=%s algo=%s directionA=%d directionB=%d\n",
                mode, algorithmModeName(algorithmMode), directionA, directionB);
        return (0);
    }

    if (strcmp(mode, "smoke") == 0) {
        return (runSmokeTest(remoteProcName, algorithmMode));
    }

    if (strcmp(mode, "audio") == 0) {
        if (APP_ALGO_MODE_IS_ROOM(algorithmMode)) {
#ifdef EX04_ENGINE
            const char *names[7]={"--mode","--a","--b","--room","--distance-a","--distance-b","--seconds"};
            int values[7], i, count=0;
            char text[7][24], motionText[12][24], *args[48];
            const char *motionNames[]={"--trajectory","--period-ms","--radius-tenths","--extent-tenths",
                "--offset-tenths","--near-tenths","--far-tenths","--bearing","--clockwise","--motion-paused","--restart","--eccentricity-tenths"};
            int motionValues[12];
            values[0]=algorithmMode; values[1]=directionA; values[2]=directionB;
            values[3]=gRoomPreset; values[4]=gDistanceA; values[5]=gDistanceB; values[6]=durationSec;
            for(i=0;i<7;++i) {
                if((i==1 && directionA<0) || (i==2 && directionB<0)) continue;
                snprintf(text[i],sizeof(text[i]),"%d",values[i]);
                args[count++]=(char *)names[i]; args[count++]=text[i];
            }
            if(gHrirSet && gHrirSet[0]) {
                args[count++]=(char *)"--hrir"; args[count++]=(char *)gHrirSet;
            }
            if(APP_ALGO_MODE_IS_MOTION(algorithmMode)) {
                motionValues[0]=gMotion.trajectory; motionValues[1]=gMotion.periodMs; motionValues[2]=gMotion.radius;
                motionValues[3]=gMotion.extent; motionValues[4]=gMotion.offset; motionValues[5]=gMotion.nearDistance;
                motionValues[6]=gMotion.farDistance; motionValues[7]=gMotion.bearing; motionValues[8]=gMotion.clockwise;
                motionValues[9]=gMotion.paused; motionValues[10]=gMotion.restart; motionValues[11]=gMotion.eccentricity;
                for(i=0;i<12;++i) { snprintf(motionText[i],sizeof(motionText[i]),"%d",motionValues[i]);
                    args[count++]=(char *)motionNames[i]; args[count++]=motionText[i]; }
            }
            return audioEngineMain(count,args);
#else
            fprintf(stderr,"main: realtime room modes require an EX04_ENGINE build\n");
            return 1;
#endif
        }
        return (runAudioPipeline(remoteProcName, durationSec, modeArg,
                algorithmMode, directionA, directionB));
    }

    if (strcmp(mode, "record") == 0) {
        return (runRecordPipeline(modeArg, durationSec));
    }

    if (strcmp(mode, "file") == 0) {
        return (runFilePipeline(remoteProcName, modeArg, modeArg2,
                algorithmMode, directionA, directionB));
    }

    printUsage(argc > 0 ? argv[0] : "app_host");
    return (1);
}

static int runSmokeTest(const char *remoteProcName, int algorithmMode)
{
    audioDspConfig cfg;
    short inPcm[APP_TEST_DATA_SIZE / sizeof(short)];
    short outPcm[APP_TEST_DATA_SIZE / sizeof(short)];
    int frameCount = APP_TEST_DATA_SIZE / APP_FRAME_BYTES;
    int sampleCount = APP_TEST_DATA_SIZE / sizeof(short);
    int round;
    int status = 0;

    memset(&cfg, 0, sizeof(cfg));
    cfg.remoteProcName = remoteProcName;
    cfg.frameBytes = APP_FRAME_BYTES;
    cfg.bufferBytes = APP_DEFAULT_BUFFER_SIZE;
#ifdef EX04_USE_RPE
    cfg.hrirSet = gHrirSet;
    cfg.sampleRate = 44100;
    cfg.channels = 2;
    cfg.bitDepth = 16;
#endif
    cfg.algorithmMode = algorithmMode;
    cfg.directionA = -1;
    cfg.directionB = -1;

    printf("--> main: remote=%s, algorithm=%s\n",
            remoteProcName, algorithmModeName(algorithmMode));

    if (audioDspInit(&cfg) < 0) {
        printf("main: audioDspInit failed\n");
        return (1);
    }

    for (round = 0; round < APP_TEST_ROUNDS && !gStopRequested; round++) {
        fillPcm(inPcm, sampleCount, round);

        printf("main: round %d, frameCount=%d\n", round, frameCount);
        dumpBytes("main: before DSP", inPcm, APP_TEST_DATA_SIZE);

        if (audioDspProcessFrames(inPcm, outPcm, frameCount) < 0) {
            printf("main: audioDspProcessFrames failed\n");
            status = 1;
            break;
        }

        dumpBytes("main: after DSP ", outPcm, APP_TEST_DATA_SIZE);

        if (verifyAlgorithmOutput(algorithmMode, inPcm, outPcm,
                frameCount) < 0) {
            printf("main: DSP algorithm verify failed\n");
            status = 1;
            break;
        }
    }

    if (audioDspClose() < 0) {
        printf("main: audioDspClose failed\n");
        status = 1;
    }

    printf("<-- main: status=%d\n", status);
    return (status);
}

static int runAudioPipeline(const char *remoteProcName, int durationSec,
        const char *outFileName, int algorithmMode, int directionA, int directionB)
{
    audioConfig cfg;
    audioConfig pbCfg;
    audioDspConfig dspCfg;
    audioPipelineContext ctx;
    int durationMs;
    int status = 0;

    memset(&ctx, 0, sizeof(ctx));
    cfg = audioGetConfig();
    ctx.saveOutput = (outFileName != NULL);

    printf("--> main: audio pipeline, remote=%s, seconds=%d, algorithm=%s\n",
            remoteProcName, durationSec, algorithmModeName(algorithmMode));
    printf("main: requested audio cfg capture=%s playback=%s rate=%u ch=%d period=%d\n",
            cfg.devCapture, cfg.devPlayback, cfg.sampleRate, cfg.channels,
            cfg.periodFrames);

    if (audioCapInit(&cfg) < 0) {
        printf("main: audioCapInit failed\n");
        return (1);
    }

    printf("main: actual capture cfg rate=%u ch=%d bit=%d period=%d payload=%d\n",
            cfg.sampleRate, cfg.channels, cfg.bitDepth, cfg.periodFrames,
            cfg.bufferBytes);

    pbCfg = cfg;
    if (audioPbInit(&pbCfg) < 0) {
        printf("main: audioPbInit failed\n");
        audioPbClose();
        status = 1;
        goto leave;
    }
    ctx.pbReady = 1;

    printf("main: actual playback cfg rate=%u ch=%d bit=%d period=%d payload=%d\n",
            pbCfg.sampleRate, pbCfg.channels, pbCfg.bitDepth,
            pbCfg.periodFrames, pbCfg.bufferBytes);

    if ((pbCfg.sampleRate != cfg.sampleRate) ||
            (pbCfg.channels != cfg.channels) ||
            (pbCfg.bitDepth != cfg.bitDepth)) {
        printf("main: capture/playback format mismatch: capture rate=%u ch=%d bit=%d, playback rate=%u ch=%d bit=%d\n",
                cfg.sampleRate, cfg.channels, cfg.bitDepth,
                pbCfg.sampleRate, pbCfg.channels, pbCfg.bitDepth);
        status = 1;
        goto leave;
    }

    ctx.frameBytes = cfg.channels * (cfg.bitDepth / 8);
    ctx.outBytes = cfg.bufferBytes;
    ctx.pbCfg = pbCfg;

    if (ctx.saveOutput) {
        if (audioWavOpenWrite(&ctx.wav, outFileName, (int)cfg.sampleRate,
                    cfg.channels, cfg.bitDepth) < 0) {
            printf("main: failed to create audio output WAV file: %s\n",
                    outFileName);
            status = 1;
            goto leave;
        }
        printf("main: audio output=%s\n", outFileName);
    }

    memset(&dspCfg, 0, sizeof(dspCfg));
    dspCfg.remoteProcName = remoteProcName;
    dspCfg.frameBytes = ctx.frameBytes;
    dspCfg.bufferBytes = cfg.bufferBytes;
    dspCfg.sampleRate = (int)cfg.sampleRate;
    dspCfg.channels = cfg.channels;
    dspCfg.bitDepth = cfg.bitDepth;
    dspCfg.algorithmMode = algorithmMode;
#ifdef EX04_USE_RPE
    dspCfg.hrirSet = gHrirSet;
#endif
    dspCfg.directionA = directionA;
    dspCfg.directionB = directionB;
#ifdef EX04_USE_RPE
    dspCfg.hrirSet = gHrirSet;
    dspCfg.roomPreset = gRoomPreset; dspCfg.distanceA = gDistanceA; dspCfg.distanceB = gDistanceB;
    dspCfg.motion=gMotion;
#endif
    dspCfg.ringSlots = APP_AUDIO_ASYNC_BLOCKS;

    if (audioDspInit(&dspCfg) < 0) {
        printf("main: audioDspInit failed\n");
        status = 1;
        goto leave;
    }

    if (audioAsyncStart(&ctx, cfg.bufferBytes) < 0) {
        printf("main: audio async worker start failed\n");
        status = 1;
        goto leave;
    }

    if (audioCapSetCallback(audioPipelineCallback, &ctx) < 0) {
        printf("main: audioCapSetCallback failed\n");
        status = 1;
        goto leave;
    }

    durationMs = (durationSec > 0 ? durationSec * 1000 : 0);
    printf("main: starting threaded ALSA -> DSP -> ALSA pipeline\n");

    if (!gStopRequested && audioCapStart(durationMs) < 0) {
        printf("main: audioCapStart failed\n");
        status = 1;
    }

leave:
    audioAsyncStop(&ctx);
    if (ctx.status < 0) {
        status = 1;
    }
    audioCapClose();
    if (ctx.pbReady) {
        audioPbDrain();
        audioPbClose();
    }
    audioWavClose(&ctx.wav);

    if (audioDspClose() < 0) {
        printf("main: audioDspClose failed\n");
        status = 1;
    }

    printf("<-- main: audio status=%d, blocks=%d, dropped=%d\n",
            status, ctx.blocks, ctx.droppedBlocks);
    return (status);
}

static int runRecordPipeline(const char *fileName, int durationSec)
{
    audioConfig cfg;
    recordPipelineContext ctx;
    int durationMs;
    int status = 0;

    memset(&ctx, 0, sizeof(ctx));
    cfg = audioGetConfig();

    printf("--> main: record pipeline, file=%s, seconds=%d\n",
            fileName, durationSec);
    printf("main: requested record cfg capture=%s rate=%u ch=%d period=%d\n",
            cfg.devCapture, cfg.sampleRate, cfg.channels, cfg.periodFrames);

    if (audioCapInit(&cfg) < 0) {
        printf("main: audioCapInit failed\n");
        return (1);
    }

    printf("main: actual record cfg rate=%u ch=%d bit=%d period=%d payload=%d\n",
            cfg.sampleRate, cfg.channels, cfg.bitDepth, cfg.periodFrames,
            cfg.bufferBytes);
    ctx.frameBytes = cfg.channels * (cfg.bitDepth / 8);

    if (audioWavOpenWrite(&ctx.wav, fileName, (int)cfg.sampleRate,
                cfg.channels, cfg.bitDepth) < 0) {
        printf("main: failed to create WAV file: %s\n", fileName);
        status = 1;
        goto leave;
    }

    if (audioCapSetCallback(recordCallback, &ctx) < 0) {
        printf("main: audioCapSetCallback failed\n");
        status = 1;
        goto leave;
    }

    durationMs = (durationSec > 0 ? durationSec * 1000 : 0);
    if (!gStopRequested && audioCapStart(durationMs) < 0) {
        printf("main: audioCapStart failed\n");
        status = 1;
    }

    if (ctx.status < 0) {
        status = 1;
    }

leave:
    audioCapClose();
    audioWavClose(&ctx.wav);
    printf("<-- main: record status=%d, blocks=%d\n", status, ctx.blocks);
    return (status);
}

static int runFilePipeline(const char *remoteProcName, const char *fileName,
        const char *outFileName, int algorithmMode, int directionA, int directionB)
{
    audioWavFile wav;
    audioWavFile outWav;
    audioConfig cfg;
    audioDspConfig dspCfg;
    short *inPcm = NULL;
    short *outPcm = NULL;
    int frameBytes;
    int bufferBytes;
    int framesRead;
    int processed;
    int written;
    int inputFrames;
    int processedFrames = 0;
    int blocks = 0;
    int status = 0;
    int saveOutput = (outFileName != NULL);
    int playOutput = !saveOutput;

    memset(&wav, 0, sizeof(wav));
    memset(&outWav, 0, sizeof(outWav));
    if (outFileName) {
        struct stat inputStat, outputStat;
        if (strcmp(fileName, outFileName) == 0 ||
                (stat(fileName, &inputStat) == 0 && stat(outFileName, &outputStat) == 0 &&
                 inputStat.st_ino != 0 && inputStat.st_dev == outputStat.st_dev &&
                 inputStat.st_ino == outputStat.st_ino)) {
            printf("main: input and output must be different files\n");
            return 1;
        }
    }


    if (audioWavOpenRead(&wav, fileName) < 0) {
        printf("main: failed to open WAV file: %s\n", fileName);
        return (1);
    }

    cfg = audioGetConfig();
    if ((wav.sampleRate != (int)cfg.sampleRate) ||
            (wav.channels != cfg.channels) ||
            (wav.bitDepth != cfg.bitDepth)) {
        printf("main: WAV format mismatch: got rate=%d ch=%d bit=%d, "
               "expected rate=%u ch=%d bit=%d\n",
               wav.sampleRate, wav.channels, wav.bitDepth,
               cfg.sampleRate, cfg.channels, cfg.bitDepth);
        audioWavClose(&wav);
        return (1);
    }

    if (wav.blockAlign != wav.channels * (wav.bitDepth / 8)) {
        printf("main: WAV blockAlign mismatch: got=%d expected=%d\n",
                wav.blockAlign, wav.channels * (wav.bitDepth / 8));
        audioWavClose(&wav);
        return (1);
    }
    inputFrames = wav.dataSize / wav.blockAlign;

    cfg.sampleRate = (unsigned int)wav.sampleRate;
    cfg.channels = wav.channels;
    cfg.bitDepth = wav.bitDepth;
    cfg.bufferBytes = cfg.periodFrames * wav.blockAlign;

    frameBytes = wav.blockAlign;
    bufferBytes = cfg.periodFrames * frameBytes;

    inPcm = (short *)malloc((size_t)bufferBytes);
    outPcm = (short *)malloc((size_t)bufferBytes);
    if ((inPcm == NULL) || (outPcm == NULL)) {
        printf("main: failed to allocate file pipeline buffers\n");
        status = 1;
        goto leave_wav;
    }

    printf("--> main: file pipeline, remote=%s, file=%s, algorithm=%s\n",
            remoteProcName, fileName, algorithmModeName(algorithmMode));
    printf("main: wav cfg rate=%d ch=%d bit=%d period=%d payload=%d\n",
            wav.sampleRate, wav.channels, wav.bitDepth,
            cfg.periodFrames, bufferBytes);

    if (saveOutput) {
        if (audioWavOpenWrite(&outWav, outFileName, wav.sampleRate,
                    wav.channels, wav.bitDepth) < 0) {
            printf("main: failed to create output WAV file: %s\n",
                    outFileName);
            status = 1;
            goto leave_wav;
        }
        printf("main: file output=%s\n", outFileName);
        printf("main: offline render selected; use aplay on the output file\n");
    }

    memset(&dspCfg, 0, sizeof(dspCfg));
    dspCfg.remoteProcName = remoteProcName;
    dspCfg.frameBytes = frameBytes;
    dspCfg.bufferBytes = bufferBytes;
    dspCfg.sampleRate = wav.sampleRate;
    dspCfg.channels = wav.channels;
    dspCfg.bitDepth = wav.bitDepth;
    dspCfg.algorithmMode = algorithmMode;
#ifdef EX04_USE_RPE
    dspCfg.hrirSet = gHrirSet;
#endif
    dspCfg.directionA = directionA;
    dspCfg.directionB = directionB;
#ifdef EX04_USE_RPE
    dspCfg.hrirSet = gHrirSet;
    dspCfg.roomPreset = gRoomPreset; dspCfg.distanceA = gDistanceA; dspCfg.distanceB = gDistanceB;
    dspCfg.motion=gMotion;
#endif

    if (audioDspInit(&dspCfg) < 0) {
        printf("main: audioDspInit failed\n");
        status = 1;
        goto leave_wav;
    }

    if (playOutput && (audioPbInit(&cfg) < 0)) {
        printf("main: audioPbInit failed\n");
        audioPbClose();
        status = 1;
        goto leave_dsp;
    }

    while (!gStopRequested && processedFrames < inputFrames) {
        int remaining = inputFrames - processedFrames;
        int requested = remaining < cfg.periodFrames ? remaining : cfg.periodFrames;
        framesRead = audioWavReadFrames(&wav, inPcm, requested);
        if (framesRead != requested) {
            printf("main: truncated WAV: expected=%d read=%d\n", requested, framesRead);
            status = 1;
            break;
        }
        processed = audioDspProcessFrames(inPcm, outPcm, framesRead);
        if (processed != framesRead) {
            printf("main: audioDspProcessFrames file block failed\n");
            status = 1;
            break;
        }

        if (playOutput) {
            written = audioPbWrite(outPcm, framesRead);
            if (written != framesRead) {
                printf("main: audioPbWrite mismatch: asked=%d written=%d\n",
                        framesRead, written);
                status = 1;
                break;
            }
        }

        if (saveOutput) {
            written = audioWavWriteFrames(&outWav, outPcm, framesRead);
            if (written != framesRead) {
                printf("main: audioWavWriteFrames mismatch: asked=%d written=%d\n",
                        framesRead, written);
                status = 1;
                break;
            }
        }

        blocks++;
        processedFrames += framesRead;
        if (blocks <= 3) {
            dumpBytes("main: file block", inPcm, framesRead * frameBytes);
        }
    }

    /* Finite RPE renders append the complete FIR tail; legacy length is
     * retained for comparison. Do not flush after cancellation or failure. */
    if (status == 0 && !gStopRequested && processedFrames == inputFrames) {
        int tail = audioDspTailFrames();
        int tailWritten = 0;
        int quietFrames = 0, roomTail = APP_ALGO_MODE_IS_ROOM(algorithmMode) && gRoomPreset != 0;
#ifdef EX04_USE_RPE
        if(APP_ALGO_MODE_IS_MOTION(algorithmMode) && rpeDspFreezeMotion()<0) status=1;
#endif
        memset(inPcm, 0, (size_t)bufferBytes);
        while (!status && tailWritten < tail) {
            int count = tail - tailWritten;
            if (count > cfg.periodFrames) count = cfg.periodFrames;
            if (audioDspProcessFrames(inPcm, outPcm, count) != count ||
                    (playOutput && audioPbWrite(outPcm, count) != count) ||
                    (saveOutput && audioWavWriteFrames(&outWav, outPcm, count) != count)) {
                status = 1;
                break;
            }
            tailWritten += count;
            if (roomTail) {
                int n;
                for (n=0; n<count; ++n) {
                    if (outPcm[2*n] >= -1 && outPcm[2*n] <= 1 &&
                            outPcm[2*n+1] >= -1 && outPcm[2*n+1] <= 1) quietFrames++;
                    else quietFrames=0;
                }
                if (tailWritten >= 511 && quietFrames >= 8820) break;
            }
        }
        if (roomTail && quietFrames < 8820 && !status) {
            fprintf(stderr,"ROOM_TAIL_FAILED: decay did not reach -90 dBFS for 200 ms\n"); status=1;
        }
        printf("main: finite tail=%d/%d outputFrames=%d\n",
                tailWritten, tail, processedFrames + tailWritten);
    }

    if (playOutput) {
        audioPbDrain();
        audioPbClose();
    }

    if ((status == 0) && !gStopRequested && (processedFrames != inputFrames)) {
        printf("main: file frame count mismatch: input=%d processed=%d\n",
                inputFrames, processedFrames);
        status = 1;
    }

leave_dsp:
    if (audioDspClose() < 0) {
        printf("main: audioDspClose failed\n");
        status = 1;
    }

leave_wav:
    audioWavClose(&outWav);
    audioWavClose(&wav);
    free(inPcm);
    free(outPcm);
    printf("<-- main: file status=%d, blocks=%d, frames=%d/%d\n",
            status, blocks, processedFrames, inputFrames);
    return (status);
}

static int audioPipelineCallback(short *pcmData, int frameCount, void *userData)
{
    audioPipelineContext *ctx = (audioPipelineContext *)userData;
    int payloadBytes;

    if (gStopRequested) {
        return (-1);
    }

    if ((ctx == NULL) || (pcmData == NULL) || (frameCount <= 0)) {
        return (-1);
    }

    payloadBytes = frameCount * ctx->frameBytes;
    if ((payloadBytes <= 0) || (payloadBytes > ctx->outBytes)) {
        printf("main: audio payload too large: %d bytes\n", payloadBytes);
        ctx->status = -1;
        return (-1);
    }

    captureMapApply(&gCaptureMap, pcmData, frameCount);
    return (audioAsyncSubmit(ctx, pcmData, frameCount, payloadBytes));
}

static int audioAsyncStart(audioPipelineContext *ctx, int blockBytes)
{
    int i;

    if ((ctx == NULL) || (blockBytes <= 0)) {
        return (-1);
    }

    if (pthread_mutex_init(&ctx->lock, NULL) != 0) {
        return (-1);
    }
    if (pthread_cond_init(&ctx->freeCond, NULL) != 0) {
        pthread_mutex_destroy(&ctx->lock);
        return (-1);
    }
    if (pthread_cond_init(&ctx->readyCond, NULL) != 0) {
        pthread_cond_destroy(&ctx->freeCond);
        pthread_mutex_destroy(&ctx->lock);
        return (-1);
    }

    ctx->asyncReady = 1;
    ctx->freeHead = 0;
    ctx->freeTail = 0;
    ctx->freeCount = 0;
    ctx->readyHead = 0;
    ctx->readyTail = 0;
    ctx->readyCount = 0;
    ctx->stopping = 0;
    ctx->droppedBlocks = 0;

    for (i = 0; i < APP_AUDIO_ASYNC_BLOCKS; i++) {
        ctx->blocksPool[i].inPcm = (short *)malloc((size_t)blockBytes);
        ctx->blocksPool[i].outPcm = (short *)malloc((size_t)blockBytes);
        if ((ctx->blocksPool[i].inPcm == NULL) ||
                (ctx->blocksPool[i].outPcm == NULL)) {
            audioAsyncStop(ctx);
            return (-1);
        }
        audioAsyncQueuePush(ctx->freeQueue, &ctx->freeTail,
                &ctx->freeCount, i);
    }

    if (pthread_create(&ctx->worker, NULL, audioAsyncWorker, ctx) != 0) {
        audioAsyncStop(ctx);
        return (-1);
    }

    ctx->workerStarted = 1;
    return (0);
}

static void audioAsyncStop(audioPipelineContext *ctx)
{
    int i;

    if ((ctx == NULL) || !ctx->asyncReady) {
        return;
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->stopping = 1;
    pthread_cond_broadcast(&ctx->readyCond);
    pthread_cond_broadcast(&ctx->freeCond);
    pthread_mutex_unlock(&ctx->lock);

    if (ctx->workerStarted) {
        pthread_join(ctx->worker, NULL);
        ctx->workerStarted = 0;
    }

    for (i = 0; i < APP_AUDIO_ASYNC_BLOCKS; i++) {
        free(ctx->blocksPool[i].inPcm);
        free(ctx->blocksPool[i].outPcm);
        ctx->blocksPool[i].inPcm = NULL;
        ctx->blocksPool[i].outPcm = NULL;
    }

    pthread_cond_destroy(&ctx->readyCond);
    pthread_cond_destroy(&ctx->freeCond);
    pthread_mutex_destroy(&ctx->lock);
    ctx->asyncReady = 0;
}

static int audioAsyncSubmit(audioPipelineContext *ctx, short *pcmData,
        int frameCount, int payloadBytes)
{
    int index;

    if ((ctx == NULL) || !ctx->asyncReady || (pcmData == NULL) ||
            (frameCount <= 0) || (payloadBytes <= 0)) {
        return (-1);
    }

    pthread_mutex_lock(&ctx->lock);
    if (ctx->stopping || (ctx->status < 0)) {
        pthread_mutex_unlock(&ctx->lock);
        return (-1);
    }

    if (ctx->freeCount == 0) {
        ctx->droppedBlocks++;
        pthread_mutex_unlock(&ctx->lock);
        return (0);
    }

    index = audioAsyncQueuePop(ctx->freeQueue, &ctx->freeHead,
            &ctx->freeCount);
    pthread_mutex_unlock(&ctx->lock);

    if (index < 0) {
        return (-1);
    }

    memcpy(ctx->blocksPool[index].inPcm, pcmData, (size_t)payloadBytes);
    ctx->blocksPool[index].frameCount = frameCount;
    ctx->blocksPool[index].payloadBytes = payloadBytes;

    pthread_mutex_lock(&ctx->lock);
    if (ctx->stopping || (ctx->status < 0)) {
        audioAsyncQueuePush(ctx->freeQueue, &ctx->freeTail,
                &ctx->freeCount, index);
        pthread_mutex_unlock(&ctx->lock);
        return (-1);
    }
    else {
        audioAsyncQueuePush(ctx->readyQueue, &ctx->readyTail,
                &ctx->readyCount, index);
        pthread_cond_signal(&ctx->readyCond);
    }
    pthread_mutex_unlock(&ctx->lock);

    return (0);
}

static void *audioAsyncWorker(void *arg)
{
    audioPipelineContext *ctx = (audioPipelineContext *)arg;
    audioAsyncBlock *block;
    int index;
    int processed;
    int written;
    int blockNo;

    for (;;) {
        pthread_mutex_lock(&ctx->lock);
        while ((ctx->readyCount == 0) && !ctx->stopping) {
            pthread_cond_wait(&ctx->readyCond, &ctx->lock);
        }

        if ((ctx->readyCount == 0) && ctx->stopping) {
            pthread_mutex_unlock(&ctx->lock);
            break;
        }

        index = audioAsyncQueuePop(ctx->readyQueue, &ctx->readyHead,
                &ctx->readyCount);
        pthread_mutex_unlock(&ctx->lock);

        if (index < 0) {
            continue;
        }

        block = &ctx->blocksPool[index];
        processed = audioDspProcessFrames(block->inPcm, block->outPcm,
                block->frameCount);
        if (processed != block->frameCount) {
            printf("main: audioDspProcessFrames audio failed\n");
            audioAsyncAbort(ctx, index);
            break;
        }

        written = audioPbWrite(block->outPcm, block->frameCount);
        if (written != block->frameCount) {
            printf("main: audioPbWrite mismatch: asked=%d written=%d\n",
                    block->frameCount, written);
            audioAsyncAbort(ctx, index);
            break;
        }

        if (ctx->saveOutput) {
            written = audioWavWriteFrames(&ctx->wav, block->outPcm,
                    block->frameCount);
            if (written != block->frameCount) {
                printf("main: audioWavWriteFrames mismatch: asked=%d written=%d\n",
                        block->frameCount, written);
                audioAsyncAbort(ctx, index);
                break;
            }
        }

        pthread_mutex_lock(&ctx->lock);
        ctx->blocks++;
        blockNo = ctx->blocks;
        pthread_mutex_unlock(&ctx->lock);

        if (blockNo <= 3) {
            dumpBytes("main: audio block", block->inPcm,
                    block->payloadBytes);
        }

        pthread_mutex_lock(&ctx->lock);
        audioAsyncQueuePush(ctx->freeQueue, &ctx->freeTail,
                &ctx->freeCount, index);
        pthread_cond_signal(&ctx->freeCond);
        pthread_mutex_unlock(&ctx->lock);
    }

    return (NULL);
}

static void audioAsyncAbort(audioPipelineContext *ctx, int activeIndex)
{
    pthread_mutex_lock(&ctx->lock);
    ctx->status = -1;
    ctx->stopping = 1;
    audioAsyncReturnReadyBlocks(ctx);
    if (activeIndex >= 0) {
        audioAsyncQueuePush(ctx->freeQueue, &ctx->freeTail,
                &ctx->freeCount, activeIndex);
    }
    pthread_cond_broadcast(&ctx->freeCond);
    pthread_cond_broadcast(&ctx->readyCond);
    pthread_mutex_unlock(&ctx->lock);
    audioCapStop();
}

static void audioAsyncReturnReadyBlocks(audioPipelineContext *ctx)
{
    int index;

    while (ctx->readyCount > 0) {
        index = audioAsyncQueuePop(ctx->readyQueue, &ctx->readyHead,
                &ctx->readyCount);
        if (index < 0) {
            break;
        }
        audioAsyncQueuePush(ctx->freeQueue, &ctx->freeTail,
                &ctx->freeCount, index);
    }
}

static void audioAsyncQueuePush(int *queue, int *tail, int *count, int value)
{
    if (*count >= APP_AUDIO_ASYNC_BLOCKS) {
        return;
    }

    queue[*tail] = value;
    *tail = (*tail + 1) % APP_AUDIO_ASYNC_BLOCKS;
    (*count)++;
}

static int audioAsyncQueuePop(int *queue, int *head, int *count)
{
    int value;

    if (*count <= 0) {
        return (-1);
    }

    value = queue[*head];

    *head = (*head + 1) % APP_AUDIO_ASYNC_BLOCKS;
    (*count)--;
    return (value);
}

static int recordCallback(short *pcmData, int frameCount, void *userData)
{
    recordPipelineContext *ctx = (recordPipelineContext *)userData;
    int written;

    if (gStopRequested) {
        return (-1);
    }

    if ((ctx == NULL) || (pcmData == NULL) || (frameCount <= 0)) {
        return (-1);
    }

    captureMapApply(&gCaptureMap, pcmData, frameCount);
    written = audioWavWriteFrames(&ctx->wav, pcmData, frameCount);
    if (written != frameCount) {
        printf("main: audioWavWriteFrames mismatch: asked=%d written=%d\n",
                frameCount, written);
        ctx->status = -1;
        return (-1);
    }

    ctx->blocks++;
    if (ctx->blocks <= 3) {
        dumpBytes("main: record block", pcmData, frameCount * ctx->frameBytes);
    }

    return (0);
}

static void handleSignal(int signum)
{
    (void)signum;
    gStopRequested = 1;
}

static void printUsage(const char *prog)
{
    printf("Usage:\n");
#ifdef EX04_ENGINE
    printf("  %s engine [--socket /tmp/ex04-engine.sock] [--seconds N] [--mode N] [--a CODE] [--b CODE] [--check]\n",prog);
#ifdef EX04_ENGINE_CLI
    printf("  %s engine-ctl /path/engine.sock COMMAND [ARGS...]\n",prog);
    printf("  %s engine-tap /path/wave.sock SECONDS [INITIAL_PAUSE_SECONDS]\n",prog);
#endif
#endif
    printf("  %s hrir-sets\n", prog);
    printf("  %s directions [--hrir NAME]\n", prog);
    printf("  %s [DSP] file --input in.wav [--output out.wav] --algo spatial --elevation E --azimuth A\n", prog);
    printf("  %s [DSP] audio [--seconds N] [--output out.wav] --algo spatial --elevation E --azimuth A\n", prog);
    printf("  %s [DSP] file --input sources.wav --algo dual --a-elevation E --a-azimuth A --b-elevation E --b-azimuth A\n", prog);
    printf("  %s record --output out.wav [--seconds N]\n", prog);
    printf("  --algo accepts existing algorithms; --check validates without hardware.\n");
    printf("  Capture: EX04_CAPTURE_SWAP=0|1 overrides the platform default (DM8168=1).\n");
    printf("  RPE: --algo room|room-dual, existing single/dual direction options,\n");
    printf("  RPE motion: --algo motion --trajectory circle|line|radial|tilted40|front-circle --period-ms 4000..60000\n");
    printf("    --radius-tenths N --eccentricity-tenths 0..35 --extent-tenths N --offset-tenths N --near-tenths N --far-tenths N\n");
    printf("    --bearing 0..359 --clockwise 0|1 --motion-paused 0|1 --restart N; --room dry|small|hall\n");
    printf("       --room dry|small|hall, --distance 1.0..8.0 (single),\n");
    printf("       --a-distance 1.0..8.0 --b-distance 1.0..8.0 (dual).\n");
    printf("  New spatial/dual angles must match an entry in directions; no interpolation.\n");
    printf("  %s [DSP] smoke [passthrough|swap]\n", prog);
    printf("  %s [DSP] audio [seconds] [output.wav] [passthrough|swap]\n", prog);
    printf("  %s [DSP] record output.wav [seconds]\n", prog);
    printf("  %s [DSP] file input.wav [output.wav] [passthrough|swap]\n", prog);
    printf("  %s smoke [passthrough|swap]\n", prog);
    printf("  %s audio [seconds] [output.wav] [passthrough|swap]\n", prog);
    printf("  %s record output.wav [seconds]\n", prog);
    printf("  %s file input.wav [output.wav] [passthrough|swap]\n", prog);
}

static int parseAlgorithmMode(const char *text, int *algorithmMode)
{
    int mode;

    if ((text == NULL) || (algorithmMode == NULL)) {
        return (-1);
    }

    if ((strcmp(text, "passthrough") == 0) ||
            (strcmp(text, "pass") == 0) ||
            (strcmp(text, "bypass") == 0) ||
            (strcmp(text, "0") == 0)) {
        mode = APP_ALGO_MODE_PASSTHROUGH;
    }
    else if ((strcmp(text, "swap") == 0) ||
            (strcmp(text, "swap_stereo") == 0) ||
            (strcmp(text, "stereo_swap") == 0) ||
            (strcmp(text, "1") == 0)) {
        mode = APP_ALGO_MODE_SWAP_STEREO;
    }
    else if (strcmp(text, "motion") == 0) { mode = APP_ALGO_MODE_MOTION; }
    else if (strcmp(text, "room") == 0) mode = APP_ALGO_MODE_ROOM;
    else if (strcmp(text, "room-dual") == 0) mode = APP_ALGO_MODE_ROOM_DUAL;
    else {
        return (-1);
    }

    *algorithmMode = mode;
    return (0);
}

static const char *algorithmModeName(int algorithmMode)
{
    switch (algorithmMode) {
        case APP_ALGO_MODE_PASSTHROUGH:
            return "passthrough";
        case APP_ALGO_MODE_SWAP_STEREO:
            return "swap";
        case APP_ALGO_MODE_SPATIAL:
            return "spatial";
        case APP_ALGO_MODE_DUAL:
            return "dual";
        case APP_ALGO_MODE_MOTION: return "motion";
        case APP_ALGO_MODE_ROOM: return "room";
        case APP_ALGO_MODE_ROOM_DUAL: return "room-dual";
        default:
            return "unknown";
    }
}

static int parseDurationSec(const char *text, int *durationSec)
{
    int value = 0;
    int i;

    if ((text == NULL) || (text[0] == '\0') || (durationSec == NULL)) {
        return (-1);
    }

    for (i = 0; text[i] != '\0'; i++) {
        if ((text[i] < '0') || (text[i] > '9')) {
            return (-1);
        }
        if (value > (2147 - (text[i] - '0')) / 10) return (-1);
        value = (value * 10) + (text[i] - '0');
    }

    *durationSec = value;
    return (0);
}

static int isAppMode(const char *text)
{
    if (text == NULL) {
        return (0);
    }

    return ((strcmp(text, "smoke") == 0) ||
            (strcmp(text, "audio") == 0) ||
            (strcmp(text, "record") == 0) ||
            (strcmp(text, "directions") == 0) ||
            (strcmp(text, "hrir-sets") == 0) ||
            (strcmp(text, "file") == 0));
}

static int parseAngle(const char *text, int minimum, int maximum, int *angle)
{
    char *end;
    long value;
    const char *digit = text;
    if (*digit == '-') digit++;
    if (*digit == '\0' || strspn(digit, "0123456789") != strlen(digit)) return (-1);
    errno = 0;
    value = strtol(text, &end, 10);
    if (errno || (*end != '\0') || (value < minimum) || (value > maximum)) return (-1);
    *angle = (int)value;
    return (0);
}

static int parseNamedOptions(int argc, char **argv, int argi, const char *mode,
        const char **input, const char **output, int *seconds, int *algorithm,
        int *directionA, int *directionB)
{
    const char *names[] = {"--input", "--output", "--seconds", "--algo",
        "--elevation", "--azimuth", "--a-elevation", "--a-azimuth",
        "--b-elevation", "--b-azimuth", "--room", "--distance", "--a-distance", "--b-distance",
        "--hrir"};
    unsigned int seen = 0;
    int angles[6] = {0};
    while (argi < argc) {
        int option;
        const char *value;
        for (option = 0; option < 15; option++) {
            if (strcmp(argv[argi], names[option]) == 0) break;
        }
        if(option==15 && argi+1<argc) {
            int motionOption=motion_option(&gMotion,argv[argi],argv[argi+1]);
            if(motionOption<0) return -1;
            if(motionOption>0) {
                unsigned int bit=1u<<(motionOption+14);
                if(seen&bit) return -1;
                seen|=bit; argi+=2; continue;
            }
        }
        if ((option == 15) || (seen & (1u << option)) || (++argi >= argc)) {
            printf("main: unknown, duplicate, or incomplete option\n");
            return (-1);
        }
        seen |= 1u << option;
        value = argv[argi++];
        if (*value == '\0') return (-1);
        if (option == 0) *input = value;
        else if (option == 1) *output = value;
        else if (option == 2) {
            if (parseDurationSec(value, seconds) < 0) return (-1);
        }
        else if (option == 3) {
            if (strcmp(value, "spatial") == 0) *algorithm = APP_ALGO_MODE_SPATIAL;
            else if (strcmp(value, "dual") == 0) *algorithm = APP_ALGO_MODE_DUAL;
            else if (parseAlgorithmMode(value, algorithm) < 0) return (-1);
        }
        else if (option == 10) {
            if (!strcmp(value,"dry")) gRoomPreset=0;
            else if (!strcmp(value,"small")) gRoomPreset=1;
            else if (!strcmp(value,"hall")) gRoomPreset=2;
            else return -1;
        }
        else if (option == 14) {
            gHrirSet = value;
        }
        else if (option >= 11) {
            int tenths;
            /* Canonical decimal distance, one optional fractional digit. */
            if (value[0] < '1' || value[0] > '8' ||
                    (value[1] && (value[1] != '.' || value[2] < '0' ||
                     value[2] > '9' || value[3]))) return -1;
            tenths=(value[0]-'0')*10+(value[1] ? value[2]-'0' : 0);
            if (tenths > 80) return -1;
            if (option == 13) gDistanceB=tenths; else gDistanceA=tenths;
        }
        else if (parseAngle(value, (option % 2 == 0) ? -90 : 0,
                (option % 2 == 0) ? 90 : 359, &angles[option - 4]) < 0) return (-1);
    }
    if (strcmp(mode, "file") == 0) {
        if ((*input == NULL) || (seen & 4u)) return (-1);
    }
    else if (strcmp(mode, "audio") == 0) {
        if (seen & 1u) return (-1);
    }
    else if (strcmp(mode, "record") == 0) {
        return ((*output != NULL) && !(seen & ~6u)) ? 0 : -1;
    }
    else if (strcmp(mode, "smoke") == 0) {
        if (seen & ~((1u << 3) | (1u << 14))) return (-1);
    }
    if(!APP_ALGO_MODE_IS_MOTION(*algorithm) && (seen & 0x07ff8000u)) return -1;
    motion_canonicalize(&gMotion);
    if(APP_ALGO_MODE_IS_MOTION(*algorithm) && !motion_valid(&gMotion)) return -1;
    if(APP_ALGO_MODE_IS_MOTION(*algorithm) && (seen & 0x3800u)) return -1;
    if (!APP_ALGO_MODE_IS_ROOM(*algorithm) && (seen & 0x3c00u)) return -1;
    if (*algorithm == APP_ALGO_MODE_ROOM && (seen & 0x3000u)) return -1;
    if (*algorithm == APP_ALGO_MODE_ROOM_DUAL && (seen & 0x800u)) return -1;
    if (*algorithm == APP_ALGO_MODE_SPATIAL || *algorithm == APP_ALGO_MODE_ROOM) {
        if ((seen & 0x3f0u) != 0x30u) return (-1);
        *directionA = HRIR_DIRECTION_CODE(angles[0], angles[1]);
    }
    else if (*algorithm == APP_ALGO_MODE_DUAL || *algorithm == APP_ALGO_MODE_ROOM_DUAL) {
        if ((seen & 0x3f0u) != 0x3c0u) return (-1);
        *directionA = HRIR_DIRECTION_CODE(angles[2], angles[3]);
        *directionB = HRIR_DIRECTION_CODE(angles[4], angles[5]);
    }
    else if (seen & 0x3f0u) return (-1);
#ifdef EX04_USE_RPE
    if (gHrirSet) {
        char dir[1024], setName[HRIR_MAX_SET_NAME];
        if (hrirCatalogResolve(getenv("EX04_HRIR_ROOT"), gHrirSet, dir, sizeof(dir),
                    setName, sizeof(setName)) < 0) {
            printf("main: requested HRIR set is unavailable: %s\n", gHrirSet);
            return (-1);
        }
    }
    if (((*algorithm == APP_ALGO_MODE_SPATIAL) || (*algorithm == APP_ALGO_MODE_DUAL) || (*algorithm == APP_ALGO_MODE_ROOM || *algorithm == APP_ALGO_MODE_ROOM_DUAL)) &&
            ((!directionAvailable(*directionA)) ||
             (((*algorithm == APP_ALGO_MODE_DUAL) || (*algorithm == APP_ALGO_MODE_ROOM_DUAL)) && (!directionAvailable(*directionB))))) {
        printf("main: requested HRIR direction is unavailable; use ./run.sh directions\n");
        return (-1);
    }
#else
    if (gHrirSet && strcmp(gHrirSet, "mit_kemar") != 0) {
        printf("main: alternate HRIR sets require the RPE backend\n");
        return (-1);
    }
    if (((*algorithm == APP_ALGO_MODE_SPATIAL) || (*algorithm == APP_ALGO_MODE_DUAL) || (*algorithm == APP_ALGO_MODE_ROOM || *algorithm == APP_ALGO_MODE_ROOM_DUAL)) &&
            ((hrir_direction_index(*directionA) < 0) ||
             (((*algorithm == APP_ALGO_MODE_DUAL) || (*algorithm == APP_ALGO_MODE_ROOM_DUAL)) && (hrir_direction_index(*directionB) < 0)))) {
        printf("main: requested HRIR direction is unavailable; use ./run.sh directions\n");
        return (-1);
    }
#endif
    return (0);
}

static void fillPcm(short *pcm, int sampleCount, int round)
{
    int i;

    for (i = 0; i < sampleCount; i++) {
        pcm[i] = (short)(round + i);
    }
}

static int verifyPassthrough(short *inPcm, short *outPcm, int byteCount)
{
    if (memcmp(inPcm, outPcm, (size_t)byteCount) != 0) {
        dumpBytes("main: expected", inPcm, byteCount);
        dumpBytes("main: actual  ", outPcm, byteCount);
        return (-1);
    }

    printf("main: DSP passthrough verified\n");
    return (0);
}

static int verifyAlgorithmOutput(int algorithmMode, short *inPcm,
        short *outPcm, int frameCount)
{
    int i;
    short expectedL;
    short expectedR;

    if (algorithmMode == APP_ALGO_MODE_PASSTHROUGH) {
        return (verifyPassthrough(inPcm, outPcm,
                frameCount * APP_FRAME_BYTES));
    }

    for (i = 0; i < frameCount; i++) {
        if (algorithmMode == APP_ALGO_MODE_SWAP_STEREO) {
            expectedL = inPcm[(2 * i) + 1];
            expectedR = inPcm[2 * i];
        }
        else {
            return (-1);
        }

        if ((outPcm[2 * i] != expectedL) ||
                (outPcm[(2 * i) + 1] != expectedR)) {
            dumpBytes("main: input   ", inPcm, frameCount * APP_FRAME_BYTES);
            dumpBytes("main: actual  ", outPcm, frameCount * APP_FRAME_BYTES);
            return (-1);
        }
    }

    printf("main: DSP %s verified\n", algorithmModeName(algorithmMode));
    return (0);
}

static void dumpBytes(const char *label, short *pcm, int byteCount)
{
    unsigned char *bytes = (unsigned char *)pcm;
    int count = (byteCount < 8 ? byteCount : 8);
    int i;

    printf("%s:", label);
    for (i = 0; i < count; i++) {
        printf(" %02x", (unsigned int)bytes[i]);
    }
    printf("\n");
}
