/* PC test driver boundary only; production includes the SDK's ALSA header.
 * This does not validate the target ALSA ABI. */
#ifndef EX04_MOCK_ALSA_H
#define EX04_MOCK_ALSA_H
#include <stddef.h>
typedef struct snd_pcm_t snd_pcm_t;
typedef struct snd_pcm_hw_params_t snd_pcm_hw_params_t;
typedef struct snd_pcm_sw_params_t snd_pcm_sw_params_t;
typedef unsigned long snd_pcm_uframes_t;
typedef long snd_pcm_sframes_t;
typedef int snd_pcm_stream_t;
typedef int snd_pcm_format_t;
typedef int snd_pcm_access_t;
typedef enum { SND_PCM_STATE_OPEN=0, SND_PCM_STATE_SETUP=1, SND_PCM_STATE_PREPARED=2,
    SND_PCM_STATE_RUNNING=3, SND_PCM_STATE_XRUN=4, SND_PCM_STATE_DRAINING=5,
    SND_PCM_STATE_PAUSED=6, SND_PCM_STATE_SUSPENDED=7, SND_PCM_STATE_DISCONNECTED=8 } snd_pcm_state_t;
#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_STREAM_CAPTURE 1
#define SND_PCM_NONBLOCK 1
#define SND_PCM_ACCESS_RW_INTERLEAVED 3
#define SND_PCM_FORMAT_S16_LE 2
int snd_pcm_open(snd_pcm_t **,const char *,snd_pcm_stream_t,int);
int snd_pcm_hw_params_malloc(snd_pcm_hw_params_t **);
int snd_pcm_hw_params_any(snd_pcm_t *,snd_pcm_hw_params_t *);
int snd_pcm_hw_params_set_access(snd_pcm_t *,snd_pcm_hw_params_t *,snd_pcm_access_t);
int snd_pcm_hw_params_set_format(snd_pcm_t *,snd_pcm_hw_params_t *,snd_pcm_format_t);
int snd_pcm_hw_params_set_channels(snd_pcm_t *,snd_pcm_hw_params_t *,unsigned int);
int snd_pcm_hw_params_set_rate(snd_pcm_t *,snd_pcm_hw_params_t *,unsigned int,int);
int snd_pcm_hw_params_set_period_size_near(snd_pcm_t *,snd_pcm_hw_params_t *,snd_pcm_uframes_t *,int *);
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *,snd_pcm_hw_params_t *,snd_pcm_uframes_t *);
int snd_pcm_hw_params(snd_pcm_t *,snd_pcm_hw_params_t *);
int snd_pcm_hw_params_get_rate(const snd_pcm_hw_params_t *,unsigned int *,int *);
int snd_pcm_hw_params_get_period_size(const snd_pcm_hw_params_t *,snd_pcm_uframes_t *,int *);
int snd_pcm_hw_params_get_buffer_size(const snd_pcm_hw_params_t *,snd_pcm_uframes_t *);
void snd_pcm_hw_params_free(snd_pcm_hw_params_t *);
int snd_pcm_sw_params_malloc(snd_pcm_sw_params_t **);
void snd_pcm_sw_params_free(snd_pcm_sw_params_t *);
int snd_pcm_sw_params_current(snd_pcm_t *,snd_pcm_sw_params_t *);
int snd_pcm_sw_params_set_avail_min(snd_pcm_t *,snd_pcm_sw_params_t *,snd_pcm_uframes_t);
int snd_pcm_sw_params_set_start_threshold(snd_pcm_t *,snd_pcm_sw_params_t *,snd_pcm_uframes_t);
int snd_pcm_sw_params_set_stop_threshold(snd_pcm_t *,snd_pcm_sw_params_t *,snd_pcm_uframes_t);
int snd_pcm_sw_params_get_boundary(const snd_pcm_sw_params_t *,snd_pcm_uframes_t *);
int snd_pcm_sw_params(snd_pcm_t *,snd_pcm_sw_params_t *);
snd_pcm_state_t snd_pcm_state(snd_pcm_t *);
snd_pcm_sframes_t snd_pcm_avail_update(snd_pcm_t *);
int snd_pcm_delay(snd_pcm_t *,snd_pcm_sframes_t *);
int snd_pcm_prepare(snd_pcm_t *);
int snd_pcm_start(snd_pcm_t *);
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *,void *,snd_pcm_uframes_t);
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *,const void *,snd_pcm_uframes_t);
int snd_pcm_drain(snd_pcm_t *);
int snd_pcm_drop(snd_pcm_t *);
int snd_pcm_close(snd_pcm_t *);
const char *snd_strerror(int);
#endif
