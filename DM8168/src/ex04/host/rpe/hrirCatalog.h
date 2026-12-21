#ifndef EX04_HRIR_CATALOG_RUNTIME_H
#define EX04_HRIR_CATALOG_RUNTIME_H
#include "../../shared/hrir_catalog.h"
#include <stddef.h>

#define HRIR_MAX_CATALOG_DIRECTIONS 4096
#define HRIR_MAX_SET_NAME 64
#define HRIR_DEFAULT_SET "mit_kemar"

typedef struct {
    HrirDirection directions[HRIR_MAX_CATALOG_DIRECTIONS];
    int count;
    int minElevation;
    int maxElevation;
} HrirCatalog;

int hrirCatalogValidName(const char *name);
int hrirCatalogResolve(const char *root, const char *setName,
        char *outDir, size_t outSize, char *resolvedSet, size_t setSize);
void hrirCatalogInitBuiltin(HrirCatalog *cat);
int hrirCatalogLoad(HrirCatalog *cat, const char *dir);
int hrirCatalogFind(const HrirCatalog *cat, int code);
int hrirCatalogListSets(const char *root, char names[][HRIR_MAX_SET_NAME], int maxSets);

#endif
