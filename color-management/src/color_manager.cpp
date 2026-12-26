// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/color/color_manager.hpp"

#include "omega/render/render_backend.hpp"

#ifdef OMEGA_HAS_LCMS2
#include <lcms2.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

namespace omega::color {

namespace {

using Mat3 = std::array<std::array<double, 3>, 3>;
using Vec3 = std::array<double, 3>;

constexpr double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }

Vec3 mul(const Mat3& m, const Vec3& v) noexcept {
    return Vec3{
        m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
        m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
        m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2],
    };
}

Mat3 invert_mat3(const Mat3& m) noexcept {
    const double a = m[0][0], b = m[0][1], c = m[0][2];
    const double d = m[1][0], e = m[1][1], f = m[1][2];
    const double g = m[2][0], h = m[2][1], i = m[2][2];

    const double A = (e * i - f * h);
    const double B = -(d * i - f * g);
    const double C = (d * h - e * g);
    const double D = -(b * i - c * h);
    const double E = (a * i - c * g);
    const double F = -(a * h - b * g);
    const double G = (b * f - c * e);
    const double H = -(a * f - c * d);
    const double I = (a * e - b * d);

    const double det = a * A + b * B + c * C;
    const double inv_det = std::abs(det) > 1e-18 ? 1.0 / det : 0.0;
    return Mat3{{
        {A * inv_det, D * inv_det, G * inv_det},
        {B * inv_det, E * inv_det, H * inv_det},
        {C * inv_det, F * inv_det, I * inv_det},
    }};
}

// Construct exact RGB-to-XYZ matrix from CIE xy chromaticity primaries and D65 white point.
constexpr Vec3 kD65White{0.95047, 1.0, 1.08883};

Mat3 build_rgb_to_xyz(double rx, double ry, double gx, double gy, double bx, double by,
                      const Vec3& white = kD65White) noexcept {
    const Mat3 primaries{{
        {rx / ry, gx / gy, bx / by},
        {1.0, 1.0, 1.0},
        {(1.0 - rx - ry) / ry, (1.0 - gx - gy) / gy, (1.0 - bx - by) / by},
    }};
    const Mat3 inv_p = invert_mat3(primaries);
    const Vec3 scale = mul(inv_p, white);
    return Mat3{{
        {primaries[0][0] * scale[0], primaries[0][1] * scale[1], primaries[0][2] * scale[2]},
        {primaries[1][0] * scale[0], primaries[1][1] * scale[1], primaries[1][2] * scale[2]},
        {primaries[2][0] * scale[0], primaries[2][1] * scale[1], primaries[2][2] * scale[2]},
    }};
}

const Mat3& srgb_to_xyz_mat() noexcept {
    static const Mat3 m = build_rgb_to_xyz(0.6400, 0.3300, 0.3000, 0.6000, 0.1500, 0.0600);
    return m;
}
const Mat3& xyz_to_srgb_mat() noexcept {
    static const Mat3 m = invert_mat3(srgb_to_xyz_mat());
    return m;
}
const Mat3& p3_to_xyz_mat() noexcept {
    static const Mat3 m = build_rgb_to_xyz(0.6800, 0.3200, 0.2650, 0.6900, 0.1500, 0.0600);
    return m;
}
const Mat3& xyz_to_p3_mat() noexcept {
    static const Mat3 m = invert_mat3(p3_to_xyz_mat());
    return m;
}
const Mat3& adobe_to_xyz_mat() noexcept {
    static const Mat3 m = build_rgb_to_xyz(0.6400, 0.3300, 0.2100, 0.7100, 0.1500, 0.0600);
    return m;
}
const Mat3& xyz_to_adobe_mat() noexcept {
    static const Mat3 m = invert_mat3(adobe_to_xyz_mat());
    return m;
}

double srgb_to_linear(double v) noexcept {
    v = clamp01(v);
    return (v <= 0.04045) ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
}
double linear_to_srgb(double v) noexcept {
    v = clamp01(v);
    return (v <= 0.0031308) ? (v * 12.92) : (1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
}

constexpr double kAdobeGamma = 563.0 / 256.0; // 2.19921875 exact Adobe RGB (1998) gamma
double adobe_to_linear(double v) noexcept { return std::pow(clamp01(v), kAdobeGamma); }
double linear_to_adobe(double v) noexcept { return std::pow(clamp01(v), 1.0 / kAdobeGamma); }

Vec3 profile_rgb_to_xyz(const Vec3& rgb, ColorProfileId src) noexcept {
    switch (src) {
    case ColorProfileId::DisplayP3:
        return mul(p3_to_xyz_mat(),
                   {srgb_to_linear(rgb[0]), srgb_to_linear(rgb[1]), srgb_to_linear(rgb[2])});
    case ColorProfileId::AdobeRgb1998:
        return mul(adobe_to_xyz_mat(),
                   {adobe_to_linear(rgb[0]), adobe_to_linear(rgb[1]), adobe_to_linear(rgb[2])});
    case ColorProfileId::LinearSrgb:
        return mul(srgb_to_xyz_mat(), {clamp01(rgb[0]), clamp01(rgb[1]), clamp01(rgb[2])});
    case ColorProfileId::CmykFogra39:
    case ColorProfileId::CmykSwopV2:
    case ColorProfileId::Srgb:
    case ColorProfileId::CustomIcc:
        return mul(srgb_to_xyz_mat(),
                   {srgb_to_linear(rgb[0]), srgb_to_linear(rgb[1]), srgb_to_linear(rgb[2])});
    }
    return rgb;
}

Vec3 xyz_to_profile_rgb(const Vec3& xyz, ColorProfileId dst, bool& out_of_gamut) noexcept {
    Vec3 lin{};
    switch (dst) {
    case ColorProfileId::DisplayP3:
        lin = mul(xyz_to_p3_mat(), xyz);
        break;
    case ColorProfileId::AdobeRgb1998:
        lin = mul(xyz_to_adobe_mat(), xyz);
        break;
    case ColorProfileId::LinearSrgb:
        lin = mul(xyz_to_srgb_mat(), xyz);
        break;
    case ColorProfileId::CmykFogra39:
    case ColorProfileId::CmykSwopV2:
    case ColorProfileId::Srgb:
    case ColorProfileId::CustomIcc:
        lin = mul(xyz_to_srgb_mat(), xyz);
        break;
    }
    out_of_gamut = (lin[0] < -0.002 || lin[0] > 1.002 || lin[1] < -0.002 || lin[1] > 1.002 ||
                    lin[2] < -0.002 || lin[2] > 1.002);
    switch (dst) {
    case ColorProfileId::DisplayP3:
    case ColorProfileId::Srgb:
    case ColorProfileId::CmykFogra39:
    case ColorProfileId::CmykSwopV2:
    case ColorProfileId::CustomIcc:
        return Vec3{linear_to_srgb(lin[0]), linear_to_srgb(lin[1]), linear_to_srgb(lin[2])};
    case ColorProfileId::AdobeRgb1998:
        return Vec3{linear_to_adobe(lin[0]), linear_to_adobe(lin[1]), linear_to_adobe(lin[2])};
    case ColorProfileId::LinearSrgb:
        return Vec3{clamp01(lin[0]), clamp01(lin[1]), clamp01(lin[2])};
    }
    return lin;
}

// Empirical coated-paper CMYK primary ink reflectance model (Neugebauer-inspired) in sRGB space.
// Maps printable CMYK primaries to realistic press values (so neon sRGB green/blue/red compress
// visibly and register out-of-gamut, while neutral grays and muted colors stay faithful).
Vec3 simulate_cmyk_roundtrip_srgb(const Vec3& srgb, ColorProfileId proof_profile,
                                  bool simulate_paper_white, bool& out_of_gamut) noexcept {
    const double r = clamp01(srgb[0]);
    const double g = clamp01(srgb[1]);
    const double b = clamp01(srgb[2]);

    const double k = 1.0 - std::max({r, g, b});
    const double denom = 1.0 - k;
    double c = denom > 1e-6 ? (1.0 - r - k) / denom : 0.0;
    double m = denom > 1e-6 ? (1.0 - g - k) / denom : 0.0;
    double y = denom > 1e-6 ? (1.0 - b - k) / denom : 0.0;

    // Apply total ink limit (300% FOGRA39 / 280% SWOP v2)
    const double ink_limit = (proof_profile == ColorProfileId::CmykSwopV2) ? 2.8 : 3.0;
    const double total = c + m + y + k;
    if (total > ink_limit) {
        const double factor = (ink_limit - k) / std::max(1e-6, c + m + y);
        c *= factor;
        m *= factor;
        y *= factor;
    }

    // Coated ink gamut bounds (linear interpolation between neutral and compressed primaries)
    const bool swop = (proof_profile == ColorProfileId::CmykSwopV2);
    const Vec3 white = simulate_paper_white
                           ? (swop ? Vec3{0.94, 0.92, 0.88} : Vec3{0.96, 0.95, 0.92})
                           : Vec3{1.0, 1.0, 1.0};
    const Vec3 cyan = swop ? Vec3{0.05, 0.62, 0.82} : Vec3{0.02, 0.64, 0.86};
    const Vec3 magenta = swop ? Vec3{0.82, 0.14, 0.50} : Vec3{0.86, 0.10, 0.53};
    const Vec3 yellow = swop ? Vec3{0.95, 0.87, 0.08} : Vec3{0.98, 0.90, 0.06};
    const Vec3 red = swop ? Vec3{0.80, 0.16, 0.16} : Vec3{0.84, 0.14, 0.14};
    const Vec3 green = swop ? Vec3{0.16, 0.58, 0.28} : Vec3{0.12, 0.62, 0.26};
    const Vec3 blue = swop ? Vec3{0.18, 0.24, 0.56} : Vec3{0.14, 0.22, 0.60};
    const Vec3 black = simulate_paper_white ? Vec3{0.10, 0.10, 0.11} : Vec3{0.04, 0.04, 0.045};

    // Demichel weights for 8 Neugebauer primaries (simplified bilinear blend)
    const double wc = 1.0 - c, wm = 1.0 - m, wy = 1.0 - y, wk = 1.0 - k;
    const double w_w = wc * wm * wy * wk;
    const double w_c = c * wm * wy * wk;
    const double w_m = wc * m * wy * wk;
    const double w_y = wc * wm * y * wk;
    const double w_r = wc * m * y * wk;
    const double w_g = c * wm * y * wk;
    const double w_b = c * m * wy * wk;
    const double w_k = k + c * m * y * wk;

    const Vec3 sim{
        clamp01(w_w * white[0] + w_c * cyan[0] + w_m * magenta[0] + w_y * yellow[0] +
                w_r * red[0] + w_g * green[0] + w_b * blue[0] + w_k * black[0]),
        clamp01(w_w * white[1] + w_c * cyan[1] + w_m * magenta[1] + w_y * yellow[1] +
                w_r * red[1] + w_g * green[1] + w_b * blue[1] + w_k * black[1]),
        clamp01(w_w * white[2] + w_c * cyan[2] + w_m * magenta[2] + w_y * yellow[2] +
                w_r * red[2] + w_g * green[2] + w_b * blue[2] + w_k * black[2]),
    };

    // Out-of-gamut detection based on perceptual chroma distance vs. simulated press color
    const double dr = r - sim[0];
    const double dg = g - sim[1];
    const double db = b - sim[2];
    const double dist = std::sqrt(dr * dr + dg * dg + db * db);
    const double chroma = std::max({r, g, b}) - std::min({r, g, b});
    // Pure/neutral grays are always printable; vivid colors exceeding press chroma trigger alarm
    out_of_gamut = (chroma > 0.35 && dist > 0.14);

    // Blend softly toward press simulation so neutral tones preserve exact accuracy
    const double press_mix = std::clamp(chroma * 1.15, 0.0, 1.0);
    if (simulate_paper_white) {
        return sim;
    }
    return Vec3{
        clamp01(r * (1.0 - press_mix) + sim[0] * press_mix),
        clamp01(g * (1.0 - press_mix) + sim[1] * press_mix),
        clamp01(b * (1.0 - press_mix) + sim[2] * press_mix),
    };
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

#ifdef OMEGA_HAS_LCMS2
cmsUInt32Number lcms_intent(RenderingIntent intent) noexcept {
    switch (intent) {
    case RenderingIntent::Perceptual:
        return INTENT_PERCEPTUAL;
    case RenderingIntent::RelativeColorimetric:
        return INTENT_RELATIVE_COLORIMETRIC;
    case RenderingIntent::Saturation:
        return INTENT_SATURATION;
    case RenderingIntent::AbsoluteColorimetric:
        return INTENT_ABSOLUTE_COLORIMETRIC;
    }
    return INTENT_RELATIVE_COLORIMETRIC;
}

cmsHPROFILE create_lcms_profile(ColorProfileId id) {
    cmsCIExyY d65{0.3127, 0.3290, 1.0};
    if (id == ColorProfileId::Srgb || id == ColorProfileId::CustomIcc) {
        return cmsCreate_sRGBProfile();
    }
    if (id == ColorProfileId::DisplayP3) {
        cmsCIExyYTRIPLE prim{{0.6800, 0.3200, 1.0}, {0.2650, 0.6900, 1.0}, {0.1500, 0.0600, 1.0}};
        cmsFloat64Number srgb_params[5] = {2.4, 1.0 / 1.055, 0.055 / 1.055, 1.0 / 12.92, 0.04045};
        cmsToneCurve* curve = cmsBuildParametricToneCurve(nullptr, 4, srgb_params);
        cmsToneCurve* curves[3] = {curve, curve, curve};
        cmsHPROFILE p = cmsCreateRGBProfile(&d65, &prim, curves);
        cmsFreeToneCurve(curve);
        return p;
    }
    if (id == ColorProfileId::AdobeRgb1998) {
        cmsCIExyYTRIPLE prim{{0.6400, 0.3300, 1.0}, {0.2100, 0.7100, 1.0}, {0.1500, 0.0600, 1.0}};
        cmsToneCurve* curve = cmsBuildGamma(nullptr, kAdobeGamma);
        cmsToneCurve* curves[3] = {curve, curve, curve};
        cmsHPROFILE p = cmsCreateRGBProfile(&d65, &prim, curves);
        cmsFreeToneCurve(curve);
        return p;
    }
    if (id == ColorProfileId::LinearSrgb) {
        cmsCIExyYTRIPLE prim{{0.6400, 0.3300, 1.0}, {0.3000, 0.6000, 1.0}, {0.1500, 0.0600, 1.0}};
        cmsToneCurve* curve = cmsBuildGamma(nullptr, 1.0);
        cmsToneCurve* curves[3] = {curve, curve, curve};
        cmsHPROFILE p = cmsCreateRGBProfile(&d65, &prim, curves);
        cmsFreeToneCurve(curve);
        return p;
    }
    return cmsCreate_sRGBProfile();
}
cmsHTRANSFORM rgb_transform(ColorProfileId src,ColorProfileId dst,RenderingIntent intent){
    if (src != ColorProfileId::CmykFogra39 && src != ColorProfileId::CmykSwopV2 &&
        dst != ColorProfileId::CmykFogra39 && dst != ColorProfileId::CmykSwopV2) {
        // One transform per worker and profile pair, never one per pixel.
        struct Cached {
            ColorProfileId from{},to{};
            RenderingIntent intent{};
            cmsHTRANSFORM handle=nullptr;
            ~Cached(){if(handle)cmsDeleteTransform(handle);}
        };
        static thread_local Cached xf;
        if(!xf.handle||xf.from!=src||xf.to!=dst||xf.intent!=intent){
            if(xf.handle)cmsDeleteTransform(xf.handle);
            auto a=create_lcms_profile(src),b=create_lcms_profile(dst);
            xf.handle=a&&b?cmsCreateTransform(a,TYPE_RGB_FLT,b,TYPE_RGB_FLT,
                lcms_intent(intent),cmsFLAGS_BLACKPOINTCOMPENSATION):nullptr;
            if(a)cmsCloseProfile(a);
            if(b)cmsCloseProfile(b);
            xf.from=src;xf.to=dst;xf.intent=intent;
        }
        return xf.handle;
    }
    return nullptr;
}
#endif

} // namespace

bool ColorManager::is_using_lcms2() noexcept {
#ifdef OMEGA_HAS_LCMS2
    return true;
#else
    return false;
#endif
}

std::string_view ColorManager::profile_display_name(ColorProfileId id) noexcept {
    switch (id) {
    case ColorProfileId::Srgb:
        return "sRGB IEC61966-2.1";
    case ColorProfileId::DisplayP3:
        return "Display P3";
    case ColorProfileId::AdobeRgb1998:
        return "Adobe RGB (1998)";
    case ColorProfileId::LinearSrgb:
        return "Linear sRGB (ACES/Scene)";
    case ColorProfileId::CmykFogra39:
        return "ISO Coated v2 (FOGRA39 CMYK Simulation)";
    case ColorProfileId::CmykSwopV2:
        return "U.S. Web Coated (SWOP) v2";
    case ColorProfileId::CustomIcc:
        return "Custom ICC Profile";
    }
    return "sRGB IEC61966-2.1";
}

ColorProfileId ColorManager::profile_from_name(std::string_view name) noexcept {
    const std::string lower = to_lower_ascii(name);
    if (lower.find("p3") != std::string::npos) return ColorProfileId::DisplayP3;
    if (lower.find("adobe") != std::string::npos) return ColorProfileId::AdobeRgb1998;
    if (lower.find("linear") != std::string::npos) return ColorProfileId::LinearSrgb;
    if (lower.find("fogra") != std::string::npos || lower.find("iso coated") != std::string::npos)
        return ColorProfileId::CmykFogra39;
    if (lower.find("swop") != std::string::npos) return ColorProfileId::CmykSwopV2;
    if (lower.find("srgb") != std::string::npos) return ColorProfileId::Srgb;
    return ColorProfileId::Srgb;
}

std::string_view ColorManager::intent_to_string(RenderingIntent intent) noexcept {
    switch (intent) {
    case RenderingIntent::Perceptual:
        return "perceptual";
    case RenderingIntent::RelativeColorimetric:
        return "relative_colorimetric";
    case RenderingIntent::Saturation:
        return "saturation";
    case RenderingIntent::AbsoluteColorimetric:
        return "absolute_colorimetric";
    }
    return "relative_colorimetric";
}

doc::ColorRgba ColorManager::transform_color(doc::ColorRgba straight_color, ColorProfileId src,
                                             ColorProfileId dst, RenderingIntent intent) {
    if (src == dst) {
        return straight_color;
    }

#ifdef OMEGA_HAS_LCMS2
    if(auto xf=rgb_transform(src,dst,intent)){
        float in[]{straight_color.r,straight_color.g,straight_color.b},out[3]{};
        cmsDoTransform(xf,in,out,1);
        return {float(clamp01(out[0])),float(clamp01(out[1])),float(clamp01(out[2])),straight_color.a};
    }
#else
    (void)intent;
#endif

    const Vec3 xyz = profile_rgb_to_xyz({straight_color.r, straight_color.g, straight_color.b}, src);
    bool oog = false;
    Vec3 out{};
    if (dst == ColorProfileId::CmykFogra39 || dst == ColorProfileId::CmykSwopV2) {
        const Vec3 srgb = xyz_to_profile_rgb(xyz, ColorProfileId::Srgb, oog);
        out = simulate_cmyk_roundtrip_srgb(srgb, dst, false, oog);
    } else {
        out = xyz_to_profile_rgb(xyz, dst, oog);
    }
    return doc::ColorRgba{
        static_cast<float>(clamp01(out[0])),
        static_cast<float>(clamp01(out[1])),
        static_cast<float>(clamp01(out[2])),
        straight_color.a,
    };
}

doc::Rgba8 ColorManager::transform_rgb8(doc::Rgba8 straight_rgba, ColorProfileId src,
                                        ColorProfileId dst, RenderingIntent intent) {
    if (src == dst) {
        return straight_rgba;
    }
    const doc::ColorRgba in{
        static_cast<float>(straight_rgba.r) / 255.0f,
        static_cast<float>(straight_rgba.g) / 255.0f,
        static_cast<float>(straight_rgba.b) / 255.0f,
        static_cast<float>(straight_rgba.a) / 255.0f,
    };
    const doc::ColorRgba out = transform_color(in, src, dst, intent);
    return doc::Rgba8{
        static_cast<uint8_t>(std::clamp(std::lround(out.r * 255.0f), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(out.g * 255.0f), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(out.b * 255.0f), 0L, 255L)),
        straight_rgba.a,
    };
}

CmykColor ColorManager::rgb_to_cmyk(doc::ColorRgba straight_rgb, ColorProfileId src) {
    const doc::ColorRgba srgb = transform_color(straight_rgb, src, ColorProfileId::Srgb);
    const double r = clamp01(srgb.r);
    const double g = clamp01(srgb.g);
    const double b = clamp01(srgb.b);
    const double k = 1.0 - std::max({r, g, b});
    if (k >= 1.0 - 1e-6) {
        return CmykColor{0.0, 0.0, 0.0, 1.0};
    }
    const double inv = 1.0 / (1.0 - k);
    return CmykColor{
        clamp01((1.0 - r - k) * inv),
        clamp01((1.0 - g - k) * inv),
        clamp01((1.0 - b - k) * inv),
        clamp01(k),
    };
}

doc::ColorRgba ColorManager::cmyk_to_rgb(const CmykColor& cmyk, ColorProfileId dst) {
    const double r = (1.0 - clamp01(cmyk.c)) * (1.0 - clamp01(cmyk.k));
    const double g = (1.0 - clamp01(cmyk.m)) * (1.0 - clamp01(cmyk.k));
    const double b = (1.0 - clamp01(cmyk.y)) * (1.0 - clamp01(cmyk.k));
    return transform_color(
        doc::ColorRgba{static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), 1.0f},
        ColorProfileId::Srgb, dst);
}

bool ColorManager::is_in_gamut(doc::ColorRgba straight_color, ColorProfileId src,
                               ColorProfileId target_proof) {
    const Vec3 xyz = profile_rgb_to_xyz({straight_color.r, straight_color.g, straight_color.b}, src);
    bool oog = false;
    if (target_proof == ColorProfileId::CmykFogra39 ||
        target_proof == ColorProfileId::CmykSwopV2) {
        const Vec3 srgb = xyz_to_profile_rgb(xyz, ColorProfileId::Srgb, oog);
        (void)simulate_cmyk_roundtrip_srgb(srgb, target_proof, false, oog);
        return !oog;
    }
    (void)xyz_to_profile_rgb(xyz, target_proof, oog);
    return !oog;
}

Result<void> ColorManager::assign_profile(doc::Document& doc, ColorProfileId profile) {
    doc.icc_profile_name = std::string(profile_display_name(profile));
    if (!doc.extra_metadata.is_object()) {
        doc.extra_metadata = JsonValue::make_object();
    }
    doc.extra_metadata["icc_profile_id"] = doc.icc_profile_name;
    return {};
}

Result<void> ColorManager::convert_profile(doc::Document& doc, ColorProfileId target_profile,
                                           RenderingIntent intent, const std::function<bool()>& cancelled) {
    const ColorProfileId src = profile_from_name(doc.icc_profile_name);
    if (src == target_profile) {
        return assign_profile(doc, target_profile);
    }

#ifdef OMEGA_HAS_LCMS2
    auto transform=rgb_transform(src,target_profile,intent);
    std::vector<float> batch;
    std::vector<std::size_t> starts;
#endif
    auto convert_style_color = [&](doc::ColorRgba& c) {
        c = transform_color(c, src, target_profile, intent);
    };

    for (auto& [_, layer] : doc.layers) {
        if (layer.common.kind == doc::LayerKind::Raster) {
            for (const TileKey& key : layer.raster.tiles.tile_keys()) {
                if(cancelled&&cancelled())return Error{ErrorCode::InvalidArgument,"Conversion cancelled"};
                auto tile = layer.raster.tiles.get_tile(key);
                if (!tile) continue;
                doc::TileData copy = *tile;
#ifdef OMEGA_HAS_LCMS2
                // Pack only visible samples, preserving premultiplied alpha and
                // the same 8-bit rounding used by the scalar conversion.
                if(transform){
                    // Dense photographic tiles need no run index. Keep the
                    // same RGB float transform and channel rounding as below.
                    const auto* rgba=copy.pixels.data();
                    const auto n=copy.pixels.size()/4;
                    std::size_t opaque=0,changes=0;
                    for(;opaque<n&&rgba[opaque*4+3]==255;++opaque)
                        if(opaque&&std::memcmp(rgba+opaque*4,rgba+opaque*4-4,4)!=0)++changes;
                    if(opaque==n&&changes>n/2){
                        batch.resize(n*3);
                        auto* samples=batch.data();
                        for(std::size_t i=0;i<n;++i){
                            samples[3*i]=rgba[4*i]/255.f;
                            samples[3*i+1]=rgba[4*i+1]/255.f;
                            samples[3*i+2]=rgba[4*i+2]/255.f;
                        }
                        cmsDoTransform(transform,samples,samples,static_cast<cmsUInt32Number>(n));
                        auto* out=copy.pixels.data();
                        for(std::size_t i=0;i<n;++i)
                            for(std::size_t j=0;j<3;++j)
                                out[4*i+j]=static_cast<uint8_t>(std::clamp(std::lround(samples[3*i+j]*255.f),0L,255L));
                        layer.raster.tiles.set_tile(key,std::make_shared<doc::TileData>(std::move(copy)));
                        continue;
                    }
                    batch.clear();
                    starts.clear();
                    // Flat areas are common in masks, graphics and page backgrounds.
                    // Transform each distinct run once, including alpha in the key.
                    starts.reserve(copy.pixels.size()/4);
                    batch.reserve(copy.pixels.size()/4*3);
                    for(std::size_t i=0;i<copy.pixels.size();i+=4){
                        const auto a=copy.pixels[i+3];
                        if(!a)continue;
                        if(i && std::memcmp(copy.pixels.data()+i,copy.pixels.data()+i-4,4)==0)continue;
                        starts.push_back(i);
                        for(std::size_t j=i;j<i+3;++j){
                            auto value=std::min(255L,std::lround(copy.pixels[j]*(255.f/a)));
                            batch.push_back(static_cast<float>(value)/255.f);
                        }
                    }
                    if(batch.empty())continue;
                    cmsDoTransform(transform,batch.data(),batch.data(),static_cast<cmsUInt32Number>(batch.size()/3));
                    std::size_t k=0, run=0;
                    for(std::size_t i=0;i<copy.pixels.size();i+=4){
                        const auto a=copy.pixels[i+3];
                        if(!a)continue;
                        if(run==starts.size()||i!=starts[run]){
                            std::memcpy(copy.pixels.data()+i,copy.pixels.data()+i-4,4);
                            continue;
                        }
                        ++run;
                        for(std::size_t j=i;j<i+3;++j){
                            auto value=std::clamp(std::lround(batch[k++]*255.f),0L,255L);
                            copy.pixels[j]=static_cast<uint8_t>((value*a+127)/255);
                        }
                    }
                    layer.raster.tiles.set_tile(key,std::make_shared<doc::TileData>(std::move(copy)));
                    continue;
                }
#endif
                for (std::size_t i = 0; i < copy.pixels.size(); i += 4U) {
                    const uint8_t a = copy.pixels[i + 3];
                    if (a == 0) continue;
                    const float inv_a = 255.0f / static_cast<float>(a);
                    const doc::Rgba8 straight{
                        static_cast<uint8_t>(std::clamp(std::lround(copy.pixels[i + 0] * inv_a), 0L, 255L)),
                        static_cast<uint8_t>(std::clamp(std::lround(copy.pixels[i + 1] * inv_a), 0L, 255L)),
                        static_cast<uint8_t>(std::clamp(std::lround(copy.pixels[i + 2] * inv_a), 0L, 255L)),
                        a,
                    };
                    const doc::Rgba8 conv = transform_rgb8(straight, src, target_profile, intent);
                    copy.pixels[i + 0] =
                        static_cast<uint8_t>((static_cast<uint32_t>(conv.r) * a + 127U) / 255U);
                    copy.pixels[i + 1] =
                        static_cast<uint8_t>((static_cast<uint32_t>(conv.g) * a + 127U) / 255U);
                    copy.pixels[i + 2] =
                        static_cast<uint8_t>((static_cast<uint32_t>(conv.b) * a + 127U) / 255U);
                }
                layer.raster.tiles.set_tile(key, std::make_shared<doc::TileData>(std::move(copy)));
            }
        } else if (layer.common.kind == doc::LayerKind::Fill) {
            convert_style_color(layer.fill.solid_color);
        } else if (layer.common.kind == doc::LayerKind::Text) {
            convert_style_color(layer.text.fill_color);
            for(auto& span:layer.text.inks)convert_style_color(span.color);
        } else if (layer.common.kind == doc::LayerKind::Vector ||
                   layer.common.kind == doc::LayerKind::Shape) {
            layer.vector.raw_svg.clear();
            for (auto& vp : layer.vector.paths) {
                if (vp.fill) {
                    convert_style_color(vp.fill->color);
                    if (vp.fill->linear_gradient) {
                        for (auto& st : vp.fill->linear_gradient->stops) {
                            convert_style_color(st.color);
                        }
                    }
                    if (vp.fill->radial_gradient) {
                        for (auto& st : vp.fill->radial_gradient->stops) {
                            convert_style_color(st.color);
                        }
                    }
                }
                if (vp.stroke) {
                    convert_style_color(vp.stroke->color);
                }
            }
        }
    }

    return assign_profile(doc, target_profile);
}

SoftProofStats ColorManager::apply_soft_proof(render::RenderSurface& surface,
                                              ColorProfileId doc_profile,
                                              const SoftProofConfig& config) {
    SoftProofStats stats;
    if (!config.enabled || surface.width <= 0 || surface.height <= 0) {
        return stats;
    }

    const std::size_t count =
        static_cast<std::size_t>(surface.width) * static_cast<std::size_t>(surface.height);
    stats.total_pixels = static_cast<uint64_t>(count);

    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t idx = i * 4U;
        const uint8_t a = surface.rgba8[idx + 3];
        if (a == 0) continue;

        const float inv_a = 1.0f / static_cast<float>(a);
        const Vec3 straight{
            static_cast<double>(surface.rgba8[idx + 0]) * inv_a,
            static_cast<double>(surface.rgba8[idx + 1]) * inv_a,
            static_cast<double>(surface.rgba8[idx + 2]) * inv_a,
        };

        const Vec3 xyz = profile_rgb_to_xyz(straight, doc_profile);
        bool oog = false;
        Vec3 proof_doc_rgb{};
        if (config.proof_profile == ColorProfileId::CmykFogra39 ||
            config.proof_profile == ColorProfileId::CmykSwopV2) {
            const Vec3 srgb = xyz_to_profile_rgb(xyz, ColorProfileId::Srgb, oog);
            const Vec3 sim_srgb =
                simulate_cmyk_roundtrip_srgb(srgb, config.proof_profile,
                                             config.simulate_paper_white, oog);
            bool dummy = false;
            proof_doc_rgb = xyz_to_profile_rgb(
                profile_rgb_to_xyz(sim_srgb, ColorProfileId::Srgb), doc_profile, dummy);
        } else {
            const Vec3 dst_rgb = xyz_to_profile_rgb(xyz, config.proof_profile, oog);
            bool dummy = false;
            proof_doc_rgb = xyz_to_profile_rgb(
                profile_rgb_to_xyz(dst_rgb, config.proof_profile), doc_profile, dummy);
        }

        if (oog) {
            ++stats.out_of_gamut_pixels;
            if (config.gamut_warning) {
                const uint32_t ar = config.gamut_alarm_color.r;
                const uint32_t ag = config.gamut_alarm_color.g;
                const uint32_t ab = config.gamut_alarm_color.b;
                surface.rgba8[idx + 0] = static_cast<uint8_t>((ar * a + 127U) / 255U);
                surface.rgba8[idx + 1] = static_cast<uint8_t>((ag * a + 127U) / 255U);
                surface.rgba8[idx + 2] = static_cast<uint8_t>((ab * a + 127U) / 255U);
                continue;
            }
        }

        const uint32_t out_r =
            static_cast<uint32_t>(std::clamp(std::lround(proof_doc_rgb[0] * 255.0), 0L, 255L));
        const uint32_t out_g =
            static_cast<uint32_t>(std::clamp(std::lround(proof_doc_rgb[1] * 255.0), 0L, 255L));
        const uint32_t out_b =
            static_cast<uint32_t>(std::clamp(std::lround(proof_doc_rgb[2] * 255.0), 0L, 255L));
        surface.rgba8[idx + 0] = static_cast<uint8_t>((out_r * a + 127U) / 255U);
        surface.rgba8[idx + 1] = static_cast<uint8_t>((out_g * a + 127U) / 255U);
        surface.rgba8[idx + 2] = static_cast<uint8_t>((out_b * a + 127U) / 255U);
    }

    return stats;
}

} // namespace omega::color
