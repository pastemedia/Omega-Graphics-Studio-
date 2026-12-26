// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/png_codec.hpp"

#include <png.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace omega::formats {

namespace {
struct MemWriteCtx {
    std::vector<uint8_t>* buf = nullptr;
};

void png_mem_write(png_structp png_ptr, png_bytep data, png_size_t length) {
    auto* ctx = static_cast<MemWriteCtx*>(png_get_io_ptr(png_ptr));
    ctx->buf->insert(ctx->buf->end(), data, data + length);
}

void png_mem_flush(png_structp) {}

void unpremultiply_row(const uint8_t* src, uint8_t* dst, int32_t width) {
    for (int32_t x = 0; x < width; ++x) {
        const std::size_t idx = static_cast<std::size_t>(x) * 4U;
        const uint8_t a = src[idx + 3];
        if (a == 0) {
            dst[idx + 0] = 0;
            dst[idx + 1] = 0;
            dst[idx + 2] = 0;
            dst[idx + 3] = 0;
        } else if (a == 255) {
            dst[idx + 0] = src[idx + 0];
            dst[idx + 1] = src[idx + 1];
            dst[idx + 2] = src[idx + 2];
            dst[idx + 3] = 255;
        } else {
            const float inv = 255.0f / static_cast<float>(a);
            dst[idx + 0] = static_cast<uint8_t>(std::clamp(std::lround(src[idx + 0] * inv), 0L, 255L));
            dst[idx + 1] = static_cast<uint8_t>(std::clamp(std::lround(src[idx + 1] * inv), 0L, 255L));
            dst[idx + 2] = static_cast<uint8_t>(std::clamp(std::lround(src[idx + 2] * inv), 0L, 255L));
            dst[idx + 3] = a;
        }
    }
}

void premultiply_row(uint8_t* row, int32_t width) {
    for (int32_t x = 0; x < width; ++x) {
        const std::size_t idx = static_cast<std::size_t>(x) * 4U;
        const uint32_t a = row[idx + 3];
        row[idx + 0] = static_cast<uint8_t>((static_cast<uint32_t>(row[idx + 0]) * a + 127U) / 255U);
        row[idx + 1] = static_cast<uint8_t>((static_cast<uint32_t>(row[idx + 1]) * a + 127U) / 255U);
        row[idx + 2] = static_cast<uint8_t>((static_cast<uint32_t>(row[idx + 2]) * a + 127U) / 255U);
    }
}
} // namespace

Result<std::vector<uint8_t>> encode_png_rgba(const render::RenderSurface& surface) {
    if (surface.width <= 0 || surface.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid surface dimensions for PNG encoding"};
    }
    const std::size_t expected =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height) * 4U;
    if (surface.rgba8.size() < expected) {
        return Error{ErrorCode::InvalidArgument, "Surface buffer too small for PNG encoding"};
    }

    png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png_ptr) {
        return Error{ErrorCode::WorkerFailure, "png_create_write_struct failed"};
    }
    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_write_struct(&png_ptr, nullptr);
        return Error{ErrorCode::WorkerFailure, "png_create_info_struct failed"};
    }
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif
    if (setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        return Error{ErrorCode::WorkerFailure, "libpng encoding error"};
    }
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    std::vector<uint8_t> out;
    MemWriteCtx ctx{&out};
    png_set_write_fn(png_ptr, &ctx, png_mem_write, png_mem_flush);
    png_set_IHDR(png_ptr, info_ptr, static_cast<png_uint_32>(surface.width),
                 static_cast<png_uint_32>(surface.height), 8, PNG_COLOR_TYPE_RGBA,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png_ptr, info_ptr);

    std::vector<uint8_t> row(static_cast<std::size_t>(surface.width) * 4U);
    for (int32_t y = 0; y < surface.height; ++y) {
        const uint8_t* src =
            surface.rgba8.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(surface.width) * 4U;
        unpremultiply_row(src, row.data(), surface.width);
        png_write_row(png_ptr, row.data());
    }
    png_write_end(png_ptr, info_ptr);
    png_destroy_write_struct(&png_ptr, &info_ptr);
    return out;
}

Result<void> write_png_rgba(const std::filesystem::path& path,
                            const render::RenderSurface& surface) {
    auto encoded = encode_png_rgba(surface);
    if (!encoded) {
        return encoded.error();
    }
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to open PNG output path: " + path_text(path)};
    }
    out.write(reinterpret_cast<const char*>(encoded.value().data()),
              static_cast<std::streamsize>(encoded.value().size()));
    out.flush();
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to write PNG output"};
    }
    return {};
}

Result<render::RenderSurface> read_png_rgba(const std::filesystem::path& path) {
#ifdef _WIN32
    FILE* fp = _wfopen(path.c_str(), L"rb");
#else
    FILE* fp = std::fopen(path.c_str(), "rb");
#endif
    if (!fp) {
        return Error{ErrorCode::IoError, "Failed to open PNG file: " + path_text(path)};
    }

    png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png_ptr) {
        std::fclose(fp);
        return Error{ErrorCode::WorkerFailure, "png_create_read_struct failed"};
    }
    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_read_struct(&png_ptr, nullptr, nullptr);
        std::fclose(fp);
        return Error{ErrorCode::WorkerFailure, "png_create_info_struct failed"};
    }
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif
    if (setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
        std::fclose(fp);
        return Error{ErrorCode::ParseError, "libpng decoding error"};
    }
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    png_init_io(png_ptr, fp);
    png_read_info(png_ptr, info_ptr);

    const png_uint_32 w = png_get_image_width(png_ptr, info_ptr);
    const png_uint_32 h = png_get_image_height(png_ptr, info_ptr);
    const png_byte color_type = png_get_color_type(png_ptr, info_ptr);
    const png_byte bit_depth = png_get_bit_depth(png_ptr, info_ptr);

    if (bit_depth == 16) png_set_strip_16(png_ptr);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png_ptr);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png_ptr);
    if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png_ptr);
    if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png_ptr);
    }
    png_read_update_info(png_ptr, info_ptr);

    render::RenderSurface surface(static_cast<int32_t>(w), static_cast<int32_t>(h));
    std::vector<png_bytep> row_ptrs(h);
    for (png_uint_32 y = 0; y < h; ++y) {
        row_ptrs[y] = surface.rgba8.data() + static_cast<std::size_t>(y) * w * 4U;
    }
    png_read_image(png_ptr, row_ptrs.data());
    for (png_uint_32 y = 0; y < h; ++y) {
        premultiply_row(row_ptrs[y], static_cast<int32_t>(w));
    }
    png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
    std::fclose(fp);
    return surface;
}

Result<render::RenderSurface> decode_png_rgba_bytes(std::span<const uint8_t> png_bytes) {
    if (png_bytes.size() < 8) {
        return Error{ErrorCode::ParseError, "PNG buffer too small"};
    }
    struct MemReadCtx {
        const uint8_t* data = nullptr;
        std::size_t size = 0;
        std::size_t offset = 0;
    };
    auto read_cb = [](png_structp p, png_bytep out, png_size_t len) {
        auto* ctx = static_cast<MemReadCtx*>(png_get_io_ptr(p));
        if (ctx->offset + len > ctx->size) {
            png_error(p, "Unexpected end of PNG memory buffer");
        }
        std::memcpy(out, ctx->data + ctx->offset, len);
        ctx->offset += len;
    };

    png_structp png_ptr = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png_ptr) {
        return Error{ErrorCode::WorkerFailure, "png_create_read_struct failed"};
    }
    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_read_struct(&png_ptr, nullptr, nullptr);
        return Error{ErrorCode::WorkerFailure, "png_create_info_struct failed"};
    }
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif
    if (setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
        return Error{ErrorCode::ParseError, "libpng memory decoding error"};
    }
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    MemReadCtx ctx{png_bytes.data(), png_bytes.size(), 0};
    png_set_read_fn(png_ptr, &ctx, read_cb);
    png_read_info(png_ptr, info_ptr);

    const png_uint_32 w = png_get_image_width(png_ptr, info_ptr);
    const png_uint_32 h = png_get_image_height(png_ptr, info_ptr);
    const png_byte color_type = png_get_color_type(png_ptr, info_ptr);
    const png_byte bit_depth = png_get_bit_depth(png_ptr, info_ptr);

    if (bit_depth == 16) png_set_strip_16(png_ptr);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png_ptr);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png_ptr);
    if (png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png_ptr);
    if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png_ptr);
    }
    png_read_update_info(png_ptr, info_ptr);

    render::RenderSurface surface(static_cast<int32_t>(w), static_cast<int32_t>(h));
    std::vector<png_bytep> row_ptrs(h);
    for (png_uint_32 y = 0; y < h; ++y) {
        row_ptrs[y] = surface.rgba8.data() + static_cast<std::size_t>(y) * w * 4U;
    }
    png_read_image(png_ptr, row_ptrs.data());
    for (png_uint_32 y = 0; y < h; ++y) {
        premultiply_row(row_ptrs[y], static_cast<int32_t>(w));
    }
    png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
    return surface;
}

} // namespace omega::formats
