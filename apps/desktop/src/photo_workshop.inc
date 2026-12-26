// SPDX-License-Identifier: GPL-3.0-or-later
// Included in creative_suite.cpp to share source extraction and matte helpers.
namespace {
using compositor::PhotoRecipe;
using compositor::PhotoStack;
struct PhotoView : QLabel {
    std::function<void(QPointF,bool)> pointer;
    PhotoView(){
        setObjectName("filterView");
        setFixedSize(456,316);
        setAlignment(Qt::AlignCenter);
        setCursor(Qt::CrossCursor);
        setStyleSheet("background:#10131c;border-radius:6px");
    }
    void sample(QMouseEvent* e,bool first){
        if(!pointer||pixmap().isNull())return;
        auto size=pixmap().size();
        auto p=e->position()-QPointF((width()-size.width())/2.,(height()-size.height())/2.);
        if(p.x()>=0&&p.y()>=0&&p.x()<size.width()&&p.y()<size.height())
            pointer({p.x()/size.width(),p.y()/size.height()},first);
    }
    void mousePressEvent(QMouseEvent* e) override {if(e->button()==Qt::LeftButton)sample(e,true);}
    void mouseMoveEvent(QMouseEvent* e) override {if(e->buttons()&Qt::LeftButton)sample(e,false);}
};

struct PhotoDialog : QDialog {
    QVBoxLayout root{this};
    QHBoxLayout header,columns;
    QVBoxLayout left,right;
    PhotoView view;
    QLabel note;
    QDialogButtonBox buttons{QDialogButtonBox::Ok|QDialogButtonBox::Cancel};
    QTimer debounce;
    QImage proxy;
    PhotoDialog(QWidget* owner,QString title,const QImage& image):QDialog(owner){
        setWindowTitle(title);
        root.setContentsMargins(18,16,18,14);root.setSpacing(12);
        auto* heading=new QLabel(title);
        heading->setStyleSheet("font-size:19px;font-weight:600");
        header.addWidget(heading);header.addStretch();root.addLayout(&header);root.addLayout(&columns);
        columns.setSpacing(16);columns.addLayout(&left);columns.addLayout(&right);
        left.addWidget(&view);
        note.setFixedWidth(456);note.setWordWrap(true);
        left.addWidget(&note);
        root.addWidget(&buttons);
        buttons.button(QDialogButtonBox::Ok)->setText("Apply");
        buttons.button(QDialogButtonBox::Ok)->setObjectName("primary");
        connect(&buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(&buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        proxy=image.scaled(view.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
        debounce.setSingleShot(true);
        debounce.setInterval(35);
    }
    void show_image(const QImage& image){
        QPixmap pix(image.size());QPainter p(&pix);
        for(int y=0;y<image.height();y+=12)for(int x=0;x<image.width();x+=12)
            p.fillRect(x,y,12,12,(x/12+y/12)%2?QColor("#3e4250"):QColor("#272935"));
        p.drawImage(0,0,image);p.end();view.setPixmap(pix);
    }
    QSpinBox* control(QFormLayout* form,QString name,int lo,int hi,int value){
        auto* container=new QWidget;
        auto* row=new QHBoxLayout(container);
        row->setContentsMargins(0,0,0,0);
        auto* slider=new QSlider(Qt::Horizontal);
        auto* box=new QSpinBox;
        box->setObjectName(name);box->setAccessibleName(name);slider->setAccessibleName(name);
        box->setRange(lo,hi);slider->setRange(lo,hi);box->setValue(value);slider->setValue(value);
        box->setFixedWidth(70);slider->setMinimumWidth(90);
        connect(slider,&QSlider::valueChanged,box,&QSpinBox::setValue);
        connect(box,&QSpinBox::valueChanged,slider,&QSlider::setValue);
        connect(box,&QSpinBox::valueChanged,this,[this]{debounce.start();});
        row->addWidget(slider);row->addWidget(box);form->addRow(name,container);
        return box;
    }
};

Transform2d previewMapping(const QImage& image,const QImage& proxy,QPoint origin){
    return Transform2d::scale(double(image.width())/proxy.width(),double(image.height())/proxy.height())
        .compose(Transform2d::translate(origin.x(),origin.y()));
}
QImage corrected(const QImage& source,const PhotoStack& recipe,Transform2d mapping,size_t first=0,size_t end=PhotoStack::limit,bool premultiplied=false){
    auto work=source.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    render::RenderSurface surface(work.width(),work.height());
    std::copy_n(work.constBits(),surface.rgba8.size(),surface.rgba8.data());
    for(size_t i=first;i<std::min(end,recipe.items.size());++i)recipe.items[i].apply(surface,mapping);
    std::copy(surface.rgba8.begin(),surface.rgba8.end(),work.bits());
    if(premultiplied)return work;
    return work.convertToFormat(QImage::Format_RGBA8888);
}
PhotoStack current_stack(const doc::Layer& layer){
    auto* j=layer.common.extra_metadata.find(PhotoRecipe::key);
    return j?PhotoStack::read(*j):PhotoStack{};
}
}

void MainWindow::photo_lab(){
    auto id=canvas_->selected_layer();
    auto* src=id?doc_.find_layer(*id):nullptr;
    if(!src||src->common.kind!=doc::LayerKind::Raster||src->common.lock_flags){
        statusBar()->showMessage("Select an unlocked photo layer first.",5000);return;
    }
    QPoint origin;
    auto image=source_pixels(*src,origin);
    if(image.isNull()){statusBar()->showMessage("Choose a painted raster within 32 megapixels of tiles.",5000);return;}
    PhotoDialog d(this,"Live colour",image);
    auto stack=current_stack(*src);
    auto original=stack.items.front();
    size_t active=0;
    bool loading=false;
    QComboBox steps;
    steps.setAccessibleName("Filter order");
    steps.setFixedWidth(222);
    steps.setToolTip("Filters run from first to last. Select a step to edit its settings.");
    QPushButton add("Add"),duplicate("Duplicate"),up("Earlier"),down("Later"),remove("Remove");
    d.header.addWidget(&steps);
    for(auto* b:{&add,&duplicate,&up,&down,&remove}){
        b->setAutoDefault(false);
        d.header.addWidget(b);
    }
    remove.setToolTip("Remove this filter or clear the last remaining step");
    auto params=original.json();
    QTabWidget tabs;
    tabs.setStyleSheet("QTabWidget::pane {border:0;background:transparent;} QTabWidget > QStackedWidget {background:transparent;}");
    d.right.addWidget(&tabs);
    std::vector<std::pair<std::string,QSpinBox*>> controls;
    auto tab=[&](QString name){
        auto* page=new QWidget;
        page->setAutoFillBackground(false);
        tabs.addTab(page,name);
        return new QFormLayout(page);
    };
    auto field=[&](QFormLayout* group,const char* key,QString label,int low=-100,int high=100){
        auto* spin=d.control(group,label,low,high,qRound(params.find(key)->as_number()));
        controls.emplace_back(key,spin);
        return spin;
    };
    auto* light=tab("Light");
    auto* ev=new QDoubleSpinBox;
    ev->setObjectName("Exposure");ev->setRange(-5.,5.);ev->setDecimals(2);
    ev->setSingleStep(.05);ev->setValue(original.grade.exposure_ev);ev->setSuffix(" EV");
    auto* scale=new QSlider(Qt::Horizontal);
    scale->setAccessibleName("Exposure");scale->setRange(-500,500);scale->setValue(qRound(ev->value()*100));
    auto* exposureRow=new QHBoxLayout;
    exposureRow->addWidget(scale);exposureRow->addWidget(ev);
    light->addRow("Exposure",exposureRow);
    connect(scale,&QSlider::valueChanged,&d,[ev](int v){ev->setValue(v/100.);});
    connect(ev,&QDoubleSpinBox::valueChanged,&d,[&](double v){scale->setValue(qRound(v*100));d.debounce.start();});
    field(light,"contrast","Contrast");
    field(light,"highlights","Highlights");
    field(light,"shadows","Shadows");
    field(light,"whites","Whites");
    field(light,"blacks","Blacks");
    auto* colour=tab("Colour");
    auto* temperature=field(colour,"temperature","Temperature");
    auto* tint=field(colour,"tint","Tint");
    field(colour,"vibrance","Vibrance");
    field(colour,"saturation","Saturation");
    auto* toning=tab("Split tone");
    field(toning,"split_shadow_hue","Shadow hue",0,360);
    field(toning,"split_shadow_sat","Shadow mix",0,100);
    field(toning,"split_highlight_hue","Light hue",0,360);
    field(toning,"split_highlight_sat","Light mix",0,100);
    const auto mapping=previewMapping(image,d.proxy,origin);
    const Rect2d bounds{double(origin.x()),double(origin.y()),double(image.width()),double(image.height())};
    auto frame=original.mask.active()?original.mask.frame:bounds;
    auto* maskPage=tab("Mask");
    QComboBox shape;
    shape.setObjectName("filterShape");
    shape.setAccessibleName("Filter mask shape");
    shape.addItems({"Full image","Ellipse","Rectangle","Linear gradient","Brush"});
    shape.setCurrentIndex(original.mask.shape);
    maskPage->addRow("Shape",&shape);
    auto* cx=d.control(maskPage,"Centre X %",0,100,qRound(original.mask.cx));
    auto* cy=d.control(maskPage,"Centre Y %",0,100,qRound(original.mask.cy));
    auto* rx=d.control(maskPage,"Radius X %",1,150,qRound(original.mask.rx));
    auto* ry=d.control(maskPage,"Radius Y %",1,150,qRound(original.mask.ry));
    auto* angle=d.control(maskPage,"Angle °",-180,180,qRound(original.mask.angle));
    auto* soft=d.control(maskPage,"Feather %",0,100,qRound(original.mask.soft));
    QCheckBox invertMask("Invert"),overlay("Show mask");
    invertMask.setChecked(original.mask.inverse);
    maskPage->addRow(&invertMask,&overlay);
    using Region=compositor::MaskRegion;
    auto regions=original.mask;
    size_t selectedRegion=0;
    auto currentRegion=[&]() -> Region& {
        return selectedRegion?regions.additional.at(selectedRegion-1):static_cast<Region&>(regions);
    };
    QWidget regionBar;
    QVBoxLayout regionRows(&regionBar);
    regionRows.setContentsMargins(0,0,0,0);
    QHBoxLayout regionRow,regionActions;
    regionRows.addLayout(&regionRow);
    regionRows.addLayout(&regionActions);
    QPushButton earlierRegion("Move up"),laterRegion("Move down");
    earlierRegion.setToolTip("Move earlier in the mask. The first region remains the base.");
    laterRegion.setToolTip("Move later in the mask");
    regionRow.addWidget(new QLabel("Region"));
    QComboBox regionList,operation;
    regionList.setObjectName("filterRegions");
    regionList.setAccessibleName("Mask regions in processing order");
    regionList.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    regionList.setMinimumContentsLength(9);
    operation.setAccessibleName("Combine region");
    operation.setObjectName("regionOperation");
    operation.addItems({"Add","Subtract","Intersect"});
    QPushButton addRegion("+ Shape"),brushRegion("+ Brush"),removeRegion("Delete");
    addRegion.setToolTip("Add an ellipse, then choose its shape");
    brushRegion.setToolTip("Paint with the mouse. Each drag creates a separate region.");
    removeRegion.setToolTip("Remove the selected region");
    regionRow.addWidget(&regionList,1);regionRow.addWidget(&operation);
    for(auto* button:{&addRegion,&brushRegion,&earlierRegion,&laterRegion,&removeRegion}){
        button->setAutoDefault(false);
        regionActions.addWidget(button);
    }

    auto* mix=new QFormLayout;d.right.addLayout(mix);
    QComboBox zone;zone.addItems({"All tones","Shadows","Midtones","Highlights"});
    zone.setCurrentIndex(original.zone);mix->addRow("Range",&zone);
    auto* amount=d.control(mix,"Strength",0,100,qRound(original.amount));
    QCheckBox enabled("Enable correction"),split("Compare"),clipping("Show clipping");
    enabled.setChecked(original.enabled);d.right.addWidget(&enabled);
    auto* bar=new QHBoxLayout;d.left.addLayout(bar);
    QPushButton automatic("Auto tone"),balance("Auto balance"),reset("Reset");
    bar->addWidget(&automatic);bar->addWidget(&balance);bar->addWidget(&reset);
    bar->addWidget(&split);bar->addWidget(&clipping);
    auto recipe=[&]{
        auto j=params;
        for(auto& [k,box]:controls)j[k]=box->value();
        j["exposure_ev"]=ev->value();j["amount"]=amount->value();
        j["zone"]=zone.currentIndex();j["enabled"]=enabled.isChecked();
        auto step=PhotoRecipe::read(j);
        auto& m=currentRegion();
        m.shape=shape.currentIndex();m.cx=cx->value();m.cy=cy->value();
        m.rx=rx->value();m.ry=ry->value();m.angle=angle->value();m.soft=soft->value();
        m.operation=selectedRegion?operation.currentIndex():0;
        m.inverse=invertMask.isChecked();
        regions.frame=frame;
        step.mask=regions;
        return step;
    };
    HistogramWidget previewHistogram;
    previewHistogram.setFixedHeight(82);previewHistogram.setToolTip("Corrected preview before the mask. Transparent pixels excluded.");
    auto* accessory=new QStackedWidget;
    accessory->setFixedHeight(82);
    accessory->addWidget(&previewHistogram);
    accessory->addWidget(&regionBar);
    d.left.addWidget(accessory);
    // Keep the input of the selected filter in premultiplied form.
    // Earlier filters do not change during a slider drag.
    QImage input=d.proxy;
    auto refresh=[&]{
        if(loading)return;
        stack.items[active]=recipe();
        {
            QSignalBlocker block(steps);
            steps.clear();
            for(size_t i=0;i<stack.items.size();++i){
                const auto& f=stack.items[i];
                const auto& g=f.grade;
                QString name=g.is_identity()?"Neutral":
                    g.exposure_ev?QString("%1 EV").arg(g.exposure_ev):
                    g.temperature||g.tint?"Balance":
                    g.saturation||g.vibrance?"Colour":
                    g.split_shadow_sat||g.split_highlight_sat?"Split tone":"Tone";
                if(f.mask.active())name+=" · Mask";
                if(!f.enabled)name+=" · Off";
                else if(f.zone)name+=" · "+zone.itemText(f.zone);
                steps.addItem(QString("%1/%2   %3").arg(i+1).arg(stack.items.size()).arg(name));
                steps.setItemData(int(i),QString("%1 · %2%").arg(zone.itemText(f.zone)).arg(f.amount),Qt::ToolTipRole);
            }
            steps.setCurrentIndex(int(active));
            up.setEnabled(active>0);
            down.setEnabled(active+1<stack.items.size());
            add.setEnabled(stack.items.size()<PhotoStack::limit);
            duplicate.setEnabled(add.isEnabled());
        }
        const auto& mask=stack.items[active].mask;
        const bool masking=tabs.currentIndex()==3;
        accessory->setCurrentIndex(masking?1:0);
        earlierRegion.setEnabled(selectedRegion>1);
        laterRegion.setEnabled(selectedRegion>0&&selectedRegion<mask.additional.size());
        const auto& part=currentRegion();
        const bool brush=part.shape==4;
        {
            QSignalBlocker lock(regionList);
            regionList.clear();
            for(size_t i=0;i<=mask.additional.size();++i){
                const Region& r=i?mask.additional[i-1]:static_cast<const Region&>(mask);
                QString text=QString("%1 · %2").arg(i+1).arg(shape.itemText(r.shape));
                if(i)text+=" · "+operation.itemText(r.operation);
                else text+=" · Base";
                regionList.addItem(text);
                regionList.setItemData(int(i),i?operation.itemText(r.operation):"Base region",Qt::ToolTipRole);
            }
            regionList.setCurrentIndex(int(selectedRegion));
        }
        operation.setEnabled(selectedRegion!=0);
        bool room=mask.additional.size()+1<compositor::FilterMask::limit;
        addRegion.setEnabled(room);brushRegion.setEnabled(room);
        removeRegion.setEnabled(mask.active());
        for(auto* control:{cx,cy,rx,ry,angle,soft}){
            bool show=!(part.shape==3&&(control==ry||control==soft))&&
                      !(brush&&control!=rx&&control!=soft);
#if QT_VERSION >= QT_VERSION_CHECK(6,4,0)
            maskPage->setRowVisible(control->parentWidget(),show);
#endif
            control->parentWidget()->setEnabled(show&&part.shape);
        }
        if(auto* label=qobject_cast<QLabel*>(maskPage->labelForField(rx->parentWidget())))
            label->setText(brush?"Brush %":"Radius X %");
        invertMask.setEnabled(part.shape!=0);overlay.setEnabled(mask.active());
        const compositor::MaskSampler sample(&mask,mapping);
        auto output=corrected(input,stack,mapping,active);
        compositor::HistogramData bins;
        int white=0,black=0,total=0;
        for(int y=0;y<output.height();++y){
            auto* p=output.scanLine(y);
            const auto* before=d.proxy.constScanLine(y);
            for(int x=0;x<output.width();++x,p+=4){
                if(!p[3])continue;
                ++total;
                ++bins.r[p[0]];++bins.g[p[1]];++bins.b[p[2]];
                ++bins.luma[(54*p[0]+183*p[1]+19*p[2]+128)/256];
                bool hi=std::max({p[0],p[1],p[2]})==255;
                bool lo=std::max({p[0],p[1],p[2]})==0;
                white+=hi;black+=lo;
                if(split.isChecked()&&x<output.width()/2)std::copy_n(before+4*x,4,p);
                else if(masking&&mask.active()&&overlay.isChecked()){
                    double blend=.65*sample.coverage(x+.5,y+.5);
                    for(int k=0;k<3;++k)p[k]=uchar(qRound(p[k]*(1-blend)+(k==0?30:235)*blend));
                }
                else if(clipping.isChecked()&&(hi||lo)){p[0]=hi?255:30;p[1]=45;p[2]=hi?45:255;}
            }
        }
        bins.total_pixels=uint64_t(total);
        for(size_t i=0;i<256;++i)bins.max_count=std::max({bins.max_count,bins.r[i],bins.g[i],bins.b[i],bins.luma[i]});
        bins.clipped_shadows_pct=100.*black/std::max(1,total);
        bins.clipped_highlights_pct=100.*white/std::max(1,total);
        previewHistogram.set_histogram(bins);
        d.show_image(output);
        d.note.setText((masking?(brush?QString("Paint on the image · %1/32 regions · Radius as % of short side").arg(regionList.count()):
            QString("Drag to place the region. Cyan shows combined coverage.")):
            QString("Click neutral grey for white balance. Preview before the layer mask."))+QString("\nBlack %1%   ·   Clipped channels %2%   ·   Original pixels retained")
            .arg(100.*black/std::max(1,total),0,'f',2).arg(100.*white/std::max(1,total),0,'f',2));
    };
    connect(&d.debounce,&QTimer::timeout,&d,refresh);
    for(auto* b:{&split,&clipping,&enabled,&overlay,&invertMask})connect(b,&QCheckBox::toggled,&d,refresh);
    connect(&zone,&QComboBox::currentIndexChanged,&d,refresh);
    auto displayRegion=[&]{
        const auto& m=currentRegion();
        shape.setCurrentIndex(m.shape);cx->setValue(qRound(m.cx));cy->setValue(qRound(m.cy));
        rx->setValue(qRound(m.rx));ry->setValue(qRound(m.ry));angle->setValue(qRound(m.angle));
        soft->setValue(qRound(m.soft));invertMask.setChecked(m.inverse);
        operation.setCurrentIndex(selectedRegion?m.operation:0);
    };
    auto selectRegion=[&](size_t index){
        loading=true;
        selectedRegion=index;
        displayRegion();
        loading=false;
        refresh();
    };
    connect(&operation,&QComboBox::currentIndexChanged,&d,refresh);
    connect(&regionList,&QComboBox::currentIndexChanged,&d,[&](int index){
        if(index<0||loading)return;
        recipe();
        selectRegion(size_t(index));
    });
    auto appendRegion=[&](Region r){
        recipe();
        if(!regions.active()){
            static_cast<Region&>(regions)=std::move(r);
            selectRegion(0);
        }else{
            if(regions.additional.size()+1>=compositor::FilterMask::limit)return false;
            regions.additional.push_back(std::move(r));
            selectRegion(regions.additional.size());
        }
        return true;
    };
    connect(&addRegion,&QPushButton::clicked,&d,[&]{
        Region r;r.shape=1;r.rx=20;r.ry=20;
        appendRegion(r);
    });
    connect(&brushRegion,&QPushButton::clicked,&d,[&]{
        Region r;r.shape=4;r.rx=5;
        appendRegion(r);
    });
    for(auto* button:{&earlierRegion,&laterRegion}){
        connect(button,&QPushButton::clicked,&d,[&,button]{
            recipe();
            if(!selectedRegion)return;
            size_t next=button==&earlierRegion?selectedRegion-1:selectedRegion+1;
            if(!next||next>regions.additional.size())return;
            std::swap(regions.additional[selectedRegion-1],regions.additional[next-1]);
            selectRegion(next);
        });
    }
    connect(&removeRegion,&QPushButton::clicked,&d,[&]{
        recipe();
        if(regions.additional.empty())regions={};
        else{
            if(!selectedRegion)static_cast<Region&>(regions)=regions.additional.front();
            regions.additional.erase(regions.additional.begin()+std::ptrdiff_t(selectedRegion?selectedRegion-1:0));
        }
        selectRegion(std::min(selectedRegion,regions.additional.size()));
    });
    connect(&shape,&QComboBox::currentIndexChanged,&d,[&](int index){
        if(loading)return;
        if(index==4&&currentRegion().stroke.empty())rx->setValue(5);
        refresh();
    });
    connect(&tabs,&QTabWidget::currentChanged,&d,refresh);
    auto neutral=[&](double r,double g,double b){
        if(std::min({r,g,b})<1)return;
        double scale=3/(1/r+1/g+1/b);
        temperature->setValue(qRound(200*scale*(1/r-1/b)));
        tint->setValue(qRound(100*scale*(.5/r+.5/b-1/g)/.22));
        tabs.setCurrentIndex(1);enabled.setChecked(true);
    };
    bool strokeBlocked=false;
    d.view.pointer=[&](QPointF p,bool first){
        if(tabs.currentIndex()==3){
            if(shape.currentIndex()==4){
                if(first){
                    strokeBlocked=false;
                    if(!currentRegion().stroke.empty()){
                        Region next=currentRegion();
                        next.stroke.clear();
                        if(!appendRegion(std::move(next)))strokeBlocked=true;
                    }
                }
                if(strokeBlocked){d.note.setText("32 regions reached. Delete a region to continue.");return;}
                auto& points=currentRegion().stroke;
                DocumentCoord q{(origin.x()+p.x()*image.width()-frame.x)/frame.w,
                                (origin.y()+p.y()*image.height()-frame.y)/frame.h};
                if(!points.empty()&&std::hypot((q.x-points.back().x)*d.proxy.width(),
                   (q.y-points.back().y)*d.proxy.height())<1)return;
                if(points.size()==Region::pointLimit){
                    for(size_t i=1;i<points.size()/2;++i)points[i]=points[2*i];
                    points.resize(points.size()/2);
                }
                points.push_back(q);
                if(!d.debounce.isActive())d.debounce.start(25);
                return;
            }
            if(!shape.currentIndex())shape.setCurrentIndex(1);
            cx->setValue(qRound(100*(origin.x()+p.x()*image.width()-frame.x)/frame.w));
            cy->setValue(qRound(100*(origin.y()+p.y()*image.height()-frame.y)/frame.h));
            return;
        }
        auto c=input.pixelColor(int(p.x()*input.width()),int(p.y()*input.height()));
        if(c.alpha())neutral(c.red(),c.green(),c.blue());
    };
    std::array<int,256> histogram{};
    int count=0;
    std::array<double,3> sums{};
    auto analyse=[&]{
        histogram.fill(0);count=0;sums.fill(0);
        auto source=input.convertToFormat(QImage::Format_RGBA8888);
        for(int y=0;y<source.height();++y){
            auto* p=source.constScanLine(y);
            for(int x=0;x<source.width();++x,p+=4)if(p[3]>=64){
                ++histogram[size_t((54*p[0]+183*p[1]+19*p[2])>>8)];++count;
                for(size_t i=0;i<3;++i)sums[i]+=p[i];
            }
        }
    };
    analyse();
    connect(&balance,&QPushButton::clicked,&d,[&]{neutral(sums[0],sums[1],sums[2]);});
    connect(&automatic,&QPushButton::clicked,&d,[&]{
        if(!count)return;
        auto percentile=[&](int pct){
            int n=0;
            for(int i=0;i<256;++i){n+=histogram[size_t(i)];if(n*100>=count*pct)return i;}
            return 255;
        };
        int mid=percentile(50),hi=percentile(98),lo=percentile(2);
        // Limit the influence of large, intentionally bright or dark backgrounds.
        const double medianEV=std::log2(118./std::max(1,mid));
        const double headroom=std::log2(242./std::max(1,hi));
        ev->setValue(std::clamp(.25*medianEV+.5*headroom,-.55,1.2));
        for(auto& [key,box]:controls){
            if(key=="contrast")box->setValue(std::clamp((200-hi+lo)/3,-15,35));
            if(key=="highlights")box->setValue(-std::max(0,hi-225));
            if(key=="shadows")box->setValue(std::max(0,32-lo));
        }
        tabs.setCurrentIndex(0);enabled.setChecked(true);
    });
    static std::optional<PhotoRecipe> copied;
    QPushButton copyGrade("Copy settings"),pasteGrade("Paste settings");
    auto* row=new QHBoxLayout;d.right.addLayout(row);
    row->addWidget(&copyGrade);row->addWidget(&pasteGrade);
    pasteGrade.setEnabled(copied.has_value());
    auto restore=[&](const PhotoRecipe& setting,bool preserveFrame=false){
        loading=true;
        params=setting.json();
        regions=setting.mask;
        selectedRegion=0;
        frame=preserveFrame&&regions.active()?regions.frame:bounds;
        displayRegion();
        for(auto& [k,box]:controls)box->setValue(qRound(params.find(k)->as_number()));
        ev->setValue(setting.grade.exposure_ev);
        amount->setValue(qRound(setting.amount));zone.setCurrentIndex(setting.zone);
        enabled.setChecked(setting.enabled);
        loading=false;
        d.debounce.stop();
        refresh();
    };
    auto selectStep=[&](size_t index){
        active=index;
        input=active?corrected(d.proxy,stack,mapping,0,active,true):d.proxy;
        analyse();
        restore(stack.items.at(active),true);
    };
    connect(&steps,&QComboBox::currentIndexChanged,&d,[&](int i){
        if(i<0)return;
        stack.items[active]=recipe();
        selectStep(size_t(i));
    });
    for(auto* b:{&add,&duplicate,&up,&down,&remove}){
        connect(b,&QPushButton::clicked,&d,[&,b]{
            auto& items=stack.items;
            items[active]=recipe();
            if(b==&add||b==&duplicate){
                if(items.size()>=PhotoStack::limit)return;
                auto next=b==&add?PhotoRecipe{}:items[active];
                items.insert(items.begin()+std::ptrdiff_t(active)+1,next);
                selectStep(active+1);
            }else if(b==&remove){
                if(items.size()==1)items.front()=PhotoRecipe{};
                else items.erase(items.begin()+std::ptrdiff_t(active));
                selectStep(std::min(active,items.size()-1));
            }else{
                auto next=b==&up?active-1:active+1;
                if(next>=items.size())return;
                std::swap(items[active],items[next]);
                selectStep(next);
            }
        });
    }
    // Presets hold adjustment values only. Never persist pixels or mask data.
    constexpr auto key="studio.photoLooks.v1";
    auto saved=JsonValue::parse(settings_.get_preference(key,"{}"));
    auto looks=saved&&saved.value().is_object()?saved.value():JsonValue::make_object();
    auto factory=compositor::DevelopPipeline::presets();
    auto* lookRow=new QHBoxLayout;d.left.addLayout(lookRow);
    QComboBox choices;choices.setObjectName("photoLooks");choices.setAccessibleName("Colour preset");
    choices.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices.setMinimumContentsLength(14);
    choices.setToolTip("Colour-only presets keep the current mask. Masked presets replace it.");
    QPushButton saveLook("Save as…"),deleteLook("Delete…");
    saveLook.setObjectName("saveLook");
    saveLook.setToolTip("Save the complete filter stack locally, even if you cancel the layer edit.");
    lookRow->addWidget(&choices,1);lookRow->addWidget(&saveLook);lookRow->addWidget(&deleteLook);
    auto populate=[&](QString selected){
        choices.clear();choices.addItem("Load colour preset…");
        for(const auto& entry:factory)choices.addItem(QString::fromStdString(entry.name));
        for(const auto& [name,value]:looks.as_object()){
            if(!value.is_object())continue;
            QString label=QString::fromStdString(name);
            choices.addItem((value.find("following")?"Stack  /  ":"My presets  /  ")+label,label);
        }
        if(!selected.isEmpty())choices.setCurrentIndex(choices.findData(selected));
        deleteLook.setEnabled(choices.currentData().isValid());
    };
    populate({});
    auto persist=[&](JsonValue next,QString selected){
        if(!settings_.set_preference(key,next.dump())){
            QMessageBox::warning(&d,"Colour presets","Could not save preferences on this computer.");return;
        }
        looks=std::move(next);populate(selected);
    };
    // A colour-only look should never silently remove a local restriction.
    auto loadLook=[&](PhotoRecipe setting){
        const bool colourOnly=!setting.mask.active();
        if(colourOnly)setting.mask=recipe().mask;
        restore(setting,colourOnly);
    };
    connect(&choices,&QComboBox::activated,&d,[&](int i){
        auto label=choices.itemData(i);
        deleteLook.setEnabled(label.isValid());
        if(i==0)return;
        if(label.isValid()){
            if(auto* entry=looks.find(label.toString().toStdString())){
                if(entry->find("following")){
                    if((stack.items.size()>1||regions.active()||!recipe().grade.is_identity())&&
                       QMessageBox::question(&d,"Load stack","Replace the current filters with this saved stack?",
                       QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
                    stack=PhotoStack::read(*entry);
                    for(auto& step:stack.items)step.mask.frame=bounds;
                    selectStep(0);
                }else loadLook(PhotoRecipe::read(*entry));
            }
        }else loadLook(PhotoRecipe::read(factory.at(size_t(i-1)).settings.to_json()));
    });
    connect(&saveLook,&QPushButton::clicked,&d,[&]{
        auto name=QInputDialog::getText(&d,"Save colour preset",stack.items.size()>1?"Name for this filter stack":"Name on this computer",QLineEdit::Normal,
                                        choices.currentData().toString()).trimmed();
        if(name.isEmpty())return;
        if(name.size()>60){QMessageBox::warning(&d,"Colour presets","Use up to 60 characters.");return;}
        if(looks.find(name.toStdString())&&QMessageBox::question(&d,"Replace preset","Replace “"+name+"”?",
           QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        stack.items[active]=recipe();
        auto next=looks;next[name.toStdString()]=stack.json();persist(std::move(next),name);
    });
    connect(&deleteLook,&QPushButton::clicked,&d,[&]{
        auto name=choices.currentData().toString();
        if(name.isEmpty()||QMessageBox::question(&d,"Delete preset","Delete “"+name+"” from this computer?",
           QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        auto next=looks;next.as_object().erase(name.toStdString());persist(std::move(next),{});
    });
    connect(&copyGrade,&QPushButton::clicked,&d,[&]{
        copied=recipe();pasteGrade.setEnabled(true);copyGrade.setText("Copied");
    });
    connect(&pasteGrade,&QPushButton::clicked,&d,[&]{if(copied)loadLook(*copied);});
    connect(&reset,&QPushButton::clicked,&d,[&]{restore(PhotoRecipe{});});
    refresh();
    if(d.exec()!=QDialog::Accepted)return;
    stack.items[active]=recipe();
    edit_layer(*id,[&](auto& layer){
        auto& data=layer.common.extra_metadata;
        if(stack.items.size()==1&&!stack.items.front().mask.active()&&stack.items.front().grade.is_identity())data.as_object().erase(PhotoRecipe::key);
        else data[PhotoRecipe::key]=stack.json();
    },"Live colour");
}

namespace {
// Sliding max/min with a monotone queue. Runtime does not grow with radius.
QImage shift_edge(QImage input,int radius){
    if(!radius||input.isNull())return input;
    int r=std::abs(radius);
    for(int axis=0;axis<2;++axis){
        QImage out(input.size(),QImage::Format_Grayscale8);
        if(out.isNull())return {};
        int n=axis?input.height():input.width(),lines=axis?input.width():input.height();
        auto* dest=out.bits();
        for(int j=0;j<lines;++j){
            std::deque<std::pair<int,uchar>> queue;
            for(int i=0;i<n+r;++i){
                if(i<n){
                    uchar v=axis?input.constScanLine(i)[j]:input.constScanLine(j)[i];
                    while(!queue.empty()&&(radius>0?queue.back().second<=v:queue.back().second>=v))
                        queue.pop_back();
                    queue.emplace_back(i,v);
                }
                if(i<r)continue;
                while(queue.front().first<i-2*r)queue.pop_front();
                dest[(axis?i-r:j)*out.bytesPerLine()+(axis?j:i-r)]=queue.front().second;
            }
        }
        input=std::move(out);
    }
    return input;
}

// A nearest-neighbour colour classifier trained from labelled source pixels.
// Cache predictions per five-bit RGB cell so cost is bounded on large photos.
struct MaskSample { bool keep; QColor colour; QPointF position; };
QImage classify_mask(const QImage& image,const std::vector<MaskSample>& samples,int softness){
    if(!std::any_of(samples.begin(),samples.end(),[](auto& s){return s.keep;})||
       !std::any_of(samples.begin(),samples.end(),[](auto& s){return !s.keep;}))return {};
    QImage mask(image.size(),QImage::Format_Grayscale8);
    if(mask.isNull())return {};
    std::vector<int> cache(32768,-1);
    for(int y=0;y<image.height();++y){
        auto* out=mask.scanLine(y);
        auto* p=image.constScanLine(y);
        for(int x=0;x<image.width();++x,p+=4){
            if(!p[3]){out[x]=0;continue;}
            int& alpha=cache[size_t((p[0]>>3)*1024+(p[1]>>3)*32+(p[2]>>3))];
            if(alpha<0){
                int yes=500000,no=500000;
                for(auto& sample:samples){
                    auto c=sample.colour;
                    int r=(p[0]>>3)-(c.red()>>3),g=(p[1]>>3)-(c.green()>>3),b=(p[2]>>3)-(c.blue()>>3);
                    auto& dist=sample.keep?yes:no;
                    dist=std::min(dist,2*r*r+3*g*g+b*b);
                }
                double margin=8.*(std::sqrt(no/6.)-std::sqrt(yes/6.));
                alpha=softness?std::clamp(qRound(127.5+127.5*margin/softness),0,255):(yes<=no?255:0);
            }
            out[x]=uchar(alpha);
        }
    }
    return mask;
}

struct MaskStroke { bool reveal; double width; QPolygonF points; };
struct MaskPlan {
    int source=0,combine=0,low=40,high=215,soft=15,tolerance=28,grow=0,feather=0;
    bool inverse=false,largest=false,adaptive=false;
    QColor sample;
    std::vector<MaskStroke> strokes;
    std::vector<MaskSample> samples;
    QImage make(const QImage& image,const QImage& existing,double scale) const {
        QImage mask;
        if(source==0){
            mask=border_mask(image,tolerance,adaptive);
            if(largest&&!mask.isNull())mask=dominant_subject(std::move(mask));
        }else if(source==3)mask=existing;
        else if(source==5)mask=classify_mask(image,samples,soft);
        else {
            mask=QImage(image.size(),QImage::Format_Grayscale8);
            if(mask.isNull())return {};
            for(int y=0;y<image.height();++y){
                auto* m=mask.scanLine(y);
                const auto* p=image.constScanLine(y);
                for(int x=0;x<image.width();++x,p+=4){
                    int distance=0;
                    if(source==1){
                        int value=(54*p[0]+183*p[1]+19*p[2])>>8;
                        distance=std::max(low-value,value-high);
                    }else if(source==2){
                        int r=p[0]-sample.red(),g=p[1]-sample.green(),b=p[2]-sample.blue();
                        distance=int(std::sqrt((r*r+g*g+b*b)/3.))-tolerance;
                    }
                    m[x]=distance<=0?255:distance>=soft?0:uchar((soft-distance)*255/soft);
                }
            }
        }
        if(mask.isNull())return {};
        mask=shift_edge(std::move(mask),std::clamp(qRound(grow*scale),-512,512));
        mask=refine(std::move(mask),std::min(512,qRound(feather*scale)),inverse);
        if(mask.isNull())return {};
        if(combine&&source!=3&&!existing.isNull()){
            for(int y=0;y<mask.height();++y){
                auto* m=mask.scanLine(y);
                auto* prev=existing.constScanLine(y);
                for(int x=0;x<mask.width();++x){
                    const int a=m[x],b=prev[x];
                    m[x]=uchar(combine==1?std::max(a,b):combine==2?(b*(255-a)+127)/255:(a*b+127)/255);
                }
            }
        }
        if(!strokes.empty()){
            QPainter p(&mask);
            p.setRenderHint(QPainter::Antialiasing);
            for(const auto& stroke:strokes){
                p.setPen(QPen(stroke.reveal?Qt::white:Qt::black,std::max(1.,stroke.width*scale),Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                auto points=QTransform::fromScale(mask.width(),mask.height()).map(stroke.points);
                if(points.size()==1)p.drawPoint(points.front());
                else p.drawPolyline(points);
            }
        }
        return mask;
    }
};

QImage read_mask(const doc::RasterMask& existing,QSize size,QPoint origin){
    QImage image(size,QImage::Format_Grayscale8);
    if(image.isNull())return {};
    image.fill(0);
    constexpr int side=doc::TileData::kSize;
    for(auto key:existing.alpha_tiles.tile_keys()){
        auto tile=existing.alpha_tiles.get_tile(key);
        const auto left=int64_t(key.tx)*side-origin.x(),top=int64_t(key.ty)*side-origin.y();
        if(left>=size.width()||top>=size.height()||left<=-side||top<=-side)continue;
        for(int j=0;j<side;++j){
            auto y=int(top)+j;
            if(y<0||y>=image.height())continue;
            auto* m=image.scanLine(y);
            for(int i=std::max(0,-int(left));i<std::min(side,image.width()-int(left));++i)
                m[int(left)+i]=tile->pixels[size_t(4*(j*side+i)+3)];
        }
    }
    if(existing.inverted)image.invertPixels();
    return image;
}
doc::RasterMask write_mask(const QImage& mask,QPoint origin){
    doc::RasterMask result;
    constexpr int side=doc::TileData::kSize;
    auto index=[](int x){return int(std::floor(double(x)/doc::TileData::kSize));};
    for(int ty=index(origin.y());ty<=index(origin.y()+mask.height()-1);++ty){
        for(int tx=index(origin.x());tx<=index(origin.x()+mask.width()-1);++tx){
            int x0=tx*side-origin.x(),y0=ty*side-origin.y();
            std::shared_ptr<doc::TileData> tile;
            for(int j=std::max(0,-y0);j<std::min(side,mask.height()-y0);++j){
                auto* row=mask.constScanLine(y0+j);
                for(int i=std::max(0,-x0);i<std::min(side,mask.width()-x0);++i){
                    auto a=row[x0+i];
                    if(!a)continue;
                    if(!tile)tile=std::make_shared<doc::TileData>();
                    std::fill_n(tile->pixels.data()+4*(j*side+i),4,a);
                }
            }
            if(tile)result.alpha_tiles.set_tile({tx,ty},std::move(tile));
        }
    }
    return result;
}
}

void MainWindow::mask_lab(){
    auto id=canvas_->selected_layer();
    auto* layer=id?doc_.find_layer(*id):nullptr;
    if(!layer||layer->common.kind!=doc::LayerKind::Raster||layer->common.lock_flags){
        statusBar()->showMessage("Select an unlocked photo layer first.",5000);return;
    }
    QPoint origin;
    auto image=source_pixels(*layer,origin);
    if(image.isNull()){statusBar()->showMessage("Choose a painted raster within 32 megapixels of tiles.",5000);return;}
    PhotoDialog d(this,"Mask studio",image);
    QImage old,small;
    if(layer->raster_mask){
        old=read_mask(*layer->raster_mask,image.size(),origin);
        if(old.isNull())return;
        small=old.scaled(d.proxy.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    }
    auto* form=new QFormLayout;d.right.addLayout(form);d.right.addStretch();
    QComboBox source,combine,display,brush;
    source.setObjectName("maskSource");
    source.addItems({"Border subject","Luminance range","Sampled colour","Existing mask","Reveal all","Learn from samples"});
    if(!old.isNull())source.setCurrentIndex(3);
    else source.setItemData(3,0,Qt::UserRole-1);
    combine.addItems({"Replace","Add","Subtract","Intersect"});
    display.addItems({"Cutout","Red overlay","Black and white","Original"});
    brush.addItems({"Sample colour","Paint to reveal","Paint to hide"});
    form->addRow("Source",&source);form->addRow("Combine",&combine);
    auto* low=d.control(form,"Low",0,255,40);
    auto* high=d.control(form,"High",0,255,215);
    auto* tol=d.control(form,"Tolerance",0,255,28);
    auto* soft=d.control(form,"Falloff",0,120,15);
    auto* grow=d.control(form,"Edge (px)",-48,48,0);
    auto* feather=d.control(form,"Feather (px)",0,64,0);
    QCheckBox invert("Invert source"),largest("Keep largest subject");
    QCheckBox adaptive("Multiple background colours");
    adaptive.setToolTip("Remove up to four frequent edge colours. Check subjects touching the border.");
    form->addRow(&adaptive);form->addRow(&largest);form->addRow(&invert);
    form->addRow("Brush",&brush);
    auto* diameter=d.control(form,"Size (px)",1,500,std::clamp(image.width()/15,5,150));
    QPushButton undo("Undo stroke"),clear("Clear strokes");
    auto* bar=new QHBoxLayout;d.left.addLayout(bar);
    bar->addWidget(&display);bar->addWidget(&undo);bar->addWidget(&clear);
    auto* learning=new QWidget;
    auto* row=new QHBoxLayout(learning);row->setContentsMargins(0,0,0,0);
    QComboBox label;label.addItems({"Keep colour","Remove colour"});
    label.setAccessibleName("Sample label");label.setObjectName("sampleClass");
    QPushButton back("Undo sample"),resetSamples("Clear samples");
    row->addWidget(&label);row->addWidget(&back);row->addWidget(&resetSamples);
    d.left.addWidget(learning);
    MaskPlan plan;
    plan.sample=image.pixelColor(image.width()/2,image.height()/2);
    auto sync=[&]{
        plan.source=source.currentIndex();plan.combine=combine.currentIndex();
        plan.low=low->value();plan.high=high->value();plan.soft=soft->value();plan.tolerance=tol->value();
        plan.grow=grow->value();plan.feather=feather->value();plan.inverse=invert.isChecked();plan.largest=largest.isChecked();plan.adaptive=adaptive.isChecked();
    };
    connect(low,&QSpinBox::valueChanged,&d,[&](int v){if(v>high->value())high->setValue(v);});
    connect(high,&QSpinBox::valueChanged,&d,[&](int v){if(v<low->value())low->setValue(v);});
    auto preview=corrected(d.proxy,current_stack(*layer),previewMapping(image,d.proxy,origin));
    auto refresh=[&]{
        sync();
        learning->setVisible(plan.source==5);
        back.setEnabled(!plan.samples.empty());resetSamples.setEnabled(!plan.samples.empty());
        label.setEnabled(brush.currentIndex()==0);
        combine.setEnabled(!old.isNull()&&plan.source!=3);
        largest.setEnabled(plan.source==0);
        form->setRowVisible(low->parentWidget(),plan.source==1);
        form->setRowVisible(high->parentWidget(),plan.source==1);
        form->setRowVisible(tol->parentWidget(),plan.source==0||plan.source==2);
        form->setRowVisible(soft->parentWidget(),plan.source==1||plan.source==2||plan.source==5);
        form->setRowVisible(&adaptive,plan.source==0);
        form->setRowVisible(&largest,plan.source==0);
        form->setRowVisible(diameter->parentWidget(),brush.currentIndex()!=0);
        form->setRowVisible(&combine,!old.isNull()&&plan.source!=3);
        undo.setEnabled(!plan.strokes.empty());clear.setEnabled(!plan.strokes.empty());
        auto matte=plan.make(d.proxy,small,double(d.proxy.width())/image.width());
        d.buttons.button(QDialogButtonBox::Ok)->setEnabled(!matte.isNull());
        auto output=preview;
        if(!matte.isNull()&&display.currentIndex()!=3){
            for(int y=0;y<output.height();++y){
                auto* p=output.scanLine(y);const auto* m=matte.constScanLine(y);
                for(int x=0;x<output.width();++x,p+=4){
                    int a=m[x];
                    if(display.currentIndex()==0)p[3]=uchar((p[3]*a+127)/255);
                    else if(display.currentIndex()==1){
                        int weight=(255-a)*2/3;
                        for(int i=0;i<3;++i)p[i]=uchar((p[i]*(255-weight)+(i==0?255:36)*weight)/255);
                    }else {p[0]=p[1]=p[2]=m[x];p[3]=255;}
                }
            }
        }
        if(plan.source==5){
            QPainter marks(&output);
            marks.setRenderHint(QPainter::Antialiasing);
            for(auto& point:plan.samples){
                QPointF centre(point.position.x()*output.width(),point.position.y()*output.height());
                marks.setPen(QPen(Qt::white,1.5));marks.setBrush(point.keep?QColor("#197343"):QColor("#a62144"));
                marks.drawEllipse(centre,7,7);
                marks.drawLine(centre-QPointF(4,0),centre+QPointF(4,0));
                if(point.keep)marks.drawLine(centre-QPointF(0,4),centre+QPointF(0,4));
            }
            marks.end();
            d.show_image(output);
            d.note.setText(brush.currentIndex()?"Drag to refine the learned mask. Switch to the sampler to add examples.":
                QString("%1 / 32 samples   ·   Click a subject (+), then a background (−).\nAdd examples for missed colours. Falloff softens uncertain edges.").arg(plan.samples.size()));
            return;
        }
        d.show_image(output);
        d.note.setText(matte.isNull()?"No border subject found. Try a range or Reveal all.":
            QString("Sample %1   ·   %2 strokes   ·   Preview at reduced scale\n%3").arg(plan.sample.name()).arg(plan.strokes.size())
            .arg(brush.currentIndex()?"Drag over the preview to refine the mask.":"Click a colour in the preview to select similar pixels."));
    };
    d.view.pointer=[&](QPointF pt,bool first){
        if(brush.currentIndex()==0){
            plan.sample=image.pixelColor(int(pt.x()*image.width()),int(pt.y()*image.height()));
            if(source.currentIndex()==5){
                if(!first||!plan.sample.alpha()||plan.samples.size()>=32)return;
                plan.samples.push_back({label.currentIndex()==0,plan.sample,pt});
                if(plan.samples.size()==1)label.setCurrentIndex(1-label.currentIndex());
            }else source.setCurrentIndex(2);
        }else{
            if(first)plan.strokes.push_back({brush.currentIndex()==1,double(diameter->value()),{}});
            if(!plan.strokes.empty())plan.strokes.back().points<<pt;
        }
        if(!d.debounce.isActive())d.debounce.start();
    };
    connect(&back,&QPushButton::clicked,&d,[&]{
        if(!plan.samples.empty()){label.setCurrentIndex(plan.samples.back().keep?0:1);plan.samples.pop_back();}
        refresh();
    });
    connect(&resetSamples,&QPushButton::clicked,&d,[&]{plan.samples.clear();label.setCurrentIndex(0);refresh();});
    connect(&undo,&QPushButton::clicked,&d,[&]{if(!plan.strokes.empty())plan.strokes.pop_back();refresh();});
    connect(&clear,&QPushButton::clicked,&d,[&]{plan.strokes.clear();refresh();});
    for(auto* box:{&display,&source,&combine,&brush})connect(box,&QComboBox::currentIndexChanged,&d,refresh);
    for(auto* box:{&largest,&invert,&adaptive})connect(box,&QCheckBox::toggled,&d,refresh);
    connect(&d.debounce,&QTimer::timeout,&d,refresh);
    refresh();if(d.exec()!=QDialog::Accepted)return;
    sync();
    if(plan.source==3&&!plan.inverse&&!plan.feather&&!plan.grow&&plan.strokes.empty())return;
    auto revision=doc_.revision;
    try{
        auto task=std::async(std::launch::async,[plan,image,old,origin]()->std::optional<doc::RasterMask>{
            auto result=plan.make(image,old,1.);
            if(result.isNull())return {};
            return write_mask(result,origin);
        });
        using namespace std::chrono_literals;
        if(task.wait_for(100ms)!=std::future_status::ready){
            QProgressDialog progress("Refining full-resolution mask…","Cancel",0,0,this);
            progress.setWindowModality(Qt::ApplicationModal);
            progress.setMinimumDuration(0);
            QTimer poll;
            connect(&poll,&QTimer::timeout,&progress,[&]{if(task.wait_for(0ms)==std::future_status::ready)progress.accept();});
            poll.start(30);
            if(progress.exec()!=QDialog::Accepted)return;
        }
        auto result=task.get();
        if(!result||revision!=doc_.revision){statusBar()->showMessage("Mask unavailable or layer changed. No edits applied.",5000);return;}
        edit_layer(*id,[&](auto& dst){dst.raster_mask=std::move(*result);},"Refine layer mask");
    }catch(const std::exception&){statusBar()->showMessage("Unable to allocate the full-size mask. No edits applied.",5000);}
}
