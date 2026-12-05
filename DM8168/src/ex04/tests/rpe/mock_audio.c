#include "../../host/audio/audioCapture.h"
#include "../../host/audio/audioPlayback.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static FILE *capture;
static audioCapCallback callback;
static void *callbackData;
audioConfig audioGetConfig(void) {
    audioConfig c; memset(&c, 0, sizeof(c));
    c.sampleRate=44100; c.channels=2; c.bitDepth=16;
    c.periodFrames=1024; c.bufferBytes=4096; return c;
}
int audioCapInit(audioConfig *c) {
    const char *path=getenv("EX04_MOCK_CAPTURE_PCM");
    (void)c;
    if(!path) return -1;
    capture=fopen(path,"rb");
    return capture?0:-1;
}
int audioCapSetCallback(audioCapCallback cb, void *p) {
    callback=cb; callbackData=p; return capture?0:-1;
}
int audioCapStart(int ms) {
    const int chunks[]={1,17,1024,3};
    short pcm[2048]; unsigned int i=0; size_t n;
    (void)ms;
    if(!capture || !callback) return -1;
    while((n=fread(pcm,4,(size_t)chunks[i++%4],capture))>0) {
        if(callback(pcm,(int)n,callbackData)!=0) return -1;
    }
    return ferror(capture)?-1:0;
}
int audioCapStop(void) { return 0; }
void audioCapClose(void) { if(capture) fclose(capture); capture=NULL; callback=NULL; }
int audioPbInit(audioConfig *c) { (void)c; return capture?0:-1; }
int audioPbWrite(short *p, int n) { (void)p; return capture?n:-1; }
int audioPbDrain(void) { return 0; }
void audioPbClose(void) {}
