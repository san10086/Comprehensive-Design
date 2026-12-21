#include "hrirCatalog.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int isDirectory(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int isRegularFile(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int hasHrirContent(const char *dir)
{
    char path[1024];
    int n;
    n = snprintf(path, sizeof(path), "%s/catalog.txt", dir);
    if (n > 0 && (size_t)n < sizeof(path) && isRegularFile(path)) return 1;
    n = snprintf(path, sizeof(path), "%s/elev0", dir);
    if (n > 0 && (size_t)n < sizeof(path) && isDirectory(path)) return 1;
    return 0;
}

static const char *pathBaseName(const char *path)
{
    const char *slash;
    const char *backslash;
    const char *base = path;
    if (!path) return "";
    slash = strrchr(path, '/');
    backslash = strrchr(path, '\\');
    if (slash && (!backslash || slash > backslash)) base = slash + 1;
    else if (backslash) base = backslash + 1;
    return base;
}

int hrirCatalogValidName(const char *name)
{
    size_t i, len;
    if (!name || !name[0]) return 0;
    len = strlen(name);
    if (len >= HRIR_MAX_SET_NAME) return 0;
    for (i = 0; i < len; ++i) {
        char c = name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return 0;
    }
    return 1;
}

static void copyStr(char *dst, size_t size, const char *src)
{
    size_t len;
    if (!dst || !size) return;
    if (!src) { dst[0] = '\0'; return; }
    len = strlen(src);
    if (len >= size) len = size - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

int hrirCatalogResolve(const char *root, const char *setName,
        char *outDir, size_t outSize, char *resolvedSet, size_t setSize)
{
    const char *baseRoot = (root && root[0]) ? root : "hrir";
    const char *requested = (setName && setName[0]) ? setName : getenv("EX04_HRIR_SET");
    char candidate[1024];
    int n;

    if (!outDir || !outSize) return -1;
    if (requested && requested[0]) {
        if (!hrirCatalogValidName(requested)) return -1;
        n = snprintf(candidate, sizeof(candidate), "%s/%s", baseRoot, requested);
        if (n <= 0 || (size_t)n >= sizeof(candidate)) return -1;
        if (isDirectory(candidate)) {
            if ((size_t)n >= outSize) return -1;
            memcpy(outDir, candidate, (size_t)n + 1);
            copyStr(resolvedSet, setSize, requested);
            return 0;
        }
        /* Allow EX04_HRIR_ROOT pointing directly at the requested set directory. */
        if (hasHrirContent(baseRoot) && strcmp(pathBaseName(baseRoot), requested) == 0) {
            if (strlen(baseRoot) >= outSize) return -1;
            strcpy(outDir, baseRoot);
            copyStr(resolvedSet, setSize, requested);
            return 0;
        }
        return -1;
    }

    if (hasHrirContent(baseRoot)) {
        const char *base = pathBaseName(baseRoot);
        if (strlen(baseRoot) >= outSize) return -1;
        strcpy(outDir, baseRoot);
        copyStr(resolvedSet, setSize,
                (hrirCatalogValidName(base) && strcmp(base, "hrir") != 0) ? base : HRIR_DEFAULT_SET);
        return 0;
    }

    n = snprintf(candidate, sizeof(candidate), "%s/%s", baseRoot, HRIR_DEFAULT_SET);
    if (n > 0 && (size_t)n < sizeof(candidate) && isDirectory(candidate)) {
        if ((size_t)n >= outSize) return -1;
        memcpy(outDir, candidate, (size_t)n + 1);
        copyStr(resolvedSet, setSize, HRIR_DEFAULT_SET);
        return 0;
    }

    if (strlen(baseRoot) >= outSize) return -1;
    strcpy(outDir, baseRoot);
    copyStr(resolvedSet, setSize, HRIR_DEFAULT_SET);
    return 0;
}

void hrirCatalogInitBuiltin(HrirCatalog *cat)
{
    int i;
    if (!cat) return;
    cat->count = HRIR_DIRECTION_COUNT;
    cat->minElevation = kHrirDirections[0].elevation;
    cat->maxElevation = kHrirDirections[0].elevation;
    for (i = 0; i < HRIR_DIRECTION_COUNT; ++i) {
        cat->directions[i] = kHrirDirections[i];
        if (kHrirDirections[i].elevation < cat->minElevation)
            cat->minElevation = kHrirDirections[i].elevation;
        if (kHrirDirections[i].elevation > cat->maxElevation)
            cat->maxElevation = kHrirDirections[i].elevation;
    }
}

int hrirCatalogLoad(HrirCatalog *cat, const char *dir)
{
    char path[1024];
    char line[128];
    FILE *fp;
    int n, prevCode = -1;

    if (!cat || !dir || !dir[0]) return -1;
    n = snprintf(path, sizeof(path), "%s/catalog.txt", dir);
    if (n <= 0 || (size_t)n >= sizeof(path)) return -1;

    fp = fopen(path, "r");
    if (!fp) {
        if (errno == ENOENT) {
            hrirCatalogInitBuiltin(cat);
            return 0;
        }
        return -1;
    }

    cat->count = 0;
    cat->minElevation = 91;
    cat->maxElevation = -91;
    while (fgets(line, sizeof(line), fp) != NULL) {
        int elevation = 0, azimuth = 0, code = 0;
        char extra = '\0';
        const char *p = line;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (*p == '\0' || *p == '#') continue;
        if (sscanf(p, "%d %d %d %c", &elevation, &azimuth, &code, &extra) != 3) {
            fclose(fp);
            return -1;
        }
        if (elevation < -90 || elevation > 90 || azimuth < 0 || azimuth > 359 ||
                code != HRIR_DIRECTION_CODE(elevation, azimuth) ||
                code <= prevCode || cat->count >= HRIR_MAX_CATALOG_DIRECTIONS) {
            fclose(fp);
            return -1;
        }
        cat->directions[cat->count].elevation = elevation;
        cat->directions[cat->count].azimuth = azimuth;
        cat->directions[cat->count].code = code;
        if (elevation < cat->minElevation) cat->minElevation = elevation;
        if (elevation > cat->maxElevation) cat->maxElevation = elevation;
        prevCode = code;
        ++cat->count;
    }
    fclose(fp);
    return cat->count > 0 ? 0 : -1;
}

int hrirCatalogFind(const HrirCatalog *cat, int code)
{
    int low, high;
    if (!cat || cat->count <= 0) return -1;
    low = 0;
    high = cat->count - 1;
    while (low <= high) {
        int mid = low + (high - low) / 2;
        if (cat->directions[mid].code == code) return mid;
        if (cat->directions[mid].code < code) low = mid + 1;
        else high = mid - 1;
    }
    return -1;
}

int hrirCatalogListSets(const char *root, char names[][HRIR_MAX_SET_NAME], int maxSets)
{
    const char *baseRoot = (root && root[0]) ? root : "hrir";
    DIR *dp;
    struct dirent *ent;
    int count = 0, i, j;

    if (!names || maxSets <= 0) return -1;
    dp = opendir(baseRoot);
    if (!dp) return 0;
    while ((ent = readdir(dp)) != NULL) {
        char candidate[1024];
        int n;
        if (!hrirCatalogValidName(ent->d_name)) continue;
        n = snprintf(candidate, sizeof(candidate), "%s/%s", baseRoot, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(candidate)) continue;
        if (isDirectory(candidate) && hasHrirContent(candidate)) {
            if (count < maxSets) {
                copyStr(names[count], HRIR_MAX_SET_NAME, ent->d_name);
                ++count;
            }
        }
    }
    closedir(dp);

    for (i = 1; i < count; ++i) {
        char key[HRIR_MAX_SET_NAME];
        strcpy(key, names[i]);
        j = i - 1;
        while (j >= 0 && strcmp(names[j], key) > 0) {
            strcpy(names[j + 1], names[j]);
            --j;
        }
        strcpy(names[j + 1], key);
    }

    if (count == 0 && hasHrirContent(baseRoot)) {
        const char *base = pathBaseName(baseRoot);
        copyStr(names[0], HRIR_MAX_SET_NAME,
                (hrirCatalogValidName(base) && strcmp(base, "hrir") != 0) ? base : HRIR_DEFAULT_SET);
        count = 1;
    }
    return count;
}
