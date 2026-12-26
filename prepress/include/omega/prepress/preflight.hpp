// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/json.hpp"
#include "omega/prepress/print_presets.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <optional>
#include <string_view>
#include <vector>

namespace omega::prepress {

enum class PreflightSeverity : uint8_t { Pass, Info, Warning, Error };

struct PreflightFinding {
    std::string code{};
    PreflightSeverity severity = PreflightSeverity::Warning;
    std::string layer_name{};
    std::string message{};
    std::string remediation{};
    std::optional<Uuid> layer_id{};
};

struct PreflightConfig {
    double min_effective_dpi = 250.0;
    double warn_effective_dpi = 300.0;
    BleedMargins required_bleed = BleedMargins::uniform(3.0);
    SafeMargins required_safe = SafeMargins::uniform(5.0);
    bool require_cmyk_or_print_profile = false;
    bool check_transparency_and_blends = true;
    bool check_spot_and_overprint = true;
};

struct PreflightReport {
    std::vector<PreflightFinding> findings{};

    void add(std::string code, PreflightSeverity sev, std::string layer_name, std::string message,
             std::string remediation) {
        findings.push_back(PreflightFinding{std::move(code), sev, std::move(layer_name),
                                            std::move(message), std::move(remediation)});
    }

    [[nodiscard]] std::size_t error_count() const noexcept {
        std::size_t n = 0;
        for (const auto& f : findings) {
            if (f.severity == PreflightSeverity::Error) ++n;
        }
        return n;
    }

    [[nodiscard]] std::size_t warning_count() const noexcept {
        std::size_t n = 0;
        for (const auto& f : findings) {
            if (f.severity == PreflightSeverity::Warning) ++n;
        }
        return n;
    }

    [[nodiscard]] bool passed() const noexcept { return error_count() == 0; }

    [[nodiscard]] bool has_code(std::string_view code) const noexcept {
        for (const auto& f : findings) {
            if (f.code == code) return true;
        }
        return false;
    }

    [[nodiscard]] JsonValue to_json() const {
        JsonValue j = JsonValue::make_object();
        j["passed"] = passed();
        j["error_count"] = static_cast<uint64_t>(error_count());
        j["warning_count"] = static_cast<uint64_t>(warning_count());
        JsonValue arr = JsonValue::make_array();
        for (const auto& f : findings) {
            JsonValue fj = JsonValue::make_object();
            fj["code"] = f.code;
            fj["severity"] = (f.severity == PreflightSeverity::Pass)
                                 ? "pass"
                                 : (f.severity == PreflightSeverity::Info
                                        ? "info"
                                        : (f.severity == PreflightSeverity::Warning ? "warning"
                                                                                    : "error"));
            if(f.layer_id)fj["layer_id"]=uuid_to_string(*f.layer_id);
            fj["layer_name"] = f.layer_name;
            fj["message"] = f.message;
            fj["remediation"] = f.remediation;
            arr.as_array().push_back(std::move(fj));
        }
        j["findings"] = std::move(arr);
        return j;
    }
};

class PreflightEngine {
public:
    [[nodiscard]] static std::string_view severity_name(PreflightSeverity sev) noexcept;
    static void check_text(PreflightReport&,const doc::Document&,const doc::TextPayload&,
                           const Transform2d&,const std::string&,const SafeMargins& = {});
    [[nodiscard]] static PreflightReport run(const doc::Document& doc,
                                             const PreflightConfig& cfg = {});
};

} // namespace omega::prepress
