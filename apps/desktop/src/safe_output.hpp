// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QPushButton>
#include "omega/prepress/preflight.hpp"
#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <filesystem>

namespace omega::ui {
inline bool same_file(const QString& a,const QString& b){
    if(a.isEmpty()||b.isEmpty())return false;
    std::error_code ec;
    return !QFileInfo(a).absoluteFilePath().compare(QFileInfo(b).absoluteFilePath(),Qt::CaseInsensitive)
        || std::filesystem::equivalent(a.toStdU16String(),b.toStdU16String(),ec);
}
inline QString output_name(QString file,const QString& ext){
    if(file.isEmpty())return {};
    auto name=QFileInfo(file).fileName();
    if(name.isEmpty()||name.endsWith('.')||name.endsWith(' ')||name.contains(':'))return {};
    auto suffix=QFileInfo(name).suffix().toLower();
    if(suffix.isEmpty())file+="."+ext;
    else if(suffix!=ext&&!(ext=="jpg"&&suffix=="jpeg")&&!(ext=="tiff"&&suffix=="tif"))return {};
    return file;
}
inline QString choose_output(QWidget* parent,QString title,QString initial,QString ext){
    for(;;){
        auto raw=QFileDialog::getSaveFileName(parent,title,initial,ext.toUpper()+" (*."+ext+")",
                                             nullptr,QFileDialog::DontConfirmOverwrite);
        if(raw.isEmpty())return {};
        auto file=output_name(raw,ext);
        if(file.isEmpty()){
            QMessageBox::warning(parent,title,"Choose a name ending in ."+ext+" or leave off the extension. No file was changed.");
            continue;
        }
        bool blocked=QFileInfo(file).isSymLink()||QFileInfo(file).isDir();
        for(auto* w:QApplication::allWidgets()){
            for(auto key:{"projectFile","bookFile"}){
                auto path=w->property(key).toString();
                if(path.isEmpty()||(w==parent&&ext=="ogd"&&path==file))continue;
                if(same_file(raw,path)||same_file(file,path))blocked=true;
            }
        }
        if(blocked){
            QMessageBox::warning(parent,title,"This name belongs to an open project, folder or link. Choose another name.");
            continue;
        }
        if(!QFileInfo::exists(file)||QMessageBox::question(parent,title,"Replace the existing file?\n"+file,
             QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)return file;
    }
}
inline QString open_error(const QString& file){
    QFile input(file);
    if(input.open(QIODevice::ReadOnly)&&input.peek(4)!="PK\003\004")
        return "This file is not an editable Omega project. For a picture, use Place image. If it was replaced, restore an earlier copy.";
    return "Cannot read "+QFileInfo(file).fileName()+". Check file permissions or restore a backup.";
}
inline QStringList text_warnings(const doc::Document& doc,bool print){
    QStringList lines;
    for(auto& f:prepress::PreflightEngine::run(doc).findings){
        if(f.code.rfind("TEXT_",0)!=0||(!print&&f.code=="TEXT_SAFE"))continue;
        lines<<QString::fromStdString(f.layer_name+" — "+f.message);
    }
    return lines;
}
inline bool confirm_text(QWidget* parent,const QStringList& problems){
    if(problems.isEmpty())return true;
    QMessageBox prompt(QMessageBox::Warning,"Check text before exporting",
        problems.mid(0,4).join("\n")+"\n\nDouble-click the text to edit it, fit it or wrap it.",
        QMessageBox::NoButton,parent);
    prompt.setTextFormat(Qt::PlainText);
    prompt.setDetailedText(problems.join("\n"));
    auto* edit=prompt.addButton("Return to edit",QMessageBox::RejectRole);
    auto* proceed=prompt.addButton("Export anyway",QMessageBox::AcceptRole);
    prompt.setDefaultButton(edit);
    prompt.exec();
    return prompt.clickedButton()==proceed;
}
}
