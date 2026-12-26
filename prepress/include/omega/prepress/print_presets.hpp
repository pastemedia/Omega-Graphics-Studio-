// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/color/color_manager.hpp"
#include "omega/document/document.hpp"
#include "omega/foundation/geometry.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omega::prepress {

enum class PrintCategory : uint8_t {
    Offset,
    Digital,
    UvPrint,
    FlexBanner,
    StickerDieCut,
    Dtf,
    Sublimation,
    Signage,
    Packaging
};

struct BleedMargins {
    double top_mm = 3.0;
    double right_mm = 3.0;
    double bottom_mm = 3.0;
    double left_mm = 3.0;

    static constexpr BleedMargins uniform(double mm) noexcept {
        return BleedMargins{mm, mm, mm, mm};
    }
};

struct SafeMargins {
    double top_mm = 5.0;
    double right_mm = 5.0;
    double bottom_mm = 5.0;
    double left_mm = 5.0;

    static constexpr SafeMargins uniform(double mm) noexcept {
        return SafeMargins{mm, mm, mm, mm};
    }
};

struct PrintMarksConfig {
    bool crop_marks = true;
    bool bleed_marks = false;
    bool registration_marks = true;
    bool color_bars = false;
    bool page_info = true;
    double mark_offset_mm = 3.0;
    double mark_length_mm = 6.0;
    double mark_stroke_pt = 0.25;
};

struct PrintPreset {
    std::string id{};
    std::string name{};
    PrintCategory category = PrintCategory::Offset;
    PhysicalSize trim_size{210.0, 297.0, PhysicalUnit::Millimeters};
    double dpi = 300.0;
    BleedMargins bleed{};
    SafeMargins safe{};
    PrintMarksConfig marks{};
    color::ColorProfileId target_profile = color::ColorProfileId::CmykFogra39;
    double min_effective_dpi = 250.0;
    std::string notes{};
};

struct PageBoxesPt {
    Rect2d media_box{};
    Rect2d bleed_box{};
    Rect2d trim_box{};
    Rect2d safe_box{};
};

[[nodiscard]] constexpr double mm_to_pt(double mm) noexcept { return mm * 72.0 / 25.4; }
[[nodiscard]] constexpr double px_to_pt(double px, double dpi) noexcept {
    return (dpi > 0.0) ? (px * 72.0 / dpi) : px;
}

class PrintPresetCatalog {
public:
    [[nodiscard]] static std::vector<PrintPreset> all_presets();
    [[nodiscard]] static std::optional<PrintPreset> find_by_id(std::string_view id);
    [[nodiscard]] static std::string_view category_name(PrintCategory cat) noexcept;
    [[nodiscard]] static doc::Document create_document_from_preset(const PrintPreset& preset,
                                                                   std::string title);
};

[[nodiscard]] PageBoxesPt compute_page_boxes_pt(const doc::Document& doc,
                                                const BleedMargins& bleed,
                                                const SafeMargins& safe,
                                                const PrintMarksConfig& marks);

[[nodiscard]] std::vector<doc::VectorPath> generate_print_marks_paths(
    const PageBoxesPt& boxes, const PrintMarksConfig& marks);

[[nodiscard]] double effective_dpi(const doc::Document& doc, const Transform2d& world);
[[nodiscard]] double compute_layer_effective_dpi(const doc::Document& doc, const doc::Layer& layer);

} // namespace omega::prepress
