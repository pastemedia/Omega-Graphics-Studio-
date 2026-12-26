// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/typography/bundled_fonts.hpp"
#include "omega/typography/font_fallback.hpp"

#include "omega/typography/text_shaper.hpp"

#ifdef OMEGA_HAS_ICU
#include <unicode/ubrk.h>
#include <unicode/ustring.h>
#endif

#include <algorithm>
#include <filesystem>

namespace omega::typo {

std::vector<CodepointSpan> decode_utf8(std::string_view utf8_text) {
    std::vector<CodepointSpan> out;
    std::size_t i = 0;
    while (i < utf8_text.size()) {
        const std::size_t start = i;
        const uint8_t b0 = static_cast<uint8_t>(utf8_text[i]);
        uint32_t cp = 0xFFFD;
        std::size_t len = 1;
        if ((b0 & 0x80U) == 0) {
            cp = b0;
            len = 1;
        } else if ((b0 & 0xE0U) == 0xC0U && i + 1 < utf8_text.size()) {
            cp = (static_cast<uint32_t>(b0 & 0x1FU) << 6U) |
                 static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 1]) & 0x3FU);
            len = 2;
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < utf8_text.size()) {
            cp = (static_cast<uint32_t>(b0 & 0x0FU) << 12U) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 1]) & 0x3FU) << 6U) |
                 static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 2]) & 0x3FU);
            len = 3;
        } else if ((b0 & 0xF8U) == 0xF0U && i + 3 < utf8_text.size()) {
            cp = (static_cast<uint32_t>(b0 & 0x07U) << 18U) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 1]) & 0x3FU) << 12U) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 2]) & 0x3FU) << 6U) |
                 static_cast<uint32_t>(static_cast<uint8_t>(utf8_text[i + 3]) & 0x3FU);
            len = 4;
        }
        out.push_back(CodepointSpan{cp, start, len});
        i += len;
    }
    return out;
}

UnicodeScript detect_script(uint32_t cp) noexcept {
    if ((cp >= 0x0900U && cp <= 0x097FU) || (cp >= 0xA8E0U && cp <= 0xA8FFU)) {
        return UnicodeScript::Devanagari;
    }
    if (cp >= 0x0980U && cp <= 0x09FFU) {
        return UnicodeScript::Bengali;
    }
    if ((cp >= 0xABC0U && cp <= 0xABFFU) || (cp >= 0xAAE0U && cp <= 0xAAFFU)) {
        return UnicodeScript::MeiteiMayek;
    }
    if ((cp >= 0x0600U && cp <= 0x06FFU) || (cp >= 0x0750U && cp <= 0x077FU)) {
        return UnicodeScript::Arabic;
    }
    if (cp >= 0x0E00U && cp <= 0x0E7FU) {
        return UnicodeScript::Thai;
    }
    if ((cp >= 0x3000U && cp <= 0x9FFFU) || (cp >= 0xAC00U && cp <= 0xD7AFU)) {
        return UnicodeScript::Cjk;
    }
    if ((cp >= 0x0041U && cp <= 0x005AU) || (cp >= 0x0061U && cp <= 0x007AU) ||
        (cp >= 0x00C0U && cp <= 0x024FU) || (cp >= 0x1E00U && cp <= 0x1EFFU)) {
        return UnicodeScript::Latin;
    }
    if (cp <= 0x0040U || (cp >= 0x005BU && cp <= 0x0060U) || (cp >= 0x007BU && cp <= 0x00BFU) ||
        (cp >= 0x2000U && cp <= 0x206FU)) {
        return UnicodeScript::Common;
    }
    return UnicodeScript::Other;
}

std::string_view script_name(UnicodeScript script) noexcept {
    switch (script) {
    case UnicodeScript::Common:
        return "Common";
    case UnicodeScript::Latin:
        return "Latin";
    case UnicodeScript::Devanagari:
        return "Devanagari";
    case UnicodeScript::Bengali:
        return "Bengali";
    case UnicodeScript::MeiteiMayek:
        return "MeiteiMayek";
    case UnicodeScript::Arabic:
        return "Arabic";
    case UnicodeScript::Cjk:
        return "CJK";
    case UnicodeScript::Thai:
        return "Thai";
    case UnicodeScript::Other:
        return "Other";
    }
    return "Common";
}

bool is_virama_or_joiner(uint32_t cp) noexcept {
    // Devanagari virama (094D), Bengali hasanta (09CD), Meitei apun iyek (ABED), ZWNJ/ZWJ.
    return cp == 0x094DU || cp == 0x09CDU || cp == 0xABEDU || cp == 0x200CU || cp == 0x200DU;
}

bool is_combining_mark(uint32_t cp) noexcept {
    // Generic Combining Diacritical Marks & Extended
    if ((cp >= 0x0300U && cp <= 0x036FU) || (cp >= 0x1AB0U && cp <= 0x1AFFU) ||
        (cp >= 0x1DC0U && cp <= 0x1DFFU) || (cp >= 0x20D0U && cp <= 0x20FFU) ||
        (cp >= 0xFE20U && cp <= 0xFE2FU)) {
        return true;
    }
    // Devanagari signs, matras, nukta, virama
    if ((cp >= 0x0900U && cp <= 0x0903U) || (cp >= 0x093AU && cp <= 0x094FU) ||
        (cp >= 0x0951U && cp <= 0x0957U) || (cp >= 0x0962U && cp <= 0x0963U)) {
        return true;
    }
    // Bengali signs, matras, nukta, hasanta
    if ((cp >= 0x0981U && cp <= 0x0983U) || cp == 0x09BCU || (cp >= 0x09BEU && cp <= 0x09CDU) ||
        cp == 0x09D7U || (cp >= 0x09E2U && cp <= 0x09E3U)) {
        return true;
    }
    // Meitei Mayek dependent vowel signs & final/punctuation modifiers (incl. extensions)
    if ((cp >= 0xABE3U && cp <= 0xABEDU) || (cp >= 0xAAEBU && cp <= 0xAAEFU)) {
        return true;
    }
    return cp == 0x200CU || cp == 0x200DU;
}

std::vector<GraphemeCluster> segment_grapheme_clusters(std::string_view utf8_text) {
    std::vector<GraphemeCluster> clusters;
    if (utf8_text.empty()) {
        return clusters;
    }

#ifdef OMEGA_HAS_ICU
    UErrorCode status = U_ZERO_ERROR;
    int32_t u16_cap = static_cast<int32_t>(utf8_text.size()) + 1;
    std::vector<UChar> u16(static_cast<std::size_t>(u16_cap));
    int32_t u16_len = 0;
    u_strFromUTF8(u16.data(), u16_cap, &u16_len, utf8_text.data(),
                  static_cast<int32_t>(utf8_text.size()), &status);
    if (U_SUCCESS(status)) {
        UBreakIterator* brk = ubrk_open(UBRK_CHARACTER, "", u16.data(), u16_len, &status);
        if (U_SUCCESS(status) && brk) {
            // Map UTF-16 code unit offset back to UTF-8 byte offset via decode_utf8.
            const auto spans = decode_utf8(utf8_text);
            std::vector<std::size_t> u16_to_byte(static_cast<std::size_t>(u16_len) + 1,
                                                 utf8_text.size());
            std::size_t u16_idx = 0;
            for (const auto& sp : spans) {
                if (u16_idx < u16_to_byte.size()) {
                    u16_to_byte[u16_idx] = sp.byte_offset;
                }
                u16_idx += (sp.codepoint > 0xFFFFU) ? 2U : 1U;
            }
            int32_t prev = ubrk_first(brk);
            while (prev != UBRK_DONE) {
                const int32_t next = ubrk_next(brk);
                if (next == UBRK_DONE) break;
                const std::size_t b0 = u16_to_byte[static_cast<std::size_t>(prev)];
                const std::size_t b1 = u16_to_byte[static_cast<std::size_t>(next)];
                if (b1 > b0) {
                    GraphemeCluster gc;
                    gc.byte_start = b0;
                    gc.byte_len = b1 - b0;
                    const auto inner = decode_utf8(utf8_text.substr(b0, b1 - b0));
                    for (const auto& isp : inner) {
                        gc.codepoints.push_back(isp.codepoint);
                        if (gc.script == UnicodeScript::Common) {
                            const UnicodeScript s = detect_script(isp.codepoint);
                            if (s != UnicodeScript::Common) gc.script = s;
                        }
                    }
                    clusters.push_back(std::move(gc));
                }
                prev = next;
            }
            ubrk_close(brk);
            if (!clusters.empty()) {
                return clusters;
            }
        }
    }
#endif

    const auto spans = decode_utf8(utf8_text);
    bool join_next = false;
    for (const auto& sp : spans) {
        const bool is_mark = is_combining_mark(sp.codepoint);
        if (!clusters.empty() && (is_mark || join_next)) {
            GraphemeCluster& cur = clusters.back();
            cur.byte_len = (sp.byte_offset + sp.byte_len) - cur.byte_start;
            cur.codepoints.push_back(sp.codepoint);
            if (cur.script == UnicodeScript::Common) {
                const UnicodeScript s = detect_script(sp.codepoint);
                if (s != UnicodeScript::Common) cur.script = s;
            }
            join_next = is_virama_or_joiner(sp.codepoint);
        } else {
            GraphemeCluster gc;
            gc.byte_start = sp.byte_offset;
            gc.byte_len = sp.byte_len;
            gc.script = detect_script(sp.codepoint);
            gc.codepoints.push_back(sp.codepoint);
            clusters.push_back(std::move(gc));
            join_next = is_virama_or_joiner(sp.codepoint);
        }
    }
    return clusters;
}

FontFallbackChain::FontFallbackChain(std::vector<std::string> font_paths)
    : fallback_fonts_(std::move(font_paths)) {}

void FontFallbackChain::add_font(std::string path) {
    if (path.empty()) return;
    if (std::find(fallback_fonts_.begin(), fallback_fonts_.end(), path) == fallback_fonts_.end()) {
        fallback_fonts_.push_back(std::move(path));
    }
}

FontFallbackChain FontFallbackChain::system_default() {
    static constexpr const char* kCandidates[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansMeeteiMayek-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansBengali-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/opentype/unifont/unifont.otf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\Nirmala.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
    };
    FontFallbackChain chain;
    for (const auto& font : bundled_fonts()) chain.add_font(std::string(font.name));
    for (const char* path : kCandidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            chain.add_font(std::string(path));
        }
    }
    return chain;
}

std::vector<TextRunItem> FontFallbackChain::itemize(std::string_view utf8_text,
                                                    const std::string& primary_font,
                                                    TextShaper& shaper) const {
    std::vector<TextRunItem> runs;
    if (utf8_text.empty()) {
        return runs;
    }

    const std::string resolved_primary =
        primary_font.empty() ? TextShaper::find_default_system_font() : primary_font;

    std::vector<std::string> search_order;
    if (!resolved_primary.empty()) {
        search_order.push_back(resolved_primary);
    }
    for (const auto& f : fallback_fonts_) {
        if (std::find(search_order.begin(), search_order.end(), f) == search_order.end()) {
            search_order.push_back(f);
        }
    }
    if (search_order.empty()) {
        return runs;
    }

    auto pick_font_for_cluster = [&](const GraphemeCluster& gc) -> std::string {
        // Keep whitespace/common punctuation on primary font when possible.
        if (gc.codepoints.size() == 1 &&
            (gc.codepoints[0] == ' ' || gc.codepoints[0] == '\t' || gc.codepoints[0] == '\n' ||
             gc.codepoints[0] == '\r')) {
            return search_order.front();
        }
        // Prefer the first font covering ALL codepoints of the cluster (never splitting marks).
        for (const auto& candidate : search_order) {
            bool all_covered = true;
            for (uint32_t cp : gc.codepoints) {
                if (cp == 0x200CU || cp == 0x200DU) continue;
                if (!shaper.font_covers_codepoint(candidate, cp)) {
                    all_covered = false;
                    break;
                }
            }
            if (all_covered) {
                return candidate;
            }
        }
        // Secondary fallback: first font covering the base codepoint.
        if (!gc.codepoints.empty()) {
            for (const auto& candidate : search_order) {
                if (shaper.font_covers_codepoint(candidate, gc.codepoints.front())) {
                    return candidate;
                }
            }
        }
        return search_order.front();
    };

    const auto clusters = segment_grapheme_clusters(utf8_text);
    for (const auto& gc : clusters) {
        const std::string chosen = pick_font_for_cluster(gc);
        const UnicodeScript eff_script = gc.script;
        if (!runs.empty() && runs.back().font_path == chosen &&
            (runs.back().script == eff_script || eff_script == UnicodeScript::Common ||
             runs.back().script == UnicodeScript::Common)) {
            runs.back().byte_len = (gc.byte_start + gc.byte_len) - runs.back().byte_start;
            if (runs.back().script == UnicodeScript::Common &&
                eff_script != UnicodeScript::Common) {
                runs.back().script = eff_script;
            }
        } else {
            runs.push_back(TextRunItem{gc.byte_start, gc.byte_len, eff_script, chosen});
        }
    }
    return runs;
}

} // namespace omega::typo
