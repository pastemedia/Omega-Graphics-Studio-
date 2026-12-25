// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "theme_manager.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/prepress/preflight.hpp"
#include "omega/prepress/print_presets.hpp"
#include "omega/tools/brush_engine.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/trace_studio.hpp"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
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
    left_bar->addAction("Brush", [this] { canvas_->set_active_tool(ActiveTool::Brush); });
    left_bar->addAction("Eraser", [this] { canvas_->set_active_tool(ActiveTool::Eraser); });
    left_bar->addAction("Select", [this] { canvas_->set_active_tool(ActiveTool::SelectRect); });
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
    connect(layers_list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && static_cast<std::size_t>(row) < doc_.root_layer_ids.size()) {
            canvas_->set_selected_layer(doc_.root_layer_ids[static_cast<std::size_t>(row)]);
        }
    });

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
    auto* colour_widget = new QWidget(colour_dock);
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
    colour_dock->setWidget(colour_widget);
    addDockWidget(Qt::RightDockWidgetArea, colour_dock);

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

    auto* char_dock = new QDockWidget("Character", this);
    auto* char_widget = new QWidget(char_dock);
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
    char_dock->setWidget(char_widget);
    addDockWidget(Qt::RightDockWidgetArea, char_dock);

    auto* para_dock = new QDockWidget("Paragraph", this);
    auto* para_widget = new QWidget(para_dock);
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
    para_dock->setWidget(para_widget);
    addDockWidget(Qt::RightDockWidgetArea, para_dock);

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
                if (!res) {
                    QMessageBox::warning(this, "Convert Failed",
                                         QString::fromStdString(res.error().message));
                } else {
                    refresh_panels();
                    canvas_->update();
                }
                return;
            }
        }
        QMessageBox::information(this, "Text", "No text layer found to convert.");
    });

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

    auto* preflight_dock = new QDockWidget("Preflight", this);
    auto* preflight_widget = new QWidget(preflight_dock);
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
    preflight_dock->setWidget(preflight_widget);
    addDockWidget(Qt::RightDockWidgetArea, preflight_dock);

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
            QString line = QString("[%1] %2").arg(sev, QString::fromStdString(f.code));
            if (!f.layer_name.empty()) {
                line += QString(" (%1)").arg(QString::fromStdString(f.layer_name));
            }
            line += QString(": %1").arg(QString::fromStdString(f.message));
            pf_findings->addItem(line);
        }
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
    else if (ext == "jpg" || ext == "jpeg") opts.format = formats::ExportFormat::Jpeg;
    else if (ext == "webp") opts.format = formats::ExportFormat::Webp;
    else if (ext == "svg") opts.format = formats::ExportFormat::Svg;
    else if (ext == "ora") opts.format = formats::ExportFormat::Ora;
    else if (ext == "pdf") opts.format = formats::ExportFormat::Pdf;
    else if (ext == "pdfx1a") opts.format = formats::ExportFormat::PdfX1a;
    else opts.format = formats::ExportFormat::Png;
    if (auto r = formats::export_document(doc_, file.toStdString(), opts); !r) {
        QMessageBox::warning(this, "Export Failed", QString::fromStdString(r.error().message));
    }
}

bool MainWindow::run_smoke_test() {
    doc::Layer raster;
    raster.common.name = "SmokeRaster";
    raster.common.kind = doc::LayerKind::Raster;
    raster.raster.tiles.fill_rect(20, 20, 80, 60, doc::Rgba8{30, 110, 220, 255});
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

    const std::size_t undos_after_stroke = undo_.undo_count();
    if (undos_after_stroke < 2) return false;
    if (!undo_.undo(doc_)) return false;
    if (!undo_.redo(doc_)) return false;

    apply_theme(settings::ThemeKind::Light);
    apply_theme(settings::ThemeKind::Dark);
    canvas_->set_soft_proof(true);
    canvas_->set_soft_proof(false);
    refresh_panels();

    const auto pf = prepress::PreflightEngine::run(doc_);
    (void)pf;

    const QPixmap shot = canvas_->grab();
    return !shot.isNull() && shot.width() > 0 && shot.height() > 0;
}

} // namespace omega::ui
