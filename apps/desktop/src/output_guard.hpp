// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QCryptographicHash>
#include <QFileInfo>
#include <QSaveFile>
#include <cstdint>
#include <span>

namespace omega::ui {
// Capture the destination before expensive rendering or a modal review.
// Timestamps alone cannot distinguish same-size edits on coarse filesystems.
class OutputGuard {
    QString path_;
    bool existed_;
    bool valid_;
    QByteArray digest_;

    QByteArray digest() const {
        QFile file(path_);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!file.open(QIODevice::ReadOnly)||!hash.addData(&file)||file.error()!=QFileDevice::NoError)return {};
        return hash.result();
    }
public:
    explicit OutputGuard(const QString& file):path_(file){
        const QFileInfo info(file);
        existed_=info.exists();
        valid_=!info.isSymLink()&&(!existed_||info.isFile());
        if(valid_&&existed_){
            digest_=digest();
            valid_=!digest_.isEmpty();
        }
    }
    bool valid() const {return valid_;}
    bool unchanged() const {
        const QFileInfo now(path_);
        if(!valid_||now.isSymLink()||now.exists()!=existed_)return false;
        return !existed_||(now.isFile()&&digest()==digest_);
    }
    bool write(std::span<const uint8_t> bytes) const {
        if(!valid_||bytes.empty())return false;
        QSaveFile file(path_);
        file.setDirectWriteFallback(false);
        auto size=static_cast<qint64>(bytes.size());
        return file.open(QIODevice::WriteOnly)&&
            file.write(reinterpret_cast<const char*>(bytes.data()),size)==size&&
            unchanged()&&file.commit();
    }
};
}
