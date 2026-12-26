// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme_manager.hpp"

namespace omega::ui {

QString stylesheet_for_theme(settings::ThemeKind theme) {
    if (theme == settings::ThemeKind::Light) {
        return QStringLiteral(
            "QMainWindow, QDialog { background: #f3f5f8; color: #1c222d; }"
            "QMenuBar { background: #e8ecf2; color: #1c222d; border-bottom: 1px solid #cdd5e1; padding: 2px; }"
            "QMenuBar::item:selected { background: #d5dfef; border-radius: 3px; }"
            "QMenu { background: #ffffff; color: #1c222d; border: 1px solid #c5cddb; }"
            "QMenu::item:selected { background: #2563eb; color: #ffffff; }"
            "QToolBar { background: #eaedf3; color: #1c222d; border: 1px solid #d0d7e3; spacing: 3px; padding: 3px; }"
            "QToolButton { background: transparent; color: #1c222d; border: 1px solid transparent; border-radius: 4px; padding: 4px 6px; }"
            "QToolButton:hover { background: #dce3ef; }"
            "QToolButton:checked { background: #2563eb; color: #ffffff; border-color: #1d4ed8; }"
            "QStatusBar { background: #e8ecf2; color: #364152; border-top: 1px solid #cdd5e1; }"
            "QDockWidget { color: #1c222d; }"
            "QDockWidget::title { background: #dfe5ef; padding: 5px 8px; font-weight: 600; border-bottom: 1px solid #cbd3e0; }"
            "QTabBar::tab { background: #e1e6ef; color: #344054; padding: 5px 10px; border: 1px solid #cbd3e0; border-bottom: none; }"
            "QTabBar::tab:selected { background: #ffffff; color: #1d4ed8; font-weight: 600; }"
            "QComboBox QAbstractItemView { background: white; color: #1c222d; selection-background-color: #2563eb; selection-color: white; }"
            "QListWidget, QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox {"
            "  background: #ffffff; color: #1c222d; border: 1px solid #c5ccd8; border-radius: 4px; padding: 3px 5px;"
            "}"
            "QPushButton { background: #ffffff; color: #1c222d; border: 1px solid #b8c2d2; border-radius: 4px; padding: 4px 10px; }"
            "QPushButton:hover { background: #e8eef8; border-color: #93a7c7; }"
            "QPushButton:checked { background: #2563eb; color: #ffffff; border-color: #1d4ed8; }"
            "QSlider::groove:horizontal { height: 4px; background: #cbd5e1; border-radius: 2px; }"
            "QSlider::sub-page:horizontal { background: #2563eb; border-radius: 2px; }"
            "QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; background: #2563eb; border: 1px solid #1d4ed8; }"
            "QScrollBar:vertical { background: #edf0f5; width: 8px; margin: 0; }"
            "QScrollBar::handle:vertical { background: #b8c2d2; border-radius: 4px; min-height: 20px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }");
    }
    return QStringLiteral(
        "QMainWindow, QDialog { background: #191c22; color: #e6e9ef; }"
        "QMenuBar { background: #1f232b; color: #e6e9ef; border-bottom: 1px solid #2d3340; padding: 2px; }"
        "QMenuBar::item:selected { background: #2d3544; border-radius: 3px; }"
        "QMenu { background: #22262e; color: #e6e9ef; border: 1px solid #353c4a; }"
        "QMenu::item:selected { background: #3b82f6; color: #ffffff; }"
        "QToolBar { background: #22262e; color: #e6e9ef; border: 1px solid #2e3440; spacing: 3px; padding: 3px; }"
        "QToolButton { background: transparent; color: #d8dee9; border: 1px solid transparent; border-radius: 4px; padding: 4px 6px; }"
        "QToolButton:hover { background: #2f3644; color: #ffffff; }"
        "QToolButton:checked { background: #3b82f6; color: #ffffff; border-color: #2563eb; }"
        "QStatusBar { background: #1f232b; color: #b5bcc9; border-top: 1px solid #2d3340; }"
        "QDockWidget { color: #e6e9ef; }"
        "QDockWidget::title { background: #2a2f3a; padding: 5px 8px; font-weight: 600; border-bottom: 1px solid #353c4a; }"
        "QTabBar::tab { background: #20242c; color: #a7b0c0; padding: 5px 10px; border: 1px solid #2e3440; border-bottom: none; }"
        "QTabBar::tab:selected { background: #2a2f3a; color: #60a5fa; font-weight: 600; }"
        "QComboBox QAbstractItemView { background: #22262e; color: #e6e9ef; selection-background-color: #5549ad; selection-color: white; }"
        "QListWidget, QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox {"
        "  background: #14171c; color: #e6e9ef; border: 1px solid #353c4a; border-radius: 4px; padding: 3px 5px;"
        "}"
        "QListWidget::item:selected { background: #2b4c7e; color: #ffffff; }"
        "QPushButton { background: #2c323e; color: #e6e9ef; border: 1px solid #3e4656; border-radius: 4px; padding: 4px 10px; }"
        "QPushButton:hover { background: #373f4f; border-color: #526078; }"
        "QPushButton:checked { background: #3b82f6; color: #ffffff; border-color: #2563eb; }"
        "QSlider::groove:horizontal { height: 4px; background: #353c4a; border-radius: 2px; }"
        "QSlider::sub-page:horizontal { background: #3b82f6; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; background: #60a5fa; border: 1px solid #2563eb; }"
        "QScrollBar:vertical { background: #191c22; width: 8px; margin: 0; }"
        "QScrollBar::handle:vertical { background: #3b4252; border-radius: 4px; min-height: 20px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QGroupBox { border: 1px solid #313744; border-radius: 5px; margin-top: 8px; padding-top: 8px; font-weight: 600; color: #c8d0dc; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }");
}

} // namespace omega::ui
