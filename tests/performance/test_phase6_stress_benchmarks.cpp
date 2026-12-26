// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/document/tile_cache.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#endif

namespace {

double ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

long peak_rss_kb() {
#ifdef __linux__
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        return ru.ru_maxrss;
    }
#endif
    return -1;
}

double percentile(std::vector<double> values, double p) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const std::size_t idx = std::min<std::size_t>(
        values.size() - 1,
        static_cast<std::size_t>(p * static_cast<double>(values.size() - 1)));
    return values[idx];
}

} // namespace

int main() {
    using namespace omega;

    const auto tmp = std::filesystem::temp_directory_path() / "omega_p6_stress";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);

    // 1. 4 GB basic mode TileSpillCache budget enforcement & lossless reload
    {
        const std::size_t tile_bytes = doc::TileData::kByteSize;
        doc::TileSpillCache cache(tmp / "spill", tile_bytes * 2);
        std::vector<uint64_t> ids;
        for (int i = 0; i < 6; ++i) {
            auto tile = std::make_shared<doc::TileData>();
            for (std::size_t p = 0; p < tile->pixels.size(); p += 4U) {
                tile->pixels[p + 0U] = static_cast<uint8_t>(i * 37);
                tile->pixels[p + 1U] = static_cast<uint8_t>(i * 23);
                tile->pixels[p + 2U] = 150;
                tile->pixels[p + 3U] = 255;
            }
            ids.push_back(cache.store(std::move(tile)));
        }
        OMEGA_CHECK(cache.resident_bytes() <= tile_bytes * 2);
        OMEGA_CHECK(cache.evicted_count() >= 4);
        OMEGA_CHECK(cache.spilled_on_disk_count() >= 4);

        auto reloaded = cache.fetch(ids[0]);
        OMEGA_CHECK(reloaded.ok());
        OMEGA_CHECK(reloaded.value()->pixels[0] == 0 && reloaded.value()->pixels[2] == 150);
    }

    // 2. 100-layer mixed raster / vector / text stress document
    {
        doc::Document doc;
        doc.title = "Stress100Layers";
        doc.pixel_dimensions = {1280, 720};
        const std::string font_path = typo::TextShaper::find_default_system_font();

        for (int i = 0; i < 100; ++i) {
            doc::Layer layer;
            layer.common.name = "Layer_" + std::to_string(i);
            const double x = static_cast<double>((i * 11) % 1000);
            const double y = static_cast<double>((i * 7) % 580);
            if (i % 3 == 0) {
                layer.common.kind = doc::LayerKind::Raster;
                layer.raster.tiles.fill_rect(
                    static_cast<int32_t>(x), static_cast<int32_t>(y), 48, 48,
                    doc::Rgba8{static_cast<uint8_t>((i * 19) & 255),
                               static_cast<uint8_t>((i * 41) & 255), 180, 200});
            } else if (i % 3 == 1) {
                layer.common.kind = doc::LayerKind::Vector;
                doc::VectorPath vp;
                vp.move_to(x, y);
                vp.cubic_to(x + 20, y - 10, x + 40, y + 10, x + 60, y);
                vp.line_to(x + 60, y + 40);
                vp.close();
                vp.fill = doc::FillStyle{{0.2f, 0.5f, 0.9f, 0.8f}, doc::FillRule::NonZero};
                layer.vector.paths.push_back(std::move(vp));
            } else {
                layer.common.kind = doc::LayerKind::Text;
                layer.text.text_utf8 = "L" + std::to_string(i);
                layer.text.font_path = font_path;
                layer.text.font_size_px = 18.0;
                layer.text.origin_x = x;
                layer.text.origin_y = y + 20.0;
            }
            const Uuid lid = layer.common.id;
            doc.root_layer_ids.push_back(lid);
            doc.layers.emplace(lid, std::move(layer));
        }

        render::RenderSurface viewport(1280, 720);
        render::SoftwareRenderBackend backend;
        typo::TextShaper shaper;
        compositor::TiledCompositor comp;
        render::ViewportRenderRequest req;
        req.zoom_factor = 1.0;
        req.doc_to_device = Transform2d::identity();
        req.visible_doc_rect = Rect2d{0, 0, 1280, 720};

        std::vector<double> render_samples;
        for (int run = 0; run < 5; ++run) {
            const auto t0 = std::chrono::steady_clock::now();
            OMEGA_CHECK(comp.render(doc, req, backend, viewport, shaper).ok());
            render_samples.push_back(ms_since(t0));
        }
        const double p50_ms = percentile(render_samples, 0.50);
        const double p95_ms = percentile(render_samples, 0.95);

        const auto ogd_path = tmp / "stress100.ogd";
        const auto t_save = std::chrono::steady_clock::now();
        OMEGA_CHECK(formats::save_ogd(doc, ogd_path).ok());
        const double save_ms = ms_since(t_save);

        const auto t_load = std::chrono::steady_clock::now();
        auto loaded = formats::load_ogd(ogd_path);
        const double load_ms = ms_since(t_load);
        OMEGA_CHECK(loaded.ok() && loaded.value().root_layer_ids.size() == 100);

        prepress::PdfExportOptions pdf_opts;
        pdf_opts.output_profile = OMEGA_TEST_PROFILE;
        pdf_opts.standard = prepress::PdfStandard::PdfX4;
        pdf_opts.compress_streams = true;
        const auto t_pdf = std::chrono::steady_clock::now();
        auto pdf_res = prepress::PdfXWriter::export_pdf_bytes(doc, pdf_opts);
        const double pdf_ms = ms_since(t_pdf);
        OMEGA_CHECK(pdf_res.ok());
        if (!pdf_res) return omega_test::finish("perf.phase6_stress_benchmarks");
        OMEGA_CHECK(prepress::PdfXWriter::validate_pdf_bytes(pdf_res.value().first).valid);

        std::cout << "[BENCH-P6-100L] p50_ms=" << p50_ms
                  << " p95_ms=" << p95_ms
                  << " ogd_save_ms=" << save_ms
                  << " ogd_load_ms=" << load_ms
                  << " pdfx4_ms=" << pdf_ms
                  << " pdfx4_bytes=" << pdf_res.value().first.size() << "\n";
    }

    // 3. 10 ft x 4 ft flex banner (8640 x 3456 @ 72 DPI, ~29.86 MP sparse canvas)
    {
        doc::Document banner;
        banner.title = "FlexBanner_10x4ft";
        banner.pixel_dimensions = {8640, 3456};
        banner.dpi_x = 72.0;
        banner.dpi_y = 72.0;

        doc::Layer art;
        art.common.name = "BannerArt";
        art.common.kind = doc::LayerKind::Raster;
        for (int ty = 0; ty < 4; ++ty) {
            for (int tx = 0; tx < 6; ++tx) {
                art.raster.tiles.fill_rect(tx * 1400, ty * 850, 220, 220,
                                           doc::Rgba8{static_cast<uint8_t>(tx * 40),
                                                      static_cast<uint8_t>(ty * 60), 210, 255});
            }
        }
        const std::size_t sparse_bytes = art.raster.tiles.memory_bytes();
        const std::size_t full_bytes = 8640ULL * 3456ULL * 4ULL;
        OMEGA_CHECK(sparse_bytes < full_bytes / 4ULL);
        banner.root_layer_ids.push_back(art.common.id);
        banner.layers.emplace(art.common.id, std::move(art));

        render::RenderSurface viewport(1280, 720);
        render::SoftwareRenderBackend backend;
        typo::TextShaper shaper;
        compositor::TiledCompositor comp;

        render::ViewportRenderRequest req_mip;
        req_mip.zoom_factor = 0.14;
        req_mip.doc_to_device = Transform2d::scale(0.14, 0.14);
        req_mip.visible_doc_rect = Rect2d{0, 0, 8640, 3456};
        const auto t_mip = std::chrono::steady_clock::now();
        OMEGA_CHECK(comp.render(banner, req_mip, backend, viewport, shaper).ok());
        const double mip_ms = ms_since(t_mip);

        render::ViewportRenderRequest req_1x;
        req_1x.zoom_factor = 1.0;
        req_1x.doc_to_device = Transform2d::identity();
        req_1x.visible_doc_rect = Rect2d{0, 0, 1280, 720};
        const auto t_1x = std::chrono::steady_clock::now();
        OMEGA_CHECK(comp.render(banner, req_1x, backend, viewport, shaper).ok());
        const double cull_ms = ms_since(t_1x);

        std::cout << "[BENCH-P6-BANNER] dims=8640x3456 sparse_bytes=" << sparse_bytes
                  << " full_bytes=" << full_bytes
                  << " mip_overview_ms=" << mip_ms
                  << " culled_1x_ms=" << cull_ms
                  << " peak_rss_kb=" << peak_rss_kb() << "\n";
    }

    std::filesystem::remove_all(tmp);
    return omega_test::finish("perf.phase6_stress_benchmarks");
}
