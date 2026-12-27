// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/canvas/snapping.hpp"
#include "omega/commands/commands.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/transform_tool.hpp"
#include "omega/tools/vector_arrange.hpp"
#include "omega/tools/vector_shapes.hpp"

#include <cmath>
#include <numbers>

namespace {
using namespace omega;

Uuid add_rect_layer(doc::Document& doc, history::CommandDispatcher& dispatcher,
                    const std::string& name, Rect2d rect, double stroke_w = 0.0,
                    uint32_t lock_flags = doc::LockNone) {
    doc::Layer l;
    l.common.name = name;
    l.common.kind = doc::LayerKind::Vector;
    l.common.lock_flags = lock_flags;
    doc::VectorPath vp = tools::make_rectangle(rect);
    if (stroke_w > 0.0) {
        vp.stroke = doc::StrokeStyle{doc::ColorRgba{0.0f, 0.0f, 0.0f, 1.0f}, stroke_w};
    }
    l.vector.paths.push_back(std::move(vp));
    const Uuid id = l.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(l))).ok());
    return id;
}

Rect2d bounds_of(const doc::Document& doc, const Uuid& id, bool preview = false) {
    const doc::Layer* l = doc.find_layer(id);
    if (!l) return Rect2d{};
    return tools::compute_layer_world_bounds(doc, *l, preview);
}
} // namespace

int main() {
    using namespace omega;

    // 1. World bounds across all layer kinds (stroke preview, Text, SmartObject, Group, Adjustment)
    {
        doc::Document doc;
        doc.pixel_dimensions = PixelSize{800, 600};
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        const Uuid v_id = add_rect_layer(doc, dispatcher, "Stroked", Rect2d{100, 50, 40, 30}, 10.0);
        const Rect2d geom_b = bounds_of(doc, v_id, false);
        const Rect2d prev_b = bounds_of(doc, v_id, true);
        OMEGA_CHECK_NEAR(geom_b.x, 100.0, 1e-6);
        OMEGA_CHECK_NEAR(geom_b.w, 40.0, 1e-6);
        OMEGA_CHECK_NEAR(prev_b.x, 95.0, 1e-6);
        OMEGA_CHECK_NEAR(prev_b.y, 45.0, 1e-6);
        OMEGA_CHECK_NEAR(prev_b.w, 50.0, 1e-6);
        OMEGA_CHECK_NEAR(prev_b.h, 40.0, 1e-6);

        doc::Layer text_frame;
        text_frame.common.name = "TextFrame";
        text_frame.common.kind = doc::LayerKind::Text;
        text_frame.text.layout_mode = doc::TextLayoutMode::Frame;
        text_frame.text.origin_x = 20.0;
        text_frame.text.origin_y = 30.0;
        text_frame.text.frame_width = 120.0;
        text_frame.text.frame_height = 60.0;
        const Uuid tf_id = text_frame.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(text_frame))).ok());
        const Rect2d tf_b = bounds_of(doc, tf_id);
        OMEGA_CHECK_NEAR(tf_b.x, 20.0, 1e-6);
        OMEGA_CHECK_NEAR(tf_b.w, 120.0, 1e-6);

        doc::Layer so;
        so.common.name = "Smart";
        so.common.kind = doc::LayerKind::SmartObject;
        so.smart_object.natural_width = 200;
        so.smart_object.natural_height = 150;
        const Uuid so_id = so.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(so))).ok());
        const Rect2d so_b = bounds_of(doc, so_id);
        OMEGA_CHECK_NEAR(so_b.w, 200.0, 1e-6);
        OMEGA_CHECK_NEAR(so_b.h, 150.0, 1e-6);

        doc::Layer grp;
        grp.common.name = "Group";
        grp.common.kind = doc::LayerKind::Group;
        grp.group.child_ids = {v_id, tf_id};
        const Uuid grp_id = grp.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(grp))).ok());
        const Rect2d grp_b = bounds_of(doc, grp_id);
        OMEGA_CHECK_NEAR(grp_b.x, 20.0, 1e-6);
        OMEGA_CHECK_NEAR(grp_b.right(), 140.0, 1e-6);

        doc::Layer adj;
        adj.common.name = "Adj";
        adj.common.kind = doc::LayerKind::Adjustment;
        const Uuid adj_id = adj.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(adj))).ok());
        OMEGA_CHECK(bounds_of(doc, adj_id).empty());
    }

    // 2. Align across references: SelectionBounds, KeyObject, First/Last, Artboard, Canvas, ActiveSelection + Lock + Pixel Snap
    {
        doc::Document doc;
        doc.pixel_dimensions = PixelSize{600, 400};
        doc::Artboard ab;
        ab.name = "AB1";
        ab.bounds = Rect2d{50.0, 20.0, 400.0, 300.0};
        doc.artboards.push_back(ab);

        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        const Uuid a = add_rect_layer(doc, dispatcher, "A", Rect2d{100.4, 80.0, 40.0, 20.0});
        const Uuid b = add_rect_layer(doc, dispatcher, "B", Rect2d{220.0, 110.0, 60.0, 50.0});
        const Uuid locked = add_rect_layer(doc, dispatcher, "Locked", Rect2d{300.0, 140.0, 20.0, 20.0},
                                           0.0, doc::LockPosition);

        // KeyObject: A stays completely stationary; Locked is skipped
        tools::AlignOptions ko;
        ko.reference = tools::AlignReference::KeyObject;
        ko.key_object_id = a;
        const std::size_t before = undo.undo_count();
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {a, b, locked},
                                                 tools::AlignEdge::Right, ko).ok());
        OMEGA_CHECK(undo.undo_count() == before + 1);
        OMEGA_CHECK_NEAR(bounds_of(doc, a).x, 100.4, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, b).right(), 140.4, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, locked).x, 300.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // FirstSelected
        tools::AlignOptions first_opt;
        first_opt.reference = tools::AlignReference::FirstSelected;
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {a, b},
                                                 tools::AlignEdge::Top, first_opt).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, b).y, 80.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // LastSelected
        tools::AlignOptions last_opt;
        last_opt.reference = tools::AlignReference::LastSelected;
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {a, b},
                                                 tools::AlignEdge::Bottom, last_opt).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, a).bottom(), 160.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Artboard CenterX (single layer allowed)
        tools::AlignOptions ab_opt;
        ab_opt.reference = tools::AlignReference::Artboard;
        ab_opt.artboard_id = ab.id;
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {b},
                                                 tools::AlignEdge::CenterX, ab_opt).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, b).x + 30.0, 250.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Canvas CenterY
        tools::AlignOptions c_opt;
        c_opt.reference = tools::AlignReference::Canvas;
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {b},
                                                 tools::AlignEdge::CenterY, c_opt).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, b).y + 25.0, 200.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // ActiveSelection + snap_to_pixel_grid
        tools::AlignOptions sel_opt;
        sel_opt.reference = tools::AlignReference::ActiveSelection;
        sel_opt.active_selection_rect = Rect2d{10.4, 20.6, 200.0, 100.0};
        sel_opt.snap_to_pixel_grid = true;
        OMEGA_CHECK(tools::align_layers_advanced(doc, dispatcher, {a},
                                                 tools::AlignEdge::Left, sel_opt).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, a).x, 10.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());
    }

    // 3. Distribution modes (variable-width spacing, fixed-px anchored to Key Object, Artboard span)
    {
        doc::Document doc;
        doc.pixel_dimensions = PixelSize{500, 400};
        doc::Artboard ab;
        ab.bounds = Rect2d{0.0, 0.0, 300.0, 300.0};
        doc.artboards.push_back(ab);

        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        const Uuid a = add_rect_layer(doc, dispatcher, "A", Rect2d{10.0, 10.0, 20.0, 20.0});
        const Uuid b = add_rect_layer(doc, dispatcher, "B", Rect2d{100.0, 20.0, 60.0, 30.0});
        const Uuid c = add_rect_layer(doc, dispatcher, "C", Rect2d{250.0, 30.0, 20.0, 40.0});

        // HorizontalSpacing (equal gap across selection span [10, 270]; sum_w=100; gap=(260-100)/2=80)
        OMEGA_CHECK(tools::distribute_layers_advanced(
                        doc, dispatcher, {a, b, c}, tools::DistributeMode::HorizontalSpacing).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, a).x, 10.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, b).x, 110.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, c).x, 250.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Fixed-px HorizontalSpacing anchored to Key Object B (B stays at x=100, w=60)
        tools::DistributeOptions fix;
        fix.reference = tools::AlignReference::KeyObject;
        fix.key_object_id = b;
        fix.fixed_spacing_px = 15.0;
        OMEGA_CHECK(tools::distribute_layers_advanced(
                        doc, dispatcher, {a, b, c}, tools::DistributeMode::HorizontalSpacing, fix).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, b).x, 100.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, a).right(), 85.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, c).x, 175.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // LeftEdges across Artboard [0, 300]
        tools::DistributeOptions ab_d;
        ab_d.reference = tools::AlignReference::Artboard;
        OMEGA_CHECK(tools::distribute_layers_advanced(
                        doc, dispatcher, {a, b, c}, tools::DistributeMode::LeftEdges, ab_d).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, a).x, 0.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, c).right(), 300.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, b).x, 140.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());
    }

    // 4. Match Size, Grid Arrange, Radial Arrange, and Z-Order
    {
        doc::Document doc;
        doc.pixel_dimensions = PixelSize{600, 600};
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        const Uuid l0 = add_rect_layer(doc, dispatcher, "L0", Rect2d{20.0, 20.0, 40.0, 20.0});
        const Uuid l1 = add_rect_layer(doc, dispatcher, "L1", Rect2d{120.0, 25.0, 80.0, 60.0});
        const Uuid l2 = add_rect_layer(doc, dispatcher, "L2", Rect2d{18.0, 150.0, 50.0, 30.0});
        const Uuid l3 = add_rect_layer(doc, dispatcher, "L3", Rect2d{130.0, 155.0, 40.0, 40.0});

        // Match Size Both to Selection max (80 x 60)
        OMEGA_CHECK(tools::match_layer_sizes(doc, dispatcher, {l0, l1},
                                             tools::MatchSizeMode::Both).ok());
        OMEGA_CHECK_NEAR(bounds_of(doc, l0).w, 80.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, l0).h, 60.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Arrange in 2x2 Grid with gap=10
        tools::GridArrangeOptions gopt;
        gopt.columns = 2;
        gopt.gap_x = 10.0;
        gopt.gap_y = 10.0;
        gopt.uniform_cell_size = true;
        gopt.cell_align_x = tools::AlignEdge::Left;
        gopt.cell_align_y = tools::AlignEdge::Top;
        OMEGA_CHECK(tools::arrange_in_grid(doc, dispatcher, {l3, l0, l2, l1}, gopt).ok());
        // Reading order: l0, l1 (row 0), l2, l3 (row 1); union origin (18, 20), cell 80x60
        OMEGA_CHECK_NEAR(bounds_of(doc, l0).x, 18.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, l1).x, 108.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, l2).y, 90.0, 1e-6);
        OMEGA_CHECK_NEAR(bounds_of(doc, l3).x, 108.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Arrange in Circle with rotate_to_tangent
        tools::RadialArrangeOptions ropt;
        ropt.center = DocumentCoord{300.0, 300.0};
        ropt.radius = 100.0;
        ropt.start_angle_deg = 0.0;
        ropt.sweep_angle_deg = 360.0;
        ropt.rotate_to_tangent = true;
        OMEGA_CHECK(tools::arrange_in_circle(doc, dispatcher, {l0, l1, l2, l3}, ropt).ok());
        const Rect2d b0 = bounds_of(doc, l0);
        OMEGA_CHECK_NEAR(b0.x + b0.w * 0.5, 400.0, 1e-4);
        OMEGA_CHECK_NEAR(b0.y + b0.h * 0.5, 300.0, 1e-4);
        const auto& xf0 = doc.find_layer(l0)->common.transform;
        OMEGA_CHECK_NEAR(std::atan2(xf0.c, xf0.a), std::numbers::pi * 0.5, 1e-4);
        OMEGA_CHECK(undo.undo(doc).ok());

        // Z-Order actions
        OMEGA_CHECK(tools::arrange_z_order(doc, dispatcher, {l0},
                                           tools::ZOrderAction::BringToFront).ok());
        OMEGA_CHECK(doc.root_layer_ids.back() == l0);
        OMEGA_CHECK(undo.undo(doc).ok());
        OMEGA_CHECK(doc.root_layer_ids.front() == l0);
    }

    // 5. Smart Guides & Equal-Spacing Snapping via snap_layer_rect & TransformTool
    {
        doc::Document doc;
        doc.pixel_dimensions = PixelSize{800, 600};
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        const Uuid left = add_rect_layer(doc, dispatcher, "Left", Rect2d{0.0, 100.0, 40.0, 40.0});
        const Uuid right = add_rect_layer(doc, dispatcher, "Right", Rect2d{200.0, 100.0, 40.0, 40.0});
        const Uuid mid = add_rect_layer(doc, dispatcher, "Mid", Rect2d{100.0, 100.0, 40.0, 40.0});
        (void)left;
        (void)right;

        canvas::SnapConfig cfg;
        cfg.tolerance_viewport_px = 8.0;
        cfg.snap_to_objects = true;
        cfg.snap_to_equal_spacing = true;

        // Centered between [0..40] and [200..240] -> target x = 100 (equal 60 px gap on both sides)
        const auto eq = canvas::snap_layer_rect(doc, mid, Rect2d{104.0, 100.0, 40.0, 40.0}, 1.0, cfg);
        OMEGA_CHECK(eq.snapped_x);
        OMEGA_CHECK_NEAR(eq.point.x, 100.0, 1e-6);
        OMEGA_CHECK(eq.source_x == "equal-spacing");
        bool saw_60 = false;
        for (const auto& gl : eq.smart_guides) {
            if (gl.is_spacing && gl.label == "60 px") saw_60 = true;
        }
        OMEGA_CHECK(saw_60);

        // Extending gap between Left (0..40) and Mid (100..140) -> gap=60, Right snaps to 200
        const auto ext = canvas::snap_layer_rect(doc, right, Rect2d{203.0, 102.0, 40.0, 40.0}, 1.0, cfg);
        OMEGA_CHECK(ext.snapped_x);
        OMEGA_CHECK_NEAR(ext.point.x, 200.0, 1e-6);
        OMEGA_CHECK(ext.snapped_y);
        OMEGA_CHECK_NEAR(ext.point.y, 100.0, 1e-6);

        // TransformTool integration returns Smart Guides during Move
        tools::TransformTool tt;
        OMEGA_CHECK(tt.begin(doc, mid, DocumentCoord{120.0, 120.0}, tools::TransformMode::Move).ok());
        auto upd = tt.update(doc, dispatcher, DocumentCoord{123.0, 120.0}, 1.0, cfg, false);
        OMEGA_CHECK(upd.ok());
        OMEGA_CHECK(upd.value().snapped_x);
        OMEGA_CHECK(!upd.value().smart_guides.empty());
        tt.end();

        // Multi-layer snap_layers_rect excludes both moving layers ({mid, right}) and snaps to Left (x=0)
        const auto multi_s = canvas::snap_layers_rect(
            doc, {mid, right}, Rect2d{3.0, 100.0, 140.0, 40.0}, 1.0, cfg);
        OMEGA_CHECK(multi_s.snapped_x);
        OMEGA_CHECK_NEAR(multi_s.point.x, 0.0, 1e-6);
        OMEGA_CHECK(multi_s.source_x == "object-left");
    }

    return omega_test::finish("unit.advanced_align_distribute");
}
