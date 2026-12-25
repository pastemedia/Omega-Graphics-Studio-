// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/canvas/viewport.hpp"

#include <cmath>

namespace omega::canvas {

Transform2d ViewportController::doc_to_viewport_transform() const noexcept {
    Transform2d t = Transform2d::translate(-pan.x, -pan.y);
    t = t.compose(Transform2d::scale(zoom, zoom));
    if (std::abs(rotation_rad) > 1e-12) {
        t = t.compose(Transform2d::rotate(rotation_rad));
    }
    return t;
}

ViewportCoord ViewportController::doc_to_viewport(DocumentCoord p) const noexcept {
    const DocumentCoord mapped = doc_to_viewport_transform().map_point(p.x, p.y);
    return ViewportCoord{mapped.x, mapped.y};
}

DocumentCoord ViewportController::viewport_to_doc(ViewportCoord p) const noexcept {
    const auto inv = doc_to_viewport_transform().invert();
    if (!inv) {
        return DocumentCoord{};
    }
    return inv->map_point(p.x, p.y);
}

DeviceCoord ViewportController::viewport_to_device(ViewportCoord p) const noexcept {
    return DeviceCoord{static_cast<int32_t>(std::llround(p.x * device_pixel_ratio)),
                       static_cast<int32_t>(std::llround(p.y * device_pixel_ratio))};
}

ViewportCoord ViewportController::device_to_viewport(DeviceCoord p) const noexcept {
    const double dpr = (device_pixel_ratio > 0.0) ? device_pixel_ratio : 1.0;
    return ViewportCoord{static_cast<double>(p.x) / dpr, static_cast<double>(p.y) / dpr};
}

Rect2d ViewportController::visible_document_rect(double viewport_w,
                                                 double viewport_h) const noexcept {
    const auto inv = doc_to_viewport_transform().invert();
    if (!inv) {
        return Rect2d{};
    }
    return inv->map_rect(Rect2d{0.0, 0.0, viewport_w, viewport_h});
}

} // namespace omega::canvas
