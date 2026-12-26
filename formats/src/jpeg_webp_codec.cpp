// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/jpeg_webp_codec.hpp"

#include "omega/formats/zip_container.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#ifdef OMEGA_HAS_JPEG
#include <jpeglib.h>
#endif

#ifdef OMEGA_HAS_WEBP
#include <webp/decode.h>
#include <webp/encode.h>
#endif

namespace omega::formats {

namespace {

[[maybe_unused]] Result<std::vector<uint8_t>> read_all_bytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open image file: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return Error{ErrorCode::ParseError, "Image file is empty: " + path_text(path)};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<std::size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) {
        return Error{ErrorCode::IoError, "Failed to read image file: " + path_text(path)};
    }
    return buf;
}

[[maybe_unused]] void flatten_premul_to_white_rgb(const render::RenderSurface& surface,
                                                  int32_t y, std::vector<uint8_t>& out_rgb) {
    const std::size_t row_off =
        static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width) * 4U;
    for (int32_t x = 0; x < surface.width; ++x) {
        const std::size_t si = row_off + static_cast<std::size_t>(x) * 4U;
        const std::size_t di = static_cast<std::size_t>(x) * 3U;
        const uint32_t a = surface.rgba8[si + 3U];
        const uint32_t bg = 255U - a;
        out_rgb[di + 0U] = static_cast<uint8_t>(std::min<uint32_t>(255U, surface.rgba8[si + 0U] + bg));
        out_rgb[di + 1U] = static_cast<uint8_t>(std::min<uint32_t>(255U, surface.rgba8[si + 1U] + bg));
        out_rgb[di + 2U] = static_cast<uint8_t>(std::min<uint32_t>(255U, surface.rgba8[si + 2U] + bg));
    }
}

[[maybe_unused]] void unpremultiply_surface_rgba(const render::RenderSurface& surface,
                                                 std::vector<uint8_t>& straight) {
    const std::size_t n =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height);
    straight.resize(n * 4U);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = i * 4U;
        const uint8_t a = surface.rgba8[idx + 3U];
        if (a == 0) {
            straight[idx + 0U] = 0;
            straight[idx + 1U] = 0;
            straight[idx + 2U] = 0;
            straight[idx + 3U] = 0;
        } else if (a == 255) {
            straight[idx + 0U] = surface.rgba8[idx + 0U];
            straight[idx + 1U] = surface.rgba8[idx + 1U];
            straight[idx + 2U] = surface.rgba8[idx + 2U];
            straight[idx + 3U] = 255;
        } else {
            const float inv = 255.0f / static_cast<float>(a);
            straight[idx + 0U] =
                static_cast<uint8_t>(std::clamp(std::lround(surface.rgba8[idx + 0U] * inv), 0L, 255L));
            straight[idx + 1U] =
                static_cast<uint8_t>(std::clamp(std::lround(surface.rgba8[idx + 1U] * inv), 0L, 255L));
            straight[idx + 2U] =
                static_cast<uint8_t>(std::clamp(std::lround(surface.rgba8[idx + 2U] * inv), 0L, 255L));
            straight[idx + 3U] = a;
        }
    }
}

#ifdef OMEGA_HAS_JPEG
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct JpegErrorMgr {
    jpeg_error_mgr pub{};
    std::jmp_buf jmp_buf{};
    char msg[JMSG_LENGTH_MAX]{};
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

void jpeg_error_exit_cb(j_common_ptr cinfo) {
    auto* err = reinterpret_cast<JpegErrorMgr*>(cinfo->err);
    (*cinfo->err->format_message)(cinfo, err->msg);
    std::longjmp(err->jmp_buf, 1);
}

struct VectorDestMgr {
    jpeg_destination_mgr pub{};
    std::vector<uint8_t>* out = nullptr;
    std::array<JOCTET, 16384> buffer{};
};

void vec_init_destination(j_compress_ptr cinfo) {
    auto* dest = reinterpret_cast<VectorDestMgr*>(cinfo->dest);
    dest->pub.next_output_byte = dest->buffer.data();
    dest->pub.free_in_buffer = dest->buffer.size();
}

boolean vec_empty_output_buffer(j_compress_ptr cinfo) {
    auto* dest = reinterpret_cast<VectorDestMgr*>(cinfo->dest);
    dest->out->insert(dest->out->end(), dest->buffer.data(), dest->buffer.data() + dest->buffer.size());
    dest->pub.next_output_byte = dest->buffer.data();
    dest->pub.free_in_buffer = dest->buffer.size();
    return TRUE;
}

void vec_term_destination(j_compress_ptr cinfo) {
    auto* dest = reinterpret_cast<VectorDestMgr*>(cinfo->dest);
    const std::size_t count = dest->buffer.size() - dest->pub.free_in_buffer;
    if (count > 0) {
        dest->out->insert(dest->out->end(), dest->buffer.data(), dest->buffer.data() + count);
    }
}

struct SpanSrcMgr {
    jpeg_source_mgr pub{};
    const JOCTET* data = nullptr;
    std::size_t size = 0;
    std::array<JOCTET, 2> eoi{0xFF, JPEG_EOI};
};

void span_init_source(j_decompress_ptr) {}

boolean span_fill_input_buffer(j_decompress_ptr cinfo) {
    auto* src = reinterpret_cast<SpanSrcMgr*>(cinfo->src);
    src->pub.next_input_byte = src->eoi.data();
    src->pub.bytes_in_buffer = src->eoi.size();
    return TRUE;
}

void span_skip_input_data(j_decompress_ptr cinfo, long num_bytes) {
    if (num_bytes <= 0) return;
    auto* src = reinterpret_cast<SpanSrcMgr*>(cinfo->src);
    const std::size_t skip = static_cast<std::size_t>(num_bytes);
    if (skip >= src->pub.bytes_in_buffer) {
        src->pub.next_input_byte = src->eoi.data();
        src->pub.bytes_in_buffer = src->eoi.size();
    } else {
        src->pub.next_input_byte += skip;
        src->pub.bytes_in_buffer -= skip;
    }
}

void span_term_source(j_decompress_ptr) {}
#endif

} // namespace

bool has_jpeg_support() noexcept {
#ifdef OMEGA_HAS_JPEG
    return true;
#else
    return false;
#endif
}

bool has_webp_support() noexcept {
#ifdef OMEGA_HAS_WEBP
    return true;
#else
    return false;
#endif
}

Result<std::vector<uint8_t>> encode_jpeg_rgba(const render::RenderSurface& surface, int quality) {
#ifdef OMEGA_HAS_JPEG
    if (surface.width <= 0 || surface.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid surface dimensions for JPEG encoding"};
    }
    const std::size_t expected =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height) * 4U;
    if (surface.rgba8.size() < expected) {
        return Error{ErrorCode::InvalidArgument, "Surface buffer too small for JPEG encoding"};
    }

    jpeg_compress_struct cinfo{};
    JpegErrorMgr jerr{};
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpeg_error_exit_cb;

    std::vector<uint8_t> out;
    std::vector<uint8_t> row_rgb(static_cast<std::size_t>(surface.width) * 3U);

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif
    if (setjmp(jerr.jmp_buf) != 0) {
        jpeg_destroy_compress(&cinfo);
        return Error{ErrorCode::WorkerFailure, std::string("JPEG encode error: ") + jerr.msg};
    }
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    jpeg_create_compress(&cinfo);
    VectorDestMgr dest{};
    dest.out = &out;
    dest.pub.init_destination = vec_init_destination;
    dest.pub.empty_output_buffer = vec_empty_output_buffer;
    dest.pub.term_destination = vec_term_destination;
    cinfo.dest = reinterpret_cast<jpeg_destination_mgr*>(&dest);

    cinfo.image_width = static_cast<JDIMENSION>(surface.width);
    cinfo.image_height = static_cast<JDIMENSION>(surface.height);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, std::clamp(quality, 1, 100), TRUE);
    jpeg_start_compress(&cinfo, TRUE);

    while (cinfo.next_scanline < cinfo.image_height) {
        flatten_premul_to_white_rgb(surface, static_cast<int32_t>(cinfo.next_scanline), row_rgb);
        JSAMPROW row_ptr = row_rgb.data();
        jpeg_write_scanlines(&cinfo, &row_ptr, 1);
    }

    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    return out;
#else
    (void)surface;
    (void)quality;
    return Error{ErrorCode::Unsupported,
                 "JPEG support not compiled in (rebuild with libjpeg-turbo / OMEGA_HAS_JPEG)"};
#endif
}

Result<void> write_jpeg_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface, int quality) {
    auto encoded = encode_jpeg_rgba(surface, quality);
    if (!encoded) return encoded.error();
    return atomic_write_file(path, encoded.value());
}

Result<render::RenderSurface> decode_jpeg_rgba_bytes(std::span<const uint8_t> bytes) {
#ifdef OMEGA_HAS_JPEG
    if (bytes.size() < 3) {
        return Error{ErrorCode::ParseError, "JPEG buffer too small"};
    }
    jpeg_decompress_struct cinfo{};
    JpegErrorMgr jerr{};
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpeg_error_exit_cb;

    render::RenderSurface surface;
    std::vector<uint8_t> row_rgb;

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif
    if (setjmp(jerr.jmp_buf) != 0) {
        jpeg_destroy_decompress(&cinfo);
        return Error{ErrorCode::ParseError, std::string("JPEG decode error: ") + jerr.msg};
    }
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    jpeg_create_decompress(&cinfo);
    SpanSrcMgr src{};
    src.data = reinterpret_cast<const JOCTET*>(bytes.data());
    src.size = bytes.size();
    src.pub.init_source = span_init_source;
    src.pub.fill_input_buffer = span_fill_input_buffer;
    src.pub.skip_input_data = span_skip_input_data;
    src.pub.resync_to_restart = jpeg_resync_to_restart;
    src.pub.term_source = span_term_source;
    src.pub.next_input_byte = src.data;
    src.pub.bytes_in_buffer = src.size;
    cinfo.src = reinterpret_cast<jpeg_source_mgr*>(&src);

    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return Error{ErrorCode::ParseError, "Invalid JPEG header"};
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    const int32_t w = static_cast<int32_t>(cinfo.output_width);
    const int32_t h = static_cast<int32_t>(cinfo.output_height);
    if (w <= 0 || h <= 0) {
        jpeg_destroy_decompress(&cinfo);
        return Error{ErrorCode::ParseError, "Invalid JPEG dimensions"};
    }
    surface = render::RenderSurface(w, h);
    row_rgb.resize(static_cast<std::size_t>(w) * 3U);

    while (cinfo.output_scanline < cinfo.output_height) {
        const std::size_t y = static_cast<std::size_t>(cinfo.output_scanline);
        JSAMPROW row_ptr = row_rgb.data();
        jpeg_read_scanlines(&cinfo, &row_ptr, 1);
        const std::size_t dst_row = y * static_cast<std::size_t>(w) * 4U;
        for (int32_t x = 0; x < w; ++x) {
            const std::size_t si = static_cast<std::size_t>(x) * 3U;
            const std::size_t di = dst_row + static_cast<std::size_t>(x) * 4U;
            surface.rgba8[di + 0U] = row_rgb[si + 0U];
            surface.rgba8[di + 1U] = row_rgb[si + 1U];
            surface.rgba8[di + 2U] = row_rgb[si + 2U];
            surface.rgba8[di + 3U] = 255;
        }
    }

    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    return surface;
#else
    (void)bytes;
    return Error{ErrorCode::Unsupported,
                 "JPEG support not compiled in (rebuild with libjpeg-turbo / OMEGA_HAS_JPEG)"};
#endif
}

Result<render::RenderSurface> read_jpeg_rgba(const std::filesystem::path& path) {
    if (!has_jpeg_support()) {
        return Error{ErrorCode::Unsupported,
                     "JPEG support not compiled in (rebuild with libjpeg-turbo / OMEGA_HAS_JPEG)"};
    }
    auto raw = read_all_bytes(path);
    if (!raw) return raw.error();
    return decode_jpeg_rgba_bytes(raw.value());
}

Result<std::vector<uint8_t>> encode_webp_rgba(const render::RenderSurface& surface, int quality) {
#ifdef OMEGA_HAS_WEBP
    if (surface.width <= 0 || surface.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid surface dimensions for WebP encoding"};
    }
    const std::size_t expected =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height) * 4U;
    if (surface.rgba8.size() < expected) {
        return Error{ErrorCode::InvalidArgument, "Surface buffer too small for WebP encoding"};
    }
    std::vector<uint8_t> straight;
    unpremultiply_surface_rgba(surface, straight);

    uint8_t* webp_ptr = nullptr;
    const int stride = surface.width * 4;
    std::size_t webp_size = 0;
    if (quality >= 100) {
        webp_size = WebPEncodeLosslessRGBA(straight.data(), surface.width, surface.height, stride,
                                           &webp_ptr);
    } else {
        const float q = static_cast<float>(std::clamp(quality, 1, 99));
        webp_size = WebPEncodeRGBA(straight.data(), surface.width, surface.height, stride, q,
                                   &webp_ptr);
    }
    if (webp_size == 0 || !webp_ptr) {
        if (webp_ptr) WebPFree(webp_ptr);
        return Error{ErrorCode::WorkerFailure, "WebP encoding failed"};
    }
    std::vector<uint8_t> out(webp_ptr, webp_ptr + webp_size);
    WebPFree(webp_ptr);
    return out;
#else
    (void)surface;
    (void)quality;
    return Error{ErrorCode::Unsupported,
                 "WebP support not compiled in (rebuild with libwebp / OMEGA_HAS_WEBP)"};
#endif
}

Result<void> write_webp_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface, int quality) {
    auto encoded = encode_webp_rgba(surface, quality);
    if (!encoded) return encoded.error();
    return atomic_write_file(path, encoded.value());
}

Result<render::RenderSurface> decode_webp_rgba_bytes(std::span<const uint8_t> bytes) {
#ifdef OMEGA_HAS_WEBP
    if (bytes.size() < 12) {
        return Error{ErrorCode::ParseError, "WebP buffer too small"};
    }
    int w = 0;
    int h = 0;
    uint8_t* rgba = WebPDecodeRGBA(bytes.data(), bytes.size(), &w, &h);
    if (!rgba || w <= 0 || h <= 0) {
        if (rgba) WebPFree(rgba);
        return Error{ErrorCode::ParseError, "Invalid or corrupt WebP image"};
    }
    render::RenderSurface surface(w, h);
    const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = i * 4U;
        const uint32_t a = rgba[idx + 3U];
        surface.rgba8[idx + 0U] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[idx + 0U]) * a + 127U) / 255U);
        surface.rgba8[idx + 1U] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[idx + 1U]) * a + 127U) / 255U);
        surface.rgba8[idx + 2U] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[idx + 2U]) * a + 127U) / 255U);
        surface.rgba8[idx + 3U] = static_cast<uint8_t>(a);
    }
    WebPFree(rgba);
    return surface;
#else
    (void)bytes;
    return Error{ErrorCode::Unsupported,
                 "WebP support not compiled in (rebuild with libwebp / OMEGA_HAS_WEBP)"};
#endif
}

Result<render::RenderSurface> read_webp_rgba(const std::filesystem::path& path) {
    if (!has_webp_support()) {
        return Error{ErrorCode::Unsupported,
                     "WebP support not compiled in (rebuild with libwebp / OMEGA_HAS_WEBP)"};
    }
    auto raw = read_all_bytes(path);
    if (!raw) return raw.error();
    return decode_webp_rgba_bytes(raw.value());
}

} // namespace omega::formats
