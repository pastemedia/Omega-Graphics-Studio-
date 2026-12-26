// SPDX-License-Identifier: GPL-3.0-or-later
#include "safe_output.hpp"
#include "main_window.hpp"
#include "studio_art.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/formats/ora_format.hpp"
#include "omega/formats/psd_format.hpp"
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLibrary>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QSaveFile>
#include <QScreen>
#include <QSpinBox>
#include <QCheckBox>
#include <QPainter>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QApplication>
#include <QActionGroup>
#include <QDoubleSpinBox>
#include <QToolBar>
#include <cmath>

namespace omega::ui {
void MainWindow::open_design(doc::Document next){
    if(launch_)launch_(std::move(next),{});
    else if(confirm_unsaved())replace_document(std::move(next),{});
}
bool MainWindow::import_layered(const QString& path){
    auto load=[this](auto result){
        if(!result){QMessageBox::warning(this,"Import",QString::fromStdString(result.error().message));return false;}
        auto& src=result.value();
        if(!src.document.validate_invariants()){QMessageBox::warning(this,"Import","Invalid layer structure");return false;}
        if(!src.report.issues.empty()){
            QStringList lines;
            for(const auto& issue:src.report.issues)lines<<QString::fromStdString(issue.message);
            QMessageBox::information(this,"Import compatibility",lines.mid(0,8).join("\n"));
        }
        open_design(std::move(src.document));
        return true;
    };
    if(path.endsWith(".psd",Qt::CaseInsensitive))return load(formats::import_psd(path.toStdU16String()));
    return load(formats::import_ora(path.toStdU16String()));
}

void MainWindow::build_production(){
    build_pixels();
    auto* m=menuBar()->addMenu("Create");
    auto action=[&](QString title, std::function<void()> fn){
        commands_.push_back({title,"Create",fn});
        return m->addAction(title,fn);
    };
    action("Template gallery…",[this]{show_catalogue();})->setShortcut(QKeySequence("Ctrl+Shift+N"));
    action("Import PSD or OpenRaster…",[this]{
        auto path=QFileDialog::getOpenFileName(this,"Import a copy",{},"Layered images (*.ora *.psd)");
        if(path.isEmpty())return;
        import_layered(path);
    });
    action("Text layout…",[this]{layout_dialog();});
    action("Type echo…",[this]{type_echo();});
    action("Gradient fill…",[this]{gradient_dialog();});
    action("Draw linear gradient",[this]{draw_gradient(false);})->setShortcut(QKeySequence("Shift+G"));
    action("Draw radial gradient",[this]{draw_gradient(true);});
    m->addSeparator();
    QStringList labels={"Table grid","Carton wrap & folds","Rosette","QR code","EAN-13 barcode","Extract English text (OCR)","Text columns"};
    for(int i=0;i<labels.size();++i)action(labels[i]+"…",[this,i]{generate_layout(i);});
    m->addSeparator();
    action("Preview export…",[this]{preview_export();})->setShortcut(QKeySequence("Ctrl+Alt+E"));
    auto* bar=findChild<QToolBar*>("Studio");
    bar->addSeparator();
    bar->addAction("Gallery",this,[this]{show_catalogue();});
    bar->addAction("Proof",this,[this]{preview_export();});
}

static bool accept_dialog(QDialog& d,QFormLayout& form){
    QDialogButtonBox box(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    form.addRow(&box);
    QObject::connect(&box,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    QObject::connect(&box,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    return d.exec()==QDialog::Accepted;
}
void MainWindow::show_catalogue(){
    QDialog d(this);d.setWindowTitle("New from template");
    QFormLayout form(&d);
    QLineEdit search;search.setPlaceholderText("Search by format or title");
    QComboBox mood,style;
    mood.addItems({"Studio picks","Coastal","Electric","Coral","Marine","Forest","Mono","Terracotta","Solar","Iris","Jade"});
    style.addItems({"Studio picks","Orbit","Pulse","Mosaic","Steps","Bloom","Tiles","Organ","Tides","Hive","Horizon"});
    auto* heading=new QLabel("Template gallery");
    heading->setStyleSheet("font-size:21px;font-weight:600");
    form.addRow(heading);
    form.addRow(new QLabel("38 editable layouts · Open a set, then use Studio → Sync campaign."));
    QComboBox format;
    format.addItems({"All layouts","Campaign sets","Square","Vertical","Horizontal","Stories 9:16","Customisable"});
    format.setAccessibleName("Filter layouts");
    auto* filters=new QHBoxLayout;
    filters->addWidget(&format);filters->addWidget(&search,1);
    form.addRow(filters);
    auto* options=new QHBoxLayout;
    options->addWidget(new QLabel("Colourway"));options->addWidget(&mood,1);
    options->addWidget(new QLabel("Artwork"));options->addWidget(&style,1);
    form.addRow(options);
    QListWidget list;list.setViewMode(QListView::IconMode);list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);list.setIconSize({158,156});list.setGridSize({181,198});
    list.setMinimumSize(398,270);form.addRow(&list);
    d.resize(QSize(955,570).boundedTo(screen()->availableGeometry().size()-QSize(34,80)));
    auto design=[&](int i){
        return catalogue_art(i,mood.currentIndex()?mood.currentIndex()-1:i,
                             style.currentIndex()?style.currentIndex()-1:i%5);
    };
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    auto* create=buttons.button(QDialogButtonBox::Ok);
    create->setText("Use template");
    bool setRequested=false;
    auto* campaign=buttons.addButton("Open linked set · 3 tabs",QDialogButtonBox::ActionRole);
    campaign->setVisible(false);
    connect(campaign,&QPushButton::clicked,&d,[&]{setRequested=true;d.accept();});
    connect(&list,&QListWidget::currentRowChanged,&d,[&](int row){
        campaign->setVisible(row>=29&&bool(launch_));
        mood.setEnabled(row>=0&&row<10);style.setEnabled(row>=0&&row<10);
    });
    QLabel hint;
    search.setClearButtonEnabled(true);
    search.setPlaceholderText("Search by format, title or occasion");
    form.addRow(&hint);
    form.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    auto filter=[&]{
        list.setCurrentRow(-1);
        int results=0;
        for(int i=0;i<list.count();++i){
            auto* item=list.item(i);
            auto tags=item->text();
            const auto dimensions=item->data(Qt::UserRole).toSize();
            const int w=dimensions.width(),h=dimensions.height();
            tags+=w==h?" square 1:1":w>h?" landscape horizontal":" portrait vertical";
            if(tags.contains("Flyer",Qt::CaseInsensitive))tags+=" event promotion";
            if(tags.contains("Birthday"))tags+=" flyer invitation celebration cake";
            if(tags.contains("Cafe"))tags+=" coffee restaurant lunch price list";
            if(tags.contains("Market"))tags+=" food produce farmers sale";
            if(tags.contains("Invitation"))tags+=" wedding शादी বিবাহ";
            if(i==5)tags+=" visiting card name card contact विजिटिंग कार्ड ভিজিটিং কার্ড";
            if(i==28)tags+=" vertical 9:16 story social 1080x1920";
            if(i==1)tags+=" social instagram square post facebook 1080x1080";
            if(tags.startsWith("Poster"))tags+=" promotion event";
            if(tags.startsWith("Postcard"))tags+=" mail greeting";
            if(tags.contains("Label",Qt::CaseInsensitive))tags+=" packaging sticker";
            if(i==14)tags+=" বিয়ে বিয়ে নিমন্ত্রণ বিয়ের invitation marriage বাংলা";
            if(i==15)tags+=" हिन्दी हिंदी वार्षिक समारोह invitation";
            if(i==16)tags+=" ꯃꯩꯇꯩ ꯃꯌꯦꯛ ꯂꯥꯏꯔꯤꯛ meitei manipuri publishing";
            if(i==17)tags+=" manipur photography magazine cover travel ꯂꯣꯛꯇꯥꯛ";
            if(i==18)tags+=" manipur weaving textile sale poster";
            if(i==19)tags+=" packaging sticker food drink";
            if(i==20)tags+=" hindi bengali বইমেলা पुस्तक मेला event poster";
            if(i==21)tags+=" regional mayek meitei manipuri ꯃꯌꯦꯛ workshop";
            if(i==22)tags+=" regional bengali নববর্ষ new year festival";
            if(i==23)tags+=" regional hindi संगीत संध्या concert music";
            if(i==24)tags+=" workshop class clay craft artisan";
            if(i==25)tags+=" school science stars astronomy";
            if(i==26)tags+=" label packaging rice food";
            if(i==27)tags+=" music record concert poster";
            if(i>=29){
                tags+=" campaign set";
                if(i%3==1)tags+=" instagram 9:16";
                tags+=i<32?" sound music concert":i<35?" garden flowers nature":" film cinema";
            }
            const bool fits[]={true,i>=29,w==h,h>w,w>h,w*16==h*9,i<10};
            bool match=format.currentIndex()>=0&&fits[format.currentIndex()];
            for(auto word:search.text().simplified().split(' '))match&=tags.contains(word,Qt::CaseInsensitive);
            if(match)++results;
            item->setHidden(!match);
            if(!item->isHidden() && !list.currentItem())list.setCurrentRow(i);
        }
        create->setEnabled(list.currentRow()>=0);
        hint.setText(results?QString("%1 layout%2 · Double-click text on the canvas to edit.").arg(results).arg(results==1?"":"s"):
            QString("No layouts match. Clear search or choose All layouts."));
    };
    auto refresh=[&]{
        int current=list.currentRow();
        // The 28 fixed designs do not depend on the two style controls.
        const bool initial=list.count()==0;
        for(int i=0;i<(initial?38:10);++i){
            auto art=design(i);
            auto title=i>=10?QString::fromStdString(art.title):QString::fromStdString(art.title+" · "+art.layers.at(art.root_layer_ids[4]).text.text_utf8);
            auto* entry=initial?new QListWidgetItem(&list):list.item(i);
            entry->setText(title);
            entry->setIcon(artwork_preview(art,186));
            entry->setData(Qt::UserRole,QSize(int(art.pixel_dimensions.width),int(art.pixel_dimensions.height)));
            entry->setToolTip(QString("%1 × %2 px").arg(art.pixel_dimensions.width).arg(art.pixel_dimensions.height));
        }
        filter();
        if(current>=0&&!list.item(current)->isHidden())list.setCurrentRow(current);
    };
    connect(&format,&QComboBox::currentIndexChanged,&d,filter);
    connect(&search,&QLineEdit::textChanged,&d,filter);
    for(auto* c:{&mood,&style})connect(c,&QComboBox::currentIndexChanged,&d,refresh);
    connect(&list,&QListWidget::itemDoubleClicked,&d,&QDialog::accept);
    refresh();
    if(!d.exec()||!list.currentItem()||list.currentItem()->isHidden())return;
    const int row=list.currentRow();
    if(setRequested&&row>=29&&launch_){
        int first=29+3*((row-29)/3);
        const auto group=uuid_to_string(generate_uuid_v4());
        for(int i=first;i<first+3;++i){
            auto draft=design(i);
            draft.extra_metadata["campaignGroup"]=group;
            open_design(std::move(draft));
        }
    }else open_design(design(row));
}
static doc::ColorRgba rgb(QColor c){return {c.redF(),c.greenF(),c.blueF(),1};}
static void paint_gradient(doc::Layer& layer,const std::vector<doc::GradientStop>& stops,
                           bool radial,double degrees,double cx,double cy,double radius){
    const double angle=degrees*0.0174532925199433;
    const double x=std::cos(angle),y=std::sin(angle);
    for(auto& p:layer.vector.paths){
        auto b=tools::compute_path_bounds(p);
        if(b.w<=0||b.h<=0)continue;
        doc::FillStyle f{stops.front().color,p.fill?p.fill->rule:doc::FillRule::NonZero};
        if(radial){
            f.kind=doc::PaintKind::RadialGradient;
            f.radial_gradient=doc::RadialGradient{b.x+b.w*cx,b.y+b.h*cy,std::max(b.w,b.h)*radius,stops};
        }else{
            const double h=(std::abs(x)*b.w+std::abs(y)*b.h)/2;
            double u=b.x+b.w/2,v=b.y+b.h/2;
            f.kind=doc::PaintKind::LinearGradient;
            f.linear_gradient=doc::LinearGradient{u-x*h,v-y*h,u+x*h,v+y*h,stops};
        }
        p.fill=f;
    }
}
void MainWindow::draw_gradient(bool radial){
    auto id=canvas_->selected_layer();
    auto* l=id?doc_.find_layer(*id):nullptr;
    if(!l||canvas_->objects().size()!=1||l->common.lock_flags||!l->common.visible||
       !l->common.transform.invert()||canvas_->editing_text){
        statusBar()->showMessage("Select one visible, unlocked vector layer first",5000);return;
    }
    std::vector<doc::GradientStop> stops;
    for(const auto& p:l->vector.paths){
        if(!p.fill)continue;
        auto& fill=*p.fill;
        if(fill.linear_gradient)stops=fill.linear_gradient->stops;
        else if(fill.radial_gradient)stops=fill.radial_gradient->stops;
        if(stops.size()<2){
            auto end=rgb(ink_);
            auto c=fill.color;
            if(std::abs(end.r-c.r)+std::abs(end.g-c.g)+std::abs(end.b-c.b)<.1f)
                end=c.r+c.g+c.b>1.5f?rgb(Qt::black):rgb(Qt::white);
            stops={{0,c},{1,end}};
        }
        break;
    }
    if(stops.empty()){
        statusBar()->showMessage("Select artwork with a fill. Use Gradient fill to add one.",5000);return;
    }
    auto* tools=findChild<QToolBar*>("Tools");
    tools->actions().front()->trigger();
    canvas_->arm_gradient(radial,std::move(stops),[this](const doc::Layer& draft){
        edit_layer(draft.common.id,[&](auto& layer){layer.vector.paths=draft.vector.paths;},"Draw gradient");
    });
}

void MainWindow::gradient_dialog(){
    auto id=canvas_->selected_layer();
    auto* layer=id?doc_.find_layer(*id):nullptr;
    if(!layer||layer->common.lock_flags||layer->vector.paths.empty()){
        statusBar()->showMessage("Choose an unlocked vector shape first",5000);return;
    }
    QDialog d(this);d.setWindowTitle("Gradient fill");
    QHBoxLayout layout(&d);
    QLabel preview;preview.setFixedSize(304,304);preview.setAlignment(Qt::AlignCenter);
    layout.addWidget(&preview);
    QFormLayout form;layout.addLayout(&form);
    QComboBox mode,preset,which;
    mode.addItems({"Linear","Radial"});
    preset.addItems({"Custom","Twilight","Citrus","Fade to clear"});
    preset.setObjectName("gradientPreset");
    form.addRow("Palette",&preset);form.addRow("Geometry",&mode);
    QSpinBox angle,cx,cy,radius,opacity;
    angle.setRange(-180,180);angle.setSuffix("°");
    for(auto* box:{&cx,&cy,&radius,&opacity}){
        box->setRange(0,100);box->setSuffix("%");box->setValue(50);
    }
    radius.setRange(1,200);
    form.addRow("Angle",&angle);form.addRow("Centre X",&cx);form.addRow("Centre Y",&cy);form.addRow("Radius",&radius);
    std::vector<doc::GradientStop> stops{{0,rgb(ink_)},{1,rgb(QColor("#684ed7"))}};
    const auto& paths=layer->vector.paths;
    auto first=std::find_if(paths.begin(),paths.end(),[](const auto& p){
        return p.fill&&(p.fill->linear_gradient||p.fill->radial_gradient);
    });
    if(first==paths.end())first=std::find_if(paths.begin(),paths.end(),[](const auto& p){return p.fill.has_value();});
    const auto& path=first==paths.end()?paths.front():*first;
    if(path.fill&&path.fill->linear_gradient){
        auto& g=*path.fill->linear_gradient;
        angle.setValue(qRound(std::atan2(g.y2-g.y1,g.x2-g.x1)*57.29578));stops=g.stops;
    }else if(path.fill&&path.fill->radial_gradient){
        auto& g=*path.fill->radial_gradient;
        auto b=tools::compute_path_bounds(path);
        mode.setCurrentIndex(1);stops=g.stops;
        if(b.w>0&&b.h>0){
            cx.setValue(qRound(100*(g.cx-b.x)/b.w));cy.setValue(qRound(100*(g.cy-b.y)/b.h));
            radius.setValue(qRound(100*g.r/std::max(b.w,b.h)));
        }
    }
    if(stops.size()<2)stops={{0,rgb(ink_)},{1,rgb(Qt::white)}};
    std::stable_sort(stops.begin(),stops.end(),[](auto a,auto b){return a.offset<b.offset;});
    QLabel strip;form.addRow(&strip);
    QPushButton add("Add stop"),remove("Remove"),reverse("Reverse"),picker;
    QHBoxLayout buttons;buttons.addWidget(&add);buttons.addWidget(&remove);buttons.addWidget(&reverse);
    form.addRow(&buttons);form.addRow("Stop",&which);form.addRow("Colour",&picker);
    QDoubleSpinBox pos;pos.setSuffix("%");pos.setSingleStep(1);
    form.addRow("Position",&pos);form.addRow("Opacity",&opacity);
    QCheckBox keep("Keep existing gradient placement");
    bool existing=path.fill&&(path.fill->linear_gradient||path.fill->radial_gradient);
    keep.setChecked(existing);keep.setVisible(existing);form.addRow(&keep);
    QLabel hint;form.addRow(&hint);
    auto apply=[&](doc::Layer& target){
        if(keep.isChecked()){
            for(auto& p:target.vector.paths){
                if(!p.fill)continue;
                if(p.fill->linear_gradient)p.fill->linear_gradient->stops=stops;
                else if(p.fill->radial_gradient)p.fill->radial_gradient->stops=stops;
                else continue;
                p.fill->color=stops.front().color;
            }
            return;
        }
        paint_gradient(target,stops,mode.currentIndex()==1,angle.value(),cx.value()/100.,cy.value()/100.,radius.value()/100.);
    };
    QTimer timer;timer.setSingleShot(true);
    connect(&timer,&QTimer::timeout,&d,[&]{
        auto draft=doc_.snapshot();
        auto& target=draft.layers.at(*id);target.vector.raw_svg.clear();apply(target);
        preview.setPixmap(artwork_preview(draft,300).scaled(preview.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
    });
    int index=0;
    auto update=[&]{
        QSignalBlocker a(which),b(pos),c(opacity);
        which.clear();
        QPixmap bar(288,24);QPainter p(&bar);QLinearGradient grad(0,0,288,0);
        for(int x=0;x<288;x+=8)for(int y=0;y<24;y+=8)
            p.fillRect(x,y,8,8,((x+y)/8)%2?Qt::white:Qt::lightGray);
        for(auto s:stops){
            auto v=s.color;
            grad.setColorAt(s.offset,QColor::fromRgbF(v.r,v.g,v.b,v.a));
            which.addItem(QString("%1   ·   %2%").arg(which.count()+1).arg(s.offset*100,0,'f',2));
        }
        p.fillRect(bar.rect(),grad);p.end();strip.setPixmap(bar);
        which.setCurrentIndex(index);
        auto s=stops[index];auto v=s.color;
        auto hex=QColor::fromRgbF(v.r,v.g,v.b).name();
        picker.setText(hex);picker.setStyleSheet("border-left:32px solid "+hex+";padding:5px;");
        int last=int(stops.size())-1;
        pos.setRange(index?100*stops[index-1].offset:0,index<last?100*stops[index+1].offset:100);
        pos.setValue(100*s.offset);opacity.setValue(qRound(v.a*100));
        remove.setEnabled(last>1);add.setEnabled(last<7);
        mode.setEnabled(!keep.isChecked());
        hint.setText(keep.isChecked()?"Updates stops on existing gradients only.":"Fits each shape in this layer separately.");
        form.setRowVisible(&angle,!keep.isChecked()&&!mode.currentIndex());
        for(auto* box:{&cx,&cy,&radius})form.setRowVisible(box,!keep.isChecked()&&mode.currentIndex());
        timer.start(100);
    };
    auto changed=[&]{preset.setCurrentIndex(0);update();};
    connect(&preset,&QComboBox::activated,&d,[&](int i){
        if(!i)return;
        auto a=rgb(QColor(i==1?"#24204c":"#df4730")),b=rgb(QColor(i==1?"#9858cb":"#ffb62c")),c=rgb(QColor(i==1?"#ffac90":"#ffffaa"));
        if(i==3){a=b=c=stops[index].color;a.a=1;b.a=.5f;c.a=0;}
        stops={{0,a},{.5,b},{1,c}};index=1;update();
    });
    connect(&keep,&QCheckBox::toggled,&d,update);
    connect(&mode,&QComboBox::currentIndexChanged,&d,update);
    for(auto* box:{&angle,&cx,&cy,&radius})connect(box,&QSpinBox::valueChanged,&d,[&]{timer.start(100);});
    connect(&which,&QComboBox::currentIndexChanged,&d,[&](int i){index=i;update();});
    connect(&pos,&QDoubleSpinBox::valueChanged,&d,[&](double n){stops[index].offset=n/100;changed();});
    connect(&opacity,&QSpinBox::valueChanged,&d,[&](int n){stops[index].color.a=float(n)/100;changed();});
    connect(&picker,&QPushButton::clicked,&d,[&]{
        auto& v=stops[index].color;
        auto color=QColorDialog::getColor(QColor::fromRgbF(v.r,v.g,v.b),&d);
        if(color.isValid()){auto alpha=v.a;v=rgb(color);v.a=alpha;changed();}
    });
    connect(&add,&QPushButton::clicked,&d,[&]{
        double gap=-1;
        for(int i=1;i<int(stops.size());++i){
            double width=stops[i].offset-stops[i-1].offset;
            if(width>gap){gap=width;index=i;}
        }
        auto a=stops[index-1].color,b=stops[index].color;
        stops.insert(stops.begin()+index,doc::GradientStop{stops[index-1].offset+gap/2,
            {(a.r+b.r)/2,(a.g+b.g)/2,(a.b+b.b)/2,(a.a+b.a)/2}});
        changed();
    });
    connect(&remove,&QPushButton::clicked,&d,[&]{
        stops.erase(stops.begin()+index);index=std::min(index,int(stops.size())-1);changed();
    });
    connect(&reverse,&QPushButton::clicked,&d,[&]{
        std::reverse(stops.begin(),stops.end());for(auto& s:stops)s.offset=1-s.offset;
        index=int(stops.size())-1-index;changed();
    });
    update();
    if(accept_dialog(d,form))edit_layer(*id,apply,"Gradient");
}
void MainWindow::preview_export(){
    if(!resolve_develop())return;
    QTemporaryDir tmp;
    if(!tmp.isValid())return;
    QDialog d(this);d.setWindowTitle("Export preview");
    QFormLayout form(&d);QLabel preview,info;QComboBox fmt;fmt.addItems({"png","jpg","webp"});
    QSpinBox quality;quality.setRange(1,100);quality.setValue(90);
    form.addRow(&preview);form.addRow(&info);form.addRow("Format",&fmt);form.addRow("Quality",&quality);
    QCheckBox guides("Print guides · page edge and 5 mm safe area (preview only)");
    form.addRow(&guides);
    QCheckBox compare("Compare original (left) with encoded image (right)");
    form.addRow(&compare);
    QPixmap reference;
    QByteArray bytes;
    auto render=[&]{
        quality.setEnabled(fmt.currentIndex()!=0);
        using F=formats::ExportFormat;
        F fs[]{F::Png,F::Jpeg,F::Webp};
        QFile file(tmp.filePath("preview."+fmt.currentText()));
        auto r=formats::export_document(doc_,file.fileName().toStdU16String(),{fs[fmt.currentIndex()],quality.value()});
        bytes.clear();preview.clear();
        if(!r||!file.open(QIODevice::ReadOnly)){info.setText(r?"Cannot read preview":QString::fromStdString(r.error().message));return;}
        bytes=file.readAll();QPixmap p;
        if(p.loadFromData(bytes)){
            auto view=p.scaled(680,440,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            if(compare.isChecked()){
                if(reference.isNull()){
                    QFile source(tmp.filePath("original.png"));
                    if(formats::export_document(doc_,source.fileName().toStdU16String(),{formats::ExportFormat::Png}))
                        reference=QPixmap(source.fileName()).scaled(view.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                }
                if(!reference.isNull()){
                    QPainter split(&view);
                    split.drawPixmap(0,0,reference,0,0,view.width()/2,view.height());
                    split.setPen(QColor("#42d7ff"));
                    split.drawLine(view.width()/2,0,view.width()/2,view.height());
                }
            }
            if(guides.isChecked()){
                QPainter pen(&view);
                pen.setPen(QPen(QColor("#df488c"),2));
                pen.drawRect(view.rect().adjusted(1,1,-1,-1));
                pen.setPen(QPen(QColor("#00aaaf"),2,Qt::DashLine));
                auto x=qRound(view.width()*5.*doc_.dpi_x/(25.4*p.width()));
                auto y=qRound(view.height()*5.*doc_.dpi_y/(25.4*p.height()));
                if(2*x<view.width()&&2*y<view.height())pen.drawRect(view.rect().adjusted(x,y,-x,-y));
            }
            preview.setPixmap(view);
        }
        else preview.setText("Qt image decoder unavailable");
        info.setText(QString("%1 × %2 px    •    %3 KiB").arg(doc_.pixel_dimensions.width).arg(doc_.pixel_dimensions.height).arg(double(bytes.size())/1024.0,0,'f',1));
    };
    connect(&compare,&QCheckBox::toggled,&d,render);
    connect(&guides,&QCheckBox::toggled,&d,render);
    connect(&fmt,&QComboBox::currentIndexChanged,&d,render);
    connect(&quality,&QSpinBox::editingFinished,&d,render);render();
    if(!accept_dialog(d,form)||bytes.isEmpty())return;
    if(!check_output_text(false))return;
    auto path=choose_output(this,"Save proof","proof."+fmt.currentText(),fmt.currentText().toLower());
    if(path.isEmpty())return;
    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())QMessageBox::warning(this,"Export",out.errorString());
}

static QString ean(QString digits){
    if(digits.size()!=12)return {};
    int sum=0;
    for(int i=0;i<12;++i){
        if(digits[i]<'0'||digits[i]>'9')return {};
        sum+=digits[i].digitValue()*(i%2?3:1);
    }
    return digits+QString::number((10-sum%10)%10);
}
static QString bars(const QString& code){
    const char* patterns[]{"0001101","0011001","0010011","0111101","0100011","0110001","0101111","0111011","0110111","0001011"};
    const char* parity[]{"LLLLLL","LLGLGG","LLGGLG","LLGGGL","LGLLGG","LGGLLG","LGGGLL","LGLGLG","LGLGGL","LGGLGL"};
    QString bits="101";
    for(int i=1;i<=12;++i){
        if(i==7)bits+="01010";
        QString p=patterns[code[i].digitValue()];
        if(i>6||parity[code[0].digitValue()][i-1]=='G'){
            for(auto& ch:p)ch=ch=='0'?'1':'0';
            if(i<=6)std::reverse(p.begin(),p.end());
        }
        bits+=p;
    }
    return bits+"101";
}
void MainWindow::generate_layout(int kind){
    const double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),u=std::min(w,h);
    doc::Layer layer;
    layer.common.kind=doc::LayerKind::Vector;
    auto rect=[&](double x,double y,double width,double height,doc::ColorRgba c={}){
        auto p=tools::make_rectangle({x,y,width,height});
        p.fill=doc::FillStyle{c};p.stroke.reset();layer.vector.paths.push_back(std::move(p));
    };
    auto line=[&](double x,double y,double x2,double y2,bool fold=false){
        doc::VectorPath p;p.move_to(x,y);p.line_to(x2,y2);
        p.stroke=doc::StrokeStyle{fold?rgb(Qt::cyan):rgb(ink_),std::max(1.,u/900)};
        if(fold)p.stroke->dash_array={8,6};
        layer.vector.paths.push_back(std::move(p));
    };
    bool ok=false;
    if(kind==0||kind==6){
        auto id=canvas_->selected_layer();
        if(kind==6&&(!id||!doc_.find_layer(*id)||doc_.layers.at(*id).common.kind!=doc::LayerKind::Text)){
            statusBar()->showMessage("Select a text layer first",4500);return;
        }
        int cols=QInputDialog::getInt(this,"Layout","Columns",3,1,kind==6?12:60,1,&ok);
        if(!ok)return;
        if(kind==6){
            edit_layer(*id,[&](auto& l){
                auto& t=l.text;t.layout_mode=doc::TextLayoutMode::Frame;
                t.frame_width=std::max(1.,w*.95-t.origin_x);t.frame_height=std::max(1.,h*.95-t.origin_y);
                t.column_count=cols;t.column_gap_px=t.frame_width*.03;
            },"Set columns");return;
        }
        int rows=QInputDialog::getInt(this,"Table","Rows",6,1,100,1,&ok);
        if(!ok)return;
        layer.common.name="Table";
        for(int i=0;i<=cols;++i){double x=w*(.1+.8*i/cols);line(x,.1*h,x,.9*h);}
        for(int i=0;i<=rows;++i){double y=h*(.1+.8*i/rows);line(.1*w,y,.9*w,y);}
    }else if(kind==1){
        int depth=QInputDialog::getInt(this,"Wrap guide","Side panel as % of face width",45,10,100,1,&ok);
        if(!ok)return;
        layer.common.name="Wrap guide • cyan folds";
        double face=.88*w/(2.16+.02*depth),side=face*depth/100;
        double x=.06*w;
        for(double dx:{face,side,face,side}){x+=dx;line(x,.2*h,x,.8*h,true);}
        line(.06*w,.2*h,.94*w,.2*h);line(.06*w,.8*h,.94*w,.8*h);
        for(double edge:{.06*w,.94*w})line(edge,.2*h,edge,.8*h);
    }else if(kind==2){
        int n=QInputDialog::getInt(this,"Rosette","Points",16,3,160,1,&ok);
        if(!ok)return;
        layer.common.name="Rosette";
        doc::VectorPath p;
        for(int i=0;i<2*n;++i){
            double a=3.141592653589793*i/n,r=u*(i%2?.17:.35);
            double x=w/2+r*std::sin(a),y=h/2-r*std::cos(a);
            if(i)p.line_to(x,y);else p.move_to(x,y);
        }
        p.close();p.fill=doc::FillStyle{rgb(ink_)};layer.vector.paths.push_back(std::move(p));
    }else if(kind==3){
        auto data=QInputDialog::getText(this,"QR code","URL or text").toUtf8();
        if(data.isEmpty())return;
        struct Code{int version,width;unsigned char* data;};
        QLibrary lib("qrencode",4);
        auto encode=reinterpret_cast<Code*(*)(const char*,int,int)>(lib.resolve("QRcode_encodeString8bit"));
        auto release=reinterpret_cast<void(*)(Code*)>(lib.resolve("QRcode_free"));
        auto* code=encode&&release&&data.size()<=500?encode(data.constData(),0,1):nullptr;
        if(!code){QMessageBox::warning(this,"QR code","Requires libqrencode 4 and up to 500 UTF-8 bytes.");return;}
        layer.common.name="QR code";
        int n=code->width;
        double step=std::max(1.,std::floor(.48*u/(n+8))),size=(n+8)*step,x=(w-size)/2,y=(h-size)/2;
        rect(x,y,size,size,rgb(Qt::white));
        for(int j=0;j<n;++j)for(int i=0;i<n;){
            if(!(code->data[j*n+i]&1)){++i;continue;}
            int start=i;while(i<n&&(code->data[j*n+i]&1))++i;
            rect(x+(4+start)*step,y+(4+j)*step,(i-start)*step,step);
        }
        release(code);
    }else if(kind==4){
        auto code=ean(QInputDialog::getText(this,"EAN-13","First 12 digits"));
        if(code.isEmpty()){statusBar()->showMessage("EAN-13 requires 12 digits before the check digit",5000);return;}
        layer.common.name="EAN-13 "+code.toStdString();
        auto bits=bars(code);double step=std::max(1.,std::floor(u*.8/119)),x=(w-119*step)/2,y=(h-80*step)/2;
        rect(x,y,119*step,80*step,rgb(Qt::white));
        for(int i=0;i<95;++i)if(bits[i]=='1')rect(x+(12+i)*step,y+4*step,step,72*step);
    }else{
        QTemporaryDir temp;
        if(!temp.isValid())return;
        auto file=temp.filePath("page.png");
        if(!formats::export_document(doc_,file.toStdU16String())){statusBar()->showMessage("Could not render page",4000);return;}
        QProcess proc;
        proc.start("tesseract",{file,"stdout","-l","eng"});
        if(!proc.waitForFinished(30000)||proc.exitStatus()!=QProcess::NormalExit||proc.exitCode()){
            QMessageBox::warning(this,"OCR","Recognition failed. Install Tesseract with English language data and retry.");return;
        }
        auto text=QInputDialog::getMultiLineText(this,"Review recognition","Editable text",QString::fromUtf8(proc.readAllStandardOutput()).trimmed());
        if(text.isEmpty())return;
        layer.common.name="Recognised text";layer.common.kind=doc::LayerKind::Text;
        auto& t=layer.text;t.text_utf8=text.toStdString();t.font_path=typo::TextShaper::find_default_system_font();
        t.font_size_px=u*.026;t.origin_x=w*.05;t.origin_y=h*.1;t.fill_color=rgb(ink_);
        t.layout_mode=doc::TextLayoutMode::Frame;t.frame_width=w*.9;t.frame_height=h*.85;
    }
    insert_layer(std::move(layer));
}

bool MainWindow::pro_tests(){
    if(ean("400638133393")!="4006381333931"||bars("4006381333931").size()!=95)return false;
    QTemporaryDir tmp;
    if(!tmp.isValid())return false;
    for(int i=0;i<38;++i){
        auto art=catalogue_art(i,i%10,i%5);
        if(!art.validate_invariants()||artwork_preview(art,96).isNull())return false;
        auto dir=qEnvironmentVariable("OMEGA_EXAMPLE_DIR");
        if(!dir.isEmpty()){
            auto out=std::filesystem::path(dir.toStdU16String())/(art.title+".ogd");
            if(std::filesystem::exists(out)||!formats::save_ogd(art,out))return false;
        }
    }
    const auto samples=qEnvironmentVariable("OMEGA_TEMPLATE_PACK");
    if(!samples.isEmpty()){
        for(int i=0;i<10;++i)for(int palette=0;palette<10;++palette)for(int style=0;style<10;++style){
            auto art=catalogue_art(i,palette,style);
            auto path=samples+"/"+QString::fromStdString(art.title)+QString("-%1-%2.ogd").arg(palette+1).arg(style+1);
            if(!art.validate_invariants()||QFileInfo::exists(path)||!formats::save_ogd(art,path.toStdU16String()))return false;
        }
    }
    bool gallery=false,preview=false;
    QTimer::singleShot(0,this,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* list=d->findChild<QListWidget*>();
        if(list&&list->count()==38){
            gallery=true;
            auto out=qEnvironmentVariable("OMEGA_GALLERY_CAPTURE");
            if(!out.isEmpty()&&!QFileInfo::exists(out))gallery=d->grab().save(out);
            auto* search=d->findChild<QLineEdit*>();
            auto* use=d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            search->setText("instagram");
            gallery=gallery&&list->currentRow()==1&&list->item(0)->isHidden();
            search->setText("instagram story");
            gallery=gallery&&list->currentRow()==28;
            search->setText("visiting card");
            gallery=gallery&&list->currentRow()==5;
            search->setText("campaign seed swap story");
            gallery=gallery&&list->currentRow()==34;
            search->setText("unmatched phrase");
            gallery=gallery&&list->currentRow()<0&&!use->isEnabled();
            search->setText("বিয়ে");
            gallery=gallery&&list->currentRow()==14;
            search->setText("regional संगीत");
            gallery=gallery&&list->currentRow()==23;
            search->setText("Birthday Party");
            gallery=gallery&&list->currentRow()==10&&use->isEnabled();
            search->setText("Label");
            gallery=gallery&&list->currentRow()==6;
        }
        d->reject();
    });
    show_catalogue();
    if(!gallery)return false;
    QTimer::singleShot(0,this,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        for(auto* l:d->findChildren<QLabel*>())if(!l->pixmap().isNull())preview=true;
        d->reject();
    });
    preview_export();
    if(!preview)return false;
    auto orig=doc_.snapshot();auto selected=canvas_->selected_layer();auto rev=saved_revision_;
    auto* group=findChild<QToolBar*>("Tools")->actions().front()->actionGroup();
    if(group->actions().size()!=32)return false;
    for(auto* a:group->actions()){
        a->trigger();
        if(tool_picker_->text()!=a->text()||int(canvas_->active_tool())!=a->data().toInt())return false;
        if(canvas_->active_tool()==ActiveTool::Text){
            auto* field=context_->findChild<QDoubleSpinBox*>("typeField0");
            if(!field||!field->isEnabled())return false;
            field->setValue(44);
            if(doc_.layers.at(*selected).text.font_size_px!=44||!undo_.undo(doc_))return false;
        }
        if(canvas_->active_tool()==ActiveTool::Shape){
            auto* shapes=findChild<QComboBox*>("shapePreset");
            shapes->setCurrentIndex(4);
            if(!findChild<QSpinBox*>("shapeVertices")->isEnabled())return false;
            shapes->setCurrentIndex(0);
        }
    }
    group->actions().front()->trigger();
    layer_filter_->setText("text");
    int matches=0;
    for(int i=0;i<layers_list_->count();++i)if(!layers_list_->item(i)->isHidden())++matches;
    layer_filter_->clear();
    if(matches!=4||canvas_->selected_layer()!=selected)return false;
    for(auto& entry:commands_)if(entry.label=="Extract palette from artwork")entry.action();
    auto* sets=findChild<QComboBox*>("colourSets");
    if(sets->currentIndex()!=4||sets->currentData().toStringList().size()!=6)return false;
    sets->setCurrentIndex(0);
    arrange_selection(0);
    auto b=canvas_->bounds();
    if(std::abs(b.x+b.w/2-720)>.01||std::abs(b.y+b.h/2-540)>.01||!undo_.undo(doc_))return false;
    if(repeat_grid(20,20,10)||!repeat_grid(3,2,12)||canvas_->objects().size()!=6||
       doc_.layers.size()!=orig.layers.size()+5||!doc_.validate_invariants()||!undo_.undo(doc_)||
       doc_.layers.size()!=orig.layers.size()||!undo_.redo(doc_)||!doc_.validate_invariants()||!undo_.undo(doc_))return false;
    canvas_->set_selected_layer(selected);
    refresh_panels();
    if(qEnvironmentVariableIsSet("OMEGA_TEST_QR")){
        QTimer::singleShot(0,this,[]{
            if(auto* dlg=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
                dlg->setTextValue("Omega Graphics Studio");
                dlg->accept();
            }
        });
        generate_layout(3);
        if(doc_.layers.size()!=orig.layers.size()+1||
           doc_.layers.at(doc_.root_layer_ids.back()).vector.paths.size()<50||!undo_.undo(doc_))return false;
    }
    auto first=doc_.root_layer_ids[1],second=doc_.root_layer_ids[2];
    {
        auto box=object_box(doc_,doc_.layers.at(first));
        auto duplicate=[&](double offset){
            auto l=doc_.layers.at(first).snapshot();
            auto key=l.common.id=generate_uuid_v4();
            l.common.transform=l.common.transform.compose(Transform2d::translate(offset,0));
            insert_layer(std::move(l));return key;
        };
        auto mid=duplicate(box.w+4),last=duplicate(2*box.w+40);
        canvas_->select_objects({first,mid,last});
        if(!space_selection(false,false)||
           std::abs(object_box(doc_,doc_.layers.at(mid)).x-box.x-box.w-20)>.001)return false;
        for(int i=0;i<3;++i)if(!undo_.undo(doc_))return false;
    }
    canvas_->select_objects({first,second});
    const auto x=canvas_->bounds().x;
    canvas_->transform_objects(Transform2d::translate(10,0));
    if(std::abs(canvas_->bounds().x-x-10)>.001||!undo_.undo(doc_)||std::abs(canvas_->bounds().x-x)>.001)return false;
    group_selection(false);
    if(doc_.root_layer_ids.size()+1!=orig.root_layer_ids.size()||!doc_.validate_invariants())return false;
    group_selection(true);
    if(doc_.root_layer_ids!=orig.root_layer_ids||!doc_.validate_invariants())return false;
    pixel_action(ActiveTool::Pencil,{{20,20},{120,100}});
    if(doc_.layers.size()!=orig.layers.size()+1||!undo_.undo(doc_))return false;
    canvas_->set_selected_layer(first);
    QTimer::singleShot(0,this,[]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* presets=d->findChild<QComboBox*>("gradientPreset");
        presets->activated(3);
        for(auto* box:d->findChildren<QComboBox*>())if(box->findText("Radial")>=0)box->setCurrentIndex(1);
        d->accept();
    });
    gradient_dialog();
    auto pointer=[&](QEvent::Type event,DocumentCoord point,Qt::KeyboardModifiers mods=Qt::ShiftModifier){
        auto q=canvas_->canvas_position(point);
        QMouseEvent e(event,q,q,event==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                      event==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,mods);
        QApplication::sendEvent(canvas_,&e);
    };
    auto revision=doc_.revision;
    draw_gradient(false);
    pointer(QEvent::MouseButtonPress,{20,30});
    pointer(QEvent::MouseMove,{400,39});
    if(doc_.revision!=revision||!doc_.layers.at(first).vector.paths.front().fill->radial_gradient)return false;
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QApplication::sendEvent(canvas_,&escape);
    pointer(QEvent::MouseButtonRelease,{400,39});
    if(doc_.revision!=revision)return false;
    draw_gradient(false);
    pointer(QEvent::MouseButtonPress,{20,30});
    pointer(QEvent::MouseButtonRelease,{400,39});
    auto linear=doc_.layers.at(first).vector.paths.front().fill->linear_gradient;
    if(!linear||linear->stops.size()!=3||linear->stops.back().color.a!=0)return false;
    auto t=doc_.layers.at(first).common.transform;
    auto a=t.map_point(linear->x1,linear->y1),endpoint=t.map_point(linear->x2,linear->y2);
    if(std::abs(a.x-20)>.01||std::abs(a.y-endpoint.y)>.01||std::abs(endpoint.x-400)>.2)return false;
    QTimer::singleShot(0,this,[]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
            d->findChild<QComboBox*>("gradientPreset")->activated(1);d->accept();
        }
    });
    gradient_dialog();
    auto restyled=doc_.layers.at(first).vector.paths.front().fill->linear_gradient;
    if(!restyled||restyled->x1!=linear->x1||restyled->x2!=linear->x2||restyled->stops.back().color.a!=1||
       !undo_.undo(doc_)||!undo_.undo(doc_))return false;
    {
        auto sample=doc_.layers.at(first).snapshot();
        sample.common.id=generate_uuid_v4();
        sample.common.transform=Transform2d::scale(2,2).compose(Transform2d::translate(30,40));
        sample.vector.paths.clear();
        for(double side:{180.,100.}){
            doc::VectorPath p;
            p.move_to(0,0);p.line_to(side,0);p.line_to(side,side);p.line_to(0,side);p.close();
            p.fill=doc::FillStyle{rgb(Qt::green),doc::FillRule::NonZero};
            sample.vector.paths.push_back(p);
        }
        auto key=sample.common.id;
        insert_layer(std::move(sample));
        draw_gradient(true);
        pointer(QEvent::MouseButtonPress,{70,80},Qt::ControlModifier);
        pointer(QEvent::MouseButtonRelease,{170,80},Qt::ControlModifier);
        const auto& paths=doc_.layers.at(key).vector.paths;
        auto radial=paths.back().fill->radial_gradient;
        if(paths.front().fill->kind!=doc::PaintKind::Solid||!radial||std::abs(radial->r-50)>.01||
           std::abs(radial->cx-20)>.01||std::abs(radial->cy-20)>.01)return false;
        if(!undo_.undo(doc_)||!undo_.undo(doc_))return false;
        canvas_->set_selected_layer(first);
    }
    auto path=std::filesystem::path(tmp.path().toStdU16String())/"gradient.ogd";
    if(!formats::save_ogd(doc_,path))return false;
    auto copy=formats::load_ogd(path);
    if(!copy||!copy.value().layers.at(first).vector.paths.at(0).fill->radial_gradient)return false;
    auto& ramp=copy.value().layers.at(first).vector.paths.at(0).fill->radial_gradient->stops;
    if(ramp.size()!=3||ramp[1].color.a!=.5f||ramp.back().color.a!=0)return false;
    auto svg=tmp.filePath("test.svg");
    if(!formats::export_document(doc_,svg.toStdU16String(),{formats::ExportFormat::Svg}))return false;
    QFile proof(svg);
    if(!proof.open(QIODevice::ReadOnly))return false;
    auto xml=proof.readAll();
    if(!xml.contains("<radialGradient")||!xml.contains("stop-opacity"))return false;
    doc_=std::move(orig);undo_.reset(doc_.id);saved_revision_=rev;
    canvas_->set_selected_layer(selected);refresh_panels();return true;
}
}

namespace omega::ui {
bool MainWindow::studio_tests(){
    const auto selected=canvas_->selected_layer();
    auto saved=doc_.snapshot();
    auto rev=saved_revision_;
    auto capture=[](QDialog* dialog,const char* name){
        auto file=qEnvironmentVariable(name);
        if(!file.isEmpty()&&!QFileInfo::exists(file))dialog->grab().save(file);
    };
    auto dialog=[](){return qobject_cast<QDialog*>(QApplication::activeModalWidget());};
    QTimer::singleShot(0,this,[&]{if(auto* d=dialog())d->reject();});
    effect_dialog("posterize");
    if(doc_.revision!=saved.revision)return false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=dialog()){
            d->findChild<QDoubleSpinBox*>("shadow")->setValue(.1);
            d->findChild<QSlider*>()->setValue(40);
            QTimer::singleShot(175,d,[&,d]{capture(d,"OMEGA_EFFECT_CAPTURE");d->accept();});
        }
    });
    effect_dialog("curves");
    const auto effect=doc_.root_layer_ids.back();
    if(doc_.layers.at(effect).adjustment.filter_id!="curves")return false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=dialog()){d->findChild<QDoubleSpinBox*>("strength")->setValue(75);d->accept();}
    });
    effect_dialog("curves",effect);
    if(doc_.layers.at(effect).common.opacity!=.75f||!undo_.undo(doc_)||
       doc_.layers.at(effect).common.opacity!=1||!undo_.redo(doc_))return false;
    auto title=std::find_if(doc_.root_layer_ids.begin(),doc_.root_layer_ids.end(),
        [this](auto uid){return doc_.layers.at(uid).text.text_utf8=="LOKTAK";});
    if(title==doc_.root_layer_ids.end())return false;
    auto type=*title;
    if(doc_.layers.at(type).common.kind!=doc::LayerKind::Text)return false;
    canvas_->set_selected_layer(type);
    QTimer::singleShot(0,this,[&]{
        if(auto* d=dialog()){
            d->findChild<QComboBox*>("layoutMode")->setCurrentIndex(2);
            d->findChild<QDoubleSpinBox*>("width")->setValue(770);
            d->findChild<QDoubleSpinBox*>("rise")->setValue(-86);
            d->findChild<QDoubleSpinBox*>("offset")->setValue(12);
            QTimer::singleShot(200,d,[&,d]{capture(d,"OMEGA_TYPE_CAPTURE");d->accept();});
        }
    });
    layout_dialog();
    QTemporaryDir tmp;
    if(!tmp.isValid()||!doc_.layers.at(type).text.guide_path)return false;
    auto file=std::filesystem::path(tmp.path().toStdU16String())/"curve.ogd";
    if(!formats::save_ogd(doc_,file))return false;
    auto reopened=formats::load_ogd(file);
    if(!reopened)return false;
    const auto& text=reopened.value().layers.at(type).text;
    auto* lut=reopened.value().layers.at(effect).adjustment.parameters.find("lut");
    if(!lut||lut->as_array().size()!=256||!text.guide_path||text.path_start_offset!=12||
       text.guide_path->segments.size()!=2||text.guide_path->segments.back().x3!=770)return false;
    bool editable=false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=dialog()){
            editable=d->findChild<QComboBox*>("layoutMode")->currentIndex()==2 &&
                     d->findChild<QDoubleSpinBox*>("rise")->value()==-86;
            d->reject();
        }
    });
    layout_dialog();
    if(!editable)return false;
    auto png=tmp.filePath("layout.png");
    if(!formats::export_document(reopened.value(),png.toStdU16String())||QImage(png).size()!=QSize(1440,1080))return false;
    auto svg=tmp.filePath("layout.svg");
    if(formats::export_document(reopened.value(),svg.toStdU16String(),{formats::ExportFormat::Svg})||QFileInfo::exists(svg))return false;
    reopened.value().layers.at(effect).common.visible=false;
    if(!formats::export_document(reopened.value(),svg.toStdU16String(),{formats::ExportFormat::Svg}))return false;
    QFile proof(svg);
    if(!proof.open(QIODevice::ReadOnly)||proof.readAll().contains(">LOKTAK</text>"))return false;
    auto example=qEnvironmentVariable("OMEGA_TYPE_EXAMPLE");
    if(!example.isEmpty()&&!QFileInfo::exists(example)&&!QFile::copy(QString::fromStdU16String(file.u16string()),example))return false;
    doc_=std::move(saved);undo_.reset(doc_.id);saved_revision_=rev;
    canvas_->set_selected_layer(selected);refresh_panels();return true;
}
}
