// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace omega::typo {

class TextShaper;

enum class UnicodeScript : uint8_t {
    Common,
    Latin,
    Devanagari,
    Bengali,
    MeiteiMayek,
    Arabic,
    Cjk,
    Thai,
    Other
};

struct CodepointSpan {
    uint32_t codepoint = 0;
    std::size_t byte_offset = 0;
    std::size_t byte_len = 0;
};

struct GraphemeCluster {
    std::size_t byte_start = 0;
    std::size_t byte_len = 0;
    UnicodeScript script = UnicodeScript::Common;
    std::vector<uint32_t> codepoints{};
};

struct TextRunItem {
    std::size_t byte_start = 0;
    std::size_t byte_len = 0;
    UnicodeScript script = UnicodeScript::Common;
    std::string font_path{};
};

[[nodiscard]] std::vector<CodepointSpan> decode_utf8(std::string_view utf8_text);
[[nodiscard]] UnicodeScript detect_script(uint32_t codepoint) noexcept;
[[nodiscard]] std::string_view script_name(UnicodeScript script) noexcept;
[[nodiscard]] bool is_combining_mark(uint32_t codepoint) noexcept;
[[nodiscard]] bool is_virama_or_joiner(uint32_t codepoint) noexcept;
[[nodiscard]] std::vector<GraphemeCluster> segment_grapheme_clusters(std::string_view utf8_text);

class FontFallbackChain {
public:
    FontFallbackChain() = default;
    explicit FontFallbackChain(std::vector<std::string> font_paths);

    [[nodiscard]] static FontFallbackChain system_default();

    void add_font(std::string path);
    [[nodiscard]] const std::vector<std::string>& fonts() const noexcept { return fallback_fonts_; }

    // Itemizes text into cluster-aligned runs, selecting the first font that covers each cluster
    // without ever splitting combining marks from their base codepoint.
    [[nodiscard]] std::vector<TextRunItem> itemize(std::string_view utf8_text,
                                                   const std::string& primary_font,
                                                   TextShaper& shaper) const;

private:
    std::vector<std::string> fallback_fonts_{};
};

} // namespace omega::typo
