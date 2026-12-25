// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/render/render_backend.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace omega_test {

struct GoldenDiff {
    std::size_t total_pixels = 0;
    std::size_t mismatched_pixels = 0;
    uint8_t max_channel_diff = 0;

    [[nodiscard]] double mismatch_ratio() const noexcept {
        return total_pixels == 0 ? 0.0
                                 : static_cast<double>(mismatched_pixels) /
                                       static_cast<double>(total_pixels);
    }
};

inline GoldenDiff compare_surfaces(const omega::render::RenderSurface& a,
                                   const omega::render::RenderSurface& b,
                                   uint8_t channel_tolerance = 2) {
    GoldenDiff diff;
    if (a.width != b.width || a.height != b.height || a.rgba8.size() != b.rgba8.size()) {
        diff.total_pixels = std::max(a.rgba8.size(), b.rgba8.size()) / 4U;
        diff.mismatched_pixels = diff.total_pixels;
        diff.max_channel_diff = 255;
        return diff;
    }
    diff.total_pixels = static_cast<std::size_t>(a.width) * static_cast<std::size_t>(a.height);
    for (std::size_t i = 0; i < diff.total_pixels; ++i) {
        const std::size_t idx = i * 4U;
        uint8_t pixel_max = 0;
        for (std::size_t c = 0; c < 4U; ++c) {
            const int d = std::abs(static_cast<int>(a.rgba8[idx + c]) -
                                   static_cast<int>(b.rgba8[idx + c]));
            pixel_max = std::max(pixel_max, static_cast<uint8_t>(d));
        }
        diff.max_channel_diff = std::max(diff.max_channel_diff, pixel_max);
        if (pixel_max > channel_tolerance) {
            ++diff.mismatched_pixels;
        }
    }
    return diff;
}

} // namespace omega_test
