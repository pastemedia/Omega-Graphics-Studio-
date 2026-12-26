// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/json.hpp"
#include "omega/render/render_backend.hpp"

#include <array>
#include "omega/foundation/geometry.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omega::compositor {

struct MaskRegion {
    static constexpr size_t pointLimit=512;
    int shape=0; // full, ellipse, rectangle, linear gradient, brush
    int operation=0; // add, subtract, intersect
    double cx=50,cy=50,rx=35,ry=35,soft=30,angle=0;
    bool inverse=false;
    std::vector<DocumentCoord> stroke; // fractional positions in the source frame
};

struct FilterMask : MaskRegion {
    static constexpr size_t limit=32;
    Rect2d frame{0,0,1,1};
    std::vector<MaskRegion> additional;
    bool active() const {return shape||!additional.empty();}
};

// Prepared once per render pass. Branch bounds skip distant parts of a stroke.
class MaskSampler {
    struct Branch {
        double left,top,right,bottom;
        size_t begin,end,next;
    };
    struct Part {
        MaskRegion region;
        Transform2d map;
        std::vector<Branch> branches;
        void index(size_t begin,size_t end);
        double coverage(double x,double y) const;
    };
    std::vector<Part> parts_;
public:
    MaskSampler(const FilterMask* mask,Transform2d deviceToLayer);
    double coverage(double x,double y) const;
};

struct DevelopSettings {
    double temperature = 0.0;        // -100..+100 (cool blue .. warm amber)
    double tint = 0.0;               // -100..+100 (green .. magenta)
    double exposure_ev = 0.0;        // -5.0..+5.0 stops
    double contrast = 0.0;           // -100..+100
    double highlights = 0.0;         // -100..+100
    double shadows = 0.0;            // -100..+100
    double whites = 0.0;             // -100..+100
    double blacks = 0.0;             // -100..+100
    double clarity = 0.0;            // -100..+100 (3x3 local contrast)
    double vibrance = 0.0;           // -100..+100 (skin/high-sat protected)
    double saturation = 0.0;         // -100..+100
    double split_shadow_hue = 220.0; // 0..360 deg
    double split_shadow_sat = 0.0;   // 0..100
    double split_highlight_hue = 45.0; // 0..360 deg
    double split_highlight_sat = 0.0;  // 0..100
    double vignette = 0.0;           // -100..+100 (negative darkens edges)

    [[nodiscard]] bool is_identity() const noexcept;
    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static DevelopSettings from_json(const JsonValue& j);
};

struct DevelopPreset {
    std::string id{};
    std::string name{};
    std::string category{};
    DevelopSettings settings{};
};

struct HistogramData {
    std::array<uint32_t, 256> r{};
    std::array<uint32_t, 256> g{};
    std::array<uint32_t, 256> b{};
    std::array<uint32_t, 256> luma{};
    uint32_t max_count = 0;
    double clipped_shadows_pct = 0.0;
    double clipped_highlights_pct = 0.0;
    uint64_t total_pixels = 0;
};

class DevelopPipeline {
public:
    [[nodiscard]] static std::vector<DevelopPreset> presets();
    [[nodiscard]] static std::optional<DevelopPreset> find_preset(std::string_view id);
    [[nodiscard]] static HistogramData compute_histogram(const render::RenderSurface& surface);

    // Applies DevelopSettings non-destructively over a premultiplied RGBA8 surface.
    static void apply(render::RenderSurface& surface, const DevelopSettings& settings,
                      float opacity = 1.0f, const render::RenderSurface* mask = nullptr, int zone = 0,
                      const FilterMask* spatial = nullptr, Transform2d deviceToLayer = {});
};

} // namespace omega::compositor
