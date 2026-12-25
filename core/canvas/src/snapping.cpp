// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/canvas/snapping.hpp"

#include <algorithm>
#include <cmath>

namespace omega::canvas {

namespace {
struct AxisSnap {
    bool snapped = false;
    double value = 0.0;
    double distance = 0.0;
    std::string source;
};

void consider(AxisSnap& best, double candidate, double target, double tolerance,
              const char* source_label) {
    const double d = std::abs(candidate - target);
    if (d <= tolerance && (!best.snapped || d < best.distance)) {
        best.snapped = true;
        best.value = target;
        best.distance = d;
        best.source = source_label;
    }
}
} // namespace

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

} // namespace omega::canvas
