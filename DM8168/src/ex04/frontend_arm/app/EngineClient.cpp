#include "EngineClient.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <climits>
#include <QMutexLocker>
#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#endif

qint64 EnginePacket::number(const char *key, bool *ok) const
{ return fields.value(key).toLongLong(ok); }

namespace {
bool white(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
void skipWhite(const QByteArray &s, int &at) { while (at < s.size() && white(s[at])) ++at; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool integer(const QByteArray &s, int &at, qint64 &value) {
    bool negative = at < s.size() && s[at] == '-';
    if (negative) ++at;
    if (at >= s.size() || !digit(s[at])) return false;
    quint64 n = 0, limit = quint64(LLONG_MAX) + (negative ? 1 : 0);
    while (at < s.size() && digit(s[at])) {
        const unsigned d = unsigned(s[at++] - '0');
        if (n > (limit - d) / 10) return false;
        n = n * 10 + d;
    }
    value = negative ? (n == quint64(LLONG_MAX) + 1 ? LLONG_MIN : -qint64(n)) : qint64(n);
    return true;
}
}
bool EnginePacket::parse(const QByteArray &bytes)
{
    fields.clear(); pcm.clear();
    if (bytes.isEmpty() || bytes.size() >= 4096 || bytes.contains('\0')) return false;
    int at = 0; skipWhite(bytes, at);
    if (at >= bytes.size() || bytes[at++] != '{') return false;
    for (;;) {
        skipWhite(bytes, at);
        if (at >= bytes.size() || bytes[at++] != '"') return false;
        int begin = at;
        while (at < bytes.size() && ((bytes[at] >= 'a' && bytes[at] <= 'z') || bytes[at] == '_')) ++at;
        if (at == begin || at >= bytes.size() || bytes[at++] != '"') return false;
        const QByteArray key = bytes.mid(begin, at - begin - 1);
        if (fields.contains(key)) return false;
        skipWhite(bytes, at);
        if (at >= bytes.size() || bytes[at++] != ':') return false;
        skipWhite(bytes, at); begin = at;
        if (at >= bytes.size()) return false;
        QByteArray value;
        if (bytes[at] == '[') {
            if (key != "pcm") return false;
            ++at;
            for (;;) {
                skipWhite(bytes, at); qint64 n;
                if (!integer(bytes, at, n) || n < -32768 || n > 32767 || pcm.size() >= 256) return false;
                pcm.append(qint16(n)); skipWhite(bytes, at);
                if (at >= bytes.size()) return false;
                if (bytes[at] == ']') { ++at; break; }
                if (bytes[at++] != ',') return false;
            }
            value = "[]"; // Consumers use pcm, not an allocated copy of the array.
        } else if (bytes[at] == '"') {
            begin = ++at;
            while (at < bytes.size() && (letter(bytes[at]) || digit(bytes[at]) || bytes[at] == '_' || bytes[at] == '-')) ++at;
            if (at == begin || at >= bytes.size() || bytes[at++] != '"') return false;
            value = bytes.mid(begin, at - begin - 1);
        } else if (bytes.mid(at, 4) == "true") { value = "true"; at += 4;
        } else if (bytes.mid(at, 5) == "false") { value = "false"; at += 5;
        } else {
            qint64 n;
            if (!integer(bytes, at, n)) return false;
            value = bytes.mid(begin, at - begin);
        }
        if (key == "pcm" && value != "[]") return false;
        fields.insert(key, value); skipWhite(bytes, at);
        if (at >= bytes.size()) return false;
        if (bytes[at] == '}') { ++at; break; }
        if (bytes[at++] != ',') return false;
    }
    skipWhite(bytes, at);
    return at == bytes.size() && fields.value("v") == "1";
}

namespace {
bool decodeWave(const QByteArray &bytes, const QByteArray &session, qint64 sequence,
                qint64 frame, EngineWaveBlock &block)
{
    EnginePacket packet;
    if (session.isEmpty() || !packet.parse(bytes) || packet.fields.value("session") != session ||
            packet.number("rate") != 44100 || packet.number("step") != 16) return false;
    bool seqOk, frameOk;
    block.sequence = packet.number("sequence", &seqOk); block.frame = packet.number("frame", &frameOk);
    const qint64 frames = packet.number("frames"), count = packet.number("count");
    if (!seqOk || !frameOk || block.sequence <= sequence || block.frame < 0 || block.frame < frame ||
            block.frame > Q_INT64_C(9007199254740000) || frames < 1 || frames > 1024 ||
            count < 1 || count > 64 || count != (frames + 15) / 16 || packet.pcm.size() != count * 4) return false;
    block.frames = int(frames); block.pcm = packet.pcm;
    return true;
}
}

EngineWaveReceiver::EngineWaveReceiver(int fd) : fd_(fd), head_(0), count_(0), highWater_(0),
    ioError_(0), stopping_(false), sequence_(-1), frame_(-1), blocks_(Capacity),
    received_(0), rejected_(0), sequenceGaps_(0), frameGaps_(0), overwritten_(0) {}
EngineWaveReceiver::~EngineWaveReceiver() { shutdown(); }
void EngineWaveReceiver::setSession(const QByteArray &session)
{
    QMutexLocker lock(&mutex_); session_ = session;
}
void EngineWaveReceiver::shutdown()
{
    { QMutexLocker lock(&mutex_); stopping_ = true; }
    wait(); // poll is bounded to 20 ms; the owner closes fd only after joining.
}
void EngineWaveReceiver::accept(const QByteArray &bytes)
{
    // Only the receiver calls accept while running. Keep parsing outside the
    // handoff lock so a GUI snapshot never waits on JSON parsing.
    QByteArray session;
    { QMutexLocker lock(&mutex_); session = session_; }
    EngineWaveBlock block;
    const bool valid = decodeWave(bytes, session, sequence_, frame_, block);
    QMutexLocker lock(&mutex_);
    if (!valid) { ++rejected_; return; }
    ++received_;
    if (sequence_ >= 0) sequenceGaps_ += quint64(block.sequence - sequence_ - 1);
    if (frame_ >= 0) frameGaps_ += quint64(block.frame - frame_);
    sequence_ = block.sequence; frame_ = block.frame + block.frames;
    if (count_ == Capacity) { head_ = (head_ + 1) % Capacity; --count_; ++overwritten_; }
    blocks_[(head_ + count_) % Capacity] = block;
    ++count_; highWater_ = qMax(highWater_, count_);
}
QVector<EngineWaveBlock> EngineWaveReceiver::take(quint64 &received, quint64 &rejected,
    quint64 &sequenceGaps, quint64 &frameGaps, quint64 &overwritten, int &highWater, int &ioError)
{
    QMutexLocker lock(&mutex_);
    QVector<EngineWaveBlock> result; result.reserve(count_);
    for (int i = 0; i < count_; ++i) {
        const int at = (head_ + i) % Capacity;
        result.append(blocks_[at]); blocks_[at].pcm.clear();
    }
    head_ = count_ = 0;
    received = received_; rejected = rejected_; sequenceGaps = sequenceGaps_; frameGaps = frameGaps_;
    overwritten = overwritten_; highWater = highWater_; ioError = ioError_;
    return result;
}
void EngineWaveReceiver::run()
{
#ifdef Q_OS_UNIX
    for (;;) {
        { QMutexLocker lock(&mutex_); if (stopping_) break;
          if (session_.isEmpty()) { lock.unlock(); msleep(5); continue; } }
        pollfd descriptor; descriptor.fd = fd_; descriptor.events = POLLIN; descriptor.revents = 0;
        const int ready = ::poll(&descriptor, 1, 20);
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            QMutexLocker lock(&mutex_); ioError_ = ready < 0 ? errno : EIO; break;
        }
        if (!ready) continue;
        QElapsedTimer budget; budget.start();
        for (int i = 0; i < 8 && budget.nsecsElapsed() < 3000000; ++i) {
            char bytes[4096];
            const int n = int(::recv(fd_, bytes, sizeof(bytes), MSG_TRUNC));
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break;
                QMutexLocker lock(&mutex_); ioError_ = errno; return;
            }
            accept(n > 0 && n < int(sizeof(bytes)) ? QByteArray(bytes, n) : QByteArray());
        }
        yieldCurrentThread();
    }
#endif
}

#ifdef Q_OS_UNIX
static int localSocket(const QString &path)
{
    sockaddr_un address;
    const QByteArray name = QFile::encodeName(path);
    if (name.size() >= int(sizeof(address.sun_path))) return -1;
    int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    memset(&address, 0, sizeof(address)); address.sun_family = AF_UNIX;
    memcpy(address.sun_path, name.constData(), name.size()+1);
    if (::fcntl(fd, F_SETFL, O_NONBLOCK) < 0 || ::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
            ::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
        ::close(fd); return -1;
    }
    if (::chmod(name.constData(), 0600) < 0) { ::close(fd); ::unlink(name.constData()); return -1; }
    return fd;
}
#endif

EngineClient::EngineClient(QObject *parent) : QObject(parent), controlFd_(-1), waveFd_(-1),
    nextId_(0), pendingId_(0), ticks_(0), waiting_(0), localSession_(0), lastSequence_(-1), lastFrame_(-1),
    running_(false), watching_(false), stopping_(false), stopSent_(false), connected_(false), faulted_(false),
    controlNotifier_(0), receiver_(0), lastPollMs_(0), lastReportMs_(0),
    received_(0), rejected_(0), sequenceGaps_(0), frameGaps_(0), overwritten_(0),
    handoffHighWater_(0), receiverError_(0)
{
    connect(&timer_, SIGNAL(timeout()), this, SLOT(poll()));
    qRegisterMetaType<RuntimeStatus>("RuntimeStatus");
    receiveTimer_.setSingleShot(true);
    connect(&receiveTimer_, SIGNAL(timeout()), this, SLOT(drainIncoming()));
    connect(&deliveryTimer_, SIGNAL(timeout()), this, SLOT(collectWave()));
}
EngineClient::~EngineClient() { close(); }
bool EngineClient::open(quint64 session)
{
    close();
#ifdef Q_OS_UNIX
    char path[] = "/tmp/ex04-qt-XXXXXX";
    if (!::mkdtemp(path)) return false;
    privateDirectory_ = QString::fromLocal8Bit(path);
    serverPath_ = privateDirectory_ + "/engine";
    controlPath_ = privateDirectory_ + "/control";
    wavePath_ = privateDirectory_ + "/wave";
    controlFd_ = localSocket(controlPath_); waveFd_ = localSocket(wavePath_);
    if (controlFd_ < 0 || waveFd_ < 0) { close(); return false; }
    localSession_ = session; nextId_ = ticks_ = waiting_ = 0;
    lastSequence_ = lastFrame_ = -1;
    running_ = watching_ = stopping_ = stopSent_ = connected_ = faulted_ = false;
    remoteSession_.clear(); pending_.clear(); queuedConfiguration_.clear();
    received_ = rejected_ = sequenceGaps_ = frameGaps_ = overwritten_ = 0;
    handoffHighWater_ = receiverError_ = 0;
    loopDelay_ = UiTiming(); clock_.start(); lastPollMs_ = lastReportMs_ = 0;
    controlNotifier_ = new QSocketNotifier(controlFd_, QSocketNotifier::Read, this);
    connect(controlNotifier_, SIGNAL(activated(int)), this, SLOT(drainIncoming()));
    receiver_ = new EngineWaveReceiver(waveFd_);
    receiver_->setStackSize(256 * 1024); receiver_->start();
    if (!receiver_->isRunning()) { close(); return false; }
    deliveryTimer_.start(250);
    timer_.start(50);
    return true;
#else
    Q_UNUSED(session);
    emit log(QString::fromUtf8("实时引擎通信需要 Linux/Unix。")); return false;
#endif
}
void EngineClient::close()
{
    if (receiver_) { receiver_->shutdown(); collectWave(); }
    if (timer_.isActive() || receiver_) reportMetrics("close");
    timer_.stop(); receiveTimer_.stop(); deliveryTimer_.stop();
    delete receiver_; receiver_ = 0;
    delete controlNotifier_; controlNotifier_ = 0;
#ifdef Q_OS_UNIX
    if (controlFd_ >= 0) { ::close(controlFd_); QFile::remove(controlPath_); }
    if (waveFd_ >= 0) { ::close(waveFd_); QFile::remove(wavePath_); }
#endif
    controlFd_ = waveFd_ = -1;
    // The engine owns its socket. Never unlink it while the process may be alive.
    if (!privateDirectory_.isEmpty()) QDir().rmdir(privateDirectory_);
    privateDirectory_.clear(); running_ = false;
}
bool EngineClient::sendRequest(const QByteArray &command)
{
#ifdef Q_OS_UNIX
    if (controlFd_ < 0 || !pending_.isEmpty() || faulted_) return false;
    if (!connected_) {
        sockaddr_un address;
        const QByteArray name = QFile::encodeName(serverPath_);
        memset(&address, 0, sizeof(address)); address.sun_family = AF_UNIX;
        memcpy(address.sun_path, name.constData(), name.size()+1);
        if (::connect(controlFd_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) return false;
        connected_ = true;
    }
    const int id = ++nextId_;
    const QByteArray text = "v1 " + (remoteSession_.isEmpty() ? QByteArray("-") : remoteSession_) +
            " " + QByteArray::number(id) + " " + command;
    if (::send(controlFd_, text.constData(), text.size(), MSG_DONTWAIT) != text.size()) return false;
    pending_ = command; pendingId_ = id; waiting_ = 0;
    emit controlChanged(); return true;
#else
    Q_UNUSED(command); return false;
#endif
}
bool EngineClient::configure(const RunRequest &request)
{
    if (!canConfigure() || request.mode != "audio" || !request.validate(false).isEmpty()) return false;
    const QByteArray command = request.isMotion() ?
        "set-motion " + request.engineConfiguration().section(' ',1).toLatin1() :
        (request.isRoom() ? "set-room " : "set ") + request.engineConfiguration().toLatin1();
    if (!pending_.isEmpty()) { queuedConfiguration_ = command; return true; }
    // A new edit can arrive after an ACK and before poll() drains the queue.
    // It supersedes that queued target too; never apply an older target later.
    queuedConfiguration_.clear();
    return sendRequest(command);
}
void EngineClient::stop() { stopping_ = true; queuedConfiguration_.clear(); emit controlChanged(); }
void EngineClient::poll()
{
#ifdef Q_OS_UNIX
    ++ticks_;
    const qint64 now = clock_.elapsed();
    loopDelay_.add(qMax(Q_INT64_C(0), now - lastPollMs_ - 50) * 1000);
    lastPollMs_ = now;
    if (now - lastReportMs_ >= 5000) reportMetrics("periodic");
    if (!receiveTimer_.isActive()) drainIncoming();
    if (!pending_.isEmpty()) {
        if (++waiting_ >= 700 && !faulted_) {
            faulted_ = true; running_ = false;
            emit log(QString::fromUtf8("控制确认超时；不重发配置，正在停止本次任务。"));
            emit controlChanged(); emit failed();
        }
        return;
    }
    if (faulted_) return;
    if (remoteSession_.isEmpty()) sendRequest("hello");
    else if (stopping_) { if (!stopSent_) stopSent_ = sendRequest("stop"); }
    else if (!queuedConfiguration_.isEmpty()) {
        const QByteArray latest=queuedConfiguration_;
        if (sendRequest(latest)) queuedConfiguration_.clear();
    }
    else if (!watching_) sendRequest("watch " + QFile::encodeName(wavePath_));
    else if (ticks_ % 10 == 0) sendRequest("status");
#endif
}
void EngineClient::reportMetrics(const char *reason)
{
    lastReportMs_ = clock_.isValid() ? clock_.elapsed() : 0;
    emit log(QString("UI_RX reason=%1 received=%2 rejected=%3 sequence_gaps=%4 frame_gaps=%5 loop_delay_p95_us=%6 loop_delay_max_us=%7 handoff_overwritten=%8 handoff_high_water=%9 receiver_error=%10")
        .arg(QString::fromLatin1(reason)).arg(received_).arg(rejected_).arg(sequenceGaps_).arg(frameGaps_)
        .arg(loopDelay_.p95()).arg(loopDelay_.maximum).arg(overwritten_).arg(handoffHighWater_).arg(receiverError_));
}
void EngineClient::collectWave()
{
    if (!receiver_) return;
    drainIncoming(); // Apply pending control replies before exposing wave data.
    const QVector<EngineWaveBlock> blocks = receiver_->take(received_, rejected_, sequenceGaps_, frameGaps_,
                                                            overwritten_, handoffHighWater_, receiverError_);
    foreach (const EngineWaveBlock &block, blocks) deliver(block);
    if (receiverError_ && !faulted_) {
        faulted_ = true; emit log(QString("UI_RX receiver failed errno=%1").arg(receiverError_)); emit failed();
    }
}
void EngineClient::drainIncoming()
{
#ifdef Q_OS_UNIX
    if (controlFd_ < 0) return;
    if (controlNotifier_) controlNotifier_->setEnabled(false);
    char bytes[4096];
    for (int i = 0; i < 8; ++i) {
        const int n = int(::recv(controlFd_, bytes, sizeof(bytes), MSG_TRUNC));
        if (n < 0) break;
        if (n > 0 && n < int(sizeof(bytes))) control(QByteArray(bytes, n));
    }
    if (controlNotifier_) controlNotifier_->setEnabled(true);
#endif
}
void EngineClient::control(const QByteArray &bytes)
{
    EnginePacket packet;
    if (!packet.parse(bytes) || pending_.isEmpty() || packet.number("id") != pendingId_ ||
            (!remoteSession_.isEmpty() && packet.fields.value("session") != remoteSession_)) return;
    const QByteArray event = packet.fields.value("event"), command = pending_;
    if (remoteSession_.isEmpty()) {
        if (event != "hello" || packet.fields.value("ok") != "true" || packet.fields.value("session").isEmpty()) return;
        remoteSession_ = packet.fields.value("session");
        if (receiver_) receiver_->setSession(remoteSession_);
        emit log(QString::fromUtf8("引擎会话：") + QString::fromLatin1(remoteSession_));
    }
    pending_.clear();
    watching_ = watching_ || event == "watching";
    const bool wasRunning = running_;
    running_ = packet.fields.value("state") == "running";
    QString config = QString("%1 %2 %3").arg(packet.number("mode")).arg(packet.number("a")).arg(packet.number("b"));
    if (packet.number("mode") == 12 || packet.number("mode") == 13)
        config += QString(" %1 %2 %3").arg(packet.number("room")).arg(packet.number("distance_a")).arg(packet.number("distance_b"));
    if(packet.number("mode")==14) {
        config=QString("14 %1 %2 %3 %4 %5 %6 %7 %8 %9 %10 %11 %12 %13")
            .arg(packet.number("room")).arg(packet.number("motion_type")).arg(packet.number("motion_period"))
            .arg(packet.number("motion_radius")).arg(packet.number("motion_extent")).arg(packet.number("motion_offset"))
            .arg(packet.number("motion_near")).arg(packet.number("motion_far")).arg(packet.number("motion_bearing"))
            .arg(packet.number("motion_clockwise")).arg(packet.number("motion_paused")).arg(packet.number("motion_restart")).arg(packet.number("motion_eccentricity"));
        emit motionStatus(QString::fromUtf8("已确认：%1 · 处理相位 %2 / %3 秒")
            .arg(packet.number("motion_paused") ? QString::fromUtf8("运动暂停，声音继续") : QString::fromUtf8("运动中"))
            .arg(packet.number("motion_phase")/44100.0,0,'f',2).arg(packet.number("motion_period")/1000.0,0,'f',1));
    } else emit motionStatus(QString());
    if (!wasRunning && running_) {
        emit configurationApplied(config);
    }
    if (command.startsWith("set ") || command.startsWith("set-room ") || command.startsWith("set-motion ")) {
        if (event == "applied" && packet.fields.value("ok") == "true") {
            emit configurationApplied(config);
            emit log(QString::fromUtf8("配置已确认，首个生效采集块：") + QString::number(packet.number("applied_sequence")));
        } else {
            emit log(QString::fromUtf8("配置未生效：") + QString::fromLatin1(event));
            emit configurationRejected(QString::fromLatin1(event));
        }
    }
    const QByteArray state = packet.fields.value("state");
    RuntimeStatus snapshot;
    snapshot.running=running_;
    const char *keys[]={"elapsed_us","process_total_us","processed_frames","dropped","over_budget","capture_xruns","playback_xruns"};
    quint64 *targets[]={&snapshot.elapsedUs,&snapshot.processUs,&snapshot.frames,&snapshot.dropped,&snapshot.overBudget,&snapshot.captureXruns,&snapshot.playbackXruns};
    snapshot.countersValid=true;
    for(int i=0;i<7;++i){bool ok=false;const qint64 value=packet.number(keys[i],&ok);if(!ok||value<0)snapshot.countersValid=false;else *targets[i]=quint64(value);}
    bool leftOk=false,rightOk=false,framesOk=false;
    const qint64 left=packet.number("level_energy_l",&leftOk),right=packet.number("level_energy_r",&rightOk),frames=packet.number("level_frames",&framesOk);
    snapshot.levelValid=leftOk&&rightOk&&framesOk&&left>=0&&right>=0&&frames>0;
    if(snapshot.levelValid){snapshot.energyLeft=quint64(left);snapshot.energyRight=quint64(right);snapshot.levelFrames=quint64(frames);}
    RunRequest &r=snapshot.configuration;r.mode="audio";
    const int activeMode=int(packet.number("mode"));
    r.algorithm=activeMode==14?"motion":(activeMode==11||activeMode==13)?"dual":(activeMode==10||activeMode==12)?"spatial":activeMode==1?"swap":"passthrough";
    r.roomPreset=int(packet.number("room"));r.distanceA=int(packet.number("distance_a"));r.distanceB=int(packet.number("distance_b"));
    const int directionA=int(packet.number("a")),directionB=int(packet.number("b"));
    r.direction=r.sourceA=SoundDirection(directionA/360-90,directionA%360);r.sourceB=SoundDirection(directionB/360-90,directionB%360);
    if(activeMode==14){
        const char *motionKeys[]={"motion_type","motion_period","motion_radius","motion_extent","motion_offset","motion_near","motion_far","motion_bearing","motion_clockwise","motion_paused","motion_restart","motion_eccentricity"};
        int32_t *motionValues[]={&r.motion.trajectory,&r.motion.periodMs,&r.motion.radius,&r.motion.extent,&r.motion.offset,&r.motion.nearDistance,&r.motion.farDistance,&r.motion.bearing,&r.motion.clockwise,&r.motion.paused,&r.motion.restart,&r.motion.eccentricity};
        snapshot.motionValid=true;for(int i=0;i<12;++i){bool ok=false;const qint64 value=packet.number(motionKeys[i],&ok);if(!ok||value<0||value>2147483647)snapshot.motionValid=false;else *motionValues[i]=int32_t(value);}
        bool ok=false;const qint64 phase=packet.number("motion_phase",&ok);
        snapshot.motionValid=snapshot.motionValid&&motion_valid(&r.motion)&&ok&&phase>=0&&phase<motion_period_frames(&r.motion);
        if(snapshot.motionValid)snapshot.phase=quint32(phase);
    }
    emit runtimeStatus(snapshot);
    emit stateChanged(state == "running" ? QString::fromUtf8("引擎已确认运行") :
        state == "starting" ? QString::fromUtf8("引擎初始化中") :
        state == "stopping" ? QString::fromUtf8("引擎正在停止并排空音频") :
        state == "stopped" ? QString::fromUtf8("引擎已停止") : QString::fromUtf8("引擎失败，请查看日志"));
    if (event == "status") emit log(QString("ENGINE_STATUS mode=%1 a=%2 b=%3 processed=%4 dropped=%5 max_us=%6 wave_dropped=%7 room=%8 distance_a=%9 distance_b=%10 transition=%11 clipped_samples=%12")
        .arg(packet.number("mode")).arg(packet.number("a")).arg(packet.number("b")).arg(packet.number("processed"))
        .arg(packet.number("dropped")).arg(packet.number("process_max_us")).arg(packet.number("wave_dropped"))
        .arg(packet.number("room")).arg(packet.number("distance_a")).arg(packet.number("distance_b"))
        .arg(packet.number("transition")).arg(packet.number("clipped_samples")));
    emit controlChanged();
}
void EngineClient::wave(const QByteArray &bytes)
{
    EngineWaveBlock block;
    if (!decodeWave(bytes, remoteSession_, lastSequence_, lastFrame_, block)) { ++rejected_; return; }
    ++received_;
    if (lastSequence_ >= 0) sequenceGaps_ += quint64(block.sequence - lastSequence_ - 1);
    if (lastFrame_ >= 0) frameGaps_ += quint64(block.frame - lastFrame_);
    lastSequence_ = block.sequence; lastFrame_ = block.frame + block.frames;
    deliver(block);
}
void EngineClient::deliver(const EngineWaveBlock &block)
{
    const int count = block.pcm.size() / 4;
    for (int stream = 0; stream < 2; ++stream) {
        PcmChunk chunk; chunk.sessionId = localSession_; chunk.stream = stream;
        chunk.firstFrame = block.frame; chunk.frameStep = 16; chunk.frameCount = block.frames;
        chunk.samples.resize(count*2);
        for (int i = 0; i < count; ++i) {
            chunk.samples[i*2] = block.pcm[i*4+stream*2];
            chunk.samples[i*2+1] = block.pcm[i*4+stream*2+1];
        }
        emit waveformReady(chunk);
    }
}
