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
            auto readRegion=[](const JsonValue* obj,MaskRegion& m){
                auto number=[&](const char* key,double fallback,double lo,double hi){
                    auto v=obj->find(key);
                    return v?std::clamp(v->as_number(fallback),lo,hi):fallback;
                };
                m.shape=int(number("shape",0,0,4));
                m.cx=number("cx",50,0,100);m.cy=number("cy",50,0,100);
                m.rx=number("rx",35,1,150);m.ry=number("ry",35,1,150);
                m.soft=number("soft",30,0,100);m.angle=number("angle",0,-180,180);
                if(auto v=obj->find("inverse"))m.inverse=v->as_bool(false);
                m.operation=int(number("operation",0,0,2));
                if(auto data=obj->find("stroke");m.shape==4&&data&&data->is_array()){
                    const auto& points=data->as_array();
                    for(size_t i=1;i<points.size()&&m.stroke.size()<MaskRegion::pointLimit;i+=2)
                        m.stroke.push_back({std::clamp(points[i-1].as_number(),-1.e8,1.e8),
                                            std::clamp(points[i].as_number(),-1.e8,1.e8)});
                }
                return Rect2d{number("x",0,-1e8,1e8),number("y",0,-1e8,1e8),
                              number("w",1,1,1e8),number("h",1,1,1e8)};
            };
            auto& mask=recipe.mask;
            mask.frame=readRegion(obj,mask);
            if(auto more=obj->find("regions");more&&more->is_array()){
                for(const auto& region:more->as_array()){
                    if(mask.additional.size()+1>=FilterMask::limit)break;
                    if(region.is_object())readRegion(&region,mask.additional.emplace_back());
                }
            }
        }
        return recipe;
    }
    JsonValue json() const {
        auto j=grade.to_json();
        j["amount"]=amount;
        j["zone"]=zone;
        j["enabled"]=enabled;
        if(mask.active()){
            auto encode=[](const MaskRegion& r){
                auto obj=JsonValue::make_object();
                obj["shape"]=r.shape;obj["cx"]=r.cx;obj["cy"]=r.cy;
                obj["rx"]=r.rx;obj["ry"]=r.ry;obj["soft"]=r.soft;
                obj["angle"]=r.angle;obj["inverse"]=r.inverse;
                obj["operation"]=r.operation;
                if(r.shape==4){
                    auto points=JsonValue::make_array();
                    for(auto p:r.stroke){
                        points.as_array().emplace_back(p.x);
                        points.as_array().emplace_back(p.y);
                    }
                    obj["stroke"]=std::move(points);
                }
                return obj;
            };
            auto obj=encode(mask);
            if(!mask.additional.empty()){
                auto more=JsonValue::make_array();
                for(const auto& r:mask.additional)more.as_array().push_back(encode(r));
                obj["regions"]=std::move(more);
            }
            obj["x"]=mask.frame.x;obj["y"]=mask.frame.y;
            obj["w"]=mask.frame.w;obj["h"]=mask.frame.h;
            j["filterMask"]=std::move(obj);
        }
        return j;
    }
    void apply(render::RenderSurface& image,Transform2d deviceToLayer={}) const {
        if (!enabled || amount<=0 || grade.is_identity()) return;
        DevelopPipeline::apply(image,grade,float(amount/100),nullptr,zone,mask.active()?&mask:nullptr,deviceToLayer);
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
