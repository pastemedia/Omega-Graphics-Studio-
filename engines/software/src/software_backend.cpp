// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/render/software_backend.hpp"

#include <algorithm>
#include <cmath>

namespace omega::render {

namespace {

inline uint8_t to_u8(float v) {
    return static_cast<uint8_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L));
}

struct PointF {
    double x = 0.0;
    double y = 0.0;
};

void flatten_cubic(PointF p0, PointF p1, PointF p2, PointF p3, int depth,
                   std::vector<PointF>& out) {
    const double dx = p3.x - p0.x;
    const double dy = p3.y - p0.y;
    const double d1 = std::abs((p1.x - p3.x) * dy - (p1.y - p3.y) * dx);
    const double d2 = std::abs((p2.x - p3.x) * dy - (p2.y - p3.y) * dx);
    if (depth >= 8 || (d1 + d2) * (d1 + d2) <= 0.25 * (dx * dx + dy * dy + 1e-6)) {
        out.push_back(p3);
        return;
    }
    const PointF p01{(p0.x + p1.x) * 0.5, (p0.y + p1.y) * 0.5};
    const PointF p12{(p1.x + p2.x) * 0.5, (p1.y + p2.y) * 0.5};
    const PointF p23{(p2.x + p3.x) * 0.5, (p2.y + p3.y) * 0.5};
    const PointF p012{(p01.x + p12.x) * 0.5, (p01.y + p12.y) * 0.5};
    const PointF p123{(p12.x + p23.x) * 0.5, (p12.y + p23.y) * 0.5};
    const PointF p0123{(p012.x + p123.x) * 0.5, (p012.y + p123.y) * 0.5};
    flatten_cubic(p0, p01, p012, p0123, depth + 1, out);
    flatten_cubic(p0123, p123, p23, p3, depth + 1, out);
}

std::vector<std::vector<PointF>> flatten_path(const doc::VectorPath& path,
                                              const Transform2d& xform) {
    std::vector<std::vector<PointF>> subpaths;
    std::vector<PointF> current;
    PointF pen{};
    PointF start{};

    for (const auto& seg : path.segments) {
        switch (seg.cmd) {
        case doc::PathCmd::MoveTo: {
            if (!current.empty()) {
                subpaths.push_back(std::move(current));
                current.clear();
            }
            const DocumentCoord p = xform.map_point(seg.x1, seg.y1);
            pen = PointF{p.x, p.y};
            start = pen;
            current.push_back(pen);
            break;
        }
        case doc::PathCmd::LineTo: {
            const DocumentCoord p = xform.map_point(seg.x1, seg.y1);
            pen = PointF{p.x, p.y};
            current.push_back(pen);
            break;
        }
        case doc::PathCmd::CubicTo: {
            const DocumentCoord c1 = xform.map_point(seg.x1, seg.y1);
            const DocumentCoord c2 = xform.map_point(seg.x2, seg.y2);
            const DocumentCoord e = xform.map_point(seg.x3, seg.y3);
            flatten_cubic(pen, PointF{c1.x, c1.y}, PointF{c2.x, c2.y}, PointF{e.x, e.y}, 0,
                          current);
            pen = PointF{e.x, e.y};
            break;
        }
        case doc::PathCmd::Close:
            if (!current.empty()) {
                current.push_back(start);
                subpaths.push_back(std::move(current));
                current.clear();
                pen = start;
            }
            break;
        }
    }
    if (!current.empty()) {
        subpaths.push_back(std::move(current));
    }
    return subpaths;
}

float blend_channel(float s, float d, float sa, float da, doc::BlendMode mode) {
    switch (mode) {
    case doc::BlendMode::Normal:
        return s + d * (1.0f - sa);
    case doc::BlendMode::Multiply: {
        const float m = s * d;
        return m + s * (1.0f - da) + d * (1.0f - sa);
    }
    case doc::BlendMode::Screen:
        return s + d - s * d;
    case doc::BlendMode::Overlay: {
        if (2.0f * d <= da) {
            return 2.0f * s * d + s * (1.0f - da) + d * (1.0f - sa);
        }
        return sa * da - 2.0f * (da - d) * (sa - s) + s * (1.0f - da) + d * (1.0f - sa);
    }
    }
    return s + d * (1.0f - sa);
}

} // namespace

void SoftwareRenderBackend::begin_frame(RenderSurface& target, doc::ColorRgba clear_color) {
    target_ = &target;
    state_stack_.clear();
    state_stack_.push_back(State{1.0f, doc::BlendMode::Normal});

    const std::size_t count =
        static_cast<std::size_t>(target.width) * static_cast<std::size_t>(target.height);
    if (target.rgba8.size() != count * 4U) {
        target.rgba8.resize(count * 4U);
    }
    const float a = std::clamp(clear_color.a, 0.0f, 1.0f);
    const uint8_t pr = to_u8(clear_color.r * a);
    const uint8_t pg = to_u8(clear_color.g * a);
    const uint8_t pb = to_u8(clear_color.b * a);
    const uint8_t pa = to_u8(a);
    for (std::size_t i = 0; i < count; ++i) {
        target.rgba8[i * 4U + 0] = pr;
        target.rgba8[i * 4U + 1] = pg;
        target.rgba8[i * 4U + 2] = pb;
        target.rgba8[i * 4U + 3] = pa;
    }
}

void SoftwareRenderBackend::blend_pixel(int32_t x, int32_t y, float sr, float sg, float sb,
                                        float sa, doc::BlendMode mode) {
    if (!target_ || x < 0 || y < 0 || x >= target_->width || y >= target_->height) {
        return;
    }
    if (sa <= 0.0f) {
        return;
    }
    const std::size_t idx =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(target_->width) +
         static_cast<std::size_t>(x)) *
        4U;
    const float dr = static_cast<float>(target_->rgba8[idx + 0]) / 255.0f;
    const float dg = static_cast<float>(target_->rgba8[idx + 1]) / 255.0f;
    const float db = static_cast<float>(target_->rgba8[idx + 2]) / 255.0f;
    const float da = static_cast<float>(target_->rgba8[idx + 3]) / 255.0f;

    target_->rgba8[idx + 0] = to_u8(blend_channel(sr, dr, sa, da, mode));
    target_->rgba8[idx + 1] = to_u8(blend_channel(sg, dg, sa, da, mode));
    target_->rgba8[idx + 2] = to_u8(blend_channel(sb, db, sa, da, mode));
    target_->rgba8[idx + 3] = to_u8(sa + da * (1.0f - sa));
}

void SoftwareRenderBackend::draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                                             float opacity, doc::BlendMode mode) {
    if (!target_ || !tile.premul_rgba8 || tile.width <= 0 || tile.height <= 0) {
        return;
    }
    const auto inv = xform.invert();
    if (!inv) {
        return;
    }
    const Rect2d local_rect{static_cast<double>(tile.origin_x),
                            static_cast<double>(tile.origin_y),
                            static_cast<double>(tile.width),
                            static_cast<double>(tile.height)};
    const Rect2d dest_bounds = xform.map_rect(local_rect);
    const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(dest_bounds.x)));
    const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(dest_bounds.y)));
    const int32_t x1 =
        std::min(target_->width, static_cast<int32_t>(std::ceil(dest_bounds.right())));
    const int32_t y1 =
        std::min(target_->height, static_cast<int32_t>(std::ceil(dest_bounds.bottom())));

    const float eff_op = std::clamp(opacity * state_stack_.back().opacity, 0.0f, 1.0f);
    for (int32_t dy = y0; dy < y1; ++dy) {
        for (int32_t dx = x0; dx < x1; ++dx) {
            const DocumentCoord src =
                inv->map_point(static_cast<double>(dx) + 0.5, static_cast<double>(dy) + 0.5);
            const int32_t sx = static_cast<int32_t>(std::floor(src.x)) - tile.origin_x;
            const int32_t sy = static_cast<int32_t>(std::floor(src.y)) - tile.origin_y;
            if (sx < 0 || sy < 0 || sx >= tile.width || sy >= tile.height) {
                continue;
            }
            const std::size_t sidx =
                (static_cast<std::size_t>(sy) * static_cast<std::size_t>(tile.width) +
                 static_cast<std::size_t>(sx)) *
                4U;
            const float sr = (static_cast<float>(tile.premul_rgba8[sidx + 0]) / 255.0f) * eff_op;
            const float sg = (static_cast<float>(tile.premul_rgba8[sidx + 1]) / 255.0f) * eff_op;
            const float sb = (static_cast<float>(tile.premul_rgba8[sidx + 2]) / 255.0f) * eff_op;
            const float sa = (static_cast<float>(tile.premul_rgba8[sidx + 3]) / 255.0f) * eff_op;
            blend_pixel(dx, dy, sr, sg, sb, sa, mode);
        }
    }
}

void SoftwareRenderBackend::draw_vector_path(const doc::VectorPath& path,
                                             const doc::FillStyle* fill,
                                             const doc::StrokeStyle* stroke,
                                             const Transform2d& xform, float opacity) {
    if (!target_ || path.segments.empty()) {
        return;
    }
    const auto subpaths = flatten_path(path, xform);
    const float eff_op = std::clamp(opacity * state_stack_.back().opacity, 0.0f, 1.0f);

    if (fill) {
        double min_y = static_cast<double>(target_->height);
        double max_y = 0.0;
        for (const auto& sp : subpaths) {
            for (const auto& pt : sp) {
                min_y = std::min(min_y, pt.y);
                max_y = std::max(max_y, pt.y);
            }
        }
        const int32_t sy0 = std::max(0, static_cast<int32_t>(std::floor(min_y)));
        const int32_t sy1 =
            std::min(target_->height - 1, static_cast<int32_t>(std::ceil(max_y)));
        const float sa = std::clamp(fill->color.a * eff_op, 0.0f, 1.0f);
        const float sr = fill->color.r * sa;
        const float sg = fill->color.g * sa;
        const float sb = fill->color.b * sa;

        std::vector<double> xs;
        for (int32_t y = sy0; y <= sy1; ++y) {
            const double scan_y = static_cast<double>(y) + 0.5;
            xs.clear();
            for (const auto& sp : subpaths) {
                if (sp.size() < 2) {
                    continue;
                }
                for (std::size_t i = 0; i < sp.size() - 1; ++i) {
                    const PointF a = sp[i];
                    const PointF b = sp[i + 1];
                    if ((a.y <= scan_y && b.y > scan_y) || (b.y <= scan_y && a.y > scan_y)) {
                        const double t = (scan_y - a.y) / (b.y - a.y);
                        xs.push_back(a.x + t * (b.x - a.x));
                    }
                }
            }
            std::sort(xs.begin(), xs.end());
            for (std::size_t i = 0; i + 1 < xs.size(); i += 2) {
                const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(xs[i])));
                const int32_t x1 =
                    std::min(target_->width - 1, static_cast<int32_t>(std::ceil(xs[i + 1])));
                for (int32_t x = x0; x <= x1; ++x) {
                    blend_pixel(x, y, sr, sg, sb, sa, state_stack_.back().mode);
                }
            }
        }
    }

    if (stroke && stroke->width > 0.0) {
        const double half_w = stroke->width * 0.5;
        const float sa = std::clamp(stroke->color.a * eff_op, 0.0f, 1.0f);
        const float sr = stroke->color.r * sa;
        const float sg = stroke->color.g * sa;
        const float sb = stroke->color.b * sa;
        for (const auto& sp : subpaths) {
            for (std::size_t i = 0; i + 1 < sp.size(); ++i) {
                const PointF a = sp[i];
                const PointF b = sp[i + 1];
                const int32_t x0 =
                    std::max(0, static_cast<int32_t>(std::floor(std::min(a.x, b.x) - half_w)));
                const int32_t x1 = std::min(
                    target_->width - 1, static_cast<int32_t>(std::ceil(std::max(a.x, b.x) + half_w)));
                const int32_t y0 =
                    std::max(0, static_cast<int32_t>(std::floor(std::min(a.y, b.y) - half_w)));
                const int32_t y1 = std::min(
                    target_->height - 1, static_cast<int32_t>(std::ceil(std::max(a.y, b.y) + half_w)));
                const double vx = b.x - a.x;
                const double vy = b.y - a.y;
                const double len2 = vx * vx + vy * vy;
                for (int32_t y = y0; y <= y1; ++y) {
                    for (int32_t x = x0; x <= x1; ++x) {
                        const double px = static_cast<double>(x) + 0.5 - a.x;
                        const double py = static_cast<double>(y) + 0.5 - a.y;
                        const double t =
                            len2 > 1e-6 ? std::clamp((px * vx + py * vy) / len2, 0.0, 1.0) : 0.0;
                        const double cx = px - t * vx;
                        const double cy = py - t * vy;
                        if (cx * cx + cy * cy <= half_w * half_w) {
                            blend_pixel(x, y, sr, sg, sb, sa, state_stack_.back().mode);
                        }
                    }
                }
            }
        }
    }
}

void SoftwareRenderBackend::draw_glyph_run(const typo::ShapedGlyphRun& run,
                                           const doc::FillStyle& fill, const Transform2d& xform,
                                           float opacity) {
    if (!target_) {
        return;
    }
    const float eff_op = std::clamp(opacity * state_stack_.back().opacity * fill.color.a, 0.0f, 1.0f);
    double pen_x = 0.0;
    double pen_y = 0.0;
    for (const auto& g : run.glyphs) {
        const DocumentCoord origin =
            xform.map_point(pen_x + g.x_offset + g.bitmap_left,
                            pen_y - g.y_offset - g.bitmap_top);
        const int32_t ox = static_cast<int32_t>(std::lround(origin.x));
        const int32_t oy = static_cast<int32_t>(std::lround(origin.y));
        for (int32_t row = 0; row < g.height; ++row) {
            for (int32_t col = 0; col < g.width; ++col) {
                const uint8_t mask =
                    g.alpha_mask[static_cast<std::size_t>(row) * static_cast<std::size_t>(g.width) +
                                 static_cast<std::size_t>(col)];
                if (mask == 0) {
                    continue;
                }
                const float sa = (static_cast<float>(mask) / 255.0f) * eff_op;
                blend_pixel(ox + col, oy + row, fill.color.r * sa, fill.color.g * sa,
                            fill.color.b * sa, sa, state_stack_.back().mode);
            }
        }
        pen_x += static_cast<double>(g.x_advance);
        pen_y += static_cast<double>(g.y_advance);
    }
}

void SoftwareRenderBackend::push_clip_path(const doc::VectorPath&) {
    state_stack_.push_back(state_stack_.back());
}

void SoftwareRenderBackend::push_layer_group(float opacity, doc::BlendMode mode, const Rect2d&) {
    State next;
    next.opacity = std::clamp(state_stack_.back().opacity * opacity, 0.0f, 1.0f);
    next.mode = mode;
    state_stack_.push_back(next);
}

void SoftwareRenderBackend::pop_state() {
    if (state_stack_.size() > 1) {
        state_stack_.pop_back();
    }
}

void SoftwareRenderBackend::end_frame() {
    target_ = nullptr;
}

} // namespace omega::render
