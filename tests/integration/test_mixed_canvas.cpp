// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <filesystem>

int main() {
    using namespace omega;

    doc::Document doc;
    doc.pixel_dimensions = {320, 200};
    history::UndoStack undo;
    history::CommandDispatcher dispatcher(undo);

    // Layer 1: Blue raster block at (20,20)-(100,100)
    doc::Layer raster;
    raster.common.name = "Raster";
    raster.common.kind = doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(20, 20, 80, 80, doc::Rgba8{20, 90, 220, 255});
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(raster))).ok());

    // Layer 2: Red vector shape at (140,30)-(240,110)
    doc::Layer vec;
    vec.common.name = "Vector";
    vec.common.kind = doc::LayerKind::Vector;
    doc::VectorPath p;
    p.move_to(140.0, 30.0);
    p.cubic_to(170.0, 10.0, 210.0, 10.0, 240.0, 30.0);
    p.line_to(240.0, 110.0);
    p.line_to(140.0, 110.0);
    p.close();
    p.fill = doc::FillStyle{{0.90f, 0.15f, 0.15f, 1.0f}, doc::FillRule::NonZero};
    vec.vector.paths.push_back(std::move(p));
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(vec))).ok());

    // Layer 3: Shaped FreeType text at (30, 165)
    const std::string font_path = typo::TextShaper::find_default_system_font();
    OMEGA_CHECK(!font_path.empty());
    doc::Layer text;
    text.common.name = "Text";
    text.common.kind = doc::LayerKind::Text;
    text.text.text_utf8 = "Omega";
    text.text.font_path = font_path;
    text.text.font_size_px = 36.0;
    text.text.origin_x = 30.0;
    text.text.origin_y = 165.0;
    text.text.fill_color = {0.0f, 0.0f, 0.0f, 1.0f};
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(text))).ok());

    render::RenderSurface surface(320, 200);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    OMEGA_CHECK(comp.render(doc, req, backend, surface, shaper).ok());

    // Check blue raster pixel
    const doc::Rgba8 p_raster = surface.get_pixel(50, 50);
    OMEGA_CHECK(p_raster.b > 180 && p_raster.r < 50);

    // Check red vector pixel
    const doc::Rgba8 p_vec = surface.get_pixel(190, 70);
    OMEGA_CHECK(p_vec.r > 200 && p_vec.b < 60);

    // Check that text region contains dark ink pixels (not all pure white)
    int dark_text_pixels = 0;
    for (int32_t y = 125; y < 180; ++y) {
        for (int32_t x = 25; x < 220; ++x) {
            const doc::Rgba8 px = surface.get_pixel(x, y);
            if (px.r < 120 && px.g < 120 && px.b < 120) {
                ++dark_text_pixels;
            }
        }
    }
    OMEGA_CHECK(dark_text_pixels > 100);

    // Verify FreeType outline extraction produces vector segments
    auto shaped = shaper.shape("Omega", font_path, 36.0, true);
    OMEGA_CHECK(shaped.ok());
    OMEGA_CHECK(shaped.value().glyphs.size() == 5);
    OMEGA_CHECK(!shaped.value().glyphs[0].outline.segments.empty());

    // A quarter-size preview must scale the glyphs as well as their origins.
    render::RenderSurface preview(80, 40);
    backend.begin_frame(preview, {1, 1, 1, 1});
    backend.draw_glyph_run(shaped.value(), doc::FillStyle{{0, 0, 0, 1}, doc::FillRule::NonZero},
                           Transform2d::scale(.25, .25).compose(Transform2d::translate(4, 12)), 1);
    backend.end_frame();
    int preview_ink = 0, overflow = 0;
    for (int y = 0; y < preview.height; ++y) {
        for (int x = 0; x < preview.width; ++x) {
            if (preview.get_pixel(x, y).r < 128) {
                ++preview_ink;
                if (y > 17 || x > 48) ++overflow;
            }
        }
    }
    OMEGA_CHECK(preview_ink > 12 && overflow == 0);

    // PNG encode/write/read round trip
    const auto png_path = std::filesystem::temp_directory_path() / "omega_mixed_canvas_test.png";
    std::filesystem::remove(png_path);
    OMEGA_CHECK(formats::write_png_rgba(png_path, surface).ok());
    auto loaded = formats::read_png_rgba(png_path);
    OMEGA_CHECK(loaded.ok());
    OMEGA_CHECK(loaded.value().width == 320 && loaded.value().height == 200);
    OMEGA_CHECK(loaded.value().get_pixel(50, 50).b > 180);
    std::filesystem::remove(png_path);

    return omega_test::finish("integration.mixed_canvas");
}
