// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/foundation/result.hpp"

#include <filesystem>

namespace omega::formats {

Result<void> save_ogd(const doc::Document& doc, const std::filesystem::path& path);

Result<doc::Document> load_ogd(const std::filesystem::path& path,
                               const ZipSecurityLimits& limits = {});

} // namespace omega::formats
