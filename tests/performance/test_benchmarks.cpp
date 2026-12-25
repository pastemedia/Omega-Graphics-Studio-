// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/vtracer_adapter.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
double ms_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

long read_peak_rss_kb() {
#ifdef __linux__
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("VmHWM:", 0) == 0) {
            return std::stol(line.substr(6));
        }
    }
#endif
    return -1;
}
} // namespace

int main() {
    using namespace omega;

    // 1. 100-layer mixed document construction & O(1) CoW snapshot benchmark
    doc::Document doc;
    doc.pixel_dimensions = {512, 512};
    const auto t_build = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) {
        doc::Layer layer;
        layer.common.name = "Layer " + std::to_string(i);
        if (i % 2 == 0) {
            layer.common.kind = doc::LayerKind::Raster;
            layer.raster.tiles.fill_rect((i * 3) % 200, (i * 5) % 200, 32, 32,
                                         doc::Rgba8{static_cast<uint8_t>(i * 2), 100, 200, 128});
        } else {
            layer.common.kind = doc::LayerKind::Vector;
            doc::VectorPath p;
            const double x = static_cast<double>((i * 4) % 400);
            const double y = static_cast<double>((i * 3) % 400);
            p.move_to(x, y);
            p.line_to(x + 40.0, y);
            p.line_to(x + 40.0, y + 30.0);
            p.close();
            p.fill = doc::FillStyle{{0.2f, 0.6f, 0.9f, 0.5f}, doc::FillRule::NonZero};
            layer.vector.paths.push_back(std::move(p));
        }
        doc.root_layer_ids.push_back(layer.common.id);
        doc.layers.emplace(layer.common.id, std::move(layer));
    }
    const double build_ms = ms_since(t_build);

    const auto t_snap = std::chrono::steady_clock::now();
    const doc::Document snap = doc.snapshot();
    const double snap_ms = ms_since(t_snap);
    OMEGA_CHECK(snap.layers.size() == 100);

    // 2. 100-layer mixed composite benchmark (512x512)
    render::RenderSurface surface(512, 512);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    const auto t_comp = std::chrono::steady_clock::now();
    OMEGA_CHECK(comp.render(doc, req, backend, surface, shaper).ok());
    const double comp_ms = ms_since(t_comp);

    // 3. VTracer 128x128 trace benchmark
    std::vector<uint8_t> img(128 * 128 * 4, 0);
    for (uint32_t y = 16; y < 112; ++y) {
        for (uint32_t x = 16; x < 112; ++x) {
            const std::size_t idx = (y * 128 + x) * 4;
            img[idx] = static_cast<uint8_t>((x / 32) * 80);
            img[idx + 1] = static_cast<uint8_t>((y / 32) * 70);
            img[idx + 2] = 180;
            img[idx + 3] = 255;
        }
    }
    const auto t_trace = std::chrono::steady_clock::now();
    auto tr = workers::VTracerAdapter::trace_rgba(img.data(), 128, 128);
    const double trace_ms = ms_since(t_trace);
    OMEGA_CHECK(tr.ok());

    // 4. .ogd save/load benchmark (100-layer mixed doc)
    const auto path = std::filesystem::temp_directory_path() / "omega_bench_100layer.ogd";
    std::filesystem::remove(path);
    const auto t_save = std::chrono::steady_clock::now();
    OMEGA_CHECK(formats::save_ogd(doc, path).ok());
    const double save_ms = ms_since(t_save);

    const auto t_load = std::chrono::steady_clock::now();
    auto loaded = formats::load_ogd(path);
    const double load_ms = ms_since(t_load);
    OMEGA_CHECK(loaded.ok() && loaded.value().layers.size() == 100);
    const auto ogd_bytes = std::filesystem::file_size(path);
    std::filesystem::remove(path);

    std::cout << "[BENCH] 100-layer build_ms=" << build_ms << " snap_ms=" << snap_ms
              << " composite_512_ms=" << comp_ms << " vtracer_128_ms=" << trace_ms
              << " ogd_save_ms=" << save_ms << " ogd_load_ms=" << load_ms
              << " ogd_bytes=" << ogd_bytes << " peak_rss_kb=" << read_peak_rss_kb() << "\n";

    return omega_test::finish("perf.benchmarks");
}
