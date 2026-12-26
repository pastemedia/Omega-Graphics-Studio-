// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_art.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/render/qpainter_backend.hpp"

#include <QPainter>
#include <cmath>
#include <random>

namespace omega::ui {
namespace {
doc::ColorRgba ink(unsigned rgb) {
    return {float((rgb >> 16) & 255) / 255, float((rgb >> 8) & 255) / 255,
            float(rgb & 255) / 255, 1};
}

struct Artwork {
    doc::Document page;
    doc::Layer& layer(const char* title, doc::LayerKind kind = doc::LayerKind::Vector) {
        doc::Layer l;
        l.common.name = title;
        l.common.kind = kind;
        const auto id = l.common.id;
        page.root_layer_ids.push_back(id);
        return page.layers.emplace(id, std::move(l)).first->second;
    }
    void shape(doc::VectorPath path, unsigned color) {
        path.fill = doc::FillStyle{ink(color), doc::FillRule::NonZero};
        path.stroke.reset();
        page.layers.at(page.root_layer_ids.back()).vector.paths.push_back(std::move(path));
    }
    void box(double x,double y,double w,double h,unsigned color) {
        shape(tools::make_rectangle({x,y,w,h}), color);
    }
    void oval(double x,double y,double w,double h,unsigned color) {
        shape(tools::make_ellipse({x-w/2,y-h/2,w,h}), color);
    }
    void type(const char* label,double x,double y,double size,unsigned color) {
        auto& t = layer(label, doc::LayerKind::Text).text;
        t.text_utf8 = label;
        t.font_path = typo::TextShaper::find_default_system_font();
        t.font_size_px = size;
        t.origin_x = x;
        t.origin_y = y;
        t.fill_color = ink(color);
    }
};

void lake(Artwork& a) {
    constexpr unsigned paper = 0xffedc9, dark = 0x102f37, red = 0xf15b38;
    a.layer("Rice paper");
    a.box(0,0,1440,1080,paper);
    a.layer("Evening sun");
    a.oval(1010,393,486,486,red);
    for (int i=0; i<8; ++i) a.box(760,407+i*21,500,2+i,paper);
    std::mt19937 rng(719);
    auto rand01 = [&] { return double(rng()%10000) / 10000.; };
    constexpr unsigned hills[]{0xe9ad72,0xd98256,0x718e7b,0x336b66,0x154952};
    for (int k=0;k<5;++k) {
        a.layer(("Ridge 0"+std::to_string(k+1)).c_str());
        doc::VectorPath p;
        p.move_to(62,700);
        for(int i=0;i<=658;++i) {
            double x=62+2*i;
            double y=423+k*47 + (88-12*k)*std::sin(x/172.+k*1.45)
                     + 22*std::sin(x/56.+k*2.) + 9*std::sin(x/17.+k)
                     + 3*std::sin(x/4.) + rand01()*7;
            p.line_to(x,std::min(680.,y));
        }
        p.line_to(1378,700);
        p.close();
        a.shape(std::move(p),hills[k]);
    }
    a.layer("Water and light");
    a.box(62,682,1316,300,0x78b4a5);
    for (int i=0;i<195;++i) {
        double x=75+rand01()*1160, y=684+rand01()*288;
        a.box(x,y,rand01()*134+2,rand01()*3+1,i%3 ? 0xa8cfaf : 0x54998e);
    }
    for (int i=0;i<54;++i)
        a.box(950+rand01()*107,684+i*5,rand01()*123+3,1+rand01()*4,i%3 ? paper : 0xffac67);
    a.layer("Floating gardens");
    for (int i=0;i<13;++i) {
        double x=120+rand01()*635, y=713+i*21;
        double w=std::min(2*(x-65),100+rand01()*221);
        a.oval(x,y,w,15+i*2,dark);
        a.oval(x,y-4,w*0.97,11+i*2,0x306658);
        a.oval(x,y-8,w*0.87,8+i,0xb0b953);
    }
    a.layer("Fisher and canoe");
    doc::VectorPath boat;
    boat.move_to(875,807); boat.cubic_to(920,822,1040,822,1084,802);
    boat.line_to(1058,826); boat.line_to(904,826); boat.close();
    a.shape(boat,dark);
    a.oval(980,776,25,61,dark);
    a.oval(978,744,16,20,dark);
    a.oval(978,739,36,7,dark);
    a.oval(978,736,21,10,dark);
    doc::VectorPath pole;
    pole.move_to(962,750); pole.line_to(966,750); pole.line_to(1046,857);
    pole.line_to(1042,857); pole.close(); a.shape(pole,dark);
    a.layer("Migrating birds");
    for (int i=0;i<9;++i) {
        double x=661+i*41, y=275-std::sin(i*0.55)*50+rand01()*27, s=12+rand01()*12;
        doc::VectorPath p;
        p.move_to(x-s,y-5); p.cubic_to(x-s/2,y-6,x-3,y-3,x,y);
        p.cubic_to(x+4,y-7,x+s/2,y-8,x+s,y-9);
        p.cubic_to(x+s/2,y-5,x+4,y-1,x,y+6);
        p.close(); a.shape(p,dark);
    }
    a.type("M A N I P U R     /     I N D I A",64,89,23,dark);
    a.type("LOKTAK",55,242,146,dark);
    a.type("24°33′ N     93°47′ E",64,1037,23,dark);
    a.type("LAKE SERIES     /     01",1100,1037,23,dark);
}

void rhythm(Artwork& a) {
    constexpr unsigned night=0x211841, lime=0xdfff59, violet=0x9276ff, peach=0xff9379;
    a.layer("Midnight"); a.box(0,0,1440,1080,night);
    for (int i=0;i<3;++i) {
        a.layer(("Wave 0"+std::to_string(i+1)).c_str());
        for (int j=0;j<17;++j) {
            const double w=725-j*43;
            a.oval(377+i*344,562,w,w,j%2 ? night : (i==0 ? violet : i==1 ? peach : lime));
        }
    }
    a.type("FREQUENCY",55,146,128,lime);
    a.type("NIGHT SESSIONS",65,1017,50,peach);
    a.type("VOL.   03",1166,1017,48,lime);
}
} // namespace

doc::Document folio_master() {
    Artwork art{doc::Document::create_from_physical("Folio master",
        {1440,1080,PhysicalUnit::Pixels},144,144)};
    art.layer("Folio panel");
    art.box(1040,57,340,64,0x102535);
    art.box(1040,57,9,64,0xff683d);
    art.type("OMEGA     /     {page}   OF   {pages}",1064,97,23,0xfff4df);
    return std::move(art.page);
}

doc::Document studio_art(int index) {
    Artwork art{doc::Document::create_from_physical(index ? "Frequency" : "Loktak",
        {1440,1080,PhysicalUnit::Pixels}, 144,144)};
    if (index) rhythm(art); else lake(art);
    return std::move(art.page);
}

QPixmap artwork_preview(const doc::Document& doc, int width) {
    const double aspect=double(doc.pixel_dimensions.height)/double(doc.pixel_dimensions.width);
    const int height=std::clamp(int(std::lround(std::min(2.,aspect)*width)),1,width*2);
    render::RenderSurface pixels(width,height);
    render::QPainterRenderBackend backend;
    compositor::TiledCompositor comp;
    typo::TextShaper shaper;
    render::ViewportRenderRequest req;
    req.zoom_factor = std::min(width / double(doc.pixel_dimensions.width),
                               height / double(doc.pixel_dimensions.height));
    req.doc_to_device = Transform2d::scale(req.zoom_factor,req.zoom_factor);
    if (!comp.render(doc,req,backend,pixels,shaper)) return {};
    return QPixmap::fromImage(QImage(pixels.rgba8.data(),pixels.width,pixels.height,
                                    QImage::Format_RGBA8888_Premultiplied));
}
} // namespace omega::ui

namespace omega::ui {
doc::Document catalogue_art(int index,int palette,int variant){
    struct Design{const char* name;int width,height;const char* title;const char* caption;const char* detail;};
    static constexpr Design designs[]{
        {"Poster",1200,1800,"Orbit","LIVE AT THE HALL","SATURDAY   /   19:00"},
        {"Social",1080,1080,"Pause","A DAILY PRACTICE","BREATHE IN    +    BREATHE OUT"},
        {"Magazine",1500,2000,"Field","ART AND ECOLOGY","THE ISLAND ISSUE     /     08"},
        {"Book",1500,2250,"Dawn","A NOVEL","K. DEVI"},
        {"Invitation",1500,2100,"A + R","JOIN US IN IMPHAL","15 OCTOBER    /    16:00"},
        {"Business card",1050,600,"Aster","DESIGN OFFICE","HELLO@ASTER.EXAMPLE"},
        {"Label",900,1200,"Vale","SINGLE ORIGIN TEA","BLACK TEA     /     100 g"},
        {"Flyer",1240,1754,"Open","STUDIO WORKSHOP","PRINTMAKING    /    FREE ENTRY"},
        {"Postcard",1800,1200,"Hills","FROM MANIPUR","NORTHEAST INDIA     /     01"},
        {"Banner",1920,720,"Forma","ANNUAL EXHIBITION","GALLERY 03     /     10 AM – 5 PM"}
    };
    static constexpr unsigned colors[][4]={
        {0xf6eddd,0x142f32,0xf65c36,0x71b9a0},{0x191836,0xfcf2de,0xcfef54,0x9581fb},
        {0xffcdb5,0x462044,0xb63152,0xfff4d4},{0x173b64,0xfdf1dc,0xffac54,0x72c8df},
        {0xf1f4db,0x243e27,0x538152,0xe3b83c},{0x17191b,0xffffff,0xededed,0x63666b},
        {0x8b2026,0xffefd1,0xff9b64,0xe46951},{0xffda4b,0x1b2538,0x19619b,0xf35439},
        {0xe2daf7,0x362551,0x684ed7,0xfe8271},{0x132f32,0xf5faf4,0x9dd9bc,0x367574}};
    const auto& d=designs[index];
    const auto& [paper,dark,hot,cool]=colors[palette];
    double w=d.width,h=d.height,u=std::min(w,h);
    Artwork a{doc::Document::create_from_physical(d.name,{w,h,PhysicalUnit::Pixels},300,300)};
    a.layer("Paper"); a.box(0,0,w,h,paper);
    bool wide=w>h;
    double cx=wide?w-.48*u:w*.5,cy=wide?h*.5:h*.61,r=wide?.39*u:std::min(.4*u,.22*h);
    a.layer("Geometric study");
    for(int j=0;j<12;++j){
        double t=j/12.,s=2*r*(1-t);
        auto c=j%2?paper:(j<6?hot:cool);
        switch(variant){
        case 0:a.oval(cx,cy+t*r*.58,s,s,c);break;
        case 1:a.box(cx-r+t*2*r,cy-r*std::sin(t*3.14),r*.125,2*r*std::sin(t*3.14),j<6?hot:cool);break;
        case 2:a.oval(cx-r*.75+(j%4)*r*.5,cy-r*.5+(j/4)*r*.5,r*.49,r*.49,(j+j/4)%2?hot:cool);break;
        case 3:a.box(cx-s/2,cy+r-s,s,s,c);break;
        case 4:a.oval(cx+std::cos(t*6.283)*r*.54,cy+std::sin(t*6.283)*r*.54,r*.88,r*.88,j%2?hot:cool);break;
        case 5:{
            double x=cx-r+(j%4)*r*.5,y=cy-r*.75+(j/4)*r*.5;
            a.box(x,y,r*.48,r*.48,(j+j/4)%2?hot:cool);
            a.oval(x+r*.24,y+r*.24,r*.35,r*.35,paper);
            break;
        }
        case 6:{
            double x=cx-r+j*r/6;
            a.box(x,cy-r*.6,r*.15,r*1.2,j%2?cool:hot);
            a.oval(x+r*.075,cy-r*.6,r*.15,r*.15,j%2?cool:hot);
            a.oval(x+r*.075,cy+r*.6,r*.12,r*.12,paper);
            break;
        }
        case 7:{
            double y=cy-r+j*r/6;
            doc::VectorPath p;p.move_to(cx-r,y);
            p.cubic_to(cx-r*.4,y+r*.45,cx+r*.4,y-r*.45,cx+r,y);
            p.line_to(cx+r,y+r*.12);
            p.cubic_to(cx+r*.4,y-r*.33,cx-r*.4,y+r*.57,cx-r,y+r*.12);
            p.close();a.shape(std::move(p),j<6?hot:cool);break;
        }
        case 8:{
            double angle=t*6.283,x=cx+r*.65*std::cos(angle),y=cy+r*.65*std::sin(angle);
            a.shape(tools::make_regular_polygon({x,y},r*.22,6),j%2?hot:cool);
            if(j==11)a.shape(tools::make_regular_polygon({cx,cy},r*.37,6),dark);
            break;
        }
        default:{
            double y=cy-r*.86+j*r*.147;
            a.box(cx-r*(.5+.46*std::sin(t*3.14)),y,r*(1+.92*std::sin(t*3.14)),r*.121,j<6?cool:hot);
            break;
        }
        }
    }
    a.layer("Rule");a.box(.065*u,.108*u,wide?w-u*1.05:w-.13*u,.003*u,dark);
    a.type(d.caption,.065*u,.082*u,.031*u,dark);
    a.type(d.title,.052*u,wide?.54*u:.315*u,std::min(.21*u,(wide?w-u*1.04:w*.9)/3.5),dark);
    a.type(d.detail,.065*u,h-.06*u,.029*u,dark);
    return std::move(a.page);
}
}
