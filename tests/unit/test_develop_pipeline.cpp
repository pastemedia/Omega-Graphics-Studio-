// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/adjustments.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/compositor/photo_recipe.hpp"
#include "omega/compositor/develop_pipeline.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cmath>
#include <filesystem>

namespace {

omega::render::RenderSurface make_test_surface(int32_t w, int32_t h, omega::doc::Rgba8 fill) {
    omega::render::RenderSurface s(w, h);
    for (std::size_t i = 0; i < s.rgba8.size(); i += 4U) {
        s.rgba8[i + 0U] = fill.r;
        s.rgba8[i + 1U] = fill.g;
        s.rgba8[i + 2U] = fill.b;
        s.rgba8[i + 3U] = fill.a;
    }
    return s;
}

} // namespace

int main() {
    using namespace omega;
    using namespace omega::compositor;

    // 1. Preset catalog & JSON round-trip
    {
        const auto list = DevelopPipeline::presets();
        OMEGA_CHECK(list.size() == 6);
        const auto neutral = DevelopPipeline::find_preset("neutral");
        OMEGA_CHECK(neutral.has_value() && neutral->settings.is_identity());

        const auto vivid = DevelopPipeline::find_preset("vivid-landscape");
        OMEGA_CHECK(vivid.has_value() && !vivid->settings.is_identity());

        const JsonValue j = vivid->settings.to_json();
        const DevelopSettings round = DevelopSettings::from_json(j);
        OMEGA_CHECK_NEAR(round.contrast, vivid->settings.contrast, 1e-6);
        OMEGA_CHECK_NEAR(round.vibrance, vivid->settings.vibrance, 1e-6);
        OMEGA_CHECK_NEAR(round.highlights, vivid->settings.highlights, 1e-6);
        OMEGA_CHECK_NEAR(round.clarity, vivid->settings.clarity, 1e-6);
    }

    // 2. Exposure, Temperature, Saturation, and Vignette pixel behavior
    {
        // Exposure +1 EV brightens mid-gray
        auto surf_exp = make_test_surface(16, 16, doc::Rgba8{80, 80, 80, 255});
        DevelopSettings s_exp;
        s_exp.exposure_ev = 1.0;
        DevelopPipeline::apply(surf_exp, s_exp);
        OMEGA_CHECK(surf_exp.get_pixel(8, 8).r > 130);

        // Positive temperature warms (R rises, B drops)
        auto surf_wb = make_test_surface(16, 16, doc::Rgba8{128, 128, 128, 255});
        DevelopSettings s_wb;
        s_wb.temperature = 60.0;
        DevelopPipeline::apply(surf_wb, s_wb);
        const doc::Rgba8 warm_px = surf_wb.get_pixel(8, 8);
        OMEGA_CHECK(warm_px.r > warm_px.b);

        // Saturation -100 produces neutral monochrome
        auto surf_bw = make_test_surface(16, 16, doc::Rgba8{220, 80, 40, 255});
        DevelopSettings s_bw;
        s_bw.saturation = -100.0;
        DevelopPipeline::apply(surf_bw, s_bw);
        const doc::Rgba8 gray_px = surf_bw.get_pixel(8, 8);
        OMEGA_CHECK(std::abs(static_cast<int>(gray_px.r) - static_cast<int>(gray_px.g)) <= 1);
        OMEGA_CHECK(std::abs(static_cast<int>(gray_px.g) - static_cast<int>(gray_px.b)) <= 1);

        // Negative vignette darkens corners relative to center
        auto surf_vig = make_test_surface(32, 32, doc::Rgba8{180, 180, 180, 255});
        DevelopSettings s_vig;
        s_vig.vignette = -80.0;
        DevelopPipeline::apply(surf_vig, s_vig);
        OMEGA_CHECK(surf_vig.get_pixel(0, 0).r < surf_vig.get_pixel(16, 16).r);

        // Clarity runs safely on gradient + edge patterns
        auto surf_cl = make_test_surface(16, 16, doc::Rgba8{110, 110, 110, 255});
        surf_cl.rgba8[(8U * 16U + 8U) * 4U + 0U] = 170;
        surf_cl.rgba8[(8U * 16U + 8U) * 4U + 1U] = 170;
        surf_cl.rgba8[(8U * 16U + 8U) * 4U + 2U] = 170;
        DevelopSettings s_cl;
        s_cl.clarity = 80.0;
        DevelopPipeline::apply(surf_cl, s_cl);
        OMEGA_CHECK(surf_cl.get_pixel(8, 8).r > 170);

        // Split toning shifts shadows toward cool blue and highlights toward warm amber
        auto surf_st = make_test_surface(16, 16, doc::Rgba8{40, 40, 40, 255});
        DevelopSettings s_st;
        s_st.split_shadow_hue = 220.0;
        s_st.split_shadow_sat = 60.0;
        DevelopPipeline::apply(surf_st, s_st);
        OMEGA_CHECK(surf_st.get_pixel(4, 4).b > surf_st.get_pixel(4, 4).r);
    }

    // 3. Histogram computation & clipping detection
    {
        auto surf_hi = make_test_surface(10, 10, doc::Rgba8{255, 255, 255, 255});
        const auto h_hi = DevelopPipeline::compute_histogram(surf_hi);
        OMEGA_CHECK(h_hi.total_pixels == 100);
        OMEGA_CHECK(h_hi.luma[255] == 100);
        OMEGA_CHECK(h_hi.clipped_highlights_pct > 99.0);
        OMEGA_CHECK(h_hi.clipped_shadows_pct < 0.1);
    }

    // 4. Non-destructive AdjustmentLayer("develop") compositor render + .ogd persistence
    {
        doc::Document d;
        d.pixel_dimensions = {32, 32};

        doc::Layer base;
        base.common.name = "Photo";
        base.common.kind = doc::LayerKind::Raster;
        base.raster.tiles.fill_rect(0, 0, 32, 32, doc::Rgba8{100, 100, 100, 255});
        d.root_layer_ids.push_back(base.common.id);
        d.layers.emplace(base.common.id, std::move(base));

        DevelopSettings grade;
        grade.exposure_ev = 0.8;
        grade.temperature = 30.0;
        doc::Layer dev_layer;
        dev_layer.common.name = "Develop Grade";
        dev_layer.common.kind = doc::LayerKind::Adjustment;
        dev_layer.adjustment.filter_id = "develop";
        dev_layer.adjustment.parameters = grade.to_json();
        const Uuid dev_id = dev_layer.common.id;
        d.root_layer_ids.push_back(dev_id);
        d.layers.emplace(dev_id, std::move(dev_layer));

        const auto ogd_path = std::filesystem::temp_directory_path() / "omega_develop_test.ogd";
        OMEGA_CHECK(formats::save_ogd(d, ogd_path).ok());
        auto loaded = formats::load_ogd(ogd_path);
        OMEGA_CHECK(loaded.ok());
        const auto* rdev = loaded.value().find_layer(dev_id);
        OMEGA_CHECK(rdev != nullptr && rdev->adjustment.filter_id == "develop");

        render::RenderSurface canvas(32, 32);
        render::SoftwareRenderBackend backend;
        typo::TextShaper shaper;
        TiledCompositor comp;
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(loaded.value(), req, backend, canvas, shaper).ok());
        const doc::Rgba8 px = canvas.get_pixel(16, 16);
        OMEGA_CHECK(px.r > 120 && px.r > px.b);

        std::filesystem::remove(ogd_path);
    }

    {
        auto d=doc::Document::create_from_physical("Live colour",{32,32,PhysicalUnit::Pixels},300,300);
        doc::Layer base;
        base.common.kind=doc::LayerKind::Raster;
        base.raster.tiles.fill_rect(0,0,32,32,{64,64,64,255});
        auto id=base.common.id;
        PhotoRecipe grade;grade.grade.exposure_ev=1;
        base.common.extra_metadata[PhotoRecipe::key]=grade.json();
        d.layers.emplace(id,std::move(base));d.root_layer_ids.push_back(id);
        auto path=std::filesystem::temp_directory_path()/"omega-live-recipe.ogd";
        OMEGA_CHECK(formats::save_ogd(d,path).ok());
        auto saved=formats::load_ogd(path);OMEGA_CHECK(saved.ok());
        auto& layer=saved.value().layers.at(id);
        OMEGA_CHECK(layer.raster.tiles.get_pixel(0,0).r==64);
        render::SoftwareRenderBackend backend;
        typo::TextShaper fonts;
        TiledCompositor comp;
        render::RenderSurface canvas(32,32);
        auto sample=[&]{
            auto r=comp.render(saved.value(),{},backend,canvas,fonts,{0,0,0,0});
            return r.ok()?canvas.get_pixel(16,16).r:0;
        };
        OMEGA_CHECK(sample()==128);
        auto stack=PhotoStack::read(grade.json());
        stack.items.front().grade.exposure_ev=3;
        stack.items.push_back(grade);
        stack.items.back().grade.exposure_ev=-1;
        layer.common.extra_metadata[PhotoRecipe::key]=stack.json();
        OMEGA_CHECK(sample()==128);
        OMEGA_CHECK(formats::save_ogd(saved.value(),path).ok());
        auto restored=formats::load_ogd(path);
        OMEGA_CHECK(restored.ok());
        stack=PhotoStack::read(*restored.value().layers.at(id).common.extra_metadata.find(PhotoRecipe::key));
        OMEGA_CHECK(stack.items.size()==2);
        std::reverse(stack.items.begin(),stack.items.end());
        layer.common.extra_metadata[PhotoRecipe::key]=stack.json();
        OMEGA_CHECK(sample()==255);
        auto proof=std::filesystem::temp_directory_path()/"omega-stack-proof.png";
        OMEGA_CHECK(formats::export_document(saved.value(),proof).ok());
        auto rendered=formats::read_png_rgba(proof);
        OMEGA_CHECK(rendered.ok()&&rendered.value().get_pixel(16,16).r==255);
        std::filesystem::remove(proof);
        stack.items.back().enabled=false;
        layer.common.extra_metadata[PhotoRecipe::key]=stack.json();
        OMEGA_CHECK(sample()==32);
        OMEGA_CHECK(layer.raster.tiles.get_pixel(0,0).r==64);
        stack.items.resize(16);
        OMEGA_CHECK(PhotoStack::read(stack.json()).items.size()==PhotoStack::limit);
        auto local=grade;
        local.mask.frame={0,0,32,32};
        local.mask.shape=1;
        local.mask.soft=50;
        layer.common.extra_metadata[PhotoRecipe::key]=local.json();
        OMEGA_CHECK(sample()==128);
        OMEGA_CHECK(canvas.get_pixel(1,1).r==64);
        OMEGA_CHECK(canvas.get_pixel(24,16).r>64&&canvas.get_pixel(24,16).r<128);
        OMEGA_CHECK(formats::save_ogd(saved.value(),path).ok());
        auto masked=formats::load_ogd(path);
        OMEGA_CHECK(masked.ok()&&formats::export_document(masked.value(),proof).ok());
        auto image=formats::read_png_rgba(proof);
        OMEGA_CHECK(image.ok()&&image.value().get_pixel(16,16).r==128&&image.value().get_pixel(1,1).r==64);
        std::filesystem::remove(proof);
        local.mask.inverse=true;
        layer.common.extra_metadata[PhotoRecipe::key]=local.json();
        OMEGA_CHECK(sample()==64&&canvas.get_pixel(1,1).r==128);
        local.mask.inverse=false;
        local.mask.shape=2;
        local.mask.rx=10;
        local.mask.ry=40;
        local.mask.angle=90;
        layer.common.extra_metadata[PhotoRecipe::key]=local.json();
        OMEGA_CHECK(sample()==128&&canvas.get_pixel(23,16).r>64&&canvas.get_pixel(16,23).r==64);
        local.mask.shape=3;local.mask.angle=0;
        layer.common.extra_metadata[PhotoRecipe::key]=local.json();
        layer.common.transform=Transform2d::translate(6,0);
        OMEGA_CHECK(sample()==128&&canvas.get_pixel(27,16).r==64);
        layer.common.transform={};
        // Continuous brush segment, repeated points and a separate subtractive dab.
        auto painted=grade;
        painted.mask.frame={0,0,32,32};
        painted.mask.shape=4;
        painted.mask.rx=12;
        painted.mask.soft=0;
        painted.mask.stroke={{.1,.5},{.1,.5},{.9,.5}};
        MaskRegion dab;
        dab.shape=4;dab.operation=1;dab.rx=6;dab.soft=0;
        dab.stroke={{.5,.5}};
        painted.mask.additional.push_back(dab);
        layer.common.extra_metadata[PhotoRecipe::key]=painted.json();
        OMEGA_CHECK(sample()==64&&canvas.get_pixel(9,16).r==128&&canvas.get_pixel(9,7).r==64);
        OMEGA_CHECK(formats::save_ogd(saved.value(),path).ok());
        auto brushDoc=formats::load_ogd(path);
        OMEGA_CHECK(brushDoc.ok()&&formats::export_document(brushDoc.value(),proof).ok());
        auto brushPng=formats::read_png_rgba(proof);
        OMEGA_CHECK(brushPng.ok()&&brushPng.value().get_pixel(9,16).r==128&&brushPng.value().get_pixel(16,16).r==64);
        std::filesystem::remove(proof);
        painted.mask.additional.front().operation=2;
        layer.common.extra_metadata[PhotoRecipe::key]=painted.json();
        OMEGA_CHECK(sample()==128&&canvas.get_pixel(9,16).r==64);
        painted.mask.additional.front().operation=0;
        painted.mask.additional.front().stroke={{.5,.2}};
        layer.common.extra_metadata[PhotoRecipe::key]=painted.json();
        OMEGA_CHECK(sample()==128&&canvas.get_pixel(16,6).r==128);
        painted.mask.additional.clear();
        painted.mask.stroke.clear();
        for(int i=0;i<=64;++i)painted.mask.stroke.push_back({i/64.,.5});
        painted.mask.soft=100;
        MaskSampler sampler(&painted.mask,Transform2d::translate(-10,0));
        OMEGA_CHECK_NEAR(sampler.coverage(26,16),1,1e-6);
        OMEGA_CHECK_NEAR(sampler.coverage(26,17.92),.5,1e-6);
        OMEGA_CHECK_NEAR(sampler.coverage(26,0),0,1e-6);
        painted.mask.additional.resize(40);
        painted.mask.stroke.resize(600);
        auto bounded=PhotoRecipe::read(painted.json());
        OMEGA_CHECK(bounded.mask.additional.size()+1==FilterMask::limit);
        OMEGA_CHECK(bounded.mask.stroke.size()==MaskRegion::pointLimit);
        grade.zone=3;layer.common.extra_metadata[PhotoRecipe::key]=grade.json();
        OMEGA_CHECK(sample()==64);
        grade.zone=1;layer.common.extra_metadata[PhotoRecipe::key]=grade.json();
        OMEGA_CHECK(sample()>64&&sample()<128);
        grade.enabled=false;layer.common.extra_metadata[PhotoRecipe::key]=grade.json();
        OMEGA_CHECK(sample()==64);
        layer.raster_mask.emplace();
        OMEGA_CHECK(sample()==0);
        layer.raster_mask->alpha_tiles.set_pixel(4,4,{128,128,128,128});
        auto png=std::filesystem::temp_directory_path()/"omega-live-alpha.png";
        formats::ExportOptions options;
        options.transparent_png=true;
        OMEGA_CHECK(formats::export_document(saved.value(),png,options).ok());
        auto cut=formats::read_png_rgba(png);
        OMEGA_CHECK(cut.ok()&&cut.value().get_pixel(0,0).a==0&&cut.value().get_pixel(4,4).a==128);
        OMEGA_CHECK(formats::export_document(saved.value(),png).ok());
        auto white=formats::read_png_rgba(png);
        OMEGA_CHECK(white.ok()&&white.value().get_pixel(0,0).a==255);
        std::filesystem::remove(png);
        std::filesystem::remove(path);
    }
    return omega_test::finish("unit.develop_pipeline");
}
