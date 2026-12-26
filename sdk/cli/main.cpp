// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/prepress/preflight.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/gegl_gimp_adapter.hpp"
#include "omega/workers/inkscape_adapter.hpp"
#include "omega/workers/vtracer_adapter.hpp"

#include <chrono>
#include <iostream>
#include <string_view>

namespace {

omega::doc::Document build_demo_document() {
    omega::doc::Document doc;
    doc.title = "Omega Phase 0 Demo";
    doc.pixel_dimensions = {320, 200};
    omega::history::UndoStack history;
    omega::history::CommandDispatcher dispatcher(history);

    // 1. Raster layer
    omega::doc::Layer raster;
    raster.common.name = "Raster Backdrop";
    raster.common.kind = omega::doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(20, 20, 120, 100, omega::doc::Rgba8{30, 110, 220, 255});
    (void)dispatcher.dispatch(doc, std::make_unique<omega::cmd::AddLayerCommand>(std::move(raster)));

    // 2. Vector layer with cubic Bézier wave/badge
    omega::doc::Layer vec;
    vec.common.name = "Vector Ribbon";
    vec.common.kind = omega::doc::LayerKind::Vector;
    omega::doc::VectorPath p;
    p.move_to(110.0, 50.0);
    p.cubic_to(150.0, 10.0, 210.0, 10.0, 250.0, 50.0);
    p.line_to(250.0, 120.0);
    p.cubic_to(210.0, 150.0, 150.0, 150.0, 110.0, 120.0);
    p.close();
    p.fill = omega::doc::FillStyle{{0.92f, 0.30f, 0.24f, 0.90f}, omega::doc::FillRule::NonZero};
    p.stroke = omega::doc::StrokeStyle{{0.15f, 0.15f, 0.15f, 1.0f}, 2.0};
    vec.vector.paths.push_back(std::move(p));
    (void)dispatcher.dispatch(doc, std::make_unique<omega::cmd::AddLayerCommand>(std::move(vec)));

    // 3. Text layer
    omega::doc::Layer text;
    text.common.name = "Title Text";
    text.common.kind = omega::doc::LayerKind::Text;
    text.text.text_utf8 = "Omega Studio";
    text.text.font_path = omega::typo::TextShaper::find_default_system_font();
    text.text.font_size_px = 32.0;
    text.text.origin_x = 30.0;
    text.text.origin_y = 175.0;
    text.text.fill_color = {0.08f, 0.10f, 0.14f, 1.0f};
    (void)dispatcher.dispatch(doc, std::make_unique<omega::cmd::AddLayerCommand>(std::move(text)));

    return doc;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view cmd = (argc >= 2) ? argv[1] : "--help";

    if (cmd == "--self-test") {
        auto doc = build_demo_document();
        omega::render::RenderSurface surface(320, 200);
        omega::render::SoftwareRenderBackend backend;
        omega::typo::TextShaper shaper;
        omega::compositor::TiledCompositor comp;
        omega::render::ViewportRenderRequest req;
        auto res = comp.render(doc, req, backend, surface, shaper);
        if (!res) {
            std::cerr << "Render failed: " << res.error().message << "\n";
            return 1;
        }
        auto raster_caps = omega::workers::GeglGimpAdapter::probe_capabilities();
        auto ink_caps = omega::workers::InkscapeAdapter::probe_capabilities();
        std::cout << "omega-cli self-test OK | layers=" << doc.layers.size()
                  << " | gegl=" << raster_caps.has_gegl_library
                  << " | gimp=" << raster_caps.has_gimp_cli
                  << " | inkscape=" << ink_caps.available << "\n";
        return 0;
    }

    if (cmd == "render-demo" && argc >= 4) {
        const std::filesystem::path png_out = argv[2];
        const std::filesystem::path ogd_out = argv[3];
        auto doc = build_demo_document();
        omega::render::RenderSurface surface(320, 200);
        omega::render::SoftwareRenderBackend backend;
        omega::typo::TextShaper shaper;
        omega::compositor::TiledCompositor comp;
        omega::render::ViewportRenderRequest req;
        if (auto r = comp.render(doc, req, backend, surface, shaper); !r) {
            std::cerr << "Render failed: " << r.error().message << "\n";
            return 1;
        }
        if (auto r = omega::formats::write_png_rgba(png_out, surface); !r) {
            std::cerr << "PNG export failed: " << r.error().message << "\n";
            return 1;
        }
        if (auto r = omega::formats::save_ogd(doc, ogd_out); !r) {
            std::cerr << "OGD save failed: " << r.error().message << "\n";
            return 1;
        }
        std::cout << "Wrote demo PNG (" << png_out.string() << ") and OGD (" << ogd_out.string()
                  << ")\n";
        return 0;
    }

    if (cmd == "export" && argc >= 4) {
        const std::string_view fmt = argv[2];
        const std::filesystem::path out_path = argv[3];
        auto doc = build_demo_document();
        omega::formats::ExportOptions opts;
        if (fmt == "png") opts.format = omega::formats::ExportFormat::Png;
        else if (fmt == "bmp") opts.format = omega::formats::ExportFormat::Bmp;
        else if (fmt == "tiff") opts.format = omega::formats::ExportFormat::Tiff;
        else if (fmt == "jpg" || fmt == "jpeg") opts.format = omega::formats::ExportFormat::Jpeg;
        else if (fmt == "webp") opts.format = omega::formats::ExportFormat::Webp;
        else if (fmt == "svg") opts.format = omega::formats::ExportFormat::Svg;
        else if (fmt == "ogd") opts.format = omega::formats::ExportFormat::Ogd;
        else if (fmt == "ora") opts.format = omega::formats::ExportFormat::Ora;
        else if (fmt == "pdf") opts.format = omega::formats::ExportFormat::Pdf;
        else if (fmt == "pdfx1a") opts.format = omega::formats::ExportFormat::PdfX1a;
        else {
            std::cerr << "Unknown export format: " << fmt << "\n";
            return 1;
        }
        if (argc >= 5) opts.output_profile = argv[4];
        if (auto r = omega::formats::export_document(doc, out_path, opts); !r) {
            std::cerr << "Export failed: " << r.error().message << "\n";
            return 1;
        }
        std::cout << "Exported " << fmt << " -> " << out_path.string() << "\n";
        return 0;
    }

    if (cmd == "preflight") {
        auto doc = build_demo_document();
        const auto rep = omega::prepress::PreflightEngine::run(doc);
        std::cout << rep.to_json().dump(2) << "\n";
        return rep.passed() ? 0 : 2;
    }

    if (cmd == "benchmark") {
        const auto t0 = std::chrono::steady_clock::now();
        auto doc = build_demo_document();
        const auto snap = doc.snapshot();
        const auto t1 = std::chrono::steady_clock::now();
        const double us =
            std::chrono::duration<double, std::micro>(t1 - t0).count();
        std::cout << "snapshot_layers=" << snap.layers.size() << " elapsed_us=" << us << "\n";
        return 0;
    }

    std::cout << "Usage: omega-cli [--self-test | render-demo <out.png> <out.ogd> | export <png|bmp|tiff|jpg|jpeg|webp|svg|ogd|ora|pdf|pdfx1a> <out> [printer.icc for PDF/X] | preflight | benchmark]\n";
    return 0;
}
