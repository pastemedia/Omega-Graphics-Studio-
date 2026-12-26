// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QColor>
#include <QStringList>
namespace omega::ui {
inline QString editionName(int i){
    static const QStringList names={"Saffron","Monsoon","Indigo","Tea garden","Lacquer","Iris",
        "Orchid","Lagoon","Copper","Lime","Ocean","Ember"};
    return names.at(i/25)+QString(" %1").arg(i%25+1,2,10,QChar('0'));
}
inline QStringList editionPalette(int i){
    constexpr int hues[]{40,181,235,123,350,267,303,167,25,81,207,9};
    constexpr int harmony[]{24,148,65,180,110};
    int v=i%25,base=hues[i/25]+(v%5-2)*3,accent=base+harmony[v/5];
    auto colour=[](int hue,int sat,int val){
        return QColor::fromHsv((hue+360)%360,sat,val).name();
    };
    return {colour(base,145,48+v%5*7),colour(base-9,175,94+v%5*10),
            colour(base,125+v%5*21,200),colour(accent,168+v%5*15,239),
            colour(accent+20,80,250),colour(base,12+v%5*5,253)};
}
}
