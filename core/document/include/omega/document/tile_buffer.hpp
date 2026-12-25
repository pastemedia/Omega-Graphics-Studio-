// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/geometry.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace omega::doc {

struct Rgba8 {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;

    bool operator==(const Rgba8& o) const noexcept {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
};

// Premultiplied RGBA8 sparse tile (default 256x256).
struct TileData {
    static constexpr int32_t kSize = 256;
    static constexpr std::size_t kByteSize =
        static_cast<std::size_t>(kSize) * static_cast<std::size_t>(kSize) * 4U;

    std::vector<uint8_t> pixels;

    TileData() : pixels(kByteSize, 0) {}
    explicit TileData(std::vector<uint8_t> raw) : pixels(std::move(raw)) {}
};

// Copy-on-Write sparse tile storage (ADR-002).
class SparseTileBuffer {
public:
    SparseTileBuffer() = default;

    // O(number of tiles) immutable snapshot sharing underlying TileData allocations.
    [[nodiscard]] SparseTileBuffer snapshot() const;

    [[nodiscard]] std::shared_ptr<const TileData> get_tile(TileKey key) const noexcept;
    void set_tile(TileKey key, std::shared_ptr<const TileData> tile);
    void erase_tile(TileKey key);

    [[nodiscard]] std::vector<TileKey> tile_keys() const;
    [[nodiscard]] std::size_t allocated_tile_count() const noexcept { return tiles_.size(); }
    [[nodiscard]] std::size_t memory_bytes() const noexcept {
        return tiles_.size() * TileData::kByteSize;
    }

    // Pixel access (premultiplied RGBA8).
    [[nodiscard]] Rgba8 get_pixel(int32_t x, int32_t y) const noexcept;
    void set_pixel(int32_t x, int32_t y, Rgba8 premul_color);
    void fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, Rgba8 premul_color);

    // Returns writable TileData for key, cloning only when shared (CoW).
    TileData& mutate_tile(TileKey key);

    [[nodiscard]] Rect2d compute_bounds() const noexcept;

private:
    static int32_t floor_div(int32_t a, int32_t b) noexcept;
    std::unordered_map<TileKey, std::shared_ptr<const TileData>, TileKeyHash> tiles_;
};

} // namespace omega::doc
