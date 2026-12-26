// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
class QPlainTextEdit;
class QWidget;

namespace omega::ui {
QWidget* script_input(QPlainTextEdit& editor);
void load_typing_words();
void edit_typing_words(QWidget* parent,int language);
bool test_script_input();
}
