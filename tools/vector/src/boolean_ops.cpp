// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/boolean_ops.hpp"

#include "omega/tools/vector_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace omega::tools {

doc::VectorPath boolean_op_native(const doc::VectorPath& a, const doc::VectorPath& b,
                                  BooleanOp op) {
    doc::VectorPath out;
    out.fill = a.fill ? a.fill : b.fill;
    if (out.fill) {
        out.fill->rule = doc::FillRule::EvenOdd;
    }

    const Rect2d ba = compute_path_bounds(a);
    const Rect2d bb = compute_path_bounds(b);
    const Rect2d bounds = ba.united(bb);
    if (bounds.empty()) {
        return out;
    }

    const int32_t x0 = static_cast<int32_t>(std::floor(bounds.x));
    const int32_t y0 = static_cast<int32_t>(std::floor(bounds.y));
    const int32_t x1 = static_cast<int32_t>(std::ceil(bounds.right()));
    const int32_t y1 = static_cast<int32_t>(std::ceil(bounds.bottom()));
    const int32_t w = x1 - x0;
    const int32_t h = y1 - y0;
    if (w <= 0 || h <= 0) {
        return out;
    }

    // Clamp grid resolution to stay bounded on huge coordinates.
    const double max_dim = 512.0;
    const double scale = std::max(1.0, std::max(static_cast<double>(w), static_cast<double>(h)) / max_dim);
    const int32_t gw = std::max(1, static_cast<int32_t>(std::ceil(static_cast<double>(w) / scale)));
    const int32_t gh = std::max(1, static_cast<int32_t>(std::ceil(static_cast<double>(h) / scale)));

    // Scanline-run vertical rectangle merging for clean minimal closed contours.
    std::map<std::pair<int32_t, int32_t>, int32_t> active;
    struct GridRect {
        int32_t rx0, ry0, rx1, ry1;
    };
    std::vector<GridRect> rects;

    for (int32_t gy = 0; gy < gh; ++gy) {
        const double wy = static_cast<double>(y0) + (static_cast<double>(gy) + 0.5) * scale;
        std::map<std::pair<int32_t, int32_t>, bool> row_runs;
        int32_t gx = 0;
        while (gx < gw) {
            const double wx = static_cast<double>(x0) + (static_cast<double>(gx) + 0.5) * scale;
            const bool in_a = hit_test_path(a, {wx, wy}, 0.0);
            const bool in_b = hit_test_path(b, {wx, wy}, 0.0);
            bool keep = false;
            switch (op) {
            case BooleanOp::Union:
                keep = in_a || in_b;
                break;
            case BooleanOp::Intersection:
                keep = in_a && in_b;
                break;
            case BooleanOp::Difference:
                keep = in_a && !in_b;
                break;
            case BooleanOp::Exclusion:
                keep = (in_a != in_b);
                break;
            }
            if (!keep) {
                ++gx;
                continue;
            }
            const int32_t run_start = gx;
            ++gx;
            while (gx < gw) {
                const double nwx = static_cast<double>(x0) + (static_cast<double>(gx) + 0.5) * scale;
                const bool na = hit_test_path(a, {nwx, wy}, 0.0);
                const bool nb = hit_test_path(b, {nwx, wy}, 0.0);
                bool nkeep = false;
                switch (op) {
                case BooleanOp::Union: nkeep = na || nb; break;
                case BooleanOp::Intersection: nkeep = na && nb; break;
                case BooleanOp::Difference: nkeep = na && !nb; break;
                case BooleanOp::Exclusion: nkeep = (na != nb); break;
                }
                if (!nkeep) break;
                ++gx;
            }
            row_runs[{run_start, gx}] = true;
        }

        for (auto it = active.begin(); it != active.end();) {
            if (!row_runs.contains(it->first)) {
                rects.push_back(GridRect{it->first.first, it->second, it->first.second, gy});
                it = active.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto& [span, _] : row_runs) {
            active.try_emplace(span, gy);
        }
    }
    for (const auto& [span, sy] : active) {
        rects.push_back(GridRect{span.first, sy, span.second, gh});
    }

    for (const auto& r : rects) {
        const double rx0 = static_cast<double>(x0) + static_cast<double>(r.rx0) * scale;
        const double ry0 = static_cast<double>(y0) + static_cast<double>(r.ry0) * scale;
        const double rx1 = static_cast<double>(x0) + static_cast<double>(r.rx1) * scale;
        const double ry1 = static_cast<double>(y0) + static_cast<double>(r.ry1) * scale;
        out.move_to(rx0, ry0);
        out.line_to(rx1, ry0);
        out.line_to(rx1, ry1);
        out.line_to(rx0, ry1);
        out.close();
    }
    return out;
}

doc::VectorPath offset_path_native(const doc::VectorPath& path, double delta_px) {
    if (path.segments.empty() || std::abs(delta_px) < 1e-6) {
        return path;
    }
    std::vector<DocumentCoord> poly;
    for (const auto& s : path.segments) {
        if (s.cmd == doc::PathCmd::MoveTo || s.cmd == doc::PathCmd::LineTo) {
            poly.push_back({s.x1, s.y1});
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            poly.push_back({s.x3, s.y3});
        }
    }
    if (poly.size() >= 2 &&
        std::abs(poly.front().x - poly.back().x) < 1e-6 &&
        std::abs(poly.front().y - poly.back().y) < 1e-6) {
        poly.pop_back();
    }
    if (poly.size() < 3) {
        return path;
    }

    // Signed area (screen coords Y-down: > 0 means clockwise)
    double area2 = 0.0;
    const std::size_t n = poly.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto& a = poly[i];
        const auto& b = poly[(i + 1) % n];
        area2 += (a.x * b.y - b.x * a.y);
    }
    const double orient = (area2 >= 0.0) ? 1.0 : -1.0;

    struct OffsetLine {
        DocumentCoord p;
        DocumentCoord dir;
    };
    std::vector<OffsetLine> lines;
    lines.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& a = poly[i];
        const auto& b = poly[(i + 1) % n];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-9) {
            continue;
        }
        const double ux = dx / len;
        const double uy = dy / len;
        // Outward normal for screen-space CW polygon is (uy, -ux)
        const double nx = orient * uy;
        const double ny = -orient * ux;
        lines.push_back(OffsetLine{{a.x + nx * delta_px, a.y + ny * delta_px}, {ux, uy}});
    }
    if (lines.size() < 3) {
        return path;
    }

    doc::VectorPath out;
    out.fill = path.fill;
    out.stroke = path.stroke;
    const std::size_t m = lines.size();
    for (std::size_t i = 0; i < m; ++i) {
        const OffsetLine& l1 = lines[(i + m - 1) % m];
        const OffsetLine& l2 = lines[i];
        const double cross = l1.dir.x * l2.dir.y - l1.dir.y * l2.dir.x;
        DocumentCoord pt = l2.p;
        if (std::abs(cross) > 1e-6) {
            const double rx = l2.p.x - l1.p.x;
            const double ry = l2.p.y - l1.p.y;
            const double t = (rx * l2.dir.y - ry * l2.dir.x) / cross;
            pt = DocumentCoord{l1.p.x + l1.dir.x * t, l1.p.y + l1.dir.y * t};
        }
        if (i == 0) out.move_to(pt.x, pt.y);
        else out.line_to(pt.x, pt.y);
    }
    out.close();
    return out;
}

} // namespace omega::tools
