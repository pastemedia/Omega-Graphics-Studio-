// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/psd_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <unordered_map>
#include <vector>

namespace omega::formats {

namespace {

constexpr uint64_t kMaxPsdPixels = 64ULL * 1024ULL * 1024ULL;

struct Reader {
    std::span<const uint8_t> data;
    std::size_t pos = 0;

    [[nodiscard]] bool has(std::size_t n) const noexcept { return n <= data.size() - pos; }
    [[nodiscard]] bool seek(std::size_t abs_pos) noexcept {
        if (abs_pos > data.size()) return false;
        pos = abs_pos;
        return true;
    }

    bool read_u8(uint8_t& out) noexcept {
        if (!has(1)) return false;
        out = data[pos++];
        return true;
    }
    bool read_u16be(uint16_t& out) noexcept {
        if (!has(2)) return false;
        out = static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8U) |
                                    static_cast<uint16_t>(data[pos + 1]));
        pos += 2;
        return true;
    }
    bool read_i16be(int16_t& out) noexcept {
        uint16_t u = 0;
        if (!read_u16be(u)) return false;
        out = static_cast<int16_t>(u);
        return true;
    }
    bool read_u32be(uint32_t& out) noexcept {
        if (!has(4)) return false;
        out = (static_cast<uint32_t>(data[pos]) << 24U) |
              (static_cast<uint32_t>(data[pos + 1]) << 16U) |
              (static_cast<uint32_t>(data[pos + 2]) << 8U) | static_cast<uint32_t>(data[pos + 3]);
        pos += 4;
        return true;
    }
    bool read_i32be(int32_t& out) noexcept {
        uint32_t u = 0;
        if (!read_u32be(u)) return false;
        out = static_cast<int32_t>(u);
        return true;
    }
    bool read_fourcc(std::string& out) {
        if (!has(4)) return false;
        out.assign(reinterpret_cast<const char*>(data.data() + pos), 4);
        pos += 4;
        return true;
    }
    bool skip(std::size_t n) noexcept {
        if (!has(n)) return false;
        pos += n;
        return true;
    }
};

std::string utf16be_to_utf8(std::span<const uint8_t> bytes) {
    std::string out;
    auto append_cp = [&](uint32_t cp) {
        if (cp <= 0x7FU) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFU) {
            out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp <= 0xFFFFU) {
            out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp <= 0x10FFFFU) {
            out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        }
    };
    std::size_t i = 0;
    while (i + 1 < bytes.size()) {
        const uint16_t u1 = static_cast<uint16_t>((static_cast<uint16_t>(bytes[i]) << 8U) |
                                                  static_cast<uint16_t>(bytes[i + 1]));
        i += 2;
        if (u1 >= 0xD800U && u1 <= 0xDBFFU && i + 1 < bytes.size()) {
            const uint16_t u2 = static_cast<uint16_t>((static_cast<uint16_t>(bytes[i]) << 8U) |
                                                      static_cast<uint16_t>(bytes[i + 1]));
            if (u2 >= 0xDC00U && u2 <= 0xDFFFU) {
                i += 2;
                const uint32_t cp =
                    0x10000U + ((static_cast<uint32_t>(u1 - 0xD800U) << 10U) | (u2 - 0xDC00U));
                append_cp(cp);
                continue;
            }
        }
        append_cp(u1);
    }
    return out;
}

bool decode_packbits_row(Reader& r, std::size_t byte_count, std::size_t expected_len,
                         std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(expected_len);
    const std::size_t start = r.pos;
    if (!r.has(byte_count)) return false;
    const std::size_t end = start + byte_count;
    while (r.pos < end && out.size() < expected_len) {
        const int8_t n = static_cast<int8_t>(r.data[r.pos++]);
        if (n >= 0) {
            const std::size_t count = static_cast<std::size_t>(n) + 1U;
            if (r.pos + count > end || out.size() + count > expected_len) return false;
            out.insert(out.end(), r.data.data() + r.pos, r.data.data() + r.pos + count);
            r.pos += count;
        } else if (n != -128) {
            const std::size_t count = static_cast<std::size_t>(1 - static_cast<int>(n));
            if (r.pos >= end || out.size() + count > expected_len) return false;
            const uint8_t val = r.data[r.pos++];
            out.insert(out.end(), count, val);
        }
    }
    r.pos = end;
    return out.size() == expected_len;
}

bool decode_channel_plane(Reader& r, int32_t width, int32_t height, uint16_t bit_depth,
                          uint16_t compression, std::vector<uint8_t>& plane8) {
    if (width <= 0 || height <= 0) {
        plane8.clear();
        return true;
    }
    const std::size_t bpp = (bit_depth == 16) ? 2U : 1U;
    const std::size_t row_bytes = static_cast<std::size_t>(width) * bpp;
    const std::size_t total_bytes = row_bytes * static_cast<std::size_t>(height);
    plane8.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);

    if (compression == 0) {
        if (!r.has(total_bytes)) return false;
        for (std::size_t i = 0; i < plane8.size(); ++i) {
            plane8[i] = r.data[r.pos + i * bpp]; // MSB of 16-bit big-endian maps cleanly to 8-bit
        }
        r.pos += total_bytes;
        return true;
    }

    if (compression == 1) {
        std::vector<uint16_t> row_counts(static_cast<std::size_t>(height), 0);
        for (int32_t y = 0; y < height; ++y) {
            if (!r.read_u16be(row_counts[static_cast<std::size_t>(y)])) return false;
        }
        std::vector<uint8_t> decoded_row;
        for (int32_t y = 0; y < height; ++y) {
            if (!decode_packbits_row(r, row_counts[static_cast<std::size_t>(y)], row_bytes,
                                     decoded_row)) {
                return false;
            }
            uint8_t* dst = plane8.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width);
            for (int32_t x = 0; x < width; ++x) {
                dst[x] = decoded_row[static_cast<std::size_t>(x) * bpp];
            }
        }
        return true;
    }

    return false;
}

struct PsdLayerRecord {
    int32_t top = 0;
    int32_t left = 0;
    int32_t bottom = 0;
    int32_t right = 0;
    std::vector<std::pair<int16_t, uint32_t>> channels{};
    std::string blend_key{"norm"};
    uint8_t opacity = 255;
    uint8_t flags = 0;
    std::string name{};
    int32_t section_divider = 0; // 0=normal, 1/2=group open/closed, 3=bounding section divider
};

doc::BlendMode map_blend_mode(const std::string& key, const std::string& layer_name,
                              CompatibilityReport& report) {
    if (key == "norm" || key == "pass") return doc::BlendMode::Normal;
    if (key == "mul ") return doc::BlendMode::Multiply;
    if (key == "scrn") return doc::BlendMode::Screen;
    if (key == "over") return doc::BlendMode::Overlay;
    report.add("PSD_UNSUPPORTED_BLEND_MODE", CompatSeverity::Warning, layer_name,
               "Unsupported PSD blend mode '" + key + "'; mapped to Normal.");
    return doc::BlendMode::Normal;
}

doc::Rgba8 cmyk_bytes_to_srgb(uint8_t c_raw, uint8_t m_raw, uint8_t y_raw, uint8_t k_raw,
                              uint8_t a) noexcept {
    // PSD stores CMYK inverted (0=full ink, 255=no ink)
    const double r = (static_cast<double>(c_raw) / 255.0) * (static_cast<double>(k_raw) / 255.0);
    const double g = (static_cast<double>(m_raw) / 255.0) * (static_cast<double>(k_raw) / 255.0);
    const double b = (static_cast<double>(y_raw) / 255.0) * (static_cast<double>(k_raw) / 255.0);
    return doc::Rgba8{
        static_cast<uint8_t>(std::clamp(std::lround(r * 255.0), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(g * 255.0), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(b * 255.0), 0L, 255L)),
        a,
    };
}

} // namespace

Result<PsdImportResult> import_psd_bytes(std::span<const uint8_t> bytes, std::string title) {
    Reader r{bytes, 0};
    std::string sig;
    uint16_t version = 0, channels = 0, bit_depth = 0, color_mode = 0;
    uint32_t height = 0, width = 0;
    if (!r.read_fourcc(sig) || sig != "8BPS") {
        return Error{ErrorCode::ParseError, "Invalid PSD signature (expected 8BPS)"};
    }
    if (!r.read_u16be(version) || version != 1) {
        return Error{ErrorCode::Unsupported, "Only PSD v1 files are supported (PSB v2 unsupported)"};
    }
    if (!r.skip(6) || !r.read_u16be(channels) || !r.read_u32be(height) || !r.read_u32be(width) ||
        !r.read_u16be(bit_depth) || !r.read_u16be(color_mode)) {
        return Error{ErrorCode::ParseError, "Truncated PSD header"};
    }
    if (channels == 0 || channels > 56 || width == 0 || height == 0 || width > 30000 ||
        height > 30000) {
        return Error{ErrorCode::InvalidArgument, "PSD header dimensions or channel count out of bounds"};
    }
    if (static_cast<uint64_t>(width) * static_cast<uint64_t>(height) > kMaxPsdPixels) {
        return Error{ErrorCode::ResourceLimit, "PSD dimensions exceed 64M pixel safety limit"};
    }
    if (bit_depth != 8 && bit_depth != 16) {
        return Error{ErrorCode::Unsupported, "Unsupported PSD bit depth (expected 8 or 16)"};
    }
    if (color_mode != 1 && color_mode != 3 && color_mode != 4) {
        return Error{ErrorCode::Unsupported,
                     "Unsupported PSD color mode (expected Grayscale=1, RGB=3, or CMYK=4)"};
    }

    PsdImportResult result;
    result.report.source_format = "PSD";
    doc::Document& doc = result.document;
    doc.title = std::move(title);
    doc.pixel_dimensions = PixelSize{static_cast<int64_t>(width), static_cast<int64_t>(height)};
    doc.dpi_x = 72.0;
    doc.dpi_y = 72.0;
    doc.color_model = (color_mode == 1) ? doc::ColorModel::Grayscale : doc::ColorModel::Rgb;
    doc.bit_depth = doc::BitDepth::U8;
    doc.extra_metadata = JsonValue::make_object();

    if (bit_depth == 16) {
        result.report.add("PSD_DEPTH_DOWNCONVERTED", CompatSeverity::Warning, "",
                          "16-bit PSD channels down-converted to 8-bit.");
    }
    if (color_mode == 4) {
        result.report.add("PSD_COLOR_MODE_CONVERTED", CompatSeverity::Warning, "",
                          "CMYK PSD converted to sRGB working space for subset import.");
    }

    // Color Mode Data section
    uint32_t color_data_len = 0;
    if (!r.read_u32be(color_data_len) || !r.skip(color_data_len)) {
        return Error{ErrorCode::ParseError, "Truncated PSD color mode data section"};
    }

    // Image Resources section
    uint32_t res_len = 0;
    if (!r.read_u32be(res_len) || !r.has(res_len)) {
        return Error{ErrorCode::ParseError, "Truncated PSD image resources section"};
    }
    const std::size_t res_end = r.pos + res_len;
    while (r.pos + 12 <= res_end) {
        std::string rsig;
        uint16_t res_id = 0;
        uint8_t name_len = 0;
        if (!r.read_fourcc(rsig) || rsig != "8BIM" || !r.read_u16be(res_id) || !r.read_u8(name_len)) {
            break;
        }
        const std::size_t name_pad = ((static_cast<std::size_t>(name_len) + 1U) % 2U == 0) ? 0U : 1U;
        if (!r.skip(static_cast<std::size_t>(name_len) + name_pad)) break;
        uint32_t block_len = 0;
        if (!r.read_u32be(block_len) || !r.has(block_len)) break;
        const std::size_t block_start = r.pos;
        if (res_id == 0x03ED && block_len >= 12) {
            uint32_t hres_fixed = 0, vres_fixed = 0;
            uint16_t dummy = 0;
            if (r.read_u32be(hres_fixed) && r.read_u16be(dummy) && r.read_u16be(dummy) &&
                r.read_u32be(vres_fixed)) {
                const double hx = static_cast<double>(hres_fixed) / 65536.0;
                const double vy = static_cast<double>(vres_fixed) / 65536.0;
                if (hx >= 1.0 && vy >= 1.0) {
                    doc.dpi_x = hx;
                    doc.dpi_y = vy;
                }
            }
        } else if (res_id == 0x040F) {
            doc.extra_metadata["psd_has_icc_profile"] = true;
            result.report.add("PSD_ICC_PROFILE_DETECTED", CompatSeverity::Info, "",
                              "Embedded ICC profile resource (0x040F) recorded.");
        }
        const std::size_t pad = (block_len % 2U == 0) ? 0U : 1U;
        if (!r.seek(block_start + block_len + pad)) break;
    }
    (void)r.seek(res_end);
    doc.physical_size =
        PhysicalSize{static_cast<double>(width) / doc.dpi_x, static_cast<double>(height) / doc.dpi_y,
                     PhysicalUnit::Inches};

    // Layer and Mask Information section
    uint32_t layer_mask_len = 0;
    if (!r.read_u32be(layer_mask_len) || !r.has(layer_mask_len)) {
        return Error{ErrorCode::ParseError, "Truncated PSD layer and mask info section"};
    }
    const std::size_t layer_mask_end = r.pos + layer_mask_len;
    std::vector<PsdLayerRecord> records;

    if (layer_mask_len > 4) {
        uint32_t layer_info_len = 0;
        if (!r.read_u32be(layer_info_len) || !r.has(layer_info_len)) {
            return Error{ErrorCode::ParseError, "Truncated PSD layer info section"};
        }
        const std::size_t layer_info_end = r.pos + layer_info_len;
        if (layer_info_len >= 2) {
            int16_t raw_layer_count = 0;
            if (!r.read_i16be(raw_layer_count)) {
                return Error{ErrorCode::ParseError, "Truncated PSD layer count"};
            }
            const int32_t layer_count = std::abs(static_cast<int32_t>(raw_layer_count));
            records.reserve(static_cast<std::size_t>(layer_count));

            for (int32_t li = 0; li < layer_count; ++li) {
                PsdLayerRecord rec;
                uint16_t ch_count = 0;
                if (!r.read_i32be(rec.top) || !r.read_i32be(rec.left) ||
                    !r.read_i32be(rec.bottom) || !r.read_i32be(rec.right) ||
                    !r.read_u16be(ch_count)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD layer record"};
                }
                for (uint16_t ci = 0; ci < ch_count; ++ci) {
                    int16_t cid = 0;
                    uint32_t clen = 0;
                    if (!r.read_i16be(cid) || !r.read_u32be(clen)) {
                        return Error{ErrorCode::ParseError, "Truncated PSD channel info"};
                    }
                    rec.channels.emplace_back(cid, clen);
                }
                std::string bsig;
                uint8_t clipping = 0, filler = 0;
                uint32_t extra_len = 0;
                if (!r.read_fourcc(bsig) || bsig != "8BIM" || !r.read_fourcc(rec.blend_key) ||
                    !r.read_u8(rec.opacity) || !r.read_u8(clipping) || !r.read_u8(rec.flags) ||
                    !r.read_u8(filler) || !r.read_u32be(extra_len) || !r.has(extra_len)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD layer blend/extra header"};
                }
                const std::size_t extra_end = r.pos + extra_len;
                uint32_t mask_data_len = 0;
                if (!r.read_u32be(mask_data_len) || !r.skip(mask_data_len)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD layer mask data"};
                }
                uint32_t blending_ranges_len = 0;
                if (!r.read_u32be(blending_ranges_len) || !r.skip(blending_ranges_len)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD blending ranges"};
                }
                uint8_t pname_len = 0;
                if (!r.read_u8(pname_len) || !r.has(pname_len)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD layer name"};
                }
                rec.name.assign(reinterpret_cast<const char*>(r.data.data() + r.pos), pname_len);
                r.pos += pname_len;
                const std::size_t pname_total = static_cast<std::size_t>(pname_len) + 1U;
                const std::size_t pname_pad = (4U - (pname_total % 4U)) % 4U;
                if (!r.skip(pname_pad)) {
                    return Error{ErrorCode::ParseError, "Truncated PSD layer name padding"};
                }

                // Additional Layer Information blocks
                while (r.pos + 12 <= extra_end) {
                    std::string asig, akey;
                    uint32_t alen = 0;
                    if (!r.read_fourcc(asig) || (asig != "8BIM" && asig != "8B64") ||
                        !r.read_fourcc(akey) || !r.read_u32be(alen) || !r.has(alen)) {
                        break;
                    }
                    const std::size_t astart = r.pos;
                    if (akey == "luni" && alen >= 4) {
                        uint32_t chars = 0;
                        if (r.read_u32be(chars) && static_cast<std::size_t>(chars) * 2U <= alen - 4U) {
                            std::string uni = utf16be_to_utf8(
                                r.data.subspan(r.pos, static_cast<std::size_t>(chars) * 2U));
                            if (!uni.empty()) rec.name = std::move(uni);
                        }
                    } else if ((akey == "lsct" || akey == "lsdk") && alen >= 4) {
                        uint32_t div = 0;
                        if (r.read_u32be(div)) rec.section_divider = static_cast<int32_t>(div);
                    } else if (akey == "TySh") {
                        result.report.add("PSD_TEXT_RASTERIZED", CompatSeverity::Warning, rec.name,
                                          "PSD text layer imported as raster pixels.");
                    } else if (akey == "lfx2" || akey == "lrFX") {
                        result.report.add("PSD_EFFECTS_UNSUPPORTED", CompatSeverity::Warning,
                                          rec.name, "PSD layer effects (shadows/glows) skipped.");
                    } else if (akey == "SoLd" || akey == "PlLd") {
                        result.report.add("PSD_SMART_OBJECT_RASTERIZED", CompatSeverity::Warning,
                                          rec.name, "PSD smart object imported as raster pixels.");
                    } else if (akey == "brit" || akey == "levl" || akey == "curv" ||
                               akey == "hue2" || akey == "nvrt" || akey == "expA") {
                        result.report.add("PSD_ADJUSTMENT_APPROXIMATED", CompatSeverity::Warning,
                                          rec.name, "PSD adjustment layer metadata noted.");
                    }
                    const std::size_t apad = (alen % 2U == 0) ? 0U : 1U;
                    if (!r.seek(astart + alen + apad)) break;
                }
                (void)r.seek(extra_end);
                records.push_back(std::move(rec));
            }

            // Decode channel pixel data for each layer record and assemble group hierarchy.
            // PSD stores layers bottom-to-top; closing group divider (3) appears before children.
            std::vector<doc::Layer> built_layers;
            built_layers.reserve(records.size());
            for (const auto& rec : records) {
                const int32_t lw = std::max(0, rec.right - rec.left);
                const int32_t lh = std::max(0, rec.bottom - rec.top);
                std::unordered_map<int16_t, std::vector<uint8_t>> planes;
                for (const auto& [cid, clen] : rec.channels) {
                    const std::size_t ch_start = r.pos;
                    if (clen < 2 || !r.has(clen)) {
                        return Error{ErrorCode::ParseError, "Truncated PSD channel image data"};
                    }
                    uint16_t comp = 0;
                    if (!r.read_u16be(comp)) {
                        return Error{ErrorCode::ParseError, "Truncated PSD channel compression"};
                    }
                    if (cid >= -1 && cid <= 3 && lw > 0 && lh > 0) {
                        std::vector<uint8_t> plane;
                        if (decode_channel_plane(r, lw, lh, bit_depth, comp, plane)) {
                            planes.emplace(cid, std::move(plane));
                        }
                    }
                    (void)r.seek(ch_start + clen);
                }

                doc::Layer layer;
                layer.common.name = rec.name.empty() ? "Layer" : rec.name;
                layer.common.visible = (rec.flags & 0x02U) == 0;
                layer.common.opacity = static_cast<float>(rec.opacity) / 255.0f;
                layer.common.blend_mode = map_blend_mode(rec.blend_key, layer.common.name, result.report);

                if (rec.section_divider == 1 || rec.section_divider == 2) {
                    layer.common.kind = doc::LayerKind::Group;
                } else if (rec.section_divider == 3) {
                    // Bounding section divider (group end marker) — handled in hierarchy pass
                    layer.common.kind = doc::LayerKind::Group;
                    layer.common.extra_metadata["__psd_divider_end"] = true;
                } else {
                    layer.common.kind = doc::LayerKind::Raster;
                    if (lw > 0 && lh > 0) {
                        const auto* pa = planes.count(-1) ? &planes[-1] : nullptr;
                        const auto* p0 = planes.count(0) ? &planes[0] : nullptr;
                        const auto* p1 = planes.count(1) ? &planes[1] : nullptr;
                        const auto* p2 = planes.count(2) ? &planes[2] : nullptr;
                        const auto* p3 = planes.count(3) ? &planes[3] : nullptr;
                        for (int32_t y = 0; y < lh; ++y) {
                            for (int32_t x = 0; x < lw; ++x) {
                                const std::size_t idx =
                                    static_cast<std::size_t>(y) * static_cast<std::size_t>(lw) +
                                    static_cast<std::size_t>(x);
                                const uint8_t a = pa ? (*pa)[idx] : 255;
                                doc::Rgba8 px{0, 0, 0, a};
                                if (color_mode == 1) {
                                    const uint8_t g = p0 ? (*p0)[idx] : 0;
                                    px = {g, g, g, a};
                                } else if (color_mode == 4) {
                                    px = cmyk_bytes_to_srgb(p0 ? (*p0)[idx] : 255,
                                                            p1 ? (*p1)[idx] : 255,
                                                            p2 ? (*p2)[idx] : 255,
                                                            p3 ? (*p3)[idx] : 255, a);
                                } else {
                                    px = {p0 ? (*p0)[idx] : uint8_t{0}, p1 ? (*p1)[idx] : uint8_t{0},
                                          p2 ? (*p2)[idx] : uint8_t{0}, a};
                                }
                                // Store premultiplied RGBA8
                                const uint32_t au = px.a;
                                px.r = static_cast<uint8_t>((static_cast<uint32_t>(px.r) * au + 127U) / 255U);
                                px.g = static_cast<uint8_t>((static_cast<uint32_t>(px.g) * au + 127U) / 255U);
                                px.b = static_cast<uint8_t>((static_cast<uint32_t>(px.b) * au + 127U) / 255U);
                                layer.raster.tiles.set_pixel(rec.left + x, rec.top + y, px);
                            }
                        }
                    }
                }
                built_layers.push_back(std::move(layer));
            }

            // Reconstruct nested groups walking top-to-bottom (reverse of PSD record order).
            std::vector<Uuid> group_stack;
            for (auto it = built_layers.rbegin(); it != built_layers.rend(); ++it) {
                doc::Layer& l = *it;
                if (l.common.extra_metadata.find("__psd_divider_end") != nullptr) {
                    if (!group_stack.empty()) group_stack.pop_back();
                    continue;
                }
                const Uuid id = l.common.id;
                const bool is_group = (l.common.kind == doc::LayerKind::Group);
                doc.layers.emplace(id, std::move(l));
                if (!group_stack.empty()) {
                    doc.layers[group_stack.back()].group.child_ids.push_back(id);
                } else {
                    doc.root_layer_ids.push_back(id);
                }
                if (is_group) {
                    group_stack.push_back(id);
                }
            }
            // Reverse root and group child lists so bottom-most layer renders first (Omega order).
            std::reverse(doc.root_layer_ids.begin(), doc.root_layer_ids.end());
            for (auto& [_, l] : doc.layers) {
                if (l.common.kind == doc::LayerKind::Group) {
                    std::reverse(l.group.child_ids.begin(), l.group.child_ids.end());
                }
            }
        }
        (void)layer_info_end;
    }

    (void)r.seek(layer_mask_end);

    // Fallback to Merged Image Data if no layers were stored.
    if (doc.layers.empty() && r.has(2)) {
        uint16_t comp = 0;
        if (r.read_u16be(comp) && (comp == 0 || comp == 1)) {
            const int32_t w = static_cast<int32_t>(width);
            const int32_t h = static_cast<int32_t>(height);
            std::vector<std::vector<uint8_t>> planes;
            const std::size_t need = (color_mode == 1) ? 1U : ((color_mode == 4) ? 4U : 3U);
            bool ok = true;
            if (comp == 0) {
                for (std::size_t c = 0; c < channels && ok; ++c) {
                    std::vector<uint8_t> pl;
                    ok = decode_channel_plane(r, w, h, bit_depth, 0, pl);
                    if (ok) planes.push_back(std::move(pl));
                }
            } else {
                const std::size_t total_rows = static_cast<std::size_t>(h) * static_cast<std::size_t>(channels);
                std::vector<uint16_t> rcounts(total_rows, 0);
                for (std::size_t i = 0; i < total_rows && ok; ++i) ok = r.read_u16be(rcounts[i]);
                const std::size_t bpp = (bit_depth == 16) ? 2U : 1U;
                const std::size_t row_bytes = static_cast<std::size_t>(w) * bpp;
                std::vector<uint8_t> row;
                for (std::size_t c = 0; c < channels && ok; ++c) {
                    std::vector<uint8_t> pl(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
                    for (int32_t y = 0; y < h && ok; ++y) {
                        ok = decode_packbits_row(r, rcounts[c * static_cast<std::size_t>(h) + static_cast<std::size_t>(y)],
                                                 row_bytes, row);
                        if (ok) {
                            for (int32_t x = 0; x < w; ++x) {
                                pl[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                                   static_cast<std::size_t>(x)] = row[static_cast<std::size_t>(x) * bpp];
                            }
                        }
                    }
                    if (ok) planes.push_back(std::move(pl));
                }
            }
            if (ok && planes.size() >= need) {
                doc::Layer bg;
                bg.common.name = "Background";
                bg.common.kind = doc::LayerKind::Raster;
                for (int32_t y = 0; y < h; ++y) {
                    for (int32_t x = 0; x < w; ++x) {
                        const std::size_t idx =
                            static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                            static_cast<std::size_t>(x);
                        const uint8_t a = (planes.size() > need) ? planes[need][idx] : 255;
                        doc::Rgba8 px{0, 0, 0, a};
                        if (color_mode == 1) px = {planes[0][idx], planes[0][idx], planes[0][idx], a};
                        else if (color_mode == 4)
                            px = cmyk_bytes_to_srgb(planes[0][idx], planes[1][idx], planes[2][idx],
                                                    planes[3][idx], a);
                        else px = {planes[0][idx], planes[1][idx], planes[2][idx], a};
                        const uint32_t au = px.a;
                        px.r = static_cast<uint8_t>((static_cast<uint32_t>(px.r) * au + 127U) / 255U);
                        px.g = static_cast<uint8_t>((static_cast<uint32_t>(px.g) * au + 127U) / 255U);
                        px.b = static_cast<uint8_t>((static_cast<uint32_t>(px.b) * au + 127U) / 255U);
                        bg.raster.tiles.set_pixel(x, y, px);
                    }
                }
                const Uuid id = bg.common.id;
                doc.root_layer_ids.push_back(id);
                doc.layers.emplace(id, std::move(bg));
            }
        }
    }

    doc::Artboard ab;
    ab.name = "Canvas";
    ab.bounds = Rect2d{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
    doc.artboards.push_back(ab);
    return result;
}

Result<PsdImportResult> import_psd(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open PSD file: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return Error{ErrorCode::ParseError, "PSD file is empty"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(bytes.data()), sz);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to read PSD file bytes"};
    }
    return import_psd_bytes(bytes, path_text(path.stem()));
}

} // namespace omega::formats
