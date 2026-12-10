#include "ParameterSlider.h"
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QVariant>
ParameterSlider::ParameterSlider(QSpinBox *spin,QWidget *parent):QWidget(parent),integer_(spin),decimal_(0){setup(spin);connect(spin,SIGNAL(valueChanged(int)),this,SLOT(refresh()));}
ParameterSlider::ParameterSlider(QDoubleSpinBox *spin,QWidget *parent):QWidget(parent),integer_(0),decimal_(spin){setup(spin);connect(spin,SIGNAL(valueChanged(double)),this,SLOT(refresh()));}
void ParameterSlider::setup(QWidget *spin){
    QHBoxLayout *row=new QHBoxLayout(this);row->setContentsMargins(0,0,0,0);row->setSpacing(8);
    slider_=new QSlider(Qt::Horizontal,this);slider_->setObjectName(spin->objectName()+"Slider");slider_->setAccessibleName(spin->objectName());slider_->setMinimumWidth(28);
    spin->setProperty("parameterEditor",true);
    spin->setMinimumWidth(0);spin->setFixedWidth(54);
    if(integer_){integer_->setButtonSymbols(QAbstractSpinBox::NoButtons);integer_->setAlignment(Qt::AlignCenter);}else{decimal_->setButtonSymbols(QAbstractSpinBox::NoButtons);decimal_->setAlignment(Qt::AlignCenter);}
    row->addWidget(slider_,1);row->addWidget(spin);refresh();connect(slider_,SIGNAL(valueChanged(int)),this,SLOT(changed(int)));
}
void ParameterSlider::refresh(){
    slider_->blockSignals(true);slider_->setRange(integer_?integer_->minimum():qRound(decimal_->minimum()*10),integer_?integer_->maximum():qRound(decimal_->maximum()*10));
    slider_->setValue(integer_?integer_->value():qRound(decimal_->value()*10));slider_->blockSignals(false);
}
void ParameterSlider::changed(int value){if(integer_)integer_->setValue(value);else decimal_->setValue(value/10.0);}
