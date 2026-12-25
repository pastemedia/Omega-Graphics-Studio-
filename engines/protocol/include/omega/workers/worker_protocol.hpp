// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/result.hpp"
#include "omega/history/undo_stack.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace omega::workers {

enum class WorkerStatus : uint8_t { Accepted, Progress, Completed, Failed, Cancelled };

struct CancellationToken {
    std::atomic<bool> cancelled{false};
    void cancel() noexcept { cancelled.store(true, std::memory_order_release); }
    [[nodiscard]] bool is_cancelled() const noexcept {
        return cancelled.load(std::memory_order_acquire);
    }
};

struct WorkerRequest {
    uint32_t protocol = 1;
    std::string job_id;
    Uuid document_id{};
    doc::Revision base_revision = 0;
    std::string engine;
    std::string operation;
    std::string input_asset_ref;
    std::string input_sha256;
    JsonValue parameters = JsonValue::make_object();
    bool preserve_source = true;

    [[nodiscard]] JsonValue to_json() const;
    static Result<WorkerRequest> from_json(const JsonValue& obj);
};

struct WorkerResponse {
    uint32_t protocol = 1;
    std::string job_id;
    doc::Revision base_revision = 0;
    WorkerStatus status = WorkerStatus::Accepted;
    int32_t progress_percent = 0;
    std::string output_sha256;
    std::string message;
    JsonValue metadata = JsonValue::make_object();
};

class ScopedJobDir {
public:
    explicit ScopedJobDir(const std::string& job_id);
    ~ScopedJobDir();
    ScopedJobDir(const ScopedJobDir&) = delete;
    ScopedJobDir& operator=(const ScopedJobDir&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return dir_; }

private:
    std::filesystem::path dir_;
};

// Commits a validated worker result through CommandDispatcher while guarding base_revision.
class WorkerCommitter {
public:
    static Result<void> commit_if_fresh(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                        doc::Revision base_revision,
                                        std::unique_ptr<cmd::ICommand> command,
                                        const CancellationToken* cancel = nullptr);
};

} // namespace omega::workers
