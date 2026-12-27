// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/vector_arrange.hpp"

#include "omega/tools/vector_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace omega::tools {

namespace {

Rect2d expand_rect(const Rect2d& r, double pad) noexcept {
    if (r.empty() || pad <= 0.0) return r;
    return Rect2d{r.x - pad, r.y - pad, r.w + pad * 2.0, r.h + pad * 2.0};
}

Rect2d compute_layer_world_bounds_impl(const doc::Document& doc, const doc::Layer& layer,
                                       bool use_preview_bounds,
                                       std::unordered_set<Uuid, UuidHash>& visited) {
    if (!visited.insert(layer.common.id).second) {
        return Rect2d{};
    }

    Rect2d local{};
    switch (layer.common.kind) {
    case doc::LayerKind::Vector:
    case doc::LayerKind::Shape:
        for (const auto& vp : layer.vector.paths) {
            Rect2d pb = compute_path_bounds(vp);
            if (use_preview_bounds && vp.stroke && vp.stroke->width > 0.0) {
                pb = expand_rect(pb, vp.stroke->width * 0.5);
            }
            local = local.united(pb);
        }
        break;
    case doc::LayerKind::Raster:
        local = layer.raster.tiles.compute_bounds();
        break;
    case doc::LayerKind::SmartObject:
        local = layer.smart_object.cached_proxy_tiles.compute_bounds();
        if (local.empty() && layer.smart_object.natural_width > 0 &&
            layer.smart_object.natural_height > 0) {
            local = Rect2d{0.0, 0.0, static_cast<double>(layer.smart_object.natural_width),
                           static_cast<double>(layer.smart_object.natural_height)};
        }
        break;
    case doc::LayerKind::Text:
        if (layer.text.layout_mode == doc::TextLayoutMode::Frame && layer.text.frame_width > 0.0 &&
            layer.text.frame_height > 0.0) {
            local = Rect2d{layer.text.origin_x, layer.text.origin_y, layer.text.frame_width,
                           layer.text.frame_height};
        } else {
            const double fs = std::max(1.0, layer.text.font_size_px);
            const double est_w =
                std::max(fs, static_cast<double>(layer.text.text_utf8.size()) * fs * 0.55);
            const double est_h = std::max(1.0, fs * std::max(0.5, layer.text.leading_multiplier));
            local = Rect2d{layer.text.origin_x, layer.text.origin_y - fs, est_w, est_h};
        }
        break;
    case doc::LayerKind::Group:
        for (const Uuid& cid : layer.group.child_ids) {
            if (const doc::Layer* child = doc.find_layer(cid)) {
                local = local.united(
                    compute_layer_world_bounds_impl(doc, *child, use_preview_bounds, visited));
            }
        }
        break;
    case doc::LayerKind::Fill:
        if (doc.pixel_dimensions.width > 0 && doc.pixel_dimensions.height > 0) {
            local = Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                           static_cast<double>(doc.pixel_dimensions.height)};
        }
        break;
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::Reference:
        return Rect2d{};
    }

    visited.erase(layer.common.id);
    if (local.empty()) {
        return Rect2d{};
    }
    return layer.common.transform.map_rect(local);
}

std::vector<Uuid> deduplicate_ids(const std::vector<Uuid>& ids) {
    std::vector<Uuid> out;
    out.reserve(ids.size());
    std::unordered_set<Uuid, UuidHash> seen;
    for (const auto& id : ids) {
        if (seen.insert(id).second) {
            out.push_back(id);
        }
    }
    return out;
}

bool is_external_reference(AlignReference ref) noexcept {
    return ref == AlignReference::Artboard || ref == AlignReference::Canvas ||
           ref == AlignReference::ActiveSelection;
}

struct ArrangeItem {
    Uuid id;
    Rect2d bounds;
    Transform2d xform;
    bool locked = false;
    std::size_t order_index = 0;
};

Result<Rect2d> resolve_reference_rect(const doc::Document& doc,
                                      const std::vector<ArrangeItem>& items,
                                      const std::vector<Uuid>& dedup_ids, AlignReference ref,
                                      const std::optional<Uuid>& key_object_id,
                                      const std::optional<Uuid>& artboard_id,
                                      const std::optional<Rect2d>& active_selection_rect,
                                      bool use_preview_bounds,
                                      std::optional<Uuid>& anchor_id_out) {
    anchor_id_out.reset();
    switch (ref) {
    case AlignReference::SelectionBounds: {
        Rect2d u{};
        for (const auto& it : items) {
            u = u.united(it.bounds);
        }
        return u;
    }
    case AlignReference::KeyObject: {
        if (!key_object_id.has_value()) {
            return Error{ErrorCode::InvalidArgument, "Key object reference requires key_object_id"};
        }
        const doc::Layer* kl = doc.find_layer(*key_object_id);
        if (!kl) {
            return Error{ErrorCode::NotFound, "Key object layer not found"};
        }
        anchor_id_out = *key_object_id;
        return compute_layer_world_bounds(doc, *kl, use_preview_bounds);
    }
    case AlignReference::FirstSelected: {
        if (dedup_ids.empty()) {
            return Error{ErrorCode::InvalidArgument, "No layers selected"};
        }
        const Uuid fid = dedup_ids.front();
        const doc::Layer* fl = doc.find_layer(fid);
        if (!fl) {
            return Error{ErrorCode::NotFound, "First selected layer not found"};
        }
        anchor_id_out = fid;
        return compute_layer_world_bounds(doc, *fl, use_preview_bounds);
    }
    case AlignReference::LastSelected: {
        if (dedup_ids.empty()) {
            return Error{ErrorCode::InvalidArgument, "No layers selected"};
        }
        const Uuid lid = dedup_ids.back();
        const doc::Layer* ll = doc.find_layer(lid);
        if (!ll) {
            return Error{ErrorCode::NotFound, "Last selected layer not found"};
        }
        anchor_id_out = lid;
        return compute_layer_world_bounds(doc, *ll, use_preview_bounds);
    }
    case AlignReference::Artboard: {
        if (artboard_id.has_value()) {
            if (const doc::Artboard* ab = doc.find_artboard(*artboard_id)) {
                return ab->bounds;
            }
            return Error{ErrorCode::NotFound, "Specified artboard not found"};
        }
        if (!doc.artboards.empty()) {
            return doc.artboards.front().bounds;
        }
        return Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                      static_cast<double>(doc.pixel_dimensions.height)};
    }
    case AlignReference::Canvas:
        return Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                      static_cast<double>(doc.pixel_dimensions.height)};
    case AlignReference::ActiveSelection:
        if (!active_selection_rect.has_value() || active_selection_rect->empty()) {
            return Error{ErrorCode::InvalidArgument, "Active selection rect is empty"};
        }
        return *active_selection_rect;
    }
    return Rect2d{};
}

Result<std::vector<ArrangeItem>> collect_items(const doc::Document& doc,
                                               const std::vector<Uuid>& dedup_ids,
                                               bool use_preview_bounds, bool include_empty) {
    std::vector<ArrangeItem> items;
    items.reserve(dedup_ids.size());
    for (std::size_t i = 0; i < dedup_ids.size(); ++i) {
        const doc::Layer* l = doc.find_layer(dedup_ids[i]);
        if (!l) {
            return Error{ErrorCode::NotFound, "Layer not found for arrange"};
        }
        const Rect2d b = compute_layer_world_bounds(doc, *l, use_preview_bounds);
        if (!include_empty && b.empty()) {
            continue;
        }
        items.push_back(ArrangeItem{dedup_ids[i], b, l->common.transform,
                                    (l->common.lock_flags & doc::LockPosition) != 0, i});
    }
    return items;
}

double maybe_snap_px(double value, bool snap) noexcept {
    return snap ? std::round(value) : value;
}

std::optional<std::size_t> find_anchor_index(const std::vector<ArrangeItem>& items,
                                             const std::optional<Uuid>& anchor_id) {
    if (!anchor_id.has_value()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].id == *anchor_id) {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace

Rect2d compute_layer_world_bounds(const doc::Document& doc, const doc::Layer& layer,
                                  bool use_preview_bounds) {
    std::unordered_set<Uuid, UuidHash> visited;
    return compute_layer_world_bounds_impl(doc, layer, use_preview_bounds, visited);
}

Result<void> align_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                          const std::vector<Uuid>& layer_ids, AlignEdge edge) {
    AlignOptions opts;
    opts.reference = AlignReference::SelectionBounds;
    return align_layers_advanced(doc, dispatcher, layer_ids, edge, opts);
}

Result<void> distribute_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, DistributeAxis axis) {
    DistributeOptions opts;
    opts.reference = AlignReference::SelectionBounds;
    const DistributeMode mode = (axis == DistributeAxis::Horizontal)
                                    ? DistributeMode::HorizontalCenters
                                    : DistributeMode::VerticalCenters;
    return distribute_layers_advanced(doc, dispatcher, layer_ids, mode, opts);
}

Result<void> align_layers_advanced(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                   const std::vector<Uuid>& layer_ids, AlignEdge edge,
                                   const AlignOptions& opts) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    if (dedup.empty()) {
        return Error{ErrorCode::InvalidArgument, "Align requires at least 1 layer"};
    }

    auto items_res = collect_items(doc, dedup, opts.use_preview_bounds, false);
    if (!items_res) return items_res.error();
    auto items = std::move(items_res.value());

    std::optional<Uuid> anchor_id;
    auto ref_res = resolve_reference_rect(doc, items, dedup, opts.reference, opts.key_object_id,
                                          opts.artboard_id, opts.active_selection_rect,
                                          opts.use_preview_bounds, anchor_id);
    if (!ref_res) return ref_res.error();
    const Rect2d ref_rect = ref_res.value();

    const bool key_is_external =
        (opts.reference == AlignReference::KeyObject && anchor_id.has_value() &&
         !find_anchor_index(items, anchor_id).has_value());
    const bool external = is_external_reference(opts.reference) || key_is_external;
    if (items.size() < (external ? 1U : 2U)) {
        return Error{ErrorCode::InvalidArgument,
                     external ? "Align requires at least 1 valid layer"
                              : "Align requires at least 2 valid layers"};
    }
    if (ref_rect.empty()) {
        return Error{ErrorCode::InvalidArgument, "Align reference bounds are empty"};
    }

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(items.size());
    for (const auto& it : items) {
        if (opts.skip_locked && it.locked) continue;
        if (anchor_id.has_value() && it.id == *anchor_id) continue;

        double dx = 0.0;
        double dy = 0.0;
        switch (edge) {
        case AlignEdge::Left:
            dx = ref_rect.x - it.bounds.x;
            break;
        case AlignEdge::CenterX:
            dx = (ref_rect.x + ref_rect.w * 0.5) - (it.bounds.x + it.bounds.w * 0.5);
            break;
        case AlignEdge::Right:
            dx = ref_rect.right() - it.bounds.right();
            break;
        case AlignEdge::Top:
            dy = ref_rect.y - it.bounds.y;
            break;
        case AlignEdge::CenterY:
            dy = (ref_rect.y + ref_rect.h * 0.5) - (it.bounds.y + it.bounds.h * 0.5);
            break;
        case AlignEdge::Bottom:
            dy = ref_rect.bottom() - it.bounds.bottom();
            break;
        }
        Transform2d next = it.xform;
        if (opts.snap_to_pixel_grid) {
            if (dx != 0.0) {
                const double target_x = maybe_snap_px(it.bounds.x + dx, true);
                next.tx += (target_x - it.bounds.x);
            }
            if (dy != 0.0) {
                const double target_y = maybe_snap_px(it.bounds.y + dy, true);
                next.ty += (target_y - it.bounds.y);
            }
        } else {
            next.tx += dx;
            next.ty += dy;
        }
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(it.id, next));
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Align Layers", std::move(steps)), false);
}

Result<void> distribute_layers_advanced(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                        const std::vector<Uuid>& layer_ids, DistributeMode mode,
                                        const DistributeOptions& opts) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    auto items_res = collect_items(doc, dedup, opts.use_preview_bounds, false);
    if (!items_res) return items_res.error();
    auto items = std::move(items_res.value());

    const bool is_horizontal =
        (mode == DistributeMode::LeftEdges || mode == DistributeMode::HorizontalCenters ||
         mode == DistributeMode::RightEdges || mode == DistributeMode::HorizontalSpacing);
    const bool is_spacing = (mode == DistributeMode::HorizontalSpacing ||
                             mode == DistributeMode::VerticalSpacing);
    const bool external = is_external_reference(opts.reference);

    std::optional<Uuid> anchor_id;
    Rect2d ref_rect{};
    if (opts.reference != AlignReference::SelectionBounds) {
        auto ref_res = resolve_reference_rect(doc, items, dedup, opts.reference, opts.key_object_id,
                                              opts.artboard_id, opts.active_selection_rect,
                                              opts.use_preview_bounds, anchor_id);
        if (!ref_res) return ref_res.error();
        ref_rect = ref_res.value();
    } else {
        for (const auto& it : items) {
            ref_rect = ref_rect.united(it.bounds);
        }
    }

    std::size_t min_count = 3;
    if (is_spacing && opts.fixed_spacing_px.has_value()) {
        min_count = 2;
    } else if (external) {
        min_count = 2;
    }
    if (items.size() < min_count) {
        return Error{ErrorCode::InvalidArgument,
                     (min_count == 2) ? "Distribute requires at least 2 valid layers"
                                      : "Distribute requires at least 3 valid layers"};
    }

    auto key_for = [mode](const Rect2d& b) -> double {
        switch (mode) {
        case DistributeMode::LeftEdges:
            return b.x;
        case DistributeMode::HorizontalCenters:
        case DistributeMode::HorizontalSpacing:
            return b.x + b.w * 0.5;
        case DistributeMode::RightEdges:
            return b.right();
        case DistributeMode::TopEdges:
            return b.y;
        case DistributeMode::VerticalCenters:
        case DistributeMode::VerticalSpacing:
            return b.y + b.h * 0.5;
        case DistributeMode::BottomEdges:
            return b.bottom();
        }
        return b.x;
    };

    std::sort(items.begin(), items.end(), [&](const ArrangeItem& a, const ArrangeItem& b) {
        const double ka = key_for(a.bounds);
        const double kb = key_for(b.bounds);
        if (ka != kb) return ka < kb;
        return a.order_index < b.order_index;
    });

    std::vector<double> deltas(items.size(), 0.0);

    if (is_spacing) {
        const auto start_of = [is_horizontal](const Rect2d& b) {
            return is_horizontal ? b.x : b.y;
        };
        const auto size_of = [is_horizontal](const Rect2d& b) {
            return is_horizontal ? b.w : b.h;
        };
        const auto end_of = [is_horizontal](const Rect2d& b) {
            return is_horizontal ? b.right() : b.bottom();
        };

        if (opts.fixed_spacing_px.has_value()) {
            const double gap = *opts.fixed_spacing_px;
            std::size_t anchor_idx = 0;
            if (auto found = find_anchor_index(items, anchor_id)) {
                anchor_idx = *found;
            }
            std::vector<double> starts(items.size(), 0.0);
            starts[anchor_idx] = start_of(items[anchor_idx].bounds);
            for (std::size_t i = anchor_idx + 1; i < items.size(); ++i) {
                starts[i] = starts[i - 1] + size_of(items[i - 1].bounds) + gap;
            }
            for (std::size_t i = anchor_idx; i > 0; --i) {
                const std::size_t prev = i - 1;
                starts[prev] = starts[i] - gap - size_of(items[prev].bounds);
            }
            for (std::size_t i = 0; i < items.size(); ++i) {
                deltas[i] = starts[i] - start_of(items[i].bounds);
            }
        } else {
            double span_start = 0.0;
            double span_end = 0.0;
            if (external) {
                if (ref_rect.empty()) {
                    return Error{ErrorCode::InvalidArgument, "Distribute reference bounds empty"};
                }
                span_start = start_of(ref_rect);
                span_end = end_of(ref_rect);
            } else {
                span_start = start_of(items.front().bounds);
                span_end = end_of(items.back().bounds);
                for (const auto& it : items) {
                    span_start = std::min(span_start, start_of(it.bounds));
                    span_end = std::max(span_end, end_of(it.bounds));
                }
            }
            double sum_sizes = 0.0;
            for (const auto& it : items) sum_sizes += size_of(it.bounds);
            const double gap = ((span_end - span_start) - sum_sizes) /
                               static_cast<double>(items.size() - 1);
            double cursor = span_start;
            for (std::size_t i = 0; i < items.size(); ++i) {
                deltas[i] = cursor - start_of(items[i].bounds);
                cursor += size_of(items[i].bounds) + gap;
            }
        }
    } else {
        double first_k = key_for(items.front().bounds);
        double last_k = key_for(items.back().bounds);
        std::size_t start_i = 1;
        std::size_t end_i = items.size() - 1;

        if (external) {
            if (ref_rect.empty()) {
                return Error{ErrorCode::InvalidArgument, "Distribute reference bounds empty"};
            }
            start_i = 0;
            end_i = items.size();
            switch (mode) {
            case DistributeMode::LeftEdges:
                first_k = ref_rect.x;
                last_k = std::max(ref_rect.x, ref_rect.right() - items.back().bounds.w);
                break;
            case DistributeMode::HorizontalCenters:
                first_k = ref_rect.x + items.front().bounds.w * 0.5;
                last_k = std::max(first_k, ref_rect.right() - items.back().bounds.w * 0.5);
                break;
            case DistributeMode::RightEdges:
                first_k = ref_rect.x + items.front().bounds.w;
                last_k = std::max(first_k, ref_rect.right());
                break;
            case DistributeMode::TopEdges:
                first_k = ref_rect.y;
                last_k = std::max(ref_rect.y, ref_rect.bottom() - items.back().bounds.h);
                break;
            case DistributeMode::VerticalCenters:
                first_k = ref_rect.y + items.front().bounds.h * 0.5;
                last_k = std::max(first_k, ref_rect.bottom() - items.back().bounds.h * 0.5);
                break;
            case DistributeMode::BottomEdges:
                first_k = ref_rect.y + items.front().bounds.h;
                last_k = std::max(first_k, ref_rect.bottom());
                break;
            case DistributeMode::HorizontalSpacing:
            case DistributeMode::VerticalSpacing:
                break;
            }
        }

        const double step = (last_k - first_k) / static_cast<double>(items.size() - 1);
        for (std::size_t i = start_i; i < end_i; ++i) {
            const double target_k = first_k + step * static_cast<double>(i);
            deltas[i] = target_k - key_for(items[i].bounds);
        }
    }

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (opts.skip_locked && items[i].locked) continue;
        if (std::abs(deltas[i]) < 1e-12) continue;
        Transform2d next = items[i].xform;
        if (is_horizontal) {
            const double target_x = maybe_snap_px(items[i].bounds.x + deltas[i], opts.snap_to_pixel_grid);
            next.tx += (target_x - items[i].bounds.x);
        } else {
            const double target_y = maybe_snap_px(items[i].bounds.y + deltas[i], opts.snap_to_pixel_grid);
            next.ty += (target_y - items[i].bounds.y);
        }
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(items[i].id, next));
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Distribute Layers", std::move(steps)),
        false);
}

Result<void> match_layer_sizes(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, MatchSizeMode mode,
                               const AlignOptions& opts) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    auto items_res = collect_items(doc, dedup, opts.use_preview_bounds, false);
    if (!items_res) return items_res.error();
    auto items = std::move(items_res.value());

    std::optional<Uuid> anchor_id;
    double target_w = 0.0;
    double target_h = 0.0;
    if (opts.reference == AlignReference::SelectionBounds) {
        if (items.size() < 2) {
            return Error{ErrorCode::InvalidArgument, "Match size requires at least 2 valid layers"};
        }
        for (const auto& it : items) {
            target_w = std::max(target_w, it.bounds.w);
            target_h = std::max(target_h, it.bounds.h);
        }
    } else {
        auto ref_res = resolve_reference_rect(doc, items, dedup, opts.reference, opts.key_object_id,
                                              opts.artboard_id, opts.active_selection_rect,
                                              opts.use_preview_bounds, anchor_id);
        if (!ref_res) return ref_res.error();
        const Rect2d ref_rect = ref_res.value();
        if (ref_rect.empty()) {
            return Error{ErrorCode::InvalidArgument, "Match size reference bounds are empty"};
        }
        const bool key_is_external =
            (opts.reference == AlignReference::KeyObject && anchor_id.has_value() &&
             !find_anchor_index(items, anchor_id).has_value());
        const bool external = is_external_reference(opts.reference) || key_is_external;
        if (items.size() < (external ? 1U : 2U)) {
            return Error{ErrorCode::InvalidArgument, "Not enough layers to match size"};
        }
        target_w = ref_rect.w;
        target_h = ref_rect.h;
    }

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(items.size());
    for (const auto& it : items) {
        if (opts.skip_locked && it.locked) continue;
        if (anchor_id.has_value() && it.id == *anchor_id) continue;
        if (it.bounds.w < 1e-6 || it.bounds.h < 1e-6) continue;

        double sx = 1.0;
        double sy = 1.0;
        if (mode == MatchSizeMode::Width || mode == MatchSizeMode::Both) {
            sx = target_w / it.bounds.w;
        }
        if (mode == MatchSizeMode::Height || mode == MatchSizeMode::Both) {
            sy = target_h / it.bounds.h;
        }
        if (std::abs(sx - 1.0) < 1e-9 && std::abs(sy - 1.0) < 1e-9) continue;

        const double cx = it.bounds.x + it.bounds.w * 0.5;
        const double cy = it.bounds.y + it.bounds.h * 0.5;
        const Transform2d s = Transform2d::translate(-cx, -cy)
                                  .compose(Transform2d::scale(sx, sy))
                                  .compose(Transform2d::translate(cx, cy));
        Transform2d next = it.xform.compose(s);
        if (opts.snap_to_pixel_grid) {
            next.tx = std::round(next.tx);
            next.ty = std::round(next.ty);
        }
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(it.id, next));
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Match Layer Sizes", std::move(steps)),
        false);
}

Result<void> arrange_in_grid(doc::Document& doc, history::CommandDispatcher& dispatcher,
                             const std::vector<Uuid>& layer_ids,
                             const GridArrangeOptions& opts) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    auto items_res = collect_items(doc, dedup, opts.use_preview_bounds, false);
    if (!items_res) return items_res.error();
    auto items = std::move(items_res.value());
    if (items.size() < 2) {
        return Error{ErrorCode::InvalidArgument, "Grid arrange requires at least 2 valid layers"};
    }

    Rect2d union_b{};
    double avg_h = 0.0;
    for (const auto& it : items) {
        union_b = union_b.united(it.bounds);
        avg_h += it.bounds.h;
    }
    avg_h /= static_cast<double>(items.size());
    const double row_tol = std::max(1.0, avg_h * 0.5);

    if (opts.sort_by_position) {
        std::sort(items.begin(), items.end(), [](const ArrangeItem& a, const ArrangeItem& b) {
            return (a.bounds.y + a.bounds.h * 0.5) < (b.bounds.y + b.bounds.h * 0.5);
        });
        std::size_t row_start = 0;
        while (row_start < items.size()) {
            const double ref_cy = items[row_start].bounds.y + items[row_start].bounds.h * 0.5;
            std::size_t row_end = row_start + 1;
            while (row_end < items.size() &&
                   std::abs((items[row_end].bounds.y + items[row_end].bounds.h * 0.5) - ref_cy) <=
                       row_tol) {
                ++row_end;
            }
            std::sort(items.begin() + static_cast<std::ptrdiff_t>(row_start),
                      items.begin() + static_cast<std::ptrdiff_t>(row_end),
                      [](const ArrangeItem& a, const ArrangeItem& b) {
                          return (a.bounds.x + a.bounds.w * 0.5) < (b.bounds.x + b.bounds.w * 0.5);
                      });
            row_start = row_end;
        }
    }

    const std::size_t n = items.size();
    const std::size_t cols =
        (opts.columns > 0)
            ? std::min<std::size_t>(n, static_cast<std::size_t>(opts.columns))
            : static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(n))));
    const std::size_t rows = (n + cols - 1) / cols;

    std::vector<double> col_w(cols, 0.0);
    std::vector<double> row_h(rows, 0.0);
    if (opts.uniform_cell_size) {
        double max_w = 0.0;
        double max_h = 0.0;
        for (const auto& it : items) {
            max_w = std::max(max_w, it.bounds.w);
            max_h = std::max(max_h, it.bounds.h);
        }
        std::fill(col_w.begin(), col_w.end(), max_w);
        std::fill(row_h.begin(), row_h.end(), max_h);
    } else {
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t r = i / cols;
            const std::size_t c = i % cols;
            col_w[c] = std::max(col_w[c], items[i].bounds.w);
            row_h[r] = std::max(row_h[r], items[i].bounds.h);
        }
    }

    std::vector<double> col_x(cols, union_b.x);
    std::vector<double> row_y(rows, union_b.y);
    for (std::size_t c = 1; c < cols; ++c) {
        col_x[c] = col_x[c - 1] + col_w[c - 1] + opts.gap_x;
    }
    for (std::size_t r = 1; r < rows; ++r) {
        row_y[r] = row_y[r - 1] + row_h[r - 1] + opts.gap_y;
    }

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (opts.skip_locked && items[i].locked) continue;
        const std::size_t r = i / cols;
        const std::size_t c = i % cols;
        const double cx_cell = col_x[c];
        const double cy_cell = row_y[r];
        const double cw = col_w[c];
        const double ch = row_h[r];

        double target_x = cx_cell;
        if (opts.cell_align_x == AlignEdge::CenterX) {
            target_x = cx_cell + (cw - items[i].bounds.w) * 0.5;
        } else if (opts.cell_align_x == AlignEdge::Right) {
            target_x = cx_cell + (cw - items[i].bounds.w);
        }

        double target_y = cy_cell;
        if (opts.cell_align_y == AlignEdge::CenterY) {
            target_y = cy_cell + (ch - items[i].bounds.h) * 0.5;
        } else if (opts.cell_align_y == AlignEdge::Bottom) {
            target_y = cy_cell + (ch - items[i].bounds.h);
        }

        target_x = maybe_snap_px(target_x, opts.snap_to_pixel_grid);
        target_y = maybe_snap_px(target_y, opts.snap_to_pixel_grid);

        Transform2d next = items[i].xform;
        next.tx += (target_x - items[i].bounds.x);
        next.ty += (target_y - items[i].bounds.y);
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(items[i].id, next));
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Arrange in Grid", std::move(steps)), false);
}

Result<void> arrange_in_circle(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids,
                               const RadialArrangeOptions& opts) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    auto items_res = collect_items(doc, dedup, opts.use_preview_bounds, false);
    if (!items_res) return items_res.error();
    auto items = std::move(items_res.value());
    if (items.size() < 2) {
        return Error{ErrorCode::InvalidArgument, "Circle arrange requires at least 2 valid layers"};
    }

    DocumentCoord center{};
    if (opts.center.has_value()) {
        center = *opts.center;
    } else {
        Rect2d union_b{};
        for (const auto& it : items) union_b = union_b.united(it.bounds);
        center = DocumentCoord{union_b.x + union_b.w * 0.5, union_b.y + union_b.h * 0.5};
    }

    const std::size_t n = items.size();
    const double deg_to_rad = std::numbers::pi / 180.0;
    const bool full_circle = std::abs(opts.sweep_angle_deg) >= 359.999;
    const double step_deg =
        full_circle ? (opts.sweep_angle_deg / static_cast<double>(n))
                    : (opts.sweep_angle_deg / static_cast<double>(n - 1));

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (opts.skip_locked && items[i].locked) continue;
        const double angle = (opts.start_angle_deg + step_deg * static_cast<double>(i)) * deg_to_rad;
        const double tx = maybe_snap_px(center.x + std::cos(angle) * opts.radius, opts.snap_to_pixel_grid);
        const double ty = maybe_snap_px(center.y + std::sin(angle) * opts.radius, opts.snap_to_pixel_grid);
        const double cx = items[i].bounds.x + items[i].bounds.w * 0.5;
        const double cy = items[i].bounds.y + items[i].bounds.h * 0.5;

        Transform2d next = items[i].xform;
        if (opts.rotate_to_tangent) {
            const Transform2d r = Transform2d::translate(-cx, -cy)
                                      .compose(Transform2d::rotate(angle + std::numbers::pi * 0.5))
                                      .compose(Transform2d::translate(tx, ty));
            next = items[i].xform.compose(r);
        } else {
            next.tx += (tx - cx);
            next.ty += (ty - cy);
        }
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(items[i].id, next));
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Arrange in Circle", std::move(steps)),
        false);
}

Result<void> arrange_z_order(doc::Document& doc, history::CommandDispatcher& dispatcher,
                             const std::vector<Uuid>& layer_ids, ZOrderAction action) {
    const std::vector<Uuid> dedup = deduplicate_ids(layer_ids);
    if (dedup.empty()) {
        return Error{ErrorCode::InvalidArgument, "Z-order requires at least 1 layer"};
    }
    const std::unordered_set<Uuid, UuidHash> selected(dedup.begin(), dedup.end());
    std::vector<Uuid> current = doc.root_layer_ids;
    const std::size_t n = current.size();
    if (n < 2) return {};

    std::vector<Uuid> target = current;
    switch (action) {
    case ZOrderAction::BringToFront: {
        std::vector<Uuid> rest;
        std::vector<Uuid> front;
        for (const auto& id : current) {
            if (selected.count(id)) front.push_back(id);
            else rest.push_back(id);
        }
        target = std::move(rest);
        target.insert(target.end(), front.begin(), front.end());
        break;
    }
    case ZOrderAction::SendToBack: {
        std::vector<Uuid> back;
        std::vector<Uuid> rest;
        for (const auto& id : current) {
            if (selected.count(id)) back.push_back(id);
            else rest.push_back(id);
        }
        target = std::move(back);
        target.insert(target.end(), rest.begin(), rest.end());
        break;
    }
    case ZOrderAction::BringForward: {
        for (std::size_t i = n - 1; i > 0; --i) {
            const std::size_t idx = i - 1;
            if (selected.count(target[idx]) && !selected.count(target[idx + 1])) {
                std::swap(target[idx], target[idx + 1]);
            }
        }
        break;
    }
    case ZOrderAction::SendBackward: {
        for (std::size_t i = 1; i < n; ++i) {
            if (selected.count(target[i]) && !selected.count(target[i - 1])) {
                std::swap(target[i], target[i - 1]);
            }
        }
        break;
    }
    }

    if (target == current) return {};

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    for (std::size_t dst = 0; dst < target.size(); ++dst) {
        auto it = std::find(current.begin(), current.end(), target[dst]);
        if (it == current.end()) continue;
        const std::size_t src = static_cast<std::size_t>(std::distance(current.begin(), it));
        if (src != dst) {
            steps.push_back(std::make_unique<cmd::ReorderLayerCommand>(target[dst], dst));
            const Uuid id = *it;
            current.erase(it);
            current.insert(current.begin() + static_cast<std::ptrdiff_t>(dst), id);
        }
    }

    if (steps.empty()) return {};
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Arrange Z-Order", std::move(steps)), false);
}

} // namespace omega::tools
