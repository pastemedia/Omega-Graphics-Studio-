// SPDX-License-Identifier: GPL-3.0-or-later
#include "typing_engine.hpp"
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
    auto* intro=new QLabel("Enter a Roman key and one word per line. Your entries take priority on this device. "
                           "Delete a line to restore the built-in spelling.");
    intro->setWordWrap(true);
    box.addWidget(intro);
    auto* tabs=new QTabWidget;
    box.addWidget(tabs);
    QSettings settings;
    const QString samples[]={"meitei ꯃꯤꯇꯩ","bhalo ভাল","hindi हिंदी"};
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
    QString roman_;
    int start_=0;
    bool composing_=false;
    bool finished_=false;

    QFrame* strip_;
    QLabel* reading_;
    QPushButton* candidates_[3]{};
    QList<typing::Choice> choices_;
    int from_=0;
    int until_=0;
    bool predictions_=true;

    void resetComposition(){
        roman_.clear();
        choices_.clear();
        strip_->hide();
    }

    void positionStrip(){
        if(choices_.isEmpty()||finished_)return;
        auto* canvas=parentWidget();
        int needed=reading_->sizeHint().width()+24;
        for(int i=0;i<choices_.size();++i){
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
        if(finished_||!predictions_||mode_->currentIndex()==0||cursor.hasSelection())return;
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
        int prev=last;
        while(prev>0&&part(block[prev-1]))--prev;
        choices_=typing::suggest(id,roman_,block.mid(begin,end-begin),block.mid(prev,last-prev));
        if(choices_.isEmpty())return;
        auto reason=choices_.front().reason;
        reading_->setText(roman_.isEmpty()?reason:reason+"\n"+roman_.left(14));
        for(int i=0;i<3;++i){
            auto* button=candidates_[i];
            button->setVisible(i<choices_.size());
            if(i>=choices_.size())continue;
            auto choice=choices_[i];
            button->setText(QString::number(i+1)+"  "+choice.word);
            auto label=QString("%1  %2  ·  Alt+%3").arg(choice.reason,choice.word).arg(i+1);
            button->setAccessibleName(label);
            button->setToolTip(label);
        }
        strip_->show();
        positionStrip();
    }

    void choose(int index){
        if(index<0||index>=choices_.size())return;
        auto cursor=textCursor();
        if(cursor.hasSelection()||cursor.position()!=until_){resetComposition();return;}
        const auto replacement=choices_[index].word;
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
        predict();
    }

    bool event(QEvent* event) override {
        if(event->type()==QEvent::KeyPress && !choices_.isEmpty()){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_Tab && key->modifiers()==Qt::NoModifier){choose(0);return true;}
        }
        if(event->type()==QEvent::ShortcutOverride){
            auto* key=static_cast<QKeyEvent*>(event);
            if((key->modifiers()==Qt::AltModifier && key->key()==Qt::Key_M && mode_->currentIndex()==1 && !roman_.isEmpty()) ||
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
        if(!finished_ && e->type()==QEvent::Shortcut)finish(true);
        if(!finished_ && e->type()==QEvent::MouseButtonPress){
            auto* target=qobject_cast<QWidget*>(obj);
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
        if(e->reason()!=Qt::MouseFocusReason && e->reason()!=Qt::PopupFocusReason && e->reason()!=Qt::ActiveWindowFocusReason
            && !mode_->hasFocus())
            finish(true);
    }
    void mousePressEvent(QMouseEvent* e) override {
        resetComposition();
        QPlainTextEdit::mousePressEvent(e);
    }
    void inputMethodEvent(QInputMethodEvent* e) override {
        resetComposition();
        QPlainTextEdit::inputMethodEvent(e);
        if(e->preeditString().isEmpty()&&!e->commitString().isEmpty())predict(true);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Shift||e->key()==Qt::Key_Alt||e->key()==Qt::Key_Control||
           e->key()==Qt::Key_Meta||e->key()==Qt::Key_AltGr)return;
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
            choose(e->key()-Qt::Key_1);
            return;
        }
        if(e->key()==Qt::Key_Escape){finish(false);return;}
        if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) && e->modifiers()&Qt::ControlModifier){
            finish(true);return;
        }
        if(e->key()==Qt::Key_F6){
            resetComposition();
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
            connect(b,&QPushButton::clicked,this,[this,i]{choose(i);});
        }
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
        field->reposition();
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
        if(id==0)example+="   Alt+M  Mayek AI reading";
        statusBar()->showMessage(example+"   Tab  Choose   Alt+1–3  Options   F6  Language   F8  Hints   Ctrl+Enter  Done");
    };
    connect(typing_language_,&QComboBox::currentIndexChanged,field,hint);
    hint();
}
}
