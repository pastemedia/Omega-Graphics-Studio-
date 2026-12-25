// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/selection_engine.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace omega::tools {

namespace {

inline uint8_t clamp_u8(double v) {
    return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}

bool point_in_poly(const std::vector<DocumentCoord>& poly, double px, double py) {
    bool inside = false;
    const std::size_t n = poly.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const auto& a = poly[i];
        const auto& b = poly[j];
        const bool crosses = ((a.y > py) != (b.y > py)) &&
                             (px < (b.x - a.x) * (py - a.y) / (b.y - a.y + 1e-12) + a.x);
        if (crosses) inside = !inside;
    }
    return inside;
}

doc::Rgba8 unpremul(doc::Rgba8 p) {
    if (p.a == 0) return doc::Rgba8{0, 0, 0, 0};
    if (p.a == 255) return p;
    const float inv = 255.0f / static_cast<float>(p.a);
    return doc::Rgba8{
        static_cast<uint8_t>(std::clamp(std::lround(p.r * inv), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(p.g * inv), 0L, 255L)),
        static_cast<uint8_t>(std::clamp(std::lround(p.b * inv), 0L, 255L)),
        p.a,
    };
}

int32_t max_channel_diff(doc::Rgba8 a, doc::Rgba8 b) {
    const doc::Rgba8 ua = unpremul(a);
    const doc::Rgba8 ub = unpremul(b);
    return std::max({std::abs(static_cast<int32_t>(ua.r) - static_cast<int32_t>(ub.r)),
                     std::abs(static_cast<int32_t>(ua.g) - static_cast<int32_t>(ub.g)),
                     std::abs(static_cast<int32_t>(ua.b) - static_cast<int32_t>(ub.b)),
                     std::abs(static_cast<int32_t>(ua.a) - static_cast<int32_t>(ub.a))});
}

} // namespace

SelectionMask::SelectionMask(int32_t width, int32_t height)
    : width_(std::max(0, width)),
      height_(std::max(0, height)),
      alpha_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0) {}

uint8_t SelectionMask::at(int32_t x, int32_t y) const noexcept {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return 0;
    return alpha_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                  static_cast<std::size_t>(x)];
}

void SelectionMask::set(int32_t x, int32_t y, uint8_t value) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    alpha_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
           static_cast<std::size_t>(x)] = value;
}

bool SelectionMask::is_empty() const noexcept {
    return std::all_of(alpha_.begin(), alpha_.end(), [](uint8_t v) { return v == 0; });
}

Rect2d SelectionMask::bounds() const noexcept {
    int32_t min_x = std::numeric_limits<int32_t>::max();
    int32_t min_y = std::numeric_limits<int32_t>::max();
    int32_t max_x = -1;
    int32_t max_y = -1;
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            if (at(x, y) > 0) {
                min_x = std::min(min_x, x);
                min_y = std::min(min_y, y);
                max_x = std::max(max_x, x);
                max_y = std::max(max_y, y);
            }
        }
    }
    if (max_x < 0) return Rect2d{};
    return Rect2d{static_cast<double>(min_x), static_cast<double>(min_y),
                  static_cast<double>(max_x - min_x + 1), static_cast<double>(max_y - min_y + 1)};
}

void SelectionMask::clear() {
    std::fill(alpha_.begin(), alpha_.end(), 0);
}

void SelectionMask::select_all() {
    std::fill(alpha_.begin(), alpha_.end(), 255);
}

void SelectionMask::combine_pixel(int32_t x, int32_t y, uint8_t incoming, SelectionOp op) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    const uint8_t cur = at(x, y);
    uint8_t next = cur;
    switch (op) {
    case SelectionOp::Replace:
        next = incoming;
        break;
    case SelectionOp::Add:
        next = static_cast<uint8_t>(std::min<int32_t>(255, cur + incoming));
        break;
    case SelectionOp::Subtract:
        next = static_cast<uint8_t>(std::max<int32_t>(0, cur - incoming));
        break;
    case SelectionOp::Intersect:
        next = static_cast<uint8_t>((static_cast<uint32_t>(cur) * incoming + 127U) / 255U);
        break;
    }
    set(x, y, next);
}

void SelectionMask::select_rect(Rect2d rect, SelectionOp op) {
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            const double px = static_cast<double>(x) + 0.5;
            const double py = static_cast<double>(y) + 0.5;
            const bool in = (px >= rect.x && px < rect.right() && py >= rect.y && py < rect.bottom());
            const uint8_t v = in ? 255 : 0;
            if (op == SelectionOp::Replace || op == SelectionOp::Intersect || in) {
                combine_pixel(x, y, v, op);
            }
        }
    }
}

void SelectionMask::select_ellipse(Rect2d bounds, SelectionOp op) {
    if (bounds.w <= 0.0 || bounds.h <= 0.0) {
        if (op == SelectionOp::Replace || op == SelectionOp::Intersect) clear();
        return;
    }
    const double cx = bounds.x + bounds.w * 0.5;
    const double cy = bounds.y + bounds.h * 0.5;
    const double rx = bounds.w * 0.5;
    const double ry = bounds.h * 0.5;
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            // 2x2 supersampling for crisp anti-aliased edge
            int hits = 0;
            for (int sy = 0; sy < 2; ++sy) {
                for (int sx = 0; sx < 2; ++sx) {
                    const double px = static_cast<double>(x) + (sx == 0 ? 0.25 : 0.75);
                    const double py = static_cast<double>(y) + (sy == 0 ? 0.25 : 0.75);
                    const double nx = (px - cx) / rx;
                    const double ny = (py - cy) / ry;
                    if (nx * nx + ny * ny <= 1.0) ++hits;
                }
            }
            const uint8_t v = clamp_u8(static_cast<double>(hits) * 255.0 / 4.0);
            if (op == SelectionOp::Replace || op == SelectionOp::Intersect || v > 0) {
                combine_pixel(x, y, v, op);
            }
        }
    }
}

void SelectionMask::select_lasso(const std::vector<DocumentCoord>& polygon, SelectionOp op) {
    if (polygon.size() < 3) {
        if (op == SelectionOp::Replace || op == SelectionOp::Intersect) clear();
        return;
    }
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            int hits = 0;
            for (int sy = 0; sy < 2; ++sy) {
                for (int sx = 0; sx < 2; ++sx) {
                    const double px = static_cast<double>(x) + (sx == 0 ? 0.25 : 0.75);
                    const double py = static_cast<double>(y) + (sy == 0 ? 0.25 : 0.75);
                    if (point_in_poly(polygon, px, py)) ++hits;
                }
            }
            const uint8_t v = clamp_u8(static_cast<double>(hits) * 255.0 / 4.0);
            if (op == SelectionOp::Replace || op == SelectionOp::Intersect || v > 0) {
                combine_pixel(x, y, v, op);
            }
        }
    }
}

void SelectionMask::select_brush_dab(DocumentCoord center, double radius, double hardness,
                                     SelectionOp op) {
    if (radius <= 0.0) return;
    const double h = std::clamp(hardness, 0.0, 1.0);
    const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(center.x - radius)));
    const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(center.y - radius)));
    const int32_t x1 = std::min(width_ - 1, static_cast<int32_t>(std::ceil(center.x + radius)));
    const int32_t y1 = std::min(height_ - 1, static_cast<int32_t>(std::ceil(center.y + radius)));
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            const double dx = static_cast<double>(x) + 0.5 - center.x;
            const double dy = static_cast<double>(y) + 0.5 - center.y;
            const double dist = std::sqrt(dx * dx + dy * dy) / radius;
            if (dist > 1.0) continue;
            double cov = 1.0;
            if (h < 1.0 && dist > h) {
                cov = 1.0 - (dist - h) / (1.0 - h);
            }
            combine_pixel(x, y, clamp_u8(cov * 255.0), op);
        }
    }
}

void SelectionMask::select_magic_wand(const doc::SparseTileBuffer& tiles, int32_t seed_x,
                                      int32_t seed_y, int32_t tolerance, bool contiguous,
                                      SelectionOp op) {
    if (seed_x < 0 || seed_y < 0 || seed_x >= width_ || seed_y >= height_) {
        return;
    }
    const int32_t tol = std::clamp(tolerance, 0, 255);
    const doc::Rgba8 seed = tiles.get_pixel(seed_x, seed_y);
    std::vector<uint8_t> matched(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0);

    if (contiguous) {
        std::queue<std::pair<int32_t, int32_t>> q;
        q.push({seed_x, seed_y});
        matched[static_cast<std::size_t>(seed_y) * static_cast<std::size_t>(width_) +
                static_cast<std::size_t>(seed_x)] = 255;
        while (!q.empty()) {
            const auto [cx, cy] = q.front();
            q.pop();
            const int32_t dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
            for (const auto& d : dirs) {
                const int32_t nx = cx + d[0];
                const int32_t ny = cy + d[1];
                if (nx < 0 || ny < 0 || nx >= width_ || ny >= height_) continue;
                const std::size_t idx =
                    static_cast<std::size_t>(ny) * static_cast<std::size_t>(width_) +
                    static_cast<std::size_t>(nx);
                if (matched[idx] != 0) continue;
                if (max_channel_diff(tiles.get_pixel(nx, ny), seed) <= tol) {
                    matched[idx] = 255;
                    q.push({nx, ny});
                }
            }
        }
    } else {
        for (int32_t y = 0; y < height_; ++y) {
            for (int32_t x = 0; x < width_; ++x) {
                if (max_channel_diff(tiles.get_pixel(x, y), seed) <= tol) {
                    matched[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                            static_cast<std::size_t>(x)] = 255;
                }
            }
        }
    }

    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            const uint8_t v =
                matched[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                        static_cast<std::size_t>(x)];
            if (op == SelectionOp::Replace || op == SelectionOp::Intersect || v > 0) {
                combine_pixel(x, y, v, op);
            }
        }
    }
}

void SelectionMask::invert() {
    for (uint8_t& v : alpha_) {
        v = static_cast<uint8_t>(255 - v);
    }
}

void SelectionMask::feather(int32_t radius_px) {
    if (radius_px <= 0 || width_ <= 0 || height_ <= 0) return;
    const int32_t r = std::min(radius_px, 64);
    std::vector<uint8_t> tmp(alpha_.size(), 0);
    for (int pass = 0; pass < 2; ++pass) {
        for (int32_t y = 0; y < height_; ++y) {
            for (int32_t x = 0; x < width_; ++x) {
                uint32_t sum = 0, cnt = 0;
                for (int32_t dx = -r; dx <= r; ++dx) {
                    const int32_t nx = std::clamp(x + dx, 0, width_ - 1);
                    sum += at(nx, y);
                    ++cnt;
                }
                tmp[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                    static_cast<std::size_t>(x)] = static_cast<uint8_t>(sum / cnt);
            }
        }
        for (int32_t y = 0; y < height_; ++y) {
            for (int32_t x = 0; x < width_; ++x) {
                uint32_t sum = 0, cnt = 0;
                for (int32_t dy = -r; dy <= r; ++dy) {
                    const int32_t ny = std::clamp(y + dy, 0, height_ - 1);
                    sum += tmp[static_cast<std::size_t>(ny) * static_cast<std::size_t>(width_) +
                               static_cast<std::size_t>(x)];
                    ++cnt;
                }
                set(x, y, static_cast<uint8_t>(sum / cnt));
            }
        }
    }
}

void SelectionMask::expand(int32_t radius_px) {
    if (radius_px <= 0 || width_ <= 0 || height_ <= 0) return;
    const int32_t r = std::min(radius_px, 64);
    std::vector<uint8_t> tmp(alpha_.size(), 0);
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            uint8_t best = 0;
            for (int32_t dx = -r; dx <= r; ++dx) {
                best = std::max(best, at(std::clamp(x + dx, 0, width_ - 1), y));
            }
            tmp[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                static_cast<std::size_t>(x)] = best;
        }
    }
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            uint8_t best = 0;
            for (int32_t dy = -r; dy <= r; ++dy) {
                best = std::max(
                    best, tmp[static_cast<std::size_t>(std::clamp(y + dy, 0, height_ - 1)) *
                                  static_cast<std::size_t>(width_) +
                              static_cast<std::size_t>(x)]);
            }
            set(x, y, best);
        }
    }
}

void SelectionMask::contract(int32_t radius_px) {
    if (radius_px <= 0 || width_ <= 0 || height_ <= 0) return;
    const int32_t r = std::min(radius_px, 64);
    std::vector<uint8_t> tmp(alpha_.size(), 255);
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            uint8_t best = 255;
            for (int32_t dx = -r; dx <= r; ++dx) {
                const int32_t nx = x + dx;
                const uint8_t v = (nx < 0 || nx >= width_) ? 0 : at(nx, y);
                best = std::min(best, v);
            }
            tmp[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                static_cast<std::size_t>(x)] = best;
        }
    }
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            uint8_t best = 255;
            for (int32_t dy = -r; dy <= r; ++dy) {
                const int32_t ny = y + dy;
                const uint8_t v =
                    (ny < 0 || ny >= height_)
                        ? 0
                        : tmp[static_cast<std::size_t>(ny) * static_cast<std::size_t>(width_) +
                              static_cast<std::size_t>(x)];
                best = std::min(best, v);
            }
            set(x, y, best);
        }
    }
}

doc::RasterMask SelectionMask::to_raster_mask() const {
    doc::RasterMask rm;
    rm.enabled = true;
    rm.inverted = false;
    for (int32_t y = 0; y < height_; ++y) {
        for (int32_t x = 0; x < width_; ++x) {
            const uint8_t v = at(x, y);
            if (v > 0) {
                rm.alpha_tiles.set_pixel(x, y, doc::Rgba8{v, v, v, v});
            }
        }
    }
    return rm;
}

} // namespace omega::tools
