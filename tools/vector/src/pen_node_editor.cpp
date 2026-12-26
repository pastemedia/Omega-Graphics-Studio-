// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/pen_node_editor.hpp"

#include <algorithm>
#include <cmath>

namespace omega::tools {

namespace {
double vec_len(double x, double y) {
    return std::sqrt(x * x + y * y);
}

DocumentCoord lerp_pt(DocumentCoord a, DocumentCoord b, double t) {
    return DocumentCoord{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

double perp_distance(DocumentCoord p, DocumentCoord a, DocumentCoord b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = vec_len(dx, dy);
    if (len < 1e-12) {
        return vec_len(p.x - a.x, p.y - a.y);
    }
    return std::abs(dy * p.x - dx * p.y + b.x * a.y - b.y * a.x) / len;
}

void rdp_recurse(const std::vector<DocumentCoord>& pts, std::size_t first, std::size_t last,
                 double eps, std::vector<uint8_t>& keep) {
    if (last <= first + 1) return;
    double best_d = -1.0;
    std::size_t best_i = first;
    for (std::size_t i = first + 1; i < last; ++i) {
        const double d = perp_distance(pts[i], pts[first], pts[last]);
        if (d > best_d) {
            best_d = d;
            best_i = i;
        }
    }
    if (best_d > eps) {
        keep[best_i] = 1;
        rdp_recurse(pts, first, best_i, eps, keep);
        rdp_recurse(pts, best_i, last, eps, keep);
    }
}
} // namespace

doc::VectorPath to_vector_path(const EditableBezierPath& path) {
    doc::VectorPath out;
    out.fill = path.fill;
    out.stroke = path.stroke;
    if (path.nodes.empty()) {
        return out;
    }
    out.move_to(path.nodes[0].anchor.x, path.nodes[0].anchor.y);
    const std::size_t n = path.nodes.size();
    const std::size_t segs = path.closed ? n : (n - 1);
    for (std::size_t i = 0; i < segs; ++i) {
        const BezierNode& a = path.nodes[i];
        const BezierNode& b = path.nodes[(i + 1) % n];
        if (a.handle_out.has_value() || b.handle_in.has_value()) {
            const DocumentCoord c1 = a.handle_out.value_or(a.anchor);
            const DocumentCoord c2 = b.handle_in.value_or(b.anchor);
            out.cubic_to(c1.x, c1.y, c2.x, c2.y, b.anchor.x, b.anchor.y);
        } else if (!(path.closed && i == n - 1)) {
            out.line_to(b.anchor.x, b.anchor.y);
        }
    }
    if (path.closed) {
        out.close();
    }
    return out;
}

EditableBezierPath from_vector_path(const doc::VectorPath& path) {
    EditableBezierPath out;
    out.fill = path.fill;
    out.stroke = path.stroke;
    for (const auto& s : path.segments) {
        if (s.cmd == doc::PathCmd::MoveTo) {
            BezierNode n;
            n.anchor = {s.x1, s.y1};
            out.nodes.push_back(n);
        } else if (s.cmd == doc::PathCmd::LineTo) {
            BezierNode n;
            n.anchor = {s.x1, s.y1};
            out.nodes.push_back(n);
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            if (!out.nodes.empty()) {
                out.nodes.back().handle_out = DocumentCoord{s.x1, s.y1};
            }
            BezierNode n;
            n.anchor = {s.x3, s.y3};
            n.handle_in = DocumentCoord{s.x2, s.y2};
            out.nodes.push_back(n);
        } else if (s.cmd == doc::PathCmd::Close) {
            out.closed = true;
            if (out.nodes.size() > 1) {
                const auto& first = out.nodes.front();
                const auto& last = out.nodes.back();
                if (vec_len(first.anchor.x - last.anchor.x, first.anchor.y - last.anchor.y) < 1e-6) {
                    if (last.handle_in) out.nodes.front().handle_in = last.handle_in;
                    out.nodes.pop_back();
                }
            }
        }
    }
    return out;
}

std::vector<ContourRange> contours(const doc::VectorPath& path) {
    std::vector<ContourRange> ranges;
    for (std::size_t i=0; i<path.segments.size(); ++i) {
        if (path.segments[i].cmd == doc::PathCmd::MoveTo) {
            if (!ranges.empty()) ranges.back().end=i;
            ranges.push_back({i,path.segments.size()});
        }
    }
    return ranges;
}

EditableBezierPath read_contour(const doc::VectorPath& path, ContourRange range) {
    if (range.first>=range.end || range.end>path.segments.size()) return {};
    doc::VectorPath part;
    part.segments.assign(path.segments.begin()+std::ptrdiff_t(range.first),path.segments.begin()+std::ptrdiff_t(range.end));
    part.stroke=path.stroke;
    part.fill=path.fill;
    return from_vector_path(part);
}

void replace_contour(doc::VectorPath& path, ContourRange range, const EditableBezierPath& edit) {
    if (range.first>=range.end || range.end>path.segments.size() || edit.nodes.empty()) return;
    const auto part=to_vector_path(edit);
    auto& v=path.segments;
    auto pos=v.erase(v.begin()+std::ptrdiff_t(range.first),v.begin()+std::ptrdiff_t(range.end));
    v.insert(pos,part.segments.begin(),part.segments.end());
}

void reverse_curve(EditableBezierPath& path) {
    std::reverse(path.nodes.begin(),path.nodes.end());
    for (auto& n:path.nodes) std::swap(n.handle_in,n.handle_out);
}

void sculpt_node(EditableBezierPath& path, std::size_t i, bool smooth) {
    const auto count=path.nodes.size();
    if (i>=count || count<2) return;
    auto& n=path.nodes[i];
    n.handle_in.reset();
    n.handle_out.reset();
    n.mode=HandleMode::Cusp;
    if (!smooth) return;
    auto a=(!i && !path.closed) ? n.anchor : path.nodes[(i+count-1)%count].anchor;
    auto b=(i+1==count && !path.closed) ? n.anchor : path.nodes[(i+1)%count].anchor;
    const double len=std::hypot(b.x-a.x,b.y-a.y);
    if (len<1e-9) return;
    const double dx=(b.x-a.x)/len,dy=(b.y-a.y)/len;
    auto arm=[&](DocumentCoord p,double sign){
        double d=sign*std::hypot(p.x-n.anchor.x,p.y-n.anchor.y)/3.;
        return DocumentCoord{n.anchor.x+d*dx,n.anchor.y+d*dy};
    };
    if (i || path.closed) n.handle_in=arm(a,-1);
    if (i+1<count || path.closed) n.handle_out=arm(b,1);
    n.mode=HandleMode::Smooth;
}

void PenTool::begin() {
    current_ = EditableBezierPath{};
}

void PenTool::add_anchor(DocumentCoord anchor, std::optional<DocumentCoord> handle_out,
                         HandleMode mode) {
    BezierNode node;
    node.anchor = anchor;
    node.handle_out = handle_out;
    node.mode = mode;
    if (handle_out.has_value() && mode != HandleMode::Cusp) {
        node.handle_in = DocumentCoord{2.0 * anchor.x - handle_out->x,
                                       2.0 * anchor.y - handle_out->y};
    }
    current_.nodes.push_back(node);
}

void PenTool::close() {
    current_.closed = true;
}

EditableBezierPath PenTool::finish() {
    EditableBezierPath out = std::move(current_);
    current_ = EditableBezierPath{};
    return out;
}

std::optional<std::size_t> NodeEditor::hit_test_anchor(const EditableBezierPath& path,
                                                       DocumentCoord pt, double tolerance) {
    for (std::size_t i = 0; i < path.nodes.size(); ++i) {
        const auto& a = path.nodes[i].anchor;
        if (vec_len(pt.x - a.x, pt.y - a.y) <= tolerance) {
            return i;
        }
    }
    return std::nullopt;
}

void NodeEditor::move_anchor(EditableBezierPath& path, std::size_t idx, double dx, double dy) {
    if (idx >= path.nodes.size()) return;
    BezierNode& n = path.nodes[idx];
    n.anchor.x += dx;
    n.anchor.y += dy;
    if (n.handle_in) {
        n.handle_in->x += dx;
        n.handle_in->y += dy;
    }
    if (n.handle_out) {
        n.handle_out->x += dx;
        n.handle_out->y += dy;
    }
}

void NodeEditor::move_handle_out(EditableBezierPath& path, std::size_t idx, DocumentCoord new_pos) {
    if (idx >= path.nodes.size()) return;
    BezierNode& n = path.nodes[idx];
    n.handle_out = new_pos;
    const double ox = new_pos.x - n.anchor.x;
    const double oy = new_pos.y - n.anchor.y;
    const double olen = vec_len(ox, oy);

    if (n.mode == HandleMode::Symmetric) {
        n.handle_in = DocumentCoord{n.anchor.x - ox, n.anchor.y - oy};
    } else if (n.mode == HandleMode::Smooth && n.handle_in.has_value() && olen > 1e-9) {
        const double ilen = vec_len(n.handle_in->x - n.anchor.x, n.handle_in->y - n.anchor.y);
        n.handle_in = DocumentCoord{n.anchor.x - (ox / olen) * ilen,
                                    n.anchor.y - (oy / olen) * ilen};
    }
}

void NodeEditor::move_handle_in(EditableBezierPath& path, std::size_t idx, DocumentCoord new_pos) {
    if (idx >= path.nodes.size()) return;
    BezierNode& n = path.nodes[idx];
    n.handle_in = new_pos;
    const double ix = new_pos.x - n.anchor.x;
    const double iy = new_pos.y - n.anchor.y;
    const double ilen = vec_len(ix, iy);

    if (n.mode == HandleMode::Symmetric) {
        n.handle_out = DocumentCoord{n.anchor.x - ix, n.anchor.y - iy};
    } else if (n.mode == HandleMode::Smooth && n.handle_out.has_value() && ilen > 1e-9) {
        const double olen = vec_len(n.handle_out->x - n.anchor.x, n.handle_out->y - n.anchor.y);
        n.handle_out = DocumentCoord{n.anchor.x - (ix / ilen) * olen,
                                     n.anchor.y - (iy / ilen) * olen};
    }
}

void NodeEditor::set_handle_mode(EditableBezierPath& path, std::size_t idx, HandleMode mode) {
    if (idx >= path.nodes.size()) return;
    BezierNode& n = path.nodes[idx];
    n.mode = mode;
    if (n.handle_out.has_value()) {
        move_handle_out(path, idx, *n.handle_out);
    } else if (n.handle_in.has_value()) {
        move_handle_in(path, idx, *n.handle_in);
    }
}

bool NodeEditor::insert_node_at(EditableBezierPath& path, std::size_t seg_index, double t) {
    const std::size_t n = path.nodes.size();
    if (n < 2) return false;
    const std::size_t max_seg = path.closed ? n : (n - 1);
    if (seg_index >= max_seg) return false;

    const double ct = std::clamp(t, 0.0, 1.0);
    const std::size_t next_idx = (seg_index + 1) % n;
    BezierNode& a = path.nodes[seg_index];
    BezierNode& b = path.nodes[next_idx];

    const DocumentCoord p0 = a.anchor;
    const DocumentCoord p1 = a.handle_out.value_or(p0);
    const DocumentCoord p3 = b.anchor;
    const DocumentCoord p2 = b.handle_in.value_or(p3);

    if (!a.handle_out && !b.handle_in) {
        BezierNode point;
        point.anchor=lerp_pt(p0,p3,ct);
        path.nodes.insert(path.nodes.begin()+std::ptrdiff_t(seg_index)+1,point);
        return true;
    }

    // Exact De Casteljau cubic subdivision
    const DocumentCoord p01 = lerp_pt(p0, p1, ct);
    const DocumentCoord p12 = lerp_pt(p1, p2, ct);
    const DocumentCoord p23 = lerp_pt(p2, p3, ct);
    const DocumentCoord p012 = lerp_pt(p01, p12, ct);
    const DocumentCoord p123 = lerp_pt(p12, p23, ct);
    const DocumentCoord p0123 = lerp_pt(p012, p123, ct);

    a.handle_out = p01;
    b.handle_in = p23;

    BezierNode inserted;
    inserted.anchor = p0123;
    inserted.handle_in = p012;
    inserted.handle_out = p123;
    inserted.mode = HandleMode::Smooth;

    path.nodes.insert(path.nodes.begin() + static_cast<std::ptrdiff_t>(seg_index + 1), inserted);
    return true;
}

bool NodeEditor::delete_node(EditableBezierPath& path, std::size_t idx) {
    if (idx >= path.nodes.size() || path.nodes.size() <= 2) {
        return false;
    }
    path.nodes.erase(path.nodes.begin() + static_cast<std::ptrdiff_t>(idx));
    return true;
}

doc::VectorPath simplify_path(const doc::VectorPath& input, double epsilon) {
    doc::VectorPath out;
    out.fill = input.fill;
    out.stroke = input.stroke;
    if (input.segments.empty() || epsilon <= 0.0) {
        return input;
    }

    struct Subpath {
        std::vector<DocumentCoord> pts;
        bool closed = false;
    };
    std::vector<Subpath> subpaths;
    Subpath cur;
    for (const auto& s : input.segments) {
        if (s.cmd == doc::PathCmd::MoveTo) {
            if (!cur.pts.empty()) {
                subpaths.push_back(std::move(cur));
                cur = Subpath{};
            }
            cur.pts.push_back({s.x1, s.y1});
        } else if (s.cmd == doc::PathCmd::LineTo) {
            cur.pts.push_back({s.x1, s.y1});
        } else if (s.cmd == doc::PathCmd::CubicTo) {
            const DocumentCoord p0 = cur.pts.empty() ? DocumentCoord{0, 0} : cur.pts.back();
            for (int k = 1; k <= 8; ++k) {
                const double t = static_cast<double>(k) / 8.0;
                const double u = 1.0 - t;
                const double x = u * u * u * p0.x + 3 * u * u * t * s.x1 +
                                 3 * u * t * t * s.x2 + t * t * t * s.x3;
                const double y = u * u * u * p0.y + 3 * u * u * t * s.y1 +
                                 3 * u * t * t * s.y2 + t * t * t * s.y3;
                cur.pts.push_back({x, y});
            }
        } else if (s.cmd == doc::PathCmd::Close) {
            cur.closed = true;
            if (!cur.pts.empty()) {
                subpaths.push_back(std::move(cur));
                cur = Subpath{};
            }
        }
    }
    if (!cur.pts.empty()) {
        subpaths.push_back(std::move(cur));
    }

    for (const auto& sp : subpaths) {
        if (sp.pts.size() <= 2) {
            if (!sp.pts.empty()) {
                out.move_to(sp.pts[0].x, sp.pts[0].y);
                for (std::size_t i = 1; i < sp.pts.size(); ++i) {
                    out.line_to(sp.pts[i].x, sp.pts[i].y);
                }
                if (sp.closed) out.close();
            }
            continue;
        }
        std::vector<uint8_t> keep(sp.pts.size(), 0);
        keep.front() = 1;
        keep.back() = 1;
        rdp_recurse(sp.pts, 0, sp.pts.size() - 1, epsilon, keep);

        bool first = true;
        for (std::size_t i = 0; i < sp.pts.size(); ++i) {
            if (!keep[i]) continue;
            if (first) {
                out.move_to(sp.pts[i].x, sp.pts[i].y);
                first = false;
            } else {
                out.line_to(sp.pts[i].x, sp.pts[i].y);
            }
        }
        if (sp.closed) out.close();
    }
    return out;
}

} // namespace omega::tools
