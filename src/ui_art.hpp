#pragma once

// THE MENU'S OWN PICTURES (v1.66.0): icons, the glowing outline a panel draws when it opens, the shine that crosses buttons and the
// SYNCA logo, all painted pixel by pixel on the canvas (theme_art.hpp). Plain C++ (no cocos): tools/uipreview.cpp paints them too.

#include "font_gen.hpp"
#include "theme_art.hpp"

namespace synca::uiart {

    enum Icon {
        IC_HOME, IC_BASIC, IC_SMART, IC_VISUALS, IC_GAMEMODES, IC_ORBS, IC_KEYBINDS, IC_MACRO, IC_EDITOR, IC_SETTINGS, IC_THEMES, IC_GRAPH,
        IC_PATH, IC_TUNING, IC_ASSIST, IC_FLY, IC_FUN, IC_DISPLAY, IC_LANGUAGE, IC_PRESETS, IC_ENGINE, IC_LEVEL, IC_EXPERIMENTAL, IC_CLICKSYNC,
        IC_BANDS, IC_SOCIAL, IC_CHANGELOG, IC_CONFIG, IC_CLOSE, IC_SEARCH, IC_SPARK, IC_INTERFACE, IC_TERMINAL,
        IC_RESCUE, IC_MUSIC, IC_MUSIC_OFF, IC_SOUND, IC_SOUND_OFF, IC_EYE_OFF, IC_STAR, IC_INFO, IC_CHEVRON, IC_PLAY, IC_COUNT
    };

    // white on transparent, `size` pixels square (tinted by the game)
    void paintIcon(art::Canvas& c, int icon);

    // the outline of a rounded box with its glow (w x h points, radius r, s pixels per point, `pad` points around)
    void paintOutline(art::Canvas& c, float w, float h, float r, float s, float pad);

    // a soft slanted band of light (the shine that crosses a button)
    void paintShine(art::Canvas& c);

    // THE LOGO: `text` in the title font's glyphs (rendered by font_gen), leaning forward, filled white -> pink -> violet, a dry-brush
    // texture in the strokes, a light edge and a strong magenta glow
    // crestA: the last letter is Synca's crest (a peaked chevron with small wings and a four-point star on its peak) instead of the font's A
    void paintLogo(art::Canvas& c, fontgen::Result const& font, std::string const& text, bool crestA = false);

    // the swoosh ring around the logo: an open ellipse of light, thin at its ends, bright in the middle
    void paintSwoosh(art::Canvas& c);

    // a cherry twig with leaves and buds (flowers bloom at its ends) and a long thin wave of light
    void paintBranch(art::Canvas& c);
    // THE EMBLEM (v1.66.2): Synca's crest: a peaked A-shaped chevron, a four-point star on its peak, two light wings, a diamond under it
    void paintEmblem(art::Canvas& c);
    // SYNCA'S MARK, remade (v1.66.2): the hexagon with the wave and its dots, in liquid glass with a gradient rim and a glow
    void paintMark(art::Canvas& c);
    void paintLightStreak(art::Canvas& c);
}
