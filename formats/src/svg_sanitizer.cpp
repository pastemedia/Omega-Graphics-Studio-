// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include "omega/formats/svg_sanitizer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <limits>
#include <locale>
#include <regex>
#include <set>
#include <sstream>

namespace omega::formats {

namespace {

constexpr double kKappa = 0.5522847498307936;

std::string to_lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<doc::ColorRgba> parse_hex_color(std::string_view s) {
    if (s.empty() || s == "none") {
        return std::nullopt;
    }
    if (s[0] == '#' && s.size() == 7) {
        auto hex2 = [](std::string_view h) -> uint32_t {
            char buf[3] = {h[0], h[1], '\0'};
            return static_cast<uint32_t>(std::strtoul(buf, nullptr, 16));
        };
        return doc::ColorRgba{static_cast<float>(hex2(s.substr(1, 2))) / 255.0f,
                              static_cast<float>(hex2(s.substr(3, 2))) / 255.0f,
                              static_cast<float>(hex2(s.substr(5, 2))) / 255.0f, 1.0f};
    }
    if (s[0] == '#' && s.size() == 4) {
        auto hex1 = [](char c) -> uint32_t {
            char buf[3] = {c, c, '\0'};
            return static_cast<uint32_t>(std::strtoul(buf, nullptr, 16));
        };
        return doc::ColorRgba{static_cast<float>(hex1(s[1])) / 255.0f,
                              static_cast<float>(hex1(s[2])) / 255.0f,
                              static_cast<float>(hex1(s[3])) / 255.0f, 1.0f};
    }
    return doc::ColorRgba{0.0f, 0.0f, 0.0f, 1.0f};
}

std::string format_hex_color(doc::ColorRgba c) {
    auto clamp_u8 = [](float v) {
        return static_cast<unsigned int>(std::clamp(static_cast<int>(v * 255.0f + 0.5f), 0, 255));
    };
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", clamp_u8(c.r), clamp_u8(c.g), clamp_u8(c.b));
    return std::string(buf);
}

std::string extract_attr(std::string_view tag, std::string_view attr_name) {
    const std::string pattern =
        std::string("\\b") + std::string(attr_name) + R"(\s*=\s*["']([^"']*)["'])";
    std::regex re(pattern, std::regex::icase);
    std::string tag_str(tag);
    std::smatch m;
    if (std::regex_search(tag_str, m, re) && m.size() >= 2) {
        return m[1].str();
    }
    return {};
}

double attr_double(std::string_view tag, std::string_view name, double fallback = 0.0) {
    const std::string v = extract_attr(tag, name);
    return v.empty() ? fallback : std::strtod(v.c_str(), nullptr);
}

std::vector<double> tokenize_numbers(std::string_view d, std::size_t& pos) {
    std::vector<double> nums;
    while (pos < d.size()) {
        while (pos < d.size() && (std::isspace(static_cast<unsigned char>(d[pos])) || d[pos] == ',')) {
            ++pos;
        }
        if (pos >= d.size() || std::isalpha(static_cast<unsigned char>(d[pos]))) {
            break;
        }
        const std::size_t start = pos;
        if (d[pos] == '-' || d[pos] == '+') ++pos;
        bool has_dot = false;
        while (pos < d.size() && (std::isdigit(static_cast<unsigned char>(d[pos])) || d[pos] == '.')) {
            if (d[pos] == '.') {
                if (has_dot) break;
                has_dot = true;
            }
            ++pos;
        }
        if (pos < d.size() && (d[pos] == 'e' || d[pos] == 'E')) {
            ++pos;
            if (pos < d.size() && (d[pos] == '-' || d[pos] == '+')) ++pos;
            while (pos < d.size() && std::isdigit(static_cast<unsigned char>(d[pos]))) ++pos;
        }
        if (pos == start) break;
        const std::string tok(d.substr(start, pos - start));
        nums.push_back(std::strtod(tok.c_str(), nullptr));
    }
    return nums;
}

float opacity(std::string_view attrs,std::string_view name){
    if(attrs.find("opacity")==std::string_view::npos)return 1;
    const auto s=extract_attr(attrs,name);
    if(s.empty())return 1;
    char* end=nullptr;
    double value=std::strtod(s.c_str(),&end);
    if(end==s.c_str()||!std::isfinite(value))return 1;
    return static_cast<float>(std::clamp(*end=='%'?value/100:value,0.,1.));
}

std::vector<doc::GradientStop> parse_stops(const std::string& body) {
    std::vector<doc::GradientStop> stops;
    std::regex stop_re(R"(<stop\b([^>]*)>)", std::regex::icase);
    auto begin = std::sregex_iterator(body.begin(), body.end(), stop_re);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end; ++it) {
        const std::string attrs = (*it)[1].str();
        std::string off_str = extract_attr(attrs, "offset");
        double offset = 0.0;
        if (!off_str.empty()) {
            if (off_str.back() == '%') {
                offset = std::strtod(off_str.c_str(), nullptr) / 100.0;
            } else {
                offset = std::strtod(off_str.c_str(), nullptr);
            }
        }
        const std::string col_str = extract_attr(attrs, "stop-color");
        doc::ColorRgba col =
            parse_hex_color(col_str).value_or(doc::ColorRgba{0, 0, 0, 1});
        col.a=opacity(attrs,"stop-opacity");
        stops.push_back(doc::GradientStop{std::clamp(offset, 0.0, 1.0), col});
    }
    return stops;
}

void apply_common_style(doc::VectorPath& vp, const std::string& attrs,
                        const std::map<std::string, doc::LinearGradient>& lin_grads,
                        const std::map<std::string, doc::RadialGradient>& rad_grads) {
    const std::string fill_rule_str = to_lower(extract_attr(attrs, "fill-rule"));
    const doc::FillRule rule =
        (fill_rule_str == "evenodd") ? doc::FillRule::EvenOdd : doc::FillRule::NonZero;

    const std::string fill_attr = extract_attr(attrs, "fill");
    if (!fill_attr.empty()) {
        if (fill_attr.rfind("url(#", 0) == 0 && fill_attr.back() == ')') {
            const std::string gid = fill_attr.substr(5, fill_attr.size() - 6);
            if (auto it = lin_grads.find(gid); it != lin_grads.end()) {
                doc::FillStyle fs;
                fs.rule = rule;
                fs.kind = doc::PaintKind::LinearGradient;
                fs.linear_gradient = it->second;
                if (!it->second.stops.empty()) fs.color = it->second.stops.front().color;
                vp.fill = fs;
            } else if (auto rit = rad_grads.find(gid); rit != rad_grads.end()) {
                doc::FillStyle fs;
                fs.rule = rule;
                fs.kind = doc::PaintKind::RadialGradient;
                fs.radial_gradient = rit->second;
                if (!rit->second.stops.empty()) fs.color = rit->second.stops.front().color;
                vp.fill = fs;
            }
        } else if (auto col = parse_hex_color(fill_attr)) {
            vp.fill = doc::FillStyle{*col, rule};
        }
    } else {
        vp.fill = doc::FillStyle{doc::ColorRgba{0.0f, 0.0f, 0.0f, 1.0f}, rule};
    }

    if(vp.fill){
        auto alpha=opacity(attrs,"fill-opacity");
        vp.fill->color.a*=alpha;
        if(vp.fill->linear_gradient)for(auto& s:vp.fill->linear_gradient->stops)s.color.a*=alpha;
        if(vp.fill->radial_gradient)for(auto& s:vp.fill->radial_gradient->stops)s.color.a*=alpha;
    }
    const std::string stroke_attr = extract_attr(attrs, "stroke");
    if (!stroke_attr.empty()) {
        if (auto col = parse_hex_color(stroke_attr)) {
            doc::StrokeStyle st;
            st.color = *col;
            st.color.a=opacity(attrs,"stroke-opacity");
            st.width = attr_double(attrs, "stroke-width", 1.0);
            const std::string cap = to_lower(extract_attr(attrs, "stroke-linecap"));
            if (cap == "round") st.cap = doc::LineCap::Round;
            else if (cap == "square") st.cap = doc::LineCap::Square;
            const std::string join = to_lower(extract_attr(attrs, "stroke-linejoin"));
            if (join == "round") st.join = doc::LineJoin::Round;
            else if (join == "bevel") st.join = doc::LineJoin::Bevel;
            const std::string dash_str = extract_attr(attrs, "stroke-dasharray");
            if (!dash_str.empty() && to_lower(dash_str) != "none") {
                std::size_t dp = 0;
                st.dash_array = tokenize_numbers(dash_str, dp);
            }
            st.dash_offset = attr_double(attrs, "stroke-dashoffset", 0.0);
            vp.stroke = st;
        }
    }
}

void add_ellipse_segments(doc::VectorPath& vp, double cx, double cy, double rx, double ry) {
    const double kx = rx * kKappa;
    const double ky = ry * kKappa;
    vp.move_to(cx, cy - ry);
    vp.cubic_to(cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    vp.cubic_to(cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    vp.cubic_to(cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    vp.cubic_to(cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    vp.close();
}

} // namespace

SanitizationReport sanitize_svg(std::string_view raw_svg) {
    SanitizationReport report;
    std::string s(raw_svg);

    const auto strip_regex = [&](const char* pat, const char* label) {
        std::regex re(pat, std::regex::icase);
        std::smatch m;
        while (std::regex_search(s, m, re)) {
            report.removed_items.emplace_back(label);
            s.replace(static_cast<std::size_t>(m.position()),
                      static_cast<std::size_t>(m.length()), "");
        }
    };

    strip_regex(R"(<!DOCTYPE[\s\S]*?(\]>\s*|>\s*))", "DOCTYPE/XXE");
    strip_regex(R"(<!ENTITY[\s\S]*?>)", "ENTITY");
    strip_regex(R"(<script\b[\s\S]*?</script>)", "<script>");
    strip_regex(R"(<script\b[^>]*/>)", "<script/>");
    strip_regex(R"(<foreignObject\b[\s\S]*?</foreignObject>)", "<foreignObject>");
    strip_regex(R"(\s+on[a-zA-Z]+\s*=\s*["'][^"']*["'])", "on*-event-handler");
    strip_regex(R"(\s+(?:xlink:)?href\s*=\s*["']\s*(?:javascript:|data:text/html)[^"']*["'])",
                "dangerous-href-scheme");
    strip_regex(R"(\s+(?:xlink:)?href\s*=\s*["']\s*(?:https?:|file:|//)[^"']*["'])",
                "external-resource-href");

    report.sanitized_svg = std::move(s);
    return report;
}

SvgImportResult import_svg(std::string_view raw_svg) {
    SvgImportResult res;
    res.sanitization = sanitize_svg(raw_svg);
    res.preserved_raw_svg = res.sanitization.sanitized_svg;
    const std::string& src = res.sanitization.sanitized_svg;

    // Detect unsupported SVG features while keeping source-backed copy.
    static constexpr const char* kUnsupportedTags[] = {
        "filter", "feGaussianBlur", "feColorMatrix", "mask", "pattern", "clipPath", "animate", "use"
    };
    std::set<std::string> found_unsupported;
    for (const char* tag : kUnsupportedTags) {
        std::regex re(std::string("<") + tag + R"(\b)", std::regex::icase);
        if (std::regex_search(src, re)) {
            found_unsupported.emplace(tag);
        }
    }
    res.unsupported_features.assign(found_unsupported.begin(), found_unsupported.end());

    // Parse gradient definitions
    std::map<std::string, doc::LinearGradient> lin_grads;
    std::map<std::string, doc::RadialGradient> rad_grads;
    {
        std::regex lg_re(R"(<linearGradient\b([^>]*)>([\s\S]*?)</linearGradient>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), lg_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const std::string id = extract_attr(attrs, "id");
            if (id.empty()) continue;
            doc::LinearGradient lg;
            lg.x1 = attr_double(attrs, "x1", 0.0);
            lg.y1 = attr_double(attrs, "y1", 0.0);
            lg.x2 = attr_double(attrs, "x2", 100.0);
            lg.y2 = attr_double(attrs, "y2", 0.0);
            lg.stops = parse_stops((*it)[2].str());
            lin_grads.emplace(id, std::move(lg));
        }
        std::regex rg_re(R"(<radialGradient\b([^>]*)>([\s\S]*?)</radialGradient>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), rg_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const std::string id = extract_attr(attrs, "id");
            if (id.empty()) continue;
            doc::RadialGradient rg;
            rg.cx = attr_double(attrs, "cx", 50.0);
            rg.cy = attr_double(attrs, "cy", 50.0);
            rg.r = attr_double(attrs, "r", 50.0);
            rg.stops = parse_stops((*it)[2].str());
            rad_grads.emplace(id, std::move(rg));
        }
    }

    // Parse <path> elements (M/m, L/l, H/h, V/v, C/c, Q/q, Z/z)
    {
        std::regex path_re(R"(<path\b([^>]*)>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), path_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const std::string d = extract_attr(attrs, "d");
            if (d.empty()) continue;
            doc::VectorPath vp;
            apply_common_style(vp, attrs, lin_grads, rad_grads);

            std::size_t pos = 0;
            char cmd = 0;
            double cx = 0.0, cy = 0.0, sx = 0.0, sy = 0.0;
            while (pos < d.size()) {
                while (pos < d.size() && (std::isspace(static_cast<unsigned char>(d[pos])) || d[pos] == ',')) {
                    ++pos;
                }
                if (pos >= d.size()) break;
                if (std::isalpha(static_cast<unsigned char>(d[pos]))) cmd = d[pos++];
                if (cmd == 'Z' || cmd == 'z') {
                    vp.close();
                    cx = sx;
                    cy = sy;
                    cmd = 0;
                    continue;
                }
                const auto nums = tokenize_numbers(d, pos);
                if (cmd == 'M' || cmd == 'm') {
                    for (std::size_t i = 0; i + 1 < nums.size(); i += 2) {
                        const double x = (cmd == 'm') ? cx + nums[i] : nums[i];
                        const double y = (cmd == 'm') ? cy + nums[i + 1] : nums[i + 1];
                        if (i == 0) {
                            vp.move_to(x, y);
                            sx = x;
                            sy = y;
                        } else {
                            vp.line_to(x, y);
                        }
                        cx = x;
                        cy = y;
                    }
                } else if (cmd == 'L' || cmd == 'l') {
                    for (std::size_t i = 0; i + 1 < nums.size(); i += 2) {
                        const double x = (cmd == 'l') ? cx + nums[i] : nums[i];
                        const double y = (cmd == 'l') ? cy + nums[i + 1] : nums[i + 1];
                        vp.line_to(x, y);
                        cx = x;
                        cy = y;
                    }
                } else if (cmd == 'H' || cmd == 'h') {
                    for (double v : nums) {
                        cx = (cmd == 'h') ? cx + v : v;
                        vp.line_to(cx, cy);
                    }
                } else if (cmd == 'V' || cmd == 'v') {
                    for (double v : nums) {
                        cy = (cmd == 'v') ? cy + v : v;
                        vp.line_to(cx, cy);
                    }
                } else if (cmd == 'C' || cmd == 'c') {
                    for (std::size_t i = 0; i + 5 < nums.size(); i += 6) {
                        const double x1 = (cmd == 'c') ? cx + nums[i] : nums[i];
                        const double y1 = (cmd == 'c') ? cy + nums[i + 1] : nums[i + 1];
                        const double x2 = (cmd == 'c') ? cx + nums[i + 2] : nums[i + 2];
                        const double y2 = (cmd == 'c') ? cy + nums[i + 3] : nums[i + 3];
                        const double x3 = (cmd == 'c') ? cx + nums[i + 4] : nums[i + 4];
                        const double y3 = (cmd == 'c') ? cy + nums[i + 5] : nums[i + 5];
                        vp.cubic_to(x1, y1, x2, y2, x3, y3);
                        cx = x3;
                        cy = y3;
                    }
                } else if (cmd == 'Q' || cmd == 'q') {
                    for (std::size_t i = 0; i + 3 < nums.size(); i += 4) {
                        const double qx = (cmd == 'q') ? cx + nums[i] : nums[i];
                        const double qy = (cmd == 'q') ? cy + nums[i + 1] : nums[i + 1];
                        const double ex = (cmd == 'q') ? cx + nums[i + 2] : nums[i + 2];
                        const double ey = (cmd == 'q') ? cy + nums[i + 3] : nums[i + 3];
                        const double c1x = cx + (2.0 / 3.0) * (qx - cx);
                        const double c1y = cy + (2.0 / 3.0) * (qy - cy);
                        const double c2x = ex + (2.0 / 3.0) * (qx - ex);
                        const double c2y = ey + (2.0 / 3.0) * (qy - ey);
                        vp.cubic_to(c1x, c1y, c2x, c2y, ex, ey);
                        cx = ex;
                        cy = ey;
                    }
                }
            }
            if (!vp.segments.empty()) res.paths.push_back(std::move(vp));
        }
    }

    // Parse <rect>
    {
        std::regex rect_re(R"(<rect\b([^>]*)>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), rect_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const double x = attr_double(attrs, "x", 0.0);
            const double y = attr_double(attrs, "y", 0.0);
            const double w = attr_double(attrs, "width", 0.0);
            const double h = attr_double(attrs, "height", 0.0);
            if (w <= 0.0 || h <= 0.0) continue;
            doc::VectorPath vp;
            vp.move_to(x, y);
            vp.line_to(x + w, y);
            vp.line_to(x + w, y + h);
            vp.line_to(x, y + h);
            vp.close();
            apply_common_style(vp, attrs, lin_grads, rad_grads);
            res.paths.push_back(std::move(vp));
        }
    }

    // Parse <circle>
    {
        std::regex circ_re(R"(<circle\b([^>]*)>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), circ_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const double r = attr_double(attrs, "r", 0.0);
            if (r <= 0.0) continue;
            doc::VectorPath vp;
            add_ellipse_segments(vp, attr_double(attrs, "cx", 0.0), attr_double(attrs, "cy", 0.0), r, r);
            apply_common_style(vp, attrs, lin_grads, rad_grads);
            res.paths.push_back(std::move(vp));
        }
    }

    // Parse <ellipse>
    {
        std::regex el_re(R"(<ellipse\b([^>]*)>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), el_re);
             it != std::sregex_iterator(); ++it) {
            const std::string attrs = (*it)[1].str();
            const double rx = attr_double(attrs, "rx", 0.0);
            const double ry = attr_double(attrs, "ry", 0.0);
            if (rx <= 0.0 || ry <= 0.0) continue;
            doc::VectorPath vp;
            add_ellipse_segments(vp, attr_double(attrs, "cx", 0.0), attr_double(attrs, "cy", 0.0), rx, ry);
            apply_common_style(vp, attrs, lin_grads, rad_grads);
            res.paths.push_back(std::move(vp));
        }
    }

    // Parse <polygon> and <polyline>
    {
        std::regex poly_re(R"(<(polygon|polyline)\b([^>]*)>)", std::regex::icase);
        for (auto it = std::sregex_iterator(src.begin(), src.end(), poly_re);
             it != std::sregex_iterator(); ++it) {
            const bool is_polygon = (to_lower((*it)[1].str()) == "polygon");
            const std::string attrs = (*it)[2].str();
            const std::string pts_str = extract_attr(attrs, "points");
            std::size_t pos = 0;
            const auto nums = tokenize_numbers(pts_str, pos);
            if (nums.size() < 4) continue;
            doc::VectorPath vp;
            for (std::size_t i = 0; i + 1 < nums.size(); i += 2) {
                if (i == 0) vp.move_to(nums[i], nums[i + 1]);
                else vp.line_to(nums[i], nums[i + 1]);
            }
            if (is_polygon) vp.close();
            apply_common_style(vp, attrs, lin_grads, rad_grads);
            res.paths.push_back(std::move(vp));
        }
    }

    return res;
}

std::vector<doc::VectorPath> parse_svg_paths(std::string_view sanitized_svg) {
    return import_svg(sanitized_svg).paths;
}

std::string svg_path_fragment(const std::vector<doc::VectorPath>& paths, std::size_t& grad_idx) {
    std::ostringstream defs;
    std::ostringstream body;
    // OGD stores editable paths as SVG. Keep even subpixel edits on large pages.
    for (auto* stream : {&body, &defs}) {
        stream->imbue(std::locale::classic());
        stream->precision(std::numeric_limits<double>::max_digits10);
    }
    const auto start_idx = grad_idx;

    for (const auto& vp : paths) {
        std::string fill_attr = "none";
        if (vp.fill) {
            if (vp.fill->kind == doc::PaintKind::LinearGradient && vp.fill->linear_gradient) {
                const auto& lg = *vp.fill->linear_gradient;
                const std::string gid = "lg" + std::to_string(grad_idx++);
                defs << "    <linearGradient id=\"" << gid << "\" x1=\"" << lg.x1 << "\" y1=\""
                     << lg.y1 << "\" x2=\"" << lg.x2 << "\" y2=\"" << lg.y2
                     << "\" gradientUnits=\"userSpaceOnUse\">\n";
                for (const auto& st : lg.stops) {
                    defs << "      <stop offset=\"" << st.offset << "\" stop-color=\""
                         << format_hex_color(st.color) << '"';
                    if(st.color.a<1)defs<<" stop-opacity=\""<<st.color.a<<'"';
                    defs<<"/>\n";
                }
                defs << "    </linearGradient>\n";
                fill_attr = "url(#" + gid + ")";
            } else if (vp.fill->kind == doc::PaintKind::RadialGradient && vp.fill->radial_gradient) {
                const auto& rg = *vp.fill->radial_gradient;
                const std::string gid = "rg" + std::to_string(grad_idx++);
                defs << "    <radialGradient id=\"" << gid << "\" cx=\"" << rg.cx << "\" cy=\""
                     << rg.cy << "\" r=\"" << rg.r << "\" gradientUnits=\"userSpaceOnUse\">\n";
                for (const auto& st : rg.stops) {
                    defs << "      <stop offset=\"" << st.offset << "\" stop-color=\""
                         << format_hex_color(st.color) << '"';
                    if(st.color.a<1)defs<<" stop-opacity=\""<<st.color.a<<'"';
                    defs<<"/>\n";
                }
                defs << "    </radialGradient>\n";
                fill_attr = "url(#" + gid + ")";
            } else {
                fill_attr = format_hex_color(vp.fill->color);
            }
        }

        body << R"(  <path d=")";
        for (std::size_t i = 0; i < vp.segments.size(); ++i) {
            if (i > 0) body << ' ';
            const auto& seg = vp.segments[i];
            switch (seg.cmd) {
            case doc::PathCmd::MoveTo:
                body << "M " << seg.x1 << ' ' << seg.y1;
                break;
            case doc::PathCmd::LineTo:
                body << "L " << seg.x1 << ' ' << seg.y1;
                break;
            case doc::PathCmd::CubicTo:
                body << "C " << seg.x1 << ' ' << seg.y1 << ' ' << seg.x2 << ' ' << seg.y2 << ' '
                     << seg.x3 << ' ' << seg.y3;
                break;
            case doc::PathCmd::Close:
                body << 'Z';
                break;
            }
        }
        body << "\" fill=\"" << fill_attr << '"';
        if(vp.fill&&!vp.fill->linear_gradient&&!vp.fill->radial_gradient&&vp.fill->color.a<1)
            body<<" fill-opacity=\""<<vp.fill->color.a<<'"';
        if (vp.fill && vp.fill->rule == doc::FillRule::EvenOdd) {
            body << R"( fill-rule="evenodd")";
        }
        if (vp.stroke) {
            body << R"( stroke=")" << format_hex_color(vp.stroke->color) << R"(" stroke-width=")"
                 << vp.stroke->width << '"';
            if(vp.stroke->color.a<1)body<<" stroke-opacity=\""<<vp.stroke->color.a<<'"';
            if (vp.stroke->cap == doc::LineCap::Round) body << R"( stroke-linecap="round")";
            else if (vp.stroke->cap == doc::LineCap::Square) body << R"( stroke-linecap="square")";
            if (vp.stroke->join == doc::LineJoin::Round) body << R"( stroke-linejoin="round")";
            else if (vp.stroke->join == doc::LineJoin::Bevel) body << R"( stroke-linejoin="bevel")";
            if (!vp.stroke->dash_array.empty()) {
                body << R"( stroke-dasharray=")";
                for (std::size_t i = 0; i < vp.stroke->dash_array.size(); ++i) {
                    if (i > 0) body << ',';
                    body << vp.stroke->dash_array[i];
                }
                body << '"';
            }
            if (vp.stroke->dash_offset != 0.0) {
                body << R"( stroke-dashoffset=")" << vp.stroke->dash_offset << '"';
            }
        }
        body << "/>\n";
    }

    std::ostringstream os;
    if (grad_idx != start_idx) os << "  <defs>\n" << defs.str() << "  </defs>\n";
    os << body.str();
    return os.str();
}

std::string serialize_paths_to_svg(const std::vector<doc::VectorPath>& paths,
                                   double width, double height) {
    std::ostringstream os;
    os << R"(<svg xmlns="http://www.w3.org/2000/svg" width=")" << width << R"(" height=")"
       << height << R"(" viewBox="0 0 )" << width << " " << height << "\">\n";
    std::size_t grad_idx=0;
    os << svg_path_fragment(paths,grad_idx) << "</svg>\n";
    return os.str();
}

} // namespace omega::formats
