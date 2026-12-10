/* Test seam for ALSA + datagrams only. The actual engine, RPE client, codec,
 * Q15 FIR, HRIR loader and transition code are compiled without replacement. */
#define _POSIX_C_SOURCE 200809L
#include "../../host/engine/engineIo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
struct EngineIo {
    FILE *script;
    uint64_t start, nextRead, nextRequest;
    int reads, writes, partial, capXrun, pbXrun;
    char session[64], command[256];
};
static int env(const char *name) { const char *s=getenv(name); return s?atoi(s):0; }
uint64_t engineIoNowUs(void)
{
#ifdef _WIN32
    LARGE_INTEGER n,f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f);
    return (uint64_t)(n.QuadPart/(f.QuadPart/1000000.0));
#else
    struct timespec n; assert(!clock_gettime(CLOCK_MONOTONIC,&n));
    return (uint64_t)n.tv_sec*1000000+(uint64_t)n.tv_nsec/1000;
#endif
}
void engineIoSleep(void)
{
#ifdef _WIN32
    Sleep(2);
#else
    struct timespec n={0,2000000}; nanosleep(&n,NULL);
#endif
}
static void nextRequest(EngineIo *io)
{
    unsigned int ms;
    if(fscanf(io->script,"%u %255[^\n]\n",&ms,io->command)==2) io->nextRequest=(uint64_t)ms*1000;
    else io->nextRequest=UINT64_MAX;
}
EngineIo *engineIoOpen(const char *path,const char *capture,const char *playback)
{
    EngineIo *io=calloc(1,sizeof(*io)); const char *script=getenv("EX04_ENGINE_SCRIPT");
    (void)path; (void)capture; (void)playback;
    assert(io && script); io->script=fopen(script,"r"); assert(io->script);
    io->start=engineIoNowUs(); io->nextRead=io->start+23220;
    nextRequest(io); return io;
}
int engineIoRead(EngineIo *io,short *pcm,int frames)
{
    int i; uint64_t now=engineIoNowUs();
    if(env("EX04_ENGINE_CAPTURE_FAIL")) return -1;
    if(env("EX04_ENGINE_CAPTURE_STALL")) return 0;
    if(now<io->nextRead) return 0;
    /* Pace functional mode-change tests independently of host FIR speed and
     * desktop timer granularity. Overload tests still request fast input. */
    io->nextRead=now+(uint64_t)(env("EX04_ENGINE_FAST_INPUT")?1000:
            env("EX04_ENGINE_INPUT_INTERVAL_US")?env("EX04_ENGINE_INPUT_INTERVAL_US"):23220);
    if(env("EX04_ENGINE_XRUN") && !io->capXrun++) return -2;
    frames=io->reads%3==0?17:frames;
    for(i=0;i<frames;++i) { pcm[2*i]=(short)(100+io->reads); pcm[2*i+1]=(short)(-200-io->reads); }
    if(env("EX04_ENGINE_LEVEL_IMPULSES"))
        for(i=0;i<frames;++i){pcm[2*i]=i%16?1000:0;pcm[2*i+1]=i%16?2000:0;}
    io->reads++; return frames;
}
int engineIoWrite(EngineIo *io,const short *pcm,int frames)
{
    if(env("EX04_ENGINE_PLAYBACK_FAIL")) return -1;
    if(env("EX04_ENGINE_PLAYBACK_STALL")) return 0;
    if(env("EX04_ENGINE_XRUN") && !io->pbXrun++) return -2;
    /* Every write is deliberately partial; output order and values are visible. */
    { int maximum=env("EX04_ENGINE_SLOW_PLAYBACK")?7:257; frames=frames>maximum?maximum:frames; }
    if(io->writes++<6 || io->writes%100==0)
        printf("MOCK_AUDIO %d %d %d\n",frames,pcm[0],pcm[1]);
    return frames;
}
int engineIoReceive(EngineIo *io,char *buffer,size_t size,EnginePeer *peer)
{
    int n;
    if(engineIoNowUs()-io->start<io->nextRequest) return 0;
    if(!strcmp(io->command,"hello")) n=snprintf(buffer,size,"v1 - 1 hello");
    else if(!strncmp(io->command,"RAW ",4)) n=snprintf(buffer,size,"%s",io->command+4);
    else n=snprintf(buffer,size,"v1 %s %s",io->session,io->command);
    memset(peer,0,sizeof(*peer)); nextRequest(io);
    return n;
}
int engineIoReply(EngineIo *io,const EnginePeer *peer,const char *json)
{
    const char *s=strstr(json,"\"session\":\""); (void)peer;
    assert(s); s+=11;
    assert(sscanf(s,"%63[^\"]",io->session)==1);
    printf("MOCK_REPLY %s\n",json); return 0;
}
int engineIoWave(EngineIo *io,const char *path,const char *json)
{
    (void)io; (void)path;
    if(env("EX04_ENGINE_SLOW_WAVE")) return -1;
    printf("MOCK_WAVE %s\n",json); return 0;
}
int engineIoDrain(EngineIo *io) { (void)io; return env("EX04_ENGINE_DRAIN_STALL")?0:1; }
void engineIoUnlink(EngineIo *io) { (void)io; puts("MOCK_SOCKET_UNLINKED"); }
void engineIoClose(EngineIo *io) { fclose(io->script); free(io); puts("MOCK_IO_CLOSED"); }
