// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/formats/document_exporter.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/typography/text_shaper.hpp"

#include <filesystem>
#include <fstream>
#include <vector>

int main() {
    using namespace omega;
    using namespace omega::prepress;

    // Build mixed raster + cubic vector + multilingual text document from preset
    const auto preset = *PrintPresetCatalog::find_by_id("offset-business-card");
    doc::Document doc = PrintPresetCatalog::create_document_from_preset(preset, "OmegaCard");

    doc::Layer raster;
    raster.common.name = "Photo";
    raster.common.kind = doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(10, 10, 60, 40, doc::Rgba8{40, 120, 220, 255});
    raster.raster.tiles.fill_rect(30, 20, 20, 20, doc::Rgba8{100, 50, 25, 180}); // semi-transparent -> SMask
    const Uuid rid = raster.common.id;
    doc.root_layer_ids.push_back(rid);
    doc.layers.emplace(rid, std::move(raster));

    doc::Layer vec;
    vec.common.name = "Badge";
    vec.common.kind = doc::LayerKind::Vector;
    doc::VectorPath vp;
    vp.move_to(100.0, 50.0);
    vp.cubic_to(160.0, 10.0, 240.0, 10.0, 300.0, 50.0);
    vp.line_to(300.0, 150.0);
    vp.close();
    vp.fill = doc::FillStyle{{0.9f, 0.2f, 0.15f, 1.0f}, doc::FillRule::NonZero};
    vp.stroke = doc::StrokeStyle{{0.0f, 0.0f, 0.0f, 1.0f}, 2.0};
    vec.vector.paths.push_back(std::move(vp));
    const Uuid vid = vec.common.id;
    doc.root_layer_ids.push_back(vid);
    doc.layers.emplace(vid, std::move(vec));

    doc::Layer text;
    text.common.name = "Title";
    text.common.kind = doc::LayerKind::Text;
    text.text.text_utf8 = "Omega ꯃꯩꯇꯩ";
    text.text.font_path = typo::TextShaper::find_default_system_font();
    text.text.font_size_px = 40.0;
    text.text.origin_x = 120.0;
    text.text.origin_y = 260.0;
    const Uuid tid = text.common.id;
    doc.root_layer_ids.push_back(tid);
    doc.layers.emplace(tid, std::move(text));

    // 1. Compressed PDF/X-4 bytes & structural validation
    PdfExportOptions opts;
    opts.standard = PdfStandard::PdfX4;
    opts.bleed = preset.bleed;
    opts.safe = preset.safe;
    opts.marks = preset.marks;
    opts.compress_streams = true;
    opts.embed_fonts = true;

    auto res = PdfXWriter::export_pdf_bytes(doc, opts);
    OMEGA_CHECK(res.ok());
    const auto& [bytes, summary] = res.value();
    OMEGA_CHECK(summary.bytes_written > 500);
    OMEGA_CHECK(summary.raster_images_emitted == 1);
    OMEGA_CHECK(summary.vector_paths_emitted >= 2);
    OMEGA_CHECK(summary.text_layers_emitted == 1);
    OMEGA_CHECK(summary.embedded_fonts >= 1);

    const auto val = PdfXWriter::validate_pdf_bytes(bytes);
    OMEGA_CHECK(val.valid);
    OMEGA_CHECK(val.has_pdf_header);
    OMEGA_CHECK(val.has_xref_and_eof);
    OMEGA_CHECK(val.xref_offsets_valid);
    OMEGA_CHECK(val.has_media_box);
    OMEGA_CHECK(val.has_bleed_box);
    OMEGA_CHECK(val.has_trim_box);
    OMEGA_CHECK(val.has_output_intent);
    OMEGA_CHECK(val.has_xmp_pdfx4);
    OMEGA_CHECK(val.has_preserved_vectors);
    OMEGA_CHECK(val.has_fonts_or_outlines);
    OMEGA_CHECK(val.object_count >= 8);

    // 2. Uncompressed mode also validates cleanly
    opts.compress_streams = false;
    auto ures = PdfXWriter::export_pdf_bytes(doc, opts);
    OMEGA_CHECK(ures.ok());
    OMEGA_CHECK(PdfXWriter::validate_pdf_bytes(ures.value().first).valid);

    // 3. Unified export_document(..., ExportFormat::Pdf) round-trip to disk
    const auto pdf_path = std::filesystem::temp_directory_path() / "omega_p5_export.pdf";
    formats::ExportOptions eopts;
    eopts.format = formats::ExportFormat::Pdf;
    OMEGA_CHECK(formats::export_document(doc, pdf_path, eopts).ok());
    {
        std::ifstream in(pdf_path, std::ios::binary | std::ios::ate);
        const auto sz = in.tellg();
        OMEGA_CHECK(sz > 500);
        in.seekg(0, std::ios::beg);
        std::vector<uint8_t> disk_bytes(static_cast<std::size_t>(sz));
        in.read(reinterpret_cast<char*>(disk_bytes.data()), sz);
        OMEGA_CHECK(PdfXWriter::validate_pdf_bytes(disk_bytes).valid);
    }
    std::filesystem::remove(pdf_path);

    // 4. Reject corrupt PDF in validator
    const std::vector<uint8_t> garbage{'N', 'O', 'T', ' ', 'P', 'D', 'F'};
    OMEGA_CHECK(!PdfXWriter::validate_pdf_bytes(garbage).valid);

    return omega_test::finish("integration.phase5_pdfx");
}
