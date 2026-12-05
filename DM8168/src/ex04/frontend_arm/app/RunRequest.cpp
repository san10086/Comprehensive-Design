#include "RunRequest.h"
#include "../../shared/hrir_catalog.h"

bool SoundDirection::isValid() const
{
    if (elevation < -90 || elevation > 90 || azimuth < 0 || azimuth > 359)
        return false;
    return hrir_direction_index(HRIR_DIRECTION_CODE(elevation, azimuth)) >= 0;
}

QList<int> SoundDirection::elevations()
{
    QList<int> values;
    for (int i = 0; i < HRIR_DIRECTION_COUNT; ++i)
        if (!values.contains(kHrirDirections[i].elevation))
            values.append(kHrirDirections[i].elevation);
    return values;
}

QList<int> SoundDirection::azimuths(int elevation)
{
    QList<int> values;
    for (int i = 0; i < HRIR_DIRECTION_COUNT; ++i)
        if (kHrirDirections[i].elevation == elevation)
            values.append(kHrirDirections[i].azimuth);
    return values;
}

QStringList RunRequest::algorithms(const QString &mode)
{
    QStringList result;
    if (mode == "record")
        return result;
    result << "passthrough" << "swap";
    if (mode == "smoke" || mode == "file")
        result << "speed2";
    if (mode == "file" || mode == "audio")
        result << "spatial" << "dual" << "room" << "room-dual" << "motion";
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
    if (mode != "record" && (algorithm == "spatial" || algorithm == "room") && !direction.isValid())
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
        args << "--algo" << algorithm;
        if (algorithm == "spatial" || algorithm == "room")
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
    else if (algorithm == "spatial" || algorithm == "room") {
        value = isRoom() ? 12 : 10; a = HRIR_DIRECTION_CODE(direction.elevation, direction.azimuth);
    } else if (isDual()) {
        value = isRoom() ? 13 : 11; a = HRIR_DIRECTION_CODE(sourceA.elevation, sourceA.azimuth);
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
