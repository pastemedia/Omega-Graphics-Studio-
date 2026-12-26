// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/prepress/cmyk_separations.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/tools/retouch_engine.hpp"
#include "omega/tools/smart_object_and_warp.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::string read_text_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

int main() {
    using namespace omega;

    auto fill_surface = [](render::RenderSurface& s, doc::Rgba8 c) {
        for (std::size_t i = 0; i < s.rgba8.size(); i += 4U) {
            s.rgba8[i + 0U] = c.r;
            s.rgba8[i + 1U] = c.g;
            s.rgba8[i + 2U] = c.b;
            s.rgba8[i + 3U] = c.a;
        }
    };

    // 1. Native CMYK planar surface, ink limit, spot channels, separation previews & CutContour
    {
        render::RenderSurface rgb(16, 16);
        fill_surface(rgb, doc::Rgba8{255, 0, 0, 255});
        auto cmyk_base = prepress::CmykPlanarSurface::from_rgb_surface(
            rgb, color::ColorProfileId::Srgb, 300.0);
        OMEGA_CHECK(cmyk_base.width == 16 && cmyk_base.height == 16);
        OMEGA_CHECK(cmyk_base.max_total_ink_pct() <= 300.5);

        render::RenderSurface top_rgb(16, 16);
        fill_surface(top_rgb, doc::Rgba8{0, 0, 0, 128});
        auto cmyk_top = prepress::CmykPlanarSurface::from_rgb_surface(
            top_rgb, color::ColorProfileId::Srgb, 300.0);
        const uint8_t k_before = cmyk_base.k[0];
        cmyk_base.composite_over(cmyk_top, 1.0f);
        OMEGA_CHECK(cmyk_base.k[0] > k_before);

        prepress::SpotChannel spot;
        spot.name = "Pantone 485 C";
        spot.preview_rgb = doc::ColorRgba{0.85f, 0.1f, 0.12f, 1.0f};
        spot.plate.assign(16U * 16U, 200);
        cmyk_base.add_spot_channel(std::move(spot));
        OMEGA_CHECK(cmyk_base.spots.size() == 1);

        auto cyan_prev = prepress::render_separation_preview(cmyk_base, prepress::SeparationPlate::Cyan);
        OMEGA_CHECK(cyan_prev.width == 16 && cyan_prev.height == 16);

        auto spot_prev = prepress::render_separation_preview(
            cmyk_base, prepress::SeparationPlate::Spot, "Pantone 485 C");
        OMEGA_CHECK(spot_prev.get_pixel(0, 0).r > 0);

        // Tight ink limit triggers red alarm on TotalInkCoverage preview
        auto tic_surf = prepress::CmykPlanarSurface::create(4, 4);
        std::fill(tic_surf.c.begin(), tic_surf.c.end(), static_cast<uint8_t>(255));
        std::fill(tic_surf.m.begin(), tic_surf.m.end(), static_cast<uint8_t>(255));
        std::fill(tic_surf.y.begin(), tic_surf.y.end(), static_cast<uint8_t>(255));
        std::fill(tic_surf.k.begin(), tic_surf.k.end(), static_cast<uint8_t>(255));
        std::fill(tic_surf.alpha.begin(), tic_surf.alpha.end(), static_cast<uint8_t>(255));
        OMEGA_CHECK(tic_surf.max_total_ink_pct() > 350.0);
        auto tic_prev = prepress::render_separation_preview(
            tic_surf, prepress::SeparationPlate::TotalInkCoverage, "", 240.0);
        OMEGA_CHECK(tic_prev.get_pixel(0, 0).r == 255 && tic_prev.get_pixel(0, 0).g == 0);

        // CutContour SVG export
        doc::Document cut_doc;
        cut_doc.pixel_dimensions = {200, 100};
        doc::Layer cut_layer;
        cut_layer.common.name = "CutContour";
        cut_layer.common.kind = doc::LayerKind::Vector;
        cut_layer.common.extra_metadata["spot_color"] = "CutContour";
        cut_layer.common.extra_metadata["is_cut_contour"] = true;
        doc::VectorPath cp;
        cp.move_to(10.0, 10.0);
        cp.line_to(190.0, 10.0);
        cp.line_to(190.0, 90.0);
        cp.line_to(10.0, 90.0);
        cp.close();
        cp.stroke = doc::StrokeStyle{{1.0f, 0.0f, 1.0f, 1.0f}, 1.0};
        cut_layer.vector.paths.push_back(std::move(cp));
        cut_doc.root_layer_ids.push_back(cut_layer.common.id);
        cut_doc.layers.emplace(cut_layer.common.id, std::move(cut_layer));

        const auto cut_svg = std::filesystem::temp_directory_path() / "omega_p6_cut.svg";
        auto cut_res = prepress::export_cut_contour_svg(cut_doc, cut_svg, "CutContour");
        OMEGA_CHECK(cut_res.ok());
        OMEGA_CHECK(cut_res.value() == 1);
        const std::string svg_text = read_text_file(cut_svg);
        OMEGA_CHECK(svg_text.find("CutContour") != std::string::npos);
        OMEGA_CHECK(svg_text.find("<path") != std::string::npos);
        std::filesystem::remove(cut_svg);
    }

    // 2. PDF/X-1a:2001 CMYK-only flattened export & strict validation
    {
        const auto preset = *prepress::PrintPresetCatalog::find_by_id("offset-business-card");
        doc::Document doc = prepress::PrintPresetCatalog::create_document_from_preset(preset, "X1aCard");

        doc::Layer raster;
        raster.common.name = "HeroPhoto";
        raster.common.kind = doc::LayerKind::Raster;
        raster.raster.tiles.fill_rect(10, 10, 64, 48, doc::Rgba8{30, 120, 210, 255});
        raster.raster.tiles.fill_rect(25, 20, 24, 24, doc::Rgba8{220, 80, 40, 140}); // flattened
        doc.root_layer_ids.push_back(raster.common.id);
        doc.layers.emplace(raster.common.id, std::move(raster));

        doc::Layer vec;
        vec.common.name = "Emblem";
        vec.common.kind = doc::LayerKind::Vector;
        doc::VectorPath vp;
        vp.move_to(100.0, 40.0);
        vp.cubic_to(140.0, 10.0, 200.0, 10.0, 240.0, 40.0);
        vp.line_to(240.0, 120.0);
        vp.close();
        vp.fill = doc::FillStyle{{0.9f, 0.25f, 0.1f, 1.0f}, doc::FillRule::NonZero};
        vp.stroke = doc::StrokeStyle{{0.1f, 0.1f, 0.1f, 1.0f}, 1.5};
        vec.vector.paths.push_back(std::move(vp));
        doc.root_layer_ids.push_back(vec.common.id);
        doc.layers.emplace(vec.common.id, std::move(vec));

        prepress::PdfExportOptions opts;
        opts.output_profile = OMEGA_TEST_PROFILE;
        opts.standard = prepress::PdfStandard::PdfX1a;
        opts.bleed = preset.bleed;
        opts.safe = preset.safe;
        opts.marks = preset.marks;
        opts.compress_streams = true;

        auto x1a = prepress::PdfXWriter::export_pdf_bytes(doc, opts);
        OMEGA_CHECK(x1a.ok());
        if (!x1a) return omega_test::finish("unit.phase6_cmyk_smart_retouch");
        OMEGA_CHECK(x1a.value().second.flattened_root_layers == 1);
        OMEGA_CHECK(x1a.value().second.vector_paths_emitted > 0);
        const auto& bytes = x1a.value().first;
        const auto hdr_len = static_cast<std::ptrdiff_t>(std::min<std::size_t>(8, bytes.size()));
        const std::string header(bytes.begin(), bytes.begin() + hdr_len);
        OMEGA_CHECK(header == "%PDF-1.3");

        const auto report = prepress::PdfXWriter::validate_pdf_bytes(bytes);
        OMEGA_CHECK(report.valid);
        OMEGA_CHECK(report.has_pdfx1a);
        OMEGA_CHECK(report.has_cmyk_only);
        OMEGA_CHECK(report.xref_offsets_valid);
        OMEGA_CHECK(report.has_output_intent);
        OMEGA_CHECK(report.has_preserved_vectors);

        const std::string raw(bytes.begin(), bytes.end());
        OMEGA_CHECK(raw.find("/DeviceRGB") == std::string::npos);
        OMEGA_CHECK(raw.find("/SMask") == std::string::npos);

        // Unified document exporter path
        const auto x1a_path = std::filesystem::temp_directory_path() / "omega_p6_export_x1a.pdf";
        formats::ExportOptions eopts;
        eopts.output_profile = OMEGA_TEST_PROFILE;
        eopts.format = formats::ExportFormat::PdfX1a;
        OMEGA_CHECK(formats::export_document(doc, x1a_path, eopts).ok());
        std::vector<uint8_t> disk_bytes;
        {
            std::ifstream pin(x1a_path, std::ios::binary);
            disk_bytes.assign((std::istreambuf_iterator<char>(pin)),
                              std::istreambuf_iterator<char>());
        }
        const auto disk_report = prepress::PdfXWriter::validate_pdf_bytes(disk_bytes);
        OMEGA_CHECK(disk_report.valid && disk_report.has_pdfx1a && disk_report.has_cmyk_only);
        std::filesystem::remove(x1a_path);
    }

    // 3. Embedded Smart Object: .ogd assets/<sha256> round-trip + compositor rendering
    {
        doc::SparseTileBuffer proxy;
        proxy.fill_rect(0, 0, 32, 32, doc::Rgba8{20, 200, 140, 255});
        const std::vector<uint8_t> embedded_payload = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
                                                       0x01, 0x02, 0x03, 0x04};
        doc::Layer smart = tools::create_embedded_smart_object(
            "LogoSmart", "image/png", embedded_payload, 32, 32, proxy);
        const std::string expected_sha = smart.smart_object.source_sha256;
        OMEGA_CHECK(smart.common.kind == doc::LayerKind::SmartObject);
        OMEGA_CHECK(!expected_sha.empty());
        OMEGA_CHECK(smart.smart_object.embedded_bytes == embedded_payload);

        doc::Document sdoc;
        sdoc.pixel_dimensions = {128, 128};
        smart.common.transform = Transform2d::translate(16.0, 20.0);
        const Uuid sid = smart.common.id;
        sdoc.root_layer_ids.push_back(sid);
        sdoc.layers.emplace(sid, std::move(smart));

        const auto ogd_path = std::filesystem::temp_directory_path() / "omega_p6_smart.ogd";
        OMEGA_CHECK(formats::save_ogd(sdoc, ogd_path).ok());
        auto reloaded = formats::load_ogd(ogd_path);
        OMEGA_CHECK(reloaded.ok());
        const auto* rlayer = reloaded.value().find_layer(sid);
        OMEGA_CHECK(rlayer != nullptr);
        OMEGA_CHECK(rlayer->common.kind == doc::LayerKind::SmartObject);
        OMEGA_CHECK(rlayer->smart_object.source_sha256 == expected_sha);
        OMEGA_CHECK(rlayer->smart_object.embedded_bytes == embedded_payload);
        OMEGA_CHECK(rlayer->smart_object.cached_proxy_tiles.get_pixel(8, 8).g == 200);

        render::RenderSurface canvas(128, 128);
        render::SoftwareRenderBackend backend;
        typo::TextShaper shaper;
        compositor::TiledCompositor comp;
        render::ViewportRenderRequest req;
        req.zoom_factor = 1.0;
        req.doc_to_device = Transform2d::identity();
        req.visible_doc_rect = Rect2d{0, 0, 128, 128};
        OMEGA_CHECK(comp.render(reloaded.value(), req, backend, canvas, shaper).ok());
        OMEGA_CHECK(canvas.get_pixel(24, 28).g > 150 && canvas.get_pixel(24, 28).a == 255);
        std::filesystem::remove(ogd_path);
    }

    // 4. Perspective & Mesh Warp
    {
        doc::SparseTileBuffer src;
        src.fill_rect(0, 0, 40, 40, doc::Rgba8{255, 180, 40, 255});
        const Rect2d src_bounds{0.0, 0.0, 40.0, 40.0};

        tools::PerspectiveQuad quad{{4.0, 0.0}, {36.0, 2.0}, {42.0, 40.0}, {0.0, 38.0}};
        auto warped = tools::warp_perspective_tiles(src, src_bounds, quad);
        OMEGA_CHECK(warped.ok());
        OMEGA_CHECK(warped.value().get_pixel(20, 20).r > 200);
        OMEGA_CHECK(warped.value().get_pixel(20, 20).a > 200);

        // Degenerate singular quad must be rejected
        tools::PerspectiveQuad singular{{10.0, 10.0}, {10.0, 10.0}, {10.0, 10.0}, {10.0, 10.0}};
        OMEGA_CHECK(!tools::warp_perspective_tiles(src, src_bounds, singular).ok());

        // Mesh warp (3x3 grid)
        auto grid = tools::MeshWarpGrid::identity(src_bounds, 3, 3);
        grid.points[4].y += 4.0; // nudge center control point down
        auto mwarped = tools::warp_mesh_tiles(src, src_bounds, grid);
        OMEGA_CHECK(mwarped.ok());
        OMEGA_CHECK(mwarped.value().get_pixel(20, 20).r > 200);
    }

    // 5. Clone Stamp & Healing Brush with atomic undo
    {
        doc::Document rdoc;
        rdoc.pixel_dimensions = {100, 100};
        doc::Layer rl;
        rl.common.name = "Photo";
        rl.common.kind = doc::LayerKind::Raster;
        // Source region: textured bright blue + bright dot at (20,20)
        rl.raster.tiles.fill_rect(0, 0, 100, 100, doc::Rgba8{100, 100, 100, 255});
        rl.raster.tiles.fill_rect(10, 10, 20, 20, doc::Rgba8{40, 120, 220, 255});
        rl.raster.tiles.set_pixel(20, 20, doc::Rgba8{90, 170, 250, 255});
        // Destination region: uniform red base
        rl.raster.tiles.fill_rect(50, 50, 30, 30, doc::Rgba8{200, 60, 60, 255});
        const Uuid rid = rl.common.id;
        rdoc.root_layer_ids.push_back(rid);
        rdoc.layers.emplace(rid, std::move(rl));

        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);
        tools::RetouchSettings cfg;
        cfg.radius = 6.0;
        cfg.hardness = 1.0;
        cfg.opacity = 1.0f;

        // Clone stamp copies source blue directly to (60, 60)
        OMEGA_CHECK(tools::CloneStampTool::apply_stamp(
                        rdoc, dispatcher, rid, 20.0, 20.0, 60.0, 60.0, cfg)
                        .ok());
        const doc::Rgba8 cloned = rdoc.find_layer(rid)->raster.tiles.get_pixel(60, 60);
        OMEGA_CHECK(cloned.b > 200);
        OMEGA_CHECK(undo.undo(rdoc).ok());
        const doc::Rgba8 restored = rdoc.find_layer(rid)->raster.tiles.get_pixel(60, 60);
        OMEGA_CHECK(restored.r == 200 && restored.g == 60 && restored.b == 60);

        // Healing brush transfers texture delta while staying near destination mean red
        OMEGA_CHECK(tools::HealingBrushTool::apply_heal(
                        rdoc, dispatcher, rid, 20.0, 20.0, 65.0, 65.0, cfg)
                        .ok());
        const doc::Rgba8 healed = rdoc.find_layer(rid)->raster.tiles.get_pixel(65, 65);
        OMEGA_CHECK(healed.r > 180); // matches destination tone, not raw blue source
        OMEGA_CHECK(undo.undo(rdoc).ok());
        const doc::Rgba8 heal_restored = rdoc.find_layer(rid)->raster.tiles.get_pixel(65, 65);
        OMEGA_CHECK(heal_restored.r == 200 && heal_restored.g == 60 && heal_restored.b == 60);
    }

    return omega_test::finish("unit.phase6_cmyk_smart_retouch");
}
