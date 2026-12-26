// SPDX-License-Identifier: GPL-3.0-or-later
#include <QToolTip>
#include "typing_engine.hpp"
#include "text_ink.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/prepress/preflight.hpp"
#include <QMenu>
#include <QContextMenuEvent>
#include <QMimeData>
#include <QInputDialog>
#include <QRegularExpression>
#include <QColorDialog>
#include <QFileDialog>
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
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QTabWidget>
#include <QSettings>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextBoundaryFinder>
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
using typing::scripts;
using typing::convert;
class RomanField final : public QLineEdit {
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter){
            e->accept();
            emit returnPressed();
        }else QLineEdit::keyPressEvent(e);
    }
};
}

namespace {
QString storageKey(int id){return "typing/words/"+QString::number(id);}
}

void load_typing_words(){
    QSettings settings;
    for(int id=0;id<3;++id)typing::setWords(settings.value(storageKey(id)).toString(),id);
}

void edit_typing_words(QWidget* parent,int language){
    QDialog dlg(parent);
    dlg.setWindowTitle("My spellings");
    QVBoxLayout box(&dlg);
    auto* intro=new QLabel("Enter one Roman key followed by up to eight words per line. Your entries take priority on this device. "
                           "Delete a line to restore the built-in spelling.");
    intro->setWordWrap(true);
    box.addWidget(intro);
    auto* tabs=new QTabWidget;
    box.addWidget(tabs);
    QSettings settings;
    const QString samples[]={"mm ꯃꯩꯇꯩ ꯃꯌꯦꯛ","ny শুভ নববর্ষ","hello आपका स्वागत है"};
    for(int i=0;i<3;++i){
        auto* edit=new QPlainTextEdit(settings.value(storageKey(i)).toString());
        edit->setPlaceholderText("Example    "+samples[i]);
        edit->setAccessibleName(scripts[i].name+" personal dictionary");
        edit->setStyleSheet("font-size: 18px;");
        tabs->addTab(edit,scripts[i].name);
    }
    tabs->setCurrentIndex(std::max(0,language-1));
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    box.addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dlg,[&]{
        QString data[3];
        for(int i=0;i<3;++i){
            data[i]=static_cast<QPlainTextEdit*>(tabs->widget(i))->toPlainText().trimmed();
            auto error=typing::validateWords(data[i],i);
            if(!error.isEmpty()){
                tabs->setCurrentIndex(i);
                QMessageBox::warning(&dlg,"Check spelling list",error);
                return;
            }
        }
        for(int i=0;i<3;++i)settings.setValue(storageKey(i),data[i]);
        settings.sync();
        if(settings.status()!=QSettings::NoError){
            QMessageBox::warning(&dlg,"My spellings","Cannot write local settings.");
            return;
        }
        for(int i=0;i<3;++i)typing::setWords(data[i],i);
        dlg.accept();
    });
    dlg.resize(510,380);
    dlg.exec();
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
    if(!typing::checkEngine())return false;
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
    QString roman_,rawToken_;
    int tokenStart_=0;
    bool literal_=false;
    bool protectWords_=QSettings().value("typing/protectWords",true).toBool();
    bool keepOnTab_=false;
    int returnMode_=1;

    void keepLiteral(){
        auto cursor=textCursor();
        if(!cursor.hasSelection())cursor.setPosition(tokenStart_,QTextCursor::KeepAnchor);
        composing_=true;
        cursor.insertText(rawToken_);
        setTextCursor(cursor);
        composing_=false;
        literal_=true;
        roman_.clear();
        choices_.clear();
        strip_->hide();
        remember();
    }

    int start_=0;
    bool composing_=false;
    bool finished_=false;

    QFrame* strip_;
    QLabel* reading_;
    QPushButton* more_;
    int offset_=0;
    bool nativePreedit_=false;
    QPushButton* candidates_[3]{};
    QList<typing::Choice> choices_;
    int from_=0;
    int until_=0;
    bool predictions_=true;

    struct Reading {
        QString roman;
        int start=0,language=0;
        QString token,rendered;
        int tokenStart=0;
        bool literal=false;
    };
    QMap<int,Reading> history_;
    void remember(){
        int index=document()->availableUndoSteps();
        Reading saved;
        saved.roman=roman_;saved.start=start_;saved.language=mode_->currentIndex();
        if(!rawToken_.isEmpty()&&rawToken_.size()<=512){
            auto c=textCursor();
            c.setPosition(tokenStart_,QTextCursor::KeepAnchor);
            saved.token=rawToken_;saved.rendered=c.selectedText();
            saved.tokenStart=tokenStart_;saved.literal=literal_;
        }
        history_[index]=std::move(saved);
        while(history_.size()>256)history_.erase(history_.begin());
    }
    void history(bool backward){
        composing_=true;
        if(backward)undo();else redo();
        composing_=false;
        resetComposition();
        auto last=history_.value(document()->availableUndoSteps());
        if(!last.token.isEmpty()&&last.language==mode_->currentIndex()&&!textCursor().hasSelection()&&
           last.tokenStart+last.rendered.size()==textCursor().position()){
            auto c=textCursor();
            c.setPosition(last.tokenStart,QTextCursor::KeepAnchor);
            if(c.selectedText()==last.rendered){
                rawToken_=last.token;tokenStart_=last.tokenStart;literal_=last.literal;
            }
        }
        if(!last.roman.isEmpty()&&last.language==mode_->currentIndex()&&!textCursor().hasSelection()){
            auto word=convert(last.roman,last.language-1);
            if(last.start+word.size()==textCursor().position()&&toPlainText().mid(last.start,word.size())==word){
                start_=last.start;
                roman_=last.roman;
                predict();
            }
        }
    }

    bool nativeDigits_=QSettings().value("typing/nativeDigits",true).toBool();
    bool detect_=QSettings().value("typing/detect",false).toBool();
    bool popup_=false;
    struct Issue {int start,end;QString label,replacement;};
    QList<Issue> issues_;
    void review(){
        issues_.clear();
        QList<QTextEdit::ExtraSelection> marks;
        static const QRegularExpression pattern(R"([\p{L}\p{M}]+)");
        auto content=toPlainText().left(12000);
        auto matches=pattern.globalMatch(content);
        QString previous;
        int end=0;
        while(matches.hasNext()&&issues_.size()<80){
            auto m=matches.next();
            int a=int(m.capturedStart()),b=int(m.capturedEnd());
            auto word=m.captured();
            int id=typing::detectScript(word);
            if(!content.mid(end,a-end).trimmed().isEmpty())previous.clear();
            auto add=[&](QString label,QString replacement,int start){
                issues_.append({start,b,label,replacement});
                QTextEdit::ExtraSelection mark;
                mark.cursor=QTextCursor(document());
                mark.cursor.setPosition(start);
                mark.cursor.setPosition(b,QTextCursor::KeepAnchor);
                mark.format.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
                mark.format.setUnderlineColor(QColor("#d63653"));
                marks.append(mark);
            };
            if(word==previous)add("Remove repetition",{},end);
            else if(previous=="आप"&&word=="है")add("Agreement","हैं",a);
            else if(previous=="मैं"&&word=="है")add("Agreement","हूँ",a);
            else if(previous=="हम"&&word=="है")add("Agreement","हैं",a);
            else if(previous=="तुम"&&word=="है")add("Agreement","हो",a);
            else if(previous=="তুমি"&&word=="আছে")add("Agreement","আছ",a);
            else if(previous=="আপনি"&&word=="আছে")add("Agreement","আছেন",a);
            else if(previous=="আমি"&&word=="আছে")add("Agreement","আছি",a);
            else if(id>=0&&word.size()>=4&&b<=12000){
                for(auto choice:typing::suggest(id,{},word,previous))
                    if(choice.reason=="Spelling"){add("Try",choice.word,a);break;}
            }
            previous=word;end=b;
        }
        setExtraSelections(marks);
    }
    void contextMenuEvent(QContextMenuEvent* e) override{
        if(!textCursor().hasSelection())setTextCursor(cursorForPosition(e->pos()));
        writing(e->globalPos());
    }
    void insertFromMimeData(const QMimeData* data) override{
        resetComposition();
        int id=typing::detectScript(data->text());
        if(detect_&&id>=0)mode_->setCurrentIndex(id+1);
        insertPlainText(data->text());
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override{
        if(openLayout){auto call=openLayout;finish(true);call();}
        else QPlainTextEdit::mouseDoubleClickEvent(e);
    }
public:
    doc::TextPayload style;
    std::function<void()> place,fitText,openLayout;
    bool dirty=false;
    void writing(QPoint where){
        if(finished_||popup_)return;
        popup_=true;
        review();
        QMenu menu(this);
        auto cursor=textCursor();
        for(auto issue:issues_)if(cursor.position()>=issue.start&&cursor.position()<=issue.end){
            menu.addAction(issue.label+"  "+issue.replacement,[=]()mutable{
                cursor.setPosition(issue.start);
                cursor.setPosition(issue.end,QTextCursor::KeepAnchor);
                cursor.insertText(issue.replacement);
            });
        }
        menu.addAction("Undo",[this]{history(true);})->setEnabled(document()->isUndoAvailable());
        menu.addAction("Redo",[this]{history(false);})->setEnabled(document()->isRedoAvailable());
        menu.addAction("Cut",this,&QPlainTextEdit::cut)->setEnabled(cursor.hasSelection());
        menu.addAction("Copy",this,&QPlainTextEdit::copy)->setEnabled(cursor.hasSelection());
        menu.addAction("Paste literally",this,&QPlainTextEdit::paste);
        menu.addAction("Select all",this,&QPlainTextEdit::selectAll);
        menu.addSeparator();
        menu.addAction(cursor.hasSelection()?"Selection colour…":"Layer colour…",[&,cursor]()mutable{
            auto color=QColorDialog::getColor(textColorForCursor(),this);
            if(!color.isValid())return;
            if(!cursor.hasSelection()){
                cursor.select(QTextCursor::Document);
            }
            QTextCharFormat f;
            f.setForeground(color);
            cursor.mergeCharFormat(f);
        });
        menu.addAction("Layer size…",[this]{
            bool ok=false;
            double px=QInputDialog::getDouble(this,"Type size","Pixels",style.font_size_px,1,4096,1,&ok);
            if(ok){style.font_size_px=px;dirty=true;place();}
        });
        menu.addAction("Layer font…",[this]{
            auto path=QFileDialog::getOpenFileName(this,"Font",{},"Fonts (*.ttf *.otf)");
            if(path.isEmpty())return;
            if(!QRawFont(path,18).isValid()){QMessageBox::warning(this,"Font","Cannot open this font.");return;}
            style.font_path=path.toStdString();dirty=true;place();
        });
        menu.addAction("Fit to page now",[this]{fitText();});
        menu.addSeparator();
        int id=mode_->currentIndex()-1;
        auto source=cursor.selectedText().replace(QChar::ParagraphSeparator,QChar::LineFeed);
        auto preview=[&](QString candidate){
            QMessageBox box(QMessageBox::Question,"Preview selection",source+"\n↓\n"+candidate,QMessageBox::Ok|QMessageBox::Cancel,this);
            box.setTextFormat(Qt::PlainText);
            if(box.exec()==QMessageBox::Ok&&source!=candidate)cursor.insertText(candidate);
        };
        auto* convertMenu=menu.addMenu("Convert selected text");
        convertMenu->setEnabled(cursor.hasSelection());
        for(int i=0;i<3;++i)convertMenu->addAction("Roman → "+scripts[i].name,[&,i]{
            auto result=convert(source,i);
            if(!nativeDigits_)for(auto& c:result)if(c.isDigit())c=QChar('0'+c.digitValue());
            preview(result);
        });
        convertMenu->addAction("Manipuri · Bengali script → Mayek",[&]{preview(typing::manipuri(source,true));});
        convertMenu->addAction("Manipuri · Mayek → Bengali script",[&]{preview(typing::manipuri(source,false));});
        menu.addAction("Remember selected spelling…",[&]{
            bool ok=false;
            auto key=QInputDialog::getText(this,"Learn locally","Roman shortcut for "+source,QLineEdit::Normal,roman_,&ok);
            if(!ok)return;
            QSettings settings;
            auto data=(key.trimmed()+" "+source+"\n"+settings.value(storageKey(id)).toString()).trimmed();
            auto error=typing::validateWords(data,id);
            if(!error.isEmpty()){QMessageBox::warning(this,"My spellings",error);return;}
            settings.setValue(storageKey(id),data);
            settings.sync();
            if(settings.status()==QSettings::NoError)typing::setWords(data,id);
            else QMessageBox::warning(this,"My spellings","Could not save the shortcut.");
        })->setEnabled(id>=0&&cursor.hasSelection()&&source.size()<=96&&!source.contains('\n'));
        auto toggle=[&](QString title,bool& value,QString key){
            auto* a=menu.addAction(title);
            a->setCheckable(true);a->setChecked(value);
            connect(a,&QAction::triggered,&menu,[&value,key](bool on){value=on;QSettings().setValue(key,on);});
        };
        toggle("Tab keeps a completed word",protectWords_,"typing/protectWords");
        toggle("Native digits instead of 0123",nativeDigits_,"typing/nativeDigits");
        toggle("Detect script on paste",detect_,"typing/detect");
        menu.exec(where);
        popup_=false;
        if(!finished_)setFocus();
    }
    QColor textColorForCursor() const{
        auto brush=textCursor().charFormat().foreground();
        auto c=style.fill_color;
        return brush.style()==Qt::NoBrush?QColor::fromRgbF(c.r,c.g,c.b):brush.color();
    }

private:
    void resetComposition(){
        rawToken_.clear();
        literal_=false;
        roman_.clear();
        choices_.clear();
        strip_->hide();
    }

    void positionStrip(){
        if(choices_.isEmpty()||finished_)return;
        auto* canvas=parentWidget();
        int needed=reading_->sizeHint().width()+28+(choices_.size()>3?more_->sizeHint().width()+6:0);
        for(int i=0;i<3 && i+offset_<choices_.size();++i){
            int natural=candidates_[i]->sizeHint().width()+12;
            needed+=natural;
            static_cast<QHBoxLayout*>(strip_->layout())->setStretch(i+1,natural);
        }
        const int width=std::min(canvas->width(),needed);
        const int height=strip_->sizeHint().height();
        const int left=std::clamp(x()+cursorRect().x()-65,0,canvas->width()-width);
        const int below=y()+this->height()+4;
        const int above=y()-height-4;
        int top=below+height<=canvas->height()?below:std::max(0,above);
        strip_->setGeometry(left,top,width,height);
        strip_->raise();
    }

    void predict(bool inspectNative=false){
        choices_.clear();
        strip_->hide();
        auto cursor=textCursor();
        if(nativePreedit_||finished_||!predictions_||mode_->currentIndex()==0||cursor.hasSelection())return;
        const int id=mode_->currentIndex()-1;
        const auto block=cursor.block().text();
        until_=cursor.position();
        int end=cursor.positionInBlock();
        auto part=[](QChar c){return c.isLetter()||c.isMark()||c.unicode()==0x200c||c.unicode()==0x200d;};
        // Never offer to replace a fragment inside an existing word.
        if(end<block.size()&&part(block[end]))return;
        int begin=end;
        if(!roman_.isEmpty())begin=start_-cursor.block().position();
        else if(inspectNative)while(begin>0&&part(block[begin-1]))--begin;
        if(begin<0||begin>end||(begin>0&&part(block[begin-1])))return;
        from_=cursor.block().position()+begin;
        int last=begin;
        while(last>0&&block[last-1].isSpace())--last;

        QTextCursor prefix(document());
        prefix.setPosition(cursor.block().position()+last);
        prefix.setPosition(std::max(0,prefix.position()-2048),QTextCursor::KeepAnchor);
        choices_=typing::suggest(id,roman_,block.mid(begin,end-begin),prefix.selectedText());
        if(choices_.isEmpty())return;
        keepOnTab_=protectWords_&&typing::knownWord(id,roman_,block.mid(begin,end-begin));
        offset_=0;
        showChoices();
    }

    void showChoices(){
        if(choices_.isEmpty())return;
        const int id=mode_->currentIndex()-1;
        if(id<0)return;
        const auto current=textCursor().block().text().mid(from_-textCursor().block().position(),until_-from_);
        more_->setVisible(choices_.size()>3);
        more_->setText(QString("%1/%2 ›").arg(offset_/3+1).arg((choices_.size()+2)/3));
        auto reason=choices_[offset_].reason;
        reading_->setText(scripts[id].name+"\n"+(keepOnTab_?QString("Tab · Keep"):roman_.isEmpty()?reason:roman_.left(14)));
        for(int i=0;i<3;++i){
            auto* button=candidates_[i];
            button->setVisible(i+offset_<choices_.size());
            if(i+offset_>=choices_.size())continue;
            auto choice=choices_[i+offset_];
            if(!current.isEmpty()&&choice.word.startsWith(current)&&choice.word!=current)choice.reason="Extend";
            button->setText(QString::number(i+1)+"  "+choice.word+
                (choice.reason=="Extend"?"  +":choice.reason=="Spelling"?"  ✓":""));
            auto label=QString("%1  %2  ·  Alt+%3").arg(choice.reason,choice.word).arg(i+1);
            button->setAccessibleName(label);
            button->setToolTip(label+(roman_.isEmpty()?QString():"\nShift-click to remember this spelling locally"));
        }
        strip_->show();
        positionStrip();
    }

    void pageChoices(int direction){
        if(choices_.size()<=3)return;
        const int pages=(int(choices_.size())+2)/3;
        offset_=3*((offset_/3+pages+direction)%pages);
        showChoices();
    }

    void choose(int index,bool learn=false){
        if(index<0||index>=choices_.size())return;
        auto cursor=textCursor();
        if(cursor.hasSelection()||cursor.position()!=until_){resetComposition();return;}
        const auto replacement=choices_[index].word;
        if(learn&&!roman_.isEmpty()){
            const int id=mode_->currentIndex()-1;
            QSettings settings;
            const auto key=storageKey(id);
            auto lines=settings.value(key).toString().split('\n',Qt::SkipEmptyParts);
            lines.removeIf([&](const QString& line){return line.simplified().section(' ',0,0).compare(roman_,Qt::CaseInsensitive)==0;});
            lines.prepend(roman_.toLower()+" "+replacement);
            const auto data=lines.join('\n');
            auto error=typing::validateWords(data,id);
            if(error.isEmpty()){
                settings.setValue(key,data);
                settings.sync();
                if(settings.status()==QSettings::NoError)typing::setWords(data,id);
                else error="Could not save the shortcut.";
            }
            QToolTip::showText(mapToGlobal(cursorRect().bottomLeft()),error.isEmpty()?"Saved to My spellings":error,this);
        }
        cursor.setPosition(from_,QTextCursor::KeepAnchor);
        resetComposition();
        cursor.beginEditBlock();
        cursor.insertText(replacement);
        cursor.endEditBlock();
        setTextCursor(cursor);
        setFocus();
    }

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
        remember();
        predict();
    }

    bool event(QEvent* event) override {
        if(event->type()==QEvent::KeyPress && (!choices_.isEmpty()||!roman_.isEmpty())){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_Tab && key->modifiers()==Qt::NoModifier){
                if(choices_.isEmpty()||keepOnTab_)resetComposition();
                else choose(offset_);
                return true;
            }
        }
        if(event->type()==QEvent::ShortcutOverride){
            auto* key=static_cast<QKeyEvent*>(event);
            if((key->modifiers()==Qt::AltModifier&&choices_.size()>3&&
                (key->key()==Qt::Key_Right||key->key()==Qt::Key_Left))||
               key->matches(QKeySequence::Undo)||key->matches(QKeySequence::Redo)||
               (key->key()==Qt::Key_E&&key->modifiers()==Qt::ControlModifier)||
               (key->modifiers()==Qt::AltModifier && key->key()==Qt::Key_0 && (!roman_.isEmpty()||!rawToken_.isEmpty())) ||
               (key->modifiers()==Qt::AltModifier && key->key()==Qt::Key_M && mode_->currentIndex()==1 && !roman_.isEmpty()) ||
               (key->modifiers()==Qt::AltModifier && key->key()>=Qt::Key_1 && key->key()<=Qt::Key_3 && !choices_.isEmpty()) ||
               (key->key()==Qt::Key_Space && key->modifiers()==Qt::ControlModifier && mode_->currentIndex()>0) ||
               !(key->modifiers()&(Qt::ControlModifier|Qt::MetaModifier|Qt::AltModifier)) ||
               key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter){
                event->accept();
                return true;
            }
        }
        return QPlainTextEdit::event(event);
    }
    bool eventFilter(QObject* obj,QEvent* e) override {
        if(popup_)return false;
        if(!finished_ && e->type()==QEvent::Shortcut)finish(true);
        if(!finished_ && e->type()==QEvent::MouseButtonPress){
            auto* target=qobject_cast<QWidget*>(obj);
            if(target && target->objectName()=="writingTools")return false;
            if(target && target->window()==window() && target!=this && !isAncestorOf(target)
                && target!=strip_ && !strip_->isAncestorOf(target)
                && target!=mode_ && !mode_->isAncestorOf(target))finish(true);
        }
        return QPlainTextEdit::eventFilter(obj,e);
    }
    void focusOutEvent(QFocusEvent* e) override {
        QPlainTextEdit::focusOutEvent(e);
        // Mouse clicks are handled by eventFilter. Qt may move focus to the
        // canvas before a non-focusable suggestion button receives the press.
        if(!popup_ && e->reason()!=Qt::MouseFocusReason && e->reason()!=Qt::PopupFocusReason && e->reason()!=Qt::ActiveWindowFocusReason
            && !mode_->hasFocus())
            finish(true);
    }
    void mousePressEvent(QMouseEvent* e) override {
        resetComposition();
        QPlainTextEdit::mousePressEvent(e);
    }
    void inputMethodEvent(QInputMethodEvent* e) override {
        resetComposition();
        nativePreedit_=!e->preeditString().isEmpty();
        QPlainTextEdit::inputMethodEvent(e);
        if(e->preeditString().isEmpty()&&!e->commitString().isEmpty())predict(true);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(nativePreedit_){QPlainTextEdit::keyPressEvent(e);return;}
        if(choices_.size()>3&&e->modifiers()==Qt::AltModifier&&
           (e->key()==Qt::Key_Right||e->key()==Qt::Key_Left)){
            pageChoices(e->key()==Qt::Key_Right?1:-1);
            return;
        }
        if(e->key()==Qt::Key_Shift||e->key()==Qt::Key_Alt||e->key()==Qt::Key_Control||
           e->key()==Qt::Key_Meta||e->key()==Qt::Key_AltGr)return;
        if(e->modifiers()==Qt::AltModifier && e->key()==Qt::Key_0 && !rawToken_.isEmpty()){
            keepLiteral();
            return;
        }
        if(e->modifiers()==Qt::AltModifier && e->key()==Qt::Key_0 && !roman_.isEmpty()){
            choices_={{roman_,"Roman"}};
            from_=start_;
            until_=textCursor().position();
            choose(0);
            return;
        }
        if(e->modifiers()==Qt::AltModifier && e->key()==Qt::Key_M &&
           mode_->currentIndex()==1 && !roman_.isEmpty()){
            auto reading=typing::mayekReading(roman_);
            if(reading.isEmpty())return;
            choices_={{reading,"Mayek AI"}};
            from_=start_;
            until_=textCursor().position();
            choose(0);
            return;
        }
        if(e->matches(QKeySequence::Undo)){history(true);return;}
        if(e->matches(QKeySequence::Redo)){history(false);return;}
        if(e->key()==Qt::Key_E&&e->modifiers()==Qt::ControlModifier){
            writing(viewport()->mapToGlobal(cursorRect().bottomLeft()));return;
        }
        if(e->key()==Qt::Key_F8){
            predictions_=!predictions_;
            predict(true);
            return;
        }
        if(e->key()==Qt::Key_Space&&e->modifiers()==Qt::ControlModifier&&mode_->currentIndex()>0){
            predictions_=true;
            predict(true);
            return;
        }
        if(!choices_.isEmpty()&&e->modifiers()==Qt::AltModifier&&e->key()>=Qt::Key_1&&e->key()<=Qt::Key_3){
            choose(offset_+e->key()-Qt::Key_1);
            return;
        }
        if(e->key()==Qt::Key_Escape){finish(false);return;}
        if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) && e->modifiers()&Qt::ControlModifier){
            finish(true);return;
        }
        if(e->key()==Qt::Key_F7){
            resetComposition();
            if(mode_->currentIndex()>0){
                returnMode_=mode_->currentIndex();
                mode_->setCurrentIndex(0);
            }else mode_->setCurrentIndex(returnMode_);
            return;
        }
        if(e->key()==Qt::Key_F6){
            resetComposition();
            mode_->setCurrentIndex((mode_->currentIndex()+1)%mode_->count());
            return;
        }
        if(mode_->currentIndex()>0 && !(e->modifiers()&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))){
            if(e->key()==Qt::Key_Backspace && !roman_.isEmpty()){
                roman_.chop(1);
                rawToken_.chop(1);
                replaceWord();
                return;
            }
            // Edit committed Indic clusters as units. Active phonetic input
            // above still removes one Roman keystroke at a time.
            if(e->modifiers()==Qt::NoModifier&&!literal_&&!textCursor().hasSelection()&&
               (e->key()==Qt::Key_Backspace||e->key()==Qt::Key_Delete)){
                auto c=textCursor();
                const auto block=c.block().text();
                const int pos=c.positionInBlock();
                QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme,block);
                finder.setPosition(pos);
                const bool back=e->key()==Qt::Key_Backspace;
                const int start=back||!finder.isAtBoundary()?int(finder.toPreviousBoundary()):pos;
                finder.setPosition(pos);
                const int end=!back||!finder.isAtBoundary()?int(finder.toNextBoundary()):pos;
                if(start>=0&&end>start+1&&typing::detectScript(block.mid(start,end-start))>=0){
                    resetComposition();
                    const int origin=c.block().position();
                    c.setPosition(origin+start);
                    c.setPosition(origin+end,QTextCursor::KeepAnchor);
                    c.removeSelectedText();
                    setTextCursor(c);
                    return;
                }
            }
            const auto typed=e->text();
            if(literal_&&typed.size()==1&&typed.front().unicode()>32&&typed.front().unicode()<127){
                // Once protected, append directly rather than replacing the whole URL.
                composing_=true;
                insertPlainText(typed);
                composing_=false;
                rawToken_+=typed;
                remember();
                return;
            }
            if(e->key()==Qt::Key_Backspace&&literal_&&rawToken_.size()>1){
                rawToken_.chop(1);
                keepLiteral();
                return;
            }
            const bool ascii=typed.size()==1&&typed.front().unicode()>32&&typed.front().unicode()<127;
            if(ascii&&(literal_||typed.front().isLetterOrNumber()||QString("._+-@:/").contains(typed))){
                if(rawToken_.isEmpty()){
                    tokenStart_=textCursor().selectionStart();
                    if(!roman_.isEmpty()){tokenStart_=start_;rawToken_=roman_;}
                }
                rawToken_+=typed;
                const auto lower=rawToken_.toLower();
                static const QRegularExpression domain(
                    R"(^[a-z0-9][a-z0-9.-]*\.(?:com|org|net|edu|gov|co\.in|in|io|biz|info|studio)$)");
                if(literal_||typed=="@"||lower=="mailto:"||domain.match(lower).hasMatch()||lower=="www."||lower=="https:"||lower=="http:"||
                   (typed.front().isDigit()&&(rawToken_.front()=='+'||
                    (rawToken_.front().isLetter()&&rawToken_.contains('-'))))||
                   (typed.front().isDigit()&&rawToken_.size()>1&&rawToken_.at(rawToken_.size()-2).isLetter())||
                   (typed.front().isLetter()&&rawToken_.size()>1&&rawToken_.at(rawToken_.size()-2).isDigit())){
                    keepLiteral();
                    return;
                }
                if(!typed.front().isLetter()&&!(nativeDigits_&&typed.front().isDigit())){
                    composing_=true;
                    insertPlainText(typed);
                    composing_=false;
                    roman_.clear();choices_.clear();strip_->hide();remember();
                    return;
                }
            }else rawToken_.clear();
            if(typed.size()==1 && typed.front().unicode()<128 &&
                (typed.front().isLetter()||(nativeDigits_&&typed.front().isDigit())||typed=="~"||typed=="|"||typed=="'")){
                if(roman_.isEmpty())start_=textCursor().selectionStart();
                roman_+=typed;
                replaceWord();
                return;
            }
        }
        resetComposition();
        QPlainTextEdit::keyPressEvent(e);
        if(e->text()==" "||e->matches(QKeySequence::Paste))predict(true);
    }
public:
    std::function<void(QString,bool)> complete;
    CanvasText(QWidget* canvas,QComboBox* mode):QPlainTextEdit(canvas),mode_(mode){
        strip_=new QFrame(canvas);
        strip_->hide();
        strip_->setObjectName("typingChoices");
        strip_->setAttribute(Qt::WA_NoMousePropagation);
        strip_->setFocusProxy(this);
        strip_->setStyleSheet("#typingChoices{background:#232635;border:1px solid #8476dc;border-radius:6px;}"
            "QLabel{color:#c5c2ff;font-size:12px;} QPushButton{padding:3px 6px;font-size:16px;"
            "color:white;background:#32364b;border:0;border-radius:4px;}"
            "QPushButton:hover{background:#5243ab;}");
        auto* row=new QHBoxLayout(strip_);
        row->setContentsMargins(6,4,6,4);
        row->setSpacing(4);
        reading_=new QLabel;
        reading_->setMaximumWidth(104);
        reading_->setTextFormat(Qt::PlainText);
        row->addWidget(reading_);
        for(int i=0;i<3;++i){
            auto* b=new QPushButton;
            candidates_[i]=b;
            b->setFocusPolicy(Qt::NoFocus);
            b->setFocusProxy(this);
            b->setObjectName("candidate"+QString::number(i));
            b->setCursor(Qt::PointingHandCursor);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            b->setMinimumWidth(42);
            row->addWidget(b);
            connect(b,&QPushButton::clicked,this,[this,i]{choose(offset_+i,QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));});
        }
        more_=new QPushButton;
        more_->setObjectName("moreSuggestions");
        more_->setFocusPolicy(Qt::NoFocus);
        more_->setFocusProxy(this);
        more_->setAccessibleName("Next suggestions");
        more_->setToolTip("More suggestions · Alt+Right or Alt+Left");
        more_->setCursor(Qt::PointingHandCursor);
        row->addWidget(more_);
        connect(more_,&QPushButton::clicked,this,[this]{pageChoices(1);});
        setObjectName("canvasText");
        setAccessibleName("On-canvas text");
        setLineWrapMode(NoWrap);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setTabChangesFocus(true);
        document()->setDocumentMargin(2);
        connect(this,&QPlainTextEdit::cursorPositionChanged,this,[this]{if(!composing_)resetComposition();});
        connect(this,&QPlainTextEdit::selectionChanged,this,[this]{if(!composing_)resetComposition();});
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{resetComposition();});
        connect(mode,&QComboBox::activated,this,[this]{if(!finished_)setFocus();});
        auto* spell=new QTimer(this);
        spell->setSingleShot(true);
        connect(spell,&QTimer::timeout,this,[this]{if(!finished_)review();});
        connect(this,&QPlainTextEdit::textChanged,this,[spell]{spell->start(450);});
        qApp->installEventFilter(this);
    }
    void reposition(){positionStrip();}
    void finish(bool accept){
        if(finished_)return;
        finished_=true;
        qApp->removeEventFilter(this);
        if(hasFocus()){
            if(accept)QGuiApplication::inputMethod()->commit();
            else QGuiApplication::inputMethod()->reset();
        }
        strip_->hide();
        strip_->deleteLater();
        hide();
        complete(toPlainText(),accept);
        deleteLater();
    }
};
}

void MainWindow::writing_tools(){
    if(auto* field=canvas_->findChild<QPlainTextEdit*>("canvasText"))
        static_cast<CanvasText*>(field)->writing(field->mapToGlobal(field->cursorRect().bottomLeft()));
    else statusBar()->showMessage("Click the page with Text to start editing, then open Writing tools.",6000);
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
    update_context();
    field->style=text;
    load_ink(*field,text);
    auto place=[this,field,point,factor=scale/canvas_->zoom()]{
        const auto& style=field->style;
        const int px=int(std::clamp(canvas_->zoom()*factor*style.font_size_px,1.,2048.));
        auto c=style.fill_color;
        auto ink=QColor::fromRgbF(c.r,c.g,c.b);
        auto css=QString("QPlainTextEdit {background:transparent; color:%1; border:1px dashed #7463ee; padding:0; font-size:%2px;}").arg(ink.name()).arg(px);
        if(field->styleSheet()!=css)field->setStyleSheet(css);
        auto path=QString::fromStdString(style.font_path);
        if(field->property("face")!=path||field->font().pixelSize()!=px){
            auto font=field->font();
            QRawFont face(path,18);
            if(face.isValid()){
                font.setFamilies({face.familyName(),"Noto Sans Meetei Mayek","Noto Sans Bengali","Noto Sans Devanagari"});
                font.setStyleName(face.styleName());
            }
            font.setPixelSize(px);
            font.setLetterSpacing(QFont::AbsoluteSpacing,style.tracking_em*px);
            field->setFont(font);
            field->setProperty("face",path);
        }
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
        field->reposition();
    };
    // Wait until Qt has shaped the block and updated the fallback font metrics.
    connect(field,&QPlainTextEdit::textChanged,field,[field,place]{
        QTimer::singleShot(0,field,place);
    });
    auto* watch=new QTimer(field);
    connect(watch,&QTimer::timeout,field,[this,field,point,place,last=canvas_->canvas_position(point),
            zoom=canvas_->zoom(),size=canvas_->size()]()mutable{
        if(last==canvas_->canvas_position(point)&&zoom==canvas_->zoom()&&size==canvas_->size())return;
        last=canvas_->canvas_position(point);zoom=canvas_->zoom();size=canvas_->size();place();
    });
    watch->start(35);
    if(hit)field->openLayout=[this,hit]{if(doc_.find_layer(*hit))edit_type({},hit);};
    field->fitText=[this,field,hit]{
        auto candidate=field->style;
        store_ink(*field,candidate);
        auto world=hit?doc_.layers.at(*hit).common.transform:Transform2d{};
        auto fits=[&](double px){
            candidate.font_size_px=px;
            prepress::PreflightReport report;
            prepress::PreflightEngine::check_text(report,doc_,candidate,world,"");
            return !report.has_code("TEXT_TRIM")&&!report.has_code("TEXT_OVERFLOW");
        };
        double lo=1,hi=candidate.font_size_px;
        if(fits(hi))return;
        if(!fits(lo)){QMessageBox::information(field,"Fit","Move the text inside the page first.");return;}
        for(int i=0;i<14;++i){
            double mid=(lo+hi)/2;
            if(fits(mid))lo=mid;else hi=mid;
        }
        field->style.font_size_px=std::max(1.,std::floor(lo));
        field->dirty=true;field->place();
    };
    auto apply=[field](doc::Layer& target){
        target.common.kind=doc::LayerKind::Text;
        target.common.name=field->toPlainText().section('\n',0,0).left(60).toStdString();
        target.text=field->style;
        store_ink(*field,target.text);
    };
    auto draftPath=recovery_.root_dir()/uuid_to_string(doc_.id)/"typing.ogd";
    auto* draft=new QTimer(field);
    draft->setSingleShot(true);
    auto changed=[field,draft]{
        field->dirty=true;
        if(!draft->isActive())draft->start(500);
    };
    connect(field,&QPlainTextEdit::textChanged,field,changed);
    field->place=[place,changed]{place();changed();};
    connect(draft,&QTimer::timeout,field,[this,field,hit,apply,draftPath,id=doc_.id]{
        if(doc_.id!=id||field->isHidden())return;
        if(field->toPlainText().trimmed().isEmpty()){
            std::error_code error;
            std::filesystem::remove(draftPath,error);
            return;
        }
        auto copy=doc_.snapshot();
        {
            if(hit)apply(copy.layers.at(*hit));
            else{
                doc::Layer item;
                apply(item);
                copy.root_layer_ids.push_back(item.common.id);
                copy.layers.emplace(item.common.id,std::move(item));
            }
        }
        if(!formats::save_ogd(copy,draftPath))statusBar()->showMessage("Draft recovery failed. Save your work.",10000);
    });
    field->complete=[this,field,hit,apply,draft,draftPath,id=doc_.id](QString value,bool accept){
        draft->stop();
        field->setObjectName({});
        canvas_->editing_text.reset();
        canvas_->update();
        statusBar()->clearMessage();
        if(doc_.id!=id)return;
        canvas_->set_selected_layer(hit);
        if(accept&&field->dirty){
            if(!value.trimmed().isEmpty()){
                if(hit)edit_layer(*hit,apply,"Type on canvas");
                else {doc::Layer added;apply(added);insert_layer(std::move(added));}
            }else if(hit){
                bool clipped=false;
                for(auto& [key,item]:doc_.layers)if(item.common.clipping_base_id==hit)clipped=true;
                if(clipped)QMessageBox::information(this,"Text kept","Release clipping before deleting its base.");
                else if(QMessageBox::question(this,"Empty text","Remove this empty text layer? Choose No to restore its contents.",
                    QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes){
                    if(dispatcher_.dispatch(doc_,std::make_unique<cmd::RemoveLayerCommand>(*hit)))
                        canvas_->set_selected_layer({});
                }
            }
        }
        std::error_code error;
        std::filesystem::remove(draftPath,error);
        if(error)statusBar()->showMessage("Could not remove the previous typing draft.",10000);
        refresh_panels();
    };
    place();
    field->show();
    field->setFocus();
    if(hit)field->selectAll();
    auto hint=[this]{
        int id=typing_language_->currentIndex()-1;
        QString example=id<0?"System keyboard   F7  Resume phonetic input":QString("Try %1 → %2").arg(scripts[id].example,convert(scripts[id].example,id));
        if(id>=0)example+="   Alt+0  Latin token   F7  Literal mode";
        if(id==0)example+="   Alt+M  Mayek AI reading";
        statusBar()->showMessage("Editing  ·  "+example+"   Ctrl+E  Tools   F6  Language   Ctrl+Enter  Done   Esc  Cancel");
    };
    connect(typing_language_,&QComboBox::currentIndexChanged,field,hint);
    hint();
}
}
