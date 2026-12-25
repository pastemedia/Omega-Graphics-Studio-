// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace omega::tools {

[[nodiscard]] doc::Layer create_embedded_smart_object(
    std::string name, std::string mime_type, std::vector<uint8_t> source_bytes, int32_t width,
    int32_t height, const doc::SparseTileBuffer& proxy_tiles);

struct PerspectiveQuad {
    DocumentCoord tl{};
    DocumentCoord tr{};
    DocumentCoord br{};
    DocumentCoord bl{};
};

// Solves 8x8 projective homography (dst -> src) and warps source tiles with bilinear filtering.
Result<doc::SparseTileBuffer> warp_perspective_tiles(const doc::SparseTileBuffer& src,
                                                     const Rect2d& src_bounds,
                                                     const PerspectiveQuad& dst_quad);

struct MeshWarpGrid {
    int32_t cols = 2; // number of control points horizontally (>= 2)
    int32_t rows = 2; // number of control points vertically (>= 2)
    std::vector<DocumentCoord> points{}; // size == cols * rows

    [[nodiscard]] static MeshWarpGrid identity(const Rect2d& bounds, int32_t cols, int32_t rows);
};

Result<doc::SparseTileBuffer> warp_mesh_tiles(const doc::SparseTileBuffer& src,
                                              const Rect2d& src_bounds,
                                              const MeshWarpGrid& grid);

} // namespace omega::tools
