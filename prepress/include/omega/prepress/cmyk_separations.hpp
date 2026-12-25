// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/color/color_manager.hpp"
#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"
#include "omega/render/render_backend.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace omega::prepress {

struct SpotChannel {
    std::string name{};
    doc::ColorRgba preview_rgb{1.0f, 0.0f, 1.0f, 1.0f};
    bool is_cut_contour = false;
    std::vector<uint8_t> plate{}; // 0 = no ink, 255 = solid spot ink (width * height)
};

struct CmykPlanarSurface {
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> c{};
    std::vector<uint8_t> m{};
    std::vector<uint8_t> y{};
    std::vector<uint8_t> k{};
    std::vector<uint8_t> alpha{};
    std::vector<SpotChannel> spots{};

    [[nodiscard]] static CmykPlanarSurface create(int32_t w, int32_t h);
    [[nodiscard]] static CmykPlanarSurface from_rgb_surface(
        const render::RenderSurface& rgb,
        color::ColorProfileId src_profile = color::ColorProfileId::Srgb,
        double max_ink_pct = 300.0);

    // Native CMYK planar Porter-Duff source-over compositing without RGB round-trip.
    void composite_over(const CmykPlanarSurface& top, float opacity = 1.0f);
    void add_spot_channel(SpotChannel channel);
    [[nodiscard]] double max_total_ink_pct() const noexcept;
};

enum class SeparationPlate : uint8_t {
    Cyan,
    Magenta,
    Yellow,
    Black,
    Spot,
    TotalInkCoverage
};

[[nodiscard]] render::RenderSurface render_separation_preview(
    const CmykPlanarSurface& cmyk, SeparationPlate plate, std::string_view spot_name = "",
    double ink_limit_pct = 300.0);

Result<std::size_t> export_cut_contour_svg(const doc::Document& doc,
                                           const std::filesystem::path& path,
                                           std::string_view spot_name = "CutContour");

} // namespace omega::prepress
