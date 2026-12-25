// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme_manager.hpp"

namespace omega::ui {

QString stylesheet_for_theme(settings::ThemeKind theme) {
    if (theme == settings::ThemeKind::Light) {
        return QStringLiteral(
            "QMainWindow, QDialog { background: #f2f4f7; color: #1d2430; }"
            "QMenuBar, QMenu, QToolBar, QStatusBar { background: #e6e9ef; color: #1d2430; border: 1px solid #cfd5e0; }"
            "QDockWidget::title { background: #dde2ea; padding: 4px 6px; font-weight: bold; }"
            "QListWidget, QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox {"
            "  background: #ffffff; color: #1d2430; border: 1px solid #c5ccd8; border-radius: 3px; padding: 2px;"
            "}"
            "QPushButton { background: #ffffff; color: #1d2430; border: 1px solid #b8c1d1; border-radius: 4px; padding: 4px 10px; }"
            "QPushButton:hover { background: #e8edf5; }");
    }
    return QStringLiteral(
        "QMainWindow, QDialog { background: #1e2127; color: #e6e8ec; }"
        "QMenuBar, QMenu, QToolBar, QStatusBar { background: #262a33; color: #e6e8ec; border: 1px solid #323846; }"
        "QMenu::item:selected { background: #3b6ea5; }"
        "QDockWidget { color: #e6e8ec; }"
        "QDockWidget::title { background: #2c313c; padding: 4px 6px; font-weight: bold; }"
        "QListWidget, QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox {"
        "  background: #181a20; color: #e6e8ec; border: 1px solid #3b4150; border-radius: 3px; padding: 2px;"
        "}"
        "QPushButton { background: #2f3542; color: #e6e8ec; border: 1px solid #434c5e; border-radius: 4px; padding: 4px 10px; }"
        "QPushButton:hover { background: #3b4252; }");
}

} // namespace omega::ui
