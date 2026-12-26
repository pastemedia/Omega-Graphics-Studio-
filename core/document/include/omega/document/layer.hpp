// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/tile_buffer.hpp"
#include "omega/document/vector_path.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/uuid.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace omega::doc {

using Revision = uint64_t;

enum class LayerKind : uint8_t {
    Raster,
    Vector,
    Text,
    Shape,
    Adjustment,
    Group,
    SmartObject,
    Fill,
    Reference
};

enum class BlendMode : uint8_t { Normal, Multiply, Screen, Overlay };

enum LockFlags : uint32_t {
    LockNone = 0,
    LockPosition = 1U << 0U,
    LockPixels = 1U << 1U,
    LockTransparency = 1U << 2U,
    LockAll = 0xFFFFFFFFU
};

struct LayerCommon {
    Uuid id = generate_uuid_v4();
    std::string name;
    LayerKind kind = LayerKind::Raster;
    bool visible = true;
    uint32_t lock_flags = LockNone;
    float opacity = 1.0f;
    BlendMode blend_mode = BlendMode::Normal;
    Transform2d transform = Transform2d::identity();
    std::optional<Uuid> clipping_base_id;
    Revision revision = 0;
    JsonValue extra_metadata = JsonValue::make_object();
};

struct RasterPayload {
    SparseTileBuffer tiles;
};

struct VectorPayload {
    std::vector<VectorPath> paths;
    std::string raw_svg; // optional preserved sanitized SVG source
};

enum class TextAlign : uint8_t { Left, Center, Right, Justify };
enum class TextLayoutMode : uint8_t { Point, Frame, OnPath };

struct TextInk { std::size_t start, end; ColorRgba color; };

struct TextPayload {
    std::string text_utf8{};
    std::string font_path{};
    double font_size_px = 36.0;
    ColorRgba fill_color{0.0f, 0.0f, 0.0f, 1.0f};
    double origin_x = 0.0;
    double origin_y = 0.0;
    TextLayoutMode layout_mode = TextLayoutMode::Point;
    TextAlign align = TextAlign::Left;
    double frame_width = 0.0;
    double frame_height = 0.0;
    int32_t column_count = 1;
    double column_gap_px = 16.0;
    double tracking_em = 0.0;
    double leading_multiplier = 1.25;
    std::vector<std::string> fallback_fonts{};
    std::optional<VectorPath> guide_path = std::nullopt;
    double path_start_offset = 0.0;
    // Sorted, nonoverlapping UTF-8 ranges. Glyph clusters use their leading byte.
    std::vector<TextInk> inks;
    ColorRgba ink_at(std::size_t offset) const {
        std::size_t lo=0,hi=inks.size();
        while(lo<hi){
            auto mid=lo+(hi-lo)/2;
            if(inks[mid].end<=offset)lo=mid+1;
            else hi=mid;
        }
        return lo<inks.size()&&inks[lo].start<=offset?inks[lo].color:fill_color;
    }
};

struct GroupPayload {
    std::vector<Uuid> child_ids;
};

struct AdjustmentPayload {
    std::string filter_id;
    JsonValue parameters = JsonValue::make_object();
};

struct FillPayload {
    ColorRgba solid_color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct SmartObjectPayload {
    bool is_linked = false;
    std::string source_path{};
    std::string mime_type{};
    std::string source_sha256{};
    std::vector<uint8_t> embedded_bytes{};
    int32_t natural_width = 0;
    int32_t natural_height = 0;
    SparseTileBuffer cached_proxy_tiles{};
};

struct RasterMask {
    SparseTileBuffer alpha_tiles;
    bool enabled = true;
    bool inverted = false;
};

struct VectorMask {
    std::vector<VectorPath> paths;
    bool enabled = true;
    bool inverted = false;
};

struct Layer {
    LayerCommon common;
    RasterPayload raster;
    VectorPayload vector;
    TextPayload text;
    GroupPayload group;
    AdjustmentPayload adjustment;
    FillPayload fill;
    SmartObjectPayload smart_object{};
    std::optional<RasterMask> raster_mask;
    std::optional<VectorMask> vector_mask;

    [[nodiscard]] Layer snapshot() const {
        Layer copy = *this;
        copy.raster.tiles = raster.tiles.snapshot();
        copy.smart_object.cached_proxy_tiles = smart_object.cached_proxy_tiles.snapshot();
        if (raster_mask.has_value()) {
            copy.raster_mask->alpha_tiles = raster_mask->alpha_tiles.snapshot();
        }
        return copy;
    }
};

std::string_view layer_kind_to_string(LayerKind kind) noexcept;
std::optional<LayerKind> layer_kind_from_string(std::string_view s) noexcept;
std::string_view blend_mode_to_string(BlendMode mode) noexcept;
std::optional<BlendMode> blend_mode_from_string(std::string_view s) noexcept;

} // namespace omega::doc
