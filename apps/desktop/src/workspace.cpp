// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "studio_art.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include <QApplication>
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
    file->addAction("Publish tabs as PDF…",[this]{
        auto fileName=QFileDialog::getSaveFileName(this,"Publish pages in tab order",{},"PDF (*.pdf)");
        if(fileName.isEmpty())return;
        const bool numbers=QMessageBox::question(this,"Page numbers","Add a page number at the foot of each page?")==QMessageBox::Yes;
        if(!publish(fileName,numbers)) QMessageBox::warning(this,"Publish","Could not write the multipage proof.");
    });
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

bool Workspace::publish(const QString& file,bool numbers) {
    try {
        QPDF book;
        book.emptyPDF();
        for(int i=0;i<count();++i) {
            auto d=page(i)->doc_.snapshot();
            if(numbers){
                doc::Layer label;
                label.common.kind=doc::LayerKind::Text;
                label.text.text_utf8=std::to_string(i+1);
                label.text.font_size_px=d.dpi_y/8.;
                label.text.origin_x=double(d.pixel_dimensions.width)/2;
                label.text.origin_y=double(d.pixel_dimensions.height)-d.dpi_y/8.;
                d.root_layer_ids.push_back(label.common.id);
                d.layers.emplace(label.common.id,std::move(label));
            }
            prepress::PdfExportOptions options;
            options.standard=prepress::PdfStandard::Pdf16;
            auto result=prepress::PdfXWriter::export_pdf_bytes(d,options);
            if(!result)return false;
            const auto& bytes=result.value().first;
            QPDF src;
            src.setImmediateCopyFrom(true);
            src.processMemoryFile("page",reinterpret_cast<const char*>(bytes.data()),bytes.size());
            book.addPage(src.getAllPages().at(0),false);
        }
        QPDFWriter writer(book);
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
    if(!publish(name,true))return false;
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
