// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/transform_tool.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace omega::tools {

Result<void> TransformTool::begin(const doc::Document& doc, Uuid layer_id,
                                  DocumentCoord anchor_doc, TransformMode mode,
                                  std::optional<DocumentCoord> pivot_doc) {
    const doc::Layer* layer = doc.find_layer(layer_id);
    if (!layer) {
        return Error{ErrorCode::NotFound, "Transform target layer not found"};
    }
    if (layer->common.lock_flags & doc::LockPosition) {
        return Error{ErrorCode::Locked, "Transform target layer position is locked"};
    }
    active_ = true;
    has_emitted_ = false;
    layer_id_ = layer_id;
    mode_ = mode;
    initial_transform_ = layer->common.transform;
    initial_bounds_ = canvas::compute_layer_snap_bounds(doc, *layer);
    has_bounds_ = !initial_bounds_.empty();
    anchor_doc_ = anchor_doc;
    pivot_doc_ = pivot_doc.value_or(anchor_doc);
    return {};
}

Result<canvas::SnapResult> TransformTool::update(doc::Document& doc,
                                                 history::CommandDispatcher& dispatcher,
                                                 DocumentCoord current_doc, double zoom,
                                                 const canvas::SnapConfig& snap_cfg,
                                                 bool constrain) {
    if (!active_) {
        return Error{ErrorCode::InvalidArgument, "TransformTool is not active"};
    }

    canvas::SnapResult snap_info;
    snap_info.point = current_doc;
    Transform2d next = initial_transform_;

    if (mode_ == TransformMode::Move) {
        double dx = current_doc.x - anchor_doc_.x;
        double dy = current_doc.y - anchor_doc_.y;
        if (constrain) {
            if (std::abs(dx) >= std::abs(dy)) {
                dy = 0.0;
            } else {
                dx = 0.0;
            }
        }
        if (snap_cfg.enabled && snap_cfg.snap_to_objects && has_bounds_) {
            const Rect2d cand{initial_bounds_.x + dx, initial_bounds_.y + dy,
                              initial_bounds_.w, initial_bounds_.h};
            snap_info = canvas::snap_layer_rect(doc, layer_id_, cand, zoom, snap_cfg);
            next.tx = initial_transform_.tx + (snap_info.point.x - initial_bounds_.x);
            next.ty = initial_transform_.ty + (snap_info.point.y - initial_bounds_.y);
        } else {
            const DocumentCoord candidate{initial_transform_.tx + dx, initial_transform_.ty + dy};
            snap_info = canvas::snap_point(doc, candidate, zoom, snap_cfg);
            next.tx = snap_info.point.x;
            next.ty = snap_info.point.y;
        }
    } else if (mode_ == TransformMode::Scale) {
        const double vx0 = anchor_doc_.x - pivot_doc_.x;
        const double vy0 = anchor_doc_.y - pivot_doc_.y;
        const double vx1 = current_doc.x - pivot_doc_.x;
        const double vy1 = current_doc.y - pivot_doc_.y;
        double sx = (std::abs(vx0) > 1e-4) ? (vx1 / vx0) : 1.0;
        double sy = (std::abs(vy0) > 1e-4) ? (vy1 / vy0) : 1.0;
        if (constrain) {
            const double uniform = (std::abs(sx) >= std::abs(sy)) ? sx : sy;
            sx = uniform;
            sy = uniform;
        }
        sx = (std::abs(sx) < 0.01) ? 0.01 : sx;
        sy = (std::abs(sy) < 0.01) ? 0.01 : sy;
        const Transform2d s = Transform2d::translate(-pivot_doc_.x, -pivot_doc_.y)
                                  .compose(Transform2d::scale(sx, sy))
                                  .compose(Transform2d::translate(pivot_doc_.x, pivot_doc_.y));
        next = initial_transform_.compose(s);
    } else if (mode_ == TransformMode::Rotate) {
        const double a0 = std::atan2(anchor_doc_.y - pivot_doc_.y, anchor_doc_.x - pivot_doc_.x);
        const double a1 = std::atan2(current_doc.y - pivot_doc_.y, current_doc.x - pivot_doc_.x);
        double delta = a1 - a0;
        if (constrain) {
            const double step = std::numbers::pi / 12.0; // 15 degrees
            delta = std::round(delta / step) * step;
        }
        const Transform2d r = Transform2d::translate(-pivot_doc_.x, -pivot_doc_.y)
                                  .compose(Transform2d::rotate(delta))
                                  .compose(Transform2d::translate(pivot_doc_.x, pivot_doc_.y));
        next = initial_transform_.compose(r);
    }

    auto res = dispatcher.dispatch(doc,
                                   std::make_unique<cmd::SetLayerTransformCommand>(layer_id_, next),
                                   /*allow_coalesce=*/has_emitted_);
    if (!res) {
        return res.error();
    }
    has_emitted_ = true;
    return snap_info;
}

void TransformTool::end() noexcept {
    active_ = false;
    has_emitted_ = false;
    has_bounds_ = false;
}

Result<void> TransformTool::flip_horizontal(doc::Document& doc,
                                            history::CommandDispatcher& dispatcher,
                                            Uuid layer_id, double pivot_x, double pivot_y) {
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::FlipLayerCommand>(layer_id, true, pivot_x, pivot_y), false);
}

Result<void> TransformTool::flip_vertical(doc::Document& doc,
                                          history::CommandDispatcher& dispatcher,
                                          Uuid layer_id, double pivot_x, double pivot_y) {
    return dispatcher.dispatch(
        doc, std::make_unique<cmd::FlipLayerCommand>(layer_id, false, pivot_x, pivot_y), false);
}

} // namespace omega::tools
