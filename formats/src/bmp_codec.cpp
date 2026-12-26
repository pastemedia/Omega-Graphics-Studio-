// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/bmp_codec.hpp"

#include "omega/formats/zip_container.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vector>

namespace omega::formats {

namespace {
void put_u16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
}

void put_u32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 24U) & 0xFFU));
}

void put_i32(std::vector<uint8_t>& b, int32_t v) {
    put_u32(b, static_cast<uint32_t>(v));
}

uint16_t get_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(p[1] << 8U);
}

uint32_t get_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) | (static_cast<uint32_t>(p[3]) << 24U);
}
} // namespace

Result<void> write_bmp_rgba(const std::filesystem::path& path,
                            const render::RenderSurface& surface) {
    if (surface.width <= 0 || surface.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid surface dimensions for BMP export"};
    }
    const uint32_t w = static_cast<uint32_t>(surface.width);
    const uint32_t h = static_cast<uint32_t>(surface.height);
    const uint32_t pixel_bytes = w * h * 4U;
    const uint32_t header_size = 14U + 40U;
    std::vector<uint8_t> out;
    out.reserve(header_size + pixel_bytes);

    // BITMAPFILEHEADER (14 bytes)
    out.push_back('B');
    out.push_back('M');
    put_u32(out, header_size + pixel_bytes);
    put_u16(out, 0);
    put_u16(out, 0);
    put_u32(out, header_size);

    // BITMAPINFOHEADER (40 bytes) — bottom-up 32-bit BGRA
    put_u32(out, 40U);
    put_i32(out, surface.width);
    put_i32(out, surface.height);
    put_u16(out, 1U);
    put_u16(out, 32U);
    put_u32(out, 0U); // BI_RGB
    put_u32(out, pixel_bytes);
    put_i32(out, 2835); // ~72 DPI
    put_i32(out, 2835);
    put_u32(out, 0U);
    put_u32(out, 0U);

    for (int32_t y = surface.height - 1; y >= 0; --y) {
        for (int32_t x = 0; x < surface.width; ++x) {
            const doc::Rgba8 p = surface.get_pixel(x, y);
            uint8_t r = p.r, g = p.g, b = p.b, a = p.a;
            if (a > 0 && a < 255) {
                const float inv = 255.0f / static_cast<float>(a);
                r = static_cast<uint8_t>(std::clamp(std::lround(r * inv), 0L, 255L));
                g = static_cast<uint8_t>(std::clamp(std::lround(g * inv), 0L, 255L));
                b = static_cast<uint8_t>(std::clamp(std::lround(b * inv), 0L, 255L));
            }
            out.push_back(b);
            out.push_back(g);
            out.push_back(r);
            out.push_back(a);
        }
    }

    return atomic_write_file(path, out);
}

Result<render::RenderSurface> read_bmp_rgba(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open BMP file: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz < 54) {
        return Error{ErrorCode::ParseError, "BMP file too small"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<std::size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(data.data()), sz)) {
        return Error{ErrorCode::IoError, "Failed to read BMP file"};
    }
    if (data[0] != 'B' || data[1] != 'M') {
        return Error{ErrorCode::ParseError, "Invalid BMP magic header"};
    }
    const uint32_t pixel_offset = get_u32(data.data() + 10);
    const int32_t w = static_cast<int32_t>(get_u32(data.data() + 18));
    const int32_t h_raw = static_cast<int32_t>(get_u32(data.data() + 22));
    const bool top_down = (h_raw < 0);
    const int32_t h = std::abs(h_raw);
    const uint16_t bpp = get_u16(data.data() + 28);
    if (w <= 0 || h <= 0 || bpp != 32) {
        return Error{ErrorCode::Unsupported, "Only positive-width 32-bit BGRA BMPs are supported"};
    }
    const uint64_t required = static_cast<uint64_t>(pixel_offset) +
                              static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4U;
    if (required > data.size()) {
        return Error{ErrorCode::ParseError, "Truncated BMP pixel payload"};
    }

    render::RenderSurface surface(w, h);
    for (int32_t row = 0; row < h; ++row) {
        const int32_t dst_y = top_down ? row : (h - 1 - row);
        for (int32_t x = 0; x < w; ++x) {
            const std::size_t src_idx =
                static_cast<std::size_t>(pixel_offset) +
                (static_cast<std::size_t>(row) * static_cast<std::size_t>(w) +
                 static_cast<std::size_t>(x)) *
                    4U;
            const uint32_t b = data[src_idx + 0];
            const uint32_t g = data[src_idx + 1];
            const uint32_t r = data[src_idx + 2];
            const uint32_t a = data[src_idx + 3];
            const std::size_t dst_idx =
                (static_cast<std::size_t>(dst_y) * static_cast<std::size_t>(w) +
                 static_cast<std::size_t>(x)) *
                4U;
            surface.rgba8[dst_idx + 0] = static_cast<uint8_t>((r * a + 127U) / 255U);
            surface.rgba8[dst_idx + 1] = static_cast<uint8_t>((g * a + 127U) / 255U);
            surface.rgba8[dst_idx + 2] = static_cast<uint8_t>((b * a + 127U) / 255U);
            surface.rgba8[dst_idx + 3] = static_cast<uint8_t>(a);
        }
    }
    return surface;
}

} // namespace omega::formats
