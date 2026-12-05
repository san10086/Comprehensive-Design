#include "mock_alsa/alsa/asoundlib.h"
#include "../../host/engine/engineIo.h"
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
struct snd_pcm_t { uint64_t next, tick, captureBase, captured, written, consumed;
    int stream, draining; snd_pcm_state_t state;
    snd_pcm_uframes_t buffer, availMin, startThreshold, stopThreshold;
    snd_pcm_sframes_t queued; };
struct snd_pcm_hw_params_t { int stream; };
struct snd_pcm_sw_params_t { snd_pcm_uframes_t availMin,start,stop; };
static int handles, parameters;
int snd_pcm_open(snd_pcm_t **p,const char *name,snd_pcm_stream_t stream,int flags)
{
    if(name[0]=='!') return -ENODEV;
    assert(flags==SND_PCM_NONBLOCK);
    *p=calloc(1,sizeof(**p)); assert(*p); (*p)->stream=stream;
    (*p)->buffer=4096;(*p)->startThreshold=1;(*p)->stopThreshold=4096; handles++; return 0;
}
int snd_pcm_hw_params_malloc(snd_pcm_hw_params_t **p)
{ *p=calloc(1,sizeof(**p)); assert(*p); parameters++; return 0; }
int snd_pcm_hw_params_any(snd_pcm_t *p,snd_pcm_hw_params_t *h) { h->stream=p->stream;return 0; }
int snd_pcm_hw_params_set_access(snd_pcm_t *p,snd_pcm_hw_params_t *h,snd_pcm_access_t v)
{ (void)p;(void)h; assert(v==SND_PCM_ACCESS_RW_INTERLEAVED);return 0; }
int snd_pcm_hw_params_set_format(snd_pcm_t *p,snd_pcm_hw_params_t *h,snd_pcm_format_t v)
{ (void)p;(void)h; assert(v==SND_PCM_FORMAT_S16_LE);return 0; }
int snd_pcm_hw_params_set_channels(snd_pcm_t *p,snd_pcm_hw_params_t *h,unsigned int v)
{ (void)p;(void)h; assert(v==2);return 0; }
int snd_pcm_hw_params_set_rate(snd_pcm_t *p,snd_pcm_hw_params_t *h,unsigned int v,int dir)
{ (void)p;(void)h;(void)dir; assert(v==44100);return 0; }
int snd_pcm_hw_params_set_period_size_near(snd_pcm_t *p,snd_pcm_hw_params_t *h,snd_pcm_uframes_t *v,int *dir)
{ (void)p;(void)h;(void)dir; assert(*v==1024);return 0; }
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *p,snd_pcm_hw_params_t *h,snd_pcm_uframes_t *v)
{ (void)p;(void)h; assert(*v==4096);return 0; }
int snd_pcm_hw_params(snd_pcm_t *p,snd_pcm_hw_params_t *h) {
    (void)h;const char *v=getenv(p->stream==SND_PCM_STREAM_CAPTURE?"EX04_ALSA_CAPTURE_BUFFER":"EX04_ALSA_PLAYBACK_BUFFER");
    if(v) p->buffer=strtoul(v,NULL,10);
    p->stopThreshold=p->buffer;return 0;
}
int snd_pcm_hw_params_get_rate(const snd_pcm_hw_params_t *h,unsigned int *v,int *dir)
{ (void)h;(void)dir; *v=getenv("EX04_ALSA_BAD_RATE")?48000:44100;return 0; }
int snd_pcm_hw_params_get_period_size(const snd_pcm_hw_params_t *h,snd_pcm_uframes_t *v,int *dir)
{ const char *period=getenv("EX04_ALSA_PERIOD");(void)h;(void)dir; *v=period?strtoul(period,NULL,10):1024;return 0; }
int snd_pcm_hw_params_get_buffer_size(const snd_pcm_hw_params_t *h,snd_pcm_uframes_t *v)
{
    const char *buffer=getenv(h->stream==SND_PCM_STREAM_CAPTURE?
        "EX04_ALSA_CAPTURE_BUFFER":"EX04_ALSA_PLAYBACK_BUFFER");
    *v=buffer?strtoul(buffer,NULL,10):4096;return 0;
}
void snd_pcm_hw_params_free(snd_pcm_hw_params_t *h) { free(h);parameters--;assert(parameters>=0); }
int snd_pcm_sw_params_malloc(snd_pcm_sw_params_t **s) { *s=calloc(1,sizeof(**s));assert(*s);parameters++;return 0; }
void snd_pcm_sw_params_free(snd_pcm_sw_params_t *s) { free(s);parameters--; }
int snd_pcm_sw_params_current(snd_pcm_t *p,snd_pcm_sw_params_t *s)
{ s->availMin=p->availMin;s->start=p->startThreshold;s->stop=p->stopThreshold;return 0; }
int snd_pcm_sw_params_set_avail_min(snd_pcm_t *p,snd_pcm_sw_params_t *s,snd_pcm_uframes_t n) { (void)p;s->availMin=n;return 0; }
int snd_pcm_sw_params_set_start_threshold(snd_pcm_t *p,snd_pcm_sw_params_t *s,snd_pcm_uframes_t n) { (void)p;s->start=n;return 0; }
int snd_pcm_sw_params_set_stop_threshold(snd_pcm_t *p,snd_pcm_sw_params_t *s,snd_pcm_uframes_t n) { (void)p;s->stop=n;return 0; }
int snd_pcm_sw_params_get_boundary(const snd_pcm_sw_params_t *s,snd_pcm_uframes_t *n) { (void)s;*n=1UL<<30;return 0; }
int snd_pcm_sw_params(snd_pcm_t *p,snd_pcm_sw_params_t *s) {
    if(getenv("EX04_ALSA_SW_FAIL")) return -EIO;
    p->availMin=s->availMin;p->startThreshold=s->start;p->stopThreshold=s->stop;return 0;
}
int snd_pcm_prepare(snd_pcm_t *p) { p->queued=0;p->state=SND_PCM_STATE_PREPARED;return getenv("EX04_ALSA_PREPARE_FAIL")?-EIO:0; }
int snd_pcm_start(snd_pcm_t *p) {
    p->next=p->tick=p->captureBase=engineIoNowUs();p->captured=0;p->state=SND_PCM_STATE_RUNNING;return 0;
}
static void playbackTick(snd_pcm_t *p) {
    uint64_t now=engineIoNowUs(),n;
    if(p->stream!=SND_PCM_STREAM_PLAYBACK || (p->state!=SND_PCM_STATE_RUNNING && p->state!=SND_PCM_STATE_DRAINING)) return;
    if(p->draining && getenv("EX04_ALSA_DRAIN_STALL")) return;
    n=(now-p->tick)*44100/1000000;p->tick+=n*1000000/44100;
    if(n>(uint64_t)p->queued) n=(uint64_t)p->queued;
    p->queued-=(snd_pcm_sframes_t)n;p->consumed+=n;
    if(!p->queued && p->state==SND_PCM_STATE_DRAINING) p->state=SND_PCM_STATE_SETUP;
    else if(!p->queued && p->stopThreshold==p->buffer) p->state=SND_PCM_STATE_XRUN;
}
snd_pcm_state_t snd_pcm_state(snd_pcm_t *p) { playbackTick(p);return p->state; }
snd_pcm_sframes_t snd_pcm_avail_update(snd_pcm_t *p) {
    if(p->stream==SND_PCM_STREAM_PLAYBACK) { playbackTick(p);return (snd_pcm_sframes_t)p->buffer-p->queued; }
    if(getenv("EX04_ALSA_SHORT_READS")) return (snd_pcm_sframes_t)((engineIoNowUs()-p->captureBase)*44100/1000000-p->captured);
    return engineIoNowUs()>=p->next?1024:0;
}
int snd_pcm_delay(snd_pcm_t *p,snd_pcm_sframes_t *n) {
    playbackTick(p);
    if(getenv("EX04_ALSA_DELAY_FAIL")) return -EIO;
    if(p->state==SND_PCM_STATE_XRUN) return -EPIPE;
    *n=p->queued;return 0;
}
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *p,void *buffer,snd_pcm_uframes_t n)
{
    unsigned int i; short *pcm=buffer;
    if(getenv("EX04_ALSA_SHORT_READS")) {
        snd_pcm_sframes_t available=snd_pcm_avail_update(p);
        if(available<=0) return -EAGAIN;
        if((snd_pcm_uframes_t)available<n) n=(snd_pcm_uframes_t)available;
        p->captured+=n;
    } else {
        if(engineIoNowUs()<p->next) return -EAGAIN;
        p->next=engineIoNowUs()+23220;
    }
    for(i=0;i<n;++i) { pcm[2*i]=1000;pcm[2*i+1]=-2000; }
    return (snd_pcm_sframes_t)n;
}
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *p,const void *buffer,snd_pcm_uframes_t n) {
    (void)buffer;playbackTick(p);
    if(p->state==SND_PCM_STATE_XRUN) return -EPIPE;
    if(n>317) n=317;
    p->queued+=(snd_pcm_sframes_t)n;p->written+=n;
    if(p->state==SND_PCM_STATE_PREPARED && p->queued>=(snd_pcm_sframes_t)p->startThreshold) snd_pcm_start(p);
    return (snd_pcm_sframes_t)n;
}
int snd_pcm_drain(snd_pcm_t *p) {
    p->draining=1;
    if(getenv("EX04_ALSA_DRAIN_SUSPEND")) { p->state=SND_PCM_STATE_SUSPENDED;return -EAGAIN; }
    if(getenv("EX04_ALSA_LEGACY_DRAIN")) return -EAGAIN;
    if(getenv("EX04_ALSA_ASYNC_DRAIN")) {
        p->state=SND_PCM_STATE_DRAINING;p->tick=engineIoNowUs();return -EAGAIN;
    }
    /* Default model drains immediately; legacy model uses the independent clock. */
    p->consumed+=(uint64_t)p->queued;p->queued=0;p->state=SND_PCM_STATE_SETUP;return 0;
}
int snd_pcm_drop(snd_pcm_t *p) { p->state=SND_PCM_STATE_SETUP;return 0; }
int snd_pcm_close(snd_pcm_t *p) {
    if(p->stream==SND_PCM_STREAM_PLAYBACK && getenv("EX04_ALSA_LEGACY_DRAIN"))
        printf("MOCK_PLAYBACK written=%llu consumed=%llu remaining=%ld\n",(unsigned long long)p->written,
               (unsigned long long)p->consumed,(long)p->queued);
    free(p);handles--;assert(handles>=0 && !parameters);return 0;
}
const char *snd_strerror(int n) { (void)n;return "mock ALSA error"; }
