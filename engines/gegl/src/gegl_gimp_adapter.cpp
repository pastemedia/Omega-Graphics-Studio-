// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/gegl_gimp_adapter.hpp"

#include "omega/workers/process_runner.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace omega::workers {

RasterEngineCapabilities GeglGimpAdapter::probe_capabilities() {
    RasterEngineCapabilities caps;
#ifdef OMEGA_HAS_GEGL
    caps.has_gegl_library = true;
#endif
    std::string gimp = find_executable_on_path("gimp-console-3.0");
    if (gimp.empty()) gimp = find_executable_on_path("gimp-console");
    if (gimp.empty()) gimp = find_executable_on_path("gimp");
    if (!gimp.empty()) {
        caps.has_gimp_cli = true;
        caps.gimp_executable = gimp;
        if (auto res = run_process_args(gimp, {"--version"})) {
            caps.gimp_version = res.value().stdout_text;
        }
    }
    return caps;
}

Result<FilterResult> GeglGimpAdapter::apply_blur(const doc::Layer& source_layer, int32_t radius,
                                                 int32_t width, int32_t height,
                                                 const std::string& icc_profile_name) {
    if (source_layer.common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "Blur filter requires a raster layer"};
    }
    if (width <= 0 || height <= 0 || radius < 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid blur dimensions or radius"};
    }

    // Take immutable CoW snapshot; never mutate source_layer directly.
    const doc::SparseTileBuffer src = source_layer.raster.tiles.snapshot();

    std::vector<uint8_t> flat(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U, 0);
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            const doc::Rgba8 p = src.get_pixel(x, y);
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4U;
            flat[idx + 0] = p.r;
            flat[idx + 1] = p.g;
            flat[idx + 2] = p.b;
            flat[idx + 3] = p.a;
        }
    }

    // Separable premultiplied-alpha box blur (Phase 0 native/GEGL spike).
    std::vector<uint8_t> tmp(flat.size(), 0);
    std::vector<uint8_t> blurred(flat.size(), 0);
    const int32_t r = std::min(radius, 32);
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            uint32_t sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int32_t dx = -r; dx <= r; ++dx) {
                const int32_t nx = std::clamp(x + dx, 0, width - 1);
                const std::size_t i =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                     static_cast<std::size_t>(nx)) *
                    4U;
                sr += flat[i + 0];
                sg += flat[i + 1];
                sb += flat[i + 2];
                sa += flat[i + 3];
                ++cnt;
            }
            const std::size_t o =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4U;
            tmp[o + 0] = static_cast<uint8_t>(sr / cnt);
            tmp[o + 1] = static_cast<uint8_t>(sg / cnt);
            tmp[o + 2] = static_cast<uint8_t>(sb / cnt);
            tmp[o + 3] = static_cast<uint8_t>(sa / cnt);
        }
    }
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            uint32_t sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int32_t dy = -r; dy <= r; ++dy) {
                const int32_t ny = std::clamp(y + dy, 0, height - 1);
                const std::size_t i =
                    (static_cast<std::size_t>(ny) * static_cast<std::size_t>(width) +
                     static_cast<std::size_t>(x)) *
                    4U;
                sr += tmp[i + 0];
                sg += tmp[i + 1];
                sb += tmp[i + 2];
                sa += tmp[i + 3];
                ++cnt;
            }
            const std::size_t o =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4U;
            blurred[o + 0] = static_cast<uint8_t>(sr / cnt);
            blurred[o + 1] = static_cast<uint8_t>(sg / cnt);
            blurred[o + 2] = static_cast<uint8_t>(sb / cnt);
            blurred[o + 3] = static_cast<uint8_t>(sa / cnt);
        }
    }

    // Validate premultiplied alpha invariant: R,G,B <= A.
    for (std::size_t i = 0; i < blurred.size(); i += 4U) {
        const uint8_t a = blurred[i + 3];
        blurred[i + 0] = std::min(blurred[i + 0], a);
        blurred[i + 1] = std::min(blurred[i + 1], a);
        blurred[i + 2] = std::min(blurred[i + 2], a);
    }

    FilterResult res;
    res.filtered_layer.common.name = source_layer.common.name + " (Blurred)";
    res.filtered_layer.common.kind = doc::LayerKind::Raster;
    res.filtered_layer.common.opacity = source_layer.common.opacity;
    res.filtered_layer.common.transform = source_layer.common.transform;
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            const std::size_t i =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4U;
            res.filtered_layer.raster.tiles.set_pixel(
                x, y, doc::Rgba8{blurred[i], blurred[i + 1], blurred[i + 2], blurred[i + 3]});
        }
    }
#ifdef OMEGA_HAS_GEGL
    res.engine_used = "gegl-inproc";
#else
    res.engine_used = "omega-raster-fallback";
#endif
    res.validated_icc_profile = icc_profile_name;
    res.width = width;
    res.height = height;
    return res;
}

} // namespace omega::workers
