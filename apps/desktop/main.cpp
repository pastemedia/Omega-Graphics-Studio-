// SPDX-License-Identifier: GPL-3.0-or-later
#include "src/main_window.hpp"
#include "src/studio_art.hpp"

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
    (void)settings.open(data_dir / "settings.sqlite");
    (void)settings.seed_default_shortcuts();

    omega::recovery::SessionRecoveryManager recovery(data_dir / "recovery");
    omega::doc::Document doc = omega::doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, omega::PhysicalUnit::Millimeters}, 150.0, 150.0);

    bool recovered_session = false;
    if (!smoke_test) {
        const auto incomplete = recovery.scan_incomplete_sessions();
        if (!incomplete.empty()) {
            const auto choice = QMessageBox::question(
                nullptr, "Recover Session",
                QString("Found %1 incomplete session(s). Recover \"%2\"?")
                    .arg(incomplete.size())
                    .arg(QString::fromStdString(incomplete.front().title)));
            if (choice == QMessageBox::Yes) {
                if (auto recovered = recovery.recover_session(incomplete.front())) {
                    doc = std::move(recovered.value());
                    recovered_session = true;
                }
            }
        }
    }

    if (!smoke_test && !recovered_session && settings.get_preference("studio.welcome").empty()) {
        doc = omega::ui::studio_art(0);
        (void)settings.set_preference("studio.welcome", "seen");
    }
    int exit_code = 0;
    {
        omega::ui::MainWindow win(std::move(doc), settings, recovery, data_dir / "library", recovered_session);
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
