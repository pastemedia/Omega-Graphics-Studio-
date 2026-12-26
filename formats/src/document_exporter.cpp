// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/color/color_manager.hpp"
#include "omega/formats/document_exporter.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/formats/bmp_codec.hpp"
#include "omega/formats/jpeg_webp_codec.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/ora_format.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/formats/tiff_codec.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/typography/text_layout.hpp"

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

void base64_png(std::ostream& os,const std::vector<uint8_t>& data){
    constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for(size_t i=0;i<data.size();i+=3){
        const auto remaining=data.size()-i;
        unsigned n=unsigned(data[i])<<16;
        if(remaining>1)n|=unsigned(data[i+1])<<8;
        if(remaining>2)n|=data[i+2];
        os<<alphabet[n>>18]<<alphabet[(n>>12)&63]
          <<(remaining>1?alphabet[(n>>6)&63]:'=')<<(remaining>2?alphabet[n&63]:'=');
    }
}

Result<void> svg_tiles(std::ostream& os,const doc::SparseTileBuffer& tiles){
    constexpr auto size=doc::TileData::kSize;
    render::RenderSurface surface(size,size);
    for(auto key:tiles.tile_keys()){
        auto tile=tiles.get_tile(key);
        if(!tile||tile->pixels.size()!=surface.rgba8.size())
            return Error{ErrorCode::InvalidArgument,"Invalid image tile"};
        surface.rgba8=tile->pixels;
        auto encoded=encode_png_rgba(surface);
        if(!encoded)return encoded.error();
        os<<"    <image x=\""<<int64_t(key.tx)*size<<"\" y=\""<<int64_t(key.ty)*size
          <<"\" width=\""<<size<<"\" height=\""<<size<<"\" xlink:href=\"data:image/png;base64,";
        base64_png(os,encoded.value());
        os<<"\"/>\n";
    }
    return {};
}

Result<void> write_svg_layer(std::ostringstream& os, const doc::Document& doc, const doc::Layer& layer,
                     typo::TextShaper& shaper, bool outline_text, std::size_t& grad_idx) {
    if (!layer.common.visible || layer.common.opacity <= 0.0f) {
        return {};
    }
    if(layer.common.extra_metadata.find("omega.photo.v1"))
        return Error{ErrorCode::Unsupported,"Live photo corrections require PNG or PDF export."};
    if(layer.raster_mask||layer.vector_mask||layer.common.clipping_base_id||layer.common.blend_mode!=doc::BlendMode::Normal)
        return Error{ErrorCode::Unsupported,"SVG cannot preserve masks, clipping or blend modes. Use PNG or PDF."};
    const Transform2d& t = layer.common.transform;
    os << "  <g opacity=\"" << layer.common.opacity << "\" transform=\"matrix(" << t.a << " "
       << t.c << " " << t.b << " " << t.d << " " << t.tx << " " << t.ty << ")\">\n";

    switch (layer.common.kind) {
    case doc::LayerKind::Group:
        for (const auto& cid : layer.group.child_ids) {
            if (const auto* child = doc.find_layer(cid)) {
                if(auto r=write_svg_layer(os, doc, *child, shaper, outline_text, grad_idx);!r)return r;
            }
        }
        break;
    case doc::LayerKind::Fill:
        os << "    <rect x=\"0\" y=\"0\" width=\"" << doc.pixel_dimensions.width << "\" height=\""
           << doc.pixel_dimensions.height << "\" fill=\"" << hex_rgb(layer.fill.solid_color) << "\" fill-opacity=\"" << layer.fill.solid_color.a
           << "\"/>\n";
        break;
    case doc::LayerKind::Vector:
    case doc::LayerKind::Shape:
        os << svg_path_fragment(layer.vector.paths,grad_idx);
        break;
    case doc::LayerKind::Text:
        if (outline_text || !layer.text.inks.empty() || layer.text.layout_mode!=doc::TextLayoutMode::Point ||
            layer.text.align!=doc::TextAlign::Left || layer.text.tracking_em!=0 ||
            layer.text.text_utf8.find('\n')!=std::string::npos) {
            auto laid = typo::TextLayoutEngine::layout_payload(layer.text,shaper,
                typo::FontFallbackChain::system_default());
            if (!laid) return laid.error();
            if(laid.value().has_overflow)return Error{ErrorCode::InvalidArgument,"Text overflows its frame."};
            {
                auto paths = typo::TextLayoutEngine::outlines(laid.value(),layer.text.fill_color,&layer.text);
                os << "    <g transform=\"translate(" << layer.text.origin_x << " " << layer.text.origin_y
                   << ")\">\n" << svg_path_fragment(paths,grad_idx) << "    </g>\n";
            }
        } else {
            os << "    <text x=\"" << layer.text.origin_x << "\" y=\"" << layer.text.origin_y
               << "\" font-size=\"" << layer.text.font_size_px << "\" fill=\""
               << hex_rgb(layer.text.fill_color) << "\" fill-opacity=\"" << layer.text.fill_color.a << "\">" << xml_escape(layer.text.text_utf8)
               << "</text>\n";
        }
        break;
    case doc::LayerKind::Raster:
        if(auto r=svg_tiles(os,layer.raster.tiles);!r)return r;
        break;
    case doc::LayerKind::SmartObject:
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::Reference:
        return Error{ErrorCode::Unsupported,"SVG cannot preserve smart objects, adjustments or references. Use PNG or PDF."};
    }

    os << "  </g>\n";
    return {};
}

} // namespace

Result<void> export_document(const doc::Document& doc, const std::filesystem::path& path,
                             const ExportOptions& options) {
    if (options.format == ExportFormat::Ogd) {
        return save_ogd(doc, path);
    }
    const auto source=color::ColorManager::profile_from_name(doc.icc_profile_name);
    if(source==color::ColorProfileId::DisplayP3||source==color::ColorProfileId::AdobeRgb1998||
       source==color::ColorProfileId::LinearSrgb){
        auto converted=doc.snapshot();
        auto r=color::ColorManager::convert_profile(converted,color::ColorProfileId::Srgb);
        if(!r)return r.error();
        return export_document(converted,path,options);
    }
    if (options.format == ExportFormat::Ora) {
        return export_ora(doc, path);
    }
    if (options.format == ExportFormat::Pdf || options.format == ExportFormat::PdfX1a) {
        prepress::PdfExportOptions popts;
        popts.output_profile = options.output_profile;
        if (options.format == ExportFormat::PdfX1a) popts.standard = prepress::PdfStandard::PdfX1a;
        auto r = prepress::PdfXWriter::export_pdf(doc, path, popts);
        if (!r) return r.error();
        return {};
    }

    if (options.format == ExportFormat::Svg) {
        typo::TextShaper shaper;
        std::ostringstream os;
        os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           << "<svg xmlns:xlink=\"http://www.w3.org/1999/xlink\" xmlns=\"http://www.w3.org/2000/svg\" width=\"" << doc.pixel_dimensions.width
           << "\" height=\"" << doc.pixel_dimensions.height << "\" viewBox=\"0 0 "
           << doc.pixel_dimensions.width << " " << doc.pixel_dimensions.height << "\">\n";
        std::size_t grad_idx=0;
        for (const auto& rid : doc.root_layer_ids) {
            if (const auto* layer = doc.find_layer(rid)) {
                if(auto r=write_svg_layer(os, doc, *layer, shaper, options.outline_text_in_svg, grad_idx);!r)return r;
            }
        }
        os << "</svg>\n";
        const auto sanitized = sanitize_svg(os.str());
        return atomic_write_file(
            path, std::span<const uint8_t>(
                      reinterpret_cast<const uint8_t*>(sanitized.sanitized_svg.data()),
                      sanitized.sanitized_svg.size()));
    }

    const int32_t w = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.width));
    const int32_t h = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.height));
    render::RenderSurface surface(w, h);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.intent = render::RenderIntent::HighQualityExport;
    const auto clear=options.format==ExportFormat::Png && options.transparent_png
        ? doc::ColorRgba{0,0,0,0} : doc::ColorRgba{1,1,1,1};
    if (auto r = comp.render(doc, req, backend, surface, shaper,clear); !r) {
        return r;
    }

    switch (options.format) {
    case ExportFormat::Png:
        return write_png_rgba(path, surface);
    case ExportFormat::Bmp:
        return write_bmp_rgba(path, surface);
    case ExportFormat::Tiff:
        return write_tiff_rgba(path, surface, doc.dpi_x, doc.dpi_y);
    case ExportFormat::Jpeg:
        return write_jpeg_rgba(path, surface, options.quality);
    case ExportFormat::Webp:
        return write_webp_rgba(path, surface, options.quality);
    default:
        return Error{ErrorCode::Unsupported, "Unsupported export format"};
    }
}

} // namespace omega::formats
