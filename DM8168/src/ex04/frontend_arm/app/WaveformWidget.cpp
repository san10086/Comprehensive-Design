#include "WaveformWidget.h"
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QShowEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include <cmath>

namespace {
quint64 regionPixels(const QRegion &region)
{
    quint64 pixels = 0;
#if QT_VERSION >= 0x050800
    for (QRegion::const_iterator it = region.begin(); it != region.end(); ++it)
        pixels += quint64(it->width()) * it->height();
#else
    foreach (const QRect &r, region.rects()) pixels += quint64(r.width()) * r.height();
#endif
    return pixels;
}
}

WaveformWidget::WaveformWidget(QWidget *parent)
    : QWidget(parent), session_(0), paused_(false), dragging_(false),
      start_(0), duration_(5), cursor_(-1), pressStart_(0), levelDifference_(0), levelDifferenceValid_(false), moved_(false),
      autoScale_(true), scaleInitialized_(false), frameDirty_(true), dataDirty_(false),
      axisLimit_(32768), averageRenderUs_(0), renderedStart_(0), renderedDuration_(5),
      preparedFrame_(false), preparedUs_(0), paintCalls_(0), paintedPixels_(0),
      maxPaintPixels_(0), maxDamageRects_(0), refreshMs_(250), cacheBuilds_(0), sweepHead_(-1), scaleEpoch_(-1), sweepPrepared_(false)
{
    for(int i=0;i<2;++i){groupAxis_[i]=32768;groupReady_[i]=false;shrinkSince_[i]=-1;}
    sweepNext_[0] = sweepNext_[1] = 0;
    setObjectName("waveform");
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(360, 210);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    for (int i = 0; i < 2; ++i) {
        readers_[i] = new WavReader(i, this);
        connect(readers_[i], SIGNAL(ready(WaveformSlice)), this, SLOT(sliceReady(WaveformSlice)));
        connect(readers_[i], SIGNAL(failed(int,quint64,QString)), this, SLOT(readFailed(int,quint64,QString)));
        connect(readers_[i], SIGNAL(cursorReady(int,quint64,qint64,int,int)),
                this, SLOT(cursorReady(int,quint64,qint64,int,int)));
    }
    viewportTimer_.setSingleShot(true);
    cursorTimer_.setSingleShot(true);
    liveTimer_.setSingleShot(true);
    connect(&viewportTimer_, SIGNAL(timeout()), this, SLOT(requestViews()));
    connect(&cursorTimer_, SIGNAL(timeout()), this, SLOT(requestCursor()));
    connect(&liveTimer_, SIGNAL(timeout()), this, SLOT(refreshLive()));
    metricsTimer_.setInterval(5000);
    connect(&metricsTimer_, SIGNAL(timeout()), this, SLOT(reportMetrics()));
    scaleClock_.start();
}
WaveformWidget::~WaveformWidget()
{
    for (int i = 0; i < 2; ++i) readers_[i]->shutdown();
}
QRect WaveformWidget::plotRect() const
{
    const int top = hasLive() ? 12 : 25;
    const QRect available(72, top, qMax(1, width() - 144), qMax(1, height() - top - 40));
    if (!sweeping()) return available;
    const QSize capped(qMin(960, available.width()), qMin(400, available.height()));
    return QRect(available.topLeft()+QPoint((available.width()-capped.width())/2,(available.height()-capped.height())/2), capped);
}
int WaveformWidget::gutterCenter(bool right) const
{
    const int origin=mapTo(window(),QPoint()).x();
    const int edge=right?window()->width()-1-origin:-origin;
    const QRect plot=plotRect();
    return (edge+(right?plot.right():plot.left()))/2;
}
QRect WaveformWidget::differenceBarRect() const
{
    const QRect plot=plotRect();
    return QRect(gutterCenter(true)-2,plot.top()+plot.height()/2+14,6,qMax(1,plot.height()/2-28));
}
void WaveformWidget::setLevelDifference(double value,bool valid)
{
    if(levelDifference_==value&&levelDifferenceValid_==valid)return;
    levelDifference_=value;levelDifferenceValid_=valid;
    update(differenceBarRect().adjusted(-6,-3,6,3));
}
void WaveformWidget::drawLevelDifference(QPainter &p)
{
    const QRect bar=differenceBarRect();const int x=bar.center().x(),center=bar.center().y();
    p.fillRect(bar,QColor("#edf3f8"));
    p.setPen(QColor("#63798d"));p.drawLine(x-6,center,x+6,center);
    if(!levelDifferenceValid_)return;
    // Positive L-R moves up into O/L; negative moves down into O/R.
    const int y=center-qRound(qBound(-12.0,levelDifference_,12.0)*(bar.height()-1)/24.0);
    if(y!=center)p.fillRect(QRect(bar.left(),qMin(y,center),bar.width(),qAbs(y-center)),QColor(levelDifference_>=0?"#137c9b":"#b57427"));
    p.fillRect(QRect(x-6,y-1,13,3),QColor("#183552"));
}
bool WaveformWidget::hasFile(int stream) const { return !sources_[stream].path.isEmpty() && sources_[stream].info.frames > 0; }
QString WaveformWidget::filePath(int stream) const { return sources_[stream].path; }
bool WaveformWidget::isLoading() const { return sources_[0].loading || sources_[1].loading; }
double WaveformWidget::fileDuration() const { return qMax(sources_[0].info.duration(), sources_[1].info.duration()); }
bool WaveformWidget::hasLive() const { return sources_[0].live || sources_[1].live; }
qint64 WaveformWidget::retainedFrames(int stream) const
{
    const Source &s = sources_[stream];
    return s.live ? s.total - s.first : 0;
}
void WaveformWidget::clearSource(int stream)
{
    readers_[stream]->cancel();
    const quint64 next = sources_[stream].generation + 1;
    sources_[stream] = Source();
    sources_[stream].generation = next;
    groupAxis_[stream] = 32768;
    groupReady_[stream] = false;
    shrinkSince_[stream] = -1;
    if (stream == 0) axisLimit_ = 32768;
    backgroundSize_ = QSize();
    if (!hasLive()) sweepImage_ = QImage();
    invalidateFrame();
    emit loadingChanged();
}
void WaveformWidget::openFile(int stream, const QString &path)
{
    if (stream < 0 || stream > 1) return;
    // File views replace live streams from the previous task.
    for (int i = 0; i < 2; ++i) if (sources_[i].live) clearSource(i);
    clearSource(stream);
    Source &s = sources_[stream];
    s.path = path;
    s.loading = true;
    paused_ = false;
    cursor_ = -1;
    emit pausedChanged(false);
    emit loadingChanged();
    readers_[stream]->request(path, s.generation);
    invalidateFrame();
}
void WaveformWidget::beginSession(quint64 session, bool keepFiles)
{
    endSession();
    renderTiming_ = UiTiming(); paintTiming_ = UiTiming(); cacheBuilds_ = 0;
    paintCalls_ = paintedPixels_ = maxPaintPixels_ = 0; maxDamageRects_ = 0;
    preparedFrame_ = false; preparedUs_ = 0;
    averageRenderUs_ = 0; refreshMs_ = 250; sweepPrepared_ = false; sweepImage_ = QImage(); scaleEpoch_ = -1; scaleInitialized_ = false;
    for(int i=0;i<2;++i){groupAxis_[i]=32768;groupReady_[i]=false;shrinkSince_[i]=-1;}
    axisLimit_ = 32768; scaleClock_.restart(); metricsTimer_.start();
    session_ = session;
    paused_ = false;
    emit pausedChanged(false);
    cursor_ = -1;
    if (!keepFiles) { clearSource(0); clearSource(1); start_ = 0; duration_ = 5; }
    else fitAll();
    invalidateFrame();
}
void WaveformWidget::appendChunk(const PcmChunk &chunk)
{
    if (chunk.sessionId != session_ || chunk.stream < 0 || chunk.stream > 1 ||
            chunk.channels != 2 || chunk.sampleRate != SampleRate ||
            chunk.samples.size() % 2 || chunk.firstFrame < 0 || chunk.samples.isEmpty() ||
            chunk.frameStep < 1 || chunk.frameStep > 16 || chunk.frameCount < 0) return;
    Source &s = sources_[chunk.stream];
    if (!s.path.isEmpty()) return;
    if (s.live && chunk.firstFrame < s.total) return;
    const int count = chunk.samples.size() / 2;
    const int covered = chunk.frameCount ? chunk.frameCount : count;
    if (covered > Capacity || count != (covered + chunk.frameStep-1) / chunk.frameStep ||
            chunk.firstFrame > Q_INT64_C(9007199254740000)) return;
    if (!s.live) {
        s.ring.resize(Capacity * 2);
        s.valid.fill(0, Capacity);
        s.first = chunk.firstFrame;
    } else if (chunk.firstFrame - s.total >= Capacity) {
        s.valid.fill(0, Capacity); s.first = chunk.firstFrame;
    } else {
        for (qint64 frame = s.total; frame < chunk.firstFrame; ++frame)
            s.valid[int(frame % Capacity)] = 0;
    }
    if (!s.sampleStep) {
        s.sampleStep = chunk.frameStep;
        s.samplePhase = int(chunk.firstFrame % s.sampleStep);
    } else if (s.sampleStep != chunk.frameStep ||
            chunk.firstFrame % s.sampleStep != s.samplePhase) {
        // Mixed sample grids must retain the full validity scan.
        s.sampleStep = 1; s.samplePhase = 0;
    }
    const bool firstLive = !hasLive();
    s.live = true;
    if (firstLive) invalidateFrame();
    for (int i = 0; i < covered; ++i) s.valid[int((chunk.firstFrame+i)%Capacity)] = 0;
    for (int i = 0; i < count; ++i) {
        const int at = int((chunk.firstFrame + i*chunk.frameStep) % Capacity) * 2;
        s.ring[at] = chunk.samples[i * 2];
        s.ring[at + 1] = chunk.samples[i * 2 + 1];
        s.valid[at/2] = 1;
    }
    s.total = chunk.firstFrame + covered;
    s.first = qMax(s.first, s.total - Capacity);
    if (!paused_) {
        duration_ = 3.0;
        start_ = qMax(0.0, std::floor((endTime() - 1.0 / SampleRate) / 3.0) * 3.0);
        // Ingest every delivered block; rasterize new columns at most 4 Hz.
        dataDirty_ = true;
        if (isVisible() && !liveTimer_.isActive()) liveTimer_.start(refreshMs_);
    }
}
void WaveformWidget::refreshLive()
{
    if (paused_ || !isVisible() || !dataDirty_) return;
    dataDirty_ = false;
    QElapsedTimer timing; timing.start();
    const QRegion damage = prepareSweep();
    preparedFrame_ = true; preparedUs_ = timing.nsecsElapsed() / 1000;
    update(damage);
}

QRegion WaveformWidget::prepareSweep()
{
    QElapsedTimer timing; timing.start();
    const QRect plot = plotRect();
    const int columns = plot.width();
    const bool reset = !sweepPrepared_ || sweepImage_.size() != plot.size();
    const qint64 oldHead = sweepHead_;
    qint64 firstChanged = Q_INT64_C(9223372036854775807), lastChanged = -1;
    if (reset) {
        sweepImage_ = QImage(plot.size(), QImage::Format_RGB16);
        for (int stream = 0; stream < 2; ++stream) {
            sweepTags_[stream].fill(-1, columns);
            const Source &s = sources_[stream];
            sweepNext_[stream] = qMax(s.first, s.total - SweepFrames);
            cachedPeaks_[stream*2].fill(WavePeak(), columns);
            cachedPeaks_[stream*2+1].fill(WavePeak(), columns);
            // Drop any paused/file geometry capacity before retaining the image.
            geometry_[stream*2] = LaneGeometry(); geometry_[stream*2+1] = LaneGeometry();
        }
    }
    sweepHead_ = -1;
    for (int stream = 0; stream < 2; ++stream) {
        const Source &s = sources_[stream];
        if (!s.live || !s.total) continue;
        const qint64 from = qMax(qMax(sweepNext_[stream], s.first), s.total - SweepFrames);
        const qint64 end = s.total;
        sweepHead_ = qMax(sweepHead_, (end - 1) * columns / SweepFrames);
        if (from >= end) continue;
        const qint64 beginColumn = from * columns / SweepFrames;
        const qint64 endColumn = (end - 1) * columns / SweepFrames;
        firstChanged = qMin(firstChanged, beginColumn); lastChanged = qMax(lastChanged, endColumn);
        // Clear crossed columns, including real missing intervals. A partially
        // filled pixel retains earlier samples from that SAME absolute column.
        for (qint64 col = beginColumn; col <= endColumn; ++col) {
            const int x = int(col % columns);
            if (sweepTags_[stream][x] == col) continue;
            sweepTags_[stream][x] = col;
            cachedPeaks_[stream*2][x] = cachedPeaks_[stream*2+1][x] = WavePeak();
        }
        const int step = qMax(1, s.sampleStep);
        qint64 f = from + (s.samplePhase - int(from % step) + step) % step;
        for (; f < end; f += step) {
            const int at = int(f % Capacity);
            if (!s.valid[at]) continue;
            const qint64 column = f * columns / SweepFrames;
            const int x = int(column % columns);
            if (sweepTags_[stream][x] != column) continue;
            cachedPeaks_[stream*2][x].add(s.ring[at*2]);
            cachedPeaks_[stream*2+1][x].add(s.ring[at*2+1]);
        }
        sweepNext_[stream] = end;
    }
    int peak[2]={0,0};
    for(int lane=0;lane<4;++lane)for(int x=0;x<columns;++x){
        const WavePeak &p=cachedPeaks_[lane][x];
        if(p.valid&&sweepTags_[lane/2][x]>sweepHead_-columns)
            peak[lane/2]=qMax(peak[lane/2],qMax(qAbs(int(p.low)),qAbs(int(p.high))));
    }
    const double oldInput=groupAxis_[0],oldOutput=groupAxis_[1];
    const qint64 now=scaleClock_.elapsed();
    for(int i=0;i<2;++i)applyGroupScale(i,peak[i],now);
    axisLimit_=groupAxis_[0];scaleInitialized_=groupReady_[0];
    const bool scaleChanged=oldInput!=groupAxis_[0]||oldOutput!=groupAxis_[1];
    renderedStart_ = start_; renderedDuration_ = duration_;
    QRegion damage;
    if (reset || scaleChanged || lastChanged - firstChanged >= columns - 1 ||
            sweepHead_ - oldHead >= columns) damage = sweepImage_.rect();
    else if (lastChanged >= firstChanged) {
        const int first = int(firstChanged % columns), last = int(lastChanged % columns);
        if (first <= last) damage = QRect(first, 0, last-first+1, plot.height());
        else damage = QRegion(QRect(first, 0, columns-first, plot.height())) +
                          QRect(0, 0, last+1, plot.height());
    }
    rasterSweep(damage);
    QRegion widgetDamage = damage.translated(plot.topLeft());
    // The scan line moves independently of the pixels stored in the image.
    if (oldHead >= 0) widgetDamage += QRect(plot.left() + int(oldHead % columns), plot.top(), 2, plot.height());
    if (sweepHead_ >= 0) widgetDamage += QRect(plot.left() + int(sweepHead_ % columns), plot.top(), 2, plot.height());
    if (reset || scaleChanged) {
        widgetDamage += QRect(plot.left() - 95, plot.top(), 94, plot.height());
        widgetDamage += QRect(0, 0, width(), 23);
        widgetDamage += QRect(plot.right()+1,plot.top(),width()-plot.right()-1,plot.height());
    }
    sweepPrepared_ = true; frameDirty_ = false; backgroundSize_ = size(); ++cacheBuilds_;
    renderTiming_.add(timing.nsecsElapsed() / 1000);
    return widgetDamage.intersected(rect());
}

void WaveformWidget::rasterSweep(const QRegion &damage)
{
    if (damage.isEmpty() || sweepImage_.isNull()) return;
    QPainter painter(&sweepImage_); painter.setClipRegion(damage);
    const int w = sweepImage_.width(), h = sweepImage_.height();
    for (int lane = 0; lane < 4; ++lane) {
        const int top = lane*h/4, bottom = (lane+1)*h/4-1, middle = (top+bottom)/2;
        painter.fillRect(QRect(0, top, w, bottom-top+1), QColor(lane < 2 ? "#f4f8fc" : "#f2f9f7"));
        painter.setPen(QColor("#e5edf3"));
        for (int tick = 0; tick <= 6; ++tick) painter.drawLine(tick*(w-1)/6, top, tick*(w-1)/6, bottom);
        painter.setPen(QColor("#c9d6df")); painter.drawLine(0, middle, w-1, middle);
        const double scale = qMax(1, bottom-top-14)/2.0/groupAxis_[lane/2];
        QVector<QLine> lines;
#if QT_VERSION >= 0x050800
        for (QRegion::const_iterator r = damage.begin(); r != damage.end(); ++r) {
#else
        foreach (const QRect &area, damage.rects()) { const QRect *r = &area;
#endif
            for (int x = qMax(0, r->left()); x <= qMin(w-1, r->right()); ++x) {
                const WavePeak &peak = cachedPeaks_[lane][x];
                if (!peak.valid || sweepTags_[lane/2][x] <= sweepHead_-w) continue;
                const int y1 = qBound(top, qRound(middle-peak.high*scale), bottom);
                const int y2 = qBound(top, qRound(middle-peak.low*scale), bottom);
                lines.append(QLine(x, y1, x, y2));
            }
        }
        painter.setPen(QColor(lane%2 ? "#5699c8" : "#245d97"));
        if (!lines.isEmpty()) painter.drawLines(lines.constData(), lines.size());
    }
    painter.setPen(QColor("#b7ccd6")); painter.drawLine(0, h/2, w-1, h/2);
}

void WaveformWidget::drawSweep(QPainter &p)
{
    const QRect plot = plotRect();
    p.fillRect(rect(), Qt::white);
    p.drawImage(plot.topLeft(), sweepImage_); // exact pixels; no live scaling
    QFont small = font(); small.setPixelSize(12); p.setFont(small);
    p.setPen(QColor("#72869d"));
    for (int lane = 0; lane < 4; ++lane) {
        const int top = plot.top() + lane * plot.height()/4;
        const int bottom = plot.top() + (lane+1)*plot.height()/4 - 1;
        p.setFont(small);p.setPen(QColor("#193b63"));
        p.drawText(QRect(gutterCenter(false)-20, (top+bottom)/2-10, 41, 20), Qt::AlignCenter,
            QString(lane < 2 ? "I/" : "O/") + (lane%2 ? "R" : "L"));
        QFont axisFont=small;axisFont.setPixelSize(10);p.setFont(axisFont);p.setPen(QColor("#8396a5"));
        p.drawText(QRect(plot.left()-56,top,51,16),Qt::AlignRight,"+"+QString::number(axisLimit(lane/2),'g',3));
        p.drawText(QRect(plot.left()-56,bottom-16,51,16),Qt::AlignRight,"-"+QString::number(axisLimit(lane/2),'g',3));
    }
    p.setFont(small);
    for (int tick = 0; tick <= 6; ++tick)
        p.drawText(QRect(plot.left()+tick*(plot.width()-1)/6-24, plot.bottom()+5, 48, 18),
            Qt::AlignCenter, QString::number(tick*.5, 'f', 1));
    if (sweepHead_ >= 0) {
        p.setPen(QColor("#d28c25"));
        const int x = plot.left() + int(sweepHead_ % plot.width());
        p.drawLine(x, plot.top(), x, plot.bottom());
    }
}
double WaveformWidget::endTime() const
{
    double end = fileDuration();
    for (int i = 0; i < 2; ++i) {
        const Source &s = sources_[i];
        if (s.live) end = qMax(end, double(paused_ ? s.frozenTotal : s.total) / SampleRate);
    }
    return qMax(end, 0.0001);
}
void WaveformWidget::clampView()
{
    const double end = qMax(hasLive() ? 5.0 : 0.0001, endTime());
    const double maximumSpan = hasLive() ? 5.0 : end;
    duration_ = qBound(16.0 / SampleRate, duration_, qMax(maximumSpan, 16.0 / SampleRate));
    double earliest = 0;
    if (hasLive()) {
        qint64 first = 0;
        for (int i = 0; i < 2; ++i) if (sources_[i].live)
            first = qMax(first, paused_ ? sources_[i].frozenFirst : sources_[i].first);
        earliest = double(first) / SampleRate;
    }
    start_ = qBound(earliest, start_, qMax(earliest, end - duration_));
}
void WaveformWidget::freeze()
{
    if (paused_) return;
    for (int i = 0; i < 2; ++i) {
        sources_[i].frozen = sources_[i].ring;
        sources_[i].frozenValid = sources_[i].valid;
        sources_[i].frozenFirst = sources_[i].first;
        sources_[i].frozenTotal = sources_[i].total;
    }
    if (hasLive()) {
        duration_ = 3.0; start_ = qMax(0.0, endTime() - duration_);
        sweepImage_ = QImage(); sweepPrepared_ = false; backgroundSize_ = QSize();
    }
    paused_ = true; liveTimer_.stop();
    emit log(QString("UI_WAVE_PHASE session=%1 paused=1").arg(session_));
    emit pausedChanged(true);
}
void WaveformWidget::togglePaused()
{
    if (!paused_) freeze();
    else {
        paused_ = false;
        scaleClock_.restart();
        emit log(QString("UI_WAVE_PHASE session=%1 paused=0").arg(session_));
        for (int i = 0; i < 2; ++i) { sources_[i].frozen.clear(); sources_[i].frozenValid.clear(); }
        emit pausedChanged(false);
        if (hasLive()) fitAll();
    }
    invalidateFrame();
}
void WaveformWidget::fitAll()
{
    duration_ = hasLive() ? 3.0 : qMax(fileDuration(), 5.0 / SampleRate);
    if (!hasLive() && !hasFile(0) && !hasFile(1)) duration_ = 5;
    start_ = hasLive() ? (paused_ ? qMax(0.0, endTime() - duration_) :
        qMax(0.0, std::floor((endTime() - 1.0 / SampleRate) / 3.0) * 3.0)) : 0;
    viewportTimer_.start(40);
    invalidateFrame();
}
void WaveformWidget::zoom(double factor, double anchor)
{
    if (hasLive()) freeze();
    const double position = start_ + duration_ * anchor;
    duration_ *= factor;
    start_ = position - duration_ * anchor;
    clampView();
    viewportTimer_.start(80);
    invalidateFrame();
}
void WaveformWidget::zoomIn() { zoom(0.5, 0.5); }
void WaveformWidget::zoomOut() { zoom(2.0, 0.5); }
void WaveformWidget::requestViews()
{
    for (int i = 0; i < 2; ++i) {
        Source &s = sources_[i];
        if (!hasFile(i)) continue;
        ++s.generation;
        readers_[i]->request(s.path, s.generation, qint64(start_ * SampleRate),
            qMax(qint64(1), qint64(duration_ * SampleRate)), qMax(1, plotRect().width()));
    }
    cursorTimer_.start(100);
}
void WaveformWidget::sliceReady(const WaveformSlice &slice)
{
    Source &s = sources_[slice.stream];
    if (slice.generation != s.generation || slice.path != s.path) return;
    const bool initial = s.info.frames == 0;
    s.info = slice.info;
    s.view = slice;
    s.loading = false;
    if (initial) {
        s.overview = slice;
        fitAll();
        emit fileLoaded(slice.stream, slice.path);
        emit loadingChanged();
    }
    invalidateFrame();
}
void WaveformWidget::readFailed(int stream, quint64 generation, const QString &error)
{
    if (generation != sources_[stream].generation) return;
    clearSource(stream);
    emit fileError(stream, error);
}
void WaveformWidget::updateCursor(double seconds)
{
    const double old = cursor_;
    cursor_ = qMax(0.0, seconds);
    for (int i = 0; i < 2; ++i) {
        Source &s = sources_[i];
        s.cursorValid = false;
        if (!s.live) continue;
        const qint64 frame = qint64(cursor_ * SampleRate);
        const qint64 first = paused_ ? s.frozenFirst : s.first;
        const qint64 last = paused_ ? s.frozenTotal : s.total;
        const QVector<qint16> &data = paused_ ? s.frozen : s.ring;
        if (frame >= first && frame < last && data.size() == Capacity * 2) {
            const int at = int(frame % Capacity) * 2;
            const QVector<quint8> &valid = paused_ ? s.frozenValid : s.valid;
            if (valid.size() == Capacity && valid[at/2]) {
                s.cursor[0] = data[at]; s.cursor[1] = data[at + 1]; s.cursorValid = true;
            }
        }
    }
    cursorTimer_.start(50);
    updateOverlay(old, cursor_);
}
void WaveformWidget::requestCursor()
{
    if (cursor_ < 0) return;
    for (int i = 0; i < 2; ++i) if (hasFile(i))
        readers_[i]->requestCursor(sources_[i].path, sources_[i].generation, qint64(cursor_ * SampleRate));
}
void WaveformWidget::cursorReady(int stream, quint64 generation, qint64 frame, int left, int right)
{
    Source &s = sources_[stream];
    if (generation != s.generation || frame != qint64(cursor_ * SampleRate)) return;
    s.cursor[0] = left; s.cursor[1] = right; s.cursorValid = true;
    update(QRect(0, height() - 25, width(), 25));
}
QVector<WavePeak> WaveformWidget::livePeaks(int stream, int channel, int width) const
{
    QVector<WavePeak> peaks(qMax(1, width));
    const Source &s = sources_[stream];
    const QVector<qint16> &data = paused_ ? s.frozen : s.ring;
    const QVector<quint8> &valid = paused_ ? s.frozenValid : s.valid;
    if (data.size() != Capacity * 2) return peaks;
    if (valid.size() != Capacity || width < 1) return peaks;
    const qint64 viewFirst = qint64(start_ * SampleRate);
    const qint64 span = qMax(Q_INT64_C(1), qint64(duration_ * SampleRate));
    qint64 frame = qMax(viewFirst, paused_ ? s.frozenFirst : s.first);
    const qint64 to = qMin(viewFirst + span, paused_ ? s.frozenTotal : s.total);
    const int step = qMax(1, s.sampleStep);
    frame += (s.samplePhase - int(frame % step) + step) % step;
    int at = int(frame % Capacity);
    // One integer boundary calculation per pixel, no floating-point division
    // per original frame. At stride 16 only the transmitted points are read.
    for (int x = 0; x < width && frame < to; ++x) {
        const qint64 end = qMin(to, viewFirst + ((x + 1) * span + width - 1) / width);
        while (frame < end) {
            if (valid[at]) peaks[x].add(data[at * 2 + channel]);
            frame += step; at += step;
            if (at >= Capacity) at -= Capacity;
        }
    }
    return peaks;
}

void WaveformWidget::drawBase(QPainter &p)
{
    p.fillRect(rect(), Qt::white);
    for (int lane = 0; lane < bands_.size(); ++lane)
        p.fillRect(bands_[lane], lane < 2 ? QColor("#f4f8fc") : QColor("#f2f9f7"));
    p.setPen(QColor("#e5edf3"));
    if(!gridLines_.isEmpty())p.drawLines(gridLines_.constData(),gridLines_.size());
    const QRect groupPlot=plotRect();p.setPen(QColor("#c9d6df"));
    for(int lane=0;lane<bands_.size();++lane)p.drawLine(bands_[lane].left(),bands_[lane].center().y(),bands_[lane].right(),bands_[lane].center().y());
    p.setPen(QColor("#b7ccd6"));p.drawLine(groupPlot.left(),groupPlot.top()+groupPlot.height()/2,groupPlot.right(),groupPlot.top()+groupPlot.height()/2);
    const QColor muted("#72869d"), grid("#e6edf4");
    const QRect plot = plotRect();
    QFont small = font(); small.setPixelSize(11);
    QFont normal = font(); normal.setPixelSize(12);
    p.setFont(normal);
    p.setPen(muted);
    QString names[2];
    for (int i = 0; i < 2; ++i) {
        const Source &s = sources_[i];
        names[i] = s.live ? QString::fromUtf8("实时") :
                   (s.loading ? QString::fromUtf8("读取中…") : QFileInfo(s.path).fileName());
        if (names[i].isEmpty()) names[i] = QString::fromUtf8("未载入");
    }
    if(!hasLive()) {
    p.drawText(QRect(0, 0, width() / 2, 20), Qt::AlignLeft | Qt::AlignVCenter,
        fontMetrics().elidedText(QString::fromUtf8("输入  ·  ") + names[0], Qt::ElideMiddle, width() / 2 - 15));
    p.drawText(QRect(width() / 2, 0, width() / 2, 20), Qt::AlignRight | Qt::AlignVCenter,
        fontMetrics().elidedText(QString::fromUtf8("输出  ·  ") + names[1], Qt::ElideMiddle, width() / 2 - 15));
    }
    for (int lane = 0; lane < 4; ++lane) {
        const int stream = lane / 2, channel = lane % 2;
        const Source &s = sources_[stream];
        const QRect band(plot.left(),plot.top()+lane*plot.height()/4,plot.width(),(lane+1)*plot.height()/4-lane*plot.height()/4);
        const double middle = band.center().y();
        p.setFont(normal); p.setPen(QColor("#193b63"));
        p.drawText(QRect(gutterCenter(false)-20, int(middle) - 10, 41, 20), Qt::AlignCenter,
            QString(stream == 0 ? "I/" : "O/") + (channel == 0 ? "L" : "R"));
        p.setFont(small); p.setPen(muted);
        QFont axisFont=small;axisFont.setPixelSize(10);p.setFont(axisFont);
        p.drawText(QRect(plot.left()-56,band.top(),51,14),Qt::AlignRight,"+"+QString::number(axisLimit(stream),'g',3));
        p.drawText(QRect(plot.left()-56,band.bottom()-14,51,14),Qt::AlignRight,"-"+QString::number(axisLimit(stream),'g',3));
        const QColor trace = channel == 0 ? QColor("#245d97") : QColor("#5699c8");
        p.save(); p.setClipRect(band, Qt::IntersectClip); p.setPen(QPen(trace, 1));
        const LaneGeometry &g = geometry_[lane];
        if (!g.columns.isEmpty()) {
            p.setPen(Qt::NoPen); p.setBrush(trace); p.drawRects(g.columns.constData(), g.columns.size());
            p.setBrush(Qt::NoBrush); p.setPen(QPen(trace, 1));
        }
        if (!g.lines.isEmpty()) p.drawLines(g.lines.constData(), g.lines.size());
        p.restore();
        if (!g.any) {
            p.setPen(muted); p.setFont(normal);
            const QString empty = QString::fromUtf8("—");
            p.drawText(band, Qt::AlignCenter, s.loading ? QString::fromUtf8("读取中…") : empty);
        }
    }
    p.setPen(grid); p.drawLine(plot.bottomLeft(), plot.bottomRight());
    p.setFont(small); p.setPen(muted);
    for (int tick = 0; tick <= 5; ++tick) {
        const int x = plot.left() + tick * plot.width() / 5;
        const QString value = QString::number(renderedStart_ + renderedDuration_ * tick / 5.0, 'f', renderedDuration_ < .1 ? 4 : 2);
        p.drawText(QRect(x - 25, plot.bottom() + 5, 50, 18), Qt::AlignCenter, value);
    }
}
void WaveformWidget::paintEvent(QPaintEvent *event)
{
    QElapsedTimer timing; timing.start();
    const bool rebuilt = frameDirty_ || backgroundSize_ != size();
    const bool newFrame = rebuilt || preparedFrame_;
    const qint64 prepared = rebuilt ? 0 : preparedUs_;
    if (rebuilt) rebuildCache();
    QPainter p(this); p.setClipRegion(event->region());
    if (sweeping()) drawSweep(p); else drawBase(p);
    drawLevelDifference(p);
    drawMagnification(p);
    const QRect plot = plotRect();
    const QColor ink("#193b63"), muted("#72869d");
    QFont small = font(); small.setPixelSize(11);
    QString readout;
    if (!sweeping() && cursor_ >= renderedStart_ && cursor_ <= renderedStart_ + renderedDuration_) {
        const int x = plot.left() + int((cursor_ - renderedStart_) * plot.width() / renderedDuration_);
        p.setPen(QPen(ink, 1, Qt::DashLine)); p.drawLine(x, plot.top(), x, plot.bottom());
        readout = QString("%1 s").arg(cursor_, 0, 'f', 5);
        for (int i = 0; i < 2; ++i) {
            const Source &s = sources_[i];
            const QString prefix=i==0?"I/":"O/";
            readout += s.cursorValid ? QString("    %1L %2  %1R %3").arg(prefix).arg(s.cursor[0] / 32768.0, 0, 'f', 3)
                .arg(s.cursor[1] / 32768.0, 0, 'f', 3) : QString("    %1L —  %1R —").arg(prefix);
        }
    }
    p.setPen(muted); p.setFont(small);
    p.drawText(QRect(0, height() - 23, width() - 50, 20), Qt::AlignLeft | Qt::AlignVCenter, readout);
    p.drawText(QRect(width() - 50, height() - 23, 50, 20), Qt::AlignRight | Qt::AlignVCenter, "t / s");
    p.end();
    const qint64 us = timing.nsecsElapsed() / 1000;
    paintTiming_.add(us);
    ++paintCalls_;
    const quint64 pixels = regionPixels(event->region().intersected(rect()));
    paintedPixels_ += pixels; maxPaintPixels_ = qMax(maxPaintPixels_, pixels);
    maxDamageRects_ = qMax(maxDamageRects_, event->region().rectCount());
    if (newFrame) {
        const double frameUs = double(us + prepared);
        averageRenderUs_ = averageRenderUs_ == 0 ? frameUs : averageRenderUs_ * .8 + frameUs * .2;
        refreshMs_ = 250;
    }
    preparedFrame_ = false; preparedUs_ = 0;
}
void WaveformWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    backgroundSize_ = QSize(); invalidateFrame();
    viewportTimer_.start(100);
}
void WaveformWidget::wheelEvent(QWheelEvent *event)
{
#if QT_VERSION >= 0x050000
    const int delta = event->angleDelta().y();
#else
    const int delta = event->delta();
#endif
#if QT_VERSION >= 0x050e00
    const double x = event->position().x();
#else
    const double x = event->pos().x();
#endif
    zoom(delta > 0 ? 0.8 : 1.25, qBound(0.0, (x - plotRect().left()) / plotRect().width(), 1.0));
    event->accept();
}
void WaveformWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !plotRect().contains(event->pos())) return;
    if (sweeping()) { freeze(); invalidateFrame(); return; }
    dragging_ = true; moved_ = false; pressPoint_ = event->pos(); pressStart_ = start_;
    updateCursor(start_ + duration_ * (event->pos().x() - plotRect().left()) / plotRect().width());
}
void WaveformWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (!dragging_) return;
    if ((event->pos() - pressPoint_).manhattanLength() > 4) moved_ = true;
    if (moved_) {
        if (hasLive()) freeze();
        start_ = pressStart_ - duration_ * (event->pos().x() - pressPoint_.x()) / plotRect().width();
        clampView(); viewportTimer_.start(80); invalidateFrame();
    }
}
void WaveformWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (dragging_ && !moved_)
        updateCursor(start_ + duration_ * (event->pos().x() - plotRect().left()) / plotRect().width());
    dragging_ = false;
}

void WaveformWidget::invalidateFrame()
{
    frameDirty_ = true; sweepPrepared_ = false;
    update();
}
void WaveformWidget::updateOverlay(double oldPosition, double newPosition)
{
    const QRect plot = plotRect();
    const double positions[] = {oldPosition, newPosition};
    for (int i = 0; i < 2; ++i) if (positions[i] >= renderedStart_ && positions[i] <= renderedStart_ + renderedDuration_) {
        const int x = plot.left() + int((positions[i] - renderedStart_) * plot.width() / renderedDuration_);
        update(QRect(x - 2, plot.top(), 5, plot.height() + 1));
    }
    update(QRect(0, height() - 25, width(), 25));
}
void WaveformWidget::setAutoScale(bool enabled)
{
    if (autoScale_ == enabled) return;
    autoScale_ = enabled;
    if(!paused_)for(int i=0;i<2;++i){groupReady_[i]=false;shrinkSince_[i]=-1;if(!enabled)groupAxis_[i]=32768;}
    if (!enabled&&!paused_) axisLimit_ = 32768;
    scaleInitialized_ = false; scaleClock_.restart();
    invalidateFrame();
}
void WaveformWidget::applyGroupScale(int group,int peak,qint64 now)
{
    if(paused_)return;
    if(!autoScale_){groupAxis_[group]=32768;groupReady_[group]=true;shrinkSince_[group]=-1;return;}
    if(!groupReady_[group]&&peak==0)return;
    double target=128;
    while(target<peak*1.2&&target<32768)target*=2;
    if(!groupReady_[group]||target>groupAxis_[group]){
        groupAxis_[group]=target;groupReady_[group]=true;shrinkSince_[group]=-1;
    }else if(target<=groupAxis_[group]*.5){
        if(shrinkSince_[group]<0||now<shrinkSince_[group])shrinkSince_[group]=now;
        if(now-shrinkSince_[group]>=2000){groupAxis_[group]=qMax(target,groupAxis_[group]*.5);shrinkSince_[group]=now;}
    }else shrinkSince_[group]=-1;
}
void WaveformWidget::updateScale()
{
    if(paused_)return;
    int peak[2]={0,0};
    for(int lane=0;lane<4;++lane){
        const QVector<WavePeak> &peaks=cachedPeaks_[lane];int from=0,to=peaks.size();const Source &s=sources_[lane/2];
        if(!s.live&&s.view.frameCount>0){
            const double first=double(s.view.firstFrame)/SampleRate,span=double(s.view.frameCount)/SampleRate;
            from=int(qBound(0.0,std::floor((start_-first)*peaks.size()/span),double(peaks.size())));
            to=int(qBound(0.0,std::ceil((start_+duration_-first)*peaks.size()/span),double(peaks.size())));
        }
        for(int i=from;i<to;++i)if(peaks[i].valid)peak[lane/2]=qMax(peak[lane/2],qMax(qAbs(int(peaks[i].low)),qAbs(int(peaks[i].high))));
    }
    for(int i=0;i<2;++i)applyGroupScale(i,peak[i],scaleClock_.elapsed());
    axisLimit_=groupAxis_[0];scaleInitialized_=groupReady_[0];
}
void WaveformWidget::drawMagnification(QPainter &p)
{
    if(!groupReady_[0]||!groupReady_[1])return;
    const QRect plot=plotRect();const QRect badge(gutterCenter(true)-23,plot.top()+plot.height()/2-11,47,20);
    QFont small=font();small.setPixelSize(11);p.setFont(small);
    p.setPen(QColor("#d8e5eb"));p.setBrush(QColor("#eef5f8"));p.drawRoundedRect(badge,4,4);
    p.setPen(QColor("#365c79"));p.drawText(badge,Qt::AlignCenter,QString::fromUtf8("×%1").arg(outputMagnification(),0,'g',3));
}
void WaveformWidget::rebuildCache()
{
    if (sweeping()) { prepareSweep(); return; }
    QElapsedTimer timing; timing.start();
    renderedStart_ = start_; renderedDuration_ = duration_;
    const QRect plot = plotRect();
    for (int lane = 0; lane < 4; ++lane) {
        const Source &s = sources_[lane / 2];
        cachedPeaks_[lane] = s.live ? livePeaks(lane / 2, lane % 2, plot.width()) : s.view.peaks[lane % 2];
    }
    updateScale();
    if (backgroundSize_ != size()) {
        backgroundSize_ = size(); bands_.clear(); gridLines_.clear();
        for (int lane = 0; lane < 4; ++lane) {
            const QRect band(plot.left(),plot.top()+lane*plot.height()/4,plot.width(),(lane+1)*plot.height()/4-lane*plot.height()/4);
            bands_.append(band);
            for (int tick = 0; tick <= 5; ++tick) {
                const int x = plot.left() + tick * plot.width() / 5;
                gridLines_.append(QLine(x, band.top(), x, band.bottom()));
            }
            gridLines_.append(QLine(band.left(), band.center().y(), band.right(), band.center().y()));
        }
    }
    for (int lane = 0; lane < 4; ++lane) {
        LaneGeometry &g = geometry_[lane];
        g.columns.clear(); g.lines.clear(); g.any = false;
        const QVector<WavePeak> &peaks = cachedPeaks_[lane];
        g.columns.reserve(peaks.size()); g.lines.reserve(peaks.size());
        const Source &s = sources_[lane / 2];
        const QRect &band = bands_[lane];
        const double middle = band.center().y();
        const double scale = (band.height() - 14) / 2.0 / groupAxis_[lane/2];
        const double first = s.live ? start_ : double(s.view.firstFrame) / SampleRate;
        const double span = s.live ? duration_ : double(s.view.frameCount) / SampleRate;
        QPointF previous; bool havePrevious = false;
        for (int j = 0; j < peaks.size(); ++j) {
            if (!peaks[j].valid) { havePrevious = false; continue; }
            const double x = plot.left() + ((first + span * j / peaks.size()) - start_) * plot.width() / duration_;
            if (x < plot.left() - 2 || x > plot.right() + 2) { havePrevious = false; continue; }
            g.any = true;
            const QPointF top(x, middle - peaks[j].high * scale);
            const QPointF bottom(x,middle-peaks[j].low*scale);
            if (peaks[j].high != peaks[j].low) {
                g.columns.append(QRect(qRound(x), qRound(top.y()), 1, qMax(1, qRound(bottom.y()) - qRound(top.y()) + 1)));
                havePrevious = false;
            } else {
                if (havePrevious) g.lines.append(QLineF(previous, top));
                else g.columns.append(QRect(qRound(x), qRound(top.y()), 1, 1));
                previous = top; havePrevious = true;
            }
        }
    }
    frameDirty_ = false; ++cacheBuilds_;
    renderTiming_.add(timing.nsecsElapsed() / 1000);
}
void WaveformWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event); dataDirty_ = false; invalidateFrame();
}
void WaveformWidget::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
        backgroundSize_ = QSize(); invalidateFrame();
    }
}
void WaveformWidget::reportMetrics()
{
    if (!hasLive()) return;
    emit log(QString("UI_PAINT session=%1 paused=%2 visible=%3 builds=%4 render_p95_us=%5 render_max_us=%6 paint_p95_us=%7 paint_max_us=%8 refresh_ms=%9 axis=%10 cache_bytes=%11 paint_calls=%12 paint_pixels_total=%13 paint_pixels_max=%14 damage_rects_max=%15 view=%16 plot_width=%17 plot_height=%18")
        .arg(session_).arg(paused_ ? 1 : 0).arg(isVisible() ? 1 : 0).arg(cacheBuilds_)
        .arg(renderTiming_.p95()).arg(renderTiming_.maximum).arg(paintTiming_.p95())
        .arg(paintTiming_.maximum).arg(refreshMs_).arg(axisLimit(), 0, 'g', 4).arg(renderCacheBytes())
        .arg(paintCalls_).arg(paintedPixels_).arg(maxPaintPixels_).arg(maxDamageRects_)
        .arg(sweeping() ? "sweep" : "frozen").arg(plotRect().width()).arg(plotRect().height()));
}
void WaveformWidget::endSession()
{
    liveTimer_.stop();
    if (dataDirty_ && !paused_ && isVisible()) refreshLive();
    if (metricsTimer_.isActive()) { reportMetrics(); metricsTimer_.stop(); }
}

quint64 WaveformWidget::renderCacheBytes() const
{
    // Account for retained capacity (including unused slots), container objects,
    // and conservative allocation metadata; excludes PCM rings and Qt backing store.
    quint64 bytes = quint64(sweepImage_.bytesPerLine()) * sweepImage_.height() + sizeof(sweepTags_) + sizeof(sweepImage_)
        + (sweepTags_[0].capacity() + sweepTags_[1].capacity()) * sizeof(qint64) + sizeof(geometry_) + sizeof(cachedPeaks_) + sizeof(bands_) + sizeof(gridLines_) + sizeof(backgroundSize_);
    bytes += quint64(bands_.capacity()) * sizeof(QRect) + quint64(gridLines_.capacity()) * sizeof(QLine);
    for (int lane = 0; lane < 4; ++lane) {
        bytes += quint64(cachedPeaks_[lane].capacity()) * sizeof(WavePeak);
        bytes += quint64(geometry_[lane].columns.capacity()) * sizeof(QRect);
        bytes += quint64(geometry_[lane].lines.capacity()) * sizeof(QLineF);
    }
    return bytes + 17 * 64; // QVector/image allocation metadata, 64 bytes each.
}
