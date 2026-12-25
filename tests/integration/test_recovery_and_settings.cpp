// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/commands/commands.hpp"
#include "omega/document/document.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/recovery/session_recovery.hpp"
#include "omega/settings/settings_store.hpp"

#include <filesystem>
#include <fstream>

int main() {
    using namespace omega;

    const auto tmp_root = std::filesystem::temp_directory_path() / "omega_phase1_recovery_test";
    std::filesystem::remove_all(tmp_root);
    std::filesystem::create_directories(tmp_root);

    // 1. SQLite SettingsStore persistence + SQL-injection safety
    {
        const auto db_path = tmp_root / "settings.sqlite";
        {
            settings::SettingsStore store;
            OMEGA_CHECK(store.open(db_path).ok());
            OMEGA_CHECK(store.seed_default_shortcuts().ok());
            OMEGA_CHECK(store.set_theme(settings::ThemeKind::Light).ok());
            OMEGA_CHECK(store.set_shortcut("edit.undo", "Ctrl+Alt+Z").ok());
            const std::string nasty_name = "Print'); DROP TABLE workspace_presets; --";
            OMEGA_CHECK(store.save_workspace_preset(nasty_name, R"({"docks":["layers"]})").ok());
        }
        // Reopen fresh instance to verify WAL durability
        settings::SettingsStore reopened;
        OMEGA_CHECK(reopened.open(db_path).ok());
        OMEGA_CHECK(reopened.get_theme() == settings::ThemeKind::Light);
        OMEGA_CHECK(reopened.get_shortcut("edit.undo").value_or("") == "Ctrl+Alt+Z");
        OMEGA_CHECK(reopened.get_shortcut("file.save").value_or("") == "Ctrl+S");
        const std::string nasty_name = "Print'); DROP TABLE workspace_presets; --";
        OMEGA_CHECK(reopened.load_workspace_preset(nasty_name).has_value());
        OMEGA_CHECK(reopened.list_workspace_presets().size() == 1);
    }

    // 2. SessionRecoveryManager crash replay without mutating original .ogd
    {
        const auto saved_ogd = tmp_root / "original.ogd";
        const auto recovery_dir = tmp_root / "recovery";

        doc::Document doc = doc::Document::create_from_physical(
            "Poster", {300.0, 200.0, PhysicalUnit::Pixels}, 72.0, 72.0);
        doc::Layer l1;
        l1.common.name = "Hero";
        l1.common.kind = doc::LayerKind::Raster;
        l1.raster.tiles.fill_rect(0, 0, 16, 16, doc::Rgba8{10, 20, 200, 255});
        const Uuid l1_id = l1.common.id;
        doc.root_layer_ids.push_back(l1_id);
        doc.layers.emplace(l1_id, std::move(l1));

        // Save original baseline .ogd
        OMEGA_CHECK(formats::save_ogd(doc, saved_ogd).ok());

        recovery::SessionRecoveryManager mgr(recovery_dir);
        auto wal_path_res = mgr.begin_session(doc, saved_ogd);
        OMEGA_CHECK(wal_path_res.ok());
        history::RecoveryJournal wal = mgr.journal_for(doc.id);
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo, &wal);

        // Execute multiple edits after checkpoint
        OMEGA_CHECK(dispatcher
                        .dispatch(doc, std::make_unique<cmd::SetLayerTransformCommand>(
                                           l1_id, Transform2d::translate(42.0, 18.0)))
                        .ok());
        OMEGA_CHECK(dispatcher
                        .dispatch(doc, std::make_unique<cmd::SetLayerOpacityCommand>(l1_id, 0.6f))
                        .ok());
        doc::Guide g;
        g.orientation = doc::GuideOrientation::Vertical;
        g.position = 125.0;
        const Uuid g_id = g.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddGuideCommand>(g)).ok());
        OMEGA_CHECK(
            dispatcher.dispatch(doc, std::make_unique<cmd::MoveGuideCommand>(g_id, 140.0)).ok());
        OMEGA_CHECK(
            dispatcher.dispatch(doc, std::make_unique<cmd::CropDocumentCommand>(Rect2d{10, 5, 250, 180}))
                .ok());

        // Simulate abrupt power loss mid-WAL-write (append partial garbage)
        {
            std::ofstream corrupt(wal_path_res.value(), std::ios::binary | std::ios::app);
            const char junk[] = "OMWL\xAA\xBB\xCC";
            corrupt.write(junk, sizeof(junk));
        }

        // Startup recovery scan & replay
        const auto sessions = mgr.scan_incomplete_sessions();
        OMEGA_CHECK(sessions.size() == 1);
        OMEGA_CHECK(sessions[0].title == "Poster");

        auto recovered_res = mgr.recover_session(sessions[0]);
        OMEGA_CHECK(recovered_res.ok());
        const doc::Document& rec = recovered_res.value();
        OMEGA_CHECK(rec.pixel_dimensions.width == 250 && rec.pixel_dimensions.height == 180);
        OMEGA_CHECK_NEAR(rec.find_layer(l1_id)->common.opacity, 0.6, 1e-4);
        OMEGA_CHECK_NEAR(rec.find_layer(l1_id)->common.transform.tx, 32.0, 1e-6); // 42 - 10
        OMEGA_CHECK_NEAR(rec.find_guide(g_id)->position, 130.0, 1e-6);             // 140 - 10

        // Original saved .ogd MUST remain untouched at pre-edit dimensions
        auto orig_reloaded = formats::load_ogd(saved_ogd);
        OMEGA_CHECK(orig_reloaded.ok());
        OMEGA_CHECK(orig_reloaded.value().pixel_dimensions.width == 300);
        OMEGA_CHECK_NEAR(orig_reloaded.value().find_layer(l1_id)->common.opacity, 1.0, 1e-4);

        // Clean exit removes recovery directory
        OMEGA_CHECK(mgr.end_session_clean(doc.id).ok());
        OMEGA_CHECK(mgr.scan_incomplete_sessions().empty());
    }

    std::filesystem::remove_all(tmp_root);
    return omega_test::finish("integration.recovery_settings");
}
