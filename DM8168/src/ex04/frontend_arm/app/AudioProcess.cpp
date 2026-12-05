#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "AudioProcess.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSocketNotifier>
#include <QVector>

#ifdef Q_OS_LINUX
#include <errno.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#ifndef POSIX_SPAWN_USEVFORK
#error "Linux audio launcher requires GNU POSIX_SPAWN_USEVFORK in the target spawn.h"
#endif
extern char **environ;

static int audioPipe(int fds[2])
{
    if (::pipe(fds) < 0) return errno;
    int failure = 0;
    for (int i = 0; i < 2 && !failure; ++i) {
        // dup2/open actions below must not overwrite a pipe occupying fd 0..2.
        if (fds[i] <= 2) {
            const int replacement = ::fcntl(fds[i], F_DUPFD, 3);
            if (replacement < 0) { failure = errno; break; }
            ::close(fds[i]); fds[i] = replacement;
        }
        if (::fcntl(fds[i], F_SETFD, FD_CLOEXEC) < 0) failure = errno;
    }
    if (!failure) {
        const int flags = ::fcntl(fds[0], F_GETFL);
        if (flags < 0 || ::fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) < 0) failure = errno;
    }
    if (failure) { ::close(fds[0]); ::close(fds[1]); fds[0] = fds[1] = -1; }
    return failure;
}

static QString audioExecutable(const QString &program, const QString &directory)
{
    if (program.contains('/')) return QDir(directory).absoluteFilePath(program);
    const QStringList paths = QString::fromLocal8Bit(qgetenv("PATH")).split(':');
    foreach (const QString &entry, paths) {
        const QString base = entry.isEmpty() ? directory : QDir(directory).absoluteFilePath(entry);
        const QFileInfo candidate(QDir(base).filePath(program));
        if (candidate.isFile() && candidate.isExecutable()) return candidate.absoluteFilePath();
    }
    return QString();
}
#endif

AudioProcess::AudioProcess(QObject *parent) : QObject(parent)
#ifdef Q_OS_LINUX
    , pid_(0), outputFd_(-1), errorFd_(-1), outputNotifier_(0), errorNotifier_(0)
#endif
{
#ifdef Q_OS_LINUX
    pollTimer_.setInterval(20);
    connect(&pollTimer_, SIGNAL(timeout()), this, SLOT(pollChild()));
#else
    connect(&process_, SIGNAL(started()), this, SIGNAL(started()));
    connect(&process_, SIGNAL(readyReadStandardOutput()), this, SIGNAL(readyReadStandardOutput()));
    connect(&process_, SIGNAL(readyReadStandardError()), this, SIGNAL(readyReadStandardError()));
    connect(&process_, SIGNAL(finished(int,QProcess::ExitStatus)), this, SIGNAL(finished(int,QProcess::ExitStatus)));
#if QT_VERSION >= 0x050600
    connect(&process_, SIGNAL(errorOccurred(QProcess::ProcessError)), this, SIGNAL(errorOccurred(QProcess::ProcessError)));
#else
    connect(&process_, SIGNAL(error(QProcess::ProcessError)), this, SIGNAL(errorOccurred(QProcess::ProcessError)));
#endif
#endif
}

AudioProcess::~AudioProcess()
{
#ifdef Q_OS_LINUX
    pollTimer_.stop();
    if (pid_) qWarning("AudioProcess destroyed with a live child; no force-kill sent");
    closePipes();
#endif
}

void AudioProcess::setWorkingDirectory(const QString &directory)
{
#ifdef Q_OS_LINUX
    directory_ = QDir(directory).absolutePath();
#else
    process_.setWorkingDirectory(directory);
#endif
}

void AudioProcess::start(const QString &program, const QStringList &arguments)
{
#ifdef Q_OS_LINUX
    if (pid_) return;
    error_.clear(); output_.clear(); errors_.clear();
    const QString executable = audioExecutable(program, directory_);
    if (executable.isEmpty() || !QFileInfo(executable).isExecutable()) {
        error_ = QString::fromUtf8("Executable not found: ") + program;
        QTimer::singleShot(0, this, SLOT(notifyStartFailure())); return;
    }
    // New toolchain libcs version posix_spawn at GLIBC_2.15. Resolve the target
    // runtime's default symbol so this Qt update can still run with old EZSDK libc.
    typedef int (*SpawnFunction)(pid_t *, const char *, const posix_spawn_file_actions_t *,
        const posix_spawnattr_t *, char *const [], char *const []);
    dlerror();
    const SpawnFunction spawn = reinterpret_cast<SpawnFunction>(dlsym(RTLD_DEFAULT, "posix_spawn"));
    if (!spawn) {
        const char *reason = dlerror();
        error_ = QString::fromUtf8("Runtime posix_spawn unavailable: ") +
            QString::fromLocal8Bit(reason ? reason : "symbol missing");
        QTimer::singleShot(0, this, SLOT(notifyStartFailure())); return;
    }
    int out[2] = {-1,-1}, err[2] = {-1,-1};
    int rc = audioPipe(out);
    if (!rc) rc = audioPipe(err);
    if (rc) {
        if (out[0] >= 0) { ::close(out[0]); ::close(out[1]); }
        error_ = QString::fromLocal8Bit(strerror(rc));
        QTimer::singleShot(0, this, SLOT(notifyStartFailure())); return;
    }
    // Fixed shell text implements cwd on the old libc, which has no addchdir.
    // All paths and arguments stay separate argv elements; none are shell code.
    QList<QByteArray> values;
    values << "/bin/sh" << "-c" << "cd \"$1\" || exit 125; shift; exec \"$@\""
           << "ex04-audio-spawn" << QFile::encodeName(directory_) << QFile::encodeName(executable);
    foreach (const QString &argument, arguments) values << QFile::encodeName(argument);
    QVector<char *> argv;
    for (int i = 0; i < values.size(); ++i) argv.append(values[i].data());
    argv.append(static_cast<char *>(0));
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    const int actionsInit = posix_spawn_file_actions_init(&actions);
    const int attributesInit = posix_spawnattr_init(&attributes);
    rc = actionsInit ? actionsInit : attributesInit;
    if (!rc) rc = posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, out[1], 1);
    if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, err[1], 2);
    for (int i = 0; i < 2 && !rc; ++i) {
        rc = posix_spawn_file_actions_addclose(&actions, out[i]);
        if (!rc) rc = posix_spawn_file_actions_addclose(&actions, err[i]);
    }
    sigset_t mask, defaults;
    sigemptyset(&mask); sigemptyset(&defaults);
    sigaddset(&defaults, SIGINT); sigaddset(&defaults, SIGTERM); sigaddset(&defaults, SIGPIPE);
    if (!rc) rc = posix_spawnattr_setsigmask(&attributes, &mask);
    if (!rc) rc = posix_spawnattr_setsigdefault(&attributes, &defaults);
    if (!rc) rc = posix_spawnattr_setflags(&attributes,
        POSIX_SPAWN_USEVFORK | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t child = 0;
    if (!rc) rc = spawn(&child, "/bin/sh", &actions, &attributes, argv.data(), environ);
    if (!actionsInit) posix_spawn_file_actions_destroy(&actions);
    if (!attributesInit) posix_spawnattr_destroy(&attributes);
    ::close(out[1]); ::close(err[1]);
    if (rc) {
        ::close(out[0]); ::close(err[0]);
        error_ = QString::fromLocal8Bit(strerror(rc));
        QTimer::singleShot(0, this, SLOT(notifyStartFailure())); return;
    }
    pid_ = child; outputFd_ = out[0]; errorFd_ = err[0];
    outputNotifier_ = new QSocketNotifier(outputFd_, QSocketNotifier::Read, this);
    errorNotifier_ = new QSocketNotifier(errorFd_, QSocketNotifier::Read, this);
    connect(outputNotifier_, SIGNAL(activated(int)), this, SLOT(readOutput()));
    connect(errorNotifier_, SIGNAL(activated(int)), this, SLOT(readError()));
    pollTimer_.start();
    QTimer::singleShot(0, this, SLOT(notifyStarted()));
#else
    process_.start(program, arguments);
#endif
}

QProcess::ProcessState AudioProcess::state() const
{
#ifdef Q_OS_LINUX
    return pid_ ? QProcess::Running : QProcess::NotRunning;
#else
    return process_.state();
#endif
}
qint64 AudioProcess::processId() const
{
#ifdef Q_OS_LINUX
    return pid_;
#elif QT_VERSION >= 0x050300
    return process_.processId();
#else
    return qint64(process_.pid());
#endif
}
QString AudioProcess::errorString() const
{
#ifdef Q_OS_LINUX
    return error_;
#else
    return process_.errorString();
#endif
}
QByteArray AudioProcess::readAllStandardOutput()
{
#ifdef Q_OS_LINUX
    const QByteArray value = output_; output_.clear(); return value;
#else
    return process_.readAllStandardOutput();
#endif
}
QByteArray AudioProcess::readAllStandardError()
{
#ifdef Q_OS_LINUX
    const QByteArray value = errors_; errors_.clear(); return value;
#else
    return process_.readAllStandardError();
#endif
}
void AudioProcess::terminate()
{
#ifdef Q_OS_LINUX
    if (pid_) ::kill(pid_t(pid_), SIGTERM);
#else
    process_.terminate();
#endif
}

#ifdef Q_OS_LINUX
bool AudioProcess::collect(int fd, QByteArray &buffer)
{
    // Bound each notification, including a child flooding its diagnostic pipe.
    char bytes[4096];
    for (int total = 0; fd >= 0 && total < 65536 && buffer.size() < 65536;) {
        const ssize_t n = ::read(fd, bytes, qMin(int(sizeof(bytes)), 65536-buffer.size()));
        if (n > 0) { buffer.append(bytes, int(n)); total += int(n); }
        else if (n < 0 && errno == EINTR) continue;
        else return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
    }
    return true;
}
void AudioProcess::closePipes()
{
    delete outputNotifier_; outputNotifier_ = 0;
    delete errorNotifier_; errorNotifier_ = 0;
    if (outputFd_ >= 0) ::close(outputFd_);
    if (errorFd_ >= 0) ::close(errorFd_);
    outputFd_ = errorFd_ = -1;
}
#endif
void AudioProcess::readOutput()
{
#ifdef Q_OS_LINUX
    if (!collect(outputFd_, output_) && outputNotifier_) outputNotifier_->setEnabled(false);
    if (!output_.isEmpty()) emit readyReadStandardOutput();
#endif
}
void AudioProcess::readError()
{
#ifdef Q_OS_LINUX
    if (!collect(errorFd_, errors_) && errorNotifier_) errorNotifier_->setEnabled(false);
    if (!errors_.isEmpty()) emit readyReadStandardError();
#endif
}
void AudioProcess::notifyStarted()
{
#ifdef Q_OS_LINUX
    if (pid_) emit started();
#endif
}
void AudioProcess::notifyStartFailure() { emit errorOccurred(QProcess::FailedToStart); }
void AudioProcess::pollChild()
{
#ifdef Q_OS_LINUX
    if (!pid_) return;
    int status = 0;
    const pid_t result = ::waitpid(pid_t(pid_), &status, WNOHANG);
    if (!result || (result < 0 && errno == EINTR)) return;
    const int waitError = result < 0 ? errno : 0;
    pollTimer_.stop();
    // waitpid reaped the PID: callbacks must not signal a potentially reused PID.
    pid_ = 0;
    readOutput(); readError(); closePipes();
    // Release all previous-child state before finished() can launch the next stage.
    if (waitError || WIFSIGNALED(status)) {
        const int code = waitError ? -1 : WTERMSIG(status);
        error_ = waitError ? QString::fromLocal8Bit(strerror(waitError)) :
            QString("Child terminated by signal %1").arg(code);
        emit errorOccurred(QProcess::Crashed);
        emit finished(code, QProcess::CrashExit);
    } else emit finished(WEXITSTATUS(status), QProcess::NormalExit);
#endif
}
