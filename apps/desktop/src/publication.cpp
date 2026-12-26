// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include "safe_output.hpp"
#include "studio_art.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/tools/vector_shapes.hpp"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QSpinBox>
#include <QTimer>
#include <QApplication>
#include <QSaveFile>
#include <QSettings>
#include <QInputDialog>
#include <cmath>
#include <QLineEdit>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <map>

namespace omega::ui {
namespace {
using Pages=std::vector<doc::Document>;
struct Recipe {
    QString name="FIELD NOTES";
    int columns=2,size=15,leading=140,style=0;
    bool contents=true,justify=false,illustrate=true;
};
struct Section {QString heading,body;};
struct Edition {
    Pages pages;
    QString error;
    int frames=0;
};
constexpr doc::ColorRgba dark{.08f,.14f,.22f,1},red{.72f,.19f,.09f,1},teal{.02f,.32f,.32f,1};
doc::Document sheet(const QString& title){
    auto d=doc::Document::create_from_physical(title.toStdString(),{210,297,PhysicalUnit::Millimeters},300,300);
    auto bleed=JsonValue::make_object();
    for(auto side:{"top_mm","bottom_mm","left_mm","right_mm"})bleed[side]=3.;
    auto press=JsonValue::make_object();
    press["bleed"]=bleed;
    d.extra_metadata["prepress"]=press;
    return d;
}
doc::Layer& add(doc::Document& page,const std::string& name,doc::LayerKind kind){
    doc::Layer l;
    l.common.name=name;
    l.common.kind=kind;
    // Decorative vector coordinates use a half-resolution design grid.
    if(kind==doc::LayerKind::Vector)l.common.transform=Transform2d::scale(2.,2.);
    const auto id=l.common.id;
    page.root_layer_ids.push_back(id);
    return page.layers.emplace(id,std::move(l)).first->second;
}
void rule(doc::Document& page,int x,int y,int width,int height,doc::ColorRgba ink){
    auto path=tools::make_rectangle({double(x),double(y),double(width),double(height)});
    path.fill=doc::FillStyle{ink,doc::FillRule::NonZero};
    path.stroke.reset();
    add(page,"Rule",doc::LayerKind::Vector).vector.paths.push_back(std::move(path));
}
// Vector vignettes occupy a reserved band, never the live body frame.
void vignette(doc::Document& page,int index,doc::ColorRgba accent){
    constexpr doc::ColorRgba paper{.98f,.93f,.82f,1},sun{1,.66f,.15f,1},aqua{.4f,.77f,.7f,1};
    auto& layer=add(page,"Editorial illustration",doc::LayerKind::Vector);
    auto shape=[&](doc::VectorPath path,doc::ColorRgba ink){
        path.fill=doc::FillStyle{ink,doc::FillRule::NonZero};
        path.stroke.reset();
        layer.vector.paths.push_back(std::move(path));
    };
    auto box=[&](double x,double y,double w,double h,doc::ColorRgba c){
        shape(tools::make_rectangle({x,y,w,h}),c);
    };
    auto disk=[&](double x,double y,double r,doc::ColorRgba c){
        shape(tools::make_ellipse({x-r,y-r,r*2,r*2}),c);
    };
    box(88,960,1064,590,paper);
    switch(index%4){
    case 0:
        for(int i=0;i<8;++i){
            int x=122+i*126;
            box(x,1010,112,490,i%3==0?accent:i%3==1?dark:teal);
            disk(x+56,1090+i%3*132,47,i%2?paper:sun);
            box(x+17,1440,78,8,paper);
        }
        break;
    case 1:
        disk(805,1202,185,accent);
        for(int i=0;i<6;++i)box(575,1210+i*20,445,3+i,paper);
        box(88,1328,1064,222,teal);
        for(int i=0;i<8;++i)box(696+i%3*31,1344+i*24,256-i*19,6,aqua);
        for(int i=0;i<6;++i)box(146+i*47,1080+(i*61)%170,8,306-(i*61)%170,dark);
        for(int i=0;i<6;++i)box(142+i*47,1060+(i*61)%170,16,77,dark);
        for(int i=0;i<5;++i)box(370+i*14,1420+i*12,284-i*28,12,dark);
        break;
    case 2:
        box(88,960,1064,590,dark);
        for(int i=0;i<3;++i){
            int x=151+i*318;
            box(x,1022,300,466,paper);
            disk(x+150,1190,126,i==0?accent:i==1?teal:sun);
            for(int j=0;j<5;++j)box(x+31,1318+j*25,238-j*14,6,dark);
        }
        break;
    default:
        for(int j=0;j<2;++j)for(int i=0;i<4;++i){
            int x=218+i*267,y=1118+j*270;
            disk(x,y,118,(i+j)%2?accent:dark);
            disk(x,y,79,(i+j)%2?sun:aqua);
            disk(x,y,41,paper);
        }
    }
}
QString field(const doc::Layer& layer,const char* key){
    auto* value=layer.common.extra_metadata.find(key);
    return value&&value->is_string()?QString::fromStdString(value->as_string()):QString{};
}
QString draft(){
    return QString::fromUtf8(R"(# Along the lake
Just after dawn a thin ribbon of light crosses Loktak. A boat slips between two floating islands. From the bank, its wake looks like a line drawn in silver.

The best place to start a sketch is often the space between things. Mark the distance between the prow and the horizon. Leave the water alone until the last wash of colour.

# The print table
On the studio table, three sheets of paper hold the same image. The smooth sheet catches every line of the reeds. The rough sheet turns the sky into a fine grain.

Keep the proofs beside a window. Fold each one down the middle and see which details disappear into the spine. Write the paper name on the back before passing the sheets around.

# A page of letters
ꯃꯩꯇꯩ ꯃꯌꯦꯛ
বাংলা ভাষা
हिन्दी भाषा

A second reader checks each line before the final run. We leave a wide margin for pencil marks and keep one clean copy for the archive.)");
}

// Each page break keeps its original separator. Reflow reads current frame text,
// so an edit made after the book was first built is included in the next edition.
QString readStory(const std::vector<const doc::Document*>& docs,Recipe& r){
    std::map<int,QString> parts;
    int count=0;
    QString chain;
    for(auto* d:docs)for(const auto& [id,l]:d->layers){
        auto link=field(l,"storyId");
        if(link.isEmpty())continue;
        if(!chain.isEmpty()&&chain!=link)return {};
        chain=link;
        int seq=field(l,"storyOrder").toInt();
        int total=field(l,"storyCount").toInt();
        if(seq<1||seq>total||total>100||(count&&total!=count)||parts.contains(seq)||
           l.common.kind!=doc::LayerKind::Text)return {};
        count=total;
        auto part=field(l,"storyBefore")+QString::fromStdString(l.text.text_utf8);
        parts.emplace(seq,part);
        if(seq==1){
            auto o=QJsonDocument::fromJson(field(l,"storyStyle").toUtf8()).object();
            r.name=o["name"].toString().left(50);
            r.columns=o["columns"].toInt(2);r.size=o["size"].toInt(15);
            r.leading=o["leading"].toInt(140);r.style=o["style"].toInt();
            r.illustrate=o["illustrate"].toBool(true);r.contents=o["contents"].toBool();r.justify=o["justify"].toBool();
        }
    }
    if(int(parts.size())!=count)return {};
    QString source;
    for(const auto& part:parts)source+=part.second;
    return source;
}

Edition compose(const QString& source,const Recipe& r,QProgressDialog* progress=nullptr){
    auto fail=[](QString msg){return Edition{{},msg,0};};
    if(source.size()>100000)return fail("Limit this edition to 100,000 characters.");
    if(r.name.trimmed().isEmpty())return fail("Enter a publication name.");
    QList<Section> sections;
    for(auto line:source.split('\n')){
        if(line.startsWith("# ")){
            sections.append(Section{line.mid(2).trimmed(),{}});
        }else{
            if(sections.isEmpty()&&line.trimmed().isEmpty())continue;
            if(sections.isEmpty())sections.append(Section{r.name,{}});
            sections.last().body+=line+"\n";
        }
    }
    if(sections.isEmpty())return fail("Enter a story to begin.");
    if(sections.size()>(r.contents?16:50))return fail("Use up to 16 sections with Contents, or 50 without.");
    Edition result;
    auto& pages=result.pages;
    pages.reserve(51);
    if(r.contents)pages.push_back(sheet("Contents"));
    auto accent=r.style==1?dark:r.style==2?teal:red;
    auto font=typo::TextShaper::find_default_system_font();
    typo::TextShaper shaper;
    auto fallback=typo::FontFallbackChain::system_default();
    auto fits=[&](const doc::TextPayload& t){
        auto layout=typo::TextLayoutEngine::layout_payload(t,shaper,fallback);
        return layout&&!layout.value().has_overflow;
    };
    auto label=[&](doc::Document& page,const char* name,QString value,int x,int y,int size,int width,doc::ColorRgba ink){
        auto& l=add(page,name,doc::LayerKind::Text);
        auto& t=l.text;
        t.font_path=font;t.origin_x=2*x;t.origin_y=2*y;t.font_size_px=2*size;t.fill_color=ink;
        t.text_utf8=value.toStdString();
        t.layout_mode=doc::TextLayoutMode::Frame;t.frame_width=2*width;t.frame_height=2;
        while(t.font_size_px>48&&!fits(t))t.font_size_px=std::max(48.,t.font_size_px-4.);
        return &l;
    };
    auto chain=uuid_to_string(generate_uuid_v4());
    std::vector<doc::Layer*> links;
    auto link=[&](doc::Layer* layer,QString before){
        auto& meta=layer->common.extra_metadata;
        meta["storyId"]=chain;
        meta["storyBefore"]=before.toStdString();
        meta["storyOrder"]=std::to_string(links.size()+1);
        links.push_back(layer);
    };
    if(r.contents){
        pages.front().extra_metadata["omegaContents"]="1";
        label(pages.front(),"Title","Contents",86,263,96,1068,dark);
        rule(pages.front(),88,320,1064,7,accent);
        if(r.illustrate&&sections.size()<=7)vignette(pages.front(),0,accent);
    }
    int section=0;
    for(auto& article:sections){
        if(article.heading.isEmpty()||article.body.trimmed().isEmpty())
            return fail(QString("Section %1 needs both a title and text.").arg(section+1));
        if(article.heading.size()>96)return fail("Shorten the section title to 96 characters.");
        if(r.contents){
            auto& toc=pages.front();
            int y=414+section*75;
            auto* entry=label(toc,"Section",article.heading,90,y,37,928,dark);
            if(!fits(entry->text))return fail("Shorten the contents entry for "+article.heading);
            label(toc,"Page",QString::number(pages.size()+1),1070,y,38,85,accent);
        }
        ++section;
        auto body=article.body.trimmed();
        bool first=true;
        QString before="\n";
        while(!body.isEmpty()){
            if(pages.size()>=50)return fail("More than 50 pages. Split the story or reduce the type size.");
            if(progress){
                progress->setValue(int(pages.size()));
                QApplication::processEvents();
                if(progress->wasCanceled())return fail("Composition cancelled. Your text is still here.");
            }
            pages.push_back(sheet(article.heading));
            auto& page=pages.back();
            int top=202;
            if(first){
                auto* title=label(page,"Section heading",article.heading,86,261,r.style==1?77:88,1068,dark);
                if(!fits(title->text))return fail("Shorten the heading for "+article.heading);
                link(title,section==1?"# ":"\n\n# ");
                rule(page,88,317,r.style==1?1064:148,9,accent);
                top=405;
            }
            auto& frame=add(page,"Story "+std::to_string(result.frames+1),doc::LayerKind::Text);
            auto& t=frame.text;
            t.font_path=font;t.fill_color=dark;t.origin_x=176;t.origin_y=2*top;
            t.layout_mode=doc::TextLayoutMode::Frame;t.frame_width=2128;t.frame_height=2*(1560-top);
            t.column_count=r.columns;t.column_gap_px=80;t.font_size_px=r.size*300./72.;
            t.leading_multiplier=r.leading/100.;
            t.align=r.justify?doc::TextAlign::Justify:doc::TextAlign::Left;
            // Search only at word boundaries. A single overwide word must never be discarded.
            QList<int> breaks;
            for(int i=1;i<body.size()&&i<=12000;++i)
                if((body[i]==' '||body[i]=='\n')&&!body[i-1].isSpace())breaks<<i;
            if(body.size()<=12000)breaks<<int(body.size());
            int lo=0,hi=int(breaks.size());
            // Use the first overflowing line as a pagination hint. Check the
            // actual prefix and next word since shaping can change at a break.
            if(hi){
                t.text_utf8=body.left(breaks.back()).toStdString();
                auto measured=typo::TextLayoutEngine::layout_payload(t,shaper,fallback);
                if(measured&&!measured.value().has_overflow)lo=hi;
                else if(measured){
                    for(const auto& line:measured.value().lines){
                        if(line.baseline_y<=t.frame_height||!line.byte_start||line.byte_start>t.text_utf8.size())continue;
                        const auto pos=QString::fromUtf8(t.text_utf8.data(),qsizetype(line.byte_start)).size();
                        int guess=int(std::lower_bound(breaks.begin(),breaks.end(),pos)-breaks.begin());
                        if(guess>0&&guess<hi){
                            t.text_utf8=body.left(breaks[guess-1]).toStdString();
                            if(fits(t)){
                                lo=guess;
                                t.text_utf8=body.left(breaks[guess]).toStdString();
                                if(!fits(t))hi=lo;
                            }else hi=guess-1;
                        }
                        break;
                    }
                }
            }
            while(lo<hi){
                int mid=(lo+hi)/2;
                t.text_utf8=body.left(breaks[mid]).toStdString();
                if(fits(t))lo=mid+1;else hi=mid;
            }
            if(!lo)return fail("A word cannot fit in "+article.heading+". Use wider columns or smaller text.");
            int end=breaks[lo-1];
            t.text_utf8=body.left(end).toStdString();
            if(end==body.size()){
                auto laid=typo::TextLayoutEngine::layout_payload(t,shaper,fallback);
                if(!laid)return fail("Could not measure "+article.heading);
                int rows=(int(laid.value().lines.size())+r.columns-1)/r.columns;
                double height=std::max(1.,(rows-1)*laid.value().line_height+.5);
                double original=t.frame_height;
                t.frame_height=std::min(original,height);
                if(!fits(t))t.frame_height=original;
                if(r.illustrate&&t.origin_y+t.frame_height+t.font_size_px<1820)vignette(page,section,accent);
            }
            link(&frame,before);
            int next=end;
            while(next<body.size()&&(body[next]==' '||body[next]=='\n'))++next;
            before=body.mid(end,next-end);
            body.remove(0,next);
            first=false;
            ++result.frames;
        }
    }
    for(auto* layer:links)layer->common.extra_metadata["storyCount"]=std::to_string(links.size());
    QJsonObject settings{{"name",r.name},{"size",r.size},{"columns",r.columns},{"style",r.style},
                         {"leading",r.leading},{"illustrate",r.illustrate},{"contents",r.contents},{"justify",r.justify}};
    links.front()->common.extra_metadata["storyStyle"]=QJsonDocument(settings).toJson(QJsonDocument::Compact).toStdString();
    pages.push_back(sheet("Running master"));
    auto& master=pages.back();
    rule(master,88,112,1064,3,accent);
    auto* name=label(master,"Publication",r.name,88,86,30,1064,accent);
    if(!fits(name->text))return fail("Shorten the publication name.");
    rule(master,88,1615,1064,3,accent);
    label(master,"Running title","{title}",88,1670,24,990,dark);
    label(master,"Folio","{folio}",1070,1670,31,86,accent);
    return result;
}
}

void Workspace::publication_dialog(){
    auto* owner=page(currentIndex());
    const auto group=owner->property("bookGroup").toString();
    std::vector<const doc::Document*> docs;
    if(!group.isEmpty())for(int i=0;i<count();++i){
        auto* tab=page(i);
        if(tab->property("bookGroup").toString()!=group||tab->property("masterScope").isValid())continue;
        tab->finish_typing();
        docs.push_back(&tab->doc_);
    }
    Recipe initial;
    QString linked=readStory(docs,initial);
    if(linked.isEmpty()){
        bool incomplete=false;
        for(auto* doc:docs)for(const auto& [id,layer]:doc->layers)
            incomplete|=!field(layer,"storyId").isEmpty();
        if(incomplete){
            if(QMessageBox::question(owner,"Incomplete story",
                "Some linked frames are missing, duplicated or from another story. Reopen the complete book to reflow it. Start a separate publication instead?",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        }
        initial=Recipe{};
    }
    QDialog d(owner);
    d.setWindowTitle("Publication composer");
    d.resize(920,690);
    QHBoxLayout columns(&d);
    QVBoxLayout left,right;
    columns.addLayout(&left,1);columns.addLayout(&right);
    auto* heading=new QLabel(linked.isEmpty()?"New publication":"Reflow as a new edition");
    heading->setStyleSheet("font-size:20px;font-weight:600");
    left.addWidget(heading);
    auto* hint=new QLabel(linked.isEmpty()?
        "Start a section with # and a space. Each section starts on a fresh page.":
        "Uses linked text in story order. A new edition rebuilds layout, artwork, contents and master. Your open book stays separate.");
    hint->setWordWrap(true);left.addWidget(hint);
    QFormLayout form;
    left.addLayout(&form);
    QLineEdit name(initial.name);name.setMaxLength(50);
    form.addRow("Publication",&name);
    QComboBox style,align;
    style.addItems({"Magazine   /   Vermilion","Newspaper   /   Ink","Journal   /   Teal"});
    style.setCurrentIndex(initial.style);
    form.addRow("Edition style",&style);
    QSpinBox cols,size,leading;
    cols.setRange(1,3);cols.setValue(initial.columns);
    size.setRange(9,25);size.setSuffix(" pt");size.setValue(initial.size);
    leading.setRange(110,200);leading.setValue(initial.leading);leading.setSuffix(" %");
    align.addItems({"Left","Justify"});align.setCurrentIndex(initial.justify?1:0);
    QHBoxLayout measures;
    measures.addWidget(new QLabel("Columns"));measures.addWidget(&cols);
    measures.addWidget(new QLabel("Body"));measures.addWidget(&size);
    measures.addWidget(new QLabel("Leading"));measures.addWidget(&leading);
    form.addRow(&measures);
    QCheckBox toc("Generate contents");toc.setChecked(initial.contents);
    form.addRow(&toc,&align);
    QCheckBox art("Illustrate short pages");art.setChecked(initial.illustrate);
    form.addRow(&art);
    QSettings prefs;
    QComboBox savedStyles;
    savedStyles.addItem("Custom");
    prefs.beginGroup("publicationStyles");
    savedStyles.addItems(prefs.childKeys());
    QPushButton remember("Save style…");
    form.addRow(&remember,&savedStyles);
    connect(&remember,&QPushButton::clicked,&d,[&]{
        auto key=QInputDialog::getText(&d,"Save body style","New style name").trimmed();
        if(key.isEmpty())return;
        if(key.size()>50||key.contains('/')||key.contains('\\')||prefs.contains(key)){
            QMessageBox::warning(&d,"Style name","Use a new name up to 50 characters without slashes.");return;
        }
        prefs.setValue(key,QVariantList{cols.value(),size.value(),leading.value(),align.currentIndex()});
        prefs.sync();
        if(prefs.status()!=QSettings::NoError){QMessageBox::warning(&d,"Style","Could not save style.");return;}
        savedStyles.addItem(key);savedStyles.setCurrentIndex(savedStyles.count()-1);
    });
    connect(&savedStyles,&QComboBox::activated,&d,[&](int row){
        if(!row)return;
        auto fields=prefs.value(savedStyles.itemText(row)).toList();
        if(fields.size()!=4)return;
        cols.setValue(fields[0].toInt());size.setValue(fields[1].toInt());
        leading.setValue(fields[2].toInt());align.setCurrentIndex(fields[3].toInt());
        savedStyles.setCurrentIndex(row);
    });
    QPlainTextEdit editor;
    editor.setAccessibleName("Story manuscript");
    editor.setPlaceholderText("# Section title\nPaste your story here…");
    editor.setPlainText(linked.isEmpty()?draft():linked);
    editor.setStyleSheet("QPlainTextEdit{font-size:16px;padding:10px;}");
    left.addWidget(&editor,1);
    QHBoxLayout controls;
    QPushButton importText("Load text…"),saveText("Save text…"),build("Compose pages");
    controls.addWidget(&importText);controls.addWidget(&saveText);controls.addStretch();controls.addWidget(&build);
    left.addLayout(&controls);
    QLabel status;
    status.setWordWrap(true);status.setTextFormat(Qt::PlainText);
    status.setMinimumHeight(42);left.addWidget(&status);
    QLabel preview;
    preview.setFixedSize(332,470);preview.setAlignment(Qt::AlignCenter);
    preview.setStyleSheet("QLabel{background:#242837;border-radius:6px;color:#d9deef}");
    right.addWidget(&preview);
    build.setStyleSheet("QPushButton {background:#5744d8;color:white;padding:6px 12px;border-radius:5px;}");
    QSpinBox which;
    which.setMinimum(1);which.setPrefix("Preview page  ");right.addWidget(&which);
    QLabel info("A4  ·  300 dpi  ·  3 mm bleed  ·  Linked master");
    right.addWidget(&info);right.addStretch();
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    auto* save=buttons.addButton("Save and open book…",QDialogButtonBox::AcceptRole);
    right.addWidget(&buttons);
    Edition edition;
    QCheckBox live("Live preview");
    live.setChecked(true);
    live.setToolTip("Recompose after a pause for stories up to 4,000 characters. Longer manuscripts use Compose pages.");
    controls.insertWidget(2,&live);
    QTimer debounce;
    debounce.setSingleShot(true);
    auto stale=[&]{
        save->setEnabled(false);which.setEnabled(false);
        debounce.stop();
        const bool automatic=live.isChecked()&&editor.document()->characterCount()<=4001;
        if(automatic)debounce.start(450);
        preview.setText(automatic?"Updating preview…":"Choose Compose pages");
        status.setText(QString("%1 characters   ·   Up to 50 pages").arg(editor.toPlainText().size()));
    };
    auto refresh=[&]{
        int n=which.value()-1;
        if(n<0||n>=int(edition.pages.size())-1)return;
        auto copy=edition.pages[size_t(n)].snapshot();
        for(auto id:edition.pages.back().root_layer_ids){
            auto l=edition.pages.back().layers.at(id).snapshot();
            if(l.text.text_utf8=="{title}")l.text.text_utf8=copy.title;
            if(l.text.text_utf8=="{folio}")l.text.text_utf8=QString::number(n+1).rightJustified(2,'0').toStdString();
            copy.layers.emplace(id,std::move(l));copy.root_layer_ids.push_back(id);
        }
        preview.setPixmap(artwork_preview(copy,332).scaled(preview.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
    };
    connect(&which,&QSpinBox::valueChanged,&d,refresh);
    connect(&live,&QCheckBox::toggled,&d,stale);
    connect(&editor,&QPlainTextEdit::textChanged,&d,stale);
    connect(&name,&QLineEdit::textChanged,&d,stale);
    for(auto* field:{&cols,&size,&leading})connect(field,&QSpinBox::valueChanged,&d,stale);
    connect(&align,&QComboBox::currentIndexChanged,&d,stale);
    for(auto* field:{&cols,&size,&leading})connect(field,&QSpinBox::valueChanged,&d,[&]{savedStyles.setCurrentIndex(0);});
    connect(&align,&QComboBox::currentIndexChanged,&d,[&]{savedStyles.setCurrentIndex(0);});
    connect(&art,&QCheckBox::toggled,&d,stale);
    connect(&toc,&QCheckBox::toggled,&d,stale);
    connect(&style,&QComboBox::currentIndexChanged,&d,[&](int i){
        cols.setValue(i==1?3:i==2?1:2);
        size.setValue(i==1?12:i==2?17:15);
        leading.setValue(i==1?128:i==2?155:140);
        align.setCurrentIndex(i==1?1:0);stale();
    });
    connect(&importText,&QPushButton::clicked,&d,[&]{
        auto path=QFileDialog::getOpenFileName(&d,"Load UTF-8 story",{},"Text (*.txt *.md)");
        if(path.isEmpty())return;
        QFile f(path);
        if(!f.open(QIODevice::ReadOnly)||f.size()>400000){status.setText("Cannot open file or size exceeds 400 KB.");return;}
        auto raw=f.readAll();
        if(!raw.isValidUtf8()||raw.contains('\0')||raw.size()!=f.size()){status.setText("Use a valid UTF-8 text file.");return;}
        editor.selectAll();editor.insertPlainText(QString::fromUtf8(raw));
    });
    connect(&saveText,&QPushButton::clicked,&d,[&]{
        auto path=choose_output(&d,"Save manuscript","Story.txt","txt");
        if(path.isEmpty())return;
        QSaveFile f(path);auto data=editor.toPlainText().toUtf8();
        status.setText(f.open(QIODevice::WriteOnly)&&f.write(data)==data.size()&&f.commit()?
            "Manuscript saved.":"Could not save manuscript.");
    });
    auto generate=[&](bool automatic){
        debounce.stop();
        save->setEnabled(false);
        which.setEnabled(false);
        QProgressDialog progress("Measuring text frames…","Cancel",0,51,&d);
        progress.setWindowModality(Qt::WindowModal);progress.setMinimumDuration(0);
        if(!automatic)progress.show();
        edition=compose(editor.toPlainText(),{name.text().trimmed(),cols.value(),size.value(),leading.value(),
            style.currentIndex(),toc.isChecked(),align.currentIndex()==1,art.isChecked()},automatic?nullptr:&progress);
        if(!edition.error.isEmpty()){preview.setText("Review manuscript");status.setText(edition.error);return;}
        int n=int(edition.pages.size())-1;
        which.setRange(1,n);which.setSuffix(QString(" of %1").arg(n));which.setEnabled(true);
        refresh();
        status.setText(QString("%1 pages   ·   %2 linked frames   ·   Check the proof after local edits.").arg(n).arg(edition.frames));
        save->setEnabled(true);
    };
    connect(&debounce,&QTimer::timeout,&d,[&]{generate(true);});
    connect(&build,&QPushButton::clicked,&d,[&]{generate(false);});
    connect(&buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    QString saved;
    connect(save,&QPushButton::clicked,&d,[&]{
        auto file=choose_output(&d,"Save new edition","Publication.ogbook","ogbook");
        if(file.isEmpty())return;
        std::vector<const doc::Document*> items;
        for(auto& p:edition.pages)items.push_back(&p);
        if(!write_book(file,items,0,"",0)){status.setText("Book could not be saved. Choose another location.");return;}
        saved=file;d.accept();
    });
    stale();
    if(debounce.isActive())debounce.start(0);
    if(d.exec()==QDialog::Accepted&&!saved.isEmpty())load_book(saved);
}

bool Workspace::publication_test(const QString& folder){
    auto example=compose(draft(),{});
    if(example.pages.size()!=5||example.frames!=3)return false;
    if(compose("# Missing",{}).error.isEmpty()||compose(QString(500,'W'),{}).error.isEmpty())return false;
    auto longStory="# Long story\n"+QString("The first page carries a note from the editor. ").repeated(115).trimmed();
    auto flowed=compose(longStory,{});
    if(flowed.frames<2)return false;
    std::vector<const doc::Document*> items;
    Recipe recipe;
    for(auto& p:flowed.pages)items.push_back(&p);
    if(readStory(items,recipe)!=longStory)return false;
    auto mixed=QString("ꯃꯩꯇꯩ ꯃꯌꯦꯛ বাংলা ভাষা हिन्दी भाषा ").repeated(95).trimmed();
    recipe.columns=3;recipe.size=19;recipe.justify=true;
    auto multilingual=compose("# Script\n"+mixed,recipe);
    if(multilingual.frames<2)return false;
    std::vector<const doc::Document*> check;
    for(auto& p:multilingual.pages)check.push_back(&p);
    if(readStory(check,recipe)!="# Script\n"+mixed||recipe.columns!=3||!recipe.justify)return false;
    items.erase(items.begin()+1);
    if(!readStory(items,recipe).isEmpty())return false;
    items.clear();
    for(auto& p:example.pages)items.push_back(&p);
    auto path=folder+"/Publication.ogbook";
    auto samples=qEnvironmentVariable("OMEGA_SUITE_SAMPLES");
    if(!samples.isEmpty())path=samples+"/Publication.ogbook";
    int old=count();
    if(QFileInfo::exists(path)||!write_book(path,items,0,"",0)||!load_book(path)||count()!=old+5)return false;
    items.clear();
    for(int i=old;i<count();++i)items.push_back(&page(i)->doc_);
    if(readStory(items,recipe)!=draft())return false;
    for(int iteration=0;iteration<50;++iteration){
        std::vector<int> selected{old,old+2,old+3};
        if(iteration%2)std::swap(selected[1],selected[2]);
        if(iteration%3==0)selected.push_back(selected[1]);
        auto contents=compose_page(old,old+4,0,1,int(selected.size()),iteration+1,-1,selected);
        size_t entry=1,number=1;
        for(auto id:contents.root_layer_ids){
            const auto& l=contents.layers.at(id);
            if(!l.common.visible)continue;
            if(l.common.name=="Section"&&(entry>=selected.size()||l.text.text_utf8!=page(selected[entry++])->doc_.title))return false;
            if(l.common.name=="Page"&&l.text.text_utf8!=std::to_string(size_t(iteration+1)+number++))return false;
        }
        if(entry!=selected.size()||number!=selected.size())return false;
        if(!save_book(folder+"/cycle.ogbook",selected,iteration+1,"",old+4,0))return false;
    }
    auto proof=compose_page(old+1,old+4,0,2,4,0);
    if(proof.layers.at(proof.root_layer_ids.back()).text.text_utf8!="02")return false;
    if(!samples.isEmpty()){
        auto pack=samples+"/Publication-review.zip";
        if(QFileInfo::exists(pack)||!review_pack(pack,{old,old+1,old+2,old+3},0,"",old+4,0))return false;
        auto pdf=samples+"/Publication.pdf";
        if(QFileInfo::exists(pdf)||!publish(pdf,{old,old+1,old+2,old+3},0,"",old+4))return false;
        auto verso=page(old+4)->doc_.snapshot();
        verso.id=generate_uuid_v4();
        verso.title="Verso master";
        for(auto& [id,l]:verso.layers){
            if(l.common.name=="Publication"){
                l.text.text_utf8="FIELD NOTES    /    {side}";
                l.text.fill_color=teal;
            }
            if(l.common.name=="Running title")l.text.origin_x=320;
            if(l.common.name=="Folio"){l.text.origin_x=176;l.text.fill_color=teal;}
            for(auto& path:l.vector.paths)if(path.fill)path.fill->color=teal;
        }
        add_project(std::move(verso));
        auto paired=samples+"/Facing-pages.zip";
        if(QFileInfo::exists(paired)||!review_pack(paired,{old,old+1,old+2,old+3},0,"",old+4,2,old+5))return false;
        close_tab(old+5);
    }
    auto& changed=page(old+1)->doc_;
    for(auto& [id,l]:changed.layers)
        if(field(l,"storyOrder")=="2")l.text.text_utf8+=" Updated.";
    if(!readStory(items,recipe).contains("Updated."))return false;
    page(old+4)->setProperty("masterScope",QVariant());
    while(count()>old)close_tab(count()-1);
    return true;
}
}
