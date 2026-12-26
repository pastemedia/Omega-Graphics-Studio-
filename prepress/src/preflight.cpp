// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/preflight.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/typography/text_shaper.hpp"

#include "omega/typography/text_layout.hpp"
#include "omega/typography/font_fallback.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>

namespace omega::prepress {

void PreflightEngine::check_text(PreflightReport& report,const doc::Document& doc,
    const doc::TextPayload& t,const Transform2d& world,const std::string& name,const SafeMargins& safe){
    typo::TextShaper shaper;
    typo::CharacterStyle style;
    style.font_path=t.font_path.empty()?typo::TextShaper::find_default_system_font():t.font_path;
    style.font_size_px=t.font_size_px;
    style.tracking_em=t.tracking_em;
    style.leading_multiplier=t.leading_multiplier;
    typo::ParagraphStyle para;
    para.align=t.align;
    para.column_count=t.column_count;
    para.column_gap_px=t.column_gap_px;
    auto fonts=typo::FontFallbackChain::system_default();
    for(const auto& f:t.fallback_fonts)fonts.add_font(f);
    auto layout=typo::TextLayoutEngine::layout(t.text_utf8,style,para,t.layout_mode,t.frame_width,
        t.frame_height,t.guide_path?&*t.guide_path:nullptr,t.path_start_offset,shaper,fonts);
    if(!layout||layout.value().has_overflow){
        report.add("TEXT_OVERFLOW",PreflightSeverity::Warning,name,"Text does not fit the frame.",
                   "Edit the text, enlarge the frame or reduce the type size.");
        return;
    }
    const auto base=Transform2d::translate(t.origin_x,t.origin_y).compose(world);
    const double w=doc.pixel_dimensions.width,h=doc.pixel_dimensions.height;
    const double dx=doc.dpi_x/25.4,dy=doc.dpi_y/25.4;
    bool trim=false,edge=false,missing=false;
    for(const auto& pg:layout.value().glyphs){
        missing|=pg.glyph.glyph_id==0;
        auto gx=Transform2d::translate(pg.glyph.x_offset,-pg.glyph.y_offset)
            .compose(Transform2d::rotate(pg.rotation_rad)).compose(Transform2d::translate(pg.x,pg.y)).compose(base);
        auto inspect=[&](double x,double y){
            auto p=gx.map_point(x,y);
            trim|=p.x<0||p.x>w||p.y<0||p.y>h;
            edge|=p.x<safe.left_mm*dx||p.x>w-safe.right_mm*dx||p.y<safe.top_mm*dy||p.y>h-safe.bottom_mm*dy;
        };
        for(const auto& s:pg.glyph.outline.segments){
            if(s.cmd==doc::PathCmd::Close)continue;
            inspect(s.x1,s.y1);
            if(s.cmd==doc::PathCmd::CubicTo){inspect(s.x2,s.y2);inspect(s.x3,s.y3);}
        }
    }
    if(missing)report.add("TEXT_GLYPH",PreflightSeverity::Warning,name,"Some characters are unavailable.","Choose another font.");
    if(trim)report.add("TEXT_TRIM",PreflightSeverity::Warning,name,"Text may be cut off at the page edge.",
                       "Choose Fit text or Wrap, or move the layer inward.");
    else if(edge)report.add("TEXT_SAFE",PreflightSeverity::Warning,name,"Text enters the print safety margin.",
                            "Move the text inward before trimming.");
}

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

    // Inspect each printable layer once in document space. Traverse hidden
    // branches too so their children cannot reappear as standalone layers.
    std::set<Uuid> visited;
    auto inspect=[&](auto&& self,const Uuid& id,Transform2d parent,size_t depth,bool visible)->void{
        if(!visited.insert(id).second)return;
        auto* item=doc.find_layer(id);
        if(!item || depth>256){
            report.add("PREFLIGHT_INVALID_TREE",PreflightSeverity::Error,"",
                       "A layer reference or nesting depth is invalid.","Check the layer hierarchy.");
            return;
        }
        const auto& layer=*item;
        const auto world=layer.common.transform.compose(parent);
        visible=visible&&layer.common.visible;
        if(layer.common.kind==doc::LayerKind::Group)
            for(auto child:layer.group.child_ids)self(self,child,world,depth+1,visible);
        if(!visible)return;
        const auto first=report.findings.size();
        const auto& lname=layer.common.name;
        if(layer.common.kind==doc::LayerKind::Text)
            check_text(report,doc,layer.text,world,lname,cfg.required_safe);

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
            const double eff_dpi = effective_dpi(doc,world);
            if (eff_dpi < cfg.min_effective_dpi-1e-6) {
                char buf[128];
                std::snprintf(buf, sizeof(buf),
                              "Raster layer effective DPI (%.1f) is below minimum %.1f.", eff_dpi,
                              cfg.min_effective_dpi);
                report.add("PREFLIGHT_LOW_DPI", PreflightSeverity::Error, lname, buf,
                           "Reduce layer scale or supply higher-resolution artwork.");
            } else if (eff_dpi < cfg.warn_effective_dpi-1e-6) {
                char buf[128];
                std::snprintf(buf,sizeof(buf),"Raster resolution %.1f DPI is below the %.1f DPI target.",
                              eff_dpi,cfg.warn_effective_dpi);
                report.add("PREFLIGHT_SUBOPTIMAL_DPI",PreflightSeverity::Warning,lname,buf,
                           "Check at final print size or reduce the scale of the layer or group.");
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
        for(size_t i=first;i<report.findings.size();++i)report.findings[i].layer_id=id;
    };
    for(auto id:doc.root_layer_ids)inspect(inspect,id,{},0,true);
    // Also check standalone layers in documents still being assembled by SDK clients.
    for(const auto& [id,layer]:doc.layers)
        if(!visited.contains(id))inspect(inspect,id,{},0,true);

    if (report.error_count() == 0 && report.warning_count() == 0) {
        report.add("PREFLIGHT_OK", PreflightSeverity::Pass, "",
                   "Document passed all prepress preflight checks.", "");
    }
    return report;
}

} // namespace omega::prepress
