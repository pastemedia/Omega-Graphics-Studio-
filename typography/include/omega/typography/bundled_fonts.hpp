// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <span>
#include <string_view>

namespace omega::typo {
struct BundledFont {
    std::string_view name;
    std::span<const unsigned char> bytes;
};
std::span<const BundledFont> bundled_fonts();
const char* font_license();
}
