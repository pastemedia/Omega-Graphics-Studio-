// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/adjustments.hpp"
#include "omega/compositor/develop_pipeline.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace omega::compositor {

namespace {

inline float clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

inline uint8_t to_u8(float v) {
    return static_cast<uint8_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L));
}

void rgb_to_hsl(float r, float g, float b, float& h, float& s, float& l) {
    const float mx = std::max({r, g, b});
    const float mn = std::min({r, g, b});
    l = (mx + mn) * 0.5f;
    const float d = mx - mn;
    if (d < 1e-6f) {
        h = 0.0f;
        s = 0.0f;
        return;
    }
    s = (l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
    if (mx == r) {
        h = (g - b) / d + (g < b ? 6.0f : 0.0f);
    } else if (mx == g) {
        h = (b - r) / d + 2.0f;
    } else {
        h = (r - g) / d + 4.0f;
    }
    h /= 6.0f;
}

float hue_to_rgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f) return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

void hsl_to_rgb(float h, float s, float l, float& r, float& g, float& b) {
    if (s < 1e-6f) {
        r = g = b = l;
        return;
    }
    const float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
    const float p = 2.0f * l - q;
    r = hue_to_rgb(p, q, h + 1.0f / 3.0f);
    g = hue_to_rgb(p, q, h);
    b = hue_to_rgb(p, q, h - 1.0f / 3.0f);
}

double param_num(const JsonValue& params, const char* key, double fallback) {
    if (const auto* v = params.find(key); v && v->is_number()) {
        return v->as_number(fallback);
    }
    return fallback;
}

} // namespace

void apply_adjustment(render::RenderSurface& surface, const doc::AdjustmentPayload& adj,
                      float opacity, const render::RenderSurface* mask_surface) {
    const float eff_op = clamp01(opacity);
    if (eff_op <= 0.0f || surface.width <= 0 || surface.height <= 0) {
        return;
    }
    const std::string& id = adj.filter_id;
    if (id == "develop") {
        DevelopPipeline::apply(surface, DevelopSettings::from_json(adj.parameters), opacity,
                               mask_surface);
        return;
    }

    // Precompute parameters once per adjustment pass.
    const float brightness = static_cast<float>(std::clamp(param_num(adj.parameters, "brightness", 0.0), -1.0, 1.0));
    const float contrast = static_cast<float>(std::clamp(param_num(adj.parameters, "contrast", 0.0), -1.0, 1.0));
    const float contrast_factor = 1.0f + contrast;

    const float stops = static_cast<float>(std::clamp(param_num(adj.parameters, "stops", 0.0), -4.0, 4.0));
    const float exp_mult = std::pow(2.0f, stops);
    const float exp_gamma = static_cast<float>(std::clamp(param_num(adj.parameters, "gamma", 1.0), 0.1, 4.0));

    const float in_black = static_cast<float>(std::clamp(param_num(adj.parameters, "in_black", 0.0), 0.0, 0.99));
    const float in_white = static_cast<float>(
        std::clamp(param_num(adj.parameters, "in_white", 1.0),
                   static_cast<double>(in_black) + 0.01, 1.0));
    const float out_black = static_cast<float>(std::clamp(param_num(adj.parameters, "out_black", 0.0), 0.0, 1.0));
    const float out_white = static_cast<float>(std::clamp(param_num(adj.parameters, "out_white", 1.0), 0.0, 1.0));

    const float hue_shift = static_cast<float>(param_num(adj.parameters, "hue_deg", 0.0) / 360.0);
    const float sat_delta = static_cast<float>(std::clamp(param_num(adj.parameters, "saturation", 0.0), -1.0, 1.0));
    const float light_delta = static_cast<float>(std::clamp(param_num(adj.parameters, "lightness", 0.0), -1.0, 1.0));

    const auto cutoff = float(std::clamp(param_num(adj.parameters,"cutoff",.5),0.,1.));
    const auto steps = float(std::round(std::clamp(param_num(adj.parameters,"levels",6.),2.,256.))-1.);
    std::array<float, 256> curve_lut{};
    bool has_lut = false;
    if (id == "curves") {
        if (const auto* lut_v = adj.parameters.find("lut"); lut_v && lut_v->is_array() && !lut_v->as_array().empty()) {
            const auto& arr = lut_v->as_array();
            for (std::size_t i = 0; i < 256; ++i) {
                const std::size_t idx = (i * (arr.size() - 1)) / 255U;
                curve_lut[i] = clamp01(static_cast<float>(arr[idx].as_number(static_cast<double>(i) / 255.0)));
            }
            has_lut = true;
        }
    }

    const std::size_t count =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t idx = i * 4U;
        const float a = static_cast<float>(surface.rgba8[idx + 3]) / 255.0f;
        if (a <= 0.0f) {
            continue;
        }
        float m = eff_op;
        if (mask_surface && mask_surface->rgba8.size() > idx + 3) {
            m *= static_cast<float>(mask_surface->rgba8[idx + 3]) / 255.0f;
        }
        if (m <= 0.0f) {
            continue;
        }

        // Unpremultiply
        const float orig_r = clamp01((static_cast<float>(surface.rgba8[idx + 0]) / 255.0f) / a);
        const float orig_g = clamp01((static_cast<float>(surface.rgba8[idx + 1]) / 255.0f) / a);
        const float orig_b = clamp01((static_cast<float>(surface.rgba8[idx + 2]) / 255.0f) / a);
        float r = orig_r;
        float g = orig_g;
        float b = orig_b;

        if (id == "brightness_contrast") {
            r = clamp01((r - 0.5f) * contrast_factor + 0.5f + brightness);
            g = clamp01((g - 0.5f) * contrast_factor + 0.5f + brightness);
            b = clamp01((b - 0.5f) * contrast_factor + 0.5f + brightness);
        } else if (id == "exposure") {
            const float inv_g = 1.0f / exp_gamma;
            r = clamp01(std::pow(clamp01(r * exp_mult), inv_g));
            g = clamp01(std::pow(clamp01(g * exp_mult), inv_g));
            b = clamp01(std::pow(clamp01(b * exp_mult), inv_g));
        } else if (id == "levels") {
            const float inv_g = 1.0f / exp_gamma;
            const auto lvl = [&](float c) {
                const float norm = clamp01((c - in_black) / (in_white - in_black));
                return clamp01(out_black + std::pow(norm, inv_g) * (out_white - out_black));
            };
            r = lvl(r);
            g = lvl(g);
            b = lvl(b);
        } else if (id == "curves" && has_lut) {
            r = curve_lut[static_cast<std::size_t>(to_u8(r))];
            g = curve_lut[static_cast<std::size_t>(to_u8(g))];
            b = curve_lut[static_cast<std::size_t>(to_u8(b))];
        } else if (id == "hue_saturation") {
            float h = 0.0f, s = 0.0f, l = 0.0f;
            rgb_to_hsl(r, g, b, h, s, l);
            h = std::fmod(h + hue_shift + 10.0f, 1.0f);
            s = clamp01(s * (1.0f + sat_delta));
            l = clamp01(l + light_delta);
            hsl_to_rgb(h, s, l, r, g, b);
        } else if (id == "monochrome" || id == "threshold") {
            float y = 0.2126f*r + 0.7152f*g + 0.0722f*b;
            if (id == "threshold") y = y>=cutoff ? 1.f : 0.f;
            r=g=b=y;
        } else if (id == "posterize") {
            auto quantize = [steps](float c){return std::round(c*steps)/steps;};
            r=quantize(r);g=quantize(g);b=quantize(b);
        } else if (id == "sepia") {
            r = clamp01(.393f*orig_r+.769f*orig_g+.189f*orig_b);
            g = clamp01(.349f*orig_r+.686f*orig_g+.168f*orig_b);
            b = clamp01(.272f*orig_r+.534f*orig_g+.131f*orig_b);
        } else if (id == "invert") {
            r = 1.0f - r;
            g = 1.0f - g;
            b = 1.0f - b;
        }

        // Blend by m = opacity * mask_alpha and re-premultiply
        const float out_r = orig_r + (r - orig_r) * m;
        const float out_g = orig_g + (g - orig_g) * m;
        const float out_b = orig_b + (b - orig_b) * m;
        surface.rgba8[idx + 0] = to_u8(out_r * a);
        surface.rgba8[idx + 1] = to_u8(out_g * a);
        surface.rgba8[idx + 2] = to_u8(out_b * a);
    }
}

} // namespace omega::compositor
