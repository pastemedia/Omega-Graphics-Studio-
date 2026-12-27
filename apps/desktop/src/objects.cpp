// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include <QApplication>
#include <QKeyEvent>
#include "script_input.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/font_fallback.hpp"
#include <QComboBox>
#include <QPainter>
#include <QActionGroup>
#include <QMenu>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QStatusBar>
#include <QDoubleSpinBox>
#include <QShortcut>
#include <QToolBar>
#include <cmath>

namespace omega::ui {
Rect2d object_box(const doc::Document& d,const doc::Layer& l) {
    Rect2d box{};
    using Kind=doc::LayerKind;
    switch(l.common.kind) {
    case Kind::Raster:{
        box=l.raster.tiles.compute_bounds();
        auto* w=l.common.extra_metadata.find("placed_width");
        auto* h=l.common.extra_metadata.find("placed_height");
        if(w&&h&&w->as_number()>0&&h->as_number()>0&&box.x==0&&box.y==0&&
           box.w==std::ceil(w->as_number()/doc::TileData::kSize)*doc::TileData::kSize&&
           box.h==std::ceil(h->as_number()/doc::TileData::kSize)*doc::TileData::kSize)
            box={0,0,w->as_number(),h->as_number()};
        break;
    }
    case Kind::SmartObject: box=l.smart_object.cached_proxy_tiles.compute_bounds();break;
    case Kind::Group:
        for(auto id:l.group.child_ids) if(auto* child=d.find_layer(id))box=box.united(object_box(d,*child));
        break;
    case Kind::Text:{
        const auto& t=l.text;
        typo::TextShaper shaper;
        typo::CharacterStyle style;
        style.font_path=t.font_path;style.font_size_px=t.font_size_px;
        style.tracking_em=t.tracking_em;style.leading_multiplier=t.leading_multiplier;
        typo::ParagraphStyle para;
        para.align=t.align;para.column_count=t.column_count;para.column_gap_px=t.column_gap_px;
        auto fonts=typo::FontFallbackChain::system_default();
        for(const auto& f:t.fallback_fonts)fonts.add_font(f);
        auto layout=typo::TextLayoutEngine::layout(t.text_utf8,style,para,t.layout_mode,t.frame_width,
            t.frame_height,t.guide_path ? &*t.guide_path : nullptr,t.path_start_offset,shaper,fonts);
        if(layout)box=layout.value().bounds;
        box.x+=t.origin_x;box.y+=t.origin_y;
        break;
    }
    default:
        for(const auto& path:l.vector.paths)box=box.united(tools::compute_path_bounds(path));
    }
    return l.common.transform.map_rect(box);
}

namespace {
class Regroup final:public cmd::ICommand {
    doc::Layer group_;
    std::vector<Uuid> roots_;
    std::vector<Transform2d> alternate_;
public:
    Regroup(doc::Layer group,std::vector<Uuid> roots,std::vector<Transform2d> alternate)
        :group_(std::move(group)),roots_(std::move(roots)),alternate_(std::move(alternate)){}
    std::string name() const override {return "Change grouping";}
    Result<void> validate(const doc::Document& d)const override {
        for(auto id:group_.group.child_ids)if(!d.find_layer(id))return Error{ErrorCode::NotFound,"Missing child"};
        return {};
    }
    void execute(doc::Document& d)override {
        std::swap(d.root_layer_ids,roots_);
        for(size_t i=0;i<alternate_.size();++i)
            std::swap(d.layers.at(group_.group.child_ids[i]).common.transform,alternate_[i]);
        if(!d.layers.erase(group_.common.id))d.layers.emplace(group_.common.id,group_);
    }
    void undo(doc::Document& d)override {execute(d);}
};
}

void MainWindow::group_selection(bool ungroup){
    auto ids=canvas_->objects();
    auto roots=doc_.root_layer_ids;
    doc::Layer group;
    std::vector<Transform2d> alternate;
    if(ungroup) {
        if(ids.size()!=1)return;
        group=doc_.layers.at(ids.front());
        if(group.common.kind!=doc::LayerKind::Group || group.common.opacity!=1 ||
           !group.common.visible || group.raster_mask || group.vector_mask || group.common.clipping_base_id){
            statusBar()->showMessage("Choose a visible, opaque group without a mask",4000);return;
        }
        auto pos=roots.erase(std::find(roots.begin(),roots.end(),ids.front()));
        ids=group.group.child_ids;
        roots.insert(pos,ids.begin(),ids.end());
        for(auto id:ids)alternate.push_back(doc_.layers.at(id).common.transform.compose(group.common.transform));
    }else{
        if(ids.size()<2){statusBar()->showMessage("Shift-click at least two objects to group",4000);return;}
        group.common.kind=doc::LayerKind::Group;
        group.common.name="Group";
        size_t pos=0;
        std::vector<Uuid> rest;
        for(auto id:roots) {
            if(std::find(ids.begin(),ids.end(),id)==ids.end())rest.push_back(id);
            else {group.group.child_ids.push_back(id);pos=rest.size();}
        }
        rest.insert(rest.begin()+std::ptrdiff_t(pos),group.common.id);
        roots=std::move(rest);
        ids={group.common.id};
    }
    if(dispatcher_.dispatch(doc_,std::make_unique<Regroup>(group,roots,alternate)))
        canvas_->select_objects(ids);
    refresh_panels();
}

std::vector<Uuid> CanvasViewportWidget::objects()const{
    std::vector<Uuid> result;
    for(const auto& id:doc_.root_layer_ids)
        if(id==selected_layer_id_ || std::find(extra_.begin(),extra_.end(),id)!=extra_.end())result.push_back(id);
    return result;
}
void CanvasViewportWidget::select_objects(std::vector<Uuid> ids){
    cancel_gradient();
    if (ids.empty() || selected_layer_id_!=ids.back()) reset_nodes();
    selected_layer_id_.reset();
    if(!ids.empty()){selected_layer_id_=ids.back();ids.pop_back();}
    extra_=std::move(ids);
    if (key_object_id_.has_value()) {
        const auto cur = objects();
        if (std::find(cur.begin(), cur.end(), *key_object_id_) == cur.end()) {
            key_object_id_.reset();
        }
    }
    update();
}
Rect2d CanvasViewportWidget::bounds()const{
    Rect2d b;
    for(auto id:objects())if(auto* l=doc_.find_layer(id))b=b.united(object_box(doc_,*l));
    return b;
}
void CanvasViewportWidget::transform_objects(Transform2d delta){
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    for(auto id:objects()){
        auto& l=doc_.layers.at(id);
        if(l.common.lock_flags & doc::LockPosition)return;
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(id,l.common.transform.compose(delta)));
    }
    if(steps.empty())return;
    (void)dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Transform selection",std::move(steps)),false);
    if(on_state_changed)on_state_changed();
    update();
}
std::array<DocumentCoord,9> CanvasViewportWidget::handles()const{
    auto b=start_box_;
    double x=b.x,y=b.y,r=b.right(),z=b.bottom(),cx=x+b.w/2,cy=y+b.h/2;
    return {{{x,y},{cx,y},{r,y},{r,cy},{r,z},{cx,z},{x,z},{x,cy},{cx,y-23/viewport_.zoom}}};
}
void CanvasViewportWidget::overlay(QPainter& p){
    if(handle_<0)start_box_=bounds();
    if(start_box_.empty())return;
    auto points=handles();
    p.save();
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#8663ff"),1.5));
    QPolygonF poly;
    for(auto h:points){
        auto q=viewport_.doc_to_viewport(preview_.map_point(h.x,h.y));
        poly<<QPointF(q.x,q.y);
    }
    for(int i=0;i<8;++i)p.drawLine(poly[i],poly[(i+1)%8]);
    p.drawLine(poly[1],poly[8]);
    p.setBrush(Qt::white);
    for(int i=0;i<8;++i)p.drawRect(QRectF(poly[i]-QPointF(3.5,3.5),QSizeF(7,7)));
    p.drawEllipse(poly[8],4,4);

    // Highlight Key Object with a gold outline & KEY badge
    if (key_object_id_.has_value()) {
        if (const doc::Layer* kl = doc_.find_layer(*key_object_id_); kl && kl->common.visible) {
            const Rect2d kb = object_box(doc_, *kl);
            if (!kb.empty()) {
                const auto tl = viewport_.doc_to_viewport(preview_.map_point(kb.x, kb.y));
                const auto br = viewport_.doc_to_viewport(preview_.map_point(kb.right(), kb.bottom()));
                const QRectF kr(QPointF(tl.x, tl.y), QPointF(br.x, br.y));
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor(245, 158, 11), 2.5));
                p.drawRect(kr);
                const QRectF kbadge(kr.left(), kr.top() - 16.0, 32.0, 14.0);
                p.fillRect(kbadge, QColor(245, 158, 11));
                p.setPen(QColor(20, 22, 26));
                p.drawText(kbadge, Qt::AlignCenter, QStringLiteral("KEY"));
            }
        }
    }

    // Live Smart Guides & equal-spacing indicators while moving
    if (handle_ == 9 && !last_snap_.smart_guides.empty()) {
        const QColor magenta(236, 72, 153);
        for (const auto& gl : last_snap_.smart_guides) {
            if (gl.is_spacing) {
                p.setPen(QPen(magenta, 1.4));
                if (!gl.vertical) {
                    const auto a = viewport_.doc_to_viewport({gl.span_start, gl.position});
                    const auto b = viewport_.doc_to_viewport({gl.span_end, gl.position});
                    p.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
                    p.drawLine(QPointF(a.x, a.y - 4.0), QPointF(a.x, a.y + 4.0));
                    p.drawLine(QPointF(b.x, b.y - 4.0), QPointF(b.x, b.y + 4.0));
                    if (!gl.label.empty()) {
                        const QRectF pill((a.x + b.x) * 0.5 - 22.0, a.y - 18.0, 44.0, 14.0);
                        p.fillRect(pill, magenta);
                        p.setPen(Qt::white);
                        p.drawText(pill, Qt::AlignCenter, QString::fromStdString(gl.label));
                    }
                } else {
                    const auto a = viewport_.doc_to_viewport({gl.position, gl.span_start});
                    const auto b = viewport_.doc_to_viewport({gl.position, gl.span_end});
                    p.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
                    p.drawLine(QPointF(a.x - 4.0, a.y), QPointF(a.x + 4.0, a.y));
                    p.drawLine(QPointF(b.x - 4.0, b.y), QPointF(b.x + 4.0, b.y));
                    if (!gl.label.empty()) {
                        const QRectF pill(a.x + 6.0, (a.y + b.y) * 0.5 - 7.0, 44.0, 14.0);
                        p.fillRect(pill, magenta);
                        p.setPen(Qt::white);
                        p.drawText(pill, Qt::AlignCenter, QString::fromStdString(gl.label));
                    }
                }
            } else {
                p.setPen(QPen(magenta, 1.2, Qt::DashLine));
                if (gl.vertical) {
                    const auto a = viewport_.doc_to_viewport({gl.position, gl.span_start});
                    const auto b = viewport_.doc_to_viewport({gl.position, gl.span_end});
                    p.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
                } else {
                    const auto a = viewport_.doc_to_viewport({gl.span_start, gl.position});
                    const auto b = viewport_.doc_to_viewport({gl.span_end, gl.position});
                    p.drawLine(QPointF(a.x, a.y), QPointF(b.x, b.y));
                }
            }
        }
    }

    if(handle_>=0){
        const auto box=preview_.map_rect(start_box_);
        QString label=handle_==8?QString::number(std::atan2(preview_.b,preview_.a)*180./3.141592653589793,'f',1)+"°":
            handle_==9?QString("X %1    Y %2").arg(box.x,0,'f',1).arg(box.y,0,'f',1):
            QString("%1 × %2 px").arg(box.w,0,'f',1).arg(box.h,0,'f',1);
        const int w=p.fontMetrics().horizontalAdvance(label)+22,h=p.fontMetrics().height()+10;
        auto point=poly[handle_==9?4:handle_];
        int x=std::clamp(int(point.x())+15,4,std::max(4,width()-w-5));
        int y=std::clamp(int(point.y())-h-12,4,std::max(4,height()-h-5));
        QRect badge(x,y,w,h);
        p.setBrush(QColor("#282142"));p.setPen(QColor("#a89aff"));
        p.drawRoundedRect(badge,6,6);
        p.setPen(Qt::white);p.drawText(badge,Qt::AlignCenter,label);
    }
    p.restore();
}
void CanvasViewportWidget::drag_objects(DocumentCoord pt,bool constrain){
    const auto& b=start_box_;
    if(handle_==9) {
        double dx=pt.x-drag_start_doc_.x,dy=pt.y-drag_start_doc_.y;
        const Rect2d cand{b.x+dx,b.y+dy,b.w,b.h};
        if (snap_cfg_.snap_to_objects) {
            last_snap_=canvas::snap_layers_rect(doc_,objects(),cand,viewport_.zoom,snap_cfg_);
        } else {
            last_snap_=canvas::snap_rect_origin(doc_,cand,viewport_.zoom,snap_cfg_);
        }
        dx=last_snap_.point.x-b.x;dy=last_snap_.point.y-b.y;
        if(constrain){if(std::abs(dx)>std::abs(dy))dy=0;else dx=0;}
        preview_=Transform2d::translate(dx,dy);
    }else if(handle_==8){
        double x=b.x+b.w/2,y=b.y+b.h/2;
        double angle=std::atan2(pt.y-y,pt.x-x)-std::atan2(drag_start_doc_.y-y,drag_start_doc_.x-x);
        if(constrain)angle=std::round(angle/0.261799388)*0.261799388;
        preview_=Transform2d::translate(-x,-y).compose(Transform2d::rotate(angle)).compose(Transform2d::translate(x,y));
    }else{
        auto h=handles();
        auto a=h[size_t(handle_)],o=h[size_t((handle_+4)%8)];
        auto ratio=[](double p,double anchor,double fixed){return anchor==fixed?1.:std::clamp((p-fixed)/(anchor-fixed),0.01,100.);};
        double sx=ratio(pt.x,a.x,o.x),sy=ratio(pt.y,a.y,o.y);
        if(constrain)sx=sy=(std::abs(sx-1)>std::abs(sy-1)?sx:sy);
        preview_=Transform2d::translate(-o.x,-o.y).compose(Transform2d::scale(sx,sy)).compose(Transform2d::translate(o.x,o.y));
    }
    update();
}

void MainWindow::build_context(){
    addToolBarBreak();
    context_=addToolBar("Selection");
    context_->setObjectName("Selection");
    using T=ActiveTool;
    tool_picker_=new QToolButton;
    tool_picker_->setObjectName("activeTool");
    tool_picker_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    tool_picker_->setPopupMode(QToolButton::InstantPopup);
    tool_picker_->setMinimumWidth(120);
    tool_picker_->setToolTip("Choose a tool");
    auto* chooser=new QMenu(tool_picker_);
    auto* paint=chooser->addMenu("Paint and retouch");
    auto* select=chooser->addMenu("Select");
    auto* draw=chooser->addMenu("Draw and type");
    auto* view=chooser->addMenu("Arrange and navigate");
    auto* group=findChild<QToolBar*>("Tools")->actions().front()->actionGroup();
    for(auto* a:group->actions()){
        auto t=T(a->data().toInt());
        QMenu* menu=paint;
        if((t>=T::SelectRect&&t<=T::MagicWand)||(t>=T::Lasso&&t<=T::SelectBrush))menu=select;
        if((t>=T::Pen&&t<=T::Text)||t==T::Pencil||t==T::Line)menu=draw;
        if(t==T::Move||t==T::Dimension||(t>=T::Crop&&t<=T::Zoom))menu=view;
        menu->addAction(a);
    }
    tool_picker_->setMenu(chooser);
    context_->addWidget(tool_picker_);
    context_->addSeparator();
    int start=int(context_->actions().size());
    auto section=[&](const char* name){
        auto actions=context_->actions();
        for(;start<actions.size();++start)actions[start]->setProperty("section",QString(name));
    };
    context_text_=new QLabel;
    context_text_->setMinimumWidth(106);
    context_->addWidget(context_text_);
    for(int i=0;i<5;++i){
        auto* spin=new QDoubleSpinBox;
        spin->setObjectName("axis"+QString::number(i));
        spin->setRange(i==2||i==3 ? 0.1:-100000,100000);
        spin->setDecimals(1);
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setPrefix(QStringList{"X  ","Y  ","W  ","H  ","Δ°  "}[i]);
        spin->setFixedWidth(88);
        spin->setKeyboardTracking(false);
        connect(spin,&QDoubleSpinBox::editingFinished,this,[this,i,spin]{
            auto b=canvas_->bounds();if(b.empty())return;
            const double old[]={b.x,b.y,b.w,b.h,0};
            double value=spin->value();
            if(std::abs(value-old[i])<0.051)return;
            Transform2d t;
            if(i<2)t=Transform2d::translate(i==0?value-b.x:0,i==1?value-b.y:0);
            else if(i<4)t=Transform2d::translate(-b.x,-b.y).compose(Transform2d::scale(i==2?value/b.w:1,i==3?value/b.h:1)).compose(Transform2d::translate(b.x,b.y));
            else{
                const double x=b.x+b.w/2,y=b.y+b.h/2;
                t=Transform2d::translate(-x,-y).compose(Transform2d::rotate(value*0.01745329252)).compose(Transform2d::translate(x,y));
            }
            canvas_->transform_objects(t);
        });
        context_->addWidget(spin);
    }
    context_->addSeparator();
    context_->addAction("Group",QKeySequence("Ctrl+G"),this,[this]{group_selection(false);});
    context_->addAction("Ungroup",QKeySequence("Ctrl+Shift+G"),this,[this]{group_selection(true);});
    context_->addAction("Gradient",this,&MainWindow::gradient_dialog);
    auto* arrange=new QToolButton;
    arrange->setText("Arrange");
    arrange->setPopupMode(QToolButton::InstantPopup);
    auto* options=new QMenu(arrange);
    const QStringList operations={"Centre on page","Centre horizontally","Centre vertically",
        "Align to left edge","Align to right edge","Align to top edge","Align to bottom edge",
        "Flip horizontally","Flip vertically","Rotate 90° clockwise","Rotate 90° counterclockwise"};
    for(int i=0;i<operations.size();++i){
        if(i==3||i==7)options->addSeparator();
        auto run=[this,i]{arrange_selection(i);};
        options->addAction(operations[i],run);
        commands_.push_back({operations[i],"Arrange",run});
    }
    options->addSeparator();
    for(int i=0;i<4;++i){
        auto title=QStringList{"Equal horizontal gaps","Equal vertical gaps","Space centres horizontally","Space centres vertically"}[i];
        auto run=[this,i]{space_selection(i%2!=0,i>=2);};
        options->addAction(title,run);
        commands_.push_back({title,"Arrange",run});
    }
    arrange->setMenu(options);
    context_->addWidget(arrange);
    context_->addAction("Repeat grid…",this,&MainWindow::repeat_dialog);
    commands_.push_back({"Repeat grid","Arrange",[this]{repeat_dialog();}});
    section("object");

    auto percent=[&](QString label,int value,auto apply){
        auto* field=new QSpinBox;
        field->setRange(label=="Opacity"?1:0,100);
        field->setValue(value);
        field->setPrefix(label+"  ");field->setSuffix("%");
        field->setAccessibleName(label);
        connect(field,&QSpinBox::valueChanged,this,apply);
        context_->addWidget(field);
    };
    percent("Hardness",int(std::lround(canvas_->brush_hardness()*100)),[this](int v){canvas_->set_brush_hardness(v/100.);});
    percent("Opacity",int(std::lround(canvas_->brush_opacity()*100)),[this](int v){canvas_->set_brush_opacity(float(v)/100.f);});
    section("paint");

    auto* source=findChild<QComboBox*>("shapePreset");
    auto* shapes=new QComboBox;
    for(int i=0;i<source->count();++i)shapes->addItem(source->itemText(i));
    connect(source,&QComboBox::currentIndexChanged,shapes,&QComboBox::setCurrentIndex);
    connect(shapes,&QComboBox::currentIndexChanged,source,&QComboBox::setCurrentIndex);
    context_->addWidget(shapes);
    auto* points=new QSpinBox;
    auto* original=findChild<QSpinBox*>("shapeVertices");
    points->setRange(3,100);points->setValue(original->value());points->setPrefix("Points  ");
    points->setEnabled(false);
    connect(shapes,&QComboBox::currentIndexChanged,points,[points](int i){points->setEnabled(i>=3);});
    connect(original,&QSpinBox::valueChanged,points,&QSpinBox::setValue);
    connect(points,&QSpinBox::valueChanged,original,&QSpinBox::setValue);
    context_->addWidget(points);
    context_->addAction("Fill…",ink_button_,&QPushButton::click);
    context_->addAction("Stroke…",findChild<QPushButton*>("strokeColour"),&QPushButton::click);
    auto* outline=findChild<QDoubleSpinBox*>("outlineWidth");
    auto* width=new QDoubleSpinBox;
    width->setRange(0,64);width->setValue(outline->value());width->setSuffix(" px");
    width->setPrefix("Stroke  ");
    connect(outline,&QDoubleSpinBox::valueChanged,width,&QDoubleSpinBox::setValue);
    connect(width,&QDoubleSpinBox::valueChanged,outline,&QDoubleSpinBox::setValue);
    context_->addWidget(width);
    section("shape");

    for(auto* a:findChild<QMenu*>("pixelMenu")->actions()){
        if(a->isSeparator()||a->isCheckable())continue;
        context_->addAction(a->text(),a,&QAction::trigger);
    }
    context_->addAction("Clear",canvas_,&CanvasViewportWidget::clear_selection);
    section("selection");
    typing_language_=new QComboBox;
    typing_language_->setAccessibleName("Canvas typing language");
    typing_language_->addItems({"System keyboard","Meitei Mayek","Bengali","Hindi"});
    typing_language_->setToolTip("Choose a typing language, then click the page. F6 cycles languages while typing.");
    context_->addWidget(typing_language_);
    context_->addAction("Done",this,&MainWindow::finish_typing)->setObjectName("finishTyping");
    auto* writing=new QPushButton("Writing…");
    writing->setToolTip("Ctrl+E · Colour, fit, convert selection and spelling");
    writing->setFocusPolicy(Qt::NoFocus);
    writing->setObjectName("writingTools");
    context_->addWidget(writing);
    connect(writing,&QPushButton::clicked,this,&MainWindow::writing_tools);
    context_->addAction("My spellings…",this,[this]{
        finish_typing();
        edit_typing_words(this,typing_language_->currentIndex());
    });
    const QStringList labels={"Size","Tracking","Leading"};
    for(int i=0;i<3;++i){
        auto* field=new QDoubleSpinBox;
        field->setObjectName("typeField"+QString::number(i));
        field->setAccessibleName(labels[i]);
        field->setPrefix(labels[i]+"  ");
        field->setSuffix(i==0?" px":i==1?" em":" ×");
        field->setRange(i==0?1.:i==1?-.5:.1,i==0?4096.:i==1?2.:10.);
        field->setSingleStep(i==0?1.:i==1?.01:.05);
        field->setKeyboardTracking(false);
        connect(field,&QDoubleSpinBox::valueChanged,this,[this,i](double value){
            auto id=canvas_->selected_layer();
            auto* l=id?doc_.find_layer(*id):nullptr;
            if(i==0)new_type_size_=value;
            if(!l||l->common.kind!=doc::LayerKind::Text||canvas_->objects().size()!=1)return;
            edit_layer(*id,[&](doc::Layer& next){
                if(i==0)next.text.font_size_px=value;
                if(i==1)next.text.tracking_em=value;
                if(i==2)next.text.leading_multiplier=value;
            },"Adjust typography");
        });
        context_->addWidget(field);
    }
    context_->addAction("Edit text…",this,[this]{
        if(auto id=canvas_->selected_layer();id&&doc_.find_layer(*id)&&doc_.layers.at(*id).common.kind==doc::LayerKind::Text)
            edit_type({},id);
        else statusBar()->showMessage("Select a text layer first",4000);
    });
    context_->addAction("Layout…",this,&MainWindow::layout_dialog);
    section("type");
    auto* ratios=new QComboBox;
    ratios->setAccessibleName("Crop aspect ratio");
    ratios->addItems({"Free crop","1∶1","4∶5","3∶2","16∶9","9∶16"});
    context_->addWidget(ratios);
    connect(ratios,&QComboBox::currentIndexChanged,this,[this](int index){
        constexpr double ratiosList[]={0.,1.,.8,1.5,16./9,9./16};
        if(index<0)return;
        canvas_->crop_ratio=ratiosList[index];
        canvas_->crop_tool().clear();
        canvas_->update();
        canvas_->setFocus();
    });
    for(int key:{Qt::Key_Return,Qt::Key_Escape}){
        context_->addAction(key==Qt::Key_Return?"Apply crop  ↵":"Cancel  Esc",this,[this,key]{
            canvas_->setFocus();
            QKeyEvent event(QEvent::KeyPress,key,Qt::NoModifier);
            QApplication::sendEvent(canvas_,&event);
        });
    }
    section("crop");
    context_->addAction("Finish open",this,[this]{canvas_->finish_pen_path();});
    context_->addAction("Close path",this,[this]{canvas_->finish_pen_path(true);});
    context_->addAction("Cancel",this,[this]{canvas_->cancel_pen_path();});
    section("pen");
    using N=CanvasViewportWidget::NodeAction;
    auto control=[this](const char* name,N action,const char* tip){
        context_->addAction(name,this,[this,action]{canvas_->edit_nodes(action);})->setToolTip(tip);
    };
    control("Position…",N::Position,"Enter exact coordinates for one anchor (Enter)");
    control("Smooth",N::Smooth,"Create tangent handles at selected anchors");
    control("Corner",N::Corner,"Remove the selected anchors’ handles");
    control("Split",N::Split,"Insert a node halfway along the next segment (Insert)");
    control("Remove",N::Remove,"Delete selected anchors (Delete)");
    auto* more=new QToolButton;
    more->setText("Path");
    more->setPopupMode(QToolButton::InstantPopup);
    auto* menu=new QMenu(more);
    more->setMenu(menu);
    context_->addWidget(more);
    auto item=[this,menu](const char* name,N action){
        menu->addAction(name,this,[this,action]{canvas_->edit_nodes(action);});
    };
    item("Select all anchors",N::All);
    item("Align on vertical axis",N::AlignX);
    item("Align on horizontal axis",N::AlignY);
    menu->addSeparator();
    item("Reverse direction",N::Reverse);
    item("Open or close contour",N::Toggle);
    menu->addAction("Bézier inspector…",this,&MainWindow::bezier_lab);
    control("Next contour",N::Next,"Cycle through all contours and paths on this layer");
    section("nodes");
    auto* guide=new QLabel;
    guide->setStyleSheet("padding:0 10px; color:#9994d9;");
    tool_hint_=guide;context_->addWidget(guide);
    auto* focus=new QShortcut(QKeySequence("F10"),this);
    connect(focus,&QShortcut::activated,this,[this,layout=QByteArray()]()mutable{
        if(layout.isEmpty()){
            layout=saveState();
            for(auto* dock:findChildren<QDockWidget*>())dock->hide();
            for(auto* bar:findChildren<QToolBar*>())bar->hide();
        }else{restoreState(layout);layout.clear();}
    });
}
void MainWindow::update_context(){
    if(refresh_inspector_)refresh_inspector_();
    if(refresh_type_)refresh_type_();
    if(!context_)return;
    using T=ActiveTool;
    auto tool=canvas_->active_tool();
    const auto selected=canvas_->selected_layer();
    auto* active=selected?doc_.find_layer(*selected):nullptr;
    if(auto* action=context_->findChild<QAction*>("pathWorkshop"))
        action->setVisible(active&&!active->vector.paths.empty()&&canvas_->objects().size()==1);
    for(const auto* name:{"liveColour","maskStudio","imageAssistant"})
    if(auto* action=context_->findChild<QAction*>(name))
        action->setVisible(active&&active->common.kind==doc::LayerKind::Raster);
    auto* group=findChild<QToolBar*>("Tools")->actions().front()->actionGroup();
    if(auto* a=group->checkedAction()){
        tool_picker_->setText(a->text());
        tool_picker_->setIcon(a->icon());
    }
    QString section,hint;
    if(tool==T::Move)section="object";
    else if(tool==T::NodeEdit){
        section="nodes";
        hint=active&&!active->vector.paths.empty()?"Shift-click to select more":"Select a vector layer";
    }
    else if(tool==T::Text){section="type";hint="Click to type · Ctrl+Enter to finish";}
    else if(tool==T::Shape){section="shape";hint="Shift-drag for equal sides";}
    else if((tool>=T::SelectRect&&tool<=T::MagicWand)||(tool>=T::Lasso&&tool<=T::SelectBrush))section="selection";
    else if((tool>=T::Brush&&tool<=T::Heal)||canvas_->local_brush()){
        section="paint";
        hint=tool==T::CloneStamp||tool==T::Heal?"Alt-click to sample   ·   Click to apply":
             tool==T::Patch?"Drag from source to destination":"[  ]   Adjust brush size";
    }else if(tool==T::Crop){section="crop";hint="Drag to frame · Enter applies";}
    else if(tool==T::Pen){section="pen";hint="Drag for curves   ·   Shift locks angles   ·   Click first point to close";}
    else if(tool==T::Eyedropper)hint="Click the artwork to sample a colour";
    else if(tool==T::Dimension)hint="Drag to measure in pixels and millimetres";
    else if(tool==T::Zoom||tool==T::Hand)hint="Ctrl+0   Fit page";
    else if(tool==T::Line||tool==T::Pencil)hint="Drag to draw a vector path";
    else hint="Click a region on a canvas-aligned raster layer";
    auto* sizeControl=findChild<QAction*>("brushControl");
    sizeControl->setVisible(section=="paint"||tool==T::SelectBrush||tool==T::Line||tool==T::Pencil);
    if(section=="type"){
        auto id=canvas_->selected_layer();
        auto* l=id?doc_.find_layer(*id):nullptr;
        bool enabled=l&&l->common.kind==doc::LayerKind::Text&&canvas_->objects().size()==1;
        for(int i=0;i<3;++i){
            auto* field=context_->findChild<QDoubleSpinBox*>("typeField"+QString::number(i));
            QSignalBlocker block(field);
            field->setEnabled(enabled||i==0);
            if(!enabled)field->setValue(i==0?new_type_size_:i==1?0.:1.25);
            if(enabled)field->setValue(i==0?l->text.font_size_px:i==1?l->text.tracking_em:l->text.leading_multiplier);
        }
        bool editing=canvas_->findChild<QWidget*>("canvasText")!=nullptr;
        if(auto* done=context_->findChild<QAction*>("finishTyping"))done->setEnabled(editing);
        if(auto* writing=context_->findChild<QPushButton*>("writingTools"))writing->setEnabled(editing);
        if(editing)hint="Editing  ·  F6 language  ·  Esc cancel";
        else if(enabled)hint="Selected  ·  Click text to type";
    }
    for(auto* action:context_->actions()){
        auto tag=action->property("section");
        if(tag.isValid())action->setVisible(tag.toString()==section);
    }
    if(tool==T::Eraser||tool==T::CloneStamp||tool==T::Heal||tool==T::MagicWand){
        const auto target=canvas_->find_target_raster_layer();
        hint=target?"Target · "+QString::fromStdString(doc_.layers.at(*target).common.name).left(26)+"   "+hint:
            QString("Select one visible, unlocked raster at its original position");
    }
    tool_hint_->setTextFormat(Qt::PlainText);
    tool_hint_->setVisible(!hint.isEmpty());
    tool_hint_->setText(hint);
    if(section!="object")return;
    auto b=canvas_->bounds();
    context_text_->setText(QString("  %1 selected").arg(canvas_->objects().size()));
    const double vals[]={b.x,b.y,b.w,b.h,0};
    for(int i=0;i<5;++i){
        auto* spin=context_->findChild<QDoubleSpinBox*>("axis"+QString::number(i));
        if(!spin)continue;
        spin->setEnabled(!b.empty());
        if(!spin->hasFocus() || i==4)spin->setValue(vals[i]);
    }
}
}

namespace omega::ui {
void MainWindow::filter_layers(){
    const auto query=layer_filter_->text().simplified();
    const QSignalBlocker block(layers_list_);
    static const QStringList kinds{"raster image","vector","text","shape","adjustment","group",
                                   "smart object","fill","reference"};
    int hidden=0,matched=0;
    for(int i=0;i<layers_list_->count();++i){
        auto* item=layers_list_->item(i);
        const auto id=uuid_from_string(item->data(Qt::UserRole).toString().toStdString());
        const auto* l=id?doc_.find_layer(*id):nullptr;
        QString label=item->text();
        if(l)label+=" "+kinds.value(int(l->common.kind));
        bool match=label.contains(query,Qt::CaseInsensitive);
        if(!match&&item->isSelected())++hidden;
        if(match)++matched;
        item->setHidden(!match);
    }
    layers_dock_->setWindowTitle(query.isEmpty()?"Layers":QString("Layers  ·  %1 found").arg(matched)+
        (hidden?QString("  ·  %1 selected outside filter").arg(hidden):QString()));
    if(hidden)layers_dock_->setWindowTitle(QString("%1 selected outside · %2 found").arg(hidden).arg(matched));
    layer_filter_->setToolTip(hidden?"Some selected layers are hidden by the filter. Clear search to inspect them.":"Filter layers");
}

bool MainWindow::space_selection(bool vertical,bool centres){
    struct Item{Uuid id;double start,length;};
    std::vector<Item> items;
    double used=0;
    for(auto id:canvas_->objects()){
        const auto& layer=doc_.layers.at(id);
        auto box=object_box(doc_,layer);
        if(box.empty()||!layer.common.visible||(layer.common.lock_flags&doc::LockPosition)){
            statusBar()->showMessage("Choose visible, position-unlocked artwork with measurable bounds.",5000);
            return false;
        }
        const double length=vertical?box.h:box.w;
        items.push_back({id,(vertical?box.y:box.x)+(centres?length*.5:0),length});
        used+=length;
    }
    if(items.size()<3){statusBar()->showMessage("Shift-click at least three objects to space them.",4500);return false;}
    std::stable_sort(items.begin(),items.end(),[](auto a,auto b){return a.start<b.start;});
    double span=items.back().start-items.front().start;
    double gap=(span+(centres?0:items.back().length-used))/double(items.size()-1);
    if(gap<0){statusBar()->showMessage("Move the outer objects farther apart to avoid overlap.",4500);return false;}
    double target=items.front().start;
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    for(size_t i=1;i+1<items.size();++i){
        target+=gap+(centres?0:items[i-1].length);
        double delta=target-items[i].start;
        if(std::abs(delta)<.00001)continue;
        auto move=Transform2d::translate(vertical?0:delta,vertical?delta:0);
        auto id=items[i].id;
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(id,doc_.layers.at(id).common.transform.compose(move)));
    }
    if(!steps.empty()&&!dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Space selection",std::move(steps)),false))return false;
    refresh_panels();canvas_->update();
    statusBar()->showMessage(QString("%1 px between %2").arg(gap,0,'f',2).arg(centres?"centres":"edges"),4000);
    return true;
}

void MainWindow::arrange_selection(int op){
    auto box=canvas_->bounds();
    if(box.empty()){statusBar()->showMessage("Select artwork to arrange",4000);return;}
    double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height);
    double x=box.x+box.w/2,y=box.y+box.h/2;
    if(op<7){
        const double dx[]={w/2-x,w/2-x,0,-box.x,w-box.right(),0,0};
        const double dy[]={h/2-y,0,h/2-y,0,0,-box.y,h-box.bottom()};
        canvas_->transform_objects(Transform2d::translate(dx[op],dy[op]));
    }else{
        auto delta=op==7?Transform2d::scale(-1,1):op==8?Transform2d::scale(1,-1):
            Transform2d::rotate(op==9?1.5707963267948966:-1.5707963267948966);
        canvas_->transform_objects(Transform2d::translate(-x,-y).compose(delta).compose(Transform2d::translate(x,y)));
    }
}

bool MainWindow::repeat_grid(int columns,int rows,double gap){
    auto ids=canvas_->objects();
    auto box=canvas_->bounds();
    if(box.empty()||columns<1||rows<1||columns>20||rows>20||columns*rows<2||
       ids.size()*size_t(columns*rows)>200||gap<0)return false;
    for(auto id:ids){
        const auto& l=doc_.layers.at(id);
        if(l.common.kind==doc::LayerKind::Group||l.common.clipping_base_id||
           (l.common.lock_flags&doc::LockPosition))return false;
    }
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    auto all=ids;
    for(int row=0;row<rows;++row)for(int col=0;col<columns;++col){
        if(!row&&!col)continue;
        auto offset=Transform2d::translate(col*(box.w+gap),row*(box.h+gap));
        for(auto id:ids){
            auto copy=doc_.layers.at(id).snapshot();
            copy.common.id=generate_uuid_v4();
            copy.common.name+=" · "+std::to_string(row+1)+"/"+std::to_string(col+1);
            copy.common.transform=copy.common.transform.compose(offset);
            all.push_back(copy.common.id);
            steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(copy)));
        }
    }
    if(!dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Repeat grid",std::move(steps)),false))return false;
    canvas_->select_objects(all);
    refresh_panels();
    return true;
}

void MainWindow::repeat_dialog(){
    auto box=canvas_->bounds();
    if(box.empty()){statusBar()->showMessage("Select artwork to repeat",4500);return;}
    QDialog d(this);d.setWindowTitle("Repeat grid");
    QFormLayout form(&d);
    QSpinBox cols,rows;
    for(auto* field:{&cols,&rows}){field->setRange(1,20);field->setValue(2);}
    QDoubleSpinBox gap;gap.setRange(0,10000);gap.setSuffix(" px");gap.setValue(12);
    form.addRow("Columns",&cols);form.addRow("Rows",&rows);form.addRow("Spacing",&gap);
    QLabel diagram,info;diagram.setFixedSize(320,164);
    form.addRow(&diagram);form.addRow(&info);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText("Create copies");
    form.addRow(&buttons);
    auto update_grid=[&]{
        int nx=cols.value(),ny=rows.value();
        double dx=box.w+gap.value(),dy=box.h+gap.value();
        double w=nx*dx-gap.value(),h=ny*dy-gap.value();
        double pw=double(doc_.pixel_dimensions.width),ph=double(doc_.pixel_dimensions.height);
        Rect2d extent{box.x,box.y,w,h};
        auto bounds=extent.united({0,0,pw,ph});
        QPixmap pix(diagram.size());pix.fill(QColor("#171920"));
        QPainter p(&pix);
        double scale=std::min(300/bounds.w,144/bounds.h);
        p.translate(160,82);p.scale(scale,scale);p.translate(-bounds.x-bounds.w/2,-bounds.y-bounds.h/2);
        p.fillRect(QRectF(0,0,pw,ph),QColor("#393d4a"));
        p.setPen(QPen(QColor("#171920"),0));
        for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
            p.setBrush(QColor(i||j?"#a699ff":"#67d5ba"));
            p.drawRect(QRectF(box.x+i*dx,box.y+j*dy,box.w,box.h));
        }
        p.end();diagram.setPixmap(pix);
        auto count=canvas_->objects().size()*size_t(nx*ny);
        bool allowed=count<=200&&nx*ny>1;
        bool clipped=box.x<0||box.y<0||extent.right()>pw||extent.bottom()>ph;
        info.setText(QString("%1 × %2 px   ·   %3 layers\n").arg(w,0,'f',1).arg(h,0,'f',1).arg(count)+
            (!allowed?"Choose at least two cells and up to 200 layers":clipped?"Parts of the grid will fall outside the page":"Grid fits on the page"));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(allowed);
    };
    connect(&gap,&QDoubleSpinBox::valueChanged,&d,update_grid);
    for(auto* field:{&cols,&rows})connect(field,&QSpinBox::valueChanged,&d,update_grid);
    connect(&buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    update_grid();
    if(d.exec()==QDialog::Accepted&&!repeat_grid(cols.value(),rows.value(),gap.value()))
        statusBar()->showMessage("Choose unlocked, ungrouped layers without clipping",5000);
}
}
