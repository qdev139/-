#pragma once

// WHAT EVERY THEME DOES (v1.0.9): its own page change (a shader of sora_shaders2.hpp / sora_shaders3.hpp) and its own two sounds:
//   synca-pick-<sound>.mp3   when the theme is chosen (a whale for the ocean, a collapsing star for the black hole ...)
//   synca-move-<sound>.mp3   when the page changes
// Both are made by tools/make-theme-sounds.ps1. The table is in the order of STUDIO_THEMES.

#include "synca.hpp"

namespace synca::fx {

    // the page changes; HEX is the hexagon tunnel of the main theme
    enum Wipe { HEX, WAVE, HOLE, SPIRAL, CODE, FIRE, CUBE, GATE, CLOUD, SHARD, PRISM, RAIN, PETAL, BLOOM, INK, GLITCH, FLOW, NEON, FROST, STARS,
        AURORA, BUBBLE, SPARK, HEART, PLAIN, SHUTTER, STAR, LOLLIPOP, WIPE_COUNT };

    struct ThemeFx {
        int wipe;
        float variant;
        float seconds;       // how long the page change takes
        char const* sound;
    };

    inline constexpr ThemeFx THEME_FX[THEME_COUNT] = {
        { HEX, 0.f, 0.52f, "hex" },          // SORA
        { INK, 0.f, 0.80f, "ink" },          // THORFINN
        { NEON, 1.f, 0.72f, "city" },        // NEON TOKYO
        { CLOUD, 0.f, 0.86f, "wind" },       // SKY CASTLE
        { GATE, 0.f, 0.84f, "shrine" },      // MOON SHRINE
        { STARS, 0.f, 0.78f, "starfall" },   // STARFALL HILL
        { BUBBLE, 0.f, 0.84f, "forest" },    // SPIRIT FOREST
        { PETAL, 0.f, 0.86f, "petal" },      // SAKURA PROMISE
        { FROST, 0.f, 0.90f, "snow" },       // FIRST SNOW
        { SPARK, 0.f, 0.84f, "firework" },   // SUMMER FESTIVAL
        { HEART, 0.f, 0.80f, "heart" },      // LOVE LETTER
        { RAIN, 0.f, 0.86f, "rain" },        // RAINY DAY
        { PLAIN, 0.f, 0.56f, "plain" },      // MINIMAL DARK
        { FLOW, 1.f, 0.70f, "night" },       // MIDNIGHT
        { AURORA, 0.f, 0.92f, "aurora" },    // AURORA
        { CUBE, 1.f, 0.74f, "cyber" },       // CYBER
        { NEON, 0.f, 0.72f, "neon" },        // NEON
        { PETAL, 0.f, 0.86f, "petal" },      // SAKURA
        { SHARD, 1.f, 0.80f, "glass" },      // GLASS
        { SPIRAL, 1.f, 0.90f, "space" },     // SPACE
        { BUBBLE, 1.f, 0.88f, "dream" },     // DREAMSCAPE
        { BLOOM, 0.f, 0.84f, "flower" },     // FLORAL
        { BLOOM, 0.f, 0.84f, "flower" },     // FLORAL DAWN
        { BUBBLE, 2.f, 0.82f, "pastel" },    // SOFT PASTEL
        { PLAIN, 1.f, 0.60f, "film" },       // MONOCHROME
        { SHUTTER, 0.f, 0.66f, "camera" },   // MY PICTURE
        { PETAL, 0.f, 0.86f, "petal" },      // SAKURA DREAM
        { SHUTTER, 0.f, 0.66f, "camera" },   // YOUR THEME
        { HOLE, 0.f, 1.02f, "hole" },        // EVENT HORIZON
        { SPIRAL, 0.f, 0.92f, "galaxy" },    // STARWHEEL
        { WAVE, 0.f, 1.00f, "whale" },       // TIDE
        { CODE, 0.f, 0.80f, "code" },        // SOURCE
        { FIRE, 0.f, 0.90f, "fire" },        // INFERNO
        { CUBE, 0.f, 0.80f, "cube" },        // HYPERCUBE
        { GATE, 0.f, 0.94f, "bells" },       // CATHEDRAL
        { CLOUD, 1.f, 0.90f, "choir" },      // HEAVEN
        { SHARD, 0.f, 0.80f, "china" },      // PORCELAIN
        { PRISM, 0.f, 0.80f, "prism" },      // PRISM
        { RAIN, 0.f, 0.86f, "thunder" },     // DOWNPOUR
        { BLOOM, 0.f, 0.88f, "eternity" },   // EVERLASTING ETERNITY
        { INK, 1.f, 0.96f, "memoria" },      // ECHOES OF MEMORIA
        { GLITCH, 0.f, 0.62f, "demon" },     // DEMON SHOT
        { FLOW, 0.f, 0.68f, "flow" },        // AFTERFLOW
        { STAR, 0.f, 0.86f, "metal" },       // NIGHT STAR
        { LOLLIPOP, 0.f, 1.00f, "candy" },   // ALYA
    };

    inline ThemeFx const& of(int theme) { return THEME_FX[theme >= 0 && theme < THEME_COUNT ? theme : 0]; }
    inline ThemeFx const& now() { return of(studio.themeIndex); }
}
