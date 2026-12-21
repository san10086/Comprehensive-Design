#ifndef EX04_HRIR_LOADER_H
#define EX04_HRIR_LOADER_H
#include "../../shared/RpeSpatialProtocol.h"
#include "hrirCatalog.h"
int hrirLoadMotionBankCatalog(RpeMotionBank *bank, const char *root, const HrirCatalog *cat);
int hrirLoadMotionBank(RpeMotionBank *bank, const char *root);
int hrirLoadInterpolatedCatalog(const char *root, const HrirCatalog *cat,
        float azimuth, float elevation, int16_t pair[2][512]);
int hrirLoadInterpolated(const char *root, float azimuth, float elevation, int16_t pair[2][512]);
int hrirLoadConfigCatalog(RpeSpatialConfig *packet, const char *root, const HrirCatalog *cat,
        int mode, int directionA, int directionB);
int hrirLoadConfig(RpeSpatialConfig *packet, const char *root,
        int mode, int directionA, int directionB);
#endif
