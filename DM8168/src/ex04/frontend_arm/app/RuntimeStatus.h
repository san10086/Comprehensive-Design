#ifndef EX04_RUNTIME_STATUS_H
#define EX04_RUNTIME_STATUS_H
#include "RunRequest.h"
#include <QMetaType>

// One coherent control snapshot, independent of the lossy waveform channel.
struct RuntimeStatus {
    RuntimeStatus() : elapsedUs(0), processUs(0), frames(0), dropped(0), overBudget(0),
        captureXruns(0), playbackXruns(0), energyLeft(0), energyRight(0), levelFrames(0),
        phase(0), countersValid(false), motionValid(false), levelValid(false), running(false) {}
    quint64 elapsedUs, processUs, frames, dropped, overBudget, captureXruns, playbackXruns;
    quint64 energyLeft, energyRight, levelFrames;
    quint32 phase;
    bool countersValid, motionValid, levelValid, running;
    RunRequest configuration;
};
Q_DECLARE_METATYPE(RuntimeStatus)
#endif
