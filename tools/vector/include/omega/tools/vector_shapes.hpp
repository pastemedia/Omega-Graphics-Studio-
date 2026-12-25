// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"
#include "omega/foundation/geometry.hpp"

namespace omega::tools {

doc::VectorPath make_rectangle(Rect2d bounds, double corner_radius = 0.0);
doc::VectorPath make_ellipse(Rect2d bounds);
doc::VectorPath make_regular_polygon(DocumentCoord center, double radius, int sides,
                                     double rotation_rad = 0.0);
doc::VectorPath make_star(DocumentCoord center, double outer_radius, double inner_radius,
                          int points, double rotation_rad = 0.0);

[[nodiscard]] Rect2d compute_path_bounds(const doc::VectorPath& path) noexcept;
[[nodiscard]] bool hit_test_path(const doc::VectorPath& path, DocumentCoord pt,
                                 double tolerance = 4.0);

} // namespace omega::tools
