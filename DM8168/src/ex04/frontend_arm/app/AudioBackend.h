#ifndef EX04_AUDIO_BACKEND_H
#define EX04_AUDIO_BACKEND_H
#include "PipelineRunner.h"
#include "RuntimeStatus.h"
#include <QVector>
#include <QMetaType>
// Transport-neutral interleaved PCM16. Frame indices are per stream and per run.
struct PcmChunk
{
    PcmChunk() : sessionId(0), stream(0), firstFrame(0), sampleRate(44100), channels(2), frameStep(1), frameCount(0) {}
    quint64 sessionId;
    int stream; // 0: input, 1: output
    qint64 firstFrame;
    int sampleRate;
    int channels;
    int frameStep; // Original frame spacing; engine display taps use 16.
    int frameCount; // Covered original frames, 0 means samples.size()/2.
    QVector<qint16> samples;
};
Q_DECLARE_METATYPE(PcmChunk)

class AudioBackend : public QObject
{
    Q_OBJECT
public:
    explicit AudioBackend(QObject *parent = 0) : QObject(parent) { qRegisterMetaType<PcmChunk>("PcmChunk"); }
    virtual bool start(const QString &directory, const RunRequest &request, quint64 session) = 0;
    virtual bool isBusy() const = 0;
    virtual bool isBlocked() const { return false; }
public slots:
    virtual void stop() = 0;
signals:
    void stateChanged(const QString &state);
    void log(const QString &text);
    void finished(bool success, const QString &summary);
    void waveformReady(const PcmChunk &chunk);
};

class BoardBackend : public AudioBackend
{
    Q_OBJECT
public:
    explicit BoardBackend(QObject *parent = 0);
    bool start(const QString &directory, const RunRequest &request, quint64 session);
    bool isBusy() const { return runner_.isBusy(); }
    bool isBlocked() const { return runner_.isBlocked(); }
    bool canConfigure() const;
    bool configure(const RunRequest &request);
    bool play(const QString &directory, const QString &path);
public slots:
    void stop();
signals:
    void controlChanged();
    void configurationApplied(const QString &configuration);
    void configurationRejected(const QString &reason);
    void motionStatus(const QString &status);
    void runtimeStatus(const RuntimeStatus &status);
private slots:
    void completed(bool success, const QString &summary);
    void controlFailed();
private:
    PipelineRunner runner_;
    class EngineClient *client_;
    quint64 sessionId_;
    bool realtime_;
};
#endif
