// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/plugins/plugin_host.hpp"

#include "omega/foundation/hash.hpp"
#include "omega/foundation/uuid.hpp"

#include <algorithm>
#include <fstream>

namespace omega::plugins {

namespace {

std::optional<PluginCapability> parse_cap(std::string_view s) noexcept {
    if (s == "read_document") return PluginCapability::ReadDocument;
    if (s == "propose_command") return PluginCapability::ProposeCommand;
    if (s == "read_fs_scoped") return PluginCapability::ReadFsScoped;
    if (s == "export_render") return PluginCapability::ExportRender;
    if (s == "run_worker") return PluginCapability::RunWorker;
    return std::nullopt;
}

bool is_safe_entrypoint(std::string_view ep) noexcept {
    if (ep.empty() || ep[0] == '/' || ep[0] == '\\') return false;
    if (ep.find("..") != std::string_view::npos) return false;
    if (ep.find(':') != std::string_view::npos) return false;
    return true;
}

} // namespace

Result<PluginManifest> PluginHost::parse_manifest(std::string_view json_text) {
    auto parsed = JsonValue::parse(json_text);
    if (!parsed || !parsed.value().is_object()) {
        return Error{ErrorCode::ParseError, "Plugin manifest must be a valid JSON object"};
    }
    const auto& obj = parsed.value();
    auto get_str = [&](std::string_view k) -> std::string {
        if (const auto* v = obj.find(k); v && v->is_string()) return v->as_string();
        return {};
    };

    PluginManifest m;
    m.id = get_str("id");
    m.name = get_str("name");
    m.version = get_str("version");
    m.entrypoint = get_str("entrypoint");
    m.license = get_str("license");
    m.expected_sha256 = get_str("sha256");
    if (const auto* av = obj.find("api_version")) {
        m.api_version = static_cast<uint32_t>(av->as_uint64(0));
    }

    if (m.id.empty() || m.entrypoint.empty()) {
        return Error{ErrorCode::InvalidArgument, "Plugin manifest requires id and entrypoint"};
    }
    if (m.api_version != 1) {
        return Error{ErrorCode::Unsupported, "Unsupported plugin api_version (expected 1)"};
    }
    if (!is_safe_entrypoint(m.entrypoint)) {
        return Error{ErrorCode::SecurityViolation,
                     "Plugin entrypoint rejected (path traversal or absolute path)"};
    }

    if (const auto* caps = obj.find("capabilities"); caps && caps->is_array()) {
        for (const auto& c : caps->as_array()) {
            if (!c.is_string()) continue;
            auto parsed_cap = parse_cap(c.as_string());
            if (!parsed_cap) {
                return Error{ErrorCode::SecurityViolation,
                             "Unknown plugin capability requested: " + c.as_string()};
            }
            m.capabilities.push_back(*parsed_cap);
        }
    }
    return m;
}

Result<void> PluginHost::register_plugin(const std::filesystem::path& plugin_dir) {
    const auto manifest_path = plugin_dir / "plugin.json";
    std::ifstream min(manifest_path, std::ios::binary | std::ios::ate);
    if (!min) {
        return Error{ErrorCode::NotFound, "plugin.json not found in " + plugin_dir.string()};
    }
    const auto msz = min.tellg();
    if (msz <= 0 || msz > 1024 * 1024) {
        return Error{ErrorCode::ParseError, "plugin.json size out of bounds"};
    }
    min.seekg(0, std::ios::beg);
    std::string mtext(static_cast<std::size_t>(msz), '\0');
    min.read(mtext.data(), msz);

    auto mres = parse_manifest(mtext);
    if (!mres) return mres.error();
    PluginManifest m = std::move(mres.value());

    const auto ep_path = plugin_dir / m.entrypoint;
    std::ifstream ein(ep_path, std::ios::binary | std::ios::ate);
    if (!ein) {
        return Error{ErrorCode::NotFound, "Plugin entrypoint missing: " + ep_path.string()};
    }
    const auto esz = ein.tellg();
    ein.seekg(0, std::ios::beg);
    std::vector<uint8_t> ebytes(static_cast<std::size_t>(std::max<std::streamoff>(0, esz)));
    if (!ebytes.empty()) {
        ein.read(reinterpret_cast<char*>(ebytes.data()), esz);
    }
    const std::string actual_sha = sha256_hex(ebytes);
    if (!m.expected_sha256.empty() && actual_sha != m.expected_sha256) {
        return Error{ErrorCode::IntegrityError,
                     "Plugin entrypoint SHA-256 mismatch for " + m.id};
    }

    plugins_[m.id] = std::move(m);
    return {};
}

const PluginManifest* PluginHost::find_plugin(std::string_view plugin_id) const noexcept {
    auto it = plugins_.find(std::string(plugin_id));
    return (it != plugins_.end()) ? &it->second : nullptr;
}

Result<void> PluginHost::check_capability(std::string_view plugin_id, PluginCapability cap) const {
    const auto* p = find_plugin(plugin_id);
    if (!p) {
        return Error{ErrorCode::NotFound, "Plugin not registered: " + std::string(plugin_id)};
    }
    if (std::find(p->capabilities.begin(), p->capabilities.end(), cap) == p->capabilities.end()) {
        return Error{ErrorCode::SecurityViolation,
                     "Plugin '" + p->id + "' lacks required capability"};
    }
    return {};
}

Result<workers::WorkerRequest> PluginHost::prepare_sandboxed_job(std::string_view plugin_id,
                                                                 const doc::Document& doc,
                                                                 std::string operation,
                                                                 JsonValue params) const {
    if (auto r = check_capability(plugin_id, PluginCapability::RunWorker); !r) {
        return r.error();
    }
    const auto* p = find_plugin(plugin_id);
    workers::WorkerRequest req;
    req.protocol = 1;
    req.job_id = "plugin-" + uuid_to_string(generate_uuid_v4());
    req.document_id = doc.id;
    req.base_revision = doc.revision;
    req.engine = "plugin:" + p->id;
    req.operation = std::move(operation);
    req.input_sha256 = p->expected_sha256;
    req.parameters = std::move(params);
    req.preserve_source = true;
    return req;
}

} // namespace omega::plugins
