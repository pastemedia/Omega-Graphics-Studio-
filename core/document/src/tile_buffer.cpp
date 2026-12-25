// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/document/tile_buffer.hpp"

#include <algorithm>
#include <limits>

namespace omega::doc {

int32_t SparseTileBuffer::floor_div(int32_t a, int32_t b) noexcept {
    int32_t q = a / b;
    const int32_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        --q;
    }
    return q;
}

SparseTileBuffer SparseTileBuffer::snapshot() const {
    SparseTileBuffer copy;
    copy.tiles_ = tiles_; // copies shared_ptr<const TileData> handles only
    return copy;
}

std::shared_ptr<const TileData> SparseTileBuffer::get_tile(TileKey key) const noexcept {
    auto it = tiles_.find(key);
    return (it == tiles_.end()) ? nullptr : it->second;
}

void SparseTileBuffer::set_tile(TileKey key, std::shared_ptr<const TileData> tile) {
    if (!tile) {
        tiles_.erase(key);
        return;
    }
    tiles_[key] = std::move(tile);
}

void SparseTileBuffer::erase_tile(TileKey key) {
    tiles_.erase(key);
}

std::vector<TileKey> SparseTileBuffer::tile_keys() const {
    std::vector<TileKey> keys;
    keys.reserve(tiles_.size());
    for (const auto& [k, _] : tiles_) {
        keys.push_back(k);
    }
    std::sort(keys.begin(), keys.end(), [](const TileKey& a, const TileKey& b) {
        return (a.ty != b.ty) ? (a.ty < b.ty) : (a.tx < b.tx);
    });
    return keys;
}

TileData& SparseTileBuffer::mutate_tile(TileKey key) {
    auto it = tiles_.find(key);
    if (it == tiles_.end()) {
        auto fresh = std::make_shared<TileData>();
        tiles_[key] = fresh;
        return *fresh;
    }
    if (it->second.use_count() == 1) {
        return const_cast<TileData&>(*it->second);
    }
    auto cloned = std::make_shared<TileData>(it->second->pixels);
    it->second = cloned;
    return *cloned;
}

Rgba8 SparseTileBuffer::get_pixel(int32_t x, int32_t y) const noexcept {
    const TileKey key{floor_div(x, TileData::kSize), floor_div(y, TileData::kSize)};
    auto tile = get_tile(key);
    if (!tile) {
        return Rgba8{};
    }
    const int32_t lx = x - key.tx * TileData::kSize;
    const int32_t ly = y - key.ty * TileData::kSize;
    const std::size_t idx =
        (static_cast<std::size_t>(ly) * TileData::kSize + static_cast<std::size_t>(lx)) * 4U;
    return Rgba8{tile->pixels[idx], tile->pixels[idx + 1], tile->pixels[idx + 2],
                 tile->pixels[idx + 3]};
}

void SparseTileBuffer::set_pixel(int32_t x, int32_t y, Rgba8 premul_color) {
    const TileKey key{floor_div(x, TileData::kSize), floor_div(y, TileData::kSize)};
    TileData& tile = mutate_tile(key);
    const int32_t lx = x - key.tx * TileData::kSize;
    const int32_t ly = y - key.ty * TileData::kSize;
    const std::size_t idx =
        (static_cast<std::size_t>(ly) * TileData::kSize + static_cast<std::size_t>(lx)) * 4U;
    tile.pixels[idx + 0] = premul_color.r;
    tile.pixels[idx + 1] = premul_color.g;
    tile.pixels[idx + 2] = premul_color.b;
    tile.pixels[idx + 3] = premul_color.a;
}

void SparseTileBuffer::fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, Rgba8 premul_color) {
    if (w <= 0 || h <= 0) {
        return;
    }
    const int32_t x1 = x + w;
    const int32_t y1 = y + h;
    const int32_t tx0 = floor_div(x, TileData::kSize);
    const int32_t ty0 = floor_div(y, TileData::kSize);
    const int32_t tx1 = floor_div(x1 - 1, TileData::kSize);
    const int32_t ty1 = floor_div(y1 - 1, TileData::kSize);

    for (int32_t ty = ty0; ty <= ty1; ++ty) {
        for (int32_t tx = tx0; tx <= tx1; ++tx) {
            TileData& tile = mutate_tile(TileKey{tx, ty});
            const int32_t tile_x = tx * TileData::kSize;
            const int32_t tile_y = ty * TileData::kSize;
            const int32_t sx = std::max(x, tile_x) - tile_x;
            const int32_t sy = std::max(y, tile_y) - tile_y;
            const int32_t ex = std::min(x1, tile_x + TileData::kSize) - tile_x;
            const int32_t ey = std::min(y1, tile_y + TileData::kSize) - tile_y;
            for (int32_t ly = sy; ly < ey; ++ly) {
                std::size_t row = static_cast<std::size_t>(ly) * TileData::kSize * 4U;
                for (int32_t lx = sx; lx < ex; ++lx) {
                    const std::size_t idx = row + static_cast<std::size_t>(lx) * 4U;
                    tile.pixels[idx + 0] = premul_color.r;
                    tile.pixels[idx + 1] = premul_color.g;
                    tile.pixels[idx + 2] = premul_color.b;
                    tile.pixels[idx + 3] = premul_color.a;
                }
            }
        }
    }
}

Rect2d SparseTileBuffer::compute_bounds() const noexcept {
    if (tiles_.empty()) {
        return Rect2d{};
    }
    int32_t min_tx = std::numeric_limits<int32_t>::max();
    int32_t min_ty = std::numeric_limits<int32_t>::max();
    int32_t max_tx = std::numeric_limits<int32_t>::min();
    int32_t max_ty = std::numeric_limits<int32_t>::min();
    for (const auto& [k, _] : tiles_) {
        min_tx = std::min(min_tx, k.tx);
        min_ty = std::min(min_ty, k.ty);
        max_tx = std::max(max_tx, k.tx);
        max_ty = std::max(max_ty, k.ty);
    }
    return Rect2d{static_cast<double>(min_tx) * TileData::kSize,
                  static_cast<double>(min_ty) * TileData::kSize,
                  static_cast<double>(max_tx - min_tx + 1) * TileData::kSize,
                  static_cast<double>(max_ty - min_ty + 1) * TileData::kSize};
}

} // namespace omega::doc
