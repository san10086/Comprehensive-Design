#ifndef EX04_ENGINE_IO_H
#define EX04_ENGINE_IO_H
#include <stddef.h>
#include <stdint.h>
typedef struct { unsigned char address[128]; unsigned int length; } EnginePeer;
typedef struct EngineIo EngineIo;
/* All I/O is nonblocking. read/write: frames, 0 would block, -2 recovered xrun,
 * -1 fatal. Exactly 44100 Hz, stereo S16_LE, 1024 frame periods are required. */
EngineIo *engineIoOpen(const char *socketPath, const char *capture, const char *playback);
int engineIoRead(EngineIo *, short *, int);
int engineIoWrite(EngineIo *, const short *, int);
int engineIoReceive(EngineIo *, char *, size_t, EnginePeer *);
int engineIoReply(EngineIo *, const EnginePeer *, const char *);
int engineIoWave(EngineIo *, const char *path, const char *json);
int engineIoDrain(EngineIo *); /* 1 done, 0 retry, -1 failed */
void engineIoClose(EngineIo *);
void engineIoUnlink(EngineIo *); /* watchdog: remove only this session's socket */
uint64_t engineIoNowUs(void); /* monotonic */
void engineIoSleep(void);
#endif
