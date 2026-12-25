// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/compositor/tile_pyramid.hpp"
#include "omega/document/document.hpp"
#include "omega/document/tile_cache.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/render/render_backend.hpp"
#include "omega/tools/brush_engine.hpp"
#include "omega/tools/selection_engine.hpp"

#include <filesystem>

int main() {
    using namespace omega;

    // 1. TileSpillCache LRU eviction, zlib disk compression, and rehydration
    {
        const auto spill_dir = std::filesystem::temp_directory_path() / "omega_p2_spill_test";
        std::filesystem::remove_all(spill_dir);
        doc::TileSpillCache cache(spill_dir, doc::TileData::kByteSize * 2U);

        auto mk_tile = [](uint8_t r, uint8_t g, uint8_t b) {
            auto t = std::make_shared<doc::TileData>();
            for (std::size_t i = 0; i < doc::TileData::kByteSize; i += 4U) {
                t->pixels[i + 0] = r;
                t->pixels[i + 1] = g;
                t->pixels[i + 2] = b;
                t->pixels[i + 3] = 255;
            }
            return t;
        };

        const uint64_t id1 = cache.store(mk_tile(200, 10, 20));
        const uint64_t id2 = cache.store(mk_tile(10, 200, 20));
        const uint64_t id3 = cache.store(mk_tile(20, 30, 220));
        OMEGA_CHECK(cache.resident_count() == 2);
        OMEGA_CHECK(cache.evicted_count() == 1);
        OMEGA_CHECK(cache.spilled_on_disk_count() == 1);

        // Fetch evicted tile id1 from disk and verify exact round-trip pixels
        auto fetched = cache.fetch(id1);
        OMEGA_CHECK(fetched.ok());
        OMEGA_CHECK(fetched.value()->pixels[0] == 200 && fetched.value()->pixels[1] == 10);
        OMEGA_CHECK(cache.miss_count() == 1);
        // Fetching id1 again is an in-RAM cache hit
        auto hit = cache.fetch(id1);
        OMEGA_CHECK(hit.ok());
        OMEGA_CHECK(cache.hit_count() == 1);
        cache.remove(id2);
        cache.remove(id3);
    }

    // 2. DirtyRegionTracker & MipmapPyramid
    {
        compositor::DirtyRegionTracker dirty;
        dirty.mark_dirty(Rect2d{10.0, 10.0, 40.0, 40.0});
        dirty.mark_dirty(Rect2d{250.0, 250.0, 30.0, 30.0});
        OMEGA_CHECK(dirty.has_dirty());
        const auto keys = dirty.dirty_tile_keys(256);
        OMEGA_CHECK(keys.size() == 4); // crosses (0,0), (1,0), (0,1), (1,1)
        dirty.clear();
        OMEGA_CHECK(!dirty.has_dirty());

        OMEGA_CHECK(compositor::MipmapPyramid::choose_mip_level(1.0) == 0);
        OMEGA_CHECK(compositor::MipmapPyramid::choose_mip_level(0.5) == 1);
        OMEGA_CHECK(compositor::MipmapPyramid::choose_mip_level(0.25) == 2);

        doc::SparseTileBuffer buf;
        buf.fill_rect(0, 0, 256, 256, doc::Rgba8{120, 80, 40, 200});
        compositor::MipmapPyramid pyramid;
        const auto m1 = pyramid.get_or_build(buf, TileKey{0, 0}, 1);
        OMEGA_CHECK(m1.width == 128 && m1.height == 128);
        OMEGA_CHECK(m1.premul_rgba8[0] == 120 && m1.premul_rgba8[3] == 200);
        const auto m2 = pyramid.get_or_build(buf, TileKey{0, 0}, 2);
        OMEGA_CHECK(m2.width == 64 && m2.height == 64);
    }

    // 3. DeviceHealthGuard GPU loss -> CPU fallback recovery
    {
        render::DeviceHealthGuard guard;
        OMEGA_CHECK(guard.gpu_healthy && !guard.fallback_active);
        guard.report_device_loss();
        OMEGA_CHECK(!guard.gpu_healthy && guard.loss_count == 1);
        guard.recover_to_cpu_fallback();
        OMEGA_CHECK(guard.gpu_healthy && guard.fallback_active);
    }

    // 4. SelectionMask (rect, ellipse, lasso, brush, magic wand, boolean, invert, feather, expand, contract)
    {
        tools::SelectionMask sel(64, 64);
        sel.select_rect(Rect2d{10, 10, 20, 20}, tools::SelectionOp::Replace);
        OMEGA_CHECK(sel.at(15, 15) == 255 && sel.at(5, 5) == 0);
        sel.select_rect(Rect2d{20, 10, 20, 20}, tools::SelectionOp::Add);
        OMEGA_CHECK(sel.at(35, 15) == 255);
        sel.select_rect(Rect2d{15, 10, 10, 20}, tools::SelectionOp::Subtract);
        OMEGA_CHECK(sel.at(18, 15) == 0 && sel.at(12, 15) == 255);
        sel.select_rect(Rect2d{0, 0, 14, 64}, tools::SelectionOp::Intersect);
        OMEGA_CHECK(sel.at(12, 15) == 255 && sel.at(35, 15) == 0);

        sel.select_ellipse(Rect2d{16, 16, 32, 32}, tools::SelectionOp::Replace);
        OMEGA_CHECK(sel.at(32, 32) == 255 && sel.at(0, 0) == 0);

        sel.select_lasso({{10, 10}, {50, 10}, {30, 50}}, tools::SelectionOp::Replace);
        OMEGA_CHECK(sel.at(30, 20) == 255 && sel.at(5, 5) == 0);

        sel.clear();
        sel.select_brush_dab({32.0, 32.0}, 10.0, 0.5, tools::SelectionOp::Add);
        OMEGA_CHECK(sel.at(32, 32) == 255);
        OMEGA_CHECK(sel.at(40, 32) > 0 && sel.at(40, 32) < 255); // soft edge falloff

        sel.select_rect(Rect2d{20, 20, 10, 10}, tools::SelectionOp::Replace);
        sel.expand(2);
        OMEGA_CHECK(sel.at(19, 25) == 255);
        sel.contract(2);
        OMEGA_CHECK(sel.at(19, 25) == 0 && sel.at(25, 25) == 255);
        sel.feather(2);
        OMEGA_CHECK(sel.at(20, 25) < 255 && sel.at(19, 25) > 0);
        sel.invert();
        OMEGA_CHECK(sel.at(0, 0) == 255);

        // Magic wand (contiguous vs non-contiguous)
        doc::SparseTileBuffer tiles;
        tiles.fill_rect(2, 2, 10, 10, doc::Rgba8{255, 0, 0, 255});
        tiles.fill_rect(30, 30, 10, 10, doc::Rgba8{255, 0, 0, 255});
        sel.select_magic_wand(tiles, 5, 5, 10, /*contiguous=*/true, tools::SelectionOp::Replace);
        OMEGA_CHECK(sel.at(6, 6) == 255 && sel.at(35, 35) == 0);
        sel.select_magic_wand(tiles, 5, 5, 10, /*contiguous=*/false, tools::SelectionOp::Replace);
        OMEGA_CHECK(sel.at(6, 6) == 255 && sel.at(35, 35) == 255);

        const doc::RasterMask rm = sel.to_raster_mask();
        OMEGA_CHECK(rm.alpha_tiles.get_pixel(6, 6).a == 255);
    }

    // 5. BrushEngine (SoftBrush, Pencil, Eraser, selection clipping, cancel, single-undo stroke)
    {
        doc::Document doc;
        doc.pixel_dimensions = {128, 128};
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        doc::Layer r;
        r.common.name = "Paint";
        r.common.kind = doc::LayerKind::Raster;
        const Uuid r_id = r.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(r))).ok());

        tools::SelectionMask clip(128, 128);
        clip.select_rect(Rect2d{10, 10, 40, 40});

        tools::BrushEngine brush;
        tools::BrushSettings bs;
        bs.kind = tools::BrushKind::SoftBrush;
        bs.size_px = 18.0;
        bs.hardness = 0.6;
        bs.spacing = 0.25;
        bs.color = {1.0f, 0.0f, 0.0f, 1.0f};

        const std::size_t undo_before = undo.undo_count();
        OMEGA_CHECK(brush.begin_stroke(doc, r_id, bs, &clip).ok());
        OMEGA_CHECK(brush.add_sample(doc, {{15.0, 25.0}, 1.0f, 0.0}).ok());
        OMEGA_CHECK(brush.add_sample(doc, {{60.0, 25.0}, 0.8f, 10.0}).ok());
        OMEGA_CHECK(brush.dab_count() > 2);
        OMEGA_CHECK(brush.end_stroke(doc, dispatcher).ok());

        // Entire multi-dab stroke collapses into exactly ONE undo entry
        OMEGA_CHECK(undo.undo_count() == undo_before + 1);
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(25, 25).r > 200);
        // Outside selection mask must remain unpainted
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(58, 25).a == 0);

        // Undo reverts entire stroke cleanly
        OMEGA_CHECK(undo.undo(doc).ok());
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(25, 25).a == 0);
        OMEGA_CHECK(undo.redo(doc).ok());
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(25, 25).r > 200);

        // Eraser reduces alpha
        tools::BrushSettings es;
        es.kind = tools::BrushKind::Eraser;
        es.size_px = 16.0;
        es.hardness = 1.0;
        OMEGA_CHECK(brush.begin_stroke(doc, r_id, es).ok());
        OMEGA_CHECK(brush.add_sample(doc, {{25.0, 25.0}, 1.0f, 0.0}).ok());
        OMEGA_CHECK(brush.end_stroke(doc, dispatcher).ok());
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(25, 25).a == 0);

        // Cancel rolls back without pushing undo
        const std::size_t undo_before_cancel = undo.undo_count();
        OMEGA_CHECK(brush.begin_stroke(doc, r_id, bs).ok());
        OMEGA_CHECK(brush.add_sample(doc, {{80.0, 80.0}, 1.0f, 0.0}).ok());
        brush.cancel_stroke(doc);
        OMEGA_CHECK(undo.undo_count() == undo_before_cancel);
        OMEGA_CHECK(doc.find_layer(r_id)->raster.tiles.get_pixel(80, 80).a == 0);
    }

    return omega_test::finish("unit.phase2_raster_selection");
}
