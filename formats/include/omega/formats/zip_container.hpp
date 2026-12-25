// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace omega::formats {

struct ZipSecurityLimits {
    std::size_t max_entries = 100000;
    uint64_t max_entry_uncompressed_bytes = 256ULL * 1024ULL * 1024ULL;
    uint64_t max_total_uncompressed_bytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
};

[[nodiscard]] bool is_safe_archive_path(std::string_view entry_name) noexcept;

Result<std::vector<uint8_t>> build_zip_bytes(
    const std::map<std::string, std::vector<uint8_t>>& entries);

Result<std::map<std::string, std::vector<uint8_t>>> extract_zip_bytes(
    std::span<const uint8_t> archive_bytes, const ZipSecurityLimits& limits = {});

Result<void> atomic_write_file(const std::filesystem::path& target,
                               std::span<const uint8_t> bytes);

} // namespace omega::formats
