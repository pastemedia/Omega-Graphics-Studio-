// SPDX-License-Identifier: GPL-3.0-or-later
#include "canvas_viewport_widget.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/render/qpainter_backend.hpp"

#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace omega::ui {

namespace {
constexpr int kRulerSize = 22;

Rect2d normalize_rect(DocumentCoord a, DocumentCoord b) noexcept {
    const double x = std::min(a.x, b.x);
    const double y = std::min(a.y, b.y);
    return Rect2d{x, y, std::abs(b.x - a.x), std::abs(b.y - a.y)};
}
} // namespace

CanvasViewportWidget::CanvasViewportWidget(doc::Document& doc,
                                           history::CommandDispatcher& dispatcher,
                                           QWidget* parent)
    : QWidget(parent), doc_(doc), dispatcher_(dispatcher) {
    setMinimumSize(640, 480);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    brush_settings_.size_px = 18.0;
    brush_settings_.hardness = 0.65;
    brush_settings_.color = doc::ColorRgba{0.10f, 0.45f, 0.90f, 1.0f};
}

void CanvasViewportWidget::set_active_tool(ActiveTool tool) {
    active_tool_ = tool;
    if (tool != ActiveTool::Crop) {
        crop_tool_.clear();
    }
    selecting_ = false;
    drawing_vector_ = false;
    drag_preview_rect_ = Rect2d{};
    update();
}

void CanvasViewportWidget::set_selected_layer(std::optional<Uuid> layer_id) {
    selected_layer_id_ = std::move(layer_id);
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

void CanvasViewportWidget::set_zoom(double zoom) {
    viewport_.zoom = std::clamp(zoom, 0.05, 32.0);
    if (on_state_changed) on_state_changed();
    update();
}

void CanvasViewportWidget::reset_view() {
    viewport_.pan = DocumentCoord{0.0, 0.0};
    viewport_.zoom = 1.0;
    viewport_.rotation_rad = 0.0;
    if (on_state_changed) on_state_changed();
    update();
}

void CanvasViewportWidget::set_brush_size(double px) {
    brush_settings_.size_px = std::clamp(px, 1.0, 512.0);
}

void CanvasViewportWidget::set_brush_color(doc::ColorRgba color) {
    brush_settings_.color = color;
}

void CanvasViewportWidget::set_soft_proof(bool on) {
    soft_proof_ = on;
    update();
}

void CanvasViewportWidget::set_gamut_warning(bool on) {
    gamut_warning_ = on;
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

std::optional<Uuid> CanvasViewportWidget::find_target_raster_layer() const noexcept {
    if (selected_layer_id_.has_value()) {
        if (const auto* l = doc_.find_layer(*selected_layer_id_);
            l && l->common.kind == doc::LayerKind::Raster) {
            return *selected_layer_id_;
        }
    }
    for (auto it = doc_.root_layer_ids.rbegin(); it != doc_.root_layer_ids.rend(); ++it) {
        if (const auto* l = doc_.find_layer(*it); l && l->common.kind == doc::LayerKind::Raster) {
            return *it;
        }
    }
    return std::nullopt;
}

void CanvasViewportWidget::paintEvent(QPaintEvent*) {
    viewport_.device_pixel_ratio = devicePixelRatioF();
    const int offset = show_rulers_ ? kRulerSize : 0;
    const int cw = std::max(1, width() - offset);
    const int ch = std::max(1, height() - offset);

    render::RenderSurface surface(cw, ch);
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
    p.fillRect(rect(), QColor(36, 40, 48));

    if (comp.render(doc_, req, backend, surface, shaper_, doc::ColorRgba{0.18f, 0.20f, 0.24f, 1.0f})) {
        QImage img(surface.rgba8.data(), surface.width, surface.height, surface.width * 4,
                   QImage::Format_RGBA8888_Premultiplied);
        p.drawImage(offset, offset, img);
    }

    // Artboard outlines
    p.save();
    p.translate(offset, offset);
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

    // Active selection overlay
    if (selection_.has_value() && !selection_->is_empty()) {
        const Rect2d sb = selection_->bounds();
        const ViewportCoord tl = viewport_.doc_to_viewport({sb.x, sb.y});
        const ViewportCoord br = viewport_.doc_to_viewport({sb.right(), sb.bottom()});
        p.setPen(QPen(QColor(255, 255, 255, 220), 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
    }

    // Live drag preview for SelectRect / Vector
    if ((selecting_ || drawing_vector_) && drag_preview_rect_.w > 0.0 && drag_preview_rect_.h > 0.0) {
        const ViewportCoord tl = viewport_.doc_to_viewport({drag_preview_rect_.x, drag_preview_rect_.y});
        const ViewportCoord br =
            viewport_.doc_to_viewport({drag_preview_rect_.right(), drag_preview_rect_.bottom()});
        if (selecting_) {
            p.setPen(QPen(QColor(120, 220, 255), 1.2, Qt::DashLine));
            p.setBrush(QColor(80, 180, 255, 30));
        } else {
            p.setPen(QPen(QColor(255, 110, 90), 1.5));
            p.setBrush(QColor(255, 110, 90, 45));
        }
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
    }

    // Crop overlay
    if (crop_tool_.has_rect()) {
        const auto& cr = crop_tool_.rect();
        const ViewportCoord tl = viewport_.doc_to_viewport({cr.x, cr.y});
        const ViewportCoord br = viewport_.doc_to_viewport({cr.right(), cr.bottom()});
        p.setPen(QPen(QColor(255, 200, 50), 1.5));
        p.setBrush(QColor(255, 200, 50, 35));
        p.drawRect(QRectF(QPointF(tl.x, tl.y), QPointF(br.x, br.y)));
    }
    p.restore();

    // Rulers
    if (show_rulers_) {
        p.fillRect(0, 0, width(), kRulerSize, QColor(42, 46, 54));
        p.fillRect(0, 0, kRulerSize, height(), QColor(42, 46, 54));
        p.setPen(QColor(190, 196, 208));
        const double step_px = (viewport_.zoom < 0.5) ? 100.0 : 50.0;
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

void CanvasViewportWidget::mousePressEvent(QMouseEvent* event) {
    last_mouse_pos_ = event->position();
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const DocumentCoord doc_pt =
        viewport_.viewport_to_doc({event->position().x() - offset, event->position().y() - offset});

    if (event->button() == Qt::MiddleButton) {
        panning_ = true;
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }

    if (active_tool_ == ActiveTool::Move && selected_layer_id_.has_value()) {
        (void)transform_tool_.begin(doc_, *selected_layer_id_, doc_pt, tools::TransformMode::Move);
    } else if (active_tool_ == ActiveTool::Brush || active_tool_ == ActiveTool::Eraser) {
        const auto target = find_target_raster_layer();
        if (!target.has_value()) return;
        brush_settings_.kind =
            (active_tool_ == ActiveTool::Eraser) ? tools::BrushKind::Eraser : tools::BrushKind::SoftBrush;
        const tools::SelectionMask* sel_ptr = selection_.has_value() ? &(*selection_) : nullptr;
        if (brush_engine_.begin_stroke(doc_, *target, brush_settings_, sel_ptr)) {
            (void)brush_engine_.add_sample(doc_, tools::PointerSample{doc_pt, 1.0f, 0.0});
            update();
        }
    } else if (active_tool_ == ActiveTool::SelectRect) {
        selecting_ = true;
        drag_start_doc_ = doc_pt;
        drag_preview_rect_ = Rect2d{};
    } else if (active_tool_ == ActiveTool::Vector) {
        drawing_vector_ = true;
        drag_start_doc_ = doc_pt;
        drag_preview_rect_ = Rect2d{};
    } else if (active_tool_ == ActiveTool::Text) {
        doc::Layer tl;
        tl.common.name = "Text Layer";
        tl.common.kind = doc::LayerKind::Text;
        tl.text.text_utf8 = "Omega";
        tl.text.font_path = typo::TextShaper::find_default_system_font();
        tl.text.font_size_px = 32.0;
        tl.text.origin_x = doc_pt.x;
        tl.text.origin_y = doc_pt.y;
        const Uuid id = tl.common.id;
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(tl)));
        selected_layer_id_ = id;
        if (on_state_changed) on_state_changed();
        update();
    } else if (active_tool_ == ActiveTool::Crop) {
        cropping_ = true;
        crop_start_doc_ = doc_pt;
    } else if (active_tool_ == ActiveTool::Zoom) {
        const bool out = (event->modifiers() & Qt::AltModifier) != 0;
        set_zoom(viewport_.zoom * (out ? 0.8 : 1.25));
    }
}

void CanvasViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const DocumentCoord doc_pt =
        viewport_.viewport_to_doc({event->position().x() - offset, event->position().y() - offset});

    if (panning_) {
        const QPointF delta = event->position() - last_mouse_pos_;
        viewport_.pan.x -= delta.x() / viewport_.zoom;
        viewport_.pan.y -= delta.y() / viewport_.zoom;
        last_mouse_pos_ = event->position();
        update();
        return;
    }
    if (brush_engine_.is_stroking()) {
        (void)brush_engine_.add_sample(doc_, tools::PointerSample{doc_pt, 1.0f, 0.0});
        update();
    } else if (selecting_ || drawing_vector_) {
        drag_preview_rect_ = normalize_rect(drag_start_doc_, doc_pt);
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
        const Rect2d rect{crop_start_doc_.x, crop_start_doc_.y,
                          doc_pt.x - crop_start_doc_.x, doc_pt.y - crop_start_doc_.y};
        last_snap_ = crop_tool_.set_rect(doc_, rect, viewport_.zoom, snap_cfg_);
        update();
    }
}

void CanvasViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    const double offset = show_rulers_ ? static_cast<double>(kRulerSize) : 0.0;
    const DocumentCoord doc_pt =
        viewport_.viewport_to_doc({event->position().x() - offset, event->position().y() - offset});

    if (brush_engine_.is_stroking()) {
        (void)brush_engine_.end_stroke(doc_, dispatcher_);
        if (on_state_changed) on_state_changed();
        update();
    }
    if (selecting_) {
        const Rect2d r = normalize_rect(drag_start_doc_, doc_pt);
        selecting_ = false;
        drag_preview_rect_ = Rect2d{};
        if (r.w >= 1.0 && r.h >= 1.0) {
            const int32_t dw = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.width));
            const int32_t dh = static_cast<int32_t>(std::max<int64_t>(1, doc_.pixel_dimensions.height));
            tools::SelectionMask mask(dw, dh);
            mask.select_rect(r, tools::SelectionOp::Replace);
            selection_ = std::move(mask);
        } else {
            selection_.reset();
        }
        update();
    }
    if (drawing_vector_) {
        const Rect2d r = normalize_rect(drag_start_doc_, doc_pt);
        drawing_vector_ = false;
        drag_preview_rect_ = Rect2d{};
        if (r.w >= 2.0 && r.h >= 2.0) {
            doc::Layer vl;
            vl.common.name = "Vector Shape";
            vl.common.kind = doc::LayerKind::Vector;
            doc::VectorPath vp;
            vp.move_to(r.x, r.y);
            vp.line_to(r.right(), r.y);
            vp.line_to(r.right(), r.bottom());
            vp.line_to(r.x, r.bottom());
            vp.close();
            vp.fill = doc::FillStyle{{0.90f, 0.30f, 0.24f, 1.0f}, doc::FillRule::NonZero};
            vp.stroke = doc::StrokeStyle{{0.12f, 0.14f, 0.18f, 1.0f}, 1.5};
            vl.vector.paths.push_back(std::move(vp));
            const Uuid id = vl.common.id;
            (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(vl)));
            selected_layer_id_ = id;
            if (on_state_changed) on_state_changed();
        }
        update();
    }

    panning_ = false;
    cropping_ = false;
    transform_tool_.end();
}

void CanvasViewportWidget::wheelEvent(QWheelEvent* event) {
    const double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
    set_zoom(viewport_.zoom * factor);
}

} // namespace omega::ui
