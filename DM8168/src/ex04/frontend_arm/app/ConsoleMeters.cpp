#include "ConsoleMeters.h"
#include <QPainter>
#include <cmath>
ConsoleMeters::ConsoleMeters(bool difference, QWidget *parent)
    : QWidget(parent), differenceOnly_(difference) {
    setObjectName(difference ? "earDifference" : "runtimeStatistics");
    setAccessibleName(QString::fromUtf8(difference ? "双耳 RMS 电平差，正值左强，负值右强" : "运行统计"));
    if (difference) setFixedSize(76,26); else setFixedHeight(32);
    reset();
}
void ConsoleMeters::reset() {
    current_=previous_=RuntimeStatus(); baseline_=levelValid_=false; budget_=-1; difference_=0; update();
    if(differenceOnly_)emit levelDifferenceChanged(difference_,levelValid_);
}
void ConsoleMeters::endSession() { budget_=-1; levelValid_=false; update(); if(differenceOnly_)emit levelDifferenceChanged(difference_,false); }
void ConsoleMeters::accept(const RuntimeStatus &s) {
    current_=s;
    if (s.countersValid) {
        if (baseline_ && s.elapsedUs>=previous_.elapsedUs && s.elapsedUs-previous_.elapsedUs>=800000) {
            if (s.frames>previous_.frames && s.processUs>=previous_.processUs)
                budget_=100.0*(s.processUs-previous_.processUs)*44100.0/((s.frames-previous_.frames)*1000000.0);
            else budget_=-1;
            previous_=s;
        } else if (!baseline_ || s.elapsedUs<previous_.elapsedUs || s.frames<previous_.frames) {
            previous_=s; baseline_=true; budget_=-1;
        }
    } else { baseline_=false; budget_=-1; }
    levelValid_=s.running && s.levelValid && s.levelFrames>0 && (s.energyLeft || s.energyRight);
    if(levelValid_) difference_=s.energyLeft==0?-HUGE_VAL:s.energyRight==0?HUGE_VAL:10*std::log10(double(s.energyLeft)/s.energyRight);
    if(!s.running) { budget_=-1; levelValid_=false; }
    if(differenceOnly_)emit levelDifferenceChanged(difference_,levelValid_);
    update();
}
void ConsoleMeters::paintEvent(QPaintEvent *) {
    QPainter p(this); const QColor ink("#183552"),dim("#63798d"),track("#edf3f8"),a("#137c9b");
    QFont small=font();small.setPixelSize(11);p.setFont(small);
    if(differenceOnly_) {
        p.setPen(ink);const QString value=!levelValid_?QString::fromUtf8("—"):
            (difference_==HUGE_VAL?QString::fromUtf8("+∞"):difference_==-HUGE_VAL?QString::fromUtf8("−∞"):
            qAbs(difference_)<.05?QString("0.0"):(difference_>0?"+":"")+QString::number(difference_,'f',1))+" dB";
        p.drawText(rect(),Qt::AlignRight|Qt::AlignVCenter,value);return;
    }
    const int split=180;const int middle=height()/2;
    QFont caption=font();caption.setPixelSize(12);p.setFont(caption);p.setPen(dim);
    p.drawText(QRect(0,0,30,height()),Qt::AlignVCenter,QString::fromUtf8("预算"));
    QFont number=font();number.setPixelSize(15);p.setFont(number);p.setPen(ink);
    p.drawText(QRect(34,0,60,height()),Qt::AlignVCenter,budget_<0?QString::fromUtf8("—"):QString::number(budget_,'f',1)+"%");
    p.fillRect(QRect(98,middle-2,68,4),track);
    if(budget_>=0)p.fillRect(QRect(98,middle-2,qRound(68*qMin(100.0,budget_)/100),4),budget_>100?QColor("#b57427"):a);
    p.setPen(QColor("#dce4ed"));p.drawLine(split,7,split,height()-7);
    const char *names[]={"超预算","丢块","采集溢出","播放欠载"};
    const quint64 values[]={current_.overBudget,current_.dropped,current_.captureXruns,current_.playbackXruns};
    const int cell=(width()-split-12)/4;
    for(int i=0;i<4;++i){const int x=split+12+i*cell;p.setFont(caption);p.setPen(dim);
        p.drawText(QRect(x,0,cell-24,height()),Qt::AlignVCenter,QString::fromUtf8(names[i]));
        p.setPen(current_.countersValid&&values[i]?QColor("#b57427"):ink);
        p.drawText(QRect(x,0,cell-10,height()),Qt::AlignRight|Qt::AlignVCenter,current_.countersValid?QString::number(values[i]):QString::fromUtf8("—"));}
}
