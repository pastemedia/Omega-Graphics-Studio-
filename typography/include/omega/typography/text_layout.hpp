// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/result.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/typography/font_fallback.hpp"
#include "omega/typography/text_shaper.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace omega::typo {

struct CharacterStyle {
    std::string font_path{};
    double font_size_px = 36.0;
    double tracking_em = 0.0;
    double leading_multiplier = 1.25;
    doc::ColorRgba fill_color{0.0f, 0.0f, 0.0f, 1.0f};
    std::vector<OpenTypeFeature> features{};
};

struct ParagraphStyle {
    doc::TextAlign align = doc::TextAlign::Left;
    int32_t column_count = 1;
    double column_gap_px = 16.0;
    double paragraph_spacing_px = 6.0;
};

struct TextStylePreset {
    std::string name{};
    CharacterStyle character{};
    ParagraphStyle paragraph{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static Result<TextStylePreset> from_json(const JsonValue& j);
};

struct ImeCompositionState {
    bool active = false;
    std::size_t anchor_byte = 0;
    std::string preedit_utf8{};
    std::size_t preedit_cursor = 0;

    void begin(std::size_t byte_offset);
    void update_preedit(std::string text_utf8, std::size_t cursor_offset = 0);
    std::size_t commit(std::string& target_utf8);
    void cancel() noexcept;
    [[nodiscard]] std::string composed_preview(std::string_view base_utf8) const;
};

struct PositionedGlyph {
    ShapedGlyph glyph{};
    std::string font_path{};
    double x = 0.0;
    double y = 0.0;
    double rotation_rad = 0.0;
    std::size_t byte_offset = 0;
    std::size_t byte_len = 0;
    int32_t line_index = 0;
    int32_t column_index = 0;
};

struct LaidOutLine {
    int32_t line_index = 0;
    int32_t column_index = 0;
    double baseline_y = 0.0;
    double x_start = 0.0;
    double width = 0.0;
    std::size_t byte_start = 0;
    std::size_t byte_end = 0;
};

struct LaidOutText {
    std::vector<ShapedGlyphRun> runs{};
    std::vector<PositionedGlyph> glyphs{};
    std::vector<LaidOutLine> lines{};
    Rect2d bounds{};
    bool has_overflow = false;
    double line_height = 0.0;
    double font_size_px = 36.0;
    doc::TextLayoutMode mode = doc::TextLayoutMode::Point;
};

class TextLayoutEngine {
public:
    static Result<LaidOutText> layout(std::string_view utf8_text, const CharacterStyle& ch,
                                      const ParagraphStyle& para, doc::TextLayoutMode mode,
                                      double frame_w, double frame_h,
                                      const doc::VectorPath* guide_path, double path_start_offset,
                                      TextShaper& shaper, const FontFallbackChain& fallback);

    // Maps (x, y) in text-layer local coordinates to the nearest grapheme cluster byte offset.
    [[nodiscard]] static std::size_t hit_test_point(const LaidOutText& laid_out,
                                                    std::string_view utf8_text, double x, double y);

    [[nodiscard]] static Rect2d caret_rect_for_offset(const LaidOutText& laid_out,
                                                      std::size_t byte_offset);

    [[nodiscard]] static std::vector<Rect2d> selection_rects_for_range(
        const LaidOutText& laid_out, std::size_t start_byte, std::size_t end_byte);

    static Result<LaidOutText> layout_payload(const doc::TextPayload& text, TextShaper& shaper,
                                              FontFallbackChain fonts);
    static std::vector<doc::VectorPath> outlines(const LaidOutText& laid, doc::ColorRgba color, const doc::TextPayload* payload = nullptr);

    // Non-destructive conversion: creates a new Vector layer containing transformed glyph outlines
    // and commits it in a single undoable TransactionCommand (optionally hiding the source layer).
    static Result<Uuid> convert_text_layer_to_outlines(
        doc::Document& doc, history::CommandDispatcher& dispatcher, Uuid text_layer_id,
        TextShaper& shaper, const FontFallbackChain& fallback, bool hide_source_text = true);
};

} // namespace omega::typo
