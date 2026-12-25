// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/render/render_backend.hpp"
#include "omega/typography/text_shaper.hpp"

namespace omega::compositor {

class TiledCompositor {
public:
    Result<void> render(const doc::Document& doc, const render::ViewportRenderRequest& request,
                        render::IRenderBackend& backend, render::RenderSurface& target,
                        typo::TextShaper& shaper,
                        doc::ColorRgba clear_color = {1.0f, 1.0f, 1.0f, 1.0f}) const;

private:
    void render_layer(const doc::Document& doc, const doc::Layer& layer,
                      const Transform2d& parent_to_device, const Rect2d& visible_doc_rect,
                      render::IRenderBackend& backend, typo::TextShaper& shaper) const;
};

} // namespace omega::compositor
