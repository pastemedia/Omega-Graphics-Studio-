// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "omega/compositor/develop_pipeline.hpp"
#include <algorithm>
#include <cmath>

namespace omega::compositor {
// Stored in LayerCommon::extra_metadata. The isolated layer is premultiplied,
// so a hue/tonal correction must not change the layer's coverage.
struct PhotoRecipe {
    static constexpr const char* key="omega.photo.v1";
    DevelopSettings grade;
    double amount=100;
    int zone=0; // all, shadows, midtones, highlights
    bool enabled=true;

    static PhotoRecipe read(const JsonValue& json) {
        PhotoRecipe recipe;
        recipe.grade=DevelopSettings::from_json(json);
        // View-dependent effects belong to the document Develop pipeline.
        recipe.grade.vignette=0;
        recipe.grade.clarity=0;
        if (auto v=json.find("amount")) recipe.amount=std::clamp(v->as_number(100),0.,100.);
        if (auto v=json.find("zone")) recipe.zone=int(std::clamp(v->as_number(0),0.,3.));
        if (auto v=json.find("enabled")) recipe.enabled=v->as_bool(true);
        return recipe;
    }
    JsonValue json() const {
        auto j=grade.to_json();
        j["amount"]=amount;
        j["zone"]=zone;
        j["enabled"]=enabled;
        return j;
    }
    void apply(render::RenderSurface& image) const {
        if (!enabled || amount<=0 || grade.is_identity()) return;
        if (!zone) {
            DevelopPipeline::apply(image,grade,float(amount/100));
            return;
        }
        render::RenderSurface mask(image.width,image.height);
        for (size_t i=0;i+3<image.rgba8.size();i+=4) {
            const auto* p=image.rgba8.data()+i;
            if (!p[3]) continue;
            const double y=std::min(1.,(54*p[0]+183*p[1]+19*p[2])/(256.*p[3]));
            double w=zone==1?std::max(0.,1-2*y):zone==3?std::max(0.,2*y-1):1-std::abs(2*y-1);
            mask.rgba8[i+3]=uint8_t(std::lround(255*w*w*(3-2*w)));
        }
        DevelopPipeline::apply(image,grade,float(amount/100),&mask);
    }
};
}
