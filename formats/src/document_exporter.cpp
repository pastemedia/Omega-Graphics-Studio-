// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/formats/document_exporter.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/formats/bmp_codec.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/ora_format.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/formats/tiff_codec.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace omega::formats {

namespace {

std::string xml_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string hex_rgb(doc::ColorRgba c) {
    auto clamp_u8 = [](float v) {
        return static_cast<unsigned int>(std::clamp(static_cast<int>(v * 255.0f + 0.5f), 0, 255));
    };
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", clamp_u8(c.r), clamp_u8(c.g), clamp_u8(c.b));
    return std::string(buf);
}

void write_svg_layer(std::ostringstream& os, const doc::Document& doc, const doc::Layer& layer,
                     typo::TextShaper& shaper, bool outline_text) {
    if (!layer.common.visible || layer.common.opacity <= 0.0f) {
        return;
    }
    const Transform2d& t = layer.common.transform;
    os << "  <g opacity=\"" << layer.common.opacity << "\" transform=\"matrix(" << t.a << " "
       << t.c << " " << t.b << " " << t.d << " " << t.tx << " " << t.ty << ")\">\n";

    switch (layer.common.kind) {
    case doc::LayerKind::Group:
        for (const auto& cid : layer.group.child_ids) {
            if (const auto* child = doc.find_layer(cid)) {
                write_svg_layer(os, doc, *child, shaper, outline_text);
            }
        }
        break;
    case doc::LayerKind::Fill:
        os << "    <rect x=\"0\" y=\"0\" width=\"" << doc.pixel_dimensions.width << "\" height=\""
           << doc.pixel_dimensions.height << "\" fill=\"" << hex_rgb(layer.fill.solid_color)
           << "\"/>\n";
        break;
    case doc::LayerKind::Vector:
    case doc::LayerKind::Shape:
        for (const auto& vp : layer.vector.paths) {
            os << "    <path d=\"";
            for (std::size_t i = 0; i < vp.segments.size(); ++i) {
                if (i > 0) os << ' ';
                const auto& seg = vp.segments[i];
                switch (seg.cmd) {
                case doc::PathCmd::MoveTo:
                    os << "M " << seg.x1 << ' ' << seg.y1;
                    break;
                case doc::PathCmd::LineTo:
                    os << "L " << seg.x1 << ' ' << seg.y1;
                    break;
                case doc::PathCmd::CubicTo:
                    os << "C " << seg.x1 << ' ' << seg.y1 << ' ' << seg.x2 << ' ' << seg.y2 << ' '
                       << seg.x3 << ' ' << seg.y3;
                    break;
                case doc::PathCmd::Close:
                    os << 'Z';
                    break;
                }
            }
            os << '"';
            if (vp.fill) {
                os << " fill=\"" << hex_rgb(vp.fill->color) << '"';
            } else {
                os << " fill=\"none\"";
            }
            if (vp.stroke) {
                os << " stroke=\"" << hex_rgb(vp.stroke->color) << "\" stroke-width=\""
                   << vp.stroke->width << '"';
            }
            os << "/>\n";
        }
        break;
    case doc::LayerKind::Text:
        if (outline_text) {
            if (auto shaped = shaper.shape(layer.text.text_utf8, layer.text.font_path,
                                           layer.text.font_size_px, true)) {
                double pen_x = layer.text.origin_x;
                for (const auto& g : shaped.value().glyphs) {
                    if (!g.outline.segments.empty()) {
                        os << "    <g transform=\"translate(" << pen_x << " " << layer.text.origin_y
                           << ")\"><path d=\"";
                        for (std::size_t i = 0; i < g.outline.segments.size(); ++i) {
                            if (i > 0) os << ' ';
                            const auto& s = g.outline.segments[i];
                            if (s.cmd == doc::PathCmd::MoveTo) os << "M " << s.x1 << ' ' << s.y1;
                            else if (s.cmd == doc::PathCmd::LineTo) os << "L " << s.x1 << ' ' << s.y1;
                            else if (s.cmd == doc::PathCmd::CubicTo)
                                os << "C " << s.x1 << ' ' << s.y1 << ' ' << s.x2 << ' ' << s.y2
                                   << ' ' << s.x3 << ' ' << s.y3;
                            else os << 'Z';
                        }
                        os << "\" fill=\"" << hex_rgb(layer.text.fill_color) << "\"/></g>\n";
                    }
                    pen_x += static_cast<double>(g.x_advance);
                }
            }
        } else {
            os << "    <text x=\"" << layer.text.origin_x << "\" y=\"" << layer.text.origin_y
               << "\" font-size=\"" << layer.text.font_size_px << "\" fill=\""
               << hex_rgb(layer.text.fill_color) << "\">" << xml_escape(layer.text.text_utf8)
               << "</text>\n";
        }
        break;
    case doc::LayerKind::Raster:
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::SmartObject:
    case doc::LayerKind::Reference:
        break;
    }

    os << "  </g>\n";
}

} // namespace

Result<void> export_document(const doc::Document& doc, const std::filesystem::path& path,
                             const ExportOptions& options) {
    if (options.format == ExportFormat::Ogd) {
        return save_ogd(doc, path);
    }
    if (options.format == ExportFormat::Ora) {
        return export_ora(doc, path);
    }
    if (options.format == ExportFormat::Pdf) {
        auto r = prepress::PdfXWriter::export_pdf(doc, path);
        if (!r) return r.error();
        return {};
    }
    if (options.format == ExportFormat::PdfX1a) {
        prepress::PdfExportOptions popts;
        popts.standard = prepress::PdfStandard::PdfX1a;
        auto r = prepress::PdfXWriter::export_pdf(doc, path, popts);
        if (!r) return r.error();
        return {};
    }

    if (options.format == ExportFormat::Svg) {
        typo::TextShaper shaper;
        std::ostringstream os;
        os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << doc.pixel_dimensions.width
           << "\" height=\"" << doc.pixel_dimensions.height << "\" viewBox=\"0 0 "
           << doc.pixel_dimensions.width << " " << doc.pixel_dimensions.height << "\">\n";
        for (const auto& rid : doc.root_layer_ids) {
            if (const auto* layer = doc.find_layer(rid)) {
                write_svg_layer(os, doc, *layer, shaper, options.outline_text_in_svg);
            }
        }
        os << "</svg>\n";
        const auto sanitized = sanitize_svg(os.str());
        return atomic_write_file(
            path, std::span<const uint8_t>(
                      reinterpret_cast<const uint8_t*>(sanitized.sanitized_svg.data()),
                      sanitized.sanitized_svg.size()));
    }

    if (options.format == ExportFormat::Jpeg) {
#ifndef OMEGA_HAS_JPEG
        return Error{ErrorCode::Unsupported,
                     "JPEG export requires libjpeg (enable via vcpkg/apt in CI builds)"};
#else
        return Error{ErrorCode::Unsupported, "JPEG encoder wiring scheduled in codec follow-up"};
#endif
    }

    if (options.format == ExportFormat::Webp) {
#ifndef OMEGA_HAS_WEBP
        return Error{ErrorCode::Unsupported,
                     "WebP export requires libwebp (enable via vcpkg/apt in CI builds)"};
#else
        return Error{ErrorCode::Unsupported, "WebP encoder wiring scheduled in codec follow-up"};
#endif
    }

    const int32_t w = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.width));
    const int32_t h = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.height));
    render::RenderSurface surface(w, h);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.intent = render::RenderIntent::HighQualityExport;
    if (auto r = comp.render(doc, req, backend, surface, shaper); !r) {
        return r;
    }

    switch (options.format) {
    case ExportFormat::Png:
        return write_png_rgba(path, surface);
    case ExportFormat::Bmp:
        return write_bmp_rgba(path, surface);
    case ExportFormat::Tiff:
        return write_tiff_rgba(path, surface, doc.dpi_x, doc.dpi_y);
    default:
        return Error{ErrorCode::Unsupported, "Unsupported export format"};
    }
}

} // namespace omega::formats
