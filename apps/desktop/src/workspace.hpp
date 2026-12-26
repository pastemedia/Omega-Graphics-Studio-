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
    void pages_dialog();
    bool book_test(const QString& file);
    void open_book();
    bool publish(const QString& file, const std::vector<int>& order, int start, const QString& footer);
    bool save_book(const QString& file, const std::vector<int>& order, int start, const QString& footer);
public:
    void add_project(doc::Document doc, std::filesystem::path path={}, bool recovered=false);
    Workspace(doc::Document doc, settings::SettingsStore& settings,
              recovery::SessionRecoveryManager& recovery, std::filesystem::path library, bool recovered);
    bool run_smoke_test(const std::filesystem::path& sandbox);
};
}
