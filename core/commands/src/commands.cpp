// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/commands/commands.hpp"

#include <algorithm>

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
