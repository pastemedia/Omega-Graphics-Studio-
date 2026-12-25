// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/document/document.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace omega::doc {

std::string_view layer_kind_to_string(LayerKind kind) noexcept {
    switch (kind) {
    case LayerKind::Raster:
        return "raster";
    case LayerKind::Vector:
        return "vector";
    case LayerKind::Text:
        return "text";
    case LayerKind::Shape:
        return "shape";
    case LayerKind::Adjustment:
        return "adjustment";
    case LayerKind::Group:
        return "group";
    case LayerKind::SmartObject:
        return "smart_object";
    case LayerKind::Fill:
        return "fill";
    case LayerKind::Reference:
        return "reference";
    }
    return "raster";
}

std::optional<LayerKind> layer_kind_from_string(std::string_view s) noexcept {
    if (s == "raster") return LayerKind::Raster;
    if (s == "vector") return LayerKind::Vector;
    if (s == "text") return LayerKind::Text;
    if (s == "shape") return LayerKind::Shape;
    if (s == "adjustment") return LayerKind::Adjustment;
    if (s == "group") return LayerKind::Group;
    if (s == "smart_object") return LayerKind::SmartObject;
    if (s == "fill") return LayerKind::Fill;
    if (s == "reference") return LayerKind::Reference;
    return std::nullopt;
}

std::string_view blend_mode_to_string(BlendMode mode) noexcept {
    switch (mode) {
    case BlendMode::Normal:
        return "normal";
    case BlendMode::Multiply:
        return "multiply";
    case BlendMode::Screen:
        return "screen";
    case BlendMode::Overlay:
        return "overlay";
    }
    return "normal";
}

std::optional<BlendMode> blend_mode_from_string(std::string_view s) noexcept {
    if (s == "normal") return BlendMode::Normal;
    if (s == "multiply") return BlendMode::Multiply;
    if (s == "screen") return BlendMode::Screen;
    if (s == "overlay") return BlendMode::Overlay;
    return std::nullopt;
}

Document Document::create_from_physical(std::string title, PhysicalSize physical,
                                        double dpi_x, double dpi_y) {
    Document doc;
    doc.title = std::move(title);
    doc.physical_size = physical;
    doc.dpi_x = (dpi_x > 0.0) ? dpi_x : 72.0;
    doc.dpi_y = (dpi_y > 0.0) ? dpi_y : 72.0;
    const int64_t pw = std::max<int64_t>(1, static_cast<int64_t>(
        std::llround(to_pixels(physical.width, physical.unit, doc.dpi_x))));
    const int64_t ph = std::max<int64_t>(1, static_cast<int64_t>(
        std::llround(to_pixels(physical.height, physical.unit, doc.dpi_y))));
    doc.pixel_dimensions = {pw, ph};

    Artboard ab;
    ab.name = "Artboard 1";
    ab.bounds = Rect2d{0.0, 0.0, static_cast<double>(pw), static_cast<double>(ph)};
    doc.artboards.push_back(std::move(ab));
    return doc;
}

Document Document::snapshot() const {
    Document copy;
    copy.id = id;
    copy.schema_version = schema_version;
    copy.revision = revision;
    copy.title = title;
    copy.physical_size = physical_size;
    copy.pixel_dimensions = pixel_dimensions;
    copy.dpi_x = dpi_x;
    copy.dpi_y = dpi_y;
    copy.color_model = color_model;
    copy.bit_depth = bit_depth;
    copy.icc_profile_name = icc_profile_name;
    copy.artboards = artboards;
    copy.guides = guides;
    copy.root_layer_ids = root_layer_ids;
    copy.extra_metadata = extra_metadata;
    for (const auto& [lid, layer] : layers) {
        copy.layers.emplace(lid, layer.snapshot());
    }
    return copy;
}

Layer* Document::find_layer(const Uuid& layer_id) noexcept {
    auto it = layers.find(layer_id);
    return (it == layers.end()) ? nullptr : &it->second;
}

const Layer* Document::find_layer(const Uuid& layer_id) const noexcept {
    auto it = layers.find(layer_id);
    return (it == layers.end()) ? nullptr : &it->second;
}

Artboard* Document::find_artboard(const Uuid& ab_id) noexcept {
    for (auto& ab : artboards) {
        if (ab.id == ab_id) return &ab;
    }
    return nullptr;
}

const Artboard* Document::find_artboard(const Uuid& ab_id) const noexcept {
    for (const auto& ab : artboards) {
        if (ab.id == ab_id) return &ab;
    }
    return nullptr;
}

Guide* Document::find_guide(const Uuid& g_id) noexcept {
    for (auto& g : guides) {
        if (g.id == g_id) return &g;
    }
    return nullptr;
}

const Guide* Document::find_guide(const Uuid& g_id) const noexcept {
    for (const auto& g : guides) {
        if (g.id == g_id) return &g;
    }
    return nullptr;
}

namespace {
bool dfs_cycle(const Document& doc, const Uuid& node,
               std::unordered_set<Uuid, UuidHash>& visiting,
               std::unordered_set<Uuid, UuidHash>& visited) {
    if (visiting.contains(node)) {
        return true;
    }
    if (visited.contains(node)) {
        return false;
    }
    const Layer* layer = doc.find_layer(node);
    if (!layer) {
        return false;
    }
    visiting.insert(node);
    if (layer->common.kind == LayerKind::Group) {
        for (const Uuid& child : layer->group.child_ids) {
            if (dfs_cycle(doc, child, visiting, visited)) {
                return true;
            }
        }
    }
    visiting.erase(node);
    visited.insert(node);
    return false;
}

bool contains_descendant(const Document& doc, const Uuid& root, const Uuid& target,
                         std::unordered_set<Uuid, UuidHash>& seen) {
    if (root == target) {
        return true;
    }
    if (seen.contains(root)) {
        return false;
    }
    seen.insert(root);
    const Layer* layer = doc.find_layer(root);
    if (!layer || layer->common.kind != LayerKind::Group) {
        return false;
    }
    for (const Uuid& child : layer->group.child_ids) {
        if (contains_descendant(doc, child, target, seen)) {
            return true;
        }
    }
    return false;
}
} // namespace

bool Document::would_create_cycle(const Uuid& layer_id, const Uuid& new_parent_id) const {
    if (layer_id == new_parent_id) {
        return true;
    }
    std::unordered_set<Uuid, UuidHash> seen;
    return contains_descendant(*this, layer_id, new_parent_id, seen);
}

Result<void> Document::validate_invariants() const {
    for (const Artboard& ab : artboards) {
        if (ab.bounds.w <= 0.0 || ab.bounds.h <= 0.0) {
            return Error{ErrorCode::InvalidArgument,
                         "Artboard bounds must have positive width and height: " +
                             uuid_to_string(ab.id)};
        }
    }

    for (const Uuid& root_id : root_layer_ids) {
        if (!layers.contains(root_id)) {
            return Error{ErrorCode::NotFound,
                         "Root layer ID missing from layer map: " + uuid_to_string(root_id)};
        }
    }

    for (const auto& [lid, layer] : layers) {
        if (layer.common.clipping_base_id.has_value() &&
            !layers.contains(*layer.common.clipping_base_id)) {
            return Error{ErrorCode::NotFound,
                         "Dangling clipping_base_id on layer " + uuid_to_string(lid)};
        }
        if (layer.common.kind == LayerKind::Group) {
            for (const Uuid& cid : layer.group.child_ids) {
                if (!layers.contains(cid)) {
                    return Error{ErrorCode::NotFound,
                                 "Dangling child layer ID in group " + uuid_to_string(lid)};
                }
            }
        }
    }

    std::unordered_set<Uuid, UuidHash> visiting;
    std::unordered_set<Uuid, UuidHash> visited;
    for (const auto& [lid, _] : layers) {
        if (dfs_cycle(*this, lid, visiting, visited)) {
            return Error{ErrorCode::CycleDetected,
                         "Cycle detected in layer group hierarchy at " + uuid_to_string(lid)};
        }
    }
    return {};
}

} // namespace omega::doc
