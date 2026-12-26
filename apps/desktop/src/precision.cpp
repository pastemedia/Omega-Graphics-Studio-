// SPDX-License-Identifier: GPL-3.0-or-later
#include <QCheckBox>
#include <QTimer>
#include "main_window.hpp"
#include "suite_paths.hpp"
#include "studio_art.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_shaper.hpp"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QPainter>
#include <QSpinBox>
#include <QStatusBar>
#include <array>

namespace omega::ui {
namespace {
using Cmd=doc::PathCmd;
QPointF endpoint(const doc::PathSegment& s){
    return s.cmd==Cmd::CubicTo?QPointF(s.x3,s.y3):QPointF(s.x1,s.y1);
}
// de Casteljau at t = 1/2 preserves the original cubic exactly.
void bisect(doc::VectorPath& path,size_t i){
    auto& v=path.segments;
    auto a=endpoint(v[i-1]),d=endpoint(v[i]);
    if(v[i].cmd==Cmd::LineTo){
        auto mid=(a+d)/2;
        v.insert(v.begin()+std::ptrdiff_t(i),{Cmd::LineTo,mid.x(),mid.y()});
        return;
    }
    QPointF b(v[i].x1,v[i].y1),c(v[i].x2,v[i].y2);
    auto ab=(a+b)/2,bc=(b+c)/2,cd=(c+d)/2;
    auto p=(ab+bc)/2,q=(bc+cd)/2,m=(p+q)/2;
    v[i]={Cmd::CubicTo,q.x(),q.y(),cd.x(),cd.y(),d.x(),d.y()};
    v.insert(v.begin()+std::ptrdiff_t(i),{Cmd::CubicTo,ab.x(),ab.y(),p.x(),p.y(),m.x(),m.y()});
}
}
void MainWindow::bezier_lab(){
    auto id=canvas_->selected_layer();
    auto* src=id?doc_.find_layer(*id):nullptr;
    if(!src||canvas_->objects().size()!=1||src->common.lock_flags||src->vector.paths.empty()){
        statusBar()->showMessage("Choose a single unlocked vector to inspect.",5000);return;
    }
    auto art=src->vector;
    QDialog dialog(this);dialog.setWindowTitle("Bézier inspector");
    QVBoxLayout layout(&dialog);layout.setContentsMargins(20,18,20,18);layout.setSpacing(10);
    QLabel view;view.setFixedSize(510,280);layout.addWidget(&view);
    QSpinBox path,segment;
    path.setPrefix("Path   ");path.setRange(1,int(art.paths.size()));
    segment.setPrefix("Segment   ");
    auto* nav=new QHBoxLayout;nav->addWidget(&path);nav->addWidget(&segment);layout.addLayout(nav);
    auto* grid=new QGridLayout;layout.addLayout(grid);
    std::array<QDoubleSpinBox,6> fields;
    const QStringList labels={"Endpoint","Control 1","Control 2"};
    for(int i=0;i<6;++i){
        if(i%2==0)grid->addWidget(new QLabel(labels[i/2]),i/2,0);
        auto& box=fields[size_t(i)];box.setDecimals(3);box.setRange(-1.e8,1.e8);
        box.setPrefix(i%2?"Y   ":"X   ");box.setKeyboardTracking(false);
        grid->addWidget(&box,i/2,1+i%2);
    }
    QLabel note("Local pixel coordinates. The preview isolates the selected path.");layout.addWidget(&note);
    QDialogButtonBox buttons(QDialogButtonBox::Apply|QDialogButtonBox::Cancel);
    auto* split=buttons.addButton("Split at 50%",QDialogButtonBox::ActionRole);
    auto* convert=buttons.addButton("Convert",QDialogButtonBox::ActionRole);
    layout.addWidget(&buttons);
    auto active=[&]() -> doc::VectorPath& {return art.paths.at(size_t(path.value()-1));};
    auto current=[&]{return size_t(segment.value()-1);};
    auto draw=[&]{
        auto& points=active().segments;
        bool valid=current()<points.size();
        auto s=valid?points[current()]:doc::PathSegment{Cmd::Close};
        bool cubic=s.cmd==Cmd::CubicTo;
        bool editable=current()>0&&(s.cmd==Cmd::LineTo||cubic)&&points[current()-1].cmd!=Cmd::Close;
        split->setEnabled(editable&&points.size()<5000);convert->setEnabled(editable);
        convert->setText(cubic?"Make line":"Make cubic");
        auto end=endpoint(s);
        const double values[]={end.x(),end.y(),s.x1,s.y1,s.x2,s.y2};
        for(int i=0;i<6;++i){
            auto& box=fields[size_t(i)];
            QSignalBlocker block(box);
            box.setEnabled(i<2?s.cmd!=Cmd::Close:cubic);box.setValue(values[i]);
        }
        QPixmap pix(view.size());pix.fill(QColor("#151824"));
        QPainter g(&pix);g.setRenderHint(QPainter::Antialiasing);
        auto shape=curve(active());auto bounds=shape.controlPointRect();
        double z=std::min(462/std::max(1.,bounds.width()),232/std::max(1.,bounds.height()));
        QTransform t;t.translate(255,140);t.scale(z,z);t.translate(-bounds.center().x(),-bounds.center().y());
        g.setPen(QPen(QColor("#aba0ff"),2));g.drawPath(t.map(shape));
        if(cubic&&editable){
            auto b=t.map(QPointF(s.x1,s.y1)),c=t.map(QPointF(s.x2,s.y2));
            g.setPen(QPen(QColor("#6ed6c8"),1.5));
            g.drawLine(t.map(endpoint(points[current()-1])),b);g.drawLine(c,t.map(end));
            g.drawEllipse(b,4,4);g.drawEllipse(c,4,4);
        }
        if(s.cmd!=Cmd::Close){g.setBrush(Qt::white);g.drawEllipse(t.map(end),5,5);}
        g.end();view.setPixmap(pix);
    };
    auto refresh=[&]{
        QSignalBlocker block(segment);segment.setRange(1,std::max(1,int(active().segments.size())));
        segment.setValue(std::min(2,segment.maximum()));draw();
    };
    connect(&path,&QSpinBox::valueChanged,&dialog,refresh);
    connect(&segment,&QSpinBox::valueChanged,&dialog,draw);
    for(size_t i=0;i<6;++i)connect(&fields[i],&QDoubleSpinBox::valueChanged,&dialog,[&,i](double value){
        auto& s=active().segments.at(current());bool cubic=s.cmd==Cmd::CubicTo;
        double* coords[]={cubic?&s.x3:&s.x1,cubic?&s.y3:&s.y1,&s.x1,&s.y1,&s.x2,&s.y2};
        *coords[i]=value;draw();
    });
    connect(convert,&QPushButton::clicked,&dialog,[&]{
        auto& v=active().segments;auto i=current();auto a=endpoint(v[i-1]),b=endpoint(v[i]);
        auto left=(2*a+b)/3,right=(a+2*b)/3;
        if(v[i].cmd==Cmd::LineTo)v[i]={Cmd::CubicTo,left.x(),left.y(),right.x(),right.y(),b.x(),b.y()};
        else v[i]={Cmd::LineTo,b.x(),b.y()};
        draw();
    });
    connect(split,&QPushButton::clicked,&dialog,[&]{
        bisect(active(),current());segment.setMaximum(int(active().segments.size()));draw();
    });
    buttons.button(QDialogButtonBox::Apply)->setObjectName("primary");
    connect(buttons.button(QDialogButtonBox::Apply),&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    refresh();
    if(dialog.exec()==QDialog::Accepted)edit_layer(*id,[&](auto& l){
        art.raw_svg.clear();l.vector=std::move(art);
    },"Edit Bézier segments");
}

void MainWindow::type_pairs(){
    QDialog dialog(this);dialog.setWindowTitle("Type pairings");
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(18,18,18,18);
    QLineEdit headline("Field notes"),caption("LOKTAK    /    MANIPUR");
    headline.setMaxLength(100);caption.setMaxLength(150);
    QComboBox preset;
    const QStringList styles={"Masthead","Chapter","Cover","Signature","Editorial","Exhibition","Title card","Poster","Colophon","Label"};
    for(auto style:styles)for(int i=1;i<=20;++i)preset.addItem(style+QString("   %1").arg(i,2,10,QChar('0')));
    auto* form=new QFormLayout;layout.addLayout(form);
    form->addRow("Pairing",&preset);form->addRow("Title",&headline);form->addRow("Caption",&caption);
    QCheckBox isolated("Preview on plain paper");
    isolated.setChecked(true);
    layout.addWidget(&isolated);
    QLabel preview;preview.setFixedSize(520,340);preview.setAlignment(Qt::AlignCenter);layout.addWidget(&preview);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText("Insert three layers");layout.addWidget(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    std::array<doc::Layer,3> layers;
    auto font=typo::TextShaper::find_default_system_font();
    auto update=[&]{
        int style=preset.currentIndex()/20,v=preset.currentIndex()%20;
        auto draft=doc_.snapshot();
        if(isolated.isChecked()){
            draft.root_layer_ids.clear();draft.layers.clear();
            doc::Layer paper;paper.common.kind=doc::LayerKind::Vector;
            auto box=tools::make_rectangle({0,0,double(doc_.pixel_dimensions.width),double(doc_.pixel_dimensions.height)});
            box.fill=doc::FillStyle{paint(ink_.lightness()>155?QColor("#171925"):QColor("#fff6e4"))};
            box.stroke.reset();paper.vector.paths.push_back(box);
            draft.root_layer_ids.push_back(paper.common.id);draft.layers.emplace(paper.common.id,std::move(paper));
        }
        double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),u=std::min(w,h);
        double cy=h*(.21+.145*(style%5)),size=u*(.095+.012*(v%5));
        double x=.085*w;
        auto type=[&](int i,QString text,double y,double px,double spacing){
            auto& layer=layers[size_t(i)];layer.common.kind=doc::LayerKind::Text;
            layer.common.name=i?"Caption":"Title";
            auto& t=layer.text;t.text_utf8=text.toStdString();t.font_path=font;
            t.font_size_px=px;t.tracking_em=spacing;t.fill_color=paint(ink_);
            t.origin_y=y;
            double width=object_box(doc_,layer).w;
            if(width>.81*w)t.font_size_px*=.81*w/width;
            width=object_box(doc_,layer).w;
            t.origin_x=style>=5?(w-width)*.5:x;
        };
        type(0,headline.text(),cy,size,.018*(v/5));
        type(1,caption.text(),cy+(style%2?.066*u:-size*1.13),size*.24,.05+.035*(v/5));
        auto& rule=layers[2];rule.common.name="Accent";rule.common.kind=doc::LayerKind::Vector;
        double length=w*(.15+.15*(v%5));
        auto line=tools::make_rectangle({style>=5?(w-length)/2:x,cy+.021*u,length,.0028*u});
        line.fill=doc::FillStyle{paint(ink_)};line.stroke.reset();rule.vector.paths={line};
        for(const auto& layer:layers){draft.layers.emplace(layer.common.id,layer);draft.root_layer_ids.push_back(layer.common.id);}
        preview.setPixmap(artwork_preview(draft,510).scaled(preview.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(!headline.text().trimmed().isEmpty()&&!caption.text().trimmed().isEmpty());
    };
    QTimer timer;timer.setSingleShot(true);timer.setInterval(120);
    connect(&timer,&QTimer::timeout,&dialog,update);
    for(auto* input:{&headline,&caption})connect(input,&QLineEdit::textChanged,&dialog,[&]{timer.start();});
    connect(&isolated,&QCheckBox::toggled,&dialog,update);
    connect(&preset,&QComboBox::currentIndexChanged,&dialog,update);
    update();
    if(dialog.exec()!=QDialog::Accepted)return;
    timer.stop();update();if(!buttons.button(QDialogButtonBox::Ok)->isEnabled())return;
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    std::vector<Uuid> ids;
    for(auto& layer:layers){
        ids.push_back(layer.common.id);steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(layer)));
    }
    if(dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Insert type pairing",std::move(steps)),false)){
        canvas_->select_objects(ids);refresh_panels();canvas_->update();
    }else statusBar()->showMessage("Could not insert the pairing.",5000);
}
}
