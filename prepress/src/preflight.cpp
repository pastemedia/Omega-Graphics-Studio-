// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/preflight.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace omega::prepress {

std::string_view PreflightEngine::severity_name(PreflightSeverity sev) noexcept {
    switch (sev) {
    case PreflightSeverity::Pass:
        return "pass";
    case PreflightSeverity::Info:
        return "info";
    case PreflightSeverity::Warning:
        return "warning";
    case PreflightSeverity::Error:
        return "error";
    }
    return "info";
}

PreflightReport PreflightEngine::run(const doc::Document& doc, const PreflightConfig& cfg) {
    PreflightReport report;

    // 1. Colour profile check
    if (doc.icc_profile_name.empty()) {
        report.add("PREFLIGHT_COLOR_PROFILE_MISSING", PreflightSeverity::Error, "",
                   "Document has no ICC colour profile assigned.",
                   "Assign or convert the document to sRGB, Display P3, or FOGRA39.");
    } else if (cfg.require_cmyk_or_print_profile) {
        const auto pid = color::ColorManager::profile_from_name(doc.icc_profile_name);
        if (pid != color::ColorProfileId::CmykFogra39 && pid != color::ColorProfileId::CmykSwopV2) {
            report.add("PREFLIGHT_COLOR_PROFILE_RGB", PreflightSeverity::Warning, "",
                       "Document uses RGB profile '" + doc.icc_profile_name +
                           "' in a CMYK print workflow.",
                       "Soft-proof or convert to ISO Coated v2 (FOGRA39) before press output.");
        }
    }

    // 2. Page size / artboard / bleed checks
    if (doc.pixel_dimensions.width <= 0 || doc.pixel_dimensions.height <= 0) {
        report.add("PREFLIGHT_PAGE_SIZE_MISMATCH", PreflightSeverity::Error, "",
                   "Document pixel dimensions are invalid.", "Set positive width and height.");
    }
    for (const auto& ab : doc.artboards) {
        if (ab.bounds.w <= 0.0 || ab.bounds.h <= 0.0 ||
            ab.bounds.right() > static_cast<double>(doc.pixel_dimensions.width) + 2.0 ||
            ab.bounds.bottom() > static_cast<double>(doc.pixel_dimensions.height) + 2.0) {
            report.add("PREFLIGHT_PAGE_SIZE_MISMATCH", PreflightSeverity::Error, ab.name,
                       "Artboard bounds do not fit inside document pixel dimensions.",
                       "Resize artboard or document trim bounds.");
        }
    }

    const double req_bleed_max =
        std::max({cfg.required_bleed.top_mm, cfg.required_bleed.right_mm,
                  cfg.required_bleed.bottom_mm, cfg.required_bleed.left_mm});
    if (req_bleed_max > 0.0) {
        bool bleed_ok = false;
        if (const auto* pp = doc.extra_metadata.find("prepress"); pp && pp->is_object()) {
            if (const auto* bl = pp->find("bleed"); bl && bl->is_object()) {
                const auto get_mm = [&](const char* k) {
                    const auto* v = bl->find(k);
                    return v ? v->as_number(0.0) : 0.0;
                };
                if (get_mm("top_mm") >= cfg.required_bleed.top_mm - 1e-3 &&
                    get_mm("right_mm") >= cfg.required_bleed.right_mm - 1e-3 &&
                    get_mm("bottom_mm") >= cfg.required_bleed.bottom_mm - 1e-3 &&
                    get_mm("left_mm") >= cfg.required_bleed.left_mm - 1e-3) {
                    bleed_ok = true;
                }
            }
        }
        if (!bleed_ok) {
            report.add("PREFLIGHT_MISSING_BLEED", PreflightSeverity::Warning, "",
                       "Document bleed metadata is missing or smaller than required print preset.",
                       "Apply a print preset with >= 3mm bleed or configure bleed before PDF/X export.");
        }
    }

    // 3. Document base DPI check
    const double doc_dpi = std::min(doc.dpi_x, doc.dpi_y);
    if (doc_dpi < cfg.min_effective_dpi) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Document DPI (%.1f) is below minimum %.1f DPI.", doc_dpi,
                      cfg.min_effective_dpi);
        report.add("PREFLIGHT_LOW_DPI", PreflightSeverity::Error, "", buf,
                   "Increase document resolution or switch to a large-format preset.");
    } else if (doc_dpi < cfg.warn_effective_dpi) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Document DPI (%.1f) is below recommended %.1f DPI.",
                      doc_dpi, cfg.warn_effective_dpi);
        report.add("PREFLIGHT_SUBOPTIMAL_DPI", PreflightSeverity::Warning, "", buf,
                   "Consider 300 DPI for sharp offset/digital print.");
    }

    // 4. Per-layer inspection
    for (const auto& [_, layer] : doc.layers) {
        if (!layer.common.visible) continue;
        const std::string& lname = layer.common.name;

        // Missing linked assets
        if (const auto* lp = layer.common.extra_metadata.find("linked_path"); lp && lp->is_string()) {
            std::error_code ec;
            if (!std::filesystem::exists(lp->as_string(), ec)) {
                report.add("PREFLIGHT_MISSING_ASSET", PreflightSeverity::Error, lname,
                           "Linked asset not found: " + lp->as_string(),
                           "Relink or embed the missing asset.");
            }
        }

        // Transparency, blend modes, adjustment layers
        if (cfg.check_transparency_and_blends) {
            if (layer.common.blend_mode != doc::BlendMode::Normal) {
                report.add("PREFLIGHT_NON_NORMAL_BLEND", PreflightSeverity::Warning, lname,
                           "Non-Normal blend mode requires PDF/X-4 live transparency or flattening.",
                           "Export as PDF/X-4 or flatten before legacy RIP output.");
            }
            if (layer.common.opacity < 0.999f) {
                report.add("PREFLIGHT_TRANSPARENCY_USED", PreflightSeverity::Info, lname,
                           "Layer uses partial opacity (live transparency).",
                           "PDF/X-4 preserves transparency natively.");
            }
            if (layer.common.kind == doc::LayerKind::Adjustment) {
                report.add("PREFLIGHT_ADJUSTMENT_LAYER", PreflightSeverity::Warning, lname,
                           "Adjustment layer requires flattening/compositing for press export.",
                           "Flatten preview or verify rasterized output.");
            }
        }

        // Spot / overprint checks
        if (cfg.check_spot_and_overprint) {
            if (const auto* sp = layer.common.extra_metadata.find("spot_color");
                sp && sp->is_string() && !sp->as_string().empty()) {
                report.add("PREFLIGHT_SPOT_COLOR_PRESENT", PreflightSeverity::Info, lname,
                           "Spot colour channel metadata present: " + sp->as_string(),
                           "Verify press separation plates with print provider.");
            }
            if (const auto* ov = layer.common.extra_metadata.find("overprint");
                ov && ov->is_bool() && ov->as_bool(false)) {
                report.add("PREFLIGHT_OVERPRINT_ACTIVE", PreflightSeverity::Info, lname,
                           "Overprint flag enabled on layer.",
                           "Inspect overprint simulation prior to plate output.");
            }
        }

        // Raster effective DPI
        if (layer.common.kind == doc::LayerKind::Raster) {
            const double eff_dpi = compute_layer_effective_dpi(doc, layer);
            if (eff_dpi < cfg.min_effective_dpi) {
                char buf[128];
                std::snprintf(buf, sizeof(buf),
                              "Raster layer effective DPI (%.1f) is below minimum %.1f.", eff_dpi,
                              cfg.min_effective_dpi);
                report.add("PREFLIGHT_LOW_DPI", PreflightSeverity::Error, lname, buf,
                           "Reduce layer scale or supply higher-resolution artwork.");
            }
        }

        // Missing font & rich-black small text check
        if (layer.common.kind == doc::LayerKind::Text) {
            const std::string fp = layer.text.font_path.empty()
                                       ? typo::TextShaper::find_default_system_font()
                                       : layer.text.font_path;
            std::error_code ec;
            if (fp.empty() || !std::filesystem::exists(fp, ec)) {
                report.add("PREFLIGHT_MISSING_FONT", PreflightSeverity::Error, lname,
                           "Text layer references a missing font: " + fp,
                           "Select an installed font or convert text to outlines.");
            }
            if (cfg.check_spot_and_overprint && layer.text.font_size_px <= 14.0) {
                const auto& c = layer.text.fill_color;
                const bool dark = (c.r < 0.25f && c.g < 0.25f && c.b < 0.25f);
                const bool non_neutral =
                    std::abs(c.r - c.g) > 0.05f || std::abs(c.g - c.b) > 0.05f;
                if (dark && non_neutral) {
                    report.add("PREFLIGHT_RICH_BLACK_TEXT", PreflightSeverity::Warning, lname,
                               "Small text uses non-neutral dark RGB (risk of rich-black misregistration).",
                               "Use pure K / neutral black (0,0,0) for body text.");
                }
            }
        }
    }

    if (report.error_count() == 0 && report.warning_count() == 0) {
        report.add("PREFLIGHT_OK", PreflightSeverity::Pass, "",
                   "Document passed all prepress preflight checks.", "");
    }
    return report;
}

} // namespace omega::prepress
