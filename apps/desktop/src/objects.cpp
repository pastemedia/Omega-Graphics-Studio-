// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/font_fallback.hpp"
#include <QPainter>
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
    case Kind::Raster: box=l.raster.tiles.compute_bounds();break;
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
    selected_layer_id_.reset();
    if(!ids.empty()){selected_layer_id_=ids.back();ids.pop_back();}
    extra_=std::move(ids);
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
    p.restore();
}
void CanvasViewportWidget::drag_objects(DocumentCoord pt,bool constrain){
    const auto& b=start_box_;
    if(handle_==9) {
        double dx=pt.x-drag_start_doc_.x,dy=pt.y-drag_start_doc_.y;
        last_snap_=canvas::snap_rect_origin(doc_,{b.x+dx,b.y+dy,b.w,b.h},viewport_.zoom,snap_cfg_);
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
    context_->addAction("Columns",this,[this]{generate_layout(6);});
    context_->addAction("Rosette",this,[this]{generate_layout(2);});
    context_->addAction("Table",this,[this]{generate_layout(0);});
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
    if(!context_)return;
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
