// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/render/render_backend.hpp"

namespace omega::compositor {

// Evaluates non-destructive AdjustmentLayer filter graphs over premultiplied RGBA8 surfaces.
void apply_adjustment(render::RenderSurface& surface, const doc::AdjustmentPayload& adj,
                      float opacity, const render::RenderSurface* mask_surface = nullptr);

} // namespace omega::compositor
