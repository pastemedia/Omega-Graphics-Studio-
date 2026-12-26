// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/color/color_manager.hpp"
#include "omega/prepress/pdf_writer.hpp"

#include "press_profile.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/compositor/adjustments.hpp"
#include "omega/render/software_backend.hpp"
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
#include <ctime>
#include <map>

namespace omega::prepress {

namespace {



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

std::string xml_text(std::string_view value) {
    std::string out;
    for (char c : value) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

// Layers above the last composite-dependent operation stay editable vector paths.
bool needs_composite(const doc::Layer& layer, bool x1a) {
    using Kind = doc::LayerKind;
    const auto& c = layer.common;
    if (!c.visible || c.opacity <= 0) return false;
    if (c.opacity < 1 || c.blend_mode != doc::BlendMode::Normal || c.clipping_base_id ||
        layer.raster_mask || layer.vector_mask || c.kind == Kind::Adjustment ||
        c.kind == Kind::SmartObject) return true;
    if (c.kind == Kind::Raster) return x1a || c.extra_metadata.find("omega.photo.v1") || c.transform.b != 0 || c.transform.c != 0 ||
                                        c.transform.a < 0 || c.transform.d < 0;
    if (c.kind == Kind::Text) return layer.text.fill_color.a < 1;
    if (c.kind == Kind::Fill) return layer.fill.solid_color.a < 1;
    for (const auto& path : layer.vector.paths) {
        if(path.fill && path.fill->kind!=doc::PaintKind::Solid)return true;
        if ((path.fill && path.fill->color.a < 1) || (path.stroke && path.stroke->color.a < 1))
            return true;
    }
    return false;
}

std::string build_xmp_metadata(const std::string& title, PdfStandard std_kind, const std::tm& utc) {
    std::ostringstream x;
    x << "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
      << "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
      << " <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
      << "  <rdf:Description rdf:about=\"\"\n"
      << "   xmlns:dc=\"http://purl.org/dc/elements/1.1/\"\n"
      << "   xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\"\n"
      << "   xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\"\n"
      << "   xmlns:pdfxid=\"http://www.npes.org/pdfx/ns/id/\">\n"
      << "   <dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">" << xml_text(title)
      << "</rdf:li></rdf:Alt></dc:title>\n"
      << "   <pdf:Producer>Omega Graphics Studio</pdf:Producer>\n"
      << "   <pdf:Trapped>False</pdf:Trapped>\n"
      << "   <xmp:CreateDate>" << std::put_time(&utc,"%Y-%m-%dT%H:%M:%SZ") << "</xmp:CreateDate>\n"
      << "   <xmp:ModifyDate>" << std::put_time(&utc,"%Y-%m-%dT%H:%M:%SZ") << "</xmp:ModifyDate>\n"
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
        auto id = uuid_to_string(generate_uuid_v4());
        std::erase(id, '-');
        xr << "trailer\n<< /Size " << offsets.size() << " /Root " << catalog_id << " 0 R /Info "
           << info_id << " 0 R /ID [<" << id << "><" << id << ">] >>\nstartxref\n"
           << xref_offset << "\n%%EOF\n";
        const std::string xs = xr.str();
        buf.insert(buf.end(), xs.begin(), xs.end());
        return buf;
    }
};

void emit_vector_path(std::ostringstream& cs, const doc::VectorPath& vp,
                      const Transform2d& world_xform, const PageBoxesPt& boxes,
                      double dpi_x, double dpi_y, bool raw_pdf_coords,
                      const detail::PressProfile* press) {
    if (vp.segments.empty()) return;

    auto to_pdf = [&](double x, double y) -> std::pair<double, double> {
        if (raw_pdf_coords) return {x, y};
        const DocumentCoord d = world_xform.map_point(x, y);
        return {boxes.trim_box.x + px_to_pt(d.x, dpi_x),
                boxes.trim_box.bottom() - px_to_pt(d.y, dpi_y)};
    };

    cs << "q\n";
    if (vp.fill) {
        if (press) {
            const auto ck = press->convert(vp.fill->color);
            cs << fmt_num(ck.c) << " " << fmt_num(ck.m) << " " << fmt_num(ck.y) << " "
               << fmt_num(ck.k) << " k\n";
        } else {
            cs << fmt_num(vp.fill->color.r) << " " << fmt_num(vp.fill->color.g) << " "
               << fmt_num(vp.fill->color.b) << " rg\n";
        }
    }
    if (vp.stroke) {
        if (press) {
            const auto ck = press->convert(vp.stroke->color);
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

// A character is a shaped cluster. Its embedded program paints the existing
// outlines once, and its ToUnicode entry restores the logical source string.
class SharingFonts {
    struct Character { std::string unicode, width; int stream; };
    std::vector<Character> chars;
    std::map<std::pair<std::string,std::string>,size_t> codes;
    std::vector<int> refs;
    PdfObjBuilder& pdf;
    bool compress;
    int stream(const std::string& s) {
        return pdf.add_stream_object("",{reinterpret_cast<const uint8_t*>(s.data()),s.size()},compress);
    }
    static std::string hex(unsigned value, int digits) {
        std::ostringstream out;
        out << std::hex << std::setw(digits) << std::setfill('0') << value;
        return out.str();
    }
    static std::string unicode_hex(std::string_view text) {
        std::string out;
        for(auto cp:typo::decode_utf8(text)){
            auto u=cp.codepoint;
            if(u<=0xffff)out+=hex(u,4);
            else {u-=0x10000;out+=hex(0xd800+(u>>10),4)+hex(0xdc00+(u&1023),4);}
        }
        return out;
    }
    void flush() {
        if(chars.empty())return;
        std::ostringstream map, widths, names, procs;
        map<<"/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
            "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
            "/CMapName /OmegaUnicode def\n/CMapType 2 def\n1 begincodespacerange\n"
            "<00> <ff>\nendcodespacerange\n"<<chars.size()<<" beginbfchar\n";
        unsigned code=0;
        for(auto& ch:chars){
            ++code;
            map<<"<"<<hex(code,2)<<"> <"<<ch.unicode<<">\n";
            widths<<ch.width<<" ";
            names<<"/g"<<code<<" ";
            procs<<"/g"<<code<<" "<<ch.stream<<" 0 R ";
        }
        map<<"endbfchar\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
        std::ostringstream font;
        font<<"<< /Type /Font /Subtype /Type3 /FontBBox [-3000 -3000 6000 4000] "
              "/FontMatrix [0.001 0 0 0.001 0 0] /FirstChar 1 /LastChar "<<code
            <<" /Widths ["<<widths.str()<<"] /Encoding << /Type /Encoding /Differences [1 "
            <<names.str()<<"] >> /CharProcs << "<<procs.str()<<">> /Resources << >> /ToUnicode "
            <<stream(map.str())<<" 0 R >>";
        refs.push_back(pdf.add_object(font.str()));
        chars.clear();
        codes.clear();
    }
public:
    SharingFonts(PdfObjBuilder& p,bool c):pdf(p),compress(c){}
    size_t resources(std::ostringstream& out) {
        flush();
        if(!refs.empty()){
            out<<"/Font << ";
            for(size_t i=0;i<refs.size();++i)out<<"/OS"<<i<<" "<<refs[i]<<" 0 R ";
            out<<">> ";
        }
        return refs.size();
    }
    void emit_text(std::ostringstream& cs,const doc::Layer& layer,
                   const std::vector<typo::PositionedGlyph>& glyphs,Transform2d base,
                   const PageBoxesPt& boxes,double dx,double dy) {
        const auto& text=layer.text.text_utf8;
        const double em=layer.text.font_size_px;
        const double scale=1000.0/em;
        const double sx=72.0/dx,sy=72.0/dy;
        for(size_t i=0,j=0;i<glyphs.size();i=j){
            const auto& first=glyphs[i];
            double advance=0;
            for(j=i;j<glyphs.size()&&glyphs[j].byte_offset==first.byte_offset;++j)
                advance+=glyphs[j].glyph.x_advance;
            auto end=j<glyphs.size()?glyphs[j].byte_offset:text.size();
            auto source=std::string_view(text).substr(first.byte_offset,end-first.byte_offset);
            source=source.substr(0,source.find_first_of("\r\n"));
            auto unicode=unicode_hex(source);
            auto width=fmt_num(advance*scale);
            std::ostringstream program;
            program<<width<<" 0 d0\n";
            for(size_t k=i;k<j;++k){
                auto& g=glyphs[k];
                if(g.glyph.outline.segments.empty())continue;
                auto path=g.glyph.outline;
                path.fill=doc::FillStyle{layer.text.ink_at(g.byte_offset),doc::FillRule::NonZero};
                // Keep the Unicode cluster horizontal in the text matrix.
                // Rotate individual outlines around their actual path origins.
                auto local=Transform2d::translate(g.glyph.x_offset,-g.glyph.y_offset)
                               .compose(Transform2d::rotate(g.rotation_rad))
                               .compose(Transform2d::translate(g.x-first.x,g.y-first.y))
                               .compose(Transform2d::scale(scale,scale));
                emit_vector_path(program,path,local,PageBoxesPt{},72,72,false,nullptr);
            }
            auto key=std::make_pair(unicode,program.str());
            auto [it,fresh]=codes.emplace(key,chars.size()+1);
            if(fresh)chars.push_back({unicode,width,stream(key.second)});
            auto pos=base.map_point(first.x,first.y);
            cs<<"BT /OS"<<refs.size()<<" "<<fmt_num(em)<<" Tf "
              <<fmt_num(base.a*sx)<<" "<<fmt_num(-base.b*sy)<<" "
              <<fmt_num(-base.c*sx)<<" "<<fmt_num(base.d*sy)<<" "
              <<fmt_num(boxes.trim_box.x+sx*pos.x)<<" "<<fmt_num(boxes.trim_box.bottom()-sy*pos.y)
              <<" Tm <"<<hex(static_cast<unsigned>(it->second),2)<<"> Tj ET\n";
            if(chars.size()==100)flush();
        }
    }
};

} // namespace

Result<std::pair<std::vector<uint8_t>, PdfExportSummary>>
PdfXWriter::export_pdf_bytes(const doc::Document& doc, const PdfExportOptions& options) {
    const auto source=color::ColorManager::profile_from_name(doc.icc_profile_name);
    if(source==color::ColorProfileId::DisplayP3||source==color::ColorProfileId::AdobeRgb1998||
       source==color::ColorProfileId::LinearSrgb){
        auto converted=doc.snapshot();
        auto r=color::ColorManager::convert_profile(converted,color::ColorProfileId::Srgb);
        if(!r)return r.error();
        return export_pdf_bytes(converted,options);
    }
    if (doc.pixel_dimensions.width <= 0 || doc.pixel_dimensions.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Document pixel dimensions must be positive"};
    }

    if (auto valid = doc.validate_invariants(); !valid) return valid.error();
    const double dpi_x = doc.dpi_x > 0.0 ? doc.dpi_x : 72.0;
    const double dpi_y = doc.dpi_y > 0.0 ? doc.dpi_y : 72.0;
    const PageBoxesPt boxes = compute_page_boxes_pt(doc, options.bleed, options.safe, options.marks);

    const bool is_pdfx1a = (options.standard == PdfStandard::PdfX1a);
    const bool is_pdfx4 = (options.standard == PdfStandard::PdfX4);

    detail::PressProfile profile;
    std::vector<uint8_t> icc;
    const auto* press = (is_pdfx1a || is_pdfx4) ? &profile : nullptr;
    if (press) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(options.output_profile, ec))
            return Error{ErrorCode::InvalidArgument, "Select a CMYK printer ICC file"};
        std::ifstream in(options.output_profile, std::ios::binary | std::ios::ate);
        if (!in || in.tellg() < 132 || in.tellg() > static_cast<std::streamoff>(profile.max_size))
            return Error{ErrorCode::InvalidArgument, "Select a CMYK printer ICC file (up to 32 MiB)"};
        icc.resize(static_cast<size_t>(in.tellg()));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(icc.data()), static_cast<std::streamsize>(icc.size())) ||
            !profile.open(icc))
            return Error{ErrorCode::InvalidArgument, "Unusable CMYK output profile"};
    }

    PdfObjBuilder pdf;
    SharingFonts sharing(pdf,options.compress_streams);
    const std::string header =
        is_pdfx1a ? "%PDF-1.3\n%\xE2\xE3\xCF\xD3\n" : "%PDF-1.6\n%\xE2\xE3\xCF\xD3\n";
    pdf.buf.insert(pdf.buf.end(), header.begin(), header.end());

    PdfExportSummary summary;
    summary.boxes = boxes;

    std::ostringstream cs;
    std::vector<std::pair<std::string, int>> xobj_refs;
    bool incomplete_text=false;
    typo::TextShaper shaper;
    typo::FontFallbackChain fallback = typo::FontFallbackChain::system_default();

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
            if (press) {
                const auto ck = press->convert(layer.fill.solid_color);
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
                emit_vector_path(cs, vp, world_xform, boxes, dpi_x, dpi_y, false, press);
                ++summary.vector_paths_emitted;
            }
            return;
        }

        if (layer.common.kind == doc::LayerKind::Text) {
            if (layer.text.text_utf8.empty()) return;
            const std::string resolved_font =
                layer.text.font_path.empty() ? typo::TextShaper::find_default_system_font()
                                             : layer.text.font_path;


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
            const auto previousSearchable=summary.searchable_layers;
            if (!laid || laid.value().has_overflow) incomplete_text=true;
            if (laid) {
                const Transform2d text_base =
                    Transform2d::translate(layer.text.origin_x, layer.text.origin_y)
                        .compose(world_xform);
                const auto& glyphs=laid.value().glyphs;
                const bool searchable=!press && options.embed_fonts && !laid.value().has_overflow &&
                    layer.text.font_size_px>0 && !glyphs.empty() &&
                    std::is_sorted(glyphs.begin(),glyphs.end(),[](auto& a,auto& b){return a.byte_offset<b.byte_offset;}) &&
                    std::all_of(glyphs.begin(),glyphs.end(),[&](const auto& g){
                        return g.glyph.glyph_id && g.byte_offset<layer.text.text_utf8.size() &&
                               std::isfinite(g.rotation_rad);
                    });
                if(searchable){
                    sharing.emit_text(cs,layer,glyphs,text_base,boxes,dpi_x,dpi_y);
                    ++summary.searchable_layers;
                } else for (const auto& pg : glyphs) {
                    if (pg.glyph.glyph_id==0) incomplete_text=true;
                    if (pg.glyph.outline.segments.empty()) continue;
                    doc::VectorPath vp = pg.glyph.outline;
                    vp.fill = doc::FillStyle{layer.text.ink_at(pg.byte_offset), doc::FillRule::NonZero};
                    Transform2d gx = Transform2d::translate(pg.glyph.x_offset, -pg.glyph.y_offset);
                    if (std::abs(pg.rotation_rad) > 1e-6) {
                        gx = gx.compose(Transform2d::rotate(pg.rotation_rad));
                    }
                    gx = gx.compose(Transform2d::translate(pg.x, pg.y)).compose(text_base);
                    emit_vector_path(cs, vp, gx, boxes, dpi_x, dpi_y, false, press);
                    ++summary.vector_paths_emitted;
                }
            }
            if(!press&&options.embed_fonts&&summary.searchable_layers==previousSearchable)
                summary.unsearchable_text.push_back(layer.common.name+" (outline or incomplete layout)");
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
            {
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
                if (press) {
                    std::vector<uint8_t> cmyk(alpha.size() * 4U);
                    for (size_t offset = 0; offset < alpha.size(); offset += static_cast<size_t>(rw)) {
                        press->convert(rgb.data() + offset * 3, cmyk.data() + offset * 4, static_cast<uint32_t>(rw));
                    }
                    rgb = std::move(cmyk);
                }
                img_id = pdf.add_stream_object(
                    "/Type /XObject /Subtype /Image /Width " + std::to_string(rw) + " /Height " +
                        std::to_string(rh) + " /ColorSpace " + (press ? "/DeviceCMYK" : "/DeviceRGB") +
                        " /BitsPerComponent 8" + smask_ref,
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

    // PDF/X-1a must flatten transparency against the actual artwork below it.
    // The same compositing pass preserves masks and translucent vector paint in proofs.
    {
        auto flatten = [&](auto& self, const doc::Layer& layer) -> bool {
            if (needs_composite(layer, is_pdfx1a)) return true;
            if (layer.common.kind == doc::LayerKind::Group && layer.common.visible) {
                for (const auto& id : layer.group.child_ids) {
                    const auto* child = doc.find_layer(id);
                    if (child && self(self, *child)) return true;
                }
            }
            return false;
        };
        for (size_t i = 0; i < doc.root_layer_ids.size(); ++i) {
            const auto* layer = doc.find_layer(doc.root_layer_ids[i]);
            if (layer && flatten(flatten, *layer)) summary.flattened_root_layers = i + 1;
        }
    }
    const auto firstDirect=summary.flattened_root_layers;
    if (summary.flattened_root_layers) {
        const auto dims = doc.pixel_dimensions;
        if (dims.width > 100000000 / dims.height)
            return Error{ErrorCode::ResourceLimit, "Flattened proof exceeds 100 megapixels"};
        auto base = doc.snapshot();
        base.root_layer_ids.resize(summary.flattened_root_layers);
        // A pointwise, unmasked curve can be evaluated on opaque text inks
        // independently. Preserve stacking by lifting only the adjacent run.
        // Press output and explicitly outlined proofs retain full compositing.
        const auto& effect=base.layers.at(base.root_layer_ids.back());
        size_t boundary=base.root_layer_ids.size()-1;
        size_t first=boundary;
        if(!press&&options.embed_fonts&&effect.common.kind==doc::LayerKind::Adjustment&&
           effect.adjustment.filter_id=="curves"&&!effect.raster_mask&&!effect.vector_mask&&
           !effect.common.clipping_base_id&&effect.common.blend_mode==doc::BlendMode::Normal){
            while(first){
                const auto& l=base.layers.at(base.root_layer_ids[first-1]);
                if(l.common.kind!=doc::LayerKind::Text||!l.common.visible||needs_composite(l,false)||
                   l.common.opacity!=1||std::any_of(l.text.inks.begin(),l.text.inks.end(),
                       [](const auto& ink){return ink.color.a<1;}))break;
                --first;
            }
            base.root_layer_ids.erase(base.root_layer_ids.begin()+std::ptrdiff_t(first),
                                      base.root_layer_ids.begin()+std::ptrdiff_t(boundary));
        }
        if(!press&&options.embed_fonts){
            auto report=[&](auto& self,const doc::Layer& l)->void{
                if(!l.common.visible||l.common.opacity<=0)return;
                if(l.common.kind==doc::LayerKind::Text&&!l.text.text_utf8.empty())
                    summary.unsearchable_text.push_back(l.common.name+" (flattened)");
                if(l.common.kind==doc::LayerKind::Group)
                    for(auto id:l.group.child_ids)if(auto* child=base.find_layer(id))self(self,*child);
            };
            for(auto id:base.root_layer_ids)if(auto* l=base.find_layer(id))report(report,*l);
        }
        const auto width = static_cast<int32_t>(dims.width);
        const auto height = static_cast<int32_t>(dims.height);
        render::RenderSurface surface(width, height);
        render::SoftwareRenderBackend backend;
        render::ViewportRenderRequest request;
        request.intent = render::RenderIntent::HighQualityExport;
        compositor::TiledCompositor comp;
        if (auto result = comp.render(base, request, backend, surface, shaper); !result)
            return result.error();
        std::vector<uint8_t> row(static_cast<size_t>(width) * 3U);
        for (int32_t y = 0; y < height; ++y) {
            auto* pixels = surface.rgba8.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 4;
            for (size_t x = 0; x < static_cast<size_t>(width); ++x)
                std::copy_n(pixels + 4 * x, 3, row.data() + 3 * x);
            if (press) press->convert(row.data(), pixels, static_cast<uint32_t>(width));
            else std::copy(row.begin(),row.end(),surface.rgba8.data()+static_cast<size_t>(y)*row.size());
        }
        if (!press) surface.rgba8.resize(row.size()*static_cast<size_t>(height));
        const int image = pdf.add_stream_object(
            "/Type /XObject /Subtype /Image /Width " + std::to_string(width) + " /Height " +
            std::to_string(height) + " /ColorSpace " + (press ? "/DeviceCMYK" : "/DeviceRGB") + " /BitsPerComponent 8",
            surface.rgba8, options.compress_streams);
        xobj_refs.emplace_back("Im1", image);
        const auto& box = boxes.trim_box;
        cs << "q " << fmt_num(box.w) << " 0 0 " << fmt_num(box.h) << " " << fmt_num(box.x)
           << " " << fmt_num(box.y) << " cm /Im1 Do Q\n";
        ++summary.raster_images_emitted;
        if(first<boundary){
            summary.flattened_root_layers-=boundary-first;
            // Evaluate the same 8-bit LUT and opacity as the canvas once.
            render::RenderSurface ramp(256,1);
            for(size_t i=0;i<256;++i){
                std::fill_n(ramp.rgba8.data()+4*i,3,static_cast<uint8_t>(i));
                ramp.rgba8[4*i+3]=255;
            }
            compositor::apply_adjustment(ramp,effect.adjustment,effect.common.opacity);
            auto channel=[&](float x){
                return ramp.rgba8[4*size_t(std::lround(std::clamp(x,0.f,1.f)*255))]/255.f;
            };
            auto correct=[&](doc::ColorRgba& c){c.r=channel(c.r);c.g=channel(c.g);c.b=channel(c.b);};
            for(size_t i=first;i<boundary;++i){
                auto& layer=base.layers.at(doc.root_layer_ids[i]);
                correct(layer.text.fill_color);
                for(auto& ink:layer.text.inks)correct(ink.color);
                emit_layer(emit_layer,layer,Transform2d::identity());
            }
        }
    }
    for (size_t i = firstDirect; i < doc.root_layer_ids.size(); ++i) {
        if (const auto* layer = doc.find_layer(doc.root_layer_ids[i])) {
            emit_layer(emit_layer, *layer, Transform2d::identity());
        }
    }

    if (press && incomplete_text)
        return Error{ErrorCode::InvalidArgument, "PDF/X blocked by missing glyphs, layout failure or overset text"};

    // Print marks in PDF point coordinates outside TrimBox
    const auto marks = generate_print_marks_paths(boxes, options.marks);
    for (const auto& mp : marks) {
        emit_vector_path(cs, mp, Transform2d::identity(), boxes, dpi_x, dpi_y, true, press);
    }

    const std::string content_str = cs.str();
    const int content_id = pdf.add_stream_object(
        "",
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(content_str.data()),
                                 content_str.size()),
        options.compress_streams);

    std::ostringstream resources;
    resources << "<< ";
    summary.embedded_fonts=sharing.resources(resources);
    if (!xobj_refs.empty()) {
        resources << "/XObject << ";
        for (const auto& [name, id] : xobj_refs) {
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
    std::time_t now=std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc,&now);
#else
    gmtime_r(&now,&utc);
#endif
    const std::string xmp = build_xmp_metadata(doc_title, options.standard, utc);
    const int meta_id = pdf.add_stream_object(
        "/Type /Metadata /Subtype /XML",
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(xmp.data()), xmp.size()), false);

    std::ostringstream catalog;
    catalog << "<< /Type /Catalog /Pages " << actual_pages_id << " 0 R"
            << " /Metadata " << meta_id << " 0 R";
    if (press) {
        const int icc_id = pdf.add_stream_object("/N 4", icc, options.compress_streams);
        const auto name = pdf_escape_string(press->description());
        std::ostringstream oi;
        oi << "<< /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (Custom)"
           << " /OutputCondition (" << name << ") /Info (" << name << ")"
           << " /DestOutputProfile " << icc_id << " 0 R >>";
        catalog << " /OutputIntents [" << pdf.add_object(oi.str()) << " 0 R]";
    }
    catalog << " >>";
    const int catalog_id = pdf.add_object(catalog.str());

    std::ostringstream info;
    info << "<< /Title (" << pdf_escape_string(doc_title) << ")"
         << " /CreationDate (D:" << std::put_time(&utc,"%Y%m%d%H%M%SZ") << ")"
         << " /ModDate (D:" << std::put_time(&utc,"%Y%m%d%H%M%SZ") << ")"
         << " /Producer (Omega Graphics Studio)"
         << " /Creator (Omega Graphics Studio)"
         << " /Trapped /False";
    if (is_pdfx4) {
        info << " /GTS_PDFXVersion (PDF/X-4)";
    } else if (is_pdfx1a) {
        info << " /GTS_PDFXVersion (PDF/X-1:2001) /GTS_PDFXConformance (PDF/X-1a:2001)";
    }
    info << " >>";
    const int info_id = pdf.add_object(info.str());

    std::vector<uint8_t> bytes = pdf.finalize(catalog_id, info_id);
    if (press) {
        const auto check = validate_pdf_bytes(bytes);
        if (!check.valid) return Error{ErrorCode::IntegrityError, check.errors.at(0)};
    }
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
    tmp += ".tmp." + uuid_to_string(generate_uuid_v4());
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return Error{ErrorCode::IoError, "Failed to open PDF temp output: " + tmp.string()};
        }
        out.write(reinterpret_cast<const char*>(res.value().first.data()),
                  static_cast<std::streamsize>(res.value().first.size()));
        out.close();
        if (!out) {
            std::error_code ignore;
            std::filesystem::remove(tmp, ignore);
            return Error{ErrorCode::IoError, "Failed to write PDF output bytes"};
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::error_code ignore;
        std::filesystem::remove(tmp, ignore);
        return Error{ErrorCode::IoError, "Failed to rename temp PDF: " + ec.message()};
    }
    return res.value().second;
}

} // namespace omega::prepress
