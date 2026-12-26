// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/typography/font_fallback.hpp"
#include <QSignalBlocker>
#include "text_ink.hpp"
#include "script_input.hpp"
#include "editions.hpp"
#include "safe_output.hpp"
#include "main_window.hpp"
#include "workspace.hpp"
#include <QCheckBox>
#include <QGridLayout>
#include "studio_art.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/typography/text_layout.hpp"
#include <QDir>
#include <QDirIterator>
#include <QRawFont>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
#include "omega/prepress/preflight.hpp"
#include <QMenu>
#include <QInputDialog>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QColorDialog>
#include <map>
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
    std::optional<doc::Layer> original_;
    std::string label_;
public:
    LayerEdit(doc::Layer layer, const char* label) : alternate_(std::move(layer)),label_(label) {}
    std::string name() const override { return label_; }
    Result<void> validate(const doc::Document& d) const override {
        if (!d.find_layer(alternate_.common.id)) return Error{ErrorCode::NotFound,"Missing layer"};
        return {};
    }
    void execute(doc::Document& d) override {
        if(auto* layer=d.find_layer(alternate_.common.id)){
            if(!original_)original_=layer->snapshot();
            *layer=alternate_.snapshot();
        }
    }
    void undo(doc::Document& d) override {if(original_)d.layers.at(alternate_.common.id)=original_->snapshot();}
};

bool supported(const QString& file) {
    return QStringList{"png","jpg","jpeg","bmp","webp"}.contains(QFileInfo(file).suffix().toLower());
}
}

void Workspace::sync_campaign(){
    auto* source=page(currentIndex());
    auto group=[](const auto& d){
        auto* id=d.extra_metadata.find("campaignGroup");
        return id&&id->is_string()?id->as_string():std::string{};
    };
    const auto key=group(source->doc_);
    if(key.empty()){
        QMessageBox::information(this,"Sync campaign","Choose Campaign sets in the template gallery, then Open linked set. Open saved layouts together to resume syncing.");
        return;
    }
    const auto book=source->property("bookGroup");
    std::vector<MainWindow*> targets;
    for(int i=0;i<count();++i){
        auto* w=page(i);
        if(group(w->doc_)!=key||w->property("bookGroup")!=book)continue;
        if(!w->resolve_develop())return;
        w->finish_typing();
        targets.push_back(w);
    }
    if(targets.size()>12){
        QMessageBox::information(this,"Sync campaign","Keep up to 12 linked layouts open for preview.");return;
    }
    QDialog dialog(source);
    dialog.setWindowTitle("Sync campaign");
    QVBoxLayout body(&dialog);
    auto* title=new QLabel("Linked layouts");
    title->setStyleSheet("font-size:20px;font-weight:600");
    body.addWidget(title);
    body.addWidget(new QLabel("Copy from "+tabText(currentIndex())+" to checked layouts. Uncheck fields to keep local edits."));
    QFormLayout form;
    const char* fields[]={"headline","category","details"};
    const char* labels[]={"Headline","Category","Details"};
    auto field=[&](const doc::Layer& l){
        auto* v=l.common.extra_metadata.find("campaignField");
        if(v&&v->is_string()&&l.common.kind==doc::LayerKind::Text)
            for(int j=0;j<3;++j)if(v->as_string()==fields[j])return j;
        return -1;
    };
    QLineEdit values[3];
    QCheckBox copy[3];
    for(int j=0;j<3;++j){
        copy[j].setText(labels[j]);values[j].setAccessibleName(labels[j]);
        values[j].setObjectName(fields[j]);
        for(auto id:source->doc_.root_layer_ids){
            const auto& l=source->doc_.layers.at(id);
            if(field(l)==j)values[j].setText(QString::fromStdString(l.text.text_utf8));
        }
        copy[j].setChecked(!values[j].text().isEmpty());
        form.addRow(&copy[j],&values[j]);
    }
    QComboBox brand;
    auto kits=QJsonDocument::fromJson(QByteArray::fromStdString(settings_.get_preference("studio.brandkits"))).object();
    brand.addItem("Keep layout colours");
    brand.setToolTip("Uses kit swatches 1 for text, 2 and 3 for accents, and 6 for paper.");
    for(auto name:kits.keys()){
        auto colors=kits[name].toObject()["colors"].toArray();
        if(colors.size()==6&&std::all_of(colors.begin(),colors.end(),[](auto v){return QColor(v.toString()).isValid();}))
            brand.addItem(name,colors);
    }
    form.addRow("Brand palette",&brand);
    QCheckBox fit("Fit changed text to the page width");
    fit.setChecked(true);form.addRow(&fit);
    body.addLayout(&form);
    QScrollArea scroll;
    scroll.setWidgetResizable(true);scroll.setMinimumSize(600,240);
    auto* panel=new QWidget;
    auto* grid=new QGridLayout(panel);
    scroll.setWidget(panel);body.addWidget(&scroll);
    std::vector<QCheckBox*> enabled;
    std::vector<QLabel*> pictures;
    for(auto* w:targets){
        int n=int(enabled.size());
        auto* check=new QCheckBox(tabText(indexOf(w)));
        check->setChecked(true);
        auto* preview=new QLabel;
        preview->setAlignment(Qt::AlignCenter);preview->setFixedSize(176,170);
        grid->addWidget(preview,2*(n/3),n%3,Qt::AlignCenter);
        grid->addWidget(check,2*(n/3)+1,n%3);
        enabled.push_back(check);pictures.push_back(preview);
    }
    QLabel status;
    status.setWordWrap(true);status.setTextFormat(Qt::PlainText);
    body.addWidget(&status);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    auto* apply=buttons.button(QDialogButtonBox::Ok);
    body.addWidget(&buttons);
    std::vector<std::vector<doc::Layer>> changes(targets.size());
    auto refresh=[&]{
        int affected=0,skipped=0,fitted=0;
        bool invalid=false;
        const auto palette=brand.currentData().toJsonArray();
        for(size_t i=0;i<targets.size();++i){
            auto draft=targets[i]->doc_.snapshot();
            changes[i].clear();
            if(enabled[i]->isChecked())for(auto id:draft.root_layer_ids){
                auto& l=draft.layers.at(id);
                if(l.common.lock_flags!=doc::LockNone||!l.common.visible){++skipped;continue;}
                int j=field(l);
                bool changed=false;
                if(j>=0){
                    auto& text=l.text;
                    if(copy[j].isChecked()&&text.text_utf8!=values[j].text().toStdString()){
                        if(values[j].text().trimmed().isEmpty()){invalid=true;continue;}
                        text.text_utf8=values[j].text().toStdString();
                        text.inks.clear();changed=true;
                        auto b=object_box(draft,l);
                        const double width=double(draft.pixel_dimensions.width);
                        const double available=width*.94-b.x;
                        if(fit.isChecked()&&b.w>available&&available>0){
                            text.font_size_px=std::max(std::min(text.font_size_px,24.),
                                text.font_size_px*available*.98/b.w);
                            b=object_box(draft,l);++fitted;
                        }
                        if(b.w<=0||b.x<0||b.y<0||b.x+b.w>width||
                           b.y+b.h>double(draft.pixel_dimensions.height))invalid=true;
                    }
                    if(!palette.isEmpty()){
                        text.fill_color=colour(QColor(palette[0].toString()));
                        text.inks.clear();changed=true;
                    }
                }else if(!palette.isEmpty()&&l.common.kind==doc::LayerKind::Vector){
                    auto* roles=l.common.extra_metadata.find("campaignPaint");
                    if(!roles||!roles->is_string())continue;
                    const auto& map=roles->as_string();
                    if(map.size()!=l.vector.paths.size()){++skipped;continue;}
                    for(size_t k=0;k<map.size();++k){
                        auto& fill=l.vector.paths[k].fill;
                        if(!fill||map[k]<'0'||map[k]>'5')continue;
                        fill->color=colour(QColor(palette[map[k]-'0'].toString()));changed=true;
                    }
                    if(changed)l.vector.raw_svg.clear();
                }
                if(changed)changes[i].push_back(l.snapshot());
            }
            if(!changes[i].empty())++affected;
            pictures[i]->setPixmap(artwork_preview(draft,200).scaled(176,170,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        }
        apply->setEnabled(!invalid&&affected>0);
        apply->setText(QString("Update %1 layouts").arg(affected));
        status.setText(invalid?"Text is empty or outside a page. Shorten it, enable fitting or uncheck the affected layout.":
            QString("%1 resized · %2 skipped · Replaced text uses a single ink. Check contrast. Undo once per layout.").arg(fitted).arg(skipped));
    };
    QTimer debounce;
    debounce.setSingleShot(true);
    auto schedule=[&]{apply->setEnabled(false);debounce.start(120);};
    connect(&debounce,&QTimer::timeout,&dialog,refresh);
    for(int j=0;j<3;++j){
        connect(&values[j],&QLineEdit::textChanged,&dialog,schedule);
        connect(&copy[j],&QCheckBox::toggled,&dialog,schedule);
    }
    for(auto* c:enabled)connect(c,&QCheckBox::toggled,&dialog,schedule);
    connect(&fit,&QCheckBox::toggled,&dialog,schedule);
    connect(&brand,&QComboBox::currentIndexChanged,&dialog,schedule);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        for(size_t i=0;i<targets.size();++i){
            if(changes[i].empty())continue;
            auto* w=targets[i];
            std::vector<std::unique_ptr<cmd::ICommand>> steps;
            for(auto& l:changes[i])steps.push_back(std::make_unique<LayerEdit>(std::move(l),"Sync campaign"));
            auto r=w->dispatcher_.dispatch(w->doc_,std::make_unique<cmd::TransactionCommand>("Sync campaign",std::move(steps)),false);
            if(!r){
                QMessageBox::warning(&dialog,"Sync stopped","Could not update "+tabText(indexOf(w))+". Check earlier tabs and undo separately if needed.");
                dialog.reject();return;
            }
            w->refresh_panels();w->canvas_->update();
        }
        dialog.accept();
    });
    refresh();dialog.exec();
}

void MainWindow::build_type_panels(){
    char_dock_=new QDockWidget("Character",this);
    para_dock_=new QDockWidget("Paragraph",this);
    auto make=[this](QDockWidget* dock){
        auto* body=new QWidget;
        dock->setWidget(body);addDockWidget(Qt::RightDockWidgetArea,dock);
        auto* form=new QFormLayout(body);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        return form;
    };
    auto* chars=make(char_dock_);
    auto* para=make(para_dock_);
    auto* heading=new QLabel;
    heading->setTextFormat(Qt::PlainText);heading->setWordWrap(true);
    chars->addRow(heading);
    auto* styles=new QComboBox;styles->setObjectName("namedTextStyles");
    styles->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    styles->setAccessibleName("Saved text styles");
    styles->setPlaceholderText("No saved styles yet");
    chars->addRow(styles);
    auto* apply=new QPushButton("Apply style");apply->setObjectName("applyTextStyle");
    auto* remove=new QPushButton("Delete…");
    auto* actions=new QHBoxLayout;actions->addWidget(apply);actions->addWidget(remove);chars->addRow(actions);
    auto number=[](QFormLayout* form,QString label,double low,double high,double step){
        auto* spin=new QDoubleSpinBox;
        spin->setRange(low,high);spin->setSingleStep(step);spin->setKeyboardTracking(false);
        spin->setAccessibleName(label);form->addRow(label,spin);return spin;
    };
    auto* size=number(chars,"Size · px",1,4096,1);size->setObjectName("characterSize");
    auto* tracking=number(chars,"Tracking · em",-.5,2,.01);
    auto* leading=number(chars,"Leading",.1,10,.05);
    auto* save=new QPushButton("Save selected style…");save->setObjectName("saveTextStyle");
    chars->addRow(save);
    auto* outline=new QPushButton("Outline selected text");outline->setObjectName("outlineSelected");
    chars->addRow(outline);
    auto* info=new QLabel("Styles preserve the font, text and colours. Columns apply to frames only.");
    info->setWordWrap(true);chars->addRow(info);
    auto* align=new QComboBox;align->addItems({"Left","Centre","Right","Justify"});
    auto* columns=new QSpinBox;columns->setRange(1,6);columns->setKeyboardTracking(false);
    para->addRow("Alignment",align);para->addRow("Columns",columns);
    auto* gap=number(para,"Gap · px",0,200,1);
    auto* layout=new QPushButton("Text layout…");para->addRow(layout);
    connect(layout,&QPushButton::clicked,this,[this]{layout_dialog();});
    auto* note=new QLabel("Select a text frame to change the column count and gap.");
    note->setWordWrap(true);para->addRow(note);
    auto selected=[this]{
        std::vector<Uuid> ids;
        if(canvas_->editing_text)return ids;
        for(auto id:canvas_->objects()){
            const auto* l=doc_.find_layer(id);
            if(!l||l->common.lock_flags||l->common.kind!=doc::LayerKind::Text)return std::vector<Uuid>{};
            ids.push_back(id);
        }
        return ids;
    };
    refresh_type_=[=,this]{
        auto ids=selected();
        bool single=ids.size()==1;
        auto* l=single?doc_.find_layer(ids.front()):nullptr;
        bool frame=l&&l->text.layout_mode==doc::TextLayoutMode::Frame;
        heading->setText(ids.empty()?"Select unlocked text":single?"Selected text":QString("%1 text layers").arg(ids.size()));
        apply->setEnabled(!ids.empty()&&styles->count()>0);
        apply->setText(ids.size()>1?QString("Apply to %1").arg(ids.size()):"Apply style");
        remove->setEnabled(styles->count()>0);
        for(auto* field:{size,tracking,leading})field->setEnabled(single);
        save->setEnabled(single);layout->setEnabled(single);align->setEnabled(single);
        columns->setEnabled(frame);gap->setEnabled(frame);
        outline->setEnabled(l&&l->common.visible&&l->common.opacity>0&&!l->common.clipping_base_id&&!l->raster_mask&&!l->vector_mask);
        if(!l)return;
        auto& t=l->text;
        QSignalBlocker a(size),b(tracking),c(leading),d(align),e(columns),f(gap);
        size->setValue(t.font_size_px);tracking->setValue(t.tracking_em);leading->setValue(t.leading_multiplier);
        align->setCurrentIndex(int(t.align));columns->setValue(t.column_count);gap->setValue(t.column_gap_px);
    };
    auto reload=[this,styles](QString name){
        styles->clear();
        for(auto& n:settings_.list_text_styles())styles->addItem(QString::fromStdString(n));
        if(styles->count())styles->setCurrentIndex(0);
        int index=styles->findText(name);if(index>=0)styles->setCurrentIndex(index);
        refresh_type_();
    };
    reload({});
    connect(char_dock_,&QDockWidget::visibilityChanged,this,[=](bool visible){if(visible)reload(styles->currentText());});
    auto field=[this,selected](auto member,auto value){
        auto ids=selected();if(ids.size()!=1)return;
        const auto& t=doc_.layers.at(ids.front()).text;
        if(t.*member==value)return;
        edit_layer(ids.front(),[=](auto& l){l.text.*member=value;},"Edit typography");
    };
    using Text=doc::TextPayload;
    connect(size,&QDoubleSpinBox::valueChanged,this,[=](double v){field(&Text::font_size_px,v);});
    connect(tracking,&QDoubleSpinBox::valueChanged,this,[=](double v){field(&Text::tracking_em,v);});
    connect(leading,&QDoubleSpinBox::valueChanged,this,[=](double v){field(&Text::leading_multiplier,v);});
    connect(gap,&QDoubleSpinBox::valueChanged,this,[=](double v){field(&Text::column_gap_px,v);});
    connect(columns,&QSpinBox::valueChanged,this,[=](int v){field(&Text::column_count,v);});
    connect(align,&QComboBox::activated,this,[=](int v){field(&Text::align,doc::TextAlign(v));});
    connect(save,&QPushButton::clicked,this,[=,this]{
        auto ids=selected();if(ids.size()!=1)return;
        auto name=QInputDialog::getText(this,"Save text style","Name on this computer").trimmed();
        if(name.isEmpty())return;
        if(settings_.load_text_style(name.toStdString())&&QMessageBox::question(this,"Replace style",
           "Replace “"+name+"”?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        const auto& t=doc_.layers.at(ids.front()).text;
        typo::TextStylePreset p;p.name=name.toStdString();
        p.character.font_size_px=t.font_size_px;p.character.tracking_em=t.tracking_em;
        p.character.leading_multiplier=t.leading_multiplier;p.paragraph.align=t.align;
        p.paragraph.column_count=t.column_count;p.paragraph.column_gap_px=t.column_gap_px;
        if(settings_.save_text_style(p.name,p.to_json().dump()))reload(name);
        else statusBar()->showMessage("Could not save the text style",5000);
    });
    connect(remove,&QPushButton::clicked,this,[=,this]{
        auto name=styles->currentText();
        if(QMessageBox::question(this,"Delete style","Delete “"+name+"” from this computer?",
           QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(settings_.delete_text_style(name.toStdString()))reload({});
        else statusBar()->showMessage("Could not delete the text style",5000);
    });
    connect(apply,&QPushButton::clicked,this,[=,this]{
        auto ids=selected();if(ids.empty())return;
        auto saved=settings_.load_text_style(styles->currentText().toStdString());
        if(!saved){reload({});statusBar()->showMessage("Style unavailable. List refreshed.",5000);return;}
        auto json=JsonValue::parse(*saved);
        if(!json){statusBar()->showMessage("Cannot read this text style",5000);return;}
        auto result=typo::TextStylePreset::from_json(json.value());if(!result)return;
        const auto& p=result.value();
        std::vector<std::unique_ptr<cmd::ICommand>> steps;
        for(auto id:ids){
            auto layer=doc_.layers.at(id).snapshot();auto& t=layer.text;
            t.font_size_px=p.character.font_size_px;t.tracking_em=p.character.tracking_em;
            t.leading_multiplier=p.character.leading_multiplier;t.align=p.paragraph.align;
            if(t.layout_mode==doc::TextLayoutMode::Frame){
                t.column_count=p.paragraph.column_count;t.column_gap_px=p.paragraph.column_gap_px;
            }
            steps.push_back(std::make_unique<LayerEdit>(std::move(layer),"Apply text style"));
        }
        auto applied=dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Apply text style",std::move(steps)),false);
        if(!applied)statusBar()->showMessage(QString::fromStdString(applied.error().message),5000);
        refresh_panels();canvas_->update();
    });
    connect(outline,&QPushButton::clicked,this,[=,this]{
        auto ids=selected();if(ids.size()!=1)return;
        typo::TextShaper shaper;
        auto result=typo::TextLayoutEngine::convert_text_layer_to_outlines(doc_,dispatcher_,ids.front(),shaper,
            typo::FontFallbackChain::system_default(),true);
        if(!result){statusBar()->showMessage(QString::fromStdString(result.error().message),5000);return;}
        canvas_->set_selected_layer(result.value());refresh_panels();canvas_->update();
    });
}

void MainWindow::type_echo(){
    auto id=canvas_->selected_layer();
    auto* src=id?doc_.find_layer(*id):nullptr;
    const auto& roots=doc_.root_layer_ids;
    auto it=id?std::find(roots.begin(),roots.end(),*id):roots.end();
    if(!src||it==roots.end()||src->common.kind!=doc::LayerKind::Text||
       !src->common.visible||src->common.lock_flags||src->common.clipping_base_id){
        statusBar()->showMessage("Choose visible, unlocked, ungrouped text without clipping",5000);return;
    }
    const auto at=it-roots.begin();
    QDialog d(this);d.setWindowTitle("Type echo");
    QFormLayout form(&d);QLabel preview;preview.setFixedSize(320,224);preview.setAlignment(Qt::AlignCenter);
    form.addRow(&preview);
    QComboBox style;style.addItems({"Shadow","Extrusion","Split colour"});form.addRow("Effect",&style);
    QSpinBox dx,dy;
    for(auto* b:{&dx,&dy}){b->setRange(-500,500);b->setSuffix(" px");b->setValue(std::clamp(qRound(src->text.font_size_px*.06),2,20));}
    form.addRow("Offset X",&dx);form.addRow("Offset Y",&dy);
    QColor ink("#6252c4"),accent("#eb604a");QPushButton primary,second;
    form.addRow("Ink",&primary);form.addRow("Accent",&second);
    auto copies=[&]{
        std::vector<doc::Layer> layers;
        int count=style.currentIndex()==2?2:style.currentIndex()==1?
            std::clamp(std::max(std::abs(dx.value()),std::abs(dy.value())),1,16):1;
        for(int i=count;i>0;--i){
            bool other=style.currentIndex()==2&&i==2;
            double t=style.currentIndex()==2?(other?-1.:1.):double(i)/count;
            auto layer=src->snapshot();
            auto& c=layer.common;
            c.id=generate_uuid_v4();c.name="Echo "+std::to_string(i)+" · "+c.name;
            c.extra_metadata=JsonValue::make_object();
            c.transform=c.transform.compose(Transform2d::translate(t*dx.value(),t*dy.value()));
            layer.text.inks.clear();layer.text.fill_color=colour(other?accent:ink);
            layers.push_back(std::move(layer));
        }
        return layers;
    };
    QTimer timer;timer.setSingleShot(true);
    connect(&timer,&QTimer::timeout,&d,[&]{
        auto draft=doc_.snapshot();auto index=at;
        for(auto& layer:copies()){
            draft.root_layer_ids.insert(draft.root_layer_ids.begin()+index++,layer.common.id);
            draft.layers.emplace(layer.common.id,std::move(layer));
        }
        preview.setPixmap(artwork_preview(draft,314).scaled(preview.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
    });
    auto update=[&]{
        form.setRowVisible(&second,style.currentIndex()==2);
        primary.setText(ink.name());second.setText(accent.name());
        for(auto* b:{&primary,&second})b->setStyleSheet("border-left:36px solid "+b->text()+";padding:5px;");
        timer.start(100);
    };
    for(auto* b:{&primary,&second})connect(b,&QPushButton::clicked,&d,[&,b]{
        auto& target=b==&primary?ink:accent;
        auto c=QColorDialog::getColor(target,&d);if(c.isValid()){target=c;update();}
    });
    connect(&style,&QComboBox::currentIndexChanged,&d,update);
    for(auto* b:{&dx,&dy})connect(b,&QSpinBox::valueChanged,&d,update);
    form.addRow(new QLabel("Creates independent editable text layers."));
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    update();if(d.exec()!=QDialog::Accepted)return;
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    auto index=at;
    for(auto& layer:copies()){
        auto key=layer.common.id;
        steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(layer)));
        steps.push_back(std::make_unique<cmd::ReorderLayerCommand>(key,index++));
    }
    auto result=dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Type echo",std::move(steps)),false);
    if(!result)statusBar()->showMessage(QString::fromStdString(result.error().message),5000);
    refresh_panels();canvas_->update();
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
                            const char* label,bool backup) {
    const auto* active = doc_.find_layer(id);
    if (!active) return;
    auto next = active->snapshot();
    next.vector.raw_svg.clear();
    change(next);
    std::unique_ptr<cmd::ICommand> command=std::make_unique<LayerEdit>(std::move(next),label);
    if(backup){
        auto source=active->snapshot();
        source.common.id=generate_uuid_v4();
        source.common.name+=" · Original";
        source.common.visible=false;
        source.common.clipping_base_id.reset();
        std::vector<std::unique_ptr<cmd::ICommand>> steps;
        steps.push_back(std::move(command));
        steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(source)));
        command=std::make_unique<cmd::TransactionCommand>(label,std::move(steps));
    }
    auto result = dispatcher_.dispatch(doc_,std::move(command),false);
    if (!result) statusBar()->showMessage(QString::fromStdString(result.error().message),5000);
    refresh_panels();
    canvas_->update();
}

void MainWindow::edit_type(DocumentCoord point, std::optional<Uuid> existing,int layout) {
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
    QHBoxLayout textLayout(&dlg);
    QFormLayout form;
    textLayout.addLayout(&form);
    QLabel preview;
    preview.setFixedSize(226,296);
    preview.setAlignment(Qt::AlignCenter);
    preview.setAccessibleName("Live page preview");
    QVBoxLayout previewPanel;
    textLayout.addLayout(&previewPanel);
    previewPanel.addWidget(&preview);
    QFormLayout paragraph;
    previewPanel.addLayout(&paragraph);
    QDoubleSpinBox leading;
    leading.setRange(.1,10);leading.setSingleStep(.05);
    leading.setValue(text.leading_multiplier);
    paragraph.addRow("Leading",&leading);
    QComboBox alignment;
    alignment.addItems({"Left","Centre","Right","Justify"});
    alignment.setCurrentIndex(int(text.align));
    paragraph.addRow("Alignment",&alignment);
    QPushButton balance("Balance headline");
    balance.setToolTip("Split a single headline at a space to make two lines of similar width.");
    previewPanel.addWidget(&balance);
    previewPanel.addStretch();
    QPlainTextEdit content; load_ink(content,text);
    // The page preview carries the artwork colours. Keep the editing surface
    // readable in either theme without modifying the stored character runs.
    content.setStyleSheet("QPlainTextEdit {background:#222532; color:#f6f7ff; font-size:18px; padding:6px;}");
    auto readable=[&content]{
        QTextEdit::ExtraSelection overlay;
        overlay.cursor=QTextCursor(content.document());
        overlay.cursor.select(QTextCursor::Document);
        overlay.format.setForeground(QColor("#f6f7ff"));
        content.setExtraSelections({overlay});
    };
    connect(&content,&QPlainTextEdit::textChanged,&content,readable);
    readable();
    content.setPlaceholderText("Type your message");
    content.setMinimumSize(365,120);
    QDoubleSpinBox size, spacing;
    size.setRange(1,4096); size.setSuffix(" px"); size.setValue(text.font_size_px);
    spacing.setRange(-0.5,2); spacing.setSingleStep(0.02); spacing.setValue(text.tracking_em);
    auto allowBalance=[&]{
        const auto title=content.toPlainText();
        bool space=false;
        for(int i=1;i+1<title.size()&&!space;++i)
            space=title[i]==' '&&!title[i-1].isSpace()&&!title[i+1].isSpace();
        balance.setEnabled(title.size()<=256&&!title.contains('\n')&&space&&title.count(' ')<=40);
    };
    connect(&content,&QPlainTextEdit::textChanged,&dlg,allowBalance);
    allowBalance();
    connect(&balance,&QPushButton::clicked,&dlg,[&]{
        auto title=content.toPlainText();
        doc::Layer probe;
        probe.common.kind=doc::LayerKind::Text;
        probe.text=text;
        probe.text.layout_mode=doc::TextLayoutMode::Point;
        probe.text.font_size_px=size.value();
        probe.text.tracking_em=spacing.value();
        auto width=[&](QString part){
            probe.text.text_utf8=part.trimmed().toStdString();
            return object_box(doc_,probe).w;
        };
        int split=-1;
        double best=0;
        for(int i=1;i+1<title.size();++i){
            if(title[i]!=' '||title[i-1].isSpace()||title[i+1].isSpace())continue;
            double delta=std::abs(width(title.left(i))-width(title.mid(i+1)));
            if(split<0||delta<best){best=delta;split=i;}
        }
        if(split<0)return;
        auto cursor=content.textCursor();
        cursor.setPosition(split);
        cursor.setPosition(split+1,QTextCursor::KeepAnchor);
        cursor.insertBlock();
        content.setTextCursor(cursor);
        content.setFocus();
    });
    QComboBox families;
    families.setMaximumWidth(350);
    auto addFont=[&](const QString& path){
        QRawFont face(path,18);
        if(!face.isValid())return;
        families.addItem(face.familyName()+" · "+face.styleName(),path);
        QFont sample(face.familyName());
        sample.setStyleName(face.styleName());
        families.setItemData(families.count()-1,sample,Qt::FontRole);
    };
    addFont(QString::fromStdString(text.font_path));
    for(const auto& root:QStandardPaths::standardLocations(QStandardPaths::FontsLocation)){
        QDirIterator it(root,{"*.ttf","*.otf"},QDir::Files,QDirIterator::Subdirectories);
        while(it.hasNext()){
            auto path=it.next();
            if(families.findData(path)<0)addFont(path);
        }
    }
    auto selectFont=[&](int row){
        if(row<0)return;
        text.font_path=families.itemData(row).toString().toStdString();
        content.setFont(qvariant_cast<QFont>(families.itemData(row,Qt::FontRole)));
    };
    selectFont(families.currentIndex());
    connect(&families,&QComboBox::activated,&dlg,selectFont);
    QPushButton font("Browse font files…");
    connect(&font,&QPushButton::clicked,&dlg,[&]{
        auto path=QFileDialog::getOpenFileName(&dlg,"Select font",{},"Font files (*.ttf *.otf)");
        if(path.isEmpty())return;
        if(families.findData(path)<0)addFont(path);
        auto row=families.findData(path);
        if(row<0){QMessageBox::warning(&dlg,"Font","Choose a readable font file.");return;}
        families.setCurrentIndex(row);
        selectFont(row);
    });
    content.setParent(&dlg);
    content.setAccessibleName("Layer text");
    form.addRow(script_input(content));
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
            leading.setValue(style.character.leading_multiplier);
            alignment.setCurrentIndex(int(style.paragraph.align));
            text.column_count=style.paragraph.column_count;
            text.column_gap_px=style.paragraph.column_gap_px;
        });
    }
    form.addRow("Font",&families);form.addRow(&font);
    form.addRow("Requested size",&size); form.addRow("Letter spacing (em)",&spacing);
    QComboBox fit;
    fit.addItems({"Fit text to page","Wrap in a frame","Keep size and position","Fit to print safe area"});
    if(text.layout_mode!=doc::TextLayoutMode::Point)fit.setCurrentIndex(2);
    if(layout>=0&&text.layout_mode!=doc::TextLayoutMode::OnPath)fit.setCurrentIndex(layout);
    if(text.layout_mode==doc::TextLayoutMode::OnPath)fit.setEnabled(false);
    QLabel feedback;
    feedback.setWordWrap(true);feedback.setMaximumWidth(390);
    form.addRow("Long text",&fit);
    form.addRow(&feedback);
    auto world=original?original->common.transform:Transform2d{};
    if(existing){
        auto child=*existing;
        for(size_t n=0;n<doc_.layers.size();++n){
            auto parent=std::find_if(doc_.layers.begin(),doc_.layers.end(),[&](const auto& pair){
                auto& ids=pair.second.group.child_ids;
                return pair.second.common.kind==doc::LayerKind::Group&&std::find(ids.begin(),ids.end(),child)!=ids.end();
            });
            if(parent==doc_.layers.end())break;
            child=parent->first;
            world=world.compose(parent->second.common.transform);
        }
    }
    auto prepare=[&]{
        auto candidate=text;
        store_ink(content,candidate);
        candidate.tracking_em=spacing.value();
        candidate.leading_multiplier=leading.value();
        candidate.align=static_cast<decltype(candidate.align)>(alignment.currentIndex());
        candidate.font_size_px=size.value();
        if(fit.currentIndex()==1&&text.layout_mode==doc::TextLayoutMode::Point){
            candidate.layout_mode=doc::TextLayoutMode::Frame;
            auto inverse=world.invert();
            auto page=Rect2d{0,0,double(doc_.pixel_dimensions.width),double(doc_.pixel_dimensions.height)};
            if(inverse)page=inverse->map_rect(page);
            candidate.frame_width=std::max(1.,page.right()-text.origin_x-.05*page.w);
            candidate.frame_height=std::max(1.,page.bottom()-text.origin_y-.05*page.h);
        }
        auto inspect=[&]{
            prepress::PreflightReport report;
            prepress::PreflightEngine::check_text(report,doc_,candidate,world,"");
            return report;
        };
        auto report=inspect();
        const bool safe=fit.currentIndex()==3;
        auto exceeds=[&](const auto& findings){
            return findings.has_code("TEXT_TRIM")||findings.has_code("TEXT_OVERFLOW")||
                   (safe&&findings.has_code("TEXT_SAFE"));
        };
        if((safe||fit.currentIndex()==0)&&exceeds(report)){
            double lo=1,hi=size.value();
            for(int step=0;step<12&&hi-lo>.05;++step){
                candidate.font_size_px=(lo+hi)/2;
                auto test=inspect();
                if(exceeds(test))hi=candidate.font_size_px;
                else lo=candidate.font_size_px;
            }
            const double fitted=std::max(1.,std::floor(lo*.98));
            // Keep a useful size if the anchor itself sits in the safety margin.
            for(double fraction:{1.,.97,.94,.91,.88}){
                candidate.font_size_px=std::max(1.,std::floor(fitted*fraction));
                report=inspect();
                if(!report.has_code("TEXT_SAFE"))break;
            }
            if(safe&&exceeds(report)){
                candidate.font_size_px=size.value();
                report=inspect();
            }else if(report.has_code("TEXT_SAFE")){
                candidate.font_size_px=fitted;
                report=inspect();
            }
        }
        if(safe&&exceeds(report))feedback.setText("Move the text anchor inward to fit the safe area.");
        else feedback.setText(QString("Applied size %1 px · ").arg(candidate.font_size_px)+
            (report.findings.empty()?"Within page edges":QString::fromStdString(report.findings.front().message)));
        auto draft=doc_.snapshot();
        auto id=existing.value_or(generate_uuid_v4());
        if(!existing){
            doc::Layer added;
            added.common.kind=doc::LayerKind::Text;
            added.common.id=id;
            draft.layers.emplace(id,std::move(added));
            draft.root_layer_ids.push_back(id);
        }
        auto& layer=draft.layers.at(id);
        layer.text=candidate;
        auto warning=layout_conflict(draft,id);
        auto thumb=artwork_preview(draft,226);
        preview.setPixmap(thumb.scaled(226,296,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        if(!warning.isEmpty())feedback.setText(feedback.text()+"\n"+warning);
        auto bounds=object_box(draft,layer);
        layer.common.visible=false;
        auto background=artwork_preview(draft,226).toImage();
        auto luminance=[](QColor c){
            auto channel=[](double n){return n<=.04045?n/12.92:std::pow((n+.055)/1.055,2.4);};
            return .2126*channel(c.redF())+.7152*channel(c.greenF())+.0722*channel(c.blueF());
        };
        const auto& ink=candidate.fill_color;
        double fg=luminance(QColor::fromRgbF(ink.r,ink.g,ink.b));
        double scale=std::min(background.width()/double(draft.pixel_dimensions.width),
                              background.height()/double(draft.pixel_dimensions.height));
        int low=0;
        for(int i=0;i<15;++i)for(int j=0;j<7;++j){
            int x=int(scale*(bounds.x+bounds.w*(i+.5)/15));
            int y=int(scale*(bounds.y+bounds.h*(j+.5)/7));
            if(!background.valid(x,y))continue;
            auto color=background.pixelColor(x,y);
            if(color.alpha()<200)continue;
            auto bg=luminance(color);
            if((std::max(fg,bg)+.05)/(std::min(fg,bg)+.05)<3)++low;
        }
        if(low>=5)feedback.setText(feedback.text()+"\nLow contrast in part of this area. Try a different ink.");
        return candidate;
    };
    QTimer debounce;
    debounce.setSingleShot(true);
    connect(&debounce,&QTimer::timeout,&dlg,[&]{prepare();});
    auto changed=[&]{debounce.start(160);};
    connect(&content,&QPlainTextEdit::textChanged,&dlg,changed);
    connect(&fit,&QComboBox::currentIndexChanged,&dlg,changed);
    connect(&size,&QDoubleSpinBox::valueChanged,&dlg,changed);
    connect(&spacing,&QDoubleSpinBox::valueChanged,&dlg,changed);
    connect(&leading,&QDoubleSpinBox::valueChanged,&dlg,changed);
    connect(&alignment,&QComboBox::currentIndexChanged,&dlg,changed);
    connect(&font,&QPushButton::clicked,&dlg,changed);
    connect(&families,&QComboBox::activated,&dlg,changed);
    prepare();
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if (!dlg.exec() || content.toPlainText().trimmed().isEmpty()) return;
    text=prepare();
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
    l.common.extra_metadata["placed_width"]=double(image.width());
    l.common.extra_metadata["placed_height"]=double(image.height());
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
    QComboBox unit;
    unit.addItems({"Pixels","Millimetres","Inches"});
    QDoubleSpinBox width_px,height_px;
    QSpinBox dpi;
    dpi.setRange(1,2400);
    auto factor=[&](int i){return i==0?1.:i==1?dpi.value()/25.4:double(dpi.value());};
    int previous=0;
    auto changeUnits=[&](int i){
        for(auto* field:{&width_px,&height_px}){
            QSignalBlocker guard(field);
            double value=field->value()*factor(previous)/factor(i);
            field->setDecimals(i==0?0:4);
            field->setRange(1/factor(i),20000/factor(i));
            field->setValue(value);
        }
        previous=i;
    };
    connect(&unit,&QComboBox::currentIndexChanged,&dialog,changeUnits);
    auto choose=[&](int index) {
        constexpr int sizes[][3]={{210,297,300},{297,420,300},{90,50,300},
                                  {1080,1080,96},{1080,1920,96},{1920,1080,96}};
        if(index<0||index>=6)return;
        dpi.setValue(sizes[index][2]);
        unit.setCurrentIndex(index<3?1:0);
        changeUnits(unit.currentIndex());
        width_px.setValue(sizes[index][0]);
        height_px.setValue(sizes[index][1]);
        preset.setCurrentIndex(index);
    };
    choose(0);
    connect(&preset,&QComboBox::activated,&dialog,choose);
    for(auto* entry:{&width_px,&height_px})
        connect(entry,&QDoubleSpinBox::valueChanged,&dialog,[&]{preset.setCurrentIndex(6);});
    connect(&dpi,&QSpinBox::valueChanged,&dialog,[&]{preset.setCurrentIndex(6);});
    form.addRow("Name",&title); form.addRow("Format",&preset);
    form.addRow("Units",&unit);
    form.addRow("Width",&width_px); form.addRow("Height",&height_px);
    form.addRow("Resolution (dpi)",&dpi);
    QLabel pixels;
    auto dimensions=[&]{
        double f=factor(unit.currentIndex());
        return QSize(qRound(width_px.value()*f),qRound(height_px.value()*f));
    };
    auto describe=[&]{
        auto dims=dimensions();
        pixels.setText(QString("%1 × %2 pixels · 300 dpi is common for print").arg(dims.width()).arg(dims.height()));
    };
    for(auto* field:{&width_px,&height_px})connect(field,&QDoubleSpinBox::valueChanged,&dialog,describe);
    connect(&unit,&QComboBox::currentIndexChanged,&dialog,describe);
    connect(&dpi,&QSpinBox::valueChanged,&dialog,describe);
    describe();
    form.addRow(&pixels);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText("Create");
    form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        auto dims=dimensions();
        if(dims.isEmpty()||dims.width()>20000||dims.height()>20000){
            QMessageBox::warning(&dialog,"Size","Choose 1 to 20,000 pixels per side. Adjust size or resolution.");
            return;
        }
        dialog.accept();
    });
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(!dialog.exec()) return;
    auto name=title.text().trimmed();
    open_design(doc::Document::create_from_physical(name.isEmpty()?"Untitled":name.toStdString(),
        {width_px.value(),height_px.value(),unit.currentIndex()==1?PhysicalUnit::Millimeters:unit.currentIndex()==2?PhysicalUnit::Inches:PhysicalUnit::Pixels},dpi.value(),dpi.value()));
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
    layer.common.extra_metadata["libraryAsset"]=file.toStdString();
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

namespace {
QStringList sample_palette(const doc::Document& doc){
    auto pix=artwork_preview(doc,180).toImage();
    std::map<unsigned,int> counts;
    for(int y=0;y<pix.height();++y)for(int x=0;x<pix.width();++x){
        auto c=pix.pixelColor(x,y);
        if(c.alpha()>=128)++counts[c.rgb()&0xf8f8f8];
    }
    QStringList result;
    while(result.size()<6&&!counts.empty()){
        double best=-1;
        unsigned pick=0;
        for(auto [value,n]:counts){
            auto c=QColor::fromRgb(value);
            int distance=3*255*255;
            for(const auto& hex:result){
                QColor prev(hex);
                auto sq=[](int a){return a*a;};
                distance=std::min(distance,sq(c.red()-prev.red())+sq(c.green()-prev.green())+sq(c.blue()-prev.blue()));
            }
            double score=double(n)*distance;
            if(score>best){best=score;pick=value;}
        }
        result<<QColor::fromRgb(pick).name();
        counts.erase(pick);
    }
    if(!result.empty())while(result.size()<6)result<<result.front();
    return result;
}
QJsonObject read_palettes(settings::SettingsStore& settings){
    return QJsonDocument::fromJson(QByteArray::fromStdString(settings.get_preference("studio.palettes"))).object();
}
void load_saved(QComboBox* list,settings::SettingsStore& settings){
    auto selected=list->currentText();
    auto saved=read_palettes(settings);
    QSignalBlocker block(list);
    while(list->count()>305)list->removeItem(305);
    for(auto key:saved.keys()){
        QStringList colors;
        for(auto val:saved.value(key).toArray())if(QColor(val.toString()).isValid())colors<<val.toString();
        if(colors.size()==6)list->addItem(key,colors);
    }
    list->setCurrentIndex(std::max(0,list->findText(selected)));
}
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
    heading("EDITABLE SAMPLES");
    auto* starters=new QHBoxLayout;starters->setSpacing(7);layout->addLayout(starters);
    for (int i=0;i<2;++i) {
        auto art=studio_art(i);
        auto* btn=new QToolButton;
        btn->setObjectName("starter");
        btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        btn->setText(i ? "Frequency" : "Loktak");
        btn->setIcon(QIcon(artwork_preview(art,352)));
        btn->setIconSize({78,59});
        btn->setToolTip("Open an editable 1440 × 1080 copy");
        starters->addWidget(btn,1);
        connect(btn,&QToolButton::clicked,this,[this,i]{ start_art(i); });
    }
    auto* gallery=new QPushButton("Template gallery");
    gallery->setObjectName("primary");layout->addWidget(gallery);
    connect(gallery,&QPushButton::clicked,this,&MainWindow::show_catalogue);
    heading("STUDIO");
    auto* quick=new QGridLayout;layout->addLayout(quick);
    auto shortcut=[&](int row,int col,QString name,QString hint,auto slot){
        auto* button=new QPushButton(name);button->setToolTip(hint);
        quick->addWidget(button,row,col);connect(button,&QPushButton::clicked,this,slot);
    };
    shortcut(0,0,"Type pairs","Insert a headline, caption and accent",&MainWindow::type_pairs);
    shortcut(0,1,"Brand kits","Palette, logo and text styles",&MainWindow::brand_kits);
    shortcut(1,0,"Bézier","Select a vector to adjust its control points",&MainWindow::bezier_lab);
    shortcut(1,1,"Image lab","Select a raster to refine its mask or colour",&MainWindow::image_lab);
    heading("ELEMENTS");
    auto* browse=new QPushButton("Browse vector families…");
    connect(browse,&QPushButton::clicked,this,&MainWindow::asset_browser);
    layout->addWidget(browse);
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
    place->setToolTip("Drop an image here or browse files  ·  Ctrl+Shift+I");
    connect(place,&QPushButton::clicked,this,[this]{findChild<QAction*>("placeImage")->trigger();});
    layout->addWidget(place);
    heading("COLOUR PALETTES");
    auto* palettes=new QComboBox;
    palettes->setObjectName("colourSets");
    palettes->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    palettes->addItem("Lake at dusk",QStringList{"#102f37","#336b66","#78b4a5","#ffedc9","#e9ad72","#f15b38"});
    palettes->addItem("After hours",QStringList{"#211841","#9276ff","#dfff59","#ff9379","#fe457a","#fff1ec"});
    palettes->addItem("Orchard",QStringList{"#2a3529","#63824b","#bbd874","#ffcc50","#f77343","#a32e37"});
    palettes->addItem("Ink and paper",QStringList{"#0e1015","#31343a","#626872","#9da4aa","#dce0e3","#ffffff"});
    palettes->addItem("Custom",palettes->itemData(0));
    for(int i=0;i<300;++i)palettes->addItem(editionName(i),editionPalette(i));
    palettes->setMaxVisibleItems(14);
    load_saved(palettes,settings_);
    auto* paletteRow=new QHBoxLayout;
    auto* more=new QToolButton;
    more->setText("•••");more->setToolTip("Extract or save a palette");
    more->setAccessibleName("Palette options");
    more->setPopupMode(QToolButton::InstantPopup);
    auto* menu=new QMenu(more);more->setMenu(menu);
    paletteRow->addWidget(palettes,1);paletteRow->addWidget(more);layout->addLayout(paletteRow);
    auto* row=new QHBoxLayout;
    row->setSpacing(4);layout->addLayout(row);
    auto custom=[palettes](QStringList colors){
        palettes->setItemData(4,colors);
        palettes->setCurrentIndex(4);
        // Updating item data alone does not notify the swatches.
        emit palettes->currentIndexChanged(4);
    };
    auto extract=[this,custom]{
        auto colors=sample_palette(doc_);
        if(colors.empty()){statusBar()->showMessage("Add visible artwork before sampling",4500);return;}
        custom(colors);
        statusBar()->showMessage("Sampled visible colours   ·   Right-click any swatch to edit",4500);
    };
    menu->addAction("Extract from artwork",extract);
    commands_.push_back({"Extract palette from artwork","Colour",extract});
    menu->addAction("Save palette as…",[this,palettes]{
        auto name=QInputDialog::getText(this,"Save palette","Name").trimmed().left(40);
        if(name.isEmpty())return;
        auto saved=read_palettes(settings_);
        if(palettes->findText(name)>=0||saved.contains(name)){
            statusBar()->showMessage("Choose a new palette name",4500);return;
        }
        saved[name]=QJsonArray::fromStringList(palettes->currentData().toStringList());
        if(!settings_.set_preference("studio.palettes",QJsonDocument(saved).toJson(QJsonDocument::Compact).toStdString())){
            statusBar()->showMessage("Could not save palette",4500);return;
        }
        load_saved(palettes,settings_);
        palettes->setCurrentText(name);
    });
    for(int i=0;i<6;++i){
        auto* swatch=new QPushButton;
        swatch->setFixedSize(28,28);
        row->addWidget(swatch);
        auto update_colour=[swatch,i,palettes]{
            auto c=palettes->currentData().toStringList().value(i);
            swatch->setProperty("hex",c);
            swatch->setToolTip(c+"   ·   Right-click to edit");swatch->setAccessibleName(c);
            swatch->setStyleSheet("QPushButton {background:"+c+"; border:1px solid #888888; border-radius:6px;} QPushButton:hover {border:2px solid white;}");
        };
        update_colour();
        connect(palettes,&QComboBox::currentIndexChanged,swatch,update_colour);
        connect(swatch,&QPushButton::clicked,this,[this,swatch]{choose_ink(QColor(swatch->property("hex").toString()));});
        swatch->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(swatch,&QPushButton::customContextMenuRequested,this,[this,custom,i,palettes]{
            auto colors=palettes->currentData().toStringList();
            auto c=QColorDialog::getColor(QColor(colors[i]),this,"Edit swatch");
            if(c.isValid()){colors[i]=c.name();custom(colors);choose_ink(c);}
        });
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
    auto* linked=new QPushButton("Refresh linked layer");
    linked->setToolTip("Select an inserted asset to reload its library artwork and keep its position.");
    auto* publish=new QPushButton("Update library artwork…");
    layout->addWidget(linked);
    layout->addWidget(publish);
    auto* refreshAll=new QPushButton("Refresh matching copies…");
    layout->addWidget(refreshAll);
    auto transfer=[this](bool write,bool all=false){
        auto id=canvas_->selected_layer();
        auto* layer=id?doc_.find_layer(*id):nullptr;
        auto* ref=layer?layer->common.extra_metadata.find("libraryAsset"):nullptr;
        if(!layer||!ref||!ref->is_string()||layer->common.lock_flags){
            statusBar()->showMessage("Select an unlocked layer inserted from My assets.",6000);return;
        }
        auto name=QString::fromStdString(ref->as_string());
        refresh_assets();
        if(assets_->findData(name)<0||QFileInfo(name).fileName()!=name){
            statusBar()->showMessage("The linked asset is unavailable on this computer.",6000);return;
        }
        const auto path=library_path_/name.toStdU16String();
        if(QFileInfo(QString::fromStdU16String(path.u16string())).isSymLink())return;
        auto loaded=formats::load_ogd(path);
        if(!loaded||loaded.value().root_layer_ids.size()!=1||loaded.value().layers.size()!=1){
            statusBar()->showMessage("Cannot read the linked artwork.",6000);return;
        }
        auto& asset=loaded.value();
        auto& stored=asset.layers.at(asset.root_layer_ids.front());
        auto replace=[](auto& target,const auto& source){
            auto common=target.common;
            target=source.snapshot();
            target.common.id=common.id;
            target.common.transform=common.transform;
            target.common.visible=common.visible;
            target.common.clipping_base_id=common.clipping_base_id;
        };
        if(all){
            std::vector<std::unique_ptr<cmd::ICommand>> steps;
            for(auto key:doc_.root_layer_ids){
                auto& current=doc_.layers.at(key);
                auto* link=current.common.extra_metadata.find("libraryAsset");
                if(current.common.lock_flags||!link||!link->is_string()||link->as_string()!=ref->as_string())continue;
                auto next=current.snapshot();
                replace(next,stored);next.common.extra_metadata["libraryAsset"]=name.toStdString();
                steps.push_back(std::make_unique<LayerEdit>(std::move(next),"Refresh linked artwork"));
            }
            if(steps.empty())return;
            if(QMessageBox::question(this,"Refresh matching copies",
                QString("Replace local edits on %1 unlocked top-level copies on this page?").arg(steps.size()),
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
            auto result=dispatcher_.dispatch(doc_,std::make_unique<cmd::TransactionCommand>("Refresh linked artwork",std::move(steps)),false);
            if(!result)statusBar()->showMessage(QString::fromStdString(result.error().message),5000);
            refresh_panels();canvas_->update();
        }else if(write){
            if(QMessageBox::question(this,"Update library artwork",
                "Replace the saved artwork for "+assets_->itemText(assets_->findData(name))+"? Other documents can refresh this link.",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
            replace(stored,*layer);
            statusBar()->showMessage(formats::save_ogd(asset,path)?"Updated library artwork":"Could not update asset",5000);
        }else{
            edit_layer(*id,[&](auto& target){
                replace(target,stored);
                target.common.extra_metadata["libraryAsset"]=name.toStdString();
            },"Refresh linked layer");
        }
    };
    connect(refreshAll,&QPushButton::clicked,this,[transfer]{transfer(false,true);});
    connect(linked,&QPushButton::clicked,this,[transfer]{transfer(false);});
    connect(publish,&QPushButton::clicked,this,[transfer]{transfer(true);});
    layout->addStretch();
    scroll->setWidget(body);
    library_->setWidget(scroll);
    library_->setMinimumWidth(232);
    library_->setMaximumWidth(275);
    addDockWidget(Qt::LeftDockWidgetArea,library_);
    canvas_->on_add_text=[this](DocumentCoord pt,std::optional<Uuid> hit){ canvas_type(pt,hit); };
    choose_ink(ink_);
}
} // namespace omega::ui

namespace omega::ui {
void MainWindow::refresh_assets(){
    if(auto* sets=findChild<QComboBox*>("colourSets"))load_saved(sets,settings_);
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
