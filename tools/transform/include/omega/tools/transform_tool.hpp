// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/canvas/snapping.hpp"
#include "omega/history/undo_stack.hpp"

#include <optional>

namespace omega::tools {

enum class TransformMode : uint8_t { Move, Scale, Rotate };

class TransformTool {
public:
    Result<void> begin(const doc::Document& doc, Uuid layer_id, DocumentCoord anchor_doc,
                       TransformMode mode, std::optional<DocumentCoord> pivot_doc = std::nullopt);

    Result<canvas::SnapResult> update(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                      DocumentCoord current_doc, double zoom,
                                      const canvas::SnapConfig& snap_cfg, bool constrain = false);

    void end() noexcept;
    [[nodiscard]] bool is_active() const noexcept { return active_; }

    static Result<void> flip_horizontal(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                        Uuid layer_id, double pivot_x, double pivot_y);
    static Result<void> flip_vertical(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                      Uuid layer_id, double pivot_x, double pivot_y);

private:
    bool active_ = false;
    bool has_emitted_ = false;
    Uuid layer_id_{};
    TransformMode mode_ = TransformMode::Move;
    Transform2d initial_transform_{};
    Rect2d initial_bounds_{};
    bool has_bounds_ = false;
    DocumentCoord anchor_doc_{};
    DocumentCoord pivot_doc_{};
};

} // namespace omega::tools
