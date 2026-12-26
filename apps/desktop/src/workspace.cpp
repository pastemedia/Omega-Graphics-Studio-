// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "omega/prepress/preflight.hpp"
#include "text_ink.hpp"
#include "studio_art.hpp"
#include "omega/prepress/pdf_writer.hpp"
#include <QApplication>
#include <QDialog>
#include <QToolButton>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QVBoxLayout>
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
void Workspace::welcome(){
    auto* w=page(currentIndex());
    if(!w)return;
    QDialog d(w);
    d.setWindowTitle("Welcome to Omega Graphics Studio");
    auto* layout=new QVBoxLayout(&d);
    layout->setContentsMargins(24,20,24,20);
    layout->setSpacing(12);
    auto* heading=new QLabel("What would you like to make?");
    heading->setStyleSheet("font-size:22px;font-weight:600;");
    layout->addWidget(heading);
    auto* choices=new QHBoxLayout;
    layout->addLayout(choices);
    int action=0;
    auto add=[&](QString label,int index,QPixmap image={}){
        auto* b=new QToolButton;
        b->setText(label);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize({140,104});
        b->setMinimumSize(155,145);
        b->setIcon(image);
        choices->addWidget(b);
        connect(b,&QToolButton::clicked,&d,[&,index]{action=index;d.accept();});
    };
    QPixmap blank(76,102);
    blank.fill(Qt::white);
    add("Blank design",1,blank);
    add("Browse templates",2,artwork_preview(catalogue_art(7,7,2),140));
    add("Try a sample",3,artwork_preview(studio_art(0),140));
    auto* open=new QPushButton("Open a project or book…");
    layout->addWidget(open);
    connect(open,&QPushButton::clicked,&d,[&]{action=4;d.accept();});
    auto recent=QString::fromStdString(settings_.get_preference("recent.projects")).split('\n',Qt::SkipEmptyParts);
    QString selected;
    if(!recent.isEmpty()){
        layout->addWidget(new QLabel("Recent projects"));
        auto* list=new QListWidget;
        list->setMaximumHeight(105);
        for(auto path:recent){
            auto* item=new QListWidgetItem(QFileInfo(path).fileName()+"    ·    "+QFileInfo(path).absolutePath(),list);
            item->setToolTip(path);
            item->setData(Qt::UserRole,path);
        }
        layout->addWidget(list);
        auto pick=[&](QListWidgetItem* item){selected=item->data(Qt::UserRole).toString();action=5;d.accept();};
        connect(list,&QListWidget::itemClicked,&d,pick);
        connect(list,&QListWidget::itemActivated,&d,pick);
    }
    auto* guide=new QPushButton("First design walkthrough   ·   F1");
    layout->addWidget(guide);
    connect(guide,&QPushButton::clicked,&d,[&]{action=6;d.accept();});
    auto* row=new QHBoxLayout;
    layout->addLayout(row);
    auto* show=new QCheckBox("Show at startup");
    show->setChecked(settings_.get_preference("welcome.show")!="no");
    row->addWidget(show,1);
    auto* close=new QPushButton("Go to workspace");
    row->addWidget(close);
    connect(close,&QPushButton::clicked,&d,&QDialog::reject);
    d.exec();
    (void)settings_.set_preference("welcome.show",show->isChecked()?"yes":"no");
    switch(action){
    case 1:w->new_project_dialog();break;
    case 2:w->show_catalogue();break;
    case 3:w->start_art(0);break;
    case 4:selected=QFileDialog::getOpenFileName(this,"Open project or book",{},"Omega (*.ogd *.OGD *.ogbook *.OGBOOK);;All files (*)");
        if(!selected.isEmpty())open_file(selected);
        break;
    case 5:open_file(selected);break;
    case 6:guide_first_design();break;
    }
}

void Workspace::replace_text(){
    auto* owner=page(currentIndex());
    owner->finish_typing();
    QDialog d(owner);
    d.setWindowTitle("Find and replace text");
    QVBoxLayout layout(&d);
    QLineEdit find,replacement;
    find.setPlaceholderText("Find in editable text");
    replacement.setPlaceholderText("Replace with");
    QCheckBox all("All open tabs including master pages"),exact("Match case"),whole("Whole words");
    QListWidget results;
    QDialogButtonBox buttons(QDialogButtonBox::Close);
    auto* go=buttons.addButton("Show layer",QDialogButtonBox::ActionRole);
    auto* apply=buttons.addButton("Replace all…",QDialogButtonBox::ActionRole);
    layout.addWidget(&find);layout.addWidget(&replacement);
    layout.addWidget(&all);layout.addWidget(&exact);layout.addWidget(&whole);
    layout.addWidget(&results);layout.addWidget(&buttons);
    struct Match { MainWindow* page; Uuid id; doc::TextPayload text; };
    std::vector<Match> matches;
    auto scan=[&]{
        results.clear();matches.clear();
        QTextDocument::FindFlags flags;
        if(exact.isChecked())flags|=QTextDocument::FindCaseSensitively;
        if(whole.isChecked())flags|=QTextDocument::FindWholeWords;
        for(int i=0;i<count()&&!find.text().isEmpty();++i){
            auto* w=page(i);
            if(!all.isChecked()&&w!=owner)continue;
            for(auto& [id,layer]:w->doc_.layers){
                if(layer.common.kind!=doc::LayerKind::Text||layer.common.lock_flags)continue;
                QPlainTextEdit editor;
                load_ink(editor,layer.text);
                int n=0,pos=0;
                while(true){
                    auto c=editor.document()->find(find.text(),pos,flags);
                    if(c.isNull())break;
                    c.insertText(replacement.text());
                    pos=c.position();++n;
                }
                if(!n)continue;
                auto text=layer.text;
                store_ink(editor,text);
                matches.push_back({w,id,text});
                results.addItem(QString("%1  ·  ×%2  ·  %3 → %4").arg(tabText(i)).arg(n)
                    .arg(QString::fromStdString(layer.text.text_utf8).left(52),QString::fromStdString(text.text_utf8).left(52)));
            }
        }
        if(results.count())results.setCurrentRow(0);
        go->setEnabled(results.count()>0);
        apply->setEnabled(results.count()>0&&find.text()!=replacement.text());
    };
    for(auto* box:{&all,&exact,&whole})connect(box,&QCheckBox::toggled,&d,scan);
    for(auto* input:{&find,&replacement})connect(input,&QLineEdit::textChanged,&d,scan);
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(go,&QPushButton::clicked,&d,[&]{
        auto& m=matches.at(std::size_t(results.currentRow()));
        d.accept();setCurrentWidget(m.page);m.page->canvas_->set_selected_layer(m.id);m.page->refresh_panels();
    });
    connect(apply,&QPushButton::clicked,&d,[&]{
        for(auto& m:matches)if(QString::fromStdString(m.text.text_utf8).trimmed().isEmpty()){
            QMessageBox::warning(&d,"Empty layer","This would leave an empty text layer. Use Show layer to remove it first.");return;
        }
        if(QMessageBox::question(&d,"Replace text",QString("Update %1 layers? Undo separately per layer in each tab.").arg(results.count()),
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        for(auto& m:matches)m.page->edit_layer(m.id,[&](doc::Layer& layer){layer.text=m.text;},"Replace text");
        d.accept();
    });
    scan();d.resize(590,390);d.exec();
}

void Workspace::guide_first_design(){
    QDialog d(page(currentIndex()));
    d.setWindowTitle("Your first design");
    QVBoxLayout layout(&d);
    QLineEdit search;
    search.setPlaceholderText("Search help, for example photo or PDF");
    search.setClearButtonEnabled(true);
    layout.addWidget(&search);
    QListWidget steps;
    layout.addWidget(&steps);
    auto* typingHelp=new QPushButton("Open typing lessons");
    typingHelp->hide();layout.addWidget(typingHelp);
    connect(typingHelp,&QPushButton::clicked,&d,[&]{search.clear();steps.setCurrentRow(6);});
    auto step=[&](QString title,QString text){
        auto* item=new QListWidgetItem(title,&steps);
        item->setData(Qt::UserRole,text);
    };
    step("1   Choose a template","Click Gallery and search for birthday. Choose Flyer and click Use template. To start from scratch, click New and choose a size in pixels, mm or inches.");
    step("2   Edit a headline","Select the headline and double-click it. Type your own words. Fit text shrinks long headlines. Wrap splits text across lines. Use Ctrl+Z to undo.");
    step("3   Add a photo","Drop a picture onto the page or use Place image. Select the photo and open Image assistant (Ctrl+Alt+I). Try Remove border background for a plain background. Check the edges before applying.");
    step("4   Keep your work","Use Ctrl+S to save an editable .ogd project. A dot on the tab means unsaved changes. Recovery copies update every minute while you work. They are temporary. Save before closing.");
    step("5   Share or print","Use Export PNG for a picture or Export PDF for sharing. Proof shows an image preview. Pages combines checked tabs. PDF/X requires a printer profile. Keep important words inside the print safety margin.");
    step("6   Find tools","Use Photo for pictures, Vector for shapes and Prepress for print checks. Look under Window for hidden panels. Press F1 to return to these steps.");
    step("7   Meitei Mayek · ꯃꯩꯇꯩ ꯃꯌꯦꯛ","System keyboard starts in your usual language. Try Mayek switches to phonetic typing. Type meitei mayek on the page. Alt+M uses the Mayek AI reading of the current word. Tab chooses a suggestion. Ctrl+E opens conversion, colour and fitting. Ctrl+Enter finishes. Esc cancels.");
    step("8   Bengali · বাংলা","Type aami bangla. Press Space to see what could come next. F6 changes the language. Right-click an underline for a correction. Ctrl+Enter finishes. Esc cancels.");
    step("9   Hindi · हिन्दी हिंदी","Type namaste. Paste stays literal. Select the pasted words and press Ctrl+E to convert. Ctrl+Enter finishes. Esc cancels.");
    step("10   Find and replace text · খুঁজুন खोजें","Press Ctrl+H to search editable text in open pages. Review each match before replacing. Locked text is skipped.");
    QLabel detail;
    detail.setWordWrap(true);
    detail.setMinimumHeight(95);
    layout.addWidget(&detail);
    connect(&steps,&QListWidget::currentRowChanged,&d,[&](int i){
        detail.setText(i<0?"No matches. Clear the search or try Mayek, Bengali or Hindi.":steps.item(i)->data(Qt::UserRole).toString());
    });
    connect(&search,&QLineEdit::textChanged,&d,[&](QString query){
        int first=-1;
        for(int i=0;i<steps.count();++i){
            auto* item=steps.item(i);
            item->setHidden(!(item->text()+" "+item->data(Qt::UserRole).toString()).contains(query.trimmed(),Qt::CaseInsensitive));
            if(first<0&&!item->isHidden())first=i;
        }
        typingHelp->setVisible(first<0);
        steps.setCurrentRow(first);
    });
    steps.setCurrentRow(0);
    QDialogButtonBox buttons(QDialogButtonBox::Close);
    auto* gallery=buttons.addButton("Browse templates",QDialogButtonBox::AcceptRole);
    const QStringList actions{"Browse templates","Add a headline","Place a photo","Save project","Preview export","Find tools","Try Mayek","Try Bengali","Try Hindi","Search text"};
    connect(&steps,&QListWidget::currentRowChanged,&d,[&](int i){
        gallery->setVisible(i>=0);
        gallery->setEnabled(i>=0);
        if(i>=0)gallery->setText(actions[i]);
    });
    connect(gallery,&QPushButton::clicked,&d,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    layout.addWidget(&buttons);
    d.resize(480,410);
    if(!d.exec())return;
    auto* w=page(currentIndex());
    switch(steps.currentRow()){
    case 0:w->show_catalogue();break;
    case 1:w->edit_type({90,160});break;
    case 2:w->place_image(QFileDialog::getOpenFileName(w,"Place image",{},"Pictures (*.png *.jpg *.jpeg *.webp *.bmp)"));break;
    case 3:w->on_save_ogd();break;
    case 4:w->preview_export();break;
    case 5:w->open_command_palette();break;
    case 6:case 7:case 8:
        add_project(doc::Document::create_from_physical("Untitled",{1200,800,PhysicalUnit::Pixels},144,144));
        w=page(currentIndex());
        for(auto* a:w->findChildren<QAction*>())if(a->text()=="Text"&&a->shortcut()==QKeySequence("T"))a->trigger();
        w->typing_language_->setCurrentIndex(steps.currentRow()-5);
        w->canvas_type({double(w->doc_.pixel_dimensions.width)*.12,double(w->doc_.pixel_dimensions.height)*.35},{});
        break;
    case 9:replace_text();break;
    }
}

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
    if(!w->current_path_.empty())(void)recovery_.begin_session(w->doc_,w->current_path_);
    w->remember_file();
    w->open_any_=[this](QString file){open_file(file);};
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
    for(auto* a:w->menuBar()->actions())if(a->text()=="&Edit")
        a->menu()->addAction("Find and replace text…",this,&Workspace::replace_text,QKeySequence("Ctrl+H"));
    auto* file=w->menuBar()->actions().front()->menu();
    for(auto* action:file->actions()) if(action->text()=="E&xit") {
        disconnect(action,nullptr,w,nullptr);
        connect(action,&QAction::triggered,this,&QWidget::close);
    }
    for(auto* a:w->menuBar()->actions())if(a->text()=="&Help"){
        a->menu()->addAction("First design walkthrough",this,&Workspace::guide_first_design,QKeySequence::HelpContents);
        a->menu()->addAction("Welcome and recent projects…",this,&Workspace::welcome);
    }
    file->addAction("Welcome and recent projects…",this,&Workspace::welcome);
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
    file->addAction("Save book…",this,&Workspace::pages_dialog,QKeySequence("Ctrl+Alt+S"));
    w->findChild<QToolBar*>("Studio")->addAction("Pages",this,&Workspace::pages_dialog);
    w->commands_.push_back({"Typing lessons · Mayek ꯃꯌꯦꯛ Bengali বাংলা Hindi हिन्दी हिंदी","Help",[this]{guide_first_design();}});
    w->commands_.push_back({"Find and replace text · খুঁজুন खोजें","Edit",[this]{replace_text();}});
    w->commands_.push_back({"Pages and publishing","Book",[this]{pages_dialog();}});
    w->commands_.push_back({"Open editable book","Book",[this]{open_book();}});
    file->addAction("Save all",[this]{
        for(int i=0;i<count();++i) {
            auto* p=page(i);
            if(!p->resolve_develop())return;
            p->finish_typing();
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
        if(w->width()<1050&&!w->library_->isHidden()){
            w->library_->setProperty("collapsedForWidth",true);
            w->library_->hide();
        }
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
    if(width()>=1050&&w->library_->property("collapsedForWidth").toBool()){
        w->library_->setProperty("collapsedForWidth",false);
        w->library_->show();
    }
    for(auto key:{"railBrand","railTitle","railSearch"})
        if(auto* action=w->findChild<QAction*>(key))action->setVisible(width()>=1160);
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
    removeTab(indexOf(w));
    w->deleteLater();
}
void Workspace::closeEvent(QCloseEvent* e) {
    std::vector<MainWindow*> pending;
    for(int i=0;i<count();++i)pending.push_back(page(i));
    for(auto* p:pending){
        if(!p->resolve_develop()){e->ignore();return;}
        p->finish_typing();
        if(p->saved_revision_==p->doc_.revision)continue;
        setCurrentWidget(p);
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

bool Workspace::publish(const QString& file,const std::vector<int>& order,int start,const QString& footer,int master,int scope,const QString& profile,bool* cancelled) {
    if(cancelled)*cancelled=false;
    try {
        QPDF book;
        book.emptyPDF();
        std::map<std::string,std::vector<uint8_t>> press;
        size_t remaining=256u*1024*1024;
        QStringList concerns;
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
            if(!profile.isEmpty()){
                extend_background(d,options.bleed);
                auto report=prepress::PreflightEngine::run(d);
                for(auto& finding:report.findings){
                    if(finding.severity!=prepress::PreflightSeverity::Error&&
                       finding.severity!=prepress::PreflightSeverity::Warning)continue;
                    concerns<<QString("Page %1 · ").arg(position)+QString::fromStdString(
                        finding.code+" "+finding.layer_name+" "+finding.message);
                }
            }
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
            if(!concerns.isEmpty()&&isVisible()){
                QMessageBox review(QMessageBox::Warning,"Review composed pages",
                    QString("%1 preflight findings · %2\n").arg(concerns.size()).arg(QFileInfo(profile).fileName())+
                    concerns.mid(0,4).join("\n")+"\nVerify edge coverage and the printer profile before release.",
                    QMessageBox::Cancel,this);
                review.setTextFormat(Qt::PlainText);
                review.setDetailedText(concerns.join("\n"));
                auto* proceed=review.addButton("Export candidates anyway",QMessageBox::DestructiveRole);
                review.setDefaultButton(QMessageBox::Cancel);
                review.exec();
                if(review.clickedButton()!=proceed){if(cancelled)*cancelled=true;return false;}
            }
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
    bool isolated=false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
            auto* list=d->findChild<QListWidget*>();
            isolated=list&&list->count()==3&&list->item(0)->checkState()==Qt::Unchecked&&
                list->item(1)->checkState()==Qt::Checked&&list->item(2)->checkState()==Qt::Unchecked;
            d->reject();
        }
    });
    pages_dialog();
    if(!isolated)return false;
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
                list->item(2)->setCheckState(Qt::Checked);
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
