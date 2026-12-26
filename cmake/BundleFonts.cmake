# SPDX-License-Identifier: GPL-3.0-or-later
# Keep the same fallback faces in the desktop, CLI and print pipeline.
set(out "#include \"omega/typography/bundled_fonts.hpp\"\nnamespace omega::typo {\n")
set(entries "")
foreach(script MeeteiMayek Bengali Devanagari)
    file(READ "${DIR}/NotoSans${script}-Regular.ttf" raw HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," data "${raw}")
    string(REPEAT "0x..," 16 line)
    string(REGEX REPLACE "(${line})" "\\1\n" data "${data}")
    string(APPEND out "static constexpr unsigned char ${script}[] = {\n${data}};\n")
    string(APPEND entries "{\"omega:NotoSans${script}\", ${script}},\n")
endforeach()
file(READ "${DIR}/OFL.txt" license)
file(WRITE "${OUTPUT}" "${out}
std::span<const BundledFont> bundled_fonts() {
    static constexpr BundledFont fonts[] = {${entries}};
    return fonts;
}
const char* font_license() { return R\"OFL(${license})OFL\"; }
}\n")
