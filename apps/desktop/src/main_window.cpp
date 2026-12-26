// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "studio_icons.hpp"
#include "theme_manager.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/prepress/preflight.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/tools/boolean_ops.hpp"
#include "omega/tools/brush_engine.hpp"
#include "omega/tools/retouch_engine.hpp"
#include "omega/tools/vector_arrange.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/trace_studio.hpp"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QCloseEvent>
#include <QTimer>
#include <QApplication>
#include <QAbstractButton>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace omega::ui {

namespace {

QString layer_kind_badge(doc::LayerKind kind) {
    switch (kind) {
    case doc::LayerKind::Raster: return QStringLiteral("[R]");
    case doc::LayerKind::Vector: return QStringLiteral("[V]");
    case doc::LayerKind::Shape: return QStringLiteral("[S]");
    case doc::LayerKind::Text: return QStringLiteral("[T]");
    case doc::LayerKind::Adjustment: return QStringLiteral("[A]");
    case doc::LayerKind::Group: return QStringLiteral("[G]");
    case doc::LayerKind::SmartObject: return QStringLiteral("[SO]");
    case doc::LayerKind::Fill: return QStringLiteral("[F]");
    case doc::LayerKind::Reference: return QStringLiteral("[Ref]");
    }
    return QStringLiteral("[L]");
}

doc::ColorRgba to_omega_color(const QColor& c) {
    return doc::ColorRgba{static_cast<float>(c.redF()), static_cast<float>(c.greenF()),
                          static_cast<float>(c.blueF()), static_cast<float>(c.alphaF())};
}

} // namespace

MainWindow::MainWindow(doc::Document doc, settings::SettingsStore& settings,
                       recovery::SessionRecoveryManager& recovery, QWidget* parent, bool recovered)
    : QMainWindow(parent),
      doc_(std::move(doc)),
      active_journal_(recovery.journal_for(doc_.id)),
      dispatcher_(undo_, &active_journal_),
      settings_(settings),
      recovery_(recovery) {
    setWindowTitle(QStringLiteral("Omega Graphics Studio"));
    resize(1440, 880);
    setDockNestingEnabled(true);

    if (!recovered) saved_revision_ = doc_.revision;
    if (!recovery_.begin_session(doc_)) {
        QMessageBox::warning(this, "Recovery", "Could not start crash recovery.");
    }
    checkpoint_revision_ = doc_.revision;
    auto* checkpoint = new QTimer(this);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        if (doc_.revision == checkpoint_revision_ || saved_revision_ == doc_.revision) return;
        if (recovery_.checkpoint(doc_)) checkpoint_revision_ = doc_.revision;
        else statusBar()->showMessage("Recovery checkpoint failed. Save your work.", 15000);
    });
    checkpoint->start(60000);

    canvas_ = new CanvasViewportWidget(doc_, dispatcher_, this);
    canvas_->on_state_changed = [this] { refresh_panels(); };
    canvas_->on_frame_rendered = [this](const render::RenderSurface& surf, const Rect2d& vis) {
        if (histogram_) {
            histogram_->set_histogram(compositor::DevelopPipeline::compute_histogram(surf));
        }
        if (navigator_) {
            navigator_->update_preview(surf, vis, doc_.pixel_dimensions);
        }
    };
    canvas_->on_cursor_moved = [this](DocumentCoord pt) {
        if (cursor_label_) {
            cursor_label_->setText(
                QString("X: %1  Y: %2").arg(static_cast<int>(std::lround(pt.x)))
                    .arg(static_cast<int>(std::lround(pt.y))));
        }
    };
    setCentralWidget(canvas_);

    build_menus_and_bars();
    build_docks();
    build_command_palette();
    apply_theme(settings_.get_theme());
    switch_persona(StudioPersona::Photo);
    refresh_panels();
}

MainWindow::~MainWindow() = default;

void MainWindow::apply_theme(settings::ThemeKind theme) {
    setStyleSheet(stylesheet_for_theme(theme));
    (void)settings_.set_theme(theme);
}

void MainWindow::switch_persona(StudioPersona persona) {
    persona_ = persona;
    for (int i = 0; i < 4; ++i) {
        if (persona_btns_[i]) {
            persona_btns_[i]->setChecked(static_cast<int>(persona) == i);
        }
    }

    auto set_vis = [](QDockWidget* d, bool v) {
        if (d) d->setVisible(v);
    };

    const bool is_photo = (persona == StudioPersona::Photo);
    const bool is_develop = (persona == StudioPersona::Develop);
    const bool is_vector = (persona == StudioPersona::Vector);
    const bool is_prepress = (persona == StudioPersona::Prepress);

    set_vis(histogram_dock_, is_photo || is_develop);
    set_vis(nav_dock_, is_photo || is_develop || is_vector);
    set_vis(layers_dock_, is_photo || is_vector || is_prepress);
    set_vis(adjustments_dock_, is_photo);
    set_vis(develop_dock_, is_develop);
    set_vis(vector_dock_, is_vector);
    set_vis(trace_dock_, is_vector);
    set_vis(colour_dock_, is_prepress || is_develop);
    set_vis(char_dock_, is_prepress || is_vector);
    set_vis(para_dock_, is_prepress);
    set_vis(preflight_dock_, is_prepress);
    set_vis(props_dock_, is_photo || is_vector);
    set_vis(history_dock_, is_photo || is_develop);

    if (is_develop && develop_dock_) develop_dock_->raise();
    if (is_vector && vector_dock_) vector_dock_->raise();
    if (is_prepress && preflight_dock_) preflight_dock_->raise();
    if (is_photo && layers_dock_) layers_dock_->raise();

    refresh_panels();
}

void MainWindow::build_menus_and_bars() {
    auto* file_menu = menuBar()->addMenu("&File");
    file_menu->addAction("&New Document...", this, &MainWindow::on_new_document, QKeySequence::New);
    file_menu->addAction("&Open .ogd...", this, &MainWindow::on_open_ogd, QKeySequence::Open);
    file_menu->addAction("&Save .ogd...", this, &MainWindow::on_save_ogd, QKeySequence::Save);
    file_menu->addSeparator();
    file_menu->addAction("Export &PNG...", [this] { on_export("png"); });
    file_menu->addAction("Export &JPEG...", [this] { on_export("jpg"); });
    file_menu->addAction("Export &WebP...", [this] { on_export("webp"); });
    file_menu->addAction("Export &BMP...", [this] { on_export("bmp"); });
    file_menu->addAction("Export &TIFF...", [this] { on_export("tiff"); });
    file_menu->addAction("Export &SVG...", [this] { on_export("svg"); });
    file_menu->addAction("Export &OpenRaster (.ora)...", [this] { on_export("ora"); });
    file_menu->addAction("Export P&DF/X-4...", [this] { on_export("pdf"); });
    file_menu->addAction("Export PDF/X-&1a...", [this] { on_export("pdfx1a"); });
    file_menu->addSeparator();
    file_menu->addAction("E&xit", this, &QWidget::close);

    auto* edit_menu = menuBar()->addMenu("&Edit");
    edit_menu->addAction("&Undo", [this] { (void)undo_.undo(doc_); refresh_panels(); canvas_->update(); },
                         QKeySequence::Undo);
    edit_menu->addAction("&Redo", [this] { (void)undo_.redo(doc_); refresh_panels(); canvas_->update(); },
                         QKeySequence::Redo);
    edit_menu->addAction("Clear &Selection", [this] { canvas_->clear_selection(); });
    edit_menu->addSeparator();
    edit_menu->addAction("Quick &Command Palette...", [this] { open_command_palette(); },
                         QKeySequence(QStringLiteral("Ctrl+K")));
    edit_menu->addSeparator();
    edit_menu->addAction("Flip &Horizontal", [this] {
        if (!doc_.root_layer_ids.empty()) {
            (void)tools::TransformTool::flip_horizontal(
                doc_, dispatcher_, doc_.root_layer_ids.back(),
                static_cast<double>(doc_.pixel_dimensions.width) * 0.5,
                static_cast<double>(doc_.pixel_dimensions.height) * 0.5);
            refresh_panels();
            canvas_->update();
        }
    });
    edit_menu->addAction("Flip &Vertical", [this] {
        if (!doc_.root_layer_ids.empty()) {
            (void)tools::TransformTool::flip_vertical(
                doc_, dispatcher_, doc_.root_layer_ids.back(),
                static_cast<double>(doc_.pixel_dimensions.width) * 0.5,
                static_cast<double>(doc_.pixel_dimensions.height) * 0.5);
            refresh_panels();
            canvas_->update();
        }
    });

    auto* image_menu = menuBar()->addMenu("&Image");
    image_menu->addAction("Apply &Crop", [this] {
        if (auto r = canvas_->crop_tool().apply(doc_, dispatcher_); !r) {
            QMessageBox::information(this, "Crop", QString::fromStdString(r.error().message));
        }
        refresh_panels();
        canvas_->update();
    });

    auto* layer_menu = menuBar()->addMenu("&Layer");
    layer_menu->addAction("New &Raster Layer", [this] {
        doc::Layer l;
        l.common.name = "Raster Layer";
        l.common.kind = doc::LayerKind::Raster;
        l.raster.tiles.fill_rect(40, 40, 160, 120, doc::Rgba8{40, 130, 220, 255});
        canvas_->set_selected_layer(l.common.id);
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(l)));
        refresh_panels();
        canvas_->update();
    });
    layer_menu->addAction("New &Text Layer", [this] {
        doc::Layer l;
        l.common.name = "Text Layer";
        l.common.kind = doc::LayerKind::Text;
        l.text.text_utf8 = "Omega";
        l.text.font_path = typo::TextShaper::find_default_system_font();
        l.text.origin_x = 60.0;
        l.text.origin_y = 140.0;
        canvas_->set_selected_layer(l.common.id);
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(l)));
        refresh_panels();
        canvas_->update();
    });

    auto* view_menu = menuBar()->addMenu("&View");
    view_menu->addAction("Zoom &In", [this] { canvas_->set_zoom(canvas_->zoom() * 1.25); });
    view_menu->addAction("Zoom &Out", [this] { canvas_->set_zoom(canvas_->zoom() * 0.8); });
    view_menu->addAction("&Reset View", [this] { canvas_->reset_view(); });
    view_menu->addSeparator();
    auto* act_split = view_menu->addAction("Develop &Split View (Before/After)");
    act_split->setCheckable(true);
    act_split->setShortcut(QKeySequence(QStringLiteral("\\")));
    connect(act_split, &QAction::toggled, canvas_, &CanvasViewportWidget::set_split_view);
    auto* act_rulers = view_menu->addAction("Show &Rulers");
    act_rulers->setCheckable(true);
    act_rulers->setChecked(true);
    connect(act_rulers, &QAction::toggled, canvas_, &CanvasViewportWidget::set_show_rulers);
    auto* act_guides = view_menu->addAction("Show &Guides");
    act_guides->setCheckable(true);
    act_guides->setChecked(true);
    connect(act_guides, &QAction::toggled, canvas_, &CanvasViewportWidget::set_show_guides);
    auto* act_snap = view_menu->addAction("Enable &Snap");
    act_snap->setCheckable(true);
    act_snap->setChecked(true);
    connect(act_snap, &QAction::toggled, canvas_, &CanvasViewportWidget::set_snap_enabled);
    view_menu->addSeparator();
    view_menu->addAction("&Dark Theme", [this] { apply_theme(settings::ThemeKind::Dark); });
    view_menu->addAction("&Light Theme", [this] { apply_theme(settings::ThemeKind::Light); });

    auto* window_menu = menuBar()->addMenu("&Window");
    window_menu->addAction("Photo Persona", [this] { switch_persona(StudioPersona::Photo); });
    window_menu->addAction("Develop Persona", [this] { switch_persona(StudioPersona::Develop); });
    window_menu->addAction("Vector Persona", [this] { switch_persona(StudioPersona::Vector); });
    window_menu->addAction("Prepress Persona", [this] { switch_persona(StudioPersona::Prepress); });
    window_menu->addSeparator();
    window_menu->addAction("Save Workspace &Preset...", [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save Workspace Preset",
                                                   "Preset name:", QLineEdit::Normal, "Default", &ok);
        if (ok && !name.isEmpty()) {
            const QByteArray state = saveState().toBase64();
            (void)settings_.save_workspace_preset(name.toStdString(), state.toStdString());
        }
    });

    auto* help_menu = menuBar()->addMenu("&Help");
    help_menu->addAction("&About Omega Graphics Studio", [this] {
        QMessageBox::about(
            this, "About Omega Graphics Studio",
            "Omega Graphics Studio 1.0\nUnified Photo, Develop, Vector & Prepress Studio\n"
            "Licensed under GPL-3.0-or-later.");
    });

    // Top Persona Switcher + Contextual Tool Options Bar
    auto* top_bar = addToolBar("Studio Bar");
    top_bar->setMovable(false);
    auto* persona_container = new QWidget(top_bar);
    auto* p_layout = new QHBoxLayout(persona_container);
    p_layout->setContentsMargins(4, 2, 8, 2);
    p_layout->setSpacing(4);

    const char* p_names[4] = {"Photo", "Develop", "Vector", "Prepress"};
    const char* p_icons[4] = {"photo", "develop", "vector", "prepress"};
    for (int i = 0; i < 4; ++i) {
        auto* btn = new QPushButton(make_tool_icon(p_icons[i]), p_names[i], persona_container);
        btn->setCheckable(true);
        persona_btns_[i] = btn;
        const auto target = static_cast<StudioPersona>(i);
        connect(btn, &QPushButton::clicked, this, [this, target] { switch_persona(target); });
        p_layout->addWidget(btn);
    }
    top_bar->addWidget(persona_container);
    top_bar->addSeparator();

    auto* brush_sz_spin = new QDoubleSpinBox(top_bar);
    brush_sz_spin->setRange(1.0, 512.0);
    brush_sz_spin->setValue(18.0);
    brush_sz_spin->setPrefix("Brush ");
    brush_sz_spin->setSuffix(" px");
    connect(brush_sz_spin, &QDoubleSpinBox::valueChanged, canvas_,
            &CanvasViewportWidget::set_brush_size);
    top_bar->addWidget(brush_sz_spin);

    auto* brush_col_btn = new QPushButton("Brush Color", top_bar);
    connect(brush_col_btn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(QColor(25, 115, 230), this, "Brush Color");
        if (c.isValid()) canvas_->set_brush_color(to_omega_color(c));
    });
    top_bar->addWidget(brush_col_btn);

    auto* cmd_btn = new QPushButton("Quick Command (Ctrl+K)", top_bar);
    connect(cmd_btn, &QPushButton::clicked, this, [this] { open_command_palette(); });
    top_bar->addWidget(cmd_btn);

    // Left Studio Tool Palette with crisp vector icons & single-key shortcuts
    auto* left_bar = addToolBar("Tools");
    left_bar->setMovable(false);
    left_bar->setIconSize(QSize(20, 20));
    addToolBar(Qt::LeftToolBarArea, left_bar);
    auto* tool_group = new QActionGroup(this);
    tool_group->setExclusive(true);

    auto add_tool = [&](const char* label, const char* icon_key, const char* shortcut,
                        ActiveTool tool, bool checked = false) {
        auto* act = left_bar->addAction(make_tool_icon(icon_key), label);
        act->setCheckable(true);
        act->setChecked(checked);
        act->setShortcut(QKeySequence(shortcut));
        act->setToolTip(QString("%1 (%2)").arg(label, shortcut));
        tool_group->addAction(act);
        connect(act, &QAction::triggered, this, [this, tool] { canvas_->set_active_tool(tool); });
    };

    add_tool("Move", "move", "V", ActiveTool::Move, true);
    add_tool("Brush", "brush", "B", ActiveTool::Brush);
    add_tool("Eraser", "eraser", "E", ActiveTool::Eraser);
    add_tool("Clone", "clone", "S", ActiveTool::CloneStamp);
    add_tool("Heal", "heal", "J", ActiveTool::Heal);
    left_bar->addSeparator();
    add_tool("Rect Select", "select_rect", "M", ActiveTool::SelectRect);
    add_tool("Ellipse Select", "select_ellipse", "Shift+M", ActiveTool::SelectEllipse);
    add_tool("Magic Wand", "wand", "W", ActiveTool::MagicWand);
    left_bar->addSeparator();
    add_tool("Pen", "pen", "P", ActiveTool::Pen);
    add_tool("Node Edit", "node", "A", ActiveTool::NodeEdit);
    add_tool("Shape", "shape", "U", ActiveTool::Shape);
    add_tool("Text", "text", "T", ActiveTool::Text);
    left_bar->addSeparator();
    add_tool("Crop", "crop", "C", ActiveTool::Crop);
    add_tool("Hand", "hand", "H", ActiveTool::Hand);
    add_tool("Zoom", "zoom", "Z", ActiveTool::Zoom);

    // Status bar
    cursor_label_ = new QLabel(QStringLiteral("X: 0  Y: 0"), this);
    status_label_ = new QLabel(this);
    statusBar()->addWidget(cursor_label_);
    statusBar()->addPermanentWidget(status_label_);
}

void MainWindow::build_docks() {
    // 1. Live Histogram Dock (Photo / Develop)
    histogram_dock_ = new QDockWidget("Histogram", this);
    histogram_ = new HistogramWidget(histogram_dock_);
    histogram_dock_->setWidget(histogram_);
    addDockWidget(Qt::RightDockWidgetArea, histogram_dock_);

    // 2. Live Navigator Dock
    nav_dock_ = new QDockWidget("Navigator", this);
    navigator_ = new NavigatorWidget(nav_dock_);
    nav_dock_->setWidget(navigator_);
    addDockWidget(Qt::RightDockWidgetArea, nav_dock_);

    // 3. Enhanced Layers Dock (Blend Mode, Opacity, Visibility, Add/Dup/Del/Reorder)
    layers_dock_ = new QDockWidget("Layers", this);
    auto* lw = new QWidget(layers_dock_);
    auto* ll = new QVBoxLayout(lw);
    auto* blend_row = new QHBoxLayout();
    blend_combo_ = new QComboBox(lw);
    blend_combo_->addItems({"Normal", "Multiply", "Screen", "Overlay"});
    opacity_slider_ = new QSlider(Qt::Horizontal, lw);
    opacity_slider_->setRange(0, 100);
    opacity_slider_->setValue(100);
    blend_row->addWidget(blend_combo_);
    blend_row->addWidget(opacity_slider_);
    ll->addLayout(blend_row);

    layers_list_ = new QListWidget(lw);
    ll->addWidget(layers_list_);

    auto* btn_row = new QHBoxLayout();
    auto* add_r_btn = new QPushButton("+R", lw);
    auto* dup_btn = new QPushButton("Dup", lw);
    auto* del_btn = new QPushButton("Del", lw);
    auto* up_btn = new QPushButton("Up", lw);
    auto* dn_btn = new QPushButton("Dn", lw);
    btn_row->addWidget(add_r_btn);
    btn_row->addWidget(dup_btn);
    btn_row->addWidget(del_btn);
    btn_row->addWidget(up_btn);
    btn_row->addWidget(dn_btn);
    ll->addLayout(btn_row);
    layers_dock_->setWidget(lw);
    addDockWidget(Qt::RightDockWidgetArea, layers_dock_);

    connect(layers_list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (syncing_layers_ui_) return;
        if (row >= 0 && static_cast<std::size_t>(row) < doc_.root_layer_ids.size()) {
            const Uuid id = doc_.root_layer_ids[static_cast<std::size_t>(row)];
            canvas_->set_selected_layer(id);
            if (const auto* l = doc_.find_layer(id)) {
                syncing_layers_ui_ = true;
                blend_combo_->setCurrentIndex(static_cast<int>(l->common.blend_mode));
                opacity_slider_->setValue(static_cast<int>(std::lround(l->common.opacity * 100.0f)));
                syncing_layers_ui_ = false;
            }
        }
    });
    connect(blend_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_layers_ui_) return;
        if (const auto sid = canvas_->selected_layer()) {
            if (auto* l = doc_.find_layer(*sid)) {
                l->common.blend_mode = static_cast<doc::BlendMode>(std::clamp(idx, 0, 3));
                ++doc_.revision;
                canvas_->update();
            }
        }
    });
    connect(opacity_slider_, &QSlider::valueChanged, this, [this](int val) {
        if (syncing_layers_ui_) return;
        if (const auto sid = canvas_->selected_layer()) {
            (void)dispatcher_.dispatch(
                doc_, std::make_unique<cmd::SetLayerOpacityCommand>(
                          *sid, static_cast<float>(val) / 100.0f));
            canvas_->update();
        }
    });
    connect(add_r_btn, &QPushButton::clicked, this, [this] {
        doc::Layer l;
        l.common.name = "Raster Layer";
        l.common.kind = doc::LayerKind::Raster;
        l.raster.tiles.fill_rect(30, 30, 120, 80, doc::Rgba8{40, 140, 225, 255});
        canvas_->set_selected_layer(l.common.id);
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(l)));
        refresh_panels();
        canvas_->update();
    });
    connect(dup_btn, &QPushButton::clicked, this, [this] {
        if (const auto sid = canvas_->selected_layer()) {
            if (const auto* src = doc_.find_layer(*sid)) {
                doc::Layer copy = src->snapshot();
                copy.common.id = generate_uuid_v4();
                copy.common.name += " Copy";
                canvas_->set_selected_layer(copy.common.id);
                (void)dispatcher_.dispatch(
                    doc_, std::make_unique<cmd::AddLayerCommand>(std::move(copy)));
                refresh_panels();
                canvas_->update();
            }
        }
    });
    connect(del_btn, &QPushButton::clicked, this, [this] {
        if (const auto sid = canvas_->selected_layer()) {
            (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::RemoveLayerCommand>(*sid));
            canvas_->set_selected_layer(std::nullopt);
            refresh_panels();
            canvas_->update();
        }
    });
    connect(up_btn, &QPushButton::clicked, this, [this] {
        if (const auto sid = canvas_->selected_layer()) {
            auto it = std::find(doc_.root_layer_ids.begin(), doc_.root_layer_ids.end(), *sid);
            if (it != doc_.root_layer_ids.end()) {
                const std::size_t idx =
                    static_cast<std::size_t>(std::distance(doc_.root_layer_ids.begin(), it));
                if (idx + 1 < doc_.root_layer_ids.size()) {
                    (void)dispatcher_.dispatch(
                        doc_, std::make_unique<cmd::ReorderLayerCommand>(*sid, idx + 1));
                    refresh_panels();
                    canvas_->update();
                }
            }
        }
    });
    connect(dn_btn, &QPushButton::clicked, this, [this] {
        if (const auto sid = canvas_->selected_layer()) {
            auto it = std::find(doc_.root_layer_ids.begin(), doc_.root_layer_ids.end(), *sid);
            if (it != doc_.root_layer_ids.end()) {
                const std::size_t idx =
                    static_cast<std::size_t>(std::distance(doc_.root_layer_ids.begin(), it));
                if (idx > 0) {
                    (void)dispatcher_.dispatch(
                        doc_, std::make_unique<cmd::ReorderLayerCommand>(*sid, idx - 1));
                    refresh_panels();
                    canvas_->update();
                }
            }
        }
    });

    // 4. Adjustments Dock (1-click non-destructive layers)
    adjustments_dock_ = new QDockWidget("Adjustments", this);
    auto* adj_w = new QWidget(adjustments_dock_);
    auto* adj_l = new QVBoxLayout(adj_w);
    auto add_adj_btn = [&](const char* label, const char* filter_id, JsonValue params) {
        auto* b = new QPushButton(label, adj_w);
        adj_l->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, label, filter_id, params] {
            doc::Layer al;
            al.common.name = label;
            al.common.kind = doc::LayerKind::Adjustment;
            al.adjustment.filter_id = filter_id;
            al.adjustment.parameters = params;
            canvas_->set_selected_layer(al.common.id);
            (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(al)));
            refresh_panels();
            canvas_->update();
        });
    };
    JsonValue bc = JsonValue::make_object();
    bc["brightness"] = 0.08;
    bc["contrast"] = 0.15;
    add_adj_btn("Brightness / Contrast", "brightness_contrast", bc);
    JsonValue ex = JsonValue::make_object();
    ex["stops"] = 0.35;
    add_adj_btn("Exposure (+0.35 EV)", "exposure", ex);
    JsonValue hs = JsonValue::make_object();
    hs["saturation"] = 0.25;
    add_adj_btn("Hue / Saturation", "hue_saturation", hs);
    add_adj_btn("Levels", "levels", JsonValue::make_object());
    add_adj_btn("Invert", "invert", JsonValue::make_object());
    adj_l->addStretch();
    adjustments_dock_->setWidget(adj_w);
    addDockWidget(Qt::RightDockWidgetArea, adjustments_dock_);

    // 5. Lightroom-class Develop Studio Dock
    develop_dock_ = new QDockWidget("Develop Studio", this);
    auto* dev_scroll = new QScrollArea(develop_dock_);
    dev_scroll->setWidgetResizable(true);
    auto* dev_w = new QWidget(dev_scroll);
    auto* dev_l = new QVBoxLayout(dev_w);

    auto* dev_preset_combo = new QComboBox(dev_w);
    for (const auto& pr : compositor::DevelopPipeline::presets()) {
        dev_preset_combo->addItem(QString::fromStdString(pr.name), QString::fromStdString(pr.id));
    }
    dev_l->addWidget(dev_preset_combo);
    connect(dev_preset_combo, &QComboBox::currentIndexChanged, this, [this, dev_preset_combo] {
        apply_develop_preset(dev_preset_combo->currentData().toString().toStdString());
    });

    auto* split_cb = new QCheckBox("Before / After Split (\\)", dev_w);
    connect(split_cb, &QCheckBox::toggled, canvas_, &CanvasViewportWidget::set_split_view);
    dev_l->addWidget(split_cb);

    auto* form = new QFormLayout();
    auto add_dev_slider = [&](const char* label, int min_v, int max_v, double scale,
                              double* target) {
        auto* sl = new QSlider(Qt::Horizontal, dev_w);
        sl->setRange(min_v, max_v);
        sl->setValue(static_cast<int>(std::lround(*target / scale)));
        develop_sliders_.push_back(sl);
        connect(sl, &QSlider::valueChanged, this, [this, target, scale](int v) {
            *target = static_cast<double>(v) * scale;
            canvas_->set_live_develop(develop_settings_);
        });
        form->addRow(label, sl);
    };
    add_dev_slider("Temp", -100, 100, 1.0, &develop_settings_.temperature);
    add_dev_slider("Tint", -100, 100, 1.0, &develop_settings_.tint);
    add_dev_slider("Exposure", -50, 50, 0.1, &develop_settings_.exposure_ev);
    add_dev_slider("Contrast", -100, 100, 1.0, &develop_settings_.contrast);
    add_dev_slider("Highlights", -100, 100, 1.0, &develop_settings_.highlights);
    add_dev_slider("Shadows", -100, 100, 1.0, &develop_settings_.shadows);
    add_dev_slider("Whites", -100, 100, 1.0, &develop_settings_.whites);
    add_dev_slider("Blacks", -100, 100, 1.0, &develop_settings_.blacks);
    add_dev_slider("Clarity", -100, 100, 1.0, &develop_settings_.clarity);
    add_dev_slider("Vibrance", -100, 100, 1.0, &develop_settings_.vibrance);
    add_dev_slider("Saturation", -100, 100, 1.0, &develop_settings_.saturation);
    add_dev_slider("Vignette", -100, 100, 1.0, &develop_settings_.vignette);
    dev_l->addLayout(form);

    auto* dev_btns = new QHBoxLayout();
    auto* dev_reset = new QPushButton("Reset", dev_w);
    auto* dev_commit = new QPushButton("Commit Develop Layer", dev_w);
    dev_btns->addWidget(dev_reset);
    dev_btns->addWidget(dev_commit);
    dev_l->addLayout(dev_btns);
    dev_l->addStretch();
    dev_scroll->setWidget(dev_w);
    develop_dock_->setWidget(dev_scroll);
    addDockWidget(Qt::RightDockWidgetArea, develop_dock_);

    connect(dev_reset, &QPushButton::clicked, this, [this] { apply_develop_preset("neutral"); });
    connect(dev_commit, &QPushButton::clicked, this, [this] {
        if (develop_settings_.is_identity()) return;
        doc::Layer al;
        al.common.name = "Develop Grade";
        al.common.kind = doc::LayerKind::Adjustment;
        al.adjustment.filter_id = "develop";
        al.adjustment.parameters = develop_settings_.to_json();
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(al)));
        apply_develop_preset("neutral");
        refresh_panels();
        canvas_->update();
    });

    // 6. Illustrator-class Vector & Pathfinder Dock
    vector_dock_ = new QDockWidget("Vector & Pathfinder", this);
    auto* vw = new QWidget(vector_dock_);
    auto* vl = new QVBoxLayout(vw);

    auto* shape_combo = new QComboBox(vw);
    shape_combo->addItems({"Rectangle", "Rounded Rect", "Ellipse", "Polygon (6)", "Star (5)"});
    connect(shape_combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        canvas_->set_shape_kind(static_cast<ShapeToolKind>(std::clamp(idx, 0, 4)));
    });
    vl->addWidget(shape_combo);

    auto* style_row = new QHBoxLayout();
    auto* fill_btn = new QPushButton("Fill", vw);
    auto* stroke_btn = new QPushButton("Stroke", vw);
    auto* sw_spin = new QDoubleSpinBox(vw);
    sw_spin->setRange(0.0, 64.0);
    sw_spin->setValue(2.0);
    sw_spin->setSuffix(" px");
    connect(fill_btn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(QColor(61, 133, 240), this, "Shape Fill");
        if (c.isValid()) canvas_->set_shape_fill_color(to_omega_color(c));
    });
    connect(stroke_btn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(QColor(26, 30, 40), this, "Shape Stroke");
        if (c.isValid()) canvas_->set_shape_stroke_color(to_omega_color(c));
    });
    connect(sw_spin, &QDoubleSpinBox::valueChanged, canvas_,
            &CanvasViewportWidget::set_shape_stroke_width);
    style_row->addWidget(fill_btn);
    style_row->addWidget(stroke_btn);
    style_row->addWidget(sw_spin);
    vl->addLayout(style_row);

    auto* pf_box = new QGroupBox("Pathfinder (top 2 vector layers)", vw);
    auto* pf_l = new QVBoxLayout(pf_box);
    auto add_pf_btn = [&](const char* label, int op_kind) {
        auto* b = new QPushButton(label, pf_box);
        pf_l->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, op_kind] { run_pathfinder(op_kind); });
    };
    add_pf_btn("Unite", 0);
    add_pf_btn("Intersect", 1);
    add_pf_btn("Subtract Front", 2);
    add_pf_btn("Exclude", 3);
    add_pf_btn("Offset Path (+4 px)", 4);
    vl->addWidget(pf_box);

    auto* align_box = new QGroupBox("Align & Distribute", vw);
    auto* align_l = new QVBoxLayout(align_box);
    auto add_align = [&](const char* label, tools::AlignEdge edge) {
        auto* b = new QPushButton(label, align_box);
        align_l->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, edge] {
            (void)tools::align_layers(doc_, dispatcher_, doc_.root_layer_ids, edge);
            refresh_panels();
            canvas_->update();
        });
    };
    add_align("Align Left", tools::AlignEdge::Left);
    add_align("Align Center X", tools::AlignEdge::CenterX);
    add_align("Align Top", tools::AlignEdge::Top);
    auto* dist_h = new QPushButton("Distribute Horizontal", align_box);
    connect(dist_h, &QPushButton::clicked, this, [this] {
        (void)tools::distribute_layers(doc_, dispatcher_, doc_.root_layer_ids,
                                       tools::DistributeAxis::Horizontal);
        refresh_panels();
        canvas_->update();
    });
    align_l->addWidget(dist_h);
    vl->addWidget(align_box);
    vl->addStretch();
    vector_dock_->setWidget(vw);
    addDockWidget(Qt::RightDockWidgetArea, vector_dock_);

    // 7. Trace Studio (VTracer)
    trace_dock_ = new QDockWidget("Trace", this);
    auto* trace_widget = new QWidget(trace_dock_);
    auto* trace_layout = new QVBoxLayout(trace_widget);
    auto* preset_combo = new QComboBox(trace_widget);
    preset_combo->addItems({"Logo", "Line Art", "Flat Illustration", "Photo Stylization"});
    auto* trace_btn = new QPushButton("Trace Top Raster Layer", trace_widget);
    trace_layout->addWidget(preset_combo);
    trace_layout->addWidget(trace_btn);
    trace_layout->addStretch();
    trace_dock_->setWidget(trace_widget);
    addDockWidget(Qt::RightDockWidgetArea, trace_dock_);
    connect(trace_btn, &QPushButton::clicked, this, [this, preset_combo] {
        for (auto it = doc_.root_layer_ids.rbegin(); it != doc_.root_layer_ids.rend(); ++it) {
            const auto* l = doc_.find_layer(*it);
            if (l && l->common.kind == doc::LayerKind::Raster) {
                const auto preset = static_cast<workers::VTracerPreset>(preset_combo->currentIndex());
                const auto settings = workers::TraceStudioSettings::for_preset(preset);
                auto res = workers::TraceStudioController::commit_full_resolution_trace(
                    doc_, dispatcher_, *it, settings);
                if (!res) {
                    QMessageBox::warning(this, "Trace Failed",
                                         QString::fromStdString(res.error().message));
                } else {
                    refresh_panels();
                    canvas_->update();
                }
                return;
            }
        }
        QMessageBox::information(this, "Trace", "No raster layer found to trace.");
    });

    // 8. Properties & History
    props_dock_ = new QDockWidget("Properties", this);
    properties_label_ = new QLabel(props_dock_);
    properties_label_->setMargin(8);
    properties_label_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    props_dock_->setWidget(properties_label_);
    addDockWidget(Qt::RightDockWidgetArea, props_dock_);

    history_dock_ = new QDockWidget("History", this);
    history_list_ = new QListWidget(history_dock_);
    history_dock_->setWidget(history_list_);
    addDockWidget(Qt::RightDockWidgetArea, history_dock_);

    // 9. Colour Management Dock (Prepress / Develop)
    colour_dock_ = new QDockWidget("Colour", this);
    auto* colour_widget = new QWidget(colour_dock_);
    auto* colour_layout = new QVBoxLayout(colour_widget);
    auto* profile_combo = new QComboBox(colour_widget);
    profile_combo->addItems({"sRGB IEC61966-2.1", "Display P3", "Adobe RGB (1998)",
                             "ISO Coated v2 (FOGRA39 CMYK Simulation)"});
    auto* assign_btn = new QPushButton("Assign Profile", colour_widget);
    auto* convert_btn = new QPushButton("Convert Profile", colour_widget);
    auto* soft_proof_cb = new QCheckBox("Soft Proof (FOGRA39)", colour_widget);
    auto* gamut_cb = new QCheckBox("Gamut Warning", colour_widget);
    colour_layout->addWidget(profile_combo);
    colour_layout->addWidget(assign_btn);
    colour_layout->addWidget(convert_btn);
    colour_layout->addWidget(soft_proof_cb);
    colour_layout->addWidget(gamut_cb);
    colour_layout->addStretch();
    colour_dock_->setWidget(colour_widget);
    addDockWidget(Qt::RightDockWidgetArea, colour_dock_);

    auto selected_profile = [profile_combo]() {
        return color::ColorManager::profile_from_name(profile_combo->currentText().toStdString());
    };
    connect(assign_btn, &QPushButton::clicked, this, [this, selected_profile] {
        (void)color::ColorManager::assign_profile(doc_, selected_profile());
        refresh_panels();
        canvas_->update();
    });
    connect(convert_btn, &QPushButton::clicked, this, [this, selected_profile] {
        (void)color::ColorManager::convert_profile(doc_, selected_profile());
        refresh_panels();
        canvas_->update();
    });
    connect(soft_proof_cb, &QCheckBox::toggled, this,
            [this](bool on) { canvas_->set_soft_proof(on); });
    connect(gamut_cb, &QCheckBox::toggled, this,
            [this](bool on) { canvas_->set_gamut_warning(on); });

    // 10. Typography Docks (Character / Paragraph)
    char_dock_ = new QDockWidget("Character", this);
    auto* char_widget = new QWidget(char_dock_);
    auto* char_layout = new QVBoxLayout(char_widget);
    auto* font_size_spin = new QDoubleSpinBox(char_widget);
    font_size_spin->setRange(4.0, 512.0);
    font_size_spin->setValue(36.0);
    font_size_spin->setSuffix(" px");
    auto* tracking_spin = new QDoubleSpinBox(char_widget);
    tracking_spin->setRange(-0.5, 2.0);
    tracking_spin->setSingleStep(0.05);
    tracking_spin->setSuffix(" em");
    auto* leading_spin = new QDoubleSpinBox(char_widget);
    leading_spin->setRange(0.8, 3.0);
    leading_spin->setValue(1.25);
    leading_spin->setSingleStep(0.05);
    auto* save_style_btn = new QPushButton("Save Text Style...", char_widget);
    auto* outline_btn = new QPushButton("Convert Top Text to Outlines", char_widget);
    char_layout->addWidget(font_size_spin);
    char_layout->addWidget(tracking_spin);
    char_layout->addWidget(leading_spin);
    char_layout->addWidget(save_style_btn);
    char_layout->addWidget(outline_btn);
    char_layout->addStretch();
    char_dock_->setWidget(char_widget);
    addDockWidget(Qt::RightDockWidgetArea, char_dock_);

    para_dock_ = new QDockWidget("Paragraph", this);
    auto* para_widget = new QWidget(para_dock_);
    auto* para_layout = new QVBoxLayout(para_widget);
    auto* align_combo = new QComboBox(para_widget);
    align_combo->addItems({"Left", "Center", "Right", "Justify"});
    auto* col_spin = new QSpinBox(para_widget);
    col_spin->setRange(1, 6);
    col_spin->setValue(1);
    auto* gap_spin = new QDoubleSpinBox(para_widget);
    gap_spin->setRange(0.0, 200.0);
    gap_spin->setValue(16.0);
    gap_spin->setSuffix(" px");
    para_layout->addWidget(align_combo);
    para_layout->addWidget(col_spin);
    para_layout->addWidget(gap_spin);
    para_layout->addStretch();
    para_dock_->setWidget(para_widget);
    addDockWidget(Qt::RightDockWidgetArea, para_dock_);

    connect(save_style_btn, &QPushButton::clicked, this,
            [this, font_size_spin, tracking_spin, leading_spin, align_combo, col_spin, gap_spin] {
                bool ok = false;
                const QString name = QInputDialog::getText(this, "Save Text Style", "Style name:",
                                                           QLineEdit::Normal, "Body", &ok);
                if (!ok || name.isEmpty()) return;
                typo::TextStylePreset preset;
                preset.name = name.toStdString();
                preset.character.font_size_px = font_size_spin->value();
                preset.character.tracking_em = tracking_spin->value();
                preset.character.leading_multiplier = leading_spin->value();
                preset.paragraph.align = static_cast<doc::TextAlign>(align_combo->currentIndex());
                preset.paragraph.column_count = col_spin->value();
                preset.paragraph.column_gap_px = gap_spin->value();
                (void)settings_.save_text_style(preset.name, preset.to_json().dump(2));
            });

    connect(outline_btn, &QPushButton::clicked, this, [this] {
        for (auto it = doc_.root_layer_ids.rbegin(); it != doc_.root_layer_ids.rend(); ++it) {
            const auto* l = doc_.find_layer(*it);
            if (l && l->common.kind == doc::LayerKind::Text) {
                typo::TextShaper shaper;
                const auto fb = typo::FontFallbackChain::system_default();
                auto res = typo::TextLayoutEngine::convert_text_layer_to_outlines(
                    doc_, dispatcher_, *it, shaper, fb, true);
                if (res) {
                    refresh_panels();
                    canvas_->update();
                }
                return;
            }
        }
    });

    // 11. Preflight Dock
    preflight_dock_ = new QDockWidget("Preflight", this);
    auto* preflight_widget = new QWidget(preflight_dock_);
    auto* preflight_layout = new QVBoxLayout(preflight_widget);
    auto* pf_preset_combo = new QComboBox(preflight_widget);
    for (const auto& preset : prepress::PrintPresetCatalog::all_presets()) {
        pf_preset_combo->addItem(QString::fromStdString(preset.name),
                                 QString::fromStdString(preset.id));
    }
    auto* pf_run_btn = new QPushButton("Run Preflight", preflight_widget);
    auto* pf_findings = new QListWidget(preflight_widget);
    preflight_layout->addWidget(pf_preset_combo);
    preflight_layout->addWidget(pf_run_btn);
    preflight_layout->addWidget(pf_findings);
    preflight_dock_->setWidget(preflight_widget);
    addDockWidget(Qt::RightDockWidgetArea, preflight_dock_);

    connect(pf_run_btn, &QPushButton::clicked, this, [this, pf_preset_combo, pf_findings] {
        pf_findings->clear();
        prepress::PreflightConfig cfg;
        const std::string pid = pf_preset_combo->currentData().toString().toStdString();
        if (auto preset = prepress::PrintPresetCatalog::find_by_id(pid)) {
            cfg.min_effective_dpi = preset->min_effective_dpi;
            cfg.warn_effective_dpi = preset->dpi;
            cfg.required_bleed = preset->bleed;
            cfg.required_safe = preset->safe;
            cfg.require_cmyk_or_print_profile =
                (preset->target_profile == color::ColorProfileId::CmykFogra39 ||
                 preset->target_profile == color::ColorProfileId::CmykSwopV2);
        }
        const auto rep = prepress::PreflightEngine::run(doc_, cfg);
        for (const auto& f : rep.findings) {
            const QString sev =
                QString::fromStdString(std::string(prepress::PreflightEngine::severity_name(f.severity)))
                    .toUpper();
            pf_findings->addItem(QString("[%1] %2: %3")
                                     .arg(sev, QString::fromStdString(f.code),
                                          QString::fromStdString(f.message)));
        }
    });

    // Cleanly stack/tabify docks so workspace stays uncluttered
    tabifyDockWidget(histogram_dock_, nav_dock_);
    tabifyDockWidget(layers_dock_, adjustments_dock_);
    tabifyDockWidget(layers_dock_, develop_dock_);
    tabifyDockWidget(layers_dock_, vector_dock_);
    tabifyDockWidget(layers_dock_, trace_dock_);
    tabifyDockWidget(props_dock_, history_dock_);
    tabifyDockWidget(props_dock_, colour_dock_);
    tabifyDockWidget(props_dock_, char_dock_);
    tabifyDockWidget(props_dock_, para_dock_);
    tabifyDockWidget(props_dock_, preflight_dock_);
}

void MainWindow::build_command_palette() {
    commands_.clear();
    commands_.push_back({"Switch to Photo Persona", "Persona", [this] { switch_persona(StudioPersona::Photo); }});
    commands_.push_back({"Switch to Develop Persona (Lightroom)", "Persona", [this] { switch_persona(StudioPersona::Develop); }});
    commands_.push_back({"Switch to Vector Persona (Illustrator)", "Persona", [this] { switch_persona(StudioPersona::Vector); }});
    commands_.push_back({"Switch to Prepress Persona", "Persona", [this] { switch_persona(StudioPersona::Prepress); }});
    commands_.push_back({"Brush Tool (B)", "Tool", [this] { canvas_->set_active_tool(ActiveTool::Brush); }});
    commands_.push_back({"Clone Stamp (S)", "Tool", [this] { canvas_->set_active_tool(ActiveTool::CloneStamp); }});
    commands_.push_back({"Healing Brush (J)", "Tool", [this] { canvas_->set_active_tool(ActiveTool::Heal); }});
    commands_.push_back({"Pen Tool (P)", "Tool", [this] { canvas_->set_active_tool(ActiveTool::Pen); }});
    commands_.push_back({"Node Edit Tool (A)", "Tool", [this] { canvas_->set_active_tool(ActiveTool::NodeEdit); }});
    commands_.push_back({"Pathfinder: Unite", "Vector", [this] { run_pathfinder(0); }});
    commands_.push_back({"Pathfinder: Intersect", "Vector", [this] { run_pathfinder(1); }});
    commands_.push_back({"Pathfinder: Subtract", "Vector", [this] { run_pathfinder(2); }});
    commands_.push_back({"Pathfinder: Exclude", "Vector", [this] { run_pathfinder(3); }});
    for (const auto& pr : compositor::DevelopPipeline::presets()) {
        const std::string pid = pr.id;
        commands_.push_back({QString::fromStdString("Preset: " + pr.name), "Develop",
                             [this, pid] {
                                 switch_persona(StudioPersona::Develop);
                                 apply_develop_preset(pid);
                             }});
    }
    commands_.push_back({"Export PNG", "Export", [this] { on_export("png"); }});
    commands_.push_back({"Export JPEG", "Export", [this] { on_export("jpg"); }});
    commands_.push_back({"Export WebP", "Export", [this] { on_export("webp"); }});
    commands_.push_back({"Export PDF/X-4", "Export", [this] { on_export("pdf"); }});
    commands_.push_back({"Export PDF/X-1a", "Export", [this] { on_export("pdfx1a"); }});
}

void MainWindow::open_command_palette() {
    CommandPaletteDialog dlg(commands_, this);
    dlg.exec();
}

void MainWindow::apply_develop_preset(const std::string& preset_id) {
    auto found = compositor::DevelopPipeline::find_preset(preset_id);
    if (!found) return;
    develop_settings_ = found->settings;
    sync_develop_controls();
}

void MainWindow::sync_develop_controls() {
    const double vals[12] = {
        develop_settings_.temperature, develop_settings_.tint,
        develop_settings_.exposure_ev * 10.0, develop_settings_.contrast,
        develop_settings_.highlights, develop_settings_.shadows,
        develop_settings_.whites, develop_settings_.blacks,
        develop_settings_.clarity, develop_settings_.vibrance,
        develop_settings_.saturation, develop_settings_.vignette,
    };
    for (std::size_t i = 0; i < std::min<std::size_t>(12, develop_sliders_.size()); ++i) {
        if (develop_sliders_[i]) {
            develop_sliders_[i]->blockSignals(true);
            develop_sliders_[i]->setValue(static_cast<int>(std::lround(vals[i])));
            develop_sliders_[i]->blockSignals(false);
        }
    }
    canvas_->set_live_develop(develop_settings_);
}

void MainWindow::run_pathfinder(int op_kind) {
    std::vector<Uuid> vec_ids;
    for (auto it = doc_.root_layer_ids.rbegin();
         it != doc_.root_layer_ids.rend() && vec_ids.size() < 2; ++it) {
        if (const auto* l = doc_.find_layer(*it);
            l && (l->common.kind == doc::LayerKind::Vector ||
                  l->common.kind == doc::LayerKind::Shape) &&
            !l->vector.paths.empty()) {
            vec_ids.push_back(*it);
        }
    }
    if (vec_ids.empty()) return;

    doc::VectorPath result;
    std::string label = "Pathfinder";
    if (op_kind == 4) {
        const auto* a = doc_.find_layer(vec_ids[0]);
        result = tools::offset_path_native(a->vector.paths.front(), 4.0);
        label = "Offset Path";
    } else if (vec_ids.size() >= 2) {
        const auto* top = doc_.find_layer(vec_ids[0]);
        const auto* bot = doc_.find_layer(vec_ids[1]);
        tools::BooleanOp bop = tools::BooleanOp::Union;
        if (op_kind == 1) bop = tools::BooleanOp::Intersection;
        else if (op_kind == 2) bop = tools::BooleanOp::Difference;
        else if (op_kind == 3) bop = tools::BooleanOp::Exclusion;
        result = tools::boolean_op_native(bot->vector.paths.front(), top->vector.paths.front(), bop);
    } else {
        return;
    }

    doc::Layer out_layer;
    out_layer.common.name = label;
    out_layer.common.kind = doc::LayerKind::Vector;
    out_layer.vector.paths.push_back(std::move(result));
    canvas_->set_selected_layer(out_layer.common.id);
    (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(out_layer)));
    refresh_panels();
    canvas_->update();
}

void MainWindow::refresh_panels() {
    syncing_layers_ui_ = true;
    layers_list_->clear();
    int sel_row = -1;
    const auto sid = canvas_->selected_layer();
    for (std::size_t i = 0; i < doc_.root_layer_ids.size(); ++i) {
        const Uuid& rid = doc_.root_layer_ids[i];
        if (const auto* l = doc_.find_layer(rid)) {
            layers_list_->addItem(QString("%1 %2")
                                      .arg(layer_kind_badge(l->common.kind),
                                           QString::fromStdString(l->common.name)));
            if (sid && *sid == rid) {
                sel_row = static_cast<int>(i);
            }
        }
    }
    if (sel_row >= 0) {
        layers_list_->setCurrentRow(sel_row);
    }
    syncing_layers_ui_ = false;

    history_list_->clear();
    history_list_->addItem(QString("Undo steps: %1 | Redo steps: %2")
                               .arg(undo_.undo_count())
                               .arg(undo_.redo_count()));

    properties_label_->setText(
        QString("Title: %1\nSize: %2 x %3 px\nDPI: %4 x %5\nArtboards: %6\nGuides: %7\nLayers: %8")
            .arg(QString::fromStdString(doc_.title))
            .arg(doc_.pixel_dimensions.width)
            .arg(doc_.pixel_dimensions.height)
            .arg(doc_.dpi_x)
            .arg(doc_.dpi_y)
            .arg(doc_.artboards.size())
            .arg(doc_.guides.size())
            .arg(doc_.root_layer_ids.size()));

    const char* p_label = (persona_ == StudioPersona::Develop)   ? "Develop"
                          : (persona_ == StudioPersona::Vector)  ? "Vector"
                          : (persona_ == StudioPersona::Prepress) ? "Prepress"
                                                                  : "Photo";
    status_label_->setText(
        QString("%1 | Zoom: %2% | %3x%4 px | %5 | rev %6")
            .arg(p_label)
            .arg(static_cast<int>(canvas_->zoom() * 100.0))
            .arg(doc_.pixel_dimensions.width)
            .arg(doc_.pixel_dimensions.height)
            .arg(QString::fromStdString(doc_.icc_profile_name))
            .arg(doc_.revision));
}

bool MainWindow::confirm_unsaved() {
    if (saved_revision_ == doc_.revision) return true;
    const auto choice = QMessageBox::warning(
        this, "Unsaved changes", "Save changes to the current project?",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && on_save_ogd());
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!confirm_unsaved()) {
        event->ignore();
        return;
    }
    (void)recovery_.end_session_clean(doc_.id);
    event->accept();
}

void MainWindow::replace_document(doc::Document next, std::filesystem::path path) {
    (void)recovery_.end_session_clean(doc_.id);
    doc_ = std::move(next);
    current_path_ = std::move(path);
    saved_revision_ = doc_.revision;
    checkpoint_revision_ = doc_.revision;
    undo_.reset(doc_.id);
    active_journal_ = recovery_.journal_for(doc_.id);
    if (!recovery_.begin_session(doc_, current_path_)) {
        QMessageBox::warning(this, "Recovery", "Could not start crash recovery.");
    }
    canvas_->reset_document_state();
    develop_settings_ = {};
    sync_develop_controls();
    refresh_panels();
}

void MainWindow::on_new_document() {
    if (!confirm_unsaved()) return;
    replace_document(doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, PhysicalUnit::Millimeters}, 150.0, 150.0), {});
}

void MainWindow::on_open_ogd() {
    const QString file = QFileDialog::getOpenFileName(this, "Open Project", {}, "Omega Document (*.ogd)");
    if (!file.isEmpty()) open_project(std::filesystem::path(file.toStdU16String()));
}

void MainWindow::open_project(const std::filesystem::path& path) {
    if (!confirm_unsaved()) return;
    auto loaded = formats::load_ogd(path);
    if (!loaded) {
        QMessageBox::warning(this, "Open Failed", QString::fromStdString(loaded.error().message));
        return;
    }
    replace_document(std::move(loaded.value()), path);
}

bool MainWindow::on_save_ogd() {
    auto path = current_path_;
    if (path.empty()) {
        const QString file =
            QFileDialog::getSaveFileName(this, "Save Project", {}, "Omega Document (*.ogd)");
        if (file.isEmpty()) return false;
        path = std::filesystem::path(file.toStdU16String());
    }
    if (auto r = formats::save_ogd(doc_, path); !r) {
        QMessageBox::warning(this, "Save Failed", QString::fromStdString(r.error().message));
        return false;
    }
    current_path_ = std::move(path);
    saved_revision_ = doc_.revision;
    if (!recovery_.checkpoint(doc_)) {
        statusBar()->showMessage("Project saved, recovery checkpoint failed.", 15000);
    }
    return true;
}

void MainWindow::on_export(const std::string& ext) {
    const bool pdf = ext == "pdf" || ext == "pdfx1a";
    formats::ExportOptions opts;
    if (pdf) {
        const auto profile = QFileDialog::getOpenFileName(
            this, "Select printer CMYK profile", {}, "Printer ICC (*.icc *.icm *.ICC *.ICM)");
        if (profile.isEmpty()) return;
        opts.output_profile = std::filesystem::path(profile.toStdU16String());
        QMessageBox::information(this, "Print proof",
            "Source colours are treated as sRGB. Check the proof with independent PDF/X preflight before printing.");
    }
    const QString filter = QString("Export (*.%1)").arg(QString::fromStdString(pdf ? "pdf" : ext));
    const QString file = QFileDialog::getSaveFileName(this, "Export Document", {}, filter);
    if (file.isEmpty()) return;
    if (ext == "bmp") opts.format = formats::ExportFormat::Bmp;
    else if (ext == "tiff") opts.format = formats::ExportFormat::Tiff;
    else if (ext == "jpg" || ext == "jpeg") opts.format = formats::ExportFormat::Jpeg;
    else if (ext == "webp") opts.format = formats::ExportFormat::Webp;
    else if (ext == "svg") opts.format = formats::ExportFormat::Svg;
    else if (ext == "ora") opts.format = formats::ExportFormat::Ora;
    else if (ext == "pdf") opts.format = formats::ExportFormat::Pdf;
    else if (ext == "pdfx1a") opts.format = formats::ExportFormat::PdfX1a;
    else opts.format = formats::ExportFormat::Png;
    if (auto r = formats::export_document(doc_, std::filesystem::path(file.toStdU16String()), opts); !r) {
        QMessageBox::warning(this, "Export Failed", QString::fromStdString(r.error().message));
    }
}

bool MainWindow::run_smoke_test(const std::filesystem::path& sandbox) {
    // 1. Photo Persona: Raster layer, Brush stroke, Clone Stamp, Undo/Redo
    switch_persona(StudioPersona::Photo);
    doc::Layer raster;
    raster.common.name = "SmokeRaster";
    raster.common.kind = doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(20, 20, 120, 90, doc::Rgba8{30, 110, 220, 255});
    const Uuid lid = raster.common.id;
    if (!dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(raster)))) {
        return false;
    }

    tools::BrushEngine brush;
    tools::BrushSettings bs;
    bs.kind = tools::BrushKind::SoftBrush;
    bs.size_px = 14.0;
    bs.color = doc::ColorRgba{0.9f, 0.2f, 0.1f, 1.0f};
    if (!brush.begin_stroke(doc_, lid, bs)) return false;
    if (!brush.add_sample(doc_, tools::PointerSample{{30.0, 30.0}, 1.0f, 0.0})) return false;
    if (!brush.add_sample(doc_, tools::PointerSample{{70.0, 60.0}, 1.0f, 16.0})) return false;
    if (!brush.end_stroke(doc_, dispatcher_)) return false;

    tools::RetouchSettings rcfg;
    rcfg.radius = 6.0;
    if (!tools::CloneStampTool::apply_stamp(doc_, dispatcher_, lid, 30.0, 30.0, 90.0, 70.0, rcfg)) {
        return false;
    }
    if (undo_.undo_count() < 3) return false;
    if (!undo_.undo(doc_)) return false;
    if (!undo_.redo(doc_)) return false;

    // 2. Develop Persona: Preset + Split-View + Non-Destructive Develop Layer
    switch_persona(StudioPersona::Develop);
    apply_develop_preset("vivid-landscape");
    canvas_->set_split_view(true);
    const QPixmap dev_shot = canvas_->grab();
    if (dev_shot.isNull() || dev_shot.width() <= 0) return false;
    canvas_->set_split_view(false);
    if (!histogram_ || histogram_->data().total_pixels == 0) return false;
    if (!navigator_ || !navigator_->has_preview()) return false;

    doc::Layer dev_layer;
    dev_layer.common.name = "Develop Grade";
    dev_layer.common.kind = doc::LayerKind::Adjustment;
    dev_layer.adjustment.filter_id = "develop";
    dev_layer.adjustment.parameters = develop_settings_.to_json();
    if (!dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(dev_layer)))) {
        return false;
    }

    // 3. Vector Persona: 2 overlapping shapes + Pathfinder Unite + Align
    switch_persona(StudioPersona::Vector);
    doc::Layer va;
    va.common.name = "RectA";
    va.common.kind = doc::LayerKind::Vector;
    va.vector.paths.push_back(tools::make_rectangle(Rect2d{40, 40, 80, 60}, 6.0));
    doc::Layer vb;
    vb.common.name = "EllipseB";
    vb.common.kind = doc::LayerKind::Vector;
    vb.vector.paths.push_back(tools::make_ellipse(Rect2d{80, 60, 80, 60}));
    if (!dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(va)))) return false;
    if (!dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(vb)))) return false;
    run_pathfinder(0); // Unite
    if (!tools::align_layers(doc_, dispatcher_, doc_.root_layer_ids, tools::AlignEdge::Left)) {
        return false;
    }

    // 4. Prepress Persona: Themes, Soft-Proof, Preflight, final canvas grab
    switch_persona(StudioPersona::Prepress);
    apply_theme(settings::ThemeKind::Light);
    apply_theme(settings::ThemeKind::Dark);
    canvas_->set_soft_proof(true);
    canvas_->set_soft_proof(false);
    refresh_panels();

    const auto pf = prepress::PreflightEngine::run(doc_);
    (void)pf;

    const QPixmap shot = canvas_->grab();
    if (shot.isNull() || shot.width() <= 0 || shot.height() <= 0) return false;

    // Exercise actual modal decisions in the offscreen Qt event loop.
    QList<QMessageBox::StandardButton> replies;
    QTimer responder;
    connect(&responder, &QTimer::timeout, this, [&replies] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (!replies.empty()) {
                if (auto* button = box->button(replies.front())) {
                    replies.pop_front();
                    button->click();
                }
            }
        }
    });
    responder.start(20);
    const auto original = doc_.id;
    replies.append(QMessageBox::Cancel);
    on_new_document();
    if (doc_.id != original || !undo_.can_undo()) return false;
    replies.append(QMessageBox::Cancel);
    if (close() || doc_.id != original) return false;

    // A directory cannot be replaced with a project file.
    current_path_ = sandbox / "recovery";
    replies.append(QMessageBox::Save);
    replies.append(QMessageBox::Ok);
    on_new_document();
    if (doc_.id != original || saved_revision_ == doc_.revision) return false;
    current_path_ = sandbox / "saved.ogd";
    replies.append(QMessageBox::Save);
    on_new_document();
    if (doc_.id == original || undo_.can_undo() || undo_.can_redo()) return false;
    const auto saved = formats::load_ogd(sandbox / "saved.ogd");
    if (!saved || saved.value().id != original) return false;
    if (!dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(doc::Layer{}))) return false;
    if (!undo_.undo(doc_)) return false;
    const auto second = doc_.id;
    replies.append(QMessageBox::Cancel);
    open_project(sandbox / "saved.ogd");
    if (doc_.id != second || !undo_.can_redo()) return false;
    replies.append(QMessageBox::Discard);
    replies.append(QMessageBox::Ok);
    open_project(sandbox / "missing.ogd");
    if (doc_.id != second || !undo_.can_redo()) return false;
    replies.append(QMessageBox::Discard);
    open_project(sandbox / "saved.ogd");
    return doc_.id == original && replies.empty() && !undo_.can_redo() && !undo_.can_undo() && !canvas_->selected_layer() &&
           saved_revision_ == doc_.revision;
}

} // namespace omega::ui
