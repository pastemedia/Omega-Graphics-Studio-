// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/commands/commands.hpp"
#include "omega/compositor/compositor.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/render/software_backend.hpp"
#include "omega/settings/settings_store.hpp"
#include "omega/typography/font_fallback.hpp"
#include "omega/typography/text_layout.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cmath>
#include <filesystem>

using namespace omega;

namespace {

int count_ink_pixels(const render::RenderSurface& surf) {
    int ink = 0;
    for (int32_t y = 0; y < surf.height; ++y) {
        for (int32_t x = 0; x < surf.width; ++x) {
            const doc::Rgba8 p = surf.get_pixel(x, y);
            if (p.r < 245 || p.g < 245 || p.b < 245) {
                ++ink;
            }
        }
    }
    return ink;
}

} // namespace

int main() {
    typo::TextShaper shaper;
    const auto fallback = typo::FontFallbackChain::system_default();
    OMEGA_CHECK(!fallback.fonts().empty());

    // 1. Unicode script detection & grapheme cluster segmentation (incl. Meitei Mayek)
    OMEGA_CHECK(typo::detect_script('A') == typo::UnicodeScript::Latin);
    OMEGA_CHECK(typo::detect_script(0x0915U) == typo::UnicodeScript::Devanagari); // क
    OMEGA_CHECK(typo::detect_script(0x09ACU) == typo::UnicodeScript::Bengali);    // ব
    OMEGA_CHECK(typo::detect_script(0xABC0U) == typo::UnicodeScript::MeiteiMayek); // ꯀ
    OMEGA_CHECK(typo::detect_script(0xAAE0U) == typo::UnicodeScript::MeiteiMayek); // Ext

    // Combining mark e + acute stays in a single grapheme cluster
    const std::string comb = "e\xCC\x81";
    const auto comb_clusters = typo::segment_grapheme_clusters(comb);
    OMEGA_CHECK(comb_clusters.size() == 1);
    OMEGA_CHECK(comb_clusters[0].codepoints.size() == 2);
    OMEGA_CHECK(comb_clusters[0].byte_len == comb.size());

    // 2. Multilingual scripts render non-zero glyphs via cluster-aware fallback
    const std::string samples[] = {
        "Omega Studio 2026",
        "नमस्ते दुनिया",          // Hindi (Devanagari)
        "বাংলা ভাষা",             // Bengali
        "ꯃꯩꯇꯩ ꯃꯌꯦꯛ",              // Manipuri Meitei Mayek (U+ABC0..U+ABFF)
        "মণিপুরী",                 // Manipuri (Bengali script)
        "Omega नमस्ते বাংলা ꯃꯩꯇꯩ", // Mixed-script line
    };

    for (const std::string& text : samples) {
        const auto runs = fallback.itemize(text, typo::TextShaper::find_default_system_font(), shaper);
        OMEGA_CHECK(!runs.empty());

        typo::CharacterStyle ch;
        ch.font_path = typo::TextShaper::find_default_system_font();
        ch.font_size_px = 28.0;
        typo::ParagraphStyle para;
        auto laid = typo::TextLayoutEngine::layout(text, ch, para, doc::TextLayoutMode::Point,
                                                   0.0, 0.0, nullptr, 0.0, shaper, fallback);
        OMEGA_CHECK(laid.ok());
        OMEGA_CHECK(!laid.value().glyphs.empty());

        // Check whether any installed font covers at least one non-whitespace codepoint in this sample.
        bool has_covering_font = false;
        const auto codepoints = typo::decode_utf8(text);
        for (const auto& sp : codepoints) {
            if (sp.codepoint == ' ' || sp.codepoint == '\t' || sp.codepoint == '\n' ||
                sp.codepoint == '\r') {
                continue;
            }
            if (shaper.font_covers_codepoint(ch.font_path, sp.codepoint)) {
                has_covering_font = true;
                break;
            }
            for (const auto& fpath : fallback.fonts()) {
                if (shaper.font_covers_codepoint(fpath, sp.codepoint)) {
                    has_covering_font = true;
                    break;
                }
            }
            if (has_covering_font) break;
        }
        if (text == samples[0]) {
            OMEGA_CHECK(has_covering_font);
        }

        // Verify real glyph coverage for non-whitespace clusters when a covering font is installed
        int real_glyphs = 0;
        for (const auto& pg : laid.value().glyphs) {
            if (pg.glyph.glyph_id != 0) ++real_glyphs;
        }
        if (has_covering_font) {
            OMEGA_CHECK(real_glyphs > 0);
        }

        // Render via TiledCompositor and verify visible ink when covered
        doc::Document d;
        d.pixel_dimensions = PixelSize{560, 100};
        doc::Layer tl;
        tl.common.kind = doc::LayerKind::Text;
        tl.common.name = "Sample";
        tl.text.text_utf8 = text;
        tl.text.font_path = ch.font_path;
        tl.text.font_size_px = 28.0;
        tl.text.origin_x = 16.0;
        tl.text.origin_y = 60.0;
        const Uuid tid = tl.common.id;
        d.root_layer_ids.push_back(tid);
        d.layers.emplace(tid, std::move(tl));

        render::RenderSurface surf(560, 100);
        render::SoftwareRenderBackend sw;
        compositor::TiledCompositor comp;
        render::ViewportRenderRequest req;
        OMEGA_CHECK(comp.render(d, req, sw, surf, shaper).ok());
        if (has_covering_font) {
            OMEGA_CHECK(count_ink_pixels(surf) > 30);
        }
    }

    // 3. Multi-column FrameText layout & overflow flag
    {
        typo::CharacterStyle ch;
        ch.font_path = typo::TextShaper::find_default_system_font();
        ch.font_size_px = 18.0;
        ch.leading_multiplier = 1.25;
        typo::ParagraphStyle para;
        para.align = doc::TextAlign::Justify;
        para.column_count = 2;
        para.column_gap_px = 20.0;

        const std::string body =
            "Alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron";
        auto laid = typo::TextLayoutEngine::layout(body, ch, para, doc::TextLayoutMode::Frame,
                                                   240.0, 55.0, nullptr, 0.0, shaper, fallback);
        OMEGA_CHECK(laid.ok());
        OMEGA_CHECK(laid.value().lines.size() >= 3);
        bool saw_col1 = false;
        for (const auto& ln : laid.value().lines) {
            if (ln.column_index == 1) saw_col1 = true;
        }
        OMEGA_CHECK(saw_col1);
    }

    // 4. Text-on-path curved placement
    {
        doc::VectorPath arc;
        arc.move_to(20.0, 100.0);
        arc.cubic_to(100.0, 10.0, 220.0, 10.0, 300.0, 100.0);
        typo::CharacterStyle ch;
        ch.font_path = typo::TextShaper::find_default_system_font();
        ch.font_size_px = 20.0;
        typo::ParagraphStyle para;
        auto laid = typo::TextLayoutEngine::layout("Curved Path Text", ch, para,
                                                   doc::TextLayoutMode::OnPath, 0.0, 0.0, &arc,
                                                   10.0, shaper, fallback);
        OMEGA_CHECK(laid.ok());
        OMEGA_CHECK(laid.value().glyphs.size() >= 10);
        bool saw_angle = false;
        for (const auto& pg : laid.value().glyphs) {
            if (std::abs(pg.rotation_rad) > 0.05) saw_angle = true;
        }
        OMEGA_CHECK(saw_angle);
        auto overset = typo::TextLayoutEngine::layout("No room", ch, para,
            doc::TextLayoutMode::OnPath, 0, 0, &arc, 10000, shaper, fallback);
        OMEGA_CHECK(overset && overset.value().has_overflow && overset.value().glyphs.empty());
        auto oneLine = typo::TextLayoutEngine::layout("Single",ch,para,
            doc::TextLayoutMode::Frame, 200, 21, nullptr, 0, shaper, fallback);
        OMEGA_CHECK(oneLine && !oneLine.value().has_overflow);
        auto tooWide = typo::TextLayoutEngine::layout("Overflow",ch,para,
            doc::TextLayoutMode::Frame, 10, 40, nullptr, 0, shaper, fallback);
        OMEGA_CHECK(tooWide && tooWide.value().has_overflow);
    }

    // 5. IME composition state (preedit / preview / commit / cancel)
    {
        typo::ImeCompositionState ime;
        std::string text = "Hello ";
        ime.begin(text.size());
        ime.update_preedit("नम", 6);
        OMEGA_CHECK(ime.active);
        OMEGA_CHECK(ime.composed_preview(text) == "Hello नम");
        ime.update_preedit("नमस्ते", 18);
        const std::size_t caret = ime.commit(text);
        OMEGA_CHECK(!ime.active);
        OMEGA_CHECK(text == "Hello नमस्ते");
        OMEGA_CHECK(caret == text.size());
        ime.begin(0);
        ime.update_preedit("XXX");
        ime.cancel();
        OMEGA_CHECK(text == "Hello नमस्ते");
    }

    // 6. Hit-testing, caret rect, and selection rects (snapped to cluster boundary)
    {
        typo::CharacterStyle ch;
        ch.font_path = typo::TextShaper::find_default_system_font();
        ch.font_size_px = 24.0;
        typo::ParagraphStyle para;
        const std::string text = "e\xCC\x81X";
        auto laid = typo::TextLayoutEngine::layout(text, ch, para, doc::TextLayoutMode::Point,
                                                   0.0, 0.0, nullptr, 0.0, shaper, fallback);
        OMEGA_CHECK(laid.ok());
        const std::size_t off = typo::TextLayoutEngine::hit_test_point(laid.value(), text, 1.0, 0.0);
        OMEGA_CHECK(off == 0 || off == 3 || off == 4); // never splits combining mark (byte 1 or 2)
        const Rect2d caret = typo::TextLayoutEngine::caret_rect_for_offset(laid.value(), 3);
        OMEGA_CHECK(caret.h > 10.0);
        const auto sel = typo::TextLayoutEngine::selection_rects_for_range(laid.value(), 0, text.size());
        OMEGA_CHECK(!sel.empty());
    }

    // 7. Saved text styles in SQLite SettingsStore
    {
        const auto db_path = std::filesystem::temp_directory_path() / "omega_p4_styles.db";
        std::filesystem::remove(db_path);
        settings::SettingsStore store;
        OMEGA_CHECK(store.open(db_path).ok());
        typo::TextStylePreset preset;
        preset.name = "Headline";
        preset.character.font_size_px = 48.0;
        preset.character.tracking_em = 0.05;
        preset.paragraph.align = doc::TextAlign::Center;
        preset.paragraph.column_count = 2;
        OMEGA_CHECK(store.save_text_style(preset.name, preset.to_json().dump(2)).ok());
        const auto raw = store.load_text_style("Headline");
        OMEGA_CHECK(raw.has_value());
        auto parsed_j = JsonValue::parse(*raw);
        OMEGA_CHECK(parsed_j.ok());
        auto loaded = typo::TextStylePreset::from_json(parsed_j.value());
        OMEGA_CHECK(loaded.ok());
        OMEGA_CHECK(std::abs(loaded.value().character.font_size_px - 48.0) < 1e-6);
        OMEGA_CHECK(loaded.value().paragraph.column_count == 2);
        OMEGA_CHECK(store.list_text_styles().size() == 1);
        OMEGA_CHECK(store.delete_text_style("Headline").ok());
        OMEGA_CHECK(store.list_text_styles().empty());
        store.close();
        std::filesystem::remove(db_path);
    }

    // 8. Non-destructive text-to-outline conversion + single undo/redo + .ogd persistence
    {
        doc::Document d;
        d.pixel_dimensions = PixelSize{320, 120};
        history::UndoStack undo;
        history::CommandDispatcher disp(undo, nullptr);

        doc::Layer tl;
        tl.common.name = "Title";
        tl.common.kind = doc::LayerKind::Text;
        tl.text.text_utf8 = "Omega";
        tl.text.font_path = typo::TextShaper::find_default_system_font();
        tl.text.font_size_px = 36.0;
        tl.text.layout_mode = doc::TextLayoutMode::Frame;
        tl.text.column_count = 2;
        tl.text.frame_width = 280.0;
        const Uuid tid = tl.common.id;
        OMEGA_CHECK(disp.dispatch(d, std::make_unique<cmd::AddLayerCommand>(std::move(tl))).ok());

        doc::Layer cover;
        const auto cover_id=cover.common.id;
        OMEGA_CHECK(disp.dispatch(d,std::make_unique<cmd::AddLayerCommand>(std::move(cover))).ok());
        d.layers.at(tid).common.lock_flags=doc::LockPosition;
        OMEGA_CHECK(!typo::TextLayoutEngine::convert_text_layer_to_outlines(d,disp,tid,shaper,fallback,true));
        OMEGA_CHECK(d.layers.size()==2&&d.layers.at(tid).common.opacity==1);
        d.layers.at(tid).common.lock_flags=0;
        auto out_id = typo::TextLayoutEngine::convert_text_layer_to_outlines(
            d, disp, tid, shaper, fallback, true);
        OMEGA_CHECK(out_id.ok());
        OMEGA_CHECK(d.root_layer_ids.at(1)==out_id.value()&&d.root_layer_ids.back()==cover_id);
        const auto* vl = d.find_layer(out_id.value());
        OMEGA_CHECK(vl != nullptr && vl->common.kind == doc::LayerKind::Vector);
        OMEGA_CHECK(!vl->vector.paths.empty());
        OMEGA_CHECK(d.find_layer(tid)->common.opacity == 0.0f);

        // Single undo restores visibility & removes outline layer
        OMEGA_CHECK(undo.undo(d).ok());
        OMEGA_CHECK(d.find_layer(out_id.value()) == nullptr);
        OMEGA_CHECK(d.find_layer(tid)->common.opacity == 1.0f);

        // Persist extended TextPayload through .ogd
        const auto ogd_path = std::filesystem::temp_directory_path() / "omega_p4_text.ogd";
        OMEGA_CHECK(formats::save_ogd(d, ogd_path).ok());
        auto reloaded = formats::load_ogd(ogd_path);
        OMEGA_CHECK(reloaded.ok());
        const auto* rt = reloaded.value().find_layer(tid);
        OMEGA_CHECK(rt != nullptr);
        OMEGA_CHECK(rt->text.layout_mode == doc::TextLayoutMode::Frame);
        OMEGA_CHECK(rt->text.column_count == 2);
        std::filesystem::remove(ogd_path);
    }

    return omega_test::finish("golden.phase4_typography");
}
