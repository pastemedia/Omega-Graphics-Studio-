// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "studio_art.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/zip_container.hpp"
#include <QDialog>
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
    QString footer;
};
std::optional<Book> read_book(const QString& file){
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)||f.size()<=0||f.size()>qint64(max_book))return {};
    auto bytes=f.readAll();
    auto zip=formats::extract_zip_bytes({reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())},
        {max_pages+1,max_book,max_book});
    if(!zip)return {};
    const auto& entries=zip.value();
    if(!entries.contains("book.json"))return {};
    const auto& raw=entries.at("book.json");
    if(raw.size()>4096)return {};
    auto meta=QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(raw.data()),qsizetype(raw.size()))).object();
    int count=meta["count"].toInt();
    if(meta["version"].toInt()!=1||count<1||count>max_pages||entries.size()!=size_t(count+1))return {};
    Book book;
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

bool Workspace::save_book(const QString& file,const std::vector<int>& order,int start,const QString& footer){
    if(order.empty()||order.size()>max_pages)return false;
    QTemporaryDir dir;
    if(!dir.isValid())return false;
    auto temp=dir.filePath("page.ogd");
    std::map<std::string,std::vector<uint8_t>> entries;
    auto meta=QJsonDocument(QJsonObject{{"version",1},{"count",int(order.size())},{"footer",footer},{"start",start}}).toJson();
    entries["book.json"]={meta.begin(),meta.end()};
    size_t total=size_t(meta.size());
    int n=0;
    for(int i:order){
        if(!formats::save_ogd(page(i)->doc_,temp.toStdU16String()))return false;
        QFile f(temp);
        if(!f.open(QIODevice::ReadOnly)||f.size()<=0||size_t(f.size())>max_book-total)return false;
        auto data=f.readAll();
        if(data.size()!=f.size())return false;
        total+=size_t(data.size());
        entries[entry(n++)]={data.begin(),data.end()};
    }
    auto archive=formats::build_zip_bytes(entries);
    return archive&&archive.value().size()<=max_book&&formats::atomic_write_file(file.toStdU16String(),archive.value()).ok();
}

void Workspace::open_book(){
    auto file=QFileDialog::getOpenFileName(this,"Open editable book",{},"Omega book (*.ogbook)");
    if(file.isEmpty())return;
    auto book=read_book(file);
    if(!book){QMessageBox::warning(this,"Open book","Invalid or oversized book. No tabs were added.");return;}
    auto group=QString::fromStdString(uuid_to_string(generate_uuid_v4()));
    int first=count();
    for(auto& doc:book->pages){
        doc.id=generate_uuid_v4();
        add_project(std::move(doc));
        auto* w=page(currentIndex());
        w->setProperty("bookGroup",group);
        w->setProperty("bookFooter",book->footer);
        w->setProperty("bookStart",book->start);
    }
    setCurrentIndex(first);
    page(first)->statusBar()->showMessage("Book opened as editable copies. Use Pages to save an updated book.",9000);
}

void Workspace::pages_dialog(){
    auto* owner=page(currentIndex());
    auto group=owner->property("bookGroup").toString();
    QDialog d(owner);d.setWindowTitle("Pages and publishing");
    auto* layout=new QVBoxLayout(&d);
    auto* heading=new QLabel("Pages and publishing");
    heading->setStyleSheet("font-size:20px;font-weight:600;");
    layout->addWidget(heading);
    layout->addWidget(new QLabel("Drag to reorder the output. Tick pages to include them. Your tabs stay in place."));
    auto* list=new QListWidget;
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    list->setIconSize({108,84});list->setMinimumSize(590,280);
    for(int i=0;i<count();++i){
        auto* w=page(i);
        const auto& doc=w->doc_;
        auto* item=new QListWidgetItem(artwork_preview(doc,120),
            QString("%1     %2\n%3 × %4 px    ·    %5 layers").arg(i+1,2,10,QChar('0'))
                .arg(w->windowTitle().section("   —   ",0,0)).arg(doc.pixel_dimensions.width)
                .arg(doc.pixel_dimensions.height).arg(doc.root_layer_ids.size()),list);
        item->setFlags(item->flags()&~Qt::ItemIsDropEnabled);
        item->setData(Qt::UserRole,i);
        item->setCheckState(group.isEmpty()||w->property("bookGroup").toString()==group?Qt::Checked:Qt::Unchecked);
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
        if(i<0||i+step<0||i+step>=list->count())return;
        auto* item=list->takeItem(i);list->insertItem(i+step,item);list->setCurrentItem(item);
    });
    button("Duplicate",[list]{
        auto* item=list->currentItem();
        if(item&&list->count()<max_pages)list->insertItem(list->currentRow()+1,item->clone());
    });
    for(bool all:{true,false})button(all?"All":"None",[list,all]{
        for(int i=0;i<list->count();++i)list->item(i)->setCheckState(all?Qt::Checked:Qt::Unchecked);
    });
    layout->addLayout(tools);
    auto* footer=new QLineEdit(owner->property("bookFooter").toString());
    footer->setPlaceholderText("Optional PDF footer");footer->setMaxLength(80);
    auto* start=new QSpinBox;start->setRange(0,9999);start->setSpecialValueText("No page numbers");
    start->setPrefix("Start at   ");start->setValue(owner->property("bookStart").toInt());
    tools=new QHBoxLayout;tools->addWidget(footer);tools->addWidget(start);layout->addLayout(tools);
    auto* summary=new QLabel;
    auto order=[list]{
        std::vector<int> ids;
        for(int i=0;i<list->count();++i)if(list->item(i)->checkState()==Qt::Checked)
            ids.push_back(list->item(i)->data(Qt::UserRole).toInt());
        return ids;
    };
    auto update=[&]{summary->setText(QString("%1 pages selected").arg(order().size()));};
    connect(list,&QListWidget::itemChanged,&d,update);
    connect(list->model(),&QAbstractItemModel::rowsInserted,&d,update);
    connect(list->model(),&QAbstractItemModel::rowsRemoved,&d,update);
    update();
    tools=new QHBoxLayout;tools->addWidget(summary,1);layout->addLayout(tools);
    button("Close",[&]{d.reject();});
    for(bool pdf:{false,true})button(pdf?"Publish PDF…":"Save book…",[&,pdf]{
        auto ids=order();
        if(ids.empty()||(!pdf&&ids.size()>max_pages)){
            QMessageBox::information(&d,"Pages","Choose at least one page. Editable books support up to 50 pages.");return;
        }
        auto path=QFileDialog::getSaveFileName(&d,pdf?"Publish proof":"Save editable copy",pdf?"Proof.pdf":"Project.ogbook",
            pdf?"PDF (*.pdf)":"Omega book (*.ogbook)");
        if(path.isEmpty())return;
        bool ok=pdf?publish(path,ids,start->value(),footer->text()):save_book(path,ids,start->value(),footer->text());
        if(!ok){QMessageBox::warning(&d,"Publishing",pdf?"Could not create the proof.":"Could not save the book. Limit 256 MiB.");return;}
        owner->statusBar()->showMessage("Saved "+QFileInfo(path).fileName(),6000);
        d.accept();
    });
    d.resize(640,540);
    d.exec();
}

bool Workspace::book_test(const QString& file){
    if(!save_book(file,{2,1,2},7,"Studio"))return false;
    auto result=read_book(file);
    return result&&result->pages.size()==3&&result->start==7&&result->footer=="Studio"&&
        result->pages[0].title=="Frequency"&&result->pages[1].title=="Loktak"&&result->pages[2].title=="Frequency";
}
}
