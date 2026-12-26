// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "studio_art.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/typography/text_layout.hpp"
#include <QDir>
#include <QRegularExpression>
#include <QSpinBox>
#include "omega/tools/vector_shapes.hpp"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageReader>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QStatusBar>
#include <QToolButton>
#include <QUrl>
#include <algorithm>

namespace omega::ui {
namespace {
doc::ColorRgba colour(QColor c) {
    return {float(c.redF()),float(c.greenF()),float(c.blueF()),1};
}

// The document's sparse raster tiles remain shared until written.
class LayerEdit final : public cmd::ICommand {
    doc::Layer alternate_;
    std::string label_;
public:
    LayerEdit(doc::Layer layer, const char* label) : alternate_(std::move(layer)),label_(label) {}
    std::string name() const override { return label_; }
    Result<void> validate(const doc::Document& d) const override {
        if (!d.find_layer(alternate_.common.id)) return Error{ErrorCode::NotFound,"Missing layer"};
        return {};
    }
    void execute(doc::Document& d) override {
        if (auto* layer = d.find_layer(alternate_.common.id)) std::swap(*layer, alternate_);
    }
    void undo(doc::Document& d) override { execute(d); }
};

bool supported(const QString& file) {
    return QStringList{"png","jpg","jpeg","bmp","webp"}.contains(QFileInfo(file).suffix().toLower());
}
}

void MainWindow::insert_layer(doc::Layer layer) {
    auto id = layer.common.id;
    auto added = dispatcher_.dispatch(doc_, std::make_unique<cmd::AddLayerCommand>(std::move(layer)));
    if (!added) {
        statusBar()->showMessage(QString::fromStdString(added.error().message),5000);
        return;
    }
    canvas_->set_selected_layer(id);
    refresh_panels();
    canvas_->update();
}

void MainWindow::edit_layer(const Uuid& id, const std::function<void(doc::Layer&)>& change,
                            const char* label) {
    const auto* active = doc_.find_layer(id);
    if (!active) return;
    auto next = active->snapshot();
    next.vector.raw_svg.clear();
    change(next);
    auto result = dispatcher_.dispatch(doc_, std::make_unique<LayerEdit>(std::move(next),label));
    if (!result) statusBar()->showMessage(QString::fromStdString(result.error().message),5000);
    refresh_panels();
    canvas_->update();
}

void MainWindow::edit_type(DocumentCoord point, std::optional<Uuid> existing) {
    const auto* original = existing ? doc_.find_layer(*existing) : nullptr;
    if (existing && (!original || original->common.kind != doc::LayerKind::Text)) return;
    doc::TextPayload text;
    if (original) text = original->text;
    else {
        text.font_path = typo::TextShaper::find_default_system_font();
        text.font_size_px = 64;
        text.origin_x = point.x;
        text.origin_y = point.y;
        text.fill_color = colour(ink_);
    }
    QDialog dlg(this);
    dlg.setWindowTitle(existing ? "Edit text" : "Add text");
    QFormLayout form(&dlg);
    QPlainTextEdit content(QString::fromStdString(text.text_utf8));
    content.setPlaceholderText("Type your message");
    content.setMinimumSize(365,120);
    QDoubleSpinBox size, spacing;
    size.setRange(1,4096); size.setSuffix(" px"); size.setValue(text.font_size_px);
    spacing.setRange(-0.5,2); spacing.setSingleStep(0.02); spacing.setValue(text.tracking_em);
    QPushButton font(QFileInfo(QString::fromStdString(text.font_path)).fileName());
    connect(&font,&QPushButton::clicked,&dlg,[&]{
        const auto path = QFileDialog::getOpenFileName(&dlg,"Select font",{},"Font files (*.ttf *.otf)");
        if (!path.isEmpty()) { text.font_path=path.toStdString(); font.setText(QFileInfo(path).fileName()); }
    });
    form.addRow(&content);
    QComboBox styles;
    styles.addItem("Custom");
    for (const auto& name:settings_.list_text_styles()) styles.addItem(QString::fromStdString(name));
    if(styles.count()>1) {
        form.addRow("Saved style",&styles);
        connect(&styles,&QComboBox::activated,&dlg,[&](int index) {
            if(index==0) return;
            auto stored=settings_.load_text_style(styles.itemText(index).toStdString());
            if(!stored) return;
            auto json=JsonValue::parse(*stored);
            if(!json) return;
            auto preset=typo::TextStylePreset::from_json(json.value());
            if(!preset) return;
            const auto& style=preset.value();
            size.setValue(style.character.font_size_px);
            spacing.setValue(style.character.tracking_em);
            text.leading_multiplier=style.character.leading_multiplier;
            text.align=style.paragraph.align;
            text.column_count=style.paragraph.column_count;
            text.column_gap_px=style.paragraph.column_gap_px;
        });
    }
    form.addRow("Font file",&font);
    form.addRow("Type size",&size); form.addRow("Tracking (em)",&spacing);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec() || content.toPlainText().trimmed().isEmpty()) return;
    text.text_utf8 = content.toPlainText().toStdString();
    text.font_size_px = size.value(); text.tracking_em = spacing.value();
    auto apply = [&](doc::Layer& l) {
        l.common.kind=doc::LayerKind::Text;
        l.common.name=content.toPlainText().section('\n',0,0).left(60).toStdString();
        l.text=text;
    };
    if (existing) edit_layer(*existing,apply,"Edit text");
    else { doc::Layer l; apply(l); insert_layer(std::move(l)); }
}

void MainWindow::start_art(int index) {
    open_design(studio_art(index));
    if(!launch_)statusBar()->showMessage("Editable copy  ·  Double-click a text layer to change the lettering",5500);
}

void MainWindow::choose_ink(QColor c) {
    if (!c.isValid()) return;
    ink_=c;
    canvas_->set_brush_color(colour(c));
    canvas_->set_shape_fill_color(colour(c));
    ink_button_->setText(c.name().toUpper());
    ink_button_->setStyleSheet(QString("background:%1; color:%2; border:1px solid #858994; font-weight:600")
        .arg(c.name(),c.lightness()>145 ? "#13161d" : "#ffffff"));
}

void MainWindow::place_image(const QString& file) {
    if (file.isEmpty()) return;
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (!supported(file) || !size.isValid() || qint64(size.width())*size.height()>64000000) {
        QMessageBox::warning(this,"Place image","Choose a supported raster image up to 64 megapixels.");
        return;
    }
    const double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height);
    auto image=reader.read().convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) { QMessageBox::warning(this,"Place image",reader.errorString()); return; }
    doc::Layer l;
    l.common.kind=doc::LayerKind::Raster;
    l.common.name=QFileInfo(file).completeBaseName().toStdString();
    const double scale=std::min({1., w/image.width(), h/image.height()});
    l.common.transform=Transform2d::scale(scale,scale).compose(
        Transform2d::translate((w-image.width()*scale)/2,(h-image.height()*scale)/2));
    constexpr int tile=doc::TileData::kSize;
    for(int y=0;y<image.height();y+=tile) {
        for(int x=0;x<image.width();x+=tile) {
            auto& dest=l.raster.tiles.mutate_tile({x/tile,y/tile});
            for(int j=0;j<std::min(tile,image.height()-y);++j)
                std::copy_n(image.constScanLine(y+j)+4*x,4*std::min(tile,image.width()-x),
                            dest.pixels.data()+4*tile*j);
        }
    }
    insert_layer(std::move(l));
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    for (const auto& url : e->mimeData()->urls())
        if (supported(url.toLocalFile())) { e->acceptProposedAction(); break; }
}
void MainWindow::dropEvent(QDropEvent* e) {
    for (const auto& url : e->mimeData()->urls())
        if (supported(url.toLocalFile())) place_image(url.toLocalFile());
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

void MainWindow::new_project_dialog() {
    QDialog dialog(this);
    dialog.setWindowTitle("New document");
    QFormLayout form(&dialog);
    QLineEdit title("Untitled");
    title.setMinimumWidth(285);
    QComboBox preset;
    preset.addItems({"A4 portrait","A3 poster","Business card","Square post","Story","Presentation","Custom"});
    QSpinBox width_px,height_px,dpi;
    width_px.setRange(1,20000); height_px.setRange(1,20000); dpi.setRange(1,2400);
    auto choose=[&](int index) {
        constexpr int sizes[][3]={{2480,3508,300},{3508,4961,300},{1063,591,300},
                                  {1080,1080,96},{1080,1920,96},{1920,1080,96}};
        if(index<0 || index>=6) return;
        width_px.setValue(sizes[index][0]); height_px.setValue(sizes[index][1]);
        dpi.setValue(sizes[index][2]);
        preset.setCurrentIndex(index);
    };
    choose(0);
    connect(&preset,&QComboBox::activated,&dialog,choose);
    for(auto* entry:{&width_px,&height_px,&dpi})
        connect(entry,&QSpinBox::valueChanged,&dialog,[&]{preset.setCurrentIndex(6);});
    form.addRow("Name",&title); form.addRow("Format",&preset);
    form.addRow("Width (px)",&width_px); form.addRow("Height (px)",&height_px);
    form.addRow("Resolution (dpi)",&dpi);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText("Create");
    form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(!dialog.exec()) return;
    auto name=title.text().trimmed();
    open_design(doc::Document::create_from_physical(name.isEmpty()?"Untitled":name.toStdString(),
        {double(width_px.value()),double(height_px.value()),PhysicalUnit::Pixels},dpi.value(),dpi.value()));
}

void MainWindow::save_asset() {
    const auto id=canvas_->selected_layer();
    const auto* layer=id ? doc_.find_layer(*id) : nullptr;
    if (!layer || layer->common.kind==doc::LayerKind::Group || layer->common.clipping_base_id) {
        statusBar()->showMessage("Select an independent layer to save",4000); return;
    }
    auto asset=doc::Document::create_from_physical(layer->common.name,doc_.physical_size,doc_.dpi_x,doc_.dpi_y);
    asset.pixel_dimensions=doc_.pixel_dimensions;
    asset.root_layer_ids.push_back(*id);
    asset.layers.emplace(*id,layer->snapshot());
    QString label=QString::fromStdString(asset.title).left(42);
    label.replace(QRegularExpression("[^\\p{L}\\p{M}\\p{N} _-]"),"_");
    QString file=QString::fromStdString(uuid_to_string(generate_uuid_v4()))+"_"+label+".ogd";
    if(!formats::save_ogd(asset,library_path_/file.toStdU16String())) {
        statusBar()->showMessage("Could not save asset",5000); return;
    }
    assets_->insertItem(0,label,file);
    assets_->setCurrentIndex(0);
    statusBar()->showMessage("Layer saved to My assets",3000);
}

void MainWindow::load_asset() {
    const auto file=assets_->currentData().toString();
    if(file.isEmpty()) {statusBar()->showMessage("Save a layer to My assets first",3000); return;}
    auto result=formats::load_ogd(library_path_/file.toStdU16String());
    if(!result || result.value().root_layer_ids.size()!=1 || !result.value().validate_invariants()) {
        statusBar()->showMessage("Cannot load the selected asset",5000); return;
    }
    const auto& source=result.value();
    auto layer=source.layers.at(source.root_layer_ids.front()).snapshot();
    layer.common.id=generate_uuid_v4();
    layer.common.visible=true;
    if(source.pixel_dimensions.width<1 || source.pixel_dimensions.height<1) return;
    const double sx=double(doc_.pixel_dimensions.width)/double(source.pixel_dimensions.width);
    const double sy=double(doc_.pixel_dimensions.height)/double(source.pixel_dimensions.height);
    const double scale=std::min(sx,sy);
    layer.common.transform=layer.common.transform.compose(Transform2d::scale(scale,scale))
        .compose(Transform2d::translate((sx-scale)*double(source.pixel_dimensions.width)/2,
                                        (sy-scale)*double(source.pixel_dimensions.height)/2));
    insert_layer(std::move(layer));
}

void MainWindow::build_library() {
    setAcceptDrops(true);
    library_=new QDockWidget("Creative library",this);
    auto* scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* body=new QWidget;
    auto* layout=new QVBoxLayout(body);
    layout->setContentsMargins(14,12,14,12);
    layout->setSpacing(8);
    auto heading=[&](QString title) {
        auto* label=new QLabel(title);
        label->setObjectName("section");
        layout->addWidget(label);
    };
    heading("STARTER DESIGNS");
    for (int i=0;i<2;++i) {
        auto art=studio_art(i);
        auto* btn=new QToolButton;
        btn->setObjectName("starter");
        btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        btn->setText(i ? "Frequency   /   Music" : "Loktak   /   Travel");
        btn->setIcon(QIcon(artwork_preview(art,352)));
        btn->setIconSize({176,132});
        btn->setToolTip("Open an editable 1440 × 1080 copy");
        layout->addWidget(btn,0,Qt::AlignHCenter);
        connect(btn,&QToolButton::clicked,this,[this,i]{ start_art(i); });
    }
    heading("ELEMENTS");
    auto* elements=new QHBoxLayout;
    layout->addLayout(elements);
    for (int i=0;i<4;++i) {
        auto* button=new QPushButton(QStringList{"●","■","✦","⬢"}[i]);
        const auto name=QStringList{"Circle","Square","Spark","Hexagon"}[i];
        button->setAccessibleName(name); button->setToolTip("Insert "+name);
        button->setObjectName("element");
        elements->addWidget(button);
        connect(button,&QPushButton::clicked,this,[this,i,name]{
            double x=double(doc_.pixel_dimensions.width)/2, y=double(doc_.pixel_dimensions.height)/2;
            double r=std::min(x,y)*0.26;
            Rect2d box{x-r,y-r,2*r,2*r};
            auto path=i==0 ? tools::make_ellipse(box) : i==1 ? tools::make_rectangle(box) :
                      i==2 ? tools::make_star({x,y},r,r*0.28,4) : tools::make_regular_polygon({x,y},r,6);
            path.stroke.reset();
            path.fill=doc::FillStyle{colour(ink_),doc::FillRule::NonZero};
            doc::Layer layer;
            layer.common.name=name.toStdString(); layer.common.kind=doc::LayerKind::Vector;
            layer.vector.paths.push_back(std::move(path)); insert_layer(std::move(layer));
        });
    }
    auto* place=new QPushButton("+   Place image");
    place->setShortcut(QKeySequence("Ctrl+Shift+I"));
    place->setToolTip("Drop an image here or browse files  ·  Ctrl+Shift+I");
    connect(place,&QPushButton::clicked,this,[this]{
        place_image(QFileDialog::getOpenFileName(this,"Place image",{},"Images (*.jpg *.jpeg *.png *.bmp *.webp)"));
    });
    layout->addWidget(place);
    heading("COLOUR PALETTES");
    auto* palettes=new QComboBox;
    palettes->addItems({"Lake at dusk","After hours","Orchard","Ink and paper"});
    layout->addWidget(palettes);
    auto* row=new QHBoxLayout;
    row->setSpacing(4); layout->addLayout(row);
    for(int i=0;i<6;++i) {
        auto* swatch=new QPushButton;
        swatch->setFixedSize(28,28);
        row->addWidget(swatch);
        auto update_colour=[swatch,i](int index){
            static const unsigned colors[][6]={{0x102f37,0x336b66,0x78b4a5,0xffedc9,0xe9ad72,0xf15b38},
                {0x211841,0x9276ff,0xdfff59,0xff9379,0xfe457a,0xfff1ec},
                {0x2a3529,0x63824b,0xbbd874,0xffcc50,0xf77343,0xa32e37},
                {0x0e1015,0x31343a,0x626872,0x9da4aa,0xdce0e3,0xffffff}};
            const auto c=QColor::fromRgb(colors[index][i]).name();
            swatch->setToolTip(c); swatch->setAccessibleName(c);
            swatch->setStyleSheet("QPushButton {background:"+c+"; border:1px solid #888888; border-radius:6px;} QPushButton:hover {border:2px solid white;}");
        };
        update_colour(0);
        connect(palettes,&QComboBox::currentIndexChanged,swatch,update_colour);
        connect(swatch,&QPushButton::clicked,this,[this,swatch]{ choose_ink(QColor(swatch->toolTip())); });
    }
    auto* apply=new QPushButton("Apply to selected layer");
    connect(apply,&QPushButton::clicked,this,[this]{
        auto id=canvas_->selected_layer();
        auto* layer=id ? doc_.find_layer(*id) : nullptr;
        using Kind=doc::LayerKind;
        if (!layer || (layer->common.kind!=Kind::Text && layer->common.kind!=Kind::Fill &&
            layer->common.kind!=Kind::Vector && layer->common.kind!=Kind::Shape)) {
            statusBar()->showMessage("Choose a text, fill, shape or vector layer",4000); return;
        }
        edit_layer(*id,[this](doc::Layer& l){
            if (l.common.kind==Kind::Text) l.text.fill_color=colour(ink_);
            else if (l.common.kind==Kind::Fill) l.fill.solid_color=colour(ink_);
            else for(auto& path:l.vector.paths) {
                if(path.fill) path.fill=doc::FillStyle{colour(ink_),path.fill->rule};
                else if(path.stroke) path.stroke->color=colour(ink_);
            }
        },"Apply colour");
    });
    layout->addWidget(apply);
    heading("MY ASSETS");
    assets_=new QComboBox;
    assets_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    assets_->setPlaceholderText("Save a layer to reuse");
    refresh_assets();
    layout->addWidget(assets_);
    auto* actions=new QHBoxLayout;
    auto* save=new QPushButton("Save layer");
    auto* insert=new QPushButton("Insert");
    actions->addWidget(save); actions->addWidget(insert);
    layout->addLayout(actions);
    connect(save,&QPushButton::clicked,this,&MainWindow::save_asset);
    connect(insert,&QPushButton::clicked,this,&MainWindow::load_asset);
    layout->addStretch();
    scroll->setWidget(body);
    library_->setWidget(scroll);
    library_->setMinimumWidth(232);
    library_->setMaximumWidth(275);
    addDockWidget(Qt::LeftDockWidgetArea,library_);
    canvas_->on_add_text=[this](DocumentCoord pt){ edit_type(pt); };
    choose_ink(ink_);
}
} // namespace omega::ui

namespace omega::ui {
void MainWindow::refresh_assets(){
    auto selected=assets_->currentData();
    assets_->clear();
    const QDir folder(QString::fromStdU16String(library_path_.u16string()));
    for(const QString& file:folder.entryList({"*.ogd"},QDir::Files,QDir::Time)) {
        if(file.size()>41 && uuid_from_string(file.left(36).toStdString()))
            assets_->addItem(QFileInfo(file).completeBaseName().mid(37),file);
    }
    if(assets_->count()) assets_->setCurrentIndex(0);
    if(selected.isValid()&&assets_->findData(selected)>=0)assets_->setCurrentIndex(assets_->findData(selected));
}
}
