// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "omega/formats/ogd_format.hpp"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QTemporaryDir>
#include <QStatusBar>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QFile>
#include <algorithm>

namespace omega::ui {
namespace {
constexpr auto mime="application/x-omega-layer-selection";
constexpr qint64 limit=128*1024*1024;
class Transfer final:public cmd::ICommand {
    doc::Document next_;
    bool cut_;
public:
    Transfer(doc::Document next,bool cut):next_(std::move(next)),cut_(cut){}
    std::string name()const override{return cut_?"Cut objects":"Paste objects";}
    Result<void> validate(const doc::Document&)const override{return next_.validate_invariants();}
    void execute(doc::Document& d)override{
        d.layers.swap(next_.layers);
        d.root_layer_ids.swap(next_.root_layer_ids);
    }
    void undo(doc::Document& d)override{execute(d);}
};
}
void MainWindow::clipboard_objects(bool paste,bool cut){
    auto* focus=QApplication::focusWidget();
    if(qobject_cast<QLineEdit*>(focus)||qobject_cast<QPlainTextEdit*>(focus)||qobject_cast<QTextEdit*>(focus)){
        QMetaObject::invokeMethod(focus,paste?"paste":cut?"cut":"copy");return;
    }
    auto fail=[&](QString message){statusBar()->showMessage(message,6000);};
    auto* clipboard=QApplication::clipboard();
    QTemporaryDir dir;
    if(!dir.isValid()){fail("Cannot prepare clipboard storage");return;}
    auto path=dir.filePath("selection.ogd");
    QFile f(path);
    auto next=doc_.snapshot();
    std::vector<Uuid> selection;
    if(!paste){
        auto roots=canvas_->objects();
        if(roots.empty()){fail("Select artwork to copy");return;}
        auto fragment=doc::Document::create_from_physical("Clipboard",doc_.physical_size,doc_.dpi_x,doc_.dpi_y);
        fragment.root_layer_ids=roots;
        auto pending=roots;
        while(!pending.empty()){
            auto id=pending.back();pending.pop_back();
            const auto* l=doc_.find_layer(id);
            if(!l||fragment.layers.contains(id))return;
            if(cut&&l->common.lock_flags){fail("Unlock the selection before cutting");return;}
            fragment.layers.emplace(id,l->snapshot());
            if(l->common.kind==doc::LayerKind::Group)
                pending.insert(pending.end(),l->group.child_ids.begin(),l->group.child_ids.end());
            if(cut)next.layers.erase(id);
        }
        if(cut)std::erase_if(next.root_layer_ids,[&](Uuid id){return fragment.layers.contains(id);});
        if(!fragment.validate_invariants()||!next.validate_invariants()){
            fail("Select the clipping base and its linked layers together");return;
        }
        if(!formats::save_ogd(fragment,path.toStdU16String())||!f.open(QIODevice::ReadOnly)||f.size()>limit){
            fail("Cannot copy this selection. Limit 128 MiB.");return;
        }
        auto bytes=f.readAll();
        if(bytes.size()!=f.size()||bytes.isEmpty()){fail("Clipboard read failed");return;}
        auto* data=new QMimeData;
        data->setData(mime,bytes);
        clipboard->setMimeData(data);
        if(!clipboard->mimeData()||clipboard->mimeData()->data(mime)!=bytes){fail("Clipboard unavailable");return;}
        if(!cut){fail("Copied artwork · Paste in any Omega project");return;}
    }else{
        auto* data=clipboard->mimeData();
        if(!data||!data->hasFormat(mime)){
            if(data&&data->hasImage()){
                auto image=clipboard->image();
                auto imagePath=dir.filePath("Clipboard.png");
                if(!image.isNull()&&image.save(imagePath)){place_image(imagePath);return;}
            }
            fail("Copy Omega objects or a picture first");return;
        }
        auto bytes=data->data(mime);
        if(bytes.isEmpty()||bytes.size()>limit||!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.flush()){
            fail("Could not read clipboard artwork");return;
        }
        f.close();
        auto copy=formats::load_ogd(path.toStdU16String());
        if(!copy||!copy.value().validate_invariants()){fail("Invalid clipboard artwork");return;}
        auto& fragment=copy.value();
        std::unordered_map<Uuid,Uuid,UuidHash> map;
        for(const auto& [id,l]:fragment.layers)map.emplace(id,generate_uuid_v4());
        Rect2d box{};
        for(auto root:fragment.root_layer_ids)box=box.united(object_box(fragment,fragment.layers.at(root)));
        double dx=0,dy=0;
        if(box.x<0||box.right()>double(doc_.pixel_dimensions.width))dx=(double(doc_.pixel_dimensions.width)-box.w)/2-box.x;
        if(box.y<0||box.bottom()>double(doc_.pixel_dimensions.height))dy=(double(doc_.pixel_dimensions.height)-box.h)/2-box.y;
        for(auto& [id,l]:fragment.layers){
            l.common.id=map.at(id);
            if(l.common.clipping_base_id)l.common.clipping_base_id=map.at(*l.common.clipping_base_id);
            if(l.common.kind==doc::LayerKind::Group)for(auto& child:l.group.child_ids)child=map.at(child);
            next.layers.emplace(l.common.id,std::move(l));
        }
        for(auto id:fragment.root_layer_ids){
            auto fresh=map.at(id);
            auto& x=next.layers.at(fresh).common.transform;
            x=x.compose(Transform2d::translate(dx,dy));
            selection.push_back(fresh);
            next.root_layer_ids.push_back(fresh);
        }
    }
    if(!dispatcher_.dispatch(doc_,std::make_unique<Transfer>(std::move(next),cut),false)){
        fail("Could not transfer artwork");return;
    }
    canvas_->select_objects(std::move(selection));
    refresh_panels();canvas_->update();
}
}
