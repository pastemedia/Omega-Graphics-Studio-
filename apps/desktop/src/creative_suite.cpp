// SPDX-License-Identifier: GPL-3.0-or-later
#include <QComboBox>
#include <QStandardItemModel>
#include <QInputDialog>
#include <QDirIterator>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <QStandardPaths>
#include "studio_widgets.hpp"
#include <QSpinBox>
#include <QMouseEvent>
#include <QSlider>
#include <QTabWidget>
#include <QProgressDialog>
#include <deque>
#include <future>
#include "omega/compositor/photo_recipe.hpp"
#include "main_window.hpp"
#include "safe_output.hpp"
#include "omega/formats/ogd_format.hpp"
#include <QSaveFile>
#include <QStackedWidget>
#include <QTemporaryDir>
#include "editions.hpp"
#include "suite_paths.hpp"
#include "studio_art.hpp"
#include "omega/tools/pen_node_editor.hpp"
#include "omega/typography/text_shaper.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <cmath>
#include <numbers>

namespace omega::ui {
namespace {
// Store face identity alongside the portable filename. Never follow a kit path.
QJsonObject face_identity(const QString& path){
    if(!QFileInfo(path).isAbsolute())return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>64*1024*1024)return {};
    auto data=file.readAll();
    FT_Library library{};
    if(FT_Init_FreeType(&library))return {};
    FT_Face face{};
    QJsonObject identity;
    if(!FT_New_Memory_Face(library,reinterpret_cast<const FT_Byte*>(data.constData()),FT_Long(data.size()),0,&face)){
        identity["family"]=QString::fromUtf8(face->family_name);
        identity["style"]=QString::fromUtf8(face->style_name);
        identity["postscript"]=QString::fromUtf8(FT_Get_Postscript_Name(face));
        FT_Done_Face(face);
    }
    FT_Done_FreeType(library);
    return identity;
}
}
void MainWindow::build_suite(){
    auto* menu=menuBar()->addMenu("Studio");
    auto action=[&](QString name,void(MainWindow::*slot)(),QString shortcut){
        auto* a=menu->addAction(name,this,slot);
        a->setShortcut(QKeySequence(shortcut));
        commands_.push_back({name,"Studio",[a]{a->trigger();}});
        return a;
    };
    action("Vector library…",&MainWindow::asset_browser,"Ctrl+Alt+L");
    action("Brand kits…",&MainWindow::brand_kits,"Ctrl+Alt+B");
    menu->addSeparator();
    action("Bézier inspector…",&MainWindow::bezier_lab,"Ctrl+Alt+J");
    action("Type pairings…",&MainWindow::type_pairs,"Ctrl+Alt+T");
    auto* paths=action("Path workshop…",&MainWindow::vector_lab,"Ctrl+Alt+V");
    auto* live=action("Live colour filter stack…",&MainWindow::photo_lab,"Ctrl+Alt+P");
    auto* masks=action("Mask studio…",&MainWindow::mask_lab,"Ctrl+Alt+M");
    context_->addAction("Live colour…",live,&QAction::trigger)->setObjectName("liveColour");
    context_->addAction("Mask studio…",masks,&QAction::trigger)->setObjectName("maskStudio");
    auto* photos=action("Image assistant…",&MainWindow::image_lab,"Ctrl+Alt+I");
    context_->addAction("Path workshop…",paths,&QAction::trigger)->setObjectName("pathWorkshop");
    context_->addAction("Image assistant…",photos,&QAction::trigger)->setObjectName("imageAssistant");
}

namespace {
struct Workshop:QDialog {
    QVBoxLayout layout{this};
    QComboBox mode;
    QLabel preview,note;
    QFormLayout form;
    QDoubleSpinBox value;
    QDialogButtonBox buttons{QDialogButtonBox::Ok|QDialogButtonBox::Cancel};
    Workshop(QWidget* owner,QString title,QStringList names):QDialog(owner){
        setWindowTitle(title);
        auto* heading=new QLabel(title);heading->setStyleSheet("font-size:18px;font-weight:600;");
        layout.addWidget(heading);mode.addItems(names);layout.addWidget(&mode);
        preview.setFixedSize(504,310);preview.setAlignment(Qt::AlignCenter);
        preview.setStyleSheet("background:#11131c;border-radius:7px;");
        layout.addWidget(&preview);layout.addLayout(&form);
        note.setWordWrap(true);note.setMaximumWidth(500);
        layout.addWidget(&note);layout.addWidget(&buttons);
        buttons.button(QDialogButtonBox::Ok)->setText("Apply");
        connect(&buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(&buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
    }
};
// Split each source segment into cubic spans. Transform the endpoint tangents
// along with the anchors so straight edges bend smoothly and remain editable.
doc::VectorPath warp(const doc::VectorPath& src,QRectF box,int op,double amount){
    doc::VectorPath out;
    out.fill=src.fill;out.stroke=src.stroke;
    auto map=[&](QPointF p){
        double u=(p.x()-box.left())/box.width();
        double v=(p.y()-box.top())/box.height();
        if(op==5)p.ry()-=amount*4*u*(1-u);
        if(op==6)p.ry()+=amount*std::sin(2*std::numbers::pi*u);
        if(op==8||op==9){
            auto offset=p-box.center();
            const double r=std::hypot(2*u-1,2*v-1);
            const double falloff=std::pow(std::max(0.,1-.5*r*r),2);
            if(op==8){
                double angle=amount*falloff*std::numbers::pi/180;
                double c=std::cos(angle),s=std::sin(angle);
                p=box.center()+QPointF(c*offset.x()-s*offset.y(),s*offset.x()+c*offset.y());
            }else p+=offset*(amount*.01*falloff);
        }
        if(op==7)p.rx()+=amount*(2*u-1)*(2*v-1);
        return p;
    };
    QPointF start,cursor;
    for(const auto& s:src.segments){
        if(s.cmd==doc::PathCmd::MoveTo){
            start=cursor=QPointF(s.x1,s.y1);auto q=map(cursor);out.move_to(q.x(),q.y());continue;
        }
        bool cubic=s.cmd==doc::PathCmd::CubicTo;
        auto end=cubic?QPointF(s.x3,s.y3):s.cmd==doc::PathCmd::Close?start:QPointF(s.x1,s.y1);
        auto eval=[&](double t){
            double r=1-t;
            auto point=cubic?cursor*(r*r*r)+QPointF(s.x1,s.y1)*(3*r*r*t)+
                QPointF(s.x2,s.y2)*(3*r*t*t)+end*(t*t*t):cursor*r+end*t;
            return map(point);
        };
        if(cubic||cursor!=end){
            int n=op==6?8:3;
            if(op>=8){
                auto length=[&](QPointF v){return std::hypot(v.x()/box.width(),v.y()/box.height());};
                const QPointF a(s.x1,s.y1),b(s.x2,s.y2);
                const double span=cubic?length(a-cursor)+length(b-a)+length(end-b):length(end-cursor);
                const double density=op==8?6+std::abs(amount)/10:9;
                n=int(std::ceil(std::clamp(span*density,1.,32.)));
            }
            double step=1./n;
            auto tangent=[&](double t){return (eval(t+.0001)-eval(t-.0001))*(step/.0006);};
            for(int i=0;i<n;++i){
                double a=i*step,b=(i+1)*step;
                auto p=eval(a)+tangent(a),q=eval(b)-tangent(b),r=eval(b);
                out.cubic_to(p.x(),p.y(),q.x(),q.y(),r.x(),r.y());
            }
        }
        if(s.cmd==doc::PathCmd::Close)out.close();
        cursor=end;
    }
    return out;
}

bool modify_paths(doc::Layer& layer,int op,double amount,QColor ink){
    auto& paths=layer.vector.paths;
    std::vector<doc::VectorPath> result;
    QRectF bounds;
    if(op>=5){
        for(auto& path:paths)bounds=bounds.united(curve(path).boundingRect());
        if(bounds.width()<.001||bounds.height()<.001)return false;
    }
    for(auto& path:paths){
        if(op>=5){
            result.push_back(warp(path,bounds,op,amount));continue;
        }
        if(op==3){
            auto simple=tools::simplify_path(path,amount);
            if(simple.segments.size()<2)return false;
            result.push_back(std::move(simple));continue;
        }
        if(op==4){
            path.stroke=doc::StrokeStyle{paint(ink),amount,doc::LineCap::Round,doc::LineJoin::Round};
            result.push_back(path);continue;
        }
        auto src=curve(path);
        QPainterPathStroker stroker;stroker.setWidth(op==2?amount:amount*2);
        stroker.setJoinStyle(Qt::RoundJoin);stroker.setCapStyle(Qt::RoundCap);
        auto outline=stroker.createStroke(src);
        if(op!=2&&!path.fill)return false;
        auto shape=op==0?src.united(outline):op==1?src.subtracted(outline):outline.simplified();
        if(shape.isEmpty())return false;
        auto dest=vector_path(shape);
        dest.fill=op==2?doc::FillStyle{paint(ink),doc::FillRule::EvenOdd}:*path.fill;
        dest.fill->rule=doc::FillRule::EvenOdd;
        result.push_back(std::move(dest));
    }
    layer.vector.raw_svg.clear();paths=std::move(result);
    return true;
}
}

void MainWindow::vector_lab(){
    auto id=canvas_->selected_layer();
    auto* src=id?doc_.find_layer(*id):nullptr;
    if(!src||canvas_->objects().size()!=1||src->vector.paths.empty()||src->common.lock_flags!=doc::LockNone){
        statusBar()->showMessage("Select one unlocked vector layer to edit its paths",5000);return;
    }
    size_t segments=0;
    for(const auto& p:src->vector.paths)segments+=p.segments.size();
    if(segments>5000){statusBar()->showMessage("Select artwork with at most 5,000 segments",5000);return;}
    Workshop d(this,"Path workshop",{"Expand fill","Inset fill","Outline to filled path","Simplify paths","Round stroke","Arch warp","Wave warp","Perspective taper","Twist around centre","Bulge / pinch"});
    const bool filled=std::all_of(src->vector.paths.begin(),src->vector.paths.end(),
        [](const auto& path){return bool(path.fill);});
    if(!filled){
        auto* model=static_cast<QStandardItemModel*>(d.mode.model());
        for(int i:{0,1}){
            model->item(i)->setEnabled(false);
            model->item(i)->setToolTip("Requires a filled path");
        }
        d.mode.setCurrentIndex(2);
    }
    d.value.setRange(.1,1000);d.value.setValue(5);d.value.setSuffix(" px");d.form.addRow("Amount",&d.value);
    auto draft=doc_.snapshot();
    auto& layer=draft.layers.at(*id);
    auto refresh=[&]{
        layer=src->snapshot();
        bool ok=modify_paths(layer,d.mode.currentIndex(),d.value.value(),ink_);
        size_t count=0;
        for(const auto& p:layer.vector.paths)count+=p.segments.size();
        d.buttons.button(QDialogButtonBox::Ok)->setEnabled(ok&&count<=5000);
        d.note.setText(count>5000?"This result exceeds 5,000 segments. Reduce the warp or simplify the paths first.":
            ok?QString("%1 → %2 segments    ·    All paths on this layer will change.").arg(segments).arg(count):
            "A filled shape is required for offsets. Try a smaller amount or a stroke operation.");
        d.preview.setPixmap(artwork_preview(draft,500).scaled(d.preview.size(),Qt::KeepAspectRatio,Qt::SmoothTransformation));
    };
    connect(&d.mode,&QComboBox::currentIndexChanged,&d,[&](int op){
        QSignalBlocker block(&d.value);
        d.value.setSuffix(op==8?"°":op==9?"%":" px");
        d.value.setRange(op==8?-180.:op==9?-90.:op>=5?-1000.:.1,op==8?180.:op==9?90.:1000.);
        d.value.setValue(op>=8?45.:op>=5?15.:op==3?1.:5.);
        refresh();
    });
    connect(&d.value,&QDoubleSpinBox::valueChanged,&d,refresh);
    refresh();
    if(d.exec()==QDialog::Accepted&&d.buttons.button(QDialogButtonBox::Ok)->isEnabled())
        edit_layer(*id,[&](auto& l){l.vector=layer.vector;},"Change vector paths");
}

namespace {
QImage source_pixels(const doc::Layer& layer,QPoint& origin){
    auto bounds=layer.raster.tiles.compute_bounds();
    if(bounds.empty()||bounds.w*bounds.h>32000000||std::abs(bounds.x)+std::abs(bounds.y)>1.e8)return {};
    QImage image(int(bounds.w),int(bounds.h),QImage::Format_RGBA8888_Premultiplied);
    if(image.isNull())return {};
    image.fill(Qt::transparent);
    constexpr int tile=doc::TileData::kSize;
    int left=image.width(),top=image.height(),right=-1,bottom=-1;
    for(auto key:layer.raster.tiles.tile_keys()){
        auto data=layer.raster.tiles.get_tile(key);
        int x=key.tx*tile-int(bounds.x),y=key.ty*tile-int(bounds.y);
        for(int j=0;j<tile;++j){
            auto* row=data->pixels.data()+4*tile*j;
            std::copy_n(row,4*tile,image.scanLine(y+j)+4*x);
            for(int i=0;i<tile;++i)if(row[4*i+3]){
                left=std::min(left,x+i);top=std::min(top,y+j);
                right=std::max(right,x+i);bottom=std::max(bottom,y+j);
            }
        }
    }
    if(right<left)return {};
    origin={int(bounds.x)+left,int(bounds.y)+top};
    return image.copy(left,top,right-left+1,bottom-top+1).convertToFormat(QImage::Format_RGBA8888);
}

// Sliding alpha-weighted luminance window. Work per pixel is independent of
// radius. Transparent colour must never tint a neighbouring visible pixel.
QImage local_tone(const QImage& src,int mode,double strength,int radius){
    if(src.isNull()||strength<=0)return src;
    auto dst=src.copy();
    if(dst.isNull())return {};
    struct Sum {
        int64_t light=0,squared=0,weight=0;
        void add(const Sum& s,int sign){light+=s.light*sign;squared+=s.squared*sign;weight+=s.weight*sign;}
    };
    const int width=src.width(),height=src.height();
    radius=std::clamp(radius,1,256);
    std::vector<Sum> columns(static_cast<size_t>(width));
    auto lum=[](const uchar* p){return (54*p[0]+183*p[1]+19*p[2]+128)>>8;};
    auto addRow=[&](int y,int sign){
        auto* p=src.constScanLine(y);
        for(auto& col:columns){
            int weight=p[3]*sign;
            const auto value=lum(p);
            col.light+=value*weight;col.squared+=value*value*weight;
            col.weight+=weight;p+=4;
        }
    };
    for(int y=0;y<std::min(radius,height);++y)addRow(y,1);
    for(int y=0;y<height;++y){
        if(y>radius)addRow(y-radius-1,-1);
        if(y+radius<height)addRow(y+radius,1);
        Sum sum;
        for(int x=0;x<std::min(width,radius);++x)sum.add(columns[size_t(x)],1);
        auto* p=dst.scanLine(y);
        for(int x=0;x<width;++x,p+=4){
            if(x>radius)sum.add(columns[size_t(x-radius-1)],-1);
            if(x+radius<width)sum.add(columns[size_t(x+radius)],1);
            if(!p[3]||!sum.weight)continue;
            const double mean=double(sum.light)/double(sum.weight);
            const double light=lum(p),delta=light-mean;
            // Suppress halos across high-contrast edges. For shadows lift
            // dark neighbourhoods while anchoring true black and highlights.
            const double variance=std::max(0.,double(sum.squared)/double(sum.weight)-mean*mean);
            // Suppress the whole transition zone around a hard boundary.
            const double edge=1+variance/400.;
            double change=mode==6?delta/(edge*edge*(1+delta*delta/900.)):
                68*std::pow(1-mean/255,2)*std::min(light/35.,1.)*std::pow(1-light/255,2);
            double gain=strength*change;
            gain=std::clamp(gain,-double(std::min({p[0],p[1],p[2]})),255.-std::max({p[0],p[1],p[2]}));
            for(int c=0;c<3;++c)p[c]=uchar(p[c]+std::lround(gain));
        }
    }
    return dst;
}

// Estimate channel limits from opaque pixels, ignoring the extreme one percent.
QImage enhance(QImage img,int mode,double strength){
    if(mode>=3){
        // A small bilateral kernel avoids averaging across strong colour edges.
        QImage dst=img.copy();
        for(int y=1;y<img.height()-1;++y){
            auto* out=dst.scanLine(y);
            for(int x=1;x<img.width()-1;++x){
                auto* p=img.constScanLine(y)+4*x;
                if(!p[3])continue;
                double sum[3]{},weight=0;
                for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
                    auto* q=img.constScanLine(y+j)+4*(x+i);
                    if(!q[3])continue;
                    int diff=0;
                    for(int c=0;c<3;++c)diff+=(p[c]-q[c])*(p[c]-q[c]);
                    double k=double(q[3])/(1+i*i+j*j);
                    if(mode==3)k/=1+diff/1650.;
                    for(int c=0;c<3;++c)sum[c]+=q[c]*k;
                    weight+=k;
                }
                for(int c=0;c<3;++c){
                    double change=(sum[c]/weight-p[c])*strength;
                    out[4*x+c]=uchar(std::clamp(std::lround(p[c]+(mode==3?change:-change)),0L,255L));
                }
            }
        }
        return dst;
    }
    int hist[4][256]{};
    int n=0;
    for(int y=0;y<img.height();++y){
        auto* p=img.constScanLine(y);
        for(int x=0;x<img.width();++x,p+=4)if(p[3]>127){
            ++n;
            for(int c=0;c<3;++c)++hist[c][p[c]];
            ++hist[3][(54*p[0]+183*p[1]+19*p[2])/256];
        }
    }
    if(!n)return img;
    int lut[3][256]{};
    for(int c=0;c<3;++c){
        auto* h=hist[mode==0?3:c];
        int lo=0,hi=255,sum=0;
        while(lo<255&&(sum+=h[lo])<=n/100)++lo;
        sum=0;while(hi>0&&(sum+=h[hi])<=n/100)--hi;
        for(int i=0;i<256;++i){
            double t=hi-lo<20?double(i):std::clamp((i-lo)*255./(hi-lo),0.,255.);
            lut[c][i]=int(std::lround(std::lerp(double(i),t,strength)));
        }
    }
    for(int y=0;y<img.height();++y){
        auto* p=img.scanLine(y);
        for(int x=0;x<img.width();++x,p+=4)for(int c=0;c<3;++c)p[c]=uchar(lut[c][p[c]]);
    }
    return img;
}

// Flood only from border pixels close to the most frequent border colour.
// Two linear passes, clamped at the image boundary, preserve subpixel coverage.
QImage refine(QImage mask,int radius,bool invert){
    if(mask.isNull())return {};
    if(invert)mask.invertPixels();
    if(!radius)return mask;
    for(int pass=0;pass<2;++pass){
        QImage out(mask.size(),QImage::Format_Grayscale8);
        if(out.isNull())return {};
        const int n=pass?mask.height():mask.width(),lines=pass?mask.width():mask.height();
        for(int line=0;line<lines;++line){
            auto at=[&](int i){
                i=std::clamp(i,0,n-1);
                return pass?mask.constScanLine(i)[line]:mask.constScanLine(line)[i];
            };
            int sum=0;
            for(int i=-radius;i<=radius;++i)sum+=at(i);
            for(int i=0;i<n;++i){
                out.scanLine(pass?i:line)[pass?line:i]=uchar((sum+radius)/(radius*2+1));
                sum+=at(i+radius+1)-at(i-radius);
            }
        }
        mask=std::move(out);
    }
    return mask;
}

QImage grade(QImage image,int look,double strength){
    auto palette=editionPalette(look*2);
    auto dark=QColor(palette[0]),light=QColor(palette[4]),mid=QColor(palette[3]);
    int lut[256][3]{};
    for(int i=0;i<256;++i){
        const double t=i/255.;
        for(int c=0;c<3;++c){
            auto channel=[c](QColor col){return c==0?col.red():c==1?col.green():col.blue();};
            lut[i][c]=int(std::lround((1-t)*(1-t)*channel(dark)+2*t*(1-t)*channel(mid)+t*t*channel(light)));
        }
    }
    for(int y=0;y<image.height();++y){
        auto* p=image.scanLine(y);
        for(int x=0;x<image.width();++x,p+=4){
            const auto& colour=lut[(54*p[0]+183*p[1]+19*p[2])>>8];
            for(int c=0;c<3;++c)p[c]=uchar(std::lround(p[c]+strength*(colour[c]-p[c])));
        }
    }
    return image;
}

// Keep the largest foreground region after border flood fill. A conservative
// matte for a single product against an approximately uniform background.
QImage dominant_subject(QImage mask){
    if(mask.isNull())return {};
    int w=mask.width(),h=mask.height();
    std::vector<int> best,component;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        if(!mask.constScanLine(y)[x])continue;
        component.clear();
        auto visit=[&](int u,int v){
            auto& pixel=mask.scanLine(v)[u];
            if(pixel){pixel=0;component.push_back(v*w+u);}
        };
        visit(x,y);
        for(size_t i=0;i<component.size();++i){
            int u=component[i]%w,v=component[i]/w;
            if(u>0)visit(u-1,v);
            if(u+1<w)visit(u+1,v);
            if(v>0)visit(u,v-1);
            if(v+1<h)visit(u,v+1);
        }
        if(component.size()>best.size())best.swap(component);
    }
    if(best.empty())return {};
    for(int i:best)mask.scanLine(i/w)[i%w]=255;
    return mask;
}
QImage border_mask(const QImage& img,int tolerance,bool adaptive=false){
    if(img.isNull())return {};
    int w=img.width(),h=img.height();
    int hist[4096]{},samples=0;
    std::vector<std::array<long long,3>> sums(4096);
    auto border=[&](auto fn){
        for(int x=0;x<w;++x){fn(x,0);fn(x,h-1);}
        for(int y=1;y<h-1;++y){fn(0,y);fn(w-1,y);}
    };
    border([&](int x,int y){
        auto* p=img.constScanLine(y)+4*x;
        if(!p[3])return;
        int bin=(p[0]>>4)*256+(p[1]>>4)*16+(p[2]>>4);
        ++hist[bin];++samples;
        for(int c=0;c<3;++c)sums[bin][c]+=p[c];
    });
    if(!samples)return {};
    std::vector<std::array<int,3>> palette;
    for(int i=0;i<(adaptive?4:1);++i){
        int bin=int(std::max_element(hist,hist+4096)-hist);
        if(!hist[bin]||(i&&hist[bin]<samples*.08))break;
        std::array<int,3> mean;
        for(int c=0;c<3;++c)mean[c]=int((sums[bin][c]+hist[bin]/2)/hist[bin]);
        palette.push_back(mean);hist[bin]=0;
    }
    QImage mask(w,h,QImage::Format_Grayscale8);
    if(mask.isNull())return {};
    mask.fill(255);
    std::vector<int> queue;
    auto test=[&](int x,int y){
        auto& m=mask.scanLine(y)[x];
        if(!m)return;
        auto* p=img.constScanLine(y)+4*x;
        if(p[3]&&std::none_of(palette.begin(),palette.end(),[&](const auto& colour){
            for(int c=0;c<3;++c)if(std::abs(int(p[c])-colour[c])>tolerance)return false;
            return true;
        }))return;
        m=0;queue.push_back(y*w+x);
    };
    border(test);
    while(!queue.empty()){
        int i=queue.back();queue.pop_back();
        int x=i%w,y=i/w;
        if(x)test(x-1,y);
        if(x+1<w)test(x+1,y);
        if(y)test(x,y-1);
        if(y+1<h)test(x,y+1);
    }
    return mask;
}
}

#include "photo_workshop.inc"

void MainWindow::image_lab(){
    auto id=canvas_->selected_layer();
    auto* src=id?doc_.find_layer(*id):nullptr;
    if(!src||src->common.kind!=doc::LayerKind::Raster||(src->common.lock_flags&doc::LockPixels)){
        statusBar()->showMessage("Select an unlocked raster layer first",4500);return;
    }
    QPoint origin;
    auto img=source_pixels(*src,origin);
    if(img.isNull()){statusBar()->showMessage("Choose painted pixels within a 32 megapixel tile area",5000);return;}
    auto sample=img.scaled(500,306,Qt::KeepAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGBA8888);
    Workshop d(this,"Image assistant",{"Auto contrast","Auto colour balance","Remove border background","Edge-aware denoise","Detail sharpening","Gradient map","Local clarity","Shadow recovery"});
    d.value.setRange(0,100);d.value.setDecimals(0);d.value.setValue(85);d.value.setSuffix("%");
    d.form.addRow("Strength",&d.value);
    QSpinBox feather;feather.setRange(0,64);feather.setSuffix(" px");
    QCheckBox invert("Invert mask");
    d.form.addRow("Feather",&feather);d.form.addRow(&invert);
    QComboBox look;
    for(int i=0;i<150;++i)look.addItem(editionName(i*2));
    look.setMaxVisibleItems(12);
    d.form.addRow("Colour grade",&look);
    QSpinBox radius;
    radius.setRange(1,256);radius.setValue(32);radius.setSuffix(" px");
    d.form.addRow("Local radius",&radius);
    auto filter=[&](const QImage& source){
        double strength=d.value.value()/100;
        if(d.mode.currentIndex()>=6)return local_tone(source,d.mode.currentIndex(),strength,
            int(std::lround(radius.value()*double(source.width())/img.width())));
        return d.mode.currentIndex()==5?grade(source,look.currentIndex(),strength):enhance(source,d.mode.currentIndex(),strength);
    };
    QCheckBox isolate("Isolate largest connected subject"),backup("Keep original pixels in a hidden layer");
    backup.setChecked(true);
    d.form.addRow(&isolate);d.form.addRow(&backup);
    isolate.setToolTip("For single products on plain backgrounds");
    auto matte=[&](const QImage& source){
        int radius=int(std::round(feather.value()*double(source.width())/img.width()));
        auto mask=border_mask(source,int(d.value.value()));
        if(isolate.isChecked())mask=dominant_subject(std::move(mask));
        if(mask.isNull())return QImage{};
        return refine(mask,std::min(radius,64),invert.isChecked());
    };
    QCheckBox before("Show original");d.form.addRow(&before);
    auto refresh=[&]{
        bool cut=d.mode.currentIndex()==2;
        d.form.setRowVisible(&backup,!cut);d.form.setRowVisible(&isolate,cut);
        d.form.setRowVisible(&feather,cut);d.form.setRowVisible(&invert,cut);
        d.form.setRowVisible(&look,d.mode.currentIndex()==5);
        d.form.setRowVisible(&radius,d.mode.currentIndex()>=6);
        auto view=sample;
        if(!before.isChecked()){
            if(cut){
                auto mask=matte(sample);
                if(!mask.isNull())for(int y=0;y<view.height();++y){
                    auto* p=view.scanLine(y);
                    for(int x=0;x<view.width();++x)p[x*4+3]=uchar((int(p[x*4+3])*mask.constScanLine(y)[x]+127)/255);
                }
            }else view=filter(sample);
        }
        QPixmap preview(view.size());QPainter painter(&preview);
        for(int y=0;y<view.height();y+=12)for(int x=0;x<view.width();x+=12)
            painter.fillRect(x,y,12,12,(x/12+y/12)%2?QColor("#393d4c"):QColor("#242634"));
        painter.drawImage(0,0,view);painter.end();d.preview.setPixmap(preview);
        d.note.setText(cut?"Best for a flat background. Connected border colours become transparent through a layer mask. Preview is approximate.":
            d.mode.currentIndex()==6?"Enhance fine contrast while limiting halos near strong edges. Radius is in source pixels.":
            d.mode.currentIndex()==7?"Lift shadow detail using the surrounding brightness. Black and white stay anchored.":
            d.mode.currentIndex()==5?"Map shadows, midtones and highlights to a three-colour gradient. Strength blends the source back in.":
            d.mode.currentIndex()>=3?"Local filter on source pixels. Check the result at 100% zoom. Undo restores the original.":
            "Uses the layer histogram. Apply changes the selected raster pixels in one undo step.");
    };
    connect(&d.mode,&QComboBox::currentIndexChanged,&d,[&](int i){
        static_cast<QLabel*>(d.form.labelForField(&d.value))->setText(i==2?"Tolerance":"Strength");
        d.value.setSuffix(i==2?"":"%");d.value.setMinimum(i==2?8:0);d.value.setValue(i==2?24:85);refresh();
    });
    connect(&radius,&QSpinBox::valueChanged,&d,refresh);
    connect(&isolate,&QCheckBox::toggled,&d,refresh);
    connect(&feather,&QSpinBox::valueChanged,&d,refresh);
    connect(&invert,&QCheckBox::toggled,&d,refresh);
    connect(&look,&QComboBox::currentIndexChanged,&d,refresh);
    connect(&before,&QCheckBox::toggled,&d,refresh);
    connect(&d.value,&QDoubleSpinBox::valueChanged,&d,refresh);
    refresh();if(d.exec()!=QDialog::Accepted)return;
    bool cut=d.mode.currentIndex()==2;
    if(cut&&src->raster_mask&&QMessageBox::question(this,"Layer mask","Replace the existing mask?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    auto result=cut?matte(img):filter(img).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if(result.isNull()){statusBar()->showMessage("Could not identify a background",4000);return;}
    edit_layer(*id,[&](auto& layer){
        auto& tiles=cut?layer.raster_mask.emplace().alpha_tiles:layer.raster.tiles;
        for(int y=0;y<result.height();++y){
            auto* p=result.constScanLine(y);
            for(int x=0;x<result.width();++x){
                if(cut&&p[x])tiles.set_pixel(origin.x()+x,origin.y()+y,{p[x],p[x],p[x],p[x]});
                if(!cut&&p[4*x+3])tiles.set_pixel(origin.x()+x,origin.y()+y,{p[4*x],p[4*x+1],p[4*x+2],p[4*x+3]});
            }
        }
    },cut?"Mask background":"Enhance image",!cut&&backup.isChecked());
}
}

namespace omega::ui {
void MainWindow::brand_kits(){
    refresh_assets();
    auto* palette=findChild<QComboBox*>("colourSets");
    auto kits=QJsonDocument::fromJson(QByteArray::fromStdString(settings_.get_preference("studio.brandkits"))).object();
    QDialog d(this);d.setWindowTitle("Brand kits");
    QVBoxLayout layout(&d);
    auto* title=new QLabel("Brand kits");
    title->setStyleSheet("font-size:20px;font-weight:600;");layout.addWidget(title);
    QComboBox picker;picker.addItem("New kit from current palette");picker.addItems(kits.keys());
    for(int i=0;i<100;++i)picker.addItem("Starter  /  "+editionName(i*3),i);
    picker.setMaxVisibleItems(14);
    picker.setObjectName("kits");layout.addWidget(&picker);
    QLineEdit name;name.setObjectName("kitName");name.setMaxLength(50);name.setPlaceholderText("Brand name");
    layout.addWidget(&name);
    auto* bar=new QHBoxLayout;layout.addLayout(bar);
    QStringList colors;
    QPushButton* swatches[6];
    auto update=[&]{
        for(int i=0;i<6;++i){
            auto color=QColor(colors[i]);
            swatches[i]->setText(color.name().toUpper());
            swatches[i]->setStyleSheet("padding:18px 6px;border-radius:6px;font-size:12px;background:"+color.name()+
                ";color:"+(color.lightness()>142?"#141519":"#ffffff")+";");
        }
    };
    for(int i=0;i<6;++i){
        auto* b=new QPushButton;swatches[i]=b;bar->addWidget(b);
        connect(b,&QPushButton::clicked,&d,[&,i]{
            auto c=QColorDialog::getColor(QColor(colors[i]),&d);
            if(c.isValid()){colors[i]=c.name();update();}
        });
    }
    QFormLayout form;layout.addLayout(&form);
    QComboBox logo;logo.addItem("No logo");
    for(int i=0;i<assets_->count();++i)logo.addItem(assets_->itemText(i),assets_->itemData(i));
    form.addRow("Logo from My assets",&logo);
    auto* tip=new QLabel("Save a logo layer to My assets before linking it here.");
    layout.addWidget(tip);
    QString fonts[2],requested[2];
    QJsonObject identities[2];
    QPushButton* files[2];QDoubleSpinBox* sizes[2];QComboBox* inks[2];
    for(int i=0;i<2;++i){
        auto* line=new QHBoxLayout;
        files[i]=new QPushButton;sizes[i]=new QDoubleSpinBox;inks[i]=new QComboBox;
        sizes[i]->setRange(1,4096);sizes[i]->setDecimals(1);sizes[i]->setSuffix(" px");
        for(int j=1;j<=6;++j)inks[i]->addItem(QString("Ink %1").arg(j));
        files[i]->setMaximumWidth(220);
        line->addWidget(files[i],1);line->addWidget(sizes[i]);line->addWidget(inks[i]);
        form.addRow(i?"Body":"Heading",line);
        connect(files[i],&QPushButton::clicked,&d,[&,i]{
            auto file=QFileDialog::getOpenFileName(&d,"Choose a local font",{},"Fonts (*.ttf *.otf)");
            if(file.isEmpty())return;
            requested[i]=QFileInfo(file).fileName();
            identities[i]=face_identity(file);
            fonts[i]=file;files[i]->setText(QFileInfo(file).fileName());
        });
    }
    QPushButton save("Save kit"),use("Use palette"),place("Insert logo"),head("Apply heading"),body("Apply body");
    save.setObjectName("saveKit");head.setObjectName("applyHeading");
    auto* actions=new QHBoxLayout;layout.addLayout(actions);
    for(auto* b:{&save,&use,&place,&head,&body})actions->addWidget(b);
    QLabel status;status.setWordWrap(true);layout.addWidget(&status);
    int symbolIndex=-1;
    auto populate=[&]{
        auto obj=picker.currentIndex()?kits.value(picker.currentText()).toObject():QJsonObject{};
        const int starter=picker.currentData().isValid()?picker.currentData().toInt():-1;
        if(starter>=0){
            obj["colors"]=QJsonArray::fromStringList(editionPalette(starter*3));
            obj["headingSize"]=54+starter%6*8;
            obj["bodySize"]=18+starter%5*2;
        }
        name.setText(starter>=0?editionName(starter*3):picker.currentIndex()?picker.currentText():QString());
        symbolIndex=starter>=0?starter:obj["symbol"].toInt(-1);
        if(symbolIndex>=100)symbolIndex=-1;
        place.setText(symbolIndex>=0?"Insert symbol":"Insert logo");
        colors.clear();
        for(auto color:obj["colors"].toArray())if(QColor(color.toString()).isValid())colors<<color.toString();
        if(colors.size()!=6)colors=palette->currentData().toStringList();
        update();
        int index=logo.findData(obj["logo"].toString());
        logo.setCurrentIndex(std::max(0,index));
        for(int i=0;i<2;++i){
            QString prefix=i?"body":"heading";
            fonts[i]=obj[prefix+"Font"].toString(QString::fromStdString(typo::TextShaper::find_default_system_font()));
            requested[i]=obj[prefix+"Requested"].toString(QFileInfo(fonts[i]).fileName());
            identities[i]=obj[prefix+"Face"].toObject();
            files[i]->setText((QFileInfo(fonts[i]).isAbsolute()?QString{}:QString("Missing · "))+requested[i]);
            sizes[i]->setValue(obj[prefix+"Size"].toDouble(i?24:72));
            inks[i]->setCurrentIndex(std::clamp(obj[prefix+"Ink"].toInt(i),0,5));
        }
        status.setText(index<0&&!obj["logo"].toString().isEmpty()?"The linked logo is missing. Choose a new asset.":"Select a text layer before applying a heading or body style.");
    };
    connect(&picker,&QComboBox::currentIndexChanged,&d,populate);
    connect(&save,&QPushButton::clicked,&d,[&]{
        auto key=name.text().trimmed();
        if(key.isEmpty()||key.startsWith("Starter  /  ")||key==picker.itemText(0)){status.setText("Enter a brand name.");return;}
        if(kits.contains(key)&&picker.currentText()!=key){status.setText("Select the existing kit before updating it.");return;}
        QJsonObject obj{{"colors",QJsonArray::fromStringList(colors)},{"logo",logo.currentData().toString()}};
        for(int i=0;i<2;++i){
            QString prefix=i?"body":"heading";
            obj[prefix+"Requested"]=requested[i];
            obj[prefix+"Face"]=identities[i];
            obj[prefix+"Font"]=fonts[i];obj[prefix+"Size"]=sizes[i]->value();obj[prefix+"Ink"]=inks[i]->currentIndex();
        }
        if(!logo.currentIndex()&&symbolIndex>=0)obj["symbol"]=symbolIndex;
        auto next=kits;next[key]=obj;
        if(!settings_.set_preference("studio.brandkits",QJsonDocument(next).toJson(QJsonDocument::Compact).toStdString())){
            status.setText("Could not save this kit.");return;
        }
        kits=next;if(picker.findText(key)<0)picker.addItem(key);
        picker.setCurrentText(key);status.setText("Kit saved on this computer.");
    });
    auto* exchange=new QHBoxLayout;
    auto* share=new QPushButton("Export saved kit…");
    auto* importKit=new QPushButton("Import kit…");
    exchange->addWidget(share);exchange->addWidget(importKit);layout.addLayout(exchange);
    share->setToolTip("Includes palette, styles, symbol and linked logo. Font files are not distributed.");
    connect(share,&QPushButton::clicked,&d,[&]{
        auto key=picker.currentText();
        if(!kits.contains(key)){status.setText("Save the kit before exporting.");return;}
        auto obj=kits[key].toObject();
        auto filename=obj.take("logo").toString();
        if(!filename.isEmpty()){
            if(assets_->findData(filename)<0){status.setText("Relink the missing logo.");return;}
            QFile image(QString::fromStdU16String((library_path_/filename.toStdU16String()).u16string()));
            if(!image.open(QIODevice::ReadOnly)||image.size()>16*1024*1024){status.setText("Cannot read logo. Limit 16 MiB.");return;}
            obj["logoData"]=QString::fromLatin1(image.readAll().toBase64());
        }
        for(QString role:{"heading","body"}){
            auto path=obj[role+"Font"].toString();
            auto face=obj[role+"Face"].toObject();
            if(face.isEmpty())face=face_identity(path);
            if(!face.isEmpty())obj[role+"Face"]=face;
            obj[role+"Font"]=obj.take(role+"Requested").toString(QFileInfo(path).fileName());
        }
        obj["version"]=1;obj["name"]=key;
        auto path=choose_output(&d,"Export kit with logo and style settings","Brand.ogkit","ogkit");
        if(path.isEmpty())return;
        QSaveFile output(path);
        auto data=QJsonDocument(obj).toJson();
        status.setText(output.open(QIODevice::WriteOnly)&&output.write(data)==data.size()&&output.commit()
            ?"Kit exported. Fonts remain on this computer.":"Could not save kit.");
    });
    connect(importKit,&QPushButton::clicked,&d,[&]{
        auto path=QFileDialog::getOpenFileName(&d,"Import brand kit",{},"Omega kit (*.ogkit)");
        if(path.isEmpty())return;
        QFile input(path);
        status.setText("Invalid kit. Check the file and its logo.");
        if(!input.open(QIODevice::ReadOnly)||input.size()>24*1024*1024)return;
        auto src=QJsonDocument::fromJson(input.readAll()).object();
        auto key=src["name"].toString().trimmed().left(50);
        if(src["version"].toInt()!=1||key.isEmpty()||key.startsWith("Starter  /  ")||picker.findText(key)>=0){
            status.setText("Check the kit name and version. Existing kits cannot be replaced by import.");return;
        }
        auto colours=src["colors"].toArray();
        if(colours.size()!=6)return;
        for(auto c:colours)if(!QColor(c.toString()).isValid())return;
        QJsonObject obj{{"colors",colours},{"symbol",src["symbol"].toInt(-1)}};
        QStringList missingFonts;
        auto roots=QStandardPaths::standardLocations(QStandardPaths::FontsLocation);
#ifdef Q_OS_WIN
        roots<<qEnvironmentVariable("WINDIR")+"/Fonts"
             <<qEnvironmentVariable("LOCALAPPDATA")+"/Microsoft/Windows/Fonts";
#elif defined(Q_OS_MACOS)
        roots<<"/System/Library/Fonts"<<"/Library/Fonts";
#else
        roots<<"/usr/share/fonts"<<"/usr/local/share/fonts"<<QDir::homePath()+"/.fonts";
#endif
        roots.removeDuplicates();
        QMultiHash<QString,QString> installed;
        for(const auto& dir:roots){
            if(dir.isEmpty())continue;
            QDirIterator it(dir,QDir::Files|QDir::Readable,QDirIterator::Subdirectories);
            while(it.hasNext()){
                const auto path=it.next();
                const auto key=it.fileName().toCaseFolded();
                if((key.endsWith(".ttf")||key.endsWith(".otf"))&&!installed.contains(key,path))installed.insert(key,path);
            }
        }
        for(QString role:{"heading","body"}){
            const auto basename=src[role+"Font"].toString().replace('\\','/').section('/',-1);
            const auto identity=src[role+"Face"].toObject();
            auto candidates=installed.values(basename.toCaseFolded());
            if(!identity.isEmpty()){
                candidates.removeIf([&](const QString& path){return face_identity(path)!=identity;});
                if(candidates.isEmpty()&&!identity["family"].toString().isEmpty()){
                    for(const auto& path:installed)if(face_identity(path)==identity)candidates<<path;
                }
            }
            auto resolved=candidates.size()==1?candidates.front():QString{};
            obj[role+"Requested"]=basename;
            obj[role+"Face"]=identity;
            if(resolved.isEmpty()){
                missingFonts<<role+" · "+basename.left(60);
                resolved=basename;
            }
            obj[role+"Font"]=resolved;
            obj[role+"Size"]=std::clamp(src[role+"Size"].toDouble(24),1.,4096.);
            obj[role+"Ink"]=std::clamp(src[role+"Ink"].toInt(),0,5);
        }
        if(src.contains("logoData")){
            QTemporaryDir tmp;
            if(!tmp.isValid())return;
            auto bytes=QByteArray::fromBase64(src["logoData"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
            QFile logoFile(tmp.filePath("logo.ogd"));
            if(bytes.isEmpty()||!logoFile.open(QIODevice::WriteOnly)||logoFile.write(bytes)!=bytes.size())return;
            logoFile.close();
            auto asset=formats::load_ogd(logoFile.fileName().toStdU16String());
            if(!asset||!asset.value().validate_invariants()||asset.value().root_layer_ids.size()!=1||asset.value().layers.size()!=1)return;
            auto filename=QString::fromStdString(uuid_to_string(generate_uuid_v4()))+"_Imported logo.ogd";
            if(!formats::save_ogd(asset.value(),library_path_/filename.toStdU16String()))return;
            obj["logo"]=filename;
            refresh_assets();logo.addItem("Imported logo",filename);
        }
        auto next=kits;next[key]=obj;
        if(!settings_.set_preference("studio.brandkits",QJsonDocument(next).toJson(QJsonDocument::Compact).toStdString()))return;
        kits=next;picker.addItem(key);picker.setCurrentText(key);
        status.setTextFormat(Qt::PlainText);
        status.setText(missingFonts.isEmpty()?"Imported kit.":"Missing "+missingFonts.join(", ")+". Choose local fonts to remap. Export preserves unresolved names.");
        status.setWordWrap(true);
    });
    connect(&use,&QPushButton::clicked,&d,[&]{
        palette->setItemData(4,colors);palette->setCurrentIndex(4);emit palette->currentIndexChanged(4);
        choose_ink(QColor(colors.front()));d.accept();
    });
    connect(&place,&QPushButton::clicked,&d,[&]{
        if(!logo.currentIndex()&&symbolIndex>=0){
            int i=symbolIndex;
            auto symbol=library_art(168+(i%12)*400+(i*37)%400,QColor(colors[0]),true);
            double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),s=std::min(w,h)/400;
            symbol.common.transform=Transform2d::scale(s,s).compose(Transform2d::translate(w/2-50*s,h/2-50*s));
            insert_layer(std::move(symbol));d.accept();return;
        }
        if(!logo.currentIndex()){status.setText("Choose a saved logo first.");return;}
        assets_->setCurrentIndex(assets_->findData(logo.currentData()));load_asset();d.accept();
    });
    for(int i=0;i<2;++i)connect(i?&body:&head,&QPushButton::clicked,&d,[&,i]{
        auto id=canvas_->selected_layer();
        if(!id||!doc_.find_layer(*id)||doc_.layers.at(*id).common.kind!=doc::LayerKind::Text||canvas_->objects().size()!=1){
            status.setText("Select one text layer before applying this style.");return;
        }
        if(!QFileInfo(fonts[i]).isAbsolute()||!QFileInfo(fonts[i]).isFile()){status.setText("Choose an installed font file first.");return;}
        edit_layer(*id,[&](auto& layer){
            layer.text.font_path=fonts[i].toStdString();layer.text.font_size_px=sizes[i]->value();
            layer.text.fill_color=paint(QColor(colors[inks[i]->currentIndex()]));
        },"Apply brand style");d.accept();
    });
    populate();d.exec();
}
}

namespace omega::ui {
bool MainWindow::suite_tests(){
    const auto dir=qEnvironmentVariable("OMEGA_SUITE_SAMPLES");
    if(!library_test(dir.isEmpty()||qEnvironmentVariableIsSet("OMEGA_SKIP_SVG_SAMPLES")?QString():dir+"/vectors"))return false;
    auto original=doc_.snapshot();
    auto selection=canvas_->selected_layer();
    auto rev=saved_revision_;
    auto capture=[&](QDialog* d,QString name){
        if(dir.isEmpty())return;
        auto file=dir+"/"+name+".png";
        if(!QFileInfo::exists(file))d->grab().save(file);
    };
    auto modal=[](){return qobject_cast<QDialog*>(QApplication::activeModalWidget());};
    bool ok=false;
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            capture(d,"Library");
            auto* list=d->findChild<QListWidget*>();
            ok=list&&list->count()==48;
            auto* search=d->findChild<QLineEdit*>();
            search->setText("manipur lake");
            ok=ok&&list->count()==1&&list->item(0)->text().startsWith("Loktak");
            search->setText("शादी");
            ok=ok&&list->count()==2;
            search->setText("Camera");
            ok=ok&&list->count()==2;
            search->setText("camera lens");
            ok=ok&&list->count()==1&&list->item(0)->text()=="Camera 01";
            search->setText("camera icon");
            ok=ok&&list->count()==1;
            d->accept();
        }
    });
    asset_browser();
    if(!ok||doc_.layers.size()!=original.layers.size()+1||!canvas_->selected_layer())return false;
    auto camera=*canvas_->selected_layer();
    auto oldCount=doc_.layers.at(camera).vector.paths.front().segments.size();
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            for(auto* b:d->findChildren<QPushButton*>())if(b->text()=="Split at 50%")b->click();
            capture(d,"Bezier");d->accept();
        }
    });
    bezier_lab();
    if(doc_.layers.at(camera).vector.paths.front().segments.size()!=oldCount+1||!undo_.undo(doc_))return false;
    canvas_->set_selected_layer(camera);
    for(int op=0;op<10;++op){
        auto l=library_art(0,Qt::red,false);
        if(!modify_paths(l,op,1,Qt::blue)||l.vector.paths.empty())return false;
    }
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            d->findChild<QComboBox*>()->setCurrentIndex(2);
            capture(d,"Paths");d->accept();
        }
    });
    vector_lab();
    if(!doc_.layers.at(camera).vector.paths.front().fill||!undo_.undo(doc_)||
        !doc_.layers.at(camera).vector.paths.front().stroke||!undo_.undo(doc_))return false;
    canvas_->set_selected_layer(selection);
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            auto* presets=d->findChild<QComboBox*>();
            ok=presets&&presets->count()==200;
            if(ok)presets->setCurrentIndex(129);
            capture(d,"Pairings");d->accept();
        }
    });
    type_pairs();
    if(!ok||doc_.layers.size()!=original.layers.size()+3||!undo_.undo(doc_)||doc_.layers.size()!=original.layers.size())return false;
    canvas_->set_selected_layer(selection);
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            d->findChild<QLineEdit*>("kitName")->setText("Lake Studio");
            d->findChild<QPushButton*>("saveKit")->click();
            capture(d,"Brand");d->reject();
        }
    });
    brand_kits();
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            auto* picker=d->findChild<QComboBox*>("kits");
            picker->setCurrentText("Lake Studio");
            ok=picker->currentText()=="Lake Studio";
            d->findChild<QPushButton*>("applyHeading")->click();
            if(d->isVisible())d->reject();
        }
    });
    brand_kits();
    if(!ok||doc_.layers.at(*selection).text.font_size_px!=72||!undo_.undo(doc_))return false;
    doc::Layer photo;photo.common.kind=doc::LayerKind::Raster;
    photo.raster.tiles.fill_rect(0,0,120,80,{255,255,255,255});
    photo.raster.tiles.fill_rect(36,10,48,60,{31,60,111,255});
    photo.raster.tiles.fill_rect(45,30,30,20,{255,255,255,255});
    auto uid=photo.common.id;insert_layer(std::move(photo));
    QTimer::singleShot(0,this,[&]{
        if(auto* d=modal()){
            d->findChild<QComboBox*>()->setCurrentIndex(2);capture(d,"Image");d->accept();
        }
    });
    image_lab();
    auto& mask=doc_.layers.at(uid).raster_mask;
    if(!mask||mask->alpha_tiles.get_pixel(0,0).a||!mask->alpha_tiles.get_pixel(50,40).a||
        !undo_.undo(doc_)||doc_.layers.at(uid).raster_mask)return false;
    // These photo edits must survive undo without rewriting a source tile.
    const auto sourceTile=doc_.layers.at(uid).raster.tiles.get_tile({0,0});
    QTimer::singleShot(0,this,[&]{
        if(auto* dialog=modal()){
            if(auto* ev=dialog->findChild<QDoubleSpinBox*>("Exposure")){
                ev->setValue(.5);
                auto press=[&](QString label){
                    for(auto* b:dialog->findChildren<QPushButton*>())if(b->text()==label)b->click();
                };
                press("Copy settings");ev->setValue(-1);press("Paste settings");
                press("Duplicate");ev->setValue(-1);
                dialog->findChild<QComboBox*>("filterShape")->setCurrentIndex(1);
                dialog->findChild<QSpinBox*>("Feather %")->setValue(42);
                dialog->findChild<QTabWidget*>()->setCurrentIndex(3);
                press("+ Brush");
                dialog->findChild<QComboBox*>("regionOperation")->setCurrentIndex(1);
                auto* view=static_cast<PhotoView*>(dialog->findChild<QLabel*>("filterView"));
                view->pointer({.2,.5},true);
                view->pointer({.8,.5},false);
                view->pointer({.5,.7},true);
                press("Move up");
                press("Delete");
                dialog->findChild<QComboBox*>("filterRegions")->setCurrentIndex(0);
                QTimer::singleShot(0,dialog,[]{
                    if(auto* input=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
                        input->setTextValue("ঊষা • ꯅꯣꯡ • रंग");input->accept();
                    }
                });
                dialog->findChild<QPushButton*>("saveLook")->click();

                press("Earlier");press("Later");
                press("Add");press("Remove");
                capture(dialog,"LiveColour");
            }
            dialog->accept();
        }
    });
    photo_lab();
    auto filters=current_stack(doc_.layers.at(uid));
    if(filters.items.size()!=2||filters.items[0].grade.exposure_ev!=.5||
       filters.items[1].grade.exposure_ev!=-1||filters.items[1].mask.shape!=1||
       filters.items.front().mask.shape||filters.items[1].mask.soft!=42||
       filters.items[1].mask.additional.size()!=1||filters.items[1].mask.additional[0].stroke.size()!=2||
       filters.items[1].mask.additional[0].operation!=1||
       sourceTile!=doc_.layers.at(uid).raster.tiles.get_tile({0,0})||
       !undo_.undo(doc_)||doc_.layers.at(uid).common.extra_metadata.find(PhotoRecipe::key))return false;
    bool recalled=false;
    QTimer::singleShot(0,this,[&]{
        if(auto* dialog=modal()){
            auto* presets=dialog->findChild<QComboBox*>("photoLooks");
            int i=presets->findData(QString("ঊষা • ꯅꯣꯡ • रंग"));
            if(i>0){
                presets->setCurrentIndex(i);presets->activated(i);
                auto* exposure=dialog->findChild<QDoubleSpinBox*>("Exposure");
                recalled=exposure->value()==.5;
                for(auto* b:dialog->findChildren<QPushButton*>())if(b->text()=="Later")b->click();
                recalled=recalled&&exposure->value()==.5;
                for(auto* box:dialog->findChildren<QComboBox*>())if(box->accessibleName()=="Filter order"){
                    recalled=recalled&&box->count()==2;
                    box->setCurrentIndex(0);
                    recalled=recalled&&dialog->findChild<QComboBox*>("filterRegions")->count()==2&&exposure->value()==-1&&
                        dialog->findChild<QComboBox*>("filterShape")->currentIndex()==1;
                }
            }
            dialog->reject();
        }
    });
    photo_lab();
    if(!recalled||doc_.layers.at(uid).common.extra_metadata.find(PhotoRecipe::key))return false;
    QTimer::singleShot(0,this,[&]{
        auto* dialog=modal();if(!dialog)return;
        auto* source=dialog->findChild<QComboBox*>("maskSource");
        source->setCurrentIndex(5);
        auto* view=dynamic_cast<PhotoDialog*>(dialog);
        if(!view){dialog->reject();return;}
        QPoint origin;
        auto bounds=source_pixels(doc_.layers.at(uid),origin).size();
        auto sample=[&](double x,double y){view->view.pointer({x/bounds.width(),y/bounds.height()},true);};
        sample(42,18);sample(10,10);
        QMetaObject::invokeMethod(&view->debounce,"timeout",Qt::DirectConnection);
        capture(dialog,"LearnedMask");dialog->accept();
    });
    mask_lab();
    const auto& classified=doc_.layers.at(uid);
    if(!classified.raster_mask||classified.raster_mask->alpha_tiles.get_pixel(42,18).a!=255||
       classified.raster_mask->alpha_tiles.get_pixel(10,10).a||
       classified.raster_mask->alpha_tiles.get_pixel(60,40).a||
       sourceTile!=classified.raster.tiles.get_tile({0,0})||!undo_.undo(doc_))return false;
    QTimer::singleShot(0,this,[&]{
        if(auto* dialog=modal()){
            if(auto* source=dialog->findChild<QComboBox*>("maskSource"))source->setCurrentIndex(1);
            dialog->accept();
        }
    });
    mask_lab();
    const auto& masked=doc_.layers.at(uid);
    if(!masked.raster_mask||masked.raster_mask->alpha_tiles.get_pixel(50,40).a||
       masked.raster_mask->alpha_tiles.get_pixel(40,20).a!=255||
       sourceTile!=masked.raster.tiles.get_tile({0,0})||!undo_.undo(doc_))return false;
    {
        QImage dots(19,11,QImage::Format_Grayscale8);dots.fill(0);
        dots.scanLine(4)[6]=255;
        auto spread=shift_edge(dots,2);
        if(spread.constScanLine(6)[8]!=255||spread.constScanLine(7)[8]!=0||
            shift_edge(spread,-2)!=dots)return false;
        auto tiles=write_mask(spread,{-9,-7});
        if(read_mask(tiles,spread.size(),{-9,-7})!=spread)return false;
        QImage split(20,10,QImage::Format_RGBA8888);split.fill(Qt::white);
        for(int y=0;y<10;++y)for(int x=10;x<20;++x)split.setPixelColor(x,y,Qt::blue);
        split.setPixelColor(8,5,Qt::black);
        auto mask=border_mask(split,0,true);
        if(mask.isNull()||mask.constScanLine(5)[3]||mask.constScanLine(5)[15]||!mask.constScanLine(5)[8])return false;
        MaskPlan plan;plan.source=2;plan.tolerance=0;plan.soft=0;plan.sample=Qt::red;
        QImage colors(19,11,QImage::Format_RGBA8888);colors.fill(Qt::blue);
        colors.setPixelColor(6,4,Qt::red);
        if(plan.make(colors,{},1)!=dots)return false;
        plan.combine=2;
        auto difference=plan.make(colors,spread,1);
        if(difference.constScanLine(4)[6]||difference.constScanLine(6)[8]!=255)return false;
        plan.combine=3;
        if(plan.make(colors,spread,1)!=dots)return false;
        plan.combine=1;
        if(plan.make(colors,spread,1)!=spread)return false;
    }
    QImage testMask(6,4,QImage::Format_Grayscale8);
    testMask.fill(0);
    testMask.scanLine(0)[0]=testMask.scanLine(3)[4]=testMask.scanLine(3)[5]=255;
    auto isolated=dominant_subject(testMask);
    if(isolated.isNull()||isolated.constScanLine(0)[0]||!isolated.constScanLine(3)[4])return false;
    const auto previousCount=doc_.layers.size();
    const auto previousPixel=doc_.layers.at(uid).raster.tiles.get_pixel(50,30);
    edit_layer(uid,[](auto& l){l.raster.tiles.set_pixel(50,30,{2,4,6,255});},"Test original",true);
    if(doc_.layers.size()!=previousCount+1||doc_.layers.at(uid).raster.tiles.get_pixel(50,30).r!=2||
       doc_.layers.at(doc_.root_layer_ids.back()).common.visible||!undo_.undo(doc_)||
       doc_.layers.size()!=previousCount||doc_.layers.at(uid).raster.tiles.get_pixel(50,30)!=previousPixel)return false;
    QImage edge(7,3,QImage::Format_Grayscale8);edge.fill(0);
    for(int y=0;y<3;++y)for(int x=3;x<7;++x)edge.scanLine(y)[x]=255;
    if(refine(edge,1,false).constScanLine(1)[2]!=85||refine(edge,1,true).constScanLine(1)[2]!=170)return false;
    QImage partial(2,1,QImage::Format_RGBA8888);partial.fill(QColor(104,118,211,96));
    if(grade(partial,149,1).pixelColor(0,0).alpha()!=96||grade(partial,0,0)!=partial)return false;
    if(local_tone(partial,7,1,256).pixelColor(1,0).alpha()!=96||local_tone(partial,6,0,1)!=partial)return false;
    QImage shadow(4,1,QImage::Format_RGBA8888);shadow.fill(QColor(48,48,48));
    shadow.setPixelColor(0,0,Qt::black);shadow.setPixelColor(3,0,Qt::white);
    auto lifted=local_tone(shadow,7,1,1);
    if(lifted.pixelColor(0,0)!=Qt::black||lifted.pixelColor(3,0)!=Qt::white||lifted.pixelColor(1,0).red()<=48)return false;
    QImage hard(128,1,QImage::Format_RGBA8888);
    for(int x=0;x<128;++x)hard.setPixelColor(x,0,x<64?QColor(40,40,40):QColor(220,220,220));
    auto safe=local_tone(hard,6,1,18);
    for(int x=0;x<128;++x)if(std::abs(safe.pixelColor(x,0).red()-hard.pixelColor(x,0).red())>1)return false;
    QImage noisy(9,9,QImage::Format_RGBA8888);
    noisy.fill(QColor(120,120,120));noisy.setPixelColor(4,4,QColor(140,140,140));
    if(local_tone(noisy,6,1,3).pixelColor(4,4).red()<=140)return false;
    if(enhance(noisy,3,1).pixelColor(4,4).red()>=140||enhance(noisy,4,1).pixelColor(4,4).red()<=140)return false;
    QImage image(100,1,QImage::Format_RGBA8888);
    for(int i=0;i<100;++i)image.setPixelColor(i,0,QColor(70+i,80+i,90+i));
    for(int op:{0,1})if(enhance(image,op,1).pixelColor(99,0).red()<230)return false;
    doc_=std::move(original);undo_.reset(doc_.id);saved_revision_=rev;
    canvas_->set_selected_layer(selection);refresh_panels();
    return true;
}
}
