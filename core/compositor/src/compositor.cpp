// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/compositor.hpp"

namespace omega::compositor {

Result<void> TiledCompositor::render(const doc::Document& doc,
                                     const render::ViewportRenderRequest& request,
                                     render::IRenderBackend& backend,
                                     render::RenderSurface& target, typo::TextShaper& shaper,
                                     doc::ColorRgba clear_color) const {
    if (target.width <= 0 || target.height <= 0) {
        return Error{ErrorCode::InvalidArgument, "Render surface dimensions must be positive"};
    }
    if (!backend.check_device_health()) {
        return Error{ErrorCode::WorkerFailure, "Render backend device unhealthy"};
    }

    const Rect2d visible = request.visible_doc_rect.empty()
                               ? Rect2d{0.0, 0.0, static_cast<double>(doc.pixel_dimensions.width),
                                        static_cast<double>(doc.pixel_dimensions.height)}
                               : request.visible_doc_rect;

    backend.begin_frame(target, clear_color);
    for (const Uuid& root_id : doc.root_layer_ids) {
        if (const doc::Layer* layer = doc.find_layer(root_id)) {
            render_layer(doc, *layer, request.doc_to_device, visible, backend, shaper);
        }
    }
    backend.end_frame();
    return {};
}

void TiledCompositor::render_layer(const doc::Document& doc, const doc::Layer& layer,
                                   const Transform2d& parent_to_device,
                                   const Rect2d& visible_doc_rect,
                                   render::IRenderBackend& backend,
                                   typo::TextShaper& shaper) const {
    if (!layer.common.visible || layer.common.opacity <= 0.0f) {
        return;
    }
    const Transform2d world_xform = layer.common.transform.compose(parent_to_device);

    switch (layer.common.kind) {
    case doc::LayerKind::Group: {
        backend.push_layer_group(layer.common.opacity, layer.common.blend_mode, visible_doc_rect);
        for (const Uuid& cid : layer.group.child_ids) {
            if (const doc::Layer* child = doc.find_layer(cid)) {
                render_layer(doc, *child, world_xform, visible_doc_rect, backend, shaper);
            }
        }
        backend.pop_state();
        break;
    }
    case doc::LayerKind::Fill: {
        doc::VectorPath rect;
        rect.move_to(0.0, 0.0);
        rect.line_to(static_cast<double>(doc.pixel_dimensions.width), 0.0);
        rect.line_to(static_cast<double>(doc.pixel_dimensions.width),
                     static_cast<double>(doc.pixel_dimensions.height));
        rect.line_to(0.0, static_cast<double>(doc.pixel_dimensions.height));
        rect.close();
        doc::FillStyle fill{layer.fill.solid_color, doc::FillRule::NonZero};
        backend.draw_vector_path(rect, &fill, nullptr, world_xform, layer.common.opacity);
        break;
    }
    case doc::LayerKind::Raster: {
        for (const TileKey& key : layer.raster.tiles.tile_keys()) {
            const Rect2d tile_doc_rect{static_cast<double>(key.tx * doc::TileData::kSize),
                                       static_cast<double>(key.ty * doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize)};
            const Rect2d mapped_rect = layer.common.transform.map_rect(tile_doc_rect);
            if (!mapped_rect.intersects(visible_doc_rect)) {
                continue; // viewport culling
            }
            auto tile_ptr = layer.raster.tiles.get_tile(key);
            if (!tile_ptr) {
                continue;
            }
            render::TileImageView view;
            view.premul_rgba8 = tile_ptr->pixels.data();
            view.width = doc::TileData::kSize;
            view.height = doc::TileData::kSize;
            view.origin_x = key.tx * doc::TileData::kSize;
            view.origin_y = key.ty * doc::TileData::kSize;
            backend.draw_raster_tile(view, world_xform, layer.common.opacity,
                                     layer.common.blend_mode);
        }
        break;
    }
    case doc::LayerKind::Vector:
    case doc::LayerKind::Shape: {
        for (const auto& vp : layer.vector.paths) {
            backend.draw_vector_path(vp, vp.fill ? &(*vp.fill) : nullptr,
                                     vp.stroke ? &(*vp.stroke) : nullptr, world_xform,
                                     layer.common.opacity);
        }
        break;
    }
    case doc::LayerKind::Text: {
        if (layer.text.text_utf8.empty()) {
            break;
        }
        auto shaped = shaper.shape(layer.text.text_utf8, layer.text.font_path,
                                   layer.text.font_size_px, true);
        if (!shaped) {
            break;
        }
        const Transform2d text_xform =
            Transform2d::translate(layer.text.origin_x, layer.text.origin_y).compose(world_xform);
        doc::FillStyle fill{layer.text.fill_color, doc::FillRule::NonZero};
        backend.draw_glyph_run(shaped.value(), fill, text_xform, layer.common.opacity);
        break;
    }
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::SmartObject:
    case doc::LayerKind::Reference:
        break;
    }
}

} // namespace omega::compositor
