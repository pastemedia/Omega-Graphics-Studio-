// SPDX-License-Identifier: GPL-3.0-or-later
// Same fixture builds against RC6 and RC7 for pixel and timing comparisons.
#include "omega/compositor/photo_recipe.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
int main(int argc,char** argv){
    using namespace omega;
    render::RenderSurface original(2560,1440);
    uint32_t seed=42;
    auto random=[&](){seed=1664525U*seed+1013904223U;return seed>>24;};
    for(size_t i=0;i<original.rgba8.size();i+=4){
        unsigned a=random();
        original.rgba8[i+3]=uint8_t(a);
        for(size_t c=0;c<3;c++)original.rgba8[i+c]=uint8_t(random()*a/255);
    }
    compositor::PhotoRecipe filters[3];
    filters[0].grade.exposure_ev=.6;
    filters[1].grade.saturation=40;
    filters[2].grade.contrast=-25;
    for(int i=0;i<3;i++)filters[i].zone=i+1;
    for(int j=0;j<6;j++){
        auto img=original;
        auto start=std::chrono::steady_clock::now();
        for(auto& f:filters)f.apply(img);
        double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(j)std::printf("%.3f\n",ms);
        if(j==5&&argc==2){
            std::ofstream file(argv[1],std::ios::binary);
            file.write(reinterpret_cast<const char*>(img.rgba8.data()),std::streamsize(img.rgba8.size()));
            if(!file)return 1;
        }
    }
}
