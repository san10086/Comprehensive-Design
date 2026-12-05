#ifndef EX04_AUDIO_PROCESS_H
#define EX04_AUDIO_PROCESS_H
#include <QObject>
#include <QProcess>
#include <QTimer>

class QSocketNotifier;

// The Linux audio launcher avoids forking the fully populated Qt heap.
// Other platforms retain QProcess for desktop UI use.
class AudioProcess : public QObject
{
    Q_OBJECT
public:
    explicit AudioProcess(QObject *parent = 0);
    ~AudioProcess();
    void setWorkingDirectory(const QString &directory);
    void start(const QString &program, const QStringList &arguments);
    QProcess::ProcessState state() const;
    qint64 processId() const;
    QString errorString() const;
    QByteArray readAllStandardOutput();
    QByteArray readAllStandardError();
    void terminate();
signals:
    void started();
    void readyReadStandardOutput();
    void readyReadStandardError();
    void errorOccurred(QProcess::ProcessError error);
    void finished(int code, QProcess::ExitStatus status);
private slots:
    void pollChild();
    void readOutput();
    void readError();
    void notifyStarted();
    void notifyStartFailure();
private:
#ifdef Q_OS_LINUX
    void closePipes();
    bool collect(int fd, QByteArray &buffer);
    QString directory_, error_;
    QByteArray output_, errors_;
    qint64 pid_;
    int outputFd_, errorFd_;
    QSocketNotifier *outputNotifier_, *errorNotifier_;
    QTimer pollTimer_;
#else
    QProcess process_;
#endif
};
#endif
