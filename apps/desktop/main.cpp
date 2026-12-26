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
#include <QDialogButtonBox>
#include <QDialog>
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
                auto legacy=QFileInfo(QString::fromStdU16String(session.wal_path.u16string())).size()>0;
                bool fallback=false;
                auto recovered=previous.recover_session(session,&fallback);
                std::error_code ec;
                auto path=session.session_dir/"typing.ogd";
                std::optional<omega::doc::Document> draft;
                QString preview;
                if(std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec))){
                    auto candidate=omega::formats::load_ogd(path);
                    if(candidate&&candidate.value().id==session.document_id&&
                       candidate.value().validate_invariants()&&(!recovered||candidate.value().revision==recovered.value().revision||
                        (fallback&&candidate.value().revision==session.checkpoint_revision))){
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
                if(!draft&&recovered&&!fallback&&!legacy&&session.previous_path.empty()&&
                   session.title=="Untitled"&&session.original_ogd_path.empty()&&
                   recovered.value().layers.empty()&&recovered.value().revision==0&&
                   recovered.value().guides.empty()&&recovered.value().artboards.size()<=1){
                    (void)previous.end_session_clean(session.document_id);continue;
                }
                if(!draft&&!recovered){
                    QMessageBox::warning(nullptr,"Recovery","No readable checkpoint was found. The recovery folder was kept.\n"+
                        QString::fromStdU16String(session.session_dir.u16string()));
                    continue;
                }
                QDialog dialog;
                dialog.setWindowTitle("Recover artwork");
                QVBoxLayout body(&dialog);
                body.setContentsMargins(22,18,22,18);body.setSpacing(12);
                auto addText=[&](QString text){
                    auto* label=new QLabel(text);
                    label->setTextFormat(Qt::PlainText);label->setWordWrap(true);
                    label->setFixedWidth(420);body.addWidget(label);return label;
                };
                const auto& initial=draft?*draft:recovered.value();
                auto* nameLabel=addText(session.original_ogd_path.empty()?QString::fromStdString(initial.title):
                    QString::fromStdU16String(session.original_ogd_path.filename().u16string()));
                auto font=nameLabel->font();font.setBold(true);font.setPointSize(14);nameLabel->setFont(font);
                if(fallback)addText("The newest checkpoint is unreadable. An earlier copy is available. Recent edits may be missing.");
                if(legacy)addText("Older recovery logs can omit edits or images. Check all layers.");
                QComboBox versions;
                versions.setAccessibleName("Recovery version");
                if(draft)versions.addItem("Unfinished typing",0);
                if(recovered)versions.addItem(fallback?"Earlier checkpoint":"Last committed edit",1);
                if(!fallback&&recovered&&!session.previous_path.empty())versions.addItem("Previous checkpoint",2);
                body.addWidget(&versions);
                QLabel artwork;artwork.setAlignment(Qt::AlignCenter);artwork.setFixedSize(420,206);
                artwork.setStyleSheet("background:#20252e;border-radius:6px");body.addWidget(&artwork);
                auto* details=addText({});
                addText("Opens an unsaved copy with fresh undo history. Save it under a new name. Later keeps this recovery for next time.");
                QDialogButtonBox buttons;
                auto* restore=buttons.addButton("Recover copy",QDialogButtonBox::AcceptRole);
                buttons.addButton("Later",QDialogButtonBox::RejectRole);body.addWidget(&buttons);
                restore->setDefault(true);
                QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
                QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
                std::optional<omega::doc::Document> older;
                omega::doc::Document* selected=nullptr;
                auto select=[&]{
                    const int index=versions.currentData().toInt();
                    if(index==2&&!older){
                        auto copy=omega::formats::load_ogd(session.previous_path);
                        if(copy&&copy.value().id==session.document_id&&copy.value().validate_invariants())
                            older=std::move(copy.value());
                    }
                    selected=index==0?&*draft:index==1?&recovered.value():older?&*older:nullptr;
                    restore->setEnabled(selected!=nullptr);
                    artwork.clear();
                    if(!selected){details->setText("This copy is unreadable. Choose another version.");return;}
                    restore->setText(index==2||(draft&&index!=0)?"Recover and keep newer":"Recover copy");
                    auto file=index==0?path:(fallback||index==2)?session.previous_path:session.checkpoint_path;
                    auto time=QFileInfo(QString::fromStdU16String(file.u16string())).lastModified();
                    auto image=omega::ui::artwork_preview(*selected,410);
                    artwork.setPixmap(image.scaled(400,194,Qt::KeepAspectRatio,Qt::SmoothTransformation));
                    details->setText(QString("%1   ·   Revision %2   ·   Layers %3").arg(time.toString("dd MMM yyyy  HH:mm:ss"))
                        .arg(selected->revision).arg(selected->layers.size())+(index==0?"\n"+preview:QString()));
                };
                QObject::connect(&versions,&QComboBox::currentIndexChanged,&dialog,select);
                select();
                if(dialog.exec()!=QDialog::Accepted||!selected)continue;
                auto next=std::move(*selected);
                next.id=omega::generate_uuid_v4();
                // Opening an older state must never discard a newer edit or typing draft.
                const bool keepNewer=versions.currentData().toInt()==2||(draft&&versions.currentData().toInt()!=0);
                if(recovery.begin_session(next)&&!keepNewer)(void)previous.end_session_clean(session.document_id);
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
