// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/canvas/viewport.hpp"
#include "omega/commands/commands.hpp"
#include "omega/document/document.hpp"
#include "omega/history/recovery_journal.hpp"
#include "omega/history/undo_stack.hpp"

#include <filesystem>
#include <fstream>

int main() {
    using namespace omega;

    // 1. Copy-on-Write SparseTileBuffer snapshot sharing
    doc::SparseTileBuffer buf;
    buf.fill_rect(10, 10, 20, 20, doc::Rgba8{255, 0, 0, 255});
    OMEGA_CHECK(buf.allocated_tile_count() == 1);
    auto orig_tile_ptr = buf.get_tile(TileKey{0, 0});
    OMEGA_CHECK(orig_tile_ptr != nullptr);
    doc::SparseTileBuffer snap = buf.snapshot();
    OMEGA_CHECK(orig_tile_ptr.use_count() >= 3); // orig_tile_ptr + buf + snap
    buf.set_pixel(10, 10, doc::Rgba8{0, 255, 0, 255});
    // Snapshot remains immutable while buf detached via CoW
    OMEGA_CHECK(snap.get_pixel(10, 10) == (doc::Rgba8{255, 0, 0, 255}));
    OMEGA_CHECK(buf.get_pixel(10, 10) == (doc::Rgba8{0, 255, 0, 255}));

    // 2. Document core, commands, revision guard, coalescing, tile-delta undo
    doc::Document doc;
    history::UndoStack undo;
    const auto wal_path = std::filesystem::temp_directory_path() / "omega_unit_test.wal";
    std::filesystem::remove(wal_path);
    history::RecoveryJournal wal(wal_path);
    history::CommandDispatcher dispatcher(undo, &wal);

    doc::Layer g1;
    g1.common.name = "Group A";
    g1.common.kind = doc::LayerKind::Group;
    const Uuid g1_id = g1.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(g1))).ok());

    doc::Layer g2;
    g2.common.name = "Group B";
    g2.common.kind = doc::LayerKind::Group;
    const Uuid g2_id = g2.common.id;
    OMEGA_CHECK(
        dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(g2), g1_id)).ok());

    // Reject cycle: moving parent Group A into child Group B
    auto cycle_res =
        dispatcher.dispatch(doc, std::make_unique<cmd::ReparentLayerCommand>(g1_id, g2_id));
    OMEGA_CHECK(!cycle_res.ok());
    OMEGA_CHECK(cycle_res.error().code == ErrorCode::CycleDetected);

    // Reject stale revision
    doc::Layer stale_layer;
    stale_layer.common.name = "Stale";
    auto stale_res = dispatcher.dispatch(
        doc, std::make_unique<cmd::AddLayerCommand>(std::move(stale_layer), std::nullopt, 0));
    OMEGA_CHECK(!stale_res.ok());
    OMEGA_CHECK(stale_res.error().code == ErrorCode::StaleRevision);

    undo.mark_saved(doc.id);
    // Transform coalescing
    const std::size_t before_coalesce = undo.undo_count();
    OMEGA_CHECK(dispatcher
                    .dispatch(doc, std::make_unique<cmd::SetLayerTransformCommand>(
                                       g1_id, Transform2d::translate(5.0, 0.0)))
                    .ok());
    OMEGA_CHECK(dispatcher
                    .dispatch(doc, std::make_unique<cmd::SetLayerTransformCommand>(
                                       g1_id, Transform2d::translate(20.0, 10.0)))
                    .ok());
    OMEGA_CHECK(undo.undo_count() == before_coalesce + 1);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(undo.at_saved_position());
    OMEGA_CHECK_NEAR(doc.find_layer(g1_id)->common.transform.tx, 0.0, 1e-9);
    OMEGA_CHECK(undo.redo(doc).ok());
    OMEGA_CHECK_NEAR(doc.find_layer(g1_id)->common.transform.tx, 20.0, 1e-9);

    OMEGA_CHECK(!undo.at_saved_position());
    undo.mark_saved(doc.id);
    OMEGA_CHECK(dispatcher.dispatch(doc,std::make_unique<cmd::SetLayerTransformCommand>(
        g1_id,Transform2d::translate(30,10))).ok());
    OMEGA_CHECK(undo.undo(doc).ok() && undo.at_saved_position());
    OMEGA_CHECK(undo.undo(doc).ok() && !undo.at_saved_position());
    OMEGA_CHECK(dispatcher.dispatch(doc,std::make_unique<cmd::SetLayerTransformCommand>(
        g1_id,Transform2d::translate(20,10))).ok());
    OMEGA_CHECK(!undo.at_saved_position() && !undo.can_redo());

    // Composite transaction + tile-delta undo
    doc::Layer rlayer;
    rlayer.common.name = "Raster";
    rlayer.common.kind = doc::LayerKind::Raster;
    const Uuid r_id = rlayer.common.id;
    OMEGA_CHECK(
        dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(rlayer))).ok());

    auto after_tile = std::make_shared<doc::TileData>();
    after_tile->pixels[0] = 200;
    after_tile->pixels[1] = 100;
    after_tile->pixels[2] = 50;
    after_tile->pixels[3] = 255;
    std::vector<cmd::TileDelta> deltas{{TileKey{0, 0}, nullptr, after_tile}};
    OMEGA_CHECK(dispatcher
                    .dispatch(doc, std::make_unique<cmd::PaintTileDeltaCommand>(r_id, deltas))
                    .ok());
    OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(0, 0).r == 200);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(0, 0).a == 0);
    OMEGA_CHECK(undo.redo(doc).ok());
    OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(0, 0).r == 200);

    // Dangling clipping reference invariant rejection
    doc.find_layer(r_id)->common.clipping_base_id = generate_uuid_v4();
    OMEGA_CHECK(!doc.validate_invariants().ok());
    doc.find_layer(r_id)->common.clipping_base_id = std::nullopt;
    OMEGA_CHECK(doc.validate_invariants().ok());

    // WAL crash-tail recovery
    {
        auto recs_before = wal.read_valid_records();
        OMEGA_CHECK(recs_before.ok() && recs_before.value().size() >= 4);
        const std::size_t valid_count = recs_before.value().size();
        // Append partial garbage simulating crash mid-write
        std::ofstream corrupt(wal_path, std::ios::binary | std::ios::app);
        const char junk[] = "OMWL\xFF\x00";
        corrupt.write(junk, sizeof(junk));
        corrupt.close();
        auto recs_after = wal.read_valid_records();
        OMEGA_CHECK(recs_after.ok() && recs_after.value().size() == valid_count);
    }
    std::filesystem::remove(wal_path);

    // ViewportController explicit coordinate round trip
    canvas::ViewportController vp;
    vp.pan = DocumentCoord{50.0, 25.0};
    vp.zoom = 2.5;
    vp.device_pixel_ratio = 2.0;
    const DocumentCoord doc_pt{120.0, 90.0};
    const ViewportCoord vp_pt = vp.doc_to_viewport(doc_pt);
    const DeviceCoord dev_pt = vp.viewport_to_device(vp_pt);
    const ViewportCoord vp_back = vp.device_to_viewport(dev_pt);
    const DocumentCoord doc_back = vp.viewport_to_doc(vp_back);
    OMEGA_CHECK_NEAR(doc_back.x, doc_pt.x, 1.0);
    OMEGA_CHECK_NEAR(doc_back.y, doc_pt.y, 1.0);

    // History cannot follow another document, even if the dispatcher is reused.
    doc::Document first, second;
    history::UndoStack stack;
    history::CommandDispatcher commands(stack);
    OMEGA_CHECK(commands.dispatch(first, std::make_unique<cmd::AddLayerCommand>(doc::Layer{})));
    OMEGA_CHECK(!stack.undo(second));
    OMEGA_CHECK(stack.undo(first));
    OMEGA_CHECK(!stack.redo(second));
    OMEGA_CHECK(second.layers.empty() && second.revision == 0);
    OMEGA_CHECK(stack.redo(first));
    OMEGA_CHECK(commands.dispatch(second, std::make_unique<cmd::AddLayerCommand>(doc::Layer{})));
    OMEGA_CHECK(stack.undo_count() == 1);
    OMEGA_CHECK(stack.undo(second));
    stack.reset(second.id); // reopening a saved copy with the same UUID
    OMEGA_CHECK(!stack.can_undo() && !stack.can_redo());

    return omega_test::finish("unit.document_commands");
}
