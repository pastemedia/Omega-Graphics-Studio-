// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/print_presets.hpp"

#include <algorithm>
#include <cmath>

namespace omega::prepress {

std::string_view PrintPresetCatalog::category_name(PrintCategory cat) noexcept {
    switch (cat) {
    case PrintCategory::Offset:
        return "Offset";
    case PrintCategory::Digital:
        return "Digital";
    case PrintCategory::UvPrint:
        return "UV Print";
    case PrintCategory::FlexBanner:
        return "Flex Banner";
    case PrintCategory::StickerDieCut:
        return "Sticker / Die-Cut";
    case PrintCategory::Dtf:
        return "DTF";
    case PrintCategory::Sublimation:
        return "Sublimation";
    case PrintCategory::Signage:
        return "Signage";
    case PrintCategory::Packaging:
        return "Packaging";
    }
    return "Offset";
}

std::vector<PrintPreset> PrintPresetCatalog::all_presets() {
    return {
        PrintPreset{"offset-a4", "Offset A4 Flyer (FOGRA39)", PrintCategory::Offset,
                    {210.0, 297.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(3.0),
                    SafeMargins::uniform(5.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 250.0,
                    "Standard ISO 216 A4 offset press sheet with 3mm bleed."},
        PrintPreset{"offset-business-card", "Business Card 85x55mm", PrintCategory::Offset,
                    {85.0, 55.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(3.0),
                    SafeMargins::uniform(4.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 250.0,
                    "EU/India standard business card."},
        PrintPreset{"digital-a4", "Digital Print A4", PrintCategory::Digital,
                    {210.0, 297.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(3.0),
                    SafeMargins::uniform(4.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 200.0,
                    "Short-run toner/inkjet digital print."},
        PrintPreset{"uv-flatbed-a3", "UV Flatbed Rigid A3", PrintCategory::UvPrint,
                    {297.0, 420.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(3.0),
                    SafeMargins::uniform(5.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 200.0,
                    "Acrylic, metal, or wood UV flatbed printing."},
        PrintPreset{"flex-banner-10x4ft", "Flex Banner 10x4 ft", PrintCategory::FlexBanner,
                    {120.0, 48.0, PhysicalUnit::Inches}, 72.0, BleedMargins::uniform(25.0),
                    SafeMargins::uniform(50.0), PrintMarksConfig{true, false, true, false, true, 10.0, 15.0, 0.5},
                    color::ColorProfileId::CmykFogra39, 60.0,
                    "Large-format outdoor flex/vinyl banner with hem/eyelet safe margin."},
        PrintPreset{"sticker-diecut-90mm", "Die-Cut Sticker 90x90mm", PrintCategory::StickerDieCut,
                    {90.0, 90.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(2.0),
                    SafeMargins::uniform(3.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 250.0,
                    "Kiss-cut/die-cut vinyl sticker with contour bleed."},
        PrintPreset{"dtf-sheet-300x400", "DTF Gang Sheet 300x400mm", PrintCategory::Dtf,
                    {300.0, 400.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(0.0),
                    SafeMargins::uniform(5.0), PrintMarksConfig{false, false, false, false, false, 0.0, 0.0, 0.25},
                    color::ColorProfileId::Srgb, 250.0,
                    "Direct-to-Film transparent transfer sheet."},
        PrintPreset{"sublimation-mug", "Sublimation Mug Wrap 210x95mm", PrintCategory::Sublimation,
                    {210.0, 95.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(3.0),
                    SafeMargins::uniform(4.0), PrintMarksConfig{},
                    color::ColorProfileId::Srgb, 250.0,
                    "11oz ceramic mug dye-sublimation wrap."},
        PrintPreset{"signage-600x900", "Indoor Signage 600x900mm", PrintCategory::Signage,
                    {600.0, 900.0, PhysicalUnit::Millimeters}, 150.0, BleedMargins::uniform(10.0),
                    SafeMargins::uniform(20.0), PrintMarksConfig{},
                    color::ColorProfileId::CmykFogra39, 120.0,
                    "Poster/foamboard display viewed from 1-2m."},
        PrintPreset{"packaging-carton", "Folding Carton Flat 300x200mm", PrintCategory::Packaging,
                    {300.0, 200.0, PhysicalUnit::Millimeters}, 300.0, BleedMargins::uniform(5.0),
                    SafeMargins::uniform(5.0), PrintMarksConfig{true, true, true, true, true, 3.0, 6.0, 0.25},
                    color::ColorProfileId::CmykFogra39, 250.0,
                    "Retail carton dieline with bleed, registration, and color bars."},
    };
}

std::optional<PrintPreset> PrintPresetCatalog::find_by_id(std::string_view id) {
    for (const auto& p : all_presets()) {
        if (p.id == id) {
            return p;
        }
    }
    return std::nullopt;
}

doc::Document PrintPresetCatalog::create_document_from_preset(const PrintPreset& preset,
                                                                std::string title) {
    doc::Document doc =
        doc::Document::create_from_physical(std::move(title), preset.trim_size, preset.dpi, preset.dpi);
    doc.icc_profile_name = std::string(color::ColorManager::profile_display_name(preset.target_profile));
    if (!doc.extra_metadata.is_object()) {
        doc.extra_metadata = JsonValue::make_object();
    }
    JsonValue pp = JsonValue::make_object();
    pp["preset_id"] = preset.id;
    pp["category"] = std::string(category_name(preset.category));
    pp["min_effective_dpi"] = preset.min_effective_dpi;
    JsonValue bleed = JsonValue::make_object();
    bleed["top_mm"] = preset.bleed.top_mm;
    bleed["right_mm"] = preset.bleed.right_mm;
    bleed["bottom_mm"] = preset.bleed.bottom_mm;
    bleed["left_mm"] = preset.bleed.left_mm;
    pp["bleed"] = std::move(bleed);
    JsonValue safe = JsonValue::make_object();
    safe["top_mm"] = preset.safe.top_mm;
    safe["right_mm"] = preset.safe.right_mm;
    safe["bottom_mm"] = preset.safe.bottom_mm;
    safe["left_mm"] = preset.safe.left_mm;
    pp["safe"] = std::move(safe);
    JsonValue marks = JsonValue::make_object();
    marks["crop_marks"] = preset.marks.crop_marks;
    marks["bleed_marks"] = preset.marks.bleed_marks;
    marks["registration_marks"] = preset.marks.registration_marks;
    marks["color_bars"] = preset.marks.color_bars;
    marks["page_info"] = preset.marks.page_info;
    pp["marks"] = std::move(marks);
    doc.extra_metadata["prepress"] = std::move(pp);
    return doc;
}

PageBoxesPt compute_page_boxes_pt(const doc::Document& doc, const BleedMargins& bleed,
                                  const SafeMargins& safe, const PrintMarksConfig& marks) {
    const double trim_w = px_to_pt(static_cast<double>(doc.pixel_dimensions.width), doc.dpi_x);
    const double trim_h = px_to_pt(static_cast<double>(doc.pixel_dimensions.height), doc.dpi_y);

    const double bl_l = mm_to_pt(std::max(0.0, bleed.left_mm));
    const double bl_r = mm_to_pt(std::max(0.0, bleed.right_mm));
    const double bl_t = mm_to_pt(std::max(0.0, bleed.top_mm));
    const double bl_b = mm_to_pt(std::max(0.0, bleed.bottom_mm));

    const bool has_marks =
        marks.crop_marks || marks.bleed_marks || marks.registration_marks || marks.color_bars ||
        marks.page_info;
    const double mark_pad =
        has_marks ? mm_to_pt(std::max(0.0, marks.mark_offset_mm) + std::max(0.0, marks.mark_length_mm) + 2.0)
                  : 0.0;

    PageBoxesPt boxes;
    boxes.trim_box = Rect2d{mark_pad + bl_l, mark_pad + bl_b, trim_w, trim_h};
    boxes.bleed_box = Rect2d{boxes.trim_box.x - bl_l, boxes.trim_box.y - bl_b,
                             trim_w + bl_l + bl_r, trim_h + bl_t + bl_b};
    boxes.media_box = Rect2d{0.0, 0.0, trim_w + bl_l + bl_r + 2.0 * mark_pad,
                             trim_h + bl_t + bl_b + 2.0 * mark_pad};

    const double sf_l = mm_to_pt(std::max(0.0, safe.left_mm));
    const double sf_r = mm_to_pt(std::max(0.0, safe.right_mm));
    const double sf_t = mm_to_pt(std::max(0.0, safe.top_mm));
    const double sf_b = mm_to_pt(std::max(0.0, safe.bottom_mm));
    boxes.safe_box = Rect2d{boxes.trim_box.x + sf_l, boxes.trim_box.y + sf_b,
                            std::max(0.0, trim_w - sf_l - sf_r),
                            std::max(0.0, trim_h - sf_t - sf_b)};
    return boxes;
}

std::vector<doc::VectorPath> generate_print_marks_paths(const PageBoxesPt& boxes,
                                                        const PrintMarksConfig& marks) {
    std::vector<doc::VectorPath> out;
    const double off = mm_to_pt(std::max(0.5, marks.mark_offset_mm));
    const double len = mm_to_pt(std::max(1.0, marks.mark_length_mm));
    const double sw = std::max(0.1, marks.mark_stroke_pt);

    auto make_line = [&](double x1, double y1, double x2, double y2) {
        doc::VectorPath p;
        p.move_to(x1, y1);
        p.line_to(x2, y2);
        p.stroke = doc::StrokeStyle{{0.0f, 0.0f, 0.0f, 1.0f}, sw};
        return p;
    };

    if (marks.crop_marks) {
        const double l = boxes.trim_box.x;
        const double r = boxes.trim_box.right();
        const double b = boxes.trim_box.y;
        const double t = boxes.trim_box.bottom();
        // Bottom-left
        out.push_back(make_line(l - off - len, b, l - off, b));
        out.push_back(make_line(l, b - off - len, l, b - off));
        // Bottom-right
        out.push_back(make_line(r + off, b, r + off + len, b));
        out.push_back(make_line(r, b - off - len, r, b - off));
        // Top-left
        out.push_back(make_line(l - off - len, t, l - off, t));
        out.push_back(make_line(l, t + off, l, t + off + len));
        // Top-right
        out.push_back(make_line(r + off, t, r + off + len, t));
        out.push_back(make_line(r, t + off, r, t + off + len));
    }

    if (marks.bleed_marks) {
        const double l = boxes.bleed_box.x;
        const double r = boxes.bleed_box.right();
        const double b = boxes.bleed_box.y;
        const double t = boxes.bleed_box.bottom();
        const double blen = len * 0.6;
        out.push_back(make_line(l - blen, b, l, b));
        out.push_back(make_line(r, b, r + blen, b));
        out.push_back(make_line(l - blen, t, l, t));
        out.push_back(make_line(r, t, r + blen, t));
    }

    if (marks.registration_marks) {
        const double rad = mm_to_pt(1.5);
        const double cross = rad * 1.6;
        const double cx = boxes.trim_box.x + boxes.trim_box.w * 0.5;
        const double cy = boxes.trim_box.y + boxes.trim_box.h * 0.5;
        const double gap = off + len * 0.5;
        const std::pair<double, double> centers[4] = {
            {cx, boxes.trim_box.y - gap},
            {cx, boxes.trim_box.bottom() + gap},
            {boxes.trim_box.x - gap, cy},
            {boxes.trim_box.right() + gap, cy},
        };
        for (const auto& [mx, my] : centers) {
            out.push_back(make_line(mx - cross, my, mx + cross, my));
            out.push_back(make_line(mx, my - cross, mx, my + cross));
            // Circle via 4 cubic Bézier segments
            constexpr double k = 0.5522847498;
            doc::VectorPath circ;
            circ.move_to(mx + rad, my);
            circ.cubic_to(mx + rad, my + rad * k, mx + rad * k, my + rad, mx, my + rad);
            circ.cubic_to(mx - rad * k, my + rad, mx - rad, my + rad * k, mx - rad, my);
            circ.cubic_to(mx - rad, my - rad * k, mx - rad * k, my - rad, mx, my - rad);
            circ.cubic_to(mx + rad * k, my - rad, mx + rad, my - rad * k, mx + rad, my);
            circ.close();
            circ.stroke = doc::StrokeStyle{{0.0f, 0.0f, 0.0f, 1.0f}, sw};
            out.push_back(std::move(circ));
        }
    }

    return out;
}

double effective_dpi(const doc::Document& doc, const Transform2d& t) {
    if (!(doc.dpi_x>0 && doc.dpi_y>0)) return 0;
    // Largest singular value of the pixel-to-inch map, including shear.
    const double a=t.a/doc.dpi_x, b=t.b/doc.dpi_x;
    const double c=t.c/doc.dpi_y, d=t.d/doc.dpi_y;
    const double pitch=(std::hypot(a+d,b-c)+std::hypot(a-d,b+c))/2;
    return std::isfinite(pitch)&&pitch>0 ? 1/pitch : 0;
}

double compute_layer_effective_dpi(const doc::Document& doc, const doc::Layer& layer) {
    return effective_dpi(doc,layer.common.transform);
}

} // namespace omega::prepress
