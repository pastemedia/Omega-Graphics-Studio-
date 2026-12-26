// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas_viewport_widget.hpp"
#include <QToolTip>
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

void CanvasViewportWidget::set_active_tool(ActiveTool tool) {
    if (active_tool_ == ActiveTool::Pen && tool != ActiveTool::Pen && pen_active_) {
        cancel_pen_path();
    }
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

void CanvasViewportWidget::finish_pen_path() {
    if (!pen_active_) return;
    pen_active_ = false;
    if (pen_preview_.nodes.size() >= 2) {
        pen_tool_.close();
        doc::VectorPath vp = tools::to_vector_path(pen_tool_.finish());
        commit_vector_layer(std::move(vp), "Pen Path");
    } else {
        (void)pen_tool_.finish();
    }
    pen_preview_ = tools::EditableBezierPath{};
    update();
}

void CanvasViewportWidget::cancel_pen_path() {
    if (!pen_active_) return;
    pen_active_ = false;
    (void)pen_tool_.finish();
    pen_preview_ = tools::EditableBezierPath{};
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
    for (auto it = doc_.root_layer_ids.rbegin(); it != doc_.root_layer_ids.rend(); ++it) {
        if (const auto* l = doc_.find_layer(*it);
            l && (l->common.kind == doc::LayerKind::Vector ||
                  l->common.kind == doc::LayerKind::Shape)) {
            return *it;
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
    path.fill = doc::FillStyle{shape_fill_, doc::FillRule::NonZero};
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
    const bool rendered = comp.render(background?*background:doc_, req, backend, base_surface, shaper_,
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

    if(active_tool_==ActiveTool::Move) overlay(p);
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
        QPainterPath qp;
        const auto p0 = viewport_.doc_to_viewport(pen_preview_.nodes.front().anchor);
        qp.moveTo(p0.x, p0.y);
        for (std::size_t i = 1; i < pen_preview_.nodes.size(); ++i) {
            const auto pi = viewport_.doc_to_viewport(pen_preview_.nodes[i].anchor);
            qp.lineTo(pi.x, pi.y);
        }
        const auto cur = viewport_.doc_to_viewport(cursor_doc_);
        qp.lineTo(cur.x, cur.y);
        p.drawPath(qp);
        p.setBrush(Qt::white);
        for (const auto& node : pen_preview_.nodes) {
            const auto np = viewport_.doc_to_viewport(node.anchor);
            p.drawRect(QRectF(np.x - 3.5, np.y - 3.5, 7.0, 7.0));
        }
    }

    // Node Edit anchor overlay for selected Vector layer
    if (active_tool_ == ActiveTool::NodeEdit) {
        if (const auto vid = find_target_vector_layer()) {
            if (const auto* vl = doc_.find_layer(*vid); vl && !vl->vector.paths.empty()) {
                const auto& vp = dragging_node_idx_&&node_layer_==*vid?node_preview_:vl->vector.paths.front();
                p.setPen(QPen(QColor(96, 165, 250), 1.2));
                p.setBrush(Qt::NoBrush);
                p.drawPath(to_qpainter_path(vp, vl->common.transform, viewport_));
                const auto ed = tools::from_vector_path(vp);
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
                    p.setBrush((dragging_node_idx_ && *dragging_node_idx_ == i)
                                   ? QColor(250, 204, 21)
                                   : Qt::white);
                    p.drawRect(QRectF(np.x - 4.0, np.y - 4.0, 8.0, 8.0));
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
        if (!pen_active_) {
            pen_tool_.begin();
            pen_preview_ = tools::EditableBezierPath{};
            pen_active_ = true;
        }
        pen_tool_.add_anchor(doc_pt, std::nullopt, tools::HandleMode::Cusp);
        tools::BezierNode n;
        n.anchor = doc_pt;
        pen_preview_.nodes.push_back(n);
        update();
    } else if (active_tool_ == ActiveTool::NodeEdit) {
        if (const auto vid = find_target_vector_layer()) {
            if (const auto* vl = doc_.find_layer(*vid); vl && !vl->vector.paths.empty()) {
                const auto ed = tools::from_vector_path(vl->vector.paths.front());
                const auto inv_xform = vl->common.transform.invert();
                const DocumentCoord local_pt =
                    inv_xform ? inv_xform->map_point(doc_pt.x, doc_pt.y) : doc_pt;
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
                if(dragging_node_idx_){
                    node_preview_=vl->vector.paths.front();
                    node_layer_=*vid;
                    node_changed_=false;
                }
                node_last_doc_ = local_pt;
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
        if (const auto vid = find_target_vector_layer()) {
            if (auto* vl = doc_.find_layer(*vid); vl && !vl->vector.paths.empty()) {
                const auto inv_xform = vl->common.transform.invert();
                const DocumentCoord local_pt =
                    inv_xform ? inv_xform->map_point(doc_pt.x, doc_pt.y) : doc_pt;
                if(*vid!=node_layer_||vl->common.lock_flags)return;
                auto ed=tools::from_vector_path(node_preview_);
                auto idx=*dragging_node_idx_;
                if(idx>=ed.nodes.size())return;
                if(node_part_==1)tools::NodeEditor::move_handle_in(ed,idx,local_pt);
                else if(node_part_==2)tools::NodeEditor::move_handle_out(ed,idx,local_pt);
                else tools::NodeEditor::move_anchor(ed,idx,local_pt.x-node_last_doc_.x,local_pt.y-node_last_doc_.y);
                node_preview_=tools::to_vector_path(ed);
                node_changed_=true;
                node_last_doc_=local_pt;
                update();
            }
        }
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
        if(node_changed_&&on_curve)on_curve(node_layer_,std::move(node_preview_));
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
    const double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
    zoom_at(viewport_.zoom * factor, event->position());
}

void CanvasViewportWidget::keyPressEvent(QKeyEvent* event) {
    if(active_tool_==ActiveTool::Move && event->key()>=Qt::Key_Left && event->key()<=Qt::Key_Down){
        const double step=(event->modifiers()&Qt::ShiftModifier)?10.:1.;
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
            finish_pen_path();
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
