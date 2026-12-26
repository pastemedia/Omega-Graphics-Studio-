// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/develop_pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <thread>
#include <system_error>

namespace omega::compositor {

namespace {

constexpr double kEps = 1e-6;

inline float clamp01(float v) noexcept {
    return std::clamp(v, 0.0f, 1.0f);
}

inline uint8_t to_u8(float v) noexcept {
    return static_cast<uint8_t>(std::clamp(std::lround(clamp01(v) * 255.0f), 0L, 255L));
}

double read_num(const JsonValue& j, std::string_view key, double fallback) {
    if (const auto* v = j.find(key); v && v->is_number()) {
        return v->as_number(fallback);
    }
    return fallback;
}

void hue_to_unit_rgb(float hue_deg, float& r, float& g, float& b) noexcept {
    float h = std::fmod(hue_deg, 360.0f);
    if (h < 0.0f) h += 360.0f;
    const float h6 = h / 60.0f;
    const float f = h6 - std::floor(h6);
    const int sector = static_cast<int>(std::floor(h6)) % 6;
    switch (sector) {
    case 0: r = 1.0f; g = f; b = 0.0f; break;
    case 1: r = 1.0f - f; g = 1.0f; b = 0.0f; break;
    case 2: r = 0.0f; g = 1.0f; b = f; break;
    case 3: r = 0.0f; g = 1.0f - f; b = 1.0f; break;
    case 4: r = f; g = 0.0f; b = 1.0f; break;
    default: r = 1.0f; g = 0.0f; b = 1.0f - f; break;
    }
}

} // namespace

bool DevelopSettings::is_identity() const noexcept {
    return std::abs(temperature) < kEps && std::abs(tint) < kEps &&
           std::abs(exposure_ev) < kEps && std::abs(contrast) < kEps &&
           std::abs(highlights) < kEps && std::abs(shadows) < kEps &&
           std::abs(whites) < kEps && std::abs(blacks) < kEps &&
           std::abs(clarity) < kEps && std::abs(vibrance) < kEps &&
           std::abs(saturation) < kEps && std::abs(split_shadow_sat) < kEps &&
           std::abs(split_highlight_sat) < kEps && std::abs(vignette) < kEps;
}

JsonValue DevelopSettings::to_json() const {
    JsonValue obj = JsonValue::make_object();
    obj["temperature"] = temperature;
    obj["tint"] = tint;
    obj["exposure_ev"] = exposure_ev;
    obj["contrast"] = contrast;
    obj["highlights"] = highlights;
    obj["shadows"] = shadows;
    obj["whites"] = whites;
    obj["blacks"] = blacks;
    obj["clarity"] = clarity;
    obj["vibrance"] = vibrance;
    obj["saturation"] = saturation;
    obj["split_shadow_hue"] = split_shadow_hue;
    obj["split_shadow_sat"] = split_shadow_sat;
    obj["split_highlight_hue"] = split_highlight_hue;
    obj["split_highlight_sat"] = split_highlight_sat;
    obj["vignette"] = vignette;
    return obj;
}

DevelopSettings DevelopSettings::from_json(const JsonValue& j) {
    DevelopSettings s;
    if (!j.is_object()) return s;
    s.temperature = std::clamp(read_num(j, "temperature", 0.0), -100.0, 100.0);
    s.tint = std::clamp(read_num(j, "tint", 0.0), -100.0, 100.0);
    s.exposure_ev = std::clamp(read_num(j, "exposure_ev", 0.0), -5.0, 5.0);
    s.contrast = std::clamp(read_num(j, "contrast", 0.0), -100.0, 100.0);
    s.highlights = std::clamp(read_num(j, "highlights", 0.0), -100.0, 100.0);
    s.shadows = std::clamp(read_num(j, "shadows", 0.0), -100.0, 100.0);
    s.whites = std::clamp(read_num(j, "whites", 0.0), -100.0, 100.0);
    s.blacks = std::clamp(read_num(j, "blacks", 0.0), -100.0, 100.0);
    s.clarity = std::clamp(read_num(j, "clarity", 0.0), -100.0, 100.0);
    s.vibrance = std::clamp(read_num(j, "vibrance", 0.0), -100.0, 100.0);
    s.saturation = std::clamp(read_num(j, "saturation", 0.0), -100.0, 100.0);
    s.split_shadow_hue = std::clamp(read_num(j, "split_shadow_hue", 220.0), 0.0, 360.0);
    s.split_shadow_sat = std::clamp(read_num(j, "split_shadow_sat", 0.0), 0.0, 100.0);
    s.split_highlight_hue = std::clamp(read_num(j, "split_highlight_hue", 45.0), 0.0, 360.0);
    s.split_highlight_sat = std::clamp(read_num(j, "split_highlight_sat", 0.0), 0.0, 100.0);
    s.vignette = std::clamp(read_num(j, "vignette", 0.0), -100.0, 100.0);
    return s;
}

std::vector<DevelopPreset> DevelopPipeline::presets() {
    DevelopSettings neutral{};

    DevelopSettings vivid{};
    vivid.contrast = 22.0;
    vivid.highlights = -25.0;
    vivid.shadows = 20.0;
    vivid.clarity = 28.0;
    vivid.vibrance = 35.0;
    vivid.saturation = 8.0;

    DevelopSettings portrait{};
    portrait.temperature = 10.0;
    portrait.exposure_ev = 0.2;
    portrait.highlights = -18.0;
    portrait.shadows = 25.0;
    portrait.clarity = -15.0;
    portrait.vibrance = 12.0;
    portrait.vignette = -12.0;

    DevelopSettings cinema{};
    cinema.contrast = 15.0;
    cinema.blacks = 12.0;
    cinema.highlights = -20.0;
    cinema.saturation = -18.0;
    cinema.split_shadow_hue = 205.0;
    cinema.split_shadow_sat = 22.0;
    cinema.split_highlight_hue = 38.0;
    cinema.split_highlight_sat = 18.0;
    cinema.vignette = -28.0;

    DevelopSettings bw{};
    bw.contrast = 45.0;
    bw.highlights = -15.0;
    bw.shadows = -10.0;
    bw.whites = 20.0;
    bw.blacks = -22.0;
    bw.clarity = 35.0;
    bw.saturation = -100.0;

    DevelopSettings warm_print{};
    warm_print.temperature = 18.0;
    warm_print.tint = 4.0;
    warm_print.contrast = 12.0;
    warm_print.highlights = -12.0;
    warm_print.whites = -8.0;
    warm_print.vibrance = 18.0;

    return {
        {"neutral", "Neutral / Reset", "Core", neutral},
        {"vivid-landscape", "Vivid Landscape", "Color", vivid},
        {"portrait-soft", "Portrait Soft", "Portrait", portrait},
        {"cinematic-matte", "Cinematic Matte", "Film", cinema},
        {"high-contrast-bw", "High-Contrast B&W", "Monochrome", bw},
        {"warm-print-press", "Warm Print Press", "Prepress", warm_print},
    };
}

std::optional<DevelopPreset> DevelopPipeline::find_preset(std::string_view id) {
    for (auto& p : presets()) {
        if (p.id == id) return p;
    }
    return std::nullopt;
}

HistogramData DevelopPipeline::compute_histogram(const render::RenderSurface& surface) {
    HistogramData h{};
    if (surface.width <= 0 || surface.height <= 0) return h;
    const std::size_t n =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height);
    if (surface.rgba8.size() < n * 4U) return h;

    uint64_t clipped_low = 0;
    uint64_t clipped_high = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = i * 4U;
        const uint8_t a = surface.rgba8[idx + 3U];
        if (a == 0) continue;

        uint8_t r = surface.rgba8[idx + 0U];
        uint8_t g = surface.rgba8[idx + 1U];
        uint8_t b = surface.rgba8[idx + 2U];
        if (a < 255) {
            const float inv = 255.0f / static_cast<float>(a);
            r = static_cast<uint8_t>(std::clamp(std::lround(r * inv), 0L, 255L));
            g = static_cast<uint8_t>(std::clamp(std::lround(g * inv), 0L, 255L));
            b = static_cast<uint8_t>(std::clamp(std::lround(b * inv), 0L, 255L));
        }
        const uint8_t y = static_cast<uint8_t>(
            std::clamp(std::lround(0.2126f * r + 0.7152f * g + 0.0722f * b), 0L, 255L));

        ++h.r[r];
        ++h.g[g];
        ++h.b[b];
        ++h.luma[y];
        ++h.total_pixels;
        if (y <= 1) ++clipped_low;
        if (y >= 254) ++clipped_high;
    }

    for (std::size_t bin = 1; bin < 255; ++bin) {
        h.max_count = std::max({h.max_count, h.r[bin], h.g[bin], h.b[bin], h.luma[bin]});
    }
    if (h.max_count == 0) {
        for (std::size_t bin = 0; bin < 256; ++bin) {
            h.max_count = std::max({h.max_count, h.r[bin], h.g[bin], h.b[bin], h.luma[bin]});
        }
    }
    if (h.total_pixels > 0) {
        h.clipped_shadows_pct =
            100.0 * static_cast<double>(clipped_low) / static_cast<double>(h.total_pixels);
        h.clipped_highlights_pct =
            100.0 * static_cast<double>(clipped_high) / static_cast<double>(h.total_pixels);
    }
    return h;
}

void MaskSampler::Part::index(size_t begin,size_t end){
    const auto& points=region.stroke;
    auto p=points[begin];
    const size_t slot=branches.size();
    Branch box{p.x,p.y,p.x,p.y,begin,end,0};
    for(size_t i=begin+1;i<=end;++i){
        box.left=std::min(box.left,points[i].x);
        box.right=std::max(box.right,points[i].x);
        box.top=std::min(box.top,points[i].y);
        box.bottom=std::max(box.bottom,points[i].y);
    }
    branches.push_back(box);
    if(end-begin>6){
        const auto mid=(begin+end)/2;
        index(begin,mid);
        index(mid,end);
    }
    branches[slot].next=branches.size();
}

MaskSampler::MaskSampler(const FilterMask* mask,Transform2d deviceToLayer){
    if(!mask||!mask->active())return;
    const auto frame=mask->frame;
    auto append=[&](const MaskRegion& r){
        auto& part=parts_.emplace_back();
        part.region=r;
        if(r.shape==4){
            const double radius=std::max(1.e-6,std::min(frame.w,frame.h)*r.rx/100);
            part.map=deviceToLayer.compose(Transform2d::translate(-frame.x,-frame.y))
                .compose(Transform2d::scale(1/radius,1/radius));
            auto& points=part.region.stroke;
            for(auto& p:points){p.x*=frame.w/radius;p.y*=frame.h/radius;}
            if(!points.empty())part.index(0,points.size()-1);
        }else{
            const auto origin=Transform2d::translate(-frame.x-frame.w*r.cx/100,-frame.y-frame.h*r.cy/100);
            part.map=deviceToLayer.compose(origin).compose(Transform2d::rotate(-r.angle*std::acos(-1.)/180))
                .compose(Transform2d::scale(100/(frame.w*r.rx),100/(frame.h*r.ry)));
        }
    };
    append(*mask);
    for(const auto& region:mask->additional)append(region);
}

double MaskSampler::Part::coverage(double x,double y) const {
    const auto& r=region;
    if(!r.shape)return 1;
    const auto p=map.map_point(x,y);
    double distance=p.x;
    if(r.shape==1)distance=std::sqrt(p.x*p.x+p.y*p.y);
    if(r.shape==2)distance=std::max(std::abs(p.x),std::abs(p.y));
    if(r.shape==4){
        if(branches.empty())return 0;
        double best=1;
        for(size_t i=0;i<branches.size()&&best>0;){
            const auto& box=branches[i];
            if(p.x<box.left-1||p.x>box.right+1||p.y<box.top-1||p.y>box.bottom+1){
                i=box.next;continue;
            }
            if(++i!=box.next)continue;
            for(size_t j=box.begin;j<std::max(box.end,box.begin+1);++j){
                const auto a=r.stroke[j],b=r.stroke[std::min(j+1,box.end)];
                const double dx=b.x-a.x,dy=b.y-a.y;
                const double u=p.x-a.x,v=p.y-a.y;
                const double t=std::clamp((u*dx+v*dy)/std::max(1e-16,dx*dx+dy*dy),0.,1.);
                const double ex=u-t*dx,ey=v-t*dy;
                best=std::min(best,ex*ex+ey*ey);
            }
        }
        distance=std::sqrt(best);
    }
    const double width=r.soft/100.;
    double v=width==0?(distance<1?1.:0.):std::clamp((1-distance)/width,0.,1.);
    if(r.shape==3)v=std::clamp((1-distance)*.5,0.,1.);
    v=v*v*(3-2*v);
    return r.inverse?1-v:v;
}

double MaskSampler::coverage(double x,double y) const {
    if(parts_.empty())return 1;
    double value=parts_[0].coverage(x,y);
    for(size_t i=1;i<parts_.size();++i){
        const auto& part=parts_[i];
        const double v=part.coverage(x,y);
        switch(part.region.operation){
        case 1:value*=1-v;break;
        case 2:value*=v;break;
        default:value=std::max(value,v);
        }
    }
    return value;
}

void DevelopPipeline::apply(render::RenderSurface& surface, const DevelopSettings& settings,
                            float opacity, const render::RenderSurface* mask, int zone,
                            const FilterMask* spatial, Transform2d deviceToLayer) {
    const MaskSampler sampling(spatial,deviceToLayer);
    const float eff_op = clamp01(opacity);
    if (eff_op <= 0.0f || settings.is_identity() || surface.width <= 0 || surface.height <= 0) {
        return;
    }
    const int32_t w = surface.width;
    const int32_t h = surface.height;
    const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (surface.rgba8.size() < n * 4U) return;

    const float temp = static_cast<float>(std::clamp(settings.temperature, -100.0, 100.0) / 100.0);
    const float tint = static_cast<float>(std::clamp(settings.tint, -100.0, 100.0) / 100.0);
    const float wb_r = std::max(0.2f, 1.0f + temp * 0.25f + tint * 0.08f);
    const float wb_g = std::max(0.2f, 1.0f - tint * 0.14f);
    const float wb_b = std::max(0.2f, 1.0f - temp * 0.25f + tint * 0.08f);

    const float exp_mult = std::pow(2.0f, static_cast<float>(std::clamp(settings.exposure_ev, -5.0, 5.0)));
    const float contrast_k = static_cast<float>(std::clamp(settings.contrast, -100.0, 100.0) / 100.0);
    const float highlights_k = static_cast<float>(std::clamp(settings.highlights, -100.0, 100.0) / 100.0) * 0.45f;
    const float shadows_k = static_cast<float>(std::clamp(settings.shadows, -100.0, 100.0) / 100.0) * 0.45f;
    const float whites_k = static_cast<float>(std::clamp(settings.whites, -100.0, 100.0) / 100.0) * 0.25f;
    const float blacks_k = static_cast<float>(std::clamp(settings.blacks, -100.0, 100.0) / 100.0) * 0.25f;
    const float clarity_k = static_cast<float>(std::clamp(settings.clarity, -100.0, 100.0) / 100.0) * 0.65f;
    const float vib_k = static_cast<float>(std::clamp(settings.vibrance, -100.0, 100.0) / 100.0);
    const float sat_k = static_cast<float>(std::clamp(settings.saturation, -100.0, 100.0) / 100.0);
    const float vig_k = static_cast<float>(std::clamp(settings.vignette, -100.0, 100.0) / 100.0) * 0.65f;

    float sh_r = 0.0f, sh_g = 0.0f, sh_b = 0.0f;
    float hi_r = 0.0f, hi_g = 0.0f, hi_b = 0.0f;
    const float sh_sat = static_cast<float>(std::clamp(settings.split_shadow_sat, 0.0, 100.0) / 100.0) * 0.30f;
    const float hi_sat = static_cast<float>(std::clamp(settings.split_highlight_sat, 0.0, 100.0) / 100.0) * 0.30f;
    if (sh_sat > 0.0f) hue_to_unit_rgb(static_cast<float>(settings.split_shadow_hue), sh_r, sh_g, sh_b);
    if (hi_sat > 0.0f) hue_to_unit_rgb(static_cast<float>(settings.split_highlight_hue), hi_r, hi_g, hi_b);

    // Optional luminance snapshot for 3x3 local contrast (clarity)
    std::vector<float> orig_luma;
    const bool use_clarity = std::abs(clarity_k) > 1e-4f && w >= 3 && h >= 3;
    if (use_clarity) {
        orig_luma.resize(n, 0.0f);
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t idx = i * 4U;
            const float a = static_cast<float>(surface.rgba8[idx + 3U]) / 255.0f;
            if (a <= 0.0f) continue;
            const float inv = 1.0f / (a * 255.0f);
            const float r = clamp01(surface.rgba8[idx + 0U] * inv);
            const float g = clamp01(surface.rgba8[idx + 1U] * inv);
            const float b = clamp01(surface.rgba8[idx + 2U] * inv);
            orig_luma[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        }
    }

    const float half_w = static_cast<float>(w) * 0.5f;
    const float half_h = static_cast<float>(h) * 0.5f;
    const float inv_hw = half_w > 0.0f ? 1.0f / half_w : 0.0f;
    const float inv_hh = half_h > 0.0f ? 1.0f / half_h : 0.0f;

    // Snapshot above is immutable. Workers write disjoint scanlines, preserving
    // scalar rounding and the same clarity neighbourhood at every boundary.
    const auto rows=[&](int32_t first,int32_t last) {
    for (int32_t y = first; y < last; ++y) {
        const float ny = (static_cast<float>(y) + 0.5f - half_h) * inv_hh;
        for (int32_t x = 0; x < w; ++x) {
            const std::size_t i =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
            const std::size_t idx = i * 4U;
            const float a = static_cast<float>(surface.rgba8[idx + 3U]) / 255.0f;
            if (a <= 0.0f) continue;

            float m = eff_op;
            if(spatial){
                m*=float(sampling.coverage(x+.5,y+.5));
                if(m<=0)continue;
            }
            if (zone) {
                const auto* p=surface.rgba8.data()+idx;
                const double lum=std::min(1.,(54*p[0]+183*p[1]+19*p[2])/(256.*p[3]));
                const double weight=zone==1?std::max(0.,1-2*lum):zone==3?std::max(0.,2*lum-1):1-std::abs(2*lum-1);
                // Match the byte precision of the original separate mask pass.
                m*=static_cast<float>(std::lround(255*weight*weight*(3-2*weight)))/255.0f;
                if (m<=0) continue;
            }
            if (mask && mask->width == w && mask->height == h && mask->rgba8.size() >= n * 4U) {
                m *= static_cast<float>(mask->rgba8[idx + 3U]) / 255.0f;
                if (m <= 0.0f) continue;
            }

            const float inv = 1.0f / (a * 255.0f);
            const float sr = clamp01(surface.rgba8[idx + 0U] * inv);
            const float sg = clamp01(surface.rgba8[idx + 1U] * inv);
            const float sb = clamp01(surface.rgba8[idx + 2U] * inv);

            // 1. White balance & exposure EV
            float r = sr * wb_r * exp_mult;
            float g = sg * wb_g * exp_mult;
            float b = sb * wb_b * exp_mult;

            // 2. Smooth highlights / shadows / whites / blacks tonal weighting
            float luma = clamp01(0.2126f * r + 0.7152f * g + 0.0722f * b);
            const float shadow_w = (1.0f - luma) * (1.0f - luma);
            const float hi_w = luma * luma;
            const float black_w = shadow_w * shadow_w;
            const float white_w = hi_w * hi_w;
            const float tone_delta = shadows_k * shadow_w + highlights_k * hi_w +
                                     blacks_k * black_w + whites_k * white_w;
            r += tone_delta;
            g += tone_delta;
            b += tone_delta;

            // 3. Contrast (smooth S-curve around midpoint 0.5)
            if (std::abs(contrast_k) > 1e-4f) {
                const float cf = 1.0f + contrast_k * 0.85f;
                r = (r - 0.5f) * cf + 0.5f;
                g = (g - 0.5f) * cf + 0.5f;
                b = (b - 0.5f) * cf + 0.5f;
            }

            // 4. Local-contrast clarity (3x3 unsharp mask weighted to midtones)
            if (use_clarity) {
                const int32_t y0 = std::max(0, y - 1);
                const int32_t y1 = std::min(h - 1, y + 1);
                const int32_t x0 = std::max(0, x - 1);
                const int32_t x1 = std::min(w - 1, x + 1);
                float sum = 0.0f;
                float cnt = 0.0f;
                for (int32_t ky = y0; ky <= y1; ++ky) {
                    const std::size_t row_off = static_cast<std::size_t>(ky) * static_cast<std::size_t>(w);
                    for (int32_t kx = x0; kx <= x1; ++kx) {
                        sum += orig_luma[row_off + static_cast<std::size_t>(kx)];
                        cnt += 1.0f;
                    }
                }
                const float local_mean = sum / std::max(1.0f, cnt);
                const float mid_w = 1.0f - std::abs(orig_luma[i] - 0.5f) * 2.0f;
                const float detail = (orig_luma[i] - local_mean) * clarity_k * std::max(0.0f, mid_w);
                r += detail;
                g += detail;
                b += detail;
            }

            r = clamp01(r);
            g = clamp01(g);
            b = clamp01(b);

            // 5. Vibrance (protects already-saturated colors) + Saturation
            luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            const float mx = std::max({r, g, b});
            const float mn = std::min({r, g, b});
            const float cur_sat = mx - mn;
            const float vib_mult = 1.0f + vib_k * (1.0f - cur_sat);
            const float sat_mult = std::max(0.0f, (1.0f + sat_k) * vib_mult);
            r = luma + (r - luma) * sat_mult;
            g = luma + (g - luma) * sat_mult;
            b = luma + (b - luma) * sat_mult;

            // 6. Split toning
            if (sh_sat > 0.0f) {
                const float sw = (1.0f - luma) * sh_sat;
                r = r * (1.0f - sw) + sh_r * sw;
                g = g * (1.0f - sw) + sh_g * sw;
                b = b * (1.0f - sw) + sh_b * sw;
            }
            if (hi_sat > 0.0f) {
                const float hw = luma * hi_sat;
                r = r * (1.0f - hw) + hi_r * hw;
                g = g * (1.0f - hw) + hi_g * hw;
                b = b * (1.0f - hw) + hi_b * hw;
            }

            // 7. Radial vignette
            if (std::abs(vig_k) > 1e-4f) {
                const float nx = (static_cast<float>(x) + 0.5f - half_w) * inv_hw;
                const float dist2 = std::min(2.0f, nx * nx + ny * ny);
                const float falloff = std::clamp((dist2 - 0.35f) / 1.65f, 0.0f, 1.0f);
                const float gain = std::max(0.15f, 1.0f + vig_k * falloff * falloff);
                r *= gain;
                g *= gain;
                b *= gain;
            }

            const float out_r = clamp01(sr + (clamp01(r) - sr) * m);
            const float out_g = clamp01(sg + (clamp01(g) - sg) * m);
            const float out_b = clamp01(sb + (clamp01(b) - sb) * m);
            surface.rgba8[idx + 0U] = to_u8(out_r * a);
            surface.rgba8[idx + 1U] = to_u8(out_g * a);
            surface.rgba8[idx + 2U] = to_u8(out_b * a);
        }
    }
    };
    if (n<512U*1024U || h<8) return rows(0,h);
    const int parts=int(std::clamp(std::thread::hardware_concurrency(),1U,4U));
    std::array<std::jthread,3> jobs;
    int first=0;
    for (int i=1;i<parts;++i) {
        const int last=int(int64_t(h)*i/parts);
        try {
            jobs[size_t(i-1)]=std::jthread(rows,first,last);
        } catch (const std::system_error&) {
            break; // Process all unscheduled rows on the calling thread.
        }
        first=last;
    }
    rows(first,h);
}

} // namespace omega::compositor
