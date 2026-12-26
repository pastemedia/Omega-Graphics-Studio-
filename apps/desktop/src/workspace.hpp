// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "main_window.hpp"
#include <QTabWidget>

namespace omega::ui {
class Workspace final : public QTabWidget {
    friend class MainWindow;
    settings::SettingsStore& settings_;
    recovery::SessionRecoveryManager& recovery_;
    std::filesystem::path library_;
    MainWindow* page(int index) const;
    void close_tab(int index);
    void resizeEvent(QResizeEvent* event) override;
    void adapt_panels();
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void replace_text();
    void sync_campaign();
    void guide_first_design();
    void pages_dialog();
    void publication_dialog();
    bool publication_test(const QString& folder);
    static bool write_book(const QString&,const std::vector<const doc::Document*>&,int,const QString&,int,bool paired=false);
    bool book_test(const QString& file);
    bool review_pack(const QString& path,const std::vector<int>& ids,int start,const QString& footer,int source,int scope,int alternate=-1);
    void open_book();
    void checkpoint_book_links(const QString& group);
    bool load_book(const QString& file);
    doc::Document compose_page(int index, int master, int scope, int position, int total, int start,int alternate=-1,
                               const std::vector<int>& order={}) const;
    QString refresh_contents(doc::Document& out,const std::vector<int>& order,int start) const;
    bool publish(const QString& file, const std::vector<int>& order, int start, const QString& footer, int master=-1, int scope=0, const QString& profile={}, bool* cancelled=nullptr,int alternate=-1,QStringList* coverage=nullptr);
    bool save_book(const QString& file, const std::vector<int>& order, int start, const QString& footer, int master=-1, int scope=0,int alternate=-1);
public:
    void restore_book_links(const QMap<QString,QVariantMap>& links);
    void welcome();
    bool open_file(const QString& file);
    void add_project(doc::Document doc, std::filesystem::path path={}, bool recovered=false);
    Workspace(doc::Document doc, settings::SettingsStore& settings,
              recovery::SessionRecoveryManager& recovery, std::filesystem::path library, bool recovered);
    bool run_smoke_test(const std::filesystem::path& sandbox);
};
}
