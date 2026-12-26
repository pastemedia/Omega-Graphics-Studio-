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
        DevelopPipeline::apply(image,grade,float(amount/100),nullptr,zone);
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
    void apply(render::RenderSurface& image) const {
        for (const auto& step:items) step.apply(image);
    }
};
}
