// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "studio_art.hpp"
#include "omega/settings/settings_store.hpp"
#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonObject>

namespace omega::ui::home {
inline QStringList paths(settings::SettingsStore& db,const char* key){
    return QString::fromStdString(db.get_preference(key)).split('\n',Qt::SkipEmptyParts);
}
inline bool store(settings::SettingsStore& db,const char* key,const QStringList& list){
    return db.set_preference(key,list.join('\n').toStdString()).ok();
}
inline QString stamp(const QFileInfo& f){
    return QString::number(f.size())+"-"+QString::number(f.lastModified().toMSecsSinceEpoch());
}
inline QJsonObject previews(settings::SettingsStore& db){
    return QJsonDocument::fromJson(QByteArray::fromStdString(db.get_preference("home.previews"))).object();
}
inline void remember(settings::SettingsStore& db,const QString& file,const doc::Document& doc){
    if(file.isEmpty()||file.contains('\n'))return;
    auto recent=paths(db,"recent.projects");
    recent.removeAll(file);
    recent.prepend(file);
    recent=recent.mid(0,12);
    if(!store(db,"recent.projects",recent))return;
    const auto pins=paths(db,"home.pinned");
    auto cache=previews(db);
    for(const auto& key:cache.keys())if(!recent.contains(key)&&!pins.contains(key))cache.remove(key);
    const auto version=stamp(QFileInfo(file));
    if(cache[file].toObject()["version"].toString()!=version){
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        if(artwork_preview(doc,138).scaled(138,102,Qt::KeepAspectRatio,Qt::SmoothTransformation).save(&buffer,"PNG"))
            cache[file]=QJsonObject{{"version",version},{"png",QString::fromLatin1(buffer.data().toBase64())}};
    }
    (void)db.set_preference("home.previews",QJsonDocument(cache).toJson(QJsonDocument::Compact).toStdString());
}
inline QPixmap thumbnail(const QJsonObject& cache,const QString& file){
    const auto entry=cache.value(file).toObject();
    if(entry.value("version").toString()!=stamp(QFileInfo(file)))return {};
    QBuffer buffer;
    buffer.setData(QByteArray::fromBase64(entry.value("png").toString().toLatin1()));
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,"png");
    if(!reader.size().isValid()||reader.size().width()>138||reader.size().height()>102)return {};
    return QPixmap::fromImage(reader.read());
}
}
