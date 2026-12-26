// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "studio_art.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include <QApplication>
#include <QDialog>
#include <QStatusBar>
#include "omega/formats/zip_container.hpp"
#include <QSpinBox>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QScreen>
#include <QResizeEvent>
#include <QShortcut>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFWriter.hh>

namespace omega::ui {
Workspace::Workspace(doc::Document doc,settings::SettingsStore& settings,
                     recovery::SessionRecoveryManager& recovery,std::filesystem::path library,bool recovered)
    :settings_(settings),recovery_(recovery),library_(std::move(library)) {
    setMovable(true);
    setTabsClosable(true);
    setDocumentMode(true);
    setElideMode(Qt::ElideMiddle);
    tabBar()->setExpanding(false);
    tabBar()->setStyleSheet("QTabBar {background:#151620;} QTabBar::tab {padding:7px 18px;"
        "color:#aeb5c8;background:#1e202a;border-right:1px solid #393946;}"
        "QTabBar::tab:selected {color:white;background:#303342;border-top:2px solid #ad9bff;}"
        "QTabBar::tab:hover {background:#393950;}");
    auto* plus=new QPushButton("+  New",this);
    plus->setStyleSheet("background:#423678;color:white;padding:7px 16px;border:none;");
    setCornerWidget(plus);
    connect(plus,&QPushButton::clicked,this,[this]{page(currentIndex())->new_project_dialog();});
    connect(this,&QTabWidget::tabCloseRequested,this,&Workspace::close_tab);
    connect(this,&QTabWidget::currentChanged,this,[this](int i){
        if(i>=0){setWindowTitle(page(i)->windowTitle());page(i)->refresh_assets();adapt_panels();}
    });
    auto* close=new QShortcut(QKeySequence::Close,this);
    connect(close,&QShortcut::activated,this,[this]{close_tab(currentIndex());});
    auto* full=new QShortcut(QKeySequence("F11"),this);
    connect(full,&QShortcut::activated,this,[this]{isFullScreen()?showNormal():showFullScreen();});
    add_project(std::move(doc),{},recovered);
    QTimer::singleShot(0,this,[this]{
        QSize initial(1440,940);
        if(screen() && QApplication::platformName()!="offscreen")
            initial=initial.boundedTo(screen()->availableGeometry().size()-QSize(24,60));
        resize(initial);
    });
}

MainWindow* Workspace::page(int i) const {return static_cast<MainWindow*>(widget(i));}

void Workspace::add_project(doc::Document doc,std::filesystem::path path,bool recovered) {
    for(int i=0;i<count();++i) {
        std::error_code ec;
        if(!path.empty() && (page(i)->current_path_==path ||
           std::filesystem::equivalent(page(i)->current_path_,path,ec))) {setCurrentIndex(i);return;}
        if(doc.id==page(i)->doc_.id) doc.id=generate_uuid_v4();
    }
    auto* w=new MainWindow(std::move(doc),settings_,recovery_,library_,recovered,this);
    w->setWindowFlags(Qt::Widget);
    w->current_path_=std::move(path);
    w->remember_file();
    w->launch_=[this](doc::Document next,std::filesystem::path file){add_project(std::move(next),std::move(file));};
    w->path_busy_=[this,w](const auto& file){
        for(int i=0;i<count();++i) {
            std::error_code ec;
            auto* other=page(i);
            if(other!=w && !other->current_path_.empty() &&
               (other->current_path_==file || std::filesystem::equivalent(other->current_path_,file,ec))) return true;
        }
        return false;
    };
    auto* file=w->menuBar()->actions().front()->menu();
    for(auto* action:file->actions()) if(action->text()=="E&xit") {
        disconnect(action,nullptr,w,nullptr);
        connect(action,&QAction::triggered,this,&QWidget::close);
    }
    file->addSeparator();
    file->addAction("Duplicate as new page",[this,w]{
        auto copy=w->doc_.snapshot();
        copy.id=generate_uuid_v4();
        copy.title+=" copy";
        add_project(std::move(copy),{},true);
    });
    file->addAction("New transparent master",this,[this]{
        const auto& base=page(currentIndex())->doc_;
        add_project(doc::Document::create_from_physical("Master",base.physical_size,base.dpi_x,base.dpi_y));
        page(currentIndex())->statusBar()->showMessage("Add artwork, then choose this tab as the master in Pages.",9000);
    });
    file->addAction("Open editable book…",this,&Workspace::open_book);
    file->addAction("Pages and publishing…",this,&Workspace::pages_dialog);
    w->findChild<QToolBar*>("Studio")->addAction("Pages",this,&Workspace::pages_dialog);
    w->commands_.push_back({"Pages and publishing","Book",[this]{pages_dialog();}});
    w->commands_.push_back({"Open editable book","Book",[this]{open_book();}});
    file->addAction("Save all",[this]{
        for(int i=0;i<count();++i) {
            auto* p=page(i);
            if(p->doc_.revision==p->saved_revision_)continue;
            setCurrentIndex(i);
            if(!p->on_save_ogd())return;
        }
    });
    auto update=[this,w]{
        const int i=indexOf(w);
        if(i<0)return;
        setTabText(i,w->windowTitle().section("   —   ",0,0).replace("&","&&"));
        setTabToolTip(i,w->windowTitle());
        if(i==currentIndex())setWindowTitle(w->windowTitle());
    };
    connect(w,&QWidget::windowTitleChanged,this,update);
    setCurrentIndex(addTab(w,"Untitled"));
    w->refresh_panels();
    update();
    QTimer::singleShot(0,w,[w]{
        if(w->width()<1050)w->library_->hide();
        w->resizeDocks({w->library_,w->layers_dock_},{235,300},Qt::Horizontal);
        w->resizeDocks({w->histogram_dock_,w->layers_dock_,w->props_dock_},{180,430,165},Qt::Vertical);
        w->canvas_->fit_page();
    });
}

void Workspace::resizeEvent(QResizeEvent* event){
    QTabWidget::resizeEvent(event);
    adapt_panels();
}

void Workspace::adapt_panels(){
    if(currentIndex()<0)return;
    auto* w=page(currentIndex());
    const bool compact=height()<820;
    if(w->property("compactPanels").toBool()==compact)return;
    w->setProperty("compactPanels",compact);
    if(w->persona_!=StudioPersona::Photo||w->context_->isHidden())return;
    for(auto* dock:{w->props_dock_,w->history_dock_}){
        if(compact){
            bool collapse=!dock->isHidden()&&!dock->isFloating()&&w->dockWidgetArea(dock)==Qt::RightDockWidgetArea;
            dock->setProperty("collapsedForHeight",collapse);
            if(collapse)dock->hide();
        }else if(dock->property("collapsedForHeight").toBool()){
            dock->show();
            dock->setProperty("collapsedForHeight",false);
        }
    }
    if(!compact&&!w->props_dock_->isHidden())w->props_dock_->raise();
}

void Workspace::close_tab(int i) {
    if(i<0)return;
    if(count()==1){close();return;}
    setCurrentIndex(i);
    auto* w=page(i);
    if(w->property("masterScope").isValid() && QMessageBox::question(this,"Close master",
        "Closing this tab disconnects the master from this workspace. Save the book first to keep the link. Close anyway?",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    if(!w->confirm_unsaved())return;
    (void)recovery_.end_session_clean(w->doc_.id);
    removeTab(i);
    w->deleteLater();
}
void Workspace::closeEvent(QCloseEvent* e) {
    for(int i=0;i<count();++i) {
        auto* p=page(i);
        if(p->saved_revision_==p->doc_.revision)continue;
        setCurrentIndex(i);
        if(!p->confirm_unsaved()){e->ignore();return;}
    }
    for(int i=0;i<count();++i)(void)recovery_.end_session_clean(page(i)->doc_.id);
    e->accept();
}

// Only extend an untransformed, solid, canvas-sized background rectangle.
// Never scale type, crop a photograph or invent missing edge content.
static void extend_background(doc::Document& d,const prepress::BleedMargins& bleed) {
    if(d.root_layer_ids.empty())return;
    auto& layer=d.layers.at(d.root_layer_ids.front());
    const auto& t=layer.common.transform;
    if(layer.common.kind!=doc::LayerKind::Vector||layer.vector.paths.empty()||
       t.a!=1||t.d!=1||t.b||t.c||t.tx||t.ty||layer.vector_mask||layer.raster_mask)return;
    auto& path=layer.vector.paths.front();
    auto& a=path.segments;
    if(!path.fill||path.fill->kind!=doc::PaintKind::Solid||path.stroke||a.size()!=5||
       a[0].cmd!=doc::PathCmd::MoveTo||a[4].cmd!=doc::PathCmd::Close)return;
    for(int i=1;i<=3;++i)if(a[size_t(i)].cmd!=doc::PathCmd::LineTo)return;
    const double w=double(d.pixel_dimensions.width),h=double(d.pixel_dimensions.height);
    if(a[0].x1||a[0].y1||a[1].x1!=w||a[1].y1||a[2].x1!=w||a[2].y1!=h||a[3].x1||a[3].y1!=h)return;
    a[0].x1=a[3].x1=-bleed.left_mm*d.dpi_x/25.4;
    a[1].x1=a[2].x1=w+bleed.right_mm*d.dpi_x/25.4;
    a[0].y1=a[1].y1=-bleed.top_mm*d.dpi_y/25.4;
    a[2].y1=a[3].y1=h+bleed.bottom_mm*d.dpi_y/25.4;
}

bool Workspace::publish(const QString& file,const std::vector<int>& order,int start,const QString& footer,int master,int scope,const QString& profile) {
    try {
        QPDF book;
        book.emptyPDF();
        std::map<std::string,std::vector<uint8_t>> press;
        size_t remaining=256u*1024*1024;
        int number=start;
        int position=0;
        for(int i:order) {
            auto d=compose_page(i,master,scope,++position,int(order.size()),start);
            if(start>0||!footer.isEmpty()){
                doc::Layer label;
                label.common.kind=doc::LayerKind::Text;
                QString content=footer;
                if(start>0){
                    if(!content.isEmpty())content+="    /    ";
                    content+=QString::number(number++);
                }
                label.text.text_utf8=content.toStdString();
                label.text.align=doc::TextAlign::Center;
                label.text.font_path=typo::TextShaper::find_default_system_font();
                const double w=double(d.pixel_dimensions.width),h=double(d.pixel_dimensions.height);
                double size=std::min(d.dpi_y/8.,h*.045);
                label.text.font_size_px=size;
                const auto width=object_box(d,label).w;
                if(width>.85*w)label.text.font_size_px*=.85*w/width;
                label.text.origin_x=w/2;
                label.text.origin_y=h-size;
                // Sample the area behind the footer before adding it to the proof.
                auto sample=artwork_preview(d,144).toImage();
                if(!sample.isNull()){
                    const double scale=std::min(sample.width()/w,sample.height()/h);
                    const int y=std::clamp(int((h-size*1.4)*scale),0,sample.height()-1);
                    int sum=0;
                    for(int j=-5;j<=5;++j){
                        const int x=std::clamp(int((.5+.012*j)*w*scale),0,sample.width()-1);
                        sum+=qGray(sample.pixel(x,y));
                    }
                    if(sum<11*125)label.text.fill_color={1,1,1,1};
                }
                d.root_layer_ids.push_back(label.common.id);
                d.layers.emplace(label.common.id,std::move(label));
            }
            prepress::PdfExportOptions options;
            options.standard=profile.isEmpty()?prepress::PdfStandard::Pdf16:prepress::PdfStandard::PdfX4;
            options.output_profile=profile.toStdU16String();
            if(!profile.isEmpty())extend_background(d,options.bleed);
            auto result=prepress::PdfXWriter::export_pdf_bytes(d,options);
            if(!result)return false;
            const auto& bytes=result.value().first;
            if(!profile.isEmpty()){
                if(bytes.size()>remaining||!prepress::PdfXWriter::validate_pdf_bytes(bytes).valid)return false;
                remaining-=bytes.size();
                auto key=QString("Page-%1.pdf").arg(position,3,10,QChar('0')).toStdString();
                press.emplace(key,std::move(result.value().first));
                continue;
            }
            QPDF src;
            src.setImmediateCopyFrom(true);
            src.processMemoryFile("page",reinterpret_cast<const char*>(bytes.data()),bytes.size());
            book.addPage(src.getAllPages().at(0),false);
        }
        if(!profile.isEmpty()){
            auto zip=formats::build_zip_bytes(press);
            return zip&&formats::atomic_write_file(file.toStdU16String(),zip.value()).ok();
        }
        QPDFWriter writer(book);
        writer.setMinimumPDFVersion("1.6");
        writer.setOutputMemory();
        writer.write();
        auto bytes=writer.getBufferSharedPointer();
        QSaveFile out(file);
        const auto n=qint64(bytes->getSize());
        return out.open(QIODevice::WriteOnly) && out.write(reinterpret_cast<const char*>(bytes->getBuffer()),n)==n && out.commit();
    }catch(const std::exception&){return false;}
}

bool Workspace::run_smoke_test(const std::filesystem::path& sandbox) {
    auto* first=page(0);
    first->start_art(0);
    QApplication::processEvents();
    if(count()!=2 || currentIndex()!=1)return false;
    page(1)->start_art(1);
    QApplication::processEvents();
    if(count()!=3 || first->doc_.root_layer_ids.size()!=0)return false;
    setCurrentIndex(1);
    auto name=QString::fromStdU16String((sandbox/"book.pdf").u16string());
    auto original=first->doc_.snapshot();
    first->doc_=folio_master();
    if(!book_test(QString::fromStdU16String((sandbox/"project.ogbook").u16string())))return false;
    auto samples=qEnvironmentVariable("OMEGA_SUITE_SAMPLES");
    if(!samples.isEmpty()){
        auto example=samples+"/Studio.ogbook";
        auto proof=samples+"/Studio.pdf";
        if(QFileInfo::exists(example)||QFileInfo::exists(proof)||!save_book(example,{1,2},0,"",0)||
           !publish(proof,{1,2},0,"",0))return false;
        auto profile=qEnvironmentVariable("OMEGA_PRESS_PROFILE");
        if(!profile.isEmpty()&&(QFileInfo::exists(samples+"/Press.zip")||
           !publish(samples+"/Press.zip",{1,2},0,"",0,0,profile)))return false;
        setTabText(0,"Folio master");
        QTimer::singleShot(0,this,[&]{
            if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
                auto* list=d->findChild<QListWidget*>();list->item(0)->setCheckState(Qt::Unchecked);
                d->findChild<QComboBox*>("master")->setCurrentIndex(1);
                d->grab().save(samples+"/Pages.png");d->reject();
            }
        });
        pages_dialog();
    }
    first->doc_=std::move(original);
    if(!publish(name,{0,1,2},1,"Proof"))return false;
    QFile file(name);
    if(!file.open(QIODevice::ReadOnly))return false;
    auto data=file.readAll();
    QPDF book;
    book.processMemoryFile("proof",data.data(),size_t(data.size()));
    if(book.getAllPages().size()!=3)return false;
    close_tab(2);
    setCurrentIndex(1);
    QApplication::processEvents();
    auto preview=qEnvironmentVariable("OMEGA_WORKSPACE_CAPTURE");
    if(!preview.isEmpty() && !QFileInfo::exists(preview) && !grab().save(preview))return false;
    auto compact=qEnvironmentVariable("OMEGA_COMPACT_CAPTURE");
    if(!compact.isEmpty()&&!QFileInfo::exists(compact)){
        resize(1100,760);
        auto* p=page(1);
        for(auto* action:p->findChild<QToolBar*>("Tools")->actions())
            if(action->isCheckable()&&action->data().toInt()==int(ActiveTool::Text))action->trigger();
        QApplication::processEvents();
        p->canvas_->fit_page();
        QApplication::processEvents();
        if(!grab().save(compact))return false;
    }
    close_tab(1);
    first->launch_={};
    return first->run_smoke_test(sandbox);
}
}
