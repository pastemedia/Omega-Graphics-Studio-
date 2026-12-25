// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/tile_pyramid.hpp"

#include <algorithm>
#include <cmath>

namespace omega::compositor {

namespace {
int32_t floor_div_i32(int32_t a, int32_t b) {
    int32_t q = a / b;
    const int32_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        --q;
    }
    return q;
}
} // namespace

void DirtyRegionTracker::mark_dirty(const Rect2d& rect) {
    if (rect.empty()) {
        return;
    }
    if (!has_dirty_) {
        bounds_ = rect;
        has_dirty_ = true;
    } else {
        bounds_ = bounds_.united(rect);
    }
}

std::vector<TileKey> DirtyRegionTracker::dirty_tile_keys(int32_t tile_size) const {
    std::vector<TileKey> keys;
    if (!has_dirty_ || tile_size <= 0) {
        return keys;
    }
    const int32_t x0 = static_cast<int32_t>(std::floor(bounds_.x));
    const int32_t y0 = static_cast<int32_t>(std::floor(bounds_.y));
    const int32_t x1 = static_cast<int32_t>(std::ceil(bounds_.right())) - 1;
    const int32_t y1 = static_cast<int32_t>(std::ceil(bounds_.bottom())) - 1;
    if (x1 < x0 || y1 < y0) {
        return keys;
    }
    const int32_t tx0 = floor_div_i32(x0, tile_size);
    const int32_t ty0 = floor_div_i32(y0, tile_size);
    const int32_t tx1 = floor_div_i32(x1, tile_size);
    const int32_t ty1 = floor_div_i32(y1, tile_size);
    for (int32_t ty = ty0; ty <= ty1; ++ty) {
        for (int32_t tx = tx0; tx <= tx1; ++tx) {
            keys.push_back(TileKey{tx, ty});
        }
    }
    return keys;
}

void DirtyRegionTracker::clear() noexcept {
    has_dirty_ = false;
    bounds_ = Rect2d{};
}

int32_t MipmapPyramid::choose_mip_level(double zoom, int32_t max_level) noexcept {
    if (zoom >= 0.75) {
        return 0;
    }
    int32_t level = 0;
    double threshold = 0.75;
    while (zoom < threshold && level < max_level) {
        ++level;
        threshold *= 0.5;
    }
    return level;
}

MipTile MipmapPyramid::downsample_tile(const doc::TileData& src, TileKey key, int32_t level) {
    const int32_t clamped = std::clamp(level, 0, 4);
    MipTile out;
    out.level = clamped;
    out.key = key;
    out.width = doc::TileData::kSize;
    out.height = doc::TileData::kSize;
    out.premul_rgba8 = src.pixels;

    for (int32_t l = 0; l < clamped; ++l) {
        const int32_t nw = std::max(1, out.width / 2);
        const int32_t nh = std::max(1, out.height / 2);
        std::vector<uint8_t> next(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4U, 0);
        for (int32_t y = 0; y < nh; ++y) {
            for (int32_t x = 0; x < nw; ++x) {
                uint32_t r = 0, g = 0, b = 0, a = 0;
                for (int32_t dy = 0; dy < 2; ++dy) {
                    for (int32_t dx = 0; dx < 2; ++dx) {
                        const int32_t sx = std::min(out.width - 1, x * 2 + dx);
                        const int32_t sy = std::min(out.height - 1, y * 2 + dy);
                        const std::size_t si =
                            (static_cast<std::size_t>(sy) * static_cast<std::size_t>(out.width) +
                             static_cast<std::size_t>(sx)) *
                            4U;
                        r += out.premul_rgba8[si + 0];
                        g += out.premul_rgba8[si + 1];
                        b += out.premul_rgba8[si + 2];
                        a += out.premul_rgba8[si + 3];
                    }
                }
                const std::size_t di =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) +
                     static_cast<std::size_t>(x)) *
                    4U;
                next[di + 0] = static_cast<uint8_t>((r + 2U) / 4U);
                next[di + 1] = static_cast<uint8_t>((g + 2U) / 4U);
                next[di + 2] = static_cast<uint8_t>((b + 2U) / 4U);
                next[di + 3] = static_cast<uint8_t>((a + 2U) / 4U);
            }
        }
        out.width = nw;
        out.height = nh;
        out.premul_rgba8 = std::move(next);
    }
    return out;
}

MipTile MipmapPyramid::get_or_build(const doc::SparseTileBuffer& buf, TileKey key, int32_t level) {
    auto src = buf.get_tile(key);
    if (!src) {
        return MipTile{};
    }
    const MipKey mk{key, std::clamp(level, 0, 4)};
    auto it = cache_.find(mk);
    if (it != cache_.end() && it->second.source_ptr == src.get()) {
        return it->second.mip;
    }
    MipTile built = downsample_tile(*src, key, mk.level);
    cache_[mk] = CachedMip{src.get(), built};
    return built;
}

void MipmapPyramid::invalidate(TileKey key) {
    for (auto it = cache_.begin(); it != cache_.end();) {
        if (it->first.tile == key) {
            it = cache_.erase(it);
        } else {
            ++it;
        }
    }
}

void MipmapPyramid::clear() {
    cache_.clear();
}

} // namespace omega::compositor
