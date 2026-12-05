#define _POSIX_C_SOURCE 200809L
/* EX04_CLOCK_INCLUDE_FIRST_V1: load complete clock definitions before legacy
 * ALSA/stat headers can request only struct timespec from the SDK time headers. */
#include <time.h>
#include "engineIo.h"
#include <alsa/asoundlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct EngineIo {
    snd_pcm_t *capture, *playback;
    int socket, bound, captureStarted;
    int drainStarted;
    snd_pcm_uframes_t playbackBuffer;
    uint64_t drainLogAt;
    char path[108];
};
/* EX04_PCM_FLOW_V1: period-paced reads, playback prefill and bounded drain. */
static int pcmSoftware(snd_pcm_t *pcm, snd_pcm_stream_t stream,
        snd_pcm_uframes_t buffer, int draining)
{
    snd_pcm_sw_params_t *sw=NULL;
    snd_pcm_uframes_t boundary;
    int rc=snd_pcm_sw_params_malloc(&sw);
    if(rc<0) return rc;
    if((rc=snd_pcm_sw_params_current(pcm,sw))<0) goto done;
    if(draining) {
        /* Only after the last write: prevent an ordinary underrun while
         * polling the old dmix plugin, whose nonblocking drain never starts. */
        if((rc=snd_pcm_sw_params_get_boundary(sw,&boundary))<0 ||
           (rc=snd_pcm_sw_params_set_stop_threshold(pcm,sw,boundary))<0) goto done;
    } else {
        if((rc=snd_pcm_sw_params_set_avail_min(pcm,sw,1024))<0 ||
           (rc=snd_pcm_sw_params_set_start_threshold(pcm,sw,
               stream==SND_PCM_STREAM_PLAYBACK?2048:1024))<0 ||
           (rc=snd_pcm_sw_params_set_stop_threshold(pcm,sw,buffer))<0) goto done;
    }
    rc=snd_pcm_sw_params(pcm,sw);
done:
    snd_pcm_sw_params_free(sw); return rc;
}
static int pcmOpen(snd_pcm_t **handle, const char *device, snd_pcm_stream_t stream,
        snd_pcm_uframes_t *actualBuffer)
{
    snd_pcm_hw_params_t *hw=NULL;
    snd_pcm_uframes_t period=1024, buffer=4096;
    unsigned int rate=0;
    int dir=0, rc=snd_pcm_open(handle,device,stream,SND_PCM_NONBLOCK);
    if(rc<0) goto failed;
    if((rc=snd_pcm_hw_params_malloc(&hw))<0) goto failed;
    if((rc=snd_pcm_hw_params_any(*handle,hw))<0 ||
       (rc=snd_pcm_hw_params_set_access(*handle,hw,SND_PCM_ACCESS_RW_INTERLEAVED))<0 ||
       (rc=snd_pcm_hw_params_set_format(*handle,hw,SND_PCM_FORMAT_S16_LE))<0 ||
       (rc=snd_pcm_hw_params_set_channels(*handle,hw,2))<0 ||
       (rc=snd_pcm_hw_params_set_rate(*handle,hw,44100,0))<0 ||
       (rc=snd_pcm_hw_params_set_period_size_near(*handle,hw,&period,&dir))<0 ||
       (rc=snd_pcm_hw_params_set_buffer_size_near(*handle,hw,&buffer))<0 ||
       (rc=snd_pcm_hw_params(*handle,hw))<0 ||
       (rc=snd_pcm_hw_params_get_rate(hw,&rate,&dir))<0 ||
       (rc=snd_pcm_hw_params_get_period_size(hw,&period,&dir))<0 ||
       (rc=snd_pcm_hw_params_get_buffer_size(hw,&buffer))<0) goto failed;
    /* EX04_ALSA_BUFFER_16K_V1: default PCM negotiates 16384 on this DM8168. */
    if(rate!=44100 || period!=1024 || buffer<2048 || buffer>16384) {
        fprintf(stderr,"ENGINE_FORMAT_REJECT device=%s stream=%s rate=%u period=%lu buffer=%lu allowed_buffer=2048..16384\n",
            device,stream==SND_PCM_STREAM_CAPTURE?"capture":"playback",
            rate,(unsigned long)period,(unsigned long)buffer);
        snd_pcm_hw_params_free(hw); errno=EINVAL; return -1;
    }
    snd_pcm_hw_params_free(hw); hw=NULL;
    rc=pcmSoftware(*handle,stream,buffer,0);
    if(rc<0) goto failed;
    rc=snd_pcm_prepare(*handle);
    if(rc<0) goto failed;
    if(actualBuffer) *actualBuffer=buffer;
    printf("ENGINE_PCM device=%s stream=%s rate=%u period=%lu buffer=%lu\n",device,
            stream==SND_PCM_STREAM_CAPTURE?"capture":"playback",rate,
            (unsigned long)period,(unsigned long)buffer);
    printf("ENGINE_PCM_SW stream=%s avail_min=1024 start_threshold=%d stop_threshold=%lu\n",
            stream==SND_PCM_STREAM_CAPTURE?"capture":"playback",
            stream==SND_PCM_STREAM_PLAYBACK?2048:1024,(unsigned long)buffer);
    return 0;
failed:
    if(hw) snd_pcm_hw_params_free(hw);
    fprintf(stderr,"ENGINE_PCM_FAILED device=%s error=%s\n",device,snd_strerror(rc));
    return -1;
}
EngineIo *engineIoOpen(const char *path, const char *capture, const char *playback)
{
    struct sockaddr_un address;
    EngineIo *io=calloc(1,sizeof(*io));
    if(!io) return NULL;
    io->socket=-1;
    if(path[0]!='/' || strlen(path)>=sizeof(address.sun_path)) goto failed;
    strcpy(io->path,path);
    io->socket=socket(AF_UNIX,SOCK_DGRAM,0);
    if(io->socket<0 || fcntl(io->socket,F_SETFL,O_NONBLOCK)<0) goto failed;
    memset(&address,0,sizeof(address)); address.sun_family=AF_UNIX; strcpy(address.sun_path,path);
    /* Refuse existing paths; never remove another process's socket on startup. */
    if(bind(io->socket,(struct sockaddr *)&address,sizeof(address))<0) goto failed;
    io->bound=1;
    if(chmod(path,0600)<0 || pcmOpen(&io->capture,capture,SND_PCM_STREAM_CAPTURE,NULL)<0 ||
            pcmOpen(&io->playback,playback,SND_PCM_STREAM_PLAYBACK,&io->playbackBuffer)<0) goto failed;
    return io;
failed:
    fprintf(stderr,"ENGINE_IO_OPEN_FAILED socket=%s errno=%d\n",path,errno);
    engineIoClose(io); return NULL;
}
static int pcmResult(snd_pcm_t *handle, snd_pcm_sframes_t n, int capture)
{
    int rc;
    if(n==-EAGAIN || n==-EINTR) return 0;
    if(n==-EPIPE) {
        rc=snd_pcm_prepare(handle);
        if(rc>=0 && capture) rc=snd_pcm_start(handle);
        return rc<0?-1:-2;
    }
    /* Suspended/unplugged devices fail the session; no unbounded resume loop. */
    return n<0?-1:(int)n;
}
int engineIoRead(EngineIo *io, short *p, int n)
{
    snd_pcm_sframes_t available;
    if(!io->captureStarted) {
        if(snd_pcm_start(io->capture)<0) return -1;
        io->captureStarted=1;
    }
    /* avail_min controls readiness, not the size of a nonblocking read. */
    available=snd_pcm_avail_update(io->capture);
    if(available<0) return pcmResult(io->capture,available,1);
    if(available<n) return 0;
    return pcmResult(io->capture,snd_pcm_readi(io->capture,p,(snd_pcm_uframes_t)n),1);
}
int engineIoWrite(EngineIo *io, const short *p, int n)
{ return pcmResult(io->playback,snd_pcm_writei(io->playback,p,(snd_pcm_uframes_t)n),0); }
int engineIoReceive(EngineIo *io, char *buffer, size_t size, EnginePeer *peer)
{
    struct sockaddr_un address;
    socklen_t length=sizeof(address);
    ssize_t n=recvfrom(io->socket,buffer,size,MSG_TRUNC,(struct sockaddr *)&address,&length);
    if(n<0) return errno==EAGAIN || errno==EINTR?0:-1;
    if(!n || (size_t)n>=size || length<=sizeof(address.sun_family) || length>sizeof(peer->address) ||
            address.sun_family!=AF_UNIX || address.sun_path[0]!='/') return -1;
    memcpy(peer->address,&address,length); peer->length=length;
    buffer[n]=0;
    if(memchr(buffer,0,(size_t)n)) return -1;
    return (int)n;
}
int engineIoReply(EngineIo *io, const EnginePeer *peer, const char *text)
{
    struct sockaddr_un address;
    size_t bytes=strlen(text);
    if(peer->length>sizeof(address)) return -1;
    memset(&address,0,sizeof(address)); memcpy(&address,peer->address,peer->length);
    return sendto(io->socket,text,bytes,MSG_DONTWAIT,(struct sockaddr *)&address,
            (socklen_t)peer->length)==(ssize_t)bytes?0:-1;
}
int engineIoWave(EngineIo *io, const char *path, const char *text)
{
    struct sockaddr_un address;
    size_t bytes=strlen(text);
    if(strlen(path)>=sizeof(address.sun_path)) return -1;
    memset(&address,0,sizeof(address)); address.sun_family=AF_UNIX; strcpy(address.sun_path,path);
    return sendto(io->socket,text,bytes,MSG_DONTWAIT,(struct sockaddr *)&address,
            sizeof(address))==(ssize_t)bytes?0:-1;
}
int engineIoDrain(EngineIo *io)
{
    snd_pcm_state_t state;
    snd_pcm_sframes_t delay=0, available;
    int rc;
    const char *stage="software";
    uint64_t now=engineIoNowUs();
    if(!io->drainStarted) {
        rc=pcmSoftware(io->playback,SND_PCM_STREAM_PLAYBACK,io->playbackBuffer,1);
        if(rc<0) goto failed;
        stage="drain"; rc=snd_pcm_drain(io->playback);
        if(!rc) { puts("ENGINE_DRAIN_DONE method=alsa"); return 1; }
        if(rc==-EINTR) return 0;
        if(rc!=-EAGAIN) goto failed;
        io->drainStarted=1;
    }
    state=snd_pcm_state(io->playback);
    if(state==SND_PCM_STATE_SETUP) { puts("ENGINE_DRAIN_DONE method=state"); return 1; }
    if(state!=SND_PCM_STATE_RUNNING && state!=SND_PCM_STATE_DRAINING && state!=SND_PCM_STATE_PREPARED) {
        stage="state"; rc=-EIO; goto failed;
    }
    stage="delay"; rc=snd_pcm_delay(io->playback,&delay);
    if(rc<0) {
        if(snd_pcm_state(io->playback)==SND_PCM_STATE_SETUP) {
            puts("ENGINE_DRAIN_DONE method=state"); return 1;
        }
        goto failed;
    }
    stage="avail"; available=snd_pcm_avail_update(io->playback);
    if(available<0) { rc=(int)available; goto failed; }
    if(delay<=0 && available>=(snd_pcm_sframes_t)io->playbackBuffer) {
        /* No pending frames: release the running legacy plugin without
         * discarding queued audio. Never substitute drop while delay > 0. */
        stage="empty-stop"; rc=snd_pcm_drop(io->playback);
        if(rc<0) goto failed;
        puts("ENGINE_DRAIN_DONE method=empty delay=0"); return 1;
    }
    if(state==SND_PCM_STATE_PREPARED && delay>0) {
        stage="start-tail"; rc=snd_pcm_start(io->playback);
        if(rc<0) goto failed;
    }
    if(!io->drainLogAt || now-io->drainLogAt>=250000) {
        fprintf(stderr,"ENGINE_DRAIN_WAIT state=%d delay=%ld avail=%ld buffer=%lu\n",
            (int)state,(long)delay,(long)available,(unsigned long)io->playbackBuffer);
        io->drainLogAt=now;
    }
    return 0;
failed:
    fprintf(stderr,"ENGINE_PCM_DRAIN_FAILED stage=%s rc=%d error=%s state=%d\n",
        stage,rc,snd_strerror(rc),(int)snd_pcm_state(io->playback));
    return -1;
}
void engineIoUnlink(EngineIo *io)
{ if(io && io->bound) { unlink(io->path); io->bound=0; } }
void engineIoClose(EngineIo *io)
{
    if(!io) return;
    if(io->capture) { snd_pcm_drop(io->capture); snd_pcm_close(io->capture); }
    if(io->playback) { snd_pcm_drop(io->playback); snd_pcm_close(io->playback); }
    if(io->socket>=0) close(io->socket);
    engineIoUnlink(io); free(io);
}
uint64_t engineIoNowUs(void)
{
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now)<0) { perror("CLOCK_MONOTONIC"); _exit(1); }
    return (uint64_t)now.tv_sec*1000000+(uint64_t)now.tv_nsec/1000;
}
void engineIoSleep(void)
{ struct timespec delay={0,2000000}; nanosleep(&delay,NULL); }
