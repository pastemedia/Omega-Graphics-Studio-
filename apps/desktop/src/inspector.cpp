// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolBar>
#include <cmath>

namespace omega::ui {
void MainWindow::reset_layout(){
    if(standard_layout_.isEmpty()||!restoreState(standard_layout_))return;
    switch_persona(persona_);
    resizeDocks({library_,layers_dock_},{235,300},Qt::Horizontal);
    resizeDocks({histogram_dock_,layers_dock_,props_dock_},{150,360,222},Qt::Vertical);
    statusBar()->showMessage("Panel layout restored",3000);
}

void MainWindow::build_inspector(){
    auto* scroll=new QScrollArea;
    scroll->setMinimumHeight(210);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* panel=new QWidget;
    scroll->setWidget(panel);
    props_dock_->setWidget(scroll);
    auto* grid=new QGridLayout(panel);
    grid->setContentsMargins(9,6,9,6);
    grid->setSpacing(4);
    grid->setColumnStretch(0,1);grid->setColumnStretch(1,1);
    properties_label_=new QLabel;
    properties_label_->setTextFormat(Qt::PlainText);
    properties_label_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    properties_label_->setStyleSheet("font-weight:600;padding:2px");
    grid->addWidget(properties_label_,0,0,1,2);
    auto button=[&](QString title,int row,int col,auto run){
        auto* b=new QPushButton(title);
        b->setMinimumHeight(26);
        grid->addWidget(b,row,col);
        connect(b,&QPushButton::clicked,this,run);
        return b;
    };
    auto* primary=button("Edit text",1,0,[this]{
        auto id=canvas_->selected_layer();
        auto* l=id?doc_.find_layer(*id):nullptr;
        if(!l){show_catalogue();return;}
        if(canvas_->objects().size()>1){group_selection(false);return;}
        if(l->common.lock_flags)return;
        using K=doc::LayerKind;
        if(l->common.kind==K::Text)edit_type({},id);
        else if(l->common.kind==K::Raster)photo_lab();
        else if(l->common.kind==K::Vector)bezier_lab();
        else if(l->common.kind==K::Group)group_selection(true);
        else arrange_selection(0);
    });
    primary->setObjectName("inspectPrimary");
    auto* secondary=button("Layout…",1,1,[this]{
        auto id=canvas_->selected_layer();
        auto* l=id?doc_.find_layer(*id):nullptr;
        if(!l){asset_browser();return;}
        if(canvas_->objects().size()>1){repeat_dialog();return;}
        if(l->common.lock_flags)return;
        if(l->common.kind==doc::LayerKind::Text)layout_dialog();
        else if(l->common.kind==doc::LayerKind::Raster)mask_lab();
        else repeat_dialog();
    });
    auto* ratio=new QCheckBox("Keep proportions");
    ratio->setChecked(true);
    grid->addWidget(ratio,6,0,1,2);
    auto* align=new QComboBox;
    align->setObjectName("inspectAlign");
    align->setAccessibleName("Paragraph alignment");
    align->addItems({"Left","Centre","Right","Justify"});
    grid->addWidget(align,2,1);
    auto single=[this]() -> const doc::Layer* {
        auto id=canvas_->selected_layer();
        if(!id||canvas_->objects().size()!=1||canvas_->findChild<QWidget*>("canvasText"))return nullptr;
        auto* l=doc_.find_layer(*id);
        return l&&!l->common.lock_flags?l:nullptr;
    };
    connect(align,&QComboBox::activated,this,[this,single](int n){
        auto* l=single();
        if(!l||l->common.kind!=doc::LayerKind::Text||int(l->text.align)==n)return;
        edit_layer(l->common.id,[n](auto& layer){layer.text.align=doc::TextAlign(n);},"Paragraph alignment");
    });
    QList<QDoubleSpinBox*> fields;
    QStringList names={"X","Y","Width","Height","Size","Leading","Tracking"};
    for(int i=0;i<names.size();++i){
        auto* spin=new QDoubleSpinBox;
        fields<<spin;
        spin->setObjectName("inspect"+names[i]);
        spin->setAccessibleName(names[i]);
        spin->setPrefix(names[i]+"  ");
        spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        spin->setDecimals(2);
        spin->setRange(i<2?-1000000.:i==6?-.5:i==4?1.:.1,i==4?4096.:i==5?10.:i==6?2.:1000000.);
        spin->setSingleStep(i==6?.01:i==5?.05:1);
        spin->setKeyboardTracking(false);
        spin->setMinimumWidth(80);spin->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        grid->addWidget(spin,i<4?4+i/2:i==4?2:3,i<4?i%2:i==6?1:0);
        connect(spin,&QDoubleSpinBox::valueChanged,this,[this,single,i,ratio](double v){
            if(canvas_->findChild<QWidget*>("canvasText"))return;
            if(i>=4){
                auto* l=single();
                if(!l||l->common.kind!=doc::LayerKind::Text)return;
                edit_layer(l->common.id,[=](doc::Layer& layer){
                    if(i==4)layer.text.font_size_px=v;
                    if(i==5)layer.text.leading_multiplier=v;
                    if(i==6)layer.text.tracking_em=v;
                },"Adjust type");
                return;
            }
            auto b=canvas_->bounds();
            if(b.empty())return;
            if(i<2)canvas_->transform_objects(Transform2d::translate(i==0?v-b.x:0,i==1?v-b.y:0));
            else{
                double scale=v/(i==2?b.w:b.h);
                double sx=i==2||ratio->isChecked()?scale:1.;
                double sy=i==3||ratio->isChecked()?scale:1.;
                canvas_->transform_objects(Transform2d::translate(-b.x,-b.y).compose(Transform2d::scale(sx,sy))
                    .compose(Transform2d::translate(b.x,b.y)));
            }
        });
    }
    auto* evenX=button("Equal gaps X",2,0,[this]{space_selection(false,false);});
    auto* evenY=button("Equal gaps Y",2,1,[this]{space_selection(true,false);});
    auto* center=button("Centre",7,0,[this]{arrange_selection(0);});
    auto* rotate=button("Rotate 90°",7,1,[this]{arrange_selection(9);});
    auto* note=new QLabel;
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    grid->addWidget(note,8,0,1,2);
    grid->setRowStretch(9,1);
    refresh_inspector_=[=,this]{
        using K=doc::LayerKind;
        auto ids=canvas_->objects();
        auto* l=ids.size()==1?doc_.find_layer(ids.front()):nullptr;
        bool typing=canvas_->findChild<QWidget*>("canvasText")!=nullptr;
        const bool text=l&&l->common.kind==K::Text;
        bool locked=false;
        for(auto id:ids)if(doc_.layers.at(id).common.lock_flags)locked=true;
        bool enabled=!locked&&!typing;
        auto title=l?QString::fromStdString(l->common.name):ids.empty()?QString::fromStdString(doc_.title):
            QString("%1 layers").arg(ids.size());
        properties_label_->setText(title);
        properties_label_->setToolTip(title);
        auto action=ids.empty()?"Templates":!l?"Group":text?"Edit text":l->common.kind==K::Raster?"Live colour":
            l->common.kind==K::Vector?"Bézier":l->common.kind==K::Group?"Ungroup":"Centre";
        primary->setText(action);
        secondary->setText(ids.empty()?"Vectors":text?"Layout…":l&&l->common.kind==K::Raster?"Mask studio":"Repeat grid");
        primary->setEnabled(enabled);secondary->setEnabled(enabled);
        evenX->setVisible(ids.size()>=3);evenY->setVisible(ids.size()>=3);
        evenX->setEnabled(enabled);evenY->setEnabled(enabled);
        align->setVisible(text);align->setEnabled(enabled);
        if(text)align->setCurrentIndex(int(l->text.align));
        auto b=canvas_->bounds();
        const double values[]={b.x,b.y,b.w,b.h,text?l->text.font_size_px:0,text?l->text.leading_multiplier:0,text?l->text.tracking_em:0};
        for(int i=0;i<fields.size();++i){
            auto* field=fields[i];
            QSignalBlocker block(field);
            field->setVisible(i<4?!b.empty():text);
            field->setEnabled(enabled);
            field->setValue(values[i]);
        }
        for(QWidget* w:QList<QWidget*>{center,rotate,ratio}){w->setVisible(!b.empty());w->setEnabled(enabled);}
        QString hint=QString("%1 × %2 px   ·   %3 dpi   ·   %4 layers").arg(doc_.pixel_dimensions.width)
            .arg(doc_.pixel_dimensions.height).arg(doc_.dpi_x).arg(doc_.root_layer_ids.size());
        if(locked)hint="Unlock the selection to edit it.";
        else if(typing)hint="Finish typing with Ctrl+Enter.";
        else if(ids.empty())hint+="\nSelect a layer or press T to type.";
        else if(text&&l->common.extra_metadata.find("storyId"))hint="Linked story · File → Publication composer to reflow";
        note->setText(hint);
        note->setToolTip(QString("Artboards %1   ·   Guides %2").arg(doc_.artboards.size()).arg(doc_.guides.size()));
    };
}
}
