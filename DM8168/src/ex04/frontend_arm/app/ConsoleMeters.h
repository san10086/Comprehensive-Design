#ifndef EX04_CONSOLE_METERS_H
#define EX04_CONSOLE_METERS_H
#include <QWidget>
#include "RuntimeStatus.h"
class ConsoleMeters : public QWidget {
    Q_OBJECT
public:
    explicit ConsoleMeters(bool difference, QWidget *parent = 0);
    double budget() const { return budget_; }
    double difference() const { return difference_; }
    bool hasDifference() const { return levelValid_; }
signals:
    void levelDifferenceChanged(double value, bool valid);
public slots:
    void accept(const RuntimeStatus &status);
    void reset();
    void endSession();
protected:
    void paintEvent(QPaintEvent *);
private:
    bool differenceOnly_, baseline_, levelValid_;
    double budget_, difference_;
    RuntimeStatus current_, previous_;
};
#endif
