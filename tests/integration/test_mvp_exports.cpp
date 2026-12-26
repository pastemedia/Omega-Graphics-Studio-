// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/formats/bmp_codec.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/formats/tiff_codec.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/typography/text_shaper.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

int main() {
    using namespace omega;

    const auto out_dir = std::filesystem::temp_directory_path() / "omega_phase1_export_test";
    std::filesystem::remove_all(out_dir);
    std::filesystem::create_directories(out_dir);

    doc::Document doc = doc::Document::create_from_physical(
        "Export Fixture", {240.0, 160.0, PhysicalUnit::Pixels}, 150.0, 150.0);
    history::UndoStack undo;
    history::CommandDispatcher dispatcher(undo);

    doc::Guide g;
    g.orientation = doc::GuideOrientation::Vertical;
    g.position = 120.0;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddGuideCommand>(g)).ok());

    doc::Layer raster;
    raster.common.name = "BlueBox";
    raster.common.kind = doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(10, 10, 60, 60, doc::Rgba8{15, 80, 230, 255});
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(raster))).ok());

    doc::Layer vec;
    vec.common.name = "RedShape";
    vec.common.kind = doc::LayerKind::Vector;
    doc::VectorPath p;
    p.move_to(100.0, 20.0);
    p.line_to(190.0, 20.0);
    p.line_to(190.0, 80.0);
    p.line_to(100.0, 80.0);
    p.close();
    p.fill = doc::FillStyle{{0.90f, 0.12f, 0.12f, 1.0f}, doc::FillRule::NonZero};
    vec.vector.paths.push_back(std::move(p));
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(vec))).ok());

    doc::Layer txt;
    txt.common.name = "Caption";
    txt.common.kind = doc::LayerKind::Text;
    txt.text.text_utf8 = "Omega";
    txt.text.font_path = typo::TextShaper::find_default_system_font();
    txt.text.font_size_px = 28.0;
    txt.text.origin_x = 20.0;
    txt.text.origin_y = 135.0;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(txt))).ok());

    // Export PNG, BMP, TIFF, SVG, and .ogd
    const auto png_p = out_dir / "out.png";
    const auto bmp_p = out_dir / "out.bmp";
    const auto tif_p = out_dir / "out.tif";
    const auto svg_p = out_dir / "out.svg";
    const auto ogd_p = out_dir / "out.ogd";

    OMEGA_CHECK(formats::export_document(doc, png_p, {formats::ExportFormat::Png}).ok());
    OMEGA_CHECK(formats::export_document(doc, bmp_p, {formats::ExportFormat::Bmp}).ok());
    OMEGA_CHECK(formats::export_document(doc, tif_p, {formats::ExportFormat::Tiff}).ok());
    OMEGA_CHECK(formats::export_document(doc, svg_p, {formats::ExportFormat::Svg}).ok());
    OMEGA_CHECK(formats::export_document(doc, ogd_p, {formats::ExportFormat::Ogd}).ok());

    // Verify all 3 raster exports match dimensions and key pixel colors
    auto png = formats::read_png_rgba(png_p);
    auto bmp = formats::read_bmp_rgba(bmp_p);
    auto tif = formats::read_tiff_rgba(tif_p);
    OMEGA_CHECK(png.ok() && bmp.ok() && tif.ok());
    OMEGA_CHECK(png.value().width == 240 && png.value().height == 160);
    OMEGA_CHECK(bmp.value().width == 240 && bmp.value().height == 160);
    OMEGA_CHECK(tif.value().width == 240 && tif.value().height == 160);
    OMEGA_CHECK(bmp.value().get_pixel(30, 30) == png.value().get_pixel(30, 30));
    OMEGA_CHECK(tif.value().get_pixel(30, 30) == png.value().get_pixel(30, 30));
    OMEGA_CHECK(bmp.value().get_pixel(140, 50) == png.value().get_pixel(140, 50));
    OMEGA_CHECK(tif.value().get_pixel(140, 50) == png.value().get_pixel(140, 50));

    // Verify SVG export is valid and threat-free
    std::string svg_text;
    {
        std::ifstream s_in(svg_p);
        std::ostringstream oss;
        oss << s_in.rdbuf();
        svg_text = oss.str();
    }
    OMEGA_CHECK(svg_text.find("data:image/png;base64,")!=std::string::npos);
    OMEGA_CHECK(svg_text.find("<svg") != std::string::npos);
    OMEGA_CHECK(svg_text.find("<path") != std::string::npos);
    OMEGA_CHECK(svg_text.find("<text") != std::string::npos);
    OMEGA_CHECK(!formats::sanitize_svg(svg_text).had_threats());

    // Verify .ogd round-trips physical_size, artboards, and guides
    auto reopened = formats::load_ogd(ogd_p);
    OMEGA_CHECK(reopened.ok());
    OMEGA_CHECK(reopened.value().artboards.size() == 1);
    OMEGA_CHECK(reopened.value().guides.size() == 1);
    OMEGA_CHECK_NEAR(reopened.value().guides[0].position, 120.0, 1e-9);
    OMEGA_CHECK(reopened.value().physical_size.unit == PhysicalUnit::Pixels);
    OMEGA_CHECK(reopened.value().layers.size() == 3);

    std::filesystem::remove_all(out_dir);
    return omega_test::finish("integration.mvp_exports");
}
