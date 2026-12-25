// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/json.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace omega::formats {

enum class CompatSeverity : uint8_t { Info, Warning, Error };

struct CompatIssue {
    std::string code{};
    CompatSeverity severity = CompatSeverity::Warning;
    std::string layer_name{};
    std::string message{};
};

struct CompatibilityReport {
    std::string source_format{};
    std::vector<CompatIssue> issues{};

    void add(std::string code, CompatSeverity severity, std::string layer_name,
             std::string message) {
        issues.push_back(
            CompatIssue{std::move(code), severity, std::move(layer_name), std::move(message)});
    }

    [[nodiscard]] std::size_t warning_count() const noexcept {
        std::size_t n = 0;
        for (const auto& i : issues) {
            if (i.severity == CompatSeverity::Warning || i.severity == CompatSeverity::Error) {
                ++n;
            }
        }
        return n;
    }

    [[nodiscard]] bool has_code(std::string_view code) const noexcept {
        for (const auto& i : issues) {
            if (i.code == code) return true;
        }
        return false;
    }

    [[nodiscard]] JsonValue to_json() const {
        JsonValue j = JsonValue::make_object();
        j["source_format"] = source_format;
        JsonValue arr = JsonValue::make_array();
        for (const auto& issue : issues) {
            JsonValue ij = JsonValue::make_object();
            ij["code"] = issue.code;
            ij["severity"] = (issue.severity == CompatSeverity::Info)
                                 ? "info"
                                 : (issue.severity == CompatSeverity::Warning ? "warning" : "error");
            ij["layer_name"] = issue.layer_name;
            ij["message"] = issue.message;
            arr.as_array().push_back(std::move(ij));
        }
        j["issues"] = std::move(arr);
        return j;
    }
};

} // namespace omega::formats
