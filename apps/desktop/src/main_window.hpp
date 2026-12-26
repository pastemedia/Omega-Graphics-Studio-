// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "canvas_viewport_widget.hpp"
#include "studio_widgets.hpp"
#include "omega/compositor/develop_pipeline.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/recovery/session_recovery.hpp"
#include "omega/settings/settings_store.hpp"

#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QSlider>
#include <filesystem>
#include <vector>

namespace omega::ui {

enum class StudioPersona : uint8_t { Photo, Develop, Vector, Prepress };

class MainWindow final : public QMainWindow {
public:
    MainWindow(doc::Document doc, settings::SettingsStore& settings,
               recovery::SessionRecoveryManager& recovery, QWidget* parent = nullptr, bool recovered = false);
    ~MainWindow() override;

    void switch_persona(StudioPersona persona);
    bool run_smoke_test(const std::filesystem::path& sandbox);

private:
    void build_menus_and_bars();
    void build_docks();
    void build_command_palette();
    void refresh_panels();
    void apply_theme(settings::ThemeKind theme);
    void apply_develop_preset(const std::string& preset_id);
    void open_command_palette();
    void run_pathfinder(int op_kind);

    void on_new_document();
    void on_open_ogd();
    void open_project(const std::filesystem::path& path);
    bool on_save_ogd();
    bool confirm_unsaved();
    void closeEvent(QCloseEvent* event) override;
    void replace_document(doc::Document next, std::filesystem::path path);
    void sync_develop_controls();
    std::optional<uint64_t> saved_revision_;
    uint64_t checkpoint_revision_ = 0;
    void on_export(const std::string& ext);

    doc::Document doc_;
    history::UndoStack undo_;
    history::RecoveryJournal active_journal_;
    history::CommandDispatcher dispatcher_;
    settings::SettingsStore& settings_;
    recovery::SessionRecoveryManager& recovery_;
    std::filesystem::path current_path_;

    StudioPersona persona_ = StudioPersona::Photo;
    compositor::DevelopSettings develop_settings_{};
    std::vector<StudioCommandEntry> commands_;
    bool syncing_layers_ui_ = false;

    QPushButton* persona_btns_[4]{};
    CanvasViewportWidget* canvas_ = nullptr;
    HistogramWidget* histogram_ = nullptr;
    NavigatorWidget* navigator_ = nullptr;
    QListWidget* layers_list_ = nullptr;
    QComboBox* blend_combo_ = nullptr;
    QSlider* opacity_slider_ = nullptr;
    QListWidget* history_list_ = nullptr;
    QLabel* properties_label_ = nullptr;
    QLabel* status_label_ = nullptr;
    QLabel* cursor_label_ = nullptr;

    QDockWidget* layers_dock_ = nullptr;
    QDockWidget* adjustments_dock_ = nullptr;
    QDockWidget* develop_dock_ = nullptr;
    QDockWidget* vector_dock_ = nullptr;
    QDockWidget* trace_dock_ = nullptr;
    QDockWidget* histogram_dock_ = nullptr;
    QDockWidget* nav_dock_ = nullptr;
    QDockWidget* props_dock_ = nullptr;
    QDockWidget* history_dock_ = nullptr;
    QDockWidget* colour_dock_ = nullptr;
    QDockWidget* char_dock_ = nullptr;
    QDockWidget* para_dock_ = nullptr;
    QDockWidget* preflight_dock_ = nullptr;
    std::vector<QSlider*> develop_sliders_;
};

} // namespace omega::ui
