/* Exercise production PCM setup/drain without RPE, with the stateful ALSA model. */
#include "../../host/engine/engineIo.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    EngineIo *io;
    short pcm[2048]={0};
    int frames, written=0, rc=0;
    uint64_t start;
    if(argc!=3 || (frames=atoi(argv[2]))<0 || frames>1024) return 2;
    io=engineIoOpen(argv[1],"default","default");
    if(!io) return 3;
    start=engineIoNowUs();
    while(written<frames && engineIoNowUs()-start<500000) {
        rc=engineIoWrite(io,pcm+written*2,frames-written);
        if(rc<0) break;
        written+=rc;engineIoSleep();
    }
    if(written!=frames) { engineIoClose(io);return 4; }
    start=engineIoNowUs();
    do {
        rc=engineIoDrain(io);
        if(!rc) engineIoSleep();
    } while(!rc && engineIoNowUs()-start<500000);
    engineIoClose(io);
    printf("PCM_PROBE frames=%d drained=%d\n",frames,rc);
    return rc==1?0:5;
}
