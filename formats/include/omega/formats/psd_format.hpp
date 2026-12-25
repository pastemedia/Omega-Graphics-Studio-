// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/formats/compatibility_report.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace omega::formats {

struct PsdImportResult {
    doc::Document document{};
    CompatibilityReport report{};
};

Result<PsdImportResult> import_psd_bytes(std::span<const uint8_t> bytes,
                                         std::string title = "Imported PSD");
Result<PsdImportResult> import_psd(const std::filesystem::path& path);

} // namespace omega::formats
