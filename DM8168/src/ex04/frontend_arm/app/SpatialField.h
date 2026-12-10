#ifndef EX04_SPATIAL_FIELD_H
#define EX04_SPATIAL_FIELD_H
#include <QWidget>
#include "RuntimeStatus.h"
class SpatialField : public QWidget {
    Q_OBJECT
public:
    explicit SpatialField(QWidget *parent=0);
    void setTarget(const RunRequest &request, int selected);
    void setView(int view);
    QPointF sourcePosition(int source) const;
public slots:
    void accept(const RuntimeStatus &status);
    void endSession();
signals:
    void sourceSelected(int source);
    void sourceMoved(int source, int azimuth, int distance);
protected:
    void paintEvent(QPaintEvent *);
    void mousePressEvent(QMouseEvent *);
    void mouseMoveEvent(QMouseEvent *);
    void mouseReleaseEvent(QMouseEvent *);
private:
    QPointF center() const;
    double radius() const;
    QPointF motionPosition(const MotionConfig &config, double phase, double scale) const;
    RunRequest target_;
    RuntimeStatus status_;
    MotionConfig heldMotion_;
    quint32 heldPhase_;
    bool held_;
    int selected_,view_,drag_;
};
#endif
