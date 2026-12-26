// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <filesystem>

namespace omega::formats {

enum class ExportFormat : uint8_t { Png, Bmp, Tiff, Svg, Jpeg, Webp, Ogd, Ora, Pdf, PdfX1a };

struct ExportOptions {
    ExportFormat format = ExportFormat::Png;
    int quality = 90;
    bool outline_text_in_svg = false;
    std::filesystem::path output_profile{};
    bool transparent_png = false;
};

Result<void> export_document(const doc::Document& doc, const std::filesystem::path& path,
                             const ExportOptions& options = {});

} // namespace omega::formats
