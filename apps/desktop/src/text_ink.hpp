// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "omega/document/layer.hpp"
#include <QPlainTextEdit>
#include <QTextBlock>

namespace omega::ui {
inline void load_ink(QPlainTextEdit& editor,const doc::TextPayload& text){
    editor.setUndoRedoEnabled(false);
    editor.setPlainText(QString::fromStdString(text.text_utf8));
    QTextCursor cursor(editor.document());
    std::size_t byte=0;
    int pos=0;
    auto move=[&](std::size_t next){
        pos+=int(QString::fromUtf8(text.text_utf8.data()+byte,qsizetype(next-byte)).size());
        byte=next;
        return pos;
    };
    for(auto& ink:text.inks){
        if(ink.start<byte||ink.end>text.text_utf8.size()||ink.start>=ink.end)continue;
        cursor.setPosition(move(ink.start));
        cursor.setPosition(move(ink.end),QTextCursor::KeepAnchor);
        QTextCharFormat format;
        auto c=ink.color;
        format.setForeground(QColor::fromRgbF(c.r,c.g,c.b,c.a));
        cursor.mergeCharFormat(format);
    }
    editor.setUndoRedoEnabled(true);
}
inline void store_ink(const QPlainTextEdit& editor,doc::TextPayload& text){
    text.text_utf8=editor.toPlainText().toStdString();
    text.inks.clear();
    std::size_t byte=0;
    for(auto block=editor.document()->begin();block.isValid();block=block.next(),++byte){
        for(auto it=block.begin();!it.atEnd();++it){
            auto f=it.fragment();
            auto start=byte;
            byte+=std::size_t(f.text().toUtf8().size());
            auto brush=f.charFormat().foreground();
            if(brush.style()==Qt::NoBrush)continue;
            auto c=brush.color();
            text.inks.push_back({start,byte,{c.redF(),c.greenF(),c.blueF(),c.alphaF()}});
        }
    }
}
}
