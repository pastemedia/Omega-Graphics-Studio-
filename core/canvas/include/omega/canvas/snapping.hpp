// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/geometry.hpp"

#include <string>

namespace omega::canvas {

struct SnapConfig {
    bool enabled = true;
    double tolerance_viewport_px = 8.0;
    bool snap_to_guides = true;
    bool snap_to_artboards = true;
    bool snap_to_grid = false;
    double grid_spacing_px = 16.0;
};

struct SnapResult {
    DocumentCoord point{};
    bool snapped_x = false;
    bool snapped_y = false;
    std::string source_x;
    std::string source_y;
};

SnapResult snap_point(const doc::Document& doc, DocumentCoord candidate, double zoom,
                      const SnapConfig& cfg);

SnapResult snap_rect_origin(const doc::Document& doc, Rect2d candidate_rect, double zoom,
                            const SnapConfig& cfg);

} // namespace omega::canvas
