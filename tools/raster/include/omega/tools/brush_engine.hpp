// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/selection_engine.hpp"

#include <memory>
#include <unordered_map>

namespace omega::tools {

enum class BrushKind : uint8_t { SoftBrush, Pencil, Eraser };

struct BrushSettings {
    BrushKind kind = BrushKind::SoftBrush;
    double size_px = 16.0;
    double hardness = 0.7;
    double spacing = 0.2;
    float opacity = 1.0f;
    float flow = 1.0f;
    doc::ColorRgba color{0.0f, 0.0f, 0.0f, 1.0f};
    doc::BlendMode blend_mode = doc::BlendMode::Normal;
    bool pressure_size = true;
    bool pressure_opacity = false;
};

struct PointerSample {
    DocumentCoord pos{};
    float pressure = 1.0f;
    double timestamp_ms = 0.0;
};

// Native tile-based brush engine grouping each stroke into one PaintTileDeltaCommand undo entry.
class BrushEngine {
public:
    Result<void> begin_stroke(const doc::Document& doc, Uuid layer_id, BrushSettings settings,
                              const SelectionMask* selection = nullptr);
    Result<Rect2d> add_sample(doc::Document& doc, const PointerSample& sample);
    Result<void> end_stroke(doc::Document& doc, history::CommandDispatcher& dispatcher);
    void cancel_stroke(doc::Document& doc);

    [[nodiscard]] bool is_stroking() const noexcept { return active_; }
    [[nodiscard]] std::size_t dab_count() const noexcept { return dab_count_; }

private:
    void stamp_dab(doc::Layer& layer, DocumentCoord center, float pressure, Rect2d& dirty);
    void capture_tile_if_new(const doc::Layer& layer, TileKey key);
    static int32_t floor_div(int32_t a, int32_t b) noexcept;

    bool active_ = false;
    bool has_last_ = false;
    Uuid layer_id_{};
    BrushSettings settings_{};
    const SelectionMask* selection_ = nullptr;
    PointerSample last_sample_{};
    double residual_dist_ = 0.0;
    std::size_t dab_count_ = 0;
    std::unordered_map<TileKey, std::shared_ptr<const doc::TileData>, TileKeyHash> before_tiles_;
};

} // namespace omega::tools
