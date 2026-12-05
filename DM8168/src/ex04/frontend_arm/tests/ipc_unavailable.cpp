// Windows UI-test adapter. Does not simulate a successful IPC session.
#include "IpcSession.h"
IpcReader::IpcReader(int id, const Ex04IpcMessage *message, QObject *parent)
    : QThread(parent), stop_(true), semId_(id), message_(message) {}
void IpcReader::stopReading() {}
bool IpcReader::stopping() { return true; }
void IpcReader::run() {}
IpcSession::IpcSession(QObject *parent)
    : QObject(parent), reader_(0), semId_(-1), shmId_(-1), shared_(0), busy_(false),
      stopping_(false), failed_(false), peerDone_(true), readerDone_(true), received_(0) {}
IpcSession::~IpcSession() {}
bool IpcSession::start(bool, const QString &)
{ emit log("System V IPC unavailable in Windows UI checks"); return false; }
void IpcSession::stop() {}
void IpcSession::readOutput() {}
void IpcSession::peerFinished(int, QProcess::ExitStatus) {}
void IpcSession::peerError(QProcess::ProcessError) {}
void IpcSession::readerFinished() {}
void IpcSession::readerFailed(const QString &) {}
void IpcSession::gotMessage(unsigned int, const QString &) {}
void IpcSession::peerTimeout() {}
void IpcSession::cleanup() {}
void IpcSession::complete() {}
