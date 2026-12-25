// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/render/skia_backend.hpp"

#include <include/core/SkCanvas.h>
#include <include/core/SkImageInfo.h>
#include <include/core/SkMatrix.h>
#include <include/core/SkPaint.h>
#include <include/core/SkPath.h>
#include <include/core/SkSurface.h>

namespace omega::render {

struct SkiaRenderBackend::Impl {
    RenderSurface* target = nullptr;
    sk_sp<SkSurface> surface;
};

namespace {
SkColor to_skcolor(doc::ColorRgba c, float opacity = 1.0f) {
    return SkColorSetARGB(
        static_cast<U8CPU>(c.a * opacity * 255.0f),
        static_cast<U8CPU>(c.r * 255.0f),
        static_cast<U8CPU>(c.g * 255.0f),
        static_cast<U8CPU>(c.b * 255.0f));
}

SkPath to_skpath(const doc::VectorPath& vp) {
    SkPath p;
    for (const auto& s : vp.segments) {
        switch (s.cmd) {
        case doc::PathCmd::MoveTo:
            p.moveTo(static_cast<SkScalar>(s.x1), static_cast<SkScalar>(s.y1));
            break;
        case doc::PathCmd::LineTo:
            p.lineTo(static_cast<SkScalar>(s.x1), static_cast<SkScalar>(s.y1));
            break;
        case doc::PathCmd::CubicTo:
            p.cubicTo(static_cast<SkScalar>(s.x1), static_cast<SkScalar>(s.y1),
                      static_cast<SkScalar>(s.x2), static_cast<SkScalar>(s.y2),
                      static_cast<SkScalar>(s.x3), static_cast<SkScalar>(s.y3));
            break;
        case doc::PathCmd::Close:
            p.close();
            break;
        }
    }
    return p;
}

SkMatrix to_skmatrix(const Transform2d& t) {
    SkMatrix m;
    m.setAll(static_cast<SkScalar>(t.a), static_cast<SkScalar>(t.b), static_cast<SkScalar>(t.tx),
             static_cast<SkScalar>(t.c), static_cast<SkScalar>(t.d), static_cast<SkScalar>(t.ty),
             0, 0, 1);
    return m;
}
} // namespace

void SkiaRenderBackend::begin_frame(RenderSurface& target, doc::ColorRgba clear_color) {
    if (!impl_) {
        impl_ = new Impl();
    }
    impl_->target = &target;
    target.rgba8.resize(static_cast<std::size_t>(target.width) *
                        static_cast<std::size_t>(target.height) * 4U);
    SkImageInfo info =
        SkImageInfo::Make(target.width, target.height, kRGBA_8888_SkColorType, kPremul_SkAlphaType);
    impl_->surface = SkSurfaces::WrapPixels(info, target.rgba8.data(),
                                            static_cast<std::size_t>(target.width) * 4U);
    if (impl_->surface) {
        impl_->surface->getCanvas()->clear(to_skcolor(clear_color));
    }
}

void SkiaRenderBackend::draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                                         float opacity, doc::BlendMode) {
    if (!impl_ || !impl_->surface || !tile.premul_rgba8) {
        return;
    }
    SkCanvas* canvas = impl_->surface->getCanvas();
    SkImageInfo info =
        SkImageInfo::Make(tile.width, tile.height, kRGBA_8888_SkColorType, kPremul_SkAlphaType);
    SkBitmap bmp;
    bmp.installPixels(info, const_cast<uint8_t*>(tile.premul_rgba8),
                      static_cast<std::size_t>(tile.width) * 4U);
    SkPaint paint;
    paint.setAlpha(static_cast<U8CPU>(opacity * 255.0f));
    canvas->save();
    canvas->concat(to_skmatrix(xform));
    canvas->drawImage(bmp.asImage(), static_cast<SkScalar>(tile.origin_x),
                      static_cast<SkScalar>(tile.origin_y), SkSamplingOptions(), &paint);
    canvas->restore();
}

void SkiaRenderBackend::draw_vector_path(const doc::VectorPath& path, const doc::FillStyle* fill,
                                         const doc::StrokeStyle* stroke, const Transform2d& xform,
                                         float opacity) {
    if (!impl_ || !impl_->surface) {
        return;
    }
    SkCanvas* canvas = impl_->surface->getCanvas();
    SkPath skp = to_skpath(path);
    canvas->save();
    canvas->concat(to_skmatrix(xform));
    if (fill) {
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setColor(to_skcolor(fill->color, opacity));
        paint.setStyle(SkPaint::kFill_Style);
        canvas->drawPath(skp, paint);
    }
    if (stroke && stroke->width > 0.0) {
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setColor(to_skcolor(stroke->color, opacity));
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(static_cast<SkScalar>(stroke->width));
        canvas->drawPath(skp, paint);
    }
    canvas->restore();
}

void SkiaRenderBackend::draw_glyph_run(const typo::ShapedGlyphRun& run, const doc::FillStyle& fill,
                                       const Transform2d& xform, float opacity) {
    if (!impl_ || !impl_->surface) {
        return;
    }
    SkCanvas* canvas = impl_->surface->getCanvas();
    canvas->save();
    canvas->concat(to_skmatrix(xform));
    double pen_x = 0.0;
    double pen_y = 0.0;
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(to_skcolor(fill.color, opacity));
    for (const auto& g : run.glyphs) {
        if (!g.outline.segments.empty()) {
            canvas->save();
            canvas->translate(static_cast<SkScalar>(pen_x + g.x_offset),
                              static_cast<SkScalar>(pen_y - g.y_offset));
            canvas->drawPath(to_skpath(g.outline), paint);
            canvas->restore();
        }
        pen_x += static_cast<double>(g.x_advance);
        pen_y += static_cast<double>(g.y_advance);
    }
    canvas->restore();
}

void SkiaRenderBackend::push_clip_path(const doc::VectorPath& clip) {
    if (impl_ && impl_->surface) {
        impl_->surface->getCanvas()->save();
        impl_->surface->getCanvas()->clipPath(to_skpath(clip));
    }
}

void SkiaRenderBackend::push_layer_group(float opacity, doc::BlendMode, const Rect2d&) {
    if (impl_ && impl_->surface) {
        SkPaint p;
        p.setAlpha(static_cast<U8CPU>(opacity * 255.0f));
        impl_->surface->getCanvas()->saveLayer(nullptr, &p);
    }
}

void SkiaRenderBackend::pop_state() {
    if (impl_ && impl_->surface) {
        impl_->surface->getCanvas()->restore();
    }
}

void SkiaRenderBackend::end_frame() {
    if (impl_) {
        impl_->surface.reset();
        impl_->target = nullptr;
    }
}

bool SkiaRenderBackend::check_device_health() {
    if (!health_.gpu_healthy) {
        health_.recover_to_cpu_fallback();
    }
    return health_.gpu_healthy;
}

void SkiaRenderBackend::simulate_device_loss() noexcept {
    health_.report_device_loss();
}

bool SkiaRenderBackend::is_using_cpu_fallback() const noexcept {
    return health_.fallback_active;
}

} // namespace omega::render
