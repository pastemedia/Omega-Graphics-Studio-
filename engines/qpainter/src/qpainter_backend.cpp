// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/render/qpainter_backend.hpp"

#include <QPainterPath>
#include <QTransform>

#include <algorithm>
#include <cstring>

namespace omega::render {

namespace {
QColor to_qcolor(doc::ColorRgba c, float opacity = 1.0f) {
    QColor out;
    out.setRgbF(std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f),
                std::clamp(c.b, 0.0f, 1.0f), std::clamp(c.a * opacity, 0.0f, 1.0f));
    return out;
}

QTransform to_qtransform(const Transform2d& t) {
    return QTransform(t.a, t.c, t.b, t.d, t.tx, t.ty);
}

QPainterPath to_qpath(const doc::VectorPath& vp) {
    QPainterPath qp;
    for (const auto& s : vp.segments) {
        switch (s.cmd) {
        case doc::PathCmd::MoveTo:
            qp.moveTo(s.x1, s.y1);
            break;
        case doc::PathCmd::LineTo:
            qp.lineTo(s.x1, s.y1);
            break;
        case doc::PathCmd::CubicTo:
            qp.cubicTo(s.x1, s.y1, s.x2, s.y2, s.x3, s.y3);
            break;
        case doc::PathCmd::Close:
            qp.closeSubpath();
            break;
        }
    }
    return qp;
}

QPainter::CompositionMode to_comp_mode(doc::BlendMode m) {
    switch (m) {
    case doc::BlendMode::Normal:
        return QPainter::CompositionMode_SourceOver;
    case doc::BlendMode::Multiply:
        return QPainter::CompositionMode_Multiply;
    case doc::BlendMode::Screen:
        return QPainter::CompositionMode_Screen;
    case doc::BlendMode::Overlay:
        return QPainter::CompositionMode_Overlay;
    }
    return QPainter::CompositionMode_SourceOver;
}
} // namespace

QPainterRenderBackend::QPainterRenderBackend() = default;
QPainterRenderBackend::~QPainterRenderBackend() = default;

void QPainterRenderBackend::begin_frame(RenderSurface& target, doc::ColorRgba clear_color) {
    target_ = &target;
    backing_ = QImage(target.width, target.height, QImage::Format_RGBA8888_Premultiplied);
    backing_.fill(to_qcolor(clear_color));
    painter_ = std::make_unique<QPainter>(&backing_);
    painter_->setRenderHint(QPainter::Antialiasing, true);
    painter_->setRenderHint(QPainter::SmoothPixmapTransform, true);
}

void QPainterRenderBackend::draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                                             float opacity, doc::BlendMode mode) {
    if (!painter_ || !tile.premul_rgba8) {
        return;
    }
    QImage img(tile.premul_rgba8, tile.width, tile.height, tile.width * 4,
               QImage::Format_RGBA8888_Premultiplied);
    painter_->save();
    painter_->setTransform(to_qtransform(xform), true);
    painter_->setOpacity(std::clamp(opacity, 0.0f, 1.0f));
    painter_->setCompositionMode(to_comp_mode(mode));
    // Adjacent tiles share an edge. Partial coverage on both sides would
    // blend the background into that edge. Keep smooth image interpolation.
    painter_->setRenderHint(QPainter::Antialiasing,false);
    painter_->drawImage(tile.origin_x, tile.origin_y, img);
    painter_->restore();
}

void QPainterRenderBackend::draw_vector_path(const doc::VectorPath& path,
                                             const doc::FillStyle* fill,
                                             const doc::StrokeStyle* stroke,
                                             const Transform2d& xform, float opacity) {
    if (!painter_) {
        return;
    }
    QPainterPath qp = to_qpath(path);
    if (fill) {
        qp.setFillRule(fill->rule == doc::FillRule::EvenOdd ? Qt::OddEvenFill : Qt::WindingFill);
    }
    painter_->save();
    painter_->setTransform(to_qtransform(xform), true);
    painter_->setOpacity(std::clamp(opacity, 0.0f, 1.0f));
    if (fill) {
        QBrush brush(to_qcolor(fill->color));
        if(fill->kind==doc::PaintKind::LinearGradient && fill->linear_gradient){
            const auto& g=*fill->linear_gradient;
            QLinearGradient gradient(g.x1,g.y1,g.x2,g.y2);
            for(auto stop:g.stops)gradient.setColorAt(stop.offset,to_qcolor(stop.color));
            brush=gradient;
        }else if(fill->kind==doc::PaintKind::RadialGradient && fill->radial_gradient){
            const auto& g=*fill->radial_gradient;
            QRadialGradient gradient(g.cx,g.cy,g.r);
            for(auto stop:g.stops)gradient.setColorAt(stop.offset,to_qcolor(stop.color));
            brush=gradient;
        }
        painter_->fillPath(qp,brush);
    }
    if (stroke && stroke->width > 0.0) {
        QPen pen(to_qcolor(stroke->color), stroke->width);
        painter_->strokePath(qp, pen);
    }
    painter_->restore();
}

void QPainterRenderBackend::draw_glyph_run(const typo::ShapedGlyphRun& run,
                                           const doc::FillStyle& fill, const Transform2d& xform,
                                           float opacity) {
    if (!painter_) {
        return;
    }
    painter_->save();
    painter_->setTransform(to_qtransform(xform), true);
    painter_->setOpacity(std::clamp(opacity, 0.0f, 1.0f));
    double pen_x = 0.0;
    double pen_y = 0.0;
    const QColor col = to_qcolor(fill.color);
    for (const auto& g : run.glyphs) {
        if (!g.outline.segments.empty()) {
            painter_->save();
            painter_->translate(pen_x + g.x_offset, pen_y - g.y_offset);
            painter_->fillPath(to_qpath(g.outline), col);
            painter_->restore();
        }
        pen_x += static_cast<double>(g.x_advance);
        pen_y += static_cast<double>(g.y_advance);
    }
    painter_->restore();
}

void QPainterRenderBackend::push_clip_path(const doc::VectorPath& clip) {
    if (painter_) {
        painter_->save();
        painter_->setClipPath(to_qpath(clip));
    }
}

void QPainterRenderBackend::push_layer_group(float opacity, doc::BlendMode mode, const Rect2d&) {
    if (painter_) {
        painter_->save();
        painter_->setOpacity(std::clamp(painter_->opacity() * opacity, 0.0, 1.0));
        painter_->setCompositionMode(to_comp_mode(mode));
    }
}

void QPainterRenderBackend::pop_state() {
    if (painter_) {
        painter_->restore();
    }
}

void QPainterRenderBackend::end_frame() {
    if (painter_) {
        painter_->end();
        painter_.reset();
    }
    if (target_) {
        const std::size_t row_bytes = static_cast<std::size_t>(target_->width) * 4U;
        target_->rgba8.resize(row_bytes * static_cast<std::size_t>(target_->height));
        for (int32_t y = 0; y < target_->height; ++y) {
            std::memcpy(target_->rgba8.data() + static_cast<std::size_t>(y) * row_bytes,
                        backing_.constScanLine(y), row_bytes);
        }
        target_ = nullptr;
    }
}

} // namespace omega::render
