// SPDX-License-Identifier: GPL-3.0-or-later
#include "src/main_window.hpp"
#include "src/studio_art.hpp"
#include "src/workspace.hpp"

#include <QApplication>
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
    app.setApplicationName("Omega Graphics Studio");
    app.setOrganizationName("Omega");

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

    omega::recovery::SessionRecoveryManager recovery(data_dir / "recovery");
    omega::doc::Document doc = omega::doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, omega::PhysicalUnit::Millimeters}, 150.0, 150.0);

    std::vector<omega::doc::Document> additional;
    bool recovered_session = false;
    if (!smoke_test) {
        const auto incomplete = recovery.scan_incomplete_sessions();
        for(const auto& session:incomplete) {
            if(QMessageBox::question(nullptr,"Recover Session",
                QString("Recover “%1” in a project tab?").arg(QString::fromStdString(session.title)))!=QMessageBox::Yes)continue;
            if(auto recovered=recovery.recover_session(session)){
                if(recovered_session)additional.push_back(std::move(recovered.value()));
                else doc=std::move(recovered.value());
                recovered_session=true;
            }else QMessageBox::warning(nullptr,"Recovery","Could not open the checkpoint.");
        }
    }

    if (!smoke_test && !recovered_session && settings.get_preference("studio.welcome").empty()) {
        doc = omega::ui::studio_art(0);
        (void)settings.set_preference("studio.welcome", "seen");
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
        QApplication::processEvents();
        if (smoke_test) {
            const bool ok = win.run_smoke_test(data_dir);
            std::cout << (ok ? "omega-desktop smoke-test OK\n" : "omega-desktop smoke-test FAILED\n");
            exit_code = ok ? 0 : 1;
        } else {
            exit_code = app.exec();
        }
    }

    return exit_code;
}
