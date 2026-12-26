// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "main_window.hpp"
#include <QTabWidget>

namespace omega::ui {
class Workspace final : public QTabWidget {
    settings::SettingsStore& settings_;
    recovery::SessionRecoveryManager& recovery_;
    std::filesystem::path library_;
    MainWindow* page(int index) const;
    void close_tab(int index);
    void resizeEvent(QResizeEvent* event) override;
    void adapt_panels();
    void closeEvent(QCloseEvent* event) override;
    bool publish(const QString& file, bool numbers);
public:
    void add_project(doc::Document doc, std::filesystem::path path={}, bool recovered=false);
    Workspace(doc::Document doc, settings::SettingsStore& settings,
              recovery::SessionRecoveryManager& recovery, std::filesystem::path library, bool recovered);
    bool run_smoke_test(const std::filesystem::path& sandbox);
};
}
