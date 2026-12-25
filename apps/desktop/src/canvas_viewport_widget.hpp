// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/canvas/snapping.hpp"
#include "omega/canvas/viewport.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/crop_tool.hpp"
#include "omega/tools/transform_tool.hpp"
#include "omega/typography/text_shaper.hpp"

#include <QWidget>
#include <functional>
#include <optional>

namespace omega::ui {

enum class ActiveTool : uint8_t { Move, Crop, Vector, Text, Zoom };

class CanvasViewportWidget final : public QWidget {
public:
    CanvasViewportWidget(doc::Document& doc, history::CommandDispatcher& dispatcher,
                         QWidget* parent = nullptr);

    void set_active_tool(ActiveTool tool);
    void set_selected_layer(std::optional<Uuid> layer_id);
    void set_show_rulers(bool show);
    void set_show_guides(bool show);
    void set_snap_enabled(bool enabled);
    void set_zoom(double zoom);
    void reset_view();
    [[nodiscard]] double zoom() const noexcept { return viewport_.zoom; }
    [[nodiscard]] tools::CropTool& crop_tool() noexcept { return crop_tool_; }

    std::function<void()> on_state_changed;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    doc::Document& doc_;
    history::CommandDispatcher& dispatcher_;
    canvas::ViewportController viewport_;
    canvas::SnapConfig snap_cfg_;
    tools::TransformTool transform_tool_;
    tools::CropTool crop_tool_;
    typo::TextShaper shaper_;
    ActiveTool active_tool_ = ActiveTool::Move;
    std::optional<Uuid> selected_layer_id_;
    bool show_rulers_ = true;
    bool show_guides_ = true;
    bool panning_ = false;
    bool cropping_ = false;
    QPointF last_mouse_pos_;
    DocumentCoord crop_start_doc_{};
    canvas::SnapResult last_snap_{};
};

} // namespace omega::ui
