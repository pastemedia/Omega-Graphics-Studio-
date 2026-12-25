// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace omega::cmd {

class ICommand {
public:
    virtual ~ICommand() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::optional<doc::Revision> expected_revision() const noexcept {
        return std::nullopt;
    }
    [[nodiscard]] virtual Result<void> validate(const doc::Document& doc) const = 0;
    virtual void execute(doc::Document& doc) = 0;
    virtual void undo(doc::Document& doc) = 0;
    [[nodiscard]] virtual bool can_coalesce_with(const ICommand&) const noexcept { return false; }
    virtual void coalesce_from(const ICommand&) {}
    [[nodiscard]] virtual std::size_t estimated_memory_bytes() const noexcept { return 128; }
    [[nodiscard]] virtual JsonValue serialize_wal_payload() const {
        return JsonValue::make_object();
    }
};

class AddLayerCommand final : public ICommand {
public:
    AddLayerCommand(doc::Layer layer, std::optional<Uuid> parent_group_id = std::nullopt,
                    std::optional<doc::Revision> expected_rev = std::nullopt);
    std::string name() const override { return "Add Layer"; }
    std::optional<doc::Revision> expected_revision() const noexcept override { return expected_; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;
    const Uuid& layer_id() const noexcept { return layer_.common.id; }

private:
    doc::Layer layer_;
    std::optional<Uuid> parent_group_id_;
    std::optional<doc::Revision> expected_;
};

class RemoveLayerCommand final : public ICommand {
public:
    explicit RemoveLayerCommand(Uuid layer_id,
                                std::optional<doc::Revision> expected_rev = std::nullopt);
    std::string name() const override { return "Remove Layer"; }
    std::optional<doc::Revision> expected_revision() const noexcept override { return expected_; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid layer_id_;
    std::optional<doc::Revision> expected_;
    std::optional<doc::Layer> saved_layer_;
    std::optional<Uuid> saved_parent_id_;
    std::size_t saved_index_ = 0;
};

class SetLayerTransformCommand final : public ICommand {
public:
    SetLayerTransformCommand(Uuid layer_id, Transform2d next_transform);
    std::string name() const override { return "Transform Layer"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    bool can_coalesce_with(const ICommand& prev) const noexcept override;
    void coalesce_from(const ICommand& newer) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid layer_id_;
    Transform2d prev_transform_{};
    Transform2d next_transform_{};
    bool has_prev_ = false;
};

class SetLayerOpacityCommand final : public ICommand {
public:
    SetLayerOpacityCommand(Uuid layer_id, float next_opacity);
    std::string name() const override { return "Set Opacity"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    bool can_coalesce_with(const ICommand& prev) const noexcept override;
    void coalesce_from(const ICommand& newer) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid layer_id_;
    float prev_opacity_ = 1.0f;
    float next_opacity_ = 1.0f;
    bool has_prev_ = false;
};

class ReorderLayerCommand final : public ICommand {
public:
    ReorderLayerCommand(Uuid layer_id, std::size_t new_index);
    std::string name() const override { return "Reorder Layer"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid layer_id_;
    std::size_t new_index_ = 0;
    std::optional<Uuid> parent_id_;
    std::size_t old_index_ = 0;
};

class FlipLayerCommand final : public ICommand {
public:
    FlipLayerCommand(Uuid layer_id, bool horizontal, double pivot_x, double pivot_y);
    std::string name() const override { return horizontal_ ? "Flip Horizontal" : "Flip Vertical"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid layer_id_;
    bool horizontal_ = true;
    double pivot_x_ = 0.0;
    double pivot_y_ = 0.0;
    Transform2d prev_transform_{};
    bool has_prev_ = false;
};

class AddArtboardCommand final : public ICommand {
public:
    explicit AddArtboardCommand(doc::Artboard artboard);
    std::string name() const override { return "Add Artboard"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    doc::Artboard artboard_;
};

class RemoveArtboardCommand final : public ICommand {
public:
    explicit RemoveArtboardCommand(Uuid artboard_id);
    std::string name() const override { return "Remove Artboard"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid artboard_id_;
    std::optional<doc::Artboard> saved_artboard_;
    std::size_t saved_index_ = 0;
};

class AddGuideCommand final : public ICommand {
public:
    explicit AddGuideCommand(doc::Guide guide);
    std::string name() const override { return "Add Guide"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    doc::Guide guide_;
};

class MoveGuideCommand final : public ICommand {
public:
    MoveGuideCommand(Uuid guide_id, double next_position);
    std::string name() const override { return "Move Guide"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    bool can_coalesce_with(const ICommand& prev) const noexcept override;
    void coalesce_from(const ICommand& newer) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid guide_id_;
    double prev_position_ = 0.0;
    double next_position_ = 0.0;
    bool has_prev_ = false;
};

class RemoveGuideCommand final : public ICommand {
public:
    explicit RemoveGuideCommand(Uuid guide_id);
    std::string name() const override { return "Remove Guide"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Uuid guide_id_;
    std::optional<doc::Guide> saved_guide_;
    std::size_t saved_index_ = 0;
};

class CropDocumentCommand final : public ICommand {
public:
    explicit CropDocumentCommand(Rect2d crop_rect);
    std::string name() const override { return "Crop Document"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    JsonValue serialize_wal_payload() const override;

private:
    Rect2d crop_rect_;
    PixelSize prev_pixels_{};
    PhysicalSize prev_physical_{};
    std::vector<doc::Artboard> prev_artboards_;
    std::vector<doc::Guide> prev_guides_;
    std::vector<std::pair<Uuid, Transform2d>> prev_root_transforms_;
    bool captured_ = false;
};

struct TileDelta {
    TileKey key;
    std::shared_ptr<const doc::TileData> before;
    std::shared_ptr<const doc::TileData> after;
};

class PaintTileDeltaCommand final : public ICommand {
public:
    PaintTileDeltaCommand(Uuid layer_id, std::vector<TileDelta> deltas, std::string label = "Paint");
    std::string name() const override { return label_; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    std::size_t estimated_memory_bytes() const noexcept override;

private:
    Uuid layer_id_;
    std::vector<TileDelta> deltas_;
    std::string label_;
};

class ReparentLayerCommand final : public ICommand {
public:
    ReparentLayerCommand(Uuid layer_id, std::optional<Uuid> new_parent_group_id);
    std::string name() const override { return "Reparent Layer"; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;

private:
    Uuid layer_id_;
    std::optional<Uuid> new_parent_id_;
    std::optional<Uuid> old_parent_id_;
    std::size_t old_index_ = 0;
};

class TransactionCommand final : public ICommand {
public:
    explicit TransactionCommand(std::string label, std::vector<std::unique_ptr<ICommand>> steps);
    std::string name() const override { return label_; }
    Result<void> validate(const doc::Document& doc) const override;
    void execute(doc::Document& doc) override;
    void undo(doc::Document& doc) override;
    std::size_t estimated_memory_bytes() const noexcept override;

private:
    std::string label_;
    std::vector<std::unique_ptr<ICommand>> steps_;
};

} // namespace omega::cmd
