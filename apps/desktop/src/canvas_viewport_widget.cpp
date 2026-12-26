// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas_viewport_widget.hpp"
#include <QToolTip>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QCheckBox>
#include <QTimer>
#include <QLabel>
#include <QColorSpace>
#include "omega/color/color_manager.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/render/qpainter_backend.hpp"
#include "omega/tools/vector_shapes.hpp"

#include <QImage>
#include "omega/typography/text_layout.hpp"
#include "omega/typography/font_fallback.hpp"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace omega::ui {

namespace {
constexpr int kRulerSize = 22;

Rect2d normalize_rect(DocumentCoord a, DocumentCoord b,bool square) noexcept {
    if(square){
        double side=std::max(std::abs(a.x-b.x),std::abs(a.y-b.y));
        b={a.x+std::copysign(side,b.x-a.x),a.y+std::copysign(side,b.y-a.y)};
    }
    const double x = std::min(a.x, b.x);
    const double y = std::min(a.y, b.y);
    return Rect2d{x, y, std::abs(b.x - a.x), std::abs(b.y - a.y)};
}

QPainterPath to_qpainter_path(const doc::VectorPath& vp, const Transform2d& xform,
                              const canvas::ViewportController& viewport) {
    QPainterPath qp;
    for (const auto& s : vp.segments) {
        if (s.cmd == doc::PathCmd::MoveTo) {
            const auto p = viewport.doc_to_viewport(xform.map_point(s.x1, s.y1));
            qp.moveTo(p.x, p.y);
        } else if (s.cmd == doc::PathCmd::LineTo) {
            const auto p = viewport.doc_to_viewport(xform.map_point(s.x1, s.y1));
            qp.lineTo(p.x, p.y);
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            const auto p1 = viewport.doc_to_viewport(xform.map_point(s.x1, s.y1));
            const auto p2 = viewport.doc_to_viewport(xform.map_point(s.x2, s.y2));
            const auto p3 = viewport.doc_to_viewport(xform.map_point(s.x3, s.y3));
            qp.cubicTo(p1.x, p1.y, p2.x, p2.y, p3.x, p3.y);
        } else {
            qp.closeSubpath();
        }
    }
    return qp;
}
} // namespace

CanvasViewportWidget::CanvasViewportWidget(doc::Document& doc,
                                           history::CommandDispatcher& dispatcher,
                                           QWidget* parent)
    : QWidget(parent), doc_(doc), dispatcher_(dispatcher) {
    setMinimumSize(300, 260);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    brush_settings_.size_px = 18.0;
    brush_settings_.hardness = 0.65;
    brush_settings_.color = doc::ColorRgba{0.10f, 0.45f, 0.90f, 1.0f};
}

void CanvasViewportWidget::arm_gradient(bool radial,std::vector<doc::GradientStop> stops,GradientCommit commit){
    gradient_=GradientDrag{radial,std::move(stops),std::move(commit),doc_.revision,std::nullopt,{},std::nullopt};
    setCursor(Qt::CrossCursor);
    setFocus();
    update();
}

void CanvasViewportWidget::cancel_gradient(){
    if(!gradient_)return;
    gradient_.reset();
    setCursor(Qt::ArrowCursor);
    update();
}

void CanvasViewportWidget::move_gradient(DocumentCoord point,bool constrain){
    auto& g=*gradient_;
    auto a=*g.start;
    if(constrain){
        constexpr double step=0.2617993877991494;
        double dx=point.x-a.x,dy=point.y-a.y;
        double angle=std::round(std::atan2(dy,dx)/step)*step;
        double distance=std::hypot(dx,dy);
        point={a.x+distance*std::cos(angle),a.y+distance*std::sin(angle)};
    }
    g.end=point;
    update();
}

bool CanvasViewportWidget::apply_gradient(doc::Layer& layer) const {
    const auto& g=*gradient_;
    if(!g.start||g.revision!=doc_.revision||layer.common.lock_flags||
       std::hypot(g.end.x-g.start->x,g.end.y-g.start->y)*viewport_.zoom<3)return false;
    auto inv=layer.common.transform.invert();
    if(!inv)return false;
    auto a=inv->map_point(g.start->x,g.start->y);
    auto b=inv->map_point(g.end.x,g.end.y);
    bool changed=false;
    for(size_t i=0;i<layer.vector.paths.size();++i){
        if(g.path&&*g.path!=i)continue;
        auto& path=layer.vector.paths[i];
        if(!path.fill)continue;
        doc::FillStyle fill{g.stops.front().color,path.fill->rule};
        if(g.radial){
            fill.kind=doc::PaintKind::RadialGradient;
            fill.radial_gradient=doc::RadialGradient{a.x,a.y,std::hypot(b.x-a.x,b.y-a.y),g.stops};
        }else{
            fill.kind=doc::PaintKind::LinearGradient;
            fill.linear_gradient=doc::LinearGradient{a.x,a.y,b.x,b.y,g.stops};
        }
        path.fill=std::move(fill);
        changed=true;
    }
    if(changed)layer.vector.raw_svg.clear();
    return changed;
}

void CanvasViewportWidget::set_active_tool(ActiveTool tool) {
    cancel_gradient();
    if (active_tool_ == ActiveTool::Pen && tool != ActiveTool::Pen && pen_active_) {
        cancel_pen_path();
    }
    if (active_tool_!=tool) reset_nodes();
    active_tool_ = tool;
    stroke_.clear(); tracing_=false; handle_=-1; preview_={};
    setCursor(tool==ActiveTool::Move ? Qt::ArrowCursor : tool==ActiveTool::Hand ?
              Qt::OpenHandCursor : tool==ActiveTool::Text ? Qt::IBeamCursor : Qt::CrossCursor);
    if (tool != ActiveTool::Crop) {
        crop_tool_.clear();
    }
    selecting_ = false;
    drawing_shape_ = false;
    dragging_node_idx_.reset();
    drag_preview_rect_ = Rect2d{};
    update();
}

void CanvasViewportWidget::set_selected_layer(std::optional<Uuid> layer_id) {
    extra_.clear();
    if (selected_layer_id_!=layer_id) {cancel_gradient();reset_nodes();}
    selected_layer_id_ = std::move(layer_id);
    update();
}

void CanvasViewportWidget::set_show_rulers(bool show) {
    show_rulers_ = show;
    update();
}

void CanvasViewportWidget::set_show_guides(bool show) {
    show_guides_ = show;
    update();
}

void CanvasViewportWidget::set_snap_enabled(bool enabled) {
    snap_cfg_.enabled = enabled;
}

void CanvasViewportWidget::zoom_at(double level, QPointF anchor) {
    fitting_ = false;
    const int edge = show_rulers_ ? kRulerSize : 0;
    const ViewportCoord point{anchor.x()-edge,anchor.y()-edge};
    const auto before = viewport_.viewport_to_doc(point);
    viewport_.zoom = std::clamp(level, 0.001, 32.0);
    const auto after = viewport_.viewport_to_doc(point);
    viewport_.pan.x += before.x - after.x;
    viewport_.pan.y += before.y - after.y;
    if (on_state_changed) on_state_changed();
    update();
}

void CanvasViewportWidget::set_zoom(double zoom) {
    zoom_at(zoom, rect().center());
}

void CanvasViewportWidget::resizeEvent(QResizeEvent*) {
    if (fitting_) fit_page();
}

void CanvasViewportWidget::fit_page() {
    fitting_ = true;
    const double edge = show_rulers_ ? kRulerSize : 0;
    const double w = width()-edge, h = height()-edge;
    const double pw = double(doc_.pixel_dimensions.width), ph = double(doc_.pixel_dimensions.height);
    viewport_.zoom = std::clamp(std::min((w-72)/pw,(h-72)/ph),0.001,32.);
    viewport_.pan = {(pw-w/viewport_.zoom)/2,(ph-h/viewport_.zoom)/2};
    if (on_state_changed) on_state_changed();
    update();
}

void CanvasViewportWidget::centre_on(DocumentCoord point) {
    fitting_=false;
    const int edge=show_rulers_ ? kRulerSize : 0;
    viewport_.pan={point.x-(width()-edge)/(2*viewport_.zoom),
                   point.y-(height()-edge)/(2*viewport_.zoom)};
    update();
}

void CanvasViewportWidget::reset_view() {
    viewport_.rotation_rad = 0;
    fit_page();
}

void CanvasViewportWidget::set_brush_size(double px) {
    brush_settings_.size_px = std::clamp(px, 1.0, 512.0);
    if(size_changed)size_changed(brush_settings_.size_px);
    update();
}

void CanvasViewportWidget::set_brush_hardness(double h) {
    brush_settings_.hardness = std::clamp(h, 0.0, 1.0);
}

void CanvasViewportWidget::set_brush_opacity(float op) {
    brush_settings_.opacity = std::clamp(op, 0.01f, 1.0f);
}

void CanvasViewportWidget::set_brush_color(doc::ColorRgba color) {
    brush_settings_.color = color;
}

void CanvasViewportWidget::set_shape_kind(ShapeToolKind kind) {
    shape_kind_ = kind;
}

void CanvasViewportWidget::set_shape_fill_color(doc::ColorRgba color) {
    shape_fill_ = color;
}

void CanvasViewportWidget::set_shape_stroke_color(doc::ColorRgba color) {
    shape_stroke_ = color;
}

void CanvasViewportWidget::set_shape_stroke_width(double width_px) {
    shape_stroke_width_ = std::max(0.0, width_px);
}

void CanvasViewportWidget::set_soft_proof(bool on) {
    soft_proof_ = on;
    update();
}

void CanvasViewportWidget::set_gamut_warning(bool on) {
    gamut_warning_ = on;
    update();
}

void CanvasViewportWidget::set_live_develop(const compositor::DevelopSettings& settings) {
    live_develop_ = settings;
    update();
}

void CanvasViewportWidget::set_split_view(bool on) {
    split_view_ = on;
    update();
}

void CanvasViewportWidget::reset_document_state() {
    stroke_.clear(); tracing_=false; extra_.clear(); handle_=-1;
    reset_nodes();
    selected_layer_id_.reset();
    retouch_source_.reset();
    selection_.reset();
    dragging_node_idx_.reset();
    cancel_pen_path();
    transform_tool_ = {};
    crop_tool_ = {};
    brush_engine_ = {};
    viewport_ = {};
    fit_page();
    last_snap_ = {};
    dragging_split_ = panning_ = space_pan_ = cropping_ = selecting_ = drawing_shape_ = false;
    update();
}

void CanvasViewportWidget::clear_selection() {
    selection_.reset();
    selecting_ = false;
    drag_preview_rect_ = Rect2d{};
    update();
}

bool CanvasViewportWidget::has_selection() const noexcept {
    return selection_.has_value() && !selection_->is_empty();
}

void CanvasViewportWidget::reset_nodes() {
    chosen_.clear();
    dragging_node_idx_.reset();
    node_changed_=false;
    path_index_=contour_index_=0;
}

std::optional<tools::ContourRange> CanvasViewportWidget::active_range(const doc::Layer& l) const {
    if (path_index_>=l.vector.paths.size()) return {};
    auto ranges=tools::contours(l.vector.paths[path_index_]);
    if (contour_index_>=ranges.size()) return {};
    return ranges[contour_index_];
}

void CanvasViewportWidget::commit_nodes(const tools::EditableBezierPath& edit) {
    auto id=find_target_vector_layer();
    const auto* l=id?doc_.find_layer(*id):nullptr;
    if (!l || l->common.lock_flags || !on_curve || !l->common.visible) return;
    auto range=active_range(*l);
    if (!range) return;
    auto path=l->vector.paths[path_index_];
    tools::replace_contour(path,*range,edit);
    path.stroke=edit.stroke;
    on_curve(*id,path_index_,std::move(path));
    update();
}

void CanvasViewportWidget::edit_nodes(NodeAction action,double dx,double dy) {
    if (active_tool_!=ActiveTool::NodeEdit || dragging_node_idx_) return;
    setFocus();
    auto hint=[this](QString text){QToolTip::showText(mapToGlobal(rect().center()),text,this);};
    auto id=find_target_vector_layer();
    const auto* l=id?doc_.find_layer(*id):nullptr;
    if (!l || l->common.lock_flags || !l->common.visible || l->vector.paths.empty())
        return hint("Select a visible, unlocked vector layer.");
    if (action==NodeAction::Next) {
        chosen_.clear();
        const auto& paths=l->vector.paths;
        if (path_index_>=paths.size()) path_index_=contour_index_=0;
        if (++contour_index_>=tools::contours(paths[path_index_]).size()) {
            path_index_=(path_index_+1)%paths.size();
            contour_index_=0;
        }
        update();
        return hint(QString("Path %1 of %2   ·   Contour %3").arg(path_index_+1).arg(paths.size()).arg(contour_index_+1));
    }
    const auto range=active_range(*l);
    if (!range) {reset_nodes();update();return;}
    const auto xf=l->common.transform;
    const auto inv=xf.invert();
    if (!inv) return;
    auto edit=tools::read_contour(l->vector.paths[path_index_],*range);
    const auto count=edit.nodes.size();
    if (count<2) return hint("Choose a contour with at least two nodes.");
    if (!chosen_.empty() && *chosen_.rbegin()>=count) chosen_.clear();
    if (action==NodeAction::All) {
        for (size_t i=0;i<count;++i) chosen_.insert(i);
        update();return;
    }
    if (action==NodeAction::Reverse) {
        tools::reverse_curve(edit);
        chosen_.clear();
    } else if (action==NodeAction::Toggle) {
        if (edit.closed) {
            edit.nodes.front().handle_in.reset();
            edit.nodes.back().handle_out.reset();
        }
        edit.closed=!edit.closed;
        if (!edit.closed && !edit.stroke) edit.stroke=doc::StrokeStyle{shape_stroke_,std::max(1.,shape_stroke_width_)};
    } else {
        if (chosen_.empty()) return hint("Click an anchor. Shift-click to select more.");
        auto first=*chosen_.begin();
        auto world=[&](size_t i){
            auto a=edit.nodes[i].anchor;
            return xf.map_point(a.x,a.y);
        };
        if (action==NodeAction::Remove) {
            if (count-chosen_.size()<(edit.closed?3u:2u)) return hint("Keep three nodes on closed paths or two on open ones.");
            for (auto i=chosen_.rbegin();i!=chosen_.rend();++i) tools::NodeEditor::delete_node(edit,*i);
            chosen_.clear();
        } else if (action==NodeAction::DistributeX || action==NodeAction::DistributeY) {
            if (chosen_.size()<3) return hint("Select three or more anchors to distribute.");
            const bool horizontal=action==NodeAction::DistributeX;
            auto axis=[&](size_t i){auto p=world(i);return horizontal?p.x:p.y;};
            std::vector<size_t> order(chosen_.begin(),chosen_.end());
            std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return axis(a)<axis(b);});
            const double start=axis(order.front());
            const double spacing=(axis(order.back())-start)/double(order.size()-1);
            if (!spacing) return hint("Selected anchors already share this coordinate.");
            for (size_t k=1;k+1<order.size();++k) {
                auto i=order[k];
                auto p=world(i);
                (horizontal?p.x:p.y)=start+spacing*double(k);
                auto target=inv->map_point(p.x,p.y);
                auto a=edit.nodes[i].anchor;
                tools::NodeEditor::move_anchor(edit,i,target.x-a.x,target.y-a.y);
            }
        } else if (action==NodeAction::Transform) {
            QDialog dialog(this);
            dialog.setWindowTitle("Transform anchors");
            QFormLayout form(&dialog);
            QDoubleSpinBox angle,sx,sy,x,y;
            for (auto* box:{&angle,&sx,&sy,&x,&y}) {
                box->setDecimals(3);
                box->setRange(-1.e6,1.e6);
            }
            for(auto* scale:{&sx,&sy}){scale->setValue(100);scale->setSuffix(" %");}
            angle.setSuffix("°");
            angle.setObjectName("nodeAngle");
            QLabel preview;
            preview.setFixedSize(314,158);
            preview.setAccessibleName("Rendered transform preview");
            preview.setObjectName("renderedTransform");
            form.addRow(&preview);
            QCheckBox live("Show on canvas");
            live.setChecked(true);
            QCheckBox outlines("Compare outlines");
            auto* switches=new QHBoxLayout;
            switches->addWidget(&live);switches->addWidget(&outlines);
            form.addRow(switches);
            form.addRow(new QLabel("Pivot at mean of selected anchors"));
            form.addRow("Width",&sx);form.addRow("Height",&sy);
            form.addRow("Clockwise",&angle);
            form.addRow("Offset X (px)",&x);form.addRow("Offset Y (px)",&y);
            QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
            connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
            connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
            form.addRow(&buttons);
            const auto before=doc_.revision;
            DocumentCoord pivot{};
            for (auto i:chosen_) {auto p=world(i);pivot.x+=p.x;pivot.y+=p.y;}
            pivot.x/=double(chosen_.size());pivot.y/=double(chosen_.size());
            const auto selected=chosen_;
            // The same snapshot feeds both preview sizes. The real document
            // stays available to autosave and undo for the entire modal edit.
            auto proposal=doc_.snapshot();
            auto& proposed=proposal.layers.at(*id).vector.paths.at(path_index_);
            const auto original=proposed;
            const auto oldPath=to_qpainter_path(tools::to_vector_path(edit),xf,viewport_);
            auto recalculate=[&]{
                auto result=edit;
                const double rad=angle.value()*std::acos(-1.)/180.;
                const double c=std::cos(rad),s=std::sin(rad);
                auto transformPoint=[&](DocumentCoord& a){
                    auto p=xf.map_point(a.x,a.y);
                    double u=(p.x-pivot.x)*sx.value()/100.,v=(p.y-pivot.y)*sy.value()/100.;
                    auto target=inv->map_point(pivot.x+c*u-s*v+x.value(),pivot.y+s*u+c*v+y.value());
                    a={target.x,target.y};
                };
                for (auto i:selected) {
                    auto& n=result.nodes[i];
                    transformPoint(n.anchor);
                    if (n.handle_in) transformPoint(*n.handle_in);
                    if (n.handle_out) transformPoint(*n.handle_out);
                }
                proposed=original;
                tools::replace_contour(proposed,*range,result);
                proposed.stroke=result.stroke;
                node_preview_=std::move(result);
            };
            auto renderPreview=[&]{
                const auto path=to_qpainter_path(tools::to_vector_path(node_preview_),xf,viewport_);
                const auto box=oldPath.boundingRect().united(path.boundingRect());
                const double fit=std::min(288./std::max(1.,box.width()),132./std::max(1.,box.height()));
                const auto camera=Transform2d::translate(-box.center().x(),-box.center().y())
                    .compose(Transform2d::scale(fit,fit)).compose(Transform2d::translate(157,79));
                render::ViewportRenderRequest request;
                request.doc_to_device=viewport_.doc_to_viewport_transform().compose(camera);
                request.zoom_factor=viewport_.zoom*fit;
                if(auto inverse=request.doc_to_device.invert())
                    request.visible_doc_rect=inverse->map_rect({0,0,314,158});
                render::RenderSurface surface(314,158);
                render::QPainterRenderBackend backend;
                compositor::TiledCompositor compositor;
                if(compositor.render(proposal,request,backend,surface,shaper_,{1,1,1,1}).ok()){
                    QImage pixels(surface.rgba8.data(),314,158,QImage::Format_RGBA8888_Premultiplied);
                    auto frame=QPixmap::fromImage(pixels);
                    if(outlines.isChecked()){
                        QPainter painter(&frame);
                        painter.setRenderHint(QPainter::Antialiasing);
                        painter.translate(157.,79.);
                        painter.scale(fit,fit);
                        painter.translate(-box.center());
                        painter.setPen(QPen(QColor("#6342bb"),1.5/fit,Qt::DashLine));
                        painter.drawPath(oldPath);
                        painter.setPen(QPen(QColor("#00827b"),2./fit));
                        painter.drawPath(path);
                    }
                    preview.setPixmap(frame);
                }else preview.setText("Preview unavailable");
                transform_preview_=live.isChecked()?&proposal:nullptr;
                update();
            };
            QTimer redraw;
            redraw.setSingleShot(true);
            connect(&redraw,&QTimer::timeout,&dialog,renderPreview);
            for(auto* box:{&angle,&sx,&sy,&x,&y})
                connect(box,&QDoubleSpinBox::valueChanged,&dialog,[&]{
                    recalculate();
                    if(!redraw.isActive())redraw.start(25);
                });
            connect(&live,&QCheckBox::toggled,&dialog,renderPreview);
            connect(&outlines,&QCheckBox::toggled,&dialog,renderPreview);
            recalculate();
            renderPreview();
            const int answer=dialog.exec();
            redraw.stop();
            transform_preview_=nullptr;
            update();
            if(answer!=QDialog::Accepted || before!=doc_.revision || id!=find_target_vector_layer() || chosen_!=selected)return;
            if(angle.value()==0&&sx.value()==100&&sy.value()==100&&x.value()==0&&y.value()==0)return;
            edit=std::move(node_preview_);
        } else if (action==NodeAction::Symmetric) {
            for (auto i:chosen_) {
                if (!edit.closed && (!i || i+1==count)) continue;
                auto& n=edit.nodes[i];
                if (!n.handle_out && !n.handle_in) tools::sculpt_node(edit,i,true);
                auto mirror=[&](DocumentCoord p){return DocumentCoord{2*n.anchor.x-p.x,2*n.anchor.y-p.y};};
                if (n.handle_out) n.handle_in=mirror(*n.handle_out);
                else if (n.handle_in) n.handle_out=mirror(*n.handle_in);
                n.mode=tools::HandleMode::Symmetric;
            }
        } else if (action==NodeAction::Split || action==NodeAction::SplitAt) {
            if (chosen_.size()!=1 || count>=5000 || (!edit.closed && first+1==count))
                return hint("Choose one anchor with a following segment (limit 5,000 nodes).");
            double t=.5;
            if (action==NodeAction::SplitAt) {
                const auto before=doc_.revision;
                bool ok=false;
                t=QInputDialog::getDouble(this,"Split segment","Curve parameter (%)",50,.01,99.99,2,&ok)/100;
                if (!ok || before!=doc_.revision || id!=find_target_vector_layer()) return;
            }
            if (!tools::NodeEditor::insert_node_at(edit,first,t)) return;
            chosen_={first+1};
        } else if (action==NodeAction::Corner || action==NodeAction::Smooth) {
            for (auto i:chosen_) tools::sculpt_node(edit,i,action==NodeAction::Smooth);
        } else {
            if (action==NodeAction::Position) {
                if (chosen_.size()!=1) return hint("Select one anchor to enter coordinates.");
                const auto old=world(first);
                QDialog dialog(this);
                dialog.setWindowTitle("Anchor position");
                QFormLayout form(&dialog);
                QComboBox units;
                units.addItems({"Pixels","Millimetres","Points"});
                QDoubleSpinBox x,y;
                for (auto* box:{&x,&y}) {box->setDecimals(5);box->setRange(-1.e9,1.e9);}
                x.setValue(old.x);y.setValue(old.y);
                form.addRow("Document units",&units);form.addRow("X",&x);form.addRow("Y",&y);
                double sx=1,sy=1;
                connect(&units,&QComboBox::currentIndexChanged,&dialog,[&](int u){
                    const double k=u==1?25.4:72.;
                    double nx=u?k/std::max(1.,double(doc_.dpi_x)):1.;
                    double ny=u?k/std::max(1.,double(doc_.dpi_y)):1.;
                    x.setValue(x.value()*nx/sx);y.setValue(y.value()*ny/sy);
                    sx=nx;sy=ny;
                });
                QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
                connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
                connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
                form.addRow(&buttons);
                auto before=doc_.revision;
                if (!dialog.exec() || before!=doc_.revision || id!=find_target_vector_layer()) return;
                dx=x.value()/sx-old.x;dy=y.value()/sy-old.y;
            }
            DocumentCoord center{};
            for (auto i:chosen_) {auto p=world(i);center.x+=p.x;center.y+=p.y;}
            center.x/=double(chosen_.size());center.y/=double(chosen_.size());
            for (auto i:chosen_) {
                auto p=world(i);
                auto target=inv->map_point(action==NodeAction::AlignX?center.x:p.x+dx,
                                           action==NodeAction::AlignY?center.y:p.y+dy);
                auto a=edit.nodes[i].anchor;
                tools::NodeEditor::move_anchor(edit,i,target.x-a.x,target.y-a.y);
            }
        }
    }
    commit_nodes(edit);
}

static DocumentCoord angle_lock(DocumentCoord base, DocumentCoord tip) {
    constexpr double step=3.141592653589793/12;
    double dx=tip.x-base.x,dy=tip.y-base.y;
    double r=std::hypot(dx,dy),angle=std::round(std::atan2(dy,dx)/step)*step;
    return {base.x+r*std::cos(angle),base.y+r*std::sin(angle)};
}

void CanvasViewportWidget::drag_node(DocumentCoord point,Qt::KeyboardModifiers mods) {
    const auto* l=doc_.find_layer(node_layer_);
    if (!l || l->common.lock_flags || doc_.revision!=drag_revision_) return;
    auto xf=l->common.transform;
    auto inv=xf.invert();
    if (!inv) return;
    auto i=*dragging_node_idx_;
    auto& start=node_start_.nodes[i];
    auto a=xf.map_point(start.anchor.x,start.anchor.y);
    double dx=point.x-node_last_doc_.x,dy=point.y-node_last_doc_.y;
    if (!node_changed_ && std::hypot(dx,dy)*viewport_.zoom<2.) return;
    node_preview_=node_start_;
    if (node_part_) {
        auto tip=node_part_==1?*start.handle_in:*start.handle_out;
        auto b=xf.map_point(tip.x,tip.y);
        b.x+=dx;b.y+=dy;
        if (mods&Qt::ShiftModifier) b=angle_lock(a,b);
        if (mods&Qt::AltModifier) node_preview_.nodes[i].mode=tools::HandleMode::Symmetric;
        auto local=inv->map_point(b.x,b.y);
        if (node_part_==1) tools::NodeEditor::move_handle_in(node_preview_,i,local);
        else tools::NodeEditor::move_handle_out(node_preview_,i,local);
    } else {
        DocumentCoord target{a.x+dx,a.y+dy};
        if (!(mods&Qt::AltModifier)) target=canvas::snap_point(doc_,target,viewport_.zoom,snap_cfg_).point;
        if (mods&Qt::ControlModifier) {
            if (std::abs(dx)>std::abs(dy)) target.y=a.y;
            else target.x=a.x;
        }
        auto local=inv->map_point(target.x,target.y);
        for (auto index:chosen_) if(index<node_preview_.nodes.size())
            tools::NodeEditor::move_anchor(node_preview_,index,local.x-start.anchor.x,local.y-start.anchor.y);
    }
    node_changed_=true;
    update();
}

void CanvasViewportWidget::finish_pen_path(bool closed) {
    if (!pen_active_) return;
    if (pen_preview_.nodes.size()<(closed?3u:2u)) {
        QToolTip::showText(mapToGlobal(rect().center()),closed?"Place at least three anchors to close.":"Place a second anchor to finish.",this);
        return;
    }
    pen_preview_.closed=closed;
    auto path=tools::to_vector_path(pen_preview_);
    cancel_pen_path();
    commit_vector_layer(std::move(path),closed?"Pen Path":"Open Curve");
}

void CanvasViewportWidget::cancel_pen_path() {
    pen_active_=pen_drag_=false;
    pen_preview_={};
    update();
}

std::optional<Uuid> CanvasViewportWidget::find_target_raster_layer() const {
    if(!selected_layer_id_||objects().size()!=1)return std::nullopt;
    const auto* l=doc_.find_layer(*selected_layer_id_);
    if(!l||l->common.kind!=doc::LayerKind::Raster||!l->common.visible||
       l->common.lock_flags||l->common.opacity<=0)return std::nullopt;
    const auto& t=l->common.transform;
    // The pixel tools consume document coordinates. Reject a transformed
    // target until the stroke and its selection can both be mapped locally.
    if(t.tx!=0||t.ty!=0||t.a!=1||t.d!=1||t.b!=0||t.c!=0)return std::nullopt;
    return selected_layer_id_;
}

std::optional<Uuid> CanvasViewportWidget::find_target_vector_layer() const noexcept {
    if (selected_layer_id_.has_value()) {
        if (const auto* l = doc_.find_layer(*selected_layer_id_);
            l && (l->common.kind == doc::LayerKind::Vector ||
                  l->common.kind == doc::LayerKind::Shape)) {
            return *selected_layer_id_;
        }
    }
    return std::nullopt;
}

doc::VectorPath CanvasViewportWidget::shape_path(Rect2d r)const{
    const DocumentCoord center{r.x+r.w*.5,r.y+r.h*.5};
    double radius=std::min(r.w,r.h)*.5;
    switch(shape_kind_){
    case ShapeToolKind::Ellipse:return tools::make_ellipse(r);
    case ShapeToolKind::RoundedRect:return tools::make_rectangle(r,std::min(16.,radius*.35));
    case ShapeToolKind::Polygon:return tools::make_regular_polygon(center,radius,vertices_);
    case ShapeToolKind::Star:return tools::make_star(center,radius,radius*.45,vertices_);
    default:return tools::make_rectangle(r);
    }
}

void CanvasViewportWidget::commit_vector_layer(doc::VectorPath path, const std::string& name) {
    const bool open=!path.segments.empty() && path.segments.back().cmd!=doc::PathCmd::Close;
    if (!open) path.fill = doc::FillStyle{shape_fill_, doc::FillRule::NonZero};
    if (open && shape_stroke_width_<=0) path.stroke=doc::StrokeStyle{shape_stroke_,1.};
    if (shape_stroke_width_ > 0.0) {
        path.stroke = doc::StrokeStyle{shape_stroke_, shape_stroke_width_};
    }
    doc::Layer vl;
    vl.common.name = name;
    vl.common.kind = doc::LayerKind::Vector;
    vl.vector.paths.push_back(std::move(path));
    const Uuid id = vl.common.id;
    (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(vl)));
    set_selected_layer(id);
    if (on_state_changed) on_state_changed();
}

QPointF CanvasViewportWidget::canvas_position(DocumentCoord point) const {
    const auto view=viewport_.doc_to_viewport(point);
    const int margin=show_rulers_?kRulerSize:0;
    return {view.x+margin,view.y+margin};
}

void CanvasViewportWidget::paintEvent(QPaintEvent*) {
    viewport_.device_pixel_ratio = devicePixelRatioF();
    const int offset = show_rulers_ ? kRulerSize : 0;
    const int cw = std::max(1, width() - offset);
    const int ch = std::max(1, height() - offset);

    render::RenderSurface base_surface(cw, ch);
    render::QPainterRenderBackend backend;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.doc_to_device = viewport_.doc_to_viewport_transform();
    req.visible_doc_rect = viewport_.visible_document_rect(static_cast<double>(cw),
                                                           static_cast<double>(ch));
    req.zoom_factor = viewport_.zoom;
    req.enable_soft_proof = soft_proof_;
    req.highlight_gamut_warning = gamut_warning_;

    QPainter p(this);
    p.fillRect(rect(), QColor(22, 24, 30));
    const auto origin = viewport_.doc_to_viewport({0,0});
    const QRectF paper(origin.x + offset,origin.y + offset,
                       double(doc_.pixel_dimensions.width)*viewport_.zoom,
                       double(doc_.pixel_dimensions.height)*viewport_.zoom);
    p.fillRect(paper.translated(3,5), QColor(0,0,0,95));
    p.save();
    p.setClipRect(paper);

    // The editor paints the text during composition. Never hide it in the saved document.
    std::optional<doc::Document> background;
    if(editing_text && doc_.find_layer(*editing_text)){
        background.emplace(doc_.snapshot());
        background->layers.at(*editing_text).common.visible=false;
    }
    if(gradient_&&gradient_->start&&selected_layer_id_&&doc_.find_layer(*selected_layer_id_)){
        if(!background)background.emplace(doc_.snapshot());
        apply_gradient(background->layers.at(*selected_layer_id_));
    }
    if(!transform_preview_&&dragging_node_idx_&&node_changed_){
        if(const auto* layer=doc_.find_layer(node_layer_)){
            if(auto range=active_range(*layer)){
                if(!background)background.emplace(doc_.snapshot());
                auto& path=background->layers.at(node_layer_).vector.paths.at(path_index_);
                tools::replace_contour(path,*range,node_preview_);
                path.stroke=node_preview_.stroke;
            }
        }
    }
    const auto& scene=transform_preview_?*transform_preview_:(background?*background:doc_);
    const bool rendered = comp.render(scene, req, backend, base_surface, shaper_,
                                      doc::ColorRgba{1,1,1,1})
                              .ok();
    const bool has_develop = !live_develop_.is_identity();

    auto display=[&](QImage img){
        using Id=color::ColorProfileId;
        switch(color::ColorManager::profile_from_name(doc_.icc_profile_name)){
        case Id::DisplayP3: img.setColorSpace(QColorSpace::DisplayP3);break;
        case Id::AdobeRgb1998: img.setColorSpace(QColorSpace::AdobeRgb);break;
        case Id::LinearSrgb: img.setColorSpace(QColorSpace::SRgbLinear);break;
        default:return img;
        }
        return img.convertedToColorSpace(QColorSpace::SRgb);
    };
    if (rendered) {
        if (has_develop && split_view_) {
            render::RenderSurface graded = base_surface;
            compositor::DevelopPipeline::apply(graded, live_develop_, 1.0f);
            const int split_x = std::clamp(static_cast<int>(std::lround(split_ratio_ * cw)), 0, cw);
            QImage before_img(base_surface.rgba8.data(), cw, ch, cw * 4,
                              QImage::Format_RGBA8888_Premultiplied);
            QImage after_img(graded.rgba8.data(), cw, ch, cw * 4,
                             QImage::Format_RGBA8888_Premultiplied);
            p.drawImage(QRect(offset, offset, split_x, ch), display(before_img), QRect(0, 0, split_x, ch));
            p.drawImage(QRect(offset + split_x, offset, cw - split_x, ch), display(after_img),
                        QRect(split_x, 0, cw - split_x, ch));

            p.setPen(QPen(QColor(96, 165, 250), 2.0));
            p.drawLine(offset + split_x, offset, offset + split_x, offset + ch);
            p.fillRect(offset + 8, offset + 8, 62, 20, QColor(15, 18, 24, 195));
            p.fillRect(offset + cw - 66, offset + 8, 58, 20, QColor(37, 99, 235, 210));
            p.setPen(Qt::white);
            p.drawText(QRect(offset + 8, offset + 8, 62, 20), Qt::AlignCenter,
                       QStringLiteral("BEFORE"));
            p.drawText(QRect(offset + cw - 66, offset + 8, 58, 20), Qt::AlignCenter,
                       QStringLiteral("AFTER"));

            if (on_frame_rendered) {
                on_frame_rendered(graded, req.visible_doc_rect);
            }
        } else {
            if (has_develop) {
                compositor::DevelopPipeline::apply(base_surface, live_develop_, 1.0f);
            }
            QImage img(base_surface.rgba8.data(), cw, ch, cw * 4,
                       QImage::Format_RGBA8888_Premultiplied);
            p.drawImage(offset, offset, display(img));
            if (on_frame_rendered) {
                on_frame_rendered(base_surface, req.visible_doc_rect);
            }
        }
    }

    p.restore();
    p.save();
    p.translate(offset, offset);

    // Artboard outlines
    p.setPen(QPen(QColor(180, 195, 220), 1.0));
    for (const auto& ab : doc_.artboards) {
        const ViewportCoord tl = viewport_.doc_to_viewport({ab.bounds.x, ab.bounds.y});
        const ViewportCoord br = viewport_.doc_to_viewport({ab.bounds.right(), ab.bounds.bottom()});
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
    }

    // Guides
    if (show_guides_) {
        p.setPen(QPen(QColor(0, 210, 240, 210), 1.0, Qt::DashLine));
        for (const auto& g : doc_.guides) {
            if (g.orientation == doc::GuideOrientation::Vertical) {
                const ViewportCoord pt = viewport_.doc_to_viewport({g.position, 0.0});
                p.drawLine(QPointF(pt.x, 0.0), QPointF(pt.x, static_cast<double>(ch)));
            } else {
                const ViewportCoord pt = viewport_.doc_to_viewport({0.0, g.position});
                p.drawLine(QPointF(0.0, pt.y), QPointF(static_cast<double>(cw), pt.y));
            }
        }
    }

    if(gradient_){
        p.save();
        if(gradient_->start){
            auto a=viewport_.doc_to_viewport(*gradient_->start),b=viewport_.doc_to_viewport(gradient_->end);
            QPointF start(a.x,a.y),end(b.x,b.y);
            p.setPen(QPen(Qt::black,3));p.drawLine(start,end);
            p.setPen(QPen(Qt::white,1.5));p.drawLine(start,end);
            p.setPen(QPen(Qt::black,1.5));p.setBrush(Qt::white);p.drawEllipse(start,5,5);
            p.setBrush(QColor("#70edff"));p.drawEllipse(end,6,6);
        }
        const QString hint=QString("%1 gradient   ·   Drag for all   ·   Ctrl one shape   ·   Shift 15°   ·   Esc cancel")
                           .arg(gradient_->radial?"Radial":"Linear");
        const QRectF badge(10,10,p.fontMetrics().horizontalAdvance(hint)+24,32);
        p.setPen(Qt::NoPen);p.setBrush(QColor(20,23,32,235));p.drawRoundedRect(badge,6,6);
        p.setPen(Qt::white);p.drawText(badge,Qt::AlignCenter,hint);p.restore();
    }else if(active_tool_==ActiveTool::Move) overlay(p);
    if(!stroke_.empty()){
        QPolygonF line;
        for(auto pt:stroke_){auto q=viewport_.doc_to_viewport(pt);line<<QPointF(q.x,q.y);}
        const auto end=viewport_.doc_to_viewport(cursor_doc_);
        line<<QPointF(end.x,end.y);
        if(active_tool_==ActiveTool::PolygonLasso || active_tool_==ActiveTool::Lasso)line<<line.front();
        p.setPen(QPen(Qt::black,2)); p.drawPolyline(line);
        p.setPen(QPen(Qt::white,1,Qt::DashLine)); p.drawPolyline(line);
    }
    // Active selection overlay
    if (selection_.has_value() && !selection_->is_empty()) {
        const Rect2d sb = selection_->bounds();
        const ViewportCoord tl = viewport_.doc_to_viewport({sb.x, sb.y});
        const ViewportCoord br = viewport_.doc_to_viewport({sb.right(), sb.bottom()});
        p.setPen(QPen(QColor(255, 255, 255, 220), 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
    }

    // Retouch source crosshair (Alt+Click origin for Clone/Heal)
    if ((active_tool_ == ActiveTool::CloneStamp || active_tool_ == ActiveTool::Heal) &&
        retouch_source_.has_value()) {
        const ViewportCoord sp = viewport_.doc_to_viewport(*retouch_source_);
        p.setPen(QPen(QColor(250, 204, 21), 1.4));
        p.drawLine(QPointF(sp.x - 8, sp.y), QPointF(sp.x + 8, sp.y));
        p.drawLine(QPointF(sp.x, sp.y - 8), QPointF(sp.x, sp.y + 8));
        p.drawEllipse(QPointF(sp.x, sp.y), 4.0, 4.0);
    }

    // Live drag preview for SelectRect / SelectEllipse / Shape
    if ((selecting_ || drawing_shape_) && drag_preview_rect_.w > 0.0 && drag_preview_rect_.h > 0.0) {
        const ViewportCoord tl = viewport_.doc_to_viewport({drag_preview_rect_.x, drag_preview_rect_.y});
        const ViewportCoord br =
            viewport_.doc_to_viewport({drag_preview_rect_.right(), drag_preview_rect_.bottom()});
        const QRectF pr(QPointF(tl.x, tl.y), QPointF(br.x, br.y));
        if (selecting_) {
            p.setPen(QPen(QColor(120, 220, 255), 1.2, Qt::DashLine));
            p.setBrush(QColor(80, 180, 255, 30));
            if (selecting_ellipse_) p.drawEllipse(pr);
            else p.drawRect(pr);
        } else {
            p.save();
            auto colour=[](auto c){return QColor::fromRgbF(c.r,c.g,c.b,c.a);};
            p.setOpacity(.8);
            if(shape_stroke_width_>0)p.setPen(QPen(colour(shape_stroke_),shape_stroke_width_*viewport_.zoom));
            else p.setPen(Qt::NoPen);
            p.setBrush(colour(shape_fill_));
            p.drawPath(to_qpainter_path(shape_path(drag_preview_rect_),Transform2d::identity(),viewport_));
            p.restore();
        }
    }

    // Active Pen tool rubber-band preview
    if (pen_active_ && !pen_preview_.nodes.empty()) {
        p.setPen(QPen(QColor(96, 165, 250), 1.8));
        p.setBrush(Qt::NoBrush);
        auto ghost=pen_preview_;
        const auto& last=ghost.nodes.back();
        if (pen_drag_ && last.handle_out && last.handle_in) {
            auto a=viewport_.doc_to_viewport(*last.handle_in);
            auto b=viewport_.doc_to_viewport(*last.handle_out);
            p.drawLine(QPointF(a.x,a.y),QPointF(b.x,b.y));
            p.setBrush(QColor("#64ebe1"));
            p.drawEllipse(QPointF(b.x,b.y),4,4);
            p.setBrush(Qt::NoBrush);
        } else if (!pen_drag_) {
            tools::BezierNode next;
            next.anchor=cursor_doc_;
            ghost.nodes.push_back(next);
        }
        p.drawPath(to_qpainter_path(tools::to_vector_path(ghost),Transform2d::identity(),viewport_));
        p.setBrush(Qt::white);
        for (const auto& node : pen_preview_.nodes) {
            const auto np = viewport_.doc_to_viewport(node.anchor);
            p.drawRect(QRectF(np.x - 3.5, np.y - 3.5, 7.0, 7.0));
        }
    }

    // Keep the rendered transform unobstructed while the dialog is open.
    if (!transform_preview_ && active_tool_ == ActiveTool::NodeEdit) {
        if (const auto vid = find_target_vector_layer()) {
            if (const auto* vl = doc_.find_layer(*vid); vl && !vl->vector.paths.empty()) {
                const auto range=active_range(*vl);
                if (range && vl->common.visible) {
                    auto ed=(transform_preview_||(dragging_node_idx_&&node_layer_==*vid))?node_preview_:
                        tools::read_contour(vl->vector.paths[path_index_],*range);
                    const auto vp=tools::to_vector_path(ed);
                    p.setPen(QPen(QColor(96, 165, 250), 1.2));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(to_qpainter_path(vp, vl->common.transform, viewport_));

                    for (std::size_t i = 0; i < ed.nodes.size(); ++i) {
                        const auto np = viewport_.doc_to_viewport(
                            vl->common.transform.map_point(ed.nodes[i].anchor.x, ed.nodes[i].anchor.y));
                        for(auto handle:{ed.nodes[i].handle_in,ed.nodes[i].handle_out}){
                            if(!handle)continue;
                            auto tip=viewport_.doc_to_viewport(vl->common.transform.map_point(handle->x,handle->y));
                            p.drawLine(QPointF(np.x,np.y),QPointF(tip.x,tip.y));
                            p.setBrush(QColor("#64ebe1"));
                            p.drawEllipse(QPointF(tip.x,tip.y),4,4);
                        }
                        p.setBrush(chosen_.count(i)
                                       ? QColor(250, 204, 21)
                                       : Qt::white);
                        p.drawRect(QRectF(np.x - 4.0, np.y - 4.0, 8.0, 8.0));
                    }
                    if (!chosen_.empty() && *chosen_.rbegin()<ed.nodes.size()) {
                        auto i=dragging_node_idx_.value_or(*chosen_.begin());
                        auto a=ed.nodes[i].anchor;
                        auto pt=vl->common.transform.map_point(a.x,a.y);
                        QString text=QString(" %1 / %2 selected    X %3    Y %4 px ").arg(chosen_.size()).arg(ed.nodes.size())
                            .arg(pt.x,0,'f',2).arg(pt.y,0,'f',2);
                        auto label=p.fontMetrics().boundingRect(text).adjusted(-7,-5,7,5);
                        label.moveTopLeft({12,12});
                        p.setPen(Qt::NoPen);
                        p.setBrush(QColor(27,30,48,235));
                        p.drawRoundedRect(label,5,5);
                        p.setPen(Qt::white);
                        p.drawText(label,Qt::AlignCenter,text);
                    }
                }
            }
        }
    }

    // Crop overlay
    if (crop_tool_.has_rect()) {
        const auto& cr = crop_tool_.rect();
        const ViewportCoord tl = viewport_.doc_to_viewport({cr.x, cr.y});
        const ViewportCoord br = viewport_.doc_to_viewport({cr.right(), cr.bottom()});
        p.setPen(QPen(QColor(255, 200, 50), 1.5));
        p.setBrush(QColor(255, 200, 50, 35));
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
        const QString label=QString("%1 × %2 px").arg(qRound(cr.w)).arg(qRound(cr.h));
        auto size=p.fontMetrics().size(Qt::TextSingleLine,label)+QSize(18,10);
        QRect badge(QPoint(qBound(0,qRound(tl.x),std::max(0,width()-size.width())),
                           qBound(0,qRound(tl.y)-size.height(),std::max(0,height()-size.height()))),size);
        p.fillRect(badge,QColor(18,19,27,235));
        p.setPen(Qt::white);
        p.drawText(badge,Qt::AlignCenter,label);
    }

    // Subtle brush cursor ring
    if (local_brush() || active_tool_ == ActiveTool::Brush || active_tool_ == ActiveTool::Eraser ||
        active_tool_ == ActiveTool::CloneStamp || active_tool_ == ActiveTool::Heal) {
        const ViewportCoord cp = viewport_.doc_to_viewport(cursor_doc_);
        const double r = std::max(2.0, brush_settings_.size_px * 0.5 * viewport_.zoom);
        p.setPen(QPen(QColor(255, 255, 255, 165), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(cp.x, cp.y), r, r);
    }
    p.restore();

    // Rulers
    if (show_rulers_) {
        p.fillRect(0, 0, width(), kRulerSize, QColor(34, 38, 46));
        p.fillRect(0, 0, kRulerSize, height(), QColor(34, 38, 46));
        p.setPen(QColor(175, 184, 200));
        const double step_px = std::max(1., std::pow(2., std::ceil(std::log2(70. / viewport_.zoom / 100.))) * 100.);
        const Rect2d vis = req.visible_doc_rect;
        const double start_x = std::floor(vis.x / step_px) * step_px;
        for (double x = start_x; x <= vis.right(); x += step_px) {
            const double sx = viewport_.doc_to_viewport({x, 0.0}).x + offset;
            if (sx >= offset && sx <= width()) {
                p.drawLine(QPointF(sx, kRulerSize - 6), QPointF(sx, kRulerSize));
                p.drawText(QPointF(sx + 2, 12), QString::number(static_cast<int>(x)));
            }
        }
        const double start_y = std::floor(vis.y / step_px) * step_px;
        for (double y = start_y; y <= vis.bottom(); y += step_px) {
            const double sy = viewport_.doc_to_viewport({0.0, y}).y + offset;
            if (sy >= offset && sy <= height()) {
                p.drawLine(QPointF(kRulerSize - 6, sy), QPointF(kRulerSize, sy));
            }
        }
    }
}

std::optional<Uuid> CanvasViewportWidget::pick_layer(DocumentCoord point) {
    for (auto it=doc_.root_layer_ids.rbegin();it!=doc_.root_layer_ids.rend();++it) {
        const auto* layer=doc_.find_layer(*it);
        if (!layer || !layer->common.visible || layer->common.opacity<=0) continue;
        const auto inv=layer->common.transform.invert();
        if (!inv) continue;
        if(layer->common.kind==doc::LayerKind::Group &&
           object_box(doc_,*layer).intersects({point.x-1,point.y-1,2,2}))return *it;
        const auto local=inv->map_point(point.x,point.y);
        if (layer->common.kind==doc::LayerKind::Raster) {
            if (std::abs(local.x)<2e9 && std::abs(local.y)<2e9 &&
                layer->raster.tiles.get_pixel(int(std::floor(local.x)),int(std::floor(local.y))).a) return *it;
        } else if (layer->common.kind==doc::LayerKind::Text) {
            const auto& t=layer->text;
            typo::CharacterStyle style;
            style.font_path=t.font_path;
            style.font_size_px=t.font_size_px;
            style.tracking_em=t.tracking_em;
            style.leading_multiplier=t.leading_multiplier;
            typo::ParagraphStyle paragraph;
            paragraph.align=t.align;
            paragraph.column_count=t.column_count;
            paragraph.column_gap_px=t.column_gap_px;
            auto fonts=typo::FontFallbackChain::system_default();
            for(const auto& path:t.fallback_fonts) fonts.add_font(path);
            auto layout=typo::TextLayoutEngine::layout(t.text_utf8,style,paragraph,t.layout_mode,
                t.frame_width,t.frame_height,t.guide_path ? &*t.guide_path : nullptr,t.path_start_offset,shaper_,fonts);
            if (layout && layout.value().bounds.intersects({local.x-t.origin_x-2,local.y-t.origin_y-2,4,4}))
                return *it;
        } else {
            for(const auto& path:layer->vector.paths)
                if(tools::hit_test_path(path,local,2./viewport_.zoom)) return *it;
        }
    }
    return {};
}

void CanvasViewportWidget::mousePressEvent(QMouseEvent* event) {
    last_mouse_pos_ = event->position();
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const double local_x = event->position().x() - offset;
    const double local_y = event->position().y() - offset;
    const DocumentCoord doc_pt = viewport_.viewport_to_doc({local_x, local_y});
    cursor_doc_ = doc_pt;

    if(gradient_&&event->button()==Qt::RightButton){cancel_gradient();return;}
    if(gradient_&&event->button()==Qt::LeftButton&&!space_pan_){
        if(event->modifiers().testFlag(Qt::ControlModifier)){
            auto* l=selected_layer_id_?doc_.find_layer(*selected_layer_id_):nullptr;
            if(!l||doc_.revision!=gradient_->revision){cancel_gradient();return;}
            // Hit-test once in screen space. The topmost filled path wins.
            const auto& paths=l->vector.paths;
            for(size_t i=paths.size();i>0;--i){
                const auto& path=paths[i-1];
                if(!path.fill)continue;
                auto outline=to_qpainter_path(path,l->common.transform,viewport_);
                outline.setFillRule(path.fill->rule==doc::FillRule::EvenOdd?Qt::OddEvenFill:Qt::WindingFill);
                if(!outline.contains(QPointF(local_x,local_y)))continue;
                gradient_->path=i-1;
                auto& stops=gradient_->stops;
                if(path.fill->linear_gradient&&path.fill->linear_gradient->stops.size()>=2)
                    stops=path.fill->linear_gradient->stops;
                else if(path.fill->radial_gradient&&path.fill->radial_gradient->stops.size()>=2)
                    stops=path.fill->radial_gradient->stops;
                else{
                    auto colour=path.fill->color,end=stops.back().color;
                    if(std::abs(colour.r-end.r)+std::abs(colour.g-end.g)+std::abs(colour.b-end.b)<.1f)
                        end=colour.r+colour.g+colour.b>1.5f?doc::ColorRgba{0,0,0,1}:doc::ColorRgba{1,1,1,1};
                    stops={{0,colour},{1,end}};
                }
                break;
            }
            if(!gradient_->path){
                QToolTip::showText(event->globalPosition().toPoint(),"Start inside a filled shape",this);
                return;
            }
        }
        gradient_->start=gradient_->end=doc_pt;update();return;
    }
    // Allow dragging the Develop Before/After split divider
    if (split_view_ && !live_develop_.is_identity() && event->button() == Qt::LeftButton) {
        const double cw = std::max(1.0, static_cast<double>(width() - static_cast<int>(offset)));
        const double split_x = split_ratio_ * cw;
        if (std::abs(local_x - split_x) < 10.0) {
            dragging_split_ = true;
            return;
        }
    }

    if (event->button() == Qt::MiddleButton || space_pan_ ||
        (event->button() == Qt::LeftButton && active_tool_ == ActiveTool::Hand)) {
        panning_ = true;
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }

    if (active_tool_>=ActiveTool::Lasso) {
        if(active_tool_==ActiveTool::Eyedropper){
            const auto colour=grab(QRect(event->position().toPoint(),QSize(1,1))).toImage().pixelColor(0,0);
            if(sampled)sampled(colour);
            return;
        }
        tracing_=true;
        stroke_.push_back(doc_pt);
        update();return;
    }
    if (active_tool_ == ActiveTool::Move) {
        auto ids=objects();
        start_box_=bounds();
        drag_start_doc_=doc_pt;
        preview_={};
        handle_=-1;
        if(!start_box_.empty()){
            auto points=handles();
            for(int i=0;i<9;++i){
                const auto& h=points[size_t(i)];
                if(std::hypot(h.x-doc_pt.x,h.y-doc_pt.y)*viewport_.zoom<7){handle_=i;return;}
            }
        }
        if (!(event->modifiers() & Qt::AltModifier)) {
            auto hit=pick_layer(doc_pt);
            if(event->modifiers() & (Qt::ShiftModifier|Qt::ControlModifier)){
                if(hit && !std::erase(ids,*hit)) ids.push_back(*hit);
                select_objects(ids);
                if(on_state_changed) on_state_changed();
                return;
            }
            if(!hit || std::find(ids.begin(),ids.end(),*hit)==ids.end())set_selected_layer(hit);
            if(on_state_changed) on_state_changed();
        }
        start_box_=bounds();
        if(!start_box_.empty())handle_=9;
    } else if (active_tool_ == ActiveTool::Brush || active_tool_ == ActiveTool::Eraser) {
        auto target = find_target_raster_layer();
        if (target && active_tool_ == ActiveTool::Brush) {
            const auto* layer=doc_.find_layer(*target);
            const auto& tr=layer->common.transform;
            if (target!=selected_layer_id_ || !layer->common.visible ||
                tr.tx!=0 || tr.ty!=0 || tr.a!=1 || tr.d!=1 || tr.b!=0 || tr.c!=0) target.reset();
        }
        if (!target && active_tool_ == ActiveTool::Brush) {
            doc::Layer paint;
            paint.common.name = "Paint";
            const auto id = paint.common.id;
            if (dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(paint)))) {
                target = id; set_selected_layer(id);
                if (on_state_changed) on_state_changed();
            }
        }
        if(!target){
            QToolTip::showText(event->globalPosition().toPoint(),"Select one visible, unlocked, untransformed raster layer before erasing.",this);
            return;
        }
        brush_settings_.kind = (active_tool_ == ActiveTool::Eraser) ? tools::BrushKind::Eraser
                                                                    : tools::BrushKind::SoftBrush;
        const tools::SelectionMask* sel_ptr = selection_.has_value() ? &(*selection_) : nullptr;
        if (brush_engine_.begin_stroke(doc_, *target, brush_settings_, sel_ptr)) {
            (void)brush_engine_.add_sample(doc_, tools::PointerSample{doc_pt, 1.0f, 0.0});
            update();
        }
    } else if (active_tool_ == ActiveTool::CloneStamp || active_tool_ == ActiveTool::Heal) {
        if ((event->modifiers() & Qt::AltModifier) != 0 || !retouch_source_.has_value()) {
            retouch_source_ = doc_pt;
            update();
            return;
        }
        const auto target = find_target_raster_layer();
        if(!target){
            QToolTip::showText(event->globalPosition().toPoint(),"Select one visible, unlocked, untransformed raster layer.",this);
            return;
        }
        tools::RetouchSettings rcfg;
        rcfg.radius = std::max(2.0, brush_settings_.size_px * 0.5);
        rcfg.hardness = brush_settings_.hardness;
        rcfg.opacity = brush_settings_.opacity;
        if (active_tool_ == ActiveTool::CloneStamp) {
            (void)tools::CloneStampTool::apply_stamp(doc_, dispatcher_, *target,
                                                     retouch_source_->x, retouch_source_->y,
                                                     doc_pt.x, doc_pt.y, rcfg);
        } else {
            (void)tools::HealingBrushTool::apply_heal(doc_, dispatcher_, *target,
                                                      retouch_source_->x, retouch_source_->y,
                                                      doc_pt.x, doc_pt.y, rcfg);
        }
        if (on_state_changed) on_state_changed();
        update();
    } else if (active_tool_ == ActiveTool::SelectRect ||
               active_tool_ == ActiveTool::SelectEllipse) {
        selecting_ = true;
        selecting_ellipse_ = (active_tool_ == ActiveTool::SelectEllipse);
        drag_start_doc_ = doc_pt;
        drag_preview_rect_ = Rect2d{};
    } else if (active_tool_ == ActiveTool::MagicWand) {
        const auto target = find_target_raster_layer();
        if(!target){
            QToolTip::showText(event->globalPosition().toPoint(),"Select one visible, unlocked, untransformed raster layer.",this);
            return;
        }
        if (const auto* l = doc_.find_layer(*target)) {
            const int32_t dw = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.width));
            const int32_t dh = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.height));
            tools::SelectionMask mask(dw, dh);
            mask.select_magic_wand(l->raster.tiles,
                                   static_cast<int32_t>(std::lround(doc_pt.x)),
                                   static_cast<int32_t>(std::lround(doc_pt.y)), 32, true,
                                   tools::SelectionOp::Replace);
            selection_ = std::move(mask);
            update();
        }
    } else if (active_tool_ == ActiveTool::Pen) {
        auto& nodes=pen_preview_.nodes;
        if (nodes.size()>=3 && std::hypot(doc_pt.x-nodes.front().anchor.x,doc_pt.y-nodes.front().anchor.y)*viewport_.zoom<=9) {
            finish_pen_path(true);return;
        }
        tools::BezierNode n;
        n.anchor=(event->modifiers()&Qt::AltModifier)?doc_pt:canvas::snap_point(doc_,doc_pt,viewport_.zoom,snap_cfg_).point;
        if (!nodes.empty() && (event->modifiers()&Qt::ShiftModifier)) n.anchor=angle_lock(nodes.back().anchor,n.anchor);
        nodes.push_back(n);
        node_last_doc_=doc_pt;
        pen_drag_=pen_active_=true;
        update();
    } else if (active_tool_ == ActiveTool::NodeEdit) {
        if (const auto vid = find_target_vector_layer()) {
            if (const auto* vl = doc_.find_layer(*vid); vl && !vl->vector.paths.empty()) {
                auto range=active_range(*vl);
                if (!range || !vl->common.visible || !vl->common.transform.invert()) return;
                const auto ed=tools::read_contour(vl->vector.paths[path_index_],*range);
                if (!chosen_.empty() && *chosen_.rbegin()>=ed.nodes.size()) chosen_.clear();
                auto map=[&](DocumentCoord pt){
                    return viewport_.doc_to_viewport(vl->common.transform.map_point(pt.x,pt.y));
                };
                auto pointer=viewport_.doc_to_viewport(doc_pt);
                double nearest=10.;
                dragging_node_idx_.reset();
                if(vl->common.lock_flags)return;
                for(size_t i=0;i<ed.nodes.size();++i){
                    auto hit=[&](DocumentCoord point,int part){
                        auto view=map(point);
                        auto distance=std::hypot(pointer.x-view.x,pointer.y-view.y);
                        if(distance<nearest){
                            nearest=distance;
                            dragging_node_idx_=i;
                            node_part_=part;
                        }
                    };
                    hit(ed.nodes[i].anchor,0);
                    if(ed.nodes[i].handle_in)hit(*ed.nodes[i].handle_in,1);
                    if(ed.nodes[i].handle_out)hit(*ed.nodes[i].handle_out,2);
                }
                bool extend=event->modifiers()&Qt::ShiftModifier;
                if (dragging_node_idx_) {
                    auto i=*dragging_node_idx_;
                    if (extend && !node_part_ && chosen_.erase(i)) {
                        dragging_node_idx_.reset();update();return;
                    }
                    if (!extend && !chosen_.count(i)) chosen_.clear();
                    chosen_.insert(i);
                    node_preview_=node_start_=ed;
                    node_layer_=*vid;
                    drag_revision_=doc_.revision;
                    node_changed_=false;
                    node_last_doc_=doc_pt;
                } else if (!extend) chosen_.clear();
                update();
            }
        }
    } else if (active_tool_ == ActiveTool::Shape) {
        drawing_shape_ = true;
        drag_start_doc_ = doc_pt;
        drag_preview_rect_ = Rect2d{};
    } else if (active_tool_ == ActiveTool::Text) {
        if (on_add_text && doc_pt.x>=0 && doc_pt.y>=0 &&
            doc_pt.x<doc_.pixel_dimensions.width && doc_pt.y<doc_.pixel_dimensions.height)
            on_add_text(doc_pt,(event->modifiers()&Qt::AltModifier)?std::nullopt:pick_layer(doc_pt));
    } else if (active_tool_ == ActiveTool::Crop) {
        cropping_ = true;
        crop_start_doc_ = doc_pt;
    } else if (active_tool_ == ActiveTool::Zoom) {
        const bool out = (event->modifiers() & Qt::AltModifier) != 0;
        zoom_at(viewport_.zoom * (out ? 0.8 : 1.25), event->position());
    }
}

void CanvasViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const double local_x = event->position().x() - offset;
    const double local_y = event->position().y() - offset;
    const DocumentCoord doc_pt = viewport_.viewport_to_doc({local_x, local_y});
    cursor_doc_ = doc_pt;
    if (on_cursor_moved) on_cursor_moved(doc_pt);

    if(gradient_&&gradient_->start&&!panning_){
        move_gradient(doc_pt,event->modifiers().testFlag(Qt::ShiftModifier));return;
    }
    if(tracing_ && !panning_) {
        if(active_tool_!=ActiveTool::PolygonLasso && active_tool_!=ActiveTool::Line &&
           active_tool_!=ActiveTool::Dimension && !stroke_.empty() &&
           std::hypot(doc_pt.x-stroke_.back().x,doc_pt.y-stroke_.back().y)*viewport_.zoom>2)
            stroke_.push_back(doc_pt);
        update();return;
    }
    if(handle_>=0) {drag_objects(doc_pt,event->modifiers() & Qt::ShiftModifier);return;}
    if (dragging_split_) {
        const double cw = std::max(1.0, static_cast<double>(width() - static_cast<int>(offset)));
        split_ratio_ = std::clamp(local_x / cw, 0.05, 0.95);
        update();
        return;
    }
    if (panning_) {
        const QPointF delta = event->position() - last_mouse_pos_;
        fitting_ = false;
        viewport_.pan.x -= delta.x() / viewport_.zoom;
        viewport_.pan.y -= delta.y() / viewport_.zoom;
        last_mouse_pos_ = event->position();
        update();
        return;
    }
    if (brush_engine_.is_stroking()) {
        (void)brush_engine_.add_sample(doc_, tools::PointerSample{doc_pt, 1.0f, 0.0});
        update();
    } else if (selecting_ || drawing_shape_) {
        drag_preview_rect_ = normalize_rect(drag_start_doc_, doc_pt,event->modifiers().testFlag(Qt::ShiftModifier));
        update();
    } else if (dragging_node_idx_.has_value()) {
        drag_node(doc_pt,event->modifiers());
    } else if (pen_drag_ && pen_active_) {
        auto& n=pen_preview_.nodes.back();
        if (std::hypot(doc_pt.x-node_last_doc_.x,doc_pt.y-node_last_doc_.y)*viewport_.zoom>=3.) {
            auto tip=(event->modifiers()&Qt::ShiftModifier)?angle_lock(n.anchor,doc_pt):doc_pt;
            n.handle_out=tip;
            n.handle_in=DocumentCoord{2*n.anchor.x-tip.x,2*n.anchor.y-tip.y};
        } else { n.handle_in.reset();n.handle_out.reset(); }
        update();
    } else if (transform_tool_.is_active()) {
        const bool constrain = (event->modifiers() & Qt::ShiftModifier) != 0;
        if (auto res = transform_tool_.update(doc_, dispatcher_, doc_pt, viewport_.zoom, snap_cfg_,
                                              constrain)) {
            last_snap_ = res.value();
            if (on_state_changed) on_state_changed();
            update();
        }
    } else if (cropping_) {
        Rect2d rect{crop_start_doc_.x, crop_start_doc_.y,
                          doc_pt.x - crop_start_doc_.x, doc_pt.y - crop_start_doc_.y};
        if(crop_ratio>0){
            const auto width=std::max(std::abs(rect.w),std::abs(rect.h)*crop_ratio);
            rect.w=std::copysign(width,rect.w);
            rect.h=std::copysign(width/crop_ratio,rect.h);
        }
        last_snap_ = crop_tool_.set_rect(doc_, rect, viewport_.zoom, snap_cfg_);
        update();
    } else if (local_brush() || pen_active_ || active_tool_ == ActiveTool::Brush ||
               active_tool_ == ActiveTool::Eraser || active_tool_ == ActiveTool::CloneStamp ||
               active_tool_ == ActiveTool::Heal) {
        update();
    }
}

void CanvasViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const DocumentCoord doc_pt =
        viewport_.viewport_to_doc({event->position().x() - offset, event->position().y() - offset});

    if (event->button()==Qt::MiddleButton) {panning_=false;return;}
    if (event->button()!=Qt::LeftButton) return;
    if(gradient_&&gradient_->start){
        move_gradient(doc_pt,event->modifiers().testFlag(Qt::ShiftModifier));
        auto* layer=selected_layer_id_?doc_.find_layer(*selected_layer_id_):nullptr;
        if(layer){
            auto next=layer->snapshot();
            if(apply_gradient(next)){
                auto commit=std::move(gradient_->commit);
                cancel_gradient();commit(next);return;
            }
        }
        cancel_gradient();return;
    }
    if (pen_drag_) {pen_drag_=false;update();return;}
    if(tracing_ && event->button()==Qt::LeftButton){
        if(active_tool_!=ActiveTool::PolygonLasso){stroke_.push_back(doc_pt);finish_stroke();}
        return;
    }
    if(handle_>=0) {
        if(std::hypot(doc_pt.x-drag_start_doc_.x,doc_pt.y-drag_start_doc_.y)*viewport_.zoom>2){
            drag_objects(doc_pt,event->modifiers() & Qt::ShiftModifier);
            handle_=-1;
            transform_objects(preview_);
        }
        handle_=-1; preview_={}; last_snap_={}; update();return;
    }
    dragging_split_ = false;
    if (dragging_node_idx_.has_value()) {
        dragging_node_idx_.reset();
        if(node_changed_ && doc_.revision==drag_revision_ && find_target_vector_layer()==node_layer_)
            commit_nodes(node_preview_);
        node_changed_=false;
        if (on_state_changed) on_state_changed();
        update();
    }
    if (brush_engine_.is_stroking()) {
        (void)brush_engine_.end_stroke(doc_, dispatcher_);
        if (on_state_changed) on_state_changed();
        update();
    }
    if (selecting_) {
        const Rect2d r = normalize_rect(drag_start_doc_, doc_pt,event->modifiers().testFlag(Qt::ShiftModifier));
        selecting_ = false;
        drag_preview_rect_ = Rect2d{};
        if (r.w >= 1.0 && r.h >= 1.0) {
            const int32_t dw = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.width));
            const int32_t dh = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.height));
            tools::SelectionMask mask(dw, dh);
            if (selecting_ellipse_) mask.select_ellipse(r, tools::SelectionOp::Replace);
            else mask.select_rect(r, tools::SelectionOp::Replace);
            selection_ = std::move(mask);
        } else {
            selection_.reset();
        }
        update();
    }
    if (drawing_shape_) {
        const Rect2d r = normalize_rect(drag_start_doc_, doc_pt,event->modifiers().testFlag(Qt::ShiftModifier));
        drawing_shape_ = false;
        drag_preview_rect_ = Rect2d{};
        if (r.w >= 2.0 && r.h >= 2.0) {
            const char* names[]={"Rectangle","Rounded Rect","Ellipse","Polygon","Star"};
            commit_vector_layer(shape_path(r),names[int(shape_kind_)]);
        }
        update();
    }

    panning_ = false;
    cropping_ = false;
    transform_tool_.end();
}

void CanvasViewportWidget::mouseDoubleClickEvent(QMouseEvent*) {
    if(tracing_ && active_tool_==ActiveTool::PolygonLasso){finish_stroke();return;}
    if ((active_tool_==ActiveTool::Move||active_tool_==ActiveTool::Text) && selected_layer_id_ && on_edit_text) {
        handle_=-1;
        transform_tool_.end();
        on_edit_text(*selected_layer_id_);
        return;
    }
    if (active_tool_ == ActiveTool::Pen && pen_active_) {
        finish_pen_path();
    }
}

void CanvasViewportWidget::wheelEvent(QWheelEvent* event) {
    const auto pixels=event->pixelDelta();
    if (!pixels.isNull() && !(event->modifiers()&Qt::ControlModifier)) {
        fitting_=false;
        viewport_.pan.x-=pixels.x()/viewport_.zoom;
        viewport_.pan.y-=pixels.y()/viewport_.zoom;
        update();return;
    }
    double steps=pixels.isNull()?event->angleDelta().y()/120.:pixels.y()/80.;
    if (steps==0.) return;
    const double factor=std::pow(1.15,std::clamp(steps,-8.,8.));
    zoom_at(viewport_.zoom * factor, event->position());
}

void CanvasViewportWidget::keyPressEvent(QKeyEvent* event) {
    const int key=event->key();
    if(gradient_&&key==Qt::Key_Escape){cancel_gradient();return;}
    if (pen_active_ && key==Qt::Key_Backspace) {
        pen_drag_=false;
        pen_preview_.nodes.pop_back();
        if (pen_preview_.nodes.empty()) cancel_pen_path();
        update();return;
    }
    if (active_tool_==ActiveTool::NodeEdit) {
        if (key==Qt::Key_Escape) {
            if (!dragging_node_idx_) chosen_.clear();
            dragging_node_idx_.reset();node_changed_=false;update();return;
        }
        if (key==Qt::Key_Delete || key==Qt::Key_Backspace) return edit_nodes(NodeAction::Remove);
        if (key==Qt::Key_Insert) return edit_nodes(NodeAction::Split);
        if (key==Qt::Key_Return || key==Qt::Key_Enter) return edit_nodes(NodeAction::Position);
    }
    if((active_tool_==ActiveTool::Move || active_tool_==ActiveTool::NodeEdit) && event->key()>=Qt::Key_Left && event->key()<=Qt::Key_Down){
        const double step=(event->modifiers()&Qt::ShiftModifier)?10.:(event->modifiers()&Qt::AltModifier)?.1:1.;
        if (active_tool_==ActiveTool::NodeEdit) return edit_nodes(NodeAction::Nudge,
            step*((key==Qt::Key_Right)-(key==Qt::Key_Left)),step*((key==Qt::Key_Down)-(key==Qt::Key_Up)));
        transform_objects(Transform2d::translate(step*((event->key()==Qt::Key_Right)-(event->key()==Qt::Key_Left)),
            step*((event->key()==Qt::Key_Down)-(event->key()==Qt::Key_Up))));
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if(active_tool_==ActiveTool::Crop){
            if(!crop_tool_.has_rect())QToolTip::showText(mapToGlobal(rect().center()),"Drag across the page to choose a crop.",this);
            else if(auto r=crop_tool_.apply(doc_,dispatcher_);r){
                fit_page();if(on_state_changed)on_state_changed();
            }else QToolTip::showText(mapToGlobal(rect().center()),QString::fromStdString(r.error().message),this);
            update();return;
        }
        if(tracing_){finish_stroke();return;}
        if (pen_active_) {
            finish_pen_path(event->modifiers()&Qt::ShiftModifier);
            return;
        }
    } else if (event->key() == Qt::Key_Escape) {
        if(active_tool_==ActiveTool::Crop){cropping_=false;crop_tool_.clear();update();return;}
        if (pen_active_) {
            cancel_pen_path();
            return;
        }
        tracing_=false;stroke_.clear();handle_=-1; preview_={}; clear_selection();
        return;
    } else if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_pan_ = true;
        return;
    } else if (event->key() == Qt::Key_BracketLeft) {
        set_brush_size(brush_settings_.size_px - 4.0);
        return;
    } else if (event->key() == Qt::Key_BracketRight) {
        set_brush_size(brush_settings_.size_px + 4.0);
        return;
    }
    QWidget::keyPressEvent(event);
}

void CanvasViewportWidget::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_pan_ = false;
        panning_ = false;
        return;
    }
    QWidget::keyReleaseEvent(event);
}

} // namespace omega::ui
