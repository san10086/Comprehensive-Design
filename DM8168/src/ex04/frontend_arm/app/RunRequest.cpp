#include "RunRequest.h"
#include "../../shared/hrir_catalog.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

namespace {
struct ActiveCatalog {
    QList<SoundDirection> entries;
    QString setName;
    bool initialized;
    ActiveCatalog() : setName("mit_kemar"), initialized(false) {}
};

ActiveCatalog &catalogState()
{
    static ActiveCatalog state;
    if (!state.initialized) {
        state.entries.clear();
        for (int i = 0; i < HRIR_DIRECTION_COUNT; ++i)
            state.entries.append(SoundDirection(kHrirDirections[i].elevation, kHrirDirections[i].azimuth));
        state.setName = "mit_kemar";
        state.initialized = true;
    }
    return state;
}

bool hasCatalogContent(const QString &dirPath)
{
    return QFileInfo(QDir(dirPath).filePath("catalog.txt")).isFile() ||
           QFileInfo(QDir(dirPath).filePath("elev0")).isDir();
}

QString resolveHrirRoot(const QString &directory)
{
    if (directory.trimmed().isEmpty()) return QString();
    const QDir base(directory.trimmed());
    const QStringList candidates = QStringList()
        << base.filePath("hrir")
        << base.filePath("assets/hrir")
        << base.absolutePath();
    foreach (const QString &path, candidates) {
        const QDir d(path);
        if (!d.exists()) continue;
        foreach (const QString &entry, d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (SoundDirection::isValidHrirSetName(entry) && entry != "original" &&
                    hasCatalogContent(d.filePath(entry)))
                return d.absolutePath();
        }
    }
    return QString();
}
}

bool SoundDirection::isValidHrirSetName(const QString &name)
{
    if (name.isEmpty() || name.size() >= 64) return false;
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

QStringList SoundDirection::availableHrirSets(const QString &directory)
{
    QStringList sets;
    const QString root = resolveHrirRoot(directory);
    if (!root.isEmpty()) {
        const QDir d(root);
        foreach (const QString &entry, d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (isValidHrirSetName(entry) && entry != "original" && hasCatalogContent(d.filePath(entry)))
                sets.append(entry);
        }
    }
    if (sets.isEmpty()) sets.append("mit_kemar");
    if (sets.contains("mit_kemar")) {
        sets.removeAll("mit_kemar");
        sets.prepend("mit_kemar");
    }
    return sets;
}

void SoundDirection::resetCatalog()
{
    ActiveCatalog &state = catalogState();
    state.entries.clear();
    for (int i = 0; i < HRIR_DIRECTION_COUNT; ++i)
        state.entries.append(SoundDirection(kHrirDirections[i].elevation, kHrirDirections[i].azimuth));
    state.setName = "mit_kemar";
    state.initialized = true;
}

QString SoundDirection::currentHrirSet()
{
    return catalogState().setName;
}

bool SoundDirection::loadCatalog(const QString &directory, const QString &setName)
{
    const QString target = setName.trimmed().isEmpty() ? QString("mit_kemar") : setName.trimmed();
    if (!isValidHrirSetName(target)) return false;
    const QString root = resolveHrirRoot(directory);
    QString catalogPath;
    if (!root.isEmpty())
        catalogPath = QDir(QDir(root).filePath(target)).filePath("catalog.txt");
    if (catalogPath.isEmpty() || !QFileInfo(catalogPath).isFile()) {
        if (target == "mit_kemar") {
            resetCatalog();
            return true;
        }
        return false;
    }
    QFile file(catalogPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QList<SoundDirection> loaded;
    int prevCode = -1;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
#if QT_VERSION >= 0x050E00
        const QStringList parts = line.split(' ', Qt::SkipEmptyParts);
#else
        const QStringList parts = line.split(' ', QString::SkipEmptyParts);
#endif
        if (parts.size() != 3) return false;
        bool okE = false, okA = false, okC = false;
        const int e = parts[0].toInt(&okE);
        const int a = parts[1].toInt(&okA);
        const int c = parts[2].toInt(&okC);
        if (!okE || !okA || !okC || e < -90 || e > 90 || a < 0 || a > 359 ||
                c != HRIR_DIRECTION_CODE(e, a) || c <= prevCode || loaded.size() >= 4096)
            return false;
        loaded.append(SoundDirection(e, a));
        prevCode = c;
    }
    if (loaded.isEmpty()) return false;
    ActiveCatalog &state = catalogState();
    state.entries = loaded;
    state.setName = target;
    state.initialized = true;
    return true;
}

SoundDirection SoundDirection::nearestValid(const SoundDirection &target)
{
    const QList<int> els = elevations();
    if (els.isEmpty()) return SoundDirection(0, 0);
    int bestEl = els.first();
    int bestElDiff = qAbs(bestEl - target.elevation);
    foreach (int e, els) {
        const int diff = qAbs(e - target.elevation);
        if (diff < bestElDiff) { bestElDiff = diff; bestEl = e; }
    }
    const QList<int> azs = azimuths(bestEl);
    if (azs.isEmpty()) return SoundDirection(bestEl, 0);
    int bestAz = azs.first();
    int bestAzDiff = 361;
    const int wantedAz = target.azimuth >= 0 ? target.azimuth % 360 : 0;
    foreach (int a, azs) {
        const int diff = qAbs((a - wantedAz + 540) % 360 - 180);
        if (diff < bestAzDiff) { bestAzDiff = diff; bestAz = a; }
    }
    return SoundDirection(bestEl, bestAz);
}

bool SoundDirection::isValid() const
{
    if (elevation < -90 || elevation > 90 || azimuth < 0 || azimuth > 359)
        return false;
    const QList<SoundDirection> &entries = catalogState().entries;
    const int wanted = HRIR_DIRECTION_CODE(elevation, azimuth);
    int low = 0, high = entries.size() - 1;
    while (low <= high) {
        const int mid = low + (high - low) / 2;
        const int code = HRIR_DIRECTION_CODE(entries[mid].elevation, entries[mid].azimuth);
        if (code == wanted) return true;
        if (code < wanted) low = mid + 1;
        else high = mid - 1;
    }
    return false;
}

QList<int> SoundDirection::elevations()
{
    QList<int> values;
    const QList<SoundDirection> &entries = catalogState().entries;
    for (int i = 0; i < entries.size(); ++i)
        if (!values.contains(entries[i].elevation))
            values.append(entries[i].elevation);
    return values;
}

QList<int> SoundDirection::azimuths(int elevation)
{
    QList<int> values;
    const QList<SoundDirection> &entries = catalogState().entries;
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].elevation == elevation)
            values.append(entries[i].azimuth);
    return values;
}

QStringList RunRequest::algorithms(const QString &mode)
{
    QStringList result;
    if (mode == "record")
        return result;
    result << "passthrough" << "swap";
    if (mode == "file" || mode == "audio")
        result << "spatial" << "dual" << "motion";
    return result;
}

QString RunRequest::validate(bool requirePaths) const
{
    if (mode != "smoke" && mode != "record" && mode != "file" && mode != "audio")
        return QString::fromUtf8("未知运行模式。");
    // Existing capture computes durationMs * 1000 using signed int.
    if (seconds < 0 || seconds > 2147)
        return QString::fromUtf8("时长必须在 0 到 2147 秒之间，0 表示持续运行。");
    if (mode != "record" && !algorithms(mode).contains(algorithm))
        return QString::fromUtf8("当前模式不支持所选算法。");
    if (requirePaths && mode == "file" && inputWav.trimmed().isEmpty())
        return QString::fromUtf8("请选择板端输入 WAV。");
    if (requirePaths && mode == "record" && outputWav.trimmed().isEmpty())
        return QString::fromUtf8("录音需要输出 WAV 路径。");
    if (isRoom() && (roomPreset < 0 || roomPreset > 2 || distanceA < 10 || distanceA > 80 ||
                     distanceB < 10 || distanceB > 80))
        return QString::fromUtf8("房间预设或相对距离无效（1.0～8.0）。");
    if(isMotion() && !motion_valid(&motion))
        return QString::fromUtf8("运动参数无效：距离需在 1～8；圆周半径减偏心量需≥1、两者之和需≤8；横穿端点需在范围内；周期需为 4～60 秒。");
    if (mode != "record" && !hrirSet.isEmpty() && !SoundDirection::isValidHrirSetName(hrirSet))
        return QString::fromUtf8("HRIR 库名称无效。");
    if (mode != "record" && algorithm == "spatial" && !direction.isValid())
        return QString::fromUtf8("请选择有效的声源方向");
    if (mode != "record" && isDual() &&
            (!sourceA.isValid() || !sourceB.isValid()))
        return QString::fromUtf8("请选择有效的 A / B 声源方向");
    return QString();
}

QStringList RunRequest::arguments() const
{
    QStringList args;
    if (mode != "record")
        args << "DSP";
    args << mode;
    if (mode == "file") args << "--input" << inputWav;
    if (mode != "smoke" && !outputWav.isEmpty()) args << "--output" << outputWav;
    if (mode == "audio" || mode == "record") args << "--seconds" << QString::number(seconds);
    if (mode != "record") {
        args << "--algo" << (algorithm == "spatial" ? "room" : algorithm == "dual" ? "room-dual" : algorithm);
        // Unified spatial choices use the distance/room renderer on the backend.
        if (algorithm == "spatial")
            args << "--elevation" << QString::number(direction.elevation)
                 << "--azimuth" << QString::number(direction.azimuth);
        else if (isDual())
            args << "--a-elevation" << QString::number(sourceA.elevation)
                 << "--a-azimuth" << QString::number(sourceA.azimuth)
                 << "--b-elevation" << QString::number(sourceB.elevation)
                 << "--b-azimuth" << QString::number(sourceB.azimuth);
        if (isRoom()) {
            const char *presets[] = {"dry", "small", "hall"};
            args << "--room" << presets[qBound(0, roomPreset, 2)];
            if(!isMotion()) args << (isDual() ? "--a-distance" : "--distance") << QString::number(distanceA/10.0, 'f', 1);
            if (isDual()) args << "--b-distance" << QString::number(distanceB/10.0, 'f', 1);
        }
        if(isMotion()) args << motionArguments();
        if (!hrirSet.isEmpty()) args << "--hrir" << hrirSet;
    }
    return args;
}

QString RunRequest::engineConfiguration() const
{
    if(isMotion()) return QString("14 %1 %2 %3 %4 %5 %6 %7 %8 %9 %10 %11 %12 %13")
        .arg(roomPreset).arg(motion.trajectory).arg(motion.periodMs).arg(motion.radius).arg(motion.extent)
        .arg(motion.offset).arg(motion.nearDistance).arg(motion.farDistance).arg(motion.bearing)
        .arg(motion.clockwise).arg(motion.paused).arg(motion.restart).arg(motion.eccentricity);
    int value = 0, a = -1, b = -1;
    if (algorithm == "swap") value = 1;
    else if (algorithm == "spatial") {
        value = 12; a = HRIR_DIRECTION_CODE(direction.elevation, direction.azimuth);
    } else if (isDual()) {
        value = 13; a = HRIR_DIRECTION_CODE(sourceA.elevation, sourceA.azimuth);
        b = HRIR_DIRECTION_CODE(sourceB.elevation, sourceB.azimuth);
    }
    QString config = QString("%1 %2 %3").arg(value).arg(a).arg(b);
    if (isRoom()) config += QString(" %1 %2 %3").arg(roomPreset).arg(distanceA).arg(distanceB);
    return config;
}

QStringList RunRequest::rpeArguments(const QString &socket) const
{
    if (mode != "audio") return arguments();
    QStringList args;
    const QStringList config = engineConfiguration().split(' ');
    args << "DSP" << "engine" << "--socket" << socket << "--seconds" << QString::number(seconds)
         << "--mode" << config[0];
    if (!isMotion() && config[1] != "-1") args << "--a" << config[1];
    if (!isMotion() && config[2] != "-1") args << "--b" << config[2];
    if (isRoom()) args << "--room" << QString::number(roomPreset)
                       << "--distance-a" << QString::number(distanceA)
                       << "--distance-b" << QString::number(distanceB);
    if(isMotion()) args << motionArguments();
    if (!hrirSet.isEmpty()) args << "--hrir" << hrirSet;
    return args;
}
QStringList RunRequest::motionArguments() const
{
    return QStringList() << "--trajectory" << QString::number(motion.trajectory)
        << "--period-ms" << QString::number(motion.periodMs)
        << "--radius-tenths" << QString::number(motion.radius)
        << "--extent-tenths" << QString::number(motion.extent)
        << "--offset-tenths" << QString::number(motion.offset)
        << "--near-tenths" << QString::number(motion.nearDistance)
        << "--far-tenths" << QString::number(motion.farDistance)
        << "--bearing" << QString::number(motion.bearing)
        << "--clockwise" << QString::number(motion.clockwise)
        << "--motion-paused" << QString::number(motion.paused)
        << "--restart" << QString::number(motion.restart)
        << "--eccentricity-tenths" << QString::number(motion.eccentricity);
}
