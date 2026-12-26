// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "suite_paths.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/tools/vector_shapes.hpp"
#include <QCheckBox>
#include <QColorDialog>
#include <QTimer>
#include <QDialog>
#include <QDir>
#include <QPainter>
#include <QStatusBar>
#include <cmath>
#include <numbers>

namespace omega::ui {
namespace {
const QStringList series={"Petals","Prism","Halo","Ripple","Pinwheel","Weave","Dunes","Orbit","Crest","Sprig","Quilt","Pulse"};
const QStringList icons={"Camera","Envelope","House","Book","Pencil","Cup","Printer","Folder","Mountain","Sun","Rain","Tree",
    "Shopping bag","Gift","Ticket","Tag","Calendar","Clock","Search","Location","Chat","Heart","Play","Headphones"};
constexpr int variants=12;
int motifs(){return int(series.size())*variants;}
// Each edition varies two independent geometry parameters. IDs 0..167
// remain stable for favourite names and documents from the first library.
const QStringList editions={"Lotus","Bamboo","Shuttle","Lantern","Canopy","Rays",
    "Crescent","Peaks","Estuary","Spiral","Ribbon","Lattice","Garland","Brocade"};
constexpr int baseCount=168, studyCount=4800, borderCount=500;
int total(){return baseCount+studyCount+borderCount;}
int collection(int i){
    if(i<baseCount)return i<motifs()?i/variants:-1;
    int k=i-baseCount;
    return int(series.size())+(k<studyCount?k/400:12+(k-studyCount)/250);
}
QString title(int index){
    if(index<baseCount)return index<motifs()?series[index/variants]+QString(" %1").arg(1+index%variants,2,10,QChar('0')):icons[index-motifs()];
    int k=index-baseCount;
    return editions[collection(index)-series.size()]+QString(" %1").arg(1+(k<studyCount?k%400:(k-studyCount)%250),3,10,QChar('0'));
}
template<class Add>
void draw_edition(int index,Add add){
    const int family=collection(index)-int(series.size());
    const int k=family<12?(index-baseCount)%400:(index-baseCount-studyCount)%250;
    const int a=family<12?k/20:k/25,b=family<12?k%20:k%25;
    const double u=a/19.,v=b/(family<12?19.:24.);
    const double tau=2*std::numbers::pi;
    auto disc=[&](double x,double y,double r,int c){
        QPainterPath p;p.addEllipse(QPointF(x,y),r,r);add(p,c,0.);
    };
    auto leaf=[&](double x,double y,double angle,double w,double h,int c){
        QPainterPath p;p.moveTo(0,0);p.cubicTo(-w,-h*.36,-w,-h*.63,0,-h);
        p.cubicTo(w*.85,-h*.75,w,-h*.19,0,0);
        QTransform t;t.translate(x,y);t.rotate(angle);add(t.map(p),c,0.);
    };
    auto thread=[&](QPainterPath p,int c,double width){add(p,c,width);};
    if(family==0){
        int n=5+a;
        for(int j=0;j<n;++j)leaf(50,50,j*360./n,(44+75*v)/n,44,j%2);
        for(int j=0;j<n;++j)leaf(50,50,(j+.5)*360./n,44./n,17+11*v,2);
        disc(50,50,5+v*4,0);
    }else if(family==1){
        for(int i=-1;i<2;++i){
            double x=50+i*(16+6*v),bend=18*(u-.5)+5*i;
            QPainterPath stem;stem.moveTo(x,91);stem.quadTo(x,39,x+bend,12);thread(stem,0,2.6);
            for(int j=1;j<=5;++j){
                double t=j/6.,sign=(i+j)%2?1:-1;
                leaf(x+bend*t*t,91-104*t+25*t*t,sign*(28+v*48),3.6,12+6*u+j,1+(j%2));
            }
        }
    }else if(family==2){
        for(int i=0;i<5;++i){
            QPainterPath p;double y=14+18*i;
            p.moveTo(7,y);p.lineTo(26+38*u,y-8);p.lineTo(93,y);
            p.lineTo(66-24*v,y+8);p.closeSubpath();add(p,i,0.);
            disc(26+38*u,y,2.6,i+1);
        }
    }else if(family==3){
        double w=21+12*u;
        QPainterPath handle;handle.addEllipse(QPointF(50,17),9,10);thread(handle,0,2);
        QPainterPath shell;shell.addRoundedRect(50-w,19,2*w,54,6+18*v,6+18*v);add(shell,1,0.);
        for(int j=-2;j<=2;++j){
            QPainterPath rib;rib.moveTo(50+j*w*.22,20);rib.quadTo(50+j*w*.63,47,50+j*w*.22,72);
            thread(rib,0,1.6);
            QPainterPath cord;cord.moveTo(50+j*3,73);cord.lineTo(50+j*(4+v*3),93-std::abs(j)*4);thread(cord,2,2);
        }
    }else if(family==4){
        QPainterPath trunk;trunk.moveTo(50,92);trunk.lineTo(50,29);thread(trunk,0,3);
        for(int j=0;j<6;++j)for(int side:{-1,1})
            leaf(50,81-j*9,side*(50+u*35-j*5),5+v*6,40-j*4,j%2+1);
        leaf(50,36,0,7,29,0);
    }else if(family==5){
        int n=9+a;
        for(int j=0;j<n;++j){
            double angle=tau*j/n,x=std::cos(angle),y=std::sin(angle),r=j%2?35:45;
            QPainterPath p;p.moveTo(50+x*(13+11*v),50+y*(13+11*v));p.lineTo(50+x*r,50+y*r);
            thread(p,j,35./n);
        }
        disc(50,50,9+11*v,0);
    }else if(family==6){
        QPainterPath moon,hole;moon.addEllipse(QPointF(46,50),38,38);
        hole.addEllipse(QPointF(56+u*16,43),34,34);
        add(moon.subtracted(hole),0,0.);
        add(curve(tools::make_star({71,44+12*v},16,4+5*v,4+a%6)),1,0.);
        disc(78,21,2+u*3,2);
    }else if(family==7||family==8){
        disc(22+56*u,23,9+8*v,2);
        for(int j=0;j<5;++j){
            QPainterPath p;double y=54+j*8;
            p.moveTo(6,y);
            if(family==7){
                p.lineTo(18+u*18,y-17+2*j);p.lineTo(42,y-5);p.lineTo(58+v*21,y-31+4*j);
                p.lineTo(94,y-4);
            }else p.cubicTo(22,y-45*v,58+17*u,y+24,94,y-14+6*j/5.);
            p.lineTo(94,92);p.lineTo(6,92);p.closeSubpath();add(p,j,0.);
        }
    }else if(family==9){
        for(int j=0;j<46;++j){
            double t=tau*j*(.32+.12*u),r=4+37*std::sqrt(j/45.);
            disc(50+r*std::cos(t),50+r*std::sin(t),1.4+(j/45.)*(1+v*3),j);
        }
    }else if(family==10){
        for(int j=0;j<10;++j){
            QPainterPath p;p.moveTo(8,28+j*5);
            p.cubicTo(26,88-40*u,66,6+30*v,92,74-j*5);thread(p,j,2.5);
        }
    }else if(family==11){
        for(int y=0;y<5;++y)for(int x=0;x<5;++x){
            QPainterPath p;double r=.3+6.6*v;p.addRoundedRect(-7,-7,14,14,r,r);
            QTransform t;t.translate(16+17*x,16+17*y);t.rotate((x+y)*(4+u*23));
            thread(t.map(p),x+y,1.8);
        }
    }else{
        int n=5+a;
        for(int side=0;side<4;++side){
            QTransform t;t.translate(50,50);t.rotate(side*90);t.translate(-50,-50);
            QPainterPath rail;rail.moveTo(6,6);rail.lineTo(94,6);thread(t.map(rail),0,1.4);
            for(int j=0;j<n;++j){
                double step=72./n,x=14+(j+.5)*step,h=4+v*6;
                QPainterPath p;p.moveTo(x,8);
                if(family==12){p.quadTo(x+step*.72,9+h*.5,x,9+h);p.quadTo(x-step*.72,9+h*.5,x,8);}
                else{p.lineTo(x+step*.45,8+h*.5);p.lineTo(x,8+h);p.lineTo(x-step*.45,8+h*.5);p.closeSubpath();}
                add(t.map(p),j,0.);
            }
            QPainterPath cap;cap.addEllipse(QPointF(10,10),2.5,2.5);add(t.map(cap),2,0.);
        }
    }
}
QPainterPath pictogram(int i){
    QPainterPath p;
    auto lines=[&](std::initializer_list<QPointF> pts){
        p.moveTo(*pts.begin());for(auto pt=pts.begin()+1;pt!=pts.end();++pt)p.lineTo(*pt);
    };
    auto box=[&](double x,double y,double w,double h,double r=3){p.addRoundedRect(x,y,w,h,r,r);};
    auto dot=[&](double x,double y,double r){p.addEllipse(QPointF(x,y),r,r);};
    switch(i){
    case 0:box(9,27,82,56,8);dot(50,55,17);lines({{28,27},{34,16},{60,16},{66,27}});dot(78,38,2);break;
    case 1:box(10,22,80,56);lines({{12,25},{50,56},{88,25}});break;
    case 2:lines({{8,48},{50,12},{92,48},{82,48},{82,87},{59,87},{59,60},{41,60},{41,87},{18,87},{18,48},{8,48}});break;
    case 3:for(int sign:{1,-1}){int x=50+sign*38;p.moveTo(50,28);p.quadTo(x,10,x,23);p.lineTo(x,76);p.quadTo(x,68,50,83);p.closeSubpath();}break;
    case 4:lines({{13,87},{19,64},{69,14},{86,31},{36,81},{13,87}});lines({{19,64},{36,81}});lines({{59,24},{76,41}});break;
    case 5:box(17,38,53,42,9);p.moveTo(70,43);p.cubicTo(96,36,96,69,70,64);for(int x:{32,50}){p.moveTo(x,28);p.cubicTo(x-7,23,x+7,16,x,10);}lines({{12,86},{79,86}});break;
    case 6:box(10,34,80,34);box(25,55,50,34);box(25,12,50,22);lines({{35,68},{65,68}});dot(77,44,1);break;
    case 7:lines({{10,79},{10,22},{39,22},{48,33},{88,33},{88,79},{10,79}});lines({{10,43},{88,43}});break;
    case 8:lines({{7,80},{38,25},{57,56},{69,39},{93,80},{7,80}});dot(71,19,7);lines({{29,42},{38,49},{46,39}});break;
    case 9:dot(50,50,22);for(int j=0;j<12;++j){double a=j*std::numbers::pi/6;lines({{50+32*cos(a),50+32*sin(a)},{50+42*cos(a),50+42*sin(a)}});}break;
    case 10:p.moveTo(22,57);p.cubicTo(0,48,13,26,28,31);p.cubicTo(31,5,72,8,73,32);p.cubicTo(94,29,96,57,76,57);p.closeSubpath();for(double x:{30,50,70})lines({{x,68},{x-6,82}});break;
    case 11:lines({{50,9},{22,43},{35,43},{14,73},{86,73},{65,43},{78,43},{50,9}});lines({{50,73},{50,90}});break;
    case 12:lines({{14,87},{20,32},{80,32},{86,87},{14,87}});p.moveTo(35,43);p.cubicTo(31,0,69,0,65,43);break;
    case 13:box(16,44,68,41);box(10,31,80,13);lines({{50,31},{50,85}});for(int s:{1,-1}){p.moveTo(50,31);p.cubicTo(50+s*36,-18,50+s*40,40,50,31);}break;
    case 14:lines({{10,24},{90,24},{90,40}});p.cubicTo(75,40,75,60,90,60);p.lineTo(90,76);p.lineTo(10,76);p.lineTo(10,60);p.cubicTo(25,60,25,40,10,40);p.closeSubpath();for(double y:{32,48,64})lines({{62,y},{62,y+4}});break;
    case 15:lines({{13,15},{51,15},{88,52},{52,88},{13,49},{13,15}});dot(31,32,5);break;
    case 16:box(14,23,72,61);for(double x:{31,69})lines({{x,13},{x,32}});lines({{14,42},{86,42}});for(int x:{31,50,69})for(int y:{55,70})dot(x,y,1);break;
    case 17:dot(50,50,37);lines({{50,26},{50,50},{67,59}});break;
    case 18:dot(43,43,29);lines({{64,64},{87,87}});break;
    case 19:p.moveTo(50,90);p.cubicTo(-49,-12,149,-12,50,90);dot(50,38,10);break;
    case 20:lines({{12,20},{88,20},{88,68},{42,68},{23,84},{23,68},{12,68},{12,20}});for(int x:{32,50,68})dot(x,44,2);break;
    case 21:p.moveTo(50,84);p.cubicTo(-36,23,37,0,50,33);p.cubicTo(63,0,136,23,50,84);break;
    case 22:dot(50,50,38);lines({{41,31},{68,50},{41,69},{41,31}});break;
    case 23:p.moveTo(13,62);p.cubicTo(4,0,96,0,87,62);box(13,53,16,30);box(71,53,16,30);break;
    }
    return p;
}
}

doc::Layer library_art(int index,QColor ink,bool mono){
    doc::Layer layer;
    layer.common.kind=doc::LayerKind::Vector;
    layer.common.name=title(index).toStdString();
    int v=index%variants,family=index/variants;
    QColor colors[]={ink,QColor::fromHsv((ink.hsvHue()+145+v*3)%360,146,228),
        QColor::fromHsv((ink.hsvHue()+316)%360,125,251)};
    auto add=[&](QPainterPath p,int color=0,double width=0.){
        auto path=vector_path(p);
        auto c=paint(colors[mono?0:color%3]);
        if(width>0)path.stroke=doc::StrokeStyle{c,width,doc::LineCap::Round,doc::LineJoin::Round};
        else path.fill=doc::FillStyle{c,doc::FillRule::EvenOdd};
        layer.vector.paths.push_back(std::move(path));
    };
    if(index>=baseCount){draw_edition(index,add);return layer;}
    if(index>=motifs()){add(pictogram(index-motifs()),0,4.5);return layer;}
    int n=5+v;
    auto rotate=[](double angle){QTransform t;t.translate(50,50);t.rotate(angle);return t;};
    auto disc=[&](double x,double y,double r,int k){QPainterPath p;p.addEllipse(QPointF(x,y),r,r);add(p,k);};
    switch(family){
    case 0:case 1:case 4:
        for(int j=0;j<n;++j){
            QPainterPath p;
            if(family==0)p.addEllipse(-32./n,-44,64./n,39);
            if(family==1){p.moveTo(0,-45);p.lineTo(55./n,-18);p.lineTo(0,-8);p.lineTo(-55./n,-18);p.closeSubpath();}
            if(family==4){p.moveTo(0,-5);p.cubicTo(28,-9,18,-36,0,-45);p.quadTo(18,-19,0,-5);}
            add(rotate(360.*j/n).map(p),j);
        }
        disc(50,50,6,0);break;
    case 2:
        for(int j=0;j<n;++j){QPainterPath p;double r=10+j*34./n;p.arcMoveTo(50-r,50-r,2*r,2*r,j*26);p.arcTo(50-r,50-r,2*r,2*r,j*26,277);add(p,j,20./n);}break;
    case 3:
        for(int j=0;j<n;++j){QPainterPath p;p.moveTo(10,19+j*60./n);p.cubicTo(33,3+j*60./n,66,37+j*60./n,90,19+j*60./n);add(p,j,26./n);}break;
    case 5:for(int j=0;j<n;++j){QPainterPath p;p.addRoundedRect(-30,-30,60,60,v+1,v+1);add(rotate(j*90./n).map(p),j,1.6);}break;
    case 6:
        for(int j=0;j<5;++j){QPainterPath p;p.moveTo(8,40+j*9);p.cubicTo(26,5+v*2+j*10,67,65-v*3+j*8,92,24+j*12);p.lineTo(92,88);p.lineTo(8,88);p.closeSubpath();add(p,j);}disc(24+v*4,16,8,2);break;
    case 7:
        for(int j=0;j<n;++j){QPainterPath p;p.addEllipse(-43,-15,86,30);add(rotate(j*180./n).map(p),j,1.5);}disc(50,50,7,0);break;
    case 8:add(curve(tools::make_star({50,50},44,30+v%4,8+v)));disc(50,50,24,1);add(curve(tools::make_regular_polygon({50,50},17,3+v%6)),2);break;
    case 9:{
        QPainterPath stem;stem.moveTo(50,90);stem.lineTo(50,12);add(stem,0,2);
        for(int j=0;j<n;++j){QPainterPath p;double y=88-j*67./n,s=j%2?1:-1;p.moveTo(50,y);p.quadTo(50+s*24,y,50+s*30,y-16);p.quadTo(50+s*10,y-20,50,y);add(p,j);}break;}
    case 10:
        for(int y=0;y<4;++y){for(int x=0;x<4;++x){QPainterPath p;p.moveTo(0,0);p.lineTo(19,0);p.lineTo(0,19);p.closeSubpath();QTransform t;t.translate(20+x*20,20+y*20);t.rotate(90*((x*(1+v%4)+y*(1+v/4))%4));t.translate(-9.5,-9.5);add(t.map(p),x+y);}}break;
    case 11:for(int j=0;j<n;++j){double h=12+60*std::abs(std::sin((j+1)*(.32+v*.07)));QPainterPath p;p.addRoundedRect(9+j*84./n,50-h/2,58./n,h,2,2);add(p,j);}break;
    }
    return layer;
}

void MainWindow::asset_browser(){
    QDialog d(this);d.setWindowTitle("Vector library");d.resize(847,586);
    QVBoxLayout layout(&d);
    layout.setContentsMargins(20,18,20,18);layout.setSpacing(12);
    auto* heading=new QLabel("Vector library");
    heading->setStyleSheet("font-size:21px;font-weight:600");
    layout.addWidget(heading);
    QColor colour=ink_;
    auto* bar=new QHBoxLayout;layout.addLayout(bar);
    QLineEdit search;search.setPlaceholderText("Search 5,468 vectors by collection or name");
    QComboBox filter;filter.addItems({"All collections","Favourites","Icons"});filter.addItems(series);filter.addItems(editions);
    QCheckBox mono("Single colour");
    bar->addWidget(&search,1);bar->addWidget(&filter);bar->addWidget(&mono);
    QPushButton tint("Ink");bar->addWidget(&tint);
    QListWidget list;list.setViewMode(QListView::IconMode);list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);list.setIconSize({106,96});list.setGridSize({131,136});
    list.setMinimumSize(420,286);layout.addWidget(&list);
    auto* bottom=new QHBoxLayout;layout.addLayout(bottom);
    QLabel count;QPushButton fav,insert("Insert vector");
    insert.setObjectName("primary");
    QPushButton prev("Previous"),next("Next");
    int page=0;
    constexpr int limit=48;
    bottom->addWidget(&count,1);bottom->addWidget(&prev);bottom->addWidget(&next);
    bottom->addWidget(&fav);bottom->addWidget(&insert);
    auto stars=QString::fromStdString(settings_.get_preference("vector.favourites")).split(',',Qt::SkipEmptyParts);
    auto current=[&]{return list.currentItem()?list.currentItem()->data(Qt::UserRole).toInt():-1;};
    auto refresh=[&]{
        int selected=current();list.clear();
        tint.setStyleSheet("padding:6px 18px;border-radius:5px;background:"+colour.name()+";color:"+(colour.lightness()<140?"white":"black"));
        std::vector<int> matches;
        const auto query=search.text().trimmed();
        // Interleave the collections so the first row shows the range of styles.
        for(int k=0;k<total();++k){
            int i=k<motifs()?(k%int(series.size()))*variants+k/int(series.size()):k;
            if(k<12*2)i=baseCount+(k%12)*400+((k/12)*93+127);
            else if(k<baseCount+24){
                int old=k-24;
                i=old<motifs()?(old%int(series.size()))*variants+old/int(series.size()):old;
            }else if(k<baseCount+studyCount){
                int offset=k-baseCount;
                int rank=offset/12-2;
                if(rank>=127)++rank;
                if(rank>=220)++rank;
                i=baseCount+(offset%12)*400+rank;
            }
            auto category=filter.currentIndex();
            if((category==1&&!stars.contains(title(i)))||(category==2&&collection(i)!=-1)||
               (category>=3&&collection(i)!=category-3)||(!query.isEmpty()&&!title(i).contains(query,Qt::CaseInsensitive)))continue;
            matches.push_back(i);
        }
        int pages=std::max(1,(int(matches.size())+limit-1)/limit);
        page=std::clamp(page,0,pages-1);
        prev.setEnabled(page>0);next.setEnabled(page+1<pages);
        for(int row=page*limit;row<std::min(int(matches.size()),(page+1)*limit);++row){
            int i=matches[size_t(row)];
            QPixmap icon(106,96);icon.fill(colour.lightness()>190?QColor("#292c38"):QColor("#f5f1eb"));
            QPainter painter(&icon);painter.setRenderHint(QPainter::Antialiasing);painter.translate(10,5);painter.scale(.86,.86);
            auto layer=library_art(i,colour,mono.isChecked());
            for(const auto& path:layer.vector.paths){
                auto c=path.fill?path.fill->color:path.stroke->color;
                auto color=QColor::fromRgbF(c.r,c.g,c.b);
                painter.setBrush(path.fill?QBrush(color):Qt::NoBrush);
                painter.setPen(path.stroke?QPen(color,path.stroke->width,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin):QPen(Qt::NoPen));
                painter.drawPath(curve(path));
            }
            painter.end();
            auto* item=new QListWidgetItem(icon,title(i),&list);item->setData(Qt::UserRole,i);
            if(selected==i)list.setCurrentItem(item);
        }
        if(list.count()&&!list.currentItem())list.setCurrentRow(0);
        count.setText(QString("%1 results    ·    Page %2 of %3").arg(matches.size()).arg(page+1).arg(pages));
        insert.setEnabled(list.count()>0);fav.setEnabled(list.count()>0);
    };
    connect(&list,&QListWidget::currentRowChanged,&d,[&]{fav.setText(current()>=0&&stars.contains(title(current()))?"★  Saved":"☆  Favourite");});
    connect(&fav,&QPushButton::clicked,&d,[&]{
        if(current()<0)return;
        auto key=title(current());
        if(!stars.removeAll(key))stars<<key;
        if(!settings_.set_preference("vector.favourites",stars.join(',').toStdString()))
            count.setText("Could not save favourites");
        else refresh();
    });
    connect(&prev,&QPushButton::clicked,&d,[&]{--page;refresh();});
    connect(&next,&QPushButton::clicked,&d,[&]{++page;refresh();});
    connect(&tint,&QPushButton::clicked,&d,[&]{
        auto chosen=QColorDialog::getColor(colour,&d,"Vector ink");
        if(chosen.isValid()){colour=chosen;refresh();}
    });
    connect(&search,&QLineEdit::textChanged,&d,[&]{page=0;refresh();});
    connect(&filter,&QComboBox::currentIndexChanged,&d,[&]{page=0;refresh();});
    connect(&mono,&QCheckBox::toggled,&d,refresh);
    connect(&insert,&QPushButton::clicked,&d,&QDialog::accept);
    connect(&list,&QListWidget::itemDoubleClicked,&d,&QDialog::accept);
    refresh();
    if(d.exec()!=QDialog::Accepted||current()<0)return;
    auto layer=library_art(current(),colour,mono.isChecked());
    double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),s=std::min(w,h)/300;
    if(current()>=baseCount+studyCount){
        layer.common.transform=Transform2d::scale(w/100,h/100);
    }else layer.common.transform=Transform2d::scale(s,s).compose(Transform2d::translate(w/2-50*s,h/2-50*s));
    insert_layer(std::move(layer));
}

bool library_test(const QString& dir){
    for(int i=0;i<total();++i){
        auto layer=library_art(i,QColor("#38309f"),false);
        if(layer.vector.paths.empty())return false;
        for(auto& path:layer.vector.paths)if(path.segments.empty()||(!path.stroke&&!path.fill))return false;
        if(dir.isEmpty())continue;
        auto art=doc::Document::create_from_physical(layer.common.name,{100,100,PhysicalUnit::Pixels},96,96);
        art.root_layer_ids.push_back(layer.common.id);art.layers.emplace(layer.common.id,std::move(layer));
        auto file=QDir(dir).filePath(title(i)+".svg");
        if(QFileInfo::exists(file)||!formats::export_document(art,file.toStdU16String(),{formats::ExportFormat::Svg}))return false;
    }
    return true;
}
}
