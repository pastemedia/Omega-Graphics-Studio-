// SPDX-License-Identifier: GPL-3.0-or-later
#include "golden/golden_harness.hpp"
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <filesystem>

int main() {
    using namespace omega;

    typo::TextShaper shaper;
    render::SoftwareRenderBackend backend;
    compositor::TiledCompositor comp;

    // 1. Golden analytical blend-mode checks (Multiply, Screen)
    {
        doc::Document doc;
        doc.pixel_dimensions = {32, 32};

        doc::Layer base;
        base.common.name = "Base";
        base.common.kind = doc::LayerKind::Raster;
        base.raster.tiles.fill_rect(0, 0, 32, 32, doc::Rgba8{128, 255, 0, 255});
        doc.root_layer_ids.push_back(base.common.id);
        doc.layers.emplace(base.common.id, std::move(base));

        doc::Layer top;
        top.common.name = "Multiply";
        top.common.kind = doc::LayerKind::Raster;
        top.common.blend_mode = doc::BlendMode::Multiply;
        top.raster.tiles.fill_rect(0, 0, 32, 32, doc::Rgba8{128, 128, 255, 255});
        doc.root_layer_ids.push_back(top.common.id);
        doc.layers.emplace(top.common.id, std::move(top));

        render::RenderSurface s1(32, 32);
        render::RenderSurface s2(32, 32);
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(doc, req, backend, s1, shaper, {0, 0, 0, 0}).ok());
        OMEGA_CHECK(comp.render(doc, req, backend, s2, shaper, {0, 0, 0, 0}).ok());
        // Deterministic repeatability: 0 mismatched pixels
        const auto diff = omega_test::compare_surfaces(s1, s2, 0);
        OMEGA_CHECK(diff.mismatched_pixels == 0);

        // Multiply(128/255, 128/255) ≈ 64; Multiply(255, 128) = 128; Multiply(0, 255) = 0
        const doc::Rgba8 px = s1.get_pixel(16, 16);
        OMEGA_CHECK(px.r >= 60 && px.r <= 68);
        OMEGA_CHECK(px.g >= 124 && px.g <= 132);
        OMEGA_CHECK(px.b <= 2 && px.a == 255);
    }

    // 2. Raster mask, inverted mask, vector mask, and .ogd mask persistence
    {
        doc::Document doc;
        doc.pixel_dimensions = {64, 64};

        doc::Layer red;
        red.common.name = "MaskedRed";
        red.common.kind = doc::LayerKind::Raster;
        red.raster.tiles.fill_rect(0, 0, 64, 64, doc::Rgba8{255, 0, 0, 255});
        doc::RasterMask rm;
        rm.enabled = true;
        rm.inverted = false;
        rm.alpha_tiles.fill_rect(0, 0, 32, 64, doc::Rgba8{255, 255, 255, 255});
        red.raster_mask = rm;

        doc::VectorMask vm;
        vm.enabled = true;
        doc::VectorPath vp;
        vp.move_to(0, 0);
        vp.line_to(64, 0);
        vp.line_to(64, 32);
        vp.line_to(0, 32);
        vp.close();
        vm.paths.push_back(std::move(vp));
        red.vector_mask = vm;

        const Uuid red_id = red.common.id;
        doc.root_layer_ids.push_back(red_id);
        doc.layers.emplace(red_id, std::move(red));

        render::RenderSurface s(64, 64);
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(doc, req, backend, s, shaper, {0, 0, 0, 0}).ok());
        // Only top-left quadrant (x<32, y<32) passes both raster and vector masks
        OMEGA_CHECK(s.get_pixel(16, 16).r == 255 && s.get_pixel(16, 16).a == 255);
        OMEGA_CHECK(s.get_pixel(48, 16).a == 0);
        OMEGA_CHECK(s.get_pixel(16, 48).a == 0);

        // Save/reopen .ogd with both masks intact
        const auto ogd_p = std::filesystem::temp_directory_path() / "omega_p2_masks.ogd";
        std::filesystem::remove(ogd_p);
        OMEGA_CHECK(formats::save_ogd(doc, ogd_p).ok());
        auto loaded = formats::load_ogd(ogd_p);
        OMEGA_CHECK(loaded.ok());
        const auto* rl = loaded.value().find_layer(red_id);
        OMEGA_CHECK(rl && rl->raster_mask.has_value() && rl->vector_mask.has_value());
        OMEGA_CHECK(rl->raster_mask->alpha_tiles.get_pixel(10, 10).a == 255);
        OMEGA_CHECK(rl->vector_mask->paths.size() == 1);
        std::filesystem::remove(ogd_p);

        // Inverting raster mask exposes right side (x>=32, y<32)
        doc.find_layer(red_id)->raster_mask->inverted = true;
        OMEGA_CHECK(comp.render(doc, req, backend, s, shaper, {0, 0, 0, 0}).ok());
        OMEGA_CHECK(s.get_pixel(16, 16).a == 0);
        OMEGA_CHECK(s.get_pixel(48, 16).r == 255);
    }

    // 3. Clipping mask constrained by clipping base alpha
    {
        doc::Document doc;
        doc.pixel_dimensions = {64, 64};

        doc::Layer base;
        base.common.name = "ClipBase";
        base.common.kind = doc::LayerKind::Raster;
        base.raster.tiles.fill_rect(10, 10, 20, 20, doc::Rgba8{0, 0, 255, 255});
        const Uuid base_id = base.common.id;
        doc.root_layer_ids.push_back(base_id);
        doc.layers.emplace(base_id, std::move(base));

        doc::Layer child;
        child.common.name = "ClippedGreen";
        child.common.kind = doc::LayerKind::Raster;
        child.common.clipping_base_id = base_id;
        child.raster.tiles.fill_rect(0, 0, 64, 64, doc::Rgba8{0, 255, 0, 255});
        doc.root_layer_ids.push_back(child.common.id);
        doc.layers.emplace(child.common.id, std::move(child));

        render::RenderSurface s(64, 64);
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(doc, req, backend, s, shaper, {0, 0, 0, 0}).ok());
        OMEGA_CHECK(s.get_pixel(15, 15).g == 255 && s.get_pixel(15, 15).b == 0);
        OMEGA_CHECK(s.get_pixel(50, 50).a == 0); // clipped outside base
    }

    // 4. Non-destructive AdjustmentLayer (invert, brightness_contrast, exposure)
    {
        doc::Document doc;
        doc.pixel_dimensions = {32, 32};

        doc::Layer base;
        base.common.name = "Base";
        base.common.kind = doc::LayerKind::Raster;
        base.raster.tiles.fill_rect(0, 0, 32, 32, doc::Rgba8{40, 100, 200, 255});
        const Uuid base_id = base.common.id;
        doc.root_layer_ids.push_back(base_id);
        doc.layers.emplace(base_id, std::move(base));

        doc::Layer inv;
        inv.common.name = "InvertAdj";
        inv.common.kind = doc::LayerKind::Adjustment;
        inv.adjustment.filter_id = "invert";
        doc.root_layer_ids.push_back(inv.common.id);
        doc.layers.emplace(inv.common.id, std::move(inv));

        render::RenderSurface s(32, 32);
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(doc, req, backend, s, shaper, {0, 0, 0, 0}).ok());
        const doc::Rgba8 out = s.get_pixel(16, 16);
        OMEGA_CHECK(out.r == 215 && out.g == 155 && out.b == 55);
        auto& grade=doc.layers.at(doc.root_layer_ids.back()).adjustment;
        auto render_grade=[&](const char* id){
            grade.filter_id=id;
            OMEGA_CHECK(comp.render(doc,req,backend,s,shaper,{0,0,0,0}).ok());
            return s.get_pixel(16,16);
        };
        auto mono=render_grade("monochrome");
        OMEGA_CHECK(mono.r==mono.g && mono.g==mono.b && mono.a==255);
        OMEGA_CHECK(render_grade("threshold").r==0);
        grade.parameters["cutoff"]=.2;
        OMEGA_CHECK(render_grade("threshold").g==255);
        grade.parameters["levels"]=2;
        OMEGA_CHECK(render_grade("posterize")==(doc::Rgba8{0,0,255,255}));
        auto sepia=render_grade("sepia");
        OMEGA_CHECK(sepia.r>sepia.g && sepia.g>sepia.b && sepia.a==255);
        // Non-destructive invariant: underlying base layer pixel untouched
        OMEGA_CHECK(doc.find_layer(base_id)->raster.tiles.get_pixel(16, 16) ==
                    (doc::Rgba8{40, 100, 200, 255}));
    }

    return omega_test::finish("golden.phase2_compositing");
}
