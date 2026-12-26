// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"
#include "omega/prepress/print_presets.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace omega::prepress {

enum class PdfStandard : uint8_t { Pdf16, PdfX4, PdfX1a };

struct PdfExportOptions {
    PdfStandard standard = PdfStandard::PdfX4;
    BleedMargins bleed = BleedMargins::uniform(3.0);
    SafeMargins safe = SafeMargins::uniform(5.0);
    PrintMarksConfig marks{};
    bool embed_fonts = true; // PDF 1.6 only. Embed shaped Type 3 subsets with Unicode maps.
    bool outline_complex_text = true;
    bool compress_streams = true;
    std::filesystem::path output_profile{}; // required CMYK printer ICC for PDF/X
    std::string title{};
};

struct PdfExportSummary {
    std::size_t bytes_written = 0;
    std::size_t flattened_root_layers = 0;
    std::size_t vector_paths_emitted = 0;
    std::size_t raster_images_emitted = 0;
    std::size_t text_layers_emitted = 0;
    std::size_t searchable_layers = 0;
    // Visible text without a Unicode mapping, in painting order.
    std::vector<std::string> unsearchable_text;
    std::size_t embedded_fonts = 0;
    PageBoxesPt boxes{};
};

struct PdfValidationReport {
    // Structural checks for Omega output only. Does not certify ISO PDF/X compliance.
    bool valid = false;
    bool has_pdf_header = false;
    bool has_xref_and_eof = false;
    bool xref_offsets_valid = false;
    bool has_media_box = false;
    bool has_bleed_box = false;
    bool has_trim_box = false;
    bool has_output_intent = false;
    bool has_xmp_pdfx4 = false;
    bool has_pdfx1a = false;
    bool has_cmyk_only = false;
    bool has_preserved_vectors = false;
    bool has_fonts_or_outlines = false;
    std::size_t object_count = 0;
    std::vector<std::string> errors{};
};

class PdfXWriter {
public:
    [[nodiscard]] static Result<std::pair<std::vector<uint8_t>, PdfExportSummary>>
    export_pdf_bytes(const doc::Document& doc, const PdfExportOptions& options = {});

    static Result<PdfExportSummary> export_pdf(const doc::Document& doc,
                                               const std::filesystem::path& path,
                                               const PdfExportOptions& options = {});

    [[nodiscard]] static PdfValidationReport validate_pdf_bytes(std::span<const uint8_t> pdf_bytes);
};

} // namespace omega::prepress
