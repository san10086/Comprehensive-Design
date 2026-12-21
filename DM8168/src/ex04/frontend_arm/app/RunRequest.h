#ifndef EX04_ARM_RUN_REQUEST_H
#define EX04_ARM_RUN_REQUEST_H

#include <QString>
#include <QStringList>
#include <QList>
#include "../../shared/MotionConfig.h"

struct SoundDirection
{
    SoundDirection(int e = 0, int a = 0) : elevation(e), azimuth(a) {}
    int elevation;
    int azimuth;
    bool isValid() const;
    static QList<int> elevations();
    static QList<int> azimuths(int elevation);
    static bool isValidHrirSetName(const QString &name);
    static QStringList availableHrirSets(const QString &directory);
    static bool loadCatalog(const QString &directory, const QString &setName);
    static void resetCatalog();
    static QString currentHrirSet();
    static SoundDirection nearestValid(const SoundDirection &target);
};

struct RunRequest
{
    RunRequest() : mode("smoke"), algorithm("passthrough"), seconds(5),
                   sourceA(0, 270), sourceB(0, 90), roomPreset(1), distanceA(10), distanceB(10), motion(motion_defaults()) {}
    QString mode;
    QString algorithm;
    QString hrirSet;
    QString inputWav;
    QString outputWav;
    int seconds;
    SoundDirection direction;
    SoundDirection sourceA;
    SoundDirection sourceB;
    int roomPreset, distanceA, distanceB; // relative distance in tenths
    MotionConfig motion;
    bool isMotion() const { return algorithm == "motion"; }
    bool isRoom() const { return algorithm == "spatial" || algorithm == "dual" || isMotion(); }
    bool isDual() const { return algorithm == "dual"; }

    QString validate(bool requirePaths = true) const;
    QStringList arguments() const;
    QStringList rpeArguments(const QString &socket = QString()) const;
    QString engineConfiguration() const;
    QStringList motionArguments() const;
    static QStringList algorithms(const QString &mode);
};

#endif
