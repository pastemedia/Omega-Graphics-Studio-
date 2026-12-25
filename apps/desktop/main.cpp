// SPDX-License-Identifier: GPL-3.0-or-later
#include "src/main_window.hpp"

#include <QApplication>
#include <QMessageBox>
#include <QStandardPaths>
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

    const std::filesystem::path data_dir =
        smoke_test
            ? (std::filesystem::temp_directory_path() / "omega_desktop_smoke")
            : std::filesystem::path(
                  QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdString());
    if (smoke_test) {
        std::error_code ec;
        std::filesystem::remove_all(data_dir, ec);
    }

    omega::settings::SettingsStore settings;
    (void)settings.open(data_dir / "settings.sqlite");
    (void)settings.seed_default_shortcuts();

    omega::recovery::SessionRecoveryManager recovery(data_dir / "recovery");
    omega::doc::Document doc = omega::doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, omega::PhysicalUnit::Millimeters}, 150.0, 150.0);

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
                }
            }
        }
    }

    int exit_code = 0;
    {
        omega::ui::MainWindow win(std::move(doc), settings, recovery);
        win.show();
        QApplication::processEvents();
        if (smoke_test) {
            const bool ok = win.run_smoke_test();
            std::cout << (ok ? "omega-desktop smoke-test OK\n" : "omega-desktop smoke-test FAILED\n");
            exit_code = ok ? 0 : 1;
        } else {
            exit_code = app.exec();
        }
    }

    if (smoke_test) {
        std::error_code ec;
        std::filesystem::remove_all(data_dir, ec);
    }
    return exit_code;
}
