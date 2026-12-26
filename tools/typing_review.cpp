// SPDX-License-Identifier: GPL-3.0-or-later
// Offline reviewer worksheet. The engine supplies candidates, never ground truth.
#include "typing_engine.hpp"
#include "typing_words.hpp"
#include <QSet>
#include <QTextStream>
#include <QStringConverter>
#include <cstdio>

int main(){
    using namespace omega::ui::typing;
    QTextStream out(stdout);
    out.setEncoding(QStringConverter::Utf8);
    out<<"Script\tRoman input\tEngine output\tFirst suggestion\tReview verdict\tPreferred reading\tContext\n";
    for(int id=0;id<3;++id){
        QSet<QString> seen;
        QStringList examples;
        auto add=[&](QString token){
            if(!seen.contains(token)){examples<<token;seen.insert(token);}
        };
        for(auto row:QString::fromUtf8(words[id]).split('\n',Qt::SkipEmptyParts)){
            auto fields=row.simplified().split(' ');
            if(fields.size()<2)continue;
            auto aliases=fields.first().split(',');
            for(auto key:aliases)add(key);
            for(auto next:fields.mid(2))add(aliases.first()+" "+next);
        }
        // Deliberately exercise productive suffixes. A reviewer may reject
        // a combination as unnatural even if the engine converted it.
        if(id==0){
            for(QString stem:{"lairik","wareng","wari","wahei","saktam","ishei","nupi","nupa","macha","machu",
                              "yum","leikai","lam","sangai","numit","chahi","thabak","ming","mayek","leipak"})
                for(QString tail:{"sing","singda","singbu","singgi","singdagi"})add(stem+tail);
        }
        for(const auto& key:examples){
            auto converted=convert(key,id);
            auto candidates=suggest(id,key.section(' ',-1),converted.section(' ',-1),
                key.contains(' ')?converted.section(' ',0,-2):QString{});
            out<<scripts[id].name<<'\t'<<key<<'\t'<<converted<<'\t'
               <<(candidates.isEmpty()?QString{}:candidates.first().word)<<"\t\t\t\n";
        }
    }
    out.flush();
    return out.status()==QTextStream::Ok?0:1;
}
