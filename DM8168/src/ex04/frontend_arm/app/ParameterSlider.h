#ifndef EX04_PARAMETER_SLIDER_H
#define EX04_PARAMETER_SLIDER_H
#include <QWidget>
class QSlider;
class QSpinBox;
class QDoubleSpinBox;
class ParameterSlider : public QWidget {
    Q_OBJECT
public:
    explicit ParameterSlider(QSpinBox *spin,QWidget *parent);
    explicit ParameterSlider(QDoubleSpinBox *spin,QWidget *parent);
public slots:
    void refresh();
private slots:
    void changed(int value);
private:
    void setup(QWidget *spin);
    QSlider *slider_;
    QSpinBox *integer_;
    QDoubleSpinBox *decimal_;
};
#endif
