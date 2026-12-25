// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/smart_object_and_warp.hpp"

#include "omega/foundation/hash.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace omega::tools {

namespace {

doc::Rgba8 sample_bilinear(const doc::SparseTileBuffer& src, double sx, double sy,
                           const Rect2d& bounds) {
    if (sx < bounds.x - 0.5 || sy < bounds.y - 0.5 || sx > bounds.right() - 0.5 ||
        sy > bounds.bottom() - 0.5) {
        return doc::Rgba8{};
    }
    const int32_t x0 = static_cast<int32_t>(std::floor(sx));
    const int32_t y0 = static_cast<int32_t>(std::floor(sy));
    const double fx = sx - static_cast<double>(x0);
    const double fy = sy - static_cast<double>(y0);

    const doc::Rgba8 p00 = src.get_pixel(x0, y0);
    const doc::Rgba8 p10 = src.get_pixel(x0 + 1, y0);
    const doc::Rgba8 p01 = src.get_pixel(x0, y0 + 1);
    const doc::Rgba8 p11 = src.get_pixel(x0 + 1, y0 + 1);

    auto lerp_ch = [&](uint8_t c00, uint8_t c10, uint8_t c01, uint8_t c11) -> uint8_t {
        const double top = static_cast<double>(c00) * (1.0 - fx) + static_cast<double>(c10) * fx;
        const double bot = static_cast<double>(c01) * (1.0 - fx) + static_cast<double>(c11) * fx;
        const double val = top * (1.0 - fy) + bot * fy;
        return static_cast<uint8_t>(std::clamp(std::lround(val), 0L, 255L));
    };
    return doc::Rgba8{
        lerp_ch(p00.r, p10.r, p01.r, p11.r),
        lerp_ch(p00.g, p10.g, p01.g, p11.g),
        lerp_ch(p00.b, p10.b, p01.b, p11.b),
        lerp_ch(p00.a, p10.a, p01.a, p11.a),
    };
}

// Gaussian elimination with partial pivoting for 8x8 linear system A*x = b.
bool solve_8x8(std::array<std::array<double, 9>, 8>& m, std::array<double, 8>& x) noexcept {
    for (std::size_t col = 0; col < 8; ++col) {
        std::size_t pivot = col;
        double max_abs = std::abs(m[col][col]);
        for (std::size_t row = col + 1; row < 8; ++row) {
            if (std::abs(m[row][col]) > max_abs) {
                max_abs = std::abs(m[row][col]);
                pivot = row;
            }
        }
        if (max_abs < 1e-12) return false;
        if (pivot != col) std::swap(m[pivot], m[col]);
        const double div = m[col][col];
        for (std::size_t j = col; j < 9; ++j) m[col][j] /= div;
        for (std::size_t row = 0; row < 8; ++row) {
            if (row == col) continue;
            const double factor = m[row][col];
            for (std::size_t j = col; j < 9; ++j) {
                m[row][j] -= factor * m[col][j];
            }
        }
    }
    for (std::size_t i = 0; i < 8; ++i) x[i] = m[i][8];
    return true;
}

} // namespace

doc::Layer create_embedded_smart_object(std::string name, std::string mime_type,
                                        std::vector<uint8_t> source_bytes, int32_t width,
                                        int32_t height, const doc::SparseTileBuffer& proxy_tiles) {
    doc::Layer layer;
    layer.common.name = std::move(name);
    layer.common.kind = doc::LayerKind::SmartObject;
    layer.smart_object.is_linked = false;
    layer.smart_object.mime_type = std::move(mime_type);
    layer.smart_object.source_sha256 = sha256_hex(source_bytes);
    layer.smart_object.embedded_bytes = std::move(source_bytes);
    layer.smart_object.natural_width = width;
    layer.smart_object.natural_height = height;
    layer.smart_object.cached_proxy_tiles = proxy_tiles.snapshot();
    return layer;
}

Result<doc::SparseTileBuffer> warp_perspective_tiles(const doc::SparseTileBuffer& src,
                                                     const Rect2d& src_bounds,
                                                     const PerspectiveQuad& dst_quad) {
    if (src_bounds.empty()) {
        return Error{ErrorCode::InvalidArgument, "Source bounds for perspective warp are empty"};
    }

    // Solve homography mapping destination quad -> source rectangle (for clean inverse sampling).
    const DocumentCoord dst_pts[4] = {dst_quad.tl, dst_quad.tr, dst_quad.br, dst_quad.bl};
    const DocumentCoord src_pts[4] = {
        {src_bounds.x, src_bounds.y},
        {src_bounds.right(), src_bounds.y},
        {src_bounds.right(), src_bounds.bottom()},
        {src_bounds.x, src_bounds.bottom()},
    };

    std::array<std::array<double, 9>, 8> sys{};
    for (std::size_t i = 0; i < 4; ++i) {
        const double x = dst_pts[i].x;
        const double y = dst_pts[i].y;
        const double u = src_pts[i].x;
        const double v = src_pts[i].y;
        sys[i * 2] = {x, y, 1.0, 0.0, 0.0, 0.0, -u * x, -u * y, u};
        sys[i * 2 + 1] = {0.0, 0.0, 0.0, x, y, 1.0, -v * x, -v * y, v};
    }

    std::array<double, 8> h{};
    if (!solve_8x8(sys, h)) {
        return Error{ErrorCode::InvalidArgument, "Degenerate perspective quad (singular homography)"};
    }

    const double min_x = std::min({dst_quad.tl.x, dst_quad.tr.x, dst_quad.br.x, dst_quad.bl.x});
    const double max_x = std::max({dst_quad.tl.x, dst_quad.tr.x, dst_quad.br.x, dst_quad.bl.x});
    const double min_y = std::min({dst_quad.tl.y, dst_quad.tr.y, dst_quad.br.y, dst_quad.bl.y});
    const double max_y = std::max({dst_quad.tl.y, dst_quad.tr.y, dst_quad.br.y, dst_quad.bl.y});

    const int32_t ix0 = static_cast<int32_t>(std::floor(min_x));
    const int32_t ix1 = static_cast<int32_t>(std::ceil(max_x));
    const int32_t iy0 = static_cast<int32_t>(std::floor(min_y));
    const int32_t iy1 = static_cast<int32_t>(std::ceil(max_y));
    if (static_cast<int64_t>(ix1 - ix0) * static_cast<int64_t>(iy1 - iy0) > 16000000LL) {
        return Error{ErrorCode::ResourceLimit, "Perspective warp output exceeds 16M pixel cap"};
    }

    doc::SparseTileBuffer dst;
    for (int32_t y = iy0; y <= iy1; ++y) {
        const double dy = static_cast<double>(y) + 0.5;
        for (int32_t x = ix0; x <= ix1; ++x) {
            const double dx = static_cast<double>(x) + 0.5;
            const double denom = h[6] * dx + h[7] * dy + 1.0;
            if (std::abs(denom) < 1e-9) continue;
            const double su = (h[0] * dx + h[1] * dy + h[2]) / denom;
            const double sv = (h[3] * dx + h[4] * dy + h[5]) / denom;
            const doc::Rgba8 px = sample_bilinear(src, su, sv, src_bounds);
            if (px.a > 0) {
                dst.set_pixel(x, y, px);
            }
        }
    }
    return dst;
}

MeshWarpGrid MeshWarpGrid::identity(const Rect2d& bounds, int32_t cols, int32_t rows) {
    MeshWarpGrid g;
    g.cols = std::max<int32_t>(2, cols);
    g.rows = std::max<int32_t>(2, rows);
    g.points.reserve(static_cast<std::size_t>(g.cols) * static_cast<std::size_t>(g.rows));
    for (int32_t r = 0; r < g.rows; ++r) {
        const double v = static_cast<double>(r) / static_cast<double>(g.rows - 1);
        for (int32_t c = 0; c < g.cols; ++c) {
            const double u = static_cast<double>(c) / static_cast<double>(g.cols - 1);
            g.points.push_back(DocumentCoord{bounds.x + u * bounds.w, bounds.y + v * bounds.h});
        }
    }
    return g;
}

Result<doc::SparseTileBuffer> warp_mesh_tiles(const doc::SparseTileBuffer& src,
                                              const Rect2d& src_bounds,
                                              const MeshWarpGrid& grid) {
    if (src_bounds.empty() || grid.cols < 2 || grid.rows < 2 ||
        grid.points.size() !=
            static_cast<std::size_t>(grid.cols) * static_cast<std::size_t>(grid.rows)) {
        return Error{ErrorCode::InvalidArgument, "Invalid mesh warp grid or source bounds"};
    }

    auto pt_at = [&](int32_t c, int32_t r) -> DocumentCoord {
        return grid.points[static_cast<std::size_t>(r) * static_cast<std::size_t>(grid.cols) +
                           static_cast<std::size_t>(c)];
    };

    doc::SparseTileBuffer dst;
    for (int32_t r = 0; r < grid.rows - 1; ++r) {
        const double v0 = static_cast<double>(r) / static_cast<double>(grid.rows - 1);
        const double v1 = static_cast<double>(r + 1) / static_cast<double>(grid.rows - 1);
        for (int32_t c = 0; c < grid.cols - 1; ++c) {
            const double u0 = static_cast<double>(c) / static_cast<double>(grid.cols - 1);
            const double u1 = static_cast<double>(c + 1) / static_cast<double>(grid.cols - 1);

            const Rect2d cell_src{src_bounds.x + u0 * src_bounds.w,
                                  src_bounds.y + v0 * src_bounds.h,
                                  (u1 - u0) * src_bounds.w, (v1 - v0) * src_bounds.h};
            const PerspectiveQuad cell_dst{pt_at(c, r), pt_at(c + 1, r), pt_at(c + 1, r + 1),
                                           pt_at(c, r + 1)};
            auto cell_res = warp_perspective_tiles(src, cell_src, cell_dst);
            if (!cell_res) continue;
            for (const TileKey& tk : cell_res.value().tile_keys()) {
                auto tile = cell_res.value().get_tile(tk);
                if (!tile) continue;
                for (int32_t ly = 0; ly < doc::TileData::kSize; ++ly) {
                    for (int32_t lx = 0; lx < doc::TileData::kSize; ++lx) {
                        const std::size_t idx =
                            (static_cast<std::size_t>(ly) * doc::TileData::kSize +
                             static_cast<std::size_t>(lx)) *
                            4U;
                        const uint8_t a = tile->pixels[idx + 3];
                        if (a > 0) {
                            dst.set_pixel(tk.tx * doc::TileData::kSize + lx,
                                          tk.ty * doc::TileData::kSize + ly,
                                          doc::Rgba8{tile->pixels[idx + 0], tile->pixels[idx + 1],
                                                     tile->pixels[idx + 2], a});
                        }
                    }
                }
            }
        }
    }
    return dst;
}

} // namespace omega::tools
