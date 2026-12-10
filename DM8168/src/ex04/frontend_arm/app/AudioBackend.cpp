#include "AudioBackend.h"
#include "EngineClient.h"
BoardBackend::BoardBackend(QObject *parent) : AudioBackend(parent), runner_(this), client_(new EngineClient(this)), sessionId_(0), realtime_(false)
{
    connect(&runner_, SIGNAL(log(QString)), this, SIGNAL(log(QString)));
    connect(&runner_, SIGNAL(stateChanged(QString)), this, SIGNAL(stateChanged(QString)));
    connect(&runner_, SIGNAL(finished(bool,QString)), this, SLOT(completed(bool,QString)));
    connect(client_, SIGNAL(log(QString)), this, SIGNAL(log(QString)));
    connect(client_, SIGNAL(stateChanged(QString)), this, SIGNAL(stateChanged(QString)));
    connect(client_, SIGNAL(waveformReady(PcmChunk)), this, SIGNAL(waveformReady(PcmChunk)));
    connect(client_, SIGNAL(controlChanged()), this, SIGNAL(controlChanged()));
    connect(client_, SIGNAL(configurationApplied(QString)), this, SIGNAL(configurationApplied(QString)));
    connect(client_, SIGNAL(configurationRejected(QString)), this, SIGNAL(configurationRejected(QString)));
    connect(client_, SIGNAL(motionStatus(QString)), this, SIGNAL(motionStatus(QString)));
    connect(client_, SIGNAL(runtimeStatus(RuntimeStatus)), this, SIGNAL(runtimeStatus(RuntimeStatus)));
    connect(client_, SIGNAL(failed()), this, SLOT(controlFailed()));
}

bool BoardBackend::start(const QString &directory, const RunRequest &request, quint64 session)
{
    if (isBusy() || isBlocked()) return false;
    sessionId_ = session; realtime_ = request.mode == "audio";
    if (realtime_ && !request.outputWav.isEmpty()) {
        emit log(QString::fromUtf8("实时引擎不保存 WAV；请使用文件渲染保存结果。")); return false;
    }
    if (realtime_ && !client_->open(session)) return false;
    if (runner_.startRpe(directory, request, realtime_ ? client_->socketPath() : QString())) return true;
    client_->close(); realtime_ = false; return false;
}

bool BoardBackend::canConfigure() const { return realtime_ && isBusy() && client_->canConfigure(); }
bool BoardBackend::configure(const RunRequest &request) { return canConfigure() && client_->configure(request); }
bool BoardBackend::play(const QString &directory, const QString &path) { realtime_ = false; return runner_.play(directory, path); }
void BoardBackend::stop() { if (realtime_) client_->stop(); runner_.stop(); }
void BoardBackend::controlFailed() { runner_.stop(); }
void BoardBackend::completed(bool success, const QString &summary)
{
    client_->close(); realtime_ = false;
    emit controlChanged(); emit finished(success, summary);
}
