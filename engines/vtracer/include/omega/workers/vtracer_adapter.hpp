// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <string>

namespace omega::workers {

enum class VTracerPreset : uint8_t { Logo, LineArt, FlatIllustration, PhotoStylization };

struct VTracerOptions {
    bool binary_mode = false;
    VTracerPreset preset = VTracerPreset::Logo;
    uint32_t color_precision = 6;
    uint32_t speckle_filter_area = 4;
    uint32_t max_node_warning = 20000;
};

struct VTracerOutput {
    doc::Layer vector_layer;
    std::string sanitized_svg;
    uint32_t path_count = 0;
    uint32_t node_count = 0;
    bool complexity_warning = false;
};

class VTracerAdapter {
public:
    static Result<VTracerOutput> trace_rgba(const uint8_t* premul_rgba, uint32_t width,
                                            uint32_t height, const VTracerOptions& options = {});
};

} // namespace omega::workers
