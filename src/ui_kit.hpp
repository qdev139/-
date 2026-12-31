#pragma once

// THE MENU KIT (v1.66.0): the pieces every Synca screen is built from, with their animations made once here and used everywhere.
//  1. MORPH (theme_view: notePress / morphInto / morphBack): a button becomes its panel and goes back into it.
//  2. FLOATING SLIDE + FADE: tab changes (menu.cpp: the old page slides away as a picture, the new one rises in, staggered).
//  3. RIPPLE + LIGHT: pressFx() on a button: it gives, its border lights up, a shine runs over it (and the ring of light from the click).
//  4. GLASS REVEAL: revealBorder(): a panel's outline draws itself round the panel, its glow grows, then settles.
//  5. SAKURA BLOOM: Flower nodes open, sway, close and open again, each in its own time.
//  Plus the animated outlines (outlineLight: a light runs round a panel) and the shine on the selected tab (shineEvery).
// Every effect follows Synca's animation settings (ui_motion.hpp): off, reduced, speed, intensity, each effect on its own.

#include <Geode/Geode.hpp>

namespace synca::kit {

    // a painted icon (ui_art.hpp: Icon), `size` points, tinted
    cocos2d::CCSprite* icon(int which, float size, cocos2d::ccColor3B color);

    // THE LOGO: "SORA" painted with the title font (brush-glow), its swoosh ring, sparkles; `intro` plays the drawing-in animation
    cocos2d::CCNode* logo(float width, bool intro);

    // a sakura flower that blooms by itself (size = its width in points)
    cocos2d::CCNode* flower(float size, float delay, cocos2d::ccColor3B tint);

    // a blossom branch: a cherry twig (anchored at its lower left) that sways, with flowers that open one after another at its ends;
    // flip mirrors it (a branch reaching left)
    cocos2d::CCNode* blossomBranch(float width, float delay, bool flip);

    // a long thin wave of light that breathes and gets a shine now and then (the light along the bottom of the centre)
    cocos2d::CCNode* lightStreak(float width, float height);
// v1.69.0: the illustrated art in the mod's resources (fxart-*.png: flower, branch, petal, streak, emblem, logo), or null when missing
cocos2d::CCTexture2D* fxArt(char const* name);
// petals drifting down across a w x h area (the illustrated petal, tinted by the theme)
cocos2d::CCNode* petalRain(float w, float h, int count);

    // a light running round a rounded box w x h (radius r), added to `parent` with its origin at the box's bottom left
    void outlineLight(cocos2d::CCNode* parent, float w, float h, float r, cocos2d::ccColor3B color, float secondsPerLap, float startAt = 0.f);

    // GLASS REVEAL: the outline of a w x h box (centre at `at` in `parent`) draws itself round, glows, then fades to a soft line
    void revealBorder(cocos2d::CCNode* parent, cocos2d::CCPoint at, float w, float h, float r, float delay, cocos2d::ccColor3B color);

    // RIPPLE + LIGHT: the button's press (call it from the button's own action)
    void pressFx(cocos2d::CCNode* button);

    // a soft shine crossing a w x h node every `period` seconds (the selected tab, primary buttons)
    // (radius < 0: inside a bar with pointed ends)
    void shineEvery(cocos2d::CCNode* node, float w, float h, float radius, float period, float delay);


    // v1.66.2 MORE LIGHT
    // a colour that slowly travels round pink -> violet -> blue -> back (the "hue gradient" of the glows); `t` seconds, `offset` 0..1
    cocos2d::ccColor3B hueCycle(float t, float offset);
    // a glowing border round a w x h box that breathes and changes hue (added to `parent`, centred at `at`)
    void edgeGlow(cocos2d::CCNode* parent, cocos2d::CCPoint at, float w, float h, float r, float phase);
    // LIQUID GLASS: two big soft lights drifting slowly inside a w x h rounded box (its origin at the bottom left of `parent`)
    void liquidSheen(cocos2d::CCNode* parent, float w, float h, float r);
    // a corner of light: two curved light streaks, sparkles twinkling on them and a glowing flower (the reference's glow corners)
    cocos2d::CCNode* glowCorner(float size, bool flip, float delay);
    // a few flowers together (one bigger, two small), each with its own shadow and glow
    cocos2d::CCNode* flowerCluster(float size, float delay);
    // a glint: a soft glow that breathes and two sparkles that twinkle (corners, edges), added to parent at a point
    void glint(cocos2d::CCNode* parent, cocos2d::CCPoint at, float size);
    // a HUE GLAZE over a w x h rounded box (origin at its bottom left in parent): a gradient that slides through the hues, added light
    void hueGlaze(cocos2d::CCNode* parent, float w, float h, float r, GLubyte alpha, int z = 3);
    // the number fields' colour: a bright colour of the theme
    cocos2d::ccColor3B numberColor();

    // v1.79.0 SAKURA GLASS (docs/design/redesign-ref.jpg)
    enum { CORNER_TL = 1, CORNER_TR = 2, CORNER_BL = 4, CORNER_BR = 8 };
    // a cherry-blossom spray (fxart-sakura-corner.png: twigs along both edges, flowers on them) on the chosen corners of a w x h box whose
    // origin is the bottom left of `parent`; `size` = the art's width in points; it sways round the corner, a star twinkles on it
    void sakuraCorners(cocos2d::CCNode* parent, float w, float h, float size, int mask, float delay = 0.f, int z = 40);
    // a four-point star (fxart-sparkle-star.png) that twinkles at a point of parent
    void sparkleStar(cocos2d::CCNode* parent, cocos2d::CCPoint at, float size, float delay = 0.f, int z = 40);
    // the white glossy disc with the pink play sign (the MACRO pill), `size` points wide; null when the art is missing
    cocos2d::CCSprite* playDisc(float size);
    // any fxart-*.png as a sprite `width` points wide (null when missing)
    cocos2d::CCSprite* artSprite(char const* name, float width);

    // v1.80.0 the kit's hand-drawn neon outline (round, cut and broken corners, overshooting strokes, stars) round a w x h box whose origin is
    // the bottom left of parent; variant 0..3 mirrors it
    // v1.81.0: out > 0 stands the line a little outside the box, < 0 inside it; echo adds a fainter second line on the other side (mirrored)
    cocos2d::CCNode* kitFrame(cocos2d::CCNode* parent, float w, float h, int variant = 0, int z = 45, float out = 0.f, bool echo = false);

    // the title font's file (empty if none)
    std::filesystem::path titleFontFile();
}
