#ifndef EX04_ENGINE_CLIENT_H
#define EX04_ENGINE_CLIENT_H
#include "AudioBackend.h"
#include <QMap>
#include <QSocketNotifier>
#include "UiTiming.h"
#include <QElapsedTimer>
#include <QMutex>
#include <QThread>

// Flat v1 JSON only: no scripting engine or Qt5 JSON dependency on Qt4 targets.
struct EnginePacket {
    QMap<QByteArray, QByteArray> fields;
    QVector<qint16> pcm;
    bool parse(const QByteArray &bytes);
    qint64 number(const char *key, bool *ok = 0) const;
};

struct EngineWaveBlock {
    qint64 sequence, frame;
    int frames;
    QVector<qint16> pcm;
};

// One bounded handoff, never one queued GUI event per packet. No QWidget access.
class EngineWaveReceiver : public QThread
{
public:
    enum { Capacity = 256 };
    explicit EngineWaveReceiver(int fd);
    ~EngineWaveReceiver();
    void setSession(const QByteArray &session);
    void shutdown();
    void accept(const QByteArray &bytes);
    QVector<EngineWaveBlock> take(quint64 &received, quint64 &rejected,
                                 quint64 &sequenceGaps, quint64 &frameGaps,
                                 quint64 &overwritten, int &highWater, int &ioError);
protected:
    void run();
private:
    QMutex mutex_;
    int fd_, head_, count_, highWater_, ioError_;
    bool stopping_;
    QByteArray session_;
    qint64 sequence_, frame_;
    QVector<EngineWaveBlock> blocks_;
    quint64 received_, rejected_, sequenceGaps_, frameGaps_, overwritten_;
};

class EngineClient : public QObject
{
    Q_OBJECT
    friend class EngineClientTest;
public:
    explicit EngineClient(QObject *parent = 0);
    ~EngineClient();
    bool open(quint64 session);
    void close();
    QString socketPath() const { return serverPath_; }
    bool canConfigure() const { return running_ && !faulted_ && !stopping_; }
    bool configure(const RunRequest &request);
    void stop();
signals:
    void waveformReady(const PcmChunk &chunk);
    void stateChanged(const QString &state);
    void log(const QString &text);
    void controlChanged();
    void configurationApplied(const QString &configuration);
    void configurationRejected(const QString &reason);
    void motionStatus(const QString &status);
    void runtimeStatus(const RuntimeStatus &status);
    void failed();
private slots:
    void poll();
    void drainIncoming();
    void collectWave();
private:
    bool sendRequest(const QByteArray &command);
    void control(const QByteArray &bytes);
    void wave(const QByteArray &bytes);
    void deliver(const EngineWaveBlock &block);
    int controlFd_, waveFd_, nextId_, pendingId_, ticks_, waiting_;
    quint64 localSession_;
    qint64 lastSequence_, lastFrame_;
    QString serverPath_, controlPath_, wavePath_, privateDirectory_;
    QByteArray remoteSession_, pending_, queuedConfiguration_;
    bool running_, watching_, stopping_, stopSent_, connected_, faulted_;
    QTimer timer_;
    QTimer receiveTimer_, deliveryTimer_;
    QSocketNotifier *controlNotifier_;
    EngineWaveReceiver *receiver_;
    QElapsedTimer clock_;
    qint64 lastPollMs_, lastReportMs_;
    quint64 received_, rejected_, sequenceGaps_, frameGaps_;
    quint64 overwritten_;
    int handoffHighWater_, receiverError_;
    UiTiming loopDelay_;
    void reportMetrics(const char *reason);
};
#endif
