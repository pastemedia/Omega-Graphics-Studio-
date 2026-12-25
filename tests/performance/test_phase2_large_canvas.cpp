// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>

namespace {
double ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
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

    // 24 MP sparse canvas (6000 x 4000) — never allocates a full 96 MB canvas buffer for display!
    doc::Document doc;
    doc.title = "24MP Sparse Photo";
    doc.pixel_dimensions = {6000, 4000};

    doc::Layer raster;
    raster.common.name = "PhotoTiles";
    raster.common.kind = doc::LayerKind::Raster;
    // Populate 16 distributed 256x256 tiles across the 24 MP canvas (~4 MB resident)
    for (int ty = 0; ty < 4; ++ty) {
        for (int tx = 0; tx < 4; ++tx) {
            raster.raster.tiles.fill_rect(tx * 1500, ty * 1000, 200, 200,
                                          doc::Rgba8{static_cast<uint8_t>(tx * 60),
                                                     static_cast<uint8_t>(ty * 60), 180, 255});
        }
    }
    const std::size_t allocated_bytes = raster.raster.tiles.memory_bytes();
    OMEGA_CHECK(allocated_bytes < 6000ULL * 4000ULL * 4ULL / 4ULL); // far less than full 24 MP
    doc.root_layer_ids.push_back(raster.common.id);
    doc.layers.emplace(raster.common.id, std::move(raster));

    render::RenderSurface viewport(1280, 720);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;

    // Zoomed-out overview (zoom = 0.2 -> mip level 2)
    render::ViewportRenderRequest req_out;
    req_out.zoom_factor = 0.2;
    req_out.doc_to_device = Transform2d::scale(0.2, 0.2);
    req_out.visible_doc_rect = Rect2d{0, 0, 6000, 4000};
    const auto t_out = std::chrono::steady_clock::now();
    OMEGA_CHECK(comp.render(doc, req_out, backend, viewport, shaper).ok());
    const double ms_out = ms_since(t_out);

    // Zoomed-in culled pan (zoom = 1.0 -> mip level 0, only visible tile rendered)
    render::ViewportRenderRequest req_in;
    req_in.zoom_factor = 1.0;
    req_in.doc_to_device = Transform2d::identity();
    req_in.visible_doc_rect = Rect2d{0, 0, 1280, 720};
    const auto t_in = std::chrono::steady_clock::now();
    OMEGA_CHECK(comp.render(doc, req_in, backend, viewport, shaper).ok());
    const double ms_in = ms_since(t_in);

    std::cout << "[BENCH-P2] 24MP_sparse_bytes=" << allocated_bytes
              << " mip_overview_1280x720_ms=" << ms_out
              << " culled_1x_1280x720_ms=" << ms_in
              << " peak_rss_kb=" << read_peak_rss_kb() << "\n";

    return omega_test::finish("perf.phase2_large_canvas");
}
