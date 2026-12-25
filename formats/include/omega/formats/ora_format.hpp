// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/formats/compatibility_report.hpp"
#include "omega/foundation/result.hpp"

#include <filesystem>

namespace omega::formats {

struct OraImportResult {
    doc::Document document{};
    CompatibilityReport report{};
};

Result<void> export_ora(const doc::Document& doc, const std::filesystem::path& path);
Result<OraImportResult> import_ora(const std::filesystem::path& path);

} // namespace omega::formats
