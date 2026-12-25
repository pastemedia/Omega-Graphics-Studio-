// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/retouch_engine.hpp"

#include "omega/commands/commands.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace omega::tools {

namespace {

float patch_falloff(double dist, double radius, double hardness) noexcept {
    if (dist >= radius || radius <= 0.0) return 0.0f;
    const double norm = dist / radius;
    const double h = std::clamp(hardness, 0.0, 1.0);
    if (norm <= h) return 1.0f;
    const double t = (norm - h) / std::max(1e-6, 1.0 - h);
    return static_cast<float>(0.5 * (1.0 + std::cos(3.14159265358979323846 * t)));
}

Result<void> commit_patch_deltas(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                 Uuid layer_id, const doc::SparseTileBuffer& before,
                                 const doc::SparseTileBuffer& after,
                                 const std::string& label) {
    std::vector<cmd::TileDelta> deltas;
    for (const TileKey& key : after.tile_keys()) {
        auto a_tile = after.get_tile(key);
        auto b_tile = before.get_tile(key);
        if (a_tile != b_tile) {
            deltas.push_back(cmd::TileDelta{key, b_tile, a_tile});
        }
    }
    if (deltas.empty()) {
        return {};
    }
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::PaintTileDeltaCommand>(layer_id, std::move(deltas), label));
}

} // namespace

Result<void> CloneStampTool::apply_stamp(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                         Uuid layer_id, double src_x, double src_y, double dst_x,
                                         double dst_y, const RetouchSettings& cfg) {
    doc::Layer* layer = doc.find_layer(layer_id);
    if (!layer || layer->common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "CloneStamp requires a valid Raster layer"};
    }
    const double r = std::max(1.0, cfg.radius);
    const int32_t ir = static_cast<int32_t>(std::ceil(r));
    const doc::SparseTileBuffer before = layer->raster.tiles.snapshot();
    doc::SparseTileBuffer after = layer->raster.tiles.snapshot();

    for (int32_t dy = -ir; dy <= ir; ++dy) {
        for (int32_t dx = -ir; dx <= ir; ++dx) {
            const double dist = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
            const float w = patch_falloff(dist, r, cfg.hardness) * std::clamp(cfg.opacity, 0.0f, 1.0f);
            if (w <= 0.0f) continue;

            const int32_t sx = static_cast<int32_t>(std::lround(src_x)) + dx;
            const int32_t sy = static_cast<int32_t>(std::lround(src_y)) + dy;
            const int32_t tx = static_cast<int32_t>(std::lround(dst_x)) + dx;
            const int32_t ty = static_cast<int32_t>(std::lround(dst_y)) + dy;

            const doc::Rgba8 sp = before.get_pixel(sx, sy);
            const doc::Rgba8 dp = before.get_pixel(tx, ty);
            auto blend = [&](uint8_t s, uint8_t d) {
                return static_cast<uint8_t>(
                    std::clamp(std::lround(static_cast<double>(s) * w + static_cast<double>(d) * (1.0 - w)),
                               0L, 255L));
            };
            after.set_pixel(tx, ty,
                            doc::Rgba8{blend(sp.r, dp.r), blend(sp.g, dp.g), blend(sp.b, dp.b),
                                       blend(sp.a, dp.a)});
        }
    }
    return commit_patch_deltas(doc, dispatcher, layer_id, before, after, "Clone Stamp");
}

Result<void> HealingBrushTool::apply_heal(doc::Document& doc,
                                          history::CommandDispatcher& dispatcher, Uuid layer_id,
                                          double src_x, double src_y, double dst_x, double dst_y,
                                          const RetouchSettings& cfg) {
    doc::Layer* layer = doc.find_layer(layer_id);
    if (!layer || layer->common.kind != doc::LayerKind::Raster) {
        return Error{ErrorCode::InvalidArgument, "HealingBrush requires a valid Raster layer"};
    }
    const double r = std::max(1.0, cfg.radius);
    const int32_t ir = static_cast<int32_t>(std::ceil(r));
    const doc::SparseTileBuffer before = layer->raster.tiles.snapshot();
    doc::SparseTileBuffer after = layer->raster.tiles.snapshot();

    // Compute local mean RGB of source and destination patches.
    double s_sum[3]{0.0, 0.0, 0.0};
    double d_sum[3]{0.0, 0.0, 0.0};
    double w_sum = 0.0;
    for (int32_t dy = -ir; dy <= ir; ++dy) {
        for (int32_t dx = -ir; dx <= ir; ++dx) {
            const double dist = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
            if (dist >= r) continue;
            const int32_t sx = static_cast<int32_t>(std::lround(src_x)) + dx;
            const int32_t sy = static_cast<int32_t>(std::lround(src_y)) + dy;
            const int32_t tx = static_cast<int32_t>(std::lround(dst_x)) + dx;
            const int32_t ty = static_cast<int32_t>(std::lround(dst_y)) + dy;
            const doc::Rgba8 sp = before.get_pixel(sx, sy);
            const doc::Rgba8 dp = before.get_pixel(tx, ty);
            s_sum[0] += sp.r; s_sum[1] += sp.g; s_sum[2] += sp.b;
            d_sum[0] += dp.r; d_sum[1] += dp.g; d_sum[2] += dp.b;
            w_sum += 1.0;
        }
    }
    if (w_sum <= 0.0) return {};
    const double s_mean[3]{s_sum[0] / w_sum, s_sum[1] / w_sum, s_sum[2] / w_sum};
    const double d_mean[3]{d_sum[0] / w_sum, d_sum[1] / w_sum, d_sum[2] / w_sum};

    for (int32_t dy = -ir; dy <= ir; ++dy) {
        for (int32_t dx = -ir; dx <= ir; ++dx) {
            const double dist = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
            const float w = patch_falloff(dist, r, cfg.hardness) * std::clamp(cfg.opacity, 0.0f, 1.0f);
            if (w <= 0.0f) continue;

            const int32_t sx = static_cast<int32_t>(std::lround(src_x)) + dx;
            const int32_t sy = static_cast<int32_t>(std::lround(src_y)) + dy;
            const int32_t tx = static_cast<int32_t>(std::lround(dst_x)) + dx;
            const int32_t ty = static_cast<int32_t>(std::lround(dst_y)) + dy;
            const doc::Rgba8 sp = before.get_pixel(sx, sy);
            const doc::Rgba8 dp = before.get_pixel(tx, ty);

            auto heal_ch = [&](uint8_t s, uint8_t d, int c) {
                const double healed = d_mean[c] + (static_cast<double>(s) - s_mean[c]);
                const double clamped = std::clamp(healed, 0.0, 255.0);
                return static_cast<uint8_t>(
                    std::clamp(std::lround(clamped * w + static_cast<double>(d) * (1.0 - w)),
                               0L, 255L));
            };
            const uint8_t out_a = std::max(dp.a, static_cast<uint8_t>(std::lround(sp.a * w)));
            after.set_pixel(tx, ty,
                            doc::Rgba8{heal_ch(sp.r, dp.r, 0), heal_ch(sp.g, dp.g, 1),
                                       heal_ch(sp.b, dp.b, 2), out_a});
        }
    }
    return commit_patch_deltas(doc, dispatcher, layer_id, before, after, "Healing Brush");
}

} // namespace omega::tools
