// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "omega/compositor/develop_pipeline.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace omega::compositor {
// Stored in LayerCommon::extra_metadata. The isolated layer is premultiplied,
// so a hue/tonal correction must not change the layer's coverage.
struct PhotoRecipe {
    static constexpr const char* key="omega.photo.v1";
    DevelopSettings grade;
    double amount=100;
    int zone=0; // all, shadows, midtones, highlights
    bool enabled=true;
    FilterMask mask;

    static PhotoRecipe read(const JsonValue& json) {
        PhotoRecipe recipe;
        recipe.grade=DevelopSettings::from_json(json);
        // View-dependent effects belong to the document Develop pipeline.
        recipe.grade.vignette=0;
        recipe.grade.clarity=0;
        if (auto v=json.find("amount")) recipe.amount=std::clamp(v->as_number(100),0.,100.);
        if (auto v=json.find("zone")) recipe.zone=int(std::clamp(v->as_number(0),0.,3.));
        if (auto v=json.find("enabled")) recipe.enabled=v->as_bool(true);
        if(auto obj=json.find("filterMask");obj&&obj->is_object()){
            auto& m=recipe.mask;
            auto number=[&](const char* key,double fallback,double lo,double hi){
                auto v=obj->find(key);
                return v?std::clamp(v->as_number(fallback),lo,hi):fallback;
            };
            m.shape=int(number("shape",0,0,3));
            m.cx=number("cx",50,0,100);m.cy=number("cy",50,0,100);
            m.rx=number("rx",35,1,150);m.ry=number("ry",35,1,150);
            m.soft=number("soft",30,0,100);m.angle=number("angle",0,-180,180);
            if(auto v=obj->find("inverse"))m.inverse=v->as_bool(false);
            m.frame={number("x",0,-1e8,1e8),number("y",0,-1e8,1e8),
                     number("w",1,1,1e8),number("h",1,1,1e8)};
        }
        return recipe;
    }
    JsonValue json() const {
        auto j=grade.to_json();
        j["amount"]=amount;
        j["zone"]=zone;
        j["enabled"]=enabled;
        if(mask.shape){
            auto obj=JsonValue::make_object();
            obj["shape"]=mask.shape;obj["cx"]=mask.cx;obj["cy"]=mask.cy;
            obj["rx"]=mask.rx;obj["ry"]=mask.ry;obj["soft"]=mask.soft;
            obj["angle"]=mask.angle;obj["inverse"]=mask.inverse;
            obj["x"]=mask.frame.x;obj["y"]=mask.frame.y;
            obj["w"]=mask.frame.w;obj["h"]=mask.frame.h;
            j["filterMask"]=std::move(obj);
        }
        return j;
    }
    void apply(render::RenderSurface& image,Transform2d deviceToLayer={}) const {
        if (!enabled || amount<=0 || grade.is_identity()) return;
        DevelopPipeline::apply(image,grade,float(amount/100),nullptr,zone,mask.shape?&mask:nullptr,deviceToLayer);
    }
};

// The first step retains the original single-grade representation.
struct PhotoStack {
    static constexpr size_t limit=12;
    std::vector<PhotoRecipe> items{PhotoRecipe{}};
    static PhotoStack read(const JsonValue& j) {
        PhotoStack result;
        result.items.front()=PhotoRecipe::read(j);
        if (auto more=j.find("following");more && more->is_array()) {
            for (const auto& item:more->as_array()) {
                if (result.items.size()>=limit) break;
                if (item.is_object()) result.items.push_back(PhotoRecipe::read(item));
            }
        }
        return result;
    }
    JsonValue json() const {
        auto j=items.front().json();
        if (items.size()>1) {
            auto more=JsonValue::make_array();
            for (size_t i=1;i<items.size();++i) more.as_array().push_back(items[i].json());
            j["following"]=std::move(more);
        }
        return j;
    }
    void apply(render::RenderSurface& image,Transform2d deviceToLayer={}) const {
        for (const auto& step:items) step.apply(image,deviceToLayer);
    }
};
}
