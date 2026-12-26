// SPDX-License-Identifier: GPL-3.0-or-later
#include "project_home.hpp"
#include "staged_output.hpp"
#include "main_window.hpp"
#include "omega/formats/ogd_format.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <QSaveFile>
#include <QStatusBar>
#include <QUuid>

namespace omega::ui {
namespace {
QString nameOf(const std::filesystem::path& path){return QString::fromStdU16String(path.u16string());}
QByteArray fingerprint(const QString& file){
    QFile input(file);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    if(!input.open(QIODevice::ReadOnly)||!digest.addData(&input))return {};
    return digest.result();
}
QString archivePath(const std::filesystem::path& library,const QString& file){
    auto key=QFileInfo(file).absoluteFilePath();
#ifdef _WIN32
    key=key.toCaseFolded();
#endif
    return QDir(nameOf(library)).filePath("versions/"+QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex());
}
bool archive(const QString& source,const QString& folder,const QByteArray& expected){
    QDir dir(folder);
    if(!dir.mkpath("."))return false;
    auto file=dir.filePath(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz-")+
        QUuid::createUuid().toString(QUuid::WithoutBraces)+".ogd");
    QFile input(source);
    QSaveFile output(file);
    if(!input.open(QIODevice::ReadOnly)||!output.open(QIODevice::WriteOnly))return false;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    while(!input.atEnd()){
        auto chunk=input.read(1024*1024);
        if(chunk.isEmpty()||output.write(chunk)!=chunk.size())return false;
        digest.addData(chunk);
    }
    if(input.error()!=QFileDevice::NoError||digest.result()!=expected||!output.commit())return false;
    const auto files=dir.entryList({"*.ogd"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed);
    for(qsizetype i=10;i<files.size();++i)dir.remove(files[i]);
    return true;
}
}

void MainWindow::remember_file(){
    setProperty("projectFile",nameOf(current_path_));
    if(!current_path_.empty())home::remember(settings_,nameOf(current_path_),doc_);
    saved_digest_=current_path_.empty()?QByteArray{}:fingerprint(nameOf(current_path_));
}

bool MainWindow::save_protected(const std::filesystem::path& path){
    auto file=nameOf(path);
    QLockFile lock(file+".omega-lock");
    lock.setStaleLockTime(0);
    auto fail=[&](const QString& why){
        QMessageBox::warning(this,"Save stopped",why+"\nUse Save As to keep a separate copy.");
        return false;
    };
    if(!lock.tryLock())return fail("Another save is in progress or the folder is read-only.");
    QFileInfo info(file);
    if(info.isSymLink()||(info.exists()&&!info.isFile()))return fail("Choose a regular project file.");
    auto digest=info.exists()?fingerprint(file):QByteArray{};
    if(path==current_path_&&!current_path_.empty()&&digest!=saved_digest_)return fail("The project changed outside this tab.");
    if(info.exists()){
        if(digest.isEmpty()||!archive(file,archivePath(library_path_,file),digest))
            return fail("Could not preserve the previous version. Check free space and file permissions.");
    }
    const auto revision=doc_.revision;
    const auto id=doc_.id;
    auto result=staged_output(this,file,[snapshot=doc_.snapshot()](const auto& stage)->Result<void>{
        if(auto write=formats::save_ogd(snapshot,stage);!write)return write.error();
        auto check=formats::load_ogd(stage);
        if(!check||check.value().id!=snapshot.id||check.value().revision!=snapshot.revision||
           check.value().layers.size()!=snapshot.layers.size()||check.value().root_layer_ids!=snapshot.root_layer_ids)
            return Error{ErrorCode::IntegrityError,"The saved project could not be verified."};
        return {};
    },[&]{return doc_.id==id&&doc_.revision==revision&&(!info.exists()||fingerprint(file)==digest);});
    if(!result){
        if(result.error().code==ErrorCode::Cancelled){
            statusBar()->showMessage("Save cancelled. Original file unchanged.",5000);
            return false;
        }
        return fail(QString::fromStdString(result.error().message));
    }
    current_path_=path;
    remember_file();
    return true;
}

void MainWindow::versions(){
    if(current_path_.empty()){statusBar()->showMessage("Save this project as an OGD file to start version history.",6000);return;}
    QDir dir(archivePath(library_path_,nameOf(current_path_)));
    auto files=dir.entryInfoList({"*.ogd"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed);
    QDialog dialog(this);dialog.setWindowTitle("Version history");
    QVBoxLayout layout(&dialog);layout.setContentsMargins(20,20,20,20);layout.setSpacing(12);
    QLabel title(QFileInfo(nameOf(current_path_)).fileName());title.setTextFormat(Qt::PlainText);
    title.setStyleSheet("font-size:18px;font-weight:600");layout.addWidget(&title);
    layout.addWidget(new QLabel(files.empty()?"Your next save will preserve the current file here.":
        "Up to ten previous saves on this computer. Open a copy to compare or recover work."));
    QListWidget list;
    for(const auto& f:files)list.addItem(f.lastModified().toString("dd MMM yyyy    HH:mm:ss")+
        "      ·      "+QLocale().formattedDataSize(f.size()));
    list.setCurrentRow(0);layout.addWidget(&list);
    QDialogButtonBox buttons(QDialogButtonBox::Open|QDialogButtonBox::Cancel);
    auto* open=buttons.button(QDialogButtonBox::Open);open->setText("Open as copy");open->setEnabled(!files.empty());
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    layout.addWidget(&buttons);
    if(dialog.exec()!=QDialog::Accepted||list.currentRow()<0)return;
    auto copy=formats::load_ogd(files.at(list.currentRow()).absoluteFilePath().toStdU16String());
    if(!copy||!copy.value().validate_invariants()){QMessageBox::warning(this,"Version history","Unreadable snapshot.");return;}
    copy.value().id=generate_uuid_v4();copy.value().title+=" (restored)";
    open_design(std::move(copy.value()));
}
}
