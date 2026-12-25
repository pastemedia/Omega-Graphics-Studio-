// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/render/render_backend.hpp"

namespace omega::render {

class SkiaRenderBackend final : public IRenderBackend {
public:
    std::string_view name() const noexcept override { return "skia-cpu"; }
    bool is_gpu_accelerated() const noexcept override { return false; }

    void begin_frame(RenderSurface& target, doc::ColorRgba clear_color) override;
    void draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                          float opacity, doc::BlendMode mode) override;
    void draw_vector_path(const doc::VectorPath& path, const doc::FillStyle* fill,
                          const doc::StrokeStyle* stroke, const Transform2d& xform,
                          float opacity) override;
    void draw_glyph_run(const typo::ShapedGlyphRun& run, const doc::FillStyle& fill,
                        const Transform2d& xform, float opacity) override;
    void push_clip_path(const doc::VectorPath& clip) override;
    void push_layer_group(float opacity, doc::BlendMode mode, const Rect2d& bounds) override;
    void pop_state() override;
    void end_frame() override;
    bool check_device_health() override;
    void simulate_device_loss() noexcept;
    [[nodiscard]] bool is_using_cpu_fallback() const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    DeviceHealthGuard health_;
};

} // namespace omega::render
