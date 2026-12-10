#include "SpatialField.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <cmath>
static const double Pi=3.14159265358979323846;
SpatialField::SpatialField(QWidget *parent) : QWidget(parent),heldPhase_(0),held_(false),selected_(0),view_(0),drag_(-1) {
    setObjectName("spatialField");setMinimumSize(230,146);setAccessibleName(QString::fromUtf8("声场与运动处理位置"));
}
QPointF SpatialField::center() const {return QPointF(width()/2.0,height()/2.0);}
double SpatialField::radius() const {return qMax(30.0,qMin(width()/2.0-40,height()/2.0-6));}
void SpatialField::setTarget(const RunRequest &r,int selected){target_=r;selected_=selected;update();}
void SpatialField::setView(int view){view_=view;update();}
void SpatialField::accept(const RuntimeStatus &s){
    if(s.running&&s.motionValid&&s.configuration.motion.paused){
        if(!held_){heldMotion_=status_.motionValid?status_.configuration.motion:s.configuration.motion;heldPhase_=s.phase;held_=true;}
    }else held_=false;
    status_=s;if(isVisible())update();
}
void SpatialField::endSession(){status_=RuntimeStatus();held_=false;update();}
QPointF SpatialField::sourcePosition(int source) const {
    const SoundDirection d=target_.isDual()?(source?target_.sourceB:target_.sourceA):target_.direction;
    const double a=d.azimuth*Pi/180,r=18+(qBound(10,source?target_.distanceB:target_.distanceA,80)-10)*(radius()-32)/70;
    return center()+QPointF(std::sin(a)*r,-std::cos(a)*r);
}
QPointF SpatialField::motionPosition(const MotionConfig &m,double phase,double scale) const {
    double t=phase*2*Pi,x=0,y=0,z=0;
    if(m.trajectory>=4){x=2*std::sin(t);y=m.trajectory==4?2*std::cos(40*Pi/180)*std::cos(t):3;z=2*std::cos(t)*(m.trajectory==4?std::sin(40*Pi/180):1);}
    else {
        if(m.trajectory==1){t*=m.clockwise?1:-1;x=m.radius*.1*std::sin(t);y=m.radius*.1*std::cos(t)-m.eccentricity*.1;}
        else if(m.trajectory==2){x=-m.extent*.1*std::cos(t);y=m.offset*.1;}
        else y=.1*(m.nearDistance+(m.farDistance-m.nearDistance)*.5*(1-std::cos(t)));
        const double a=m.bearing*Pi/180,rx=x*std::cos(a)+y*std::sin(a);y=y*std::cos(a)-x*std::sin(a);x=rx;
    }
    return center()+QPointF((view_==2?y:x)*scale,-(view_==0?y:z)*scale);
}
void SpatialField::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);const QPointF c=center();const double r=radius();
    const QColor line("#dce4ed"),dim("#63798d"),a("#137c9b"),b("#b57427");
    p.setPen(QPen(line,1));p.drawEllipse(c,r,r);p.drawLine(c-QPointF(r,0),c+QPointF(r,0));p.drawLine(c-QPointF(0,r),c+QPointF(0,r));
    QFont small=font();small.setPixelSize(11);p.setFont(small);p.setPen(dim);
    const bool motion=target_.isMotion();
    p.drawText(QRectF(c.x()-r-65,c.y()-r+2,60,16),Qt::AlignRight,QString::fromUtf8(!motion||view_==0?"前 0°":"上"));
    p.drawText(QRectF(c.x()-r-75,c.y()+r-18,70,16),Qt::AlignRight,QString::fromUtf8(!motion||view_==0?"后 180°":"下"));
    p.drawText(QRectF(c.x()-r-30,c.y()-8,25,16),Qt::AlignCenter,QString::fromUtf8(motion&&view_==2?"后":"左"));
    p.drawText(QRectF(c.x()+r+5,c.y()-8,25,16),Qt::AlignCenter,QString::fromUtf8(motion&&view_==2?"前":"右"));
    p.setPen(QPen(line,1));p.setBrush(QColor("#f5f8fb"));p.drawEllipse(c,12,12);p.setPen(dim);p.drawText(QRectF(c-QPointF(20,8),QSizeF(40,16)),Qt::AlignCenter,QString::fromUtf8("听者"));
    if(motion){
        const MotionConfig &m=target_.motion;
        const bool actual=status_.running&&status_.motionValid;
        const MotionConfig &current=actual?(held_?heldMotion_:status_.configuration.motion):m;
        double size=1;
        for(int i=0;i<=72;++i){const QPointF target=motionPosition(m,i/72.0,1)-c,confirmed=motionPosition(current,i/72.0,1)-c;
            size=qMax(size,qMax(qMax(qAbs(target.x()),qAbs(target.y())),qMax(qAbs(confirmed.x()),qAbs(confirmed.y()))));}
        const double scale=(r-7)/size;QPainterPath path;
        for(int i=0;i<=72;++i){const QPointF pt=motionPosition(m,i/72.0,scale);if(i)path.lineTo(pt);else path.moveTo(pt);}
        p.setPen(QPen(a,1.4));p.setBrush(Qt::NoBrush);p.drawPath(path);
        const quint32 currentPhase=held_?heldPhase_:status_.phase;
        const double phase=actual?double(currentPhase)/motion_period_frames(&current):0;
        const QPointF pt=motionPosition(current,phase,scale);
        if(actual&&!current.paused){QPainterPath tail;for(int i=0;i<8;++i){const QPointF point=motionPosition(current,phase-(7-i)*.008,scale);if(i)tail.lineTo(point);else tail.moveTo(point);}p.setPen(QPen(a,2.3));p.setBrush(Qt::NoBrush);p.drawPath(tail);}
        p.setPen(QPen(Qt::white,2));p.setBrush(a);p.drawEllipse(pt,5,5);
        p.setPen(dim);
        float az=0,el=0,d=0;
        if(actual){if(current.trajectory>=4)motion_fixed_point(current.trajectory,phase*360,&az,&el,&d);else motion_point(&current,currentPhase,&az,&d);}
        p.drawText(QRect(6,height()-18,width()-12,16),Qt::AlignRight,actual?QString::fromUtf8("%1° / %2° / %3").arg(qRound(az)%360).arg(qRound(el)).arg(d,0,'f',1):QString::fromUtf8("—"));
    } else {
        const SoundDirection active=target_.isDual()?(selected_?target_.sourceB:target_.sourceA):target_.direction;
        p.setPen(Qt::NoPen);p.setBrush(QColor("#bdccd9"));foreach(int az,SoundDirection::azimuths(active.elevation)){double angle=az*Pi/180;p.drawEllipse(c+QPointF(std::sin(angle)*r,-std::cos(angle)*r),1.5,1.5);}
        for(int i=0;i<(target_.isDual()?2:1);++i){const QPointF pos=sourcePosition(i);p.setPen(QPen(i?b:a,1));p.drawLine(c,pos);
            p.setBrush(i?b:a);p.setPen(QPen(Qt::white,2));if(i)p.drawRoundedRect(QRectF(pos-QPointF(13,13),QSizeF(26,26)),5,5);else p.drawEllipse(pos,13,13);
            if(i==selected_){p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#183552"),1.5));p.drawEllipse(pos,17,17);}
            p.setPen(Qt::white);p.drawText(QRectF(pos-QPointF(12,10),QSizeF(24,20)),Qt::AlignCenter,i?"B":"A");}
    }
}
void SpatialField::mousePressEvent(QMouseEvent *e){
    if(target_.isMotion()||!isEnabled()||e->button()!=Qt::LeftButton)return;
    for(int i=0;i<(target_.isDual()?2:1);++i)if(QLineF(e->pos(),sourcePosition(i)).length()<22){drag_=i;emit sourceSelected(i);break;}
}
void SpatialField::mouseMoveEvent(QMouseEvent *e){
    if(drag_<0)return;
    const QPointF delta=e->pos()-center();
    const int az=(qRound(std::atan2(delta.x(),-delta.y())*180/Pi)+360)%360;
    const int d=qBound(10,qRound(10+(QLineF(QPointF(),delta).length()-18)*70/(radius()-32)),80);
    emit sourceMoved(drag_,az,d);
}
void SpatialField::mouseReleaseEvent(QMouseEvent *){drag_=-1;}
