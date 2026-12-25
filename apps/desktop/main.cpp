// SPDX-License-Identifier: GPL-3.0-or-later
#include "src/main_window.hpp"

#include <QApplication>
#include <QMessageBox>
#include <QStandardPaths>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("Omega Graphics Studio");
    app.setOrganizationName("Omega");

    const std::filesystem::path data_dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation).toStdString();

    omega::settings::SettingsStore settings;
    (void)settings.open(data_dir / "settings.sqlite");
    (void)settings.seed_default_shortcuts();

    omega::recovery::SessionRecoveryManager recovery(data_dir / "recovery");
    omega::doc::Document doc = omega::doc::Document::create_from_physical(
        "Untitled", {210.0, 297.0, omega::PhysicalUnit::Millimeters}, 150.0, 150.0);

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

    omega::ui::MainWindow win(std::move(doc), settings, recovery);
    win.show();
    return app.exec();
}
