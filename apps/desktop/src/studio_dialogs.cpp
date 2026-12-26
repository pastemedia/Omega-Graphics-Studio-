// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "studio_art.hpp"
#include "omega/typography/text_layout.hpp"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QMenuBar>
#include <QPainter>
#include <QScrollArea>
#include <QStatusBar>
#include <QTimer>
#include <cmath>

namespace omega::ui {
namespace {
struct Parameter {
    const char* key;
    const char* label;
    double low,high,initial,step=.01;
};
struct Effect {
    const char* id;
    const char* title;
    std::vector<Parameter> parameters;
};

const std::vector<Effect> effects{
    {"brightness_contrast","Brightness & contrast",{{"brightness","Brightness",-1,1,.08},{"contrast","Contrast",-1,1,.15}}},
    {"exposure","Exposure",{{"stops","Exposure (EV)",-4,4,.35},{"gamma","Gamma",.1,4,1}}},
    {"hue_saturation","Hue & saturation",{{"hue_deg","Hue (°)",-180,180,0,1},{"saturation","Saturation",-1,1,.25},{"lightness","Lightness",-1,1,0}}},
    {"levels","Levels",{{"in_black","Black point",0,.98,.04},{"in_white","White point",.01,1,.96},
        {"gamma","Gamma",.1,4,1},{"out_black","Output black",0,1,0},{"out_white","Output white",0,1,1}}},
    {"curves","Tone curve",{{"shadow","Shadows",0,1,.18},{"mid","Midtones",0,1,.5},{"light","Highlights",0,1,.82}}},
    {"monochrome","Black and white",{}},
    {"sepia","Sepia",{}},
    {"posterize","Posterize",{{"levels","Tones per channel",2,64,6,1}}},
    {"threshold","Threshold",{{"cutoff","Cutoff",0,1,.5}}},
    {"invert","Invert",{}},
    {"develop","Develop grade",{{"temperature","Temperature",-100,100,0,1},{"tint","Tint",-100,100,0,1},
        {"exposure_ev","Exposure (EV)",-5,5,0},{"contrast","Contrast",-100,100,0,1},
        {"highlights","Highlights",-100,100,0,1},{"shadows","Shadows",-100,100,0,1},
        {"whites","Whites",-100,100,0,1},{"blacks","Blacks",-100,100,0,1},
        {"clarity","Clarity",-100,100,0,1},{"vibrance","Vibrance",-100,100,0,1},
        {"saturation","Saturation",-100,100,0,1},{"vignette","Vignette",-100,100,0,1},
        {"split_shadow_hue","Shadow hue",0,360,220,1},{"split_shadow_sat","Shadow colour",0,100,0,1},
        {"split_highlight_hue","Highlight hue",0,360,45,1},{"split_highlight_sat","Highlight colour",0,100,0,1}}}
};

// Changes live in a separate copy until the dialog commits a single command.
class StudioPreview final:public QDialog {
    QLabel* preview=new QLabel;
    QPixmap original,current;
    QSlider* split=new QSlider(Qt::Horizontal);
    QTimer debounce;
    void compare(){
        if(current.isNull())return;
        auto result=current;
        QPainter painter(&result);
        int x=current.width()*split->value()/100;
        if(x>0)painter.drawPixmap(0,0,original,0,0,x,original.height());
        if(x>0&&x<current.width()){
            painter.setPen(QPen(Qt::white,2));
            painter.drawLine(x,0,x,current.height());
        }
        painter.end();
        preview->setPixmap(result);
    }
public:
    doc::Document draft;
    QFormLayout* form=new QFormLayout;
    QDialogButtonBox* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::Reset);
    QLabel* note=new QLabel;
    std::function<void()> prepare;
    StudioPreview(QWidget* owner,const doc::Document& page,QString title):QDialog(owner),draft(page.snapshot()){
        setWindowTitle(title);
        auto* layout=new QVBoxLayout(this);
        auto* row=new QHBoxLayout;
        layout->addLayout(row,1);
        auto* left=new QVBoxLayout;
        row->addLayout(left);
        preview->setFixedSize(432,380);
        preview->setAlignment(Qt::AlignCenter);
        preview->setStyleSheet("background:#12141b;border-radius:6px;");
        left->addWidget(preview);
        auto* compareRow=new QHBoxLayout;
        auto* before=new QPushButton("Before");
        auto* after=new QPushButton("After");
        for(auto* b:{before,after})b->setAutoDefault(false);
        connect(before,&QPushButton::clicked,this,[this]{split->setValue(100);});
        connect(after,&QPushButton::clicked,this,[this]{split->setValue(0);});
        compareRow->addWidget(before);
        split->setRange(0,100);split->setAccessibleName("Before and after split");
        compareRow->addWidget(split,1);compareRow->addWidget(after);
        left->addLayout(compareRow);
        auto* scroll=new QScrollArea;
        scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setMinimumWidth(340);
        auto* controls=new QWidget;
        auto* stack=new QVBoxLayout(controls);
        auto* heading=new QLabel(title);
        heading->setStyleSheet("font-size:17px;font-weight:600;padding-bottom:6px;");
        stack->addWidget(heading);
        stack->addLayout(form);stack->addStretch();
        scroll->setWidget(controls);row->addWidget(scroll,1);
        note->setWordWrap(true);
        layout->addWidget(note);
        layout->addWidget(buttons);
        buttons->button(QDialogButtonBox::Ok)->setStyleSheet(
            "background:#6751cf; color:white; padding:6px 18px; border-radius:4px;");
        buttons->button(QDialogButtonBox::Ok)->setMinimumWidth(90);
        buttons->button(QDialogButtonBox::Ok)->setText("Apply");
        connect(buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(split,&QSlider::valueChanged,this,[this]{compare();});
        debounce.setSingleShot(true);
        connect(&debounce,&QTimer::timeout,this,[this]{render();});
        original=artwork_preview(page,432).scaled(preview->size(),Qt::KeepAspectRatio,Qt::SmoothTransformation);
    }
    void schedule(){debounce.start(100);}
    void render(){
        debounce.stop();
        prepare();
        current=artwork_preview(draft,432).scaled(preview->size(),Qt::KeepAspectRatio,Qt::SmoothTransformation);
        compare();
    }
    QDoubleSpinBox* field(Parameter param,double value){
        auto* spin=new QDoubleSpinBox;
        spin->setObjectName(param.key);
        spin->setAccessibleName(param.label);
        spin->setDecimals(param.step>=1?0:2);
        spin->setRange(param.low,param.high);spin->setSingleStep(param.step);
        spin->setValue(value);spin->setKeyboardTracking(false);
        auto* slider=new QSlider(Qt::Horizontal);
        slider->setAccessibleName(param.label);
        slider->setRange(0,int(std::lround((param.high-param.low)/param.step)));
        slider->setValue(int(std::lround((spin->value()-param.low)/param.step)));
        slider->setMinimumWidth(68);
        connect(slider,&QSlider::valueChanged,this,[spin,param](int v){spin->setValue(param.low+v*param.step);});
        connect(spin,&QDoubleSpinBox::valueChanged,this,[this,slider,param](double v){
            QSignalBlocker block(slider);
            slider->setValue(int(std::lround((v-param.low)/param.step)));
            schedule();
        });
        connect(buttons->button(QDialogButtonBox::Reset),&QPushButton::clicked,this,[spin,value]{spin->setValue(value);});
        auto* container=new QWidget;
        auto* line=new QHBoxLayout(container);
        line->setContentsMargins(0,0,0,0);
        line->addWidget(slider,1);line->addWidget(spin);
        form->addRow(param.label,container);
        return spin;
    }
};
}

void MainWindow::build_effects(QVBoxLayout* layout){
    auto* menu=menuBar()->addMenu("Effects");
    auto edit=[this]{
        auto id=canvas_->selected_layer();
        if(!id||!doc_.find_layer(*id)||doc_.layers.at(*id).common.kind!=doc::LayerKind::Adjustment){
            statusBar()->showMessage("Select an adjustment layer first",4000);return;
        }
        effect_dialog(doc_.layers.at(*id).adjustment.filter_id,id);
    };
    menu->addAction("Edit selected effect…",edit);
    commands_.push_back({"Edit selected effect","Effects",edit});
    auto* button=new QPushButton("Edit selected effect…");
    layout->addWidget(button);
    connect(button,&QPushButton::clicked,this,edit);
    menu->addSeparator();
    auto* title=new QLabel("ADD ADJUSTMENT LAYER");
    title->setObjectName("section");layout->addWidget(title);
    for(const auto& effect:effects){
        auto add=[this,key=effect.id]{effect_dialog(key);};
        auto* b=new QPushButton(effect.title);
        layout->addWidget(b);
        connect(b,&QPushButton::clicked,this,add);
        menu->addAction(QString(effect.title)+"…",add);
        commands_.push_back({effect.title,"Effects",add});
    }
    menu->addSeparator();
}

void MainWindow::effect_dialog(std::string key,std::optional<Uuid> id){
    auto spec=std::find_if(effects.begin(),effects.end(),[&](const auto& e){return e.id==key;});
    if(spec==effects.end()){statusBar()->showMessage("This adjustment has no editable controls",4000);return;}
    StudioPreview d(this,doc_,spec->title);
    if(!id){
        doc::Layer layer;
        layer.common.kind=doc::LayerKind::Adjustment;
        layer.common.name=spec->title;
        layer.adjustment.filter_id=key;
        auto uid=layer.common.id;
        d.draft.root_layer_ids.push_back(uid);d.draft.layers.emplace(uid,std::move(layer));
    }
    auto& layer=d.draft.layers.at(id.value_or(d.draft.root_layer_ids.back()));
    auto& params=layer.adjustment.parameters;
    if(id&&key=="curves"&&params.find("lut")&&!params.find("shadow")){
        statusBar()->showMessage("Custom lookup table preserved. Add a new tone curve above it to adjust the result.",6000);
        return;
    }
    auto* strength=d.field({"strength","Strength (%)",0,100,100,1},double(layer.common.opacity)*100);
    std::vector<QDoubleSpinBox*> fields;
    for(const auto& param:spec->parameters){
        const auto* stored=params.find(param.key);
        double value=stored?stored->as_number(param.initial):param.initial;
        if(id&&!stored&&key!="curves"&&key!="develop"){
            const std::string name=param.key;
            value=name=="gamma"||name=="in_white"||name=="out_white"?1.:0.;
        }
        fields.push_back(d.field(param,value));
    }
    if(key=="levels"){
        connect(fields[0],&QDoubleSpinBox::valueChanged,&d,[white=fields[1]](double v){white->setMinimum(v+.01);});
        fields[1]->setMinimum(fields[0]->value()+.01);
    }
    QLabel* graph=nullptr;
    if(key=="curves"){
        graph=new QLabel;
        d.form->addRow(graph);
    }
    d.note->setText(layer.common.visible?"Move the divider to compare the original page with the effect.":"This layer is hidden. Enable visibility in Layers to see its effect.");
    d.prepare=[&]{
        layer.common.opacity=float(strength->value()/100);
        for(size_t i=0;i<fields.size();++i)params[spec->parameters[i].key]=fields[i]->value();
        if(key=="curves"){
            double points[]={0,fields[0]->value(),fields[1]->value(),fields[2]->value(),1};
            QPixmap plot(280,134);plot.fill(QColor("#151721"));
            QPainter p(&plot);p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor("#444958"));
            for(int i=1;i<4;++i){p.drawLine(70*i,0,70*i,134);p.drawLine(0,33*i,280,33*i);}
            p.drawLine(0,133,279,0);
            p.setPen(QPen(QColor("#baabff"),2));
            JsonValue::Array lut;
            for(int i=0;i<256;++i){
                double x=i*4./255;
                int j=std::min(int(x),3);
                lut.emplace_back(std::lerp(points[j],points[j+1],x-j));
            }
            for(int i=0;i<4;++i)p.drawLine(QPointF(i*69.5,133-132*points[i]),QPointF((i+1)*69.5,133-132*points[i+1]));
            p.end();graph->setPixmap(plot);
            params["lut"]=std::move(lut);
        }
    };
    d.render();
    if(d.exec()!=QDialog::Accepted)return;
    d.prepare();
    if(id)edit_layer(*id,[&](auto& next){next.adjustment=layer.adjustment;next.common.opacity=layer.common.opacity;},"Edit effect");
    else insert_layer(std::move(layer));
}

void MainWindow::layout_dialog(){
    std::optional<Uuid> id;
    const doc::Layer* source=nullptr;
    for(auto uid:canvas_->objects()){
        const auto& l=doc_.layers.at(uid);
        if(l.common.kind==doc::LayerKind::Text&&!id)id=uid;
        else if(!source&&l.vector.paths.size()==1)source=&l;
        else {id.reset();break;}
    }
    if(!id){
        statusBar()->showMessage("Select one text layer, optionally with one single-path vector",6000);return;
    }
    StudioPreview d(this,doc_,"Text layout");
    auto& layer=d.draft.layers.at(*id);
    const auto& saved=doc_.layers.at(*id).text;
    using Mode=doc::TextLayoutMode;
    auto* mode=new QComboBox;
    mode->setObjectName("layoutMode");
    mode->addItems({"Point text","Text frame","Arch","Wave"});
    if(saved.guide_path)mode->addItem("Saved path",1);
    if(source&&layer.common.transform.invert())mode->addItem("Selected vector",2);
    double bend=std::min(100.,saved.font_size_px);
    int preset=mode->findData(1);
    if(saved.guide_path&&saved.guide_path->segments.size()==2){
        const auto& first=saved.guide_path->segments.front();
        const auto& arc=saved.guide_path->segments.back();
        if(first.cmd==doc::PathCmd::MoveTo&&first.x1==0&&first.y1==0&&arc.cmd==doc::PathCmd::CubicTo&&
           arc.y3==0&&arc.x3==saved.frame_width&&std::abs(arc.x1*3-arc.x3)<.001&&
           std::abs(arc.x2*3-2*arc.x3)<.001&&std::abs(arc.y1)==std::abs(arc.y2)){
            preset=arc.y1==arc.y2?2:3;
            bend=-arc.y1/(preset==2?4./3.:3.46);
        }
    }
    int initial=mode->findData(2);
    if(initial<0)initial=saved.layout_mode==Mode::OnPath?std::max(0,preset):int(saved.layout_mode);
    mode->setCurrentIndex(initial);d.form->addRow("Layout",mode);
    auto* align=new QComboBox;
    align->addItems({"Left","Centre","Right","Justify"});
    align->setCurrentIndex(int(saved.align));
    d.form->addRow("Alignment",align);
    auto* size=d.field({"size","Type size",1,4096,32,1},saved.font_size_px);
    auto* tracking=d.field({"tracking","Tracking (em)",-.5,2,0},saved.tracking_em);
    auto* leading=d.field({"leading","Leading",.1,10,1.25},saved.leading_multiplier);
    double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height);
    auto* width=d.field({"width","Width (px)",1,100000,1,1},saved.frame_width>0?saved.frame_width:std::max(1.,w*.95-saved.origin_x));
    auto* height=d.field({"height","Height (px)",1,100000,1,1},saved.frame_height>0?saved.frame_height:std::max(1.,h*.95-saved.origin_y));
    auto* columns=d.field({"columns","Columns",1,12,1,1},saved.column_count);
    auto* gap=d.field({"gap","Gap (px)",0,2000,16,1},saved.column_gap_px);
    auto* rise=d.field({"rise","Bend (px)",-10000,10000,0,1},bend);
    auto* offset=d.field({"offset","Start (px)",0,100000,0,1},saved.path_start_offset);
    connect(mode,&QComboBox::currentIndexChanged,&d,[&]{d.schedule();});
    connect(align,&QComboBox::currentIndexChanged,&d,[&]{d.schedule();});
    connect(d.buttons->button(QDialogButtonBox::Reset),&QPushButton::clicked,&d,[&]{
        mode->setCurrentIndex(initial);align->setCurrentIndex(int(saved.align));
    });
    typo::TextShaper shaper;
    auto fonts=typo::FontFallbackChain::system_default();
    auto& t=layer.text;
    auto* apply=d.buttons->button(QDialogButtonBox::Ok);
    d.prepare=[&]{
        int index=mode->currentIndex();
        bool frame=index==1,curve=index==2||index==3;
        auto row=[&](QWidget* widget,bool visible){
            auto* field=widget==align?widget:widget->parentWidget();
            field->setVisible(visible);
            if(auto* label=d.form->labelForField(field))label->setVisible(visible);
        };
        row(align,index<2);row(leading,index<2);
        row(width,frame||curve);row(height,frame);row(columns,frame);row(gap,frame);
        row(rise,curve);row(offset,index>=2);
        t=saved;
        t.font_size_px=size->value();t.tracking_em=tracking->value();t.leading_multiplier=leading->value();
        t.align=doc::TextAlign(align->currentIndex());
        t.layout_mode=frame?Mode::Frame:index==0?Mode::Point:Mode::OnPath;
        if(frame||curve)t.frame_width=width->value();
        if(frame){
            t.frame_height=height->value();t.column_count=int(columns->value());t.column_gap_px=gap->value();
        }
        if(index>=2)t.path_start_offset=offset->value();
        if(curve){
            double span=width->value(),a=rise->value()*(index==2?4./3.:3.46);
            doc::VectorPath path;
            path.move_to(0,0);path.cubic_to(span/3,-a,2*span/3,index==2?-a:a,span,0);
            t.guide_path=std::move(path);
        }else if(mode->currentData().toInt()==2&&source){
            auto tr=source->common.transform.compose(*layer.common.transform.invert())
                .compose(Transform2d::translate(-t.origin_x,-t.origin_y));
            auto path=source->vector.paths.front();
            auto map=[&](double& x,double& y){auto pt=tr.map_point(x,y);x=pt.x;y=pt.y;};
            for(auto& s:path.segments){
                map(s.x1,s.y1);map(s.x2,s.y2);map(s.x3,s.y3);
            }
            path.fill.reset();path.stroke.reset();t.guide_path=std::move(path);
        }
        auto result=typo::TextLayoutEngine::layout_payload(t,shaper,fonts);
        bool valid=result&&(!frame||t.frame_width>(t.column_count-1)*t.column_gap_px);
        if(!valid)d.note->setText("Check the font, frame width and column spacing.");
        else if(result.value().has_overflow)d.note->setText("Text exceeds the layout. Increase the available space or reduce the type size.");
        else d.note->setText(QString("Glyphs  %1   ·   Lines  %2   ·   %3").arg(result.value().glyphs.size())
            .arg(result.value().lines.size()).arg(index>=2?"The guide is stored with the text.":"Drag the divider to compare layouts."));
        apply->setEnabled(valid&&!result.value().has_overflow);
    };
    d.render();
    if(d.exec()!=QDialog::Accepted)return;
    d.prepare();
    if(apply->isEnabled())edit_layer(*id,[&](doc::Layer& next){next.text=t;},"Text layout");
}
} // namespace omega::ui
