// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/pdf_writer.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/typography/font_fallback.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/text_shaper.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace omega::prepress {

namespace {

constexpr std::size_t kMaxEmbeddedFontBytes = 2U * 1024U * 1024U;

std::vector<uint8_t> zlib_compress(std::span<const uint8_t> src) {
    uLongf dest_len = compressBound(static_cast<uLong>(src.size()));
    std::vector<uint8_t> out(dest_len);
    const int rc = compress2(out.data(), &dest_len, src.data(), static_cast<uLong>(src.size()),
                             Z_DEFAULT_COMPRESSION);
    if (rc != Z_OK) {
        return {};
    }
    out.resize(dest_len);
    return out;
}

std::vector<uint8_t> zlib_decompress(std::span<const uint8_t> src, std::size_t max_bytes = 64U * 1024U * 1024U) {
    std::vector<uint8_t> out;
    z_stream zs{};
    zs.next_in = const_cast<Bytef*>(src.data());
    zs.avail_in = static_cast<uInt>(src.size());
    if (inflateInit(&zs) != Z_OK) {
        return out;
    }
    std::array<uint8_t, 16384> buf{};
    int ret = Z_OK;
    while (ret == Z_OK) {
        zs.next_out = buf.data();
        zs.avail_out = static_cast<uInt>(buf.size());
        ret = inflate(&zs, 0);
        const std::size_t produced = buf.size() - static_cast<std::size_t>(zs.avail_out);
        if (out.size() + produced > max_bytes) {
            inflateEnd(&zs);
            return {};
        }
        out.insert(out.end(), buf.data(), buf.data() + produced);
    }
    inflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        return {};
    }
    return out;
}

std::string pdf_escape_string(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '(' || c == ')' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

std::string fmt_num(double v) {
    if (std::abs(v) < 1e-6) v = 0.0;
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return std::string(buf);
}

std::string fmt_box(const Rect2d& r) {
    return "[" + fmt_num(r.x) + " " + fmt_num(r.y) + " " + fmt_num(r.right()) + " " +
           fmt_num(r.bottom()) + "]";
}

std::vector<uint8_t> build_minimal_icc_profile(bool is_cmyk) {
    // Minimal structurally valid 128-byte ICC v2.4 header (zero external files needed).
    std::vector<uint8_t> icc(128, 0);
    // Size (big-endian)
    icc[3] = 128;
    // Preferred CMM: 'lcms'
    icc[4] = 'l'; icc[5] = 'c'; icc[6] = 'm'; icc[7] = 's';
    // Version 2.4.0.0
    icc[8] = 2; icc[9] = 0x40;
    // Device class: 'prtr' (output) or 'mntr' (display)
    const char* cls = is_cmyk ? "prtr" : "mntr";
    std::memcpy(icc.data() + 12, cls, 4);
    // Color space: 'CMYK' or 'RGB '
    const char* cs = is_cmyk ? "CMYK" : "RGB ";
    std::memcpy(icc.data() + 16, cs, 4);
    // PCS: 'XYZ '
    std::memcpy(icc.data() + 20, "XYZ ", 4);
    // Signature: 'acsp'
    std::memcpy(icc.data() + 36, "acsp", 4);
    // Illuminant D50 (0.9642, 1.0, 0.8249) in s15Fixed16Number
    auto put_u32be = [&](std::size_t off, uint32_t v) {
        icc[off] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
        icc[off + 1] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        icc[off + 2] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        icc[off + 3] = static_cast<uint8_t>(v & 0xFFU);
    };
    put_u32be(68, 0x0000F6D6U);
    put_u32be(72, 0x00010000U);
    put_u32be(76, 0x0000D32DU);
    // Tag count = 0
    put_u32be(128 - 4, 0);
    return icc;
}

std::string build_xmp_metadata(const std::string& title, PdfStandard std_kind) {
    std::ostringstream x;
    x << "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
      << "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
      << " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
      << "  <rdf:Description rdf:about=\"\"\n"
      << "   xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n"
      << "   xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"\n"
      << "   xmlns:pdfxid=\"http://www.npes.org/pdfx/ns/id/\">\n"
      << "   <dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">" << title
      << "</rdf:li></rdf:Alt></dc:title>\n"
      << "   <xmp:CreatorTool>Omega Graphics Studio</xmp:CreatorTool>\n";
    if (std_kind == PdfStandard::PdfX4) {
        x << "   <pdfxid:GTS_PDFXVersion>PDF/X-4</pdfxid:GTS_PDFXVersion>\n";
    } else if (std_kind == PdfStandard::PdfX1a) {
        x << "   <pdfxid:GTS_PDFXVersion>PDF/X-1a:2001</pdfxid:GTS_PDFXVersion>\n";
    }
    x << "  </rdf:Description>\n"
      << " </rdf:RDF>\n"
      << "</x:xmpmeta>\n"
      << "<?xpacket end=\"w\"?>\n";
    return x.str();
}

struct PdfObjBuilder {
    std::vector<uint8_t> buf{};
    std::vector<std::size_t> offsets{0}; // index 0 unused (free entry)

    int add_object(std::string_view body) {
        const int id = static_cast<int>(offsets.size());
        offsets.push_back(buf.size());
        const std::string header = std::to_string(id) + " 0 obj\n";
        buf.insert(buf.end(), header.begin(), header.end());
        buf.insert(buf.end(), body.begin(), body.end());
        const std::string footer = "\nendobj\n";
        buf.insert(buf.end(), footer.begin(), footer.end());
        return id;
    }

    int add_stream_object(const std::string& dict_entries, std::span<const uint8_t> raw,
                          bool compress) {
        std::vector<uint8_t> payload;
        std::string filter_entry;
        if (compress && !raw.empty()) {
            payload = zlib_compress(raw);
            if (!payload.empty()) {
                filter_entry = " /Filter /FlateDecode";
            }
        }
        if (payload.empty()) {
            payload.assign(raw.begin(), raw.end());
        }

        const int id = static_cast<int>(offsets.size());
        offsets.push_back(buf.size());
        std::ostringstream hdr;
        hdr << id << " 0 obj\n<< " << dict_entries << filter_entry << " /Length "
            << payload.size() << " >>\nstream\n";
        const std::string hs = hdr.str();
        buf.insert(buf.end(), hs.begin(), hs.end());
        buf.insert(buf.end(), payload.begin(), payload.end());
        const std::string ftr = "\nendstream\nendobj\n";
        buf.insert(buf.end(), ftr.begin(), ftr.end());
        return id;
    }

    std::vector<uint8_t> finalize(int catalog_id, int info_id) {
        const std::size_t xref_offset = buf.size();
        std::ostringstream xr;
        xr << "xref\n0 " << offsets.size() << "\n";
        xr << "0000000000 65535 f \n";
        for (std::size_t i = 1; i < offsets.size(); ++i) {
            char line[32];
            std::snprintf(line, sizeof(line), "%010zu 00000 n \n", offsets[i]);
            xr << line;
        }
        xr << "trailer\n<< /Size " << offsets.size() << " /Root " << catalog_id << " 0 R /Info "
           << info_id << " 0 R >>\nstartxref\n"
           << xref_offset << "\n%%EOF\n";
        const std::string xs = xr.str();
        buf.insert(buf.end(), xs.begin(), xs.end());
        return buf;
    }
};

void emit_vector_path(std::ostringstream& cs, const doc::VectorPath& vp,
                      const Transform2d& world_xform, const PageBoxesPt& boxes,
                      double dpi_x, double dpi_y, bool raw_pdf_coords = false,
                      bool cmyk_mode = false) {
    if (vp.segments.empty()) return;

    auto to_pdf = [&](double x, double y) -> std::pair<double, double> {
        if (raw_pdf_coords) return {x, y};
        const DocumentCoord d = world_xform.map_point(x, y);
        return {boxes.trim_box.x + px_to_pt(d.x, dpi_x),
                boxes.trim_box.bottom() - px_to_pt(d.y, dpi_y)};
    };

    cs << "q\n";
    if (vp.fill) {
        if (cmyk_mode) {
            const auto ck = color::ColorManager::rgb_to_cmyk(vp.fill->color);
            cs << fmt_num(ck.c) << " " << fmt_num(ck.m) << " " << fmt_num(ck.y) << " "
               << fmt_num(ck.k) << " k\n";
        } else {
            cs << fmt_num(vp.fill->color.r) << " " << fmt_num(vp.fill->color.g) << " "
               << fmt_num(vp.fill->color.b) << " rg\n";
        }
    }
    if (vp.stroke) {
        if (cmyk_mode) {
            const auto ck = color::ColorManager::rgb_to_cmyk(vp.stroke->color);
            cs << fmt_num(ck.c) << " " << fmt_num(ck.m) << " " << fmt_num(ck.y) << " "
               << fmt_num(ck.k) << " K\n";
        } else {
            cs << fmt_num(vp.stroke->color.r) << " " << fmt_num(vp.stroke->color.g) << " "
               << fmt_num(vp.stroke->color.b) << " RG\n";
        }
        const double sw_pt = raw_pdf_coords ? vp.stroke->width : px_to_pt(vp.stroke->width, dpi_x);
        cs << fmt_num(std::max(0.1, sw_pt)) << " w\n";
        const int cap = (vp.stroke->cap == doc::LineCap::Round)
                            ? 1
                            : (vp.stroke->cap == doc::LineCap::Square ? 2 : 0);
        const int join = (vp.stroke->join == doc::LineJoin::Round)
                             ? 1
                             : (vp.stroke->join == doc::LineJoin::Bevel ? 2 : 0);
        cs << cap << " J " << join << " j\n";
        if (!vp.stroke->dash_array.empty()) {
            cs << "[";
            for (std::size_t i = 0; i < vp.stroke->dash_array.size(); ++i) {
                if (i > 0) cs << " ";
                const double dv = raw_pdf_coords ? vp.stroke->dash_array[i]
                                                 : px_to_pt(vp.stroke->dash_array[i], dpi_x);
                cs << fmt_num(dv);
            }
            const double dof = raw_pdf_coords ? vp.stroke->dash_offset
                                              : px_to_pt(vp.stroke->dash_offset, dpi_x);
            cs << "] " << fmt_num(dof) << " d\n";
        }
    }

    for (const auto& s : vp.segments) {
        switch (s.cmd) {
        case doc::PathCmd::MoveTo: {
            const auto [x, y] = to_pdf(s.x1, s.y1);
            cs << fmt_num(x) << " " << fmt_num(y) << " m\n";
            break;
        }
        case doc::PathCmd::LineTo: {
            const auto [x, y] = to_pdf(s.x1, s.y1);
            cs << fmt_num(x) << " " << fmt_num(y) << " l\n";
            break;
        }
        case doc::PathCmd::CubicTo: {
            const auto [x1, y1] = to_pdf(s.x1, s.y1);
            const auto [x2, y2] = to_pdf(s.x2, s.y2);
            const auto [x3, y3] = to_pdf(s.x3, s.y3);
            cs << fmt_num(x1) << " " << fmt_num(y1) << " " << fmt_num(x2) << " " << fmt_num(y2)
               << " " << fmt_num(x3) << " " << fmt_num(y3) << " c\n";
            break;
        }
        case doc::PathCmd::Close:
            cs << "h\n";
            break;
        }
    }

    const bool eo = vp.fill && (vp.fill->rule == doc::FillRule::EvenOdd);
    if (vp.fill && vp.stroke) {
        cs << (eo ? "B*\n" : "B\n");
    } else if (vp.fill) {
        cs << (eo ? "f*\n" : "f\n");
    } else if (vp.stroke) {
        cs << "S\n";
    } else {
        cs << "n\n";
    }
    cs << "Q\n";
}

bool contains_bytes(std::string_view hay, std::string_view needle) noexcept {
    return hay.find(needle) != std::string_view::npos;
}

bool has_vector_ops(std::string_view stream) noexcept {
    return (contains_bytes(stream, " m\n") &&
            (contains_bytes(stream, " l\n") || contains_bytes(stream, " c\n"))) ||
           contains_bytes(stream, " re f\n");
}

} // namespace

Result<std::pair<std::vector<uint8_t>, PdfExportSummary>>
PdfXWriter::export_pdf_bytes(const doc::Document& doc, const PdfExportOptions& options) {
    if (doc.pixel_dimensions.width <= 0 || doc.pixel_dimensions.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Document pixel dimensions must be positive"};
    }

    const double dpi_x = doc.dpi_x > 0.0 ? doc.dpi_x : 72.0;
    const double dpi_y = doc.dpi_y > 0.0 ? doc.dpi_y : 72.0;
    const PageBoxesPt boxes = compute_page_boxes_pt(doc, options.bleed, options.safe, options.marks);

    const bool is_pdfx1a = (options.standard == PdfStandard::PdfX1a);
    const bool is_pdfx4 = (options.standard == PdfStandard::PdfX4);

    PdfObjBuilder pdf;
    const std::string header =
        is_pdfx1a ? "%PDF-1.3\n%\xE2\xE3\xCF\xD3\n" : "%PDF-1.6\n%\xE2\xE3\xCF\xD3\n";
    pdf.buf.insert(pdf.buf.end(), header.begin(), header.end());

    PdfExportSummary summary;
    summary.boxes = boxes;

    std::ostringstream cs;
    std::vector<std::pair<std::string, int>> xobj_refs;
    std::vector<std::pair<std::string, int>> font_refs;
    std::unordered_map<std::string, int> embedded_font_cache;
    typo::TextShaper shaper;
    typo::FontFallbackChain fallback = typo::FontFallbackChain::system_default();

    auto maybe_embed_font = [&](const std::string& font_path) -> int {
        if (!options.embed_fonts || font_path.empty()) return 0;
        if (auto it = embedded_font_cache.find(font_path); it != embedded_font_cache.end()) {
            return it->second;
        }
        std::ifstream in(font_path, std::ios::binary | std::ios::ate);
        if (!in) return 0;
        const auto sz = in.tellg();
        if (sz <= 0 || static_cast<std::size_t>(sz) > kMaxEmbeddedFontBytes) return 0;
        in.seekg(0, std::ios::beg);
        std::vector<uint8_t> fbytes(static_cast<std::size_t>(sz));
        in.read(reinterpret_cast<char*>(fbytes.data()), sz);
        if (!in) return 0;

        const std::string font_name = "OmegaFont" + std::to_string(font_refs.size() + 1);
        const int ff_id = pdf.add_stream_object(
            "/Length1 " + std::to_string(fbytes.size()), fbytes, options.compress_streams);
        std::ostringstream desc;
        desc << "<< /Type /FontDescriptor /FontName /" << font_name
             << " /Flags 32 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 800 "
                "/Descent -200 /CapHeight 700 /StemV 80 /FontFile2 "
             << ff_id << " 0 R >>";
        const int desc_id = pdf.add_object(desc.str());
        std::ostringstream fdict;
        fdict << "<< /Type /Font /Subtype /TrueType /BaseFont /" << font_name
              << " /Encoding /WinAnsiEncoding /FontDescriptor " << desc_id << " 0 R >>";
        const int font_id = pdf.add_object(fdict.str());
        const std::string rname = "F" + std::to_string(font_refs.size() + 1);
        font_refs.emplace_back(rname, font_id);
        embedded_font_cache.emplace(font_path, font_id);
        ++summary.embedded_fonts;
        return font_id;
    };

    auto emit_layer = [&](auto& self, const doc::Layer& layer,
                          const Transform2d& parent_xform) -> void {
        if (!layer.common.visible || layer.common.opacity <= 0.0f) return;
        const Transform2d world_xform = layer.common.transform.compose(parent_xform);

        if (layer.common.kind == doc::LayerKind::Group) {
            for (const Uuid& cid : layer.group.child_ids) {
                if (const auto* child = doc.find_layer(cid)) {
                    self(self, *child, world_xform);
                }
            }
            return;
        }

        if (layer.common.kind == doc::LayerKind::Fill) {
            cs << "q\n";
            if (is_pdfx1a) {
                const auto ck = color::ColorManager::rgb_to_cmyk(layer.fill.solid_color);
                cs << fmt_num(ck.c) << " " << fmt_num(ck.m) << " " << fmt_num(ck.y) << " "
                   << fmt_num(ck.k) << " k\n";
            } else {
                cs << fmt_num(layer.fill.solid_color.r) << " " << fmt_num(layer.fill.solid_color.g)
                   << " " << fmt_num(layer.fill.solid_color.b) << " rg\n";
            }
            cs << fmt_num(boxes.trim_box.x) << " " << fmt_num(boxes.trim_box.y) << " "
               << fmt_num(boxes.trim_box.w) << " " << fmt_num(boxes.trim_box.h) << " re f\nQ\n";
            ++summary.vector_paths_emitted;
            return;
        }

        if (layer.common.kind == doc::LayerKind::Vector ||
            layer.common.kind == doc::LayerKind::Shape) {
            for (const auto& vp : layer.vector.paths) {
                emit_vector_path(cs, vp, world_xform, boxes, dpi_x, dpi_y, false, is_pdfx1a);
                ++summary.vector_paths_emitted;
            }
            return;
        }

        if (layer.common.kind == doc::LayerKind::Text) {
            if (layer.text.text_utf8.empty()) return;
            const std::string resolved_font =
                layer.text.font_path.empty() ? typo::TextShaper::find_default_system_font()
                                             : layer.text.font_path;
            (void)maybe_embed_font(resolved_font);

            typo::CharacterStyle ch;
            ch.font_path = resolved_font;
            ch.font_size_px = layer.text.font_size_px;
            ch.tracking_em = layer.text.tracking_em;
            ch.leading_multiplier = layer.text.leading_multiplier;
            ch.fill_color = layer.text.fill_color;

            typo::ParagraphStyle para;
            para.align = layer.text.align;
            para.column_count = layer.text.column_count;
            para.column_gap_px = layer.text.column_gap_px;

            typo::FontFallbackChain fb = fallback;
            for (const auto& f : layer.text.fallback_fonts) fb.add_font(f);

            auto laid = typo::TextLayoutEngine::layout(
                layer.text.text_utf8, ch, para, layer.text.layout_mode, layer.text.frame_width,
                layer.text.frame_height, layer.text.guide_path ? &(*layer.text.guide_path) : nullptr,
                layer.text.path_start_offset, shaper, fb);
            if (laid) {
                const Transform2d text_base =
                    Transform2d::translate(layer.text.origin_x, layer.text.origin_y)
                        .compose(world_xform);
                for (const auto& pg : laid.value().glyphs) {
                    (void)maybe_embed_font(pg.font_path);
                    if (pg.glyph.outline.segments.empty()) continue;
                    doc::VectorPath vp = pg.glyph.outline;
                    vp.fill = doc::FillStyle{layer.text.fill_color, doc::FillRule::NonZero};
                    Transform2d gx = Transform2d::translate(pg.glyph.x_offset, -pg.glyph.y_offset);
                    if (std::abs(pg.rotation_rad) > 1e-6) {
                        gx = gx.compose(Transform2d::rotate(pg.rotation_rad));
                    }
                    gx = gx.compose(Transform2d::translate(pg.x, pg.y)).compose(text_base);
                    emit_vector_path(cs, vp, gx, boxes, dpi_x, dpi_y, false, is_pdfx1a);
                    ++summary.vector_paths_emitted;
                }
            }
            ++summary.text_layers_emitted;
            return;
        }

        if (layer.common.kind == doc::LayerKind::Raster) {
            const auto keys = layer.raster.tiles.tile_keys();
            if (keys.empty()) return;
            int32_t min_x = std::numeric_limits<int32_t>::max();
            int32_t min_y = std::numeric_limits<int32_t>::max();
            int32_t max_x = std::numeric_limits<int32_t>::min();
            int32_t max_y = std::numeric_limits<int32_t>::min();
            for (const auto& k : keys) {
                min_x = std::min(min_x, k.tx * doc::TileData::kSize);
                min_y = std::min(min_y, k.ty * doc::TileData::kSize);
                max_x = std::max(max_x, (k.tx + 1) * doc::TileData::kSize);
                max_y = std::max(max_y, (k.ty + 1) * doc::TileData::kSize);
            }
            min_x = std::max<int32_t>(0, min_x);
            min_y = std::max<int32_t>(0, min_y);
            max_x = std::min<int32_t>(static_cast<int32_t>(doc.pixel_dimensions.width), max_x);
            max_y = std::min<int32_t>(static_cast<int32_t>(doc.pixel_dimensions.height), max_y);
            const int32_t rw = max_x - min_x;
            const int32_t rh = max_y - min_y;
            if (rw <= 0 || rh <= 0) return;

            int img_id = 0;
            if (is_pdfx1a) {
                // PDF/X-1a requires flattened DeviceCMYK images with zero live transparency (/SMask).
                std::vector<uint8_t> cmyk(static_cast<std::size_t>(rw) * static_cast<std::size_t>(rh) * 4U, 0);
                for (int32_t y = 0; y < rh; ++y) {
                    for (int32_t x = 0; x < rw; ++x) {
                        const doc::Rgba8 p = layer.raster.tiles.get_pixel(min_x + x, min_y + y);
                        const std::size_t pi =
                            static_cast<std::size_t>(y) * static_cast<std::size_t>(rw) +
                            static_cast<std::size_t>(x);
                        // Flatten premultiplied pixel over opaque white
                        const float a = static_cast<float>(p.a) / 255.0f;
                        const doc::ColorRgba flat{
                            static_cast<float>(p.r) / 255.0f + (1.0f - a),
                            static_cast<float>(p.g) / 255.0f + (1.0f - a),
                            static_cast<float>(p.b) / 255.0f + (1.0f - a),
                            1.0f,
                        };
                        const auto ck = color::ColorManager::rgb_to_cmyk(flat);
                        cmyk[pi * 4U + 0] = static_cast<uint8_t>(std::clamp(std::lround(ck.c * 255.0), 0L, 255L));
                        cmyk[pi * 4U + 1] = static_cast<uint8_t>(std::clamp(std::lround(ck.m * 255.0), 0L, 255L));
                        cmyk[pi * 4U + 2] = static_cast<uint8_t>(std::clamp(std::lround(ck.y * 255.0), 0L, 255L));
                        cmyk[pi * 4U + 3] = static_cast<uint8_t>(std::clamp(std::lround(ck.k * 255.0), 0L, 255L));
                    }
                }
                img_id = pdf.add_stream_object(
                    "/Type /XObject /Subtype /Image /Width " + std::to_string(rw) + " /Height " +
                        std::to_string(rh) + " /ColorSpace /DeviceCMYK /BitsPerComponent 8",
                    cmyk, options.compress_streams);
            } else {
                std::vector<uint8_t> rgb(static_cast<std::size_t>(rw) * static_cast<std::size_t>(rh) * 3U, 0);
                std::vector<uint8_t> alpha(static_cast<std::size_t>(rw) * static_cast<std::size_t>(rh), 255);
                bool has_alpha = false;
                for (int32_t y = 0; y < rh; ++y) {
                    for (int32_t x = 0; x < rw; ++x) {
                        const doc::Rgba8 p = layer.raster.tiles.get_pixel(min_x + x, min_y + y);
                        const std::size_t pi =
                            static_cast<std::size_t>(y) * static_cast<std::size_t>(rw) +
                            static_cast<std::size_t>(x);
                        alpha[pi] = p.a;
                        if (p.a < 255) has_alpha = true;
                        if (p.a == 0) {
                            rgb[pi * 3U + 0] = 255;
                            rgb[pi * 3U + 1] = 255;
                            rgb[pi * 3U + 2] = 255;
                        } else if (p.a == 255) {
                            rgb[pi * 3U + 0] = p.r;
                            rgb[pi * 3U + 1] = p.g;
                            rgb[pi * 3U + 2] = p.b;
                        } else {
                            const float inv = 255.0f / static_cast<float>(p.a);
                            rgb[pi * 3U + 0] =
                                static_cast<uint8_t>(std::clamp(std::lround(p.r * inv), 0L, 255L));
                            rgb[pi * 3U + 1] =
                                static_cast<uint8_t>(std::clamp(std::lround(p.g * inv), 0L, 255L));
                            rgb[pi * 3U + 2] =
                                static_cast<uint8_t>(std::clamp(std::lround(p.b * inv), 0L, 255L));
                        }
                    }
                }

                std::string smask_ref;
                if (has_alpha) {
                    const int smask_id = pdf.add_stream_object(
                        "/Type /XObject /Subtype /Image /Width " + std::to_string(rw) + " /Height " +
                            std::to_string(rh) + " /ColorSpace /DeviceGray /BitsPerComponent 8",
                        alpha, options.compress_streams);
                    smask_ref = " /SMask " + std::to_string(smask_id) + " 0 R";
                }
                img_id = pdf.add_stream_object(
                    "/Type /XObject /Subtype /Image /Width " + std::to_string(rw) + " /Height " +
                        std::to_string(rh) + " /ColorSpace /DeviceRGB /BitsPerComponent 8" + smask_ref,
                    rgb, options.compress_streams);
            }
            const std::string rname = "Im" + std::to_string(xobj_refs.size() + 1);
            xobj_refs.emplace_back(rname, img_id);

            const DocumentCoord p0 = world_xform.map_point(min_x, min_y);
            const DocumentCoord p1 = world_xform.map_point(max_x, max_y);
            const double dx = boxes.trim_box.x + px_to_pt(std::min(p0.x, p1.x), dpi_x);
            const double dy = boxes.trim_box.bottom() - px_to_pt(std::max(p0.y, p1.y), dpi_y);
            const double dw = px_to_pt(std::abs(p1.x - p0.x), dpi_x);
            const double dh = px_to_pt(std::abs(p1.y - p0.y), dpi_y);
            cs << "q " << fmt_num(dw) << " 0 0 " << fmt_num(dh) << " " << fmt_num(dx) << " "
               << fmt_num(dy) << " cm /" << rname << " Do Q\n";
            ++summary.raster_images_emitted;
        }
    };

    for (const Uuid& rid : doc.root_layer_ids) {
        if (const auto* layer = doc.find_layer(rid)) {
            emit_layer(emit_layer, *layer, Transform2d::identity());
        }
    }

    // Print marks in PDF point coordinates outside TrimBox
    const auto marks = generate_print_marks_paths(boxes, options.marks);
    for (const auto& mp : marks) {
        emit_vector_path(cs, mp, Transform2d::identity(), boxes, dpi_x, dpi_y, true, is_pdfx1a);
    }

    const std::string content_str = cs.str();
    const int content_id = pdf.add_stream_object(
        "",
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(content_str.data()),
                                 content_str.size()),
        options.compress_streams);

    std::ostringstream resources;
    resources << "<< ";
    if (!xobj_refs.empty()) {
        resources << "/XObject << ";
        for (const auto& [name, id] : xobj_refs) {
            resources << "/" << name << " " << id << " 0 R ";
        }
        resources << ">> ";
    }
    if (!font_refs.empty()) {
        resources << "/Font << ";
        for (const auto& [name, id] : font_refs) {
            resources << "/" << name << " " << id << " 0 R ";
        }
        resources << ">> ";
    }
    resources << ">>";

    const int pages_id = static_cast<int>(pdf.offsets.size()) + 1;
    std::ostringstream page_dict;
    page_dict << "<< /Type /Page /Parent " << pages_id << " 0 R"
              << " /MediaBox " << fmt_box(boxes.media_box)
              << " /BleedBox " << fmt_box(boxes.bleed_box)
              << " /TrimBox " << fmt_box(boxes.trim_box)
              << " /Resources " << resources.str()
              << " /Contents " << content_id << " 0 R >>";
    const int page_id = pdf.add_object(page_dict.str());
    const int actual_pages_id =
        pdf.add_object("<< /Type /Pages /Kids [" + std::to_string(page_id) + " 0 R] /Count 1 >>");

    const std::string doc_title = options.title.empty() ? doc.title : options.title;
    const std::string xmp = build_xmp_metadata(doc_title, options.standard);
    const int meta_id = pdf.add_stream_object(
        "/Type /Metadata /Subtype /XML",
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(xmp.data()), xmp.size()), false);

    // OutputIntent ICC profile
    const bool is_cmyk_intent =
        is_pdfx1a ||
        options.output_intent_id.find("FOGRA") != std::string::npos ||
        options.output_intent_id.find("SWOP") != std::string::npos ||
        options.output_intent_id.find("CMYK") != std::string::npos;
    const auto icc = build_minimal_icc_profile(is_cmyk_intent);
    const int icc_id = pdf.add_stream_object(
        "/N " + std::string(is_cmyk_intent ? "4" : "3"), icc, options.compress_streams);

    std::ostringstream oi;
    oi << "<< /Type /OutputIntent /S /GTS_PDFX"
       << " /OutputConditionIdentifier (" << pdf_escape_string(options.output_intent_id) << ")"
       << " /OutputCondition (" << pdf_escape_string(options.output_condition) << ")"
       << " /RegistryName (http://www.color.org)"
       << " /Info (" << pdf_escape_string(options.output_condition) << ")"
       << " /DestOutputProfile " << icc_id << " 0 R >>";
    const int oi_id = pdf.add_object(oi.str());

    std::ostringstream catalog;
    catalog << "<< /Type /Catalog /Pages " << actual_pages_id << " 0 R"
            << " /Metadata " << meta_id << " 0 R"
            << " /OutputIntents [" << oi_id << " 0 R] >>";
    const int catalog_id = pdf.add_object(catalog.str());

    std::ostringstream info;
    info << "<< /Title (" << pdf_escape_string(doc_title) << ")"
         << " /Producer (Omega Graphics Studio)"
         << " /Creator (Omega Graphics Studio)"
         << " /Trapped /False";
    if (is_pdfx4) {
        info << " /GTS_PDFXVersion (PDF/X-4)";
    } else if (is_pdfx1a) {
        info << " /GTS_PDFXVersion (PDF/X-1a:2001) /GTS_PDFXConformance (PDF/X-1a:2001)";
    }
    info << " >>";
    const int info_id = pdf.add_object(info.str());

    std::vector<uint8_t> bytes = pdf.finalize(catalog_id, info_id);
    summary.bytes_written = bytes.size();
    return std::make_pair(std::move(bytes), summary);
}

Result<PdfExportSummary> PdfXWriter::export_pdf(const doc::Document& doc,
                                                const std::filesystem::path& path,
                                                const PdfExportOptions& options) {
    auto res = export_pdf_bytes(doc, options);
    if (!res) return res.error();

    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return Error{ErrorCode::IoError, "Failed to open PDF temp output: " + tmp.string()};
        }
        out.write(reinterpret_cast<const char*>(res.value().first.data()),
                  static_cast<std::streamsize>(res.value().first.size()));
        out.flush();
        if (!out) {
            return Error{ErrorCode::IoError, "Failed to write PDF output bytes"};
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        return Error{ErrorCode::IoError, "Failed to rename temp PDF: " + ec.message()};
    }
    return res.value().second;
}

PdfValidationReport PdfXWriter::validate_pdf_bytes(std::span<const uint8_t> pdf_bytes) {
    PdfValidationReport rep;
    const std::string_view text(reinterpret_cast<const char*>(pdf_bytes.data()), pdf_bytes.size());

    rep.has_pdf_header = text.starts_with("%PDF-1.");
    if (!rep.has_pdf_header) rep.errors.push_back("Missing %PDF-1.x header.");

    const std::size_t eof_pos = text.rfind("%%EOF");
    const std::size_t startxref_pos = text.rfind("startxref");
    rep.has_xref_and_eof = (eof_pos != std::string_view::npos && startxref_pos != std::string_view::npos &&
                            startxref_pos < eof_pos);
    if (!rep.has_xref_and_eof) rep.errors.push_back("Missing startxref or %%EOF.");

    // Verify xref offsets match actual "<id> 0 obj" locations
    if (rep.has_xref_and_eof) {
        const std::size_t num_start = startxref_pos + 9;
        const std::size_t xref_off =
            static_cast<std::size_t>(std::strtoull(std::string(text.substr(num_start, 24)).c_str(), nullptr, 10));
        if (xref_off < text.size() && text.substr(xref_off, 4) == "xref") {
            std::istringstream xs(std::string(text.substr(xref_off)));
            std::string kw;
            int first_id = 0;
            std::size_t count = 0;
            xs >> kw >> first_id >> count;
            bool all_ok = (count >= 2);
            for (std::size_t i = 0; i < count; ++i) {
                std::size_t off = 0;
                int gen = 0;
                std::string flag;
                if (!(xs >> off >> gen >> flag)) {
                    all_ok = false;
                    break;
                }
                if (flag == "n") {
                    ++rep.object_count;
                    const std::string expect = std::to_string(first_id + static_cast<int>(i)) + " 0 obj";
                    if (off + expect.size() > text.size() || text.substr(off, expect.size()) != expect) {
                        all_ok = false;
                        rep.errors.push_back("Bad xref offset for object " + expect);
                    }
                }
            }
            rep.xref_offsets_valid = all_ok;
        } else {
            rep.errors.push_back("startxref does not point to valid xref table.");
        }
    }

    rep.has_media_box = contains_bytes(text, "/MediaBox [");
    rep.has_bleed_box = contains_bytes(text, "/BleedBox [");
    rep.has_trim_box = contains_bytes(text, "/TrimBox [");
    if (!rep.has_media_box) rep.errors.push_back("Missing /MediaBox.");
    if (!rep.has_bleed_box) rep.errors.push_back("Missing /BleedBox.");
    if (!rep.has_trim_box) rep.errors.push_back("Missing /TrimBox.");

    rep.has_output_intent =
        contains_bytes(text, "/OutputIntents") && contains_bytes(text, "/GTS_PDFX");
    if (!rep.has_output_intent) rep.errors.push_back("Missing PDF/X /OutputIntents.");

    rep.has_xmp_pdfx4 = contains_bytes(text, "PDF/X-4");
    rep.has_pdfx1a = contains_bytes(text, "PDF/X-1a:2001");
    if (!rep.has_xmp_pdfx4 && !rep.has_pdfx1a) {
        rep.errors.push_back("Missing XMP PDF/X-4 or PDF/X-1a:2001 identifier.");
    }

    rep.has_cmyk_only = !contains_bytes(text, "/DeviceRGB") && !contains_bytes(text, "/SMask");
    if (rep.has_pdfx1a && !rep.has_cmyk_only) {
        rep.errors.push_back("PDF/X-1a must not contain DeviceRGB images or /SMask transparency.");
    }

    rep.has_fonts_or_outlines = contains_bytes(text, "/FontFile2");

    // Inspect raw & FlateDecode streams for vector path operators
    rep.has_preserved_vectors = has_vector_ops(text);
    if (!rep.has_preserved_vectors) {
        std::size_t scan = 0;
        while (scan < text.size()) {
            const std::size_t s_pos = text.find("stream\n", scan);
            if (s_pos == std::string_view::npos) break;
            const std::size_t data_start = s_pos + 7;
            const std::size_t e_pos = text.find("\nendstream", data_start);
            if (e_pos == std::string_view::npos) break;
            const std::string_view dict_window =
                text.substr(s_pos > 160 ? s_pos - 160 : 0, std::min<std::size_t>(s_pos, 160));
            if (contains_bytes(dict_window, "/FlateDecode") &&
                !contains_bytes(dict_window, "/Subtype /Image") &&
                !contains_bytes(dict_window, "/Length1")) {
                const auto dec = zlib_decompress(pdf_bytes.subspan(data_start, e_pos - data_start));
                const std::string_view dec_sv(reinterpret_cast<const char*>(dec.data()), dec.size());
                if (has_vector_ops(dec_sv)) {
                    rep.has_preserved_vectors = true;
                    break;
                }
            }
            scan = e_pos + 10;
        }
    }
    if (!rep.has_preserved_vectors) rep.errors.push_back("No preserved vector operators found.");
    if (!rep.has_fonts_or_outlines && rep.has_preserved_vectors) {
        rep.has_fonts_or_outlines = true; // outlined vector glyphs present
    }

    rep.valid = rep.has_pdf_header && rep.has_xref_and_eof && rep.xref_offsets_valid &&
                rep.has_media_box && rep.has_bleed_box && rep.has_trim_box &&
                rep.has_output_intent && (rep.has_xmp_pdfx4 || rep.has_pdfx1a) &&
                (!rep.has_pdfx1a || rep.has_cmyk_only) && rep.has_preserved_vectors &&
                rep.errors.empty();
    return rep;
}

} // namespace omega::prepress
