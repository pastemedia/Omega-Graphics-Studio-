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

private:
    Uuid layer_id_;
    float prev_opacity_ = 1.0f;
    float next_opacity_ = 1.0f;
    bool has_prev_ = false;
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
