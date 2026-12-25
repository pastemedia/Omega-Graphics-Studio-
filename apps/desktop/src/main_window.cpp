// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "theme_manager.hpp"

#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/trace_studio.hpp"

#include <QAction>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

namespace omega::ui {

MainWindow::MainWindow(doc::Document doc, settings::SettingsStore& settings,
                       recovery::SessionRecoveryManager& recovery, QWidget* parent)
    : QMainWindow(parent),
      doc_(std::move(doc)),
      active_journal_(recovery.journal_for(doc_.id)),
      dispatcher_(undo_, &active_journal_),
      settings_(settings),
      recovery_(recovery) {
    setWindowTitle("Omega Graphics Studio");
    resize(1280, 800);

    (void)recovery_.begin_session(doc_);

    canvas_ = new CanvasViewportWidget(doc_, dispatcher_, this);
    canvas_->on_state_changed = [this] { refresh_panels(); };
    setCentralWidget(canvas_);

    build_menus_and_bars();
    build_docks();
    apply_theme(settings_.get_theme());
    refresh_panels();
}

MainWindow::~MainWindow() {
    (void)recovery_.end_session_clean(doc_.id);
}

void MainWindow::apply_theme(settings::ThemeKind theme) {
    setStyleSheet(stylesheet_for_theme(theme));
    (void)settings_.set_theme(theme);
}

void MainWindow::build_menus_and_bars() {
    // Menus
    auto* file_menu = menuBar()->addMenu("&File");
    file_menu->addAction("&New Document...", this, &MainWindow::on_new_document, QKeySequence::New);
    file_menu->addAction("&Open .ogd...", this, &MainWindow::on_open_ogd, QKeySequence::Open);
    file_menu->addAction("&Save .ogd...", this, &MainWindow::on_save_ogd, QKeySequence::Save);
    file_menu->addSeparator();
    file_menu->addAction("Export &PNG...", [this] { on_export("png"); });
    file_menu->addAction("Export &BMP...", [this] { on_export("bmp"); });
    file_menu->addAction("Export &TIFF...", [this] { on_export("tiff"); });
    file_menu->addAction("Export &SVG...", [this] { on_export("svg"); });
    file_menu->addSeparator();
    file_menu->addAction("E&xit", this, &QWidget::close);

    auto* edit_menu = menuBar()->addMenu("&Edit");
    edit_menu->addAction("&Undo", [this] { (void)undo_.undo(doc_); refresh_panels(); canvas_->update(); },
                         QKeySequence::Undo);
    edit_menu->addAction("&Redo", [this] { (void)undo_.redo(doc_); refresh_panels(); canvas_->update(); },
                         QKeySequence::Redo);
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
        l.raster.tiles.fill_rect(40, 40, 120, 80, doc::Rgba8{40, 130, 220, 255});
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
        QMessageBox::about(this, "About Omega Graphics Studio",
                           "Omega Graphics Studio 0.1.0\nLicensed under GPL-3.0-or-later.");
    });

    // Left grouped toolbar
    auto* left_bar = addToolBar("Tools");
    left_bar->setMovable(false);
    addToolBar(Qt::LeftToolBarArea, left_bar);
    left_bar->addAction("Move", [this] { canvas_->set_active_tool(ActiveTool::Move); });
    left_bar->addAction("Crop", [this] { canvas_->set_active_tool(ActiveTool::Crop); });
    left_bar->addAction("Vector", [this] { canvas_->set_active_tool(ActiveTool::Vector); });
    left_bar->addAction("Text", [this] { canvas_->set_active_tool(ActiveTool::Text); });
    left_bar->addAction("Zoom", [this] { canvas_->set_active_tool(ActiveTool::Zoom); });

    // Status bar
    status_label_ = new QLabel(this);
    statusBar()->addPermanentWidget(status_label_);
}

void MainWindow::build_docks() {
    auto* layers_dock = new QDockWidget("Layers", this);
    layers_list_ = new QListWidget(layers_dock);
    layers_dock->setWidget(layers_list_);
    addDockWidget(Qt::RightDockWidgetArea, layers_dock);

    auto* props_dock = new QDockWidget("Properties", this);
    properties_label_ = new QLabel(props_dock);
    properties_label_->setMargin(8);
    properties_label_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    props_dock->setWidget(properties_label_);
    addDockWidget(Qt::RightDockWidgetArea, props_dock);

    auto* history_dock = new QDockWidget("History", this);
    history_list_ = new QListWidget(history_dock);
    history_dock->setWidget(history_list_);
    addDockWidget(Qt::RightDockWidgetArea, history_dock);

    auto* nav_dock = new QDockWidget("Navigator", this);
    nav_dock->setWidget(new QLabel("Overview Preview (Phase 2)", nav_dock));
    addDockWidget(Qt::RightDockWidgetArea, nav_dock);

    auto* colour_dock = new QDockWidget("Colour", this);
    colour_dock->setWidget(new QLabel("sRGB / LittleCMS 2 (Phase 4)", colour_dock));
    addDockWidget(Qt::RightDockWidgetArea, colour_dock);

    auto* trace_dock = new QDockWidget("Trace", this);
    auto* trace_widget = new QWidget(trace_dock);
    auto* trace_layout = new QVBoxLayout(trace_widget);
    auto* preset_combo = new QComboBox(trace_widget);
    preset_combo->addItems({"Logo", "Line Art", "Flat Illustration", "Photo Stylization"});
    auto* trace_btn = new QPushButton("Trace Top Raster Layer", trace_widget);
    trace_layout->addWidget(preset_combo);
    trace_layout->addWidget(trace_btn);
    trace_layout->addStretch();
    trace_dock->setWidget(trace_widget);
    addDockWidget(Qt::RightDockWidgetArea, trace_dock);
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
                    QString msg = QString("Created %1 paths (%2 nodes)")
                                      .arg(res.value().path_count)
                                      .arg(res.value().node_count);
                    if (res.value().complexity_warning) {
                        msg += "\nWarning: High node count.";
                    }
                    QMessageBox::information(this, "Trace Complete", msg);
                    refresh_panels();
                    canvas_->update();
                }
                return;
            }
        }
        QMessageBox::information(this, "Trace", "No raster layer found to trace.");
    });
}

void MainWindow::refresh_panels() {
    layers_list_->clear();
    for (const auto& rid : doc_.root_layer_ids) {
        if (const auto* l = doc_.find_layer(rid)) {
            layers_list_->addItem(QString::fromStdString(l->common.name));
        }
    }
    history_list_->clear();
    history_list_->addItem(QString("Undo steps: %1 | Redo steps: %2")
                               .arg(undo_.undo_count())
                               .arg(undo_.redo_count()));

    properties_label_->setText(
        QString("Title: %1\nSize: %2 x %3 px\nDPI: %4 x %5\nArtboards: %6\nGuides: %7")
            .arg(QString::fromStdString(doc_.title))
            .arg(doc_.pixel_dimensions.width)
            .arg(doc_.pixel_dimensions.height)
            .arg(doc_.dpi_x)
            .arg(doc_.dpi_y)
            .arg(doc_.artboards.size())
            .arg(doc_.guides.size()));

    status_label_->setText(
        QString("Zoom: %1% | %2x%3 px | %4 | rev %5")
            .arg(static_cast<int>(canvas_->zoom() * 100.0))
            .arg(doc_.pixel_dimensions.width)
            .arg(doc_.pixel_dimensions.height)
            .arg(QString::fromStdString(doc_.icc_profile_name))
            .arg(doc_.revision));
}

void MainWindow::on_new_document() {
    (void)recovery_.end_session_clean(doc_.id);
    doc_ = doc::Document::create_from_physical("Untitled", {210.0, 297.0, PhysicalUnit::Millimeters},
                                               150.0, 150.0);
    active_journal_ = recovery_.journal_for(doc_.id);
    (void)recovery_.begin_session(doc_);
    current_path_.clear();
    refresh_panels();
    canvas_->update();
}

void MainWindow::on_open_ogd() {
    const QString file = QFileDialog::getOpenFileName(this, "Open Project", {}, "Omega Document (*.ogd)");
    if (file.isEmpty()) return;
    auto loaded = formats::load_ogd(file.toStdString());
    if (!loaded) {
        QMessageBox::warning(this, "Open Failed", QString::fromStdString(loaded.error().message));
        return;
    }
    (void)recovery_.end_session_clean(doc_.id);
    doc_ = std::move(loaded.value());
    current_path_ = file.toStdString();
    active_journal_ = recovery_.journal_for(doc_.id);
    (void)recovery_.begin_session(doc_, current_path_);
    refresh_panels();
    canvas_->update();
}

void MainWindow::on_save_ogd() {
    if (current_path_.empty()) {
        const QString file =
            QFileDialog::getSaveFileName(this, "Save Project", {}, "Omega Document (*.ogd)");
        if (file.isEmpty()) return;
        current_path_ = file.toStdString();
    }
    if (auto r = formats::save_ogd(doc_, current_path_); !r) {
        QMessageBox::warning(this, "Save Failed", QString::fromStdString(r.error().message));
        return;
    }
    (void)recovery_.checkpoint(doc_);
}

void MainWindow::on_export(const std::string& ext) {
    const QString filter = QString("Export (*.%1)").arg(QString::fromStdString(ext));
    const QString file = QFileDialog::getSaveFileName(this, "Export Document", {}, filter);
    if (file.isEmpty()) return;
    formats::ExportOptions opts;
    if (ext == "bmp") opts.format = formats::ExportFormat::Bmp;
    else if (ext == "tiff") opts.format = formats::ExportFormat::Tiff;
    else if (ext == "svg") opts.format = formats::ExportFormat::Svg;
    else opts.format = formats::ExportFormat::Png;
    if (auto r = formats::export_document(doc_, file.toStdString(), opts); !r) {
        QMessageBox::warning(this, "Export Failed", QString::fromStdString(r.error().message));
    }
}

} // namespace omega::ui
