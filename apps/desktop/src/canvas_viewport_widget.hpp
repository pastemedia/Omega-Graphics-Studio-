// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/canvas/snapping.hpp"
#include "omega/canvas/viewport.hpp"
#include "omega/compositor/develop_pipeline.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/brush_engine.hpp"
#include "omega/tools/crop_tool.hpp"
#include "omega/tools/pen_node_editor.hpp"
#include "omega/tools/retouch_engine.hpp"
#include "omega/tools/selection_engine.hpp"
#include "omega/tools/transform_tool.hpp"
#include "omega/typography/text_shaper.hpp"

#include <QWidget>
#include <functional>
#include <optional>
#include <set>

namespace omega::ui {

enum class ActiveTool : uint8_t {
    Move,
    Brush,
    Eraser,
    CloneStamp,
    Heal,
    SelectRect,
    SelectEllipse,
    MagicWand,
    Pen,
    NodeEdit,
    Shape,
    Text,
    Crop,
    Hand,
    Zoom, Lasso, PolygonLasso, SelectBrush, Pencil, Eyedropper, Bucket, BackgroundEraser,
    Blur, Sharpen, Dodge, Burn, Smudge, Sponge, Patch, Warp, Line, Dimension
};

enum class ShapeToolKind : uint8_t { Rectangle, RoundedRect, Ellipse, Polygon, Star };

Rect2d object_box(const doc::Document& d,const doc::Layer& l);
class CanvasViewportWidget final : public QWidget {
public:
    CanvasViewportWidget(doc::Document& doc, history::CommandDispatcher& dispatcher,
                         QWidget* parent = nullptr);

    void set_active_tool(ActiveTool tool);
    using GradientCommit=std::function<void(const doc::Layer&)>;
    void arm_gradient(bool radial,std::vector<doc::GradientStop> stops,GradientCommit commit);
    void select_objects(std::vector<Uuid> ids);
    std::vector<Uuid> objects() const;
    Rect2d bounds() const;
    void transform_objects(Transform2d delta);
    const auto& pixel_selection() const { return selection_; }
    void modify_selection(int op);
    std::function<void(QColor)> sampled;
    std::function<void(ActiveTool,const std::vector<DocumentCoord>&)> paint_action;
    void finish_stroke();
    std::vector<DocumentCoord> stroke_;
    bool tracing_=false;
    [[nodiscard]] ActiveTool active_tool() const noexcept { return active_tool_; }
    void set_selected_layer(std::optional<Uuid> layer_id);
    [[nodiscard]] std::optional<Uuid> selected_layer() const noexcept { return selected_layer_id_; }
    void set_key_object(std::optional<Uuid> layer_id);
    [[nodiscard]] std::optional<Uuid> key_object() const noexcept { return key_object_id_; }
    [[nodiscard]] std::optional<Rect2d> active_selection_rect() const noexcept;
    void set_show_rulers(bool show);
    void set_show_guides(bool show);
    void set_snap_enabled(bool enabled);
    void set_smart_guides_enabled(bool enabled);
    [[nodiscard]] bool smart_guides_enabled() const noexcept { return snap_cfg_.snap_to_objects; }
    void set_zoom(double zoom);
    void reset_view();
    void fit_page();
    void centre_on(DocumentCoord point);
    std::function<void(Uuid)> on_edit_text;
    std::function<void(Uuid,std::size_t,doc::VectorPath)> on_curve;
    void zoom_at(double level, QPointF anchor);
    std::function<void(DocumentCoord,std::optional<Uuid>)> on_add_text;
    std::optional<Uuid> editing_text;
    QPointF canvas_position(DocumentCoord point) const;

    std::function<void(double)> size_changed;
    void set_brush_size(double px);
    float brush_opacity() const {return brush_settings_.opacity;}
    double brush_hardness() const {return brush_settings_.hardness;}
    bool local_brush() const {
        return active_tool_==ActiveTool::SelectBrush ||
            (active_tool_>=ActiveTool::Blur && active_tool_<=ActiveTool::Warp);
    }
    [[nodiscard]] double brush_size() const noexcept { return brush_settings_.size_px; }
    void set_brush_hardness(double h);
    void set_brush_opacity(float op);
    void set_brush_color(doc::ColorRgba color);

    void set_vertices(int count){vertices_=count;}
    void set_shape_kind(ShapeToolKind kind);
    void set_shape_fill_color(doc::ColorRgba color);
    void set_shape_stroke_color(doc::ColorRgba color);
    void set_shape_stroke_width(double width_px);

    void set_soft_proof(bool on);
    void set_gamut_warning(bool on);
    void set_live_develop(const compositor::DevelopSettings& settings);
    void set_split_view(bool on);
    [[nodiscard]] bool split_view() const noexcept { return split_view_; }

    void reset_document_state();
    void clear_selection();
    [[nodiscard]] bool has_selection() const noexcept;
    enum class NodeAction { Next, All, Smooth, Corner, Split, Remove, Reverse, Toggle, Position, AlignX, AlignY, Nudge };
    void edit_nodes(NodeAction action, double dx=0, double dy=0);
    void finish_pen_path(bool closed=false);
    void cancel_pen_path();

    [[nodiscard]] double zoom() const noexcept { return viewport_.zoom; }
    std::optional<Uuid> find_target_raster_layer() const;
    double crop_ratio=0.;
    [[nodiscard]] tools::CropTool& crop_tool() noexcept { return crop_tool_; }

    std::function<void()> on_state_changed;
    std::function<void(const render::RenderSurface&, const Rect2d&)> on_frame_rendered;
    std::function<void(DocumentCoord)> on_cursor_moved;

protected:
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    std::vector<Uuid> extra_;
    struct GradientDrag {
        bool radial;
        std::vector<doc::GradientStop> stops;
        GradientCommit commit;
        doc::Revision revision;
        std::optional<DocumentCoord> start;
        DocumentCoord end{};
        std::optional<size_t> path;
    };
    std::optional<GradientDrag> gradient_;
    void cancel_gradient();
    void move_gradient(DocumentCoord point,bool constrain);
    bool apply_gradient(doc::Layer& layer) const;
    int handle_=-1;
    Rect2d start_box_{};
    Transform2d preview_{};
    std::array<DocumentCoord,9> handles() const;
    void drag_objects(DocumentCoord pt,bool constrain);
    void overlay(QPainter& painter);
    std::optional<Uuid> pick_layer(DocumentCoord point);

    std::optional<Uuid> find_target_vector_layer() const noexcept;
    void commit_vector_layer(doc::VectorPath path, const std::string& name);

    doc::Document& doc_;
    history::CommandDispatcher& dispatcher_;
    canvas::ViewportController viewport_;
    canvas::SnapConfig snap_cfg_;
    tools::TransformTool transform_tool_;
    tools::CropTool crop_tool_;
    tools::BrushEngine brush_engine_;
    tools::BrushSettings brush_settings_;
    std::optional<tools::SelectionMask> selection_;
    typo::TextShaper shaper_;
    ActiveTool active_tool_ = ActiveTool::Move;
    doc::VectorPath shape_path(Rect2d box) const;
    int vertices_=5;
    ShapeToolKind shape_kind_ = ShapeToolKind::Rectangle;
    doc::ColorRgba shape_fill_{0.24f, 0.52f, 0.94f, 1.0f};
    doc::ColorRgba shape_stroke_{0.10f, 0.12f, 0.16f, 1.0f};
    double shape_stroke_width_ = 2.0;

    std::optional<Uuid> selected_layer_id_;
    std::optional<Uuid> key_object_id_;
    std::optional<DocumentCoord> retouch_source_;
    bool fitting_ = true;
    bool show_rulers_ = true;
    bool show_guides_ = true;
    bool soft_proof_ = false;
    bool gamut_warning_ = false;
    compositor::DevelopSettings live_develop_{};
    bool split_view_ = false;
    double split_ratio_ = 0.5;
    bool dragging_split_ = false;

    bool panning_ = false;
    bool space_pan_ = false;
    bool cropping_ = false;
    bool selecting_ = false;
    bool selecting_ellipse_ = false;
    bool drawing_shape_ = false;

    bool pen_active_ = false;
    bool pen_drag_=false;
    tools::EditableBezierPath pen_preview_{};
    std::optional<std::size_t> dragging_node_idx_;
    std::set<std::size_t> chosen_;
    std::size_t path_index_=0, contour_index_=0;
    tools::EditableBezierPath node_preview_, node_start_;
    doc::Revision drag_revision_{};
    void commit_nodes(const tools::EditableBezierPath& edit);
    void reset_nodes();
    void drag_node(DocumentCoord point, Qt::KeyboardModifiers modifiers);
    std::optional<tools::ContourRange> active_range(const doc::Layer& layer) const;
    Uuid node_layer_{};
    int node_part_=0;
    bool node_changed_=false;
    DocumentCoord node_last_doc_{};

    QPointF last_mouse_pos_;
    DocumentCoord cursor_doc_{};
    DocumentCoord crop_start_doc_{};
    DocumentCoord drag_start_doc_{};
    Rect2d drag_preview_rect_{};
    canvas::SnapResult last_snap_{};
};

} // namespace omega::ui
