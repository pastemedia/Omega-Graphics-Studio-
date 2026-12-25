// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/geometry.hpp"

namespace omega::canvas {

class ViewportController {
public:
    DocumentCoord pan{};
    double zoom = 1.0;
    double rotation_rad = 0.0;
    double device_pixel_ratio = 1.0;

    [[nodiscard]] Transform2d doc_to_viewport_transform() const noexcept;
    [[nodiscard]] ViewportCoord doc_to_viewport(DocumentCoord p) const noexcept;
    [[nodiscard]] DocumentCoord viewport_to_doc(ViewportCoord p) const noexcept;
    [[nodiscard]] DeviceCoord viewport_to_device(ViewportCoord p) const noexcept;
    [[nodiscard]] ViewportCoord device_to_viewport(DeviceCoord p) const noexcept;
    [[nodiscard]] Rect2d visible_document_rect(double viewport_w, double viewport_h) const noexcept;
};

} // namespace omega::canvas
