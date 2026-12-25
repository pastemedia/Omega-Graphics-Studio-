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

enum class GuideOrientation : uint8_t { Horizontal, Vertical };

struct Artboard {
    Uuid id = generate_uuid_v4();
    std::string name = "Artboard 1";
    Rect2d bounds{0.0, 0.0, 512.0, 512.0};
    ColorRgba background{1.0f, 1.0f, 1.0f, 1.0f};
};

struct Guide {
    Uuid id = generate_uuid_v4();
    GuideOrientation orientation = GuideOrientation::Vertical;
    double position = 0.0;
    bool locked = false;
};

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
    std::vector<Artboard> artboards;
    std::vector<Guide> guides;
    std::vector<Uuid> root_layer_ids;
    std::unordered_map<Uuid, Layer, UuidHash> layers;
    JsonValue extra_metadata = JsonValue::make_object();

    static Document create_from_physical(std::string title, PhysicalSize physical,
                                         double dpi_x, double dpi_y);

    [[nodiscard]] Document snapshot() const;
    [[nodiscard]] Layer* find_layer(const Uuid& layer_id) noexcept;
    [[nodiscard]] const Layer* find_layer(const Uuid& layer_id) const noexcept;
    [[nodiscard]] Artboard* find_artboard(const Uuid& id) noexcept;
    [[nodiscard]] const Artboard* find_artboard(const Uuid& id) const noexcept;
    [[nodiscard]] Guide* find_guide(const Uuid& id) noexcept;
    [[nodiscard]] const Guide* find_guide(const Uuid& id) const noexcept;
    [[nodiscard]] Result<void> validate_invariants() const;
    [[nodiscard]] bool would_create_cycle(const Uuid& layer_id, const Uuid& new_parent_id) const;
};

} // namespace omega::doc
