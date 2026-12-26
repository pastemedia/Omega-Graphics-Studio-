// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "omega/foundation/result.hpp"
#include <QFileInfo>
#include <QProgressDialog>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <chrono>
#include <filesystem>
#include <future>

namespace omega::ui {
// The renderer owns only a document snapshot and a private destination.
// Keep the original file intact until the worker finishes and the GUI
// accepts the result. A cancelled job drains before its scratch directory dies.
template<class Writer, class Guard>
Result<void> staged_output(QWidget* owner,const QString& file,Writer writer,Guard unchanged){
    const QFileInfo original(file);
    if(original.isSymLink()||(original.exists()&&!original.isFile()))
        return Error{ErrorCode::IoError,"Choose a regular file."};
    QTemporaryDir temp(original.absolutePath()+"/.omega-output-XXXXXX");
    if(!temp.isValid())return Error{ErrorCode::IoError,"Cannot create the working folder. Check permissions."};
    auto stage=temp.filePath("output."+original.suffix());
    try{
        auto job=std::async(std::launch::async,[writer=std::move(writer),stage]()mutable{
            return writer(std::filesystem::path(stage.toStdU16String()));
        });
        using namespace std::chrono_literals;
        if(job.wait_for(120ms)!=std::future_status::ready){
            QProgressDialog progress("Preparing "+original.fileName(),"Cancel",0,0,owner);
            progress.setWindowModality(Qt::ApplicationModal);
            progress.setMinimumDuration(0);
            QTimer poll;
            QObject::connect(&poll,&QTimer::timeout,&progress,[&]{
                if(job.wait_for(0ms)==std::future_status::ready)progress.accept();
            });
            poll.start(35);
            const auto decision=progress.exec();
            poll.stop();
            if(decision!=QDialog::Accepted){
                progress.setLabelText("Cancelling safely…");
                progress.setCancelButton(nullptr);
                if(job.wait_for(0ms)!=std::future_status::ready){
                    poll.start(35);
                    progress.exec();
                    poll.stop();
                }
                return Error{ErrorCode::Cancelled,"Cancelled. The destination is unchanged."};
            }
        }
        auto outcome=job.get();
        if(!outcome)return outcome.error();
        QFile input(stage);
        QSaveFile output(file);
        output.setDirectWriteFallback(false);
        if(!input.open(QIODevice::ReadOnly)||!input.size()||!output.open(QIODevice::WriteOnly))
            return Error{ErrorCode::IoError,"Cannot open output. Check file permissions and free space."};
        while(!input.atEnd()){
            auto bytes=input.read(1024*1024);
            if(bytes.isEmpty()||output.write(bytes)!=bytes.size())
                return Error{ErrorCode::IoError,"Write failed. Check free space."};
        }
        if(input.error()!=QFileDevice::NoError||output.size()!=input.size())
            return Error{ErrorCode::IoError,"Could not finish copying the output."};
        QFileInfo now(file);
        if(now.isSymLink()||now.exists()!=original.exists()||
           (now.exists()&&(now.size()!=original.size()||now.lastModified()!=original.lastModified()))||!unchanged())
            return Error{ErrorCode::StaleRevision,"The destination changed while preparing the file."};
        if(!output.commit())return Error{ErrorCode::IoError,"Could not commit the output file."};
        return {};
    }catch(const std::exception&){
        return Error{ErrorCode::WorkerFailure,"Output failed. Check available memory and storage."};
    }
}
}
