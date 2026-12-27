// SPDX-License-Identifier: GPL-3.0-or-later
#include <set>
#include <map>
#include "omega/typography/bundled_fonts.hpp"
#include <QPlainTextEdit>
#include <QKeyEvent>
#include <QMouseEvent>
#include "omega/tools/vector_shapes.hpp"
#include "safe_output.hpp"
#include "workspace.hpp"
#include "staged_output.hpp"
#include <QSaveFile>
#include <QClipboard>
#include "main_window.hpp"
#include "studio_icons.hpp"
#include "theme_manager.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include "omega/prepress/preflight.hpp"
#include "omega/prepress/print_presets.hpp"
#include "suite_paths.hpp"
#include <QPainterPathStroker>
#include "omega/tools/brush_engine.hpp"
#include "omega/tools/retouch_engine.hpp"
#include "omega/tools/vector_arrange.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/workers/trace_studio.hpp"

#include <QAction>
#include <QMenu>
#include <QToolButton>
#include <QSignalBlocker>
#include <QScreen>
#include <QStandardPaths>
#include <QFileInfo>
#include "studio_art.hpp"
#include "omega/render/qpainter_backend.hpp"
#include <QActionGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QCloseEvent>
#include <QTimer>
#include <QTime>
#include <QApplication>
#include <QAbstractButton>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include <future>
#include <atomic>
#include <QProgressDialog>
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

class ProfileEdit final : public cmd::ICommand {
    doc::Document alternate_;
    bool convert_;
public:
    ProfileEdit(doc::Document next,bool convert):alternate_(std::move(next)),convert_(convert){}
    std::string name()const override{return convert_?"Convert profile":"Assign profile";}
    Result<void> validate(const doc::Document& d)const override{
        if(d.id!=alternate_.id||d.revision!=alternate_.revision)
            return Error{ErrorCode::StaleRevision,"Document changed during conversion"};
        return {};
    }
    void execute(doc::Document& d)override{
        if(convert_)d.layers.swap(alternate_.layers);
        d.icc_profile_name.swap(alternate_.icc_profile_name);
        std::swap(d.extra_metadata,alternate_.extra_metadata);
    }
    void undo(doc::Document& d)override{execute(d);}
};
} // namespace

MainWindow::MainWindow(doc::Document doc, settings::SettingsStore& settings,
                       recovery::SessionRecoveryManager& recovery, std::filesystem::path library_path,
                       bool recovered, QWidget* parent, std::filesystem::path initial_path)
    : QMainWindow(parent),
      library_path_(std::move(library_path)),
      doc_(std::move(doc)),
      dispatcher_(undo_),
      settings_(settings),
      recovery_(recovery), current_path_(std::move(initial_path)) {
    setWindowTitle(QStringLiteral("Omega Graphics Studio"));

    setDockNestingEnabled(true);

    if (!recovered) {saved_revision_ = doc_.revision;undo_.mark_saved(doc_.id);}
    recovery_status_=new QLabel;
    recovery_status_->setTextFormat(Qt::PlainText);
    recovery_status_->setAccessibleName("Recovery status");
    statusBar()->addPermanentWidget(recovery_status_);
    if(!update_recovery(true))QMessageBox::warning(this,"Recovery","Could not start crash recovery. Save frequently.");
    else if(recovered)recovery_status_->setText("Recovered · Save a copy");
    undo_.on_commit=[this](const doc::Document& changed){
        if(&changed==&doc_){
            if(undo_.at_saved_position())saved_revision_=changed.revision;
            if(invalidate_preflight_)invalidate_preflight_();
            update_recovery(false);
        }
    };
    auto* checkpoint = new QTimer(this);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        if(!recovery_ready_||doc_.revision!=checkpoint_revision_)update_recovery(false);
    });
    checkpoint->start(60000);

    canvas_ = new CanvasViewportWidget(doc_, dispatcher_, this);
    canvas_->on_state_changed = [this] { refresh_panels(); };
    canvas_->on_frame_rendered = [this, cached=QImage(), key=Uuid{}, revision=doc_.revision]
        (const render::RenderSurface& surf, const Rect2d& vis) mutable {
        if (histogram_ && (histogram_->isVisible() || !histogram_->data().total_pixels)) {
            histogram_->set_histogram(compositor::DevelopPipeline::compute_histogram(surf));
        }
        if (navigator_ && (cached.isNull() || navigator_->isVisible())) {
            if (cached.isNull() || key!=doc_.id || revision!=doc_.revision) {
                const auto width=std::clamp(int(std::min(214.,116.*double(doc_.pixel_dimensions.width)/
                    double(doc_.pixel_dimensions.height))),1,214);
                cached=artwork_preview(doc_,width).toImage();
                key=doc_.id;
                revision=doc_.revision;
            }
            navigator_->update_preview(cached,vis,doc_.pixel_dimensions);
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

    connect(histogram_dock_,&QDockWidget::visibilityChanged,this,[this](bool shown){if(shown)canvas_->update();});
    build_library();
    build_production();
    build_context();
    build_suite();
    canvas_->on_curve=[this](Uuid id,std::size_t index,doc::VectorPath path){
        auto* l=doc_.find_layer(id);
        if(!l||l->common.lock_flags||index>=l->vector.paths.size())return;
        edit_layer(id,[&](auto& layer){layer.vector.paths[index]=std::move(path);},"Reshape curve");
    };
    canvas_->on_edit_text=[this](Uuid id){ edit_type({},id); };
    for (auto* dock : {vector_dock_,char_dock_,para_dock_,preflight_dock_,colour_dock_,
                       trace_dock_,adjustments_dock_}) {
        auto* content=dock->widget();
        auto* scroll=new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(content);
        dock->setWidget(scroll);
    }
    for (auto* dock : findChildren<QDockWidget*>()) dock->setObjectName(dock->windowTitle());
    build_command_palette();
    apply_theme(settings_.get_theme());
    switch_persona(StudioPersona::Photo);
    if (!doc_.root_layer_ids.empty()) canvas_->set_selected_layer(doc_.root_layer_ids.back());
    refresh_panels();
    standard_layout_=saveState();
    // Qt resolves hidden dock tabs during the first layout pass.
    QTimer::singleShot(0,this,[this]{
        if(!isWindow() || isMaximized() || isFullScreen()) return;
        QSize initial(1440,880);
        if (screen() && QApplication::platformName()!="offscreen")
            initial=initial.boundedTo(screen()->availableGeometry().size()-QSize(24,60));
        resize(initial);
        if(initial.width()<1050) library_->hide();
        resizeDocks({library_,layers_dock_},{235,300},Qt::Horizontal);
        resizeDocks({histogram_dock_,layers_dock_,props_dock_},{135,295,295},Qt::Vertical);
        canvas_->fit_page();
    });
}

MainWindow::~MainWindow() = default;

bool MainWindow::update_recovery(bool start){
    // A failed session needs its metadata as well as a fresh checkpoint.
    // Recreate both on the next edit or timer tick.
    recovery_ready_=(start||!recovery_ready_)
        ?recovery_.begin_session(doc_,current_path_).ok():recovery_.checkpoint(doc_).ok();
    if(recovery_ready_){
        checkpoint_revision_=doc_.revision;
        recovery_status_->setText(start?QString():"Recovery copy "+QTime::currentTime().toString("HH:mm:ss"));
    }else{
        recovery_status_->setText("Recovery unavailable · Save now");
        statusBar()->showMessage("Check disk space and permissions. Recovery will retry.",15000);
    }
    return recovery_ready_;
}

void MainWindow::apply_theme(settings::ThemeKind theme) {
    const bool dark=theme==settings::ThemeKind::Dark;
    const QString fg=dark ? "#e4e7ee" : "#252935";
    const QString accent=dark ? "#a69bff" : "#5840bd";
    setStyleSheet(stylesheet_for_theme(theme) + QString(R"(
        QWidget {font-size: 13px;}
        QLabel, QCheckBox, QGroupBox, QDockWidget, QAbstractScrollArea > QWidget > QWidget {color:%1;}
        QPlainTextEdit {background:%3; color:%1; padding:8px;}
        QDockWidget::title {padding:7px 10px; font-weight:600;}
        QToolBar {spacing:5px;}
        QToolBar#Studio {padding:5px 6px;border:none;background:%3;}
        QToolBar#Selection {padding:4px;border:none;}
        QWidget#modes QPushButton {padding:6px 9px;border:none;background:transparent;font-weight:600;color:%1;}
        QWidget#modes QPushButton:hover {background:#504871;color:white;}
        QWidget#modes QPushButton:checked {background:#6450cd;color:white;}
        QToolBar#Studio QPushButton {border-radius:6px;}
        QDockWidget::title {letter-spacing:0.4px;}
        QLineEdit:focus,QComboBox:focus,QDoubleSpinBox:focus {border:1px solid %2;}
        QMainWindow::separator:hover {background:%2;}
        QToolButton#activeTool {background:#433a74; color:white; border-radius:5px; padding:4px 14px 4px 7px;}
        QToolButton#activeTool:hover {background:#5c4f9e;}
        QToolBar#Tools {background:#272932; padding:5px;}
        QToolBar#Tools QToolButton {padding:5px;}
        QToolBar#Tools QToolButton:checked, QPushButton:checked {background:#5547ae; color:white; border-color:#9e91fd;}
        QToolBar#Tools QToolButton:hover {background:#484760;}
        QToolButton#starter {padding:6px; border-radius:7px; background:%3;}
        QToolButton#starter:hover {border:1px solid %2;}
        QLabel#section {font-size:11px; letter-spacing:1px; color:%2; font-weight:700; padding:5px 0;}
        QLabel#project {font-weight:600; padding:0 10px;}
        QPushButton#element {font-size:19px; padding:4px;}
        QPushButton#primary {background:#6a54db; border:1px solid #9f8afa; color:white; font-weight:600; padding:6px 16px;}
        QPushButton#primary:hover {background:#806aef;}
        QListWidget::item {padding:6px; border-radius:4px;}
        QListWidget::item:selected {background:#514694; color:white;}
        QTabBar::tab:selected {border-top:2px solid %2; color:%2;}
        QSlider::sub-page:horizontal {background:%2;}
        QSlider::handle:horizontal {background:%2; border:none;}
        QScrollArea, QScrollArea > QWidget > QWidget {background:%3;}
        QMainWindow::separator {width:4px; height:4px; background:%3;}
        QPushButton:focus, QToolButton:focus {border:1px solid %2;}
        QToolTip {background:#343748; color:white; padding:6px; border:1px solid #706a98;}
    )").arg(fg,accent,dark ? "#20222b" : "#eceef5"));
    if(settings_.get_preference("contrast")=="yes"){
        setStyleSheet(styleSheet()+R"(
          QMainWindow, QMenu, QDialog, QToolBar, QDockWidget::title, QMenuBar, QStatusBar {background:#080b10;color:white;}
          QToolBar#Studio,QToolBar#Tools,QToolBar#Selection {background:#080b10;color:white;}
          QLineEdit,QSpinBox,QDoubleSpinBox,QComboBox,QPushButton,QListWidget,QToolButton {background:#10151d;color:white;border:1px solid #b3c7dd;}
          QPushButton:focus,QToolButton:focus,QLineEdit:focus,QComboBox:focus {border:2px solid #ffe56b;}
          QPushButton:checked,QToolButton:checked,QListWidget::item:selected {background:#122c80;color:white;}
          QLabel,QCheckBox,QGroupBox {color:white;}
        )");
    }
    (void)settings_.set_theme(theme);
}

void MainWindow::switch_persona(StudioPersona persona) {
    if(persona!=persona_&&!resolve_develop())persona=persona_;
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
    set_vis(align_dock_, is_photo || is_vector);
    set_vis(trace_dock_, is_vector);
    set_vis(colour_dock_, is_prepress || is_develop);
    set_vis(char_dock_, is_prepress || is_vector);
    set_vis(para_dock_, is_prepress);
    set_vis(preflight_dock_, is_prepress);
    const bool compactPhoto=is_photo && property("compactPanels").toBool();
    props_dock_->setProperty("collapsedForHeight",compactPhoto);
    history_dock_->setProperty("collapsedForHeight",compactPhoto);
    set_vis(props_dock_, (is_photo && !compactPhoto) || is_vector);
    set_vis(history_dock_, (is_photo && !compactPhoto) || is_develop);

    if (is_develop && develop_dock_) develop_dock_->raise();
    if (is_vector && vector_dock_) vector_dock_->raise();
    if (is_prepress && preflight_dock_) preflight_dock_->raise();
    if (is_photo && layers_dock_) { layers_dock_->raise(); histogram_dock_->raise(); if(!compactPhoto)props_dock_->raise(); }

    refresh_panels();
}

void MainWindow::build_menus_and_bars() {
    auto* file_menu = menuBar()->addMenu("&File");
    file_menu->addAction("&New Document...", QKeySequence::New, this, &MainWindow::new_project_dialog);
    file_menu->addAction("&Open project or book…", QKeySequence::Open, this, &MainWindow::on_open_ogd);
    file_menu->addAction("&Save .ogd...", QKeySequence::Save, this, &MainWindow::on_save_ogd);
    auto* placeAction=file_menu->addAction("Place image…",QKeySequence("Ctrl+Shift+I"),this,[this]{
        place_image(QFileDialog::getOpenFileName(this,"Place image",{},"Images (*.jpg *.jpeg *.png *.bmp *.webp)"));
    });
    placeAction->setObjectName("placeImage");
    file_menu->addAction("Version history…",this,&MainWindow::versions);
    commands_.push_back({"Version history","File",[this]{versions();}});
    file_menu->addAction("Save &As...", QKeySequence::SaveAs, [this] {
        save_project(true);
    });
    file_menu->addSeparator();
    file_menu->addAction("Export PDF for sharing…",[this]{on_export("share");});
    file_menu->addAction("Export outlined PDF…",[this]{on_export("outlined");});
    file_menu->addAction("Export &PNG...", [this] { on_export("png"); });
    file_menu->addAction("Export transparent PNG…",this,[this]{on_export("alpha");});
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
    edit_menu->addAction("&Undo", QKeySequence::Undo,
                         [this] { (void)undo_.undo(doc_); refresh_panels(); canvas_->update(); });
    auto* redoAction=edit_menu->addAction("&Redo",this,[this] {
        (void)undo_.redo(doc_);refresh_panels();canvas_->update();
    });
    redoAction->setShortcuts({QKeySequence("Ctrl+Shift+Z"),QKeySequence("Ctrl+Y")});
    edit_menu->addAction("Cut objects",QKeySequence::Cut,this,[this]{clipboard_objects(false,true);});
    edit_menu->addAction("Copy objects",QKeySequence::Copy,this,[this]{clipboard_objects(false);});
    edit_menu->addAction("Paste objects or image",QKeySequence::Paste,this,[this]{clipboard_objects(true);});
    edit_menu->addAction("Clear &Selection", [this] { canvas_->clear_selection(); });
    edit_menu->addSeparator();
    edit_menu->addAction("Quick &Command Palette...", QKeySequence(QStringLiteral("Ctrl+K")),
                         [this] { open_command_palette(); });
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

        canvas_->set_selected_layer(l.common.id);
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(l)));
        refresh_panels();
        canvas_->update();
    });
    layer_menu->addAction("New &Text Layer", [this] { edit_type({60,100}); });
    layer_menu->addAction("Rename layer...", [this] {
        const auto id=canvas_->selected_layer();
        const auto* layer=id ? doc_.find_layer(*id) : nullptr;
        if(!layer) return;
        const auto name=QInputDialog::getText(this,"Rename layer","Layer name",QLineEdit::Normal,
            QString::fromStdString(layer->common.name)).trimmed();
        if(!name.isEmpty()) edit_layer(*id,[&](auto& l){l.common.name=name.toStdString();},"Rename layer");
    }, QKeySequence("F2"));

    auto* view_menu = menuBar()->addMenu("&View");
    view_menu->addAction("Zoom &In", [this] { canvas_->set_zoom(canvas_->zoom() * 1.25); });
    view_menu->addAction("Zoom &Out", [this] { canvas_->set_zoom(canvas_->zoom() * 0.8); });
    auto frameSelection=[this]{
        auto b=canvas_->bounds();
        if (b.empty()) {statusBar()->showMessage("Select artwork to frame.",3000);return;}
        canvas_->set_zoom(std::min((canvas_->width()-96.)/b.w,(canvas_->height()-96.)/b.h));
        canvas_->centre_on({b.x+b.w*.5,b.y+b.h*.5});
    };
    view_menu->addAction("Zoom to selection",QKeySequence("Ctrl+2"),this,frameSelection);
    commands_.push_back({"Zoom to selection","View",frameSelection});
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
    auto theme=[this](settings::ThemeKind kind,bool contrast){
        (void)settings_.set_preference("contrast",contrast?"yes":"no");
        if(auto* workspace=dynamic_cast<Workspace*>(window())){
            for(int i=0;i<workspace->count();++i)workspace->page(i)->apply_theme(kind);
        }else apply_theme(kind);
    };
    view_menu->addAction("&Dark Theme",[theme]{theme(settings::ThemeKind::Dark,false);});
    view_menu->addAction("&Light Theme",[theme]{theme(settings::ThemeKind::Light,false);});
    view_menu->addAction("High contrast",[theme]{theme(settings::ThemeKind::Dark,true);});

    auto* window_menu = menuBar()->addMenu("&Window");
    window_menu->addAction("Photo Persona", [this] { switch_persona(StudioPersona::Photo); });
    window_menu->addAction("Develop Persona", [this] { switch_persona(StudioPersona::Develop); });
    window_menu->addAction("Vector Persona", [this] { switch_persona(StudioPersona::Vector); });
    window_menu->addAction("Prepress Persona", [this] { switch_persona(StudioPersona::Prepress); });
    window_menu->addSeparator();
    auto inspect=[this]{props_dock_->show();props_dock_->raise();if(refresh_inspector_)refresh_inspector_();};
    window_menu->addAction("Selection inspector",this,inspect,QKeySequence("F4"));
    commands_.push_back({"Selection inspector","Window",inspect});
    auto panel=[this,window_menu](QString title,auto show){
        window_menu->addAction(title,this,show);
        commands_.push_back({title,"Window",show});
    };
    auto reveal=[this](QDockWidget* dock){
        dock->show();dock->raise();
        if(!dock->isFloating()&&dock->height()<400&&layers_dock_->isVisible())
            resizeDocks({layers_dock_,dock},{185,420},Qt::Vertical);
    };
    panel("Text styles",[this,reveal]{reveal(char_dock_);refresh_type_();});
    panel("Paragraph layout",[this]{para_dock_->show();para_dock_->raise();refresh_type_();});
    panel("Preflight review",[this,reveal]{
        reveal(preflight_dock_);
        if(height()<850 && !preflight_dock_->isFloating()){
            preflight_dock_->setFloating(true);
            preflight_dock_->resize(375,430);
            preflight_dock_->move(mapToGlobal(QPoint(std::max(0,width()-398),92)));
        }
        preflight_dock_->findChild<QPushButton*>("runChecks")->click();
    });
    panel("Create recovery checkpoint",[this]{
        if(update_recovery(false))statusBar()->showMessage("Recovery copy updated. Save the project to keep a permanent copy.",6000);
    });
    window_menu->addAction("Reset panel layout",this,&MainWindow::reset_layout);
    commands_.push_back({"Reset panel layout","Window",[this]{reset_layout();}});
    window_menu->addAction("Save Workspace &Preset...", [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save Workspace Preset",
                                                   "Preset name:", QLineEdit::Normal, "Default", &ok);
        if (ok && !name.isEmpty()) {
            const QByteArray state = saveState().toBase64();
            if(!settings_.save_workspace_preset(name.toStdString(), state.toStdString()))
                statusBar()->showMessage("Could not save the layout",5000);
            else statusBar()->showMessage("Saved layout · "+name,3500);
        }
    });

    auto* restore=window_menu->addMenu("Restore workspace");
    connect(restore,&QMenu::aboutToShow,this,[this,restore]{
        restore->clear();
        for(const auto& name:settings_.list_workspace_presets()) {
            restore->addAction(QString::fromStdString(name),[this,name]{
                auto state=settings_.load_workspace_preset(name);
                if(!state || !restoreState(QByteArray::fromBase64(QByteArray::fromStdString(*state))))
                    statusBar()->showMessage("Could not restore this workspace",4000);
            });
        }
        if(restore->isEmpty()) restore->addAction("Save a workspace first")->setEnabled(false);
    });
    auto* panels=window_menu->addMenu("Panels");
    connect(panels,&QMenu::aboutToShow,this,[this,panels]{
        panels->clear();
        for(auto* dock:findChildren<QDockWidget*>()) panels->addAction(dock->toggleViewAction());
    });

    auto* help_menu = menuBar()->addMenu("&Help");
    help_menu->addAction("Noto font license", [this] {
        auto* view = new QPlainTextEdit(QString::fromUtf8(typo::font_license()), this);
        view->setWindowFlag(Qt::Window);
        view->setAttribute(Qt::WA_DeleteOnClose);
        view->setReadOnly(true);
        view->setWindowTitle("Noto Sans · Meetei Mayek, Bengali and Devanagari");
        view->resize(600, 460);
        view->show();
    });
    help_menu->addAction("&About Omega Graphics Studio", [this] {
        QMessageBox::about(
            this, "About Omega Graphics Studio",
            "Omega Graphics Studio 1.0 RC3\nUnified Photo, Develop, Vector & Prepress Studio\n"
            "Licensed under GPL-3.0-or-later.");
    });

    // Top Persona Switcher + Contextual Tool Options Bar
    auto* top_bar = addToolBar("Studio Bar");
    top_bar->setMovable(false);
    top_bar->setObjectName("Studio");
    auto* historyBar=new QWidget;
    auto* historyRow=new QHBoxLayout(historyBar);
    historyRow->setContentsMargins(0,0,0,0);
    historyRow->setSpacing(2);
    for(bool back:{true,false}){
        auto* step=new QPushButton(back?"↶":"↷");
        step->setObjectName(back?"historyUndo":"historyRedo");
        step->setAccessibleName(back?"Undo":"Redo");
        step->setToolTip(back?"Undo   Ctrl+Z":"Redo   Ctrl+Shift+Z");
        step->setFixedSize(29,28);
        step->setStyleSheet("QPushButton {font-size:18px;padding:0;} QPushButton:disabled {color:#88899c;}");
        connect(step,&QPushButton::clicked,this,[this,back]{
            if(back)(void)undo_.undo(doc_);else (void)undo_.redo(doc_);
            refresh_panels();canvas_->update();
        });
        historyRow->addWidget(step);
    }
    top_bar->addWidget(historyBar)->setObjectName("railBrand");
    auto* persona_container = new QWidget(top_bar);
    persona_container->setObjectName("modes");
    auto* p_layout = new QHBoxLayout(persona_container);
    p_layout->setContentsMargins(4, 2, 8, 2);
    p_layout->setSpacing(1);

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
    brush_sz_spin->setDecimals(0);
    brush_sz_spin->setObjectName("brushSize");
    canvas_->size_changed=[brush_sz_spin](double px){
        QSignalBlocker blocker(brush_sz_spin);
        brush_sz_spin->setValue(px);
    };
    brush_sz_spin->setValue(18.0);
    brush_sz_spin->setPrefix("Size ");
    brush_sz_spin->setSuffix(" px");
    connect(brush_sz_spin, &QDoubleSpinBox::valueChanged, canvas_,
            &CanvasViewportWidget::set_brush_size);
    top_bar->addWidget(brush_sz_spin)->setObjectName("brushControl");

    ink_button_=new QPushButton;
    ink_button_->setToolTip("Brush, shape and text colour");
    connect(ink_button_,&QPushButton::clicked,this,[this]{
        choose_ink(QColorDialog::getColor(ink_,this,"Studio colour"));
    });
    top_bar->addWidget(ink_button_);
    project_title_=new QLabel;
    project_title_->setObjectName("project");
    project_title_->setTextFormat(Qt::PlainText);
    project_title_->setAlignment(Qt::AlignCenter);
    project_title_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    top_bar->addWidget(project_title_)->setObjectName("railTitle");
    auto* cmd_btn=new QPushButton("Search   Ctrl+K");
    connect(cmd_btn,&QPushButton::clicked,this,[this]{ open_command_palette(); });
    top_bar->addWidget(cmd_btn)->setObjectName("railSearch");
    auto* save=new QPushButton("Save");
    connect(save,&QPushButton::clicked,this,&MainWindow::on_save_ogd);
    top_bar->addWidget(save);
    auto* export_btn=new QPushButton("Export");
    export_btn->setObjectName("primary");
    auto* exports=new QMenu(export_btn);
    for(auto* action:file_menu->actions())
        if(action->text().startsWith("Export")) exports->addAction(action);
    export_btn->setMenu(exports);
    top_bar->addWidget(export_btn);

    // Left Studio Tool Palette with crisp vector icons & single-key shortcuts
    auto* left_bar = addToolBar("Tools");
    left_bar->setMovable(false);
    left_bar->setObjectName("Tools");
    left_bar->setIconSize(QSize(20, 20));
    addToolBar(Qt::LeftToolBarArea, left_bar);
    auto* tool_group = new QActionGroup(this);
    tool_group->setExclusive(true);

    auto add_tool = [&](const char* label, const char* icon_key, const char* shortcut,
                        ActiveTool tool, bool checked = false) {
        auto* act = left_bar->addAction(make_tool_icon(icon_key), label);
        act->setData(int(tool));
        act->setCheckable(true);
        act->setChecked(checked);
        act->setShortcut(QKeySequence(shortcut));
        act->setToolTip(QString("%1 (%2)").arg(label, shortcut));
        tool_group->addAction(act);
        connect(act, &QAction::triggered, this, [this, tool] { canvas_->set_active_tool(tool); update_context();canvas_->setFocus(); });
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

    auto* fit=new QPushButton("Fit page");
    fit->setShortcut(QKeySequence("Ctrl+0"));
    connect(fit,&QPushButton::clicked,canvas_,&CanvasViewportWidget::fit_page);
    auto* customize=window_menu->addMenu("Tool rail");
    auto* large=customize->addAction("Large tools with labels");
    large->setCheckable(true);
    connect(large,&QAction::toggled,this,[this,left_bar](bool on){
        left_bar->setIconSize(on?QSize(26,26):QSize(20,20));
        left_bar->setToolButtonStyle(on?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonIconOnly);
        (void)settings_.set_preference("rail.labels",on?"1":"0");
    });
    large->setChecked(settings_.get_preference("rail.labels")=="1");
    auto* essentials=customize->addAction("Show essentials only");
    essentials->setCheckable(true);
    auto* visibility=customize->addMenu("Choose visible tools");
    for(auto* tool:tool_group->actions()){
        auto* choice=visibility->addAction(tool->icon(),tool->text());
        choice->setCheckable(true);
        choice->setChecked(true);
        if(auto* button=left_bar->widgetForAction(tool))button->setAccessibleName(tool->text());
        connect(choice,&QAction::toggled,tool,&QAction::setVisible);
        connect(essentials,&QAction::toggled,choice,[choice,tool](bool simple){
            choice->setChecked(!simple||QStringList{"Move","Text","Brush","Eraser","Shape","Crop","Zoom","Hand","Pen"}.contains(tool->text()));
        });
    }
    connect(essentials,&QAction::toggled,this,[this](bool simple){
        (void)settings_.set_preference("rail.simple",simple?"yes":"no");
    });
    essentials->setChecked(settings_.get_preference("rail.simple")=="yes");
    auto* mode=new QComboBox;
    mode->addItems({"All tools","Essentials"});
    mode->setCurrentIndex(essentials->isChecked()?1:0);
    mode->setAccessibleName("Workspace tool set");
    mode->setToolTip("Essentials keeps nine common tools on the rail. All tools remain available in Search.");
    connect(mode,&QComboBox::currentIndexChanged,essentials,[essentials](int index){essentials->setChecked(index==1);});
    connect(essentials,&QAction::toggled,mode,[mode](bool simple){mode->setCurrentIndex(simple?1:0);});
    top_bar->insertWidget(top_bar->findChild<QAction*>("railBrand"),mode)->setObjectName("toolSet");
    canvas_->setAccessibleName("Design canvas");
    save->setObjectName("saveProject");
    save->setAccessibleName("Save editable project");
    export_btn->setAccessibleName("Export a copy");
    project_title_->setMinimumWidth(0);
    statusBar()->addPermanentWidget(fit);
    for(auto label:QStringList{"−","100%","+"}) {
        auto* btn=new QPushButton(label);
        connect(btn,&QPushButton::clicked,this,[this,label]{
            canvas_->set_zoom(label=="100%" ? 1 : canvas_->zoom()*(label=="+" ? 1.25 : 0.8));
        });
        statusBar()->addPermanentWidget(btn);
    }
    // Status bar
    cursor_label_ = new QLabel(QStringLiteral("X: 0  Y: 0"), this);
    status_label_ = new QLabel(this);
    cursor_label_->setMaximumWidth(175);
    statusBar()->addWidget(cursor_label_);
    statusBar()->addWidget(status_label_,1);
    // A book may open before the status bar receives its first show event.
    connect(statusBar(),&QStatusBar::messageChanged,this,[this](const QString& message){
        cursor_label_->setVisible(message.isEmpty());
        status_label_->setVisible(message.isEmpty());
    });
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
    navigator_->setCursor(Qt::CrossCursor);
    navigator_->setToolTip("Click to centre the canvas here");
    navigator_->on_navigate=[this](DocumentCoord point){canvas_->centre_on(point);};
    connect(nav_dock_,&QDockWidget::visibilityChanged,this,[this](bool visible){
        if(visible) canvas_->update();
    });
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
    opacity_value_=new QLabel("100%");
    blend_row->addWidget(opacity_value_);
    layer_filter_=new QLineEdit;
    layer_filter_->setClearButtonEnabled(true);
    layer_filter_->setPlaceholderText("Find layers by name or type");
    layer_filter_->setAccessibleName("Filter layers");
    ll->addWidget(layer_filter_);
    connect(layer_filter_,&QLineEdit::textChanged,this,[this]{filter_layers();});
    ll->addLayout(blend_row);

    layers_list_ = new QListWidget(lw);
    layers_list_->setToolTip("Tick to show or hide · Double-click text or an effect to edit · F2 to rename");
    ll->addWidget(layers_list_);
    connect(layers_list_,&QListWidget::itemChanged,this,[this](QListWidgetItem* item){
        if(syncing_layers_ui_) return;
        const auto id=uuid_from_string(item->data(Qt::UserRole).toString().toStdString());
        if(!id) return;
        const bool visible=item->checkState()==Qt::Checked;
        QTimer::singleShot(0,this,[this,id,visible]{
            edit_layer(*id,[visible](auto& l){ l.common.visible=visible; },"Layer visibility");
        });
    });
    connect(layers_list_,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){
        auto id=uuid_from_string(item->data(Qt::UserRole).toString().toStdString());
        if(!id)return;
        const auto* l=doc_.find_layer(*id);
        if(l&&l->common.kind==doc::LayerKind::Adjustment)effect_dialog(l->adjustment.filter_id,id);
        else edit_type({},id);
    });

    auto* btn_row = new QHBoxLayout();
    auto* add_r_btn = new QPushButton("+", lw);
    auto* dup_btn = new QPushButton("Duplicate", lw);
    auto* del_btn = new QPushButton("Del", lw);
    auto* up_btn = new QPushButton("↑", lw);
    auto* dn_btn = new QPushButton("↓", lw);
    add_r_btn->setToolTip("New paint layer");
    dup_btn->setToolTip("Duplicate selected layer");
    del_btn->setToolTip("Delete selected layer");
    up_btn->setToolTip("Raise layer");
    dn_btn->setToolTip("Lower layer");
    btn_row->addWidget(add_r_btn);
    btn_row->addWidget(dup_btn);
    btn_row->addWidget(del_btn);
    btn_row->addWidget(up_btn);
    btn_row->addWidget(dn_btn);
    ll->addLayout(btn_row);
    layers_dock_->setWidget(lw);
    addDockWidget(Qt::RightDockWidgetArea, layers_dock_);

    layers_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(layers_list_,&QListWidget::itemSelectionChanged,this,[this]{
        if(syncing_layers_ui_)return;
        std::vector<Uuid> ids;
        for(auto* item:layers_list_->selectedItems()){
            const auto id=uuid_from_string(item->data(Qt::UserRole).toString().toStdString());
            if(id)ids.push_back(*id);
        }
        canvas_->select_objects(ids);
        sync_selection();
        update_context();
    });
    connect(blend_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (syncing_layers_ui_) return;
        if (const auto sid = canvas_->selected_layer()) {
            edit_layer(*sid,[idx](auto& l){l.common.blend_mode=static_cast<doc::BlendMode>(std::clamp(idx,0,3));},"Blend mode");
        }
    });
    connect(opacity_slider_, &QSlider::valueChanged, this, [this](int val) {
        if (syncing_layers_ui_) return;
        opacity_value_->setText(QString::number(val)+"%");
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

        canvas_->set_selected_layer(l.common.id);
        (void)dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(l)));
        refresh_panels();
        canvas_->update();
    });
    connect(dup_btn, &QPushButton::clicked, this, [this] {
        std::vector<std::unique_ptr<cmd::ICommand>> steps;
        std::vector<Uuid> ids;
        for(auto id:canvas_->objects()){
            auto copy=doc_.layers.at(id).snapshot();
            if(copy.common.kind==doc::LayerKind::Group||copy.common.clipping_base_id){
                statusBar()->showMessage("Ungroup or release clipping before copying",5000);return;
            }
            copy.common.id=generate_uuid_v4();
            copy.common.name+=" Copy";
            ids.push_back(copy.common.id);
            steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(copy)));
        }
        if(!steps.empty()&&dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Duplicate layers",std::move(steps))))
            canvas_->select_objects(ids);
        refresh_panels();
    });
    connect(del_btn, &QPushButton::clicked, this, [this] {
        std::vector<std::unique_ptr<cmd::ICommand>> steps;
        for(auto id:canvas_->objects()){
            if(doc_.layers.at(id).common.kind==doc::LayerKind::Group){
                statusBar()->showMessage("Ungroup before deleting the layers",5000);return;
            }
            for(const auto& [key,l]:doc_.layers)if(l.common.clipping_base_id==id){
                statusBar()->showMessage("Release clipping before deleting its base",5000);return;
            }
            steps.push_back(std::make_unique<cmd::RemoveLayerCommand>(id));
        }
        if(!steps.empty()&&dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Delete layers",std::move(steps))))
            canvas_->set_selected_layer(std::nullopt);
        refresh_panels();canvas_->update();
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

    connect(opacity_slider_,&QSlider::sliderReleased,this,&MainWindow::refresh_panels);
    // Editable adjustments
    adjustments_dock_ = new QDockWidget("Adjustments", this);
    auto* adj_w = new QWidget(adjustments_dock_);
    auto* adj_l = new QVBoxLayout(adj_w);
    build_effects(adj_l);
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
    dev_preset_combo->setObjectName("developPreset");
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
    develop_dock_->setWindowTitle(develop_settings_.is_identity()?"Develop Studio":"Develop · Unapplied preview");
    if(auto* button=develop_dock_->findChild<QPushButton*>("applyGrade"))
        button->setEnabled(!develop_settings_.is_identity());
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
    auto* shelf=new QWidget;
    auto* stack=new QVBoxLayout(shelf);
    stack->setContentsMargins(5,4,5,4);
    dev_commit->setText("Apply grade");
    dev_commit->setToolTip("Create an editable adjustment layer");
    dev_commit->setObjectName("applyGrade");
    dev_commit->setEnabled(false);
    dev_commit->setStyleSheet("QPushButton:enabled {background:#5940cb;color:white;}");
    stack->addLayout(dev_btns);
    stack->addWidget(dev_scroll,1);
    dev_l->addStretch();
    dev_scroll->setWidget(dev_w);
    develop_dock_->setWidget(shelf);
    addDockWidget(Qt::RightDockWidgetArea, develop_dock_);

    connect(dev_reset, &QPushButton::clicked, this, [this] { apply_develop_preset("neutral"); });
    connect(dev_commit,&QPushButton::clicked,this,[this]{commit_develop();});

    // 6. Illustrator-class Vector & Pathfinder Dock
    vector_dock_ = new QDockWidget("Vector & Pathfinder", this);
    auto* vw = new QWidget(vector_dock_);
    auto* vl = new QVBoxLayout(vw);

    auto* shape_combo = new QComboBox(vw);
    shape_combo->setObjectName("shapePreset");
    shape_combo->addItems({"Rectangle", "Rounded Rect", "Ellipse", "Polygon", "Star"});
    connect(shape_combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        canvas_->set_shape_kind(static_cast<ShapeToolKind>(std::clamp(idx, 0, 4)));
    });
    vl->addWidget(shape_combo);
    auto* vertices=new QSpinBox;
    vertices->setObjectName("shapeVertices");
    vertices->setRange(3,100);vertices->setValue(5);vertices->setPrefix("Points  ");
    vertices->setEnabled(false);
    connect(shape_combo,&QComboBox::currentIndexChanged,vertices,[vertices](int i){vertices->setEnabled(i>=3);});
    connect(vertices,&QSpinBox::valueChanged,canvas_,&CanvasViewportWidget::set_vertices);
    vl->addWidget(vertices);

    auto* style_row = new QHBoxLayout();
    auto* fill_btn = new QPushButton("Fill", vw);
    auto* stroke_btn = new QPushButton("Stroke", vw);
    stroke_btn->setObjectName("strokeColour");
    auto* sw_spin = new QDoubleSpinBox(vw);
    sw_spin->setObjectName("outlineWidth");
    sw_spin->setRange(0.0, 64.0);
    sw_spin->setValue(2.0);
    sw_spin->setSuffix(" px");
    connect(fill_btn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(QColor(61, 133, 240), this, "Shape Fill");
        if (c.isValid()) choose_ink(c);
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

    auto* pf_box = new QGroupBox("Pathfinder · 2–32 objects", vw);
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
    add_pf_btn("Offset and warp…", 4);
    vl->addWidget(pf_box);

    vl->addStretch();
    vector_dock_->setWidget(vw);
    addDockWidget(Qt::RightDockWidgetArea, vector_dock_);

    // 6b. Advanced Align, Distribute, Smart Layout & Z-Order Dock
    align_dock_ = new QDockWidget("Align & Distribute", this);
    auto* al_scroll = new QScrollArea(align_dock_);
    al_scroll->setWidgetResizable(true);
    auto* al_w = new QWidget(al_scroll);
    auto* al_l = new QVBoxLayout(al_w);

    auto* ref_box = new QGroupBox("Align To", al_w);
    auto* ref_l = new QVBoxLayout(ref_box);
    align_ref_combo_ = new QComboBox(ref_box);
    align_ref_combo_->addItems({"Selection Bounds", "Key Object", "First Selected",
                                "Last Selected", "Active Artboard", "Canvas",
                                "Marquee Selection"});
    ref_l->addWidget(align_ref_combo_);

    auto* key_row = new QHBoxLayout();
    auto* set_key_btn = new QPushButton("Set Key", ref_box);
    auto* clr_key_btn = new QPushButton("Clear Key", ref_box);
    key_row->addWidget(set_key_btn);
    key_row->addWidget(clr_key_btn);
    ref_l->addLayout(key_row);

    align_key_label_ = new QLabel(QStringLiteral("Key: (none)"), ref_box);
    ref_l->addWidget(align_key_label_);

    connect(set_key_btn, &QPushButton::clicked, this, [this] {
        if (const auto sid = canvas_->selected_layer()) {
            canvas_->set_key_object(*sid);
            align_ref_combo_->setCurrentIndex(static_cast<int>(tools::AlignReference::KeyObject));
            refresh_panels();
        }
    });
    connect(clr_key_btn, &QPushButton::clicked, this, [this] {
        canvas_->set_key_object(std::nullopt);
        refresh_panels();
    });

    align_preview_cb_ = new QCheckBox("Preview Bounds (Stroke)", ref_box);
    align_snap_px_cb_ = new QCheckBox("Snap to Pixel Grid", ref_box);
    align_smart_guides_cb_ = new QCheckBox("Smart Guides", ref_box);
    align_smart_guides_cb_->setChecked(true);
    connect(align_smart_guides_cb_, &QCheckBox::toggled, canvas_,
            &CanvasViewportWidget::set_smart_guides_enabled);
    ref_l->addWidget(align_preview_cb_);
    ref_l->addWidget(align_snap_px_cb_);
    ref_l->addWidget(align_smart_guides_cb_);
    al_l->addWidget(ref_box);

    auto make_icon_btn = [](QWidget* parent, const char* icon_key, const char* tip) {
        auto* b = new QPushButton(make_tool_icon(icon_key), QString(), parent);
        b->setToolTip(QString::fromUtf8(tip));
        b->setFixedHeight(28);
        return b;
    };

    auto* ao_box = new QGroupBox("Align Objects", al_w);
    auto* ao_grid = new QGridLayout(ao_box);
    auto add_align_btn = [&](int col, const char* icon_key, const char* tip,
                             tools::AlignEdge edge) {
        auto* b = make_icon_btn(ao_box, icon_key, tip);
        ao_grid->addWidget(b, 0, col);
        connect(b, &QPushButton::clicked, this, [this, edge] { run_align(edge); });
    };
    add_align_btn(0, "align_left", "Align Left Edges", tools::AlignEdge::Left);
    add_align_btn(1, "align_cx", "Align Horizontal Centers", tools::AlignEdge::CenterX);
    add_align_btn(2, "align_right", "Align Right Edges", tools::AlignEdge::Right);
    add_align_btn(3, "align_top", "Align Top Edges", tools::AlignEdge::Top);
    add_align_btn(4, "align_cy", "Align Vertical Centers", tools::AlignEdge::CenterY);
    add_align_btn(5, "align_bottom", "Align Bottom Edges", tools::AlignEdge::Bottom);
    al_l->addWidget(ao_box);

    auto* do_box = new QGroupBox("Distribute Objects", al_w);
    auto* do_grid = new QGridLayout(do_box);
    auto add_dist_btn = [&](int col, const char* icon_key, const char* tip,
                            tools::DistributeMode mode) {
        auto* b = make_icon_btn(do_box, icon_key, tip);
        do_grid->addWidget(b, 0, col);
        connect(b, &QPushButton::clicked, this, [this, mode] { run_distribute(mode); });
    };
    add_dist_btn(0, "dist_left", "Distribute Left Edges", tools::DistributeMode::LeftEdges);
    add_dist_btn(1, "dist_cx", "Distribute Horizontal Centers",
                 tools::DistributeMode::HorizontalCenters);
    add_dist_btn(2, "dist_right", "Distribute Right Edges", tools::DistributeMode::RightEdges);
    add_dist_btn(3, "dist_top", "Distribute Top Edges", tools::DistributeMode::TopEdges);
    add_dist_btn(4, "dist_cy", "Distribute Vertical Centers",
                 tools::DistributeMode::VerticalCenters);
    add_dist_btn(5, "dist_bottom", "Distribute Bottom Edges", tools::DistributeMode::BottomEdges);
    al_l->addWidget(do_box);

    auto* sp_box = new QGroupBox("Distribute Spacing", al_w);
    auto* sp_l = new QVBoxLayout(sp_box);
    auto* sp_row1 = new QHBoxLayout();
    dist_fixed_cb_ = new QCheckBox("Fixed px", sp_box);
    dist_spacing_spin_ = new QDoubleSpinBox(sp_box);
    dist_spacing_spin_->setRange(-500.0, 2000.0);
    dist_spacing_spin_->setValue(16.0);
    dist_spacing_spin_->setSuffix(" px");
    sp_row1->addWidget(dist_fixed_cb_);
    sp_row1->addWidget(dist_spacing_spin_);
    sp_l->addLayout(sp_row1);
    auto* sp_row2 = new QHBoxLayout();
    auto* sp_h_btn = new QPushButton(make_tool_icon("dist_space_h"), "H-Space", sp_box);
    auto* sp_v_btn = new QPushButton(make_tool_icon("dist_space_v"), "V-Space", sp_box);
    connect(sp_h_btn, &QPushButton::clicked, this,
            [this] { run_distribute(tools::DistributeMode::HorizontalSpacing); });
    connect(sp_v_btn, &QPushButton::clicked, this,
            [this] { run_distribute(tools::DistributeMode::VerticalSpacing); });
    sp_row2->addWidget(sp_h_btn);
    sp_row2->addWidget(sp_v_btn);
    sp_l->addLayout(sp_row2);
    al_l->addWidget(sp_box);

    auto* ms_box = new QGroupBox("Match Size", al_w);
    auto* ms_l = new QHBoxLayout(ms_box);
    auto* mw_btn = new QPushButton(make_tool_icon("match_w"), "Same W", ms_box);
    auto* mh_btn = new QPushButton(make_tool_icon("match_h"), "Same H", ms_box);
    auto* mwh_btn = new QPushButton(make_tool_icon("match_wh"), "Same W&H", ms_box);
    connect(mw_btn, &QPushButton::clicked, this,
            [this] { run_match_size(tools::MatchSizeMode::Width); });
    connect(mh_btn, &QPushButton::clicked, this,
            [this] { run_match_size(tools::MatchSizeMode::Height); });
    connect(mwh_btn, &QPushButton::clicked, this,
            [this] { run_match_size(tools::MatchSizeMode::Both); });
    ms_l->addWidget(mw_btn);
    ms_l->addWidget(mh_btn);
    ms_l->addWidget(mwh_btn);
    al_l->addWidget(ms_box);

    auto* ly_box = new QGroupBox("Smart Layout", al_w);
    auto* ly_form = new QFormLayout(ly_box);
    grid_cols_spin_ = new QSpinBox(ly_box);
    grid_cols_spin_->setRange(0, 64);
    grid_cols_spin_->setSpecialValueText("Auto");
    grid_gap_x_spin_ = new QDoubleSpinBox(ly_box);
    grid_gap_x_spin_->setRange(-200.0, 2000.0);
    grid_gap_x_spin_->setValue(16.0);
    grid_gap_x_spin_->setSuffix(" px");
    grid_gap_y_spin_ = new QDoubleSpinBox(ly_box);
    grid_gap_y_spin_->setRange(-200.0, 2000.0);
    grid_gap_y_spin_->setValue(16.0);
    grid_gap_y_spin_->setSuffix(" px");
    ly_form->addRow("Grid Cols", grid_cols_spin_);
    ly_form->addRow("Gap X", grid_gap_x_spin_);
    ly_form->addRow("Gap Y", grid_gap_y_spin_);
    auto* grid_btn = new QPushButton(make_tool_icon("arrange_grid"), "Arrange Grid / Tidy Up", ly_box);
    connect(grid_btn, &QPushButton::clicked, this, [this] { run_arrange_grid(); });
    ly_form->addRow(grid_btn);

    radial_radius_spin_ = new QDoubleSpinBox(ly_box);
    radial_radius_spin_->setRange(10.0, 4000.0);
    radial_radius_spin_->setValue(120.0);
    radial_radius_spin_->setSuffix(" px");
    radial_tangent_cb_ = new QCheckBox("Rotate to Tangent", ly_box);
    ly_form->addRow("Radius", radial_radius_spin_);
    ly_form->addRow(radial_tangent_cb_);
    auto* circle_btn = new QPushButton(make_tool_icon("arrange_circle"), "Arrange Radial", ly_box);
    connect(circle_btn, &QPushButton::clicked, this, [this] { run_arrange_circle(); });
    ly_form->addRow(circle_btn);
    al_l->addWidget(ly_box);

    auto* zo_box = new QGroupBox("Z-Order", al_w);
    auto* zo_l = new QHBoxLayout(zo_box);
    auto add_zo = [&](const char* label, tools::ZOrderAction action) {
        auto* b = new QPushButton(label, zo_box);
        zo_l->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, action] { run_z_order(action); });
    };
    add_zo("Front", tools::ZOrderAction::BringToFront);
    add_zo("Fwd", tools::ZOrderAction::BringForward);
    add_zo("Bwd", tools::ZOrderAction::SendBackward);
    add_zo("Back", tools::ZOrderAction::SendToBack);
    al_l->addWidget(zo_box);

    al_l->addStretch();
    al_scroll->setWidget(al_w);
    align_dock_->setWidget(al_scroll);
    addDockWidget(Qt::RightDockWidgetArea, align_dock_);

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
    build_inspector();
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
    profile_combo->setObjectName("documentProfile");
    profile_combo->setCurrentText(QString::fromStdString(doc_.icc_profile_name));
    auto changeProfile=[this,selected_profile](bool convert){
        const auto target=selected_profile();
        if(!resolve_develop())return;
        finish_typing();
        auto next=doc_.snapshot();
        if(convert){
            if(color::ColorManager::profile_from_name(doc_.icc_profile_name)==target)return;
            QProgressDialog progress("Converting colour on a working copy…","Cancel",0,0,this);
            progress.setWindowModality(Qt::ApplicationModal);
            progress.setMinimumDuration(0);
            std::atomic_bool cancelled=false;
            connect(&progress,&QProgressDialog::canceled,this,[&]{cancelled=true;});
            try{
                auto work=std::async(std::launch::async,[&]{
                    return color::ColorManager::convert_profile(next,target,
                        color::RenderingIntent::RelativeColorimetric,[&]{return cancelled.load();});
                });
                QTimer poll;
                connect(&poll,&QTimer::timeout,&progress,[&]{
                    if(work.wait_for(std::chrono::milliseconds(0))==std::future_status::ready)progress.accept();
                });
                if(work.wait_for(std::chrono::milliseconds(60))!=std::future_status::ready){
                    poll.start(30);
                    if(progress.exec()!=QDialog::Accepted)cancelled=true;
                    poll.stop();
                }
                auto result=work.get();
                if(cancelled)return;
                if(!result){QMessageBox::warning(this,"Colour",QString::fromStdString(result.error().message));return;}
            }catch(const std::exception&){
                QMessageBox::warning(this,"Colour","Conversion failed. The original is unchanged.");return;
            }
        }else{
            if(!color::ColorManager::assign_profile(next,target))return;
            next.layers.clear();
        }
        auto result=dispatcher_.dispatch(doc_,std::make_unique<ProfileEdit>(std::move(next),convert),false);
        if(!result)QMessageBox::warning(this,"Colour",QString::fromStdString(result.error().message));
        refresh_panels();
        canvas_->update();
    };
    connect(assign_btn,&QPushButton::clicked,this,[changeProfile]{changeProfile(false);});
    connect(convert_btn,&QPushButton::clicked,this,[changeProfile]{changeProfile(true);});
    connect(soft_proof_cb, &QCheckBox::toggled, this,
            [this](bool on) { canvas_->set_soft_proof(on); });
    connect(gamut_cb, &QCheckBox::toggled, this,
            [this](bool on) { canvas_->set_gamut_warning(on); });

    build_type_panels();
    build_preflight_panel();

    // Cleanly stack/tabify docks so workspace stays uncluttered
    tabifyDockWidget(histogram_dock_, nav_dock_);
    tabifyDockWidget(layers_dock_, adjustments_dock_);
    tabifyDockWidget(layers_dock_, develop_dock_);
    tabifyDockWidget(layers_dock_, vector_dock_);
    tabifyDockWidget(layers_dock_, align_dock_);
    tabifyDockWidget(layers_dock_, trace_dock_);
    tabifyDockWidget(props_dock_, history_dock_);
    tabifyDockWidget(props_dock_, colour_dock_);
    tabifyDockWidget(props_dock_, char_dock_);
    tabifyDockWidget(props_dock_, para_dock_);
    tabifyDockWidget(props_dock_, preflight_dock_);
}

void MainWindow::build_command_palette() {
    commands_.push_back({"Switch to Photo Persona", "Persona", [this] { switch_persona(StudioPersona::Photo); }});
    commands_.push_back({"Switch to Develop", "Persona", [this] { switch_persona(StudioPersona::Develop); }});
    commands_.push_back({"Switch to Vector", "Persona", [this] { switch_persona(StudioPersona::Vector); }});
    commands_.push_back({"Switch to Prepress Persona", "Persona", [this] { switch_persona(StudioPersona::Prepress); }});
    commands_.push_back({"New blank document", "File", [this]{new_project_dialog();}});
    commands_.push_back({"Place image","File",[this]{findChild<QAction*>("placeImage")->trigger();}});
    commands_.push_back({"Open project or book", "File", [this]{on_open_ogd();}});
    commands_.push_back({"Save project", "File", [this]{on_save_ogd();}});
    commands_.push_back({"Fit page", "View", [this]{canvas_->fit_page();}});
    commands_.push_back({"Loktak", "Starter", [this]{start_art(0);}});
    commands_.push_back({"Frequency", "Starter", [this]{start_art(1);}});
    for(auto* action:findChild<QToolBar*>("Tools")->actions())
        if(action->isCheckable()) commands_.push_back({action->toolTip(),"Tool",[action]{action->trigger();}});
    commands_.push_back({"Pathfinder: Unite", "Vector", [this] { run_pathfinder(0); }});
    commands_.push_back({"Pathfinder: Intersect", "Vector", [this] { run_pathfinder(1); }});
    commands_.push_back({"Pathfinder: Subtract", "Vector", [this] { run_pathfinder(2); }});
    commands_.push_back({"Pathfinder: Exclude", "Vector", [this] { run_pathfinder(3); }});
    commands_.push_back({"Align Left", "Align", [this] { run_align(tools::AlignEdge::Left); }});
    commands_.push_back({"Align Center X", "Align", [this] { run_align(tools::AlignEdge::CenterX); }});
    commands_.push_back({"Align Right", "Align", [this] { run_align(tools::AlignEdge::Right); }});
    commands_.push_back({"Align Top", "Align", [this] { run_align(tools::AlignEdge::Top); }});
    commands_.push_back({"Align Center Y", "Align", [this] { run_align(tools::AlignEdge::CenterY); }});
    commands_.push_back({"Align Bottom", "Align", [this] { run_align(tools::AlignEdge::Bottom); }});
    commands_.push_back({"Distribute Horizontal Spacing", "Align", [this] { run_distribute(tools::DistributeMode::HorizontalSpacing); }});
    commands_.push_back({"Distribute Vertical Spacing", "Align", [this] { run_distribute(tools::DistributeMode::VerticalSpacing); }});
    commands_.push_back({"Distribute Horizontal Centers", "Align", [this] { run_distribute(tools::DistributeMode::HorizontalCenters); }});
    commands_.push_back({"Distribute Vertical Centers", "Align", [this] { run_distribute(tools::DistributeMode::VerticalCenters); }});
    commands_.push_back({"Match Same Width", "Align", [this] { run_match_size(tools::MatchSizeMode::Width); }});
    commands_.push_back({"Match Same Height", "Align", [this] { run_match_size(tools::MatchSizeMode::Height); }});
    commands_.push_back({"Match Same Width & Height", "Align", [this] { run_match_size(tools::MatchSizeMode::Both); }});
    commands_.push_back({"Arrange Grid / Tidy Up", "Layout", [this] { run_arrange_grid(); }});
    commands_.push_back({"Arrange Radial Circle", "Layout", [this] { run_arrange_circle(); }});
    for (const auto& pr : compositor::DevelopPipeline::presets()) {
        const std::string pid = pr.id;
        commands_.push_back({QString::fromStdString("Preset: " + pr.name), "Develop",
                             [this, pid] {
                                 switch_persona(StudioPersona::Develop);
                                 apply_develop_preset(pid);
                             }});
    }
    commands_.push_back({"Export PDF for sharing","Export",[this]{on_export("share");}});
    commands_.push_back({"Export PNG", "Export", [this] { on_export("png"); }});
    commands_.push_back({"Export transparent PNG","Export",[this]{on_export("alpha");}});
    commands_.push_back({"Export JPEG", "Export", [this] { on_export("jpg"); }});
    commands_.push_back({"Export WebP", "Export", [this] { on_export("webp"); }});
    commands_.push_back({"Export PDF/X-4", "Export", [this] { on_export("pdf"); }});
    commands_.push_back({"Export PDF/X-1a", "Export", [this] { on_export("pdfx1a"); }});
}

void MainWindow::open_command_palette() {
    auto entries=commands_;
    for(auto* tool:findChild<QToolBar*>("Tools")->actions()){
        if(!tool->isCheckable())continue;
        for(auto& entry:entries)if(entry.category=="Tool"&&entry.label==tool->toolTip()){
            entry.action=[this,tool]{
                canvas_->set_active_tool(ActiveTool(tool->data().toInt()));
                tool->setChecked(true);
                update_context();
                canvas_->setFocus();
            };
        }
    }
    for(auto* category:menuBar()->actions()){
        if(!category->menu())continue;
        for(auto* action:category->menu()->actions()){
            if(action->isSeparator()||action->menu()||!action->isVisible())continue;
            auto name=action->text().remove('&').remove("...").remove("…");
            if(name.isEmpty()||name.contains("Command Palette")||
               std::any_of(entries.begin(),entries.end(),[&](auto& entry){return entry.label.section(" · ",0,0)==name;}))continue;
            entries.push_back({name,category->text().remove('&'),[action,this]{
                if(action->isEnabled())action->trigger();
                else statusBar()->showMessage("Select compatible artwork first.",4500);
            }});
        }
    }
    CommandPaletteDialog dlg(std::move(entries), this);
    dlg.exec();
}

bool MainWindow::commit_develop(){
    if(develop_settings_.is_identity())return true;
    doc::Layer layer;
    layer.common.name="Develop Grade";
    layer.common.kind=doc::LayerKind::Adjustment;
    layer.adjustment.filter_id="develop";
    layer.adjustment.parameters=develop_settings_.to_json();
    if(!dispatcher_.dispatch(doc_,std::make_unique<cmd::AddLayerCommand>(std::move(layer)))){
        QMessageBox::warning(this,"Develop","Could not apply the grade. Your preview is still available.");
        return false;
    }
    apply_develop_preset("neutral");
    refresh_panels();canvas_->update();
    return true;
}

bool MainWindow::resolve_develop(){
    if(develop_settings_.is_identity())return true;
    QMessageBox prompt(QMessageBox::Question,"Unapplied Develop preview",
        "Apply the preview to "+windowTitle().section("   —   ",0,0)+" as an editable layer?",
        QMessageBox::Cancel,this);
    auto* apply=prompt.addButton("Apply grade",QMessageBox::AcceptRole);
    auto* discard=prompt.addButton("Discard preview",QMessageBox::DestructiveRole);
    prompt.setDefaultButton(apply);
    prompt.exec();
    if(prompt.clickedButton()==apply)return commit_develop();
    if(prompt.clickedButton()!=discard)return false;
    apply_develop_preset("neutral");
    return true;
}

void MainWindow::apply_develop_preset(const std::string& preset_id) {
    auto found = compositor::DevelopPipeline::find_preset(preset_id);
    if (!found) return;
    develop_settings_ = found->settings;
    if(auto* presets=findChild<QComboBox*>("developPreset")){
        QSignalBlocker block(presets);
        presets->setCurrentIndex(presets->findData(QString::fromStdString(preset_id)));
    }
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
    develop_dock_->setWindowTitle(develop_settings_.is_identity()?"Develop Studio":"Develop · Unapplied preview");
    if(auto* button=develop_dock_->findChild<QPushButton*>("applyGrade"))
        button->setEnabled(!develop_settings_.is_identity());
}

void MainWindow::run_pathfinder(int op_kind) {
    const auto chosen=canvas_->objects();
    if(op_kind==4){vector_lab();return;}
    auto fail=[&](QString text){statusBar()->showMessage(text,6000);};
    if(chosen.size()<2||chosen.size()>32){fail("Shift-click 2 to 32 vector layers. Subtract cuts the bottom layer.");return;}
    size_t count=0,segments=0;
    QPainterPath result;
    for(auto id:doc_.root_layer_ids){
        if(std::find(chosen.begin(),chosen.end(),id)==chosen.end())continue;
        const auto& layer=doc_.layers.at(id);
        if(layer.vector.paths.empty()||!layer.common.visible||layer.raster_mask||layer.vector_mask||layer.common.clipping_base_id){
            fail("Select visible, unmasked vector layers at the top level.");return;
        }
        const auto& t=layer.common.transform;
        QTransform transform(t.a,t.b,t.c,t.d,t.tx,t.ty);
        QPainterPath shape;
        for(const auto& path:layer.vector.paths){
            segments+=path.segments.size();
            if(segments>5000){fail("Simplify the selection to 5,000 segments first.");return;}
            auto outline=curve(path);
            if(!path.fill&&path.stroke){
                QPainterPathStroker stroker;stroker.setWidth(path.stroke->width);
                stroker.setCapStyle(Qt::RoundCap);stroker.setJoinStyle(Qt::RoundJoin);
                outline=stroker.createStroke(outline);
            }
            shape=shape.united(transform.map(outline));
        }
        if(!count||op_kind==0)result=result.united(shape);
        else if(op_kind==1)result=result.intersected(shape);
        else if(op_kind==2)result=result.subtracted(shape);
        else result=result.united(shape).subtracted(result.intersected(shape));
        ++count;
    }
    if(count!=chosen.size()){fail("Ungroup nested objects before combining them.");return;}
    if(result.isEmpty()||result.boundingRect().isEmpty()){fail("The operation produced no area. Originals are unchanged.");return;}
    auto path=vector_path(result);
    path.fill=doc::FillStyle{paint(ink_),result.fillRule()==Qt::OddEvenFill?doc::FillRule::EvenOdd:doc::FillRule::NonZero};
    doc::Layer layer;
    layer.common.name=std::array{"Union","Intersection","Difference","Exclusion"}.at(size_t(op_kind));
    layer.common.kind=doc::LayerKind::Vector;
    layer.vector.paths.push_back(std::move(path));
    insert_layer(std::move(layer));
    fail("New silhouette added in the current ink. Source layers are preserved.");
}

void MainWindow::sync_selection() {
    const QSignalBlocker blockBlend(blend_combo_), blockOpacity(opacity_slider_);
    const auto id=canvas_->selected_layer();
    const auto* l=id ? doc_.find_layer(*id) : nullptr;
    blend_combo_->setEnabled(l);
    opacity_slider_->setEnabled(l);
    blend_combo_->setCurrentIndex(l ? int(l->common.blend_mode) : 0);
    opacity_slider_->setValue(l ? int(std::lround(l->common.opacity*100)) : 100);
    opacity_value_->setText(QString::number(opacity_slider_->value())+"%");
}

#include "preflight_panel.inc"

std::vector<Uuid> MainWindow::active_arrange_layer_ids() const {
    const auto sel = canvas_->objects();
    if (sel.size() >= 2) {
        return sel;
    }
    if (sel.size() == 1 && align_ref_combo_) {
        const auto ref = static_cast<tools::AlignReference>(
            std::clamp(align_ref_combo_->currentIndex(), 0, 6));
        if (ref == tools::AlignReference::Artboard || ref == tools::AlignReference::Canvas ||
            ref == tools::AlignReference::ActiveSelection) {
            return sel;
        }
    }
    std::vector<Uuid> ids;
    ids.reserve(doc_.root_layer_ids.size());
    for (const auto& rid : doc_.root_layer_ids) {
        if (const auto* l = doc_.find_layer(rid)) {
            if (l->common.kind != doc::LayerKind::Adjustment &&
                l->common.kind != doc::LayerKind::Fill &&
                l->common.kind != doc::LayerKind::Reference) {
                ids.push_back(rid);
            }
        }
    }
    return ids;
}

tools::AlignOptions MainWindow::current_align_options() const {
    tools::AlignOptions opts;
    if (align_ref_combo_) {
        opts.reference = static_cast<tools::AlignReference>(
            std::clamp(align_ref_combo_->currentIndex(), 0, 6));
    }
    opts.key_object_id = canvas_->key_object();
    opts.active_selection_rect = canvas_->active_selection_rect();
    opts.use_preview_bounds = align_preview_cb_ && align_preview_cb_->isChecked();
    opts.snap_to_pixel_grid = align_snap_px_cb_ && align_snap_px_cb_->isChecked();
    return opts;
}

tools::DistributeOptions MainWindow::current_distribute_options() const {
    tools::DistributeOptions opts;
    if (align_ref_combo_) {
        opts.reference = static_cast<tools::AlignReference>(
            std::clamp(align_ref_combo_->currentIndex(), 0, 6));
    }
    opts.key_object_id = canvas_->key_object();
    opts.active_selection_rect = canvas_->active_selection_rect();
    if (dist_fixed_cb_ && dist_fixed_cb_->isChecked() && dist_spacing_spin_) {
        opts.fixed_spacing_px = dist_spacing_spin_->value();
    }
    opts.use_preview_bounds = align_preview_cb_ && align_preview_cb_->isChecked();
    opts.snap_to_pixel_grid = align_snap_px_cb_ && align_snap_px_cb_->isChecked();
    return opts;
}

void MainWindow::run_align(tools::AlignEdge edge) {
    const auto ids = active_arrange_layer_ids();
    if (auto r = tools::align_layers_advanced(doc_, dispatcher_, ids, edge,
                                              current_align_options());
        !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::run_distribute(tools::DistributeMode mode) {
    const auto ids = active_arrange_layer_ids();
    if (auto r = tools::distribute_layers_advanced(doc_, dispatcher_, ids, mode,
                                                   current_distribute_options());
        !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::run_match_size(tools::MatchSizeMode mode) {
    const auto ids = active_arrange_layer_ids();
    if (auto r = tools::match_layer_sizes(doc_, dispatcher_, ids, mode, current_align_options());
        !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::run_arrange_grid() {
    tools::GridArrangeOptions opts;
    if (grid_cols_spin_) opts.columns = grid_cols_spin_->value();
    if (grid_gap_x_spin_) opts.gap_x = grid_gap_x_spin_->value();
    if (grid_gap_y_spin_) opts.gap_y = grid_gap_y_spin_->value();
    opts.use_preview_bounds = align_preview_cb_ && align_preview_cb_->isChecked();
    opts.snap_to_pixel_grid = align_snap_px_cb_ && align_snap_px_cb_->isChecked();
    if (auto r = tools::arrange_in_grid(doc_, dispatcher_, active_arrange_layer_ids(), opts); !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::run_arrange_circle() {
    tools::RadialArrangeOptions opts;
    if (radial_radius_spin_) opts.radius = radial_radius_spin_->value();
    opts.rotate_to_tangent = radial_tangent_cb_ && radial_tangent_cb_->isChecked();
    opts.use_preview_bounds = align_preview_cb_ && align_preview_cb_->isChecked();
    opts.snap_to_pixel_grid = align_snap_px_cb_ && align_snap_px_cb_->isChecked();
    if (auto r = tools::arrange_in_circle(doc_, dispatcher_, active_arrange_layer_ids(), opts); !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::run_z_order(tools::ZOrderAction action) {
    auto ids = canvas_->objects();
    if (ids.empty() && canvas_->selected_layer().has_value()) {
        ids.push_back(*canvas_->selected_layer());
    }
    if (auto r = tools::arrange_z_order(doc_, dispatcher_, ids, action); !r) {
        statusBar()->showMessage(QString::fromStdString(r.error().message), 3000);
    }
    refresh_panels();
    canvas_->update();
}

void MainWindow::refresh_panels() {
    if(auto* profile=findChild<QComboBox*>("documentProfile"))
        profile->setCurrentText(QString::fromStdString(doc_.icc_profile_name));
    if(auto id=canvas_->selected_layer();id&&std::find(doc_.root_layer_ids.begin(),doc_.root_layer_ids.end(),*id)==doc_.root_layer_ids.end())
        canvas_->select_objects(canvas_->objects());
    const auto title=current_path_.empty() ? QString::fromStdString(doc_.title) :
        QFileInfo(QString::fromStdU16String(current_path_.u16string())).fileName();
    if(auto* undo=findChild<QPushButton*>("historyUndo"))undo->setEnabled(undo_.can_undo());
    if(auto* redo=findChild<QPushButton*>("historyRedo"))redo->setEnabled(undo_.can_redo());
    const auto shown=title+(saved_revision_==doc_.revision ? "" : "  •");
    project_title_->setText(project_title_->fontMetrics().elidedText(title,Qt::ElideMiddle,145));
    project_title_->setToolTip(shown);
    if(auto* save=findChild<QPushButton*>("saveProject")){
        const bool changed=saved_revision_!=doc_.revision;
        save->setText(changed?"●  Save":"Save");
        save->setToolTip(changed?"Unsaved edits · Ctrl+S":current_path_.empty()?"Save your first project · Ctrl+S":"Saved · Ctrl+S");
    }
    setWindowTitle(shown+"   —   Omega Graphics Studio");
    syncing_layers_ui_ = true;
    layers_list_->clear();
    int sel_row = -1;
    const auto sid = canvas_->selected_layer();
    const auto key_id = canvas_->key_object();
    QString key_name = QStringLiteral("(none)");
    for (std::size_t i = 0; i < doc_.root_layer_ids.size(); ++i) {
        const Uuid& rid = doc_.root_layer_ids[doc_.root_layer_ids.size()-1-i];
        if (const auto* l = doc_.find_layer(rid)) {
            const bool is_key = (key_id.has_value() && *key_id == rid);
            if (is_key) key_name = QString::fromStdString(l->common.name);
            const QString display = (is_key ? QStringLiteral("★ ") : QString()) +
                                    QString::fromStdString(l->common.name);
            auto* item=new QListWidgetItem(display,layers_list_);
            item->setData(Qt::UserRole,QString::fromStdString(uuid_to_string(rid)));
            item->setCheckState(l->common.visible ? Qt::Checked : Qt::Unchecked);
            auto tip=layer_kind_badge(l->common.kind)+"  "+item->text();
            if(l->common.extra_metadata.find("omega.photo.v1"))tip+="\nLive colour   Ctrl+Alt+P";
            if(l->raster_mask)tip+="\nMask studio   Ctrl+Alt+M";
            item->setToolTip(tip);
            QPixmap icon(24,24);
            icon.fill(Qt::transparent);
            QPainter painter(&icon);
            painter.setPen(Qt::NoPen);
            QColor tint("#555e79");
            if (!l->vector.paths.empty() && l->vector.paths.front().fill) {
                auto c=l->vector.paths.front().fill->color;
                tint=QColor::fromRgbF(c.r,c.g,c.b);
            }
            painter.setBrush(tint);
            painter.drawRoundedRect(icon.rect(),4,4);
            if (l->common.kind!=doc::LayerKind::Vector) {
                painter.setPen(Qt::white);
                painter.drawText(icon.rect(),Qt::AlignCenter,layer_kind_badge(l->common.kind).mid(1,1));
            }
            painter.end();
            if(i<60 && !l->vector.paths.empty() && l->vector.paths.size()<1000){
                Rect2d b{};
                for(const auto& p:l->vector.paths)b=b.united(tools::compute_path_bounds(p));
                if(!b.empty()){
                    const double scale=22/std::max(b.w,b.h);
                    auto t=Transform2d::translate(-b.x-b.w*.5,-b.y-b.h*.5)
                        .compose(Transform2d::scale(scale,scale)).compose(Transform2d::translate(12,12));
                    render::RenderSurface pixels(24,24);
                    render::QPainterRenderBackend backend;
                    backend.begin_frame(pixels,{.24f,.26f,.32f,1});
                    for(const auto& path:l->vector.paths){
                        auto stroke=path.stroke;
                        if(stroke)stroke->width=std::max(stroke->width,1/scale);
                        backend.draw_vector_path(path,path.fill?&*path.fill:nullptr,stroke?&*stroke:nullptr,t,1);
                    }
                    backend.end_frame();
                    icon=QPixmap::fromImage(QImage(pixels.rgba8.data(),24,24,QImage::Format_RGBA8888_Premultiplied));
                }
            }else if(i<60 && l->common.kind==doc::LayerKind::Raster){
                const auto b=l->raster.tiles.compute_bounds();
                if(!b.empty()){
                    QImage thumb(24,24,QImage::Format_RGBA8888_Premultiplied);
                    thumb.fill(Qt::transparent);
                    double scale=std::max(b.w,b.h)/24;
                    for(int y=0;y<24;++y)for(int x=0;x<24;++x){
                        auto c=l->raster.tiles.get_pixel(int(b.x+b.w/2+(x-11.5)*scale),int(b.y+b.h/2+(y-11.5)*scale));
                        auto* q=thumb.scanLine(y)+x*4;
                        q[0]=c.r;q[1]=c.g;q[2]=c.b;q[3]=c.a;
                    }
                    icon=QPixmap::fromImage(thumb);
                }
            }
            item->setIcon(QIcon(icon));
            if (sid && *sid == rid) {
                sel_row = static_cast<int>(i);
            }
        }
    }
    if(sel_row>=0)layers_list_->setCurrentRow(sel_row,QItemSelectionModel::NoUpdate);
    const auto ids=canvas_->objects();
    for(int i=0;i<layers_list_->count();++i){
        const auto id=doc_.root_layer_ids[doc_.root_layer_ids.size()-1-size_t(i)];
        layers_list_->item(i)->setSelected(std::find(ids.begin(),ids.end(),id)!=ids.end());
    }
    if (align_key_label_) {
        align_key_label_->setText(QString("Key: %1").arg(key_name));
    }
    syncing_layers_ui_ = false;
    filter_layers();

    sync_selection();
    update_context();
    history_list_->clear();
    history_list_->addItem(QString("Undo steps: %1 | Redo steps: %2")
                               .arg(undo_.undo_count())
                               .arg(undo_.redo_count()));

    for (const auto& name:undo_.undo_names()) history_list_->addItem(QString::fromStdString(name));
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
    if(!resolve_develop())return false;
    finish_typing();
    if (saved_revision_ == doc_.revision) return true;
    const auto choice = QMessageBox::warning(
        this, "Unsaved changes", QString("Save changes to “%1”?").arg(current_path_.empty()?QString::fromStdString(doc_.title):QFileInfo(QString::fromStdU16String(current_path_.u16string())).fileName()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && on_save_ogd());
}

void MainWindow::closeEvent(QCloseEvent* event) {
    finish_typing();
    if (!confirm_unsaved()) {
        event->ignore();
        return;
    }
    (void)recovery_.end_session_clean(doc_.id);
    event->accept();
}

void MainWindow::replace_document(doc::Document next, std::filesystem::path path) {
    if(invalidate_preflight_)invalidate_preflight_();
    (void)recovery_.end_session_clean(doc_.id);
    doc_ = std::move(next);
    current_path_ = std::move(path);
    remember_file();
    saved_revision_ = doc_.revision;
    checkpoint_revision_ = doc_.revision;
    undo_.reset(doc_.id);
    undo_.mark_saved(doc_.id);

    if (!update_recovery(true)) {
        QMessageBox::warning(this, "Recovery", "Could not start crash recovery.");
    }
    canvas_->reset_document_state();
    if (!doc_.root_layer_ids.empty()) canvas_->set_selected_layer(doc_.root_layer_ids.back());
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
    const QString file = QFileDialog::getOpenFileName(this, "Open Project", {}, "Omega (*.ogd *.OGD *.ogbook *.OGBOOK);;All files (*)");
    if(file.isEmpty())return;
    if(open_any_){open_any_(file);return;}
    open_project(std::filesystem::path(file.toStdU16String()));
}

void MainWindow::open_project(const std::filesystem::path& path) {
    if (!launch_ && !confirm_unsaved()) return;
    auto loaded = formats::load_ogd(path);
    if (!loaded) {
        QMessageBox::warning(this, "Open Failed", open_error(QString::fromStdU16String(path.u16string())));
        return;
    }
    if (launch_) launch_(std::move(loaded.value()),path);
    else replace_document(std::move(loaded.value()), path);
}

bool MainWindow::on_save_ogd() {return save_project(false);}

bool MainWindow::save_project(bool asCopy) {
    if(!resolve_develop())return false;
    finish_typing();
    if(!asCopy&&!property("bookGroup").toString().isEmpty()&&current_path_.empty()){
        QMessageBox choice(QMessageBox::Question,"Save book page","Save the whole book or just this page?",
                           QMessageBox::Cancel,this);
        auto* book=choice.addButton("Save book…",QMessageBox::AcceptRole);
        auto* single=choice.addButton("Save page as…",QMessageBox::ActionRole);
        choice.exec();
        if(choice.clickedButton()==book){
            auto* workspace=window();
            if(auto* tabs=dynamic_cast<Workspace*>(workspace))tabs->pages_dialog();
            return saved_revision_==doc_.revision;
        }
        if(choice.clickedButton()!=single)return false;
    }
    auto path = asCopy?std::filesystem::path{}:current_path_;
    if (path.empty()) {
        const QString file =
            choose_output(this,"Save editable project",{},"ogd");
        if (file.isEmpty()) return false;
        path = std::filesystem::path(file.toStdU16String());
        if(same_file(file,property("projectFile").toString()))path=current_path_;
    }
    if (path_busy_ && path_busy_(path)) {
        QMessageBox::warning(this,"Save project","That file is already open in another tab.");
        return false;
    }
    if (!save_protected(path))return false;
    saved_revision_ = doc_.revision;
    undo_.mark_saved(doc_.id);
    refresh_panels();
    statusBar()->showMessage("Project saved",3000);
    if (!update_recovery(true)) {
        statusBar()->showMessage("Project saved, recovery checkpoint failed.", 15000);
    }
    return true;
}

bool MainWindow::check_output_text(bool print){
    if(!resolve_develop())return false;
    finish_typing();
    auto warnings=text_warnings(doc_,print);
    if(warnings.isEmpty())return true;
    for(auto& [id,layer]:doc_.layers){
        if(layer.common.kind!=doc::LayerKind::Text||!layer.common.visible||layer.common.lock_flags)continue;
        if(!warnings.first().startsWith(QString::fromStdString(layer.common.name)+" — "))continue;
        prepress::PreflightReport report;
        prepress::PreflightEngine::check_text(report,doc_,layer.text,layer.common.transform,layer.common.name);
        bool match=false;
        for(auto& f:report.findings)if(QString::fromStdString(f.layer_name+" — "+f.message)==warnings.first())match=true;
        if(!match&&QString::fromStdString(layer.common.name)+" — "+layout_conflict(doc_,id)!=warnings.first())continue;
        return confirm_text(this,warnings,[this,id](int layout){
            canvas_->set_selected_layer(id);refresh_panels();canvas_->update();
            if(layout!=2)edit_type({},id,layout);
        });
    }
    return confirm_text(this,warnings);
}

void MainWindow::on_export(const std::string& ext) {
    const bool sharing=ext=="share"||ext=="outlined";
    if(!check_output_text(sharing||ext.starts_with("pdf")))return;
    const bool pdf = ext == "pdf" || ext == "pdfx1a";
    formats::ExportOptions opts;
    opts.outline_text_in_svg=true;
    if (pdf) {
        const auto profile = QFileDialog::getOpenFileName(
            this, "Select printer CMYK profile", {}, "Printer ICC (*.icc *.icm *.ICC *.ICM)");
        if (profile.isEmpty()) return;
        opts.output_profile = std::filesystem::path(profile.toStdU16String());
        const auto report=prepress::PreflightEngine::run(doc_);
        QMessageBox review(QMessageBox::Warning,"Print proof",
            QString("%1 errors, %2 warnings · %3\nBuilt-in RGB profiles convert through sRGB. Verify the final PDF/X independently before printing.")
                .arg(report.error_count()).arg(report.warning_count()).arg(QFileInfo(profile).fileName()),
            QMessageBox::Cancel,this);
        review.setTextFormat(Qt::PlainText);
        QStringList details;
        for(const auto& f:report.findings)details<<QString::fromStdString(f.code+" "+f.layer_name+" "+f.message+" "+f.remediation);
        if(!details.isEmpty())review.setDetailedText(details.join("\n"));
        auto* proceed=review.addButton("Export proof…",QMessageBox::AcceptRole);
        review.setDefaultButton(QMessageBox::Cancel);
        review.exec();
        if(review.clickedButton()!=proceed)return;
    }
    opts.transparent_png=ext=="alpha";
    const auto extension=opts.transparent_png?"png":(pdf||sharing?"pdf":ext);
    const QString file=choose_output(this,opts.transparent_png?"Export transparent PNG":"Export a copy",{},QString::fromStdString(extension));
    if (file.isEmpty()) return;
    if(sharing){
        prepress::PdfExportOptions options;
        options.standard=prepress::PdfStandard::Pdf16;
        options.embed_fonts=ext=="share";
        options.bleed=prepress::BleedMargins::uniform(0);
        options.marks.crop_marks=options.marks.registration_marks=options.marks.page_info=false;
        auto limited=std::make_shared<bool>(false);
        auto result=staged_output(this,file,[snapshot=doc_.snapshot(),options,limited](const auto& stage)->Result<void>{
            auto pdf=prepress::PdfXWriter::export_pdf_bytes(snapshot,options);
            if(!pdf)return pdf.error();
            auto& summary=pdf.value().second;
            *limited=options.embed_fonts&&(summary.searchable_layers<summary.text_layers_emitted||
                                         summary.flattened_root_layers>0);
            return formats::atomic_write_file(stage,pdf.value().first);
        },[]{return true;});
        if(!result){
            if(result.error().code==ErrorCode::Cancelled)statusBar()->showMessage("Export cancelled",4000);
            else QMessageBox::warning(this,"PDF",QString::fromStdString(result.error().message));
        }else if(*limited)QMessageBox::information(this,"Check PDF text",
            "Saved with outlined text or flattened artwork. Some words may not be searchable. Check the PDF before sharing.");
        else statusBar()->showMessage("Exported "+QFileInfo(file).fileName(),5000);
        return;
    }
    if (ext == "bmp") opts.format = formats::ExportFormat::Bmp;
    else if (ext == "tiff") opts.format = formats::ExportFormat::Tiff;
    else if (ext == "jpg" || ext == "jpeg") opts.format = formats::ExportFormat::Jpeg;
    else if (ext == "webp") opts.format = formats::ExportFormat::Webp;
    else if (ext == "svg") opts.format = formats::ExportFormat::Svg;
    else if (ext == "ora") opts.format = formats::ExportFormat::Ora;
    else if (ext == "pdf") opts.format = formats::ExportFormat::Pdf;
    else if (ext == "pdfx1a") opts.format = formats::ExportFormat::PdfX1a;
    else opts.format = formats::ExportFormat::Png;
    auto result=staged_output(this,file,[snapshot=doc_.snapshot(),opts](const auto& stage){
        return formats::export_document(snapshot,stage,opts);
    },[]{return true;});
    if(!result){
        if(result.error().code==ErrorCode::Cancelled)statusBar()->showMessage("Export cancelled",4000);
        else QMessageBox::warning(this, "Export Failed", QString::fromStdString(result.error().message));
    } else statusBar()->showMessage("Exported "+QFileInfo(file).fileName(),5000);
}

bool MainWindow::run_smoke_test(const std::filesystem::path& sandbox) {
    // Adjacent opaque raster tiles must not leak the background at fractional zoom.
    for (double factor:{.37,.63,1.15}) {
        render::RenderSurface surface(160,160);
        render::QPainterRenderBackend backend;
        backend.begin_frame(surface,{0,0,0,0});
        auto transform=Transform2d::scale(factor,factor);
        transform.tx=80.4-256*factor;
        transform.ty=79.7-256*factor;
        doc::TileData tile;
        std::fill(tile.pixels.begin(),tile.pixels.end(),uint8_t(255));
        for (int y:{0,256}) for (int x:{0,256})
            backend.draw_raster_tile({tile.pixels.data(),256,256,x,y},transform,1.f,doc::BlendMode::Normal);
        backend.end_frame();
        for (const auto byte:surface.rgba8) if (byte!=255) return false;
    }
    // Rejected and failed writes must never change the destination.
    const auto guardPath=sandbox/"staged-output.txt";
    const auto guardFile=QString::fromStdU16String(guardPath.u16string());
    auto write=[](const std::filesystem::path& path,QString text)->Result<void>{
        QFile f(QString::fromStdU16String(path.u16string()));
        auto bytes=text.toUtf8();
        if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size())return Error{ErrorCode::IoError,"Write failed"};
        return {};
    };
    if(!write(guardPath,"original"))return false;
    auto conflict=staged_output(this,guardFile,[&](const auto& stage){return write(stage,"changed");},[]{return false;});
    if(conflict||conflict.error().code!=ErrorCode::StaleRevision)return false;
    auto failed=staged_output(this,guardFile,[](const auto&)->Result<void>{
        return Error{ErrorCode::WorkerFailure,"Simulated failure"};
    },[]{return true;});
    QFile originalFile(guardFile);
    if(failed||!originalFile.open(QIODevice::ReadOnly)||originalFile.readAll()!="original")return false;
    originalFile.close();
    const auto originalTime=QFileInfo(guardFile).lastModified();
    auto replaced=staged_output(this,guardFile,[&](const auto& stage)->Result<void>{
        if(!write(guardPath,"external"))return Error{ErrorCode::IoError,"Fixture failed"};
        QFile outside(guardFile);
        if(!outside.open(QIODevice::ReadWrite))return Error{ErrorCode::IoError,"Fixture unavailable"};
        outside.setFileTime(originalTime,QFileDevice::FileModificationTime);
        outside.close();
        return write(stage,"exported");
    },[]{return true;});
    if(replaced||replaced.error().code!=ErrorCode::StaleRevision||
       !originalFile.open(QIODevice::ReadOnly)||originalFile.readAll()!="external")return false;
    originalFile.close();
    start_art(0);
    {
        auto copy=doc_.snapshot();
        auto initial=copy.icc_profile_name;
        auto next=copy.snapshot();
        if(!color::ColorManager::assign_profile(next,color::ColorProfileId::DisplayP3))return false;
        history::UndoStack stack;
        history::CommandDispatcher commands(stack);
        CanvasViewportWidget probe(copy,commands);
        doc::Layer pixels;
        pixels.common.kind=doc::LayerKind::Raster;
        const auto id=pixels.common.id;
        copy.root_layer_ids.push_back(id);
        copy.layers.emplace(id,std::move(pixels));
        for(auto layer:copy.root_layer_ids){
            probe.set_selected_layer(layer);
            auto& chosen=copy.layers.at(layer);
            if(chosen.common.kind!=doc::LayerKind::Raster&&probe.find_target_raster_layer())return false;
        }
        probe.set_selected_layer(std::nullopt);
        if(probe.find_target_raster_layer())return false;
        probe.set_selected_layer(id);
        if(probe.find_target_raster_layer()!=id)return false;
        auto& target=copy.layers.at(id).common;
        target.visible=false;
        if(probe.find_target_raster_layer())return false;
        target.visible=true;
        target.lock_flags=doc::LockPixels;
        if(probe.find_target_raster_layer())return false;
        target.lock_flags=0;
        target.transform.tx=10;
        if(probe.find_target_raster_layer())return false;
        copy.root_layer_ids.pop_back();
        copy.layers.erase(id);
        auto rev=copy.revision;
        if(!commands.dispatch(copy,std::make_unique<ProfileEdit>(std::move(next),false),false)||
           copy.revision==rev||copy.icc_profile_name!="Display P3"||
           !stack.undo(copy)||copy.icc_profile_name!=initial||!stack.redo(copy)||copy.icc_profile_name!="Display P3")return false;
    }
    // Exercise the real Qt pointer and keyboard handlers on a disposable document.
    {
        auto copy=doc_.snapshot();
        history::UndoStack stack;
        history::CommandDispatcher commands(stack);
        CanvasViewportWidget probe(copy,commands);
        probe.set_snap_enabled(false);
        probe.set_active_tool(ActiveTool::Pen);
        auto mouse=[&](QEvent::Type type,double x,double y,Qt::KeyboardModifiers mods={}){
            auto p=probe.canvas_position({x,y});
            QMouseEvent e(type,p,p,type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                          type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,mods);
            QApplication::sendEvent(&probe,&e);
        };
        auto key=[&](int k,Qt::KeyboardModifiers mods={}){
            QKeyEvent e(QEvent::KeyPress,k,mods);
            QApplication::sendEvent(&probe,&e);
        };
        auto click=[&](double x,double y,Qt::KeyboardModifiers mods={}){
            mouse(QEvent::MouseButtonPress,x,y,mods);
            mouse(QEvent::MouseButtonRelease,x,y,mods);
        };
        mouse(QEvent::MouseButtonPress,100,100);
        mouse(QEvent::MouseMove,150,140);
        mouse(QEvent::MouseButtonRelease,150,140);
        click(300,100);
        click(400,300);
        key(Qt::Key_Backspace);
        key(Qt::Key_Return);
        auto id=probe.selected_layer();
        if(!id || !copy.layers.contains(*id))return false;
        auto& paths=copy.layers.at(*id).vector.paths;
        if(paths.size()!=1 || paths[0].fill || !paths[0].stroke || paths[0].segments.size()!=2 ||
           paths[0].segments[1].cmd!=doc::PathCmd::CubicTo)return false;
        int commits=0;
        probe.on_curve=[&](Uuid layer,size_t index,doc::VectorPath path){
            copy.layers.at(layer).vector.paths.at(index)=std::move(path);
            ++commits;
        };
        probe.set_active_tool(ActiveTool::NodeEdit);
        click(100,100);
        click(300,100,Qt::ShiftModifier);
        key(Qt::Key_Right,Qt::ShiftModifier);
        auto near=[](double a,double b){return std::abs(a-b)<1.e-6;};
        if(commits!=1 || !near(paths[0].segments[0].x1,110) ||
           !near(paths[0].segments[1].x3,310) || !near(paths[0].segments[1].x1,160))return false;
        mouse(QEvent::MouseButtonPress,110,100);
        mouse(QEvent::MouseMove,150,110);
        key(Qt::Key_Escape);
        mouse(QEvent::MouseButtonRelease,150,110);
        if(commits!=1)return false;
        key(Qt::Key_Escape);
        click(110,100);
        key(Qt::Key_Insert);
        if(commits!=2 || paths[0].segments.size()!=3)return false;
        key(Qt::Key_Delete);
        if(commits!=3 || paths[0].segments.size()!=2)return false;
        paths.push_back(tools::make_rectangle({200,200,300,200}));
        probe.edit_nodes(CanvasViewportWidget::NodeAction::Next);
        probe.edit_nodes(CanvasViewportWidget::NodeAction::All);
        key(Qt::Key_Up);
        if(commits!=4 || !near(paths[1].segments[0].y1,199) || !near(paths[0].segments[0].y1,100))return false;
        copy.layers.at(*id).common.lock_flags=doc::LockPixels;
        key(Qt::Key_Left);
        if(commits!=4)return false;
    }
    if (!doc_.validate_invariants() || !canvas_->selected_layer() || !pro_tests() || !studio_tests() || !suite_tests()) return false;
    if (height()>1000 || width()>1540) return false;
    const auto type_id = *canvas_->selected_layer();
    const auto before=doc_.layers.size();
    typing_language_->setCurrentIndex(1);
    canvas_type({130,160},{});
    auto* inlineText=canvas_->findChild<QPlainTextEdit*>("canvasText");
    if(!inlineText)return false;
    auto key=[&](int k,QString input={},Qt::KeyboardModifiers mods={}){
        QKeyEvent event(QEvent::KeyPress,k,mods,input);
        QApplication::sendEvent(inlineText,&event);
    };
    auto typeWord=[&](QString word){
        for(QChar c:word)key(c.toUpper().unicode(),QString(c));
    };
    typeWord("Omega");
    key(Qt::Key_0,"0",Qt::AltModifier);
    if(inlineText->toPlainText()!="Omega")return false;
    inlineText->selectAll();
    typeWord("meitei");
    key(Qt::Key_Z,{},Qt::ControlModifier);
    typeWord("i");
    if(inlineText->toPlainText()!="ꯃꯩꯇꯩ")return false;
    inlineText->selectAll();
    typeWord("imphal");
    if(inlineText->toPlainText()!="ꯏꯝꯐꯥꯜ")return false;
    key(Qt::Key_M,"m",Qt::AltModifier);
    if(inlineText->toPlainText()!="ꯏꯝꯐꯜ")return false;
    inlineText->selectAll();
    key(Qt::Key_M,"m");
    typeWord("ei");
    key(Qt::Key_Tab);
    key(Qt::Key_Space," ");
    key(Qt::Key_Alt,{},Qt::AltModifier);
    key(Qt::Key_1,"1",Qt::AltModifier);
    if(inlineText->toPlainText()!="ꯃꯩꯇꯩ ꯃꯌꯦꯛ")return false;
    key(Qt::Key_Space," ");
    key(Qt::Key_F6);
    typeWord("bhalobashi");
    key(Qt::Key_Tab);
    if(!inlineText->toPlainText().endsWith("ভালোবাসি"))return false;
    auto cursor=inlineText->textCursor();
    cursor.setPosition(cursor.position()-QStringLiteral("ভালোবাসি").size(),QTextCursor::KeepAnchor);
    inlineText->setTextCursor(cursor);
    typeWord("banlga");
    auto* first=canvas_->findChild<QPushButton*>("candidate0");
    if(!first||first->isHidden())return false;
    first->click();
    key(Qt::Key_Space," ");
    key(Qt::Key_F6);
    typeWord("hindix");
    key(Qt::Key_Backspace);
    key(Qt::Key_Return,{},Qt::ControlModifier);
    auto typed=canvas_->selected_layer();
    if(!typed||doc_.layers.size()!=before+1||
        doc_.layers.at(*typed).text.text_utf8!="ꯃꯩꯇꯩ ꯃꯌꯦꯛ বাংলা हिन्दी")return false;
    canvas_type({},typed);
    inlineText=canvas_->findChild<QPlainTextEdit*>("canvasText");
    if(!inlineText)return false;
    typeWord("namaste");
    if(inlineText->toPlainText()!="नमस्ते")return false;
    key(Qt::Key_Escape);
    if(doc_.layers.at(*typed).text.text_utf8!="ꯃꯩꯇꯩ ꯃꯌꯦꯛ বাংলা हिन्दी"||
        !undo_.undo(doc_)||doc_.layers.size()!=before)return false;
    typing_language_->setCurrentIndex(0);
    canvas_->set_selected_layer(type_id);
    refresh_panels();
    auto* sizeField=props_dock_->findChild<QDoubleSpinBox*>("inspectSize");
    if(!sizeField||!sizeField->isEnabled())return false;
    const auto previousSize=doc_.layers.at(type_id).text.font_size_px;
    sizeField->setValue(82.25);
    if(doc_.layers.at(type_id).text.font_size_px!=82.25||!undo_.undo(doc_)||
       doc_.layers.at(type_id).text.font_size_px!=previousSize)return false;
    refresh_panels();
    auto* sizeControl=char_dock_->findChild<QDoubleSpinBox*>("characterSize");
    auto* check=preflight_dock_->findChild<QPushButton*>("runChecks");
    auto* issues=preflight_dock_->findChild<QListWidget*>("checkList");
    if(!check||!issues||!sizeControl||!sizeControl->isEnabled())return false;
    QTimer::singleShot(0,this,[]{
        if(auto* d=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
            d->setTextValue("Headline • বাংলা");d->accept();
        }
    });
    char_dock_->findChild<QPushButton*>("saveTextStyle")->click();
    sizeControl->setValue(54.5);
    auto styleSample=doc_.layers.at(type_id).snapshot();
    styleSample.common.id=generate_uuid_v4();styleSample.common.name="Multilingual sample";
    styleSample.text.text_utf8="ꯃꯩꯇꯩ বাংলা हिन्दी";styleSample.text.inks.clear();
    styleSample.common.extra_metadata["linked_path"]="omega-test-missing-proof.png";
    auto key2=styleSample.common.id;
    insert_layer(std::move(styleSample));
    check->click();
    auto found=issues->findItems("Multilingual sample",Qt::MatchContains);
    if(found.isEmpty())return false;
    issues->setCurrentItem(found.front());
    canvas_->set_selected_layer(type_id);
    preflight_dock_->findChild<QPushButton*>("locateFinding")->click();
    if(canvas_->selected_layer()!=key2)return false;
    canvas_->select_objects({type_id,key2});refresh_panels();
    char_dock_->findChild<QPushButton*>("applyTextStyle")->click();
    if(issues->count()||doc_.layers.at(key2).text.font_size_px!=previousSize||
       doc_.layers.at(type_id).text.font_size_px!=previousSize||
       doc_.layers.at(key2).text.text_utf8!="ꯃꯩꯇꯩ বাংলা हिन्दी"||!undo_.undo(doc_)||
       doc_.layers.at(type_id).text.font_size_px!=54.5||doc_.layers.at(key2).text.font_size_px!=54.5||
       !undo_.undo(doc_)||!undo_.undo(doc_))return false;
    canvas_->set_selected_layer(type_id);refresh_panels();
    auto initialRoots=doc_.root_layer_ids;
    QTimer::singleShot(0,this,[]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->accept();
    });
    type_echo();
    if(doc_.layers.size()!=before+1||!doc_.validate_invariants()||!undo_.undo(doc_)||
       doc_.root_layer_ids!=initialRoots)return false;
    save_asset();
    if (assets_->count()!=1) return false;
    edit_layer(type_id,[](auto& l){l.common.visible=false;},"Visibility");
    if(doc_.find_layer(type_id)->common.visible || !undo_.undo(doc_) ||
       !doc_.find_layer(type_id)->common.visible) return false;
    if(output_name("invitation","ogd")!="invitation.ogd"||output_name("birthday","png")!="birthday.png"||
       output_name("poster.PNG","png")!="poster.PNG"||!output_name("book.OGBOOK","pdf").isEmpty()||
       !output_name("design.ogd","png").isEmpty()||!output_name("photo.jpg","png").isEmpty())return false;
    auto image_path=sandbox / "placed.png";
    auto* place=findChild<QAction*>("placeImage");
    if(!place||place->shortcut()!=QKeySequence("Ctrl+Shift+I"))return false;
    edit_layer(type_id,[](auto& layer){layer.text.text_utf8="Recovery proof";},"Check recovery");
    for(QSize dims:{QSize(380,295),QSize(295,380)}){
        QImage image(dims,QImage::Format_RGB32);
        image.fill(Qt::red);
        if(!image.save(QString::fromStdU16String(image_path.u16string())))return false;
        place_image(QString::fromStdU16String(image_path.u16string()));
        auto box=canvas_->bounds();
        bool restored=false;
        for(const auto& session:recovery_.scan_incomplete_sessions()){
            if(session.document_id!=doc_.id)continue;
            auto result=recovery_.recover_session(session);
            if(!result||!canvas_->selected_layer())return false;
            const auto& copy=result.value();
            const auto* imageLayer=copy.find_layer(*canvas_->selected_layer());
            const auto* heading=copy.find_layer(type_id);
            restored=copy.revision==doc_.revision&&heading&&heading->text.text_utf8=="Recovery proof"&&
                imageLayer&&imageLayer->raster.tiles.get_pixel(dims.width()-1,dims.height()-1).r==255;
        }
        if(!restored)return false;
        if(std::abs(box.w-dims.width())>.01||std::abs(box.h-dims.height())>.01||!undo_.undo(doc_))return false;
    }
    if(!undo_.undo(doc_))return false;
    if(!artwork_preview(studio_art(1),160).save(QString::fromStdU16String(image_path.u16string()))) return false;
    place_image(QString::fromStdU16String(image_path.u16string()));
    if(!canvas_->selected_layer() || doc_.find_layer(*canvas_->selected_layer())->common.kind!=doc::LayerKind::Raster) return false;
    current_path_=sandbox / "lake.ogd";
    if(!on_save_ogd()||!on_save_ogd())return false;
    bool archived=false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
            auto* versionsList=d->findChild<QListWidget*>();
            archived=versionsList&&versionsList->count()==1;
            d->reject();
        }
    });
    versions();
    if(!archived)return false;
    auto lake=formats::load_ogd(current_path_);
    if(!lake || lake.value().layers.size()!=doc_.layers.size()) return false;
    on_new_document();
    load_asset();
    if(doc_.layers.size()!=1 || doc_.layers.contains(type_id) ||
       doc_.layers.begin()->second.text.text_utf8.empty() || !undo_.undo(doc_)) return false;
    replace_document(doc::Document::create_from_physical("Untitled",
        {210,297,PhysicalUnit::Millimeters},150,150),{});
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

    apply_develop_preset("neutral");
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
    canvas_->select_objects({doc_.root_layer_ids.back(),doc_.root_layer_ids[doc_.root_layer_ids.size()-2]});
    const auto beforeUnion=doc_.layers.size();
    run_pathfinder(0);
    if(doc_.layers.size()!=beforeUnion+1||doc_.layers.at(doc_.root_layer_ids.back()).vector.paths.empty())return false;
    const auto v_pair = canvas_->objects();
    if (v_pair.size() >= 2) {
        const std::vector<Uuid> vtwo{v_pair[0], v_pair[1]};
        canvas_->set_key_object(vtwo[0]);
        tools::AlignOptions ab_opts;
        ab_opts.reference = tools::AlignReference::Artboard;
        if (!tools::align_layers_advanced(doc_, dispatcher_, vtwo, tools::AlignEdge::CenterX, ab_opts)) {
            return false;
        }
        tools::AlignOptions ko_opts;
        ko_opts.reference = tools::AlignReference::KeyObject;
        ko_opts.key_object_id = vtwo[0];
        if (!tools::align_layers_advanced(doc_, dispatcher_, vtwo, tools::AlignEdge::Top, ko_opts)) {
            return false;
        }
        tools::DistributeOptions sp_opts;
        sp_opts.reference = tools::AlignReference::KeyObject;
        sp_opts.key_object_id = vtwo[0];
        sp_opts.fixed_spacing_px = 16.0;
        if (!tools::distribute_layers_advanced(doc_, dispatcher_, vtwo,
                                               tools::DistributeMode::HorizontalSpacing, sp_opts)) {
            return false;
        }
        if (!tools::match_layer_sizes(doc_, dispatcher_, vtwo, tools::MatchSizeMode::Width, ko_opts)) {
            return false;
        }
        if (!tools::arrange_in_grid(doc_, dispatcher_, vtwo, tools::GridArrangeOptions{})) {
            return false;
        }
        if (!tools::arrange_in_circle(doc_, dispatcher_, vtwo, tools::RadialArrangeOptions{})) {
            return false;
        }
        canvas::SnapConfig s_cfg;
        s_cfg.snap_to_objects = true;
        s_cfg.snap_to_equal_spacing = true;
        const auto s_res =
            canvas::snap_layers_rect(doc_, vtwo, Rect2d{42.0, 42.0, 80.0, 60.0}, 1.0, s_cfg);
        (void)s_res;
    }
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
    current_path_ = recovery_.root_dir();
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
    // Undo to a clean document must not prompt. Leave one genuine change
    // plus a redo entry for the cancelled-open and failed-open checks below.
    if(saved_revision_!=doc_.revision || !undo_.can_redo())return false;
    if(!undo_.redo(doc_) || saved_revision_==doc_.revision)return false;
    if(!dispatcher_.dispatch(doc_,std::make_unique<cmd::AddLayerCommand>(doc::Layer{})))return false;
    if(!undo_.undo(doc_) || saved_revision_==doc_.revision)return false;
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
    auto external=doc_.snapshot();external.title="Newer external save";
    if(!formats::save_ogd(external,current_path_))return false;
    replies.append(QMessageBox::Ok);
    if(on_save_ogd())return false;
    auto guarded=formats::load_ogd(current_path_);
    if(!guarded||guarded.value().title!=external.title)return false;
    return doc_.id == original && replies.empty() && !undo_.can_redo() && !undo_.can_undo() &&
           canvas_->selected_layer() == doc_.root_layer_ids.back() &&
           saved_revision_ == doc_.revision;
}

} // namespace omega::ui
