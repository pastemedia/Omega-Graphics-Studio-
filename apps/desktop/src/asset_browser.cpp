// SPDX-License-Identifier: GPL-3.0-or-later
#include "main_window.hpp"
#include "suite_paths.hpp"
#include "omega/formats/document_exporter.hpp"
#include "omega/tools/vector_shapes.hpp"
#include <QCheckBox>
#include <QCache>
#include <QColorDialog>
#include <QTimer>
#include <QDialog>
#include <QDir>
#include <QPainter>
#include <QStatusBar>
#include <cmath>
#include <numbers>

namespace omega::ui {
namespace {
const QStringList series={"Petals","Prism","Halo","Ripple","Pinwheel","Weave","Dunes","Orbit","Crest","Sprig","Quilt","Pulse"};
const QStringList icons={"Camera","Envelope","House","Book","Pencil","Cup","Printer","Folder","Mountain","Sun","Rain","Tree",
    "Shopping bag","Gift","Ticket","Tag","Calendar","Clock","Search","Location","Chat","Heart","Play","Headphones"};
constexpr int variants=12;
int motifs(){return int(series.size())*variants;}
// Each edition varies two independent geometry parameters. IDs 0..167
// remain stable for favourite names and documents from the first library.
const QStringList editions={"Lotus","Bamboo","Shuttle","Lantern","Canopy","Rays",
    "Crescent","Peaks","Estuary","Spiral","Ribbon","Lattice","Garland","Brocade"};
constexpr int baseCount=168, studyCount=4800, borderCount=500;
constexpr int legacyCount=baseCount+studyCount+borderCount;
const QStringList lineIcons={"Parcel","Delivery","Payment","Invoice","Cart","Briefcase","Monitor","Phone",
    "Wireless","Padlock","Shield","Globe","Graduation","Medal","Certificate","Clinic",
    "Diya","Wedding rings","Cake","Microphone","Music","Sailboat","Leaf","Blossom",
    "Loom","Drum","Trim","Registration","Process inks","Pen nib","Ruler","Photograph"};
const QStringList scenes={"Loktak","Phanek","Ima market","Pung","Union","Festival light",
    "Storybook","Academy","Press","Shipping","Tea hills","Soundwave",
    "Dawn","Base camp","Camera","Skyline","Arch","Thread","Postage","Prize","Garden","Kite",
    "Rice harvest","Water lily","Hill railway","Pottery","Record player","Observatory"};
const QStringList keywords={"manipur lake water landscape ꯂꯣꯛꯇꯥꯛ","manipur textile weave cloth ꯐꯅꯦꯛ",
    "manipur imphal shopping keithel shop ꯀꯩꯊꯦꯜ","manipur music drum ꯄꯨꯡ","rings wedding invitation বিয়ে शादी",
    "diya lamp दीपक প্রদীপ","book publishing education school বই पुस्तक ꯂꯥꯏꯔꯤꯛ","school education university বিদ্যালয় विद्यालय",
    "print publishing inks press","package box delivery shop","tea garden landscape nature","music concert audio",
    "sunrise समुद्र সূর্য sunshine","travel camping mountain पहाड़ পাহাড়","photo lens ছবি फोटो",
    "city building शहर শহর","window architecture","tailor sewing craft textile","stamp mail letter",
    "award medal winner","plant flower pot ফুল फूल","festival पतंग ঘুড়ি",
    "rice food grain crop harvest धान ধান","wetland lotus pond lake शापला শাপলা",
    "train travel ticket rail यात्रा ট্রেন","clay handmade craft vase artisan মাটি",
    "music vinyl turntable album audio गीत গান","space stars school science तारे তারা"};
constexpr int sceneStart=legacyCount+32;
int total(){return sceneStart+int(scenes.size())*10;}
int collection(int i){
    if(i>=sceneStart)return int(series.size()+editions.size())+(i-sceneStart)/10;
    if(i>=legacyCount)return -1;
    if(i<baseCount)return i<motifs()?i/variants:-1;
    int k=i-baseCount;
    return int(series.size())+(k<studyCount?k/400:12+(k-studyCount)/250);
}
QString title(int index){
    if(index>=sceneStart)return scenes[(index-sceneStart)/10]+QString(" %1").arg(1+(index-sceneStart)%10,2,10,QChar('0'));
    if(index>=legacyCount)return lineIcons[index-legacyCount];
    if(index<baseCount)return index<motifs()?series[index/variants]+QString(" %1").arg(1+index%variants,2,10,QChar('0')):icons[index-motifs()];
    int k=index-baseCount;
    return editions[collection(index)-series.size()]+QString(" %1").arg(1+(k<studyCount?k%400:(k-studyCount)%250),3,10,QChar('0'));
}
template<class Add>
void draw_edition(int index,Add add){
    const int family=collection(index)-int(series.size());
    const int k=family<12?(index-baseCount)%400:(index-baseCount-studyCount)%250;
    const int a=family<12?k/20:k/25,b=family<12?k%20:k%25;
    const double u=a/19.,v=b/(family<12?19.:24.);
    const double tau=2*std::numbers::pi;
    auto disc=[&](double x,double y,double r,int c){
        QPainterPath p;p.addEllipse(QPointF(x,y),r,r);add(p,c,0.);
    };
    auto leaf=[&](double x,double y,double angle,double w,double h,int c){
        QPainterPath p;p.moveTo(0,0);p.cubicTo(-w,-h*.36,-w,-h*.63,0,-h);
        p.cubicTo(w*.85,-h*.75,w,-h*.19,0,0);
        QTransform t;t.translate(x,y);t.rotate(angle);add(t.map(p),c,0.);
    };
    auto thread=[&](QPainterPath p,int c,double width){add(p,c,width);};
    if(family==0){
        int n=5+a;
        for(int j=0;j<n;++j)leaf(50,50,j*360./n,(44+75*v)/n,44,j%2);
        for(int j=0;j<n;++j)leaf(50,50,(j+.5)*360./n,44./n,17+11*v,2);
        disc(50,50,5+v*4,0);
    }else if(family==1){
        for(int i=-1;i<2;++i){
            double x=50+i*(16+6*v),bend=18*(u-.5)+5*i;
            QPainterPath stem;stem.moveTo(x,91);stem.quadTo(x,39,x+bend,12);thread(stem,0,2.6);
            for(int j=1;j<=5;++j){
                double t=j/6.,sign=(i+j)%2?1:-1;
                leaf(x+bend*t*t,91-104*t+25*t*t,sign*(28+v*48),3.6,12+6*u+j,1+(j%2));
            }
        }
    }else if(family==2){
        for(int i=0;i<5;++i){
            QPainterPath p;double y=14+18*i;
            p.moveTo(7,y);p.lineTo(26+38*u,y-8);p.lineTo(93,y);
            p.lineTo(66-24*v,y+8);p.closeSubpath();add(p,i,0.);
            disc(26+38*u,y,2.6,i+1);
        }
    }else if(family==3){
        double w=21+12*u;
        QPainterPath handle;handle.addEllipse(QPointF(50,17),9,10);thread(handle,0,2);
        QPainterPath shell;shell.addRoundedRect(50-w,19,2*w,54,6+18*v,6+18*v);add(shell,1,0.);
        for(int j=-2;j<=2;++j){
            QPainterPath rib;rib.moveTo(50+j*w*.22,20);rib.quadTo(50+j*w*.63,47,50+j*w*.22,72);
            thread(rib,0,1.6);
            QPainterPath cord;cord.moveTo(50+j*3,73);cord.lineTo(50+j*(4+v*3),93-std::abs(j)*4);thread(cord,2,2);
        }
    }else if(family==4){
        QPainterPath trunk;trunk.moveTo(50,92);trunk.lineTo(50,29);thread(trunk,0,3);
        for(int j=0;j<6;++j)for(int side:{-1,1})
            leaf(50,81-j*9,side*(50+u*35-j*5),5+v*6,40-j*4,j%2+1);
        leaf(50,36,0,7,29,0);
    }else if(family==5){
        int n=9+a;
        for(int j=0;j<n;++j){
            double angle=tau*j/n,x=std::cos(angle),y=std::sin(angle),r=j%2?35:45;
            QPainterPath p;p.moveTo(50+x*(13+11*v),50+y*(13+11*v));p.lineTo(50+x*r,50+y*r);
            thread(p,j,35./n);
        }
        disc(50,50,9+11*v,0);
    }else if(family==6){
        QPainterPath moon,hole;moon.addEllipse(QPointF(46,50),38,38);
        hole.addEllipse(QPointF(56+u*16,43),34,34);
        add(moon.subtracted(hole),0,0.);
        add(curve(tools::make_star({71,44+12*v},16,4+5*v,4+a%6)),1,0.);
        disc(78,21,2+u*3,2);
    }else if(family==7||family==8){
        disc(22+56*u,23,9+8*v,2);
        for(int j=0;j<5;++j){
            QPainterPath p;double y=54+j*8;
            p.moveTo(6,y);
            if(family==7){
                p.lineTo(18+u*18,y-17+2*j);p.lineTo(42,y-5);p.lineTo(58+v*21,y-31+4*j);
                p.lineTo(94,y-4);
            }else p.cubicTo(22,y-45*v,58+17*u,y+24,94,y-14+6*j/5.);
            p.lineTo(94,92);p.lineTo(6,92);p.closeSubpath();add(p,j,0.);
        }
    }else if(family==9){
        for(int j=0;j<46;++j){
            double t=tau*j*(.32+.12*u),r=4+37*std::sqrt(j/45.);
            disc(50+r*std::cos(t),50+r*std::sin(t),1.4+(j/45.)*(1+v*3),j);
        }
    }else if(family==10){
        for(int j=0;j<10;++j){
            QPainterPath p;p.moveTo(8,28+j*5);
            p.cubicTo(26,88-40*u,66,6+30*v,92,74-j*5);thread(p,j,2.5);
        }
    }else if(family==11){
        for(int y=0;y<5;++y)for(int x=0;x<5;++x){
            QPainterPath p;double r=.3+6.6*v;p.addRoundedRect(-7,-7,14,14,r,r);
            QTransform t;t.translate(16+17*x,16+17*y);t.rotate((x+y)*(4+u*23));
            thread(t.map(p),x+y,1.8);
        }
    }else{
        int n=5+a;
        for(int side=0;side<4;++side){
            QTransform t;t.translate(50,50);t.rotate(side*90);t.translate(-50,-50);
            QPainterPath rail;rail.moveTo(6,6);rail.lineTo(94,6);thread(t.map(rail),0,1.4);
            for(int j=0;j<n;++j){
                double step=72./n,x=14+(j+.5)*step,h=4+v*6;
                QPainterPath p;p.moveTo(x,8);
                if(family==12){p.quadTo(x+step*.72,9+h*.5,x,9+h);p.quadTo(x-step*.72,9+h*.5,x,8);}
                else{p.lineTo(x+step*.45,8+h*.5);p.lineTo(x,8+h);p.lineTo(x-step*.45,8+h*.5);p.closeSubpath();}
                add(t.map(p),j,0.);
            }
            QPainterPath cap;cap.addEllipse(QPointF(10,10),2.5,2.5);add(t.map(cap),2,0.);
        }
    }
}
// Each family uses a distinct silhouette. Editions vary the pattern, rhythm
// and spacing within it, keeping the shapes editable at any output size.
template<class Add>
void illustration(int family,int v,Add add){
    auto ellipse=[&](double x,double y,double w,double h,int c,double line=0.){
        QPainterPath p;p.addEllipse(QPointF(x,y),w/2,h/2);add(p,c,line);
    };
    auto rect=[&](double x,double y,double w,double h,int c){
        QPainterPath p;p.addRect(x,y,w,h);add(p,c);
    };
    auto poly=[&](std::initializer_list<QPointF> pts,int c,double line=0.){
        QPainterPath p;p.moveTo(*pts.begin());for(auto it=pts.begin()+1;it!=pts.end();++it)p.lineTo(*it);
        if(!line)p.closeSubpath();
        add(p,c,line);
    };
    auto rosette=[&](double x,double y,double r){
        int n=6+v;
        for(int i=0;i<n;++i){
            double a=2*std::numbers::pi*i/n;
            ellipse(x+r*std::cos(a),y+r*std::sin(a),5,5,i%2+1);
        }
    };
    double n=4+v;
    switch(family){
    case 0: // Loktak
        ellipse(66-v*3,28,30,30,2);
        poly({{6,53},{30,27},{47,44},{68,32},{94,53}},0);
        for(int i=0;i<5;++i)rect(6+(i%2)*9,57+i*7,88-(i%2)*18,3,1);
        for(int i=0;i<3;++i)ellipse(23+27*i,62+(i%2)*14,19,10,0,3);
        break;
    case 1: // Woven diamonds
        for(double y:{12,76})for(int j=0;j<3;++j)rect(7,y+5*j,86,3,j%2);
        for(double x=10;x<89;x+=80/n){
            double d=40/n;
            poly({{x,50},{x+d,29},{x+2*d,50},{x+d,71}},int((x-9)/(2*d))%2+1);
        }
        rect(8,48,84,4,0);break;
    case 2: // Market canopy
        rect(16,43,5,40,0);rect(79,43,5,40,0);rect(10,73,80,15,1);
        for(double x=0;x<n;++x)poly({{18+64*x/n,14},{18+64*(x+1)/n,14},{94-88*(n-x-1)/n,43},{6+88*x/n,43}},int(x)%2?2:0);
        for(int j=0;j<5;++j)ellipse(30+10*j,66,9,10,2);
        break;
    case 3: // Pung
        ellipse(50,50,85,50,1);
        for(double x=0;x<n;++x)poly({{19+x*62/n,33},{19+(x+.5)*62/n,67},{19+(x+1)*62/n,33}},0,2);
        for(int x:{16,84})ellipse(x,50,17,44,2);
        break;
    case 4: // Rings
        rosette(50,30,19);ellipse(35,61,46,46,0,7);ellipse(65,61,46,46,1,7);break;
    case 5: // Lamp
        rosette(50,33,25);poly({{7,56},{93,56},{75,81},{25,81}},0);
        poly({{50,14},{62,40},{50,52},{38,40}},2);rect(32,85,36,5,1);break;
    case 6: // Open book
        for(double s:{-1,1}){
            poly({{50,27},{50+s*41,15},{50+s*41,72},{50,85}},s<0?1:2);
            for(int j=0;j<n;++j)poly({{50+s*7,35+j*40/n},{50+s*34,27+j*40/n}},0,1.6);
        }break;
    case 7: // School
        poly({{5,37},{50,9},{95,37}},0);ellipse(50,26,12,12,2);
        for(int j=0;j<n;++j)rect(14+j*72/n,42,44/n,33,j%2+1);
        rect(9,79,82,8,0);break;
    case 8: // Ink rollers
        rect(13,16,74,51,0);rect(22,47,56,42,1);
        for(int j=0;j<n;++j)rect(27+j*46/n,55,29/n,26,j%2?2:0);
        for(int x:{29,50,71})ellipse(x,32,16,16,x==50?1:2);
        break;
    case 9: // Parcel
        poly({{9,29},{50,9},{91,29},{50,49}},1);
        poly({{9,34},{48,53},{48,92},{9,73}},0);
        poly({{52,53},{91,34},{91,73},{52,92}},2);
        for(int j=0;j<n;++j)poly({{58,59+j*24/n},{84,46+j*24/n}},0,1.3);
        break;
    case 10: // Tea garden
        ellipse(50,29,39,39,2);
        for(double s:{-1,1})for(int j=0;j<n;++j)
            poly({{50+s*43,33+j*36/n},{50,55+j*36/n}},j%2,19/n);
        break;
    case 11: // Music stage
        for(int j=0;j<n;++j){
            double h=15+57*std::abs(std::sin((j+1)*1.7));
            rect(8+j*84/n,50-h/2,57/n,h,j%3);
        }break;
    case 12: // Dawn
        for(int j=0;j<=n;++j){
            double a=j*std::numbers::pi/n;
            poly({{50+28*std::cos(a),55-28*std::sin(a)},{50+41*std::cos(a),55-41*std::sin(a)}},2,3);
        }
        ellipse(50,55,46,46,1);rect(6,54,88,6,0);
        for(int j=0;j<4;++j)rect(11+j*6,64+7*j,78-12*j,4,j%2);
        break;
    case 13: // Base camp
        ellipse(72,24,17+n,17+n,2);
        poly({{4,69},{33,16},{66,69}},1);
        poly({{24,33},{33,16},{44,34},{35,30},{31,35}},2);
        poly({{17,86},{50,38},{86,86}},0);
        poly({{50-n,86},{50,54},{50+n,86}},2);
        break;
    case 14: // Camera
        rect(7,30,86,52,0);rect(17,21,12,8,2);rect(37,18,29,14,0);
        ellipse(50,55,46,46,1);ellipse(50,55,18+n,18+n,0);
        ellipse(45,50,8,8,2);rect(75,36,11,5,2);
        break;
    case 15: // Skyline
        ellipse(68,28,36,36,2);
        for(int j=0;j<n;++j){
            double h=26+std::fmod(j*29.+n*5,51.);
            rect(6+j*88/n,88-h,82/n,h,j%2);
            for(int k=1;k*10<h-5;++k)rect(6+(j*88+19)/n,88-h+k*10,44/n,4,2);
        }break;
    case 16: // Arch
        ellipse(50,42,70,70,0);rect(15,42,70,48,0);
        ellipse(50,42,54,54,1);rect(23,42,54,48,1);
        ellipse(38+n,34,20,20,2);
        for(int j=0;j<n;++j)rect(23,53+j*37/n,54,16/n,0);
        rect(47,15,6,75,0);
        break;
    case 17: // Thread
        rect(24,17,52,66,1);ellipse(50,82,71,18,0);
        for(int j=0;j<n;++j)poly({{24,30+j*46/n},{76,23+j*46/n}},2,18/n);
        ellipse(50,18,71,18,0);ellipse(50,18,22,8,2);
        break;
    case 18: // Post
        rect(17,13,66,74,0);
        for(int j=0;j<n;++j)for(int x:{17,83})ellipse(x,16+(j+.5)*68/n,10,52/n,0);
        rect(23,19,54,62,2);rosette(50,45,20);
        rect(30,70,40,4,0);break;
    case 19: // Prize
        for(double s:{-1.,1.})poly({{50,52},{50+s*21,47},{50+s*34,91},{50+s*19,84},{50+s*11,94}},1);
        ellipse(50,36,61,61,0);ellipse(50,36,51,51,2);rosette(50,36,20);break;
    case 20: // Garden
        rect(48,31,4,37,0);
        ellipse(38,49,23,10,1);ellipse(62,55,23,10,1);rosette(50,25,19);
        poly({{25,65},{75,65},{67,92},{33,92}},0);rect(21,62,58,8,2);
        for(int j=0;j<n;++j)ellipse(34+(j+.5)*32/n,80,22/n,6,1);
        break;
    case 21: // Kite
        poly({{50,5},{85,35},{50,68},{15,35}},0);
        poly({{50,5},{50,35},{15,35}},1);poly({{50,35},{85,35},{50,68}},2);
        poly({{50,68},{40,78},{60,88},{46,95}},0,2);
        for(int j=0;j<n;++j)ellipse(50,11+j*50/n,3,22/n,2);
        break;
    case 22: // Rice sheaf
        for(double k:{-1.,0.,1.}){
            double x=50+22*k;
            poly({{50,91},{x,40},{x,14}},0,2);
            for(int i=0;i<5;++i){
                double y=17+8*i+std::abs(k)*5;
                ellipse(x+(i%2?5:-5),y,9,12,i%2+1);
            }
        }
        for(int i=0;i<n;++i)rect(41,70+i*15/n,18,10/n,i%2);
        break;
    case 23: // Water lily
        ellipse(50,72,89,23,1);
        for(int i=0;i<5;++i){
            QPainterPath petal;petal.moveTo(50,70);
            petal.cubicTo(35,56,41,29,50,20-v);petal.cubicTo(59,29,65,56,50,70);
            QTransform t;t.translate(50,70);t.rotate((i-2)*(28+v*.8));t.translate(-50,-70);
            add(t.map(petal),i%2?2:0);
        }
        ellipse(50,65,18,11,2);break;
    case 24: // Hill railway
        ellipse(68-v*3,18,19,19,2);
        poly({{5,51},{32,15},{54,41},{71,27},{95,51}},1);
        rect(9,55,82,16,0);rect(9,42,23,16,0);rect(14,46,13,10,2);
        for(int i=0;i<n;++i)rect(36+i*54/n,58,37/n,7,2);
        for(double x:{20.,38.,62.,80.})ellipse(x,73,11,11,1);
        rect(5,80,90,3,0);break;
    case 25: // Thrown vase
        rect(35,9,30,9,0);
        poly({{37,18},{63,18},{64,34},{86,55},{73,90},{27,90},{14,55},{36,34}},0);
        rect(33,38,34,5,2);rect(26,74,48,4,1);
        for(int i=0;i<n;++i)ellipse(24+(i+.5)*52/n,59,40/n,16,i%2+1);
        break;
    case 26: // Vinyl
        rect(6,14,88,72,1);ellipse(41,50,62,62,0);
        for(int i=0;i<n;++i)ellipse(41,50,24+34*i/n,24+34*i/n,1,.7);
        ellipse(41,50,19,19,2);ellipse(41,50,4,4,0);
        ellipse(81,27,12,12,0);poly({{81,27},{81,55},{65,70}},2,3);
        rect(77,75,10,5,0);break;
    case 27: // Observatory
        ellipse(50,54,70,70,0);rect(15,54,70,34,1);
        poly({{49,49},{79,13}},2,10);poly({{72,10},{84,20}},0,4);
        for(int i=0;i<n;++i)rect(19+i*62/n,62,37/n,17,i%2?0:2);
        rect(9,87,82,4,0);break;
    }
}
QPainterPath pictogram(int i){
    QPainterPath p;
    auto lines=[&](std::initializer_list<QPointF> pts){
        p.moveTo(*pts.begin());for(auto pt=pts.begin()+1;pt!=pts.end();++pt)p.lineTo(*pt);
    };
    auto box=[&](double x,double y,double w,double h,double r=3){p.addRoundedRect(x,y,w,h,r,r);};
    auto dot=[&](double x,double y,double r){p.addEllipse(QPointF(x,y),r,r);};
    switch(i){
    case 0:box(9,27,82,56,8);dot(50,55,17);lines({{28,27},{34,16},{60,16},{66,27}});dot(78,38,2);break;
    case 1:box(10,22,80,56);lines({{12,25},{50,56},{88,25}});break;
    case 2:lines({{8,48},{50,12},{92,48},{82,48},{82,87},{59,87},{59,60},{41,60},{41,87},{18,87},{18,48},{8,48}});break;
    case 3:for(int sign:{1,-1}){int x=50+sign*38;p.moveTo(50,28);p.quadTo(x,10,x,23);p.lineTo(x,76);p.quadTo(x,68,50,83);p.closeSubpath();}break;
    case 4:lines({{13,87},{19,64},{69,14},{86,31},{36,81},{13,87}});lines({{19,64},{36,81}});lines({{59,24},{76,41}});break;
    case 5:box(17,38,53,42,9);p.moveTo(70,43);p.cubicTo(96,36,96,69,70,64);for(int x:{32,50}){p.moveTo(x,28);p.cubicTo(x-7,23,x+7,16,x,10);}lines({{12,86},{79,86}});break;
    case 6:box(10,34,80,34);box(25,55,50,34);box(25,12,50,22);lines({{35,68},{65,68}});dot(77,44,1);break;
    case 7:lines({{10,79},{10,22},{39,22},{48,33},{88,33},{88,79},{10,79}});lines({{10,43},{88,43}});break;
    case 8:lines({{7,80},{38,25},{57,56},{69,39},{93,80},{7,80}});dot(71,19,7);lines({{29,42},{38,49},{46,39}});break;
    case 9:dot(50,50,22);for(int j=0;j<12;++j){double a=j*std::numbers::pi/6;lines({{50+32*cos(a),50+32*sin(a)},{50+42*cos(a),50+42*sin(a)}});}break;
    case 10:p.moveTo(22,57);p.cubicTo(0,48,13,26,28,31);p.cubicTo(31,5,72,8,73,32);p.cubicTo(94,29,96,57,76,57);p.closeSubpath();for(double x:{30,50,70})lines({{x,68},{x-6,82}});break;
    case 11:lines({{50,9},{22,43},{35,43},{14,73},{86,73},{65,43},{78,43},{50,9}});lines({{50,73},{50,90}});break;
    case 12:lines({{14,87},{20,32},{80,32},{86,87},{14,87}});p.moveTo(35,43);p.cubicTo(31,0,69,0,65,43);break;
    case 13:box(16,44,68,41);box(10,31,80,13);lines({{50,31},{50,85}});for(int s:{1,-1}){p.moveTo(50,31);p.cubicTo(50+s*36,-18,50+s*40,40,50,31);}break;
    case 14:lines({{10,24},{90,24},{90,40}});p.cubicTo(75,40,75,60,90,60);p.lineTo(90,76);p.lineTo(10,76);p.lineTo(10,60);p.cubicTo(25,60,25,40,10,40);p.closeSubpath();for(double y:{32,48,64})lines({{62,y},{62,y+4}});break;
    case 15:lines({{13,15},{51,15},{88,52},{52,88},{13,49},{13,15}});dot(31,32,5);break;
    case 16:box(14,23,72,61);for(double x:{31,69})lines({{x,13},{x,32}});lines({{14,42},{86,42}});for(int x:{31,50,69})for(int y:{55,70})dot(x,y,1);break;
    case 17:dot(50,50,37);lines({{50,26},{50,50},{67,59}});break;
    case 18:dot(43,43,29);lines({{64,64},{87,87}});break;
    case 19:p.moveTo(50,90);p.cubicTo(-49,-12,149,-12,50,90);dot(50,38,10);break;
    case 20:lines({{12,20},{88,20},{88,68},{42,68},{23,84},{23,68},{12,68},{12,20}});for(int x:{32,50,68})dot(x,44,2);break;
    case 21:p.moveTo(50,84);p.cubicTo(-36,23,37,0,50,33);p.cubicTo(63,0,136,23,50,84);break;
    case 22:dot(50,50,38);lines({{41,31},{68,50},{41,69},{41,31}});break;
    case 23:p.moveTo(13,62);p.cubicTo(4,0,96,0,87,62);box(13,53,16,30);box(71,53,16,30);break;
    case 24:lines({{10,30},{50,10},{90,30},{90,70},{50,91},{10,70},{10,30},{50,51},{90,30}});lines({{50,51},{50,91}});lines({{30,20},{70,41},{70,57}});break;
    case 25:box(8,23,51,47);lines({{59,39},{77,39},{93,57},{93,70},{59,70}});dot(24,76,8);dot(76,76,8);break;
    case 26:box(13,23,74,58,9);lines({{13,40},{87,40}});lines({{26,65},{43,65}});break;
    case 27:box(19,9,62,82);for(int y:{26,42,58}){p.moveTo(31,y);p.lineTo(69,y);}lines({{51,76},{69,76}});break;
    case 28:lines({{11,13},{21,13},{32,66},{80,66},{90,30},{25,30}});dot(39,81,6);dot(75,81,6);break;
    case 29:box(9,27,82,54);lines({{33,27},{33,17},{67,17},{67,27}});lines({{9,46},{50,57},{91,46}});box(45,50,10,12);break;
    case 30:box(11,15,78,54);lines({{50,69},{50,85}});lines({{31,85},{69,85}});break;
    case 31:box(26,8,48,84,8);dot(50,81,2);lines({{42,18},{58,18}});break;
    case 32:for(int r:{17,32,47})p.arcMoveTo(50-r,78-r,2*r,2*r,135),p.arcTo(50-r,78-r,2*r,2*r,135,-90);dot(50,80,3);break;
    case 33:box(18,39,64,48,7);p.moveTo(30,39);p.cubicTo(30,0,70,0,70,39);dot(50,58,5);lines({{50,63},{50,72}});break;
    case 34:lines({{50,9},{85,23},{82,59},{70,78},{50,91},{30,78},{18,59},{15,23},{50,9}});lines({{32,48},{45,60},{68,36}});break;
    case 35:dot(50,50,39);p.addEllipse(QPointF(50,50),17,39);lines({{11,50},{89,50}});break;
    case 36:lines({{11,36},{50,15},{89,36},{50,57},{11,36},{11,71}});p.moveTo(26,44);p.lineTo(26,70);p.quadTo(50,87,74,70);p.lineTo(74,44);break;
    case 37:dot(50,36,25);dot(50,36,13);for(int k:{-1,1}){p.moveTo(50+k*19,53);p.lineTo(50+k*32,88);p.lineTo(50+k*17,81);p.lineTo(50+k*10,90);p.lineTo(50,61);}break;
    case 38:box(10,20,80,61);dot(70,62,10);lines({{29,39},{71,39}});lines({{29,53},{45,53}});break;
    case 39:lines({{39,10},{61,10},{61,39},{90,39},{90,61},{61,61},{61,90},{39,90},{39,61},{10,61},{10,39},{39,39},{39,10}});break;
    case 40:p.moveTo(13,61);p.quadTo(50,110,87,61);p.lineTo(13,61);p.moveTo(50,53);p.cubicTo(18,42,55,28,49,10);p.cubicTo(62,22,77,45,50,53);break;
    case 41:dot(35,56,24);dot(65,56,24);lines({{25,22},{35,11},{45,22},{35,32},{25,22}});break;
    case 42:box(14,48,72,35);box(30,25,40,23);lines({{8,84},{92,84}});lines({{50,25},{50,11}});break;
    case 43:box(36,10,28,51,14);p.moveTo(23,39);p.cubicTo(23,86,77,86,77,39);lines({{50,74},{50,89}});lines({{34,89},{66,89}});break;
    case 44:dot(29,75,11);dot(70,65,11);lines({{40,75},{40,24},{81,12},{81,65}});lines({{40,39},{81,27}});break;
    case 45:lines({{9,64},{91,64},{75,81},{25,81},{9,64}});lines({{46,64},{46,10},{14,54},{46,54}});lines({{55,24},{79,54},{55,54},{55,24}});break;
    case 46:p.moveTo(20,75);p.quadTo(9,19,85,12);p.quadTo(83,83,20,75);lines({{11,87},{64,35}});break;
    case 47:dot(50,50,8);for(int j=0;j<6;++j){p.addEllipse(QPointF(50,24),10,14);p=QTransform().translate(50,50).rotate(60).translate(-50,-50).map(p);}break;
    case 48:lines({{16,77},{16,23},{84,23},{84,77},{16,77}});for(int k:{9,91}){p.moveTo(k,15);p.lineTo(k,85);}for(int x=25;x<80;x+=10){p.moveTo(x,24);p.lineTo(x,76);}break;
    case 49:lines({{20,18},{80,18},{86,82},{14,82},{20,18}});for(int j=0;j<3;++j){int x=20+j*20;p.moveTo(x,25);p.lineTo(x+10,75);p.lineTo(x+20,25);}break;
    case 50:box(21,21,58,58);lines({{9,21},{21,21},{21,9}});lines({{79,91},{79,79},{91,79}});dot(50,50,17);break;
    case 51:dot(50,50,26);lines({{50,8},{50,92}});lines({{8,50},{92,50}});break;
    case 52:dot(35,36,23);dot(65,36,23);dot(50,63,23);break;
    case 53:lines({{50,9},{23,48},{39,74},{61,74},{77,48},{50,9},{50,41}});dot(50,47,6);box(34,74,32,14);break;
    case 54:lines({{12,83},{12,15},{30,15},{30,65},{88,65},{88,83},{12,83}});for(int x=41;x<81;x+=10){p.moveTo(x,65);p.lineTo(x,72);}break;
    case 55:box(10,20,80,60);dot(66,37,7);lines({{10,69},{36,40},{63,67},{74,56},{90,71}});break;
    }
    return p;
}
}

doc::Layer library_art(int index,QColor ink,bool mono){
    doc::Layer layer;
    layer.common.kind=doc::LayerKind::Vector;
    layer.common.name=title(index).toStdString();
    int v=index%variants,family=index/variants;
    QColor colors[]={ink,QColor::fromHsv((ink.hsvHue()+145+v*3)%360,146,228),
        QColor::fromHsv((ink.hsvHue()+316)%360,125,251)};
    auto add=[&](QPainterPath p,int color=0,double width=0.){
        auto path=vector_path(p);
        auto c=paint(colors[mono?0:color%3]);
        if(width>0)path.stroke=doc::StrokeStyle{c,width,doc::LineCap::Round,doc::LineJoin::Round};
        else path.fill=doc::FillStyle{c,doc::FillRule::EvenOdd};
        layer.vector.paths.push_back(std::move(path));
    };
    if(index>=sceneStart){illustration((index-sceneStart)/10,(index-sceneStart)%10,add);return layer;}
    if(index>=legacyCount){add(pictogram(24+index-legacyCount),0,4.5);return layer;}
    if(index>=baseCount){draw_edition(index,add);return layer;}
    if(index>=motifs()){add(pictogram(index-motifs()),0,4.5);return layer;}
    int n=5+v;
    auto rotate=[](double angle){QTransform t;t.translate(50,50);t.rotate(angle);return t;};
    auto disc=[&](double x,double y,double r,int k){QPainterPath p;p.addEllipse(QPointF(x,y),r,r);add(p,k);};
    switch(family){
    case 0:case 1:case 4:
        for(int j=0;j<n;++j){
            QPainterPath p;
            if(family==0)p.addEllipse(-32./n,-44,64./n,39);
            if(family==1){p.moveTo(0,-45);p.lineTo(55./n,-18);p.lineTo(0,-8);p.lineTo(-55./n,-18);p.closeSubpath();}
            if(family==4){p.moveTo(0,-5);p.cubicTo(28,-9,18,-36,0,-45);p.quadTo(18,-19,0,-5);}
            add(rotate(360.*j/n).map(p),j);
        }
        disc(50,50,6,0);break;
    case 2:
        for(int j=0;j<n;++j){QPainterPath p;double r=10+j*34./n;p.arcMoveTo(50-r,50-r,2*r,2*r,j*26);p.arcTo(50-r,50-r,2*r,2*r,j*26,277);add(p,j,20./n);}break;
    case 3:
        for(int j=0;j<n;++j){QPainterPath p;p.moveTo(10,19+j*60./n);p.cubicTo(33,3+j*60./n,66,37+j*60./n,90,19+j*60./n);add(p,j,26./n);}break;
    case 5:for(int j=0;j<n;++j){QPainterPath p;p.addRoundedRect(-30,-30,60,60,v+1,v+1);add(rotate(j*90./n).map(p),j,1.6);}break;
    case 6:
        for(int j=0;j<5;++j){QPainterPath p;p.moveTo(8,40+j*9);p.cubicTo(26,5+v*2+j*10,67,65-v*3+j*8,92,24+j*12);p.lineTo(92,88);p.lineTo(8,88);p.closeSubpath();add(p,j);}disc(24+v*4,16,8,2);break;
    case 7:
        for(int j=0;j<n;++j){QPainterPath p;p.addEllipse(-43,-15,86,30);add(rotate(j*180./n).map(p),j,1.5);}disc(50,50,7,0);break;
    case 8:add(curve(tools::make_star({50,50},44,30+v%4,8+v)));disc(50,50,24,1);add(curve(tools::make_regular_polygon({50,50},17,3+v%6)),2);break;
    case 9:{
        QPainterPath stem;stem.moveTo(50,90);stem.lineTo(50,12);add(stem,0,2);
        for(int j=0;j<n;++j){QPainterPath p;double y=88-j*67./n,s=j%2?1:-1;p.moveTo(50,y);p.quadTo(50+s*24,y,50+s*30,y-16);p.quadTo(50+s*10,y-20,50,y);add(p,j);}break;}
    case 10:
        for(int y=0;y<4;++y){for(int x=0;x<4;++x){QPainterPath p;p.moveTo(0,0);p.lineTo(19,0);p.lineTo(0,19);p.closeSubpath();QTransform t;t.translate(20+x*20,20+y*20);t.rotate(90*((x*(1+v%4)+y*(1+v/4))%4));t.translate(-9.5,-9.5);add(t.map(p),x+y);}}break;
    case 11:for(int j=0;j<n;++j){double h=12+60*std::abs(std::sin((j+1)*(.32+v*.07)));QPainterPath p;p.addRoundedRect(9+j*84./n,50-h/2,58./n,h,2,2);add(p,j);}break;
    }
    return layer;
}

void MainWindow::asset_browser(){
    QDialog d(this);d.setWindowTitle("Vector library");d.resize(847,586);
    QVBoxLayout layout(&d);
    layout.setContentsMargins(20,18,20,18);layout.setSpacing(12);
    auto* heading=new QLabel("Vector library");
    heading->setStyleSheet("font-size:21px;font-weight:600");
    layout.addWidget(heading);
    QColor colour=ink_;
    auto* bar=new QHBoxLayout;layout.addLayout(bar);
    QLineEdit search;search.setPlaceholderText("Search 5,780 vectors · Try Manipur, शादी or print");
    QComboBox filter;filter.addItems({"All collections","Favourites","Icons"});filter.addItems(series);filter.addItems(editions);filter.addItems(scenes);
    const int recentIndex=filter.count();
    filter.addItem("Recently inserted");
    auto recent=QString::fromStdString(settings_.get_preference("vector.recent")).split(',',Qt::SkipEmptyParts);
    QCache<QString,QPixmap> thumbnails(144);
    search.setClearButtonEnabled(true);
    QCheckBox grouped("Group variants");grouped.setChecked(true);
    grouped.setToolTip("Show one example per family. Choose a collection to see its variations.");
    search.setAccessibleName("Find vectors by name, theme or use");
    QCheckBox mono("Single colour");
    bar->addWidget(&search,1);bar->addWidget(&filter);bar->addWidget(&grouped);bar->addWidget(&mono);
    QPushButton tint("Ink");bar->addWidget(&tint);
    QListWidget list;list.setViewMode(QListView::IconMode);list.setMovement(QListView::Static);
    list.setResizeMode(QListView::Adjust);list.setIconSize({106,96});list.setGridSize({131,136});
    list.setMinimumSize(420,286);layout.addWidget(&list);
    auto* bottom=new QHBoxLayout;layout.addLayout(bottom);
    QLabel count;QPushButton fav,insert("Insert vector");
    insert.setObjectName("primary");
    QPushButton prev("Previous"),next("Next");
    std::vector<QString> searchTerms(total());
    int page=0;
    constexpr int limit=48;
    bottom->addWidget(&count,1);bottom->addWidget(&prev);bottom->addWidget(&next);
    bottom->addWidget(&fav);bottom->addWidget(&insert);
    auto stars=QString::fromStdString(settings_.get_preference("vector.favourites")).split(',',Qt::SkipEmptyParts);
    auto current=[&]{return list.currentItem()?list.currentItem()->data(Qt::UserRole).toInt():-1;};
    auto refresh=[&]{
        int selected=current();list.clear();
        tint.setStyleSheet("padding:6px 18px;border-radius:5px;background:"+colour.name()+";color:"+(colour.lightness()<140?"white":"black"));
        std::vector<int> matches;
        const auto query=search.text().simplified().toLower().normalized(QString::NormalizationForm_C).split(' ',Qt::SkipEmptyParts);
        QSet<int> seen;
        int entries=0;
        grouped.setEnabled(filter.currentIndex()==0);
        // Interleave the collections so the first row shows the range of styles.
        for(int position=0;position<total();++position){
            int k=position<total()-sceneStart?sceneStart+position:
                  position<total()-legacyCount?legacyCount+position-(total()-sceneStart):position-(total()-legacyCount);
            int i=k<motifs()?(k%int(series.size()))*variants+k/int(series.size()):k;
            if(k<12*2)i=baseCount+(k%12)*400+((k/12)*93+127);
            else if(k<baseCount+24){
                int old=k-24;
                i=old<motifs()?(old%int(series.size()))*variants+old/int(series.size()):old;
            }else if(k<baseCount+studyCount){
                int offset=k-baseCount;
                int rank=offset/12-2;
                if(rank>=127)++rank;
                if(rank>=220)++rank;
                i=baseCount+(offset%12)*400+rank;
            }
            auto category=filter.currentIndex();
            if(category==recentIndex){
                if(!recent.contains(QString::number(i)))continue;
            }else if((category==1&&!stars.contains(title(i)))||(category==2&&collection(i)!=-1)||
               (category>=3&&collection(i)!=category-3))continue;
            const int family=collection(i);

            if(!query.isEmpty()){
                auto& tags=searchTerms[i];
                if(tags.isNull()){
                    tags=title(i).toLower();
                    if(i>=sceneStart)tags+=" "+keywords[(i-sceneStart)/10];
                    else if(family<0){
                        tags+=" icon";
                        if(i>=legacyCount+26)tags+=" print design";
                        if(i>=legacyCount&&i<legacyCount+6)tags+=" shop business";
                        if(tags.contains("wedding"))tags+=" invitation বিয়ে शादी";
                    }else if(i>=baseCount+studyCount)tags+=" border frame wedding invitation";
                    else if(family==12||family==0)tags+=" flower wedding invitation lotus পদ্ম कमल";
                    else if(family==5||family==13||family==14)tags+=" textile weaving craft";
                    tags=tags.normalized(QString::NormalizationForm_C);
                }
                if(!std::all_of(query.begin(),query.end(),[&](auto& term){return tags.contains(term);}))continue;
            }
            ++entries;
            if(family>=0&&category==0&&grouped.isChecked()&&seen.contains(family))continue;
            seen.insert(family);
            matches.push_back(i);
        }
        if(filter.currentIndex()==recentIndex)
            std::sort(matches.begin(),matches.end(),[&](int a,int b){
                return recent.indexOf(QString::number(a))<recent.indexOf(QString::number(b));
            });
        int pages=std::max(1,(int(matches.size())+limit-1)/limit);
        page=std::clamp(page,0,pages-1);
        prev.setEnabled(page>0);next.setEnabled(page+1<pages);
        for(int row=page*limit;row<std::min(int(matches.size()),(page+1)*limit);++row){
            int i=matches[size_t(row)];
            QString cacheKey=QString::number(i)+colour.name(QColor::HexArgb)+(mono.isChecked()?"m":"c");
            auto thumbnail=[&]{
            if(auto* cached=thumbnails.object(cacheKey))return *cached;
            QPixmap icon(106,96);icon.fill(colour.lightness()>190?QColor("#292c38"):QColor("#f5f1eb"));
            QPainter painter(&icon);painter.setRenderHint(QPainter::Antialiasing);painter.translate(10,5);painter.scale(.86,.86);
            auto layer=library_art(i,colour,mono.isChecked());
            for(const auto& path:layer.vector.paths){
                auto c=path.fill?path.fill->color:path.stroke->color;
                auto color=QColor::fromRgbF(c.r,c.g,c.b);
                painter.setBrush(path.fill?QBrush(color):Qt::NoBrush);
                painter.setPen(path.stroke?QPen(color,path.stroke->width,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin):QPen(Qt::NoPen));
                painter.drawPath(curve(path));
            }
            painter.end();
            thumbnails.insert(cacheKey,new QPixmap(icon));
            return icon;
            };
            auto* item=new QListWidgetItem(thumbnail(),title(i),&list);item->setData(Qt::UserRole,i);
            if(selected==i)list.setCurrentItem(item);
        }
        if(list.count()&&!list.currentItem())list.setCurrentRow(0);
        count.setText(entries>int(matches.size())?
            QString("%1 groups · %2 entries · %3/%4").arg(matches.size()).arg(entries).arg(page+1).arg(pages):
            QString("%1 entries · Page %2 of %3").arg(matches.size()).arg(page+1).arg(pages));
        insert.setEnabled(list.count()>0);fav.setEnabled(list.count()>0);
    };
    connect(&list,&QListWidget::currentRowChanged,&d,[&]{fav.setText(current()>=0&&stars.contains(title(current()))?"★  Saved":"☆  Favourite");});
    connect(&fav,&QPushButton::clicked,&d,[&]{
        if(current()<0)return;
        auto key=title(current());
        if(!stars.removeAll(key))stars<<key;
        if(!settings_.set_preference("vector.favourites",stars.join(',').toStdString()))
            count.setText("Could not save favourites");
        else refresh();
    });
    connect(&prev,&QPushButton::clicked,&d,[&]{--page;refresh();});
    connect(&next,&QPushButton::clicked,&d,[&]{++page;refresh();});
    connect(&tint,&QPushButton::clicked,&d,[&]{
        auto chosen=QColorDialog::getColor(colour,&d,"Vector ink");
        if(chosen.isValid()){colour=chosen;refresh();}
    });
    connect(&search,&QLineEdit::textChanged,&d,[&]{page=0;refresh();});
    connect(&filter,&QComboBox::currentIndexChanged,&d,[&]{page=0;refresh();});
    connect(&grouped,&QCheckBox::toggled,&d,[&]{page=0;refresh();});
    connect(&mono,&QCheckBox::toggled,&d,refresh);
    connect(&insert,&QPushButton::clicked,&d,&QDialog::accept);
    connect(&list,&QListWidget::itemDoubleClicked,&d,&QDialog::accept);
    refresh();
    if(d.exec()!=QDialog::Accepted||current()<0)return;
    auto layer=library_art(current(),colour,mono.isChecked());
    auto token=QString::number(current());
    recent.removeAll(token);recent.prepend(token);
    if(!settings_.set_preference("vector.recent",recent.mid(0,32).join(',').toStdString()))
        statusBar()->showMessage("Could not save recent vectors",4000);
    double w=double(doc_.pixel_dimensions.width),h=double(doc_.pixel_dimensions.height),s=std::min(w,h)/300;
    if(current()>=baseCount+studyCount&&current()<legacyCount){
        layer.common.transform=Transform2d::scale(w/100,h/100);
    }else layer.common.transform=Transform2d::scale(s,s).compose(Transform2d::translate(w/2-50*s,h/2-50*s));
    insert_layer(std::move(layer));
}

bool library_test(const QString& dir){
    if(scenes.size()!=keywords.size())return false;
    for(int i=0;i<total();++i){
        auto layer=library_art(i,QColor("#38309f"),false);
        if(layer.vector.paths.empty())return false;
        for(auto& path:layer.vector.paths)if(path.segments.empty()||(!path.stroke&&!path.fill))return false;
        if(dir.isEmpty()||(i<sceneStart+120&&qEnvironmentVariableIsSet("OMEGA_NEW_VECTORS_ONLY")))continue;
        auto art=doc::Document::create_from_physical(layer.common.name,{100,100,PhysicalUnit::Pixels},96,96);
        art.root_layer_ids.push_back(layer.common.id);art.layers.emplace(layer.common.id,std::move(layer));
        auto file=QDir(dir).filePath(title(i)+".svg");
        if(QFileInfo::exists(file)||!formats::export_document(art,file.toStdU16String(),{formats::ExportFormat::Svg}))return false;
    }
    return true;
}
}
