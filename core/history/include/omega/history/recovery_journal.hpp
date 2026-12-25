// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omega::history {

struct WalRecord {
    uint64_t revision = 0;
    std::string command_name;
    std::string payload_json;
};

// Length-prefixed CRC32-checksummed Write-Ahead Log for crash recovery (ADR-006).
class RecoveryJournal {
public:
    explicit RecoveryJournal(std::filesystem::path wal_path);

    Result<void> append(const WalRecord& record);
    Result<std::vector<WalRecord>> read_valid_records() const;
    Result<void> checkpoint_and_truncate();

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace omega::history
