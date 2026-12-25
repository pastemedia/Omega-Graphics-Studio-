// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "canvas_viewport_widget.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/recovery/session_recovery.hpp"
#include "omega/settings/settings_store.hpp"

#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <filesystem>

namespace omega::ui {

class MainWindow final : public QMainWindow {
public:
    MainWindow(doc::Document doc, settings::SettingsStore& settings,
               recovery::SessionRecoveryManager& recovery, QWidget* parent = nullptr);
    ~MainWindow() override;

    // Exercises layer creation, brush stroke undo/redo, theme switch, preflight, and canvas grab.
    bool run_smoke_test();

private:
    void build_menus_and_bars();
    void build_docks();
    void refresh_panels();
    void apply_theme(settings::ThemeKind theme);

    void on_new_document();
    void on_open_ogd();
    void on_save_ogd();
    void on_export(const std::string& ext);

    doc::Document doc_;
    history::UndoStack undo_;
    history::RecoveryJournal active_journal_;
    history::CommandDispatcher dispatcher_;
    settings::SettingsStore& settings_;
    recovery::SessionRecoveryManager& recovery_;
    std::filesystem::path current_path_;

    CanvasViewportWidget* canvas_ = nullptr;
    QListWidget* layers_list_ = nullptr;
    QListWidget* history_list_ = nullptr;
    QLabel* properties_label_ = nullptr;
    QLabel* status_label_ = nullptr;
};

} // namespace omega::ui
