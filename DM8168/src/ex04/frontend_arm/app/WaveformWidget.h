#ifndef EX04_WAVEFORM_WIDGET_H
#define EX04_WAVEFORM_WIDGET_H
#include <QWidget>
#include <QTimer>
#include <QLineF>
#include <QRegion>
#include <QImage>
#include "UiTiming.h"
#include <QElapsedTimer>
#include "AudioBackend.h"
#include "WavReader.h"

class WaveformWidget : public QWidget
{
    Q_OBJECT
    friend class UiTest;
public:
    explicit WaveformWidget(QWidget *parent = 0);
    ~WaveformWidget();
    void openFile(int stream, const QString &path);
    void clearSource(int stream);
    void beginSession(quint64 session, bool keepFiles);
    bool hasFile(int stream) const;
    QString filePath(int stream) const;
    double fileDuration() const;
    bool isPaused() const { return paused_; }
    bool isLoading() const;
    double visibleDuration() const { return duration_; }
    double visibleStart() const { return start_; }
    qint64 retainedFrames(int stream) const;
    bool autoScale() const { return autoScale_; }
    double axisLimit() const { return axisLimit_ / 32768.0; }
    double axisLimit(int stream) const { return groupAxis_[stream]/32768.0; }
    double outputMagnification() const { return groupAxis_[0]/groupAxis_[1]; }
    quint64 renderCacheBytes() const;
public slots:
    void setLevelDifference(double value, bool valid);
    void appendChunk(const PcmChunk &chunk);
    void zoomIn();
    void zoomOut();
    void fitAll();
    void togglePaused();
    void setAutoScale(bool enabled);
    void endSession();
signals:
    void fileLoaded(int stream, const QString &path);
    void fileError(int stream, const QString &message);
    void pausedChanged(bool paused);
    void loadingChanged();
    void log(const QString &message);
protected:
    void paintEvent(QPaintEvent *event);
    void resizeEvent(QResizeEvent *event);
    void wheelEvent(QWheelEvent *event);
    void mousePressEvent(QMouseEvent *event);
    void mouseMoveEvent(QMouseEvent *event);
    void mouseReleaseEvent(QMouseEvent *event);
    void showEvent(QShowEvent *event);
    void changeEvent(QEvent *event);
private slots:
    void sliceReady(const WaveformSlice &slice);
    void readFailed(int stream, quint64 generation, const QString &error);
    void cursorReady(int stream, quint64 generation, qint64 frame, int left, int right);
    void requestViews();
    void requestCursor();
    void refreshLive();
    void reportMetrics();
private:
    enum { SampleRate = 44100, Capacity = 220500, SweepFrames = 132300 };
    struct Source {
        Source() : generation(0), live(false), loading(false), total(0), first(0),
                   frozenTotal(0), frozenFirst(0), sampleStep(0), samplePhase(0),
                   cursorValid(false) { cursor[0] = cursor[1] = 0; }
        quint64 generation;
        QString path;
        WavInfo info;
        WaveformSlice overview, view;
        bool live, loading;
        QVector<qint16> ring, frozen;
        QVector<quint8> valid, frozenValid;
        qint64 total, first, frozenTotal, frozenFirst;
        int sampleStep, samplePhase;
        bool cursorValid;
        int cursor[2];
    } sources_[2];
    WavReader *readers_[2];
    QTimer viewportTimer_, cursorTimer_, liveTimer_;
    quint64 session_;
    bool paused_, dragging_;
    double start_, duration_, cursor_, pressStart_;
    double levelDifference_;
    bool levelDifferenceValid_;
    QPoint pressPoint_;
    bool moved_;
    bool autoScale_, scaleInitialized_, frameDirty_, dataDirty_;
    double groupAxis_[2];
    bool groupReady_[2];
    qint64 shrinkSince_[2];
    void applyGroupScale(int group,int peak,qint64 now);
    void drawMagnification(QPainter &p);
    double axisLimit_, averageRenderUs_;
    double renderedStart_, renderedDuration_;
    bool preparedFrame_;
    qint64 preparedUs_;
    quint64 paintCalls_, paintedPixels_, maxPaintPixels_;
    int maxDamageRects_;
    int refreshMs_;
    struct LaneGeometry {
        LaneGeometry() : any(false) {}
        QVector<QRect> columns;
        QVector<QLineF> lines;
        bool any;
    } geometry_[4];
    QSize backgroundSize_;
    QVector<QRect> bands_;
    QVector<QLine> gridLines_;
    QVector<WavePeak> cachedPeaks_[4];
    QElapsedTimer scaleClock_;
    QTimer metricsTimer_;
    UiTiming renderTiming_, paintTiming_;
    quint64 cacheBuilds_;
    QImage sweepImage_; // One capped RGB16 surface, never a full-screen image.
    QVector<qint64> sweepTags_[2];
    qint64 sweepNext_[2], sweepHead_, scaleEpoch_;
    bool sweepPrepared_;
    void invalidateFrame();
    void rebuildCache();
    void drawBase(QPainter &p);
    bool sweeping() const { return hasLive() && !paused_; }
    QRegion prepareSweep();
    void rasterSweep(const QRegion &damage);
    void drawSweep(QPainter &p);
    void updateScale();
    void updateOverlay(double oldPosition, double newPosition);
    QRect plotRect() const;
    int gutterCenter(bool right) const;
    QRect differenceBarRect() const;
    void drawLevelDifference(QPainter &p);
    bool hasLive() const;
    double endTime() const;
    void zoom(double factor, double anchor);
    void freeze();
    void clampView();
    void updateCursor(double seconds);
    QVector<WavePeak> livePeaks(int stream, int channel, int width) const;
};
#endif
