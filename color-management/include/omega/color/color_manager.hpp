// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace omega::render {
struct RenderSurface;
}

namespace omega::color {

enum class ColorProfileId : uint8_t {
    Srgb,
    DisplayP3,
    AdobeRgb1998,
    LinearSrgb,
    CmykFogra39,
    CmykSwopV2,
    CustomIcc
};

enum class RenderingIntent : uint8_t {
    Perceptual,
    RelativeColorimetric,
    Saturation,
    AbsoluteColorimetric
};

struct SoftProofConfig {
    bool enabled = false;
    ColorProfileId proof_profile = ColorProfileId::CmykFogra39;
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;
    bool black_point_compensation = true;
    bool simulate_paper_white = false;
    bool gamut_warning = false;
    doc::Rgba8 gamut_alarm_color{160, 160, 160, 255};
};

struct SoftProofStats {
    uint64_t total_pixels = 0;
    uint64_t out_of_gamut_pixels = 0;
};

struct CmykColor {
    double c = 0.0;
    double m = 0.0;
    double y = 0.0;
    double k = 0.0;
};

class ColorManager {
public:
    [[nodiscard]] static bool is_using_lcms2() noexcept;
    [[nodiscard]] static std::string_view profile_display_name(ColorProfileId id) noexcept;
    [[nodiscard]] static ColorProfileId profile_from_name(std::string_view name) noexcept;
    [[nodiscard]] static std::string_view intent_to_string(RenderingIntent intent) noexcept;

    [[nodiscard]] static doc::ColorRgba transform_color(
        doc::ColorRgba straight_color, ColorProfileId src, ColorProfileId dst,
        RenderingIntent intent = RenderingIntent::RelativeColorimetric);

    [[nodiscard]] static doc::Rgba8 transform_rgb8(
        doc::Rgba8 straight_rgba, ColorProfileId src, ColorProfileId dst,
        RenderingIntent intent = RenderingIntent::RelativeColorimetric);

    [[nodiscard]] static CmykColor rgb_to_cmyk(doc::ColorRgba straight_rgb,
                                               ColorProfileId src = ColorProfileId::Srgb);
    [[nodiscard]] static doc::ColorRgba cmyk_to_rgb(const CmykColor& cmyk,
                                                    ColorProfileId dst = ColorProfileId::Srgb);

    [[nodiscard]] static bool is_in_gamut(doc::ColorRgba straight_color, ColorProfileId src,
                                          ColorProfileId target_proof);

    // Assigns ICC profile metadata ONLY without altering pixel or vector color values.
    static Result<void> assign_profile(doc::Document& doc, ColorProfileId profile);

    // Converts all raster tiles, vector fills/strokes/gradients, fill layers, and text colors
    // from the document's current ICC profile into target_profile.
    static Result<void> convert_profile(
        doc::Document& doc, ColorProfileId target_profile,
        RenderingIntent intent = RenderingIntent::RelativeColorimetric,
        const std::function<bool()>& cancelled = {});

    // Applies live soft-proofing and optional out-of-gamut overlay to a premultiplied surface.
    static SoftProofStats apply_soft_proof(render::RenderSurface& surface,
                                           ColorProfileId doc_profile,
                                           const SoftProofConfig& config);
};

} // namespace omega::color
