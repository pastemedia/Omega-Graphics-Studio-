// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace omega::settings {

enum class ThemeKind : uint8_t { Dark, Light };

class SettingsStore {
public:
    SettingsStore() = default;
    ~SettingsStore();

    SettingsStore(const SettingsStore&) = delete;
    SettingsStore& operator=(const SettingsStore&) = delete;

    Result<void> open(const std::filesystem::path& db_path);
    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

    Result<void> set_preference(const std::string& key, const std::string& value);
    [[nodiscard]] std::string get_preference(const std::string& key,
                                             const std::string& default_value = {}) const;

    Result<void> set_theme(ThemeKind theme);
    [[nodiscard]] ThemeKind get_theme() const;

    Result<void> set_shortcut(const std::string& action_id, const std::string& key_sequence);
    [[nodiscard]] std::optional<std::string> get_shortcut(const std::string& action_id) const;
    [[nodiscard]] std::map<std::string, std::string> all_shortcuts() const;
    Result<void> seed_default_shortcuts();

    Result<void> save_workspace_preset(const std::string& name, const std::string& layout_json);
    [[nodiscard]] std::optional<std::string> load_workspace_preset(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> list_workspace_presets() const;
    Result<void> delete_workspace_preset(const std::string& name);

    Result<void> save_text_style(const std::string& name, const std::string& style_json);
    [[nodiscard]] std::optional<std::string> load_text_style(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> list_text_styles() const;
    Result<void> delete_text_style(const std::string& name);

private:
    Result<void> exec_schema();
    sqlite3* db_ = nullptr;
};

} // namespace omega::settings
