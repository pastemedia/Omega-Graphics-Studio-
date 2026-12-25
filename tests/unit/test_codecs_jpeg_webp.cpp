// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/jpeg_webp_codec.hpp"
#include "omega/render/render_backend.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

std::vector<uint8_t> read_file_bytes(const std::filesystem::path& path) {
    std::vector<uint8_t> out;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return out;
    const auto sz = in.tellg();
    if (sz <= 0) return out;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(out.data()), sz);
    return out;
}

omega::render::RenderSurface make_pattern_surface(int32_t w, int32_t h) {
    omega::render::RenderSurface surf(w, h);
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            const std::size_t idx =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                 static_cast<std::size_t>(x)) *
                4U;
            if (x < w / 2 && y < h / 2) {
                // Solid red
                surf.rgba8[idx + 0U] = 220;
                surf.rgba8[idx + 1U] = 30;
                surf.rgba8[idx + 2U] = 30;
                surf.rgba8[idx + 3U] = 255;
            } else if (x >= w / 2 && y < h / 2) {
                // Solid blue
                surf.rgba8[idx + 0U] = 30;
                surf.rgba8[idx + 1U] = 90;
                surf.rgba8[idx + 2U] = 230;
                surf.rgba8[idx + 3U] = 255;
            } else if (x < w / 2 && y >= h / 2) {
                // Semi-transparent green (premultiplied)
                surf.rgba8[idx + 0U] = 10;
                surf.rgba8[idx + 1U] = 100;
                surf.rgba8[idx + 2U] = 20;
                surf.rgba8[idx + 3U] = 128;
            } else {
                // Transparent
                surf.rgba8[idx + 0U] = 0;
                surf.rgba8[idx + 1U] = 0;
                surf.rgba8[idx + 2U] = 0;
                surf.rgba8[idx + 3U] = 0;
            }
        }
    }
    return surf;
}

} // namespace

int main() {
    using namespace omega;

    const auto tmp_dir = std::filesystem::temp_directory_path() / "omega_codecs_jpeg_webp_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    const render::RenderSurface surf = make_pattern_surface(32, 24);
    doc::Document doc;
    doc.pixel_dimensions = {32, 24};
    doc::Layer layer;
    layer.common.name = "Box";
    layer.common.kind = doc::LayerKind::Raster;
    layer.raster.tiles.fill_rect(0, 0, 16, 24, doc::Rgba8{220, 40, 40, 255});
    layer.raster.tiles.fill_rect(16, 0, 16, 24, doc::Rgba8{30, 100, 220, 255});
    const Uuid lid = layer.common.id;
    doc.root_layer_ids.push_back(lid);
    doc.layers.emplace(lid, std::move(layer));

    const std::vector<uint8_t> corrupt = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                                          0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};

    // 1. JPEG codec verification
    if (formats::has_jpeg_support()) {
        auto enc = formats::encode_jpeg_rgba(surf, 92);
        OMEGA_CHECK(enc.ok());
        OMEGA_CHECK(enc.value().size() > 100);
        OMEGA_CHECK(enc.value()[0] == 0xFF && enc.value()[1] == 0xD8 && enc.value()[2] == 0xFF);

        auto dec = formats::decode_jpeg_rgba_bytes(enc.value());
        OMEGA_CHECK(dec.ok());
        OMEGA_CHECK(dec.value().width == 32 && dec.value().height == 24);
        const doc::Rgba8 red_px = dec.value().get_pixel(4, 4);
        OMEGA_CHECK(red_px.r > 180 && red_px.g < 80 && red_px.b < 80 && red_px.a == 255);
        // Transparent region flattened onto white
        const doc::Rgba8 white_px = dec.value().get_pixel(24, 18);
        OMEGA_CHECK(white_px.r > 235 && white_px.g > 235 && white_px.b > 235);

        auto bad = formats::decode_jpeg_rgba_bytes(corrupt);
        OMEGA_CHECK(!bad.ok() && bad.error().code == ErrorCode::ParseError);

        const auto jpg_path = tmp_dir / "out.jpg";
        OMEGA_CHECK(formats::export_document(doc, jpg_path, {formats::ExportFormat::Jpeg, 90}).ok());
        const auto disk = read_file_bytes(jpg_path);
        OMEGA_CHECK(disk.size() > 100 && disk[0] == 0xFF && disk[1] == 0xD8);
        auto disk_dec = formats::read_jpeg_rgba(jpg_path);
        OMEGA_CHECK(disk_dec.ok() && disk_dec.value().width == 32 && disk_dec.value().height == 24);
    } else {
        auto enc = formats::encode_jpeg_rgba(surf, 90);
        OMEGA_CHECK(!enc.ok() && enc.error().code == ErrorCode::Unsupported);
        auto dec = formats::decode_jpeg_rgba_bytes(corrupt);
        OMEGA_CHECK(!dec.ok() && dec.error().code == ErrorCode::Unsupported);
        const auto jpg_path = tmp_dir / "out_unsupported.jpg";
        auto exp = formats::export_document(doc, jpg_path, {formats::ExportFormat::Jpeg, 90});
        OMEGA_CHECK(!exp.ok() && exp.error().code == ErrorCode::Unsupported);
    }

    // 2. WebP codec verification (lossy + lossless alpha)
    if (formats::has_webp_support()) {
        auto enc_lossy = formats::encode_webp_rgba(surf, 90);
        OMEGA_CHECK(enc_lossy.ok());
        OMEGA_CHECK(enc_lossy.value().size() > 20);
        OMEGA_CHECK(enc_lossy.value()[0] == 'R' && enc_lossy.value()[1] == 'I' &&
                    enc_lossy.value()[2] == 'F' && enc_lossy.value()[3] == 'F' &&
                    enc_lossy.value()[8] == 'W' && enc_lossy.value()[9] == 'E' &&
                    enc_lossy.value()[10] == 'B' && enc_lossy.value()[11] == 'P');

        auto dec_lossy = formats::decode_webp_rgba_bytes(enc_lossy.value());
        OMEGA_CHECK(dec_lossy.ok());
        OMEGA_CHECK(dec_lossy.value().width == 32 && dec_lossy.value().height == 24);
        OMEGA_CHECK(dec_lossy.value().get_pixel(24, 4).b > 180);

        auto enc_ll = formats::encode_webp_rgba(surf, 100);
        OMEGA_CHECK(enc_ll.ok());
        auto dec_ll = formats::decode_webp_rgba_bytes(enc_ll.value());
        OMEGA_CHECK(dec_ll.ok());
        // Verify exact match for opaque and alpha pixels in lossless WebP
        OMEGA_CHECK(dec_ll.value().get_pixel(4, 4) == surf.get_pixel(4, 4));
        OMEGA_CHECK(dec_ll.value().get_pixel(24, 18).a == 0);
        const doc::Rgba8 semi = dec_ll.value().get_pixel(4, 18);
        OMEGA_CHECK(semi.a == 128 && std::abs(static_cast<int>(semi.g) - 100) <= 1);

        auto bad = formats::decode_webp_rgba_bytes(corrupt);
        OMEGA_CHECK(!bad.ok() && bad.error().code == ErrorCode::ParseError);

        const auto webp_path = tmp_dir / "out.webp";
        OMEGA_CHECK(
            formats::export_document(doc, webp_path, {formats::ExportFormat::Webp, 95}).ok());
        const auto disk = read_file_bytes(webp_path);
        OMEGA_CHECK(disk.size() > 20 && disk[0] == 'R' && disk[8] == 'W');
        auto disk_dec = formats::read_webp_rgba(webp_path);
        OMEGA_CHECK(disk_dec.ok() && disk_dec.value().width == 32 && disk_dec.value().height == 24);
    } else {
        auto enc = formats::encode_webp_rgba(surf, 90);
        OMEGA_CHECK(!enc.ok() && enc.error().code == ErrorCode::Unsupported);
        auto dec = formats::decode_webp_rgba_bytes(corrupt);
        OMEGA_CHECK(!dec.ok() && dec.error().code == ErrorCode::Unsupported);
        const auto webp_path = tmp_dir / "out_unsupported.webp";
        auto exp = formats::export_document(doc, webp_path, {formats::ExportFormat::Webp, 90});
        OMEGA_CHECK(!exp.ok() && exp.error().code == ErrorCode::Unsupported);
    }

    std::filesystem::remove_all(tmp_dir);
    return omega_test::finish("unit.codecs_jpeg_webp");
}
