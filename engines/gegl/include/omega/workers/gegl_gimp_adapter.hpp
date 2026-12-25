// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/document/layer.hpp"
#include "omega/formats/compatibility_report.hpp"
#include "omega/foundation/result.hpp"

#include <filesystem>
#include <string>

namespace omega::workers {

struct RasterEngineCapabilities {
    bool has_gegl_library = false;
    bool has_gimp_cli = false;
    std::string gimp_executable{};
    std::string gimp_version{};
};

struct FilterResult {
    doc::Layer filtered_layer{};
    std::string engine_used{};
    std::string validated_icc_profile{};
    int32_t width = 0;
    int32_t height = 0;
};

struct XcfImportResult {
    doc::Document document{};
    formats::CompatibilityReport report{};
    std::string engine_used{};
};

class GeglGimpAdapter {
public:
    static RasterEngineCapabilities probe_capabilities();

    // Applies a box blur to an immutable raster layer snapshot, preserving the source layer
    // and validating dimensions, premultiplied alpha, and ICC metadata.
    static Result<FilterResult> apply_blur(const doc::Layer& source_layer, int32_t radius,
                                           int32_t width, int32_t height,
                                           const std::string& icc_profile_name);

    // Parses GIMP XCF header/properties/layer directory (and delegates full pixel rasterization
    // to GIMP 3 CLI when available on PATH; otherwise records XCF_GIMP_CLI_UNAVAILABLE warning).
    static Result<XcfImportResult> import_xcf(const std::filesystem::path& xcf_path);
};

} // namespace omega::workers
