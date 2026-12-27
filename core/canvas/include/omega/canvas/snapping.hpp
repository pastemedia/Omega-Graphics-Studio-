// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/geometry.hpp"

#include <string>
#include <vector>

namespace omega::canvas {

struct SmartGuideLine {
    bool vertical = true;
    double position = 0.0;
    double span_start = 0.0;
    double span_end = 0.0;
    std::string label;
    bool is_spacing = false;
};

struct SnapConfig {
    bool enabled = true;
    double tolerance_viewport_px = 8.0;
    bool snap_to_guides = true;
    bool snap_to_artboards = true;
    bool snap_to_grid = false;
    bool snap_to_objects = true;
    bool snap_to_equal_spacing = true;
    double grid_spacing_px = 16.0;
};

struct SnapResult {
    DocumentCoord point{};
    bool snapped_x = false;
    bool snapped_y = false;
    std::string source_x;
    std::string source_y;
    std::vector<SmartGuideLine> smart_guides;
};

[[nodiscard]] Rect2d compute_layer_snap_bounds(const doc::Document& doc, const doc::Layer& layer);

SnapResult snap_point(const doc::Document& doc, DocumentCoord candidate, double zoom,
                      const SnapConfig& cfg);

SnapResult snap_rect_origin(const doc::Document& doc, Rect2d candidate_rect, double zoom,
                            const SnapConfig& cfg);

SnapResult snap_layer_rect(const doc::Document& doc, const Uuid& moving_layer_id,
                           Rect2d candidate_rect, double zoom, const SnapConfig& cfg);

SnapResult snap_layers_rect(const doc::Document& doc, const std::vector<Uuid>& moving_layer_ids,
                            Rect2d candidate_rect, double zoom, const SnapConfig& cfg);

} // namespace omega::canvas
