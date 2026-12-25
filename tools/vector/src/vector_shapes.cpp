// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/vector_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace omega::tools {

namespace {
constexpr double kKappa = 0.5522847498307936;

void flatten_cubic_pt(DocumentCoord p0, DocumentCoord p1, DocumentCoord p2, DocumentCoord p3,
                      int depth, std::vector<DocumentCoord>& out) {
    const double dx = p3.x - p0.x;
    const double dy = p3.y - p0.y;
    const double d1 = std::abs((p1.x - p3.x) * dy - (p1.y - p3.y) * dx);
    const double d2 = std::abs((p2.x - p3.x) * dy - (p2.y - p3.y) * dx);
    if (depth >= 7 || (d1 + d2) * (d1 + d2) <= 0.25 * (dx * dx + dy * dy + 1e-6)) {
        out.push_back(p3);
        return;
    }
    const DocumentCoord p01{(p0.x + p1.x) * 0.5, (p0.y + p1.y) * 0.5};
    const DocumentCoord p12{(p1.x + p2.x) * 0.5, (p1.y + p2.y) * 0.5};
    const DocumentCoord p23{(p2.x + p3.x) * 0.5, (p2.y + p3.y) * 0.5};
    const DocumentCoord p012{(p01.x + p12.x) * 0.5, (p01.y + p12.y) * 0.5};
    const DocumentCoord p123{(p12.x + p23.x) * 0.5, (p12.y + p23.y) * 0.5};
    const DocumentCoord p0123{(p012.x + p123.x) * 0.5, (p012.y + p123.y) * 0.5};
    flatten_cubic_pt(p0, p01, p012, p0123, depth + 1, out);
    flatten_cubic_pt(p0123, p123, p23, p3, depth + 1, out);
}

std::vector<std::vector<DocumentCoord>> flatten_subpaths(const doc::VectorPath& path) {
    std::vector<std::vector<DocumentCoord>> subpaths;
    std::vector<DocumentCoord> cur;
    DocumentCoord pen{};
    DocumentCoord start{};
    for (const auto& s : path.segments) {
        switch (s.cmd) {
        case doc::PathCmd::MoveTo:
            if (!cur.empty()) {
                subpaths.push_back(std::move(cur));
                cur.clear();
            }
            pen = {s.x1, s.y1};
            start = pen;
            cur.push_back(pen);
            break;
        case doc::PathCmd::LineTo:
            pen = {s.x1, s.y1};
            cur.push_back(pen);
            break;
        case doc::PathCmd::CubicTo:
            flatten_cubic_pt(pen, {s.x1, s.y1}, {s.x2, s.y2}, {s.x3, s.y3}, 0, cur);
            pen = {s.x3, s.y3};
            break;
        case doc::PathCmd::Close:
            if (!cur.empty()) {
                cur.push_back(start);
                subpaths.push_back(std::move(cur));
                cur.clear();
                pen = start;
            }
            break;
        }
    }
    if (!cur.empty()) {
        subpaths.push_back(std::move(cur));
    }
    return subpaths;
}

double dist_point_to_segment(DocumentCoord p, DocumentCoord a, DocumentCoord b) {
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double len2 = vx * vx + vy * vy;
    const double t = (len2 > 1e-12) ? std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len2, 0.0, 1.0) : 0.0;
    const double dx = p.x - (a.x + t * vx);
    const double dy = p.y - (a.y + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}
} // namespace

doc::VectorPath make_rectangle(Rect2d bounds, double corner_radius) {
    doc::VectorPath vp;
    const double r = std::clamp(corner_radius, 0.0, std::min(bounds.w, bounds.h) * 0.5);
    const double x0 = bounds.x;
    const double y0 = bounds.y;
    const double x1 = bounds.right();
    const double y1 = bounds.bottom();

    if (r <= 1e-6) {
        vp.move_to(x0, y0);
        vp.line_to(x1, y0);
        vp.line_to(x1, y1);
        vp.line_to(x0, y1);
        vp.close();
        return vp;
    }

    const double k = r * kKappa;
    vp.move_to(x0 + r, y0);
    vp.line_to(x1 - r, y0);
    vp.cubic_to(x1 - r + k, y0, x1, y0 + r - k, x1, y0 + r);
    vp.line_to(x1, y1 - r);
    vp.cubic_to(x1, y1 - r + k, x1 - r + k, y1, x1 - r, y1);
    vp.line_to(x0 + r, y1);
    vp.cubic_to(x0 + r - k, y1, x0, y1 - r + k, x0, y1 - r);
    vp.line_to(x0, y0 + r);
    vp.cubic_to(x0, y0 + r - k, x0 + r - k, y0, x0 + r, y0);
    vp.close();
    return vp;
}

doc::VectorPath make_ellipse(Rect2d bounds) {
    doc::VectorPath vp;
    const double rx = bounds.w * 0.5;
    const double ry = bounds.h * 0.5;
    const double cx = bounds.x + rx;
    const double cy = bounds.y + ry;
    const double kx = rx * kKappa;
    const double ky = ry * kKappa;

    vp.move_to(cx, cy - ry);
    vp.cubic_to(cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    vp.cubic_to(cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    vp.cubic_to(cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    vp.cubic_to(cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    vp.close();
    return vp;
}

doc::VectorPath make_regular_polygon(DocumentCoord center, double radius, int sides,
                                     double rotation_rad) {
    doc::VectorPath vp;
    const int n = std::max(3, sides);
    for (int i = 0; i < n; ++i) {
        const double ang =
            rotation_rad - std::numbers::pi * 0.5 + (2.0 * std::numbers::pi * i) / n;
        const double x = center.x + radius * std::cos(ang);
        const double y = center.y + radius * std::sin(ang);
        if (i == 0) vp.move_to(x, y);
        else vp.line_to(x, y);
    }
    vp.close();
    return vp;
}

doc::VectorPath make_star(DocumentCoord center, double outer_radius, double inner_radius,
                          int points, double rotation_rad) {
    doc::VectorPath vp;
    const int n = std::max(3, points);
    for (int i = 0; i < n * 2; ++i) {
        const double r = (i % 2 == 0) ? outer_radius : inner_radius;
        const double ang =
            rotation_rad - std::numbers::pi * 0.5 + (std::numbers::pi * i) / n;
        const double x = center.x + r * std::cos(ang);
        const double y = center.y + r * std::sin(ang);
        if (i == 0) vp.move_to(x, y);
        else vp.line_to(x, y);
    }
    vp.close();
    return vp;
}

Rect2d compute_path_bounds(const doc::VectorPath& path) noexcept {
    if (path.segments.empty()) {
        return Rect2d{};
    }
    double min_x = std::numeric_limits<double>::max();
    double min_y = std::numeric_limits<double>::max();
    double max_x = std::numeric_limits<double>::lowest();
    double max_y = std::numeric_limits<double>::lowest();
    bool any = false;
    auto incl = [&](double x, double y) {
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
        any = true;
    };
    for (const auto& s : path.segments) {
        if (s.cmd == doc::PathCmd::MoveTo || s.cmd == doc::PathCmd::LineTo) {
            incl(s.x1, s.y1);
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            incl(s.x1, s.y1);
            incl(s.x2, s.y2);
            incl(s.x3, s.y3);
        }
    }
    if (!any) return Rect2d{};
    return Rect2d{min_x, min_y, max_x - min_x, max_y - min_y};
}

bool hit_test_path(const doc::VectorPath& path, DocumentCoord pt, double tolerance) {
    if (path.segments.empty()) {
        return false;
    }
    const auto subpaths = flatten_subpaths(path);
    // Boundary check
    for (const auto& sp : subpaths) {
        for (std::size_t i = 0; i + 1 < sp.size(); ++i) {
            if (dist_point_to_segment(pt, sp[i], sp[i + 1]) <= tolerance) {
                return true;
            }
        }
    }
    // Interior fill check
    const doc::FillRule rule = path.fill ? path.fill->rule : doc::FillRule::NonZero;
    int crossings = 0;
    int winding = 0;
    for (const auto& sp : subpaths) {
        for (std::size_t i = 0; i + 1 < sp.size(); ++i) {
            const DocumentCoord a = sp[i];
            const DocumentCoord b = sp[i + 1];
            if ((a.y <= pt.y && b.y > pt.y) || (b.y <= pt.y && a.y > pt.y)) {
                const double t = (pt.y - a.y) / (b.y - a.y);
                const double ix = a.x + t * (b.x - a.x);
                if (ix > pt.x) {
                    ++crossings;
                    winding += (b.y > a.y) ? 1 : -1;
                }
            }
        }
    }
    return (rule == doc::FillRule::EvenOdd) ? ((crossings % 2) == 1) : (winding != 0);
}

} // namespace omega::tools
