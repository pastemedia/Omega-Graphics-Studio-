// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/prepress/preflight.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cmath>
#include <set>

int main() {
    using namespace omega;
    using namespace omega::prepress;

    // 1. All 9 print categories present in catalog
    const auto presets = PrintPresetCatalog::all_presets();
    OMEGA_CHECK(presets.size() >= 9);
    std::set<PrintCategory> cats;
    for (const auto& p : presets) {
        cats.insert(p.category);
    }
    OMEGA_CHECK(cats.size() == 9);
    OMEGA_CHECK(PrintPresetCatalog::find_by_id("offset-a4").has_value());
    OMEGA_CHECK(PrintPresetCatalog::find_by_id("flex-banner-10x4ft").has_value());
    OMEGA_CHECK(PrintPresetCatalog::find_by_id("packaging-carton").has_value());

    // 2. Document creation & page boxes (mm -> pt exact conversion)
    const auto a4 = *PrintPresetCatalog::find_by_id("offset-a4");
    doc::Document doc = PrintPresetCatalog::create_document_from_preset(a4, "Flyer");
    OMEGA_CHECK(doc.dpi_x == 300.0 && doc.dpi_y == 300.0);
    OMEGA_CHECK(doc.icc_profile_name.find("FOGRA39") != std::string::npos);

    const PageBoxesPt boxes = compute_page_boxes_pt(doc, a4.bleed, a4.safe, a4.marks);
    OMEGA_CHECK_NEAR(boxes.media_box.x, 0.0, 1e-3);
    OMEGA_CHECK_NEAR(boxes.media_box.y, 0.0, 1e-3);
    OMEGA_CHECK_NEAR(boxes.trim_box.w, mm_to_pt(210.0), 1.0);
    OMEGA_CHECK_NEAR(boxes.trim_box.h, mm_to_pt(297.0), 1.0);
    OMEGA_CHECK(boxes.bleed_box.w > boxes.trim_box.w);
    OMEGA_CHECK(boxes.media_box.w > boxes.bleed_box.w);
    OMEGA_CHECK(boxes.safe_box.w < boxes.trim_box.w);

    // 3. Crop, bleed & registration marks generation
    PrintMarksConfig mcfg;
    mcfg.crop_marks = true;
    mcfg.bleed_marks = true;
    mcfg.registration_marks = true;
    const auto marks = generate_print_marks_paths(boxes, mcfg);
    // 8 crop + 4 bleed + 4*(2 cross + 1 circle) = 24 mark paths
    OMEGA_CHECK(marks.size() == 24);

    // 4. Effective DPI under layer scale transform
    doc::Layer rlayer;
    rlayer.common.kind = doc::LayerKind::Raster;
    rlayer.common.name = "HeroPhoto";
    rlayer.common.transform = Transform2d::scale(2.0, 2.0);
    OMEGA_CHECK_NEAR(compute_layer_effective_dpi(doc, rlayer), 150.0, 0.1);

    {
        auto job=PrintPresetCatalog::create_document_from_preset(a4,"Grouped");
        doc::Layer group,photo;
        group.common.kind=doc::LayerKind::Group;
        photo.common.kind=doc::LayerKind::Raster;
        group.common.name=photo.common.name="Duplicate";
        auto gid=group.common.id,pid=photo.common.id;
        group.group.child_ids.push_back(pid);
        group.common.transform=Transform2d::scale(2,1);
        job.root_layer_ids.push_back(gid);
        job.layers.emplace(gid,std::move(group));
        job.layers.emplace(pid,std::move(photo));
        auto checks=PreflightEngine::run(job,{});
        bool targeted=false;
        for(const auto& f:checks.findings)
            if(f.code=="PREFLIGHT_LOW_DPI"&&f.layer_id==pid)targeted=true;
        OMEGA_CHECK(targeted);
        OMEGA_CHECK(checks.to_json().dump().find(uuid_to_string(pid))!=std::string::npos);
        job.layers.at(gid).common.visible=false;
        OMEGA_CHECK(!PreflightEngine::run(job,{}).has_code("PREFLIGHT_LOW_DPI"));
        job.layers.at(gid).common.visible=true;
        job.layers.at(gid).common.transform=Transform2d::scale(1.1,1);
        OMEGA_CHECK(PreflightEngine::run(job,{}).has_code("PREFLIGHT_SUBOPTIMAL_DPI"));
        Transform2d shear;
        shear.b=1;
        OMEGA_CHECK_NEAR(effective_dpi(job,shear),185.41,0.01);
    }

    // 5. Preflight clean passing document
    {
        doc::Layer clean_text;
        clean_text.common.kind = doc::LayerKind::Text;
        clean_text.common.name = "Heading";
        clean_text.text.text_utf8 = "Print Ready";
        clean_text.text.font_path = typo::TextShaper::find_default_system_font();
        clean_text.text.font_size_px = 36.0;
        clean_text.text.origin_x = clean_text.text.origin_y = 150;
        const Uuid tid = clean_text.common.id;
        doc.root_layer_ids.push_back(tid);
        doc.layers.emplace(tid, std::move(clean_text));

        PreflightConfig pcfg;
        pcfg.require_cmyk_or_print_profile = true;
        const auto rep = PreflightEngine::run(doc, pcfg);
        OMEGA_CHECK(rep.passed());
        OMEGA_CHECK(rep.warning_count() == 0);
        OMEGA_CHECK(rep.has_code("PREFLIGHT_OK"));
        auto& layer=doc.layers.at(tid);
        layer.text.text_utf8="Birthday Party · Café · Καλημέρα";
        layer.common.transform=Transform2d::translate(double(doc.pixel_dimensions.width)-175.,0);
        OMEGA_CHECK(PreflightEngine::run(doc).has_code("TEXT_TRIM"));
        layer.common.transform=Transform2d::translate(-149,0);
        OMEGA_CHECK(PreflightEngine::run(doc).has_code("TEXT_SAFE"));
        layer.common.transform=Transform2d::identity();
        layer.text.layout_mode=doc::TextLayoutMode::Frame;
        layer.text.frame_width=10;
        layer.text.frame_height=12;
        OMEGA_CHECK(PreflightEngine::run(doc).has_code("TEXT_OVERFLOW"));
    }

    // 6. Preflight catches missing font, missing asset, low DPI, bleed, RGB, blend/adjust, spot/overprint, rich-black
    {
        doc::Document bad;
        bad.pixel_dimensions = PixelSize{200, 200};
        bad.dpi_x = 120.0;
        bad.dpi_y = 120.0;
        bad.icc_profile_name = "sRGB IEC61966-2.1";
        doc::Artboard bad_ab;
        bad_ab.name = "Oversize";
        bad_ab.bounds = Rect2d{0, 0, 500, 500};
        bad.artboards.push_back(bad_ab);

        doc::Layer bad_txt;
        bad_txt.common.kind = doc::LayerKind::Text;
        bad_txt.common.name = "MissingFont";
        bad_txt.text.font_path = "/nonexistent/missing_font.ttf";
        bad_txt.text.font_size_px = 10.0;
        bad_txt.text.fill_color = {0.10f, 0.02f, 0.02f, 1.0f}; // dark non-neutral
        bad_txt.common.extra_metadata["linked_path"] = "/nonexistent/photo.tif";
        bad_txt.common.extra_metadata["spot_color"] = "PANTONE 185 C";
        bad_txt.common.extra_metadata["overprint"] = true;
        bad_txt.common.blend_mode = doc::BlendMode::Multiply;
        bad_txt.common.opacity = 0.7f;
        bad.layers.emplace(bad_txt.common.id, std::move(bad_txt));

        doc::Layer adj;
        adj.common.kind = doc::LayerKind::Adjustment;
        adj.common.name = "Levels";
        bad.layers.emplace(adj.common.id, std::move(adj));

        PreflightConfig pcfg;
        pcfg.require_cmyk_or_print_profile = true;
        const auto rep = PreflightEngine::run(bad, pcfg);
        OMEGA_CHECK(!rep.passed());
        OMEGA_CHECK(rep.has_code("PREFLIGHT_COLOR_PROFILE_RGB"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_PAGE_SIZE_MISMATCH"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_MISSING_BLEED"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_LOW_DPI"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_MISSING_FONT"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_MISSING_ASSET"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_NON_NORMAL_BLEND"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_TRANSPARENCY_USED"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_ADJUSTMENT_LAYER"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_SPOT_COLOR_PRESENT"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_OVERPRINT_ACTIVE"));
        OMEGA_CHECK(rep.has_code("PREFLIGHT_RICH_BLACK_TEXT"));

        const JsonValue j = rep.to_json();
        OMEGA_CHECK(j.is_object() && j.find("findings") != nullptr);
    }

    return omega_test::finish("unit.phase5_prepress");
}
