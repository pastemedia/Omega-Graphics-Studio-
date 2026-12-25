// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/commands/commands.hpp"

#include <algorithm>
#include <cmath>

namespace omega::cmd {

namespace {
std::vector<Uuid>* find_container(doc::Document& doc, const std::optional<Uuid>& parent_id) {
    if (!parent_id.has_value()) {
        return &doc.root_layer_ids;
    }
    doc::Layer* parent = doc.find_layer(*parent_id);
    if (!parent || parent->common.kind != doc::LayerKind::Group) {
        return nullptr;
    }
    return &parent->group.child_ids;
}

bool locate_layer(const doc::Document& doc, const Uuid& target,
                  std::optional<Uuid>& out_parent, std::size_t& out_index) {
    for (std::size_t i = 0; i < doc.root_layer_ids.size(); ++i) {
        if (doc.root_layer_ids[i] == target) {
            out_parent = std::nullopt;
            out_index = i;
            return true;
        }
    }
    for (const auto& [lid, layer] : doc.layers) {
        if (layer.common.kind == doc::LayerKind::Group) {
            for (std::size_t i = 0; i < layer.group.child_ids.size(); ++i) {
                if (layer.group.child_ids[i] == target) {
                    out_parent = lid;
                    out_index = i;
                    return true;
                }
            }
        }
    }
    return false;
}

JsonValue transform_to_json(const Transform2d& t) {
    JsonValue arr = JsonValue::make_array();
    arr.as_array() = {t.a, t.b, t.c, t.d, t.tx, t.ty};
    return arr;
}

JsonValue rect_to_json(const Rect2d& r) {
    JsonValue obj = JsonValue::make_object();
    obj["x"] = r.x;
    obj["y"] = r.y;
    obj["w"] = r.w;
    obj["h"] = r.h;
    return obj;
}

JsonValue color_to_json(doc::ColorRgba c) {
    JsonValue arr = JsonValue::make_array();
    arr.as_array() = {static_cast<double>(c.r), static_cast<double>(c.g),
                      static_cast<double>(c.b), static_cast<double>(c.a)};
    return arr;
}
} // namespace

AddLayerCommand::AddLayerCommand(doc::Layer layer, std::optional<Uuid> parent_group_id,
                                 std::optional<doc::Revision> expected_rev)
    : layer_(std::move(layer)),
      parent_group_id_(std::move(parent_group_id)),
      expected_(expected_rev) {}

Result<void> AddLayerCommand::validate(const doc::Document& doc) const {
    if (doc.layers.contains(layer_.common.id)) {
        return Error{ErrorCode::InvalidArgument, "Layer ID already exists"};
    }
    if (parent_group_id_.has_value()) {
        const doc::Layer* parent = doc.find_layer(*parent_group_id_);
        if (!parent || parent->common.kind != doc::LayerKind::Group) {
            return Error{ErrorCode::NotFound, "Parent group does not exist"};
        }
    }
    return {};
}

void AddLayerCommand::execute(doc::Document& doc) {
    doc.layers.emplace(layer_.common.id, layer_.snapshot());
    if (auto* container = find_container(doc, parent_group_id_)) {
        container->push_back(layer_.common.id);
    }
}

void AddLayerCommand::undo(doc::Document& doc) {
    if (auto* container = find_container(doc, parent_group_id_)) {
        std::erase(*container, layer_.common.id);
    }
    doc.layers.erase(layer_.common.id);
}

JsonValue AddLayerCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "add_layer";
    o["id"] = uuid_to_string(layer_.common.id);
    o["name"] = layer_.common.name;
    o["kind"] = std::string(doc::layer_kind_to_string(layer_.common.kind));
    o["opacity"] = static_cast<double>(layer_.common.opacity);
    o["visible"] = layer_.common.visible;
    o["transform"] = transform_to_json(layer_.common.transform);
    if (parent_group_id_) {
        o["parent_group_id"] = uuid_to_string(*parent_group_id_);
    }
    return o;
}

RemoveLayerCommand::RemoveLayerCommand(Uuid layer_id, std::optional<doc::Revision> expected_rev)
    : layer_id_(layer_id), expected_(expected_rev) {}

Result<void> RemoveLayerCommand::validate(const doc::Document& doc) const {
    const doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    if ((layer->common.lock_flags & doc::LockAll) == doc::LockAll) {
        return Error{ErrorCode::Locked, "Layer is locked"};
    }
    return {};
}

void RemoveLayerCommand::execute(doc::Document& doc) {
    if (const doc::Layer* layer = doc.find_layer(layer_id_)) {
        saved_layer_ = layer->snapshot();
    }
    locate_layer(doc, layer_id_, saved_parent_id_, saved_index_);
    if (auto* container = find_container(doc, saved_parent_id_)) {
        std::erase(*container, layer_id_);
    }
    doc.layers.erase(layer_id_);
}

void RemoveLayerCommand::undo(doc::Document& doc) {
    if (!saved_layer_.has_value()) {
        return;
    }
    doc.layers.emplace(layer_id_, saved_layer_->snapshot());
    if (auto* container = find_container(doc, saved_parent_id_)) {
        const std::size_t idx = std::min(saved_index_, container->size());
        container->insert(container->begin() + static_cast<std::ptrdiff_t>(idx), layer_id_);
    }
}

JsonValue RemoveLayerCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "remove_layer";
    o["id"] = uuid_to_string(layer_id_);
    return o;
}

SetLayerTransformCommand::SetLayerTransformCommand(Uuid layer_id, Transform2d next_transform)
    : layer_id_(layer_id), next_transform_(next_transform) {}

Result<void> SetLayerTransformCommand::validate(const doc::Document& doc) const {
    const doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    if (layer->common.lock_flags & doc::LockPosition) {
        return Error{ErrorCode::Locked, "Layer position is locked"};
    }
    return {};
}

void SetLayerTransformCommand::execute(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    if (!has_prev_) {
        prev_transform_ = layer->common.transform;
        has_prev_ = true;
    }
    layer->common.transform = next_transform_;
    ++layer->common.revision;
}

void SetLayerTransformCommand::undo(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    layer->common.transform = prev_transform_;
    ++layer->common.revision;
}

bool SetLayerTransformCommand::can_coalesce_with(const ICommand& prev) const noexcept {
    const auto* other = dynamic_cast<const SetLayerTransformCommand*>(&prev);
    return other && other->layer_id_ == layer_id_;
}

void SetLayerTransformCommand::coalesce_from(const ICommand& newer) {
    const auto& other = static_cast<const SetLayerTransformCommand&>(newer);
    next_transform_ = other.next_transform_;
}

JsonValue SetLayerTransformCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "set_transform";
    o["id"] = uuid_to_string(layer_id_);
    o["transform"] = transform_to_json(next_transform_);
    return o;
}

SetLayerOpacityCommand::SetLayerOpacityCommand(Uuid layer_id, float next_opacity)
    : layer_id_(layer_id), next_opacity_(std::clamp(next_opacity, 0.0f, 1.0f)) {}

Result<void> SetLayerOpacityCommand::validate(const doc::Document& doc) const {
    const doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    return {};
}

void SetLayerOpacityCommand::execute(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    if (!has_prev_) {
        prev_opacity_ = layer->common.opacity;
        has_prev_ = true;
    }
    layer->common.opacity = next_opacity_;
    ++layer->common.revision;
}

void SetLayerOpacityCommand::undo(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    layer->common.opacity = prev_opacity_;
    ++layer->common.revision;
}

bool SetLayerOpacityCommand::can_coalesce_with(const ICommand& prev) const noexcept {
    const auto* other = dynamic_cast<const SetLayerOpacityCommand*>(&prev);
    return other && other->layer_id_ == layer_id_;
}

void SetLayerOpacityCommand::coalesce_from(const ICommand& newer) {
    const auto& other = static_cast<const SetLayerOpacityCommand&>(newer);
    next_opacity_ = other.next_opacity_;
}

JsonValue SetLayerOpacityCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "set_opacity";
    o["id"] = uuid_to_string(layer_id_);
    o["opacity"] = static_cast<double>(next_opacity_);
    return o;
}

ReorderLayerCommand::ReorderLayerCommand(Uuid layer_id, std::size_t new_index)
    : layer_id_(layer_id), new_index_(new_index) {}

Result<void> ReorderLayerCommand::validate(const doc::Document& doc) const {
    std::optional<Uuid> parent;
    std::size_t idx = 0;
    if (!locate_layer(doc, layer_id_, parent, idx)) {
        return Error{ErrorCode::NotFound, "Layer not found in any container"};
    }
    return {};
}

void ReorderLayerCommand::execute(doc::Document& doc) {
    if (!locate_layer(doc, layer_id_, parent_id_, old_index_)) {
        return;
    }
    if (auto* c = find_container(doc, parent_id_)) {
        std::erase(*c, layer_id_);
        const std::size_t dst = std::min(new_index_, c->size());
        c->insert(c->begin() + static_cast<std::ptrdiff_t>(dst), layer_id_);
    }
}

void ReorderLayerCommand::undo(doc::Document& doc) {
    if (auto* c = find_container(doc, parent_id_)) {
        std::erase(*c, layer_id_);
        const std::size_t dst = std::min(old_index_, c->size());
        c->insert(c->begin() + static_cast<std::ptrdiff_t>(dst), layer_id_);
    }
}

JsonValue ReorderLayerCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "reorder_layer";
    o["id"] = uuid_to_string(layer_id_);
    o["new_index"] = static_cast<uint64_t>(new_index_);
    return o;
}

FlipLayerCommand::FlipLayerCommand(Uuid layer_id, bool horizontal, double pivot_x, double pivot_y)
    : layer_id_(layer_id), horizontal_(horizontal), pivot_x_(pivot_x), pivot_y_(pivot_y) {}

Result<void> FlipLayerCommand::validate(const doc::Document& doc) const {
    const doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    if (layer->common.lock_flags & doc::LockPosition) {
        return Error{ErrorCode::Locked, "Layer position is locked"};
    }
    return {};
}

void FlipLayerCommand::execute(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    if (!has_prev_) {
        prev_transform_ = layer->common.transform;
        has_prev_ = true;
    }
    const Transform2d flip =
        Transform2d::translate(-pivot_x_, -pivot_y_)
            .compose(Transform2d::scale(horizontal_ ? -1.0 : 1.0, horizontal_ ? 1.0 : -1.0))
            .compose(Transform2d::translate(pivot_x_, pivot_y_));
    layer->common.transform = layer->common.transform.compose(flip);
    ++layer->common.revision;
}

void FlipLayerCommand::undo(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    layer->common.transform = prev_transform_;
    ++layer->common.revision;
}

JsonValue FlipLayerCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "flip_layer";
    o["id"] = uuid_to_string(layer_id_);
    o["horizontal"] = horizontal_;
    o["pivot_x"] = pivot_x_;
    o["pivot_y"] = pivot_y_;
    return o;
}

AddArtboardCommand::AddArtboardCommand(doc::Artboard artboard) : artboard_(std::move(artboard)) {}

Result<void> AddArtboardCommand::validate(const doc::Document& doc) const {
    if (artboard_.bounds.w <= 0.0 || artboard_.bounds.h <= 0.0) {
        return Error{ErrorCode::InvalidArgument, "Artboard must have positive dimensions"};
    }
    if (doc.find_artboard(artboard_.id) != nullptr) {
        return Error{ErrorCode::InvalidArgument, "Artboard ID already exists"};
    }
    return {};
}

void AddArtboardCommand::execute(doc::Document& doc) {
    doc.artboards.push_back(artboard_);
}

void AddArtboardCommand::undo(doc::Document& doc) {
    std::erase_if(doc.artboards,
                  [&](const doc::Artboard& ab) { return ab.id == artboard_.id; });
}

JsonValue AddArtboardCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "add_artboard";
    o["id"] = uuid_to_string(artboard_.id);
    o["name"] = artboard_.name;
    o["bounds"] = rect_to_json(artboard_.bounds);
    o["background"] = color_to_json(artboard_.background);
    return o;
}

RemoveArtboardCommand::RemoveArtboardCommand(Uuid artboard_id) : artboard_id_(artboard_id) {}

Result<void> RemoveArtboardCommand::validate(const doc::Document& doc) const {
    if (!doc.find_artboard(artboard_id_)) {
        return Error{ErrorCode::NotFound, "Artboard not found"};
    }
    return {};
}

void RemoveArtboardCommand::execute(doc::Document& doc) {
    for (std::size_t i = 0; i < doc.artboards.size(); ++i) {
        if (doc.artboards[i].id == artboard_id_) {
            saved_artboard_ = doc.artboards[i];
            saved_index_ = i;
            doc.artboards.erase(doc.artboards.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveArtboardCommand::undo(doc::Document& doc) {
    if (saved_artboard_) {
        const std::size_t idx = std::min(saved_index_, doc.artboards.size());
        doc.artboards.insert(doc.artboards.begin() + static_cast<std::ptrdiff_t>(idx),
                             *saved_artboard_);
    }
}

JsonValue RemoveArtboardCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "remove_artboard";
    o["id"] = uuid_to_string(artboard_id_);
    return o;
}

AddGuideCommand::AddGuideCommand(doc::Guide guide) : guide_(std::move(guide)) {}

Result<void> AddGuideCommand::validate(const doc::Document& doc) const {
    if (doc.find_guide(guide_.id) != nullptr) {
        return Error{ErrorCode::InvalidArgument, "Guide ID already exists"};
    }
    return {};
}

void AddGuideCommand::execute(doc::Document& doc) {
    doc.guides.push_back(guide_);
}

void AddGuideCommand::undo(doc::Document& doc) {
    std::erase_if(doc.guides, [&](const doc::Guide& g) { return g.id == guide_.id; });
}

JsonValue AddGuideCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "add_guide";
    o["id"] = uuid_to_string(guide_.id);
    o["orientation"] = (guide_.orientation == doc::GuideOrientation::Horizontal)
                           ? "horizontal"
                           : "vertical";
    o["position"] = guide_.position;
    o["locked"] = guide_.locked;
    return o;
}

MoveGuideCommand::MoveGuideCommand(Uuid guide_id, double next_position)
    : guide_id_(guide_id), next_position_(next_position) {}

Result<void> MoveGuideCommand::validate(const doc::Document& doc) const {
    const doc::Guide* g = doc.find_guide(guide_id_);
    if (!g) {
        return Error{ErrorCode::NotFound, "Guide not found"};
    }
    if (g->locked) {
        return Error{ErrorCode::Locked, "Guide is locked"};
    }
    return {};
}

void MoveGuideCommand::execute(doc::Document& doc) {
    if (doc::Guide* g = doc.find_guide(guide_id_)) {
        if (!has_prev_) {
            prev_position_ = g->position;
            has_prev_ = true;
        }
        g->position = next_position_;
    }
}

void MoveGuideCommand::undo(doc::Document& doc) {
    if (doc::Guide* g = doc.find_guide(guide_id_)) {
        g->position = prev_position_;
    }
}

bool MoveGuideCommand::can_coalesce_with(const ICommand& prev) const noexcept {
    const auto* other = dynamic_cast<const MoveGuideCommand*>(&prev);
    return other && other->guide_id_ == guide_id_;
}

void MoveGuideCommand::coalesce_from(const ICommand& newer) {
    const auto& other = static_cast<const MoveGuideCommand&>(newer);
    next_position_ = other.next_position_;
}

JsonValue MoveGuideCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "move_guide";
    o["id"] = uuid_to_string(guide_id_);
    o["position"] = next_position_;
    return o;
}

RemoveGuideCommand::RemoveGuideCommand(Uuid guide_id) : guide_id_(guide_id) {}

Result<void> RemoveGuideCommand::validate(const doc::Document& doc) const {
    if (!doc.find_guide(guide_id_)) {
        return Error{ErrorCode::NotFound, "Guide not found"};
    }
    return {};
}

void RemoveGuideCommand::execute(doc::Document& doc) {
    for (std::size_t i = 0; i < doc.guides.size(); ++i) {
        if (doc.guides[i].id == guide_id_) {
            saved_guide_ = doc.guides[i];
            saved_index_ = i;
            doc.guides.erase(doc.guides.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveGuideCommand::undo(doc::Document& doc) {
    if (saved_guide_) {
        const std::size_t idx = std::min(saved_index_, doc.guides.size());
        doc.guides.insert(doc.guides.begin() + static_cast<std::ptrdiff_t>(idx), *saved_guide_);
    }
}

JsonValue RemoveGuideCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "remove_guide";
    o["id"] = uuid_to_string(guide_id_);
    return o;
}

CropDocumentCommand::CropDocumentCommand(Rect2d crop_rect) : crop_rect_(crop_rect) {}

Result<void> CropDocumentCommand::validate(const doc::Document&) const {
    if (crop_rect_.w < 1.0 || crop_rect_.h < 1.0) {
        return Error{ErrorCode::InvalidArgument, "Crop rectangle must be at least 1x1 pixel"};
    }
    return {};
}

void CropDocumentCommand::execute(doc::Document& doc) {
    if (!captured_) {
        prev_pixels_ = doc.pixel_dimensions;
        prev_physical_ = doc.physical_size;
        prev_artboards_ = doc.artboards;
        prev_guides_ = doc.guides;
        prev_root_transforms_.clear();
        for (const Uuid& rid : doc.root_layer_ids) {
            if (const doc::Layer* layer = doc.find_layer(rid)) {
                prev_root_transforms_.emplace_back(rid, layer->common.transform);
            }
        }
        captured_ = true;
    }

    const int64_t new_w = std::max<int64_t>(1, static_cast<int64_t>(std::llround(crop_rect_.w)));
    const int64_t new_h = std::max<int64_t>(1, static_cast<int64_t>(std::llround(crop_rect_.h)));
    const double scale_w = prev_pixels_.width > 0
                               ? static_cast<double>(new_w) / static_cast<double>(prev_pixels_.width)
                               : 1.0;
    const double scale_h = prev_pixels_.height > 0
                               ? static_cast<double>(new_h) / static_cast<double>(prev_pixels_.height)
                               : 1.0;
    doc.pixel_dimensions = {new_w, new_h};
    doc.physical_size.width = prev_physical_.width * scale_w;
    doc.physical_size.height = prev_physical_.height * scale_h;

    const Transform2d shift = Transform2d::translate(-crop_rect_.x, -crop_rect_.y);
    for (const auto& [rid, old_xform] : prev_root_transforms_) {
        if (doc::Layer* layer = doc.find_layer(rid)) {
            layer->common.transform = old_xform.compose(shift);
            ++layer->common.revision;
        }
    }
    for (auto& ab : doc.artboards) {
        ab.bounds.x -= crop_rect_.x;
        ab.bounds.y -= crop_rect_.y;
    }
    for (auto& g : doc.guides) {
        g.position -= (g.orientation == doc::GuideOrientation::Vertical) ? crop_rect_.x
                                                                         : crop_rect_.y;
    }
}

void CropDocumentCommand::undo(doc::Document& doc) {
    if (!captured_) {
        return;
    }
    doc.pixel_dimensions = prev_pixels_;
    doc.physical_size = prev_physical_;
    doc.artboards = prev_artboards_;
    doc.guides = prev_guides_;
    for (const auto& [rid, old_xform] : prev_root_transforms_) {
        if (doc::Layer* layer = doc.find_layer(rid)) {
            layer->common.transform = old_xform;
            ++layer->common.revision;
        }
    }
}

JsonValue CropDocumentCommand::serialize_wal_payload() const {
    JsonValue o = JsonValue::make_object();
    o["op"] = "crop_document";
    o["rect"] = rect_to_json(crop_rect_);
    return o;
}

PaintTileDeltaCommand::PaintTileDeltaCommand(Uuid layer_id, std::vector<TileDelta> deltas,
                                             std::string label)
    : layer_id_(layer_id), deltas_(std::move(deltas)), label_(std::move(label)) {}

Result<void> PaintTileDeltaCommand::validate(const doc::Document& doc) const {
    const doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    if (layer->common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "Target layer is not a raster layer"};
    }
    if (layer->common.lock_flags & doc::LockPixels) {
        return Error{ErrorCode::Locked, "Layer pixels are locked"};
    }
    return {};
}

void PaintTileDeltaCommand::execute(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    for (const auto& d : deltas_) {
        layer->raster.tiles.set_tile(d.key, d.after);
    }
    ++layer->common.revision;
}

void PaintTileDeltaCommand::undo(doc::Document& doc) {
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return;
    }
    for (const auto& d : deltas_) {
        layer->raster.tiles.set_tile(d.key, d.before);
    }
    ++layer->common.revision;
}

std::size_t PaintTileDeltaCommand::estimated_memory_bytes() const noexcept {
    return deltas_.size() * doc::TileData::kByteSize * 2U;
}

ReparentLayerCommand::ReparentLayerCommand(Uuid layer_id, std::optional<Uuid> new_parent_group_id)
    : layer_id_(layer_id), new_parent_id_(std::move(new_parent_group_id)) {}

Result<void> ReparentLayerCommand::validate(const doc::Document& doc) const {
    if (!doc.find_layer(layer_id_)) {
        return Error{ErrorCode::NotFound, "Layer not found"};
    }
    if (new_parent_id_.has_value()) {
        const doc::Layer* parent = doc.find_layer(*new_parent_id_);
        if (!parent || parent->common.kind != doc::LayerKind::Group) {
            return Error{ErrorCode::NotFound, "Target parent is not a group layer"};
        }
        if (doc.would_create_cycle(layer_id_, *new_parent_id_)) {
            return Error{ErrorCode::CycleDetected, "Reparenting would create a group cycle"};
        }
    }
    return {};
}

void ReparentLayerCommand::execute(doc::Document& doc) {
    locate_layer(doc, layer_id_, old_parent_id_, old_index_);
    if (auto* old_c = find_container(doc, old_parent_id_)) {
        std::erase(*old_c, layer_id_);
    }
    if (auto* new_c = find_container(doc, new_parent_id_)) {
        new_c->push_back(layer_id_);
    }
}

void ReparentLayerCommand::undo(doc::Document& doc) {
    if (auto* new_c = find_container(doc, new_parent_id_)) {
        std::erase(*new_c, layer_id_);
    }
    if (auto* old_c = find_container(doc, old_parent_id_)) {
        const std::size_t idx = std::min(old_index_, old_c->size());
        old_c->insert(old_c->begin() + static_cast<std::ptrdiff_t>(idx), layer_id_);
    }
}

TransactionCommand::TransactionCommand(std::string label,
                                       std::vector<std::unique_ptr<ICommand>> steps)
    : label_(std::move(label)), steps_(std::move(steps)) {}

Result<void> TransactionCommand::validate(const doc::Document& doc) const {
    // Validate sequentially on a cheap CoW snapshot to catch cross-step dependencies/cycles.
    doc::Document sandbox = doc.snapshot();
    for (const auto& step : steps_) {
        if (auto r = step->validate(sandbox); !r) {
            return r;
        }
        step->execute(sandbox);
    }
    return sandbox.validate_invariants();
}

void TransactionCommand::execute(doc::Document& doc) {
    for (auto& step : steps_) {
        step->execute(doc);
    }
}

void TransactionCommand::undo(doc::Document& doc) {
    for (auto it = steps_.rbegin(); it != steps_.rend(); ++it) {
        (*it)->undo(doc);
    }
}

std::size_t TransactionCommand::estimated_memory_bytes() const noexcept {
    std::size_t total = 0;
    for (const auto& step : steps_) {
        total += step->estimated_memory_bytes();
    }
    return total;
}

} // namespace omega::cmd
