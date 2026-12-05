/* Platform capture mapping, applied by callers before storing/processing PCM.
 * This adapter does not change the migrated ALSA module or offline WAV data. */
#ifndef EX04_CAPTURE_MAP_H
#define EX04_CAPTURE_MAP_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int swap;
    const char *source;
} CaptureMap;

static int captureMapInit(CaptureMap *map)
{
    const char *value = getenv("EX04_CAPTURE_SWAP");
#ifdef PLATFORM_DM8168
    map->swap = 1;
#else
    map->swap = 0;
#endif
    map->source = "platform";
    if (value != NULL) {
        if (strcmp(value, "0") && strcmp(value, "1")) {
            fprintf(stderr, "EX04_CAPTURE_SWAP must be 0 or 1\n");
            return -1;
        }
        map->swap = value[0] == '1';
        map->source = "environment";
    }
    return 0;
}

static void captureMapLog(const CaptureMap *map)
{
    printf("CAPTURE_MAPPING swap=%d source=%s\n", map->swap, map->source);
}

static void captureMapApply(const CaptureMap *map, short *pcm, int frames)
{
    int i;
    if (!map->swap || pcm == NULL || frames <= 0) return;
    for (i = 0; i < frames; ++i) {
        short left = pcm[2 * i];
        pcm[2 * i] = pcm[2 * i + 1];
        pcm[2 * i + 1] = left;
    }
}

#endif
