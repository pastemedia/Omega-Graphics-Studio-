// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/result.hpp"
#include "omega/foundation/uuid.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace omega::doc {

enum class ColorModel : uint8_t { Rgb, Cmyk, Grayscale };
enum class BitDepth : uint8_t { U8 = 8, U16 = 16, F32 = 32 };

struct Document {
    Uuid id = generate_uuid_v4();
    uint32_t schema_version = 1;
    Revision revision = 0;
    std::string title = "Untitled";
    PhysicalSize physical_size{210.0, 297.0, PhysicalUnit::Millimeters};
    PixelSize pixel_dimensions{512, 512};
    double dpi_x = 300.0;
    double dpi_y = 300.0;
    ColorModel color_model = ColorModel::Rgb;
    BitDepth bit_depth = BitDepth::U8;
    std::string icc_profile_name = "sRGB IEC61966-2.1";
    std::vector<Uuid> root_layer_ids;
    std::unordered_map<Uuid, Layer, UuidHash> layers;
    JsonValue extra_metadata = JsonValue::make_object();

    [[nodiscard]] Document snapshot() const;
    [[nodiscard]] Layer* find_layer(const Uuid& id) noexcept;
    [[nodiscard]] const Layer* find_layer(const Uuid& id) const noexcept;
    [[nodiscard]] Result<void> validate_invariants() const;
    [[nodiscard]] bool would_create_cycle(const Uuid& layer_id, const Uuid& new_parent_id) const;
};

} // namespace omega::doc
