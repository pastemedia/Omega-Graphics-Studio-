// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "omega/document/layer.hpp"
#include <QPainterPath>
#include <QColor>
namespace omega::ui {
inline doc::ColorRgba paint(QColor c){return {c.redF(),c.greenF(),c.blueF(),1};}
inline QPainterPath curve(const doc::VectorPath& path){
    QPainterPath p;
    for(const auto& s:path.segments){
        switch(s.cmd){
        case doc::PathCmd::MoveTo:p.moveTo(s.x1,s.y1);break;
        case doc::PathCmd::LineTo:p.lineTo(s.x1,s.y1);break;
        case doc::PathCmd::CubicTo:p.cubicTo(s.x1,s.y1,s.x2,s.y2,s.x3,s.y3);break;
        case doc::PathCmd::Close:p.closeSubpath();break;
        }
    }
    p.setFillRule(path.fill&&path.fill->rule==doc::FillRule::EvenOdd?Qt::OddEvenFill:Qt::WindingFill);
    return p;
}
inline doc::VectorPath vector_path(const QPainterPath& p){
    doc::VectorPath result;
    QPointF start;
    for(int i=0;i<p.elementCount();++i){
        auto e=p.elementAt(i);
        if(e.isMoveTo()){start={e.x,e.y};result.move_to(e.x,e.y);}
        else if(e.isLineTo())result.line_to(e.x,e.y);
        else if(e.isCurveTo()&&i+2<p.elementCount()){
            auto a=p.elementAt(++i);auto b=p.elementAt(++i);
            result.cubic_to(e.x,e.y,a.x,a.y,b.x,b.y);e=b;
        }
        if(!e.isMoveTo()&&QPointF(e.x,e.y)==start&&(i+1==p.elementCount()||p.elementAt(i+1).isMoveTo()))result.close();
    }
    return result;
}
doc::Layer library_art(int index,QColor ink,bool mono);
bool library_test(const QString& dir);
}
