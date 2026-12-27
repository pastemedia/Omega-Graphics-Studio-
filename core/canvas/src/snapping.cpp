// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/canvas/snapping.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace omega::canvas {

namespace {

struct AxisSnap {
    bool snapped = false;
    double value = 0.0;
    double distance = 0.0;
    std::string source;
    bool has_guide = false;
    double span_start = 0.0;
    double span_end = 0.0;
    bool has_spacing = false;
    SmartGuideLine spacing_a{};
    SmartGuideLine spacing_b{};
};

void consider(AxisSnap& best, double candidate, double target, double tolerance,
              const char* source_label, bool emit_guide = false, double span_start = 0.0,
              double span_end = 0.0) {
    const double d = std::abs(candidate - target);
    if (d <= tolerance && (!best.snapped || d < best.distance)) {
        best.snapped = true;
        best.value = target;
        best.distance = d;
        best.source = source_label;
        best.has_guide = emit_guide;
        best.span_start = span_start;
        best.span_end = span_end;
        best.has_spacing = false;
    }
}

void consider_rect_shift(AxisSnap& best, double cand_start, double target_start, double tolerance,
                         const char* source_label, bool emit_guide, double span_start,
                         double span_end) {
    const double d = std::abs(cand_start - target_start);
    if (d <= tolerance && (!best.snapped || d < best.distance)) {
        best.snapped = true;
        best.value = target_start;
        best.distance = d;
        best.source = source_label;
        best.has_guide = emit_guide;
        best.span_start = span_start;
        best.span_end = span_end;
        best.has_spacing = false;
    }
}

void consider_spacing_shift(AxisSnap& best, double cand_start, double target_start,
                            double tolerance, const SmartGuideLine& a, const SmartGuideLine& b) {
    const double d = std::abs(cand_start - target_start);
    if (d <= tolerance && (!best.snapped || d < best.distance)) {
        best.snapped = true;
        best.value = target_start;
        best.distance = d;
        best.source = "equal-spacing";
        best.has_guide = false;
        best.has_spacing = true;
        best.spacing_a = a;
        best.spacing_b = b;
    }
}

std::string format_px_label(double px) {
    return std::to_string(static_cast<long long>(std::llround(px))) + " px";
}

Rect2d compute_vector_path_bounds(const doc::VectorPath& vp) noexcept {
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    bool any = false;

    auto include = [&](double x, double y) {
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
        any = true;
    };

    for (const auto& seg : vp.segments) {
        switch (seg.cmd) {
        case doc::PathCmd::MoveTo:
        case doc::PathCmd::LineTo:
            include(seg.x1, seg.y1);
            break;
        case doc::PathCmd::CubicTo:
            include(seg.x1, seg.y1);
            include(seg.x2, seg.y2);
            include(seg.x3, seg.y3);
            break;
        case doc::PathCmd::Close:
            break;
        }
    }
    if (!any) return Rect2d{};
    return Rect2d{min_x, min_y, std::max(0.0, max_x - min_x), std::max(0.0, max_y - min_y)};
}

Rect2d compute_layer_snap_bounds_impl(const doc::Document& doc, const doc::Layer& layer,
                                      std::unordered_set<Uuid, UuidHash>& visited) {
    if (!visited.insert(layer.common.id).second) {
        return Rect2d{};
    }

    Rect2d local{};
    switch (layer.common.kind) {
    case doc::LayerKind::Vector:
    case doc::LayerKind::Shape:
        for (const auto& vp : layer.vector.paths) {
            local = local.united(compute_vector_path_bounds(vp));
        }
        break;
    case doc::LayerKind::Raster:
        local = layer.raster.tiles.compute_bounds();
        break;
    case doc::LayerKind::SmartObject:
        local = layer.smart_object.cached_proxy_tiles.compute_bounds();
        if (local.empty() && layer.smart_object.natural_width > 0 &&
            layer.smart_object.natural_height > 0) {
            local = Rect2d{0.0, 0.0, static_cast<double>(layer.smart_object.natural_width),
                           static_cast<double>(layer.smart_object.natural_height)};
        }
        break;
    case doc::LayerKind::Text:
        if (layer.text.layout_mode == doc::TextLayoutMode::Frame && layer.text.frame_width > 0.0 &&
            layer.text.frame_height > 0.0) {
            local = Rect2d{layer.text.origin_x, layer.text.origin_y, layer.text.frame_width,
                           layer.text.frame_height};
        } else {
            const double fs = std::max(1.0, layer.text.font_size_px);
            const double est_w =
                std::max(fs, static_cast<double>(layer.text.text_utf8.size()) * fs * 0.55);
            const double est_h = std::max(1.0, fs * std::max(0.5, layer.text.leading_multiplier));
            local = Rect2d{layer.text.origin_x, layer.text.origin_y - fs, est_w, est_h};
        }
        break;
    case doc::LayerKind::Group:
        for (const Uuid& cid : layer.group.child_ids) {
            if (const doc::Layer* child = doc.find_layer(cid)) {
                local = local.united(compute_layer_snap_bounds_impl(doc, *child, visited));
            }
        }
        break;
    case doc::LayerKind::Fill:
        if (doc.pixel_dimensions.width > 0 && doc.pixel_dimensions.height > 0) {
            local = Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                           static_cast<double>(doc.pixel_dimensions.height)};
        }
        break;
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::Reference:
        return Rect2d{};
    }

    visited.erase(layer.common.id);
    if (local.empty()) return Rect2d{};
    return layer.common.transform.map_rect(local);
}

void evaluate_equal_spacing(AxisSnap& best, const Rect2d& cand,
                            const std::vector<Rect2d>& siblings, bool horizontal, double tol) {
    auto start_of = [horizontal](const Rect2d& r) { return horizontal ? r.x : r.y; };
    auto size_of = [horizontal](const Rect2d& r) { return horizontal ? r.w : r.h; };
    auto end_of = [horizontal](const Rect2d& r) { return horizontal ? r.right() : r.bottom(); };
    auto perp_start = [horizontal](const Rect2d& r) { return horizontal ? r.y : r.x; };
    auto perp_end = [horizontal](const Rect2d& r) { return horizontal ? r.bottom() : r.right(); };

    const double c_ps = perp_start(cand);
    const double c_pe = perp_end(cand);
    const double c_start = start_of(cand);
    const double c_size = size_of(cand);
    const double c_mid_perp = (c_ps + c_pe) * 0.5;

    std::vector<Rect2d> aligned;
    aligned.reserve(siblings.size());
    for (const auto& s : siblings) {
        if (perp_end(s) >= c_ps && perp_start(s) <= c_pe) {
            aligned.push_back(s);
        }
    }
    if (aligned.size() < 2) return;

    std::sort(aligned.begin(), aligned.end(),
              [&](const Rect2d& a, const Rect2d& b) { return start_of(a) < start_of(b); });

    const auto make_line = [&](double p_start, double p_end, double perp_pos,
                               double gap) -> SmartGuideLine {
        SmartGuideLine gl;
        gl.vertical = !horizontal; // horizontal spacing bar runs horizontally (vertical=false)
        gl.position = perp_pos;
        gl.span_start = p_start;
        gl.span_end = p_end;
        gl.label = format_px_label(gap);
        gl.is_spacing = true;
        return gl;
    };

    for (std::size_t i = 0; i + 1 < aligned.size(); ++i) {
        const Rect2d& a = aligned[i];
        const Rect2d& b = aligned[i + 1];
        const double gap_ab = start_of(b) - end_of(a);
        if (gap_ab <= 0.5) continue;

        const double ab_mid_perp =
            (std::max(perp_start(a), perp_start(b)) + std::min(perp_end(a), perp_end(b))) * 0.5;
        const double guide_perp = (c_mid_perp + ab_mid_perp) * 0.5;

        // (a) Moving item centered between A and B -> equal gap on both sides
        const double inner_gap = (gap_ab - c_size) * 0.5;
        if (inner_gap > 0.5) {
            const double target_start = end_of(a) + inner_gap;
            consider_spacing_shift(
                best, c_start, target_start, tol,
                make_line(end_of(a), target_start, guide_perp, inner_gap),
                make_line(target_start + c_size, start_of(b), guide_perp, inner_gap));
        }

        // (b) Extending existing gap to the right / below B
        {
            const double target_start = end_of(b) + gap_ab;
            consider_spacing_shift(
                best, c_start, target_start, tol,
                make_line(end_of(a), start_of(b), ab_mid_perp, gap_ab),
                make_line(end_of(b), target_start, c_mid_perp, gap_ab));
        }

        // (c) Extending existing gap to the left / above A
        {
            const double target_start = start_of(a) - gap_ab - c_size;
            consider_spacing_shift(
                best, c_start, target_start, tol,
                make_line(target_start + c_size, start_of(a), c_mid_perp, gap_ab),
                make_line(end_of(a), start_of(b), ab_mid_perp, gap_ab));
        }
    }
}

} // namespace

Rect2d compute_layer_snap_bounds(const doc::Document& doc, const doc::Layer& layer) {
    std::unordered_set<Uuid, UuidHash> visited;
    return compute_layer_snap_bounds_impl(doc, layer, visited);
}

SnapResult snap_point(const doc::Document& doc, DocumentCoord candidate, double zoom,
                      const SnapConfig& cfg) {
    SnapResult res;
    res.point = candidate;
    if (!cfg.enabled) {
        return res;
    }
    const double tol = cfg.tolerance_viewport_px / std::max(zoom, 0.01);
    AxisSnap best_x;
    AxisSnap best_y;

    if (cfg.snap_to_guides) {
        for (const auto& g : doc.guides) {
            if (g.orientation == doc::GuideOrientation::Vertical) {
                consider(best_x, candidate.x, g.position, tol, "guide");
            } else {
                consider(best_y, candidate.y, g.position, tol, "guide");
            }
        }
    }

    if (cfg.snap_to_artboards) {
        for (const auto& ab : doc.artboards) {
            consider(best_x, candidate.x, ab.bounds.x, tol, "artboard-left");
            consider(best_x, candidate.x, ab.bounds.x + ab.bounds.w * 0.5, tol, "artboard-cx");
            consider(best_x, candidate.x, ab.bounds.right(), tol, "artboard-right");
            consider(best_y, candidate.y, ab.bounds.y, tol, "artboard-top");
            consider(best_y, candidate.y, ab.bounds.y + ab.bounds.h * 0.5, tol, "artboard-cy");
            consider(best_y, candidate.y, ab.bounds.bottom(), tol, "artboard-bottom");
        }
    }

    if (cfg.snap_to_grid && cfg.grid_spacing_px > 0.0) {
        const double gx = std::round(candidate.x / cfg.grid_spacing_px) * cfg.grid_spacing_px;
        const double gy = std::round(candidate.y / cfg.grid_spacing_px) * cfg.grid_spacing_px;
        consider(best_x, candidate.x, gx, tol, "grid");
        consider(best_y, candidate.y, gy, tol, "grid");
    }

    if (best_x.snapped) {
        res.point.x = best_x.value;
        res.snapped_x = true;
        res.source_x = std::move(best_x.source);
    }
    if (best_y.snapped) {
        res.point.y = best_y.value;
        res.snapped_y = true;
        res.source_y = std::move(best_y.source);
    }
    return res;
}

SnapResult snap_rect_origin(const doc::Document& doc, Rect2d candidate_rect, double zoom,
                            const SnapConfig& cfg) {
    SnapResult res;
    res.point = DocumentCoord{candidate_rect.x, candidate_rect.y};
    if (!cfg.enabled) {
        return res;
    }
    const double tol = cfg.tolerance_viewport_px / std::max(zoom, 0.01);

    const double xs[3] = {candidate_rect.x, candidate_rect.x + candidate_rect.w * 0.5,
                          candidate_rect.right()};
    const double ys[3] = {candidate_rect.y, candidate_rect.y + candidate_rect.h * 0.5,
                          candidate_rect.bottom()};

    double best_dx = tol + 1.0;
    double best_dy = tol + 1.0;

    for (double x : xs) {
        const auto s = snap_point(doc, DocumentCoord{x, candidate_rect.y}, zoom, cfg);
        if (s.snapped_x) {
            const double d = std::abs(s.point.x - x);
            if (d < best_dx) {
                best_dx = d;
                res.point.x = candidate_rect.x + (s.point.x - x);
                res.snapped_x = true;
                res.source_x = s.source_x;
            }
        }
    }
    for (double y : ys) {
        const auto s = snap_point(doc, DocumentCoord{candidate_rect.x, y}, zoom, cfg);
        if (s.snapped_y) {
            const double d = std::abs(s.point.y - y);
            if (d < best_dy) {
                best_dy = d;
                res.point.y = candidate_rect.y + (s.point.y - y);
                res.snapped_y = true;
                res.source_y = s.source_y;
            }
        }
    }
    return res;
}

SnapResult snap_layer_rect(const doc::Document& doc, const Uuid& moving_layer_id,
                           Rect2d candidate_rect, double zoom, const SnapConfig& cfg) {
    return snap_layers_rect(doc, std::vector<Uuid>{moving_layer_id}, candidate_rect, zoom, cfg);
}

SnapResult snap_layers_rect(const doc::Document& doc, const std::vector<Uuid>& moving_layer_ids,
                            Rect2d candidate_rect, double zoom, const SnapConfig& cfg) {
    SnapResult res;
    res.point = DocumentCoord{candidate_rect.x, candidate_rect.y};
    if (!cfg.enabled) {
        return res;
    }

    const std::unordered_set<Uuid, UuidHash> excluded(moving_layer_ids.begin(),
                                                      moving_layer_ids.end());

    const double tol = cfg.tolerance_viewport_px / std::max(zoom, 0.01);
    AxisSnap best_x;
    AxisSnap best_y;

    const double ox[3] = {0.0, candidate_rect.w * 0.5, candidate_rect.w};
    const double oy[3] = {0.0, candidate_rect.h * 0.5, candidate_rect.h};

    if (cfg.snap_to_guides) {
        for (const auto& g : doc.guides) {
            if (g.orientation == doc::GuideOrientation::Vertical) {
                for (double off : ox) {
                    consider_rect_shift(best_x, candidate_rect.x, g.position - off, tol, "guide",
                                        true, candidate_rect.y, candidate_rect.bottom());
                }
            } else {
                for (double off : oy) {
                    consider_rect_shift(best_y, candidate_rect.y, g.position - off, tol, "guide",
                                        true, candidate_rect.x, candidate_rect.right());
                }
            }
        }
    }

    if (cfg.snap_to_artboards) {
        for (const auto& ab : doc.artboards) {
            const double tx[3] = {ab.bounds.x, ab.bounds.x + ab.bounds.w * 0.5, ab.bounds.right()};
            const double ty[3] = {ab.bounds.y, ab.bounds.y + ab.bounds.h * 0.5, ab.bounds.bottom()};
            const char* lx[3] = {"artboard-left", "artboard-cx", "artboard-right"};
            const char* ly[3] = {"artboard-top", "artboard-cy", "artboard-bottom"};
            const double s_y0 = std::min(candidate_rect.y, ab.bounds.y);
            const double s_y1 = std::max(candidate_rect.bottom(), ab.bounds.bottom());
            const double s_x0 = std::min(candidate_rect.x, ab.bounds.x);
            const double s_x1 = std::max(candidate_rect.right(), ab.bounds.right());
            for (int ti = 0; ti < 3; ++ti) {
                for (double off : ox) {
                    consider_rect_shift(best_x, candidate_rect.x, tx[ti] - off, tol, lx[ti], true,
                                        s_y0, s_y1);
                }
                for (double off : oy) {
                    consider_rect_shift(best_y, candidate_rect.y, ty[ti] - off, tol, ly[ti], true,
                                        s_x0, s_x1);
                }
            }
        }
    }

    if (cfg.snap_to_grid && cfg.grid_spacing_px > 0.0) {
        for (double off : ox) {
            const double gx =
                std::round((candidate_rect.x + off) / cfg.grid_spacing_px) * cfg.grid_spacing_px;
            consider_rect_shift(best_x, candidate_rect.x, gx - off, tol, "grid", false, 0.0, 0.0);
        }
        for (double off : oy) {
            const double gy =
                std::round((candidate_rect.y + off) / cfg.grid_spacing_px) * cfg.grid_spacing_px;
            consider_rect_shift(best_y, candidate_rect.y, gy - off, tol, "grid", false, 0.0, 0.0);
        }
    }

    std::vector<Rect2d> other_rects;
    if (cfg.snap_to_objects || cfg.snap_to_equal_spacing) {
        other_rects.reserve(doc.root_layer_ids.size());
        for (const auto& lid : doc.root_layer_ids) {
            if (excluded.count(lid) != 0) continue;
            const doc::Layer* l = doc.find_layer(lid);
            if (!l || !l->common.visible) continue;
            if (l->common.kind == doc::LayerKind::Fill ||
                l->common.kind == doc::LayerKind::Adjustment ||
                l->common.kind == doc::LayerKind::Reference) {
                continue;
            }
            const Rect2d ob = compute_layer_snap_bounds(doc, *l);
            if (!ob.empty()) {
                other_rects.push_back(ob);
            }
        }
    }

    if (cfg.snap_to_objects) {
        for (const auto& ob : other_rects) {
            const double tx[3] = {ob.x, ob.x + ob.w * 0.5, ob.right()};
            const double ty[3] = {ob.y, ob.y + ob.h * 0.5, ob.bottom()};
            const char* lx[3] = {"object-left", "object-cx", "object-right"};
            const char* ly[3] = {"object-top", "object-cy", "object-bottom"};
            const double s_y0 = std::min(candidate_rect.y, ob.y);
            const double s_y1 = std::max(candidate_rect.bottom(), ob.bottom());
            const double s_x0 = std::min(candidate_rect.x, ob.x);
            const double s_x1 = std::max(candidate_rect.right(), ob.right());
            for (int ti = 0; ti < 3; ++ti) {
                for (double off : ox) {
                    consider_rect_shift(best_x, candidate_rect.x, tx[ti] - off, tol, lx[ti], true,
                                        s_y0, s_y1);
                }
                for (double off : oy) {
                    consider_rect_shift(best_y, candidate_rect.y, ty[ti] - off, tol, ly[ti], true,
                                        s_x0, s_x1);
                }
            }
        }
    }

    if (cfg.snap_to_equal_spacing && other_rects.size() >= 2) {
        evaluate_equal_spacing(best_x, candidate_rect, other_rects, true, tol);
        evaluate_equal_spacing(best_y, candidate_rect, other_rects, false, tol);
    }

    if (best_x.snapped) {
        res.point.x = best_x.value;
        res.snapped_x = true;
        res.source_x = best_x.source;
        if (best_x.has_spacing) {
            res.smart_guides.push_back(best_x.spacing_a);
            res.smart_guides.push_back(best_x.spacing_b);
        } else if (best_x.has_guide) {
            // Alignment line sits at the matched edge/center coordinate
            double best_edge_x = best_x.value;
            double best_err = std::numeric_limits<double>::infinity();
            for (double off : ox) {
                const double cand_edge = best_x.value + off;
                for (const auto& ab : doc.artboards) {
                    for (double t : {ab.bounds.x, ab.bounds.x + ab.bounds.w * 0.5, ab.bounds.right()}) {
                        if (std::abs(cand_edge - t) < best_err) {
                            best_err = std::abs(cand_edge - t);
                            best_edge_x = t;
                        }
                    }
                }
                for (const auto& g : doc.guides) {
                    if (g.orientation == doc::GuideOrientation::Vertical &&
                        std::abs(cand_edge - g.position) < best_err) {
                        best_err = std::abs(cand_edge - g.position);
                        best_edge_x = g.position;
                    }
                }
                for (const auto& ob : other_rects) {
                    for (double t : {ob.x, ob.x + ob.w * 0.5, ob.right()}) {
                        if (std::abs(cand_edge - t) < best_err) {
                            best_err = std::abs(cand_edge - t);
                            best_edge_x = t;
                        }
                    }
                }
            }
            res.smart_guides.push_back(
                SmartGuideLine{true, best_edge_x, best_x.span_start, best_x.span_end, {}, false});
        }
    }

    if (best_y.snapped) {
        res.point.y = best_y.value;
        res.snapped_y = true;
        res.source_y = best_y.source;
        if (best_y.has_spacing) {
            res.smart_guides.push_back(best_y.spacing_a);
            res.smart_guides.push_back(best_y.spacing_b);
        } else if (best_y.has_guide) {
            double best_edge_y = best_y.value;
            double best_err = std::numeric_limits<double>::infinity();
            for (double off : oy) {
                const double cand_edge = best_y.value + off;
                for (const auto& ab : doc.artboards) {
                    for (double t : {ab.bounds.y, ab.bounds.y + ab.bounds.h * 0.5, ab.bounds.bottom()}) {
                        if (std::abs(cand_edge - t) < best_err) {
                            best_err = std::abs(cand_edge - t);
                            best_edge_y = t;
                        }
                    }
                }
                for (const auto& g : doc.guides) {
                    if (g.orientation == doc::GuideOrientation::Horizontal &&
                        std::abs(cand_edge - g.position) < best_err) {
                        best_err = std::abs(cand_edge - g.position);
                        best_edge_y = g.position;
                    }
                }
                for (const auto& ob : other_rects) {
                    for (double t : {ob.y, ob.y + ob.h * 0.5, ob.bottom()}) {
                        if (std::abs(cand_edge - t) < best_err) {
                            best_err = std::abs(cand_edge - t);
                            best_edge_y = t;
                        }
                    }
                }
            }
            res.smart_guides.push_back(
                SmartGuideLine{false, best_edge_y, best_y.span_start, best_y.span_end, {}, false});
        }
    }

    return res;
}

} // namespace omega::canvas
