#include <QtTest/QtTest>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QProcess>
#include "PipelineRunner.h"
#include <QLineEdit>
#include <QPushButton>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QStackedWidget>
#include <QStyleFactory>
#include <QStyleOptionFrame>
#include <QTabWidget>
#include <QTemporaryFile>
#include "MainWindow.h"
#include "DirectionPicker.h"
#include "WaveformWidget.h"
#include "SpatialField.h"
#include "ConsoleMeters.h"

class UiTest : public QObject
{
    Q_OBJECT
    QString root_;
    QString captures_;
    bool waitFor(QSignalSpy &spy, int count = 1, int timeout = 6000)
    {
        int waited = 0;
        while (spy.size() < count && waited < timeout) { QTest::qWait(20); waited += 20; }
        return spy.size() >= count;
    }
    void capture(QWidget &window, const QString &name)
    {
        if (captures_.isEmpty()) return;
        QTest::qWait(150);
#if QT_VERSION >= 0x050000
        QVERIFY(window.grab().save(captures_ + "/" + name + ".png"));
#else
        QVERIFY(QPixmap::grabWidget(&window).save(captures_ + "/" + name + ".png"));
#endif
    }
    void verifyBounds(MainWindow &window)
    {
        const QList<QWidget *> widgets = window.findChildren<QWidget *>();
        foreach (QWidget *widget, widgets) {
            if (!widget->isVisibleTo(&window) || widget->isWindow()) continue;
            if (!qobject_cast<QPushButton *>(widget) && !qobject_cast<QComboBox *>(widget) &&
                !qobject_cast<QLineEdit *>(widget) && !qobject_cast<QCheckBox *>(widget) &&
                !qobject_cast<QSpinBox *>(widget)) continue;
            const QRect bounds(widget->mapTo(&window, QPoint(0, 0)), widget->size());
            QVERIFY2(window.rect().contains(bounds), qPrintable(widget->objectName() + " outside window"));
        }
    }
private slots:
    void initTestCase()
    {
        root_ = QString::fromLocal8Bit(qgetenv("EX04_PROJECT_ROOT"));
        QVERIFY(QFile::exists(root_ + "/tests/spatial/input.wav"));
        captures_ = QString::fromLocal8Bit(qgetenv("EX04_SCREENSHOT_DIR"));
        if (!captures_.isEmpty()) QVERIFY(QDir().mkpath(captures_));
    }
    void consoleLayoutAndOutputDifference()
    {
        MainWindow w;w.resize(1120,724);w.show();
        QComboBox *mode=w.findChild<QComboBox *>("mode"),*algorithm=w.findChild<QComboBox *>("algorithm");
        mode->setCurrentIndex(mode->findData("audio"));algorithm->setCurrentIndex(algorithm->findData("dual"));
        w.findChild<QCheckBox *>("continuous")->setChecked(true);
        QTest::qWait(180);
        SpatialField *field=w.findChild<SpatialField *>("spatialField");
        WaveformWidget *wave=w.findChild<WaveformWidget *>("waveform");
        w.findChild<QSlider *>("spatialAzimuth")->setValue(315);
        w.findChild<QSlider *>("spatialDistance")->setValue(65);
        QTest::mouseClick(w.findChild<QPushButton *>("selectSourceB"),Qt::LeftButton);
        w.findChild<QSlider *>("spatialAzimuth")->setValue(60);
        w.findChild<QSlider *>("spatialDistance")->setValue(60);
        QTest::mouseClick(w.findChild<QPushButton *>("selectSourceA"),Qt::LeftButton);
        wave->beginSession(200,false);
        QByteArray pcm[2];WavInfo info[2];QString error;
        for(int stream=0;stream<2;++stream){
            QFile file(root_+(stream?"/tests/spatial/output_40e045.wav":"/tests/spatial/input.wav"));
            QVERIFY(WavReader::readInfo(file,&info[stream],&error));QVERIFY(file.seek(info[stream].dataOffset));pcm[stream]=file.readAll();
        }
        PcmChunk chunk;chunk.sessionId=200;chunk.frameStep=16;
        for(int frame=0;frame<198450;frame+=1024){
            chunk.firstFrame=frame;chunk.frameCount=qMin(1024,198450-frame);chunk.samples.resize(((chunk.frameCount+15)/16)*2);
            for(int stream=0;stream<2;++stream){chunk.stream=stream;
                for(int i=0;i<chunk.samples.size()/2;++i)for(int ch=0;ch<2;++ch){
                    const uchar *s=reinterpret_cast<const uchar *>(pcm[stream].constData()+(frame+i*16)*4+ch*2);
                    chunk.samples[i*2+ch]=qint16(quint16(s[0])|quint16(s[1])<<8);
                }
                wave->appendChunk(chunk);
            }
            if((frame/1024)%11==0)wave->prepareSweep();
        }
        wave->prepareSweep();
        RuntimeStatus s;s.running=s.countersValid=s.levelValid=true;s.levelFrames=11025;
        s.energyLeft=200;s.energyRight=100;s.frames=44100;s.elapsedUs=41000000;s.processUs=250000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        s.frames+=44100;s.elapsedUs+=1000000;s.processUs+=274000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        QVERIFY(QMetaObject::invokeMethod(&w,"setState",Q_ARG(QString,QString::fromUtf8("运行中"))));
        // Only preview state. No firmware, backend start, audio device or network is used.
        w.findChild<QPushButton *>("start")->setEnabled(false);w.findChild<QPushButton *>("stop")->setEnabled(true);

        QCOMPARE(w.windowTitle(),QString::fromUtf8("异构多核音频处理"));
        QCOMPARE(w.findChild<QLabel *>("applicationTitle")->text(),w.windowTitle());
        QTest::qWait(120);verifyBounds(w);capture(w,"console-final-dual-1120x724");
        QVERIFY(qAbs(2*wave->plotRect().left()+wave->plotRect().width()-wave->width())<=1);
        QVERIFY(wave->differenceBarRect().left()>wave->plotRect().right());
        QVERIFY(wave->levelDifferenceValid_);
        const int origin=wave->mapTo(&w,QPoint()).x();
        QVERIFY(qAbs(2*(origin+wave->gutterCenter(false))-(origin+wave->plotRect().left()))<=1);
        QVERIFY(qAbs(2*(origin+wave->differenceBarRect().center().x())-(origin+wave->plotRect().right()+w.width()-1))<=1);

        const QRect bar=wave->differenceBarRect();
        QImage painted=wave->grab().toImage();int upper=0,lower=0;
        for(int y=bar.top();y<=bar.bottom();++y)if(painted.pixelColor(bar.center().x(),y)==QColor("#183552")){
            if(y<bar.center().y())++upper;else ++lower;
        }
        QVERIFY(upper>0&&lower==0);
        s.energyLeft=100;s.energyRight=200;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        QTest::qWait(30);painted=wave->grab().toImage();upper=lower=0;
        for(int y=bar.top();y<=bar.bottom();++y)if(painted.pixelColor(bar.center().x(),y)==QColor("#183552")){
            if(y<bar.center().y())++upper;else ++lower;
        }
        QVERIFY(lower>0&&upper==0);capture(w,"console-final-right-higher-1120x724");
        s.energyLeft=200;s.energyRight=200;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        QTest::qWait(30);painted=wave->grab().toImage();
        QCOMPARE(painted.pixelColor(bar.center()),QColor("#183552"));
        s.levelValid=false;QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        QVERIFY(!wave->levelDifferenceValid_);
        s.levelValid=true;s.energyRight=100;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));

        QWidget *footer=w.findChild<QWidget *>("footer");ConsoleMeters *stats=w.findChild<ConsoleMeters *>("runtimeStatistics");
        QCOMPARE(stats->parentWidget(),footer);QVERIFY(footer->height()<=42);
        QVERIFY(wave->height()>field->height()*2);
        QCOMPARE(wave->size(),QSize(1090,415));
        QCOMPARE(field->height(),146);
        QCOMPARE(w.findChild<QWidget *>("header")->height(),34);
        QCOMPARE(footer->height(),41);

        const QList<QLabel *> labels=w.findChildren<QLabel *>();
        foreach(QLabel *l,labels)if(l->isVisibleTo(&w)){
            QVERIFY(l->text()!=QString::fromUtf8("声场"));QVERIFY(l->text()!=QString::fromUtf8("输入 / 输出波形"));
        }
        qDebug("PREVIEW dual window=%dx%d field=%dx%d wave=%dx%d footer=%d plot=%dx%d",w.width(),w.height(),field->width(),field->height(),wave->width(),wave->height(),footer->height(),wave->plotRect().width(),wave->plotRect().height());
        w.resize(960,664);QTest::qWait(150);verifyBounds(w);capture(w,"console-final-dual-960x664");
        QVERIFY(qAbs(2*(wave->mapTo(&w,QPoint()).x()+wave->gutterCenter(false))-(wave->mapTo(&w,QPoint()).x()+wave->plotRect().left()))<=1);
        QVERIFY(qAbs(2*(wave->mapTo(&w,QPoint()).x()+wave->differenceBarRect().center().x())-(wave->mapTo(&w,QPoint()).x()+wave->plotRect().right()+w.width()-1))<=1);

        w.resize(1120,724);algorithm->setCurrentIndex(algorithm->findData("motion"));QTest::qWait(100);
        w.findChild<QPushButton *>("start")->setEnabled(false);w.findChild<QPushButton *>("stop")->setEnabled(true);w.findChild<QPushButton *>("motionPause")->setEnabled(true);w.findChild<QPushButton *>("motionRestart")->setEnabled(true);
        s.motionValid=true;s.configuration.algorithm="motion";s.configuration.motion=motion_defaults();s.phase=141120;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));capture(w,"console-final-motion-1120x724");
        w.resize(960,664);QTest::qWait(100);verifyBounds(w);capture(w,"console-final-motion-960x664");
        for(int i=0;i<5;++i){w.findChild<QComboBox *>("motionTrajectory")->setCurrentIndex(i);QTest::qWait(30);verifyBounds(w);}
        w.resize(1120,724);
        for(int i=0;i<5;++i){w.findChild<QComboBox *>("motionTrajectory")->setCurrentIndex(i);w.findChild<QPushButton *>("start")->setEnabled(false);w.findChild<QPushButton *>("stop")->setEnabled(true);w.findChild<QPushButton *>("motionPause")->setEnabled(true);w.findChild<QPushButton *>("motionRestart")->setEnabled(true);QTest::qWait(30);verifyBounds(w);capture(w,QString("console-final-motion-%1-1120x724").arg(i));}
        w.findChild<QComboBox *>("motionTrajectory")->setCurrentIndex(3);
        w.findChild<QComboBox *>("motionView")->setCurrentIndex(1);QTest::qWait(60);capture(w,"console-final-motion-front-1120x724");
        wave->togglePaused();QTest::qWait(80);capture(w,"console-final-frozen-1120x724");wave->endSession();
    }

    void pairedScaleStepsAndFreeze()
    {
        WaveformWidget wave;
        wave.applyGroupScale(0,1100,0);wave.applyGroupScale(1,100,0);
        QCOMPARE(wave.groupAxis_[0],2048.0);QCOMPARE(wave.groupAxis_[1],128.0);QCOMPARE(wave.outputMagnification(),16.0);
        wave.applyGroupScale(1,250,10);QCOMPARE(wave.groupAxis_[1],512.0);
        wave.applyGroupScale(1,80,100);wave.applyGroupScale(1,80,2099);QCOMPARE(wave.groupAxis_[1],512.0);
        wave.applyGroupScale(1,80,2100);QCOMPARE(wave.groupAxis_[1],256.0);
        wave.applyGroupScale(1,80,4100);QCOMPARE(wave.groupAxis_[1],128.0);
        wave.paused_=true;wave.applyGroupScale(1,32000,5000);QCOMPARE(wave.groupAxis_[1],128.0);
        wave.paused_=false;wave.applyGroupScale(1,32000,5100);QCOMPARE(wave.groupAxis_[1],32768.0);
    }
    void pairedWaveformLayoutAndFreeze()
    {
        MainWindow w;w.resize(1120,724);w.show();
        QComboBox *mode=w.findChild<QComboBox *>("mode"),*algorithm=w.findChild<QComboBox *>("algorithm");
        mode->setCurrentIndex(mode->findData("audio"));algorithm->setCurrentIndex(algorithm->findData("dual"));
        w.findChild<QCheckBox *>("continuous")->setChecked(true);
        w.findChild<QSlider *>("spatialAzimuth")->setValue(315);w.findChild<QSlider *>("spatialDistance")->setValue(65);
        w.findChild<QPushButton *>("selectSourceB")->click();
        w.findChild<QSlider *>("spatialAzimuth")->setValue(60);w.findChild<QSlider *>("spatialDistance")->setValue(60);
        w.findChild<QPushButton *>("selectSourceA")->click();
        QTest::qWait(160);
        WaveformWidget *wave=w.findChild<WaveformWidget *>("waveform");
        wave->beginSession(401,false);
        QByteArray pcm[2];WavInfo info[2];QString error;
        for(int stream=0;stream<2;++stream){
            QFile f(root_+(stream?"/tests/spatial/output_40e045.wav":"/tests/spatial/input.wav"));
            QVERIFY(WavReader::readInfo(f,&info[stream],&error));QVERIFY(f.seek(info[stream].dataOffset));pcm[stream]=f.readAll();
        }
        // Test fixture only: attenuate output to exercise weak-output display scaling.
        PcmChunk chunk;chunk.sessionId=401;chunk.frameStep=16;
        quint64 left=0,right=0;
        for(int frame=0;frame<198450;frame+=1024){
            chunk.firstFrame=frame;chunk.frameCount=qMin(1024,198450-frame);chunk.samples.resize(((chunk.frameCount+15)/16)*2);
            for(int stream=0;stream<2;++stream){chunk.stream=stream;
                for(int i=0;i<chunk.samples.size()/2;++i)for(int ch=0;ch<2;++ch){
                    const uchar *p=reinterpret_cast<const uchar *>(pcm[stream].constData()+(frame+i*16)*4+ch*2);
                    const qint16 raw=qint16(quint16(p[0])|quint16(p[1])<<8);
                    chunk.samples[i*2+ch]=stream?raw/8:raw;
                }
                wave->appendChunk(chunk);
            }
            if((frame/1024)%11==0)wave->prepareSweep();
        }
        for(int frame=187425;frame<198450;++frame)for(int ch=0;ch<2;++ch){
            const uchar *p=reinterpret_cast<const uchar *>(pcm[1].constData()+frame*4+ch*2);
            const qint64 value=qint16(quint16(p[0])|quint16(p[1])<<8)/8;
            if(ch)right+=value*value;else left+=value*value;
        }
        wave->prepareSweep();
        RuntimeStatus status;status.running=status.countersValid=status.levelValid=true;status.levelFrames=11025;
        status.energyLeft=left;status.energyRight=right;status.frames=44100;status.elapsedUs=41000000;status.processUs=250000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,status)));
        status.frames+=44100;status.elapsedUs+=1000000;status.processUs+=274000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,status)));
        QVERIFY(QMetaObject::invokeMethod(&w,"setState",Q_ARG(QString,QString::fromUtf8("运行中"))));
        w.findChild<QPushButton *>("start")->setEnabled(false);w.findChild<QPushButton *>("stop")->setEnabled(true);
        QTest::qWait(120);verifyBounds(w);
        QVERIFY(wave->axisLimit(1)<wave->axisLimit(0));QVERIFY(wave->outputMagnification()>=8);
        QCOMPARE(wave->size(),QSize(1090,415));capture(w,"paired-dual-1120x724");
        const double inputAxis=wave->axisLimit(0),outputAxis=wave->axisLimit(1);
        const QSize livePlotSize=wave->plotRect().size();
        const double difference=w.findChild<ConsoleMeters *>("earDifference")->difference();
        wave->togglePaused();QTest::qWait(120);QCOMPARE(wave->plotRect().size(),livePlotSize);capture(w,"paired-frozen-1120x724");
        chunk.firstFrame=198450;chunk.frameCount=1024;chunk.stream=1;chunk.samples.fill(32000,128);wave->appendChunk(chunk);
        wave->applyGroupScale(1,32000,5000);
        QCOMPARE(wave->axisLimit(0),inputAxis);QCOMPARE(wave->axisLimit(1),outputAxis);
        QCOMPARE(w.findChild<ConsoleMeters *>("earDifference")->difference(),difference);
        w.resize(960,664);QTest::qWait(120);verifyBounds(w);capture(w,"paired-frozen-960x664");
        wave->endSession();
        qDebug("PAIRED_PREVIEW input_axis=%.5f output_axis=%.5f ratio=%.1f difference=%.2f",inputAxis,outputAxis,inputAxis/outputAxis,difference);
    }

    void motionParameterValuesRemainVisible()
    {
        MainWindow window; window.resize(1120,724); window.show();
        QComboBox *mode=window.findChild<QComboBox *>("mode");
        mode->setCurrentIndex(mode->findData("audio"));
        QComboBox *algorithm=window.findChild<QComboBox *>("algorithm");
        algorithm->setCurrentIndex(algorithm->findData("motion"));
        QSpinBox *period=window.findChild<QSpinBox *>("motionPeriod");
        QSpinBox *bearing=window.findChild<QSpinBox *>("motionBearing");
        QSlider *periodSlider=window.findChild<QSlider *>("motionPeriodSlider");
        QSlider *bearingSlider=window.findChild<QSlider *>("motionBearingSlider");
        QComboBox *trajectory=window.findChild<QComboBox *>("motionTrajectory");
        QTest::qWait(60);
        QCOMPARE(period->text(),QString("12 s"));
        QCOMPARE(bearing->text(),QString::fromUtf8("0°"));
        capture(window,"motion-values-initial-1120x724");
        for(int size=0;size<2;++size){
            window.resize(size?960:1120,size?664:724);
            for(int path=0;path<5;++path){
                trajectory->setCurrentIndex(path); QTest::qWait(20);
                for(int endpoint=0;endpoint<2;++endpoint){
                    periodSlider->setValue(endpoint?60:4);
                    bearingSlider->setValue(endpoint?359:0);
                    QCOMPARE(period->value(),endpoint?60:4);
                    QCOMPARE(bearing->value(),endpoint?359:0);
                    QSpinBox *spins[]={period,bearing};
                    for(int i=0;i<2;++i){
                        QSpinBox *spin=spins[i]; if(!spin->isVisibleTo(&window))continue;
                        QLineEdit *editor=spin->findChild<QLineEdit *>(); QVERIFY(editor);
                        QCOMPARE(editor->displayText(),spin->text());
                        QStyleOptionFrame option; option.initFrom(editor);
                        QRect content=editor->style()->subElementRect(QStyle::SE_LineEditContents,&option,editor);
                        const QMargins margins=editor->textMargins();
                        content.adjust(margins.left(),margins.top(),-margins.right(),-margins.bottom());
                        const int required=editor->fontMetrics().boundingRect(editor->displayText()).width()+4;
                        QVERIFY2(content.width()>=required,qPrintable(QString("%1 text='%2' content=%3 required=%4")
                            .arg(spin->objectName(),editor->displayText()).arg(content.width()).arg(required)));
                        const QImage image=editor->grab().toImage(); int ink=0;
                        const QRect inside=content.adjusted(1,2,-1,-2).intersected(image.rect());
                        for(int y=inside.top();y<=inside.bottom();++y)for(int x=inside.left();x<=inside.right();++x){
                            const QColor pixel=image.pixelColor(x,y);
                            if(pixel.blue()>pixel.red()+20&&pixel.red()<100)++ink;
                        }
                        QVERIFY2(ink>3,qPrintable(spin->objectName()+" has no painted value"));
                    }
                }
                verifyBounds(window);
                capture(window,QString("motion-values-path-%1-%2").arg(path).arg(size?"960x664":"1120x724"));
            }
        }
        trajectory->setCurrentIndex(0); period->setValue(12); bearing->setValue(180);
        QCOMPARE(periodSlider->value(),12); QCOMPARE(bearingSlider->value(),180);
        QCOMPARE(period->text(),QString("12 s"));
        QCOMPARE(bearing->text(),QString::fromUtf8("180°"));
        // Numeric entry still drives the slider and normal spin-box validation.
        QLineEdit *periodEdit=period->findChild<QLineEdit *>();
        periodEdit->setFocus(); periodEdit->selectAll(); QTest::keyClicks(periodEdit,"24");
        QTest::keyClick(periodEdit,Qt::Key_Return); QCOMPARE(period->value(),24); QCOMPARE(periodSlider->value(),24);
        QLineEdit *bearingEdit=bearing->findChild<QLineEdit *>();
        bearingEdit->setFocus(); bearingEdit->selectAll(); QTest::keyClicks(bearingEdit,"270");
        QTest::keyClick(bearingEdit,Qt::Key_Return); QCOMPARE(bearing->value(),270); QCOMPARE(bearingSlider->value(),270);
    }

    void invalidCaptureEnvironmentBeforeLoading()
    {
        QByteArray old;
        bool hadValue = false;
        foreach (const QString &entry, QProcess::systemEnvironment()) {
            if (entry.startsWith("EX04_CAPTURE_SWAP=")) {
                hadValue = true; old = entry.mid(18).toLocal8Bit();
            }
        }
        const QStringList invalid = QStringList() << "2" << "true" << "01";
        foreach (const QString &value, invalid) {
            qputenv("EX04_CAPTURE_SWAP", value.toLatin1());
            PipelineRunner runner;
            QSignalSpy logs(&runner, SIGNAL(log(QString)));
            RunRequest request; request.mode = "audio";
            const bool started = runner.startRpe(root_, request, QString());
            qputenv("EX04_CAPTURE_SWAP", hadValue ? old : QByteArray());
            QVERIFY(!started);
            QVERIFY(!runner.isBusy());
            QVERIFY(!logs.isEmpty());
            QVERIFY(logs.last().at(0).toString().contains("EX04_CAPTURE_SWAP"));
        }
    }

    void mergedConsoleAndRuntimeSnapshots()
    {
        MainWindow w;w.resize(1120,724);w.show();
        QComboBox *mode=w.findChild<QComboBox *>("mode"),*algorithm=w.findChild<QComboBox *>("algorithm");
        mode->setCurrentIndex(mode->findData("audio"));algorithm->setCurrentIndex(algorithm->findData("dual"));QTest::qWait(60);
        QVERIFY(!w.findChild<QPushButton *>("navParameters"));
        QCOMPARE(w.findChild<QPushButton *>("navConsole")->text(),QString::fromUtf8("控制台"));
        SpatialField *field=w.findChild<SpatialField *>("spatialField");
        WaveformWidget *wave=w.findChild<WaveformWidget *>("waveform");
        QVERIFY(field&&wave);QVERIFY(wave->width()>w.width()*.9);QVERIFY(wave->height()>field->height());
        QVERIFY(wave->mapTo(&w,QPoint()).y()>field->mapTo(&w,QPoint(0,field->height())).y());
        QSlider *az=w.findChild<QSlider *>("spatialAzimuth"),*el=w.findChild<QSlider *>("spatialElevation");
        az->setValue(43);DirectionPicker *a=w.findChild<DirectionPicker *>("sourceA");QCOMPARE(a->direction().azimuth,45);
        el->setValue(SoundDirection::elevations().indexOf(90));QCOMPARE(a->direction().azimuth,0);QVERIFY(a->isValid());
        QTest::mouseClick(w.findChild<QPushButton *>("selectSourceB"),Qt::LeftButton);
        w.findChild<QSlider *>("spatialDistance")->setValue(58);QCOMPARE(w.findChild<QSlider *>("distanceB")->value(),58);
        RuntimeStatus s;s.running=s.countersValid=s.levelValid=true;s.levelFrames=11025;s.energyLeft=400;s.energyRight=100;
        s.frames=44100;s.elapsedUs=1000000;s.processUs=250000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));
        ConsoleMeters *stats=w.findChild<ConsoleMeters *>("runtimeStatistics"),*difference=w.findChild<ConsoleMeters *>("earDifference");
        QCOMPARE(stats->budget(),-1.0);QVERIFY(difference->hasDifference());QVERIFY(qAbs(difference->difference()-6.0206)<.001);
        s.frames+=44100;s.elapsedUs+=1000000;s.processUs+=300000;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));QVERIFY(qAbs(stats->budget()-30)<.001);
        wave->togglePaused();s.energyLeft=100;s.energyRight=400;
        QVERIFY(QMetaObject::invokeMethod(&w,"runtimeStatus",Q_ARG(RuntimeStatus,s)));QVERIFY(difference->difference()<0);
        s.energyLeft=0;difference->accept(s);QVERIFY(difference->difference()<-100);
        s.energyRight=0;difference->accept(s);QVERIFY(!difference->hasDifference());
        s.levelValid=s.countersValid=false;stats->accept(s);difference->accept(s);QVERIFY(!difference->hasDifference());QCOMPARE(stats->budget(),-1.0);
        verifyBounds(w);capture(w,"console-dual-1120x724");
        algorithm->setCurrentIndex(algorithm->findData("motion"));QTest::qWait(40);
        for(int i=0;i<5;++i){w.findChild<QComboBox *>("motionTrajectory")->setCurrentIndex(i);QTest::qWait(20);verifyBounds(w);capture(w,QString("console-motion-%1-1120x724").arg(i));}
    }
    void offlineReportIsHistoricalAndBoundToOutput()
    {
        MainWindow w;QComboBox *cases=w.findChild<QComboBox *>("offlineReportCases");QLabel *result=w.findChild<QLabel *>("offlineReportResult");
        QVariantMap row;row["case"]="sample";row["frames"]=4097;row["passed"]=true;row["body_max_lsb"]=0;row["tail_max_lsb"]=1;row["tolerance"]=2;row["sha256"]=QString(64,'a');
        QVariantMap config;config["mode"]="spatial";config["azimuth"]=90;row["configuration"]=config;
        cases->addItem("sample",row);QVERIFY(QMetaObject::invokeMethod(&w,"showReportCase",Q_ARG(int,0)));
        QVERIFY(result->text().contains(QString::fromUtf8("历史报告 · 通过")));QVERIFY(result->text().contains("sample.wav"));QVERIFY(result->text().contains("azimuth"));
        QVERIFY(result->text().contains(QString::fromUtf8("当前实时会话未做数值验证")));
        row.remove("tail_max_lsb");cases->setItemData(0,row);QVERIFY(QMetaObject::invokeMethod(&w,"showReportCase",Q_ARG(int,0)));
        QVERIFY(result->text().contains(QString::fromUtf8("记录不完整")));
    }
    void fixedThreeDimensionalControls()
    {
        MainWindow window;
        QComboBox *trajectory=window.findChild<QComboBox *>("motionTrajectory");
        QSpinBox *bearing=window.findChild<QSpinBox *>("motionBearing");
        QDoubleSpinBox *radius=window.findChild<QDoubleSpinBox *>("motionRadius");
        QWidget *controls=window.findChild<QWidget *>("motionControls");
        QLabel *applied=window.findChild<QLabel *>("appliedConfiguration");
        QVERIFY(trajectory && bearing && radius && controls && applied);
        QCOMPARE(trajectory->count(),5);
        trajectory->setCurrentIndex(3);
        QCOMPARE(trajectory->currentData().toInt(),4); QVERIFY(!bearing->isVisibleTo(controls));
        QVERIFY(!radius->isVisibleTo(controls));
        QVERIFY(QMetaObject::invokeMethod(&window,"configurationApplied",Qt::DirectConnection,
                Q_ARG(QString,QString("14 1 4 12000 20 40 15 10 60 0 1 0 0 0"))));
        QVERIFY(applied->text().contains(QString::fromUtf8("前高 +40°")));
        trajectory->setCurrentIndex(4);
        QCOMPARE(trajectory->currentData().toInt(),5); QVERIFY(!bearing->isVisibleTo(controls));
        QVERIFY(QMetaObject::invokeMethod(&window,"configurationApplied",Qt::DirectConnection,
                Q_ARG(QString,QString("14 1 5 12000 20 40 15 10 60 0 1 0 0 0"))));
        QVERIFY(applied->text().contains(QString::fromUtf8("圆心距离 3.0")));
        trajectory->setCurrentIndex(0); QVERIFY(bearing->isVisibleTo(controls));
        QVERIFY(radius->isVisibleTo(controls));
    }
    void eccentricCircleControls()
    {
        MainWindow window;
        QDoubleSpinBox *radius=window.findChild<QDoubleSpinBox *>("motionRadius");
        QDoubleSpinBox *eccentricity=window.findChild<QDoubleSpinBox *>("motionEccentricity");
        QVERIFY(radius && eccentricity);
        QCOMPARE(eccentricity->value(),0.0); QCOMPARE(eccentricity->maximum(),1.0);
        radius->setValue(3.0); QCOMPARE(eccentricity->maximum(),2.0);
        eccentricity->setValue(1.0); QCOMPARE(eccentricity->value(),1.0);
        radius->setValue(1.5); QCOMPARE(eccentricity->value(),0.5);
        radius->setValue(7.5); QCOMPARE(eccentricity->maximum(),0.5);
        radius->setValue(8.0); QCOMPARE(eccentricity->value(),0.0);
    }
    void namedParameters()
    {
        RunRequest r; r.mode = "file"; r.inputWav = "two words;$(no).wav"; r.outputWav = "swap";
        r.algorithm = "spatial"; r.direction = SoundDirection(60, 250);
        QVERIFY(r.validate().isEmpty());
        QCOMPARE(r.arguments(), QStringList() << "DSP" << "file" << "--input" << r.inputWav
            << "--output" << "swap" << "--algo" << "room" << "--elevation" << "60" << "--azimuth" << "250"
            << "--room" << "small" << "--distance" << "1.0");
        r.algorithm = "dual"; r.sourceA = SoundDirection(0, 270); r.sourceB = SoundDirection(0, 90);
        QVERIFY(r.validate().isEmpty());
        QVERIFY(r.arguments().contains("--a-elevation")); QVERIFY(!r.arguments().contains("--elevation"));
        r.sourceB = SoundDirection(90, 1); QVERIFY(!r.validate().isEmpty());
        r.algorithm = "orbit"; QVERIFY(!r.validate().isEmpty());
        const QStringList old = QStringList() << "spatial40" << "spatial60" << "dual4060" << "6";
        foreach (const QString &a, old) { r.algorithm = a; QVERIFY(!r.validate().isEmpty()); }
        int count = 0;
        foreach (int e, SoundDirection::elevations()) foreach (int a, SoundDirection::azimuths(e)) {
            QVERIFY(SoundDirection(e, a).isValid()); ++count;
        }
        QCOMPARE(count, 710);
        r.mode = "record"; r.outputWav = "record.wav"; r.seconds = 0;
        QCOMPARE(r.arguments(), QStringList() << "record" << "--output" << "record.wav" << "--seconds" << "0");
    }
    void multiHrirCatalogAndSelection()
    {
        const QStringList sets = SoundDirection::availableHrirSets(root_);
        QVERIFY(sets.contains("mit_kemar"));
        QVERIFY(sets.contains("ku100"));
        QVERIFY(SoundDirection::loadCatalog(root_, "ku100"));
        QCOMPARE(SoundDirection::currentHrirSet(), QString("ku100"));
        int kuCount = 0;
        foreach (int e, SoundDirection::elevations()) foreach (int a, SoundDirection::azimuths(e)) {
            QVERIFY(SoundDirection(e, a).isValid()); ++kuCount;
        }
        QCOMPARE(kuCount, 578);
        QVERIFY(SoundDirection(-75, 0).isValid());
        QVERIFY(!SoundDirection(-40, 45).isValid());
        const SoundDirection snapped = SoundDirection::nearestValid(SoundDirection(-40, 45));
        QVERIFY(snapped.isValid());
        QCOMPARE(snapped.elevation, -45);
        QCOMPARE(snapped.azimuth, 45);
        RunRequest r; r.mode = "file"; r.inputWav = "in.wav"; r.algorithm = "spatial";
        r.hrirSet = "ku100"; r.direction = SoundDirection(-75, 0);
        QVERIFY(r.validate().isEmpty());
        QVERIFY(r.arguments().contains("--hrir"));
        QVERIFY(r.arguments().contains("ku100"));
        r.mode = "audio";
        QVERIFY(r.rpeArguments("/tmp/e.sock").contains("--hrir"));
        QVERIFY(r.rpeArguments("/tmp/e.sock").contains("ku100"));
        r.hrirSet = "../bad";
        QVERIFY(!r.validate(false).isEmpty());
        SoundDirection::resetCatalog();
        QCOMPARE(SoundDirection::currentHrirSet(), QString("mit_kemar"));
        QVERIFY(SoundDirection(-40, 45).isValid());
        QVERIFY(!SoundDirection(-75, 0).isValid());
    }
    void roomParametersAndLayout()
    {
        RunRequest r; r.mode="file"; r.inputWav="sources.wav"; r.algorithm="spatial";
        r.direction=SoundDirection(0,0); r.roomPreset=2; r.distanceA=35;
        QVERIFY(r.validate().isEmpty());
        QCOMPARE(r.engineConfiguration(),QString("12 32400 -1 2 35 10"));
        QVERIFY(r.arguments().contains("--distance")); QVERIFY(r.arguments().contains("3.5"));
        r.mode="audio";
        QVERIFY(r.rpeArguments("/tmp/e.sock").contains("--distance-a"));
        r.algorithm="dual"; r.distanceB=80;
        QVERIFY(r.engineConfiguration().startsWith("13 "));
        QVERIFY(r.arguments().contains("--b-distance"));
        r.distanceB=81; QVERIFY(!r.validate(false).isEmpty());
        MainWindow w; w.resize(960,664); w.show();
        QTest::mouseClick(w.findChild<QPushButton *>("navConsole"),Qt::LeftButton);
        QComboBox *a=w.findChild<QComboBox *>("algorithm"); a->setCurrentIndex(a->findData("dual"));
        QCOMPARE(a->count(),5);
        QCOMPARE(a->currentText(),QString::fromUtf8("双声源空间定位"));
        QVERIFY(a->findData("room")<0 && a->findData("room-dual")<0 && a->findData("speed2")<0);
        QVERIFY(w.findChild<QWidget *>("roomControls")->isVisibleTo(&w));
        QVERIFY(w.findChild<QPushButton *>("selectSourceB")->isVisibleTo(&w));
        a->setCurrentIndex(a->findData("spatial"));
        QCOMPARE(a->currentText(),QString::fromUtf8("单声源空间定位"));
        QVERIFY(w.findChild<QWidget *>("roomControls")->isVisibleTo(&w));
        QVERIFY(!w.findChild<QPushButton *>("selectSourceB")->isVisibleTo(&w));
        a->setCurrentIndex(a->findData("dual"));
        QComboBox *preset=w.findChild<QComboBox *>("roomPreset");
        QCOMPARE(preset->currentIndex(),1);
        QSlider *distance=w.findChild<QSlider *>("distanceA");
        QCOMPARE(distance->minimum(),10); QCOMPARE(distance->maximum(),80);
        distance->setValue(48); preset->setCurrentIndex(2); QTest::qWait(150);
        QVERIFY(w.findChild<QLabel *>("targetConfiguration")->text().contains("4.8"));
        QCOMPARE(w.findChild<QLabel *>("appliedConfiguration")->text(), QString::fromUtf8("未应用"));
        foreach (DirectionPicker *picker,w.findChildren<DirectionPicker *>()) {
            if (!picker->isVisibleTo(&w)) continue;
            foreach (QComboBox *combo,picker->findChildren<QComboBox *>())
                QVERIFY(picker->rect().contains(QRect(combo->mapTo(picker,QPoint(0,0)),combo->size())));
        }
        verifyBounds(w); capture(w,"room-dual-800x480");
        w.resize(1024,768); QTest::qWait(50); verifyBounds(w); capture(w,"room-dual-1024x768");
        QVERIFY(QMetaObject::invokeMethod(&w,"configurationApplied",Q_ARG(QString,QString("13 32670 32490 1 10 80"))));
        QVERIFY(w.findChild<QLabel *>("appliedConfiguration")->text().contains(QString::fromUtf8("小房间")));
        QVERIFY(w.findChild<QLabel *>("targetConfiguration")->text().contains(QString::fromUtf8("大厅")));
        w.resize(960,664); QTest::qWait(50); verifyBounds(w); capture(w,"room-local-ack-800x480");
    }
    void directionsDoNotSnap()
    {
        DirectionPicker picker("A", SoundDirection(0, 90));
        QComboBox *e = picker.findChild<QComboBox *>("elevation");
        QComboBox *a = picker.findChild<QComboBox *>("azimuth");
        QVERIFY(picker.isValid());
        e->setCurrentIndex(e->findData(90));
        QCOMPARE(a->currentIndex(), 0); QVERIFY(!picker.isValid());
        a->setCurrentIndex(a->findData(0)); QVERIFY(picker.isValid());
    }
    void removedGainAlgorithms()
    {
        const QStringList removed = QStringList() << "gain2" << "gain3" << "gain5";
        const QStringList modes = QStringList() << "smoke" << "file" << "audio";
        RunRequest r; r.inputWav = "input.wav";
        foreach (const QString &m, modes) {
            r.mode = m;
            foreach (const QString &a, removed) {
                QVERIFY(!RunRequest::algorithms(m).contains(a));
                r.algorithm = a;
                QVERIFY(!r.validate().isEmpty());
            }
        }
        MainWindow window;
        QComboBox *mode = window.findChild<QComboBox *>("mode");
        QComboBox *algorithm = window.findChild<QComboBox *>("algorithm");
        QComboBox *smoke = window.findChild<QComboBox *>("smokeAlgorithm");
        QVERIFY(mode); QVERIFY(algorithm); QVERIFY(smoke);
        for (int i = 0; i < mode->count(); ++i) {
            mode->setCurrentIndex(i);
            foreach (const QString &a, removed) {
                QCOMPARE(algorithm->findData(a), -1);
                QCOMPARE(smoke->findData(a), -1);
            }
        }
    }
    void wavReaderAndCursor()
    {
        WavReader reader(0);
        QSignalSpy ready(&reader, SIGNAL(ready(WaveformSlice)));
        QSignalSpy failed(&reader, SIGNAL(failed(int,quint64,QString)));
        QSignalSpy cursor(&reader, SIGNAL(cursorReady(int,quint64,qint64,int,int)));
        const QString path = root_ + "/tests/spatial/input.wav";
        reader.request(path, 1, 0, -1, 256);
        QVERIFY(waitFor(ready));
        WaveformSlice slice = qvariant_cast<WaveformSlice>(ready.takeFirst().at(0));
        QCOMPARE(slice.info.frames, qint64(220500)); QCOMPARE(slice.peaks[0].size(), 256);
        // Every raw sample must be contained in its envelope, including impulses.
        QFile file(path); WavInfo info; QString error; QVERIFY(WavReader::readInfo(file, &info, &error));
        QVERIFY(file.seek(info.dataOffset)); const QByteArray pcm = file.readAll();
        for (int f = 0; f < info.frames; ++f) for (int c = 0; c < 2; ++c) {
            const uchar *p = reinterpret_cast<const uchar *>(pcm.constData() + f * 4 + c * 2);
            const qint16 value = qint16(quint16(p[0]) | quint16(p[1]) << 8);
            const WavePeak &peak = slice.peaks[c][qint64(f) * 256 / info.frames];
            QVERIFY(peak.valid && value >= peak.low && value <= peak.high);
        }
        reader.requestCursor(path, 1, 1234); QVERIFY(waitFor(cursor));
        const uchar *sample = reinterpret_cast<const uchar *>(pcm.constData() + 1234 * 4);
        QCOMPARE(cursor.at(0).at(3).toInt(), int(qint16(quint16(sample[0]) | quint16(sample[1]) << 8)));
        reader.request(path, 2, 1000, 32, 32); QVERIFY(waitFor(ready));
        slice = qvariant_cast<WaveformSlice>(ready.takeFirst().at(0));
        QCOMPARE(slice.firstFrame, qint64(1000)); QCOMPARE(slice.frameCount, qint64(32));
        for (int i = 0; i < 32; ++i) QCOMPARE(slice.peaks[0][i].low, slice.peaks[0][i].high);
        QTemporaryFile broken; QVERIFY(broken.open()); broken.write("RIFFbad"); broken.flush();
        reader.request(broken.fileName(), 3); QVERIFY(waitFor(failed));
        // Quickly supersede an old request; the latest result must carry the new generation.
        ready.clear(); reader.request(path, 4); reader.request(root_ + "/tests/spatial/output_40e045.wav", 5);
        QVERIFY(waitFor(ready)); QTest::qWait(100);
        slice = qvariant_cast<WaveformSlice>(ready.last().at(0));
        QCOMPARE(slice.generation, quint64(5)); QCOMPARE(slice.info.frames, qint64(256409));
    }
    void malformedWav()
    {
        const QString path = root_ + "/tests/spatial/input.wav";
        QFile original(path); QVERIFY(original.open(QIODevice::ReadOnly)); const QByteArray bytes = original.readAll();
        for (int scenario = 0; scenario < 5; ++scenario) {
            QByteArray changed = bytes;
            if (scenario == 0) changed.truncate(100);
            if (scenario == 1) changed[22] = 1; // mono
            if (scenario == 2) changed[24] = 0; // wrong sample rate
            if (scenario == 3) changed[32] = 2; // invalid blockAlign
            if (scenario == 4) changed[34] = 8; // unsupported bit depth
            QTemporaryFile file; QVERIFY(file.open()); QCOMPARE(file.write(changed), qint64(changed.size())); file.flush();
            WavInfo info; QString error; QVERIFY(!WavReader::readInfo(file, &info, &error)); QVERIFY(!error.isEmpty());
        }
        // Unknown odd-sized chunks and their padding must be skipped correctly.
        QByteArray padded = bytes;
        padded.insert(12, QByteArray("JUNK\x01\x00\x00\x00x\x00", 10));
        const quint32 size = padded.size() - 8;
        for (int i = 0; i < 4; ++i) padded[4 + i] = char(size >> (8 * i));
        QTemporaryFile file; QVERIFY(file.open()); file.write(padded); file.flush();
        WavInfo info; QString error; QVERIFY(WavReader::readInfo(file, &info, &error)); QCOMPARE(info.frames, qint64(220500));
    }
    void waveformFilesAndBoundedStream()
    {
        WaveformWidget wave; wave.resize(768, 300); wave.show();
        QSignalSpy loaded(&wave, SIGNAL(fileLoaded(int,QString)));
        wave.openFile(0, root_ + "/tests/spatial/input.wav");
        wave.openFile(1, root_ + "/tests/spatial/output_40e045.wav");
        QVERIFY(waitFor(loaded, 2)); QTest::qWait(150);
        QVERIFY(wave.hasFile(0)); QVERIFY(wave.hasFile(1));
        QVERIFY(wave.fileDuration() > 5.8 && wave.fileDuration() < 5.9);
        const double duration = wave.visibleDuration(); wave.zoomIn(); QVERIFY(wave.visibleDuration() < duration);
        wave.fitAll(); QCOMPARE(wave.visibleStart(), 0.0);
        wave.beginSession(77, false);
        PcmChunk chunk; chunk.sessionId = 77; chunk.samples.fill(100, 2205 * 2);
        for (int i = 0; i < 250; ++i) { chunk.firstFrame = i * 2205; wave.appendChunk(chunk); }
        QCOMPARE(wave.retainedFrames(0), qint64(220500));
        wave.togglePaused(); const double frozen = wave.visibleStart();
        chunk.firstFrame = 250 * 2205; wave.appendChunk(chunk); QCOMPARE(wave.visibleStart(), frozen);
        wave.togglePaused(); QVERIFY(wave.visibleStart() > frozen);
        chunk.sessionId = 76; chunk.firstFrame += 2205; const double before = wave.visibleStart();
        wave.appendChunk(chunk); QCOMPARE(wave.visibleStart(), before);
        wave.openFile(0, root_ + "/tests/spatial/input.wav"); QVERIFY(waitFor(loaded, 3));
        QCOMPARE(wave.retainedFrames(0), qint64(0));
    }
    void startsRequireBoardBackend()
    {
        QTemporaryFile marker; QVERIFY(marker.open());
        const QString directory = marker.fileName() + "-empty";
        QVERIFY(QDir().mkdir(directory));
        BoardBackend board;
        QSignalSpy done(&board, SIGNAL(finished(bool,QString)));
        QSignalSpy data(&board, SIGNAL(waveformReady(PcmChunk)));
        const char *modes[] = {"smoke", "file", "record", "audio"};
        for (int i = 0; i < 4; ++i) {
            RunRequest r; r.mode = modes[i]; r.inputWav = "input.wav"; r.outputWav = "output.wav";
            if (r.mode == "audio") r.outputWav.clear();
            QVERIFY(!board.start(directory, r, i + 1)); QVERIFY(!board.isBusy());
        }
        QTest::qWait(150);
        QVERIFY(data.isEmpty()); QVERIFY(done.isEmpty());
        QVERIFY(!QFile::exists(directory + "/output.wav"));
        QVERIFY(QDir().rmdir(directory));
    }
    void sparseEngineWaveform()
    {
        WaveformWidget wave; wave.beginSession(10, false);
        PcmChunk chunk; chunk.sessionId = 10; chunk.frameStep = 16; chunk.frameCount = 17;
        chunk.samples << 10 << 20 << 30 << 40;
        wave.appendChunk(chunk); QCOMPARE(wave.retainedFrames(0), qint64(17));
        chunk.firstFrame = 1024; wave.appendChunk(chunk);
        QCOMPARE(wave.retainedFrames(0), qint64(1041)); // Original time, including a visible gap.
        wave.togglePaused(); const double frozen = wave.visibleStart();
        for (int i = 2; i < 600; ++i) { chunk.firstFrame = i*1024; wave.appendChunk(chunk); }
        QVERIFY(wave.retainedFrames(0) <= 220500); QCOMPARE(wave.visibleStart(), frozen);
        wave.togglePaused(); QVERIFY(wave.visibleStart() > frozen);
        const qint64 retained = wave.retainedFrames(0);
        chunk.firstFrame = 1; wave.appendChunk(chunk); QCOMPARE(wave.retainedFrames(0), retained);
        chunk.sessionId = 9; chunk.firstFrame = 700000;
        wave.appendChunk(chunk); QCOMPARE(wave.retainedFrames(0), retained);
        wave.beginSession(11, false); QCOMPARE(wave.retainedFrames(0), qint64(0));
    }
    void windowLayoutsAndInteractions()
    {
        MainWindow window; window.resize(960, 664); window.show(); QTest::qWait(150);
        QCOMPARE(window.size(), QSize(960, 664)); verifyBounds(window);
        capture(window, "800-wave-empty");
        QPushButton *start = window.findChild<QPushButton *>("start");
        QPushButton *stop = window.findChild<QPushButton *>("stop");
        QComboBox *mode = window.findChild<QComboBox *>("mode");
        QComboBox *algorithm = window.findChild<QComboBox *>("algorithm");
        QStackedWidget *pages = window.findChild<QStackedWidget *>("pages");
        QVERIFY(start && stop && mode && algorithm && pages);
        QCOMPARE(start->text(), QString::fromUtf8("开始运行"));
        QCOMPARE(pages->count(), 2);
        QVERIFY(!window.findChild<QComboBox *>("environment"));
        QVERIFY(!window.findChild<QPushButton *>("demoSignal"));
        QVERIFY(!window.findChild<QPushButton *>("navSettings"));
        WaveformWidget *wave = window.findChild<WaveformWidget *>("waveform");
        QVERIFY(wave); QCOMPARE(wave->retainedFrames(0), qint64(0));
        QCOMPARE(wave->retainedFrames(1), qint64(0));
        QVERIFY(!wave->hasFile(0) && !wave->hasFile(1));
        QVERIFY(!stop->isEnabled());
        const char *navs[] = {"navConsole", "navDiagnostics"};
        const char *names[] = {"console", "diagnostics"};
        for (int size = 0; size < 2; ++size) {
            window.resize(size ? QSize(1024, 768) : QSize(960, 664));
            for (int page = 0; page < 2; ++page) {
                QTest::mouseClick(window.findChild<QPushButton *>(navs[page]), Qt::LeftButton); QTest::qWait(30);
                QCOMPARE(pages->currentIndex(), page); verifyBounds(window);
                capture(window, QString(size ? "1024-" : "800-") + names[page]);
            }
            QTabWidget *tabs = window.findChild<QTabWidget *>("diagnosticTabs");
            tabs->setCurrentIndex(1); QTest::qWait(30); verifyBounds(window);
            capture(window, QString(size ? "1024-" : "800-") + "configuration");
            tabs->setCurrentIndex(0);
        }
        window.resize(960, 664); QTest::mouseClick(window.findChild<QPushButton *>("navConsole"), Qt::LeftButton);
        algorithm->setCurrentIndex(algorithm->findData("dual")); window.findChild<QCheckBox *>("saveOutput")->setChecked(true);
        verifyBounds(window); capture(window, "800-dual");
        mode->setCurrentIndex(1); window.findChild<QCheckBox *>("continuous")->setChecked(true);
        QVERIFY(!window.findChild<QCheckBox *>("saveOutput")->isVisible());
        QVERIFY(!window.findChild<QLineEdit *>("outputPath")->isVisible());
        verifyBounds(window); capture(window, "800-realtime-parameters");
        mode->setCurrentIndex(2); verifyBounds(window); capture(window, "800-record-parameters");
        mode->setCurrentIndex(1); algorithm->setCurrentIndex(algorithm->findData("spatial"));
        // A missing board installation must fail visibly instead of starting generated data.
        window.findChild<QLineEdit *>("businessDirectory")->setText(root_ + "/frontend_arm/tests");
        mode->setCurrentIndex(0); window.findChild<QCheckBox *>("saveOutput")->setChecked(false);
        QTest::mouseClick(start, Qt::LeftButton);
        QCOMPARE(pages->currentIndex(), 0);
        QVERIFY(window.findChild<QLabel *>("errorBanner")->isVisible());
        QTest::mouseClick(window.findChild<QPushButton *>("navDiagnostics"), Qt::LeftButton);
        QVERIFY(window.findChild<QLineEdit *>("businessDirectory")->isVisible());
        QTest::mouseClick(window.findChild<QPushButton *>("smoke"), Qt::LeftButton);
        QCOMPARE(pages->currentIndex(), 1);
        QVERIFY(window.findChild<QLabel *>("errorBanner")->isVisible());
        QVERIFY(start->isEnabled()); QVERIFY(!stop->isEnabled());
        QCOMPARE(wave->retainedFrames(0), qint64(0)); QCOMPARE(wave->retainedFrames(1), qint64(0));
        window.close(); QVERIFY(!window.isVisible());
    }
    void pairedAutoAxesAndCachedCursor()
    {
        WaveformWidget wave; wave.resize(1920, 1080); wave.show(); wave.beginSession(91, false);
        PcmChunk chunk; chunk.sessionId = 91; chunk.frameStep = 16; chunk.frameCount = 88200;
        chunk.samples.resize(((chunk.frameCount + 15) / 16) * 2);
        for (int i = 0; i < chunk.samples.size() / 2; ++i) {
            chunk.samples[i * 2] = i % 2 ? -1000 : 1000;
            chunk.samples[i * 2 + 1] = i % 2 ? -500 : 500;
        }
        wave.appendChunk(chunk); chunk.stream = 1;
        for (int i = 0; i < chunk.samples.size(); ++i) chunk.samples[i] /= 4;
        wave.appendChunk(chunk);
        QImage image(wave.size(), QImage::Format_RGB32); wave.render(&image);
        QVERIFY(wave.autoScale()); QCOMPARE(wave.axisLimit(0), 2048.0 / 32768);
        QCOMPARE(wave.axisLimit(1), 512.0 / 32768); QCOMPARE(wave.outputMagnification(), 4.0);
        if (!captures_.isEmpty()) QVERIFY(image.save(captures_ + "/1920-paired-auto-axes.png"));
        // Both lanes in each pair share a scale: the rendered L/R amplitude ratio
        // stays 2:1, while the quarter-strength output receives x4 display gain.
        const QRect plot = wave.plotRect(); int heights[4];
        for (int lane = 0; lane < 4; ++lane) {
            QImage tracePixel(1, 1, QImage::Format_RGB16);
            { QPainter painter(&tracePixel); painter.fillRect(tracePixel.rect(), QColor(lane%2 ? "#5699c8" : "#245d97")); }
            int low = image.height(), high = -1;
            for (int y = plot.top()+lane*plot.height()/4; y < plot.top()+(lane+1)*plot.height()/4; ++y)
                if (image.pixel(plot.left()+100, y) == tracePixel.pixel(0, 0)) { low=qMin(low,y); high=qMax(high,y); }
            QVERIFY(high > low); heights[lane]=high-low;
            const int middle=(plot.top()+lane*plot.height()/4+plot.top()+(lane+1)*plot.height()/4-1)/2;
            QCOMPARE(image.pixel(plot.left()+100,middle+qMax(1,(high-low)/4)),tracePixel.pixel(0,0));
        }
        QVERIFY(qAbs(heights[0]-heights[1]*2)<=4); QVERIFY(qAbs(heights[2]-heights[3]*2)<=4);
        QVERIFY(qAbs(heights[0]-heights[2])<=2);
        const quint64 builds=wave.cacheBuilds_;
        wave.updateCursor(.2); wave.render(&image); QCOMPARE(wave.cacheBuilds_,builds);
        wave.togglePaused(); const double inputAxis=wave.axisLimit(0), outputAxis=wave.axisLimit(1);
        wave.render(&image);
        const QRect frozenPlot=wave.plotRect();
        for(int lane=0;lane<4;++lane){
            const int top=frozenPlot.top()+lane*frozenPlot.height()/4;
            const int bottom=frozenPlot.top()+(lane+1)*frozenPlot.height()/4-1;
            const int peak=1000/(lane<2?1:4)/(lane%2?2:1);
            const int y=(top+bottom)/2+qMax(1,qRound(peak*(bottom-top-13)/4.0/wave.groupAxis_[lane/2]));
            QCOMPARE(image.pixelColor(frozenPlot.left()+frozenPlot.width()/4,y),QColor(lane%2?"#5699c8":"#245d97"));
        }
        chunk.firstFrame=88200; chunk.samples.fill(30000); wave.appendChunk(chunk); wave.render(&image);
        QCOMPARE(wave.axisLimit(0),inputAxis); QCOMPARE(wave.axisLimit(1),outputAxis);
        wave.togglePaused(); wave.render(&image);
        QCOMPARE(wave.axisLimit(0),inputAxis); QCOMPARE(wave.axisLimit(1),1.0);
        // A new quiet window cannot contract the range before the two-second hold.
        chunk.firstFrame=441000; chunk.samples.fill(100);
        for(int stream=0;stream<2;++stream){chunk.stream=stream;wave.appendChunk(chunk);}
        QTest::qWait(30); wave.refreshLive(); wave.render(&image);
        QCOMPARE(wave.axisLimit(1),1.0);
        wave.setAutoScale(false); wave.render(&image);
        QCOMPARE(wave.axisLimit(0),1.0); QCOMPARE(wave.axisLimit(1),1.0);
        wave.setAutoScale(true); wave.render(&image);
        QCOMPARE(wave.axisLimit(0),128.0/32768); QCOMPARE(wave.axisLimit(1),128.0/32768);
        wave.hide(); const quint64 hidden=wave.cacheBuilds_;
        chunk.firstFrame+=chunk.frameCount; wave.appendChunk(chunk); QTest::qWait(300);
        QCOMPARE(wave.cacheBuilds_,hidden);
        wave.show(); QTest::qWait(30); QVERIFY(wave.cacheBuilds_>hidden);
        wave.clearSource(1); QVERIFY(!wave.groupReady_[1]); QCOMPARE(wave.axisLimit(1),1.0);
        wave.endSession();
    }
    void realGapAndSilentSamples()
    {
        WaveformWidget wave; wave.resize(768, 480); wave.beginSession(92, false);
        PcmChunk chunk; chunk.sessionId = 92; chunk.frameStep = 16; chunk.frameCount = 1024;
        chunk.samples.fill(0, 128); wave.appendChunk(chunk);
        chunk.firstFrame = 2048; wave.appendChunk(chunk);
        wave.start_ = 0; wave.duration_ = 3072.0 / 44100;
        QVector<WavePeak> peaks = wave.livePeaks(0, 0, 192);
        QVERIFY(peaks[10].valid); QCOMPARE(peaks[10].low, qint16(0));
        QVERIFY(!peaks[90].valid); QVERIFY(peaks[150].valid);
        const qint64 total = wave.sources_[0].total;
        wave.appendChunk(chunk); QCOMPARE(wave.sources_[0].total, total);
        chunk.firstFrame = 1024; wave.appendChunk(chunk); QCOMPARE(wave.sources_[0].total, total);
        // Exercise multiple wraps, then compare bins against a full-frame oracle.
        for (int i = 3; i < 450; ++i) {
            if (i % 7 == 0) continue;
            chunk.firstFrame = i * 1024; chunk.samples.fill(qint16(i)); wave.appendChunk(chunk);
        }
        wave.fitAll(); peaks = wave.livePeaks(0, 0, 192);
        QVector<WavePeak> expected(192); const WaveformWidget::Source &s = wave.sources_[0];
        const qint64 origin = qint64(wave.start_ * 44100), span = qint64(wave.duration_ * 44100);
        for (qint64 f = qMax(origin, s.first); f < qMin(origin + span, s.total); ++f)
            if (s.valid[int(f % 220500)]) expected[int((f - origin) * 192 / span)].add(s.ring[int(f % 220500) * 2]);
        for (int i = 0; i < 192; ++i) {
            QCOMPARE(peaks[i].valid, expected[i].valid);
            if (peaks[i].valid) { QCOMPARE(peaks[i].low, expected[i].low); QCOMPARE(peaks[i].high, expected[i].high); }
        }
    }
    void fileAxisUsesVisibleWindow()
    {
        WaveformWidget wave; wave.resize(768, 480); wave.beginSession(93, false);
        WaveformWidget::Source &s = wave.sources_[0];
        s.path = "synthetic-view.wav"; s.info.frames = 441000;
        s.view.frameCount = 441000;
        for (int ch = 0; ch < 2; ++ch) {
            s.view.peaks[ch].resize(100);
            for (int i = 0; i < 100; ++i) s.view.peaks[ch][i].add(0);
            s.view.peaks[ch][0].add(30000); s.view.peaks[ch][99].add(200);
        }
        wave.start_ = 9.5; wave.duration_ = .5;
        QImage image(wave.size(), QImage::Format_RGB32); wave.render(&image);
        QCOMPARE(wave.axisLimit(), 256.0 / 32768);
        wave.start_ = 0; wave.duration_ = 10; wave.invalidateFrame(); wave.render(&image);
        QCOMPARE(wave.axisLimit(), 1.0);
    }
    void sweepContinuityWrapGapsAndBoundedPainting()
    {
        WaveformWidget wave; wave.resize(1920, 1080); wave.show(); wave.beginSession(101, false);
        PcmChunk chunk; chunk.sessionId = 101; chunk.frameStep = 16; chunk.frameCount = 1024;
        chunk.samples.resize(128);
        quint64 changedPixels = 0; int frames = 0, maxRects = 0; qint64 maxUs = 0;
        for (int block = 0; block < 600; ++block) {
            if (block % 29 == 10) continue; // real missing packet, never synthesized
            chunk.firstFrame = block*1024;
            for (int stream = 0; stream < 2; ++stream) {
                chunk.stream = stream;
                for (int i = 0; i < 64; ++i) {
                    const qint16 value = block % 29 < 3 ? 0 : qint16((i%2 ? -1 : 1) * (500 + block%11*30));
                    chunk.samples[2*i] = value / (stream+1); chunk.samples[2*i+1] = value / (2*(stream+1));
                }
                wave.appendChunk(chunk);
            }
            if (block % 11 != 0) continue;
            QElapsedTimer clock; clock.start(); const QRegion damage = wave.prepareSweep();
            maxUs = qMax(maxUs, clock.nsecsElapsed()/1000);
            maxRects = qMax(maxRects, damage.rectCount());
            const QRect plot = wave.plotRect(); QCOMPARE(plot.size(), QSize(960,400));
            QCOMPARE(wave.visibleDuration(), 3.0); QCOMPARE(wave.refreshMs_, 250);
            QVERIFY(wave.renderCacheBytes() < 1024*1024);
            const QRegion local = damage.translated(-plot.topLeft()).intersected(wave.sweepImage_.rect());
#if QT_VERSION >= 0x050800
            for (QRegion::const_iterator r = local.begin(); r != local.end(); ++r)
                changedPixels += quint64(r->width())*r->height();
#else
            foreach (const QRect &r, local.rects()) changedPixels += quint64(r.width())*r.height();
#endif
            ++frames;
            // Repainting the entire cached surface must match the incrementally
            // maintained image, including quiet columns and erased old traces.
            const QImage incremental = wave.sweepImage_.copy();
            wave.rasterSweep(wave.sweepImage_.rect());
            QCOMPARE(wave.sweepImage_, incremental);
            // Independent raw-frame oracle for all four envelopes.
            for (int lane = 0; lane < 4; ++lane) {
                QVector<WavePeak> expected(960);
                const WaveformWidget::Source &s = wave.sources_[lane/2];
                for (qint64 f = qMax(s.first, s.total - 132300 - 1024); f < s.total; ++f) {
                    const qint64 column = f*960/132300;
                    if (column <= wave.sweepHead_-960 || column > wave.sweepHead_) continue;
                    if (s.valid[int(f%220500)]) expected[int(column%960)].add(s.ring[int(f%220500)*2+lane%2]);
                }
                for (int x = 0; x < 960; ++x) {
                    const WavePeak actual = wave.sweepTags_[lane/2][x] > wave.sweepHead_-960 ? wave.cachedPeaks_[lane][x] : WavePeak();
                    QCOMPARE(actual.valid, expected[x].valid);
                    if (actual.valid) { QCOMPARE(actual.low, expected[x].low); QCOMPARE(actual.high, expected[x].high); }
                }
            }
        }
        QVERIFY(changedPixels < quint64(frames)*960*400/3);
        QVERIFY(maxRects <= 8);
        qDebug("SWEEP_PROBE frames=%d painted_fraction=%.4f prepare_max_us=%lld cache_bytes=%llu max_rects=%d",
            frames, double(changedPixels)/(frames*960.0*400), static_cast<long long>(maxUs),
            static_cast<unsigned long long>(wave.renderCacheBytes()), maxRects);
        QImage target(wave.size(), QImage::Format_RGB32);
        qint64 paintUs[2] = {0,0};
        for (int mode = 0; mode < 2; ++mode) {
            QElapsedTimer clock; clock.start();
            for (int i = 0; i < 50; ++i) {
                QPainter painter(&target);
                painter.setClipRect(mode ? QRect(wave.plotRect().topLeft(), QSize(80,400)) : wave.rect());
                wave.drawSweep(painter);
            }
            paintUs[mode] = clock.nsecsElapsed()/1000/50;
        }
        qDebug("SWEEP_BLIT desktop_only full_avg_us=%lld strip_avg_us=%lld",
            static_cast<long long>(paintUs[0]), static_cast<long long>(paintUs[1]));
        capture(wave, "1920-live-sweep");
        wave.togglePaused(); QImage frozen(wave.size(), QImage::Format_RGB32); wave.render(&frozen);
        QVERIFY(wave.plotRect().width() > 960); QVERIFY(wave.sweepImage_.isNull());
        const double axis = wave.axisLimit(0), outputAxis = wave.axisLimit(1), start = wave.visibleStart();
        chunk.firstFrame = 700000; chunk.samples.fill(30000); wave.appendChunk(chunk);
        QCOMPARE(wave.visibleStart(), start); QCOMPARE(wave.axisLimit(0), axis); QCOMPARE(wave.axisLimit(1), outputAxis);
        capture(wave, "1920-frozen-comparison");
        wave.togglePaused(); wave.render(&frozen);
        QCOMPARE(wave.axisLimit(0), axis); QCOMPARE(wave.axisLimit(1), 1.0);
        wave.hide(); const quint64 builds = wave.cacheBuilds_;
        chunk.firstFrame += 1024; wave.appendChunk(chunk); QTest::qWait(300); QCOMPARE(wave.cacheBuilds_, builds);
        wave.show(); QTest::qWait(30); QVERIFY(wave.cacheBuilds_ > builds);
        wave.endSession();
        // Presentation reference from the existing real input/output WAVs.
        // Replay belongs to this test only; the application has no demo backend.
        wave.beginSession(102, false);
        QByteArray pcm[2]; WavInfo info[2]; QString error;
        for (int stream = 0; stream < 2; ++stream) {
            QFile file(root_ + (stream ? "/tests/spatial/output_40e045.wav" : "/tests/spatial/input.wav"));
            QVERIFY(WavReader::readInfo(file, &info[stream], &error));
            QVERIFY(file.seek(info[stream].dataOffset)); pcm[stream] = file.readAll();
        }
        chunk.sessionId = 102;
        for (int frame = 0; frame < 198450; frame += 1024) {
            chunk.firstFrame = frame; chunk.frameCount = qMin(1024, 198450-frame);
            chunk.samples.resize(((chunk.frameCount+15)/16)*2);
            for (int stream = 0; stream < 2; ++stream) {
                chunk.stream = stream;
                for (int i = 0; i < chunk.samples.size()/2; ++i) for (int ch = 0; ch < 2; ++ch) {
                    const uchar *sample = reinterpret_cast<const uchar *>(pcm[stream].constData() + (frame+i*16)*4+ch*2);
                    chunk.samples[i*2+ch] = qint16(quint16(sample[0]) | quint16(sample[1]) << 8);
                }
                wave.appendChunk(chunk);
            }
            if ((frame/1024)%11 == 0) wave.prepareSweep();
        }
        wave.prepareSweep(); capture(wave, "1920-real-wav-replay-sweep");
        wave.togglePaused(); capture(wave, "1920-real-wav-replay-frozen"); wave.endSession();
    }
    void realFileUiAndBoardEmpty()
    {
        MainWindow window; window.resize(960, 664); window.show();
        WaveformWidget *wave = window.findChild<WaveformWidget *>("waveform");
        QLineEdit *input = window.findChild<QLineEdit *>("inputPath");
        QSignalSpy loaded(wave, SIGNAL(fileLoaded(int,QString)));
        input->setText(root_ + "/tests/spatial/input.wav");
        QVERIFY(QMetaObject::invokeMethod(&window, "loadInput")); QVERIFY(waitFor(loaded));
        wave->openFile(1, root_ + "/tests/spatial/output_40e045.wav"); QVERIFY(waitFor(loaded, 2));
        QTest::qWait(150); capture(window, "800-wave-files");
        QTest::mouseClick(wave, Qt::LeftButton, Qt::NoModifier, QPoint(300, 100)); QTest::qWait(150);
        capture(window, "800-wave-cursor");
        wave->zoomIn(); wave->zoomIn(); QTest::qWait(150); capture(window, "800-wave-zoom");
        input->clear(); QVERIFY(QMetaObject::invokeMethod(&window, "loadInput")); wave->clearSource(1);
        QCOMPARE(wave->retainedFrames(0), qint64(0)); QVERIFY(!wave->hasFile(0)); QVERIFY(!wave->hasFile(1));
        capture(window, "800-board-empty");
        QTest::mouseClick(window.findChild<QPushButton *>("start"), Qt::LeftButton);
        QVERIFY(window.findChild<QLabel *>("errorBanner")->isVisible());
        QCOMPARE(window.findChild<QStackedWidget *>("pages")->currentIndex(), 0);
        verifyBounds(window); capture(window, "800-validation");
    }
};
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName("ex04-tests"); app.setApplicationName("ui-tests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::tempPath() + "/ex04-ui-settings");
    qRegisterMetaType<PcmChunk>("PcmChunk");
#if QT_VERSION >= 0x050000
    app.setStyle(QStyleFactory::create("Fusion"));
#endif
    QFont font("WenQuanYi Micro Hei");
    const QByteArray testFont = qgetenv("EX04_TEST_FONT");
    if (!testFont.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(QString::fromLocal8Bit(testFont));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        if (!families.isEmpty()) font.setFamily(families.first());
    }
    font.setPixelSize(14); app.setFont(font);
    QFile theme(":/ui/theme.qss"); if (theme.open(QIODevice::ReadOnly)) app.setStyleSheet(QString::fromUtf8(theme.readAll()));
    UiTest test; return QTest::qExec(&test, argc, argv);
}
#include "test_ui.moc"
