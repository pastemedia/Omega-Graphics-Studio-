// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_art.hpp"
#include <cmath>
#include "omega/tools/vector_shapes.hpp"
#include "omega/typography/text_shaper.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/render/qpainter_backend.hpp"

#include <QPainter>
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
    if(index>=29&&index<38){
        const int set=(index-29)/3,format=(index-29)%3;
        const int h=format==0?1620:format==1?1080:1920;
        const char* names[]={"Echo Field","Seed Swap","Moonrise"};
        const char* formats[]={" poster"," square"," story"};
        const char* event[]={"LIVE ELECTRONICS","GARDEN EXCHANGE","OUTDOOR CINEMA"};
        const char* info[]={"FRI    20:00    /    STUDIO 04","SUN    09:00    /    EAST PARK","SAT    19:30    /    RIVER LAWN"};
        const unsigned papers[]={0x201547,0xf5eacb,0x122840};
        const unsigned inks[]={0xffebea,0x164336,0xfde7bd};
        const unsigned accents[]={0xff6757,0xe74c2c,0xf9ac5e};
        const auto paper=papers[set],ink=inks[set],accent=accents[set];
        Artwork a{doc::Document::create_from_physical(std::string(names[set])+formats[format],
            {1080,double(h),PhysicalUnit::Pixels},format?144:300,format?144:300)};
        const bool compact=format==1;
        const double inset=format==2?220:compact?78:108;
        const double y=h*.55,scale=compact?.61:1.;
        a.layer("Background");a.box(0,0,1080,h,paper);
        a.layer("Rules");a.box(76,inset+38,928,3,ink);a.box(76,h-inset-76,928,3,ink);
        if(set==0){
            a.layer("Oscillators");
            for(int i=0;i<37;++i){
                const auto x=90+i*25;
                const double wave=scale*(65+250*std::pow(std::sin(.179*i),2));
                a.box(x-8,y-wave,16,2*wave,accent);
                a.oval(x,y+wave*std::sin(.48*i),16,16,ink);
            }
            a.layer("Sync pulse");
            for(int j=0;j<4;++j)a.box(75,y-50+j*26,930,4,ink);
        }else if(set==1){
            a.layer("Seed pods");
            for(int j=0;j<3;++j){
                const double x=248+292*j;
                a.box(x-6,y-160*scale,12,456*scale,ink);
                for(int i=0;i<3;++i){
                    const double side=(i+j)%2?1:-1;
                    a.oval(x+side*63,y+(15+i*93)*scale,128,86*scale,ink);
                }
                for(int k=0;k<8;++k){
                    double angle=k*.78539816339;
                    a.oval(x+std::cos(angle)*79,y+(-170+std::sin(angle)*79)*scale,
                        94,94*scale,j==1?0xf2ab28:accent);
                }
                a.oval(x,y-170*scale,102,102*scale,ink);
                a.oval(x,y-170*scale,31,31*scale,paper);
            }
        }else{
            a.layer("Moon and stars");
            a.oval(540,y,scale*618,scale*618,accent);
            a.oval(625,y-80*scale,scale*535,scale*535,paper);
            for(int j=0;j<17;++j){
                const int x=(j%2?780:110)+j*47%191;
                const double top=y+scale*(j*139%460-260);
                a.box(x-2,top-11,4,22,ink);a.box(x-11,top-2,22,4,ink);
            }
            a.layer("Lake");
            for(int j=0;j<9;++j){
                const double top=y+scale*(135+22*j);
                a.box(78,top,924,10*scale,paper);
                a.box(172+j*139%340,top,325-j*17,5*scale,ink);
            }
        }
        // Record palette roles separately from their current colour values.
        for(auto& [id,layer]:a.page.layers){
            std::string roles;
            for(const auto& path:layer.vector.paths){
                auto same=[&](unsigned rgb){
                    auto c=path.fill->color;
                    return unsigned(std::lround(c.r*255))*65536+unsigned(std::lround(c.g*255))*256+
                        unsigned(std::lround(c.b*255))==rgb;
                };
                roles+=same(ink)?'0':same(accent)?'1':same(paper)?'5':'2';
            }
            layer.common.extra_metadata["campaignPaint"]=roles;
        }
        a.type(event[set],76,inset,39,ink);
        a.page.layers.at(a.page.root_layer_ids.back()).common.extra_metadata["campaignField"]="category";
        a.type(names[set],67,inset+(compact?196:240),compact?154:166,ink);
        a.page.layers.at(a.page.root_layer_ids.back()).common.extra_metadata["campaignField"]="headline";
        a.type(info[set],77,h-inset,44,ink);
        a.page.layers.at(a.page.root_layer_ids.back()).common.extra_metadata["campaignField"]="details";
        return std::move(a.page);
    }
    if(index==28){
        Artwork a{doc::Document::create_from_physical("Instagram Story",{1080,1920,PhysicalUnit::Pixels},144,144)};
        constexpr unsigned ink=0x132c32,mint=0xbff5cd,sun=0xff854f;
        a.layer("Night sky");a.box(0,0,1080,1920,ink);
        a.layer("Setting sun");a.oval(540,945,712,712,sun);
        a.layer("Reflections");
        for(int j=0;j<13;++j){
            a.box(0,954+j*37,1080,9+j*2,ink);
            a.box(148+(j*87)%176,978+j*37,510-j*23,4,mint);
        }
        a.type("LOKTAK    /    SATURDAY",88,268,45,mint);
        a.type("Afterglow",75,478,172,mint);
        a.type("A walk by the lake",88,1518,69,mint);
        a.type("MEET AT THE PIER    /    17:00",91,1634,42,sun);
        return std::move(a.page);
    }
    if(index>=10){
        Artwork a{doc::Document::create_from_physical(
            index==10?"Birthday party":index==11?"Cafe menu":index==12?"Workshop certificate":index==13?"Market day":
            index==14?"Bengali wedding":index==15?"Hindi annual programme":index==16?"Mayek book cover":index==17?"Loktak journal":
            index==18?"Handloom market":index==19?"Tea label":index==20?"Bilingual book fair":
            index==21?"Mayek workshop":index==22?"Bengali New Year":index==23?"Hindi music evening":
            index==24?"Pottery class":index==25?"Night sky":index==26?"Harvest rice":"Vinyl session",
            index==12?PhysicalSize{1800,1240,PhysicalUnit::Pixels}:PhysicalSize{1240,1754,PhysicalUnit::Pixels},300,300)};
        constexpr unsigned navy=0x172643,coral=0xf76647,gold=0xffc740,cream=0xfff4de,green=0x135748;
        a.layer("Paper");
        a.box(0,0,index==12?1800:1240,index==12?1240:1754,index==10?navy:cream);
        if(index==24){
            a.type("STUDIO   /   06",96,153,54,navy);
            a.type("Clay class",80,407,205,navy);
            a.layer("Thrown vessel");
            a.oval(620,967,816,827,0xb74327);
            a.box(479,492,282,196,0xb74327);
            a.box(443,474,354,56,navy);
            for(int j=0;j<6;++j)a.box(239,843+44*j,762,14,cream);
            a.type("Saturday   10 am – 1 pm",88,1510,75,navy);
            a.type("Hand building for beginners",92,1628,53,navy);
        }else if(index==25){
            a.layer("Dusk");a.box(0,0,1240,1754,0x171839);
            a.type("SCIENCE CLUB     /     FIELD NOTES",92,165,48,cream);
            a.layer("Moon");a.oval(622,704,884,884,gold);a.oval(786,586,764,764,0x171839);
            for(int i=0;i<28;++i){
                double x=504+(i*173)%605,y=333+(i*211)%491;
                if(std::hypot(x-786,y-586)<355)a.oval(x,y,i%3?9:21,i%3?9:21,cream);
            }
            a.type("Night sky",79,1401,212,cream);
            a.type("Bring binoculars     /     7 pm",94,1610,65,gold);
        }else if(index==26){
            a.layer("Rice field");a.box(72,72,1096,1610,green);
            a.type("SMALL BATCH     /     01",153,234,55,cream);
            a.type("Harvest",144,493,198,cream);
            a.layer("Grain");
            for(int j=0;j<5;++j){
                double x=260+180*j;
                a.box(x-5,708,10,550,gold);
                for(int k=0;k<7;++k)a.oval(x+(k%2?38:-38),653+71*k,71,109,k%2?gold:cream);
            }
            a.type("Whole grain rice",150,1434,100,cream);
            a.type("NET WEIGHT   1 kg",157,1576,53,gold);
        }else if(index==27){
            a.layer("Sleeve");a.box(0,0,1240,1754,coral);
            a.type("Listening",91,259,190,navy);
            a.type("room",91,438,190,navy);
            a.layer("Record");a.oval(620,987,977,977,navy);
            for(int j=0;j<10;++j){
                double r=907-59*j;
                a.oval(620,987,r,r,cream);a.oval(620,987,r-4,r-4,navy);
            }
            a.oval(620,987,295,295,gold);a.oval(620,987,43,43,navy);
            a.type("VINYL SESSION    /    FRIDAY 8 PM",96,1639,56,navy);
        }else if(index==21){
            a.layer("Indigo");a.box(0,0,1240,1754,navy);
            a.type("SCRIPT   /   01",88,148,48,gold);
            a.type("ꯃꯩꯇꯩ ꯃꯌꯦꯛ",84,383,159,cream);
            const char* letters[]={"ꯀ","ꯁ","ꯂ","ꯃ","ꯄ","ꯅ","ꯆ","ꯇ","ꯈ"};
            for(int j=0;j<9;++j){
                int x=95+(j%3)*357,y=480+(j/3)*312;
                a.layer("Tile");a.box(x,y,335,290,j%4==0?gold:cream);
                a.type(letters[j],x+91,y+210,181,navy);
            }
            a.type("MEITEI MAYEK",93,1540,77,cream);
            a.type("Lettering workshop",96,1635,57,gold);
        }else if(index==22){
            constexpr unsigned vermilion=0xc42e20;
            a.type("BENGALI NEW YEAR",93,155,55,vermilion);
            a.layer("Sun");a.oval(620,729,900,900,vermilion);
            for(int j=0;j<24;++j){
                double angle=j*3.14159265/12;
                a.oval(620+496*std::cos(angle),729+496*std::sin(angle),48,48,green);
            }
            a.oval(620,729,690,690,gold);
            for(int j=0;j<12;++j){
                double angle=j*3.14159265/6;
                a.oval(620+220*std::cos(angle),729+220*std::sin(angle),190,190,vermilion);
            }
            a.oval(620,729,310,310,cream);a.oval(620,729,180,180,green);
            a.type("শুভ নববর্ষ",98,1500,188,vermilion);
            a.type("পহেলা বৈশাখ",102,1630,79,green);
        }else if(index==23){
            constexpr unsigned night=0x371637;
            a.layer("Dusk");a.box(0,0,1240,1754,night);
            a.layer("Resonance");
            for(int j=0;j<8;++j)a.oval(620,1110,1100-128*j,1100-128*j,j%2?night:coral);
            for(int j=0;j<5;++j){
                int x=500+j*60;
                a.box(x,490,6,1000,gold);a.oval(x+3,490,27,27,gold);
            }
            a.type("MUSIC   /   LIVE",90,139,49,gold);
            a.type("संगीत संध्या",85,370,165,cream);
        }else if(index==17){
            a.layer("Lake at dawn");a.box(0,0,1240,1754,0xf6deb0);
            a.oval(831,680,550,550,0xed643f);
            for(int j=0;j<7;++j)a.box(550,700+j*37,560,5+j*2,0xf6deb0);
            a.layer("Water");a.box(0,950,1240,804,0x125456);
            for(int j=0;j<10;++j)a.box((j*117)%430,975+34*j,750,5,0x58a598);
            a.layer("Floating gardens");
            for(int j=0;j<3;++j){
                a.oval(260+j*351,1082+(j%2)*104,314,98,0xbad278);
                a.oval(260+j*351,1082+(j%2)*104,269,72,0x125456);
            }
            a.type("FIELD NOTES     /     MANIPUR",85,142,44,green);
            a.type("Loktak",71,377,212,green);
            a.type("Water and memory",87,1490,88,cream);
            a.type("A PHOTO JOURNAL     ·     VOL. 01",90,1622,44,0xbad278);
        }else if(index==18){
            a.layer("Indigo cloth");a.box(0,0,1240,1754,0x241739);
            a.layer("Warp and weft");
            for(int j=0;j<4;++j)for(int k=0;k<9;++k){
                int x=80+120*k,y=630+160*j;
                for(int r=-4;r<=4;++r){
                    int w=112-std::abs(r)*23;
                    a.box(x+(120-w)/2,y+r*15,w,13,(j+k)%2?0xff7849:0xdf97ae);
                }
            }
            a.type("IMPHAL     /     OPEN STUDIO",80,144,48,gold);
            a.type("Handloom",70,409,186,cream);
            a.type("Weavers’ market",80,1415,103,cream);
            a.type("SATURDAY     10 AM – 5 PM",82,1592,57,gold);
        }else if(index==19){
            a.layer("Tea label");a.box(68,68,1104,1618,green);a.box(85,85,1070,1584,cream);
            a.layer("Tea leaves");
            for(int j=0;j<4;++j){
                a.oval(476,375+j*120,248,103,j%2?green:0x729b55);
                a.oval(764,310+j*120,248,103,j%2?0x729b55:green);
            }
            a.box(616,265,8,572,green);
            a.type("HILL GARDEN",198,1055,116,green);
            a.type("First flush",203,1198,82,0x884929);
            a.box(205,1320,825,4,green);
            a.type("LOOSE LEAF TEA    /    100 g",204,1495,50,green);
        }else if(index==20){
            a.layer("Book fair");a.box(0,0,1240,1754,0x242b75);
            a.layer("Spines");
            for(int j=0;j<8;++j){
                int y=795+(j*137)%345,x=83+136*j;
                a.box(x,y,115,626-(y-795),j%3==0?gold:j%3==1?coral:cream);
                for(int k=0;k<2;++k)a.box(x+13,y+27+18*k,89,6,navy);
                a.oval(x+57,1354,56,56,navy);
            }
            a.type("বইমেলা",83,340,205,cream);
            a.type("पुस्तक मेला",88,555,127,gold);
            a.type("BOOK FAIR   /   FREE ENTRY",89,1597,69,cream);
        }else if(index>=14){
            const unsigned dark=index==14?0x781835:index==15?0x252666:0x123f43;
            const unsigned light=index==14?0xf7c284:index==15?0xff9965:0x95dbc1;
            a.layer("Frame");
            a.box(40,40,1160,1674,dark);
            a.box(77,77,1086,1600,light);
            a.box(81,81,1078,1592,dark);
            a.layer("Medallion");
            for(int i=0;i<24;++i){
                double angle=i*3.141592653589793/12;
                a.oval(620+253*std::cos(angle),610+253*std::sin(angle),i%2?55:98,i%2?55:98,i%2?cream:light);
            }
            a.oval(620,610,418,418,light);
            if(index==14){
                a.oval(565,610,185,185,dark);a.oval(675,610,185,185,cream);
                a.type("বিয়ের নিমন্ত্রণ",145,1090,113,cream);
                a.type("রিয়া  ও  অর্ণব",150,1240,76,light);
                a.type("১২ ডিসেম্বর    ·    কলকাতা",150,1510,53,cream);
            }else if(index==15){
                a.type("26",496,680,194,dark);
                a.type("वार्षिक समारोह",143,1090,110,cream);
                a.type("सांस्कृतिक कार्यक्रम",150,1240,72,light);
                a.type("१५ दिसंबर    ·    शाम ६ बजे",150,1510,54,cream);
            }else{
                for(int j=0;j<5;++j)a.box(498,506+j*46,245-j*23,17,dark);
                a.type("ꯃꯩꯇꯩ ꯃꯌꯦꯛ",146,1100,124,cream);
                a.type("ꯂꯥꯏꯔꯤꯛ",150,1260,76,light);
                a.type("ꯏꯝꯐꯥꯜ    ·    ꯲꯰꯲꯶",150,1510,56,cream);
            }
        }else if(index==10){
            a.layer("Confetti");
            for(int i=0;i<42;++i)a.oval(98+(i*187)%1030,700+(i*97)%460,23,23,i%2?gold:coral);
            a.layer("Birthday cake");
            a.box(300,872,640,270,coral);a.box(300,941,640,46,cream);a.box(260,1142,720,22,gold);
            for(int i=0;i<5;++i){a.box(398+i*106,723,20,149,cream);a.oval(408+i*106,677,38,65,gold);}
            a.type("YOU ARE INVITED",105,185,46,gold);
            a.type("Birthday",91,405,202,cream);a.type("Party",91,592,192,cream);
            a.type("Saturday, 12 July",98,1390,91,gold);
            a.type("4 PM    /    GARDEN HALL",103,1550,52,cream);
        }else if(index==11){
            a.layer("Menu rules");
            for(int i=0;i<5;++i)a.box(90,502+i*222,1060,4,green);
            a.layer("Cup and saucer");
            a.oval(1000,243,209,209,green);a.oval(1000,243,163,163,cream);
            a.oval(1000,243,120,120,coral);a.box(1068,227,68,33,cream);
            a.type("THE COURTYARD",90,174,49,green);a.type("Lunch",82,394,195,green);
            const char* items[]{"Ginger tea","Citrus cooler","Garden toast","Lemon cake"};
            const char* prices[]{"60","90","150","120"};
            for(int i=0;i<4;++i){a.type(items[i],97,642+i*222,70,navy);a.type(prices[i],980,642+i*222,70,green);}
            a.type("OPEN DAILY     /     9 AM TO 4 PM",94,1570,42,green);
        }else if(index==12){
            a.layer("Double border");
            for(int i:{49,69}){
                a.box(i,i,1800-2*i,4,navy);a.box(i,1240-i,1800-2*i,4,navy);
                a.box(i,i,4,1240-2*i,navy);a.box(1800-i,i,4,1240-2*i,navy);
            }
            a.layer("Seal");a.oval(1440,867,300,300,gold);a.oval(1440,867,240,240,navy);
            a.type("DESIGN WORKSHOP",158,216,50,green);
            a.type("Certificate",148,451,179,navy);a.type("Presented to",160,605,56,green);
            a.type("Your Name",150,791,124,navy);a.type("2026",1362,889,59,cream);
            a.type("For completing the foundation course",160,1002,51,green);
        }else{
            a.layer("Awning");
            for(int i=0;i<10;++i){
                auto colour=i%2?gold:coral;
                a.box(i*124,0,124,210,colour);a.oval(i*124+62,210,124,124,colour);
            }
            a.layer("Fruit");
            for(int i=0;i<3;++i){
                a.oval(260+350*i,1100,314,300,i==1?gold:coral);
                a.oval(311+350*i,924,158,61,green);
            }
            a.type("LOCAL GROWERS",93,446,54,green);a.type("Market",81,709,237,green);
            a.type("Fresh produce and flowers",100,1430,69,navy);
            a.type("SUNDAY     /     8 AM     /     TOWN SQUARE",100,1578,42,green);
        }
        return std::move(a.page);
    }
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
