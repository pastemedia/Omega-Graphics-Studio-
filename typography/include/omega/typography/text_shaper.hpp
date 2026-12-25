// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace omega::typo {

struct ShapedGlyph {
    uint32_t glyph_id = 0;
    uint32_t cluster = 0;
    float x_offset = 0.0f;
    float y_offset = 0.0f;
    float x_advance = 0.0f;
    float y_advance = 0.0f;
    int32_t bitmap_left = 0;
    int32_t bitmap_top = 0;
    int32_t width = 0;
    int32_t height = 0;
    std::vector<uint8_t> alpha_mask;
    doc::VectorPath outline;
};

struct ShapedGlyphRun {
    std::string font_path;
    double font_size_px = 36.0;
    double total_advance_x = 0.0;
    bool used_harfbuzz = false;
    std::vector<ShapedGlyph> glyphs;
};

class TextShaper {
public:
    TextShaper();
    ~TextShaper();

    TextShaper(const TextShaper&) = delete;
    TextShaper& operator=(const TextShaper&) = delete;

    static std::string find_default_system_font();

    Result<ShapedGlyphRun> shape(std::string_view utf8_text, const std::string& font_path,
                                 double font_size_px, bool extract_outlines = true);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

} // namespace omega::typo
