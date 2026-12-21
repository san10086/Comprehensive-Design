#ifndef EX04_ARM_MAIN_WINDOW_H
#define EX04_ARM_MAIN_WINDOW_H
#include <QMainWindow>
#include "AudioBackend.h"
#include "IpcSession.h"
#include "RuntimeStatus.h"
class SpatialField;
class ConsoleMeters;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QSlider;
class QDoubleSpinBox;
class QStackedWidget;
class DirectionPicker;
class WaveformWidget;
class QTemporaryFile;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = 0);
protected:
    void closeEvent(QCloseEvent *event);
private slots:
    void navigate(int page);
    void updateMode();
    void updateFields();
    void updateBusy();
    void browseDirectory();
    void browseInput();
    void browseOutput();
    void browseComparison();
    void loadInput();
    void startAudio();
    void stopAudio();
    void startSmoke();
    void startSync();
    void startData();
    void stopIpc();
    void appendLog(const QString &text);
    void saveLog();
    void setState(const QString &state);
    void pipelineFinished(bool success, const QString &summary);
    void ipcFinished(bool success, const QString &summary);
    void showMessage(unsigned int sequence, const QString &text);
    void waveformLoaded(int stream, const QString &path);
    void waveformError(int stream, const QString &error);
    void updatePause(bool paused);
    void applyConfiguration();
    void configurationApplied(const QString &configuration);
    void configurationRejected(const QString &reason);
    void playResult();
    void roomEdited();
    void roomReleased();
    void submitRoom();
    void motionEdited();
    void motionTrajectoryChanged();
    void toggleMotion();
    void restartMotion();
    void selectSource(int source);
    void spatialEdited();
    void moveSource(int source, int azimuth, int distance);
    void runtimeStatus(const RuntimeStatus &status);
    void updateMotionView(int view);
    void browseReport();
    void showReportCase(int index);
    void hrirSetChanged();
    void refreshHrirSets();
private:
    QWidget *buildWavePage();
    QWidget *buildParameterPage();
    QWidget *buildDiagnosticPage();
    QString mode() const;
    QString algorithm() const;
    QString absolutePath(const QString &path) const;
    RunRequest request() const;
    void launch(const RunRequest &request);
    void parameterError(const QString &message, QWidget *field);
    void clearError();
    void startIpc(bool dataMode);
    void closeWhenIdle();
    BoardBackend board_;
    IpcSession ipc_;
    QStackedWidget *pages_;
    QButtonGroup *navigation_;
    WaveformWidget *wave_;
    QComboBox *mode_, *algorithm_, *smokeAlgorithm_;
    QLineEdit *directory_, *input_, *output_;
    QSpinBox *seconds_;
    QComboBox *roomPreset_, *hrirSet_;
    QSlider *distanceA_, *distanceB_;
    QWidget *roomControls_, *distanceBRow_;
    QWidget *distanceControls_, *motionControls_, *motionCircleRow_, *motionLineRow_, *motionRadialRow_;
    QComboBox *trajectory_, *motionClockwise_;
    QSpinBox *motionPeriod_, *motionBearing_;
    QDoubleSpinBox *motionEccentricity_, *motionRadius_, *motionExtent_, *motionOffset_, *motionNear_, *motionFar_;
    QPushButton *motionPause_, *motionRestart_;
    QLabel *motionStatus_;
    bool motionPaused_;
    int motionRestartToken_;
    QLabel *distanceALabel_, *distanceBLabel_, *target_;
    QTimer roomTimer_;
    QCheckBox *continuous_, *saveOutput_;
    DirectionPicker *single_, *sourceA_, *sourceB_;
    QWidget *inputRow_, *outputRow_, *durationRow_, *directions_, *parameterPage_;
    QPushButton *start_, *stop_, *pause_, *importInput_, *importOutput_, *apply_, *play_;
    QPushButton *sync_, *data_, *ipcStop_, *smoke_;
    QLabel *status_, *summary_, *error_, *ipcStatus_;
    QLabel *applied_;
    QWidget *sourceControls_, *directoryRow_;
    QPlainTextEdit *log_;
    QWidget *invalidField_;
    quint64 session_;
    RunRequest runningRequest_;
    QString runningDirectory_;
    bool closing_;
    QTemporaryFile *preview_;
    QString resultPath_;
    bool autoPlay_, playing_;
    SpatialField *field_;
    ConsoleMeters *statistics_, *difference_;
    QButtonGroup *sourceSelection_;
    QSlider *azimuthSlider_, *elevationSlider_, *distanceSlider_;
    QLabel *azimuthValue_, *elevationValue_, *distanceValue_, *elapsed_;
    QComboBox *motionView_;
    QWidget *spatialControls_, *stagePanel_, *controlRow_;
    int selectedSource_;
    bool syncingSpatial_;
    QComboBox *reportCases_;
    QLabel *reportResult_;
};
#endif
