// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/compositor.hpp"
#include "omega/compositor/photo_recipe.hpp"

#include "omega/color/color_manager.hpp"
#include "omega/compositor/adjustments.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/typography/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace omega::compositor {

namespace {

bool layer_has_active_mask(const doc::Layer& layer) {
    return (layer.raster_mask && layer.raster_mask->enabled) ||
           (layer.vector_mask && layer.vector_mask->enabled);
}

void composite_surface_over(render::RenderSurface& dst, const render::RenderSurface& src,
                            doc::BlendMode mode) {
    const std::size_t count =
        static_cast<std::size_t>(dst.width) * static_cast<std::size_t>(dst.height);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t idx = i * 4U;
        const float sa = static_cast<float>(src.rgba8[idx + 3]) / 255.0f;
        if (sa <= 0.0f) continue;
        const float sr = static_cast<float>(src.rgba8[idx + 0]) / 255.0f;
        const float sg = static_cast<float>(src.rgba8[idx + 1]) / 255.0f;
        const float sb = static_cast<float>(src.rgba8[idx + 2]) / 255.0f;
        const float dr = static_cast<float>(dst.rgba8[idx + 0]) / 255.0f;
        const float dg = static_cast<float>(dst.rgba8[idx + 1]) / 255.0f;
        const float db = static_cast<float>(dst.rgba8[idx + 2]) / 255.0f;
        const float da = static_cast<float>(dst.rgba8[idx + 3]) / 255.0f;

        auto blend = [&](float s, float d) {
            switch (mode) {
            case doc::BlendMode::Normal:
                return s + d * (1.0f - sa);
            case doc::BlendMode::Multiply:
                return s * d + s * (1.0f - da) + d * (1.0f - sa);
            case doc::BlendMode::Screen:
                return s + d - s * d;
            case doc::BlendMode::Overlay:
                if (2.0f * d <= da) {
                    return 2.0f * s * d + s * (1.0f - da) + d * (1.0f - sa);
                }
                return sa * da - 2.0f * (da - d) * (sa - s) + s * (1.0f - da) + d * (1.0f - sa);
            }
            return s + d * (1.0f - sa);
        };

        auto to_u8 = [](float v) {
            return static_cast<uint8_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L));
        };
        dst.rgba8[idx + 0] = to_u8(blend(sr, dr));
        dst.rgba8[idx + 1] = to_u8(blend(sg, dg));
        dst.rgba8[idx + 2] = to_u8(blend(sb, db));
        dst.rgba8[idx + 3] = to_u8(sa + da * (1.0f - sa));
    }
}

std::vector<uint8_t> extract_alpha(const render::RenderSurface& s) {
    const std::size_t count =
        static_cast<std::size_t>(s.width) * static_cast<std::size_t>(s.height);
    std::vector<uint8_t> alpha(count, 0);
    for (std::size_t i = 0; i < count; ++i) {
        alpha[i] = s.rgba8[i * 4U + 3];
    }
    return alpha;
}

} // namespace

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

    // Identify layers that are used as clipping bases so we cache their rendered alpha.
    std::unordered_set<Uuid, UuidHash> clip_bases;
    for (const auto& [_, l] : doc.layers) {
        if (l.common.clipping_base_id.has_value()) {
            clip_bases.insert(*l.common.clipping_base_id);
        }
    }

    const bool has_advanced = [&]() {
        for (const auto& [_, l] : doc.layers) {
            if (l.common.kind == doc::LayerKind::Adjustment || layer_has_active_mask(l) ||
                (l.common.kind==doc::LayerKind::Raster && l.common.extra_metadata.find(PhotoRecipe::key)) ||
                l.common.clipping_base_id.has_value()) {
                return true;
            }
        }
        return false;
    }();

    const double zoom = request.zoom_factor > 0.0 ? request.zoom_factor : 1.0;

    if (!has_advanced) {
        backend.begin_frame(target, clear_color);
        for (const Uuid& root_id : doc.root_layer_ids) {
            if (const doc::Layer* layer = doc.find_layer(root_id)) {
                render_layer_direct(doc, *layer, request.doc_to_device, visible, zoom, backend,
                                    shaper);
            }
        }
        backend.end_frame();
    } else {
        // Advanced path: supports Adjustment layers, raster/vector masks, and clipping masks.
        backend.begin_frame(target, clear_color);
        backend.end_frame();

        AlphaCache alpha_cache;
        for (const auto& id:clip_bases) alpha_cache.try_emplace(id);
        for (const Uuid& root_id : doc.root_layer_ids) {
            if (const doc::Layer* layer = doc.find_layer(root_id)) {
                render_layer(doc, *layer, request.doc_to_device, visible, zoom, backend, target,
                             shaper, alpha_cache);
            }
        }
    }

    if (request.enable_soft_proof) {
        color::SoftProofConfig cfg;
        cfg.enabled = true;
        cfg.proof_profile = color::ColorManager::profile_from_name(request.proof_profile_name);
        cfg.gamut_warning = request.highlight_gamut_warning;
        const color::ColorProfileId doc_profile =
            color::ColorManager::profile_from_name(doc.icc_profile_name);
        (void)color::ColorManager::apply_soft_proof(target, doc_profile, cfg);
    }
    return {};
}

render::RenderSurface TiledCompositor::build_combined_mask(
    const doc::Layer& layer, const Transform2d& world_xform, int32_t width, int32_t height,
    const std::vector<uint8_t>* clip_alpha) const {
    render::RenderSurface mask(width, height);
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t i = 0; i < count; ++i) {
        mask.rgba8[i * 4U + 3] = 255;
    }

    if (layer.raster_mask && layer.raster_mask->enabled) {
        render::RenderSurface rmask(width, height);
        render::SoftwareRenderBackend sw;
        sw.begin_frame(rmask, {0, 0, 0, 0});
        for (const TileKey& key : layer.raster_mask->alpha_tiles.tile_keys()) {
            auto tile = layer.raster_mask->alpha_tiles.get_tile(key);
            if (!tile) continue;
            render::TileImageView view{tile->pixels.data(), doc::TileData::kSize,
                                       doc::TileData::kSize, key.tx * doc::TileData::kSize,
                                       key.ty * doc::TileData::kSize};
            sw.draw_raster_tile(view, world_xform, 1.0f, doc::BlendMode::Normal);
        }
        sw.end_frame();
        for (std::size_t i = 0; i < count; ++i) {
            uint8_t a = rmask.rgba8[i * 4U + 3];
            if (layer.raster_mask->inverted) a = static_cast<uint8_t>(255 - a);
            mask.rgba8[i * 4U + 3] =
                static_cast<uint8_t>((static_cast<uint32_t>(mask.rgba8[i * 4U + 3]) * a + 127U) / 255U);
        }
    }

    if (layer.vector_mask && layer.vector_mask->enabled) {
        render::RenderSurface vmask(width, height);
        render::SoftwareRenderBackend sw;
        sw.begin_frame(vmask, {0, 0, 0, 0});
        for (const auto& vp : layer.vector_mask->paths) {
            doc::FillStyle white{{1.0f, 1.0f, 1.0f, 1.0f}, doc::FillRule::NonZero};
            sw.draw_vector_path(vp, &white, nullptr, world_xform, 1.0f);
        }
        sw.end_frame();
        for (std::size_t i = 0; i < count; ++i) {
            uint8_t a = vmask.rgba8[i * 4U + 3];
            if (layer.vector_mask->inverted) a = static_cast<uint8_t>(255 - a);
            mask.rgba8[i * 4U + 3] =
                static_cast<uint8_t>((static_cast<uint32_t>(mask.rgba8[i * 4U + 3]) * a + 127U) / 255U);
        }
    }

    if (clip_alpha && clip_alpha->size() == count) {
        for (std::size_t i = 0; i < count; ++i) {
            const uint32_t ca = (*clip_alpha)[i];
            mask.rgba8[i * 4U + 3] =
                static_cast<uint8_t>((static_cast<uint32_t>(mask.rgba8[i * 4U + 3]) * ca + 127U) / 255U);
        }
    }
    return mask;
}

void TiledCompositor::render_layer(const doc::Document& doc, const doc::Layer& layer,
                                   const Transform2d& parent_to_device,
                                   const Rect2d& visible_doc_rect, double zoom_factor,
                                   render::IRenderBackend& backend, render::RenderSurface& target,
                                   typo::TextShaper& shaper, AlphaCache& alpha_cache) const {
    if (!layer.common.visible || layer.common.opacity <= 0.0f) {
        return;
    }
    const Transform2d world_xform = layer.common.transform.compose(parent_to_device);

    const std::vector<uint8_t>* clip_alpha = nullptr;
    if (layer.common.clipping_base_id.has_value()) {
        auto it = alpha_cache.find(*layer.common.clipping_base_id);
        if (it != alpha_cache.end() && !it->second.empty()) {
            clip_alpha = &it->second;
        }
    }

    if (layer.common.kind == doc::LayerKind::Adjustment) {
        if (layer_has_active_mask(layer) || clip_alpha != nullptr) {
            const render::RenderSurface mask =
                build_combined_mask(layer, world_xform, target.width, target.height, clip_alpha);
            apply_adjustment(target, layer.adjustment, layer.common.opacity, &mask);
        } else {
            apply_adjustment(target, layer.adjustment, layer.common.opacity, nullptr);
        }
        return;
    }

    if (layer.common.kind == doc::LayerKind::Group && !layer_has_active_mask(layer) && !clip_alpha &&
        layer.common.opacity==1.f && layer.common.blend_mode==doc::BlendMode::Normal &&
        !alpha_cache.contains(layer.common.id)) {
        for (const Uuid& cid : layer.group.child_ids) {
            if (const doc::Layer* child = doc.find_layer(cid)) {
                render_layer(doc, *child, world_xform, visible_doc_rect, zoom_factor, backend,
                             target, shaper, alpha_cache);
            }
        }
        return;
    }

    // Render layer to isolated viewport-sized surface for masks, clipping, and alpha caching.
    render::RenderSurface layer_surf(target.width, target.height);
    backend.begin_frame(layer_surf, {0.0f, 0.0f, 0.0f, 0.0f});
    if (layer.common.kind==doc::LayerKind::Group) {
        backend.end_frame();
        for (auto cid:layer.group.child_ids) {
            if (const auto* child=doc.find_layer(cid))
                render_layer(doc,*child,world_xform,visible_doc_rect,zoom_factor,backend,layer_surf,shaper,alpha_cache);
        }
        if (layer.common.opacity<1.f)
            for (auto& byte:layer_surf.rgba8) byte=uint8_t(std::lround(byte*layer.common.opacity));
    } else {
        render_layer_direct(doc, layer, parent_to_device, visible_doc_rect, zoom_factor, backend,shaper);
        backend.end_frame();
    }

    if (layer.common.kind==doc::LayerKind::Raster) {
        if (const auto* recipe=layer.common.extra_metadata.find(PhotoRecipe::key))
            if(auto inverse=world_xform.invert())PhotoStack::read(*recipe).apply(layer_surf,*inverse);
    }

    if (layer_has_active_mask(layer) || clip_alpha != nullptr) {
        const render::RenderSurface mask =
            build_combined_mask(layer, world_xform, target.width, target.height, clip_alpha);
        const std::size_t count =
            static_cast<std::size_t>(target.width) * static_cast<std::size_t>(target.height);
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t idx = i * 4U;
            const uint32_t m = mask.rgba8[idx + 3];
            layer_surf.rgba8[idx + 0] =
                static_cast<uint8_t>((static_cast<uint32_t>(layer_surf.rgba8[idx + 0]) * m + 127U) / 255U);
            layer_surf.rgba8[idx + 1] =
                static_cast<uint8_t>((static_cast<uint32_t>(layer_surf.rgba8[idx + 1]) * m + 127U) / 255U);
            layer_surf.rgba8[idx + 2] =
                static_cast<uint8_t>((static_cast<uint32_t>(layer_surf.rgba8[idx + 2]) * m + 127U) / 255U);
            layer_surf.rgba8[idx + 3] =
                static_cast<uint8_t>((static_cast<uint32_t>(layer_surf.rgba8[idx + 3]) * m + 127U) / 255U);
        }
    }

    if (auto it=alpha_cache.find(layer.common.id);it!=alpha_cache.end())
        it->second=extract_alpha(layer_surf);
    composite_surface_over(target, layer_surf, layer.common.blend_mode);
}

void TiledCompositor::render_layer_direct(const doc::Document& doc, const doc::Layer& layer,
                                          const Transform2d& parent_to_device,
                                          const Rect2d& visible_doc_rect, double zoom_factor,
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
                render_layer_direct(doc, *child, world_xform, visible_doc_rect, zoom_factor,
                                    backend, shaper);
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
        const int32_t mip_level = MipmapPyramid::choose_mip_level(zoom_factor);
        const double mip_scale = static_cast<double>(1 << mip_level);

        for (const TileKey& key : layer.raster.tiles.tile_keys()) {
            const Rect2d tile_doc_rect{static_cast<double>(key.tx * doc::TileData::kSize),
                                       static_cast<double>(key.ty * doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize)};
            const Rect2d mapped_rect = layer.common.transform.map_rect(tile_doc_rect);
            if (!mapped_rect.intersects(visible_doc_rect)) {
                continue; // viewport culling
            }
            if (mip_level == 0) {
                auto tile_ptr = layer.raster.tiles.get_tile(key);
                if (!tile_ptr) continue;
                render::TileImageView view{tile_ptr->pixels.data(), doc::TileData::kSize,
                                           doc::TileData::kSize, key.tx * doc::TileData::kSize,
                                           key.ty * doc::TileData::kSize};
                backend.draw_raster_tile(view, world_xform, layer.common.opacity,
                                         layer.common.blend_mode);
            } else {
                const MipTile mip = mipmaps_.get_or_build(layer.raster.tiles, key, mip_level);
                if (mip.premul_rgba8.empty()) continue;
                const Transform2d mip_xform =
                    Transform2d::scale(mip_scale, mip_scale).compose(world_xform);
                render::TileImageView view{mip.premul_rgba8.data(), mip.width, mip.height,
                                           key.tx * mip.width, key.ty * mip.height};
                backend.draw_raster_tile(view, mip_xform, layer.common.opacity,
                                         layer.common.blend_mode);
            }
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
        if (layer.text.text_utf8.empty()) break;
        typo::CharacterStyle ch;
        ch.font_path = layer.text.font_path;
        ch.font_size_px = layer.text.font_size_px;
        ch.tracking_em = layer.text.tracking_em;
        ch.leading_multiplier = layer.text.leading_multiplier;
        ch.fill_color = layer.text.fill_color;

        typo::ParagraphStyle para;
        para.align = layer.text.align;
        para.column_count = layer.text.column_count;
        para.column_gap_px = layer.text.column_gap_px;

        typo::FontFallbackChain fallback = typo::FontFallbackChain::system_default();
        for (const auto& f : layer.text.fallback_fonts) {
            fallback.add_font(f);
        }

        auto laid = typo::TextLayoutEngine::layout(
            layer.text.text_utf8, ch, para, layer.text.layout_mode, layer.text.frame_width,
            layer.text.frame_height, layer.text.guide_path ? &(*layer.text.guide_path) : nullptr,
            layer.text.path_start_offset, shaper, fallback);
        if (!laid) break;

        const Transform2d base_xform =
            Transform2d::translate(layer.text.origin_x, layer.text.origin_y).compose(world_xform);
        doc::FillStyle fill{layer.text.fill_color, doc::FillRule::NonZero};
        for (const auto& pg : laid.value().glyphs) {
            fill=doc::FillStyle{layer.text.ink_at(pg.byte_offset),doc::FillRule::NonZero};
            if (std::abs(pg.rotation_rad) > 1e-6 && !pg.glyph.outline.segments.empty()) {
                const Transform2d gx =
                    Transform2d::translate(pg.glyph.x_offset, -pg.glyph.y_offset)
                        .compose(Transform2d::rotate(pg.rotation_rad))
                        .compose(Transform2d::translate(pg.x, pg.y))
                        .compose(base_xform);
                backend.draw_vector_path(pg.glyph.outline, &fill, nullptr, gx,
                                         layer.common.opacity);
            } else {
                typo::ShapedGlyphRun single;
                single.font_path = pg.font_path;
                single.font_size_px = laid.value().font_size_px;
                single.total_advance_x = static_cast<double>(pg.glyph.x_advance);
                single.glyphs.push_back(pg.glyph);
                const Transform2d gx =
                    Transform2d::translate(pg.x, pg.y).compose(base_xform);
                backend.draw_glyph_run(single, fill, gx, layer.common.opacity);
            }
        }
        break;
    }
    case doc::LayerKind::SmartObject: {
        for (const TileKey& key : layer.smart_object.cached_proxy_tiles.tile_keys()) {
            const Rect2d tile_doc_rect{static_cast<double>(key.tx * doc::TileData::kSize),
                                       static_cast<double>(key.ty * doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize),
                                       static_cast<double>(doc::TileData::kSize)};
            if (!layer.common.transform.map_rect(tile_doc_rect).intersects(visible_doc_rect)) {
                continue;
            }
            auto tile_ptr = layer.smart_object.cached_proxy_tiles.get_tile(key);
            if (!tile_ptr) continue;
            render::TileImageView view{tile_ptr->pixels.data(), doc::TileData::kSize,
                                       doc::TileData::kSize, key.tx * doc::TileData::kSize,
                                       key.ty * doc::TileData::kSize};
            backend.draw_raster_tile(view, world_xform, layer.common.opacity,
                                     layer.common.blend_mode);
        }
        break;
    }
    case doc::LayerKind::Adjustment:
    case doc::LayerKind::Reference:
        break;
    }
}

} // namespace omega::compositor
