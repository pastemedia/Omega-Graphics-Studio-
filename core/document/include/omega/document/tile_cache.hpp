// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/tile_buffer.hpp"
#include "omega/foundation/result.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <unordered_map>

namespace omega::doc {

// Bounded-RAM LRU tile cache with zlib-compressed scratch-disk spill (ADR-002).
class TileSpillCache {
public:
    TileSpillCache(std::filesystem::path spill_dir, std::size_t memory_budget_bytes);
    ~TileSpillCache();

    TileSpillCache(const TileSpillCache&) = delete;
    TileSpillCache& operator=(const TileSpillCache&) = delete;

    uint64_t store(std::shared_ptr<const TileData> tile);
    Result<std::shared_ptr<const TileData>> fetch(uint64_t id);
    void remove(uint64_t id);

    [[nodiscard]] std::size_t resident_bytes() const noexcept { return resident_bytes_; }
    [[nodiscard]] std::size_t resident_count() const noexcept { return lru_.size(); }
    [[nodiscard]] std::size_t evicted_count() const noexcept { return evicted_count_; }
    [[nodiscard]] std::size_t spilled_on_disk_count() const noexcept { return spilled_ids_.size(); }
    [[nodiscard]] uint64_t hit_count() const noexcept { return hit_count_; }
    [[nodiscard]] uint64_t miss_count() const noexcept { return miss_count_; }

private:
    struct LruEntry {
        uint64_t id = 0;
        std::shared_ptr<const TileData> tile;
    };

    void evict_until_within_budget();
    std::filesystem::path spill_path_for(uint64_t id) const;
    Result<void> write_compressed(uint64_t id, const TileData& tile);
    Result<std::shared_ptr<const TileData>> read_compressed(uint64_t id);

    std::filesystem::path spill_dir_;
    std::size_t memory_budget_bytes_ = 0;
    std::size_t resident_bytes_ = 0;
    std::size_t evicted_count_ = 0;
    uint64_t hit_count_ = 0;
    uint64_t miss_count_ = 0;
    uint64_t next_id_ = 1;

    std::list<LruEntry> lru_;
    std::unordered_map<uint64_t, std::list<LruEntry>::iterator> resident_map_;
    std::unordered_map<uint64_t, std::size_t> spilled_ids_; // id -> uncompressed byte size
};

} // namespace omega::doc
