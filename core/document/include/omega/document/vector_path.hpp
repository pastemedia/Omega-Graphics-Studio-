// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace omega::doc {

struct ColorRgba {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

enum class FillRule : uint8_t { NonZero, EvenOdd };
enum class LineCap : uint8_t { Butt, Round, Square };
enum class LineJoin : uint8_t { Miter, Round, Bevel };
enum class PaintKind : uint8_t { Solid, LinearGradient, RadialGradient };

struct GradientStop {
    double offset = 0.0;
    ColorRgba color{};
};

struct LinearGradient {
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 100.0;
    double y2 = 0.0;
    std::vector<GradientStop> stops{};
};

struct RadialGradient {
    double cx = 50.0;
    double cy = 50.0;
    double r = 50.0;
    std::vector<GradientStop> stops{};
};

enum class PathCmd : uint8_t { MoveTo, LineTo, CubicTo, Close };

struct PathSegment {
    PathCmd cmd = PathCmd::MoveTo;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    double x3 = 0.0;
    double y3 = 0.0;
};

struct FillStyle {
    ColorRgba color{};
    FillRule rule = FillRule::NonZero;
    PaintKind kind = PaintKind::Solid;
    std::optional<LinearGradient> linear_gradient = std::nullopt;
    std::optional<RadialGradient> radial_gradient = std::nullopt;
};

struct StrokeStyle {
    ColorRgba color{};
    double width = 1.0;
    LineCap cap = LineCap::Butt;
    LineJoin join = LineJoin::Miter;
    double miter_limit = 4.0;
    std::vector<double> dash_array{};
    double dash_offset = 0.0;
};

struct VectorPath {
    std::vector<PathSegment> segments;
    std::optional<FillStyle> fill;
    std::optional<StrokeStyle> stroke;

    void move_to(double x, double y) {
        segments.push_back(PathSegment{PathCmd::MoveTo, x, y, 0.0, 0.0, 0.0, 0.0});
    }
    void line_to(double x, double y) {
        segments.push_back(PathSegment{PathCmd::LineTo, x, y, 0.0, 0.0, 0.0, 0.0});
    }
    void cubic_to(double cx1, double cy1, double cx2, double cy2, double x, double y) {
        segments.push_back(PathSegment{PathCmd::CubicTo, cx1, cy1, cx2, cy2, x, y});
    }
    void close() { segments.push_back(PathSegment{PathCmd::Close, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0}); }
};

} // namespace omega::doc
