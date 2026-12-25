// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/canvas/snapping.hpp"
#include "omega/commands/commands.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/crop_tool.hpp"
#include "omega/tools/transform_tool.hpp"

#include <cmath>
#include <numbers>

int main() {
    using namespace omega;

    // 1. Document::create_from_physical (A4 210x297 mm @ 300 DPI)
    doc::Document doc = doc::Document::create_from_physical(
        "A4 Flyer", PhysicalSize{210.0, 297.0, PhysicalUnit::Millimeters}, 300.0, 300.0);
    OMEGA_CHECK(doc.pixel_dimensions.width == 2480);
    OMEGA_CHECK(doc.pixel_dimensions.height == 3508);
    OMEGA_CHECK(doc.artboards.size() == 1);
    OMEGA_CHECK(doc.validate_invariants().ok());

    history::UndoStack undo;
    history::CommandDispatcher dispatcher(undo);

    // 2. Artboard add/remove & undo/redo
    doc::Artboard ab2;
    ab2.name = "Back Side";
    ab2.bounds = Rect2d{2600.0, 0.0, 2480.0, 3508.0};
    const Uuid ab2_id = ab2.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddArtboardCommand>(ab2)).ok());
    OMEGA_CHECK(doc.artboards.size() == 2);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(doc.artboards.size() == 1);
    OMEGA_CHECK(undo.redo(doc).ok());
    OMEGA_CHECK(doc.find_artboard(ab2_id) != nullptr);

    // 3. Guides add/move coalescing/remove
    doc::Guide vg;
    vg.orientation = doc::GuideOrientation::Vertical;
    vg.position = 100.0;
    const Uuid vg_id = vg.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddGuideCommand>(vg)).ok());
    const std::size_t undo_before_guide_drag = undo.undo_count();
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::MoveGuideCommand>(vg_id, 120.0)).ok());
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::MoveGuideCommand>(vg_id, 150.0)).ok());
    OMEGA_CHECK(undo.undo_count() == undo_before_guide_drag + 1);
    OMEGA_CHECK_NEAR(doc.find_guide(vg_id)->position, 150.0, 1e-9);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK_NEAR(doc.find_guide(vg_id)->position, 100.0, 1e-9);
    OMEGA_CHECK(undo.redo(doc).ok());

    doc::Guide hg;
    hg.orientation = doc::GuideOrientation::Horizontal;
    hg.position = 200.0;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddGuideCommand>(hg)).ok());

    // 4. Snapping engine (guides, artboard edges/center, grid)
    canvas::SnapConfig scfg;
    scfg.tolerance_viewport_px = 10.0;
    scfg.snap_to_grid = true;
    scfg.grid_spacing_px = 16.0;
    const auto s1 = canvas::snap_point(doc, DocumentCoord{154.0, 196.0}, 1.0, scfg);
    OMEGA_CHECK(s1.snapped_x && s1.source_x == "guide");
    OMEGA_CHECK_NEAR(s1.point.x, 150.0, 1e-9);
    OMEGA_CHECK(s1.snapped_y && s1.source_y == "guide");
    OMEGA_CHECK_NEAR(s1.point.y, 200.0, 1e-9);

    // Zoom-scaled tolerance: at zoom=2.0, tol=5 doc px -> 158 should NOT snap to 150 guide
    const auto s2 = canvas::snap_point(doc, DocumentCoord{158.0, 50.0}, 2.0, scfg);
    OMEGA_CHECK(s2.source_x != "guide");

    // 5. Layer add, ReorderLayerCommand, FlipLayerCommand
    doc::Layer l1;
    l1.common.name = "Bottom";
    const Uuid l1_id = l1.common.id;
    doc::Layer l2;
    l2.common.name = "Top";
    const Uuid l2_id = l2.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(l1))).ok());
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(l2))).ok());
    OMEGA_CHECK(doc.root_layer_ids[0] == l1_id && doc.root_layer_ids[1] == l2_id);

    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::ReorderLayerCommand>(l2_id, 0)).ok());
    OMEGA_CHECK(doc.root_layer_ids[0] == l2_id && doc.root_layer_ids[1] == l1_id);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(doc.root_layer_ids[0] == l1_id);

    // 6. TransformTool drag coalescing (5 updates -> 1 undo step)
    tools::TransformTool tt;
    canvas::SnapConfig no_snap;
    no_snap.enabled = false;
    const std::size_t undo_before_drag = undo.undo_count();
    OMEGA_CHECK(tt.begin(doc, l1_id, {0.0, 0.0}, tools::TransformMode::Move).ok());
    for (int i = 1; i <= 5; ++i) {
        OMEGA_CHECK(
            tt.update(doc, dispatcher, {static_cast<double>(i * 10), 0.0}, 1.0, no_snap, false).ok());
    }
    tt.end();
    OMEGA_CHECK(undo.undo_count() == undo_before_drag + 1);
    OMEGA_CHECK_NEAR(doc.find_layer(l1_id)->common.transform.tx, 50.0, 1e-9);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK_NEAR(doc.find_layer(l1_id)->common.transform.tx, 0.0, 1e-9);

    // Flip horizontal
    OMEGA_CHECK(tools::TransformTool::flip_horizontal(doc, dispatcher, l1_id, 100.0, 100.0).ok());
    OMEGA_CHECK_NEAR(doc.find_layer(l1_id)->common.transform.a, -1.0, 1e-9);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK_NEAR(doc.find_layer(l1_id)->common.transform.a, 1.0, 1e-9);

    // Constrained rotate (15 deg increment)
    OMEGA_CHECK(tt.begin(doc, l1_id, {10.0, 0.0}, tools::TransformMode::Rotate,
                         DocumentCoord{0.0, 0.0}).ok());
    OMEGA_CHECK(tt.update(doc, dispatcher, {10.0, 3.0}, 1.0, no_snap, true).ok());
    tt.end();
    OMEGA_CHECK_NEAR(std::atan2(doc.find_layer(l1_id)->common.transform.c,
                                doc.find_layer(l1_id)->common.transform.a),
                     std::numbers::pi / 12.0, 1e-6);

    // 7. CropTool & CropDocumentCommand with lossless undo
    const int64_t orig_w = doc.pixel_dimensions.width;
    const int64_t orig_h = doc.pixel_dimensions.height;
    tools::CropTool crop;
    crop.set_rect(doc, Rect2d{100.0, 50.0, 800.0, 600.0}, 1.0, no_snap);
    OMEGA_CHECK(crop.has_rect());
    OMEGA_CHECK(crop.apply(doc, dispatcher).ok());
    OMEGA_CHECK(doc.pixel_dimensions.width == 800 && doc.pixel_dimensions.height == 600);
    OMEGA_CHECK_NEAR(doc.find_guide(vg_id)->position, 50.0, 1e-9); // 150 - 100
    OMEGA_CHECK_NEAR(doc.artboards[0].bounds.x, -100.0, 1e-9);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(doc.pixel_dimensions.width == orig_w && doc.pixel_dimensions.height == orig_h);
    OMEGA_CHECK_NEAR(doc.find_guide(vg_id)->position, 150.0, 1e-9);

    return omega_test::finish("unit.phase1_workflow");
}
