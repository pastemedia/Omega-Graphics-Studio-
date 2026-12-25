// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/vector_arrange.hpp"

#include "omega/tools/vector_shapes.hpp"

#include <algorithm>
#include <limits>

namespace omega::tools {

namespace {
Rect2d layer_world_bounds(const doc::Layer& layer) {
    Rect2d local{};
    if (layer.common.kind == doc::LayerKind::Vector || layer.common.kind == doc::LayerKind::Shape) {
        for (const auto& vp : layer.vector.paths) {
            local = local.united(compute_path_bounds(vp));
        }
    } else if (layer.common.kind == doc::LayerKind::Raster) {
        local = layer.raster.tiles.compute_bounds();
    }
    return layer.common.transform.map_rect(local);
}
} // namespace

Result<void> align_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                          const std::vector<Uuid>& layer_ids, AlignEdge edge) {
    if (layer_ids.size() < 2) {
        return Error{ErrorCode::InvalidArgument, "Align requires at least 2 layers"};
    }
    struct Item {
        Uuid id;
        Rect2d bounds;
        Transform2d xform;
    };
    std::vector<Item> items;
    items.reserve(layer_ids.size());
    Rect2d union_b{};
    for (const auto& id : layer_ids) {
        const doc::Layer* l = doc.find_layer(id);
        if (!l) return Error{ErrorCode::NotFound, "Layer not found for align"};
        const Rect2d b = layer_world_bounds(*l);
        items.push_back(Item{id, b, l->common.transform});
        union_b = union_b.united(b);
    }

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    steps.reserve(items.size());
    for (const auto& it : items) {
        double dx = 0.0;
        double dy = 0.0;
        switch (edge) {
        case AlignEdge::Left:
            dx = union_b.x - it.bounds.x;
            break;
        case AlignEdge::CenterX:
            dx = (union_b.x + union_b.w * 0.5) - (it.bounds.x + it.bounds.w * 0.5);
            break;
        case AlignEdge::Right:
            dx = union_b.right() - it.bounds.right();
            break;
        case AlignEdge::Top:
            dy = union_b.y - it.bounds.y;
            break;
        case AlignEdge::CenterY:
            dy = (union_b.y + union_b.h * 0.5) - (it.bounds.y + it.bounds.h * 0.5);
            break;
        case AlignEdge::Bottom:
            dy = union_b.bottom() - it.bounds.bottom();
            break;
        }
        Transform2d next = it.xform;
        next.tx += dx;
        next.ty += dy;
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(it.id, next));
    }
    return dispatcher.dispatch(doc, std::make_unique<cmd::TransactionCommand>("Align Layers", std::move(steps)), false);
}

Result<void> distribute_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, DistributeAxis axis) {
    if (layer_ids.size() < 3) {
        return Error{ErrorCode::InvalidArgument, "Distribute requires at least 3 layers"};
    }
    struct Item {
        Uuid id;
        Rect2d bounds;
        Transform2d xform;
        double center = 0.0;
    };
    std::vector<Item> items;
    items.reserve(layer_ids.size());
    for (const auto& id : layer_ids) {
        const doc::Layer* l = doc.find_layer(id);
        if (!l) return Error{ErrorCode::NotFound, "Layer not found for distribute"};
        const Rect2d b = layer_world_bounds(*l);
        const double c = (axis == DistributeAxis::Horizontal) ? (b.x + b.w * 0.5) : (b.y + b.h * 0.5);
        items.push_back(Item{id, b, l->common.transform, c});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) { return a.center < b.center; });

    const double first_c = items.front().center;
    const double last_c = items.back().center;
    const double step = (last_c - first_c) / static_cast<double>(items.size() - 1);

    std::vector<std::unique_ptr<cmd::ICommand>> steps;
    for (std::size_t i = 1; i + 1 < items.size(); ++i) {
        const double target_c = first_c + step * static_cast<double>(i);
        const double delta = target_c - items[i].center;
        Transform2d next = items[i].xform;
        if (axis == DistributeAxis::Horizontal) next.tx += delta;
        else next.ty += delta;
        steps.push_back(std::make_unique<cmd::SetLayerTransformCommand>(items[i].id, next));
    }
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::TransactionCommand>("Distribute Layers", std::move(steps)), false);
}

} // namespace omega::tools
