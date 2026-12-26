// SPDX-License-Identifier: GPL-3.0-or-later
void MainWindow::build_preflight_panel(){
    using Severity=prepress::PreflightSeverity;
    preflight_dock_=new QDockWidget("Preflight",this);
    auto* body=new QWidget;
    auto* layout=new QVBoxLayout(body);
    layout->setSpacing(6);
    auto* preset=new QComboBox;
    preset->setAccessibleName("Print preset");preset->setObjectName("printChecksPreset");
    preset->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for(const auto& p:prepress::PrintPresetCatalog::all_presets())
        preset->addItem(QString::fromStdString(p.name),QString::fromStdString(p.id));
    auto* run=new QPushButton("Run preflight");run->setObjectName("runChecks");
    auto* summary=new QLabel("Check the current page against a print preset.");
    summary->setWordWrap(true);summary->setObjectName("checkSummary");
    auto* filter=new QComboBox;filter->setAccessibleName("Finding severity");
    filter->addItems({"All findings","Errors only","Warnings only","Info and passes"});
    auto* search=new QLineEdit;
    search->setObjectName("findingSearch");
    search->setClearButtonEnabled(true);
    search->setPlaceholderText("Find layer or issue");
    search->setAccessibleName("Search findings and remedies");
    auto* save=new QPushButton("Save JSON…");
    save->setObjectName("savePreflight");
    save->setToolTip("Save all findings, including hidden results and local file paths");
    auto json=std::make_shared<QByteArray>();
    auto* list=new QListWidget;list->setObjectName("checkList");
    list->setWordWrap(true);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setResizeMode(QListView::Adjust);list->setMinimumHeight(58);list->setAlternatingRowColors(true);list->setAccessibleName("Preflight findings");
    auto* detail=new QLabel;detail->setTextFormat(Qt::PlainText);detail->setWordWrap(true);
    detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail->setMaximumWidth(420);
    auto* locate=new QPushButton("Go to layer");locate->setObjectName("locateFinding");
    auto* copy=new QPushButton("Copy all");
    run->setText("Check");run->setAccessibleName("Run preflight");
    auto* top=new QHBoxLayout;top->addWidget(preset,1);top->addWidget(run);
    layout->addLayout(top);layout->addWidget(summary);
    auto* filters=new QHBoxLayout;
    filters->addWidget(filter);filters->addWidget(search,1);
    layout->addLayout(filters);layout->addWidget(list,1);layout->addWidget(detail);
    auto* actions=new QHBoxLayout;actions->addWidget(locate);actions->addWidget(copy);actions->addWidget(save);layout->addLayout(actions);
    preflight_dock_->setWidget(body);addDockWidget(Qt::RightDockWidgetArea,preflight_dock_);
    auto report=std::make_shared<QString>();
    auto targets=std::make_shared<std::vector<std::optional<Uuid>>>();
    auto clear=[=]{
        json->clear();save->setEnabled(false);search->setEnabled(false);
        targets->clear();list->clear();detail->clear();locate->setEnabled(false);
        filter->setEnabled(false);copy->setEnabled(false);report->clear();
    };
    clear();
    invalidate_preflight_=[=]{
        if(!copy->isEnabled())return;
        clear();summary->setText("Page or preset changed. Run preflight again.");
    };
    connect(preset,&QComboBox::currentIndexChanged,this,[this]{invalidate_preflight_();});
    auto showRow=[=](int row){
        auto* item=list->item(row);
        bool valid=item&&!item->isHidden()&&size_t(row)<targets->size();
        locate->setEnabled(valid&&targets->at(size_t(row)).has_value());
        detail->setText(valid?item->data(Qt::UserRole+1).toString():QString());
    };
    connect(list,&QListWidget::currentRowChanged,this,showRow);
    auto display=[=]{
        int first=-1;
        const auto query=search->text().trimmed();
        for(int i=0;i<list->count();++i){
            auto* item=list->item(i);auto severity=Severity(item->data(Qt::UserRole).toInt());
            int category=severity==Severity::Error?1:severity==Severity::Warning?2:3;
            bool visible=!filter->currentIndex()||filter->currentIndex()==category;
            if(!query.isEmpty())visible=visible&&(item->text()+" "+item->toolTip()+" "+item->data(Qt::UserRole+1).toString()).contains(query,Qt::CaseInsensitive);
            item->setHidden(!visible);if(visible&&first<0)first=i;
        }
        list->setCurrentRow(first);showRow(first);
        if(first<0)detail->setText("No matching findings. Change the search or severity.");
    };
    connect(search,&QLineEdit::textChanged,this,display);
    connect(filter,&QComboBox::currentIndexChanged,this,display);
    connect(run,&QPushButton::clicked,this,[=,this]{
        clear();
        auto p=prepress::PrintPresetCatalog::find_by_id(preset->currentData().toString().toStdString());
        if(!p){summary->setText("Choose a valid preset.");return;}
        prepress::PreflightConfig cfg;
        cfg.min_effective_dpi=p->min_effective_dpi;cfg.warn_effective_dpi=p->dpi;
        cfg.required_bleed=p->bleed;cfg.required_safe=p->safe;
        cfg.require_cmyk_or_print_profile=p->target_profile==color::ColorProfileId::CmykFogra39||
                                          p->target_profile==color::ColorProfileId::CmykSwopV2;
        auto checks=prepress::PreflightEngine::run(doc_,cfg);
        summary->setText(QString("Errors  %1     /     Warnings  %2").arg(checks.error_count()).arg(checks.warning_count()));
        *report=QString::fromStdString(doc_.title)+" — "+preset->currentText()+"\n"+summary->text()+"\n";
        std::stable_sort(checks.findings.begin(),checks.findings.end(),[](auto& a,auto& b){return a.severity>b.severity;});
        auto record=checks.to_json();
        record["document"]=doc_.title;
        record["document_id"]=uuid_to_string(doc_.id);
        record["revision"]=std::to_string(doc_.revision);
        record["preset"]=p->id;
        record["minimum_dpi"]=cfg.min_effective_dpi;
        record["target_dpi"]=cfg.warn_effective_dpi;
        *json=QByteArray::fromStdString(record.dump(2));
        std::set<Uuid> roots(doc_.root_layer_ids.begin(),doc_.root_layer_ids.end());
        for(const auto& finding:checks.findings){
            const auto sev=QString::fromStdString(std::string(prepress::PreflightEngine::severity_name(finding.severity))).toUpper();
            auto name=QString::fromStdString(finding.layer_name);
            auto title=sev+"  ·  "+(name.isEmpty()?"Document":name);
            auto issue=QString::fromStdString(finding.code).remove("PREFLIGHT_").replace('_',' ').toLower();
            auto* item=new QListWidgetItem(title+"\n"+issue,list);
            auto explanation=QString::fromStdString(finding.message);
            if(!finding.remediation.empty())explanation+="\n\n"+QString::fromStdString(finding.remediation);
            item->setData(Qt::UserRole,int(finding.severity));item->setData(Qt::UserRole+1,explanation);
            auto code=QString::fromStdString(finding.code);
            item->setToolTip(code);
            if(finding.layer_id)item->setToolTip(code+" · "+QString::fromStdString(uuid_to_string(*finding.layer_id)));
            *report+="\n"+title+"  /  "+code+"\n"+explanation+"\n";
            auto id=finding.layer_id;
            if(id&&(!roots.contains(*id)||finding.code=="PREFLIGHT_PAGE_SIZE_MISMATCH"))id.reset();
            targets->push_back(id);
        }
        search->clear();search->setEnabled(true);save->setEnabled(true);
        filter->setEnabled(true);copy->setEnabled(true);filter->setCurrentIndex(0);display();
    });
    connect(locate,&QPushButton::clicked,this,[=,this]{
        int row=list->currentRow();
        if(row<0||size_t(row)>=targets->size())return;
        auto id=targets->at(size_t(row));
        if(!id||!doc_.find_layer(*id))return;
        layer_filter_->clear();canvas_->set_selected_layer(*id);refresh_panels();
        auto b=canvas_->bounds();if(!b.empty())canvas_->centre_on({b.x+b.w*.5,b.y+b.h*.5});
    });
    connect(list,&QListWidget::itemActivated,this,[locate](QListWidgetItem*){locate->click();});
    connect(save,&QPushButton::clicked,this,[this,json]{
        const auto snapshot=*json;
        auto path=QFileDialog::getSaveFileName(this,"Save full preflight report","Preflight.json","JSON (*.json)");
        if(path.isEmpty())return;
        if(!path.endsWith(".json",Qt::CaseInsensitive)){
            QMessageBox::warning(this,"Preflight","Choose a file ending in .json.");return;
        }
        if(snapshot.isEmpty()||*json!=snapshot){
            QMessageBox::warning(this,"Preflight","The document changed. Run preflight again.");return;
        }
        QSaveFile file(path);
        if(!file.open(QIODevice::WriteOnly)||file.write(snapshot)!=snapshot.size()||!file.commit()){
            QMessageBox::warning(this,"Preflight","Could not save the report. "+file.errorString());return;
        }
        statusBar()->showMessage("Full preflight report saved",4000);
    });
    connect(copy,&QPushButton::clicked,this,[=,this]{
        QApplication::clipboard()->setText(*report);statusBar()->showMessage("Full preflight report copied",4000);
    });
}
