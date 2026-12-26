// SPDX-License-Identifier: GPL-3.0-or-later
#include "typing_engine.hpp"
#include "typing_words.hpp"
#include <QHash>
#include <QSet>

#include <algorithm>

namespace omega::ui::typing {
const Script scripts[] = {
    {"Meitei Mayek", "meitei mayek", "ꯀꯁꯂꯃꯄꯅꯆꯇꯈꯉꯊꯋꯌꯍꯎꯏꯐꯑꯒꯓꯔꯕꯖꯗꯘꯙꯚ",
     "ꯛꯜꯝꯞꯟꯠꯡꯢꯣꯤꯥꯦꯧꯨꯩꯪ꯫꯬꯭", "꯰꯱꯲꯳꯴꯵꯶꯷꯸꯹"},
    {"Bengali", "aami bangla", "কখগঘঙচছজঝঞটঠডঢণতথদধনপফবভমযরলশষসহড়ঢ়য়ৎৰৱ",
     "অআইঈউঊঋএঐওঔািীুূৃেৈোৌ্ঁংঃ়।", "০১২৩৪৫৬৭৮৯"},
    {"Hindi", "namaste hindii", "कखगघङचछजझञटठडढणतथदधनपफबभमयरलवशषसहळक़ख़ग़ज़ड़ढ़फ़",
     "अआइईउऊऋएऐओऔािीुूृेैोौ्ँंः़।", "०१२३४५६७८९"}
};

// Case distinguishes dental and retroflex letters. Keep the longest matching token.
struct Token { QString roman, mayek, bengali, hindi; };
const Token consonants[] = {
    {"k","ꯀ","ক","क"},{"kh","ꯈ","খ","ख"},{"g","ꯒ","গ","ग"},{"gh","ꯘ","ঘ","घ"},
    {"ng","ꯉ","ঙ","ङ"},{"ch","ꯆ","চ","च"},{"chh","ꯆ","ছ","छ"},{"j","ꯖ","জ","ज"},
    {"jh","ꯓ","ঝ","झ"},{"ny","","ঞ","ञ"},{"T","","ট","ट"},{"Th","","ঠ","ठ"},
    {"D","","ড","ड"},{"Dh","","ঢ","ढ"},{"N","","ণ","ण"},{"t","ꯇ","ত","त"},
    {"th","ꯊ","থ","थ"},{"d","ꯗ","দ","द"},{"dh","ꯙ","ধ","ध"},{"n","ꯅ","ন","न"},
    {"p","ꯄ","প","प"},{"ph","ꯐ","ফ","फ"},{"b","ꯕ","ব","ब"},{"bh","ꯚ","ভ","भ"},
    {"m","ꯃ","ম","म"},{"y","ꯌ","য","य"},{"r","ꯔ","র","र"},{"l","ꯂ","ল","ल"},
    {"w","ꯋ","ৱ","व"},{"v","ꯋ","ভ","व"},{"sh","ꯁ","শ","श"},{"Sh","","ষ","ष"},
    {"s","ꯁ","স","स"},{"h","ꯍ","হ","ह"},{"f","ꯐ","ফ","फ़"},{"z","","জ","ज़"},
    {"c","ꯆ","চ","च"},{"x","ꯛꯁ","ক্ষ","क्ष"},{"q","ꯀ","ক","क़"},
    {"z","ꯖ","",""},{"ksh","","ক্ষ","क्ष"},{"gy","","জ্ঞ","ज्ञ"}
};
const Token vowels[] = {
    {"a","ꯑ","অ","अ"},{"aa","ꯑꯥ","আ","आ"},{"i","ꯏ","ই","इ"},{"ii","ꯏ","ঈ","ई"},
    {"ee","ꯏ","ঈ","ई"},{"u","ꯎ","উ","उ"},{"uu","ꯎ","ঊ","ऊ"},{"oo","ꯎ","ঊ","ऊ"},
    {"e","ꯑꯦ","এ","ए"},{"ai","ꯑꯩ","ঐ","ऐ"},{"ei","ꯑꯩ","ঐ","ऐ"},
    {"o","ꯑꯣ","ও","ओ"},{"au","ꯑꯧ","ঔ","औ"},{"ou","ꯑꯧ","ঔ","औ"},{"Ri","","ঋ","ऋ"}
};
const QString marks[] = {" ꯥꯤꯤꯤꯨꯨꯨꯦꯩꯩꯣꯧꯧ"," ািীীুূূেৈৈোৌৌৃ"," ािीीुूूेैैोौौृ"};
QString value(const Token& t,int id) {
    return id==0?t.mayek:id==1?t.bengali:t.hindi;
}

static QString phonetic(QStringView input,int id) {
    QString out;
    bool pending=false;
    auto closeSyllable=[&]{
        if(pending && id==0){
            auto pos=QStringLiteral("ꯀꯂꯃꯄꯅꯇꯉ").indexOf(out.back());
            if(pos>=0)out.back()=QChar(static_cast<ushort>(0xabdb+pos));
        }
        pending=false;
    };
    while(!input.isEmpty()){
        const Token* token=nullptr;
        auto consider=[&](const Token& t){
            if((!token||t.roman.size()>token->roman.size()) && input.startsWith(t.roman)
                && !value(t,id).isEmpty())token=&t;
        };
        for(const auto& c:consonants)consider(c);
        int vowel=-1;
        for(int i=0;i<int(std::size(vowels));++i){
            consider(vowels[i]);
            if(token==&vowels[i])vowel=i;
        }
        if(!token){
            QChar ch=input.front();
            input=input.sliced(1);
            if(ch=='~'){
                out+=id==0?"꯭":id==1?"্":"्";
                pending=false;
                continue;
            }
            closeSyllable();
            if(ch>='0'&&ch<='9')out+=scripts[id].numbers.at(ch.digitValue());
            else if(ch=='M')out+=id==0?"ꯪ":id==1?"ং":"ं";
            else if(ch=='|')out+=id==0?"꯫":"।";
            else if(ch!='\'')out+=ch;
            continue;
        }
        input=input.sliced(token->roman.size());
        if(vowel>=0){
            if(!pending)out+=value(*token,id);
            else if(vowel>0)out+=marks[id][vowel];
            pending=false;
        }else if(id==1 && token->roman=="ng" && (input.isEmpty() || !QStringLiteral("aeiou").contains(input.front()))){
            out+="ং";
            pending=false;
        }else{
            if(id==0)closeSyllable();
            else if(pending)out+=id==1?"্":"्";
            out+=value(*token,id);
            pending=true;
        }
    }
    closeSyllable();
    return out;
}

namespace {
struct Entry {
    QString key, text;
    QStringList followers;
};
struct Dictionary {
    QList<Entry> entries;
    QHash<QString,QString> preferred;
    QHash<QString,QStringList> next;
};
Dictionary dictionaries[3];
const Dictionary& dictionary(int id) {
    if(dictionaries[id].entries.isEmpty())setWords({},id);
    return dictionaries[id];
}

bool asciiLetter(QChar c){
    return c.unicode()<128 && c.isLetter();
}

// Bound work per keystroke. One edit includes swapping two adjacent letters.
int distance(QStringView a,QStringView b,int limit) {
    if(a.size()>48||b.size()>48||std::abs(a.size()-b.size())>limit)return limit+1;
    int prev2[49]{},prev[49]{},row[49]{};
    for(int j=0;j<=b.size();++j)prev[j]=j;
    for(int i=1;i<=a.size();++i){
        row[0]=i;
        int best=i;
        for(int j=1;j<=b.size();++j){
            row[j]=std::min({prev[j]+1,row[j-1]+1,prev[j-1]+(a[i-1]!=b[j-1])});
            if(i>1&&j>1&&a[i-1]==b[j-2]&&a[i-2]==b[j-1])
                row[j]=std::min(row[j],prev2[j-2]+1);
            best=std::min(best,row[j]);
        }
        if(best>limit)return limit+1;
        std::copy_n(prev,b.size()+1,prev2);
        std::copy_n(row,b.size()+1,prev);
    }
    return prev[b.size()];
}
}

QString validateWords(QString data,int id){
    const auto lines=data.split('\n');
    if(lines.size()>501||data.size()>40000)return "Use up to 500 entries.";
    QSet<QString> seen;
    const QChar::Script script[]={QChar::Script_MeeteiMayek,QChar::Script_Bengali,QChar::Script_Devanagari};
    int n=0;
    for(auto line:lines){
        ++n;
        auto pair=line.simplified().split(' ');
        if(line.trimmed().isEmpty())continue;
        if(pair.size()<2||pair.size()>9||pair[0].size()>40||pair.mid(1).join(" ").size()>96||
           !std::all_of(pair[0].begin(),pair[0].end(),asciiLetter))
            return QString("Line %1 needs a Roman key and one to eight words (96 characters maximum).").arg(n);
        if(seen.contains(pair[0].toLower()))return QString("Duplicate key on line %1.").arg(n);
        seen.insert(pair[0].toLower());
        for(const auto& word:pair.mid(1)){
            if(!word.front().isLetter())return QString("Start the spelling with a letter on line %1.").arg(n);
            for(QChar c:word){
                if(c.unicode()==0x200c||c.unicode()==0x200d)continue;
                if(c.script()!=script[id]||(!c.isLetter()&&!c.isMark()))
                    return QString("Check the %1 spelling on line %2.").arg(scripts[id].name).arg(n);
            }
        }
    }
    return {};
}

void setWords(QString data,int id){
    Dictionary d;
    if(!data.isEmpty()&&!validateWords(data,id).isEmpty())data.clear();
    for(const auto& line:data.split('\n',Qt::SkipEmptyParts)){
        auto fields=line.simplified().split(' ');
        if(fields.size()<2)continue;
        auto key=fields.takeFirst().toLower();
        auto text=fields.join(' ').normalized(QString::NormalizationForm_C);
        d.preferred.insert(key,text);
        d.entries.append(Entry{key,text,{}});
    }
    data=QString::fromUtf8(words[id]);
    for(const auto& line:data.split('\n',Qt::SkipEmptyParts)){
        auto fields=line.simplified().split(' ');
        if(fields.size()<2)continue;
        auto aliases=fields.takeFirst().toLower().split(',');
        auto text=fields.takeFirst().normalized(QString::NormalizationForm_C);
        for(const auto& key:aliases){
            if(!d.preferred.contains(key))d.preferred.insert(key,text);
            d.entries.append(Entry{key,text,fields});
        }
    }
    for(const auto& e:d.entries)
        for(const auto& key:e.followers)
            if(d.preferred.contains(key)&&!d.next[e.text].contains(d.preferred[key]))
                d.next[e.text].append(d.preferred[key]);
    dictionaries[id]=std::move(d);
}

// Independent look-ahead spelling rules for Roman words. Compare with the
// Latin input direction in Mayek AI's MayekScript (see NOTICE.md).
QString mayekReading(QString word){
    if(word.isEmpty()||word.size()>128)return {};
    if(!std::all_of(word.begin(),word.end(),asciiLetter)){
        QString result;
        int begin=0;
        for(int i=0;i<word.size();++i){
            if(asciiLetter(word[i]))continue;
            if(word[i]<'0'||word[i]>'9')return {};
            result+=mayekReading(word.mid(begin,i-begin));
            result+=scripts[0].numbers[word[i].digitValue()];
            begin=i+1;
        }
        return result+mayekReading(word.mid(begin));
    }
    word=word.toLower();
    struct Sound {QString key,letter; int vowel=-1;};
    QList<Sound> sounds;
    QStringView rest(word);
    while(!rest.isEmpty()){
        Sound sound;
        for(const auto& c:consonants){
            if(!c.mayek.isEmpty()&&c.roman.size()>sound.key.size()&&rest.startsWith(c.roman))
                sound={c.roman,c.mayek};
        }
        for(int i=0;i<int(std::size(vowels));++i){
            const auto& v=vowels[i];
            if(v.roman=="ai"||v.roman=="au"||v.roman=="ii"||v.roman=="uu")continue;
            if(!v.mayek.isEmpty()&&v.roman.size()>sound.key.size()&&rest.startsWith(v.roman))
                sound={v.roman,v.mayek,i};
        }
        if(sound.key=="q")sound={rest.startsWith(u"qu")?"qu":"q","ꯀ꯭ꯋ"};
        if(sound.key=="x")sound.letter="ꯀ꯭ꯁ";
        if(sound.key=="v")sound.letter="ꯚ";
        if(sound.key.isEmpty())return {};
        rest=rest.sliced(sound.key.size());
        sounds.append(sound);
    }
    // The following glide or liquid determines whether an explicit linker
    // is needed. A vowel following a final restores its full consonant.
    static const QHash<QString,QStringList> joins={
        {"r",{"b","dh","f","g","j","kh","p","ph","t","th"}},
        {"w",{"k","kh","s","sh"}},{"y",{"dh","g","j","k","n","p","s","sh","v"}}
    };
    QString result;
    bool previousFinal=false;
    for(qsizetype i=0;i<sounds.size();++i){
        const auto& current=sounds[i];
        auto* prev=i?&sounds[i-1]:nullptr;
        auto* next=i+1<sounds.size()?&sounds[i+1]:nullptr;
        if(current.vowel>=0){
            if(prev&&prev->vowel<0){
                if(current.vowel)result+=marks[0][current.vowel];
                else if(next&&next->vowel>0&&next->key!="aa"&&next->key!="e"&&
                        next->key!="ei"&&next->key!="ou")result+="ꯥ";
            }else result+=current.letter;
            previousFinal=false;
            continue;
        }
        bool joined=prev&&joins.value(current.key).contains(prev->key);
        if(joined)result+="꯭";
        bool closed=!next||(next->vowel<0&&!joins.value(next->key).contains(current.key));
        // A second adjacent vowel is written as a full letter, so a closing
        // ng takes Nung here too (as in the Roman sequence "aing").
        const bool pair=i>=2&&prev->vowel>=0&&sounds[i-2].vowel>=0;
        bool nasal=closed&&current.key=="ng"&&prev&&(prev->key=="a"||prev->vowel<0||pair);
        auto final=QStringLiteral("ꯀꯂꯃꯄꯅꯇꯉ").indexOf(current.letter);
        previousFinal=prev&&!joined&&closed&&!previousFinal&&final>=0&&!nasal;
        if(nasal)result+="ꯪ";
        else if(previousFinal)result+=QChar(static_cast<ushort>(0xabdb+final));
        else result+=current.letter;
    }
    return result;
}

// Preserve a known stem across a productive suffix. More ambiguous spellings
// are offered separately, so an unknown name can still be typed literally.
static QString derivedWord(const Dictionary& d,QStringView key,int id){
    if(key.size()<4||key.size()>48)return {};
    struct Suffix { QString roman, written; };
    static const QList<Suffix> endings[3]={
        {{"singdagi","ꯁꯤꯡꯗꯒꯤ"},{"singda","ꯁꯤꯡꯗ"},{"singbu","ꯁꯤꯡꯕꯨ"},{"dagi","ꯗꯒꯤ"},
         {"singgi","ꯁꯤꯡꯒꯤ"},{"sing","ꯁꯤꯡ"},{"gi","ꯒꯤ"},{"ki","ꯀꯤ"},{"da","ꯗ"},
         {"ta","ꯇ"},{"bu","ꯕꯨ"},{"pu","ꯄꯨ"},{"pa","ꯄ"},{"ba","ꯕ"},{"na","ꯅ"}},
        {{"guloke","গুলোকে"},{"gulote","গুলোতে"},{"gulir","গুলির"},{"gulor","গুলোর"},{"gulo","গুলো"},{"guli","গুলি"},{"der","দের"},{"ke","কে"},
         {"ra","রা"},{"ta","টা"},{"ti","টি"},{"er","ের"},{"r","র"}},
        {{"vaala","वाला"},{"vaali","वाली"},{"vaale","वाले"},{"wala","वाला"},{"wali","वाली"},{"wale","वाले"},{"kar","कार"},{"pan","पन"}}
    };
    for(const auto& tail:endings[id]){
        const auto size=key.size()-tail.roman.size();
        if(size<3||!key.endsWith(tail.roman))continue;
        auto stem=d.preferred.constFind(key.left(size).toString());
        if(stem==d.preferred.cend()||stem.value().contains(' '))continue;
        if(id==1){
            const auto last=stem.value().back();
            const bool vowel=last.isMark()||QStringView(u"অআইঈউঊঋএঐওঔ").contains(last);
            if((tail.roman=="r"&&!vowel)||(tail.roman=="er"&&vowel))continue;
        }
        return stem.value()+tail.written;
    }
    // Join two known roots without accidentally adding a linking virama.
    for(qsizetype i=key.size()-3;i>=4;--i){
        auto stem=d.preferred.constFind(key.left(i).toString());
        if(stem==d.preferred.cend()||stem.value().contains(' '))continue;
        auto tail=d.preferred.constFind(key.sliced(i).toString());
        if(tail!=d.preferred.cend()&&!tail.value().contains(' '))return stem.value()+tail.value();
    }
    return {};
}

bool knownWord(int id,QStringView roman,QStringView displayed){
    if(id<0||id>2||displayed.isEmpty())return false;
    const auto& d=dictionary(id);
    if(roman.isEmpty())return d.preferred.values().contains(displayed.toString());
    const auto key=roman.toString().toLower();
    return d.preferred.value(key)==displayed||derivedWord(d,key,id)==displayed;
}

QString convert(QStringView input,int id){
    const auto& d=dictionary(id);
    QString result;
    while(!input.isEmpty()){
        if(!asciiLetter(input.front()) && input.front()!='~' && input.front()!='\''){
            result+=phonetic(input.left(1),id);
            input=input.sliced(1);
            continue;
        }
        qsizetype count=0;
        while(count<input.size() && (asciiLetter(input[count])||input[count]=='~'||input[count]=='\''))++count;
        QString key=input.left(count).toString();
        input=input.sliced(count);
        // Preserve explicit phonetic capitals (T, D, N, Sh, M, Ri).
        const bool reserved=key.startsWith("Ri") || key.startsWith("Sh") ||
            (id!=0 && QStringLiteral("TDN").contains(key.front())) || key=="M";
        if(key.size()>1 && (key==key.toUpper() || (!reserved && key.mid(1)==key.mid(1).toLower())))
            key=key.toLower();
        auto exact=d.preferred.constFind(key);
        if(exact!=d.preferred.cend())result+=exact.value();
        else if(reserved&&key.size()>1&&d.preferred.contains(key.toLower()))
            result+=d.preferred.value(key.toLower());
        else {
            auto derived=derivedWord(d,key,id);
            if(derived.isEmpty()&&id==0&&!key.contains('M'))
                derived=mayekReading(key);
            result+=derived.isEmpty()?phonetic(key,id):derived;
        }
    }
    return result;
}

// Transliteration of Manipuri, not translation of Bengali. Resolve common
// ambiguous words first, then use a reversible subset and retain unknowns.
QString manipuri(QString input,bool toMayek){
    static const QList<QPair<QString,QString>> pairs={
        {"ꯃꯩꯇꯩ","মৈতৈ"},{"ꯃꯌꯦꯛ","ময়েক"},{"ꯏꯝꯐꯥꯜ","ইম্ফল"},{"ꯃꯅꯤꯄꯨꯔ","মণিপুর"},
        {"ꯂꯥꯏꯔꯤꯛ","লাইরিক"},{"ꯂꯩꯄꯥꯛ","লৈবাক"},{"ꯂꯣꯛꯇꯥꯛ","লোকতাক"},
        {"ꯑꯥ","আ"},{"ꯑꯩ","ঐ"},{"ꯑꯦ","এ"},{"ꯑꯣ","ও"},{"ꯑꯧ","ঔ"},
        {"ꯛ","ক্"},{"ꯜ","ল্"},{"ꯝ","ম্"},{"ꯞ","প্"},{"ꯟ","ন্"},{"ꯠ","ত্"},{"ꯡ","ঙ্"},
        {"ꯢ","ই"},{"ꯣ","ো"},{"ꯤ","ি"},{"ꯥ","া"},{"ꯦ","ে"},{"ꯧ","ৌ"},{"ꯨ","ু"},
        {"ꯩ","ৈ"},{"ꯪ","ং"},{"꯫","।"},{"꯭","্"},{"ꯑ","অ"},{"ꯏ","ই"},{"ꯎ","উ"},
        {"ꯌ","য়"},{"ꯅ","ণ"},{"ꯤ","ী"},{"ꯨ","ূ"}
    };
    QString result;
    input=input.normalized(QString::NormalizationForm_C);
    for(qsizetype i=0;i<input.size();){
        auto match=[&](QString a,QString b){
            if(toMayek)a.swap(b);
            if(a.isEmpty()||b.isEmpty()||!QStringView(input).mid(i).startsWith(a))return false;
            result+=b;i+=a.size();return true;
        };
        bool found=false;
        for(auto& pair:pairs)if(match(pair.first,pair.second)){found=true;break;}
        if(found)continue;
        for(auto& token:consonants)if(match(token.mayek,token.bengali)){found=true;break;}
        if(found)continue;
        auto c=input[i++];
        if(c.isDigit())result+=scripts[toMayek?0:1].numbers[c.digitValue()];
        else result+=c;
    }
    return result;
}

int detectScript(QStringView text){
    int id=-1;
    for(QChar c:text){
        int next=c.script()==QChar::Script_MeeteiMayek?0:c.script()==QChar::Script_Bengali?1:
            c.script()==QChar::Script_Devanagari?2:-1;
        if(next<0)continue;
        if(id!=-1&&next!=id)return -1;
        id=next;
    }
    return id;
}

QList<Choice> suggest(int id,QString roman,QString displayed,QString previous) {
    const auto& d=dictionary(id);
    roman=roman.toLower();
    displayed=displayed.normalized(QString::NormalizationForm_C);
    previous=previous.simplified().normalized(QString::NormalizationForm_C);
    auto context=d.next.value(previous.section(' ',-1));
    static const QList<QPair<QString,QString>> phrases={
        {"ꯑꯩꯒꯤ ꯃꯤꯡ","ꯑꯣꯏꯔꯤ"}, {"ꯃꯩꯇꯩ ꯃꯌꯦꯛ","ꯇꯝꯁꯤ"},
        {"ꯈꯨꯃꯟ ꯂꯝꯄꯥꯛ","ꯏꯝꯐꯥꯜ"},{"ꯏꯃꯥ ꯀꯩꯊꯦꯜ","ꯏꯝꯐꯥꯜ"},
        {"আপনাদের সকলকে","আমন্ত্রণ"},{"আন্তরিক শুভেচ্ছা","জানাই"},{"শুভ নববর্ষ","সকলকে"},
        {"आप सभी को","हार्दिक शुभकामनाएँ"},{"आप सभी का स्वागत","है"},{"पुस्तक मेले","में"},
        {"আমি বাংলা","ভালোবাসি"},{"আমাদের বিয়ের","অনুষ্ঠানে"},{"শুভ জন্মদিন","বন্ধু"},
        {"आप कैसे","हैं"},{"तुम कैसे","हो"},{"आप सभी","का"},{"आप सभी का","स्वागत है"},
        {"ꯁꯨꯃꯥꯡ","ꯂꯤꯂꯥ"},{"ꯂꯥꯏꯔꯤꯛ","ꯑꯃ"},{"ꯈꯨꯃꯟ","ꯂꯝꯄꯥꯛ"},
        {"শুভ","নববর্ষ"},{"বাংলা ভাষা","ও সাহিত্য"},{"সকলকে","স্বাগতম"},{"বইমেলা","উপলক্ষে"},
        {"संगीत","संध्या"},{"नव वर्ष","की शुभकामनाएँ"},{"प्रवेश","निःशुल्क"},{"हार्दिक","स्वागत"},
        {"मेरा भारत","महान"},{"आपका स्वागत","है"},{"वार्षिक समारोह","में"},{"शुभ विवाह","के अवसर पर"}
    };
    for(auto& pair:phrases)if(detectScript(pair.first)==id&&(previous==pair.first||previous.endsWith(" "+pair.first)))
        context.prepend(pair.second);
    // Rank continuations in this layer by context length, frequency, then recency.
    const auto tokens=previous.right(2048).split(' ',Qt::SkipEmptyParts);
    struct History {int count=0,last=0; bool pair=false;};
    QHash<QString,History> counts;
    QString recent;
    int best=0,lastMatch=-1;
    for(int i=int(tokens.size())-3;i>=0;--i){
        if(tokens[i]!=tokens.last()||detectScript(tokens[i])!=id)continue;
        const auto& next=tokens[i+1];
        if(next.size()>48||detectScript(next)!=id||!next.front().isLetter()||
           !std::all_of(next.begin(),next.end(),[script=next.front().script()](QChar c){
               return c.script()==script&&(c.isLetter()||c.isMark());
           }))continue;
        auto& history=counts[next];
        if(!history.count)history.last=i;
        if(i>0&&tokens[i-1]==tokens[tokens.size()-2])history.pair=true;
        int score=++history.count+(history.pair?2048:0);
        if(score>best||(score==best&&history.last>lastMatch)){
            recent=next;best=score;lastMatch=history.last;
        }
    }
    if(!recent.isEmpty())context.prepend(recent);
    QList<Choice> output;
    auto add=[&](QString text,QString reason){
        if(text.isEmpty()||text==displayed||output.size()>=9)return;
        for(auto& c:output)if(c.word==text)return;
        output.append(Choice{text,reason});
    };
    if(roman.isEmpty()&&displayed.isEmpty()){
        for(auto word:context)add(word,word==recent?"In layer":"Next");
        return output;
    }
    const bool native=roman.isEmpty();
    const auto query=native?displayed:roman;
    if(query.size()>48||query.isEmpty()||(!native&&!std::all_of(query.begin(),query.end(),asciiLetter)))return {};
    struct Match {int rank; QString text, reason;};
    QList<Match> matches;
    bool known=false;
    for(const auto& e:d.entries){
        const auto& key=native?e.text:e.key;
        if(key==query)known=true;
    }
    for(const auto& e:d.entries){
        const auto& key=native?e.text:e.key;
        if(e.text==displayed)continue;
        if(key==query)matches.append({0,e.text,"Variant"});
        else if(key.startsWith(query)){
            int score=context.contains(e.text)?1:10+int(key.size()-query.size());
            matches.append({score,e.text,"Complete"});
        }else if(!known&&query.size()>=3&&!e.text.contains(' ')){
            const int limit=query.size()>=7?2:1;
            const int edits=distance(query,key,limit);
            if(edits<=limit)matches.append({25+10*edits+(key.front()!=query.front()),e.text,"Spelling"});
        }
    }
    std::stable_sort(matches.begin(),matches.end(),[](const Match& a,const Match& b){return a.rank<b.rank;});
    const auto reading=id==0&&!native?mayekReading(roman):QString();
    for(const auto& match:matches){
        if(output.size()>=9)break;
        if(output.size()==2)add(reading,"Mayek AI");
        add(match.text,match.reason);
    }
    // Never let a generated approximation displace a dictionary spelling on Tab.
    if(known || (!native && !derivedWord(d,roman,id).isEmpty()))return output;
    add(reading,"Mayek AI");
    if(id==0&&!native)add(phonetic(roman,id),"Literal");
    if(!native&&!known&&roman.size()>=3&&id==0){
        if(roman.contains("ao"))
            add(phonetic(QString(roman).replace("ao","aau"),id),"Vowel pair");
        if(roman.contains("ai"))
            add(phonetic(QString(roman).replace("ai","aai"),id),"Vowel pair");
        if(roman.contains("ang"))
            add(phonetic(QString(roman).replace("ang","aM"),id),"Nung");
        auto pos=roman.lastIndexOf('a');
        if(pos>=0&&!roman.contains("aa"))add(phonetic(QString(roman).insert(pos,'a'),id),"Long vowel");
    }
    if(!native&&!known&&roman.size()>=3&&id!=0){
        // Offer ambiguous vowel lengths as choices, never autocorrect.
        if(id==2){
            // Hindi word-final schwa deletion can conceal a medial vowel.
            if(roman.endsWith('a')){
                auto virama=displayed.lastIndexOf(QChar(0x094d));
                if(virama>=0)add(QString(displayed).remove(virama,1)+"ा","Open syllable");
            }
            if(displayed.contains("न्"))add(QString(displayed).replace("न्","ं"),"Anusvara");
        }
        if(roman.endsWith('i'))add(phonetic(roman+"i",id),"Long vowel");
        if(roman.endsWith('u'))add(phonetic(roman+"u",id),"Long vowel");
        if(id==1 && roman.endsWith("ya") && QStringLiteral("aeiou").contains(roman[roman.size()-3]))
            add(phonetic(roman.chopped(2),id)+"য়া","Vowel pair");
        if(id==1 && roman.contains('o')){
            auto alternative=roman;
            for(int i=1;i<alternative.size();++i)
                if(alternative[i]=='o'&&!QStringLiteral("aeiou").contains(roman[i-1]))alternative[i]='a';
            add(phonetic(alternative,id),"Inherent vowel");
        }
        auto pos=roman.lastIndexOf('a');
        if(pos>=0&&!roman.contains("aa"))add(phonetic(QString(roman).insert(pos,'a'),id),"Long vowel");
        if(roman.contains("ri"))add(phonetic(QString(roman).replace("ri","Ri"),id),"Vocalic R");
    }
    return output;
}

bool checkEngine(){
    if(manipuri("মৈতৈ ময়েক",true)!="ꯃꯩꯇꯩ ꯃꯌꯦꯛ"||manipuri("ꯃꯩꯇꯩ ꯃꯌꯦꯛ",false)!="মৈতৈ ময়েক"||
       detectScript(u"বাংলা हिन्दी")!=-1||detectScript(u"नमस्ते")!=2)return false;
    for(int id=0;id<3;++id){
        setWords({},id);
        for(const auto& e:dictionary(id).entries){
            if(!validateWords(e.key+" "+e.text,id).isEmpty()){qWarning("Invalid word: %s",qPrintable(e.key));return false;}
            for(auto& key:e.followers)if(!dictionary(id).preferred.contains(key))return false;
        }
    }
    if(!knownWord(0,u"mayek",u"ꯃꯌꯦꯛ")||!knownWord(1,u"bangla",u"বাংলা")||
       !knownWord(2,u"hindi",u"हिन्दी")||knownWord(0,u"mei",u"ꯃꯩꯇꯩ"))return false;
    if(convert(u"bishnupur",0)!="ꯕꯤꯁ꯭ꯅꯨꯄꯨꯔ"||convert(u"upohar",1)!="উপহার"||convert(u"sabhi",2)!="सभी")return false;
    if(convert(u"mahan",2)!="महान" || convert(u"mahaan",2)!="महान" ||
       convert(u"bhalobashi",1)!="ভালোবাসি" ||
       !suggest(1,"bhalobashi","ভালোবাসি","আমি বাংলা").isEmpty())return false;
    auto first=[](int id,QString key,QString expected,QString previous={}){
        auto choices=suggest(id,key,convert(key,id),previous);
        return !choices.isEmpty()&&choices.front().word==expected;
    };
    if(!first(0,"mei","ꯃꯩꯇꯩ")||!first(1,"banlga","বাংলা")||!first(2,"namatse","नमस्ते")||
       !first(0,"","ꯃꯌꯦꯛ","ꯃꯩꯇꯩ")||!first(1,"","ভাষা","বাংলা")||!first(2,"","हैं","कैसे")||
       !first(0,"mayke","ꯃꯌꯦꯛ")||!first(1,"bangl","বাংলা")||!first(2,"namas","नमस्ते"))return false;
    if(!first(2,"","स्वागत है","आप सभी का")||!first(1,"","ভালোবাসি","আমি বাংলা")||
       convert(u"chhapakhana",1)!="ছাপাখানা"||convert(u"nishulk",2)!="निःशुल्क")return false;
    if(convert(u"thouramgi",0)!="ꯊꯧꯔꯝꯒꯤ"||convert(u"udbodhon",1)!="উদ্বোধন"||
       convert(u"udghatan",2)!="उद्घाटन"||!first(0,"","ꯃꯇꯝ","ꯊꯧꯔꯝꯒꯤ")||
       !first(1,"","অনুষ্ঠান","উদ্বোধন")||!first(2,"","समारोह","उद्घाटन"))return false;
    auto native=suggest(2,{},"नमसते",{});
    if(native.isEmpty()||native.front().word!="नमस्ते")return false;
    if(validateWords("test wrong",2).isEmpty()||validateWords("same घर\nsame राम",2).isEmpty())return false;
    if(!first(2,"","कला","नई कला पुरानी किताब नई")||
       !first(2,"","कला","नई कला नई कला पुरानी किताब नई किताब फिर नई")||
       !first(2,"","कला","यह नई कला नई किताब नई किताब यह नई")||
       !first(1,"","মেলা","বই মেলা বই")||
       !first(0,"","ꯂꯥꯏꯔꯤꯛ","ꯃꯩꯇꯩ ꯂꯥꯏꯔꯤꯛ ꯃꯩꯇꯩ")||
       validateWords("abc राम বাংলা",2).isEmpty()||
       validateWords("abc घर घर घर घर घर घर घर घर घर",2).isEmpty()||
       convert(u"boigulote",1)!="বইগুলোতে"||convert(u"lairiksingda",0)!="ꯂꯥꯏꯔꯤꯛꯁꯤꯡꯗ")return false;
    setWords("hindi हिंदी\nhello आपका स्वागत है",2);
    if(convert(u"hello",2)!="आपका स्वागत है")return false;
    bool personal=convert(u"hindi",2)=="हिंदी";
    setWords({},2);
    if(mayekReading("2026")!="꯲꯰꯲꯶"||mayekReading("k")!="ꯀ"||mayekReading("kang")!="ꯀꯪ"||mayekReading("kaing")!="ꯀꯥꯏꯪ"||mayekReading("khwaai")!="ꯈ꯭ꯋꯥꯏ"||
       mayekReading("meitei")!="ꯃꯩꯇꯩ"||mayekReading("pao")!="ꯄꯥꯑꯣ"||
       mayekReading("khrong")!="ꯈ꯭ꯔꯣꯡ"||!mayekReading("hello!").isEmpty())return false;
    return convert(u"boigulo",1)=="বইগুলো"&&convert(u"kitaabwala",2)=="किताबवाला"&&
        convert(u"lairiksing",0)=="ꯂꯥꯏꯔꯤꯛꯁꯤꯡ"&&personal&&convert(u"hindi",2)=="हिन्दी"&&convert(u"kRi",2)=="कृ"&&
        convert(u"kRi",1)=="কৃ"&&convert(u"loktakgi",0)=="ꯂꯣꯛꯇꯥꯛꯒꯤ";
}
}
