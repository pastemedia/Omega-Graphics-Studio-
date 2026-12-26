// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/omega_c.h"

#include "omega/document/document.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/preflight.hpp"

#include <cstring>
#include <string>
#include <string_view>

struct omega_doc_t {
    omega::doc::Document doc{};
};

namespace {

thread_local std::string g_last_error;

omega_status_t set_err(omega_status_t code, std::string msg) {
    g_last_error = std::move(msg);
    return code;
}

omega_status_t map_error(const omega::Error& err) {
    g_last_error = err.message;
    switch (err.code) {
    case omega::ErrorCode::InvalidArgument:
        return OMEGA_STATUS_INVALID_ARGUMENT;
    case omega::ErrorCode::IoError:
        return OMEGA_STATUS_IO_ERROR;
    case omega::ErrorCode::ParseError:
    case omega::ErrorCode::IntegrityError:
        return OMEGA_STATUS_PARSE_ERROR;
    case omega::ErrorCode::SecurityViolation:
        return OMEGA_STATUS_SECURITY_VIOLATION;
    case omega::ErrorCode::Unsupported:
        return OMEGA_STATUS_UNSUPPORTED;
    default:
        return OMEGA_STATUS_INTERNAL_ERROR;
    }
}

} // namespace

extern "C" {

uint32_t omega_c_api_version(void) { return OMEGA_C_API_VERSION; }

const char* omega_c_last_error(void) { return g_last_error.c_str(); }

omega_status_t omega_doc_create(const omega_doc_create_info_t* info, omega_doc_t** out_doc) {
    if (!info || !out_doc) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "info and out_doc must be non-null");
    }
    if (info->struct_size < sizeof(omega_doc_create_info_t)) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "info->struct_size too small");
    }
    if (info->width_px <= 0 || info->height_px <= 0) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "width_px and height_px must be positive");
    }
    auto* handle = new omega_doc_t();
    handle->doc.title = info->title ? info->title : "Untitled";
    handle->doc.pixel_dimensions = omega::PixelSize{info->width_px, info->height_px};
    handle->doc.dpi_x = info->dpi_x > 0.0 ? info->dpi_x : 300.0;
    handle->doc.dpi_y = info->dpi_y > 0.0 ? info->dpi_y : 300.0;
    handle->doc.physical_size =
        omega::PhysicalSize{static_cast<double>(info->width_px) / handle->doc.dpi_x,
                            static_cast<double>(info->height_px) / handle->doc.dpi_y,
                            omega::PhysicalUnit::Inches};
    *out_doc = handle;
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

omega_status_t omega_doc_open_ogd(const char* path_utf8, omega_doc_t** out_doc) {
    if (!path_utf8 || !out_doc) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "path and out_doc must be non-null");
    }
    auto res = omega::formats::load_ogd(std::filesystem::u8path(path_utf8));
    if (!res) return map_error(res.error());
    auto* handle = new omega_doc_t();
    handle->doc = std::move(res.value());
    *out_doc = handle;
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

omega_status_t omega_doc_save_ogd(const omega_doc_t* doc, const char* path_utf8) {
    if (!doc || !path_utf8) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "doc and path must be non-null");
    }
    auto res = omega::formats::save_ogd(doc->doc, std::filesystem::u8path(path_utf8));
    if (!res) return map_error(res.error());
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

void omega_doc_destroy(omega_doc_t* doc) { delete doc; }

size_t omega_doc_layer_count(const omega_doc_t* doc) {
    return doc ? doc->doc.layers.size() : 0U;
}

omega_status_t omega_doc_add_fill_layer(omega_doc_t* doc, const char* name, float r, float g,
                                        float b, float a) {
    if (!doc) return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "doc must be non-null");
    omega::doc::Layer l;
    l.common.name = name ? name : "Fill";
    l.common.kind = omega::doc::LayerKind::Fill;
    l.fill.solid_color = omega::doc::ColorRgba{r, g, b, a};
    const omega::Uuid id = l.common.id;
    doc->doc.root_layer_ids.push_back(id);
    doc->doc.layers.emplace(id, std::move(l));
    ++doc->doc.revision;
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

omega_status_t omega_doc_add_raster_rect(omega_doc_t* doc, const char* name, int32_t x, int32_t y,
                                         int32_t w, int32_t h, uint8_t r, uint8_t g, uint8_t b,
                                         uint8_t a) {
    if (!doc || w <= 0 || h <= 0) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "Invalid doc or rect dimensions");
    }
    omega::doc::Layer l;
    l.common.name = name ? name : "Raster";
    l.common.kind = omega::doc::LayerKind::Raster;
    const uint8_t pr = static_cast<uint8_t>((static_cast<uint32_t>(r) * a + 127U) / 255U);
    const uint8_t pg = static_cast<uint8_t>((static_cast<uint32_t>(g) * a + 127U) / 255U);
    const uint8_t pb = static_cast<uint8_t>((static_cast<uint32_t>(b) * a + 127U) / 255U);
    l.raster.tiles.fill_rect(x, y, w, h, omega::doc::Rgba8{pr, pg, pb, a});
    const omega::Uuid id = l.common.id;
    doc->doc.root_layer_ids.push_back(id);
    doc->doc.layers.emplace(id, std::move(l));
    ++doc->doc.revision;
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

omega_status_t omega_doc_export(const omega_doc_t* doc, const char* format_name,
                                const char* path_utf8) {
    return omega_doc_export_profiled(doc, format_name, path_utf8, nullptr);
}

omega_status_t omega_doc_export_profiled(const omega_doc_t* doc, const char* format_name,
                                         const char* path_utf8, const char* profile_utf8) {
    if (!doc || !format_name || !path_utf8) {
        return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "doc, format_name, and path must be non-null");
    }
    const std::string_view fmt(format_name);
    omega::formats::ExportOptions opts;
    if (fmt == "png") opts.format = omega::formats::ExportFormat::Png;
    else if (fmt == "bmp") opts.format = omega::formats::ExportFormat::Bmp;
    else if (fmt == "tiff") opts.format = omega::formats::ExportFormat::Tiff;
    else if (fmt == "jpg" || fmt == "jpeg") opts.format = omega::formats::ExportFormat::Jpeg;
    else if (fmt == "webp") opts.format = omega::formats::ExportFormat::Webp;
    else if (fmt == "svg") opts.format = omega::formats::ExportFormat::Svg;
    else if (fmt == "ogd") opts.format = omega::formats::ExportFormat::Ogd;
    else if (fmt == "ora") opts.format = omega::formats::ExportFormat::Ora;
    else if (fmt == "pdf") opts.format = omega::formats::ExportFormat::Pdf;
    else if (fmt == "pdfx1a") opts.format = omega::formats::ExportFormat::PdfX1a;
    else return set_err(OMEGA_STATUS_UNSUPPORTED, "Unsupported format: " + std::string(fmt));

    if (profile_utf8) opts.output_profile = std::filesystem::u8path(profile_utf8);
    auto res = omega::formats::export_document(doc->doc, std::filesystem::u8path(path_utf8), opts);
    if (!res) return map_error(res.error());
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

omega_status_t omega_doc_preflight_json(const omega_doc_t* doc, char* out_buf, size_t out_cap,
                                        size_t* out_len) {
    if (!doc) return set_err(OMEGA_STATUS_INVALID_ARGUMENT, "doc must be non-null");
    const auto rep = omega::prepress::PreflightEngine::run(doc->doc);
    const std::string json = rep.to_json().dump(2);
    if (out_len) *out_len = json.size();
    if (!out_buf || out_cap == 0) {
        return OMEGA_STATUS_OK;
    }
    const size_t copy_n = (json.size() < out_cap - 1U) ? json.size() : (out_cap - 1U);
    std::memcpy(out_buf, json.data(), copy_n);
    out_buf[copy_n] = '\0';
    g_last_error.clear();
    return OMEGA_STATUS_OK;
}

} // extern "C"
