// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/document/tile_buffer.hpp"
#include "omega/foundation/geometry.hpp"

#include <cstdint>
#include <vector>

namespace omega::tools {

enum class SelectionOp : uint8_t { Replace, Add, Subtract, Intersect };

class SelectionMask {
public:
    SelectionMask(int32_t width, int32_t height);

    [[nodiscard]] int32_t width() const noexcept { return width_; }
    [[nodiscard]] int32_t height() const noexcept { return height_; }
    [[nodiscard]] uint8_t at(int32_t x, int32_t y) const noexcept;
    void set(int32_t x, int32_t y, uint8_t value);

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] Rect2d bounds() const noexcept;
    void clear();
    void select_all();

    void combine_pixel(int32_t x, int32_t y, uint8_t incoming, SelectionOp op);

    void select_rect(Rect2d rect, SelectionOp op = SelectionOp::Replace);
    void select_ellipse(Rect2d bounds, SelectionOp op = SelectionOp::Replace);
    void select_lasso(const std::vector<DocumentCoord>& polygon,
                      SelectionOp op = SelectionOp::Replace);
    void select_brush_dab(DocumentCoord center, double radius, double hardness = 0.8,
                          SelectionOp op = SelectionOp::Add);
    void select_magic_wand(const doc::SparseTileBuffer& tiles, int32_t seed_x, int32_t seed_y,
                           int32_t tolerance, bool contiguous = true,
                           SelectionOp op = SelectionOp::Replace);

    void invert();
    void feather(int32_t radius_px);
    void expand(int32_t radius_px);
    void contract(int32_t radius_px);

    [[nodiscard]] doc::RasterMask to_raster_mask() const;

private:
    int32_t width_ = 0;
    int32_t height_ = 0;
    std::vector<uint8_t> alpha_;
};

} // namespace omega::tools
