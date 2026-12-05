/* EX04_C99_STDIO_V1: request snprintf with the vendor's GNU90 build rules. */
#ifndef _ISOC99_SOURCE
#define _ISOC99_SOURCE 1
#endif
#define _POSIX_C_SOURCE 200809L
#include "engineCli.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <poll.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int bindSocket(const char *path)
{
    struct sockaddr_un address;
    int fd;
    if(path[0]!='/' || strlen(path)>=sizeof(address.sun_path)) return -1;
    fd=socket(AF_UNIX,SOCK_DGRAM,0);
    if(fd<0) return -1;
    memset(&address,0,sizeof(address)); address.sun_family=AF_UNIX;
    strcpy(address.sun_path,path);
    if(bind(fd,(struct sockaddr *)&address,sizeof(address))<0) { close(fd); return -1; }
    if(chmod(path,0600)<0) { close(fd); unlink(path); return -1; }
    return fd;
}
static int request(int fd, const char *path, const char *text, char *response, size_t size)
{
    struct sockaddr_un address;
    struct pollfd poller;
    ssize_t n;
    if(strlen(path)>=sizeof(address.sun_path)) return -1;
    memset(&address,0,sizeof(address)); address.sun_family=AF_UNIX; strcpy(address.sun_path,path);
    /* Connect restricts accepted replies to the selected engine socket. */
    if(connect(fd,(struct sockaddr *)&address,sizeof(address))<0) return -1;
    if(send(fd,text,strlen(text),MSG_DONTWAIT)!=(ssize_t)strlen(text)) return -1;
    poller.fd=fd; poller.events=POLLIN;
    if(poll(&poller,1,35000)<=0) return -1;
    n=recv(fd,response,size-1,MSG_TRUNC);
    if(n<=0 || (size_t)n>=size) return -1;
    response[n]=0; return 0;
}
int engineControlMain(int argc,char **argv)
{
    char local[108], response[4096]={0}, session[64], command[384], text[512];
    const char *p; int fd, i, n, result=1;
    size_t used=0;
    if(argc<2 || argv[0][0]!='/') {
        fprintf(stderr,"engine-ctl /path/engine.sock hello|status|stop|set MODE A B|set-room MODE A B ROOM DA DB|set-motion ROOM TYPE PERIOD_MS RADIUS EXTENT OFFSET NEAR FAR BEARING CW PAUSED RESTART ECCENTRICITY|watch /path/wave.sock|unwatch\n");
        return 2;
    }
    snprintf(local,sizeof(local),"/tmp/ex04-ctl-%ld.sock",(long)getpid());
    fd=bindSocket(local);
    if(fd<0) { perror("control bind"); return 1; }
    if(request(fd,argv[0],"v1 - 1 hello",response,sizeof(response))<0) goto leave;
    if(!strcmp(argv[1],"hello") && argc==2) { puts(response); result=0; goto leave; }
    p=strstr(response,"\"session\":\"");
    if(!p || sscanf(p+11,"%63[^\"]",session)!=1) goto leave;
    for(i=1;i<argc;++i) {
        n=snprintf(command+used,sizeof(command)-used,"%s%s",i>1?" ":"",argv[i]);
        if(n<0 || (size_t)n>=sizeof(command)-used) goto leave;
        used+=(size_t)n;
    }
    n=snprintf(text,sizeof(text),"v1 %s 2 %s",session,command);
    if(n<0 || (size_t)n>=sizeof(text) || request(fd,argv[0],text,response,sizeof(response))<0) goto leave;
    puts(response);
    result=strstr(response,"\"ok\":true")?0:1;
leave:
    if(result) fprintf(stderr,"engine control failed; inspect response and engine log (errno=%d)\n",errno);
    close(fd); unlink(local); return result;
}
int engineTapMain(int argc,char **argv)
{
    int fd, seconds, pause=0;
    long value;
    char *end, buffer[4096];
    time_t finish;
    if(argc<2 || argc>3) goto usage;
    errno=0; value=strtol(argv[1],&end,10);
    if(errno || !*argv[1] || *end || value<1 || value>3600) goto usage;
    seconds=(int)value;
    if(argc==3) {
        errno=0; value=strtol(argv[2],&end,10);
        if(errno || !*argv[2] || *end || value<0 || value>seconds) goto usage;
        pause=(int)value;
    }
    fd=bindSocket(argv[0]);
    if(fd<0) { perror("wave bind"); return 1; }
    setvbuf(stdout,NULL,_IOLBF,0);
    finish=time(NULL)+seconds;
    if(pause) sleep((unsigned int)pause);
    while(time(NULL)<finish) {
        struct pollfd poller; ssize_t n;
        poller.fd=fd; poller.events=POLLIN;
        if(poll(&poller,1,200)<=0) continue;
        n=recv(fd,buffer,sizeof(buffer)-1,MSG_TRUNC);
        if(n<=0 || (size_t)n>=sizeof(buffer)) continue;
        buffer[n]=0; puts(buffer);
    }
    close(fd); unlink(argv[0]); return 0;
usage:
    fprintf(stderr,"engine-tap /path/wave.sock SECONDS [INITIAL_PAUSE_SECONDS]\n"); return 2;
}
