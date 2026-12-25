// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/compositor/tile_pyramid.hpp"
#include "omega/document/document.hpp"
#include "omega/render/render_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <unordered_map>

namespace omega::compositor {

class TiledCompositor {
public:
    Result<void> render(const doc::Document& doc, const render::ViewportRenderRequest& request,
                        render::IRenderBackend& backend, render::RenderSurface& target,
                        typo::TextShaper& shaper,
                        doc::ColorRgba clear_color = {1.0f, 1.0f, 1.0f, 1.0f}) const;

private:
    using AlphaCache = std::unordered_map<Uuid, std::vector<uint8_t>, UuidHash>;

    void render_layer(const doc::Document& doc, const doc::Layer& layer,
                      const Transform2d& parent_to_device, const Rect2d& visible_doc_rect,
                      double zoom_factor, render::IRenderBackend& backend,
                      render::RenderSurface& target, typo::TextShaper& shaper,
                      AlphaCache& alpha_cache) const;

    void render_layer_direct(const doc::Document& doc, const doc::Layer& layer,
                             const Transform2d& parent_to_device, const Rect2d& visible_doc_rect,
                             double zoom_factor, render::IRenderBackend& backend,
                             typo::TextShaper& shaper) const;

    render::RenderSurface build_combined_mask(const doc::Layer& layer,
                                              const Transform2d& world_xform,
                                              int32_t width, int32_t height,
                                              const std::vector<uint8_t>* clip_alpha) const;

    mutable MipmapPyramid mipmaps_;
};

} // namespace omega::compositor
