// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
class QPlainTextEdit;
class QWidget;

namespace omega::ui {
QWidget* script_input(QPlainTextEdit& editor);
bool test_script_input();
}
