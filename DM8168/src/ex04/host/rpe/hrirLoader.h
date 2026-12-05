#ifndef EX04_HRIR_LOADER_H
#define EX04_HRIR_LOADER_H
#include "../../shared/RpeSpatialProtocol.h"
int hrirLoadMotionBank(RpeMotionBank *bank, const char *root);
int hrirLoadInterpolated(const char *root, float azimuth, float elevation, int16_t pair[2][512]);
int hrirLoadConfig(RpeSpatialConfig *packet, const char *root,
        int mode, int directionA, int directionB);
#endif
