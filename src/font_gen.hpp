#pragma once

// YOUR OWN FONTS (v1.66.0, Windows): a .ttf / .otf file on this PC is turned into a bitmap font (a .fnt description + a .png of the
// glyphs) the way cocos draws text, by Windows itself (GDI's anti-aliased glyphs). Synca ships no font file of anyone else's: fonts
// whose licences forbid passing them on (personal-use fonts such as Monstar) stay on the PC of the person who has them. Plain C++ + Win32
// (no cocos), so tools/fontpreview.cpp can check the result.

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace synca::fontgen {

    struct Glyph {
        uint32_t code = 0;
        int x = 0, y = 0, w = 0, h = 0;      // in the atlas
        int xoff = 0, yoff = 0, advance = 0;
    };

    struct Result {
        std::string face;                    // the family name read from the file
        int lineHeight = 0, base = 0;
        int atlasW = 0, atlasH = 0;
        std::vector<uint8_t> alpha;          // atlasW * atlasH coverage
        std::vector<Glyph> glyphs;
        std::vector<std::pair<std::pair<uint32_t, uint32_t>, int>> kerning;
        int missing = 0;                     // asked for but not in the font
    };

    // the family name stored in a font file (its 'name' table), empty if unreadable
    std::wstring familyName(std::filesystem::path const& file);

    // the glyphs of `ranges` (inclusive code point ranges) at `pixelSize`; false + error when the font cannot be used
    bool render(std::filesystem::path const& file, int pixelSize, std::vector<std::pair<uint32_t, uint32_t>> const& ranges, Result& out, std::string& error);

    // render + write <outDir>/<name>.fnt and <outDir>/<name>.png
    bool makeBitmapFont(std::filesystem::path const& file, std::filesystem::path const& outDir, std::string const& name, int pixelSize,
        std::vector<std::pair<uint32_t, uint32_t>> const& ranges, std::string& error);
}
