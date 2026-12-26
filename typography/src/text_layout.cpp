// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/typography/text_layout.hpp"

#include "omega/commands/commands.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace omega::typo {

namespace {

struct PolyPoint {
    double x = 0.0;
    double y = 0.0;
    double s = 0.0; // cumulative arc length
};

std::vector<PolyPoint> flatten_guide_path(const doc::VectorPath& path) {
    std::vector<PolyPoint> pts;
    double cx = 0.0, cy = 0.0, sx = 0.0, sy = 0.0;
    double total_s = 0.0;

    auto push = [&](double x, double y) {
        if (!pts.empty()) {
            const double dx = x - pts.back().x;
            const double dy = y - pts.back().y;
            const double d = std::hypot(dx, dy);
            if (d < 1e-6) return;
            total_s += d;
        }
        pts.push_back(PolyPoint{x, y, total_s});
    };

    for (const auto& seg : path.segments) {
        switch (seg.cmd) {
        case doc::PathCmd::MoveTo:
            if (pts.empty()) {
                cx = seg.x1;
                cy = seg.y1;
                sx = cx;
                sy = cy;
                push(cx, cy);
            } else {
                cx = seg.x1;
                cy = seg.y1;
                sx = cx;
                sy = cy;
            }
            break;
        case doc::PathCmd::LineTo:
            cx = seg.x1;
            cy = seg.y1;
            push(cx, cy);
            break;
        case doc::PathCmd::CubicTo: {
            const double p0x = cx, p0y = cy;
            constexpr int kSteps = 24;
            for (int i = 1; i <= kSteps; ++i) {
                const double t = static_cast<double>(i) / static_cast<double>(kSteps);
                const double u = 1.0 - t;
                const double x = u * u * u * p0x + 3.0 * u * u * t * seg.x1 +
                                 3.0 * u * t * t * seg.x2 + t * t * t * seg.x3;
                const double y = u * u * u * p0y + 3.0 * u * u * t * seg.y1 +
                                 3.0 * u * t * t * seg.y2 + t * t * t * seg.y3;
                push(x, y);
            }
            cx = seg.x3;
            cy = seg.y3;
            break;
        }
        case doc::PathCmd::Close:
            push(sx, sy);
            cx = sx;
            cy = sy;
            break;
        }
    }
    return pts;
}

bool sample_arc_length(const std::vector<PolyPoint>& pts, double s, double& out_x, double& out_y,
                       double& out_angle) noexcept {
    if (pts.size() < 2) {
        return false;
    }
    const double clamped_s = std::clamp(s, 0.0, pts.back().s);
    const auto end = std::lower_bound(pts.begin()+1,pts.end(),clamped_s,
        [](const PolyPoint& point,double value){return point.s<value;});
    if(end==pts.end())return false;
    const auto& start=*(end-1);
    const double length=std::max(1e-6,end->s-start.s);
    const double t=std::clamp((clamped_s-start.s)/length,0.,1.);
    out_x=std::lerp(start.x,end->x,t);
    out_y=std::lerp(start.y,end->y,t);
    out_angle=std::atan2(end->y-start.y,end->x-start.x);
    return true;
}

doc::VectorPath transform_path(const doc::VectorPath& src, const Transform2d& xf) {
    doc::VectorPath dst;
    dst.fill = src.fill;
    dst.stroke = src.stroke;
    dst.segments.reserve(src.segments.size());
    for (const auto& s : src.segments) {
        doc::PathSegment o = s;
        if (s.cmd == doc::PathCmd::MoveTo || s.cmd == doc::PathCmd::LineTo) {
            const auto p = xf.map_point(s.x1, s.y1);
            o.x1 = p.x;
            o.y1 = p.y;
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            const auto p1 = xf.map_point(s.x1, s.y1);
            const auto p2 = xf.map_point(s.x2, s.y2);
            const auto p3 = xf.map_point(s.x3, s.y3);
            o.x1 = p1.x;
            o.y1 = p1.y;
            o.x2 = p2.x;
            o.y2 = p2.y;
            o.x3 = p3.x;
            o.y3 = p3.y;
        }
        dst.segments.push_back(o);
    }
    return dst;
}

struct InlineGlyphAtom {
    ShapedGlyph glyph{};
    std::string font_path{};
    std::size_t byte_offset = 0;
    std::size_t byte_len = 0;
    bool is_space = false;
    bool is_newline = false;
    double advance = 0.0;
};

} // namespace

JsonValue TextStylePreset::to_json() const {
    JsonValue j = JsonValue::make_object();
    j["name"] = name;
    JsonValue cj = JsonValue::make_object();
    cj["font_path"] = character.font_path;
    cj["font_size_px"] = character.font_size_px;
    cj["tracking_em"] = character.tracking_em;
    cj["leading_multiplier"] = character.leading_multiplier;
    JsonValue col = JsonValue::make_array();
    col.as_array().push_back(static_cast<double>(character.fill_color.r));
    col.as_array().push_back(static_cast<double>(character.fill_color.g));
    col.as_array().push_back(static_cast<double>(character.fill_color.b));
    col.as_array().push_back(static_cast<double>(character.fill_color.a));
    cj["fill_color"] = std::move(col);
    j["character"] = std::move(cj);

    JsonValue pj = JsonValue::make_object();
    pj["align"] = static_cast<int64_t>(paragraph.align);
    pj["column_count"] = static_cast<int64_t>(paragraph.column_count);
    pj["column_gap_px"] = paragraph.column_gap_px;
    pj["paragraph_spacing_px"] = paragraph.paragraph_spacing_px;
    j["paragraph"] = std::move(pj);
    return j;
}

Result<TextStylePreset> TextStylePreset::from_json(const JsonValue& j) {
    if (!j.is_object()) {
        return Error{ErrorCode::ParseError, "TextStylePreset JSON must be an object"};
    }
    auto get_str = [](const JsonValue& obj, std::string_view key, const std::string& def) {
        if (const auto* v = obj.find(key); v && v->is_string()) return v->as_string();
        return def;
    };
    auto get_num = [](const JsonValue& obj, std::string_view key, double def) {
        if (const auto* v = obj.find(key)) return v->as_number(def);
        return def;
    };
    auto get_i64 = [](const JsonValue& obj, std::string_view key, int64_t def) {
        if (const auto* v = obj.find(key)) return v->as_int64(def);
        return def;
    };

    TextStylePreset p;
    p.name = get_str(j, "name", "");
    if (const auto* cj = j.find("character"); cj && cj->is_object()) {
        p.character.font_path = get_str(*cj, "font_path", "");
        p.character.font_size_px = get_num(*cj, "font_size_px", 36.0);
        p.character.tracking_em = get_num(*cj, "tracking_em", 0.0);
        p.character.leading_multiplier = get_num(*cj, "leading_multiplier", 1.25);
        if (const auto* col = cj->find("fill_color"); col && col->is_array() && col->as_array().size() == 4) {
            p.character.fill_color.r = static_cast<float>(col->as_array()[0].as_number(0.0));
            p.character.fill_color.g = static_cast<float>(col->as_array()[1].as_number(0.0));
            p.character.fill_color.b = static_cast<float>(col->as_array()[2].as_number(0.0));
            p.character.fill_color.a = static_cast<float>(col->as_array()[3].as_number(1.0));
        }
    }
    if (const auto* pj = j.find("paragraph"); pj && pj->is_object()) {
        p.paragraph.align =
            static_cast<doc::TextAlign>(std::clamp(get_i64(*pj, "align", 0), int64_t{0}, int64_t{3}));
        p.paragraph.column_count =
            static_cast<int32_t>(std::max(int64_t{1}, get_i64(*pj, "column_count", 1)));
        p.paragraph.column_gap_px = get_num(*pj, "column_gap_px", 16.0);
        p.paragraph.paragraph_spacing_px = get_num(*pj, "paragraph_spacing_px", 6.0);
    }
    return p;
}

void ImeCompositionState::begin(std::size_t byte_offset) {
    active = true;
    anchor_byte = byte_offset;
    preedit_utf8.clear();
    preedit_cursor = 0;
}

void ImeCompositionState::update_preedit(std::string text_utf8, std::size_t cursor_offset) {
    if (!active) active = true;
    preedit_utf8 = std::move(text_utf8);
    preedit_cursor = std::min(cursor_offset, preedit_utf8.size());
}

std::size_t ImeCompositionState::commit(std::string& target_utf8) {
    if (!active) return target_utf8.size();
    const std::size_t insert_at = std::min(anchor_byte, target_utf8.size());
    target_utf8.insert(insert_at, preedit_utf8);
    const std::size_t new_caret = insert_at + preedit_utf8.size();
    cancel();
    return new_caret;
}

void ImeCompositionState::cancel() noexcept {
    active = false;
    preedit_utf8.clear();
    preedit_cursor = 0;
}

std::string ImeCompositionState::composed_preview(std::string_view base_utf8) const {
    std::string out(base_utf8);
    if (active && !preedit_utf8.empty()) {
        const std::size_t insert_at = std::min(anchor_byte, out.size());
        out.insert(insert_at, preedit_utf8);
    }
    return out;
}

Result<LaidOutText> TextLayoutEngine::layout(std::string_view utf8_text, const CharacterStyle& ch,
                                             const ParagraphStyle& para, doc::TextLayoutMode mode,
                                             double frame_w, double frame_h,
                                             const doc::VectorPath* guide_path,
                                             double path_start_offset, TextShaper& shaper,
                                             const FontFallbackChain& fallback) {
    LaidOutText result;
    result.font_size_px = std::max(1.0, ch.font_size_px);
    result.line_height = result.font_size_px * std::max(0.8, ch.leading_multiplier);
    result.mode = mode;

    if (utf8_text.empty()) {
        return result;
    }

    // Step 1: Split into hard paragraphs on '\n', itemize each via cluster-aware FontFallbackChain,
    // and shape each run with OpenType features and tracking.
    std::vector<std::vector<InlineGlyphAtom>> paragraphs;
    std::size_t para_start = 0;
    while (para_start <= utf8_text.size()) {
        const std::size_t nl = utf8_text.find('\n', para_start);
        const std::size_t para_end = (nl == std::string_view::npos) ? utf8_text.size() : nl;
        const std::string_view ptext = utf8_text.substr(para_start, para_end - para_start);

        std::vector<InlineGlyphAtom> atoms;
        if (!ptext.empty()) {
            const auto items = fallback.itemize(ptext, ch.font_path, shaper);
            for (const auto& item : items) {
                const std::string_view slice = ptext.substr(item.byte_start, item.byte_len);
                auto shaped = shaper.shape_with_features(slice, item.font_path, result.font_size_px,
                                                         ch.features, ch.tracking_em, true);
                if (!shaped) {
                    continue;
                }
                const auto& run = shaped.value();
                for (std::size_t gi = 0; gi < run.glyphs.size(); ++gi) {
                    const auto& g = run.glyphs[gi];
                    const std::size_t rel_b = static_cast<std::size_t>(g.cluster);
                    const std::size_t next_b =
                        (gi + 1 < run.glyphs.size() && run.glyphs[gi + 1].cluster > g.cluster)
                            ? static_cast<std::size_t>(run.glyphs[gi + 1].cluster)
                            : slice.size();
                    InlineGlyphAtom atom;
                    atom.glyph = g;
                    atom.font_path = item.font_path;
                    atom.byte_offset = para_start + item.byte_start + std::min(rel_b, slice.size());
                    atom.byte_len = (next_b > rel_b) ? (next_b - rel_b) : 1;
                    atom.is_space = (rel_b < slice.size() && (slice[rel_b] == ' ' || slice[rel_b] == '\t'));
                    atom.advance = static_cast<double>(g.x_advance);
                    atoms.push_back(std::move(atom));
                }
            }
        }
        paragraphs.push_back(std::move(atoms));
        if (nl == std::string_view::npos) break;
        para_start = nl + 1;
    }

    // Step 2: Place atoms into lines/columns (Point, Frame) or along guide_path (OnPath).
    if (mode == doc::TextLayoutMode::OnPath && guide_path != nullptr && !guide_path->segments.empty()) {
        const auto poly = flatten_guide_path(*guide_path);
        double pen = path_start_offset;
        std::size_t byte_start = 0;
        std::size_t byte_end = utf8_text.size();
        for (const auto& para_atoms : paragraphs) {
            for (const auto& atom : para_atoms) {
                double px = 0.0, py = 0.0, angle = 0.0;
                if (poly.size()<2 || pen+atom.advance>poly.back().s) {
                    result.has_overflow = true;
                    break;
                }
                if (sample_arc_length(poly, pen + atom.advance * 0.5, px, py, angle)) {
                    px -= std::cos(angle)*atom.advance*.5;
                    py -= std::sin(angle)*atom.advance*.5;
                    PositionedGlyph pg;
                    pg.glyph = atom.glyph;
                    pg.font_path = atom.font_path;
                    pg.x = px;
                    pg.y = py;
                    pg.rotation_rad = angle;
                    pg.byte_offset = atom.byte_offset;
                    pg.byte_len = atom.byte_len;
                    pg.line_index = 0;
                    pg.column_index = 0;
                    result.glyphs.push_back(std::move(pg));
                }
                pen += atom.advance;
            }
        }
        result.lines.push_back(LaidOutLine{0, 0, 0.0, path_start_offset, pen - path_start_offset,
                                           byte_start, byte_end});
    } else {
        const int32_t col_count =
            (mode == doc::TextLayoutMode::Frame) ? std::max(1, para.column_count) : 1;
        const double col_gap = (col_count > 1) ? std::max(0.0, para.column_gap_px) : 0.0;
        const double col_width =
            (mode == doc::TextLayoutMode::Frame && frame_w > 0.0)
                ? std::max(1.0, (frame_w - static_cast<double>(col_count - 1) * col_gap) /
                                    static_cast<double>(col_count))
                : std::numeric_limits<double>::infinity();

        int32_t col_idx = 0;
        int32_t line_idx = 0;
        double baseline_y = 0.0;

        auto emit_line = [&](std::vector<InlineGlyphAtom>& line_atoms, bool is_last_line_of_para) {
            // Exclude trailing word separators from frame alignment and overflow checks.
            if (mode==doc::TextLayoutMode::Frame)
                while(!line_atoms.empty() && line_atoms.back().is_space)line_atoms.pop_back();
            double line_w = 0.0;
            std::size_t space_count = 0;
            for (const auto& a : line_atoms) {
                line_w += a.advance;
                if (a.is_space) ++space_count;
            }

            if (mode == doc::TextLayoutMode::Frame &&
                ((frame_h>0 && baseline_y>frame_h) || line_w>col_width))
                result.has_overflow = true;
            const double col_origin_x =
                (std::isfinite(col_width) && col_idx > 0)
                    ? (static_cast<double>(col_idx) * (col_width + col_gap))
                    : 0.0;
            double x_start = col_origin_x;
            double extra_per_space = 0.0;

            if (mode == doc::TextLayoutMode::Frame && std::isfinite(col_width)) {
                if (para.align == doc::TextAlign::Center) {
                    x_start = col_origin_x + (col_width - line_w) * 0.5;
                } else if (para.align == doc::TextAlign::Right) {
                    x_start = col_origin_x + (col_width - line_w);
                } else if (para.align == doc::TextAlign::Justify && !is_last_line_of_para &&
                           space_count > 0 && col_width > line_w) {
                    extra_per_space = (col_width - line_w) / static_cast<double>(space_count);
                    line_w = col_width;
                }
            } else if (mode == doc::TextLayoutMode::Point) {
                if (para.align == doc::TextAlign::Center) {
                    x_start = -line_w * 0.5;
                } else if (para.align == doc::TextAlign::Right) {
                    x_start = -line_w;
                }
            }

            const std::size_t b_start = line_atoms.empty() ? 0 : line_atoms.front().byte_offset;
            const std::size_t b_end =
                line_atoms.empty() ? b_start : (line_atoms.back().byte_offset + line_atoms.back().byte_len);

            double pen_x = x_start;
            for (auto& a : line_atoms) {
                PositionedGlyph pg;
                pg.glyph = std::move(a.glyph);
                pg.font_path = std::move(a.font_path);
                pg.x = pen_x;
                pg.y = baseline_y;
                pg.rotation_rad = 0.0;
                pg.byte_offset = a.byte_offset;
                pg.byte_len = a.byte_len;
                pg.line_index = line_idx;
                pg.column_index = col_idx;
                result.glyphs.push_back(std::move(pg));
                pen_x += a.advance + (a.is_space ? extra_per_space : 0.0);
            }

            result.lines.push_back(LaidOutLine{line_idx, col_idx, baseline_y, x_start, line_w, b_start, b_end});
            ++line_idx;
            baseline_y += result.line_height;

            if (mode == doc::TextLayoutMode::Frame && frame_h > 0.0 && baseline_y > frame_h) {
                if (col_idx + 1 < col_count) {
                    ++col_idx;
                    baseline_y = 0.0;
                }
            }
        };

        for (const auto& para_atoms : paragraphs) {
            if (para_atoms.empty()) {
                std::vector<InlineGlyphAtom> empty_line;
                emit_line(empty_line, true);
                continue;
            }
            if (mode == doc::TextLayoutMode::Point || !std::isfinite(col_width)) {
                std::vector<InlineGlyphAtom> line_copy = para_atoms;
                emit_line(line_copy, true);
                continue;
            }
            // Greedy word wrapping within col_width
            std::vector<InlineGlyphAtom> cur_line;
            double cur_w = 0.0;
            std::size_t i = 0;
            while (i < para_atoms.size()) {
                std::size_t word_end = i;
                double word_w = 0.0;
                while (word_end < para_atoms.size() && !para_atoms[word_end].is_space) {
                    word_w += para_atoms[word_end].advance;
                    ++word_end;
                }
                if (!cur_line.empty() && cur_w + word_w > col_width) {
                    emit_line(cur_line, false);
                    cur_line.clear();
                    cur_w = 0.0;
                }
                for (std::size_t k = i; k < word_end; ++k) {
                    cur_line.push_back(para_atoms[k]);
                    cur_w += para_atoms[k].advance;
                }
                while (word_end < para_atoms.size() && para_atoms[word_end].is_space) {
                    if (cur_w + para_atoms[word_end].advance <= col_width || !cur_line.empty()) {
                        cur_line.push_back(para_atoms[word_end]);
                        cur_w += para_atoms[word_end].advance;
                    }
                    ++word_end;
                }
                i = word_end;
            }
            if (!cur_line.empty()) {
                emit_line(cur_line, true);
            }
        }
    }

    // Compute overall bounds
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    for (const auto& pg : result.glyphs) {
        min_x = std::min(min_x, pg.x);
        min_y = std::min(min_y, pg.y - result.font_size_px);
        max_x = std::max(max_x, pg.x + static_cast<double>(pg.glyph.x_advance));
        max_y = std::max(max_y, pg.y + result.font_size_px * 0.25);
    }
    if (std::isfinite(min_x)) {
        result.bounds = Rect2d{min_x, min_y, max_x - min_x, max_y - min_y};
    }

    // Pack positioned glyphs into per-(font, line) runs for fast backend drawing when horizontal.
    for (const auto& pg : result.glyphs) {
        if (result.runs.empty() || result.runs.back().font_path != pg.font_path) {
            ShapedGlyphRun r;
            r.font_path = pg.font_path;
            r.font_size_px = result.font_size_px;
            result.runs.push_back(std::move(r));
        }
        result.runs.back().glyphs.push_back(pg.glyph);
        result.runs.back().total_advance_x += static_cast<double>(pg.glyph.x_advance);
    }

    return result;
}

std::size_t TextLayoutEngine::hit_test_point(const LaidOutText& laid_out,
                                             std::string_view utf8_text, double x, double y) {
    if (laid_out.lines.empty() || laid_out.glyphs.empty()) {
        return 0;
    }

    // Pick closest line vertically
    int32_t best_line = laid_out.lines.front().line_index;
    double best_dy = std::numeric_limits<double>::infinity();
    for (const auto& ln : laid_out.lines) {
        const double center_y = ln.baseline_y - laid_out.font_size_px * 0.35;
        const double dy = std::abs(y - center_y);
        if (dy < best_dy) {
            best_dy = dy;
            best_line = ln.line_index;
        }
    }

    std::size_t raw_offset = 0;
    double best_dx = std::numeric_limits<double>::infinity();
    for (const auto& pg : laid_out.glyphs) {
        if (pg.line_index != best_line) continue;
        const double left_dx = std::abs(x - pg.x);
        if (left_dx < best_dx) {
            best_dx = left_dx;
            raw_offset = pg.byte_offset;
        }
        const double right_dx = std::abs(x - (pg.x + static_cast<double>(pg.glyph.x_advance)));
        if (right_dx < best_dx) {
            best_dx = right_dx;
            raw_offset = pg.byte_offset + pg.byte_len;
        }
    }

    // Snap strictly to grapheme cluster boundary so carets never split combining marks.
    const auto clusters = segment_grapheme_clusters(utf8_text);
    std::size_t snapped = 0;
    std::size_t best_diff = utf8_text.size() + 1;
    for (const auto& gc : clusters) {
        for (std::size_t boundary : {gc.byte_start, gc.byte_start + gc.byte_len}) {
            const std::size_t diff =
                (boundary > raw_offset) ? (boundary - raw_offset) : (raw_offset - boundary);
            if (diff < best_diff) {
                best_diff = diff;
                snapped = boundary;
            }
        }
    }
    return snapped;
}

Rect2d TextLayoutEngine::caret_rect_for_offset(const LaidOutText& laid_out,
                                               std::size_t byte_offset) {
    const double h = laid_out.font_size_px * 1.15;
    if (laid_out.glyphs.empty()) {
        return Rect2d{0.0, -laid_out.font_size_px, 1.5, h};
    }
    for (const auto& pg : laid_out.glyphs) {
        if (byte_offset <= pg.byte_offset) {
            return Rect2d{pg.x, pg.y - laid_out.font_size_px * 0.9, 1.5, h};
        }
        if (byte_offset < pg.byte_offset + pg.byte_len) {
            return Rect2d{pg.x, pg.y - laid_out.font_size_px * 0.9, 1.5, h};
        }
    }
    const auto& last = laid_out.glyphs.back();
    return Rect2d{last.x + static_cast<double>(last.glyph.x_advance),
                  last.y - laid_out.font_size_px * 0.9, 1.5, h};
}

std::vector<Rect2d> TextLayoutEngine::selection_rects_for_range(const LaidOutText& laid_out,
                                                                std::size_t start_byte,
                                                                std::size_t end_byte) {
    if (start_byte > end_byte) std::swap(start_byte, end_byte);
    std::vector<Rect2d> rects;
    if (start_byte == end_byte || laid_out.glyphs.empty()) {
        return rects;
    }

    int32_t active_line = -1;
    double x0 = 0.0, x1 = 0.0, baseline_y = 0.0;
    const double h = laid_out.font_size_px * 1.15;

    auto flush = [&]() {
        if (active_line >= 0 && x1 > x0) {
            rects.push_back(Rect2d{x0, baseline_y - laid_out.font_size_px * 0.9, x1 - x0, h});
        }
        active_line = -1;
    };

    for (const auto& pg : laid_out.glyphs) {
        const std::size_t g0 = pg.byte_offset;
        const std::size_t g1 = pg.byte_offset + pg.byte_len;
        if (g1 <= start_byte || g0 >= end_byte) continue;
        if (pg.line_index != active_line) {
            flush();
            active_line = pg.line_index;
            x0 = pg.x;
            x1 = pg.x + static_cast<double>(pg.glyph.x_advance);
            baseline_y = pg.y;
        } else {
            x0 = std::min(x0, pg.x);
            x1 = std::max(x1, pg.x + static_cast<double>(pg.glyph.x_advance));
        }
    }
    flush();
    return rects;
}

Result<LaidOutText> TextLayoutEngine::layout_payload(const doc::TextPayload& text, TextShaper& shaper,
                                                      FontFallbackChain fallback) {
    CharacterStyle ch;
    ch.font_path = text.font_path;
    ch.font_size_px = text.font_size_px;
    ch.tracking_em = text.tracking_em;
    ch.leading_multiplier = text.leading_multiplier;
    ch.fill_color = text.fill_color;

    ParagraphStyle para;
    para.align = text.align;
    para.column_count = text.column_count;
    para.column_gap_px = text.column_gap_px;

    for (const auto& f : text.fallback_fonts) {
        fallback.add_font(f);
    }

    return layout(text.text_utf8, ch, para, text.layout_mode, text.frame_width,
                       text.frame_height,
                       text.guide_path ? &(*text.guide_path) : nullptr,
                       text.path_start_offset, shaper, fallback);
}

std::vector<doc::VectorPath> TextLayoutEngine::outlines(const LaidOutText& laid, doc::ColorRgba color, const doc::TextPayload* payload) {
    std::vector<doc::VectorPath> paths;
    for (const auto& pg : laid.glyphs) {
        if (pg.glyph.outline.segments.empty()) continue;
        Transform2d gx = Transform2d::translate(pg.glyph.x_offset, -pg.glyph.y_offset);
        if (std::abs(pg.rotation_rad) > 1e-6) {
            gx = gx.compose(Transform2d::rotate(pg.rotation_rad));
        }
        gx = gx.compose(Transform2d::translate(pg.x, pg.y));
        doc::VectorPath vp = transform_path(pg.glyph.outline, gx);
        vp.fill = doc::FillStyle{payload?payload->ink_at(pg.byte_offset):color, doc::FillRule::NonZero};
        paths.push_back(std::move(vp));
    }

    return paths;
}

Result<Uuid> TextLayoutEngine::convert_text_layer_to_outlines(
    doc::Document& doc, history::CommandDispatcher& dispatcher, Uuid text_layer_id,
    TextShaper& shaper, const FontFallbackChain& fallback, bool hide_source_text) {
    const doc::Layer* src = doc.find_layer(text_layer_id);
    if (!src) {
        return Error{ErrorCode::NotFound, "Text layer not found"};
    }
    if (src->common.kind != doc::LayerKind::Text) {
        return Error{ErrorCode::InvalidArgument, "Layer is not a Text layer"};
    }

    const auto it=std::find(doc.root_layer_ids.begin(),doc.root_layer_ids.end(),text_layer_id);
    if(it==doc.root_layer_ids.end()||src->common.lock_flags||!src->common.visible||
       src->common.opacity<=0||src->common.clipping_base_id||src->raster_mask||src->vector_mask)
        return Error{ErrorCode::InvalidArgument,"Choose visible, unlocked, unmasked top-level text"};
    for(const auto& [id,layer]:doc.layers)
        if(layer.common.clipping_base_id==text_layer_id)
            return Error{ErrorCode::InvalidArgument,"Detach clipped layers before outlining their base"};
    auto laid = layout_payload(src->text,shaper,fallback);
    if (!laid) {
        return laid.error();
    }

    if(laid.value().has_overflow||std::any_of(laid.value().glyphs.begin(),laid.value().glyphs.end(),
        [](const auto& pg){return pg.glyph.glyph_id==0;}))
        return Error{ErrorCode::InvalidArgument,"Resolve overflowing text or missing glyphs before outlining"};
    doc::Layer outline_layer;
    outline_layer.common.name = src->common.name + " (Outlines)";
    outline_layer.common.kind = doc::LayerKind::Vector;
    outline_layer.common.opacity = src->common.opacity;
    outline_layer.common.blend_mode = src->common.blend_mode;
    outline_layer.common.transform =
        Transform2d::translate(src->text.origin_x, src->text.origin_y).compose(src->common.transform);

    outline_layer.vector.paths = outlines(laid.value(),src->text.fill_color,&src->text);

    if(outline_layer.vector.paths.empty())
        return Error{ErrorCode::InvalidArgument,"No glyph outlines were available. The text was kept."};
    const Uuid new_id = outline_layer.common.id;
    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.push_back(std::make_unique<cmd::AddLayerCommand>(std::move(outline_layer)));
    // Preserve stacking relative to artwork above the original.
    steps.push_back(std::make_unique<cmd::ReorderLayerCommand>(new_id,
        static_cast<size_t>(it-doc.root_layer_ids.begin())+1));
    if (hide_source_text) {
        steps.push_back(std::make_unique<cmd::SetLayerOpacityCommand>(text_layer_id, 0.0f));
    }

    auto txn = std::make_unique<cmd::TransactionCommand>("Convert Text to Outlines", std::move(steps));
    auto res = dispatcher.dispatch(doc, std::move(txn));
    if (!res) {
        return res.error();
    }
    return new_id;
}

} // namespace omega::typo
