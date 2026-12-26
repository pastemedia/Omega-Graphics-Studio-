// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "suite_paths.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/tools/vector_shapes.hpp"
#include <QCheckBox>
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
int total(){return motifs()+int(icons.size());}
QString title(int index){
    return index<motifs()?series[index/variants]+QString(" %1").arg(1+index%variants,2,10,QChar('0')):icons[index-motifs()];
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
    auto* bar=new QHBoxLayout;layout.addLayout(bar);
    QLineEdit search;search.setPlaceholderText("Search 168 editable vectors");
    QComboBox filter;filter.addItems({"All collections","Favourites","Icons"});filter.addItems(series);
    QCheckBox mono("Single colour");
    bar->addWidget(&search,1);bar->addWidget(&filter);bar->addWidget(&mono);
    QListWidget list;list.setViewMode(QListView::IconMode);list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);list.setIconSize({106,96});list.setGridSize({131,136});
    list.setMinimumSize(420,286);layout.addWidget(&list);
    auto* bottom=new QHBoxLayout;layout.addLayout(bottom);
    QLabel count;QPushButton fav,insert("Insert vector");
    insert.setObjectName("primary");
    bottom->addWidget(&count,1);bottom->addWidget(&fav);bottom->addWidget(&insert);
    auto stars=QString::fromStdString(settings_.get_preference("vector.favourites")).split(',',Qt::SkipEmptyParts);
    auto current=[&]{return list.currentItem()?list.currentItem()->data(Qt::UserRole).toInt():-1;};
    auto refresh=[&]{
        int selected=current();list.clear();
        // Interleave the collections so the first row shows the range of styles.
        for(int k=0;k<total();++k){
            int i=k<motifs()?(k%int(series.size()))*variants+k/int(series.size()):k;
            auto category=filter.currentIndex();
            if((category==1&&!stars.contains(title(i)))||(category==2&&i<motifs())||
               (category>=3&&i/variants!=category-3)||!title(i).contains(search.text().trimmed(),Qt::CaseInsensitive))continue;
            QPixmap icon(106,96);icon.fill(ink_.lightness()>190?QColor("#292c38"):QColor("#f5f1eb"));
            QPainter painter(&icon);painter.setRenderHint(QPainter::Antialiasing);painter.translate(10,5);painter.scale(.86,.86);
            auto layer=library_art(i,ink_,mono.isChecked());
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
        count.setText(QString("%1 vectors    ·    Ink %2").arg(list.count()).arg(ink_.name()));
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
    connect(&search,&QLineEdit::textChanged,&d,refresh);
    connect(&filter,&QComboBox::currentIndexChanged,&d,refresh);
    connect(&mono,&QCheckBox::toggled,&d,refresh);
    connect(&insert,&QPushButton::clicked,&d,&QDialog::accept);
    connect(&list,&QListWidget::itemDoubleClicked,&d,&QDialog::accept);
    refresh();
    if(d.exec()!=QDialog::Accepted||current()<0)return;
    auto layer=library_art(current(),ink_,mono.isChecked());
    double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),s=std::min(w,h)/300;
    layer.common.transform=Transform2d::scale(s,s).compose(Transform2d::translate(w/2-50*s,h/2-50*s));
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
