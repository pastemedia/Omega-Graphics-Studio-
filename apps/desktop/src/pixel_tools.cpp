// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "omega/tools/vector_shapes.hpp"
#include <QMenuBar>
#include <QStatusBar>
#include <QToolBar>
#include <QActionGroup>
#include <algorithm>
#include <cmath>

namespace omega::ui {
void CanvasViewportWidget::finish_stroke(){
    tracing_=false;
    auto pts=std::move(stroke_);
    stroke_.clear();
    update();
    if(pts.empty())return;
    if(active_tool_==ActiveTool::Lasso || active_tool_==ActiveTool::PolygonLasso ||
       active_tool_==ActiveTool::SelectBrush){
        if(doc_.pixel_dimensions.width>64000000/doc_.pixel_dimensions.height)return;
        selection_.emplace(int(doc_.pixel_dimensions.width),int(doc_.pixel_dimensions.height));
        if(active_tool_==ActiveTool::SelectBrush){
            for(auto pt:pts)selection_->select_brush_dab(pt,brush_size()/2);
        }else if(pts.size()>2)selection_->select_lasso(pts);
        return;
    }
    if(paint_action)paint_action(active_tool_,pts);
}
void CanvasViewportWidget::modify_selection(int op){
    if(!selection_)return;
    if(op==0)selection_->invert();
    if(op==1)selection_->feather(4);
    if(op==2)selection_->expand(3);
    if(op==3)selection_->contract(3);
    update();
}

void MainWindow::build_pixels(){
    canvas_->sampled=[this](QColor c){choose_ink(c);};
    canvas_->paint_action=[this](auto tool,const auto& pts){pixel_action(tool,pts);};
    auto* menu=menuBar()->addMenu("Tools");
    auto* group=findChild<QToolBar*>("Tools")->actions().front()->actionGroup();
    const QStringList names={"Lasso","Polygon lasso","Selection brush","Freehand pencil","Eyedropper",
        "Paint bucket","Erase connected background","Blur","Sharpen","Dodge","Burn","Smudge",
        "Desaturate sponge","Patch from start","Push pixels","Straight line","Measure distance"};
    for(int i=0;i<names.size();++i){
        auto tool=ActiveTool(int(ActiveTool::Lasso)+i);
        auto* a=menu->addAction(names[i]);
        a->setCheckable(true);
        a->setData(int(tool));
        group->addAction(a);
        if(i<6)a->setShortcut(QKeySequence(QStringList{"L","Shift+L","Q","N","I","G"}[i]));
        connect(a,&QAction::triggered,this,[this,tool,a]{
            canvas_->set_active_tool(tool);update_context();canvas_->setFocus();
            statusBar()->showMessage(tool==ActiveTool::PolygonLasso ?
                "Click corners, then press Enter or double-click" : a->text()+"  ·  Drag on the canvas",5000);
        });
        commands_.push_back({names[i],"Tool",[a]{a->trigger();}});
    }
    menu->addSeparator();
    menu->setObjectName("pixelMenu");
    for(int i=0;i<4;++i)menu->addAction(QStringList{"Invert selection","Feather 4 px","Expand 3 px","Contract 3 px"}[i],
        [this,i]{canvas_->modify_selection(i);});
    menu->addAction("Selection to layer mask",[this]{
        auto id=canvas_->selected_layer();
        if(!id || !canvas_->has_selection()){statusBar()->showMessage("Select a layer and a pixel region first",3500);return;}
        auto* layer=doc_.find_layer(*id);
        if(!layer||layer->common.lock_flags)return;
        auto inv=layer->common.transform.invert();
        if(!inv)return;
        const auto& sel=*canvas_->pixel_selection();
        auto b=inv->map_rect(sel.bounds());
        if(b.empty()||b.w*b.h>64000000||std::abs(b.x)+std::abs(b.y)+b.w+b.h>1e8){
            statusBar()->showMessage("Choose a nonempty region within the mask size limit",4500);return;
        }
        edit_layer(*id,[&](auto& l){
            auto& mask=l.raster_mask.emplace();
            for(int y=int(std::floor(b.y));y<int(std::ceil(b.bottom()));++y)
                for(int x=int(std::floor(b.x));x<int(std::ceil(b.right()));++x){
                    auto pt=l.common.transform.map_point(x+.5,y+.5);
                    auto v=sel.at(int(std::floor(pt.x)),int(std::floor(pt.y)));
                    if(v)mask.alpha_tiles.set_pixel(x,y,{v,v,v,v});
                }
        },"Create layer mask");
        canvas_->clear_selection();
    });
    for(int i=0;i<3;++i){
        QString label=QStringList{"Toggle layer mask","Invert layer mask","Remove layer mask"}[i];
        auto change=[this,i]{
            auto id=canvas_->selected_layer();
            auto* l=id?doc_.find_layer(*id):nullptr;
            if(!l||l->common.lock_flags||!l->raster_mask){
                statusBar()->showMessage("Choose an unlocked layer with a raster mask.",4000);return;
            }
            edit_layer(*id,[i](auto& dst){
                auto& m=dst.raster_mask;
                if(i==0)m->enabled=!m->enabled;
                else if(i==1)m->inverted=!m->inverted;
                else m.reset();
            },"Change layer mask");
        };
        menu->addAction(label,this,change);
        commands_.push_back({label,"Tools",change});
    }
}

void MainWindow::pixel_action(ActiveTool tool,const std::vector<DocumentCoord>& points){
    using T=ActiveTool;
    if(points.empty())return;
    auto a=points.front(),b=points.back();
    if(tool==T::Pencil || tool==T::Line || tool==T::Dimension){
        doc::Layer l;
        l.common.kind=doc::LayerKind::Vector;
        l.common.name=tool==T::Pencil?"Pencil":"Line";
        doc::VectorPath path;
        path.move_to(a.x,a.y);
        for(auto pt:points)path.line_to(pt.x,pt.y);
        path.stroke=doc::StrokeStyle{{ink_.redF(),ink_.greenF(),ink_.blueF(),1},std::max(1.,canvas_->brush_size()/6)};
        l.vector.paths.push_back(path);
        if(tool==T::Dimension){
            double mm=25.4*std::hypot((b.x-a.x)/doc_.dpi_x,(b.y-a.y)/doc_.dpi_y);
            statusBar()->showMessage(QString("Length %1 mm   ·   %2 px").arg(mm,0,'f',2).arg(std::hypot(b.x-a.x,b.y-a.y),0,'f',1),12000);
        }else insert_layer(std::move(l));
        return;
    }
    auto id=canvas_->selected_layer();
    auto* l=id?doc_.find_layer(*id):nullptr;
    if(!l || l->common.kind!=doc::LayerKind::Raster || !l->common.visible ||
       (l->common.lock_flags & doc::LockPixels)){
        statusBar()->showMessage("Select a visible, unlocked raster layer",4000);return;
    }
    auto inv=l->common.transform.invert();
    if(!inv)return;
    auto extent=inv->map_rect({0,0,double(doc_.pixel_dimensions.width),double(doc_.pixel_dimensions.height)});
    if(extent.w*extent.h>64000000 || std::abs(extent.x)+std::abs(extent.y)+extent.w+extent.h>1e8){
        statusBar()->showMessage("Raster operation exceeds the working limit",4000);return;
    }
    auto start=inv->map_point(a.x,a.y),end=inv->map_point(b.x,b.y);
    const auto& src=l->raster.tiles;
    const auto& sel=canvas_->pixel_selection();
    auto permitted=[&](int x,int y){
        auto p=l->common.transform.map_point(x+.5,y+.5);
        return p.x>=0 && p.y>=0 && p.x<double(doc_.pixel_dimensions.width) && p.y<double(doc_.pixel_dimensions.height)
            && (!sel || sel->at(int(p.x),int(p.y))>0);
    };
    if(tool==T::Bucket || tool==T::BackgroundEraser){
        int w=int(doc_.pixel_dimensions.width),h=int(doc_.pixel_dimensions.height);
        if(w<1 || h<1 || w>32000000/h || a.x<0 || a.y<0 || a.x>=w || a.y>=h)return;
        auto tr=l->common.transform;
        if(tr.a!=1||tr.d!=1||tr.b!=0||tr.c!=0||tr.tx!=0||tr.ty!=0){
            statusBar()->showMessage("Connected fill requires a canvas-aligned raster layer",4000);return;
        }
        tools::SelectionMask mask(w,h);
        mask.select_magic_wand(src,int(a.x),int(a.y),20,true);
        const doc::Rgba8 fill{uint8_t(ink_.red()),uint8_t(ink_.green()),uint8_t(ink_.blue()),255};
        edit_layer(*id,[&](auto& next){
            for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(mask.at(x,y)&&permitted(x,y))
                next.raster.tiles.set_pixel(x,y,tool==T::Bucket?fill:doc::Rgba8{});
        },"Connected fill");
        return;
    }
    double radius=std::max(canvas_->brush_size()*.5,1.);
    edit_layer(*id,[&](auto& next){
        auto previous=start;
        for(auto point:points){
            auto pt=inv->map_point(point.x,point.y);
            if(tool==T::Patch)pt=end;
            if(std::abs(pt.x)+std::abs(pt.y)>1e8)continue;
            for(int y=int(pt.y-radius);y<=int(pt.y+radius);++y)
            for(int x=int(pt.x-radius);x<=int(pt.x+radius);++x){
                double f=1-std::hypot(pt.x-x,pt.y-y)/radius;
                if(f<=0 || !permitted(x,y))continue;
                f=std::min(1.,f/std::max(.001,1.-canvas_->brush_hardness()))*canvas_->brush_opacity();
                if(sel){
                    auto sample=l->common.transform.map_point(x+.5,y+.5);
                    f*=sel->at(int(sample.x),int(sample.y))/255.;
                }
                auto p=src.get_pixel(x,y);
                auto q=p;
                if(tool==T::Patch || tool==T::Smudge || tool==T::Warp){
                    double strength=tool==T::Warp?f:1.;
                    auto origin=tool==T::Patch?start:previous;
                    if(std::abs(origin.x)+std::abs(origin.y)>1e8)continue;
                    q=src.get_pixel(int(x+(origin.x-pt.x)*strength),int(y+(origin.y-pt.y)*strength));
                }
                auto channel=[&](uint8_t doc::Rgba8::*c){
                    double target=q.*c;
                    if(c!=&doc::Rgba8::a){
                        if(tool==T::Dodge)target=p.*c+38;
                        if(tool==T::Burn)target=p.*c-38;
                        if(tool==T::Sponge)target=.2126*p.r+.7152*p.g+.0722*p.b;
                        if(tool==T::Blur || tool==T::Sharpen){
                            double sum=0;
                            for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i)sum+=src.get_pixel(x+i,y+j).*c;
                            target=tool==T::Blur?sum/9:2*(p.*c)-sum/9;
                        }
                        target=std::clamp(target,0.,double(q.a));
                    }
                    return uint8_t(std::lround((p.*c)*(1-f)+target*f));
                };
                next.raster.tiles.set_pixel(x,y,{channel(&doc::Rgba8::r),channel(&doc::Rgba8::g),
                    channel(&doc::Rgba8::b),channel(&doc::Rgba8::a)});
            }
            previous=pt;
            if(tool==T::Patch)break;
        }
    },"Retouch stroke");
}
}
