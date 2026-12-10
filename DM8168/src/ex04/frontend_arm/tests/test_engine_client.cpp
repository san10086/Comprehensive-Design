#include <QtTest/QtTest>
#include <QSignalSpy>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include "EngineClient.h"
#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#endif

class EngineClientTest : public QObject
{
    Q_OBJECT
    QByteArray wave(const QByteArray &session, qint64 sequence, qint64 frame, int frames = 17)
    {
        return "{\"v\":1,\"session\":\"" + session + "\",\"sequence\":" + QByteArray::number(sequence) +
                ",\"frame\":" + QByteArray::number(frame) + ",\"epoch\":0,\"frames\":" + QByteArray::number(frames) +
                ",\"rate\":44100,\"step\":16,\"count\":2,\"pcm\":[-32768,32767,100,-100,20,30,40,50]}";
    }
private slots:
    void initTestCase() { qRegisterMetaType<PcmChunk>("PcmChunk"); }
    void packetValidation()
    {
        EnginePacket p;
        QVERIFY(p.parse(wave("123-45", 1, 0)));
        QCOMPARE(p.pcm.size(), 8); QCOMPARE(p.pcm[0], qint16(-32768));
        QVERIFY(!p.parse("{\"v\":1,\"v\":1}"));
        QVERIFY(!p.parse("{\"v\":1,}"));
        QVERIFY(!p.parse("{\"v\":1}junk"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[32768]}"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[1,,2]}"));
        QVERIFY(!p.parse(QByteArray(4096, 'x')));
        QByteArray nul("{\"v\":1}"); nul.append('\0'); QVERIFY(!p.parse(nul));
    }
    void runtimeSnapshotComesFromAcknowledgedControlPacket()
    {
        EngineClient c;c.running_=true;c.remoteSession_="runtime-session";
        QSignalSpy snapshots(&c,SIGNAL(runtimeStatus(RuntimeStatus)));
        c.pending_="status";c.pendingId_=1;
        c.control("{\"v\":1,\"session\":\"runtime-session\",\"id\":1,\"ok\":true,\"event\":\"status\",\"state\":\"running\",\"mode\":0,\"elapsed_us\":1000000,\"process_total_us\":300000,\"processed_frames\":44100,\"dropped\":2,\"over_budget\":3,\"capture_xruns\":4,\"playback_xruns\":5,\"level_energy_l\":400,\"level_energy_r\":100,\"level_frames\":11025}");
        QCOMPARE(snapshots.size(),1);RuntimeStatus s=qvariant_cast<RuntimeStatus>(snapshots.last().first());
        QVERIFY(s.running&&s.countersValid&&s.levelValid&&!s.motionValid);QCOMPARE(s.frames,quint64(44100));QCOMPARE(s.dropped,quint64(2));QCOMPARE(s.energyLeft,quint64(400));
        c.pending_="status";c.pendingId_=2;
        c.control("{\"v\":1,\"session\":\"runtime-session\",\"id\":2,\"ok\":true,\"event\":\"status\",\"state\":\"running\",\"mode\":0}");
        QCOMPARE(snapshots.size(),2);s=qvariant_cast<RuntimeStatus>(snapshots.last().first());QVERIFY(!s.countersValid&&!s.levelValid);
        c.pending_="status";c.pendingId_=3;
        c.control("{\"v\":1,\"session\":\"stale-session\",\"id\":3,\"ok\":true,\"event\":\"status\",\"state\":\"running\",\"mode\":0}");
        QCOMPARE(snapshots.size(),2);
    }
    void engineArguments()
    {
        RunRequest r; r.mode = "audio"; r.algorithm = "spatial"; r.direction = SoundDirection(40,45);
        QCOMPARE(r.engineConfiguration(), QString("12 46845 -1 1 10 10"));
        QCOMPARE(r.rpeArguments("/tmp/example"), QStringList() << "DSP" << "engine" << "--socket" << "/tmp/example"
                 << "--seconds" << "5" << "--mode" << "12" << "--a" << "46845"
                 << "--room" << "1" << "--distance-a" << "10" << "--distance-b" << "10");
        r.algorithm = "dual"; r.sourceA = SoundDirection(40,45); r.sourceB = SoundDirection(60,250);
        QCOMPARE(r.engineConfiguration(), QString("13 46845 54250 1 10 10"));
        r.algorithm = "orbit"; QVERIFY(!r.validate().isEmpty());
        r.algorithm = "speed2"; QVERIFY(!r.validate().isEmpty());
        r.mode = "file"; r.inputWav = "space ; $(literal).wav";
        QCOMPARE(r.rpeArguments(), r.arguments());
    }
    void fixedThreeDimensionalArgumentsAndAcknowledgement()
    {
        for(int type=4;type<=5;++type) {
            RunRequest r; r.mode="audio"; r.algorithm="motion"; r.motion.trajectory=type;
            QVERIFY(r.validate(false).isEmpty());
            const QString expected=QString("14 1 %1 12000 20 40 15 10 60 0 1 0 0 0").arg(type);
            QCOMPARE(r.engineConfiguration(),expected);
            const QStringList args=r.rpeArguments("/tmp/example");
            QCOMPARE(args.value(args.indexOf("--trajectory")+1),QString::number(type));
            EngineClient c; c.running_=true; c.remoteSession_="fixed-session"; c.pending_="status";
            QVERIFY(c.configure(r));
            QCOMPARE(c.queuedConfiguration_,("set-motion "+expected.section(' ',1)).toLatin1());
            QSignalSpy applied(&c,SIGNAL(configurationApplied(QString)));
            c.pending_=c.queuedConfiguration_; c.pendingId_=9;
            c.control((QByteArray("{\"v\":1,\"session\":\"fixed-session\",\"id\":9,\"ok\":true,\"event\":\"applied\",\"state\":\"running\","
                      "\"mode\":14,\"room\":1,\"motion_type\":")+QByteArray::number(type)+
                      ",\"motion_period\":12000,\"motion_radius\":20,\"motion_extent\":40,\"motion_offset\":15,"
                      "\"motion_near\":10,\"motion_far\":60,\"motion_bearing\":0,\"motion_clockwise\":1,"
                      "\"motion_paused\":0,\"motion_restart\":0,\"motion_eccentricity\":0,\"applied_sequence\":42}").constData());
            QCOMPARE(applied.size(),1); QCOMPARE(applied.first().first().toString(),expected);
        }
    }
    void eccentricMotionConfigurationAndAcknowledgement()
    {
        RunRequest r; r.mode="audio"; r.algorithm="motion";
        r.motion.radius=30; r.motion.eccentricity=10;
        QVERIFY(r.validate(false).isEmpty());
        QCOMPARE(r.engineConfiguration(),QString("14 1 1 12000 30 40 15 10 60 0 1 0 0 10"));
        const QStringList args=r.rpeArguments("/tmp/example");
        QCOMPARE(args.value(args.indexOf("--eccentricity-tenths")+1),QString("10"));
        EngineClient c; c.running_=true; c.remoteSession_="motion-session"; c.pending_="status";
        QVERIFY(c.configure(r));
        QCOMPARE(c.queuedConfiguration_,QByteArray("set-motion 1 1 12000 30 40 15 10 60 0 1 0 0 10"));
        QSignalSpy applied(&c,SIGNAL(configurationApplied(QString)));
        c.pending_=c.queuedConfiguration_; c.pendingId_=7;
        c.control("{\"v\":1,\"session\":\"motion-session\",\"id\":7,\"ok\":true,\"event\":\"applied\",\"state\":\"running\","
                  "\"mode\":14,\"room\":1,\"motion_type\":1,\"motion_period\":12000,\"motion_radius\":30,"
                  "\"motion_extent\":40,\"motion_offset\":15,\"motion_near\":10,\"motion_far\":60,\"motion_bearing\":0,"
                  "\"motion_clockwise\":1,\"motion_paused\":0,\"motion_restart\":0,\"motion_eccentricity\":10,\"applied_sequence\":42}");
        QCOMPARE(applied.size(),1); QCOMPARE(applied.first().first().toString(),r.engineConfiguration());
        r.motion.eccentricity=21; QVERIFY(!r.validate(false).isEmpty());
    }
    void latestRoomConfigurationAndAcknowledgement()
    {
        EngineClient c; c.running_=true; c.remoteSession_="room-session"; c.pending_="status";
        RunRequest r; r.mode="audio"; r.algorithm="dual";
        r.distanceA=20; QVERIFY(c.configure(r));
        r.distanceA=80; r.roomPreset=2; QVERIFY(c.configure(r));
        QCOMPARE(c.queuedConfiguration_,QByteArray("set-room 13 32670 32490 2 80 10"));
        QSignalSpy applied(&c,SIGNAL(configurationApplied(QString)));
        c.pending_="set-room 13 32670 32490 2 80 10"; c.pendingId_=7;
        c.control("{\"v\":1,\"session\":\"room-session\",\"id\":7,\"ok\":true,\"event\":\"applied\",\"state\":\"running\","
                  "\"mode\":13,\"a\":32670,\"b\":32490,\"room\":2,\"distance_a\":80,\"distance_b\":10,\"applied_sequence\":42}");
        QCOMPARE(applied.size(),1); QCOMPARE(applied.first().first().toString(),QString("13 32670 32490 2 80 10"));
        r.distanceA=30;
        QVERIFY(!c.configure(r)); // no socket in this unit test
        QVERIFY(c.queuedConfiguration_.isEmpty()); // an older target cannot follow the new edit
        c.stop(); QVERIFY(c.queuedConfiguration_.isEmpty()); QVERIFY(!c.canConfigure());
    }
    void boundedPacketScanner()
    {
        EnginePacket p;
        QByteArray packet("{\"v\":1,\"pcm\":[");
        for (int i = 0; i < 256; ++i) packet += (i ? ",-32768" : "-32768");
        packet += "]}";
        QVERIFY(p.parse(packet)); QCOMPARE(p.pcm.size(), 256);
        packet.insert(packet.size() - 2, ",0"); QVERIFY(!p.parse(packet));
        QVERIFY(p.parse(" \n{\"v\":1,\"n\":-9223372036854775808,\"m\":9223372036854775807}\t"));
        QCOMPARE(p.number("n"), Q_INT64_C(-9223372036854775807) - 1);
        QVERIFY(!p.parse("{\"v\":1,\"n\":9223372036854775808}"));
        QVERIFY(!p.parse("{\"v\":1,\"n\":-9223372036854775809}"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[-32769]}"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[1,]}"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[]}"));
        QVERIFY(!p.parse("{\"v\":1,\"ok\":truejunk}"));
        QVERIFY(!p.parse("{\"v\":1,\"pcm\":[1],\"pcm\":[2]}"));
        QVERIFY(!p.parse("{\"v\":1,\"session\":\"bad\\\"escape\"}"));
        UiTiming histogram;
        for (int i = 0; i < 95; ++i) histogram.add(1400);
        for (int i = 0; i < 5; ++i) histogram.add(2000000);
        QCOMPARE(histogram.p95(), qint64(2000)); QCOMPARE(histogram.maximum, qint64(2000000));
    }
    void boundedHandoffPreservesOrderAndReportsOverflow()
    {
        EngineWaveReceiver receiver(-1); receiver.setSession("123-45");
        for (int i = 0; i < 300; ++i) receiver.accept(wave("123-45", i + 1, i * 17));
        receiver.accept(wave("old", 301, 5100));
        receiver.accept(wave("123-45", 300, 5100)); // duplicate
        receiver.accept(wave("123-45", 301, 1)); // overlapping time
        quint64 received, rejected, seqGaps, frameGaps, overwritten; int highWater, error;
        QVector<EngineWaveBlock> blocks = receiver.take(received, rejected, seqGaps, frameGaps, overwritten, highWater, error);
        QCOMPARE(received, quint64(300)); QCOMPARE(rejected, quint64(3));
        QCOMPARE(overwritten, quint64(44)); QCOMPARE(highWater, 256); QCOMPARE(error, 0);
        QCOMPARE(blocks.size(), 256); QCOMPARE(blocks.first().sequence, qint64(45));
        for (int i = 1; i < blocks.size(); ++i) QCOMPARE(blocks[i].frame, blocks[i-1].frame + 17);
        QCOMPARE(seqGaps, quint64(0)); QCOMPARE(frameGaps, quint64(0));
        receiver.accept(wave("123-45", 302, 5200));
        blocks = receiver.take(received, rejected, seqGaps, frameGaps, overwritten, highWater, error);
        QCOMPARE(blocks.size(), 1); QCOMPARE(blocks[0].pcm[2], qint16(100));
        QCOMPARE(seqGaps, quint64(1)); QCOMPARE(frameGaps, quint64(100));
        QVERIFY(receiver.take(received, rejected, seqGaps, frameGaps, overwritten, highWater, error).isEmpty());
    }
    void receiverSurvivesBlockedGui()
    {
#ifdef Q_OS_UNIX
        EngineClient c; QVERIFY(c.open(88)); c.timer_.stop(); c.deliveryTimer_.stop();
        c.receiver_->setSession("123-45");
        class Sender : public QThread {
        public:
            QByteArray path, packet; int sent;
            Sender() : sent(0) {}
            void run() {
                int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
                if (fd < 0) return;
                sockaddr_un address; memset(&address, 0, sizeof(address)); address.sun_family = AF_UNIX;
                strcpy(address.sun_path, path.constData());
                for (int i = 0; i < 48; ++i) {
                    QByteArray bytes = packet;
                    bytes.replace("SEQUENCE", QByteArray::number(i + 1)); bytes.replace("FRAME", QByteArray::number(i * 17));
                    if (::sendto(fd, bytes.constData(), bytes.size(), MSG_DONTWAIT,
                        reinterpret_cast<sockaddr *>(&address), sizeof(address)) == bytes.size()) ++sent;
                    msleep(23);
                }
                ::close(fd);
            }
        } sender;
        sender.path = QFile::encodeName(c.wavePath_); sender.packet = wave("123-45", 1, 0);
        sender.packet.replace("\"sequence\":1", "\"sequence\":SEQUENCE");
        sender.packet.replace("\"frame\":0", "\"frame\":FRAME");
        QSignalSpy data(&c, SIGNAL(waveformReady(PcmChunk)));
        sender.start(); QTest::qSleep(1400); sender.wait(); // deliberately no GUI event processing
        c.collectWave();
        QCOMPARE(sender.sent, 48); QCOMPARE(data.size(), 96); QCOMPARE(c.received_, quint64(48));
        QCOMPARE(c.sequenceGaps_, quint64(0)); QCOMPARE(c.frameGaps_, quint64(0));
        QCOMPARE(c.overwritten_, quint64(0)); QCOMPARE(c.receiverError_, 0);
        c.close(); QVERIFY(c.open(89)); c.close();
#else
#if QT_VERSION >= 0x050000
        QSKIP("AF_UNIX receiver concurrency requires Linux/Unix");
#else
        QSKIP("AF_UNIX receiver concurrency requires Linux/Unix", SkipSingle);
#endif
#endif
    }
    void notifierReceivesConsecutivePackets()
    {
#ifdef Q_OS_UNIX
        EngineClient c; QVERIFY(c.open(8)); c.timer_.stop();
        c.pending_ = "hello"; c.pendingId_ = 4;
        int fd = ::socket(AF_UNIX, SOCK_DGRAM, 0); QVERIFY(fd >= 0);
        sockaddr_un address; memset(&address, 0, sizeof(address)); address.sun_family = AF_UNIX;
        QByteArray path = QFile::encodeName(c.controlPath_); strcpy(address.sun_path, path.constData());
        const QByteArray reply = "{\"v\":1,\"session\":\"123-45\",\"id\":4,\"ok\":true,\"event\":\"hello\",\"state\":\"running\"}";
        QCOMPARE(int(::sendto(fd, reply.constData(), reply.size(), 0, reinterpret_cast<sockaddr *>(&address), sizeof(address))), reply.size());
        path = QFile::encodeName(c.wavePath_); strcpy(address.sun_path, path.constData());
        QSignalSpy data(&c, SIGNAL(waveformReady(PcmChunk)));
        for (int i = 0; i < 8; ++i) {
            const QByteArray packet = wave("123-45", i + 1, i * 17);
            QCOMPARE(int(::sendto(fd, packet.constData(), packet.size(), 0, reinterpret_cast<sockaddr *>(&address), sizeof(address))), packet.size());
        }
        // Do not call poll: readable notifications must service the burst.
        for (int i = 0; i < 100 && data.size() < 16; ++i) QTest::qWait(5);
        QCOMPARE(data.size(), 16); QCOMPARE(c.received_, quint64(8));
        QCOMPARE(c.frameGaps_, quint64(0)); QCOMPARE(c.sequenceGaps_, quint64(0));
        ::close(fd); c.close();
#else
#if QT_VERSION >= 0x050000
        QSKIP("AF_UNIX readable notifications require Linux/Unix");
#else
        QSKIP("AF_UNIX readable notifications require Linux/Unix", SkipSingle);
#endif
#endif
    }
    void waveformSessionOrderAndTime()
    {
        EngineClient c;
        c.remoteSession_ = "123-45"; c.localSession_ = 77; c.lastSequence_ = c.lastFrame_ = -1;
        QSignalSpy data(&c, SIGNAL(waveformReady(PcmChunk)));
        c.wave(wave("old", 1, 0)); QVERIFY(data.isEmpty());
        c.wave(wave("123-45", 2, 1024)); QCOMPARE(data.size(), 2);
        const PcmChunk input = qvariant_cast<PcmChunk>(data.at(0).at(0));
        const PcmChunk output = qvariant_cast<PcmChunk>(data.at(1).at(0));
        QCOMPARE(input.sessionId, quint64(77)); QCOMPARE(input.firstFrame, qint64(1024));
        QCOMPARE(input.frameStep, 16); QCOMPARE(input.frameCount, 17);
        QCOMPARE(input.samples[2], qint16(20)); QCOMPARE(output.samples[0], qint16(100));
        c.wave(wave("123-45", 2, 2048)); c.wave(wave("123-45", 3, 1024));
        c.wave(wave("123-45", 3, 2048, 1024)); // Inconsistent sample count.
        QCOMPARE(data.size(), 2);
        c.wave(wave("123-45", 4, 4096)); QCOMPARE(data.size(), 4);
        QCOMPARE(qvariant_cast<PcmChunk>(data.at(2).at(0)).firstFrame, qint64(4096));
    }
    void acknowledgementIsAuthoritative()
    {
        EngineClient c;
        c.remoteSession_ = "123-45"; c.pending_ = "set 10 46845 -1"; c.pendingId_ = 4;
        c.running_ = true; c.watching_ = true;
        QSignalSpy applied(&c, SIGNAL(configurationApplied(QString)));
        c.control("{\"v\":1,\"session\":\"old\",\"id\":4,\"ok\":true,\"event\":\"applied\",\"state\":\"running\"}");
        QVERIFY(applied.isEmpty()); QVERIFY(!c.pending_.isEmpty());
        c.control("{\"v\":1,\"session\":\"123-45\",\"id\":4,\"ok\":false,\"event\":\"hrir_rejected\",\"state\":\"running\"}");
        QVERIFY(applied.isEmpty()); QVERIFY(c.pending_.isEmpty());
        c.pending_ = "set 10 46845 -1"; c.pendingId_ = 5;
        c.control("{\"v\":1,\"session\":\"123-45\",\"id\":5,\"ok\":true,\"event\":\"applied\",\"state\":\"running\",\"mode\":10,\"a\":46845,\"b\":-1,\"applied_sequence\":7}");
        QCOMPARE(applied.size(), 1); QCOMPARE(applied.at(0).at(0).toString(), QString("10 46845 -1"));
    }
    void socketsAndRestart()
    {
#ifdef Q_OS_UNIX
        EngineClient c; QVERIFY(c.open(1));
        const QString path = c.socketPath();
        sockaddr_un addr; memset(&addr,0,sizeof(addr)); addr.sun_family = AF_UNIX;
        const QByteArray name = QFile::encodeName(path); strcpy(addr.sun_path,name.constData());
        int fd = ::socket(AF_UNIX,SOCK_DGRAM,0); QVERIFY(fd >= 0);
        QVERIFY(::bind(fd,reinterpret_cast<sockaddr *>(&addr),sizeof(addr)) == 0);
        QVERIFY(c.sendRequest("hello"));
        char bytes[512]; sockaddr_un peer; socklen_t length = sizeof(peer);
        const int n = int(::recvfrom(fd,bytes,sizeof(bytes),0,reinterpret_cast<sockaddr *>(&peer),&length));
        QCOMPARE(QByteArray(bytes,n), QByteArray("v1 - 1 hello"));
        const QByteArray reply = "{\"v\":1,\"session\":\"123-45\",\"id\":1,\"ok\":true,\"event\":\"hello\",\"state\":\"running\",\"mode\":0,\"a\":-1,\"b\":-1}";
        QCOMPARE(int(::sendto(fd,reply.constData(),reply.size(),0,reinterpret_cast<sockaddr *>(&peer),length)), int(reply.size()));
        c.poll(); QVERIFY(c.canConfigure()); // watch pending; latest target may be queued
        QVERIFY(c.watching_ == false); QCOMPARE(c.remoteSession_, QByteArray("123-45"));
        c.close(); QVERIFY(QFile::exists(path)); // Engine owns this socket.
        ::close(fd); QVERIFY(QFile::remove(path)); QDir().rmdir(QFileInfo(path).absolutePath());
        QVERIFY(c.open(2)); QVERIFY(c.socketPath() != path); c.close();
#else
#if QT_VERSION >= 0x050000
        QSKIP("AF_UNIX runtime requires Linux/Unix");
#else
        QSKIP("AF_UNIX runtime requires Linux/Unix", SkipSingle);
#endif
#endif
    }
};
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    EngineClientTest test; return QTest::qExec(&test, argc, argv);
}
#include "test_engine_client.moc"
