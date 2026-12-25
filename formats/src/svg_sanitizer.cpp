// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/formats/svg_sanitizer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <sstream>

namespace omega::formats {

namespace {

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

std::vector<double> tokenize_numbers(std::string_view d, std::size_t& pos) {
    std::vector<double> nums;
    while (pos < d.size()) {
        while (pos < d.size() && (std::isspace(static_cast<unsigned char>(d[pos])) || d[pos] == ',')) {
            ++pos;
        }
        if (pos >= d.size() || std::isalpha(static_cast<unsigned char>(d[pos]))) {
            break;
        }
        std::size_t start = pos;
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

    // Strip XXE / DOCTYPE / ENTITY declarations
    strip_regex(R"(<!DOCTYPE[\s\S]*?(\]>\s*|>\s*))", "DOCTYPE/XXE");
    strip_regex(R"(<!ENTITY[\s\S]*?>)", "ENTITY");
    // Strip active elements
    strip_regex(R"(<script\b[\s\S]*?</script>)", "<script>");
    strip_regex(R"(<script\b[^>]*/>)", "<script/>");
    strip_regex(R"(<foreignObject\b[\s\S]*?</foreignObject>)", "<foreignObject>");
    // Strip inline event handlers (onload, onclick, etc.)
    strip_regex(R"(\s+on[a-zA-Z]+\s*=\s*["'][^"']*["'])", "on*-event-handler");
    // Strip dangerous URI schemes
    strip_regex(R"(\s+(?:xlink:)?href\s*=\s*["']\s*(?:javascript:|data:text/html)[^"']*["'])",
                "dangerous-href-scheme");
    // Strip external network/file references in href/xlink:href
    strip_regex(R"(\s+(?:xlink:)?href\s*=\s*["']\s*(?:https?:|file:|//)[^"']*["'])",
                "external-resource-href");
    // Strip external <image> tags referencing network/file sources (already stripped href)
    if (to_lower(raw_svg).find("http://") != std::string::npos ||
        to_lower(raw_svg).find("https://") != std::string::npos ||
        to_lower(raw_svg).find("file://") != std::string::npos) {
        // Keep xmlns="http://www.w3.org/2000/svg" intact; only hrefs are removed above.
    }

    report.sanitized_svg = std::move(s);
    return report;
}

std::vector<doc::VectorPath> parse_svg_paths(std::string_view sanitized_svg) {
    std::vector<doc::VectorPath> out;
    const std::string src(sanitized_svg);
    std::regex path_re(R"(<path\b([^>]*)>)", std::regex::icase);
    auto begin = std::sregex_iterator(src.begin(), src.end(), path_re);
    auto end = std::sregex_iterator();

    for (auto it = begin; it != end; ++it) {
        const std::string attrs = (*it)[1].str();
        const std::string d = extract_attr(attrs, "d");
        if (d.empty()) {
            continue;
        }
        doc::VectorPath vp;
        const std::string fill_attr = extract_attr(attrs, "fill");
        if (!fill_attr.empty()) {
            if (auto col = parse_hex_color(fill_attr)) {
                vp.fill = doc::FillStyle{*col, doc::FillRule::NonZero};
            }
        } else {
            vp.fill = doc::FillStyle{doc::ColorRgba{0.0f, 0.0f, 0.0f, 1.0f}, doc::FillRule::NonZero};
        }
        const std::string stroke_attr = extract_attr(attrs, "stroke");
        if (!stroke_attr.empty()) {
            if (auto col = parse_hex_color(stroke_attr)) {
                const std::string sw = extract_attr(attrs, "stroke-width");
                const double w = sw.empty() ? 1.0 : std::strtod(sw.c_str(), nullptr);
                vp.stroke = doc::StrokeStyle{*col, w};
            }
        }

        std::size_t pos = 0;
        char cmd = 0;
        double cx = 0.0;
        double cy = 0.0;
        double sx = 0.0;
        double sy = 0.0;

        while (pos < d.size()) {
            while (pos < d.size() && (std::isspace(static_cast<unsigned char>(d[pos])) || d[pos] == ',')) {
                ++pos;
            }
            if (pos >= d.size()) break;
            if (std::isalpha(static_cast<unsigned char>(d[pos]))) {
                cmd = d[pos++];
            }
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
            }
        }
        if (!vp.segments.empty()) {
            out.push_back(std::move(vp));
        }
    }
    return out;
}

std::string serialize_paths_to_svg(const std::vector<doc::VectorPath>& paths,
                                   double width, double height) {
    std::ostringstream os;
    os << R"(<svg xmlns="http://www.w3.org/2000/svg" width=")" << width << R"(" height=")"
       << height << R"(" viewBox="0 0 )" << width << " " << height << "\">\n";
    for (const auto& vp : paths) {
        os << R"(  <path d=")";
        for (std::size_t i = 0; i < vp.segments.size(); ++i) {
            if (i > 0) os << ' ';
            const auto& seg = vp.segments[i];
            switch (seg.cmd) {
            case doc::PathCmd::MoveTo:
                os << "M " << seg.x1 << ' ' << seg.y1;
                break;
            case doc::PathCmd::LineTo:
                os << "L " << seg.x1 << ' ' << seg.y1;
                break;
            case doc::PathCmd::CubicTo:
                os << "C " << seg.x1 << ' ' << seg.y1 << ' ' << seg.x2 << ' ' << seg.y2 << ' '
                   << seg.x3 << ' ' << seg.y3;
                break;
            case doc::PathCmd::Close:
                os << 'Z';
                break;
            }
        }
        os << '"';
        if (vp.fill) {
            os << R"( fill=")" << format_hex_color(vp.fill->color) << '"';
        } else {
            os << R"( fill="none")";
        }
        if (vp.stroke) {
            os << R"( stroke=")" << format_hex_color(vp.stroke->color) << R"(" stroke-width=")"
               << vp.stroke->width << '"';
        }
        os << "/>\n";
    }
    os << "</svg>\n";
    return os.str();
}

} // namespace omega::formats
