// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/typography/bundled_fonts.hpp"
#include "omega/typography/text_shaper.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#ifdef OMEGA_HAS_HARFBUZZ
#include <hb-ft.h>
#include <hb.h>
#endif

#include <filesystem>
#include <unordered_map>

namespace omega::typo {

namespace {

#ifndef OMEGA_HAS_HARFBUZZ
std::vector<std::pair<uint32_t, uint32_t>> decode_utf8_with_clusters(std::string_view s) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    std::size_t i = 0;
    while (i < s.size()) {
        const uint32_t cluster = static_cast<uint32_t>(i);
        const uint8_t b0 = static_cast<uint8_t>(s[i]);
        uint32_t cp = 0xFFFD;
        if ((b0 & 0x80U) == 0) {
            cp = b0;
            i += 1;
        } else if ((b0 & 0xE0U) == 0xC0U && i + 1 < s.size()) {
            cp = ((b0 & 0x1FU) << 6U) | (static_cast<uint8_t>(s[i + 1]) & 0x3FU);
            i += 2;
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < s.size()) {
            cp = ((b0 & 0x0FU) << 12U) |
                 ((static_cast<uint8_t>(s[i + 1]) & 0x3FU) << 6U) |
                 (static_cast<uint8_t>(s[i + 2]) & 0x3FU);
            i += 3;
        } else if ((b0 & 0xF8U) == 0xF0U && i + 3 < s.size()) {
            cp = ((b0 & 0x07U) << 18U) |
                 ((static_cast<uint8_t>(s[i + 1]) & 0x3FU) << 12U) |
                 ((static_cast<uint8_t>(s[i + 2]) & 0x3FU) << 6U) |
                 (static_cast<uint8_t>(s[i + 3]) & 0x3FU);
            i += 4;
        } else {
            i += 1;
        }
        out.emplace_back(cp, cluster);
    }
    return out;
}
#endif

struct OutlineCtx {
    doc::VectorPath* path = nullptr;
    double last_x = 0.0;
    double last_y = 0.0;
};

int outline_move_to(const FT_Vector* to, void* user) {
    auto* ctx = static_cast<OutlineCtx*>(user);
    const double x = static_cast<double>(to->x) / 64.0;
    const double y = -static_cast<double>(to->y) / 64.0;
    ctx->path->move_to(x, y);
    ctx->last_x = x;
    ctx->last_y = y;
    return 0;
}

int outline_line_to(const FT_Vector* to, void* user) {
    auto* ctx = static_cast<OutlineCtx*>(user);
    const double x = static_cast<double>(to->x) / 64.0;
    const double y = -static_cast<double>(to->y) / 64.0;
    ctx->path->line_to(x, y);
    ctx->last_x = x;
    ctx->last_y = y;
    return 0;
}

int outline_conic_to(const FT_Vector* ctrl, const FT_Vector* to, void* user) {
    auto* ctx = static_cast<OutlineCtx*>(user);
    const double cx = static_cast<double>(ctrl->x) / 64.0;
    const double cy = -static_cast<double>(ctrl->y) / 64.0;
    const double tx = static_cast<double>(to->x) / 64.0;
    const double ty = -static_cast<double>(to->y) / 64.0;
    // Elevate quadratic Bézier to cubic Bézier.
    const double c1x = ctx->last_x + (2.0 / 3.0) * (cx - ctx->last_x);
    const double c1y = ctx->last_y + (2.0 / 3.0) * (cy - ctx->last_y);
    const double c2x = tx + (2.0 / 3.0) * (cx - tx);
    const double c2y = ty + (2.0 / 3.0) * (cy - ty);
    ctx->path->cubic_to(c1x, c1y, c2x, c2y, tx, ty);
    ctx->last_x = tx;
    ctx->last_y = ty;
    return 0;
}

int outline_cubic_to(const FT_Vector* c1, const FT_Vector* c2, const FT_Vector* to, void* user) {
    auto* ctx = static_cast<OutlineCtx*>(user);
    const double tx = static_cast<double>(to->x) / 64.0;
    const double ty = -static_cast<double>(to->y) / 64.0;
    ctx->path->cubic_to(static_cast<double>(c1->x) / 64.0, -static_cast<double>(c1->y) / 64.0,
                        static_cast<double>(c2->x) / 64.0, -static_cast<double>(c2->y) / 64.0,
                        tx, ty);
    ctx->last_x = tx;
    ctx->last_y = ty;
    return 0;
}

} // namespace

struct TextShaper::Impl {
    FT_Library ft = nullptr;
    std::unordered_map<std::string, FT_Face> faces;

    Impl() { FT_Init_FreeType(&ft); }
    ~Impl() {
        for (auto& [_, face] : faces) {
            FT_Done_Face(face);
        }
        if (ft) {
            FT_Done_FreeType(ft);
        }
    }

    FT_Face get_face(const std::string& path) {
        auto it = faces.find(path);
        if (it != faces.end()) {
            return it->second;
        }
        FT_Face face = nullptr;
        for (const auto& font : bundled_fonts()) {
            if (path != font.name) continue;
            if (FT_New_Memory_Face(ft, font.bytes.data(), static_cast<FT_Long>(font.bytes.size()), 0, &face))
                return nullptr;
            faces.emplace(path, face);
            return face;
        }
        if (FT_New_Face(ft, path.c_str(), 0, &face) != 0) {
            return nullptr;
        }
        faces.emplace(path, face);
        return face;
    }
};

TextShaper::TextShaper() : impl_(new Impl()) {}
TextShaper::~TextShaper() { delete impl_; }

std::string TextShaper::find_default_system_font() {
    static constexpr const char* kCandidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
    };
    for (const char* path : kCandidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            return std::string(path);
        }
    }
    return {};
}

bool TextShaper::font_covers_codepoint(const std::string& font_path, uint32_t codepoint) {
    if (!impl_ || !impl_->ft || font_path.empty()) {
        return false;
    }
    FT_Face face = impl_->get_face(font_path);
    if (!face) {
        return false;
    }
    return FT_Get_Char_Index(face, static_cast<FT_ULong>(codepoint)) != 0;
}

Result<ShapedGlyphRun> TextShaper::shape(std::string_view utf8_text, const std::string& font_path,
                                         double font_size_px, bool extract_outlines) {
    return shape_with_features(utf8_text, font_path, font_size_px, {}, 0.0, extract_outlines);
}

Result<ShapedGlyphRun> TextShaper::shape_with_features(
    std::string_view utf8_text, const std::string& font_path, double font_size_px,
    std::span<const OpenTypeFeature> features, double tracking_em, bool extract_outlines) {
    if (!impl_ || !impl_->ft) {
        return Error{ErrorCode::WorkerFailure, "FreeType library not initialized"};
    }
    const std::string resolved_font = font_path.empty() ? find_default_system_font() : font_path;
    if (resolved_font.empty()) {
        return Error{ErrorCode::NotFound, "No usable system font found"};
    }
    FT_Face face = impl_->get_face(resolved_font);
    if (!face) {
        return Error{ErrorCode::IoError, "Failed to load font face: " + resolved_font};
    }

    const FT_UInt px_size = static_cast<FT_UInt>(font_size_px < 1.0 ? 1.0 : font_size_px);
    if (FT_Set_Pixel_Sizes(face, 0, px_size) != 0) {
        return Error{ErrorCode::WorkerFailure, "Failed to set font pixel size"};
    }

    ShapedGlyphRun run;
    run.font_path = resolved_font;
    run.font_size_px = font_size_px;

    struct RawGlyph {
        uint32_t glyph_id = 0;
        uint32_t cluster = 0;
        float x_offset = 0.0f;
        float y_offset = 0.0f;
        float x_advance = 0.0f;
        float y_advance = 0.0f;
    };
    std::vector<RawGlyph> raw_glyphs;

#ifdef OMEGA_HAS_HARFBUZZ
    hb_font_t* hb_font = hb_ft_font_create_referenced(face);
    hb_buffer_t* hb_buf = hb_buffer_create();
    hb_buffer_add_utf8(hb_buf, utf8_text.data(), static_cast<int>(utf8_text.size()), 0,
                       static_cast<int>(utf8_text.size()));
    hb_buffer_guess_segment_properties(hb_buf);

    std::vector<hb_feature_t> hb_feats;
    hb_feats.reserve(features.size());
    for (const auto& f : features) {
        hb_feature_t hf{};
        hf.tag = HB_TAG(f.tag[0], f.tag[1], f.tag[2], f.tag[3]);
        hf.value = f.value;
        hf.start = 0;
        hf.end = HB_FEATURE_GLOBAL_END;
        hb_feats.push_back(hf);
    }
    hb_shape(hb_font, hb_buf, hb_feats.empty() ? nullptr : hb_feats.data(),
             static_cast<unsigned int>(hb_feats.size()));

    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(hb_buf, &count);
    const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(hb_buf, &count);
    raw_glyphs.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        raw_glyphs.push_back(RawGlyph{infos[i].codepoint, infos[i].cluster,
                                      static_cast<float>(pos[i].x_offset) / 64.0f,
                                      static_cast<float>(pos[i].y_offset) / 64.0f,
                                      static_cast<float>(pos[i].x_advance) / 64.0f,
                                      static_cast<float>(pos[i].y_advance) / 64.0f});
    }
    hb_buffer_destroy(hb_buf);
    hb_font_destroy(hb_font);
    run.used_harfbuzz = true;
#else
    (void)features;
    const auto cps = decode_utf8_with_clusters(utf8_text);
    FT_UInt prev_glyph = 0;
    const bool has_kerning = FT_HAS_KERNING(face) != 0;
    raw_glyphs.reserve(cps.size());
    for (const auto& [cp, cluster] : cps) {
        const FT_UInt gid = FT_Get_Char_Index(face, cp);
        float kern_x = 0.0f;
        if (has_kerning && prev_glyph != 0 && gid != 0) {
            FT_Vector delta{};
            FT_Get_Kerning(face, prev_glyph, gid, FT_KERNING_DEFAULT, &delta);
            kern_x = static_cast<float>(delta.x) / 64.0f;
        }
        if (FT_Load_Glyph(face, gid, FT_LOAD_DEFAULT) == 0) {
            raw_glyphs.push_back(RawGlyph{gid, cluster, kern_x, 0.0f,
                                          static_cast<float>(face->glyph->advance.x) / 64.0f,
                                          static_cast<float>(face->glyph->advance.y) / 64.0f});
        }
        prev_glyph = gid;
    }
    run.used_harfbuzz = false;
#endif

    const float tracking_px = static_cast<float>(tracking_em * font_size_px);

    for (const RawGlyph& rg : raw_glyphs) {
        if (FT_Load_Glyph(face, rg.glyph_id, FT_LOAD_DEFAULT) != 0) {
            continue;
        }
        ShapedGlyph g;
        g.glyph_id = rg.glyph_id;
        g.cluster = rg.cluster;
        g.x_offset = rg.x_offset;
        g.y_offset = rg.y_offset;
        g.x_advance = (rg.x_advance > 0.0f) ? (rg.x_advance + tracking_px) : rg.x_advance;
        if (g.x_advance < 0.0f) g.x_advance = 0.0f;
        g.y_advance = rg.y_advance;

        if (extract_outlines && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
            OutlineCtx ctx{&g.outline, 0.0, 0.0};
            FT_Outline_Funcs funcs{};
            funcs.move_to = outline_move_to;
            funcs.line_to = outline_line_to;
            funcs.conic_to = outline_conic_to;
            funcs.cubic_to = outline_cubic_to;
            FT_Outline_Decompose(&face->glyph->outline, &funcs, &ctx);
        }

        if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
            continue;
        }
        g.bitmap_left = face->glyph->bitmap_left;
        g.bitmap_top = face->glyph->bitmap_top;
        g.width = static_cast<int32_t>(face->glyph->bitmap.width);
        g.height = static_cast<int32_t>(face->glyph->bitmap.rows);

        if (g.width > 0 && g.height > 0 && face->glyph->bitmap.buffer != nullptr) {
            g.alpha_mask.resize(static_cast<std::size_t>(g.width) *
                                static_cast<std::size_t>(g.height));
            for (int32_t row = 0; row < g.height; ++row) {
                const uint8_t* src_row =
                    face->glyph->bitmap.buffer +
                    static_cast<std::ptrdiff_t>(row) * face->glyph->bitmap.pitch;
                for (int32_t col = 0; col < g.width; ++col) {
                    g.alpha_mask[static_cast<std::size_t>(row) * static_cast<std::size_t>(g.width) +
                                 static_cast<std::size_t>(col)] = src_row[col];
                }
            }
        }

        run.total_advance_x += static_cast<double>(g.x_advance);
        run.glyphs.push_back(std::move(g));
    }

    return run;
}

} // namespace omega::typo
