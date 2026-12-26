// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_text.hpp"
#include "omega/formats/ogd_format.hpp"

#include "omega/compositor/compositor.hpp"
#include "omega/formats/png_codec.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/foundation/hash.hpp"
#include "omega/foundation/json.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <algorithm>
#include <fstream>
#include <map>

namespace omega::formats {

namespace {

std::vector<uint8_t> str_to_bytes(std::string_view s) {
    return std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(s.data()),
                                reinterpret_cast<const uint8_t*>(s.data()) + s.size());
}

std::string bytes_to_str(const std::vector<uint8_t>& b) {
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

JsonValue serialize_color(doc::ColorRgba c) {
    JsonValue arr = JsonValue::make_array();
    arr.as_array().push_back(static_cast<double>(c.r));
    arr.as_array().push_back(static_cast<double>(c.g));
    arr.as_array().push_back(static_cast<double>(c.b));
    arr.as_array().push_back(static_cast<double>(c.a));
    return arr;
}

doc::ColorRgba deserialize_color(const JsonValue* v, doc::ColorRgba fallback = {}) {
    if (!v || !v->is_array() || v->as_array().size() < 4) {
        return fallback;
    }
    const auto& a = v->as_array();
    return doc::ColorRgba{static_cast<float>(a[0].as_number()),
                          static_cast<float>(a[1].as_number()),
                          static_cast<float>(a[2].as_number()),
                          static_cast<float>(a[3].as_number())};
}

JsonValue serialize_transform(const Transform2d& t) {
    JsonValue arr = JsonValue::make_array();
    arr.as_array() = {t.a, t.b, t.c, t.d, t.tx, t.ty};
    return arr;
}

Transform2d deserialize_transform(const JsonValue* v) {
    if (!v || !v->is_array() || v->as_array().size() < 6) {
        return Transform2d::identity();
    }
    const auto& a = v->as_array();
    return Transform2d{a[0].as_number(1.0), a[1].as_number(0.0), a[2].as_number(0.0),
                       a[3].as_number(1.0), a[4].as_number(0.0), a[5].as_number(0.0)};
}

std::string unit_to_string(PhysicalUnit u) {
    switch (u) {
    case PhysicalUnit::Millimeters: return "mm";
    case PhysicalUnit::Inches: return "in";
    case PhysicalUnit::Points: return "pt";
    case PhysicalUnit::Pixels: return "px";
    }
    return "mm";
}

PhysicalUnit unit_from_string(std::string_view s) {
    if (s == "in") return PhysicalUnit::Inches;
    if (s == "pt") return PhysicalUnit::Points;
    if (s == "px") return PhysicalUnit::Pixels;
    return PhysicalUnit::Millimeters;
}

} // namespace

Result<void> save_ogd(const doc::Document& doc, const std::filesystem::path& path, SavePurpose purpose) {
    if (auto inv = doc.validate_invariants(); !inv) {
        return inv;
    }

    std::map<std::string, std::vector<uint8_t>> entries;

    JsonValue doc_json = JsonValue::make_object();
    doc_json["id"] = uuid_to_string(doc.id);
    doc_json["schema_version"] = static_cast<uint64_t>(doc.schema_version);
    doc_json["revision"] = doc.revision;
    doc_json["title"] = doc.title;
    doc_json["width_px"] = doc.pixel_dimensions.width;
    doc_json["height_px"] = doc.pixel_dimensions.height;
    doc_json["dpi_x"] = doc.dpi_x;
    doc_json["dpi_y"] = doc.dpi_y;
    doc_json["icc_profile_name"] = doc.icc_profile_name;
    doc_json["extra_metadata"] = doc.extra_metadata;

    JsonValue phys = JsonValue::make_object();
    phys["width"] = doc.physical_size.width;
    phys["height"] = doc.physical_size.height;
    phys["unit"] = unit_to_string(doc.physical_size.unit);
    doc_json["physical_size"] = std::move(phys);

    JsonValue ab_arr = JsonValue::make_array();
    for (const auto& ab : doc.artboards) {
        JsonValue abj = JsonValue::make_object();
        abj["id"] = uuid_to_string(ab.id);
        abj["name"] = ab.name;
        JsonValue b = JsonValue::make_object();
        b["x"] = ab.bounds.x;
        b["y"] = ab.bounds.y;
        b["w"] = ab.bounds.w;
        b["h"] = ab.bounds.h;
        abj["bounds"] = std::move(b);
        abj["background"] = serialize_color(ab.background);
        ab_arr.as_array().push_back(std::move(abj));
    }
    doc_json["artboards"] = std::move(ab_arr);

    JsonValue g_arr = JsonValue::make_array();
    for (const auto& g : doc.guides) {
        JsonValue gj = JsonValue::make_object();
        gj["id"] = uuid_to_string(g.id);
        gj["orientation"] = (g.orientation == doc::GuideOrientation::Horizontal)
                                ? "horizontal"
                                : "vertical";
        gj["position"] = g.position;
        gj["locked"] = g.locked;
        g_arr.as_array().push_back(std::move(gj));
    }
    doc_json["guides"] = std::move(g_arr);

    JsonValue roots = JsonValue::make_array();
    for (const auto& rid : doc.root_layer_ids) {
        roots.as_array().push_back(uuid_to_string(rid));
    }
    doc_json["root_layer_ids"] = std::move(roots);

    JsonValue layers_arr = JsonValue::make_array();
    for (const auto& [lid, layer] : doc.layers) {
        const std::string id_str = uuid_to_string(lid);
        JsonValue lj = JsonValue::make_object();
        lj["id"] = id_str;
        lj["name"] = layer.common.name;
        lj["kind"] = std::string(doc::layer_kind_to_string(layer.common.kind));
        lj["visible"] = layer.common.visible;
        lj["lock_flags"] = static_cast<uint64_t>(layer.common.lock_flags);
        lj["opacity"] = static_cast<double>(layer.common.opacity);
        lj["blend_mode"] = std::string(doc::blend_mode_to_string(layer.common.blend_mode));
        lj["transform"] = serialize_transform(layer.common.transform);
        lj["revision"] = layer.common.revision;
        lj["extra_metadata"] = layer.common.extra_metadata;
        if (layer.common.clipping_base_id) {
            lj["clipping_base_id"] = uuid_to_string(*layer.common.clipping_base_id);
        }

        if (layer.common.kind == doc::LayerKind::Raster) {
            JsonValue tile_list = JsonValue::make_array();
            for (const TileKey& key : layer.raster.tiles.tile_keys()) {
                auto tile = layer.raster.tiles.get_tile(key);
                if (!tile) continue;
                const std::string entry_path = "layers/raster/" + id_str + "/" +
                                               std::to_string(key.tx) + "_" +
                                               std::to_string(key.ty) + ".tile";
                entries[entry_path] = tile->pixels;
                JsonValue tj = JsonValue::make_object();
                tj["tx"] = static_cast<int64_t>(key.tx);
                tj["ty"] = static_cast<int64_t>(key.ty);
                tj["path"] = entry_path;
                tile_list.as_array().push_back(std::move(tj));
            }
            lj["tiles"] = std::move(tile_list);
        } else if (layer.common.kind == doc::LayerKind::Vector ||
                   layer.common.kind == doc::LayerKind::Shape) {
            const std::string svg =
                layer.vector.raw_svg.empty()
                    ? serialize_paths_to_svg(layer.vector.paths,
                                             static_cast<double>(doc.pixel_dimensions.width),
                                             static_cast<double>(doc.pixel_dimensions.height))
                    : layer.vector.raw_svg;
            const std::string entry_path = "layers/vector/" + id_str + ".svg";
            entries[entry_path] = str_to_bytes(svg);
            lj["svg_path"] = entry_path;
        } else if (layer.common.kind == doc::LayerKind::Text) {
            JsonValue tj = JsonValue::make_object();
            tj["text_utf8"] = layer.text.text_utf8;
            tj["font_path"] = layer.text.font_path;
            tj["font_size_px"] = layer.text.font_size_px;
            tj["fill_color"] = serialize_color(layer.text.fill_color);
            tj["origin_x"] = layer.text.origin_x;
            tj["origin_y"] = layer.text.origin_y;
            tj["layout_mode"] = static_cast<int64_t>(layer.text.layout_mode);
            tj["align"] = static_cast<int64_t>(layer.text.align);
            tj["frame_width"] = layer.text.frame_width;
            tj["frame_height"] = layer.text.frame_height;
            tj["column_count"] = static_cast<int64_t>(layer.text.column_count);
            tj["column_gap_px"] = layer.text.column_gap_px;
            tj["tracking_em"] = layer.text.tracking_em;
            tj["leading_multiplier"] = layer.text.leading_multiplier;
            tj["path_start_offset"] = layer.text.path_start_offset;
            if (layer.text.guide_path) {
                JsonValue::Array segments;
                for (const auto& s : layer.text.guide_path->segments) {
                    segments.emplace_back(JsonValue::Array{int(s.cmd),s.x1,s.y1,s.x2,s.y2,s.x3,s.y3});
                }
                tj["guide_path"] = std::move(segments);
            }
            JsonValue ff = JsonValue::make_array();
            for (const auto& f : layer.text.fallback_fonts) {
                ff.as_array().push_back(f);
            }
            tj["fallback_fonts"] = std::move(ff);
            JsonValue inks=JsonValue::make_array();
            for(const auto& ink:layer.text.inks){
                auto run=JsonValue::make_array();
                run.as_array()={double(ink.start),double(ink.end),serialize_color(ink.color)};
                inks.as_array().push_back(std::move(run));
            }
            if(!layer.text.inks.empty())tj["inks"]=std::move(inks);
            const std::string entry_path = "layers/text/" + id_str + ".json";
            entries[entry_path] = str_to_bytes(tj.dump(2));
            lj["text_path"] = entry_path;
        } else if (layer.common.kind == doc::LayerKind::Group) {
            JsonValue kids = JsonValue::make_array();
            for (const auto& cid : layer.group.child_ids) {
                kids.as_array().push_back(uuid_to_string(cid));
            }
            lj["child_ids"] = std::move(kids);
        } else if (layer.common.kind == doc::LayerKind::Fill) {
            lj["solid_color"] = serialize_color(layer.fill.solid_color);
        } else if (layer.common.kind == doc::LayerKind::Adjustment) {
            lj["filter_id"] = layer.adjustment.filter_id;
            lj["parameters"] = layer.adjustment.parameters;
        } else if (layer.common.kind == doc::LayerKind::SmartObject) {
            JsonValue so = JsonValue::make_object();
            so["is_linked"] = layer.smart_object.is_linked;
            so["source_path"] = layer.smart_object.source_path;
            so["mime_type"] = layer.smart_object.mime_type;
            so["natural_width"] = static_cast<int64_t>(layer.smart_object.natural_width);
            so["natural_height"] = static_cast<int64_t>(layer.smart_object.natural_height);
            std::string digest = layer.smart_object.source_sha256;
            if (!layer.smart_object.embedded_bytes.empty()) {
                if (digest.empty()) {
                    digest = sha256_hex(layer.smart_object.embedded_bytes);
                }
                const std::string ap = "assets/" + digest;
                entries[ap] = layer.smart_object.embedded_bytes;
                so["asset_path"] = ap;
            }
            so["source_sha256"] = digest;
            JsonValue ptiles = JsonValue::make_array();
            for (const TileKey& key : layer.smart_object.cached_proxy_tiles.tile_keys()) {
                auto tile = layer.smart_object.cached_proxy_tiles.get_tile(key);
                if (!tile) continue;
                const std::string tp = "layers/raster/" + id_str + "/so_" +
                                       std::to_string(key.tx) + "_" + std::to_string(key.ty) +
                                       ".tile";
                entries[tp] = tile->pixels;
                JsonValue tj = JsonValue::make_object();
                tj["tx"] = static_cast<int64_t>(key.tx);
                tj["ty"] = static_cast<int64_t>(key.ty);
                tj["path"] = tp;
                ptiles.as_array().push_back(std::move(tj));
            }
            so["proxy_tiles"] = std::move(ptiles);
            lj["smart_object"] = std::move(so);
        }

        if (layer.raster_mask.has_value()) {
            JsonValue rm = JsonValue::make_object();
            rm["enabled"] = layer.raster_mask->enabled;
            rm["inverted"] = layer.raster_mask->inverted;
            JsonValue mtiles = JsonValue::make_array();
            for (const TileKey& key : layer.raster_mask->alpha_tiles.tile_keys()) {
                auto tile = layer.raster_mask->alpha_tiles.get_tile(key);
                if (!tile) continue;
                const std::string mp = "layers/masks/" + id_str + "/" +
                                       std::to_string(key.tx) + "_" + std::to_string(key.ty) +
                                       ".tile";
                entries[mp] = tile->pixels;
                JsonValue tj = JsonValue::make_object();
                tj["tx"] = static_cast<int64_t>(key.tx);
                tj["ty"] = static_cast<int64_t>(key.ty);
                tj["path"] = mp;
                mtiles.as_array().push_back(std::move(tj));
            }
            rm["tiles"] = std::move(mtiles);
            lj["raster_mask"] = std::move(rm);
        }

        if (layer.vector_mask.has_value()) {
            JsonValue vm = JsonValue::make_object();
            vm["enabled"] = layer.vector_mask->enabled;
            vm["inverted"] = layer.vector_mask->inverted;
            const std::string msvg = serialize_paths_to_svg(
                layer.vector_mask->paths, static_cast<double>(doc.pixel_dimensions.width),
                static_cast<double>(doc.pixel_dimensions.height));
            const std::string mp = "layers/masks/" + id_str + ".svg";
            entries[mp] = str_to_bytes(msvg);
            vm["svg_path"] = mp;
            lj["vector_mask"] = std::move(vm);
        }

        layers_arr.as_array().push_back(std::move(lj));
    }
    doc_json["layers"] = std::move(layers_arr);
    entries["document.json"] = str_to_bytes(doc_json.dump(2));

    if (purpose == SavePurpose::Project) {
        // Render compact preview.png (capped at 256px max side)
        const int32_t max_side = 256;
        const double src_w = std::max(1.0, static_cast<double>(doc.pixel_dimensions.width));
        const double src_h = std::max(1.0, static_cast<double>(doc.pixel_dimensions.height));
        const double scale = std::min(1.0, static_cast<double>(max_side) / std::max(src_w, src_h));
        const int32_t pw = std::max(1, static_cast<int32_t>(src_w * scale));
        const int32_t ph = std::max(1, static_cast<int32_t>(src_h * scale));
        render::RenderSurface preview(pw, ph);
        render::SoftwareRenderBackend backend;
        typo::TextShaper shaper;
        compositor::TiledCompositor comp;
        render::ViewportRenderRequest req;
        req.doc_to_device = Transform2d::scale(scale, scale);
        req.visible_doc_rect = Rect2d{0.0, 0.0, src_w, src_h};
        if (comp.render(doc, req, backend, preview, shaper)) {
            if (auto png = encode_png_rgba(preview)) {
                entries["preview.png"] = std::move(png.value());
            }
        }
    }

    // Build manifest.json with SHA-256 checksums for every non-manifest entry
    JsonValue manifest = JsonValue::make_object();
    manifest["format"] = "omega-ogd";
    manifest["schema_version"] = static_cast<uint64_t>(doc.schema_version);
    manifest["app_version"] = OMEGA_APP_VERSION;
    JsonValue files_obj = JsonValue::make_object();
    for (const auto& [name, data] : entries) {
        JsonValue info = JsonValue::make_object();
        info["size"] = static_cast<uint64_t>(data.size());
        info["sha256"] = sha256_hex(data);
        files_obj[name] = std::move(info);
    }
    manifest["files"] = std::move(files_obj);
    entries["manifest.json"] = str_to_bytes(manifest.dump(2));

    const ZipSecurityLimits defaults;
    uint64_t remaining=defaults.max_total_uncompressed_bytes;
    for(const auto& entry:entries){
        if(entry.second.size()>defaults.max_entry_uncompressed_bytes||entry.second.size()>remaining)
            return Error{ErrorCode::ResourceLimit,"Project exceeds the supported reopening limits"};
        remaining-=entry.second.size();
    }
    auto zip_bytes = build_zip_bytes(entries);
    if (!zip_bytes) {
        return zip_bytes.error();
    }
    return atomic_write_file(path, zip_bytes.value());
}

Result<doc::Document> load_ogd(const std::filesystem::path& path,
                               const ZipSecurityLimits& limits) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to open .ogd archive: " + path_text(path)};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return Error{ErrorCode::ParseError, ".ogd archive is empty"};
    }
    if(static_cast<uint64_t>(sz)>UINT32_MAX)
        return Error{ErrorCode::ResourceLimit,"Project exceeds supported archive size"};
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> archive(static_cast<std::size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(archive.data()), sz)) {
        return Error{ErrorCode::IoError, "Failed to read .ogd archive bytes"};
    }

    auto extracted = extract_zip_bytes(archive, limits);
    if (!extracted) {
        return extracted.error();
    }
    const auto& files = extracted.value();

    auto man_it = files.find("manifest.json");
    if (man_it == files.end()) {
        return Error{ErrorCode::IntegrityError, "Missing manifest.json in .ogd archive"};
    }
    auto man_parsed = JsonValue::parse(bytes_to_str(man_it->second));
    if (!man_parsed || !man_parsed.value().is_object()) {
        return Error{ErrorCode::ParseError, "Invalid manifest.json"};
    }
    const JsonValue* files_meta = man_parsed.value().find("files");
    if (!files_meta || !files_meta->is_object()) {
        return Error{ErrorCode::IntegrityError, "manifest.json missing files map"};
    }
    if(files_meta->as_object().size()!=files.size()-1||files_meta->find("manifest.json"))
        return Error{ErrorCode::IntegrityError,"Archive and manifest file lists disagree"};
    for (const auto& [name, meta] : files_meta->as_object()) {
        auto it = files.find(name);
        if (it == files.end()) {
            return Error{ErrorCode::IntegrityError, "Manifest references missing file: " + name};
        }
        const JsonValue* sz_v = meta.find("size");
        const JsonValue* hash_v = meta.find("sha256");
        if (!sz_v || !hash_v || !hash_v->is_string()) {
            return Error{ErrorCode::IntegrityError, "Incomplete manifest entry for: " + name};
        }
        if (it->second.size() != sz_v->as_uint64()) {
            return Error{ErrorCode::IntegrityError, "Size mismatch for entry: " + name};
        }
        if (sha256_hex(it->second) != hash_v->as_string()) {
            return Error{ErrorCode::IntegrityError, "SHA-256 checksum mismatch for: " + name};
        }
    }

    auto doc_it = files.find("document.json");
    if (doc_it == files.end()) {
        return Error{ErrorCode::IntegrityError, "Missing document.json in .ogd archive"};
    }
    auto doc_parsed = JsonValue::parse(bytes_to_str(doc_it->second));
    if (!doc_parsed || !doc_parsed.value().is_object()) {
        return Error{ErrorCode::ParseError, "Invalid document.json"};
    }
    const JsonValue& dj = doc_parsed.value();

    doc::Document doc;
    if (const auto* id_v = dj.find("id"); id_v && id_v->is_string()) {
        if (auto parsed_id = uuid_from_string(id_v->as_string())) {
            doc.id = *parsed_id;
        }
    }
    if (const auto* sv = dj.find("schema_version")) doc.schema_version = static_cast<uint32_t>(sv->as_uint64(1));
    if (const auto* rv = dj.find("revision")) doc.revision = rv->as_uint64(0);
    if (const auto* tv = dj.find("title"); tv && tv->is_string()) doc.title = tv->as_string();
    if (const auto* wv = dj.find("width_px")) doc.pixel_dimensions.width = wv->as_int64(512);
    if (const auto* hv = dj.find("height_px")) doc.pixel_dimensions.height = hv->as_int64(512);
    if (const auto* dx = dj.find("dpi_x")) doc.dpi_x = dx->as_number(300.0);
    if (const auto* dy = dj.find("dpi_y")) doc.dpi_y = dy->as_number(300.0);
    if (const auto* icc = dj.find("icc_profile_name"); icc && icc->is_string()) {
        doc.icc_profile_name = icc->as_string();
    }
    if (const auto* em = dj.find("extra_metadata"); em && em->is_object()) {
        doc.extra_metadata = *em;
    }
    if (const auto* phys = dj.find("physical_size"); phys && phys->is_object()) {
        if (const auto* pw = phys->find("width")) doc.physical_size.width = pw->as_number(210.0);
        if (const auto* ph = phys->find("height")) doc.physical_size.height = ph->as_number(297.0);
        if (const auto* pu = phys->find("unit"); pu && pu->is_string()) {
            doc.physical_size.unit = unit_from_string(pu->as_string());
        }
    }
    if (const auto* abs_v = dj.find("artboards"); abs_v && abs_v->is_array()) {
        for (const auto& abj : abs_v->as_array()) {
            if (!abj.is_object()) continue;
            doc::Artboard ab;
            if (const auto* id_v = abj.find("id"); id_v && id_v->is_string()) {
                if (auto uid = uuid_from_string(id_v->as_string())) ab.id = *uid;
            }
            if (const auto* n = abj.find("name"); n && n->is_string()) ab.name = n->as_string();
            if (const auto* b = abj.find("bounds"); b && b->is_object()) {
                ab.bounds.x = b->find("x") ? b->find("x")->as_number(0.0) : 0.0;
                ab.bounds.y = b->find("y") ? b->find("y")->as_number(0.0) : 0.0;
                ab.bounds.w = b->find("w") ? b->find("w")->as_number(512.0) : 512.0;
                ab.bounds.h = b->find("h") ? b->find("h")->as_number(512.0) : 512.0;
            }
            ab.background = deserialize_color(abj.find("background"), {1, 1, 1, 1});
            doc.artboards.push_back(std::move(ab));
        }
    }
    if (const auto* gs_v = dj.find("guides"); gs_v && gs_v->is_array()) {
        for (const auto& gj : gs_v->as_array()) {
            if (!gj.is_object()) continue;
            doc::Guide g;
            if (const auto* id_v = gj.find("id"); id_v && id_v->is_string()) {
                if (auto uid = uuid_from_string(id_v->as_string())) g.id = *uid;
            }
            if (const auto* ov = gj.find("orientation"); ov && ov->is_string()) {
                g.orientation = (ov->as_string() == "horizontal")
                                    ? doc::GuideOrientation::Horizontal
                                    : doc::GuideOrientation::Vertical;
            }
            if (const auto* pv = gj.find("position")) g.position = pv->as_number(0.0);
            if (const auto* lv = gj.find("locked")) g.locked = lv->as_bool(false);
            doc.guides.push_back(std::move(g));
        }
    }
    // Preserve any unknown top-level fields for forward compatibility (ADR-006)
    for (const auto& [k, v] : dj.as_object()) {
        if (k != "id" && k != "schema_version" && k != "revision" && k != "title" &&
            k != "width_px" && k != "height_px" && k != "dpi_x" && k != "dpi_y" &&
            k != "icc_profile_name" && k != "extra_metadata" && k != "root_layer_ids" &&
            k != "layers" && k != "physical_size" && k != "artboards" && k != "guides") {
            doc.extra_metadata[k] = v;
        }
    }

    if (const auto* roots = dj.find("root_layer_ids"); roots && roots->is_array()) {
        for (const auto& rv : roots->as_array()) {
            if (rv.is_string()) {
                if (auto uid = uuid_from_string(rv.as_string())) {
                    doc.root_layer_ids.push_back(*uid);
                }
            }
        }
    }

    if (const auto* layers_v = dj.find("layers"); layers_v && layers_v->is_array()) {
        for (const auto& lj : layers_v->as_array()) {
            if (!lj.is_object()) continue;
            doc::Layer layer;
            if (const auto* id_v = lj.find("id"); id_v && id_v->is_string()) {
                if (auto uid = uuid_from_string(id_v->as_string())) {
                    layer.common.id = *uid;
                }
            }
            if (const auto* n = lj.find("name"); n && n->is_string()) layer.common.name = n->as_string();
            if (const auto* k = lj.find("kind"); k && k->is_string()) {
                if (auto kind = doc::layer_kind_from_string(k->as_string())) {
                    layer.common.kind = *kind;
                }
            }
            if (const auto* v = lj.find("visible")) layer.common.visible = v->as_bool(true);
            if (const auto* lf = lj.find("lock_flags")) layer.common.lock_flags = static_cast<uint32_t>(lf->as_uint64(0));
            if (const auto* op = lj.find("opacity")) layer.common.opacity = static_cast<float>(op->as_number(1.0));
            if (const auto* bm = lj.find("blend_mode"); bm && bm->is_string()) {
                if (auto m = doc::blend_mode_from_string(bm->as_string())) {
                    layer.common.blend_mode = *m;
                }
            }
            layer.common.transform = deserialize_transform(lj.find("transform"));
            if (const auto* rv = lj.find("revision")) layer.common.revision = rv->as_uint64(0);
            if (const auto* em = lj.find("extra_metadata"); em && em->is_object()) {
                layer.common.extra_metadata = *em;
            }
            if (const auto* cb = lj.find("clipping_base_id"); cb && cb->is_string()) {
                layer.common.clipping_base_id = uuid_from_string(cb->as_string());
            }

            if (layer.common.kind == doc::LayerKind::Raster) {
                if (const auto* tiles_v = lj.find("tiles"); tiles_v && tiles_v->is_array()) {
                    for (const auto& tj : tiles_v->as_array()) {
                        const auto* txv = tj.find("tx");
                        const auto* tyv = tj.find("ty");
                        const auto* pv = tj.find("path");
                        if (!txv || !tyv || !pv || !pv->is_string()) continue;
                        auto fit = files.find(pv->as_string());
                        if (fit == files.end() || fit->second.size() != doc::TileData::kByteSize) {
                            return Error{ErrorCode::IntegrityError, "Invalid raster tile payload"};
                        }
                        layer.raster.tiles.set_tile(
                            TileKey{static_cast<int32_t>(txv->as_int64()),
                                    static_cast<int32_t>(tyv->as_int64())},
                            std::make_shared<doc::TileData>(fit->second));
                    }
                }
            } else if (layer.common.kind == doc::LayerKind::Vector ||
                       layer.common.kind == doc::LayerKind::Shape) {
                if (const auto* sp = lj.find("svg_path"); sp && sp->is_string()) {
                    if (auto fit = files.find(sp->as_string()); fit != files.end()) {
                        const auto san = sanitize_svg(bytes_to_str(fit->second));
                        layer.vector.raw_svg = san.sanitized_svg;
                        layer.vector.paths = parse_svg_paths(san.sanitized_svg);
                    }
                }
            } else if (layer.common.kind == doc::LayerKind::Text) {
                if (const auto* tp = lj.find("text_path"); tp && tp->is_string()) {
                    if (auto fit = files.find(tp->as_string()); fit != files.end()) {
                        if (auto parsed = JsonValue::parse(bytes_to_str(fit->second));
                            parsed && parsed.value().is_object()) {
                            const auto& tj = parsed.value();
                            if (const auto* s = tj.find("text_utf8"); s && s->is_string()) layer.text.text_utf8 = s->as_string();
                            if (const auto* fp = tj.find("font_path"); fp && fp->is_string()) layer.text.font_path = fp->as_string();
                            if (const auto* fs = tj.find("font_size_px")) layer.text.font_size_px = fs->as_number(36.0);
                            layer.text.fill_color = deserialize_color(tj.find("fill_color"), {0, 0, 0, 1});
                            if (const auto* ox = tj.find("origin_x")) layer.text.origin_x = ox->as_number(0.0);
                            if (const auto* oy = tj.find("origin_y")) layer.text.origin_y = oy->as_number(0.0);
                            if (const auto* lm = tj.find("layout_mode")) {
                                layer.text.layout_mode = static_cast<doc::TextLayoutMode>(
                                    std::clamp(lm->as_int64(0), int64_t{0}, int64_t{2}));
                            }
                            if (const auto* al = tj.find("align")) {
                                layer.text.align = static_cast<doc::TextAlign>(
                                    std::clamp(al->as_int64(0), int64_t{0}, int64_t{3}));
                            }
                            if (const auto* fw = tj.find("frame_width")) layer.text.frame_width = fw->as_number(0.0);
                            if (const auto* fh = tj.find("frame_height")) layer.text.frame_height = fh->as_number(0.0);
                            if (const auto* cc = tj.find("column_count")) {
                                layer.text.column_count = static_cast<int32_t>(std::max(int64_t{1}, cc->as_int64(1)));
                            }
                            if (const auto* cg = tj.find("column_gap_px")) layer.text.column_gap_px = cg->as_number(16.0);
                            if (const auto* tr = tj.find("tracking_em")) layer.text.tracking_em = tr->as_number(0.0);
                            if (const auto* ld = tj.find("leading_multiplier")) layer.text.leading_multiplier = ld->as_number(1.25);
                            if (const auto* guide = tj.find("guide_path"); guide && guide->is_array()) {
                                doc::VectorPath path_data;
                                for (const auto& segment : guide->as_array()) {
                                    if (!segment.is_array() || segment.as_array().size()!=7)
                                        return Error{ErrorCode::InvalidArgument,"Invalid text guide segment"};
                                    const auto& v = segment.as_array();
                                    auto command = v[0].as_int64(-1);
                                    if (command<0 || command>int(doc::PathCmd::Close))
                                        return Error{ErrorCode::InvalidArgument,"Invalid text guide command"};
                                    path_data.segments.push_back({doc::PathCmd(command),v[1].as_number(),v[2].as_number(),
                                        v[3].as_number(),v[4].as_number(),v[5].as_number(),v[6].as_number()});
                                }
                                layer.text.guide_path = std::move(path_data);
                            }
                            if (const auto* po = tj.find("path_start_offset")) layer.text.path_start_offset = po->as_number(0.0);
                            if(auto* inks=tj.find("inks");inks&&inks->is_array()){
                                for(auto& run:inks->as_array()){
                                    if(!run.is_array()||run.as_array().size()!=3)continue;
                                    auto& v=run.as_array();
                                    double a=v[0].as_number(-1),b=v[1].as_number(-1);
                                    if(!(a>=0&&a<b&&b<=layer.text.text_utf8.size()))continue;
                                    if(!layer.text.inks.empty()&&layer.text.inks.back().end>a)continue;
                                    layer.text.inks.push_back({std::size_t(a),std::size_t(b),deserialize_color(&v[2],layer.text.fill_color)});
                                }
                            }
                            if (const auto* ff = tj.find("fallback_fonts"); ff && ff->is_array()) {
                                for (const auto& f : ff->as_array()) {
                                    if (f.is_string()) layer.text.fallback_fonts.push_back(f.as_string());
                                }
                            }
                        }
                    }
                }
            } else if (layer.common.kind == doc::LayerKind::Group) {
                if (const auto* kids = lj.find("child_ids"); kids && kids->is_array()) {
                    for (const auto& kv : kids->as_array()) {
                        if (kv.is_string()) {
                            if (auto uid = uuid_from_string(kv.as_string())) {
                                layer.group.child_ids.push_back(*uid);
                            }
                        }
                    }
                }
            } else if (layer.common.kind == doc::LayerKind::Fill) {
                layer.fill.solid_color = deserialize_color(lj.find("solid_color"), {1, 1, 1, 1});
            } else if (layer.common.kind == doc::LayerKind::Adjustment) {
                if (const auto* fid = lj.find("filter_id"); fid && fid->is_string()) {
                    layer.adjustment.filter_id = fid->as_string();
                }
                if (const auto* p = lj.find("parameters"); p && p->is_object()) {
                    layer.adjustment.parameters = *p;
                }
            } else if (layer.common.kind == doc::LayerKind::SmartObject) {
                if (const auto* so = lj.find("smart_object"); so && so->is_object()) {
                    if (const auto* il = so->find("is_linked")) layer.smart_object.is_linked = il->as_bool(false);
                    if (const auto* sp = so->find("source_path"); sp && sp->is_string()) layer.smart_object.source_path = sp->as_string();
                    if (const auto* mt = so->find("mime_type"); mt && mt->is_string()) layer.smart_object.mime_type = mt->as_string();
                    if (const auto* sh = so->find("source_sha256"); sh && sh->is_string()) layer.smart_object.source_sha256 = sh->as_string();
                    if (const auto* nw = so->find("natural_width")) layer.smart_object.natural_width = static_cast<int32_t>(nw->as_int64(0));
                    if (const auto* nh = so->find("natural_height")) layer.smart_object.natural_height = static_cast<int32_t>(nh->as_int64(0));
                    if (const auto* ap = so->find("asset_path"); ap && ap->is_string()) {
                        if (auto fit = files.find(ap->as_string()); fit != files.end()) {
                            if (!layer.smart_object.source_sha256.empty() &&
                                sha256_hex(fit->second) != layer.smart_object.source_sha256) {
                                return Error{ErrorCode::IntegrityError,
                                             "SmartObject asset SHA-256 mismatch"};
                            }
                            layer.smart_object.embedded_bytes = fit->second;
                        }
                    }
                    if (const auto* pt = so->find("proxy_tiles"); pt && pt->is_array()) {
                        for (const auto& tj : pt->as_array()) {
                            const auto* txv = tj.find("tx");
                            const auto* tyv = tj.find("ty");
                            const auto* pv = tj.find("path");
                            if (!txv || !tyv || !pv || !pv->is_string()) continue;
                            auto fit = files.find(pv->as_string());
                            if (fit != files.end() && fit->second.size() == doc::TileData::kByteSize) {
                                layer.smart_object.cached_proxy_tiles.set_tile(
                                    TileKey{static_cast<int32_t>(txv->as_int64()),
                                            static_cast<int32_t>(tyv->as_int64())},
                                    std::make_shared<doc::TileData>(fit->second));
                            }
                        }
                    }
                }
            }

            if (const auto* rm = lj.find("raster_mask"); rm && rm->is_object()) {
                doc::RasterMask mask;
                if (const auto* en = rm->find("enabled")) mask.enabled = en->as_bool(true);
                if (const auto* inv = rm->find("inverted")) mask.inverted = inv->as_bool(false);
                if (const auto* tiles_v = rm->find("tiles"); tiles_v && tiles_v->is_array()) {
                    for (const auto& tj : tiles_v->as_array()) {
                        const auto* txv = tj.find("tx");
                        const auto* tyv = tj.find("ty");
                        const auto* pv = tj.find("path");
                        if (!txv || !tyv || !pv || !pv->is_string()) continue;
                        auto fit = files.find(pv->as_string());
                        if (fit == files.end() || fit->second.size() != doc::TileData::kByteSize) {
                            return Error{ErrorCode::IntegrityError, "Invalid raster mask tile payload"};
                        }
                        mask.alpha_tiles.set_tile(
                            TileKey{static_cast<int32_t>(txv->as_int64()),
                                    static_cast<int32_t>(tyv->as_int64())},
                            std::make_shared<doc::TileData>(fit->second));
                    }
                }
                layer.raster_mask = std::move(mask);
            }

            if (const auto* vm = lj.find("vector_mask"); vm && vm->is_object()) {
                doc::VectorMask mask;
                if (const auto* en = vm->find("enabled")) mask.enabled = en->as_bool(true);
                if (const auto* inv = vm->find("inverted")) mask.inverted = inv->as_bool(false);
                if (const auto* sp = vm->find("svg_path"); sp && sp->is_string()) {
                    if (auto fit = files.find(sp->as_string()); fit != files.end()) {
                        const auto san = sanitize_svg(bytes_to_str(fit->second));
                        mask.paths = parse_svg_paths(san.sanitized_svg);
                    }
                }
                layer.vector_mask = std::move(mask);
            }

            doc.layers.emplace(layer.common.id, std::move(layer));
        }
    }

    if (auto inv = doc.validate_invariants(); !inv) {
        return inv.error();
    }
    return doc;
}

} // namespace omega::formats
