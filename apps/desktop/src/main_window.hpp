// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "canvas_viewport_widget.hpp"
#include "studio_widgets.hpp"
#include "omega/compositor/develop_pipeline.hpp"
#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/recovery/session_recovery.hpp"
#include "omega/settings/settings_store.hpp"
#include "omega/tools/vector_arrange.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QToolButton>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <filesystem>
#include <vector>

namespace omega::ui {

enum class StudioPersona : uint8_t { Photo, Develop, Vector, Prepress };

class MainWindow final : public QMainWindow {
public:
    MainWindow(doc::Document doc, settings::SettingsStore& settings,
               recovery::SessionRecoveryManager& recovery, std::filesystem::path library_path, bool recovered = false, QWidget* parent = nullptr, std::filesystem::path initial_path = {});
    ~MainWindow() override;

    void switch_persona(StudioPersona persona);
    bool run_smoke_test(const std::filesystem::path& sandbox);

private:
    friend class Workspace;
    std::function<void(doc::Document,std::filesystem::path)> launch_;
    std::function<bool(const std::filesystem::path&)> path_busy_;
    void build_menus_and_bars();
    void build_production();
    void build_suite();
    QByteArray saved_digest_;
    void remember_file();
    bool save_protected(const std::filesystem::path& path);
    void versions();
    void clipboard_objects(bool paste,bool cut=false);
    void asset_browser();
    void brand_kits();
    void vector_lab();
    void bezier_lab();
    void type_pairs();
    void image_lab();
    void photo_lab();
    void mask_lab();
    bool suite_tests();
    void build_effects(QVBoxLayout* layout);
    void effect_dialog(std::string key,std::optional<Uuid> id={});
    void layout_dialog();
    bool studio_tests();
    void build_context();
    void update_context();
    void repeat_dialog();
    bool repeat_grid(int columns,int rows,double gap);
    void arrange_selection(int op);
    bool space_selection(bool vertical,bool centres);
    void type_echo();
    void filter_layers();
    QLineEdit* layer_filter_=nullptr;
    QToolButton* tool_picker_=nullptr;
    QLabel* tool_hint_=nullptr;
    void group_selection(bool ungroup);
    void open_design(doc::Document next);
    void show_catalogue();
    void generate_layout(int kind);
    void gradient_dialog();
    void draw_gradient(bool radial);
    void pixel_action(ActiveTool tool,const std::vector<DocumentCoord>& points);
    void build_pixels();
    void preview_export();
    bool pro_tests();
    QToolBar* context_ = nullptr;
    QLabel* context_text_ = nullptr;
    void build_docks();
    void build_inspector();
    std::function<void()> refresh_inspector_;
    std::function<void()> refresh_type_, invalidate_preflight_;
    void build_type_panels();
    void build_preflight_panel();
    QByteArray standard_layout_;
    void reset_layout();
    void build_library();
    void new_project_dialog();
    void refresh_assets();
    void save_asset();
    void load_asset();
    std::filesystem::path library_path_;
    QComboBox* assets_ = nullptr;
    void start_art(int index);
    void insert_layer(doc::Layer layer);
    void edit_layer(const Uuid& id, const std::function<void(doc::Layer&)>& change, const char* label,bool backup=false);
    QComboBox* typing_language_=nullptr;
    double new_type_size_=64;
    void canvas_type(DocumentCoord point, std::optional<Uuid> hit);
    void finish_typing();
    void writing_tools();
    bool check_output_text(bool print);
    void edit_type(DocumentCoord point, std::optional<Uuid> existing = {},int layout=-1);
    void place_image(const QString& file);
    void choose_ink(QColor colour);
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void sync_selection();
    QDockWidget* library_ = nullptr;
    QLabel* opacity_value_ = nullptr;
    QLabel* project_title_ = nullptr;
    QPushButton* ink_button_ = nullptr;
    QColor ink_{QStringLiteral("#F15B38")};
    void build_command_palette();
    void refresh_panels();
    void apply_theme(settings::ThemeKind theme);
    bool resolve_develop();
    bool commit_develop();
    void apply_develop_preset(const std::string& preset_id);
    void open_command_palette();
    void run_pathfinder(int op_kind);
    [[nodiscard]] std::vector<Uuid> active_arrange_layer_ids() const;
    [[nodiscard]] tools::AlignOptions current_align_options() const;
    [[nodiscard]] tools::DistributeOptions current_distribute_options() const;
    void run_align(tools::AlignEdge edge);
    void run_distribute(tools::DistributeMode mode);
    void run_match_size(tools::MatchSizeMode mode);
    void run_arrange_grid();
    void run_arrange_circle();
    void run_z_order(tools::ZOrderAction action);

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
    bool recovery_ready_ = false;
    QLabel* recovery_status_ = nullptr;
    bool update_recovery(bool start);
    void on_export(const std::string& ext);

    doc::Document doc_;
    history::UndoStack undo_;
    std::function<void(QString)> open_any_;
    bool save_project(bool asCopy);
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

    QComboBox* align_ref_combo_ = nullptr;
    QLabel* align_key_label_ = nullptr;
    QCheckBox* align_preview_cb_ = nullptr;
    QCheckBox* align_snap_px_cb_ = nullptr;
    QCheckBox* align_smart_guides_cb_ = nullptr;
    QCheckBox* dist_fixed_cb_ = nullptr;
    QDoubleSpinBox* dist_spacing_spin_ = nullptr;
    QSpinBox* grid_cols_spin_ = nullptr;
    QDoubleSpinBox* grid_gap_x_spin_ = nullptr;
    QDoubleSpinBox* grid_gap_y_spin_ = nullptr;
    QDoubleSpinBox* radial_radius_spin_ = nullptr;
    QCheckBox* radial_tangent_cb_ = nullptr;

    QDockWidget* layers_dock_ = nullptr;
    QDockWidget* adjustments_dock_ = nullptr;
    QDockWidget* develop_dock_ = nullptr;
    QDockWidget* vector_dock_ = nullptr;
    QDockWidget* align_dock_ = nullptr;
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
