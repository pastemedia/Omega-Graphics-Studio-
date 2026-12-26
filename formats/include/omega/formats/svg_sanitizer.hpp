// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace omega::formats {

struct SanitizationReport {
    std::string sanitized_svg;
    std::vector<std::string> removed_items;
    [[nodiscard]] bool had_threats() const noexcept { return !removed_items.empty(); }
};

struct SvgImportResult {
    std::vector<doc::VectorPath> paths;
    std::string preserved_raw_svg;
    std::vector<std::string> unsupported_features;
    SanitizationReport sanitization;
};

SanitizationReport sanitize_svg(std::string_view raw_svg);

SvgImportResult import_svg(std::string_view raw_svg);

std::vector<doc::VectorPath> parse_svg_paths(std::string_view sanitized_svg);

std::string svg_path_fragment(const std::vector<doc::VectorPath>& paths, std::size_t& grad_idx);

std::string serialize_paths_to_svg(const std::vector<doc::VectorPath>& paths,
                                   double width, double height);

} // namespace omega::formats
