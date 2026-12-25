// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/document/tile_buffer.hpp"
#include "omega/document/vector_path.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace omega::render {

enum class RenderIntent : uint8_t { InteractiveDisplay, HighQualityExport, SoftProof };

struct ViewportRenderRequest {
    Rect2d visible_doc_rect{};
    Transform2d doc_to_device = Transform2d::identity();
    double zoom_factor = 1.0;
    RenderIntent intent = RenderIntent::InteractiveDisplay;
    bool enable_soft_proof = false;
    bool highlight_gamut_warning = false;
    std::string proof_profile_name = "ISO Coated v2 (FOGRA39 CMYK Simulation)";
};

struct RenderSurface {
    int32_t width = 0;
    int32_t height = 0;
    // Premultiplied RGBA8 pixels: width * height * 4 bytes.
    std::vector<uint8_t> rgba8;

    RenderSurface() = default;
    RenderSurface(int32_t w, int32_t h)
        : width(w),
          height(h),
          rgba8(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4U, 0) {}

    [[nodiscard]] doc::Rgba8 get_pixel(int32_t x, int32_t y) const noexcept {
        if (x < 0 || y < 0 || x >= width || y >= height) {
            return doc::Rgba8{};
        }
        const std::size_t idx =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
             static_cast<std::size_t>(x)) *
            4U;
        return doc::Rgba8{rgba8[idx], rgba8[idx + 1], rgba8[idx + 2], rgba8[idx + 3]};
    }
};

struct TileImageView {
    const uint8_t* premul_rgba8 = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    int32_t origin_x = 0;
    int32_t origin_y = 0;
};

struct DeviceHealthGuard {
    bool gpu_healthy = true;
    bool fallback_active = false;
    uint32_t loss_count = 0;

    void report_device_loss() noexcept {
        gpu_healthy = false;
        ++loss_count;
    }

    void recover_to_cpu_fallback() noexcept {
        fallback_active = true;
        gpu_healthy = true;
    }
};

// Engine-agnostic render abstraction (ADR-003).
class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;
    [[nodiscard]] virtual bool is_gpu_accelerated() const noexcept = 0;

    virtual void begin_frame(RenderSurface& target, doc::ColorRgba clear_color) = 0;
    virtual void draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                                  float opacity, doc::BlendMode mode) = 0;
    virtual void draw_vector_path(const doc::VectorPath& path, const doc::FillStyle* fill,
                                  const doc::StrokeStyle* stroke, const Transform2d& xform,
                                  float opacity) = 0;
    virtual void draw_glyph_run(const typo::ShapedGlyphRun& run, const doc::FillStyle& fill,
                                const Transform2d& xform, float opacity) = 0;
    virtual void push_clip_path(const doc::VectorPath& clip) = 0;
    virtual void push_layer_group(float opacity, doc::BlendMode mode, const Rect2d& bounds) = 0;
    virtual void pop_state() = 0;
    virtual void end_frame() = 0;

    virtual bool check_device_health() = 0;
};

} // namespace omega::render
