// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/tools/crop_tool.hpp"

#include <algorithm>

namespace omega::tools {

canvas::SnapResult CropTool::set_rect(const doc::Document& doc, Rect2d proposed_rect, double zoom,
                                      const canvas::SnapConfig& snap_cfg) {
    Rect2d norm = proposed_rect;
    if (norm.w < 0.0) {
        norm.x += norm.w;
        norm.w = -norm.w;
    }
    if (norm.h < 0.0) {
        norm.y += norm.h;
        norm.h = -norm.h;
    }
    norm.w = std::max(1.0, norm.w);
    norm.h = std::max(1.0, norm.h);

    const canvas::SnapResult snap = canvas::snap_rect_origin(doc, norm, zoom, snap_cfg);
    norm.x = snap.point.x;
    norm.y = snap.point.y;
    rect_ = norm;
    has_rect_ = true;
    return snap;
}

Result<void> CropTool::apply(doc::Document& doc, history::CommandDispatcher& dispatcher) {
    if (!has_rect_) {
        return Error{ErrorCode::InvalidArgument, "No crop rectangle set"};
    }
    auto res = dispatcher.dispatch(doc, std::make_unique<cmd::CropDocumentCommand>(rect_), false);
    if (res) {
        has_rect_ = false;
    }
    return res;
}

} // namespace omega::tools
