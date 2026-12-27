// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"

#include <optional>
#include <vector>

namespace omega::tools {

enum class AlignEdge : uint8_t { Left, CenterX, Right, Top, CenterY, Bottom };
enum class DistributeAxis : uint8_t { Horizontal, Vertical };

enum class AlignReference : uint8_t {
    SelectionBounds,
    KeyObject,
    FirstSelected,
    LastSelected,
    Artboard,
    Canvas,
    ActiveSelection
};

enum class DistributeMode : uint8_t {
    LeftEdges,
    HorizontalCenters,
    RightEdges,
    TopEdges,
    VerticalCenters,
    BottomEdges,
    HorizontalSpacing,
    VerticalSpacing
};

enum class MatchSizeMode : uint8_t { Width, Height, Both };

enum class ZOrderAction : uint8_t { BringToFront, BringForward, SendBackward, SendToBack };

struct AlignOptions {
    AlignReference reference = AlignReference::SelectionBounds;
    std::optional<Uuid> key_object_id = std::nullopt;
    std::optional<Uuid> artboard_id = std::nullopt;
    std::optional<Rect2d> active_selection_rect = std::nullopt;
    bool use_preview_bounds = false;
    bool snap_to_pixel_grid = false;
    bool skip_locked = true;
};

struct DistributeOptions {
    AlignReference reference = AlignReference::SelectionBounds;
    std::optional<Uuid> key_object_id = std::nullopt;
    std::optional<Uuid> artboard_id = std::nullopt;
    std::optional<Rect2d> active_selection_rect = std::nullopt;
    std::optional<double> fixed_spacing_px = std::nullopt;
    bool use_preview_bounds = false;
    bool snap_to_pixel_grid = false;
    bool skip_locked = true;
};

struct GridArrangeOptions {
    int columns = 0; // 0 = auto ceil(sqrt(N))
    double gap_x = 16.0;
    double gap_y = 16.0;
    AlignEdge cell_align_x = AlignEdge::CenterX;
    AlignEdge cell_align_y = AlignEdge::CenterY;
    bool uniform_cell_size = true;
    bool sort_by_position = true;
    bool use_preview_bounds = false;
    bool snap_to_pixel_grid = false;
    bool skip_locked = true;
};

struct RadialArrangeOptions {
    std::optional<DocumentCoord> center = std::nullopt; // nullopt = selection union center
    double radius = 120.0;
    double start_angle_deg = -90.0;
    double sweep_angle_deg = 360.0;
    bool rotate_to_tangent = false;
    bool use_preview_bounds = false;
    bool snap_to_pixel_grid = false;
    bool skip_locked = true;
};

[[nodiscard]] Rect2d compute_layer_world_bounds(const doc::Document& doc, const doc::Layer& layer,
                                                bool use_preview_bounds = false);

Result<void> align_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                          const std::vector<Uuid>& layer_ids, AlignEdge edge);

Result<void> distribute_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, DistributeAxis axis);

Result<void> align_layers_advanced(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                   const std::vector<Uuid>& layer_ids, AlignEdge edge,
                                   const AlignOptions& opts = {});

Result<void> distribute_layers_advanced(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                        const std::vector<Uuid>& layer_ids, DistributeMode mode,
                                        const DistributeOptions& opts = {});

Result<void> match_layer_sizes(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, MatchSizeMode mode,
                               const AlignOptions& opts = {});

Result<void> arrange_in_grid(doc::Document& doc, history::CommandDispatcher& dispatcher,
                             const std::vector<Uuid>& layer_ids,
                             const GridArrangeOptions& opts = {});

Result<void> arrange_in_circle(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids,
                               const RadialArrangeOptions& opts = {});

Result<void> arrange_z_order(doc::Document& doc, history::CommandDispatcher& dispatcher,
                             const std::vector<Uuid>& layer_ids, ZOrderAction action);

} // namespace omega::tools
