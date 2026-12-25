// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/vtracer_adapter.hpp"

#include "omega/formats/svg_sanitizer.hpp"
#include "omega_vtracer.h"

namespace omega::workers {

Result<VTracerOutput> VTracerAdapter::trace_rgba(const uint8_t* premul_rgba, uint32_t width,
                                                 uint32_t height, const VTracerOptions& options) {
    if (!premul_rgba || width == 0 || height == 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid RGBA input for VTracer"};
    }
    OmegaVTracerConfig cfg{};
    cfg.mode = options.binary_mode ? OMEGA_TRACE_BINARY : OMEGA_TRACE_COLOR;
    cfg.preset = static_cast<uint32_t>(options.preset);
    cfg.color_precision = options.color_precision;
    cfg.speckle_filter_area = options.speckle_filter_area;
    cfg.max_node_warning = options.max_node_warning;

    OmegaVTracerResult raw{};
    const int32_t rc = omega_vtracer_trace_rgba(premul_rgba, width, height, &cfg, &raw);
    if (rc != 0 || !raw.svg_utf8) {
        omega_vtracer_free_result(&raw);
        return Error{ErrorCode::WorkerFailure, "VTracer Rust kernel failed with code " + std::to_string(rc)};
    }

    const std::string svg_raw(raw.svg_utf8);
    const uint32_t path_count = raw.path_count;
    const uint32_t node_count = raw.node_count;
    const bool warning = raw.complexity_warning != 0;
    omega_vtracer_free_result(&raw);

    auto sanitized = formats::sanitize_svg(svg_raw);
    VTracerOutput out;
    out.sanitized_svg = sanitized.sanitized_svg;
    out.path_count = path_count;
    out.node_count = node_count;
    out.complexity_warning = warning;

    out.vector_layer.common.name = "Traced Vector";
    out.vector_layer.common.kind = doc::LayerKind::Vector;
    out.vector_layer.vector.raw_svg = out.sanitized_svg;
    out.vector_layer.vector.paths = formats::parse_svg_paths(out.sanitized_svg);
    return out;
}

} // namespace omega::workers
