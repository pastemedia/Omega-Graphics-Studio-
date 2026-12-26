// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/tiff_codec.hpp"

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

void put_ifd_entry(std::vector<uint8_t>& b, uint16_t tag, uint16_t type, uint32_t count,
                   uint32_t value_or_offset) {
    put_u16(b, tag);
    put_u16(b, type);
    put_u32(b, count);
    put_u32(b, value_or_offset);
}

uint16_t get_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(p[1] << 8U);
}

uint32_t get_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) | (static_cast<uint32_t>(p[3]) << 24U);
}
} // namespace

Result<void> write_tiff_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface, double dpi_x, double dpi_y) {
    if (surface.width <= 0 || surface.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Invalid surface dimensions for TIFF export"};
    }
    const uint32_t w = static_cast<uint32_t>(surface.width);
    const uint32_t h = static_cast<uint32_t>(surface.height);
    const uint32_t strip_bytes = w * h * 4U;

    // Layout: [Header: 8] [IFD: 2 + 12*12 + 4 = 150] [BitsPerSample: 8] [XRes: 8] [YRes: 8] [Pixels]
    constexpr uint32_t kIfdOffset = 8U;
    constexpr uint16_t kEntryCount = 12U;
    constexpr uint32_t kBpsOffset = kIfdOffset + 2U + kEntryCount * 12U + 4U;
    constexpr uint32_t kXResOffset = kBpsOffset + 8U;
    constexpr uint32_t kYResOffset = kXResOffset + 8U;
    constexpr uint32_t kPixelOffset = kYResOffset + 8U;

    std::vector<uint8_t> out;
    out.reserve(kPixelOffset + strip_bytes);

    // Little-endian TIFF header
    out.push_back('I');
    out.push_back('I');
    put_u16(out, 42U);
    put_u32(out, kIfdOffset);

    // IFD (tags sorted strictly ascending per TIFF 6.0 spec)
    put_u16(out, kEntryCount);
    put_ifd_entry(out, 256, 4, 1, w);             // ImageWidth (LONG)
    put_ifd_entry(out, 257, 4, 1, h);             // ImageLength (LONG)
    put_ifd_entry(out, 258, 3, 4, kBpsOffset);    // BitsPerSample (SHORT[4])
    put_ifd_entry(out, 259, 3, 1, 1);             // Compression = None
    put_ifd_entry(out, 262, 3, 1, 2);             // Photometric = RGB
    put_ifd_entry(out, 273, 4, 1, kPixelOffset);  // StripOffsets
    put_ifd_entry(out, 277, 3, 1, 4);             // SamplesPerPixel = 4
    put_ifd_entry(out, 278, 4, 1, h);             // RowsPerStrip = h
    put_ifd_entry(out, 279, 4, 1, strip_bytes);   // StripByteCounts
    put_ifd_entry(out, 282, 5, 1, kXResOffset);   // XResolution (RATIONAL)
    put_ifd_entry(out, 283, 5, 1, kYResOffset);   // YResolution (RATIONAL)
    put_ifd_entry(out, 296, 3, 1, 2);             // ResolutionUnit = Inch
    put_u32(out, 0U);                             // Next IFD offset = 0

    // BitsPerSample[4] = 8, 8, 8, 8
    put_u16(out, 8);
    put_u16(out, 8);
    put_u16(out, 8);
    put_u16(out, 8);

    // XResolution & YResolution (RATIONAL num/den)
    put_u32(out, static_cast<uint32_t>(std::max(1L, std::lround(dpi_x * 100.0))));
    put_u32(out, 100U);
    put_u32(out, static_cast<uint32_t>(std::max(1L, std::lround(dpi_y * 100.0))));
    put_u32(out, 100U);

    // Unpremultiplied RGBA8 pixels
    for (int32_t y = 0; y < surface.height; ++y) {
        for (int32_t x = 0; x < surface.width; ++x) {
            const doc::Rgba8 p = surface.get_pixel(x, y);
            uint8_t r = p.r, g = p.g, b = p.b, a = p.a;
            if (a > 0 && a < 255) {
                const float inv = 255.0f / static_cast<float>(a);
                r = static_cast<uint8_t>(std::clamp(std::lround(r * inv), 0L, 255L));
                g = static_cast<uint8_t>(std::clamp(std::lround(g * inv), 0L, 255L));
                b = static_cast<uint8_t>(std::clamp(std::lround(b * inv), 0L, 255L));
            }
            out.push_back(r);
            out.push_back(g);
            out.push_back(b);
            out.push_back(a);
        }
    }

    return atomic_write_file(path, out);
}

Result<render::RenderSurface> read_tiff_rgba(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open TIFF file: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz < 16) {
        return Error{ErrorCode::ParseError, "TIFF file too small"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<std::size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(data.data()), sz)) {
        return Error{ErrorCode::IoError, "Failed to read TIFF file"};
    }
    if (data[0] != 'I' || data[1] != 'I' || get_u16(data.data() + 2) != 42U) {
        return Error{ErrorCode::Unsupported, "Only little-endian baseline TIFF is supported"};
    }
    const uint32_t ifd_off = get_u32(data.data() + 4);
    if (static_cast<uint64_t>(ifd_off) + 2 > data.size()) {
        return Error{ErrorCode::ParseError, "TIFF IFD out of bounds"};
    }
    const uint16_t count = get_u16(data.data() + ifd_off);
    uint32_t w = 0, h = 0, strip_off = 0, strip_bytes = 0, spp = 0, comp = 1;
    std::size_t pos = static_cast<std::size_t>(ifd_off) + 2U;
    for (uint16_t i = 0; i < count; ++i) {
        if (pos + 12U > data.size()) {
            return Error{ErrorCode::ParseError, "Truncated TIFF IFD entry"};
        }
        const uint16_t tag = get_u16(data.data() + pos);
        const uint16_t type = get_u16(data.data() + pos + 2);
        const uint32_t val = (type == 3) ? get_u16(data.data() + pos + 8)
                                         : get_u32(data.data() + pos + 8);
        if (tag == 256) w = val;
        if (tag == 257) h = val;
        if (tag == 259) comp = val;
        if (tag == 273) strip_off = val;
        if (tag == 277) spp = val;
        if (tag == 279) strip_bytes = val;
        pos += 12U;
    }
    if (w == 0 || h == 0 || spp != 4 || comp != 1) {
        return Error{ErrorCode::Unsupported, "Only uncompressed RGBA8 TIFF is supported"};
    }
    const uint64_t expected = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4U;
    if (strip_bytes < expected || static_cast<uint64_t>(strip_off) + expected > data.size()) {
        return Error{ErrorCode::ParseError, "Truncated TIFF strip payload"};
    }
    render::RenderSurface surface(static_cast<int32_t>(w), static_cast<int32_t>(h));
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * static_cast<std::size_t>(h); ++i) {
        const std::size_t si = static_cast<std::size_t>(strip_off) + i * 4U;
        const uint32_t r = data[si + 0];
        const uint32_t g = data[si + 1];
        const uint32_t b = data[si + 2];
        const uint32_t a = data[si + 3];
        surface.rgba8[i * 4U + 0] = static_cast<uint8_t>((r * a + 127U) / 255U);
        surface.rgba8[i * 4U + 1] = static_cast<uint8_t>((g * a + 127U) / 255U);
        surface.rgba8[i * 4U + 2] = static_cast<uint8_t>((b * a + 127U) / 255U);
        surface.rgba8[i * 4U + 3] = static_cast<uint8_t>(a);
    }
    return surface;
}

} // namespace omega::formats
