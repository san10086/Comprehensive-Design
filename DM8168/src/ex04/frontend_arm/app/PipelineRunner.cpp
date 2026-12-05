#include "PipelineRunner.h"
#include <QDir>
#include <QFileInfo>
#include <QFile>
#ifdef Q_OS_UNIX
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif

PipelineRunner::PipelineRunner(QObject *parent)
    : QObject(parent), stage_(Idle), stopped_(false), blocked_(false),
      hostSucceeded_(false), cleanupSucceeded_(false), uncertain_(false), signalSent_(false),
      hostReady_(false), lockFd_(-1), rpe_(false), ownsRpeLock_(false)
{
    timer_.setSingleShot(true);
    connect(&process_, SIGNAL(readyReadStandardOutput()), this, SLOT(readOutput()));
    connect(&process_, SIGNAL(readyReadStandardError()), this, SLOT(readOutput()));
    connect(&process_, SIGNAL(started()), this, SLOT(processStarted()));
    connect(&process_, SIGNAL(finished(int,QProcess::ExitStatus)),
            this, SLOT(processFinished(int,QProcess::ExitStatus)));
    connect(&process_, SIGNAL(errorOccurred(QProcess::ProcessError)),
            this, SLOT(processError(QProcess::ProcessError)));
    connect(&timer_, SIGNAL(timeout()), this, SLOT(stageTimeout()));
}

bool PipelineRunner::start(const QString &directory, const RunRequest &request)
{
    if (isBusy() || blocked_) return false;
    rpe_ = false; playbackPath_.clear();
    return begin(directory, request);
}

bool PipelineRunner::startRpe(const QString &directory, const RunRequest &request, const QString &socket)
{
    if (isBusy() || blocked_) return false;
    rpe_ = true; engineSocket_ = socket; playbackPath_.clear();
    const bool started = begin(directory, request);
    if (!started) playbackPath_.clear();
    return started;
}

bool PipelineRunner::play(const QString &directory, const QString &path)
{
    if (isBusy() || blocked_ || !QFileInfo(path).isReadable()) return false;
    playbackPath_ = QFileInfo(path).absoluteFilePath();
    RunRequest request; request.mode = "record"; request.outputWav = path;
    // Reuse the audio lock and process completion path; playback never loads DSP.
    rpe_ = true;
    const bool started = begin(directory, request);
    if (!started) playbackPath_.clear();
    return started;
}

bool PipelineRunner::begin(const QString &directory, const RunRequest &request)
{
    if (isBusy() || blocked_) {
        emit log(QString::fromUtf8("已有任务或 DSP 状态待检查，不能重复启动。"));
        return false;
    }
    const QString error = request.validate();
    if (!error.isEmpty()) {
        emit log(error);
        return false;
    }
    // Validate before Loading starts firmware. The backend alone maps PCM;
    // child processes inherit the same environment for record and realtime.
    if (playbackPath_.isEmpty() && (request.mode == "audio" || request.mode == "record")) {
        foreach (const QString &entry, QProcess::systemEnvironment()) {
            if (entry.startsWith("EX04_CAPTURE_SWAP=")) {
                const QString value = entry.mid(QString("EX04_CAPTURE_SWAP=").size());
                if (value != "0" && value != "1") {
                    emit log(QString::fromUtf8("EX04_CAPTURE_SWAP 必须为 0 或 1；尚未启动音频或 DSP。"));
                    return false;
                }
            }
        }
    }
    if (directory.trimmed().isEmpty()) {
        emit log(QString::fromUtf8("请选择业务目录。"));
        return false;
    }
    directory_ = QDir(directory).absolutePath();
    QStringList files;
    if (playbackPath_.isEmpty()) files << (rpe_ ? "app_host_rpe" : "app_host");
    if (request.mode != "record") {
        if (rpe_) files << "dm81xx_c6xdsp_release.xe674";
        else files << "slaveloader" << "server_dsp.xe674";
    }
    foreach (const QString &name, files) {
        const QFileInfo info(QDir(directory_).filePath(name));
        if (!info.isFile() || !info.isReadable() ||
                (!name.endsWith(".xe674") && !info.isExecutable())) {
            emit log(QString::fromUtf8("文件缺失或权限不正确：") + info.absoluteFilePath());
            return false;
        }
    }
#ifdef Q_OS_UNIX
    const QByteArray lockPath = QFile::encodeName(QDir(QDir::tempPath()).filePath("ex04-qt-audio.lock"));
    lockFd_ = ::open(lockPath.constData(), O_CREAT | O_RDWR, 0600);
    if (lockFd_ < 0 || ::flock(lockFd_, LOCK_EX | LOCK_NB) < 0) {
        if (lockFd_ >= 0)
            ::close(lockFd_);
        lockFd_ = -1;
        emit log(QString::fromUtf8("无法取得音频任务锁，可能有另一个板端界面正在运行任务。"));
        return false;
    }
    // Child processes must not inherit ownership of the GUI's file lock.
    ::fcntl(lockFd_, F_SETFD, FD_CLOEXEC);
#endif
    if (rpe_ && request.mode != "record") {
        if (!QDir(directory_).mkdir(".rpe-run.lock")) {
            emit log(QString::fromUtf8("RPE 正在使用或固件状态待检查：.rpe-run.lock"));
#ifdef Q_OS_UNIX
            if (lockFd_ >= 0) ::close(lockFd_);
#endif
            lockFd_ = -1; return false;
        }
        ownsRpeLock_ = true;
    }
    request_ = request;
    stopped_ = false;
    uncertain_ = false;
    signalSent_ = false;
    hostReady_ = false;
    readyBuffer_.clear();
    hostSucceeded_ = false;
    cleanupSucceeded_ = request.mode == "record";
    launch(!playbackPath_.isEmpty() ? Playing : (request.mode == "record" ? Running : Loading));
    return true;
}

void PipelineRunner::launch(Stage stage)
{
    stage_ = stage;
    process_.setWorkingDirectory(directory_);
    QString program;
    QStringList args;
    if (stage == Playing) {
        program = "aplay";
        args << "--" << playbackPath_;
        emit stateChanged(QString::fromUtf8("试听中"));
    } else if (stage == Running) {
        program = rpe_ ? "app_host_rpe" : "app_host";
        args = rpe_ ? request_.rpeArguments(engineSocket_) : request_.arguments();
        emit stateChanged(QString::fromUtf8("等待音频后端就绪"));
    } else if (rpe_) {
        program = "firmware_loader";
        args << "0" << QDir(directory_).filePath("dm81xx_c6xdsp_release.xe674")
             << (stage == Loading ? "start" : "stop");
        emit stateChanged(stage == Loading ? QString::fromUtf8("启动 RPE DSP") : QString::fromUtf8("关闭 RPE DSP"));
    } else {
        program = "slaveloader";
        args << (stage == Loading ? "startup" : "shutdown") << "DSP";
        if (stage == Loading)
            args << "server_dsp.xe674";
        emit stateChanged(stage == Loading ? QString::fromUtf8("启动 DSP")
                                          : QString::fromUtf8("关闭 DSP"));
    }
    emit log(QString("[%1] %2 %3").arg(directory_, program, args.join(" ")));
#ifdef Q_OS_LINUX
    emit log(QString("AUDIO_SPAWN backend=EX04_POSIX_SPAWN_V1 method=posix_spawn_usevfork program=%1").arg(program));
#endif
    // A display string only. Paths/parameters are separate argv entries.
    process_.start((program == "aplay" || program == "firmware_loader") ? program : QDir(directory_).filePath(program), args);
    if (stage != Running && stage != Playing)
        timer_.start(30000);
}

void PipelineRunner::readOutput()
{
    const QByteArray out = process_.readAllStandardOutput();
    const QByteArray err = process_.readAllStandardError();
    if (!out.isEmpty())
        emit log(QString::fromLocal8Bit(out.constData(), out.size()));
    if (!err.isEmpty())
        emit log(QString::fromLocal8Bit(err.constData(), err.size()));
    if (stage_ == Running && !hostReady_) {
        readyBuffer_ += out;
        if (readyBuffer_.contains("main: control ready\n") ||
                (rpe_ && readyBuffer_.contains("ENGINE_START session="))) {
            hostReady_ = true;
            emit hostReady();
            if (request_.mode != "audio") emit stateChanged(QString::fromUtf8("运行中"));
            if (stopped_ && process_.state() == QProcess::Running)
                signalHost();
        }
        readyBuffer_ = readyBuffer_.right(128);
    }
}

void PipelineRunner::processStarted()
{
    emit log(QString("AUDIO_CHILD_STARTED pid=%1 stage=%2").arg(process_.processId()).arg(int(stage_)));
    if (stage_ == Running && stopped_ && hostReady_)
        signalHost();
}

void PipelineRunner::processFinished(int code, QProcess::ExitStatus status)
{
    readOutput();
    timer_.stop();
    emit log(QString::fromUtf8("阶段退出：code=%1，normal=%2").arg(code).arg(status == QProcess::NormalExit));
    advance(code, status == QProcess::NormalExit);
}

void PipelineRunner::processError(QProcess::ProcessError error)
{
    emit log(QString::fromUtf8("进程错误：") + process_.errorString());
    if (error == QProcess::FailedToStart) {
        timer_.stop();
        // QProcess is still tearing down its failed launch here. Reusing it
        // synchronously can close the new loader's descriptors in Qt5.
        QTimer::singleShot(0, this, SLOT(processFailedToStart()));
    }
    // Crashed is followed by finished(); only that signal advances the lifecycle.
}

void PipelineRunner::processFailedToStart()
{
    advance(-1, false);
}

void PipelineRunner::advance(int code, bool normal)
{
    const bool ok = normal && code == 0;
    if (stage_ == Loading) {
        if (!ok) {
            // A failed loader may already have changed hardware state.
            if (rpe_) { uncertain_ = true; launch(Unloading); }
            else { blocked_ = true; finish(); }
        } else if (stopped_)
            launch(Unloading);
        else
            launch(Running);
    } else if (stage_ == Playing) {
        hostSucceeded_ = ok || stopped_;
        finish();
    } else if (stage_ == Running) {
        hostSucceeded_ = ok;
        if (!normal || !ok)
            uncertain_ = true;
        if (request_.mode == "record")
            finish();
        else
            launch(Unloading);
    } else if (stage_ == Unloading) {
        cleanupSucceeded_ = ok;
        blocked_ = !ok || (!rpe_ && uncertain_);
        finish();
    }
}

void PipelineRunner::finish()
{
    stage_ = Idle;
    if (ownsRpeLock_ && cleanupSucceeded_) {
        QDir(directory_).rmdir(".rpe-run.lock"); ownsRpeLock_ = false;
    }
    playbackPath_.clear();
#ifdef Q_OS_UNIX
    if (lockFd_ >= 0) {
        ::close(lockFd_);
        lockFd_ = -1;
    }
#endif
    const bool ok = hostSucceeded_ && cleanupSucceeded_ && !blocked_ && !stopped_ && !uncertain_;
    QString summary;
    if (blocked_)
        summary = QString::fromUtf8("任务异常，需检查日志及 DSP 状态后重启界面。");
    else if (stopped_ && !uncertain_ && cleanupSucceeded_)
        summary = QString::fromUtf8("已停止并完成清理。");
    else if (ok)
        summary = QString::fromUtf8("任务成功，清理完成。");
    else
        summary = QString::fromUtf8("任务失败，请查看日志。");
    emit stateChanged(summary);
    emit finished(ok, summary);
}

void PipelineRunner::stop()
{
    if (!isBusy() || stopped_)
        return;
    stopped_ = true;
    emit stateChanged(QString::fromUtf8("正在停止，等待进程清理"));
    if (stage_ == Playing) { process_.terminate(); timer_.start(30000); }
    if (stage_ == Running) {
        if (process_.state() == QProcess::Running && hostReady_)
            signalHost();
        else
            emit log(QString::fromUtf8("等待 host 就绪通知；请确保已部署本次更新的 app_host。"));
        timer_.start(30000);
    }
    // Let an in-flight loader finish. A successful startup is followed by shutdown.
}

void PipelineRunner::signalHost()
{
    if (signalSent_)
        return;
    signalSent_ = true;
#ifdef Q_OS_UNIX
    const pid_t pid = static_cast<pid_t>(process_.processId());
    if (pid > 0 && ::kill(pid, SIGINT) == 0)
        emit log(QString::fromUtf8("已向当前 host 发送 SIGINT，等待安全退出。"));
    else
        emit log(QString::fromUtf8("发送 SIGINT 失败：") + QString::fromLocal8Bit(strerror(errno)));
#else
    emit log(QString::fromUtf8("停止操作仅支持 Linux/Unix。"));
#endif
}

void PipelineRunner::stageTimeout()
{
    // Do not kill a loader or host while it owns DSP/IPC resources.
    emit stateChanged(QString::fromUtf8("等待超时，任务仍未退出，请保留日志检查板端"));
    emit log(QString::fromUtf8("已等待 30 秒；界面继续响应，不自动强杀或重载 DSP。"));
}
