// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QStringList>

namespace omega::ui::typing {
struct Script { QString name, example, letters, signs, numbers; };
extern const Script scripts[3];
struct Choice {
    QString word, reason;
};
int detectScript(QStringView text);
QString manipuri(QString input,bool toMayek);
QString mayekReading(QString word);
bool knownWord(int id,QStringView roman,QStringView displayed);
QString convert(QStringView input,int id);
QList<Choice> suggest(int id,QString roman,QString displayed,QString previous);
QString validateWords(QString data,int id);
void setWords(QString data,int id);
bool checkEngine();
}
