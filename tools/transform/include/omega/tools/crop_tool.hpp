// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/canvas/snapping.hpp"
#include "omega/history/undo_stack.hpp"

namespace omega::tools {

class CropTool {
public:
    canvas::SnapResult set_rect(const doc::Document& doc, Rect2d proposed_rect, double zoom,
                                const canvas::SnapConfig& snap_cfg);
    Result<void> apply(doc::Document& doc, history::CommandDispatcher& dispatcher);
    void clear() noexcept { has_rect_ = false; }

    [[nodiscard]] bool has_rect() const noexcept { return has_rect_; }
    [[nodiscard]] const Rect2d& rect() const noexcept { return rect_; }

private:
    bool has_rect_ = false;
    Rect2d rect_{};
};

} // namespace omega::tools
