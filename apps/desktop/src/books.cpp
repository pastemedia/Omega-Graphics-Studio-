// SPDX-License-Identifier: GPL-3.0-or-later
#include "project_home.hpp"
#include <QTimer>
#include <QApplication>
#include "omega/color/color_manager.hpp"
#include "safe_output.hpp"
#include "output_guard.hpp"
#include "text_ink.hpp"
#include "workspace.hpp"
#include "omega/prepress/preflight.hpp"
#include <QPlainTextEdit>
#include <QSaveFile>
#include "studio_art.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/zip_container.hpp"
#include <QDialog>
#include <QTabBar>
#include <QLockFile>
#include <QCryptographicHash>
#include <QComboBox>
#include <QInputDialog>
#include <QStandardItemModel>
#include <QSignalBlocker>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QStatusBar>

namespace omega::ui {
namespace {
constexpr int max_pages=50;
constexpr size_t max_book=256u*1024*1024;
std::string entry(int index){return "pages/"+std::to_string(index)+".ogd";}
struct Book {
    std::vector<doc::Document> pages;
    int start=0;
    int scope=-1;
    bool paired=false;
    QString footer;
};
QByteArray book_digest(const QString& file){
    QFile f(file);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!f.open(QIODevice::ReadOnly)||!hash.addData(&f))return {};
    return hash.result();
}
std::optional<Book> read_book(const QString& file){
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)||f.size()<=0||f.size()>qint64(max_book))return {};
    auto bytes=f.readAll();
    auto zip=formats::extract_zip_bytes({reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())},
        {max_pages+3,max_book,max_book});
    if(!zip)return {};
    const auto& entries=zip.value();
    if(!entries.contains("book.json"))return {};
    const auto& raw=entries.at("book.json");
    if(raw.size()>4096)return {};
    auto meta=QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(raw.data()),qsizetype(raw.size()))).object();
    int count=meta["count"].toInt();
    Book book;
    int version=meta["version"].toInt();
    if(count<1||count>max_pages)return {};
    if(version==2||version==3){
        book.scope=meta["masterScope"].toInt(-1);
        if(book.scope<0||book.scope>3)return {};
        book.paired=version==3;
        if(book.paired&&book.scope==0)return {};
        count+=book.paired?2:1;
    }else if(version!=1)return {};
    if(entries.size()!=size_t(count+1))return {};
    book.footer=meta["footer"].toString().left(80);
    book.start=std::clamp(meta["start"].toInt(),0,9999);
    QTemporaryDir dir;
    if(!dir.isValid())return {};
    auto path=std::filesystem::path(dir.filePath("page.ogd").toStdU16String());
    for(int i=0;i<count;++i){
        auto it=entries.find(entry(i));
        if(it==entries.end()||!formats::atomic_write_file(path,it->second))return {};
        auto page=formats::load_ogd(path);
        if(!page||!page.value().validate_invariants())return {};
        book.pages.push_back(std::move(page.value()));
    }
    return book;
}
}

// RC3 generated fixed rows. Match its template geometry as well as names so
// ordinary artwork with a layer called Page is left alone.
QString Workspace::refresh_contents(doc::Document& out,const std::vector<int>& order,int start) const {
    std::vector<doc::Layer*> labels,numbers;
    bool generated=false;
    for(auto id:out.root_layer_ids){
        auto& l=out.layers.at(id);
        if(l.common.kind!=doc::LayerKind::Text)continue;
        if(l.common.name=="Title"&&l.text.text_utf8=="Contents"&&l.text.origin_y==526)generated=true;
        if(l.common.name=="Section"&&l.text.origin_x==180)labels.push_back(&l);
        if(l.common.name=="Page"&&l.text.origin_x==2140)numbers.push_back(&l);
    }
    if(!generated&&!out.extra_metadata.find("omegaContents"))return {};
    if(labels.empty()||labels.size()!=numbers.size())return "Check the generated Contents rows or rebuild the publication.";
    out.extra_metadata["omegaContents"]="1";
    size_t row=0;
    int folio=std::max(start,1);
    for(int i:order){
        const auto& source=page(i)->doc_;
        for(auto id:source.root_layer_ids){
            const auto& l=source.layers.at(id);
            if(l.common.name!="Section heading"||!l.common.visible||!l.common.extra_metadata.find("storyId"))continue;
            if(row>=labels.size())return "More headings than Contents rows. Rebuild the publication or exclude Contents.";
            labels[row]->text.text_utf8=l.text.text_utf8;
            numbers[row]->text.text_utf8=std::to_string(folio);
            ++row;
        }
        ++folio;
    }
    for(size_t i=0;i<labels.size();++i){
        labels[i]->common.visible=numbers[i]->common.visible=i<row;
        if(i>=row){labels[i]->text.text_utf8.clear();numbers[i]->text.text_utf8.clear();}
    }
    return row?QString{}:QString("Contents has no included section headings. Include a section or exclude Contents.");
}

// Build an isolated publication snapshot. A duplicated page may share every
// original layer ID with the master, so remap the entire master graph first.
doc::Document Workspace::compose_page(int index,int master,int scope,int position,int total,int start,int alternate,const std::vector<int>& order) const {
    auto out=page(index)->doc_.snapshot();
    if(!order.empty())refresh_contents(out,order,start);
    if((scope==1 && position==1) ||
       (scope==2 && position%2==0) || (scope==3 && position%2==1))master=alternate;
    if(master<0||index==master)return out;
    const auto& original=page(master)->doc_;
    std::optional<doc::Document> converted;
    const auto target=color::ColorManager::profile_from_name(out.icc_profile_name);
    if(color::ColorManager::profile_from_name(original.icc_profile_name)!=target){
        converted.emplace(original.snapshot());
        (void)color::ColorManager::convert_profile(*converted,target);
    }
    const auto& source=converted?*converted:original;
    const auto [mw,mh]=source.pixel_dimensions;
    const auto [w,h]=out.pixel_dimensions;
    const double scale=std::min(double(w)/double(mw),double(h)/double(mh));
    auto fit=Transform2d::scale(scale,scale).compose(
        Transform2d::translate((double(w)-double(mw)*scale)/2,(double(h)-double(mh)*scale)/2));
    std::unordered_map<Uuid,Uuid,UuidHash> ids;
    for(const auto& entry:source.layers)ids.emplace(entry.first,generate_uuid_v4());
    for(const auto& [id,layer]:source.layers){
        auto copy=layer.snapshot();
        copy.common.id=ids.at(id);
        for(auto& child:copy.group.child_ids)child=ids.at(child);
        if(auto& clip=copy.common.clipping_base_id;clip)clip=ids.at(*clip);
        if(copy.common.kind==doc::LayerKind::Text){
            if(copy.text.text_utf8.find("{")!=std::string::npos){
                QPlainTextEdit editor;
                load_ink(editor,copy.text);
                auto replace=[&](QString key,QString value){
                    while(true){
                        auto c=editor.document()->find(key,0,QTextDocument::FindCaseSensitively);
                        if(c.isNull())break;
                        c.insertText(value);
                    }
                };
                replace("{page}",QString::number(std::max(1,start)+position-1));
                replace("{pages}",QString::number(total));
                replace("{folio}",QString::number(std::max(1,start)+position-1).rightJustified(2,'0'));
                replace("{side}",position%2?"Recto":"Verso");
                // Substitute the title last. A title can itself contain token text.
                auto cursor=editor.document()->find("{title}",0,QTextDocument::FindCaseSensitively);
                while(!cursor.isNull()){
                    cursor.insertText(QString::fromStdString(out.title));
                    cursor=editor.document()->find("{title}",cursor.position(),QTextDocument::FindCaseSensitively);
                }
                store_ink(editor,copy.text);
            }
        }
        out.layers.emplace(ids.at(id),std::move(copy));
    }
    for(const auto& root:source.root_layer_ids){
        auto& t=out.layers.at(ids.at(root)).common.transform;
        t=t.compose(fit);
        out.root_layer_ids.push_back(ids.at(root));
    }
    return out;
}

bool Workspace::save_book(const QString& file,const std::vector<int>& order,int start,const QString& footer,int master,int scope,int alternate){
    if(order.empty()||order.size()>max_pages)return false;
    std::vector<const doc::Document*> docs;
    std::vector<doc::Document> refreshed;
    refreshed.reserve(order.size());
    for(int i:order){
        if(i<0||i>=count()||i==master||i==alternate)return false;
        const auto& source=page(i)->doc_;
        if(source.extra_metadata.find("omegaContents")||source.title=="Contents"){
            refreshed.push_back(source.snapshot());
            if(!refresh_contents(refreshed.back(),order,start).isEmpty())return false;
            docs.push_back(&refreshed.back());
        }else docs.push_back(&source);
    }
    if(master>=0){
        if(master>=count()||scope<0||scope>3)return false;
        docs.push_back(&page(master)->doc_);
    }
    if(alternate>=0){
        if(master<0||alternate>=count()||master==alternate||scope==0)return false;
        docs.push_back(&page(alternate)->doc_);
    }
    return write_book(file,docs,start,footer,master>=0?scope:-1,alternate>=0);
}

bool Workspace::write_book(const QString& file,const std::vector<const doc::Document*>& docs,
                           int start,const QString& footer,int scope,bool paired){
    OutputGuard target(file);
    if(!target.valid())return false;
    int pages=int(docs.size())-(paired?2:scope>=0?1:0);
    if(pages<1||pages>max_pages||scope>3)return false;
    QTemporaryDir dir;
    if(!dir.isValid())return false;
    auto temp=dir.filePath("page.ogd");
    std::map<std::string,std::vector<uint8_t>> entries;
    QJsonObject manifest{{"version",paired?3:scope>=0?2:1},{"count",pages},{"footer",footer},{"start",start}};
    if(scope>=0)manifest["masterScope"]=scope;
    auto meta=QJsonDocument(manifest).toJson();
    entries["book.json"]={meta.begin(),meta.end()};
    size_t total=size_t(meta.size());
    int n=0;
    for(auto* document:docs){
        if(!formats::save_ogd(*document,temp.toStdU16String()))return false;
        // Reject a page that could not be reopened before replacing a book.
        auto proof=formats::load_ogd(temp.toStdU16String());
        if(!proof||proof.value().id!=document->id||proof.value().revision!=document->revision||
           proof.value().root_layer_ids!=document->root_layer_ids||proof.value().layers.size()!=document->layers.size()||
           !proof.value().validate_invariants())return false;
        QFile f(temp);
        if(!f.open(QIODevice::ReadOnly)||f.size()<=0||size_t(f.size())>max_book-total)return false;
        auto data=f.readAll();
        if(data.size()!=f.size())return false;
        total+=size_t(data.size());
        entries[entry(n++)]={data.begin(),data.end()};
    }
    auto archive=formats::build_zip_bytes(entries);
    return archive&&archive.value().size()<=max_book&&target.write(archive.value());
}

void Workspace::open_book(){
    auto file=QFileDialog::getOpenFileName(this,"Open editable book",{},"Omega book (*.ogbook)");
    if(file.isEmpty())return;
    load_book(file);
}

bool Workspace::open_file(const QString& file){
    const QFileInfo info(file);
    if(info.suffix().compare("ogbook",Qt::CaseInsensitive)==0)return load_book(info.absoluteFilePath());
    if(!info.suffix().isEmpty()&&info.suffix().compare("ogd",Qt::CaseInsensitive)!=0){
        auto ext=info.suffix().toLower();
        if(QStringList{"png","jpg","jpeg","webp","bmp"}.contains(ext)&&currentIndex()>=0){
            page(currentIndex())->place_image(info.absoluteFilePath());
            return true;
        }
        if((ext=="psd"||ext=="ora")&&currentIndex()>=0)return page(currentIndex())->import_layered(file);
        QMessageBox::information(this,"Open",ext=="pdf"?
            "PDF is an export format. Open the original .ogd or .ogbook to edit, or place a rendered PNG.":
            "This format cannot be opened as an editable project. Choose an Omega project or book, or place a raster image.");
        return false;
    }
    auto path=std::filesystem::path(info.absoluteFilePath().toStdU16String());
    for(int i=0;i<count();++i){
        const auto& existing=page(i)->current_path_;
        std::error_code error;
        if(!existing.empty()&&(existing==path||std::filesystem::equivalent(path,existing,error))){
            setCurrentIndex(i);
            return true;
        }
    }
    auto doc=formats::load_ogd(path);
    if(!doc || !doc.value().validate_invariants()){
        QMessageBox::warning(this,"Open project",open_error(file));
        return false;
    }
    add_project(std::move(doc.value()),path);
    return true;
}

// Keep links beside recovery checkpoints, never inside a portable artwork file.
// Recovered groups have no output path and must be saved as new books.
void Workspace::checkpoint_book_links(const QString& group){
    if(group.isEmpty())return;
    int position=0;
    for(int i=0;i<count();++i){
        auto* w=page(i);
        if(w->property("bookGroup")!=group)continue;
        const auto dir=recovery_.root_dir()/uuid_to_string(w->doc_.id);
        QJsonObject link{{"group",group},{"position",position++},
                         {"count",int(w->property("bookMembers").toMap().size())}};
        for(auto k:{"masterScope","bookStart","bookFooter"})
            if(w->property(k).isValid())link[k]=QJsonValue::fromVariant(w->property(k));
        QSaveFile file(QString::fromStdU16String((dir/"book-link.json").u16string()));
        const auto data=QJsonDocument(link).toJson();
        if(!file.open(QIODevice::WriteOnly)||file.write(data)!=data.size()||!file.commit())
            w->statusBar()->showMessage("Could not checkpoint book links. Save the book now.",15000);
    }
}

void Workspace::restore_book_links(const QMap<QString,QVariantMap>& links){
    QMap<QString,QMap<int,MainWindow*>> groups;
    for(int i=0;i<count();++i){
        auto* w=page(i);
        auto link=links.value(QString::fromStdString(uuid_to_string(w->doc_.id)));
        if(!link.isEmpty())groups[link["group"].toString()][link["position"].toInt()]=w;
    }
    for(const auto& tabs:groups){
        auto key=QString::fromStdString(uuid_to_string(generate_uuid_v4()));
        QVariantMap members;
        int first=count();
        bool complete=true;
        for(auto* w:tabs){
            first=std::min(first,indexOf(w));
            auto id=QString::fromStdString(uuid_to_string(w->doc_.id));
            members[id]=tabText(indexOf(w));
            complete&=links.value(id).value("count").toInt()==tabs.size();
        }
        if(!complete)continue;
        for(auto* w:tabs){
            auto link=links.value(QString::fromStdString(uuid_to_string(w->doc_.id)));
            tabBar()->moveTab(indexOf(w),first++);
            w->setProperty("bookGroup",key);
            w->setProperty("bookMembers",members);
            for(auto k:{"masterScope","bookStart","bookFooter"})w->setProperty(k,link.value(k));
        }
        checkpoint_book_links(key);
    }
}

bool Workspace::load_book(const QString& file){
    const auto digest=book_digest(file);
    auto book=read_book(file);
    if(!book){QMessageBox::warning(this,"Open book","Invalid or oversized book. No tabs were added.");return false;}
    auto group=QString::fromStdString(uuid_to_string(generate_uuid_v4()));
    int first=count();
    int missing=0;
    for(const auto& doc:book->pages)for(const auto& pair:doc.layers){
        const auto& layer=pair.second;
        if(layer.common.kind==doc::LayerKind::Text&&!layer.text.font_path.empty()&&
           !QFileInfo(QString::fromStdString(layer.text.font_path)).isFile())++missing;
    }
    if(missing && QMessageBox::question(this,"Unavailable fonts",
        QString("%1 text layers reference missing fonts. Open copies with the system font and review line breaks before printing?").arg(missing))
        !=QMessageBox::Yes)return false;
    QVariantMap members;
    for(auto& doc:book->pages){
        if(missing)for(auto& pair:doc.layers){
            auto& layer=pair.second;
            if(layer.common.kind==doc::LayerKind::Text&&!layer.text.font_path.empty()&&
               !QFileInfo(QString::fromStdString(layer.text.font_path)).isFile())
                layer.text.font_path=typo::TextShaper::find_default_system_font();
        }
        doc.id=generate_uuid_v4();
        add_project(std::move(doc));
        auto* w=page(currentIndex());
        members.insert(QString::fromStdString(uuid_to_string(w->doc_.id)),tabText(currentIndex()));
        w->setProperty("bookGroup",group);
        w->setProperty("bookFile",file);
        w->setProperty("bookDigest",digest);
        w->setProperty("bookFooter",book->footer);
        w->setProperty("bookStart",book->start);
    }
    for(int i=first;i<count();++i)page(i)->setProperty("bookMembers",members);
    if(book->scope>=0)page(count()-(book->paired?2:1))->setProperty("masterScope",book->scope);
    if(book->paired)page(count()-1)->setProperty("masterScope",-1);
    checkpoint_book_links(group);
    setCurrentIndex(first);
    home::remember(settings_,file,page(first)->doc_);
    page(first)->statusBar()->showMessage("Book opened as editable copies. Use Pages to save an updated book.",9000);
    return true;
}

bool Workspace::review_pack(const QString& path,const std::vector<int>& ids,int start,
                            const QString& footer,int source,int scope,int alternate){
    OutputGuard target(path);
    QTemporaryDir dir;
    if(!target.valid()||!dir.isValid()||ids.empty()||ids.size()>max_pages)return false;
    QStringList coverage;
    if(!save_book(dir.filePath("Source.ogbook"),ids,start,footer,source,scope,alternate)||
       !publish(dir.filePath("Review.pdf"),ids,start,footer,source,scope,{},nullptr,alternate,&coverage))return false;
    std::map<std::string,std::vector<uint8_t>> entries;
    QByteArray notes="OMEGA   /   Review copy\n\nReviewer, revision and date\n\n";
    for(size_t i=0;i<ids.size();++i)
        notes+="Page "+QByteArray::number(int(i+1))+"\nDecision (approve or revise)\nComments\n\n";
    entries["Feedback.txt"]={notes.begin(),notes.end()};
    QByteArray report="OMEGA   /   Artwork preflight\nCheck generated footers, final PDF and press conditions separately.\n";
    int position=0;
    for(int i:ids){
        auto composed=compose_page(i,source,scope,++position,int(ids.size()),start,alternate,ids);
        auto result=prepress::PreflightEngine::run(composed);
        report+="\nPage "+QByteArray::number(position)+"   "+QByteArray::fromStdString(composed.title)
            +"   errors "+QByteArray::number(int(result.error_count()))
            +"   warnings "+QByteArray::number(int(result.warning_count()))+"\n";
        for(const auto& f:result.findings){
            if(f.severity==prepress::PreflightSeverity::Error||f.severity==prepress::PreflightSeverity::Warning)
                report+=QByteArray::fromStdString(f.code+"  "+f.layer_name+"  "+f.message+"  "+f.remediation+"\n");
            if(report.size()>8*1024*1024)return false;
        }
    }
    report+="\nPDF search coverage\n"+coverage.join("\n").toUtf8()+
        "\nCounts reflect text mappings. Check reading order and extraction in the intended viewer.\n";
    if(report.size()>8*1024*1024)return false;
    entries["Preflight.txt"]={report.begin(),report.end()};
    size_t remaining=max_book-size_t(notes.size()+report.size());
    for(const auto* name:{"Source.ogbook","Review.pdf"}){
        QFile file(dir.filePath(name));
        if(!file.open(QIODevice::ReadOnly)||file.size()<=0||size_t(file.size())>remaining)return false;
        auto data=file.readAll();
        if(data.size()!=file.size())return false;
        remaining-=size_t(data.size());
        entries[name]={data.begin(),data.end()};
    }
    auto zip=formats::build_zip_bytes(entries);
    return zip&&zip.value().size()<=max_book&&target.write(zip.value());
}

void Workspace::pages_dialog(){
    auto* owner=page(currentIndex());
    const auto group=owner->property("bookGroup").toString();
    auto campaign=[](const auto& doc){
        auto* id=doc.extra_metadata.find("campaignGroup");
        return id&&id->is_string()?id->as_string():std::string{};
    };
    const auto set=campaign(owner->doc_);
    const bool linkedSet=group.isEmpty()&&!set.empty();
    auto belongs=[&](int i){
        return page(i)->property("bookGroup").toString()==group&&
            (!linkedSet||campaign(page(i)->doc_)==set);
    };
    for(int i=0;i<count();++i){
        if(!belongs(i))continue;
        auto* p=page(i);
        if(!p->resolve_develop())return;
        p->finish_typing();
    }
    QDialog d(owner);d.setWindowTitle("Pages and publishing");
    d.setProperty("editingBook",group);
    auto* layout=new QVBoxLayout(&d);
    layout->setContentsMargins(20,18,20,18);
    layout->setSpacing(11);
    auto* heading=new QLabel("Pages and publishing");
    heading->setStyleSheet("font-size:20px;font-weight:600;");
    layout->addWidget(heading);
    layout->addWidget(new QLabel("Tick pages and drag to reorder. Save book commits this order and creates independent duplicate tabs."));
    auto* master=new QComboBox;
    master->setObjectName("master");
    master->addItem("No master",-1);
    auto* alternate=new QComboBox;
    alternate->setObjectName("alternateMaster");
    alternate->addItem("No alternate",-1);
    alternate->setToolTip("Choose a different master for the cover or the opposite page positions.");
    auto* scope=new QComboBox;
    scope->addItems({"All pages","After cover","Odd positions","Even positions"});
    auto* links=new QHBoxLayout;
    links->addWidget(new QLabel("Linked master"));
    links->addWidget(master,1);
    links->addWidget(scope);
    links->addWidget(alternate,1);
    layout->addLayout(links);
    layout->addWidget(new QLabel("Alternate covers remaining positions. Master fields include {title}, {page}, {pages}, {folio} and {side}."));
    auto* list=new QListWidget;
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    list->setIconSize({108,84});list->setMinimumSize(590,280);
    QSet<int> added;
    for(int i=0;i<count();++i){
        auto* w=page(i);
        master->addItem(QString("%1   %2").arg(i+1).arg(tabText(i)),i);
        alternate->addItem(master->itemText(i+1),i);
        if(!belongs(i)){
            for(auto* combo:{master,alternate})
                static_cast<QStandardItemModel*>(combo->model())->item(i+1)->setEnabled(false);
        }
        if(w->property("bookGroup").toString()==group && w->property("masterScope").isValid()){
            if(w->property("masterScope").toInt()<0)alternate->setCurrentIndex(i+1);
            else{
            master->setCurrentIndex(i+1);
            scope->setCurrentIndex(w->property("masterScope").toInt());
            }
        }
        const auto& doc=w->doc_;
        auto* item=new QListWidgetItem(
            QString("%1     %2\n%3 × %4 px    ·    %5 layers").arg(i+1,2,10,QChar('0'))
                .arg(w->windowTitle().section("   —   ",0,0)).arg(doc.pixel_dimensions.width)
                .arg(doc.pixel_dimensions.height).arg(doc.root_layer_ids.size()),list);
        item->setFlags(item->flags()&~Qt::ItemIsDropEnabled);
        item->setData(Qt::UserRole,i);
        const bool selected=(group.isEmpty()&&!linkedSet)?i==currentIndex():belongs(i);
        item->setCheckState(selected&&!w->property("masterScope").isValid()?Qt::Checked:Qt::Unchecked);
    }
    list->setCurrentRow(currentIndex());
    layout->addWidget(list);
    auto* tools=new QHBoxLayout;
    auto button=[&](QString name,auto fn){
        auto* b=new QPushButton(name);tools->addWidget(b);
        connect(b,&QPushButton::clicked,&d,fn);
    };
    for(int step:{-1,1})button(step<0?"Move up":"Move down",[list,step]{
        int i=list->currentRow();
        if(i<0||list->item(i)->isHidden())return;
        int to=i+step;
        while(to>=0&&to<list->count()&&list->item(to)->isHidden())to+=step;
        if(to<0||to>=list->count())return;
        auto* item=list->takeItem(i);list->insertItem(to,item);list->setCurrentItem(item);
    });
    button("Duplicate",[list]{
        auto* item=list->currentItem();
        if(item&&!item->isHidden()&&list->count()<max_pages)list->insertItem(list->currentRow()+1,item->clone());
    });
    for(bool all:{true,false})button(all?(linkedSet?"All linked layouts":group.isEmpty()?"All loose tabs":"All book pages"):"None",[&,all]{
        for(int i=0;i<list->count();++i){
            auto* row=list->item(i);
            row->setCheckState(all && belongs(row->data(Qt::UserRole).toInt())?Qt::Checked:Qt::Unchecked);
        }
    });
    if(!group.isEmpty())button("Add from tabs…",[&]{
        QStringList names;
        QList<int> tabs;
        for(int i=0;i<count();++i){
            if(!page(i)->property("bookGroup").toString().isEmpty()||added.contains(i))continue;
            names<<QString("%1 · %2").arg(i+1).arg(tabText(i));
            tabs<<i;
        }
        if(names.isEmpty()){QMessageBox::information(&d,"Add a page","Open a standalone project first.");return;}
        auto name=QInputDialog::getItem(&d,"Add from tabs","Choose a standalone project",names,0,false);
        if(name.isEmpty())return;
        int tab=tabs.at(names.indexOf(name));
        if(!page(tab)->resolve_develop())return;
        page(tab)->finish_typing();
        added.insert(tab);
        for(auto* combo:{master,alternate})
            static_cast<QStandardItemModel*>(combo->model())->item(tab+1)->setEnabled(true);
        for(int row=0;row<list->count();++row){
            auto* item=list->item(row);
            if(item->data(Qt::UserRole).toInt()!=tab)continue;
            item->setCheckState(Qt::Checked);
            list->setCurrentItem(item);
            list->scrollToItem(item);
            break;
        }
    });
    layout->addLayout(tools);
    auto* footer=new QLineEdit(owner->property("bookFooter").toString());
    footer->setPlaceholderText("Optional PDF footer");footer->setMaxLength(80);
    auto* start=new QSpinBox;start->setRange(0,9999);start->setSpecialValueText("No page numbers");
    start->setPrefix("Start at   ");start->setValue(owner->property("bookStart").toInt());
    tools=new QHBoxLayout;tools->addWidget(footer);tools->addWidget(start);layout->addLayout(tools);
    auto* summary=new QLabel;
    auto other=[&]{
        int alt=alternate->currentData().toInt();
        int src=master->currentData().toInt();
        return src>=0&&scope->currentIndex()>0&&alt!=src?alt:-1;
    };
    auto order=[&]{
        std::vector<int> ids;
        for(int row=0;row<list->count();++row){
            auto* item=list->item(row);
            int tab=item->data(Qt::UserRole).toInt();
            if(!belongs(tab)&&!added.contains(tab))continue;
            if(item->checkState()==Qt::Checked&&tab!=master->currentData().toInt()&&tab!=other())
                ids.push_back(tab);
        }
        return ids;
    };
    button("Preview…",[&]{
        const auto ids=order();
        if(ids.empty()){QMessageBox::information(&d,"Preview","Select pages first.");return;}
        QDialog preview(&d);
        preview.setWindowTitle("Page order and masters");
        QVBoxLayout panel(&preview);
        QLabel title,art;
        title.setTextFormat(Qt::PlainText);
        art.setAlignment(Qt::AlignCenter);
        art.setFixedSize(480,384);
        panel.addWidget(&title);
        panel.addWidget(&art);
        panel.addWidget(new QLabel("Generated footers and print marks appear in the PDF."));
        QHBoxLayout controls;
        QPushButton back("Previous"),next("Next"),close("Done");
        controls.addWidget(&back);controls.addWidget(&next);controls.addWidget(&close);
        panel.addLayout(&controls);
        int pos=0;
        auto show=[&]{
            int tab=ids.at(size_t(pos));
            title.setText(QString("%1 / %2    %3%4").arg(pos+1).arg(ids.size())
                .arg(tabText(tab),belongs(tab)?QString{}:QString("   ·   Added from tabs")));
            art.setPixmap(artwork_preview(compose_page(tab,master->currentData().toInt(),
                scope->currentIndex(),pos+1,int(ids.size()),start->value(),other(),ids),600)
                .scaled(art.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
            back.setEnabled(pos>0);next.setEnabled(pos+1<int(ids.size()));
        };
        connect(&back,&QPushButton::clicked,&preview,[&]{--pos;show();});
        connect(&next,&QPushButton::clicked,&preview,[&]{++pos;show();});
        connect(&close,&QPushButton::clicked,&preview,&QDialog::accept);
        show();preview.exec();
    });
    auto* publishButton=new QPushButton;
    auto update=[&]{
        QSignalBlocker guard(list);
        const int source=master->currentData().toInt();
        scope->setEnabled(source>=0);
        alternate->setEnabled(source>=0&&scope->currentIndex()>0);
        alternate->setToolTip(scope->currentIndex()==1?"Alternate appears on the cover":
            scope->currentIndex()==2?"Alternate appears on even positions":
            scope->currentIndex()==3?"Alternate appears on odd positions":"Choose After cover, Odd or Even to enable an alternate");
        if(alternate->currentIndex()>0&&alternate->currentIndex()==master->currentIndex()){
            QSignalBlocker block(alternate);alternate->setCurrentIndex(0);
        }
        const auto selectedOrder=order();
        QString sequence;
        for(int id:selectedOrder)sequence+="/"+QString::number(id);
        int position=0,total=int(selectedOrder.size());
        auto first=total?tabText(selectedOrder.front()):QString{};
        summary->setText(total?QString("%1 selected").arg(total):"Select pages");
        publishButton->setEnabled(total>0);
        publishButton->setText(QString("Publish PDF · %1 · %2…").arg(total).arg(first.left(18)));
        publishButton->setToolTip("First page: "+first);
        int visible=0;
        for(int row=0;row<list->count();++row){
            auto* item=list->item(row);
            const int i=item->data(Qt::UserRole).toInt();
            if(i==source||i==other())item->setCheckState(Qt::Unchecked);
            item->setHidden(i==source||i==other()||(!belongs(i)&&!added.contains(i)));
            if(item->isHidden())continue;
            auto label=item->text().section("     ",1);
            item->setText(QString("%1     %2").arg(++visible,2,10,QChar('0')).arg(label));
            const bool included=item->checkState()==Qt::Checked;
            if(included)++position;
            item->setToolTip(QString("Source tab %1 · %2").arg(i+1)
                .arg(included?QString("Output page %1 of %2").arg(position).arg(total):"Excluded from output"));
            const auto& doc=page(i)->doc_;
            const bool contents=doc.title=="Contents"||doc.extra_metadata.find("omegaContents");
            const bool linked=(source>=0||contents)&&included;
            const QString key=linked?QString("%1/%2/%3/%4/%5").arg(source).arg(scope->currentIndex())
                .arg(position).arg(total).arg(start->value())+"/"+QString::number(other())+(contents?sequence:QString{}):QStringLiteral("base");
            if(item->data(Qt::UserRole+1)==key)continue;
            auto art=linked?artwork_preview(compose_page(i,source,scope->currentIndex(),position,total,start->value(),other(),selectedOrder),120)
                           :artwork_preview(page(i)->doc_,120);
            item->setIcon(art);
            item->setData(Qt::UserRole+1,key);
        }
    };
    connect(master,&QComboBox::currentIndexChanged,&d,[&]{
        update();
        if(list->currentItem()&&list->currentItem()->isHidden())list->setCurrentRow(-1);
    });
    connect(scope,&QComboBox::currentIndexChanged,&d,update);
    connect(alternate,&QComboBox::currentIndexChanged,&d,update);
    connect(start,&QSpinBox::valueChanged,&d,update);
    connect(list->model(),&QAbstractItemModel::rowsMoved,&d,update);
    connect(list,&QListWidget::itemChanged,&d,update);
    connect(list->model(),&QAbstractItemModel::rowsInserted,&d,update);
    connect(list->model(),&QAbstractItemModel::rowsRemoved,&d,update);
    update();
    tools=new QHBoxLayout;tools->addWidget(summary,1);layout->addLayout(tools);
    button("Close",[&]{d.reject();});
    auto confirmAdded=[&](const std::vector<int>& ids){
        QStringList names;
        for(int id:ids)if(!belongs(id))names<<tabText(id);
        for(int id:{master->currentData().toInt(),other()})
            if(id>=0&&!belongs(id))names<<("Master · "+tabText(id));
        if(names.isEmpty())return true;
        QMessageBox confirm(QMessageBox::Question,"Include standalone projects?",
            "Additional artwork in this output:\n"+names.join("\n"),QMessageBox::Yes|QMessageBox::Cancel,&d);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::Cancel);
        return confirm.exec()==QMessageBox::Yes;
    };
    auto validContents=[&](const std::vector<int>& ids){
        for(int i:ids){
            const auto& source=page(i)->doc_;
            if(!source.extra_metadata.find("omegaContents")&&source.title!="Contents")continue;
            auto copy=source.snapshot();
            auto issue=refresh_contents(copy,ids,start->value());
            if(!issue.isEmpty()){QMessageBox::warning(&d,"Contents",issue);return false;}
        }
        return true;
    };
    auto checkPages=[&](const std::vector<int>& ids){
        if(!validContents(ids)||!confirmAdded(ids))return false;
        QStringList problems;
        int number=0;
        for(int i:ids){
            auto doc=compose_page(i,master->currentData().toInt(),scope->currentIndex(),++number,int(ids.size()),start->value(),other(),ids);
            for(auto line:text_warnings(doc,true))problems<<QString("Page %1 · ").arg(number)+line;
        }
        return confirm_text(&d,problems);
    };
    button("Preflight…",[&]{
        auto ids=order();
        if(ids.empty()){QMessageBox::information(&d,"Preflight","Select the pages to review.");return;}
        QStringList report;
        int pos=0,errors=0,warnings=0;
        for(int i:ids){
            auto art=compose_page(i,master->currentData().toInt(),scope->currentIndex(),++pos,int(ids.size()),start->value(),other(),ids);
            auto issue=refresh_contents(art,ids,start->value());
            if(!issue.isEmpty()){++errors;report<<issue;}
            else if(art.extra_metadata.find("omegaContents"))report<<"Contents updated for this output order.";
            auto result=prepress::PreflightEngine::run(art);
            errors+=int(result.error_count());warnings+=int(result.warning_count());
            report<<QString("PAGE %1    /    %2    /    %3 errors, %4 warnings").arg(pos).arg(QString::fromStdString(art.title))
                .arg(result.error_count()).arg(result.warning_count());
            for(const auto& f:result.findings){
                if(f.severity!=prepress::PreflightSeverity::Warning&&f.severity!=prepress::PreflightSeverity::Error)continue;
                report<<QString::fromStdString(f.code+"    "+f.layer_name+"    "+f.message+"   "+f.remediation);
            }
            report<<"";
        }
        QDialog review(&d);review.resize(680,450);review.setWindowTitle("Book preflight");
        QVBoxLayout panel(&review);
        auto* title=new QLabel(QString("%1 pages    /    %2 errors    /    %3 warnings").arg(pos).arg(errors).arg(warnings));
        title->setStyleSheet("font-weight:600;font-size:18px");panel.addWidget(title);
        panel.addWidget(new QLabel("Includes linked artwork. Check generated footers, bleed and the final PDF separately."));
        QPlainTextEdit findings;findings.setReadOnly(true);findings.setPlainText(report.join("\n"));panel.addWidget(&findings);
        QPushButton save("Save report…");panel.addWidget(&save);
        connect(&save,&QPushButton::clicked,&review,[&]{
            auto path=choose_output(&review,"Save preflight","Preflight.txt","txt");
            if(path.isEmpty())return;
            QSaveFile file(path);
            auto bytes=findings.toPlainText().toUtf8();
            if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())
                QMessageBox::warning(&review,"Preflight","Could not save the report.");
            else review.accept();
        });
        review.exec();
    });
    button("Review ZIP…",[&]{
        auto ids=order();
        if(ids.empty()||ids.size()>max_pages){QMessageBox::information(&d,"Review","Select 1 to 50 pages.");return;}
        if(!checkPages(ids))return;
        auto path=choose_output(&d,"Include editable layers, hidden content, proof and feedback sheet",
            "Review.zip","zip");
        if(path.isEmpty())return;
        if(!review_pack(path,ids,start->value(),footer->text(),master->currentData().toInt(),scope->currentIndex(),other()))
            QMessageBox::warning(&d,"Review","Could not build the review package. Check file permissions and the 256 MiB limit.");
        else{owner->statusBar()->showMessage("Review package saved locally. Includes editable source files.",7000);d.accept();}
    });
    button("PDF/X-4 set…",[&]{
        auto ids=order();
        if(ids.empty()){QMessageBox::information(&d,"PDF/X-4","Select pages first.");return;}
        auto profile=QFileDialog::getOpenFileName(&d,"Choose printer CMYK profile",{},"Printer profile (*.icc *.icm)");
        if(profile.isEmpty())return;
        if(!checkPages(ids))return;
        auto path=choose_output(&d,"Individual PDF/X-4 candidates · external verification required",
            "Press.zip","zip");
        if(path.isEmpty())return;
        bool cancelled=false;
        if(!publish(path,ids,start->value(),footer->text(),master->currentData().toInt(),scope->currentIndex(),profile,&cancelled,other())){
            if(cancelled)return;
            QMessageBox::warning(&d,"PDF/X-4","Export failed. Check CMYK profile, artwork, output permissions and 256 MiB limit.");
            return;
        }
        QMessageBox::information(&d,"Press set saved","One file per page. Verify bleed artwork, ink limits and PDF/X conformance with your printer.");
        d.accept();
    });
    for(bool pdf:{false,true}){
        auto* target=pdf?publishButton:new QPushButton("Save book…");
        tools->addWidget(target);
        connect(target,&QPushButton::clicked,&d,[&,pdf]{
        auto ids=order();
        if(ids.empty()||(!pdf&&ids.size()>max_pages)){
            QMessageBox::information(&d,"Pages","Choose at least one page. Editable books support up to 50 pages.");return;
        }
        if(!(pdf ? checkPages(ids) : validContents(ids)&&confirmAdded(ids)))return;
        const QString original=owner->property("bookFile").toString();
        auto omitted=owner->property("bookMembers").toMap();
        auto include=[&](int i){
            if(i>=0)omitted.remove(QString::fromStdString(uuid_to_string(page(i)->doc_.id)));
        };
        for(int i:ids)include(i);
        include(master->currentData().toInt());
        include(other());
        const bool edition=!pdf&&!omitted.isEmpty();
        if(edition){
            QStringList names;
            for(auto name:omitted)names<<name.toString();
            QMessageBox ask(QMessageBox::Question,"Save a separate edition?",
                "Excluded pages or masters — "+names.join(", ")+
                "\nChoose a new filename. The open book and unsaved edits will stay unchanged.",
                QMessageBox::Save|QMessageBox::Cancel,&d);
            ask.setTextFormat(Qt::PlainText);
            ask.setDefaultButton(QMessageBox::Cancel);
            if(ask.exec()!=QMessageBox::Save)return;
        }
        auto path=choose_output(&d,QString("%1 · %2 %3 · First page %4").arg(pdf?"Publish proof":"Save book")
            .arg(ids.size()).arg(ids.size()==1?"page":"pages").arg(tabText(ids.front())),
            pdf?"Proof.pdf":edition?"Edition.ogbook":original.isEmpty()?QString("Project.ogbook"):original,
            pdf?"pdf":"ogbook");
        if(path.isEmpty())return;
        int source=master->currentData().toInt(),mode=scope->currentIndex();
        if(edition&&QFileInfo::exists(path)){
            QMessageBox::warning(&d,"Choose a new file","A reduced edition needs a new filename.");return;
        }
        QLockFile lock(path+".omega-lock");
        lock.setStaleLockTime(0);
        if(!pdf&&(!lock.tryLock()||(same_file(original,path)&&
           (owner->property("bookDigest").toByteArray().isEmpty()||book_digest(path)!=owner->property("bookDigest").toByteArray())))){
            QMessageBox::warning(&d,"Save stopped","This book is busy or changed on disk. Save under another name.");return;
        }
        if(!pdf&&same_file(original,path)){
            const auto digest=owner->property("bookDigest").toByteArray();
            const auto backup=path+"."+QString::fromLatin1(digest.toHex().left(16))+".previous.ogbook";
            if(QFileInfo(backup).isSymLink()||(!QFileInfo::exists(backup)&&!QFile::copy(path,backup))||
               book_digest(backup)!=digest){
                QMessageBox::warning(&d,"Save stopped","Could not verify the previous version. Save under another name.");return;
            }
        }
        bool cancelled=false;
        bool ok=pdf?publish(path,ids,start->value(),footer->text(),source,mode,{},&cancelled,other())
                   :save_book(path,ids,start->value(),footer->text(),source,mode,other());
        if(cancelled)return;
        if(!ok){QMessageBox::warning(&d,"Publishing",pdf?"Could not create the proof.":"Could not verify or save the book. Check for outside edits, free space and the 256 MiB limit.");return;}
        if(!pdf&&!edition){
            home::remember(settings_,path,page(ids.front())->doc_);
            const auto digest=book_digest(path);
            const auto key=QString::fromStdString(uuid_to_string(generate_uuid_v4()));
            auto* masterTab=source<0?nullptr:page(source);
            auto* alternateTab=other()<0?nullptr:page(other());
            std::vector<MainWindow*> ordered;
            for(int i:ids){
                auto* original=page(i);
                if(std::find(ordered.begin(),ordered.end(),original)!=ordered.end()){
                    auto copy=original->doc_.snapshot();
                    copy.id=generate_uuid_v4();
                    add_project(std::move(copy));
                    ordered.push_back(page(currentIndex()));
                }else ordered.push_back(original);
            }
            if(masterTab)ordered.push_back(masterTab);
            if(alternateTab)ordered.push_back(alternateTab);
            // The workspace order is the order Pages will see on its next visit.
            // Partial editions leave the original group intact.
            if(!group.isEmpty())for(int i=0;i<count();++i){
                auto* w=page(i);
                if(w->property("bookGroup").toString()==group){
                    for(auto k:{"bookGroup","bookFile","bookDigest","masterScope","bookFooter","bookStart"})
                        w->setProperty(k,QVariant{});
                }
            }
            int first=count();
            for(auto* w:ordered)first=std::min(first,indexOf(w));
            // Reflect regenerated rows in the live canvas as undoable edits.
            for(int index:ids){
                auto* w=page(index);
                if(w->doc_.title!="Contents"&&!w->doc_.extra_metadata.find("omegaContents"))continue;
                auto updated=w->doc_.snapshot();
                if(!refresh_contents(updated,ids,start->value()).isEmpty())continue;
                for(auto id:updated.root_layer_ids){
                    const auto& row=updated.layers.at(id);
                    const auto& old=w->doc_.layers.at(id);
                    if(old.text.text_utf8==row.text.text_utf8&&old.common.visible==row.common.visible)continue;
                    w->edit_layer(id,[&](auto& l){
                        l.text.text_utf8=row.text.text_utf8;
                        l.common.visible=row.common.visible;
                    },"Refresh contents");
                }
            }
            QVariantMap members;
            for(auto* w:ordered)members.insert(QString::fromStdString(uuid_to_string(w->doc_.id)),tabText(indexOf(w)));
            int position=first;
            for(auto* w:ordered){
                tabBar()->moveTab(indexOf(w),position++);
                w->setProperty("bookMembers",members);
                w->setProperty("bookGroup",key);
                w->setProperty("bookFile",path);
                w->setProperty("bookDigest",digest);
                w->setProperty("masterScope",w==masterTab?QVariant(mode):w==alternateTab?QVariant(-1):QVariant());
                w->setProperty("bookFooter",footer->text());
                w->setProperty("bookStart",start->value());
                if(w->current_path_.empty()){
                    w->saved_revision_=w->doc_.revision;
                    w->undo_.mark_saved(w->doc_.id);
                    w->refresh_panels();
                }
            }
            checkpoint_book_links(key);
            setCurrentWidget(ordered.front());
        }
        owner->statusBar()->showMessage("Saved "+QFileInfo(path).fileName()+
            (pdf?" · Proof selection cleared.":edition?" · Original book unchanged.":""),9000);
        d.accept();
    });
    }
    d.resize(795,580);
    d.exec();
}

bool Workspace::book_test(const QString& file){
    auto& master=page(0)->doc_;
    auto& label=master.layers.at(master.root_layer_ids.back()).text.text_utf8;
    const auto before=page(1)->doc_.layers.size();
    auto merged=compose_page(1,0,0,1,3,7);
    if(!merged.validate_invariants()||merged.layers.at(merged.root_layer_ids.back()).text.text_utf8!="OMEGA     /     7   OF   3")return false;
    auto old=label;
    label="Edition {page}";
    merged=compose_page(1,0,3,2,3,7);
    if(merged.layers.at(merged.root_layer_ids.back()).text.text_utf8!="Edition 8"||
        compose_page(1,0,1,1,3,7).layers.size()!=before||page(1)->doc_.layers.size()!=before)return false;
    label=old;
    if(!save_book(file,{1,2},0,"",0,2))return false;
    QTemporaryDir temp;
    if(!temp.isValid()||!review_pack(temp.filePath("Test.zip"),{1,2},0,"",0,2))return false;
    QFile pack(temp.filePath("Test.zip"));
    if(!pack.open(QIODevice::ReadOnly))return false;
    auto bytes=pack.readAll();
    auto bundle=formats::extract_zip_bytes({reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())},
        {4,max_book,max_book});
    if(!bundle||!bundle.value().contains("Preflight.txt")||!bundle.value().contains("Feedback.txt")||!bundle.value().contains("Review.pdf")||
       !bundle.value().contains("Source.ogbook"))return false;
    const auto& report=bundle.value().at("Preflight.txt");
    if(std::string(report.begin(),report.end()).find("PDF search coverage")==std::string::npos)return false;
    auto linked=read_book(file);
    if(!linked||linked->scope!=2||linked->pages.size()!=3||linked->pages.back().title!="Folio master")return false;
    // Exercise the same dispatch used by Explorer and prove the restored link is live.
    const int previous=count();
    if(!open_file(file)||count()!=previous+3||page(previous+2)->property("masterScope").toInt()!=2)return false;
    bool isolated=false;
    QTimer::singleShot(0,this,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        for(auto* b:dialog->findChildren<QPushButton*>())if(b->text()=="All book pages"){
            b->click();
            auto* list=dialog->findChild<QListWidget*>();
            int selected=0;
            for(int row=0;row<list->count();++row){
                auto* item=list->item(row);
                if(item->checkState()==Qt::Checked)++selected;
                if(item->data(Qt::UserRole).toInt()<previous && !item->isHidden())selected+=100;
            }
            isolated=selected==2;
        }
        dialog->reject();
    });
    pages_dialog();
    if(!isolated)return false;
    auto& reopened=page(previous+2)->doc_;
    reopened.layers.at(reopened.root_layer_ids.back()).text.text_utf8="Issue {page}";
    auto first=compose_page(previous,previous+2,2,1,2,0);
    if(first.layers.at(first.root_layer_ids.back()).text.text_utf8!="Issue 1"||
       compose_page(previous+1,previous+2,2,2,2,0).layers.size()!=page(previous+1)->doc_.layers.size())return false;
    page(previous+2)->setProperty("masterScope",QVariant());
    while(count()>previous)close_tab(count()-1);
    setCurrentIndex(1);
    if(!save_book(file,{1,1},0,"",0,2,2)||!load_book(file)||count()!=previous+4)return false;
    if(page(previous+2)->property("masterScope").toInt()!=2||page(previous+3)->property("masterScope").toInt()!=-1)return false;
    auto even=compose_page(previous+1,previous+2,2,2,2,0,previous+3);
    if(!even.validate_invariants()||even.layers.size()!=before+page(2)->doc_.layers.size())return false;
    for(int i=previous+2;i<previous+4;++i)page(i)->setProperty("masterScope",QVariant());
    while(count()>previous)close_tab(count()-1);
    setCurrentIndex(1);
    if(!save_book(file,{2,1,2},7,"Studio"))return false;
    auto result=read_book(file);
    return result&&result->pages.size()==3&&result->start==7&&result->footer=="Studio"&&
        result->pages[0].title=="Frequency"&&result->pages[1].title=="Loktak"&&result->pages[2].title=="Frequency";
}
}
