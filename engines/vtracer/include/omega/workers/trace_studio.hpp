// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/render/render_backend.hpp"
#include "omega/workers/vtracer_adapter.hpp"

#include <cstdint>

namespace omega::workers {

struct TraceStudioSettings {
    VTracerPreset preset = VTracerPreset::Logo;
    bool binary_mode = false;
    uint32_t color_precision = 6;
    uint32_t speckle_filter_area = 4;
    uint32_t max_node_warning = 20000;
    double simplify_epsilon = 0.0;
    int32_t preview_max_dim = 512;
    int32_t debounce_ms = 120;
    bool preserve_source_layer = true;
    bool hide_source_on_commit = false;

    static TraceStudioSettings for_preset(VTracerPreset preset);
};

struct TracePreviewResult {
    render::RenderSurface split_surface;
    uint32_t path_count = 0;
    uint32_t node_count = 0;
    bool complexity_warning = false;
    double proxy_scale = 1.0;
};

struct TraceCommitResult {
    Uuid vector_layer_id{};
    uint32_t path_count = 0;
    uint32_t node_count = 0;
    bool complexity_warning = false;
};

class TraceStudioController {
public:
    static Result<TracePreviewResult> generate_split_preview(const doc::Layer& source_raster,
                                                             int32_t width, int32_t height,
                                                             const TraceStudioSettings& settings,
                                                             double split_ratio = 0.5);

    static Result<TraceCommitResult> commit_full_resolution_trace(
        doc::Document& doc, history::CommandDispatcher& dispatcher, Uuid source_layer_id,
        const TraceStudioSettings& settings);
};

} // namespace omega::workers
