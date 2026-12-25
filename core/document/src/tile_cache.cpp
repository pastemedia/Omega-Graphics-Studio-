// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/document/tile_cache.hpp"

#include <zlib.h>

#include <fstream>
#include <vector>

namespace omega::doc {

TileSpillCache::TileSpillCache(std::filesystem::path spill_dir, std::size_t memory_budget_bytes)
    : spill_dir_(std::move(spill_dir)), memory_budget_bytes_(memory_budget_bytes) {
    std::error_code ec;
    std::filesystem::create_directories(spill_dir_, ec);
}

TileSpillCache::~TileSpillCache() {
    std::error_code ec;
    std::filesystem::remove_all(spill_dir_, ec);
}

std::filesystem::path TileSpillCache::spill_path_for(uint64_t id) const {
    return spill_dir_ / (std::to_string(id) + ".tile.z");
}

Result<void> TileSpillCache::write_compressed(uint64_t id, const TileData& tile) {
    const uLong src_len = static_cast<uLong>(tile.pixels.size());
    uLongf dst_len = compressBound(src_len);
    std::vector<uint8_t> compressed(static_cast<std::size_t>(dst_len));
    const int rc = compress2(compressed.data(), &dst_len, tile.pixels.data(), src_len,
                             Z_BEST_SPEED);
    if (rc != Z_OK) {
        return Error{ErrorCode::WorkerFailure, "zlib compress2 failed for spilled tile"};
    }
    compressed.resize(static_cast<std::size_t>(dst_len));

    std::error_code ec;
    std::filesystem::create_directories(spill_dir_, ec);
    std::ofstream out(spill_path_for(id), std::ios::binary | std::ios::trunc);
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to open tile spill file for writing"};
    }
    out.write(reinterpret_cast<const char*>(compressed.data()),
              static_cast<std::streamsize>(compressed.size()));
    out.flush();
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to flush tile spill file"};
    }
    spilled_ids_[id] = tile.pixels.size();
    return {};
}

Result<std::shared_ptr<const TileData>> TileSpillCache::read_compressed(uint64_t id) {
    auto sit = spilled_ids_.find(id);
    if (sit == spilled_ids_.end()) {
        return Error{ErrorCode::NotFound, "Tile ID not found in spill cache"};
    }
    const auto path = spill_path_for(id);
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open spilled tile file"};
    }
    const auto file_sz = in.tellg();
    if (file_sz <= 0) {
        return Error{ErrorCode::IntegrityError, "Spilled tile file is empty"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> compressed(static_cast<std::size_t>(file_sz));
    if (!in.read(reinterpret_cast<char*>(compressed.data()), file_sz)) {
        return Error{ErrorCode::IoError, "Failed to read spilled tile bytes"};
    }

    auto raw = std::vector<uint8_t>(sit->second, 0);
    uLongf dst_len = static_cast<uLongf>(raw.size());
    const int rc = uncompress(raw.data(), &dst_len, compressed.data(),
                              static_cast<uLong>(compressed.size()));
    if (rc != Z_OK || static_cast<std::size_t>(dst_len) != sit->second) {
        return Error{ErrorCode::IntegrityError, "Failed to decompress spilled tile"};
    }
    return std::shared_ptr<const TileData>(std::make_shared<TileData>(std::move(raw)));
}

void TileSpillCache::evict_until_within_budget() {
    while (resident_bytes_ > memory_budget_bytes_ && !lru_.empty()) {
        const LruEntry victim = lru_.back();
        lru_.pop_back();
        resident_map_.erase(victim.id);
        if (victim.tile) {
            const std::size_t sz = victim.tile->pixels.size();
            resident_bytes_ = (resident_bytes_ >= sz) ? (resident_bytes_ - sz) : 0;
            (void)write_compressed(victim.id, *victim.tile);
        }
        ++evicted_count_;
    }
}

uint64_t TileSpillCache::store(std::shared_ptr<const TileData> tile) {
    if (!tile) {
        return 0;
    }
    const uint64_t id = next_id_++;
    const std::size_t sz = tile->pixels.size();
    lru_.push_front(LruEntry{id, std::move(tile)});
    resident_map_[id] = lru_.begin();
    resident_bytes_ += sz;
    evict_until_within_budget();
    return id;
}

Result<std::shared_ptr<const TileData>> TileSpillCache::fetch(uint64_t id) {
    auto it = resident_map_.find(id);
    if (it != resident_map_.end()) {
        ++hit_count_;
        lru_.splice(lru_.begin(), lru_, it->second);
        return it->second->tile;
    }
    ++miss_count_;
    auto loaded = read_compressed(id);
    if (!loaded) {
        return loaded.error();
    }
    const std::size_t sz = loaded.value()->pixels.size();
    lru_.push_front(LruEntry{id, loaded.value()});
    resident_map_[id] = lru_.begin();
    resident_bytes_ += sz;
    std::error_code ec;
    std::filesystem::remove(spill_path_for(id), ec);
    spilled_ids_.erase(id);
    evict_until_within_budget();
    return loaded.value();
}

void TileSpillCache::remove(uint64_t id) {
    auto it = resident_map_.find(id);
    if (it != resident_map_.end()) {
        const std::size_t sz = it->second->tile ? it->second->tile->pixels.size() : 0;
        resident_bytes_ = (resident_bytes_ >= sz) ? (resident_bytes_ - sz) : 0;
        lru_.erase(it->second);
        resident_map_.erase(it);
    }
    if (spilled_ids_.erase(id) > 0) {
        std::error_code ec;
        std::filesystem::remove(spill_path_for(id), ec);
    }
}

} // namespace omega::doc
