// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/ora_format.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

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

std::string xml_unescape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '&') {
            if (text.substr(i, 5) == "&amp;") { out.push_back('&'); i += 4; }
            else if (text.substr(i, 4) == "&lt;") { out.push_back('<'); i += 3; }
            else if (text.substr(i, 4) == "&gt;") { out.push_back('>'); i += 3; }
            else if (text.substr(i, 6) == "&quot;") { out.push_back('"'); i += 5; }
            else if (text.substr(i, 6) == "&apos;") { out.push_back('\''); i += 5; }
            else out.push_back(text[i]);
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::string composite_op_for_blend(doc::BlendMode m) noexcept {
    switch (m) {
    case doc::BlendMode::Normal: return "svg:src-over";
    case doc::BlendMode::Multiply: return "svg:multiply";
    case doc::BlendMode::Screen: return "svg:screen";
    case doc::BlendMode::Overlay: return "svg:overlay";
    }
    return "svg:src-over";
}

doc::BlendMode blend_for_composite_op(std::string_view op, const std::string& layer_name,
                                      CompatibilityReport& report) {
    if (op.empty() || op == "svg:src-over") return doc::BlendMode::Normal;
    if (op == "svg:multiply") return doc::BlendMode::Multiply;
    if (op == "svg:screen") return doc::BlendMode::Screen;
    if (op == "svg:overlay") return doc::BlendMode::Overlay;
    report.add("ORA_UNSUPPORTED_COMPOSITE_OP", CompatSeverity::Warning, layer_name,
               "Unsupported OpenRaster composite-op '" + std::string(op) + "'; mapped to Normal.");
    return doc::BlendMode::Normal;
}

std::vector<uint8_t> str_bytes(std::string_view s) {
    return std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(s.data()),
                                reinterpret_cast<const uint8_t*>(s.data() + s.size()));
}

render::RenderSurface downsample_thumbnail(const render::RenderSurface& src, int32_t max_dim) {
    if (src.width <= max_dim && src.height <= max_dim) {
        return src;
    }
    const double scale =
        std::min(static_cast<double>(max_dim) / static_cast<double>(src.width),
                 static_cast<double>(max_dim) / static_cast<double>(src.height));
    const int32_t tw = std::max(1, static_cast<int32_t>(std::lround(src.width * scale)));
    const int32_t th = std::max(1, static_cast<int32_t>(std::lround(src.height * scale)));
    render::RenderSurface dst(tw, th);
    for (int32_t y = 0; y < th; ++y) {
        const int32_t sy = std::clamp(static_cast<int32_t>(std::floor(y / scale)), 0, src.height - 1);
        for (int32_t x = 0; x < tw; ++x) {
            const int32_t sx = std::clamp(static_cast<int32_t>(std::floor(x / scale)), 0, src.width - 1);
            const std::size_t si =
                (static_cast<std::size_t>(sy) * static_cast<std::size_t>(src.width) +
                 static_cast<std::size_t>(sx)) *
                4U;
            const std::size_t di =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(tw) +
                 static_cast<std::size_t>(x)) *
                4U;
            dst.rgba8[di + 0] = src.rgba8[si + 0];
            dst.rgba8[di + 1] = src.rgba8[si + 1];
            dst.rgba8[di + 2] = src.rgba8[si + 2];
            dst.rgba8[di + 3] = src.rgba8[si + 3];
        }
    }
    return dst;
}

std::string get_xml_attr(std::string_view tag, std::string_view attr_name) {
    const std::string key = std::string(attr_name) + "=\"";
    std::size_t pos = tag.find(key);
    if (pos == std::string_view::npos) return {};
    pos += key.size();
    const std::size_t end = tag.find('"', pos);
    if (end == std::string_view::npos) return {};
    return xml_unescape(tag.substr(pos, end - pos));
}

void write_ora_layer(const doc::Document& doc, const doc::Layer& layer, int32_t doc_w, int32_t doc_h,
                     std::size_t& layer_counter,
                     std::map<std::string, std::vector<uint8_t>>& entries,
                     std::ostringstream& xml) {
    const std::string vis = layer.common.visible ? "visible" : "hidden";
    const std::string op = composite_op_for_blend(layer.common.blend_mode);
    if (layer.common.kind == doc::LayerKind::Group) {
        xml << "    <stack name=\"" << xml_escape(layer.common.name) << "\" opacity=\""
            << layer.common.opacity << "\" visibility=\"" << vis << "\" composite-op=\"" << op
            << "\">\n";
        // OpenRaster stores top-to-bottom order inside <stack>
        for (auto it = layer.group.child_ids.rbegin(); it != layer.group.child_ids.rend(); ++it) {
            if (const auto* child = doc.find_layer(*it)) {
                write_ora_layer(doc, *child, doc_w, doc_h, layer_counter, entries, xml);
            }
        }
        xml << "    </stack>\n";
        return;
    }

    // Rasterize this single layer cleanly into an isolated document surface
    doc::Document single;
    single.pixel_dimensions = PixelSize{doc_w, doc_h};
    single.dpi_x = doc.dpi_x;
    single.dpi_y = doc.dpi_y;
    doc::Layer copy = layer.snapshot();
    copy.common.visible = true;
    copy.common.opacity = 1.0f;
    copy.common.blend_mode = doc::BlendMode::Normal;
    const Uuid cid = copy.common.id;
    single.root_layer_ids.push_back(cid);
    single.layers.emplace(cid, std::move(copy));

    render::RenderSurface surf(doc_w, doc_h);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.intent = render::RenderIntent::HighQualityExport;
    (void)comp.render(single, req, backend, surf, shaper, {0.0f, 0.0f, 0.0f, 0.0f});

    auto encoded = encode_png_rgba(surf);
    if (!encoded) return;
    const std::string entry = "data/layer_" + std::to_string(++layer_counter) + ".png";
    entries[entry] = std::move(encoded.value());
    xml << "    <layer name=\"" << xml_escape(layer.common.name) << "\" src=\"" << entry
        << "\" x=\"0\" y=\"0\" opacity=\"" << layer.common.opacity << "\" visibility=\"" << vis
        << "\" composite-op=\"" << op << "\"/>\n";
}

} // namespace

Result<void> export_ora(const doc::Document& doc, const std::filesystem::path& path) {
    const int32_t doc_w = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.width));
    const int32_t doc_h = static_cast<int32_t>(std::max<int64_t>(1, doc.pixel_dimensions.height));

    std::map<std::string, std::vector<uint8_t>> entries;
    entries["mimetype"] = str_bytes("image/openraster");

    std::ostringstream xml;
    xml << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    xml << "<image version=\"0.0.3\" w=\"" << doc_w << "\" h=\"" << doc_h
        << "\" xres=\"" << static_cast<int>(std::lround(doc.dpi_x))
        << "\" yres=\"" << static_cast<int>(std::lround(doc.dpi_y)) << "\">\n";
    xml << "  <stack>\n";

    std::size_t counter = 0;
    for (auto it = doc.root_layer_ids.rbegin(); it != doc.root_layer_ids.rend(); ++it) {
        if (const auto* layer = doc.find_layer(*it)) {
            write_ora_layer(doc, *layer, doc_w, doc_h, counter, entries, xml);
        }
    }
    xml << "  </stack>\n</image>\n";
    entries["stack.xml"] = str_bytes(xml.str());

    // Composite mergedimage.png and thumbnail
    render::RenderSurface merged(doc_w, doc_h);
    render::SoftwareRenderBackend backend;
    typo::TextShaper shaper;
    compositor::TiledCompositor comp;
    render::ViewportRenderRequest req;
    req.intent = render::RenderIntent::HighQualityExport;
    if (auto r = comp.render(doc, req, backend, merged, shaper); !r) {
        return r;
    }
    if (auto png = encode_png_rgba(merged)) {
        entries["mergedimage.png"] = std::move(png.value());
    }
    const render::RenderSurface thumb = downsample_thumbnail(merged, 256);
    if (auto tpng = encode_png_rgba(thumb)) {
        entries["Thumbnails/thumbnail.png"] = std::move(tpng.value());
    }

    auto zip_bytes = build_zip_bytes(entries);
    if (!zip_bytes) {
        return zip_bytes.error();
    }
    return atomic_write_file(path, zip_bytes.value());
}

Result<OraImportResult> import_ora(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open ORA file: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return Error{ErrorCode::ParseError, "ORA file is empty"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> archive(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(archive.data()), sz);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to read ORA file bytes"};
    }

    auto extracted = extract_zip_bytes(archive);
    if (!extracted) {
        return extracted.error();
    }
    const auto& files = extracted.value();

    auto mime_it = files.find("mimetype");
    if (mime_it == files.end()) {
        return Error{ErrorCode::ParseError, "OpenRaster archive missing mimetype entry"};
    }
    const std::string mime(reinterpret_cast<const char*>(mime_it->second.data()),
                           mime_it->second.size());
    if (mime.find("image/openraster") == std::string::npos) {
        return Error{ErrorCode::ParseError, "Invalid OpenRaster mimetype: " + mime};
    }

    auto stack_it = files.find("stack.xml");
    if (stack_it == files.end()) {
        return Error{ErrorCode::ParseError, "OpenRaster archive missing stack.xml"};
    }
    const std::string xml(reinterpret_cast<const char*>(stack_it->second.data()),
                          stack_it->second.size());

    OraImportResult result;
    result.report.source_format = "ORA";
    doc::Document& doc = result.document;
    doc.title = path_text(path.stem());
    doc.pixel_dimensions = PixelSize{512, 512};
    doc.dpi_x = 72.0;
    doc.dpi_y = 72.0;

    // Simple token walk over XML tags in stack.xml
    std::vector<Uuid> stack_groups;
    bool skipped_root_stack = false;
    std::size_t pos = 0;
    while (pos < xml.size()) {
        const std::size_t lt = xml.find('<', pos);
        if (lt == std::string::npos) break;
        const std::size_t gt = xml.find('>', lt + 1);
        if (gt == std::string::npos) break;
        const std::string_view tag(xml.data() + lt, gt - lt + 1);
        pos = gt + 1;

        if (tag.starts_with("<image")) {
            const std::string ws = get_xml_attr(tag, "w");
            const std::string hs = get_xml_attr(tag, "h");
            const std::string xr = get_xml_attr(tag, "xres");
            const std::string yr = get_xml_attr(tag, "yres");
            if (!ws.empty() && !hs.empty()) {
                doc.pixel_dimensions =
                    PixelSize{std::max<int64_t>(1, std::stoll(ws)),
                              std::max<int64_t>(1, std::stoll(hs))};
            }
            if (!xr.empty()) doc.dpi_x = std::max(1.0, std::stod(xr));
            if (!yr.empty()) doc.dpi_y = std::max(1.0, std::stod(yr));
        } else if (tag.starts_with("<stack")) {
            if (!skipped_root_stack) {
                skipped_root_stack = true;
                continue;
            }
            if (tag.ends_with("/>")) continue;
            doc::Layer grp;
            grp.common.kind = doc::LayerKind::Group;
            grp.common.name = get_xml_attr(tag, "name");
            if (grp.common.name.empty()) grp.common.name = "Group";
            const std::string op_s = get_xml_attr(tag, "opacity");
            if (!op_s.empty()) grp.common.opacity = std::clamp(std::stof(op_s), 0.0f, 1.0f);
            grp.common.visible = (get_xml_attr(tag, "visibility") != "hidden");
            grp.common.blend_mode =
                blend_for_composite_op(get_xml_attr(tag, "composite-op"), grp.common.name,
                                       result.report);
            const Uuid id = grp.common.id;
            doc.layers.emplace(id, std::move(grp));
            if (!stack_groups.empty()) {
                doc.layers[stack_groups.back()].group.child_ids.push_back(id);
            } else {
                doc.root_layer_ids.push_back(id);
            }
            stack_groups.push_back(id);
        } else if (tag.starts_with("</stack")) {
            if (!stack_groups.empty()) {
                stack_groups.pop_back();
            }
        } else if (tag.starts_with("<layer")) {
            const std::string src = get_xml_attr(tag, "src");
            if (!is_safe_archive_path(src)) {
                return Error{ErrorCode::SecurityViolation, "Unsafe OpenRaster layer path: " + src};
            }
            auto png_it = files.find(src);
            if (png_it == files.end()) {
                result.report.add("ORA_MISSING_LAYER_PNG", CompatSeverity::Warning,
                                  get_xml_attr(tag, "name"), "Layer image missing: " + src);
                continue;
            }
            auto decoded = decode_png_rgba_bytes(png_it->second);
            if (!decoded) {
                result.report.add("ORA_BAD_LAYER_PNG", CompatSeverity::Warning,
                                  get_xml_attr(tag, "name"), "Failed to decode layer PNG: " + src);
                continue;
            }
            doc::Layer layer;
            layer.common.kind = doc::LayerKind::Raster;
            layer.common.name = get_xml_attr(tag, "name");
            if (layer.common.name.empty()) layer.common.name = "Layer";
            const std::string op_s = get_xml_attr(tag, "opacity");
            if (!op_s.empty()) layer.common.opacity = std::clamp(std::stof(op_s), 0.0f, 1.0f);
            layer.common.visible = (get_xml_attr(tag, "visibility") != "hidden");
            layer.common.blend_mode =
                blend_for_composite_op(get_xml_attr(tag, "composite-op"), layer.common.name,
                                       result.report);
            const std::string xs = get_xml_attr(tag, "x");
            const std::string ys = get_xml_attr(tag, "y");
            const int32_t ox = xs.empty() ? 0 : std::stoi(xs);
            const int32_t oy = ys.empty() ? 0 : std::stoi(ys);
            const auto& surf = decoded.value();
            for (int32_t y = 0; y < surf.height; ++y) {
                for (int32_t x = 0; x < surf.width; ++x) {
                    const doc::Rgba8 p = surf.get_pixel(x, y);
                    if (p.a > 0) {
                        layer.raster.tiles.set_pixel(ox + x, oy + y, p);
                    }
                }
            }
            const Uuid id = layer.common.id;
            doc.layers.emplace(id, std::move(layer));
            if (!stack_groups.empty()) {
                doc.layers[stack_groups.back()].group.child_ids.push_back(id);
            } else {
                doc.root_layer_ids.push_back(id);
            }
        }
    }

    // Reverse from OpenRaster top-to-bottom order to Omega bottom-to-top rendering order.
    std::reverse(doc.root_layer_ids.begin(), doc.root_layer_ids.end());
    for (auto& [_, l] : doc.layers) {
        if (l.common.kind == doc::LayerKind::Group) {
            std::reverse(l.group.child_ids.begin(), l.group.child_ids.end());
        }
    }

    doc.physical_size =
        PhysicalSize{static_cast<double>(doc.pixel_dimensions.width) / doc.dpi_x,
                     static_cast<double>(doc.pixel_dimensions.height) / doc.dpi_y,
                     PhysicalUnit::Inches};
    doc::Artboard ab;
    ab.name = "Canvas";
    ab.bounds = Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                       static_cast<double>(doc.pixel_dimensions.height)};
    doc.artboards.push_back(ab);
    return result;
}

} // namespace omega::formats
