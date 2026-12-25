// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/trace_studio.hpp"

#include "omega/formats/svg_sanitizer.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/tools/pen_node_editor.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace omega::workers {

namespace {
constexpr int64_t kMaxTracePixels = 36'000'000LL; // resource cap (~144 MB RGBA)

std::vector<uint8_t> flatten_layer_rgba(const doc::Layer& layer, int32_t width, int32_t height) {
    const doc::SparseTileBuffer snap = layer.raster.tiles.snapshot();
    std::vector<uint8_t> rgba(
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U, 0);
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            const doc::Rgba8 p = snap.get_pixel(x, y);
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4U;
            rgba[idx + 0] = p.r;
            rgba[idx + 1] = p.g;
            rgba[idx + 2] = p.b;
            rgba[idx + 3] = p.a;
        }
    }
    return rgba;
}

uint32_t count_nodes(const std::vector<doc::VectorPath>& paths) {
    uint32_t total = 0;
    for (const auto& p : paths) {
        for (const auto& s : p.segments) {
            if (s.cmd != doc::PathCmd::Close) {
                ++total;
            }
        }
    }
    return total;
}
} // namespace

TraceStudioSettings TraceStudioSettings::for_preset(VTracerPreset preset) {
    TraceStudioSettings s;
    s.preset = preset;
    switch (preset) {
    case VTracerPreset::LineArt:
        s.binary_mode = true;
        s.color_precision = 2;
        s.speckle_filter_area = 2;
        s.max_node_warning = 25000;
        break;
    case VTracerPreset::FlatIllustration:
        s.binary_mode = false;
        s.color_precision = 5;
        s.speckle_filter_area = 4;
        s.max_node_warning = 25000;
        break;
    case VTracerPreset::PhotoStylization:
        s.binary_mode = false;
        s.color_precision = 3;
        s.speckle_filter_area = 8;
        s.max_node_warning = 30000;
        break;
    case VTracerPreset::Logo:
    default:
        s.binary_mode = false;
        s.color_precision = 6;
        s.speckle_filter_area = 4;
        s.max_node_warning = 20000;
        break;
    }
    return s;
}

Result<TracePreviewResult> TraceStudioController::generate_split_preview(
    const doc::Layer& source_raster, int32_t width, int32_t height,
    const TraceStudioSettings& settings, double split_ratio) {
    if (source_raster.common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "Trace preview requires a raster layer"};
    }
    if (width <= 0 || height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Trace preview dimensions must be positive"};
    }

    const int32_t max_dim = std::max(16, settings.preview_max_dim);
    const double scale =
        std::min(1.0, static_cast<double>(max_dim) / static_cast<double>(std::max(width, height)));
    const int32_t pw = std::max(1, static_cast<int32_t>(std::lround(width * scale)));
    const int32_t ph = std::max(1, static_cast<int32_t>(std::lround(height * scale)));

    const doc::SparseTileBuffer snap = source_raster.raster.tiles.snapshot();
    std::vector<uint8_t> proxy(static_cast<std::size_t>(pw) * static_cast<std::size_t>(ph) * 4U, 0);
    for (int32_t y = 0; y < ph; ++y) {
        const int32_t sy = std::min(height - 1, static_cast<int32_t>(static_cast<double>(y) / scale));
        for (int32_t x = 0; x < pw; ++x) {
            const int32_t sx =
                std::min(width - 1, static_cast<int32_t>(static_cast<double>(x) / scale));
            const doc::Rgba8 p = snap.get_pixel(sx, sy);
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(pw) +
                 static_cast<std::size_t>(x)) *
                4U;
            proxy[idx + 0] = p.r;
            proxy[idx + 1] = p.g;
            proxy[idx + 2] = p.b;
            proxy[idx + 3] = p.a;
        }
    }

    VTracerOptions opts;
    opts.binary_mode = settings.binary_mode;
    opts.preset = settings.preset;
    opts.color_precision = settings.color_precision;
    opts.speckle_filter_area = settings.speckle_filter_area;
    opts.max_node_warning = settings.max_node_warning;

    auto traced = VTracerAdapter::trace_rgba(proxy.data(), static_cast<uint32_t>(pw),
                                             static_cast<uint32_t>(ph), opts);
    if (!traced) {
        return traced.error();
    }

    std::vector<doc::VectorPath> paths = traced.value().vector_layer.vector.paths;
    if (settings.simplify_epsilon > 0.0) {
        for (auto& p : paths) {
            p = tools::simplify_path(p, settings.simplify_epsilon);
        }
    }

    // Render traced paths onto preview surface
    render::RenderSurface traced_surf(pw, ph);
    render::SoftwareRenderBackend sw;
    sw.begin_frame(traced_surf, {1.0f, 1.0f, 1.0f, 1.0f});
    for (const auto& p : paths) {
        sw.draw_vector_path(p, p.fill ? &(*p.fill) : nullptr, p.stroke ? &(*p.stroke) : nullptr,
                            Transform2d::identity(), 1.0f);
    }
    sw.end_frame();

    // Composite split view: left = original proxy, right = traced vectors
    const int32_t split_x =
        std::clamp(static_cast<int32_t>(std::lround(std::clamp(split_ratio, 0.0, 1.0) * pw)), 0, pw);
    render::RenderSurface split(pw, ph);
    for (int32_t y = 0; y < ph; ++y) {
        for (int32_t x = 0; x < pw; ++x) {
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(pw) +
                 static_cast<std::size_t>(x)) *
                4U;
            if (x < split_x) {
                split.rgba8[idx + 0] = proxy[idx + 0];
                split.rgba8[idx + 1] = proxy[idx + 1];
                split.rgba8[idx + 2] = proxy[idx + 2];
                split.rgba8[idx + 3] = proxy[idx + 3];
            } else {
                split.rgba8[idx + 0] = traced_surf.rgba8[idx + 0];
                split.rgba8[idx + 1] = traced_surf.rgba8[idx + 1];
                split.rgba8[idx + 2] = traced_surf.rgba8[idx + 2];
                split.rgba8[idx + 3] = traced_surf.rgba8[idx + 3];
            }
        }
    }

    TracePreviewResult out;
    out.split_surface = std::move(split);
    out.path_count = static_cast<uint32_t>(paths.size());
    out.node_count = (settings.simplify_epsilon > 0.0) ? count_nodes(paths) : traced.value().node_count;
    out.complexity_warning =
        settings.max_node_warning > 0 && out.node_count > settings.max_node_warning;
    out.proxy_scale = scale;
    return out;
}

Result<TraceCommitResult> TraceStudioController::commit_full_resolution_trace(
    doc::Document& doc, history::CommandDispatcher& dispatcher, Uuid source_layer_id,
    const TraceStudioSettings& settings) {
    const doc::Layer* src = doc.find_layer(source_layer_id);
    if (!src) {
        return Error{ErrorCode::NotFound, "Source raster layer not found"};
    }
    if (src->common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "Trace source layer must be a raster layer"};
    }
    const int64_t w = doc.pixel_dimensions.width;
    const int64_t h = doc.pixel_dimensions.height;
    if (w <= 0 || h <= 0 || (w * h) > kMaxTracePixels) {
        return Error{ErrorCode::ResourceLimit, "Document exceeds trace resolution resource cap"};
    }

    const std::vector<uint8_t> rgba =
        flatten_layer_rgba(*src, static_cast<int32_t>(w), static_cast<int32_t>(h));

    VTracerOptions opts;
    opts.binary_mode = settings.binary_mode;
    opts.preset = settings.preset;
    opts.color_precision = settings.color_precision;
    opts.speckle_filter_area = settings.speckle_filter_area;
    opts.max_node_warning = settings.max_node_warning;

    auto traced = VTracerAdapter::trace_rgba(rgba.data(), static_cast<uint32_t>(w),
                                             static_cast<uint32_t>(h), opts);
    if (!traced) {
        return traced.error();
    }

    doc::Layer vec_layer = std::move(traced.value().vector_layer);
    vec_layer.common.name = src->common.name + " (Traced)";
    vec_layer.common.transform = src->common.transform;
    if (settings.simplify_epsilon > 0.0) {
        for (auto& p : vec_layer.vector.paths) {
            p = tools::simplify_path(p, settings.simplify_epsilon);
        }
        vec_layer.vector.raw_svg = formats::serialize_paths_to_svg(
            vec_layer.vector.paths, static_cast<double>(w), static_cast<double>(h));
    }

    const Uuid new_id = vec_layer.common.id;
    const uint32_t path_count = static_cast<uint32_t>(vec_layer.vector.paths.size());
    const uint32_t node_count =
        (settings.simplify_epsilon > 0.0) ? count_nodes(vec_layer.vector.paths)
                                          : traced.value().node_count;
    const bool warning = settings.max_node_warning > 0 && node_count > settings.max_node_warning;

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(vec_layer)));
    auto res = dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Trace Image", std::move(steps)), false);
    if (!res) {
        return res.error();
    }

    TraceCommitResult out;
    out.vector_layer_id = new_id;
    out.path_count = path_count;
    out.node_count = node_count;
    out.complexity_warning = warning;
    return out;
}

} // namespace omega::workers
