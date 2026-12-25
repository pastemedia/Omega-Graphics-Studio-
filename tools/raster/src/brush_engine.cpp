// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/brush_engine.hpp"

#include <algorithm>
#include <cmath>

namespace omega::tools {

int32_t BrushEngine::floor_div(int32_t a, int32_t b) noexcept {
    int32_t q = a / b;
    const int32_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) {
        --q;
    }
    return q;
}

void BrushEngine::capture_tile_if_new(const doc::Layer& layer, TileKey key) {
    if (!before_tiles_.contains(key)) {
        before_tiles_.emplace(key, layer.raster.tiles.get_tile(key));
    }
}

Result<void> BrushEngine::begin_stroke(const doc::Document& doc, Uuid layer_id,
                                       BrushSettings settings, const SelectionMask* selection) {
    const doc::Layer* layer = doc.find_layer(layer_id);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Brush target layer not found"};
    }
    if (layer->common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "Brush requires a raster layer"};
    }
    if (layer->common.lock_flags & doc::LockPixels) {
        return Error{ErrorCode::Locked, "Brush target layer pixels are locked"};
    }
    active_ = true;
    has_last_ = false;
    layer_id_ = layer_id;
    settings_ = settings;
    settings_.size_px = std::max(1.0, settings_.size_px);
    settings_.hardness = std::clamp(settings_.hardness, 0.0, 1.0);
    settings_.spacing = std::clamp(settings_.spacing, 0.05, 2.0);
    settings_.opacity = std::clamp(settings_.opacity, 0.0f, 1.0f);
    settings_.flow = std::clamp(settings_.flow, 0.0f, 1.0f);
    selection_ = selection;
    residual_dist_ = 0.0;
    dab_count_ = 0;
    before_tiles_.clear();
    return {};
}

void BrushEngine::stamp_dab(doc::Layer& layer, DocumentCoord center, float pressure,
                            Rect2d& dirty) {
    const float p = std::clamp(pressure, 0.05f, 1.0f);
    const double diam =
        settings_.pressure_size ? std::max(1.0, settings_.size_px * static_cast<double>(p))
                                : settings_.size_px;
    const double radius = diam * 0.5;
    const float eff_alpha = settings_.opacity * settings_.flow *
                            (settings_.pressure_opacity ? p : 1.0f) * settings_.color.a;
    if (eff_alpha <= 0.0f) {
        return;
    }

    const int32_t x0 = static_cast<int32_t>(std::floor(center.x - radius));
    const int32_t y0 = static_cast<int32_t>(std::floor(center.y - radius));
    const int32_t x1 = static_cast<int32_t>(std::ceil(center.x + radius));
    const int32_t y1 = static_cast<int32_t>(std::ceil(center.y + radius));

    dirty = dirty.united(Rect2d{static_cast<double>(x0), static_cast<double>(y0),
                                static_cast<double>(x1 - x0 + 1),
                                static_cast<double>(y1 - y0 + 1)});

    const double hardness =
        (settings_.kind == BrushKind::Pencil) ? 1.0 : settings_.hardness;

    auto to_u8 = [](float v) {
        return static_cast<uint8_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L));
    };

    const bool lock_alpha = (layer.common.lock_flags & doc::LockTransparency) != 0;

    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            const double dx = static_cast<double>(x) + 0.5 - center.x;
            const double dy = static_cast<double>(y) + 0.5 - center.y;
            const double dist = std::sqrt(dx * dx + dy * dy) / std::max(0.5, radius);
            if (dist > 1.0) {
                continue;
            }
            float cov = 1.0f;
            if (hardness < 1.0 && dist > hardness) {
                cov = static_cast<float>(1.0 - (dist - hardness) / (1.0 - hardness));
            }
            if (selection_) {
                cov *= static_cast<float>(selection_->at(x, y)) / 255.0f;
            }
            const float sa = std::clamp(cov * eff_alpha, 0.0f, 1.0f);
            if (sa <= 0.0f) {
                continue;
            }

            const TileKey key{floor_div(x, doc::TileData::kSize),
                              floor_div(y, doc::TileData::kSize)};
            capture_tile_if_new(layer, key);

            const doc::Rgba8 dst = layer.raster.tiles.get_pixel(x, y);
            const float dr = static_cast<float>(dst.r) / 255.0f;
            const float dg = static_cast<float>(dst.g) / 255.0f;
            const float db = static_cast<float>(dst.b) / 255.0f;
            const float da = static_cast<float>(dst.a) / 255.0f;

            if (settings_.kind == BrushKind::Eraser) {
                if (lock_alpha) continue;
                const float keep = 1.0f - sa;
                layer.raster.tiles.set_pixel(
                    x, y, doc::Rgba8{to_u8(dr * keep), to_u8(dg * keep), to_u8(db * keep),
                                     to_u8(da * keep)});
                continue;
            }

            const float sr = settings_.color.r * sa;
            const float sg = settings_.color.g * sa;
            const float sb = settings_.color.b * sa;

            float out_r = sr + dr * (1.0f - sa);
            float out_g = sg + dg * (1.0f - sa);
            float out_b = sb + db * (1.0f - sa);
            float out_a = lock_alpha ? da : (sa + da * (1.0f - sa));

            if (settings_.blend_mode == doc::BlendMode::Multiply) {
                out_r = sr * dr + sr * (1.0f - da) + dr * (1.0f - sa);
                out_g = sg * dg + sg * (1.0f - da) + dg * (1.0f - sa);
                out_b = sb * db + sb * (1.0f - da) + db * (1.0f - sa);
            } else if (settings_.blend_mode == doc::BlendMode::Screen) {
                out_r = sr + dr - sr * dr;
                out_g = sg + dg - sg * dg;
                out_b = sb + db - sb * db;
            }

            if (lock_alpha && da > 0.0f) {
                out_r = std::min(out_r, da);
                out_g = std::min(out_g, da);
                out_b = std::min(out_b, da);
            }
            layer.raster.tiles.set_pixel(
                x, y, doc::Rgba8{to_u8(out_r), to_u8(out_g), to_u8(out_b), to_u8(out_a)});
        }
    }
    ++dab_count_;
}

Result<Rect2d> BrushEngine::add_sample(doc::Document& doc, const PointerSample& sample) {
    if (!active_) {
        return Error{ErrorCode::InvalidArgument, "Brush stroke is not active"};
    }
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Brush target layer disappeared"};
    }

    Rect2d dirty{};
    if (!has_last_) {
        stamp_dab(*layer, sample.pos, sample.pressure, dirty);
        last_sample_ = sample;
        has_last_ = true;
        return dirty;
    }

    const double dx = sample.pos.x - last_sample_.pos.x;
    const double dy = sample.pos.y - last_sample_.pos.y;
    const double dist = std::sqrt(dx * dx + dy * dy);
    const double avg_p = 0.5 * (static_cast<double>(last_sample_.pressure) +
                                static_cast<double>(sample.pressure));
    const double eff_diam =
        settings_.pressure_size ? std::max(1.0, settings_.size_px * std::max(0.05, avg_p))
                                : settings_.size_px;
    const double step = std::max(1.0, eff_diam * settings_.spacing);

    double traveled = step - residual_dist_;
    if (dist > 0.0) {
        while (traveled <= dist) {
            const double t = traveled / dist;
            const DocumentCoord pt{last_sample_.pos.x + dx * t, last_sample_.pos.y + dy * t};
            const float pr = last_sample_.pressure +
                             static_cast<float>((sample.pressure - last_sample_.pressure) * t);
            stamp_dab(*layer, pt, pr, dirty);
            traveled += step;
        }
        residual_dist_ = dist - (traveled - step);
    }

    last_sample_ = sample;
    return dirty;
}

Result<void> BrushEngine::end_stroke(doc::Document& doc, history::CommandDispatcher& dispatcher) {
    if (!active_) {
        return Error{ErrorCode::InvalidArgument, "No active brush stroke to finish"};
    }
    doc::Layer* layer = doc.find_layer(layer_id_);
    if (!layer) {
        active_ = false;
        before_tiles_.clear();
        return Error{ErrorCode::NotFound, "Brush target layer missing at stroke end"};
    }

    std::vector<cmd::TileDelta> deltas;
    deltas.reserve(before_tiles_.size());
    for (const auto& [key, before_ptr] : before_tiles_) {
        auto after_ptr = layer->raster.tiles.get_tile(key);
        deltas.push_back(cmd::TileDelta{key, before_ptr, after_ptr});
        // Restore prior tile state so CommandDispatcher::execute() applies deltas cleanly.
        layer->raster.tiles.set_tile(key, before_ptr);
    }

    const std::string label = (settings_.kind == BrushKind::Eraser)
                                  ? "Eraser Stroke"
                                  : ((settings_.kind == BrushKind::Pencil) ? "Pencil Stroke"
                                                                           : "Brush Stroke");
    active_ = false;
    has_last_ = false;
    before_tiles_.clear();
    selection_ = nullptr;

    if (deltas.empty()) {
        return {};
    }
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::PaintTileDeltaCommand>(layer_id_, std::move(deltas), label),
        /*allow_coalesce=*/false);
}

void BrushEngine::cancel_stroke(doc::Document& doc) {
    if (!active_) return;
    if (doc::Layer* layer = doc.find_layer(layer_id_)) {
        for (const auto& [key, before_ptr] : before_tiles_) {
            layer->raster.tiles.set_tile(key, before_ptr);
        }
    }
    active_ = false;
    has_last_ = false;
    before_tiles_.clear();
    selection_ = nullptr;
}

} // namespace omega::tools
