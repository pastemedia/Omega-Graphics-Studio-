// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/cmyk_separations.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace omega::prepress {

CmykPlanarSurface CmykPlanarSurface::create(int32_t w, int32_t h) {
    CmykPlanarSurface s;
    s.width = std::max<int32_t>(0, w);
    s.height = std::max<int32_t>(0, h);
    const std::size_t n =
        static_cast<std::size_t>(s.width) * static_cast<std::size_t>(s.height);
    s.c.assign(n, 0);
    s.m.assign(n, 0);
    s.y.assign(n, 0);
    s.k.assign(n, 0);
    s.alpha.assign(n, 0);
    return s;
}

CmykPlanarSurface CmykPlanarSurface::from_rgb_surface(const render::RenderSurface& rgb,
                                                      color::ColorProfileId src_profile,
                                                      double max_ink_pct) {
    CmykPlanarSurface out = create(rgb.width, rgb.height);
    const std::size_t n =
        static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height);
    const double ink_cap = std::clamp(max_ink_pct / 100.0, 1.0, 4.0);

    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = i * 4U;
        const uint8_t a = rgb.rgba8[idx + 3];
        out.alpha[i] = a;
        if (a == 0) continue;

        const float inv_a = 1.0f / static_cast<float>(a);
        const doc::ColorRgba straight{
            static_cast<float>(rgb.rgba8[idx + 0]) * inv_a,
            static_cast<float>(rgb.rgba8[idx + 1]) * inv_a,
            static_cast<float>(rgb.rgba8[idx + 2]) * inv_a,
            1.0f,
        };
        color::CmykColor ck = color::ColorManager::rgb_to_cmyk(straight, src_profile);
        const double total = ck.c + ck.m + ck.y + ck.k;
        if (total > ink_cap) {
            const double cmy = ck.c + ck.m + ck.y;
            if (cmy > 1e-6) {
                const double scale = std::max(0.0, (ink_cap - ck.k) / cmy);
                ck.c *= scale;
                ck.m *= scale;
                ck.y *= scale;
            }
        }
        out.c[i] = static_cast<uint8_t>(std::clamp(std::lround(ck.c * 255.0), 0L, 255L));
        out.m[i] = static_cast<uint8_t>(std::clamp(std::lround(ck.m * 255.0), 0L, 255L));
        out.y[i] = static_cast<uint8_t>(std::clamp(std::lround(ck.y * 255.0), 0L, 255L));
        out.k[i] = static_cast<uint8_t>(std::clamp(std::lround(ck.k * 255.0), 0L, 255L));
    }
    return out;
}

void CmykPlanarSurface::composite_over(const CmykPlanarSurface& top, float opacity) {
    if (width != top.width || height != top.height) return;
    const float op = std::clamp(opacity, 0.0f, 1.0f);
    if (op <= 0.0f) return;

    const std::size_t n =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t i = 0; i < n; ++i) {
        const float sa = (static_cast<float>(top.alpha[i]) / 255.0f) * op;
        if (sa <= 0.0f) continue;
        const float da = static_cast<float>(alpha[i]) / 255.0f;
        const float out_a = sa + da * (1.0f - sa);
        if (out_a <= 1e-6f) continue;
        const float inv_out = 1.0f / out_a;
        const float blend_w_s = sa * inv_out;
        const float blend_w_d = da * (1.0f - sa) * inv_out;

        auto blend_ch = [&](uint8_t sv, uint8_t dv) -> uint8_t {
            const float v = static_cast<float>(sv) * blend_w_s + static_cast<float>(dv) * blend_w_d;
            return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
        };
        c[i] = blend_ch(top.c[i], c[i]);
        m[i] = blend_ch(top.m[i], m[i]);
        y[i] = blend_ch(top.y[i], y[i]);
        k[i] = blend_ch(top.k[i], k[i]);
        alpha[i] = static_cast<uint8_t>(std::clamp(std::lround(out_a * 255.0f), 0L, 255L));
    }

    // Merge matching spot channels
    for (const auto& tspot : top.spots) {
        if (tspot.plate.size() != n) continue;
        bool merged = false;
        for (auto& dspot : spots) {
            if (dspot.name == tspot.name && dspot.plate.size() == n) {
                for (std::size_t i = 0; i < n; ++i) {
                    const uint8_t v =
                        static_cast<uint8_t>(std::clamp(std::lround(tspot.plate[i] * op), 0L, 255L));
                    dspot.plate[i] = std::max(dspot.plate[i], v);
                }
                merged = true;
                break;
            }
        }
        if (!merged) {
            spots.push_back(tspot);
        }
    }
}

void CmykPlanarSurface::add_spot_channel(SpotChannel channel) {
    const std::size_t expected =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (channel.plate.size() != expected) {
        channel.plate.resize(expected, 0);
    }
    spots.push_back(std::move(channel));
}

double CmykPlanarSurface::max_total_ink_pct() const noexcept {
    const std::size_t n =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    double max_tic = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (alpha[i] == 0) continue;
        const double tic = (static_cast<double>(c[i]) + static_cast<double>(m[i]) +
                            static_cast<double>(y[i]) + static_cast<double>(k[i])) *
                           (100.0 / 255.0);
        if (tic > max_tic) max_tic = tic;
    }
    return max_tic;
}

render::RenderSurface render_separation_preview(const CmykPlanarSurface& cmyk,
                                                SeparationPlate plate, std::string_view spot_name,
                                                double ink_limit_pct) {
    render::RenderSurface out(cmyk.width, cmyk.height);
    const std::size_t n =
        static_cast<std::size_t>(cmyk.width) * static_cast<std::size_t>(cmyk.height);

    const SpotChannel* spot_ptr = nullptr;
    if (plate == SeparationPlate::Spot) {
        for (const auto& s : cmyk.spots) {
            if (s.name == spot_name || spot_name.empty()) {
                spot_ptr = &s;
                break;
            }
        }
    }

    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = i * 4U;
        uint8_t r = 255, g = 255, b = 255;
        switch (plate) {
        case SeparationPlate::Cyan: {
            const uint8_t v = static_cast<uint8_t>(255 - cmyk.c[i]);
            r = v; g = 255; b = 255;
            break;
        }
        case SeparationPlate::Magenta: {
            const uint8_t v = static_cast<uint8_t>(255 - cmyk.m[i]);
            r = 255; g = v; b = 255;
            break;
        }
        case SeparationPlate::Yellow: {
            const uint8_t v = static_cast<uint8_t>(255 - cmyk.y[i]);
            r = 255; g = 255; b = v;
            break;
        }
        case SeparationPlate::Black: {
            const uint8_t v = static_cast<uint8_t>(255 - cmyk.k[i]);
            r = v; g = v; b = v;
            break;
        }
        case SeparationPlate::Spot: {
            if (spot_ptr && i < spot_ptr->plate.size()) {
                const float t = static_cast<float>(spot_ptr->plate[i]) / 255.0f;
                r = static_cast<uint8_t>(
                    std::clamp(std::lround((1.0f - t + t * spot_ptr->preview_rgb.r) * 255.0f), 0L, 255L));
                g = static_cast<uint8_t>(
                    std::clamp(std::lround((1.0f - t + t * spot_ptr->preview_rgb.g) * 255.0f), 0L, 255L));
                b = static_cast<uint8_t>(
                    std::clamp(std::lround((1.0f - t + t * spot_ptr->preview_rgb.b) * 255.0f), 0L, 255L));
            }
            break;
        }
        case SeparationPlate::TotalInkCoverage: {
            const double tic = (static_cast<double>(cmyk.c[i]) + static_cast<double>(cmyk.m[i]) +
                                static_cast<double>(cmyk.y[i]) + static_cast<double>(cmyk.k[i])) *
                               (100.0 / 255.0);
            if (tic > ink_limit_pct) {
                r = 255; g = 0; b = 0;
            } else {
                const uint8_t v = static_cast<uint8_t>(
                    std::clamp(std::lround(255.0 - (tic / std::max(1.0, ink_limit_pct)) * 255.0),
                               0L, 255L));
                r = v; g = v; b = v;
            }
            break;
        }
        }
        out.rgba8[idx + 0] = r;
        out.rgba8[idx + 1] = g;
        out.rgba8[idx + 2] = b;
        out.rgba8[idx + 3] = 255;
    }
    return out;
}

Result<std::size_t> export_cut_contour_svg(const doc::Document& doc,
                                           const std::filesystem::path& path,
                                           std::string_view spot_name) {
    const double dpi_x = doc.dpi_x > 0.0 ? doc.dpi_x : 72.0;
    const double dpi_y = doc.dpi_y > 0.0 ? doc.dpi_y : 72.0;
    const double w_mm = static_cast<double>(doc.pixel_dimensions.width) * 25.4 / dpi_x;
    const double h_mm = static_cast<double>(doc.pixel_dimensions.height) * 25.4 / dpi_y;

    std::ostringstream os;
    os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
       << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << w_mm << "mm\" height=\"" << h_mm
       << "mm\" viewBox=\"0 0 " << w_mm << " " << h_mm << "\">\n"
       << "  <g id=\"" << spot_name << "\" fill=\"none\" stroke=\"#ff00ff\" stroke-width=\"0.088\">\n";

    std::size_t path_count = 0;
    auto px_to_mm_x = [&](double x) { return x * 25.4 / dpi_x; };
    auto px_to_mm_y = [&](double y) { return y * 25.4 / dpi_y; };

    for (const auto& [_, layer] : doc.layers) {
        if (!layer.common.visible) continue;
        if (layer.common.kind != doc::LayerKind::Vector &&
            layer.common.kind != doc::LayerKind::Shape) {
            continue;
        }
        bool is_cut = false;
        if (const auto* cc = layer.common.extra_metadata.find("is_cut_contour");
            cc && cc->as_bool(false)) {
            is_cut = true;
        }
        if (const auto* sp = layer.common.extra_metadata.find("spot_color");
            sp && sp->is_string() && sp->as_string() == spot_name) {
            is_cut = true;
        }
        if (!is_cut) continue;

        for (const auto& vp : layer.vector.paths) {
            if (vp.segments.empty()) continue;
            os << "    <path d=\"";
            for (std::size_t i = 0; i < vp.segments.size(); ++i) {
                if (i > 0) os << ' ';
                const auto& s = vp.segments[i];
                if (s.cmd == doc::PathCmd::MoveTo) {
                    const auto p = layer.common.transform.map_point(s.x1, s.y1);
                    os << "M " << px_to_mm_x(p.x) << ' ' << px_to_mm_y(p.y);
                } else if (s.cmd == doc::PathCmd::LineTo) {
                    const auto p = layer.common.transform.map_point(s.x1, s.y1);
                    os << "L " << px_to_mm_x(p.x) << ' ' << px_to_mm_y(p.y);
                } else if (s.cmd == doc::PathCmd::CubicTo) {
                    const auto p1 = layer.common.transform.map_point(s.x1, s.y1);
                    const auto p2 = layer.common.transform.map_point(s.x2, s.y2);
                    const auto p3 = layer.common.transform.map_point(s.x3, s.y3);
                    os << "C " << px_to_mm_x(p1.x) << ' ' << px_to_mm_y(p1.y) << ' '
                       << px_to_mm_x(p2.x) << ' ' << px_to_mm_y(p2.y) << ' '
                       << px_to_mm_x(p3.x) << ' ' << px_to_mm_y(p3.y);
                } else {
                    os << 'Z';
                }
            }
            os << "\"/>\n";
            ++path_count;
        }
    }
    os << "  </g>\n</svg>\n";

    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to write cut-contour SVG: " + path.string()};
    }
    const std::string text = os.str();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
        return Error{ErrorCode::IoError, "Failed to flush cut-contour SVG"};
    }
    return path_count;
}

} // namespace omega::prepress
