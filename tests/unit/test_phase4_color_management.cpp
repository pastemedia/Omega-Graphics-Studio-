// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cmath>

using namespace omega;

namespace {

int abs_diff(uint8_t a, uint8_t b) {
    return std::abs(static_cast<int>(a) - static_cast<int>(b));
}

} // namespace

int main() {
    using color::ColorManager;
    using color::ColorProfileId;

    {
        auto flat=doc::Document::create_from_physical("Runs",{520,1,PhysicalUnit::Pixels},96,96);
        doc::Layer raster;
        raster.common.kind=doc::LayerKind::Raster;
        for(int x=0;x<520;++x){
            auto a=static_cast<uint8_t>((x/20%3)*100);
            raster.raster.tiles.set_pixel(x,0,{0,a,0,a});
        }
        const auto key=raster.common.id;
        flat.layers.emplace(key,raster);flat.root_layer_ids.push_back(key);
        OMEGA_CHECK(ColorManager::convert_profile(flat,ColorProfileId::DisplayP3).ok());
        const auto expected=ColorManager::transform_rgb8({0,255,0,255},ColorProfileId::Srgb,ColorProfileId::DisplayP3);
        for(int x=0;x<520;++x){
            const auto pix=flat.layers.at(key).raster.tiles.get_pixel(x,0);
            const int a=(x/20%3)*100;
            OMEGA_CHECK(pix.a==a && pix.r==(expected.r*a+127)/255 &&
                        pix.g==(expected.g*a+127)/255 && pix.b==(expected.b*a+127)/255);
        }
    }
    {
        auto dense=doc::Document::create_from_physical("Photo",{256,256,PhysicalUnit::Pixels},96,96);
        doc::Layer layer;
        layer.common.kind=doc::LayerKind::Raster;
        for(int y=0;y<256;++y)for(int x=0;x<256;++x)
            layer.raster.tiles.set_pixel(x,y,{uint8_t(x),uint8_t(y),uint8_t(x+y),255});
        const auto key=layer.common.id;
        dense.layers.emplace(key,layer);dense.root_layer_ids.push_back(key);
        OMEGA_CHECK(ColorManager::convert_profile(dense,ColorProfileId::DisplayP3).ok());
        for(int y=0;y<256;y+=11)for(int x=0;x<256;x+=7){
            auto expected=ColorManager::transform_rgb8(layer.raster.tiles.get_pixel(x,y),ColorProfileId::Srgb,ColorProfileId::DisplayP3);
            auto pixel=dense.layers.at(key).raster.tiles.get_pixel(x,y);
            OMEGA_CHECK(pixel.r==expected.r && pixel.g==expected.g && pixel.b==expected.b && pixel.a==255);
        }
    }
    // 1. Reference colorimetric accuracy (matches LittleCMS 2 / ICC spec matrices)
    const doc::Rgba8 srgb_red{255, 0, 0, 255};
    const doc::Rgba8 adobe_red =
        ColorManager::transform_rgb8(srgb_red, ColorProfileId::Srgb, ColorProfileId::AdobeRgb1998);
    OMEGA_CHECK(abs_diff(adobe_red.r, 219) <= 2);
    OMEGA_CHECK(adobe_red.g <= 2 && adobe_red.b <= 2);

    const doc::Rgba8 srgb_green{0, 255, 0, 255};
    const doc::Rgba8 adobe_green = ColorManager::transform_rgb8(
        srgb_green, ColorProfileId::Srgb, ColorProfileId::AdobeRgb1998);
    OMEGA_CHECK(abs_diff(adobe_green.r, 144) <= 3);
    OMEGA_CHECK(abs_diff(adobe_green.g, 255) <= 2);
    OMEGA_CHECK(abs_diff(adobe_green.b, 60) <= 3);

    const doc::Rgba8 p3_green =
        ColorManager::transform_rgb8(srgb_green, ColorProfileId::Srgb, ColorProfileId::DisplayP3);
    OMEGA_CHECK(abs_diff(p3_green.r, 117) <= 3);
    OMEGA_CHECK(abs_diff(p3_green.g, 251) <= 3);
    OMEGA_CHECK(abs_diff(p3_green.b, 76) <= 3);

    // Round-trip stability sRGB -> AdobeRGB -> sRGB
    const doc::Rgba8 mid_color{180, 90, 60, 255};
    const doc::Rgba8 rt = ColorManager::transform_rgb8(
        ColorManager::transform_rgb8(mid_color, ColorProfileId::Srgb, ColorProfileId::AdobeRgb1998),
        ColorProfileId::AdobeRgb1998, ColorProfileId::Srgb);
    OMEGA_CHECK(abs_diff(rt.r, mid_color.r) <= 2);
    OMEGA_CHECK(abs_diff(rt.g, mid_color.g) <= 2);
    OMEGA_CHECK(abs_diff(rt.b, mid_color.b) <= 2);

    // Neutral gray preserved across profiles
    const doc::Rgba8 gray{128, 128, 128, 255};
    const doc::Rgba8 gray_p3 =
        ColorManager::transform_rgb8(gray, ColorProfileId::Srgb, ColorProfileId::DisplayP3);
    OMEGA_CHECK(abs_diff(gray_p3.r, 128) <= 2 && abs_diff(gray_p3.g, 128) <= 2 &&
                abs_diff(gray_p3.b, 128) <= 2);

    // 2. Distinct ICC Assign (no pixel change) vs. Convert (pixels transformed)
    doc::Document doc;
    doc.pixel_dimensions = PixelSize{16, 16};
    doc.icc_profile_name = std::string(ColorManager::profile_display_name(ColorProfileId::Srgb));

    doc::Layer raster;
    raster.common.kind = doc::LayerKind::Raster;
    raster.common.name = "ColorPatch";
    raster.raster.tiles.fill_rect(0, 0, 8, 8, doc::Rgba8{255, 0, 0, 255});
    raster.raster.tiles.fill_rect(8, 0, 8, 8, doc::Rgba8{0, 255, 0, 255});
    const Uuid rid = raster.common.id;
    doc.root_layer_ids.push_back(rid);
    doc.layers.emplace(rid, std::move(raster));

    // Assign Adobe RGB -> pixels MUST stay identical
    OMEGA_CHECK(ColorManager::assign_profile(doc, ColorProfileId::AdobeRgb1998).ok());
    OMEGA_CHECK(doc.icc_profile_name == "Adobe RGB (1998)");
    OMEGA_CHECK(doc.find_layer(rid)->raster.tiles.get_pixel(2, 2).r == 255);
    OMEGA_CHECK(doc.find_layer(rid)->raster.tiles.get_pixel(10, 2).g == 255);

    // Reset to sRGB and Convert to Adobe RGB -> pixels MUST change accurately
    OMEGA_CHECK(ColorManager::assign_profile(doc, ColorProfileId::Srgb).ok());
    OMEGA_CHECK(ColorManager::convert_profile(doc, ColorProfileId::AdobeRgb1998).ok());
    OMEGA_CHECK(doc.icc_profile_name == "Adobe RGB (1998)");
    const doc::Rgba8 conv_r = doc.find_layer(rid)->raster.tiles.get_pixel(2, 2);
    OMEGA_CHECK(abs_diff(conv_r.r, 219) <= 2);

    {
        auto check=doc.snapshot();
        doc::Layer art;
        art.common.kind=doc::LayerKind::Vector;
        art.vector.raw_svg="<svg/>";
        auto key=art.common.id;
        check.root_layer_ids.push_back(key);check.layers.emplace(key,std::move(art));
        doc::Layer text;
        text.common.kind=doc::LayerKind::Text;
        text.text.text_utf8="A";
        text.text.inks.push_back({0,1,{.6f,.25f,.17f,.8f}});
        auto id=text.common.id;
        check.root_layer_ids.push_back(id);check.layers.emplace(id,std::move(text));
        OMEGA_CHECK(ColorManager::convert_profile(check,ColorProfileId::DisplayP3).ok());
        OMEGA_CHECK(check.layers.at(key).vector.raw_svg.empty());
        auto ink=check.layers.at(id).text.ink_at(0);
        OMEGA_CHECK(ink.r!=.6f&&ink.a==.8f);
    }
    // 3. Soft-proofing & out-of-gamut detection under FOGRA39 CMYK
    OMEGA_CHECK(!ColorManager::is_in_gamut({0.0f, 1.0f, 0.0f, 1.0f}, ColorProfileId::Srgb,
                                           ColorProfileId::CmykFogra39));
    OMEGA_CHECK(ColorManager::is_in_gamut({0.5f, 0.5f, 0.5f, 1.0f}, ColorProfileId::Srgb,
                                          ColorProfileId::CmykFogra39));

    render::RenderSurface surf(16, 16);
    for (int32_t y = 0; y < 16; ++y) {
        for (int32_t x = 0; x < 16; ++x) {
            const std::size_t idx = (static_cast<std::size_t>(y) * 16U + static_cast<std::size_t>(x)) * 4U;
            if (x < 8) { // vivid neon green (out-of-gamut)
                surf.rgba8[idx + 0] = 0;
                surf.rgba8[idx + 1] = 255;
                surf.rgba8[idx + 2] = 0;
                surf.rgba8[idx + 3] = 255;
            } else { // neutral gray (in-gamut)
                surf.rgba8[idx + 0] = 128;
                surf.rgba8[idx + 1] = 128;
                surf.rgba8[idx + 2] = 128;
                surf.rgba8[idx + 3] = 255;
            }
        }
    }
    color::SoftProofConfig cfg;
    cfg.enabled = true;
    cfg.proof_profile = ColorProfileId::CmykFogra39;
    cfg.gamut_warning = true;
    cfg.gamut_alarm_color = {160, 160, 160, 255};
    const auto stats = ColorManager::apply_soft_proof(surf, ColorProfileId::Srgb, cfg);
    OMEGA_CHECK(stats.out_of_gamut_pixels == 128);
    OMEGA_CHECK(surf.get_pixel(2, 2).r == 160 && surf.get_pixel(2, 2).g == 160);
    OMEGA_CHECK(abs_diff(surf.get_pixel(12, 2).r, 128) <= 2);

    // 4. Compositor soft-proof integration
    doc::Document comp_doc;
    comp_doc.pixel_dimensions = PixelSize{16, 16};
    doc::Layer fill_l;
    fill_l.common.kind = doc::LayerKind::Fill;
    fill_l.fill.solid_color = {0.0f, 1.0f, 0.0f, 1.0f};
    const Uuid fid = fill_l.common.id;
    comp_doc.root_layer_ids.push_back(fid);
    comp_doc.layers.emplace(fid, std::move(fill_l));

    render::RenderSurface out_surf(16, 16);
    render::SoftwareRenderBackend sw;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.enable_soft_proof = true;
    req.highlight_gamut_warning = true;
    OMEGA_CHECK(comp.render(comp_doc, req, sw, out_surf, shaper).ok());
    OMEGA_CHECK(out_surf.get_pixel(4, 4).r == 160 && out_surf.get_pixel(4, 4).g == 160);

    // 5. CMYK round-trip helper
    const auto cmyk = ColorManager::rgb_to_cmyk({1.0f, 0.0f, 0.0f, 1.0f});
    OMEGA_CHECK(cmyk.c < 0.01 && cmyk.m > 0.99 && cmyk.y > 0.99 && cmyk.k < 0.01);
    const auto back = ColorManager::cmyk_to_rgb(cmyk);
    OMEGA_CHECK(back.r > 0.99f && back.g < 0.01f && back.b < 0.01f);

    return omega_test::finish("unit.phase4_color_management");
}
