// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include <QApplication>
#include <QInputMethod>
#include <QStatusBar>
#include <QRawFont>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>
#include <algorithm>
#include <cmath>
#include "script_input.hpp"
#include "omega/typography/bundled_fonts.hpp"
#include "omega/typography/font_fallback.hpp"
#include "omega/typography/text_shaper.hpp"
#include <QComboBox>
#include <QDialog>
#include <QScrollBar>
#include <QTextBlock>
#include <QTimer>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>
#include <iterator>

namespace omega::ui {
namespace {
struct Script {
    QString name, example, letters, signs, numbers;
};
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
    {"ksh","","ক্ষ","क्ष"},{"gy","","জ্ঞ","ज्ञ"}
};
const Token vowels[] = {
    {"a","ꯑ","অ","अ"},{"aa","ꯑꯥ","আ","आ"},{"i","ꯏ","ই","इ"},{"ii","ꯏ","ঈ","ई"},
    {"ee","ꯏ","ঈ","ई"},{"u","ꯎ","উ","उ"},{"uu","ꯎ","ঊ","ऊ"},{"oo","ꯎ","ঊ","ऊ"},
    {"e","ꯑꯦ","এ","ए"},{"ai","ꯑꯩ","ঐ","ऐ"},{"ei","ꯑꯩ","ঐ","ऐ"},
    {"o","ꯑꯣ","ও","ओ"},{"au","ꯑꯧ","ঔ","औ"},{"ou","ꯑꯧ","ঔ","औ"}
};
const QString marks[] = {" ꯥꯤꯤꯤꯨꯨꯨꯦꯩꯩꯣꯧꯧ"," ািীীুূূেৈৈোৌৌ"," ािीीुूूेैैोौौ"};
QString value(const Token& t,int id) {
    return id==0?t.mayek:id==1?t.bengali:t.hindi;
}

QString convert(QStringView input,int id) {
    QString out;
    bool pending=false;
    auto closeSyllable=[&]{
        if(pending && id==0){
            auto pos=QStringLiteral("ꯀꯂꯃꯄꯅꯇꯉ").indexOf(out.back());
            if(pos>=0)out.back()=QChar(static_cast<ushort>(0xabdb+pos));
        }
        pending=false;
    };
    bool wordStart=true;
    while(!input.isEmpty()){
        // Common spellings whose vowel length is ambiguous in casual Roman input.
        if(wordStart){
            const auto alias=id==1?QStringView(u"bangla"):id==2?QStringView(u"hindi"):QStringView();
            if(!alias.isEmpty() && input.startsWith(alias,Qt::CaseInsensitive)
                && (input.size()==alias.size() || !input[alias.size()].isLetter())){
                out+=id==1?"বাংলা":"हिन्दी";
                input=input.sliced(alias.size());
                wordStart=false;
                continue;
            }
        }
        wordStart=!input.front().isLetter();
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

class RomanField final : public QLineEdit {
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){
            e->accept();
            emit returnPressed();
        }else QLineEdit::keyPressEvent(e);
    }
};
}

QWidget* script_input(QPlainTextEdit& editor) {
    auto* panel=new QWidget;
    auto* layout=new QVBoxLayout(panel);
    layout->setContentsMargins(0,0,0,0);
    auto* bar=new QHBoxLayout;
    layout->addLayout(bar);
    auto* mode=new QComboBox;
    mode->setAccessibleName("Typing language");
    mode->addItem("System keyboard");
    for(const auto& script:scripts)mode->addItem(script.name);
    bar->addWidget(new QLabel("Typing"));
    bar->addWidget(mode,1);
    auto* keys=new QPushButton("Keys");
    keys->setAutoDefault(false);
    keys->setCheckable(true);
    bar->addWidget(keys);
    auto* body=new QWidget;
    layout->addWidget(body);
    auto* box=new QVBoxLayout(body);
    box->setContentsMargins(0,0,0,0);
    auto* row=new QHBoxLayout;
    box->addLayout(row);
    auto* roman=new RomanField;
    roman->setAccessibleName("Type Roman letters");
    roman->setMaxLength(2048);
    row->addWidget(roman,1);
    auto* insert=new QPushButton("Insert ↵");
    insert->setAutoDefault(false);
    row->addWidget(insert);
    auto* result=new QLineEdit;
    result->setReadOnly(true);
    result->setAccessibleName("Converted text");
    box->addWidget(result);
    auto* board=new QWidget;
    auto* grid=new QGridLayout(board);
    grid->setContentsMargins(0,0,0,0);
    grid->setSpacing(3);
    auto* group=new QComboBox;
    group->addItems({"Letters","Vowels and signs","Digits"});
    group->setAccessibleName("Character group");
    box->addWidget(group);
    box->addWidget(board);
    group->hide();
    board->hide();
    QObject::connect(keys,&QPushButton::toggled,board,&QWidget::setVisible);
    QObject::connect(keys,&QPushButton::toggled,group,&QWidget::setVisible);
    auto update=[=]{
        int id=mode->currentIndex()-1;
        result->setText(id<0?QString():convert(roman->text(),id));
        insert->setEnabled(!result->text().isEmpty());
    };
    auto commit=[=,&editor]{
        if(result->text().isEmpty())return;
        auto cursor=editor.textCursor();
        cursor.beginEditBlock();
        cursor.insertText(result->text());
        cursor.endEditBlock();
        editor.setTextCursor(cursor);
        roman->clear();
    };
    auto submit=[=]{commit();roman->setFocus();};
    QObject::connect(roman,&QLineEdit::textChanged,panel,update);
    QObject::connect(roman,&QLineEdit::returnPressed,panel,submit);
    QObject::connect(insert,&QPushButton::clicked,panel,submit);
    QObject::connect(qobject_cast<QDialog*>(editor.window()),&QDialog::accepted,panel,commit);
    auto rebuild=[=,&editor]{
        while(auto* item=grid->takeAt(0)){
            delete item->widget();
            delete item;
        }
        int id=mode->currentIndex()-1;
        if(id<0)return;
        auto& s=scripts[id];
        auto chars=group->currentIndex()==0?s.letters:group->currentIndex()==1?s.signs:s.numbers;
        int i=0;
        for(QChar ch:chars){
            auto* button=new QPushButton((ch.isMark()?QString("◌"):QString())+ch);
            button->setAutoDefault(false);
            button->setStyleSheet("padding: 1px; font-size: 18px;");
            button->setMinimumSize(30,30);
            button->setToolTip(QString("U+%1").arg(ch.unicode(),4,16,QChar('0')).toUpper());
            button->setAccessibleName(QString(ch)+" "+button->toolTip());
            QObject::connect(button,&QPushButton::clicked,panel,[=,&editor]{
                commit();
                editor.insertPlainText(QString(ch));
                editor.setFocus();
            });
            grid->addWidget(button,i/10,i%10);
            ++i;
        }
    };
    auto change=[=,&editor]{
        int id=mode->currentIndex()-1;
        commit();
        body->setVisible(id>=0);
        keys->setVisible(id>=0);
        if(id>=0){
            auto& script=scripts[id];
            roman->setPlaceholderText("Try "+script.example+"  ·  Enter to insert");
            result->setPlaceholderText(convert(script.example,id));
            result->setStyleSheet("font-size: 20px;");
            result->setMinimumHeight(36);
            roman->setToolTip(id==0?"ei → ꯩ   ng → ꯉ   aa → ꯥ   | → ꯫":
                id==1?"aa → আ   ii → ঈ   ksh → ক্ষ   M → ং   ~ → ্":
                      "aa → आ   ii → ई   ksh → क्ष   M → ं   ~ → ्");
            roman->setFocus();
        }else editor.setFocus();
        update();
        rebuild();
    };
    QObject::connect(mode,&QComboBox::currentIndexChanged,panel,change);
    QObject::connect(group,&QComboBox::currentIndexChanged,panel,rebuild);
    change();
    return panel;
}

bool test_script_input(){
    if(convert(u"baanglaa",1)!="বাংলা" || convert(u"hindi",2)!="हिन्दी"
        || convert(u"meitei mayek",0)!="ꯃꯩꯇꯩ ꯃꯌꯦꯛ" || convert(u"aami bangla",1)!="আমি বাংলা"
        || convert(u"namaste hindii",2)!="नमस्ते हिन्दी" || convert(u"kshi",2)!="क्षि"
        || convert(u"ki 123",1)!="কি ১২৩" || convert(u"manipur 12",0)!="ꯃꯅꯤꯄꯨꯔ ꯱꯲"){qWarning("Typing failed at %d",__LINE__);return false;}
    typo::TextShaper shaper;
    int i=0;
    for(auto& font:typo::bundled_fonts()){
        const auto data=convert(scripts[i].example+scripts[i].numbers,i).toStdString();
        auto run=shaper.shape(data,std::string(font.name),42);
        if(!run||run.value().glyphs.empty()){qWarning("Typing failed at %d",__LINE__);return false;}
        for(auto& g:run.value().glyphs)if(!g.glyph_id){qWarning("Typing failed at %d",__LINE__);return false;}
        ++i;
    }
    QDialog dlg;
    QPlainTextEdit editor("replace",&dlg);
    editor.selectAll();
    auto* panel=script_input(editor);
    panel->setParent(&dlg);
    auto* mode=panel->findChild<QComboBox*>();
    auto* roman=panel->findChild<QLineEdit*>();
    mode->setCurrentIndex(2);
    roman->setText("bangla");
    roman->returnPressed();
    if(editor.toPlainText()!="বাংলা"||!roman->text().isEmpty()){qWarning("Typing failed at %d",__LINE__);return false;}
    mode->setCurrentIndex(3);
    roman->setText(" namaste");
    dlg.accept();
    if(editor.toPlainText()!="বাংলা नमस्ते"){qWarning("Typing failed at %d",__LINE__);return false;}
    editor.undo();

    return editor.toPlainText()=="বাংলা";
}

namespace {
class CanvasText final : public QPlainTextEdit {
    QComboBox* mode_;
    QString roman_;
    int start_=0;
    bool composing_=false;
    bool finished_=false;

    void replaceWord() {
        composing_=true;
        auto cursor=textCursor();
        if(!cursor.hasSelection())cursor.setPosition(start_,QTextCursor::KeepAnchor);
        cursor.beginEditBlock();
        auto replacement=convert(roman_,mode_->currentIndex()-1);
        if(replacement.isEmpty())cursor.removeSelectedText();
        else cursor.insertText(replacement);
        cursor.endEditBlock();
        setTextCursor(cursor);
        composing_=false;
    }

    bool event(QEvent* event) override {
        if(event->type()==QEvent::ShortcutOverride){
            auto* key=static_cast<QKeyEvent*>(event);
            if(!(key->modifiers()&(Qt::ControlModifier|Qt::MetaModifier|Qt::AltModifier)) ||
               key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter){
                event->accept();
                return true;
            }
        }
        return QPlainTextEdit::event(event);
    }
    bool eventFilter(QObject* obj,QEvent* e) override {
        if(!finished_ && e->type()==QEvent::Shortcut)finish(true);
        if(!finished_ && e->type()==QEvent::MouseButtonPress){
            auto* target=qobject_cast<QWidget*>(obj);
            if(target && target->window()==window() && target!=this && !isAncestorOf(target)
                && target!=mode_ && !mode_->isAncestorOf(target))finish(true);
        }
        return QPlainTextEdit::eventFilter(obj,e);
    }
    void focusOutEvent(QFocusEvent* e) override {
        QPlainTextEdit::focusOutEvent(e);
        if(e->reason()!=Qt::PopupFocusReason && e->reason()!=Qt::ActiveWindowFocusReason
            && !mode_->hasFocus())
            finish(true);
    }
    void mousePressEvent(QMouseEvent* e) override {
        roman_.clear();
        QPlainTextEdit::mousePressEvent(e);
    }
    void inputMethodEvent(QInputMethodEvent* e) override {
        roman_.clear();
        QPlainTextEdit::inputMethodEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Escape){finish(false);return;}
        if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) && e->modifiers()&Qt::ControlModifier){
            finish(true);return;
        }
        if(e->key()==Qt::Key_F6){
            roman_.clear();
            mode_->setCurrentIndex((mode_->currentIndex()+1)%mode_->count());
            return;
        }
        if(mode_->currentIndex()>0 && !(e->modifiers()&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))){
            if(e->key()==Qt::Key_Backspace && !roman_.isEmpty()){
                roman_.chop(1);
                replaceWord();
                return;
            }
            const auto typed=e->text();
            if(typed.size()==1 && typed.front().unicode()<128 &&
                (typed.front().isLetterOrNumber()||typed=="~"||typed=="|"||typed=="'")){
                if(roman_.isEmpty())start_=textCursor().selectionStart();
                roman_+=typed;
                replaceWord();
                return;
            }
        }
        roman_.clear();
        QPlainTextEdit::keyPressEvent(e);
    }
public:
    std::function<void(QString,bool)> complete;
    CanvasText(QWidget* canvas,QComboBox* mode):QPlainTextEdit(canvas),mode_(mode){
        setObjectName("canvasText");
        setAccessibleName("On-canvas text");
        setLineWrapMode(NoWrap);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setTabChangesFocus(true);
        document()->setDocumentMargin(2);
        connect(this,&QPlainTextEdit::cursorPositionChanged,this,[this]{if(!composing_)roman_.clear();});
        connect(this,&QPlainTextEdit::selectionChanged,this,[this]{if(!composing_)roman_.clear();});
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{roman_.clear();});
        connect(mode,&QComboBox::activated,this,[this]{if(!finished_)setFocus();});
        qApp->installEventFilter(this);
    }
    void finish(bool accept){
        if(finished_)return;
        finished_=true;
        qApp->removeEventFilter(this);
        if(hasFocus()){
            if(accept)QGuiApplication::inputMethod()->commit();
            else QGuiApplication::inputMethod()->reset();
        }
        hide();
        complete(toPlainText(),accept);
        deleteLater();
    }
};
}

void MainWindow::finish_typing(){
    if(auto* field=canvas_->findChild<QPlainTextEdit*>("canvasText"))
        static_cast<CanvasText*>(field)->finish(true);
}

void MainWindow::canvas_type(DocumentCoord point,std::optional<Uuid> hit){
    finish_typing();
    auto* layer=hit?doc_.find_layer(*hit):nullptr;
    if(!layer||layer->common.kind!=doc::LayerKind::Text){
        hit.reset();
        layer=nullptr;
    }
    doc::TextPayload text;
    double scale=canvas_->zoom();
    if(layer){
        if(layer->common.lock_flags){statusBar()->showMessage("Unlock this text before editing",4000);return;}
        auto tr=layer->common.transform;
        text=layer->text;
        if(text.layout_mode!=doc::TextLayoutMode::Point||tr.b!=0||tr.c!=0||tr.a<=0||tr.d<=0||
           text.align!=doc::TextAlign::Left){
            edit_type({},hit);
            return;
        }
        point=tr.map_point(text.origin_x,text.origin_y);
        scale*=tr.d;
    }else{
        text.origin_x=point.x;
        text.origin_y=point.y;
        text.font_size_px=new_type_size_;
        text.font_path=typo::TextShaper::find_default_system_font();
        text.fill_color={float(ink_.redF()),float(ink_.greenF()),float(ink_.blueF()),1};
    }
    canvas_->set_selected_layer(hit);
    update_context();
    canvas_->editing_text=hit;
    auto* field=new CanvasText(canvas_,typing_language_);
    auto font=field->font();
    QRawFont face(QString::fromStdString(text.font_path),18);
    if(face.isValid()){
        font.setFamily(face.familyName());
        font.setStyleName(face.styleName());
    }
    QStringList faces={font.family(),"Noto Sans Meetei Mayek","Noto Sans Bengali","Noto Sans Devanagari"};
    font.setFamilies(faces);
    const int px=int(std::clamp(scale*text.font_size_px,14.,160.));
    font.setPixelSize(px);
    auto c=text.fill_color;
    auto ink=QColor::fromRgbF(c.r,c.g,c.b);
    field->setStyleSheet(QString("QPlainTextEdit {background:transparent; color:%1; border:1px dashed #7463ee; padding:0; font-size:%2px;}").arg(ink.name()).arg(px));
    field->setFont(font);
    field->setPlainText(QString::fromStdString(text.text_utf8));
    auto place=[this,field,point]{
        auto anchor=canvas_->canvas_position(point);
        QFontMetrics metrics(field->font());
        int width=96;
        double height=12;
        for(auto block=field->document()->begin();block.isValid();block=block.next()){
            const auto rect=field->document()->documentLayout()->blockBoundingRect(block);
            width=std::max(width,metrics.horizontalAdvance(block.text())+24);
            height+=std::max(rect.height(),double(metrics.height()));
        }
        int x=std::clamp(qRound(anchor.x())-3,0,std::max(0,canvas_->width()-80));
        int y=std::clamp(qRound(anchor.y())-metrics.ascent()-3,0,std::max(0,canvas_->height()-metrics.height()-10));
        field->setGeometry(x,y,std::min(canvas_->width()-x,width),
            std::min(canvas_->height()-y,int(std::ceil(height))));
        if(height<=canvas_->height()-y)field->verticalScrollBar()->setValue(0);
        if(width<=canvas_->width()-x)field->horizontalScrollBar()->setValue(0);
        field->ensureCursorVisible();
    };
    // Wait until Qt has shaped the block and updated the fallback font metrics.
    connect(field,&QPlainTextEdit::textChanged,field,[field,place]{
        QTimer::singleShot(0,field,place);
    });
    field->complete=[this,field,hit,text,id=doc_.id](QString value,bool accept){
        field->setObjectName({});
        canvas_->editing_text.reset();
        canvas_->update();
        statusBar()->clearMessage();
        if(doc_.id!=id)return;
        canvas_->set_selected_layer(hit);
        if(!accept||value.trimmed().isEmpty()||text.text_utf8==value.toStdString()){
            refresh_panels();
            return;
        }
        auto apply=[&](doc::Layer& target){
            target.common.kind=doc::LayerKind::Text;
            target.common.name=value.section('\n',0,0).left(60).toStdString();
            target.text=text;
            target.text.text_utf8=value.toStdString();
        };
        if(hit)edit_layer(*hit,apply,"Type on canvas");
        else {doc::Layer added;apply(added);insert_layer(std::move(added));}
    };
    place();
    field->show();
    field->setFocus();
    if(hit)field->selectAll();
    auto hint=[this]{
        int id=typing_language_->currentIndex()-1;
        QString example=id<0?"System keyboard":QString("Try %1 → %2").arg(scripts[id].example,convert(scripts[id].example,id));
        statusBar()->showMessage(example+"     F6  Language     Enter  New line     Ctrl+Enter  Done     Esc  Cancel");
    };
    connect(typing_language_,&QComboBox::currentIndexChanged,field,hint);
    hint();
}
}
