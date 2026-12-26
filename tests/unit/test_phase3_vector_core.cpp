// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/tools/boolean_ops.hpp"
#include "omega/tools/pen_node_editor.hpp"
#include "omega/tools/vector_arrange.hpp"
#include "omega/tools/vector_shapes.hpp"

#include <cmath>

int main() {
    using namespace omega;

    {
        doc::VectorPath composite;
        composite.move_to(0,0);
        composite.line_to(20,0);
        composite.move_to(50,50);
        composite.line_to(150,50);
        composite.line_to(150,150);
        composite.close();
        auto ranges=tools::contours(composite);
        OMEGA_CHECK(ranges.size()==2);
        auto edit=tools::read_contour(composite,ranges.back());
        OMEGA_CHECK(edit.closed && edit.nodes.size()==3);
        OMEGA_CHECK(tools::NodeEditor::insert_node_at(edit,2,.25));
        OMEGA_CHECK_NEAR(edit.nodes.back().anchor.x,125,1e-8);
        OMEGA_CHECK(!edit.nodes.back().handle_in);
        tools::sculpt_node(edit,1,true);
        OMEGA_CHECK(edit.nodes[1].handle_in && edit.nodes[1].handle_out);
        auto tip=*edit.nodes[1].handle_in;
        tools::reverse_curve(edit);
        OMEGA_CHECK_NEAR(edit.nodes[2].handle_out->x,tip.x,1e-8);
        tools::reverse_curve(edit);
        tools::replace_contour(composite,ranges.back(),edit);
        OMEGA_CHECK(composite.segments[1].cmd==doc::PathCmd::LineTo);
        OMEGA_CHECK_NEAR(composite.segments[1].x1,20,1e-8);
        OMEGA_CHECK(tools::contours(composite).size()==2);
        OMEGA_CHECK(composite.segments[2].cmd==doc::PathCmd::MoveTo);
        tools::sculpt_node(edit,1,false);
        OMEGA_CHECK(!edit.nodes[1].handle_out && !edit.nodes[1].handle_in);
    }
    // 1. Parametric shapes, bounds & hit testing
    {
        const doc::VectorPath rect = tools::make_rectangle(Rect2d{10, 20, 100, 50}, 8.0);
        const Rect2d rb = tools::compute_path_bounds(rect);
        OMEGA_CHECK_NEAR(rb.x, 10.0, 1e-6);
        OMEGA_CHECK_NEAR(rb.w, 100.0, 1e-6);
        OMEGA_CHECK(tools::hit_test_path(rect, {60.0, 45.0}));
        OMEGA_CHECK(!tools::hit_test_path(rect, {5.0, 5.0}));

        const doc::VectorPath el = tools::make_ellipse(Rect2d{0, 0, 80, 40});
        OMEGA_CHECK(tools::hit_test_path(el, {40.0, 20.0}));
        OMEGA_CHECK(!tools::hit_test_path(el, {2.0, 2.0}));

        const doc::VectorPath hex = tools::make_regular_polygon({50, 50}, 30, 6);
        OMEGA_CHECK(tools::hit_test_path(hex, {50.0, 50.0}));
        const doc::VectorPath star = tools::make_star({50, 50}, 40, 16, 5);
        OMEGA_CHECK(tools::hit_test_path(star, {50.0, 50.0}));
        OMEGA_CHECK(!tools::hit_test_path(star, {100.0, 100.0}));
    }

    // 2. PenTool, NodeEditor (Cusp / Smooth / Symmetric, De Casteljau split, delete), simplify
    {
        tools::PenTool pen;
        pen.begin();
        pen.add_anchor({0, 0}, DocumentCoord{20, 0}, tools::HandleMode::Cusp);
        pen.add_anchor({60, 0}, DocumentCoord{80, 0}, tools::HandleMode::Symmetric);
        auto editable = pen.finish();
        OMEGA_CHECK(editable.nodes.size() == 2);

        // Move handle_out on Symmetric node -> handle_in mirrors opposite
        tools::NodeEditor::move_handle_out(editable, 1, {90, 10});
        OMEGA_CHECK_NEAR(editable.nodes[1].handle_in->x, 30.0, 1e-9);
        OMEGA_CHECK_NEAR(editable.nodes[1].handle_in->y, -10.0, 1e-9);

        // Switch to Smooth -> preserves handle_in length while opposing handle_out angle
        tools::NodeEditor::set_handle_mode(editable, 1, tools::HandleMode::Smooth);
        const double old_in_len = std::hypot(editable.nodes[1].handle_in->x - 60.0,
                                             editable.nodes[1].handle_in->y);
        tools::NodeEditor::move_handle_out(editable, 1, {120, 0});
        const double new_in_len = std::hypot(editable.nodes[1].handle_in->x - 60.0,
                                             editable.nodes[1].handle_in->y);
        OMEGA_CHECK_NEAR(new_in_len, old_in_len, 1e-6);
        OMEGA_CHECK_NEAR(editable.nodes[1].handle_in->y, 0.0, 1e-6);

        // De Casteljau split inserts node at t=0.5
        OMEGA_CHECK(tools::NodeEditor::insert_node_at(editable, 0, 0.5));
        OMEGA_CHECK(editable.nodes.size() == 3);
        OMEGA_CHECK(tools::NodeEditor::hit_test_anchor(editable, editable.nodes[1].anchor).value() == 1);
        OMEGA_CHECK(tools::NodeEditor::delete_node(editable, 1));
        OMEGA_CHECK(editable.nodes.size() == 2);

        const doc::VectorPath round_tripped = tools::to_vector_path(editable);
        const auto parsed_back = tools::from_vector_path(round_tripped);
        OMEGA_CHECK(parsed_back.nodes.size() == 2);

        // RDP simplification drops collinear intermediate points
        doc::VectorPath dense;
        dense.move_to(0, 0);
        for (int i = 1; i <= 20; ++i) dense.line_to(static_cast<double>(i * 5), 0.1 * (i % 2));
        const doc::VectorPath simplified = tools::simplify_path(dense, 0.5);
        OMEGA_CHECK(simplified.segments.size() < dense.segments.size());
        OMEGA_CHECK(simplified.segments.size() == 2);
    }

    // 3. Align & Distribute layers with single-step undo
    {
        doc::Document doc;
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);
        std::vector<Uuid> ids;
        const double xs[3] = {10.0, 50.0, 210.0};
        for (double x : xs) {
            doc::Layer l;
            l.common.kind = doc::LayerKind::Vector;
            l.vector.paths.push_back(tools::make_rectangle(Rect2d{x, 0, 20, 20}));
            ids.push_back(l.common.id);
            OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(l))).ok());
        }

        const std::size_t before = undo.undo_count();
        OMEGA_CHECK(tools::align_layers(doc, dispatcher, ids, tools::AlignEdge::Left).ok());
        OMEGA_CHECK(undo.undo_count() == before + 1);
        OMEGA_CHECK_NEAR(doc.find_layer(ids[1])->common.transform.tx, -40.0, 1e-6);
        OMEGA_CHECK_NEAR(doc.find_layer(ids[2])->common.transform.tx, -200.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());

        OMEGA_CHECK(tools::distribute_layers(doc, dispatcher, ids, tools::DistributeAxis::Horizontal).ok());
        // Middle layer center moves from 60 to (20 + 220)/2 = 120 (+60)
        OMEGA_CHECK_NEAR(doc.find_layer(ids[1])->common.transform.tx, 60.0, 1e-6);
        OMEGA_CHECK(undo.undo(doc).ok());
        OMEGA_CHECK_NEAR(doc.find_layer(ids[1])->common.transform.tx, 0.0, 1e-6);
    }

    // 4. Native Boolean Operations & Path Offset
    {
        const doc::VectorPath a = tools::make_rectangle(Rect2d{0, 0, 20, 20});
        const doc::VectorPath b = tools::make_rectangle(Rect2d{10, 0, 20, 20});

        const doc::VectorPath u = tools::boolean_op_native(a, b, tools::BooleanOp::Union);
        OMEGA_CHECK(tools::hit_test_path(u, {5, 10}) && tools::hit_test_path(u, {15, 10}) &&
                    tools::hit_test_path(u, {25, 10}));

        const doc::VectorPath inter = tools::boolean_op_native(a, b, tools::BooleanOp::Intersection);
        OMEGA_CHECK(!tools::hit_test_path(inter, {5, 10}) &&
                    tools::hit_test_path(inter, {15, 10}) &&
                    !tools::hit_test_path(inter, {25, 10}));

        const doc::VectorPath diff = tools::boolean_op_native(a, b, tools::BooleanOp::Difference);
        OMEGA_CHECK(tools::hit_test_path(diff, {5, 10}) &&
                    !tools::hit_test_path(diff, {15, 10}) &&
                    !tools::hit_test_path(diff, {25, 10}));

        const doc::VectorPath excl = tools::boolean_op_native(a, b, tools::BooleanOp::Exclusion);
        OMEGA_CHECK(tools::hit_test_path(excl, {5, 10}) &&
                    !tools::hit_test_path(excl, {15, 10}) &&
                    tools::hit_test_path(excl, {25, 10}));

        const doc::VectorPath grown = tools::offset_path_native(a, 5.0);
        const Rect2d gb = tools::compute_path_bounds(grown);
        OMEGA_CHECK_NEAR(gb.x, -5.0, 1e-4);
        OMEGA_CHECK_NEAR(gb.w, 30.0, 1e-4);
    }

    // 5. Gradient, EvenOdd hole & dashed stroke rendering
    {
        render::RenderSurface surf(100, 100);
        render::SoftwareRenderBackend sw;
        sw.begin_frame(surf, {1, 1, 1, 1});

        doc::VectorPath grad_rect = tools::make_rectangle(Rect2d{0, 0, 100, 40});
        doc::FillStyle lg;
        lg.kind = doc::PaintKind::LinearGradient;
        lg.linear_gradient = doc::LinearGradient{
            0, 0, 100, 0, {{0.0, {1, 0, 0, 1}}, {1.0, {0, 0, 1, 1}}}};
        sw.draw_vector_path(grad_rect, &lg, nullptr, Transform2d::identity(), 1.0f);
        OMEGA_CHECK(surf.get_pixel(5, 20).r > 200 && surf.get_pixel(5, 20).b < 40);
        OMEGA_CHECK(surf.get_pixel(95, 20).b > 200 && surf.get_pixel(95, 20).r < 40);

        // EvenOdd donut hole
        doc::VectorPath donut;
        donut.move_to(10, 50); donut.line_to(60, 50); donut.line_to(60, 95); donut.line_to(10, 95); donut.close();
        donut.move_to(25, 62); donut.line_to(45, 62); donut.line_to(45, 82); donut.line_to(25, 82); donut.close();
        doc::FillStyle eo{{0, 0.8f, 0, 1}, doc::FillRule::EvenOdd};
        sw.draw_vector_path(donut, &eo, nullptr, Transform2d::identity(), 1.0f);
        OMEGA_CHECK(surf.get_pixel(15, 70).g > 180);
        OMEGA_CHECK(surf.get_pixel(35, 72).r == 255 && surf.get_pixel(35, 72).b == 255); // white hole

        // Dashed horizontal line
        doc::VectorPath dash;
        dash.move_to(10, 45);
        dash.line_to(90, 45);
        doc::StrokeStyle st;
        st.color = {0, 0, 0, 1};
        st.width = 2.0;
        st.dash_array = {10.0, 10.0};
        sw.draw_vector_path(dash, nullptr, &st, Transform2d::identity(), 1.0f);
        OMEGA_CHECK(surf.get_pixel(14, 45).r < 20);  // inside dash
        OMEGA_CHECK(surf.get_pixel(25, 45).r == 255); // inside gap

        sw.end_frame();
    }

    return omega_test::finish("unit.phase3_vector_core");
}
