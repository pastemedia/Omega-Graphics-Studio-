// SPDX-License-Identifier: GPL-3.0-or-later
#include "src/script_input.hpp"
#include "omega/formats/ogd_format.hpp"
#include <QPushButton>
#include "omega/typography/bundled_fonts.hpp"
#include <QFontDatabase>
#include "src/main_window.hpp"
#include "src/studio_art.hpp"
#include "src/workspace.hpp"

#include <QApplication>
#include <QLockFile>
#include <QUuid>
#include <QDir>
#include <QDateTime>
#include <QTimer>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <optional>
#include <filesystem>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    bool smoke_test = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--smoke-test") {
            smoke_test = true;
        }
    }

    QApplication app(argc, argv);
    for (auto& font : omega::typo::bundled_fonts()) {
        const auto bytes = QByteArray::fromRawData(reinterpret_cast<const char*>(font.bytes.data()),
                                                   static_cast<qsizetype>(font.bytes.size()));
        QFontDatabase::addApplicationFontFromData(bytes);
    }
    app.setApplicationName("Omega Graphics Studio");
    app.setOrganizationName("Omega");

    if(!smoke_test)omega::ui::load_typing_words();
    std::optional<QTemporaryDir> sandbox;
    if (smoke_test && !sandbox.emplace().isValid()) return 1;
    const auto data_dir = std::filesystem::path(
        (smoke_test ? sandbox->path() : QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation)).toStdU16String());

    omega::settings::SettingsStore settings;
    if (!settings.open(data_dir / "settings.sqlite")) {
        if (smoke_test) return 1;
        QMessageBox::warning(nullptr, "Settings", "Cannot open your settings database. Changes to preferences may be lost.");
    }
    (void)settings.seed_default_shortcuts();

    // Never share document recovery paths between running instances, even
    // when both have opened the same project UUID.
    QDir profile(QString::fromStdU16String(data_dir.u16string()));
    if(!profile.mkpath("."))return 1;
    auto slot=QString("recovery-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QLockFile owner(profile.filePath(slot+".lock"));
    owner.setStaleLockTime(0);
    if(!owner.tryLock()){
        QMessageBox::critical(nullptr,"Recovery unavailable","Cannot reserve a recovery folder. Check your application data permissions.");
        return 1;
    }
    omega::recovery::SessionRecoveryManager recovery(profile.filePath(slot).toStdU16String());
    omega::doc::Document doc = omega::doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, omega::PhysicalUnit::Millimeters}, 150.0, 150.0);
    std::vector<omega::doc::Document> additional;
    bool recovered_session = false;
    if(!smoke_test){
        for(const auto& name:profile.entryList({"recovery","recovery-*"},QDir::Dirs|QDir::NoSymLinks)){
            if(name==slot)continue;
            QLockFile claim(profile.filePath(name+".lock"));
            claim.setStaleLockTime(0);
            if(!claim.tryLock())continue;
            omega::recovery::SessionRecoveryManager previous(profile.filePath(name).toStdU16String());
            for(const auto& session:previous.scan_incomplete_sessions()){
                auto stamp=QFileInfo(QString::fromStdU16String(session.checkpoint_path.u16string())).lastModified();
                auto legacy=QFileInfo(QString::fromStdU16String(session.wal_path.u16string())).size()>0;
                auto recovered=previous.recover_session(session);
                std::error_code ec;
                auto path=session.session_dir/"typing.ogd";
                std::optional<omega::doc::Document> draft;
                QString preview;
                if(std::filesystem::exists(path,ec)){
                    auto candidate=omega::formats::load_ogd(path);
                    if(candidate&&candidate.value().id==session.document_id&&
                       (!recovered||candidate.value().revision==recovered.value().revision)){
                        draft=std::move(candidate.value());
                        for(auto& [id,layer]:draft->layers){
                            if(layer.common.kind!=omega::doc::LayerKind::Text)continue;
                            auto* old=recovered?recovered.value().find_layer(id):nullptr;
                            if(!old||old->text.text_utf8!=layer.text.text_utf8){
                                preview=QString::fromStdString(layer.text.text_utf8).simplified().left(80);
                                break;
                            }
                        }
                        if(preview.isEmpty())preview="Text formatting changes";
                    }
                }
                if(!draft&&recovered&&!legacy&&session.title=="Untitled"&&session.original_ogd_path.empty()&&recovered.value().layers.empty()&&recovered.value().revision==session.checkpoint_revision){
                    (void)previous.end_session_clean(session.document_id);continue;
                }
                QString question=QString("Recover “%1” in a new tab?\nLast checkpoint %2\nUndo history starts fresh.")
                    .arg(session.original_ogd_path.empty()?QString::fromStdString(session.title):QString::fromStdU16String(session.original_ogd_path.filename().u16string()),stamp.toString(Qt::ISODate));
                if(legacy)question+="\nOlder recovery logs may omit recent edits or images. Check all layers.";
                if(draft){
                    QMessageBox box(QMessageBox::Question,"Recover Session",question+"\nUnfinished text · "+preview,QMessageBox::Cancel);
                    box.setTextFormat(Qt::PlainText);
                    auto* use=box.addButton("Include draft",QMessageBox::AcceptRole);
                    auto* base=box.addButton("Last committed",QMessageBox::ActionRole);
                    base->setEnabled(bool(recovered));
                    box.setDefaultButton(use);
                    box.exec();
                    if(box.clickedButton()==use)recovered=std::move(*draft);
                    else if(box.clickedButton()!=base)continue;
                }else if(QMessageBox::question(nullptr,"Recover Session",question)!=QMessageBox::Yes)continue;
                if(!recovered){QMessageBox::warning(nullptr,"Recovery","Cannot read the checkpoint. The original was kept.");continue;}
                auto next=std::move(recovered.value());
                next.id=omega::generate_uuid_v4();
                if(recovery.begin_session(next))(void)previous.end_session_clean(session.document_id);
                if(recovered_session)additional.push_back(std::move(next));
                else doc=std::move(next);
                recovered_session=true;
            }
            profile.rmdir(name);
        }
    }
    int exit_code = 0;
    {
        omega::ui::Workspace win(std::move(doc), settings, recovery, data_dir / "library", recovered_session);
        for(auto& d:additional)win.add_project(std::move(d),{},true);
        if(!smoke_test){
            for(const auto& argument:app.arguments().mid(1)){
                if(!argument.startsWith('-'))win.open_file(argument);
            }
        }
        win.show();
        if(!smoke_test&&!recovered_session&&app.arguments().size()==1&&settings.get_preference("welcome.show")!="no")
            QTimer::singleShot(0,&win,&omega::ui::Workspace::welcome);
        QApplication::processEvents();
        if (smoke_test) {
            const bool ok = omega::ui::test_script_input() && win.run_smoke_test(data_dir);
            std::cout << (ok ? "omega-desktop smoke-test OK\n" : "omega-desktop smoke-test FAILED\n");
            exit_code = ok ? 0 : 1;
        } else {
            exit_code = app.exec();
        }
    }

    profile.rmdir(slot);
    return exit_code;
}
