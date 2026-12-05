#ifndef EX04_RPE_SPATIAL_PROTOCOL_H
#define EX04_RPE_SPATIAL_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#include "AppCommon.h"
#include "MotionConfig.h"
#define RPE_SPATIAL_MAGIC 0x45583034u
#define RPE_SPATIAL_VERSION 5u
#define RPE_SPATIAL_TAPS 512u
#define RPE_SPATIAL_BLOCK_BYTES 4096u
#define RPE_SPATIAL_ACK 0x4558
/* Reuse the stock SDK registration, reject stock COPY via version handshake. */
#define RPE_SPATIAL_COMPONENT "SPHDEC1_COPY_TI"
typedef struct {
    uint32_t magic, version, bytes, sampleRate, channels, bitDepth;
    uint32_t taps, mode, directionA, directionB, pairs, checksum;
    uint32_t roomPreset, distanceA, distanceB; /* preset 0..2; tenths 10..80 */
    MotionConfig motion;
    int16_t hrir[2][2][RPE_SPATIAL_TAPS]; /* source, ear, natural WAV order */
} RpeSpatialConfig;
typedef char RpeSpatialConfig_wire_size_must_be_4204[(sizeof(RpeSpatialConfig) == 4204) ? 1 : -1];
typedef struct {
    uint32_t magic, version, bytes, directions, checksum;
    int16_t hrir[MOTION_BANK_DIRECTIONS][2][512];
} RpeMotionBank;
#define RPE_MOTION_MAGIC 0x4d4f5435u
typedef char RpeMotionBank_wire_size[(sizeof(RpeMotionBank)==245780) ? 1 : -1];
static inline uint32_t rpe_motion_checksum(const RpeMotionBank *b)
{
    const unsigned char *p=(const unsigned char *)b;
    uint32_t hash=2166136261u; size_t i;
    for(i=0;i<sizeof(*b);++i) {
        if(i>=offsetof(RpeMotionBank,checksum) && i<offsetof(RpeMotionBank,checksum)+4) continue;
        hash=(hash^p[i])*16777619u;
    }
    return hash;
}
enum { RPE_ROOM_DRY = 0, RPE_ROOM_SMALL = 1, RPE_ROOM_HALL = 2 };
/* Full target configuration, shared by host CLI, control and DSP. */
typedef struct {
    int mode, directionA, directionB, roomPreset, distanceA, distanceB;
    MotionConfig motion;
} RpeRenderConfig;
/* Packed in the codec's existing 16-bit result.dataSize: no extra RPC.
 * bit 15 transition; bits 0..14 clipped samples in this block (max 2048). */
#define RPE_ROOM_TRANSITION 0x8000u
#define RPE_ROOM_CLIP_MASK  0x7fffu
/* FNV-1a, excluding the checksum word. ARM/DSP are both little-endian. */
static inline uint32_t rpe_spatial_checksum(const RpeSpatialConfig *cfg)
{
    const unsigned char *p = (const unsigned char *)cfg;
    uint32_t hash = 2166136261u;
    size_t i;
    for (i = 0; i < sizeof(*cfg); ++i) {
        if (i >= offsetof(RpeSpatialConfig, checksum) &&
                i < offsetof(RpeSpatialConfig, checksum) + sizeof(cfg->checksum))
            continue;
        hash = (hash ^ p[i]) * 16777619u;
    }
    return hash;
}
#endif
