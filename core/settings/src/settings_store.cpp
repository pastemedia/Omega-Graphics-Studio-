// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/settings/settings_store.hpp"

#include <sqlite3.h>

#include <chrono>

namespace omega::settings {

namespace {
int64_t unix_now_sec() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}
} // namespace

SettingsStore::~SettingsStore() {
    close();
}

void SettingsStore::close() noexcept {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

Result<void> SettingsStore::open(const std::filesystem::path& db_path) {
    close();
    if (db_path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(db_path.parent_path(), ec);
    }
    const auto utf8 = db_path.u8string();
    const int rc = sqlite3_open(reinterpret_cast<const char*>(utf8.c_str()), &db_);
    if (rc != SQLITE_OK) {
        const std::string msg = db_ ? sqlite3_errmsg(db_) : "sqlite3_open failed";
        close();
        return Error{ErrorCode::IoError, msg};
    }
    return exec_schema();
}

Result<void> SettingsStore::exec_schema() {
    static constexpr const char* kSchemaSql =
        "PRAGMA journal_mode=WAL;"
        "CREATE TABLE IF NOT EXISTS preferences ("
        "  key TEXT PRIMARY KEY,"
        "  value TEXT NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS shortcuts ("
        "  action_id TEXT PRIMARY KEY,"
        "  key_sequence TEXT NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS workspace_presets ("
        "  name TEXT PRIMARY KEY,"
        "  layout_json TEXT NOT NULL,"
        "  updated_at INTEGER NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS text_styles ("
        "  name TEXT PRIMARY KEY,"
        "  style_json TEXT NOT NULL,"
        "  updated_at INTEGER NOT NULL"
        ");";
    char* err = nullptr;
    const int rc = sqlite3_exec(db_, kSchemaSql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        const std::string msg = err ? err : "Schema creation failed";
        sqlite3_free(err);
        return Error{ErrorCode::WorkerFailure, msg};
    }
    return {};
}

Result<void> SettingsStore::set_preference(const std::string& key, const std::string& value) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql =
        "INSERT INTO preferences (key, value) VALUES (?1, ?2) "
        "ON CONFLICT(key) DO UPDATE SET value = excluded.value;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

std::string SettingsStore::get_preference(const std::string& key,
                                          const std::string& default_value) const {
    if (!db_) {
        return default_value;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT value FROM preferences WHERE key = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return default_value;
    }
    sqlite3_bind_text(stmt, 1, key.c_str(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
    std::string out = default_value;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out.assign(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

Result<void> SettingsStore::set_theme(ThemeKind theme) {
    return set_preference("ui.theme", (theme == ThemeKind::Light) ? "light" : "dark");
}

ThemeKind SettingsStore::get_theme() const {
    return (get_preference("ui.theme", "dark") == "light") ? ThemeKind::Light : ThemeKind::Dark;
}

Result<void> SettingsStore::set_shortcut(const std::string& action_id,
                                         const std::string& key_sequence) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql =
        "INSERT INTO shortcuts (action_id, key_sequence) VALUES (?1, ?2) "
        "ON CONFLICT(action_id) DO UPDATE SET key_sequence = excluded.key_sequence;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, action_id.c_str(), static_cast<int>(action_id.size()),
                      SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, key_sequence.c_str(), static_cast<int>(key_sequence.size()),
                      SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

std::optional<std::string> SettingsStore::get_shortcut(const std::string& action_id) const {
    if (!db_) {
        return std::nullopt;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT key_sequence FROM shortcuts WHERE action_id = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_text(stmt, 1, action_id.c_str(), static_cast<int>(action_id.size()),
                      SQLITE_TRANSIENT);
    std::optional<std::string> out;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out = std::string(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

std::map<std::string, std::string> SettingsStore::all_shortcuts() const {
    std::map<std::string, std::string> out;
    if (!db_) {
        return out;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT action_id, key_sequence FROM shortcuts;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* k = sqlite3_column_text(stmt, 0);
        const int kl = sqlite3_column_bytes(stmt, 0);
        const unsigned char* v = sqlite3_column_text(stmt, 1);
        const int vl = sqlite3_column_bytes(stmt, 1);
        if (k && v && kl >= 0 && vl >= 0) {
            out.emplace(
                std::string(reinterpret_cast<const char*>(k), static_cast<std::size_t>(kl)),
                std::string(reinterpret_cast<const char*>(v), static_cast<std::size_t>(vl)));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

Result<void> SettingsStore::seed_default_shortcuts() {
    static constexpr std::pair<const char*, const char*> kDefaults[] = {
        {"file.new", "Ctrl+N"},         {"file.open", "Ctrl+O"},
        {"file.save", "Ctrl+S"},        {"edit.undo", "Ctrl+Z"},
        {"edit.redo", "Ctrl+Y"},        {"tool.move", "V"},
        {"tool.crop", "C"},             {"tool.vector", "P"},
        {"tool.text", "T"},             {"tool.zoom", "Z"},
        {"view.zoom_in", "Ctrl++"},     {"view.zoom_out", "Ctrl+-"},
        {"view.zoom_reset", "Ctrl+0"},  {"view.toggle_rulers", "Ctrl+R"},
        {"view.toggle_guides", "Ctrl+;"}, {"view.toggle_snap", "Ctrl+Shift+;"},
    };
    for (const auto& [action, seq] : kDefaults) {
        if (!get_shortcut(action).has_value()) {
            if (auto r = set_shortcut(action, seq); !r) {
                return r;
            }
        }
    }
    return {};
}

Result<void> SettingsStore::save_workspace_preset(const std::string& name,
                                                  const std::string& layout_json) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql =
        "INSERT INTO workspace_presets (name, layout_json, updated_at) VALUES (?1, ?2, ?3) "
        "ON CONFLICT(name) DO UPDATE SET layout_json = excluded.layout_json, "
        "updated_at = excluded.updated_at;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, layout_json.c_str(), static_cast<int>(layout_json.size()),
                      SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, unix_now_sec());
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

std::optional<std::string> SettingsStore::load_workspace_preset(const std::string& name) const {
    if (!db_) {
        return std::nullopt;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql =
        "SELECT layout_json FROM workspace_presets WHERE name = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    std::optional<std::string> out;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out = std::string(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<std::string> SettingsStore::list_workspace_presets() const {
    std::vector<std::string> out;
    if (!db_) {
        return out;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT name FROM workspace_presets ORDER BY name ASC;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out.emplace_back(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

Result<void> SettingsStore::delete_workspace_preset(const std::string& name) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "DELETE FROM workspace_presets WHERE name = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

Result<void> SettingsStore::save_text_style(const std::string& name, const std::string& style_json) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql =
        "INSERT INTO text_styles (name, style_json, updated_at) VALUES (?1, ?2, ?3) "
        "ON CONFLICT(name) DO UPDATE SET style_json = excluded.style_json, "
        "updated_at = excluded.updated_at;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, style_json.c_str(), static_cast<int>(style_json.size()),
                      SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, unix_now_sec());
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

std::optional<std::string> SettingsStore::load_text_style(const std::string& name) const {
    if (!db_) {
        return std::nullopt;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT style_json FROM text_styles WHERE name = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return std::nullopt;
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    std::optional<std::string> out;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out = std::string(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<std::string> SettingsStore::list_text_styles() const {
    std::vector<std::string> out;
    if (!db_) {
        return out;
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "SELECT name FROM text_styles ORDER BY name ASC;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        const int len = sqlite3_column_bytes(stmt, 0);
        if (txt && len >= 0) {
            out.emplace_back(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

Result<void> SettingsStore::delete_text_style(const std::string& name) {
    if (!db_) {
        return Error{ErrorCode::InvalidArgument, "SettingsStore is not open"};
    }
    sqlite3_stmt* stmt = nullptr;
    static constexpr const char* kSql = "DELETE FROM text_styles WHERE name = ?1;";
    if (sqlite3_prepare_v2(db_, kSql, -1, &stmt, nullptr) != SQLITE_OK) {
        return Error{ErrorCode::WorkerFailure, sqlite3_errmsg(db_)};
    }
    sqlite3_bind_text(stmt, 1, name.c_str(), static_cast<int>(name.size()), SQLITE_TRANSIENT);
    const int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return Error{ErrorCode::IoError, sqlite3_errmsg(db_)};
    }
    return {};
}

} // namespace omega::settings
