// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/tile_buffer.hpp"
#include "omega/foundation/geometry.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace omega::compositor {

class DirtyRegionTracker {
public:
    void mark_dirty(const Rect2d& rect);
    [[nodiscard]] bool has_dirty() const noexcept { return has_dirty_; }
    [[nodiscard]] const Rect2d& dirty_bounds() const noexcept { return bounds_; }
    [[nodiscard]] std::vector<TileKey> dirty_tile_keys(
        int32_t tile_size = doc::TileData::kSize) const;
    void clear() noexcept;

private:
    bool has_dirty_ = false;
    Rect2d bounds_{};
};

struct MipTile {
    int32_t level = 0;
    TileKey key{};
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> premul_rgba8;
};

class MipmapPyramid {
public:
    static int32_t choose_mip_level(double zoom, int32_t max_level = 4) noexcept;
    static MipTile downsample_tile(const doc::TileData& src, TileKey key, int32_t level);

    MipTile get_or_build(const doc::SparseTileBuffer& buf, TileKey key, int32_t level);
    void invalidate(TileKey key);
    void clear();

private:
    struct MipKey {
        TileKey tile;
        int32_t level = 0;
        bool operator==(const MipKey& o) const noexcept {
            return tile == o.tile && level == o.level;
        }
    };
    struct MipKeyHash {
        std::size_t operator()(const MipKey& k) const noexcept {
            return TileKeyHash{}(k.tile) ^ (static_cast<std::size_t>(k.level) * 0x9e3779b9U);
        }
    };
    struct CachedMip {
        const doc::TileData* source_ptr = nullptr;
        MipTile mip;
    };
    std::unordered_map<MipKey, CachedMip, MipKeyHash> cache_;
};

} // namespace omega::compositor
