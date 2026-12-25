// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/result.hpp"
#include "omega/workers/worker_protocol.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace omega::plugins {

enum class PluginCapability : uint8_t {
    ReadDocument,
    ProposeCommand,
    ReadFsScoped,
    ExportRender,
    RunWorker
};

struct PluginManifest {
    std::string id{};
    std::string name{};
    std::string version{};
    uint32_t api_version = 1;
    std::string entrypoint{};
    std::string license{};
    std::string expected_sha256{};
    std::vector<PluginCapability> capabilities{};
};

class PluginHost {
public:
    static Result<PluginManifest> parse_manifest(std::string_view json_text);

    // Validates manifest api_version==1, rejects path traversal in entrypoint, verifies SHA-256.
    Result<void> register_plugin(const std::filesystem::path& plugin_dir);

    [[nodiscard]] const PluginManifest* find_plugin(std::string_view plugin_id) const noexcept;
    [[nodiscard]] std::size_t plugin_count() const noexcept { return plugins_.size(); }

    [[nodiscard]] Result<void> check_capability(std::string_view plugin_id,
                                                PluginCapability cap) const;

    // Builds a base_revision-stamped sandboxed WorkerRequest (never silently executes).
    [[nodiscard]] Result<workers::WorkerRequest> prepare_sandboxed_job(
        std::string_view plugin_id, const doc::Document& doc, std::string operation,
        JsonValue params = JsonValue::make_object()) const;

private:
    std::map<std::string, PluginManifest> plugins_{};
};

} // namespace omega::plugins
