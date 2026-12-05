#include "MainWindow.h"
#include "DirectionPicker.h"
#include "WaveformWidget.h"
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QScrollArea>
#include <QTabWidget>
#include <QTextCursor>
#include <QTemporaryFile>
#include <QVBoxLayout>
#include <cstdio>

static QString tr8(const char *text) { return QString::fromUtf8(text); }
static QPushButton *button(const char *text, const char *name, QWidget *parent)
{
    QPushButton *b = new QPushButton(tr8(text), parent);
    b->setObjectName(name);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
static QLabel *label(const char *text, QWidget *parent, const char *role = "muted")
{
    QLabel *l = new QLabel(tr8(text), parent);
    l->setProperty("role", role);
    return l;
}
static QWidget *pathRow(QLineEdit *edit, QPushButton *browse, QWidget *parent)
{
    QWidget *row = new QWidget(parent);
    QHBoxLayout *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    edit->setMinimumWidth(70);
    layout->addWidget(edit, 1);
    browse->setFixedWidth(54);
    layout->addWidget(browse);
    return row;
}
static QString algorithmLabel(const QString &algorithm)
{
    if (algorithm == "spatial") return tr8("单声源空间定位");
    if (algorithm == "dual") return tr8("双声源空间定位");
    if (algorithm == "room") return tr8("距离与房间感 · 单声源");
    if (algorithm == "room-dual") return tr8("距离与房间感 · 双声源");
    if (algorithm == "motion") return tr8("单声源运动");
    if (algorithm == "passthrough") return tr8("直通");
    if (algorithm == "swap") return tr8("左右声道交换");
    if (algorithm == "speed2") return tr8("倍速 ×2");
    return algorithm;
}

static QString motionDimensions(const MotionConfig &c)
{
    QString dimensions;
    if(c.trajectory==1) dimensions=tr8("半径 ")+QString::number(c.radius/10.0,'f',1)+
        tr8(" · 后向偏心 ")+QString::number(c.eccentricity/10.0,'f',1)+
        tr8(" · 距离 ")+QString::number((c.radius-c.eccentricity)/10.0,'f',1)+
        "～"+QString::number((c.radius+c.eccentricity)/10.0,'f',1)+
        (c.clockwise ? tr8(" · 顺时针") : tr8(" · 逆时针"));
    else if(c.trajectory==2) dimensions=tr8("端点 ±")+QString::number(c.extent/10.0,'f',1)+
        tr8(" · 前方偏移 ")+QString::number(c.offset/10.0,'f',1);
    else if(c.trajectory==4) return tr8("前高 +40° · 后低 −40° · 左右等高 · 半径 2.0");
    else if(c.trajectory==5) return tr8("正前方竖直圆 · 圆心距离 3.0 · 半径 2.0");
    else dimensions=tr8("近端 ")+QString::number(c.nearDistance/10.0,'f',1)+
        tr8(" · 远端 ")+QString::number(c.farDistance/10.0,'f',1);
    return dimensions+tr8(" · 朝向 ")+QString::number(c.bearing)+tr8("°");
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), board_(this), ipc_(this), invalidField_(0),
      session_(0), closing_(false), preview_(0), autoPlay_(false), playing_(false)
{
    motionPaused_=false; motionRestartToken_=0;
    setObjectName("mainWindow");
    setWindowTitle(tr8("异构多核音频处理 63组"));
    setMinimumSize(800, 480);
    QWidget *central = new QWidget(this);
    QVBoxLayout *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0); root->setSpacing(0);
    QFrame *header = new QFrame(central); header->setObjectName("header");
    QHBoxLayout *head = new QHBoxLayout(header);
    head->setContentsMargins(16, 8, 16, 8); head->setSpacing(8);
    QLabel *title = label("异构多核音频处理 63组", header, "section");
    title->setObjectName("applicationTitle"); head->addWidget(title);
    head->addSpacing(16);
    navigation_ = new QButtonGroup(this);
    const char *navNames[] = {"波形", "参数", "诊断"};
    const char *navIds[] = {"navWave", "navParameters", "navDiagnostics"};
    for (int i = 0; i < 3; ++i) {
        QPushButton *b = button(navNames[i], navIds[i], header);
        b->setCheckable(true); b->setProperty("role", "nav"); b->setFixedWidth(62);
        navigation_->addButton(b, i); head->addWidget(b);
    }
    navigation_->button(0)->setChecked(true);
    head->addStretch();
    head->addWidget(label("板端", header, "badge"));
    QPushButton *exit = button("退出", "exit", header); exit->setProperty("role", "quiet");
    head->addWidget(exit);
    root->addWidget(header);
    error_ = label("", central, "error"); error_->setObjectName("errorBanner");
    error_->setWordWrap(true); error_->hide(); root->addWidget(error_);
    pages_ = new QStackedWidget(central); pages_->setObjectName("pages");
    pages_->addWidget(buildWavePage());
    parameterPage_ = buildParameterPage(); pages_->addWidget(parameterPage_);
    pages_->addWidget(buildDiagnosticPage());
    root->addWidget(pages_, 1);
    QFrame *footer = new QFrame(central); footer->setObjectName("footer");
    QHBoxLayout *foot = new QHBoxLayout(footer); foot->setContentsMargins(16, 9, 16, 9);
    QVBoxLayout *meta = new QVBoxLayout; meta->setSpacing(3);
    summary_ = label("", footer, "summary"); status_ = label("就绪", footer, "muted");
    summary_->setObjectName("taskSummary"); status_->setObjectName("runStatus");
    meta->addWidget(summary_); meta->addWidget(status_); foot->addLayout(meta, 1);
    start_ = button("开始运行", "start", footer); start_->setProperty("role", "primary");
    stop_ = button("停止", "stop", footer); start_->setFixedWidth(112); stop_->setFixedWidth(72);
    foot->addWidget(start_); foot->addWidget(stop_); root->addWidget(footer);
    setCentralWidget(central);

#if QT_VERSION >= 0x060000
    connect(navigation_, SIGNAL(idClicked(int)), this, SLOT(navigate(int)));
#else
    connect(navigation_, SIGNAL(buttonClicked(int)), this, SLOT(navigate(int)));
#endif
    connect(exit, SIGNAL(clicked()), this, SLOT(close()));
    connect(mode_, SIGNAL(currentIndexChanged(int)), this, SLOT(updateMode()));
    connect(algorithm_, SIGNAL(currentIndexChanged(int)), this, SLOT(roomEdited()));
    connect(continuous_, SIGNAL(toggled(bool)), this, SLOT(updateFields()));
    connect(saveOutput_, SIGNAL(toggled(bool)), this, SLOT(updateFields()));
    connect(input_, SIGNAL(editingFinished()), this, SLOT(loadInput()));
    connect(start_, SIGNAL(clicked()), this, SLOT(startAudio()));
    connect(stop_, SIGNAL(clicked()), this, SLOT(stopAudio()));
    connect(&board_, SIGNAL(controlChanged()), this, SLOT(updateBusy()));
    connect(&board_, SIGNAL(configurationApplied(QString)), this, SLOT(configurationApplied(QString)));
    connect(&board_, SIGNAL(configurationRejected(QString)), this, SLOT(configurationRejected(QString)));
    connect(&board_, SIGNAL(motionStatus(QString)), motionStatus_, SLOT(setText(QString)));
    connect(wave_, SIGNAL(fileLoaded(int,QString)), this, SLOT(waveformLoaded(int,QString)));
    connect(wave_, SIGNAL(fileError(int,QString)), this, SLOT(waveformError(int,QString)));
    connect(wave_, SIGNAL(loadingChanged()), this, SLOT(updateBusy()));
    connect(wave_, SIGNAL(pausedChanged(bool)), this, SLOT(updatePause(bool)));
    connect(&board_, SIGNAL(log(QString)), this, SLOT(appendLog(QString)));
    connect(&board_, SIGNAL(stateChanged(QString)), this, SLOT(setState(QString)));
    connect(&board_, SIGNAL(finished(bool,QString)), this, SLOT(pipelineFinished(bool,QString)));
    connect(&board_, SIGNAL(waveformReady(PcmChunk)), wave_, SLOT(appendChunk(PcmChunk)));
    connect(&board_, SIGNAL(finished(bool,QString)), wave_, SLOT(endSession()));
    connect(&ipc_, SIGNAL(log(QString)), this, SLOT(appendLog(QString)));
    connect(wave_, SIGNAL(log(QString)), this, SLOT(appendLog(QString)));
    connect(&ipc_, SIGNAL(message(uint,QString)), this, SLOT(showMessage(uint,QString)));
    connect(&ipc_, SIGNAL(finished(bool,QString)), this, SLOT(ipcFinished(bool,QString)));
    roomTimer_.setSingleShot(true); roomTimer_.setInterval(100);
    connect(&roomTimer_, SIGNAL(timeout()), this, SLOT(submitRoom()));
    updateMode();
    appendLog(tr8("界面就绪 · 板端处理"));
}

QWidget *MainWindow::buildWavePage()
{
    QWidget *page = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(page); layout->setContentsMargins(16, 10, 16, 6); layout->setSpacing(8);
    QHBoxLayout *toolbar = new QHBoxLayout; toolbar->setSpacing(6);
    toolbar->addStretch();
    importInput_ = button("输入 WAV", "importInput", page);
    importOutput_ = button("对比 WAV", "importComparison", page);
    QCheckBox *autoY = new QCheckBox(tr8("自动纵轴"), page);
    autoY->setObjectName("autoYAxis"); autoY->setChecked(true);
    QPushButton *minus = button("−", "zoomOut", page), *plus = button("+", "zoomIn", page);
    minus->setFixedWidth(36); plus->setFixedWidth(36);
    minus->setAccessibleName(tr8("缩小波形")); plus->setAccessibleName(tr8("放大波形"));
    QPushButton *fit = button("全览", "fitWave", page);
    pause_ = button("暂停观察", "pauseWave", page);
    play_ = button("试听结果", "playResult", page);
    toolbar->addWidget(importInput_); toolbar->addWidget(importOutput_);
    toolbar->addWidget(autoY);
    toolbar->addSpacing(6); toolbar->addWidget(minus); toolbar->addWidget(plus);
    toolbar->addWidget(fit); toolbar->addWidget(pause_); layout->addLayout(toolbar);
    toolbar->addWidget(play_);
    wave_ = new WaveformWidget(page); layout->addWidget(wave_, 1);
    connect(importInput_, SIGNAL(clicked()), this, SLOT(browseInput()));
    connect(importOutput_, SIGNAL(clicked()), this, SLOT(browseComparison()));
    connect(minus, SIGNAL(clicked()), wave_, SLOT(zoomOut()));
    connect(plus, SIGNAL(clicked()), wave_, SLOT(zoomIn()));
    connect(fit, SIGNAL(clicked()), wave_, SLOT(fitAll()));
    connect(pause_, SIGNAL(clicked()), wave_, SLOT(togglePaused()));
    connect(play_, SIGNAL(clicked()), this, SLOT(playResult()));
    connect(autoY, SIGNAL(toggled(bool)), wave_, SLOT(setAutoScale(bool)));
    return page;
}

QWidget *MainWindow::buildParameterPage()
{
    QWidget *page = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(page); layout->setContentsMargins(16, 10, 16, 10); layout->setSpacing(10);
    QHBoxLayout *heading = new QHBoxLayout;
    heading->addWidget(label("任务参数", page, "section")); heading->addStretch();
    mode_ = new QComboBox(page); mode_->setObjectName("mode"); mode_->setMinimumWidth(180);
    mode_->addItem(tr8("文件处理"), "file"); mode_->addItem(tr8("实时处理"), "audio"); mode_->addItem(tr8("录音"), "record");
    heading->addWidget(mode_); layout->addLayout(heading);
    QHBoxLayout *columns = new QHBoxLayout; columns->setSpacing(14);
    QGroupBox *source = new QGroupBox(tr8("音源与输出"), page);
    sourceControls_ = source;
    QVBoxLayout *src = new QVBoxLayout(source); src->setSpacing(8); src->setContentsMargins(12, 24, 12, 12);
    input_ = new QLineEdit(source); input_->setObjectName("inputPath");
    inputRow_ = new QWidget(source); QVBoxLayout *in = new QVBoxLayout(inputRow_);
    in->setContentsMargins(0, 0, 0, 0); in->setSpacing(4); in->addWidget(label("输入文件", source));
    QPushButton *inputBrowse = button("选择", "browseInput", source);
    in->addWidget(pathRow(input_, inputBrowse, source)); src->addWidget(inputRow_);
    durationRow_ = new QWidget(source); QHBoxLayout *dur = new QHBoxLayout(durationRow_);
    dur->setContentsMargins(0, 0, 0, 0); dur->setSpacing(8);
    seconds_ = new QSpinBox(source); seconds_->setObjectName("seconds"); seconds_->setRange(1, 2147);
    seconds_->setValue(5); seconds_->setSuffix(tr8(" 秒"));
    continuous_ = new QCheckBox(tr8("持续运行"), source); continuous_->setObjectName("continuous");
    dur->addWidget(label("时长", source)); dur->addWidget(seconds_, 1); dur->addWidget(continuous_);
    src->addWidget(durationRow_);
    saveOutput_ = new QCheckBox(tr8("保存处理结果"), source); saveOutput_->setObjectName("saveOutput");
    src->addWidget(saveOutput_);
    output_ = new QLineEdit(source); output_->setObjectName("outputPath");
    outputRow_ = new QWidget(source); QVBoxLayout *out = new QVBoxLayout(outputRow_);
    out->setContentsMargins(0, 0, 0, 0); out->setSpacing(4); out->addWidget(label("保存位置", source));
    QPushButton *outputBrowse = button("选择", "browseOutput", source);
    out->addWidget(pathRow(output_, outputBrowse, source)); src->addWidget(outputRow_);
    src->addStretch();
    columns->addWidget(source, 1);
    QGroupBox *effect = new QGroupBox(tr8("声音处理"), page);
    QVBoxLayout *fx = new QVBoxLayout(effect); fx->setContentsMargins(12, 22, 12, 10); fx->setSpacing(6);
    algorithm_ = new QComboBox(effect); algorithm_->setObjectName("algorithm"); fx->addWidget(algorithm_);
    directions_ = new QWidget(effect); QVBoxLayout *directionLayout = new QVBoxLayout(directions_);
    directionLayout->setContentsMargins(0, 0, 0, 0); directionLayout->setSpacing(4);
    QHBoxLayout *angleLabels = new QHBoxLayout;
    angleLabels->addSpacing(42); angleLabels->addWidget(label("仰角", directions_), 1);
    angleLabels->addWidget(label("方位角", directions_), 1); directionLayout->addLayout(angleLabels);
    single_ = new DirectionPicker(tr8("声源"), SoundDirection(0, 0), directions_); single_->setObjectName("singleDirection");
    sourceA_ = new DirectionPicker("A", SoundDirection(0, 270), directions_); sourceA_->setObjectName("sourceA");
    sourceB_ = new DirectionPicker("B", SoundDirection(0, 90), directions_); sourceB_->setObjectName("sourceB");
    directionLayout->addWidget(single_); directionLayout->addWidget(sourceA_); directionLayout->addWidget(sourceB_);
    fx->addWidget(directions_);
    roomControls_ = new QWidget(effect); roomControls_->setObjectName("roomControls");
    QVBoxLayout *room = new QVBoxLayout(roomControls_); room->setContentsMargins(0,0,0,0); room->setSpacing(4);
    QHBoxLayout *preset = new QHBoxLayout; preset->setSpacing(6);
    preset->addWidget(label("房间", roomControls_));
    roomPreset_ = new QComboBox(roomControls_); roomPreset_->setObjectName("roomPreset");
    roomPreset_->addItem(tr8("干声"),0); roomPreset_->addItem(tr8("小房间"),1); roomPreset_->addItem(tr8("大厅"),2);
    roomPreset_->setCurrentIndex(1); preset->addWidget(roomPreset_);
    preset->addWidget(label("相对距离 · 近—远",roomControls_),1); room->addLayout(preset);
    distanceControls_=new QWidget(roomControls_);
    QHBoxLayout *distances = new QHBoxLayout(distanceControls_); distances->setContentsMargins(0,0,0,0); distances->setSpacing(4);
    distanceA_ = new QSlider(Qt::Horizontal,roomControls_); distanceA_->setObjectName("distanceA");
    distanceB_ = new QSlider(Qt::Horizontal,roomControls_); distanceB_->setObjectName("distanceB");
    distanceA_->setRange(10,80); distanceB_->setRange(10,80); distanceA_->setValue(10); distanceB_->setValue(10);
    distanceA_->setMinimumWidth(50); distanceB_->setMinimumWidth(50);
    distanceALabel_ = label("1.0",roomControls_); distanceBLabel_ = label("1.0",roomControls_);
    distanceALabel_->setMinimumWidth(24); distanceBLabel_->setMinimumWidth(24);
    distances->addWidget(label("A",roomControls_)); distances->addWidget(distanceA_,1); distances->addWidget(distanceALabel_);
    distanceBRow_ = new QWidget(roomControls_); QHBoxLayout *db = new QHBoxLayout(distanceBRow_);
    db->setContentsMargins(0,0,0,0); db->setSpacing(4);
    db->addWidget(label("B",roomControls_)); db->addWidget(distanceB_,1); db->addWidget(distanceBLabel_);
    distances->addWidget(distanceBRow_,1); room->addWidget(distanceControls_); fx->addWidget(roomControls_);
    motionControls_=new QWidget(effect); motionControls_->setObjectName("motionControls");
    QVBoxLayout *motionLayout=new QVBoxLayout(motionControls_); motionLayout->setContentsMargins(0,0,0,0); motionLayout->setSpacing(4);
    QHBoxLayout *path=new QHBoxLayout;
    trajectory_=new QComboBox(motionControls_); trajectory_->setObjectName("motionTrajectory");
    trajectory_->addItem(tr8("绕头圆周"),1); trajectory_->addItem(tr8("前方横穿"),2); trajectory_->addItem(tr8("径向往返"),3);
    trajectory_->addItem(tr8("40°前高后低斜圈"),4); trajectory_->addItem(tr8("正前方竖直圆周"),5);
    motionPeriod_=new QSpinBox(motionControls_); motionPeriod_->setObjectName("motionPeriod");
    motionPeriod_->setRange(4,60); motionPeriod_->setValue(12); motionPeriod_->setSuffix(tr8(" 秒"));
    path->addWidget(trajectory_,1); path->addWidget(label("周期",motionControls_)); path->addWidget(motionPeriod_); motionLayout->addLayout(path);
    QDoubleSpinBox **spins[]={&motionRadius_,&motionExtent_,&motionOffset_,&motionNear_,&motionFar_};
    const char *spinNames[]={"motionRadius","motionExtent","motionOffset","motionNear","motionFar"};
    const double defaults[]={2.0,4.0,1.5,1.0,6.0};
    for(int i=0;i<5;++i) {
        *spins[i]=new QDoubleSpinBox(motionControls_); (*spins[i])->setObjectName(spinNames[i]);
        (*spins[i])->setRange(1.0,i==1 || i==2 ? 7.0 : 8.0); (*spins[i])->setDecimals(1);
        (*spins[i])->setSingleStep(0.1); (*spins[i])->setValue(defaults[i]); (*spins[i])->setMinimumWidth(65);
        connect(*spins[i],SIGNAL(valueChanged(double)),this,SLOT(motionEdited()));
    }
    motionCircleRow_=new QWidget(motionControls_); QHBoxLayout *circle=new QHBoxLayout(motionCircleRow_);
    circle->setContentsMargins(0,0,0,0); circle->addWidget(label("半径",motionCircleRow_)); circle->addWidget(motionRadius_,1);
    motionEccentricity_=new QDoubleSpinBox(motionCircleRow_); motionEccentricity_->setObjectName("motionEccentricity");
    motionEccentricity_->setRange(0.0,1.0); motionEccentricity_->setDecimals(1); motionEccentricity_->setSingleStep(0.1);
    motionEccentricity_->setToolTip(tr8("0 为同心圆；增大后圆心向轨迹后方偏移，前近后远。偏移方向随轨迹朝向旋转。"));
    circle->addWidget(label("后向偏心",motionCircleRow_)); circle->addWidget(motionEccentricity_,1);
    connect(motionEccentricity_,SIGNAL(valueChanged(double)),this,SLOT(motionEdited()));
    motionClockwise_=new QComboBox(motionCircleRow_); motionClockwise_->setObjectName("motionClockwise");
    motionClockwise_->addItem(tr8("顺时针"),1); motionClockwise_->addItem(tr8("逆时针"),0); circle->addWidget(motionClockwise_,1);
    motionLineRow_=new QWidget(motionControls_); QHBoxLayout *line=new QHBoxLayout(motionLineRow_);
    line->setContentsMargins(0,0,0,0); line->addWidget(label("左右端点 ±",motionLineRow_)); line->addWidget(motionExtent_,1);
    line->addWidget(label("前方偏移",motionLineRow_)); line->addWidget(motionOffset_,1);
    motionRadialRow_=new QWidget(motionControls_); QHBoxLayout *radial=new QHBoxLayout(motionRadialRow_);
    radial->setContentsMargins(0,0,0,0); radial->addWidget(label("近端",motionRadialRow_)); radial->addWidget(motionNear_,1);
    radial->addWidget(label("远端",motionRadialRow_)); radial->addWidget(motionFar_,1);
    motionLayout->addWidget(motionCircleRow_); motionLayout->addWidget(motionLineRow_); motionLayout->addWidget(motionRadialRow_);
    QHBoxLayout *bearing=new QHBoxLayout;
    motionBearing_=new QSpinBox(motionControls_); motionBearing_->setObjectName("motionBearing");
    motionBearing_->setRange(0,359); motionBearing_->setSuffix(tr8("°"));
    QLabel *bearingLabel=label("轨迹朝向",motionControls_); bearingLabel->setObjectName("motionBearingLabel");
    bearing->addWidget(bearingLabel); bearing->addWidget(motionBearing_);
    bearing->addWidget(label("相对距离 · 近—远",motionControls_),1); motionLayout->addLayout(bearing);
    QHBoxLayout *actions=new QHBoxLayout;
    motionPause_=button("暂停运动","motionPause",motionControls_); motionRestart_=button("重新开始","motionRestart",motionControls_);
    actions->addWidget(motionPause_); actions->addWidget(motionRestart_); motionLayout->addLayout(actions);
    motionStatus_=label("",motionControls_); motionStatus_->setObjectName("motionStatus"); motionStatus_->setWordWrap(true);
    motionLayout->addWidget(motionStatus_); fx->addWidget(motionControls_);
    connect(trajectory_,SIGNAL(currentIndexChanged(int)),this,SLOT(motionTrajectoryChanged()));
    connect(motionPeriod_,SIGNAL(valueChanged(int)),this,SLOT(motionEdited()));
    connect(motionBearing_,SIGNAL(valueChanged(int)),this,SLOT(motionEdited()));
    connect(motionClockwise_,SIGNAL(currentIndexChanged(int)),this,SLOT(motionEdited()));
    connect(motionPause_,SIGNAL(clicked()),this,SLOT(toggleMotion()));
    connect(motionRestart_,SIGNAL(clicked()),this,SLOT(restartMotion()));
    target_ = label("",effect); target_->setObjectName("targetConfiguration"); target_->setWordWrap(true); fx->addWidget(target_);
    connect(distanceA_,SIGNAL(valueChanged(int)),this,SLOT(roomEdited()));
    connect(distanceB_,SIGNAL(valueChanged(int)),this,SLOT(roomEdited()));
    connect(distanceA_,SIGNAL(sliderReleased()),this,SLOT(roomReleased()));
    connect(distanceB_,SIGNAL(sliderReleased()),this,SLOT(roomReleased()));
    connect(roomPreset_,SIGNAL(currentIndexChanged(int)),this,SLOT(roomEdited()));
    connect(single_,SIGNAL(changed()),this,SLOT(roomEdited()));
    connect(sourceA_,SIGNAL(changed()),this,SLOT(roomEdited()));
    connect(sourceB_,SIGNAL(changed()),this,SLOT(roomEdited()));
    apply_ = button("应用配置", "applyConfiguration", effect);
    applied_ = label("未应用", effect); applied_->setWordWrap(true);
    applied_->setObjectName("appliedConfiguration");
    fx->addWidget(apply_); fx->addWidget(applied_); fx->addStretch();
    connect(apply_, SIGNAL(clicked()), this, SLOT(applyConfiguration()));
    QScrollArea *effectScroll=new QScrollArea(page); effectScroll->setObjectName("effectScroll");
    effectScroll->setWidgetResizable(true); effectScroll->setFrameShape(QFrame::NoFrame);
    effectScroll->setWidget(effect); columns->addWidget(effectScroll,1); layout->addLayout(columns, 1);
    connect(inputBrowse, SIGNAL(clicked()), this, SLOT(browseInput()));
    connect(outputBrowse, SIGNAL(clicked()), this, SLOT(browseOutput()));
    return page;
}

QWidget *MainWindow::buildDiagnosticPage()
{
    QWidget *page = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(page); layout->setContentsMargins(16, 10, 16, 10); layout->setSpacing(8);
    directory_ = new QLineEdit(page); directory_->setObjectName("businessDirectory");
    directory_->setText(QSettings().value("arm/businessDirectory", "/home/root/ex04_syslink_dsp/release").toString());
    QPushButton *browse = button("选择", "browseDirectory", page);
    directoryRow_ = new QWidget(page);
    QHBoxLayout *directoryLayout = new QHBoxLayout(directoryRow_);
    directoryLayout->setContentsMargins(0, 0, 0, 0); directoryLayout->setSpacing(8);
    directoryLayout->addWidget(label("工作目录", directoryRow_));
    directoryLayout->addWidget(pathRow(directory_, browse, directoryRow_), 1);
    layout->addWidget(directoryRow_);
    connect(browse, SIGNAL(clicked()), this, SLOT(browseDirectory()));
    QHBoxLayout *header = new QHBoxLayout;
    header->addWidget(label("运行诊断", page, "section")); header->addStretch();
    QPushButton *clear = button("清空", "clearLog", page), *save = button("保存日志", "saveLog", page);
    header->addWidget(clear); header->addWidget(save); layout->addLayout(header);
    log_ = new QPlainTextEdit(page); log_->setObjectName("log"); log_->setReadOnly(true); log_->setMaximumBlockCount(1500);
    QTabWidget *tabs = new QTabWidget(page); tabs->setObjectName("diagnosticTabs");
    tabs->addTab(log_, tr8("日志"));
    QScrollArea *configuration = new QScrollArea(tabs);
    configuration->setObjectName("configurationDeclarations"); configuration->setWidgetResizable(true);
    configuration->setFrameShape(QFrame::NoFrame);
    QWidget *settings = new QWidget(configuration);
    settings->setObjectName("configurationSettings");
    QFormLayout *form = new QFormLayout(settings);
    form->setContentsMargins(12, 8, 12, 8); form->setSpacing(4);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    const char *keys[] = {"音频格式", "方位基准", "实时波形", "扫屏策略", "波形操作", "移动音效", "实时控制", "文件试听"};
    const char *values[] = {
        "44.1 kHz · 双声道 · PCM 16",
        "前 0° · 右 90° · 后 180° · 左 270°",
        "3 秒 / 屏 · 输入与输出 L/R 共用纵轴 · 1/16 点抽样",
        "扫描线右侧保留上一轮数据",
        "暂停后可缩放、查看连续时间",
        "圆周 / 前方横穿 / 径向往返；按音频帧推进；暂停运动时声音继续",
        "房间参数自动提交；其他参数点击“应用配置”提交，以后端确认为准",
        "未保存结果时使用临时 WAV，处理完成后自动试听"
    };
    for (int i = 0; i < 8; ++i) {
        QLabel *value = label(values[i], settings, "configurationValue"); value->setWordWrap(true);
        form->addRow(label(keys[i], settings), value);
    }
    configuration->setWidget(settings); tabs->addTab(configuration, tr8("配置声明"));
    layout->addWidget(tabs, 1);
    QHBoxLayout *checks = new QHBoxLayout; checks->setSpacing(6);
    smokeAlgorithm_ = new QComboBox(page); smokeAlgorithm_->setObjectName("smokeAlgorithm");
    foreach (const QString &a, RunRequest::algorithms("smoke")) smokeAlgorithm_->addItem(algorithmLabel(a), a);
    smoke_ = button("链路自检", "smoke", page); sync_ = button("信号量", "ipcSync", page);
    data_ = button("共享内存", "ipcData", page); ipcStop_ = button("停止验证", "ipcStop", page);
    checks->addWidget(smokeAlgorithm_); checks->addWidget(smoke_); checks->addSpacing(6);
    checks->addWidget(sync_); checks->addWidget(data_); checks->addWidget(ipcStop_); checks->addStretch();
    ipcStatus_ = label("IPC 就绪", page); checks->addWidget(ipcStatus_); layout->addLayout(checks);
    connect(clear, SIGNAL(clicked()), log_, SLOT(clear())); connect(save, SIGNAL(clicked()), this, SLOT(saveLog()));
    connect(smoke_, SIGNAL(clicked()), this, SLOT(startSmoke()));
    connect(sync_, SIGNAL(clicked()), this, SLOT(startSync())); connect(data_, SIGNAL(clicked()), this, SLOT(startData()));
    connect(ipcStop_, SIGNAL(clicked()), this, SLOT(stopIpc()));
    return page;
}

QString MainWindow::mode() const { return mode_->itemData(mode_->currentIndex()).toString(); }
QString MainWindow::algorithm() const { return algorithm_->itemData(algorithm_->currentIndex()).toString(); }
QString MainWindow::absolutePath(const QString &path) const { return QDir(directory_->text()).absoluteFilePath(path); }
void MainWindow::navigate(int page) { pages_->setCurrentIndex(page); navigation_->button(page)->setChecked(true); }
void MainWindow::updateMode()
{
    const QString previous = algorithm();
    algorithm_->blockSignals(true); algorithm_->clear();
    QStringList choices = RunRequest::algorithms(mode());
    if (choices.contains("spatial")) { choices.removeAll("spatial"); choices.prepend("spatial"); }
    if (choices.contains("dual")) { choices.removeAll("dual"); choices.insert(1, "dual"); }
    foreach (const QString &a, choices) algorithm_->addItem(algorithmLabel(a), a);
    const int found = algorithm_->findData(previous);
    if (found >= 0) algorithm_->setCurrentIndex(found);
    if (mode() == "record") algorithm_->addItem(tr8("原始录音"), "");
    algorithm_->blockSignals(false);
    clearError(); updateFields();
}
void MainWindow::updateFields()
{
    const QString m = mode(), a = algorithm();
    inputRow_->setVisible(m == "file"); durationRow_->setVisible(m != "file");
    seconds_->setEnabled(!continuous_->isChecked());
    const bool canSave = m != "audio";
    saveOutput_->setVisible(m != "record" && canSave);
    outputRow_->setVisible(m == "record" || (canSave && saveOutput_->isChecked()));
    algorithm_->setEnabled(m != "record");
    const bool motion=a=="motion", room = a == "room" || a == "room-dual" || motion, dual = a == "dual" || a == "room-dual";
    directions_->setVisible(m != "record" && !motion && (a == "spatial" || dual || room));
    single_->setVisible(a == "spatial" || a == "room"); sourceA_->setVisible(dual); sourceB_->setVisible(dual);
    roomControls_->setVisible(m != "record" && room); distanceBRow_->setVisible(a == "room-dual");
    distanceControls_->setVisible(!motion); motionControls_->setVisible(m!="record" && motion);
    motionCircleRow_->setVisible(trajectory_->currentIndex()==0);
    motionLineRow_->setVisible(trajectory_->currentIndex()==1);
    motionRadialRow_->setVisible(trajectory_->currentIndex()==2);
    motionBearing_->setVisible(trajectory_->currentIndex()<3);
    findChild<QLabel *>("motionBearingLabel")->setVisible(trajectory_->currentIndex()<3);
    motionPause_->setText(motionPaused_ ? tr8("继续运动") : tr8("暂停运动"));
    target_->setVisible(m != "record" && room);
    apply_->setVisible(!room); // Room controls apply automatically with bounded coalescing.
    if (!room) roomTimer_.stop();
    target_->setText(tr8("目标：") + roomPreset_->currentText() + QString(" · A %1").arg(distanceA_->value()/10.0,0,'f',1) +
                     (dual ? QString(" · B %1").arg(distanceB_->value()/10.0,0,'f',1) : QString()));
    if(motion) {
        target_->setText(tr8("目标：")+trajectory_->currentText()+" · "+roomPreset_->currentText()+
            QString(" · %1 s").arg(motionPeriod_->value())+(motionPaused_ ? tr8(" · 暂停") : tr8(" · 运动"))+
            "\n"+motionDimensions(request().motion));
        const QString error=request().validate(false);
        if(!error.isEmpty()) target_->setText(tr8("目标无效：")+error);
    }
    if (!board_.isBusy()) summary_->setText(mode_->currentText() + tr8("  ·  ") + algorithm_->currentText());
    updateBusy();
}
void MainWindow::updateBusy()
{
    const bool busy = board_.isBusy();
    const bool editable = !busy && !ipc_.isBusy() && !closing_;
    const bool liveControl = board_.canConfigure() && !closing_;
    parameterPage_->setEnabled(!closing_ && !ipc_.isBusy()); directoryRow_->setEnabled(editable);
    sourceControls_->setEnabled(editable); mode_->setEnabled(editable);
    algorithm_->setEnabled((editable || liveControl) && mode() != "record");
    directions_->setEnabled(editable || liveControl);
    roomControls_->setEnabled(editable || liveControl);
    motionControls_->setEnabled(editable || liveControl);
    apply_->setEnabled(liveControl);
    play_->setEnabled(editable && !board_.isBlocked() && !resultPath_.isEmpty());
    importInput_->setEnabled(editable); importOutput_->setEnabled(editable);
    start_->setEnabled(editable && !board_.isBlocked() && !wave_->isLoading());
    stop_->setEnabled(busy && !closing_);
    smoke_->setEnabled(editable && !board_.isBlocked()); smokeAlgorithm_->setEnabled(editable);
    sync_->setEnabled(editable); data_->setEnabled(editable); ipcStop_->setEnabled(ipc_.isBusy() && !closing_);
}
void MainWindow::clearError()
{
    error_->hide();
    if (invalidField_) {
        invalidField_->setProperty("invalid", false); invalidField_->style()->unpolish(invalidField_);
        invalidField_->style()->polish(invalidField_); invalidField_ = 0;
    }
}
void MainWindow::parameterError(const QString &message, QWidget *field)
{
    clearError(); error_->setText(message); error_->show(); navigate(1);
    if (field) {
        invalidField_ = field; field->setProperty("invalid", true);
        field->style()->unpolish(field); field->style()->polish(field); field->setFocus();
    }
}
void MainWindow::browseDirectory()
{
    const QString path = QFileDialog::getExistingDirectory(this, tr8("选择工作目录"), directory_->text());
    if (!path.isEmpty()) { directory_->setText(path); QSettings().setValue("arm/businessDirectory", path); }
}
void MainWindow::browseInput()
{
    const QString path = QFileDialog::getOpenFileName(this, tr8("选择输入 WAV"), directory_->text(), "WAV (*.wav)");
    if (path.isEmpty()) return;
    mode_->setCurrentIndex(0); input_->setText(path); loadInput();
}
void MainWindow::loadInput()
{
    if (board_.isBusy() || closing_) return;
    const QString path = input_->text().trimmed();
    if (path.isEmpty()) { wave_->clearSource(0); return; }
    const QString absolute = absolutePath(path);
    if (wave_->hasFile(0) && wave_->filePath(0) == absolute) return;
    clearError(); wave_->openFile(0, absolute);
}
void MainWindow::browseOutput()
{
    const QString path = QFileDialog::getSaveFileName(this, tr8("选择保存位置"), directory_->text(), "WAV (*.wav)",
        0, QFileDialog::DontConfirmOverwrite);
    if (!path.isEmpty()) output_->setText(path);
}
void MainWindow::browseComparison()
{
    const QString path = QFileDialog::getOpenFileName(this, tr8("载入对比 WAV"), directory_->text(), "WAV (*.wav)");
    if (!path.isEmpty()) { clearError(); wave_->openFile(1, path); }
}
RunRequest MainWindow::request() const
{
    RunRequest r;
    r.mode = mode(); r.algorithm = algorithm(); r.seconds = continuous_->isChecked() ? 0 : seconds_->value();
    r.inputWav = r.mode == "file" ? input_->text().trimmed() : QString();
    r.outputWav = (r.mode == "record" || (saveOutput_->isChecked() && r.mode != "audio")) ? output_->text().trimmed() : QString();
    r.direction = single_->direction(); r.sourceA = sourceA_->direction(); r.sourceB = sourceB_->direction();
    r.roomPreset=roomPreset_->itemData(roomPreset_->currentIndex()).toInt();
    r.distanceA=distanceA_->value(); r.distanceB=distanceB_->value();
    r.motion.trajectory=trajectory_->itemData(trajectory_->currentIndex()).toInt();
    r.motion.periodMs=motionPeriod_->value()*1000; r.motion.bearing=motionBearing_->value();
    r.motion.radius=qRound(motionRadius_->value()*10); r.motion.extent=qRound(motionExtent_->value()*10);
    r.motion.offset=qRound(motionOffset_->value()*10); r.motion.nearDistance=qRound(motionNear_->value()*10);
    r.motion.farDistance=qRound(motionFar_->value()*10); r.motion.clockwise=motionClockwise_->itemData(motionClockwise_->currentIndex()).toInt();
    r.motion.eccentricity=qRound(motionEccentricity_->value()*10);
    r.motion.paused=motionPaused_; r.motion.restart=motionRestartToken_;
    motion_canonicalize(&r.motion);
    return r;
}
void MainWindow::startAudio()
{
    clearError();
    RunRequest r = request();
    if (r.mode == "file" && !r.inputWav.isEmpty() &&
            (!wave_->hasFile(0) || wave_->filePath(0) != absolutePath(r.inputWav))) {
        loadInput(); parameterError(tr8("请等待输入 WAV 读取完成"), input_); return;
    }
    if (r.mode == "file" && r.inputWav.isEmpty()) {
        parameterError(tr8("请选择输入 WAV"), input_); return;
    }
    if ((r.mode == "record" || (r.mode == "file" && saveOutput_->isChecked())) && r.outputWav.isEmpty()) {
        parameterError(tr8("请选择保存位置"), output_); return;
    }
    if (r.mode != "record" && (r.algorithm == "spatial" || r.algorithm == "room") && !single_->isValid()) {
        parameterError(tr8("请选择声源方位角"), single_); return;
    }
    if (r.mode != "record" && r.isDual() && (!sourceA_->isValid() || !sourceB_->isValid())) {
        parameterError(tr8("请选择 A / B 声源方位角"), sourceA_->isValid() ? sourceB_ : sourceA_); return;
    }
    const QString error = r.validate();
    if (!error.isEmpty()) { parameterError(error, mode_); return; }
    if (!r.outputWav.isEmpty()) {
        const QFileInfo output(absolutePath(r.outputWav));
        const QFileInfo input(absolutePath(r.inputWav));
        if (r.mode == "file" && (output.absoluteFilePath() == input.absoluteFilePath() ||
                (output.exists() && output.canonicalFilePath() == input.canonicalFilePath()))) {
            parameterError(tr8("输入与输出不能是同一个文件"), output_); return;
        }
        if (output.exists() && QMessageBox::question(this, tr8("覆盖文件"), tr8("输出文件已存在，是否覆盖？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    }
    launch(r);
}
void MainWindow::launch(const RunRequest &r)
{
    if (board_.isBusy() || ipc_.isBusy()) return;
    runningRequest_ = r; runningDirectory_ = directory_->text();
    summary_->setText((r.mode == "audio" ? tr8("实时处理 · ") : tr8("文件 / 录音 · ")) + algorithmLabel(r.algorithm));
    playing_ = autoPlay_ = false; resultPath_.clear();
    if (r.mode == "file" && r.outputWav.isEmpty()) {
        delete preview_;
        preview_ = new QTemporaryFile(QDir::tempPath() + "/ex04-preview-XXXXXX.wav", this);
        if (!preview_->open()) { parameterError(tr8("无法创建试听结果文件"), output_); return; }
        runningRequest_.outputWav = preview_->fileName(); preview_->close(); autoPlay_ = true;
    }
    applied_->setText(tr8("等待后端确认"));
    if (r.mode != "smoke") {
        const bool keep = r.mode == "file" && wave_->hasFile(0);
        wave_->beginSession(++session_, keep);
        wave_->clearSource(1);
    } else ++session_;
    if (board_.start(runningDirectory_, runningRequest_, session_)) {
        if (r.mode == "smoke")
            summary_->setText(tr8("链路自检  ·  ") + algorithmLabel(r.algorithm));
        // Keep realtime controls accessible without racing the first waveform paint.
        if (r.mode != "smoke" && r.mode != "audio") navigate(0);
        appendLog(QString("UI_RUN_VIEW mode=%1 page=%2 waveform_visible=%3")
            .arg(r.mode).arg(pages_->currentIndex()).arg(wave_->isVisible() ? 1 : 0));
        QSettings().setValue("arm/businessDirectory", directory_->text());
    } else {
        error_->setText(tr8("启动失败，请查看诊断日志")); error_->show(); navigate(2);
    }
    updateBusy();
}
void MainWindow::stopAudio() { board_.stop(); updateBusy(); }
void MainWindow::startSmoke()
{
    clearError(); RunRequest r; r.algorithm = smokeAlgorithm_->itemData(smokeAlgorithm_->currentIndex()).toString(); launch(r);
}
void MainWindow::startSync() { startIpc(false); }
void MainWindow::startData() { startIpc(true); }
void MainWindow::stopIpc() { ipc_.stop(); }
void MainWindow::startIpc(bool dataMode)
{
    const QString peer = QDir(QApplication::applicationDirPath()).filePath("ex04_ipc_peer");
    if (ipc_.start(dataMode, peer)) ipcStatus_->setText(tr8("IPC 验证中"));
    updateBusy();
}
void MainWindow::appendLog(const QString &text)
{
    const QByteArray bytes = (text.endsWith('\n') ? text : text + "\n").toUtf8();
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stderr); std::fflush(stderr);
    log_->moveCursor(QTextCursor::End); log_->insertPlainText(QString::fromUtf8(bytes.constData(), bytes.size()));
    log_->ensureCursorVisible();
}
void MainWindow::saveLog()
{
    const QString path = QFileDialog::getSaveFileName(this, tr8("保存日志"), QDir::homePath() + "/ex04-qt.log", "Log (*.log)");
    if (path.isEmpty()) return;
    QFile file(path); const QByteArray bytes = log_->toPlainText().toUtf8();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(bytes) != bytes.size()) {
        error_->setText(tr8("日志保存失败：") + file.errorString()); error_->show();
    }
}
void MainWindow::setState(const QString &state)
{
    status_->setText(status_->fontMetrics().elidedText(state, Qt::ElideRight, 480));
    status_->setToolTip(state);
}
void MainWindow::pipelineFinished(bool success, const QString &summary)
{
    appendLog(summary); setState(summary);
    if (!success && !closing_ && !summary.startsWith(tr8("已停止"))) { error_->setText(summary); error_->show(); }
    if (success && !playing_ && !runningRequest_.outputWav.isEmpty()) {
        const QString path = QDir(runningDirectory_).absoluteFilePath(runningRequest_.outputWav);
        resultPath_ = path;
        wave_->openFile(runningRequest_.mode == "record" ? 0 : 1, path);
    }
    const bool preview = success && autoPlay_ && !playing_ && !closing_;
    playing_ = false; autoPlay_ = false;
    updateBusy(); closeWhenIdle();
    if (preview) playResult();
}
void MainWindow::applyConfiguration()
{
    clearError();
    RunRequest r = request();
    const QString error = r.validate(false);
    if (!error.isEmpty()) { parameterError(error, directions_); return; }
    if (!board_.configure(r)) { parameterError(tr8("配置未发送，请等待当前控制请求完成"), apply_); return; }
    status_->setText(tr8("目标配置已提交，等待引擎确认")); updateBusy();
}
void MainWindow::roomEdited()
{
    distanceALabel_->setText(QString::number(distanceA_->value()/10.0,'f',1));
    distanceBLabel_->setText(QString::number(distanceB_->value()/10.0,'f',1));
    updateFields();
    if (board_.canConfigure() && request().isRoom() && !roomTimer_.isActive()) roomTimer_.start();
}
void MainWindow::roomReleased() { roomTimer_.stop(); submitRoom(); }
void MainWindow::motionEdited()
{
    const int radius=qRound(motionRadius_->value()*10);
    const bool blocked=motionEccentricity_->blockSignals(true);
    motionEccentricity_->setMaximum(qMin(radius-10,80-radius)/10.0);
    motionEccentricity_->blockSignals(blocked);
    roomEdited();
}
void MainWindow::motionTrajectoryChanged()
{
    motionPeriod_->blockSignals(true); motionPeriod_->setValue(trajectory_->currentIndex()==1 ? 16 : 12);
    motionPeriod_->blockSignals(false); motionEdited();
}
void MainWindow::toggleMotion() { motionPaused_=!motionPaused_; motionEdited(); roomReleased(); }
void MainWindow::restartMotion()
{
    motionRestartToken_=motionRestartToken_==2147483647 ? 0 : motionRestartToken_+1;
    motionPaused_=false; motionEdited(); roomReleased();
}
void MainWindow::submitRoom()
{
    if (board_.canConfigure() && request().isRoom() && request().validate(false).isEmpty()) applyConfiguration();
}
void MainWindow::configurationApplied(const QString &configuration)
{
    const QStringList values = configuration.split(' ');
    if(values.size()==14 && values[0]=="14") {
        const QString name=(QStringList()<<tr8("绕头圆周")<<tr8("前方横穿")<<tr8("径向往返")<<tr8("40°前高后低斜圈")<<tr8("正前方竖直圆周")).value(values[2].toInt()-1);
        const QString room=(QStringList()<<tr8("干声")<<tr8("小房间")<<tr8("大厅")).value(values[1].toInt());
        const QString text=name+" · "+room+QString(" · %1 s").arg(values[3].toInt()/1000.0,0,'f',1)+
            (values[11].toInt() ? tr8(" · 运动暂停") : tr8(" · 运动中"));
        MotionConfig c=motion_defaults();
        c.trajectory=values[2].toInt(); c.radius=values[4].toInt(); c.extent=values[5].toInt();
        c.offset=values[6].toInt(); c.nearDistance=values[7].toInt(); c.farDistance=values[8].toInt();
        c.bearing=values[9].toInt(); c.clockwise=values[10].toInt(); c.eccentricity=values[13].toInt();
        applied_->setText(tr8("已应用：")+text+"\n"+motionDimensions(c)); summary_->setText(tr8("实时处理 · ")+text);
        applied_->setToolTip(tr8("确认为开始处理的音频块，不表示声音已经播放到耳机。"));
        return;
    }
    if (values.size() != 3 && values.size() != 6) return;
    const int mode = values[0].toInt(), a = values[1].toInt(), b = values[2].toInt();
    QString text;
    if (mode == 10 || mode == 11 || mode == 12 || mode == 13) {
        text = ((mode == 10 || mode == 12) ? tr8("单声源 ") : tr8("双声源 A ")) +
            QString::fromUtf8("%1° / %2°").arg(a/360-90).arg(a%360);
        if (mode == 11 || mode == 13) text += tr8("，B ") + QString::fromUtf8("%1° / %2°").arg(b/360-90).arg(b%360);
        if ((mode == 12 || mode == 13) && values.size() == 6) {
            const QStringList names = QStringList() << tr8("干声") << tr8("小房间") << tr8("大厅");
            text += " · " + names.value(values[3].toInt()) + QString(" A %1").arg(values[4].toInt()/10.0,0,'f',1);
            if (mode == 13) text += QString(" B %1").arg(values[5].toInt()/10.0,0,'f',1);
        }
    } else {
        if (mode == 0) text = algorithmLabel("passthrough");
        else if (mode == 1) text = algorithmLabel("swap");
        else if (mode == 3) text = algorithmLabel("speed2");
        else text = tr8("空间处理");
    }
    applied_->setToolTip(tr8("后端已确认：") + text);
    if ((mode == 12 || mode == 13) && values.size() == 6) {
        const QString preset = (QStringList() << tr8("干声") << tr8("小房间") << tr8("大厅")).value(values[3].toInt());
        text = (mode == 12 ? tr8("单声源房间") : tr8("双声源房间")) + " · " + preset + QString(" A %1").arg(values[4].toInt()/10.0,0,'f',1) +
                (mode == 13 ? QString(" B %1").arg(values[5].toInt()/10.0,0,'f',1) : QString());
    }
    applied_->setText(tr8("已应用：") + text);
    // This describes acknowledged configuration, independent of edited controls.
    summary_->setText(tr8("实时处理 · ") + text);
}
void MainWindow::configurationRejected(const QString &reason)
{
    const QString detail = reason == "hrir_rejected" ? tr8("方向系数读取失败，原配置继续运行") :
        reason == "busy" ? tr8("已有配置正在处理") : reason == "not_running" ? tr8("后端当前未运行") : tr8("请查看诊断日志");
    applied_->setText(tr8("本次配置未生效：") + detail);
    error_->setText(tr8("配置被拒绝：") + detail); error_->show();
}
void MainWindow::playResult()
{
    if (board_.isBusy() || ipc_.isBusy() || resultPath_.isEmpty() || closing_) return;
    clearError(); playing_ = true;
    if (!board_.play(runningDirectory_, resultPath_)) {
        playing_ = false; error_->setText(tr8("试听启动失败，请检查结果文件和诊断日志")); error_->show();
    }
    updateBusy();
}
void MainWindow::ipcFinished(bool success, const QString &summary)
{
    ipcStatus_->setText(success ? tr8("IPC 通过") : tr8("IPC 已结束"));
    appendLog(summary); updateBusy(); closeWhenIdle();
}
void MainWindow::showMessage(unsigned int sequence, const QString &text)
{
    ipcStatus_->setText(QString("IPC %1 / 10").arg(sequence));
    appendLog(QString("IPC_RECEIVED sequence=%1 text=%2").arg(sequence).arg(text));
}
void MainWindow::waveformLoaded(int stream, const QString &path)
{
    appendLog((stream == 0 ? tr8("载入输入：") : tr8("载入对比：")) + path);
    clearError(); updateBusy();
}
void MainWindow::waveformError(int stream, const QString &error)
{
    appendLog(error);
    if (stream == 0) parameterError(error, input_);
    else { error_->setText(error); error_->show(); }
    updateBusy();
}
void MainWindow::updatePause(bool paused) { pause_->setText(paused ? tr8("继续观察") : tr8("暂停观察")); }
void MainWindow::closeWhenIdle()
{
    if (closing_ && !board_.isBusy() && !ipc_.isBusy()) QTimer::singleShot(0, this, SLOT(close()));
}
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (board_.isBusy() || ipc_.isBusy()) {
        closing_ = true; board_.stop(); ipc_.stop(); updateBusy(); closeWhenIdle(); event->ignore(); return;
    }
    QSettings().setValue("arm/businessDirectory", directory_->text()); event->accept();
}
