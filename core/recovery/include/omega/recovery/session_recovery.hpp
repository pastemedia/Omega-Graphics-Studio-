// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"
#include "omega/history/recovery_journal.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace omega::recovery {

struct RecoveredSessionInfo {
    Uuid document_id{};
    std::string title;
    std::filesystem::path session_dir;
    std::filesystem::path checkpoint_path;
    std::filesystem::path wal_path;
    std::filesystem::path original_ogd_path;
    doc::Revision checkpoint_revision = 0;
    std::filesystem::path previous_path;
};

// Coordinates checkpoint .ogd snapshots and WAL command replay without touching saved originals.
class SessionRecoveryManager {
public:
    explicit SessionRecoveryManager(std::filesystem::path recovery_root_dir);

    Result<std::filesystem::path> begin_session(const doc::Document& doc,
                                                const std::filesystem::path& original_ogd_path = {});
    [[nodiscard]] history::RecoveryJournal journal_for(const Uuid& doc_id) const;
    Result<void> checkpoint(const doc::Document& doc);
    Result<void> end_session_clean(const Uuid& doc_id);

    [[nodiscard]] std::vector<RecoveredSessionInfo> scan_incomplete_sessions() const;
    Result<doc::Document> recover_session(const RecoveredSessionInfo& info, bool* used_previous = nullptr) const;

    [[nodiscard]] const std::filesystem::path& root_dir() const noexcept { return root_dir_; }

private:
    std::filesystem::path session_dir_for(const Uuid& doc_id) const;
    std::filesystem::path root_dir_;
};

} // namespace omega::recovery
