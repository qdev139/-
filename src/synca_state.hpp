#pragma once

enum StudioMode { SM_CUBE = 0, SM_SHIP, SM_BALL, SM_UFO, SM_WAVE, SM_ROBOT, SM_SPIDER, SM_SWING, SM_COUNT };

constexpr int PROGRESS_BANDS = 10;   // the most stage bands (studio.bandCount = how many there are)

constexpr int ORB_MAX_TICKS = 240;   // v1.0.12: how long a press may wait for an orb, one second (was 120)

enum StudioOrb { SO_YELLOW = 0, SO_PINK, SO_BLUE, SO_RED, SO_BLACK, SO_GREEN, SO_SPIDER, SO_DASH_GREEN, SO_DASH_PINK, SO_COUNT };

struct StudioOrbInfo {
    char const* key;
    char const* name;
    char const* sprite;
    GameObjectType type;
};

constexpr StudioOrbInfo STUDIO_ORBS[SO_COUNT] = {
    { "orb-ticks-yellow", "Yellow", "orb-yellow.png", GameObjectType::YellowJumpRing },
    { "orb-ticks-pink", "Pink", "orb-pink.png", GameObjectType::PinkJumpRing },
    { "orb-ticks-blue", "Blue", "orb-blue.png", GameObjectType::GravityRing },
    { "orb-ticks-red", "Red", "orb-red.png", GameObjectType::RedJumpRing },
    { "orb-ticks-black", "Black", "orb-black.png", GameObjectType::DropRing },
    { "orb-ticks-green", "Green", "orb-green.png", GameObjectType::GreenRing },
    { "orb-ticks-spider", "Spider", "orb-spider.png", GameObjectType::SpiderOrb },
    { "orb-ticks-dash-green", "Green dash", "orb-dash-green.png", GameObjectType::DashRing },
    { "orb-ticks-dash-pink", "Pink dash", "orb-dash-pink.png", GameObjectType::GravityDashRing },
};

struct StudioModeInfo {
    char const* key;
    char const* name;
    int fallback;
    int maxTicks;
};

constexpr StudioModeInfo STUDIO_MODES[SM_COUNT] = {
    { "delay-cube", "Cube", 24, 120 },
    { "delay-ship", "Ship", 4, 120 },
    { "delay-ball", "Ball", 24, 120 },
    { "delay-ufo", "UFO", 16, 120 },
    { "delay-wave", "Wave", 12, 120 },
    { "delay-robot", "Robot", 24, 120 },
    { "delay-spider", "Spider", 16, 120 },
    { "delay-swing", "Swing", 16, 120 },
};

constexpr int FUN_COUNT = 21;
constexpr char const* FUN_NAMES[FUN_COUNT] = {
    "Buffer stage in use", "Assist delay (last click)", "Saves: attempt / level", "Save rate (% of clicks)", "Average earliness",
    "Where the last saves were", "Click evenness meter", "Mode and speed now", "Next busy part", "Hardest spot",
    "Last 5 deaths", "Average death %", "Prediction time + why no save",
    "Click sound", "New best flash", "Spot cleared flash", "Buffered-click flash",
    "Recap after a death", "Rainbow info text", "Zen mode (hide the HUD)",
    "Too early / too late after a death"
};

// (the gamemodes' names in the saved settings of the spam assist)
constexpr char const* SPAM_MODE_KEYS[SM_COUNT] = { "cube", "ship", "ball", "ufo", "wave", "robot", "spider", "swing" };

// THE SPAM ASSIST (v1.0.15), one gamemode: how much it helps (0 off, 1 Safe, 2 Aggressive, 3 Full), from how many clicks a second on, the longest a
// click may wait (ticks at 240; 0 = the buffer's own window) and the clicks a second Full flies with (the wave)
struct SpamMode {
    int level = 2;
    int start = 10;
    int wait = 0;
    int cps = 15;
};

struct Studio {
    SpamMode spam[SM_COUNT];
    bool spamOrbs = true;

    float terminalScale = 1.f;
    bool longBypass = true;
    bool stageBypass = false;
    bool perMode = false;
    int modeTicks[SM_COUNT] = { 24, 4, 24, 16, 12, 24, 16, 16 };
    bool modeP2[SM_COUNT] = { true, true, true, true, true, true, true, true };   // v1.84.3: buffer Player 2 in this gamemode

    bool altOn = false;   // the spam assist's switch

    int fxLevel = 1;
    bool nextModeHud = false;
    bool autoTagHidden = false;
    bool autoTagCompact = false;
    int autoTagOpacity = 60;
    bool fun[FUN_COUNT] = {};
    bool funAny = false;
    bool moversAuto = true;
    bool modesLinked = false;
    bool shipGuard = false;
    int shipGuardFrom = 0;
    int shipGuardTo = 100;
    bool routeAssist = true;
    bool sfOn = false;
    int sfStrength = 100;
    int sfDead = 1;
    // v1.0.11, the ship: clicks a second, the line up or down in the gap, how far ahead it looks, how far off the line is fine, how wide a gap is tight
    int sfCps = 13;
    int sfHeight = 0;
    int sfLook = 100;
    int sfDrift = 1;
    int sfRoom = 120;

    int clickBias = 0;
    int orbMargin = 1;
    bool orbConfOn = true;
    int swingLook = 48;
    bool adaptiveOn = false;
    int adaptiveMax = 12;
    bool centerSaves = true;
    bool frontierOn = false;
    int frontierTicks = 8;
    bool p2Buffer = true;
    bool perfGuardOn = false;
    int perfGuardMs = 20;
    int themeIndex = 0;
    int hudOff[6] = { 0, 0, 0, 0, 0, 0 };
    bool progressStageBands = false;

    int bandCount = 2;
    int bandStart[PROGRESS_BANDS] = { 30, 60 };
    int bandEnd[PROGRESS_BANDS] = { 60, 80 };
    int bandStage[PROGRESS_BANDS] = { 3, 6 };
    int progressBaseStage = 6;

    int orbTicks[SO_COUNT] = {};
    bool orbTicksLinked = false;

    // 0 = wave, 1 = robot, 2 = dash: ticks a release of yours may be held back (0 = the mode's own delay)
    int releaseTicks[3] = { 0, 24, 0 };

    // Random window: a row with this on uses, for every click, a window picked between its "from" value and its normal value
    // (the normal value becomes the top of the range). The pick is made once per click (studioRollWindows), so every ghost run
    // of that click uses the same number. *Rolled holds the number the engine uses; it equals the normal value when random is off.
    bool modeRand[SM_COUNT] = {};
    int modeMin[SM_COUNT] = {};
    int modeRolled[SM_COUNT] = { 24, 4, 24, 16, 12, 24, 16, 16 };
    bool orbRand[SO_COUNT] = {};
    int orbMin[SO_COUNT] = {};
    int orbRolled[SO_COUNT] = {};
    bool relRand[3] = {};
    int relMin[3] = {};
    int relRolled[3] = { 0, 24, 0 };

    int resumeStage = 6;
};

inline Studio studio;

inline uint32_t studioRandom() {
    static uint32_t state = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

// a window between low and high (both included); never 0 when high is above 0, so a random roll can't switch a row off
inline int studioRollBetween(bool random, int low, int high) {
    if (!random || high <= 1) return high;
    low = std::clamp(low, 1, high);
    if (low >= high) return high;
    return low + static_cast<int>(studioRandom() % static_cast<uint32_t>(high - low + 1));
}

inline void studioRollWindows() {
    for (int i = 0; i < SM_COUNT; ++i) studio.modeRolled[i] = studioRollBetween(studio.modeRand[i], studio.modeMin[i], studio.modeTicks[i]);
    for (int i = 0; i < SO_COUNT; ++i) studio.orbRolled[i] = studioRollBetween(studio.orbRand[i], studio.orbMin[i], studio.orbTicks[i]);
    for (int i = 0; i < 3; ++i) studio.relRolled[i] = studioRollBetween(studio.relRand[i], studio.relMin[i], studio.releaseTicks[i]);
}

// group 0 = gamemodes, 1 = orbs, 2 = release; the numbers a row shows and the saved keys behind them
inline int studioGroupCount(int group) { return group == 0 ? SM_COUNT : (group == 1 ? SO_COUNT : 3); }
inline int studioGroupHigh(int group, int index) {
    return group == 0 ? studio.modeTicks[index] : (group == 1 ? studio.orbTicks[index] : studio.releaseTicks[index]);
}
inline int studioGroupLow(int group, int index) {
    return group == 0 ? studio.modeMin[index] : (group == 1 ? studio.orbMin[index] : studio.relMin[index]);
}
inline bool studioGroupRandom(int group, int index) {
    return group == 0 ? studio.modeRand[index] : (group == 1 ? studio.orbRand[index] : studio.relRand[index]);
}
inline char const* studioRandomMaskKey(int group) {
    return group == 0 ? "studio-rnd-modes" : (group == 1 ? "studio-rnd-orbs" : "studio-rnd-rel");
}
inline std::string studioRandomMinKey(int group, int index) {
    return fmt::format("studio-min-{}{}", group == 0 ? 'm' : (group == 1 ? 'o' : 'r'), index);
}

inline int studioModeOf(PlayerObject* player) {
    if (player->m_isDart) {
        return SM_WAVE;
    }
    if (player->m_isShip) {
        return SM_SHIP;
    }
    if (player->m_isBird) {
        return SM_UFO;
    }
    if (player->m_isSwing) {
        return SM_SWING;
    }
    if (player->m_isBall) {
        return SM_BALL;
    }
    if (player->m_isRobot) {
        return SM_ROBOT;
    }
    if (player->m_isSpider) {
        return SM_SPIDER;
    }
    return SM_CUBE;
}

inline int studioModeFor(PlayerObject* p1, PlayerObject* p2) {
    int first = studioModeOf(p1);
    int second = p2 ? studioModeOf(p2) : SM_CUBE;
    constexpr int ORDER[] = { SM_WAVE, SM_SHIP, SM_UFO, SM_SWING, SM_BALL, SM_ROBOT, SM_SPIDER };
    for (int mode : ORDER) {
        if (first == mode || second == mode) {
            return mode;
        }
    }
    return SM_CUBE;
}

inline int studioMaxTicks(PlayerObject* p1, PlayerObject* p2) {
    int mode = studioModeFor(p1, p2);
    return std::clamp(studio.modeRolled[mode], 0, STUDIO_MODES[mode].maxTicks);
}

inline int ticksForPlayer(PlayerObject* player) {
    if (!player) return 0;
    if (studio.perMode) {
        int mode = studioModeOf(player);
        return std::clamp(studio.modeRolled[mode], 0, STUDIO_MODES[mode].maxTicks);
    }
    if (player->m_isDart) return buf.ticksWave;
    if (player->m_isShip) return std::clamp(buf.shipMaxDelay, 0, 16);
    return buf.ticksAll;
}

inline int combinedTicks(PlayerObject* p1, PlayerObject* p2) {
    int a = ticksForPlayer(p1);
    if (!p2) return a;
    // v1.84.3: P2 buffer off for Player 2's gamemode: Player 2 does not count toward the window
    if (!studio.modeP2[studioModeOf(p2)]) return a;
    int b = ticksForPlayer(p2);
    if (a <= 0) return b;
    if (b <= 0) return a;
    return std::min(a, b);
}

inline int studioOrbDelay(GameObjectType type) {
    for (int i = 0; i < SO_COUNT; ++i) {
        if (STUDIO_ORBS[i].type == type) {
            return std::clamp(studio.orbRolled[i], 0, ORB_MAX_TICKS);
        }
    }
    // -1: an orb without a row of its own on the Orbs page
    return -1;
}

// v1.0.12: how long a press may wait for this orb (ticks at 240); 0 = no window of its own, the shared one counts
inline int studioOrbWait(GameObjectType type) { return std::max(0, studioOrbDelay(type)); }
inline int studioOrbWaitMost() {
    int most = 0;
    for (int ticks : studio.orbRolled) most = std::max(most, ticks);
    return std::clamp(most, 0, ORB_MAX_TICKS);
}

struct StudioTheme {
    char const* name;
    float hueShift;
    float saturation;
    // INK (v2.0.0): a black-and-white manga page. 1 = colours as they are; above 1 the dark parts go darker and the light parts whiter
    float contrast = 1.f;
    float lift = 0.f;
    // a picture behind the whole menu (a sprite of the mod), or none
    char const* backdrop = nullptr;
    // v1.64.0: the painted scene behind the menu (art::Scene, theme_art.hpp; -1 none), the group in the gallery, how much the scene is dimmed
    // under the menu (light scenes more, so the text stays readable), a one-line blurb, and the id it is saved by
    int scene = -1;
    int category = 0;   // 0 SORA, 1 anime, 2 romance, 3 scenery, 4 your picture
    float veil = 0.35f;
    char const* blurb = "";
    char const* id = "";
    int live = -1;   // the hexagon redesign: the moving 3D background (synca::live::Scene, sora_scene.hpp), -1 = none
    char const* video = nullptr;   // v1.0.9: a silent looping video of the mod's resources (Windows; `backdrop` elsewhere)
    char const* song = nullptr;    // the theme's own music in the menu, instead of the two menu tracks
    float clip = 0.f;              // `video` belongs to `song`: both start again after this many seconds, and the picture keeps in step
};

// v1.64.0: the plain recolours (OCEAN, EMERALD, SUNSET ...) are gone; every theme is a painted scene with its own moving layer. Saved by id.
constexpr int THEME_COUNT = 45;
constexpr int THEME_LOCAL = 27;   // v1.67.0: one of YOUR THEMES (the themes folder): which one is saved as theme-local-id
constexpr int THEME_PICTURE = 25;   // MY PICTURE: the user's own image
constexpr StudioTheme STUDIO_THEMES[THEME_COUNT] = {
    // the main theme: 3D hexagon rings, magenta fading to purple (the painted scene stands in when the graphics card cannot draw it)
    { "HEXAGON", 0.f, 1.f, 1.f, 0.f, nullptr, 0, 0, 0.10f, "Turning 3D hexagons, magenta to purple.", "synca", 0 },
    { "THORFINN", 0.f, 0.f, 1.7f, 0.f, "synca-manga-bg.png", -1, 0, 0.f, "A manga page in black ink.", "thorfinn" },
    { "NEON TOKYO", 0.f, 1.12f, 1.f, 0.f, nullptr, 1, 1, 0.30f, "Night towers, neon signs, a pink moon.", "neon-tokyo" },
    { "SKY CASTLE", -110.f, 0.9f, 1.f, 0.f, nullptr, 2, 1, 0.55f, "A castle floating over the clouds.", "sky-castle" },
    { "MOON SHRINE", -85.f, 0.8f, 1.f, 0.f, nullptr, 3, 1, 0.30f, "A red gate under a full moon.", "moon-shrine" },
    { "STARFALL HILL", -62.f, 0.95f, 1.f, 0.f, nullptr, 4, 1, 0.25f, "Shooting stars over a lone tree.", "starfall" },
    { "SPIRIT FOREST", -155.f, 0.85f, 1.f, 0.f, nullptr, 5, 1, 0.25f, "Glowing spirits in a deep forest.", "spirit-forest" },
    { "SAKURA PROMISE", 8.f, 0.62f, 1.f, 0.02f, nullptr, 6, 2, 0.58f, "Cherry trees over a path at dawn.", "sakura-promise" },
    { "FIRST SNOW", -115.f, 0.45f, 1.f, 0.02f, nullptr, 7, 2, 0.45f, "Snow falling around a warm lamp.", "first-snow" },
    { "SUMMER FESTIVAL", 62.f, 1.f, 1.f, 0.f, nullptr, 8, 2, 0.30f, "Fireworks and lantern rows.", "festival" },
    { "LOVE LETTER", 22.f, 0.85f, 1.f, 0.f, nullptr, 9, 2, 0.58f, "Floating hearts and a sealed letter.", "love-letter" },
    { "RAINY DAY", -105.f, 0.4f, 1.f, 0.f, nullptr, 10, 2, 0.30f, "Rain on the window of a quiet city.", "rainy-day" },
    { "MINIMAL DARK", 0.f, 0.08f, 1.f, 0.f, nullptr, 11, 3, 0.10f, "Graphite, a dot grid, nothing else.", "minimal" },
    { "MIDNIGHT", -95.f, 0.85f, 1.f, 0.f, nullptr, 12, 3, 0.25f, "Deep blue sky, stars and a moon.", "midnight" },
    { "AURORA", -160.f, 0.9f, 1.f, 0.f, nullptr, 13, 3, 0.25f, "Northern lights over a still lake.", "aurora" },
    { "CYBER", -135.f, 1.1f, 1.f, 0.f, nullptr, 14, 3, 0.25f, "A striped sun over a neon grid.", "cyber" },
    { "NEON", -35.f, 1.15f, 1.f, 0.f, nullptr, 15, 3, 0.15f, "Glowing neon tubes in the dark.", "neon" },
    { "SAKURA", 12.f, 0.72f, 1.f, 0.f, nullptr, 16, 3, 0.25f, "Night blossoms in front of the moon.", "sakura" },
    { "GLASS", -70.f, 0.7f, 1.f, 0.f, nullptr, 17, 3, 0.25f, "Frosted panes over soft colour.", "glass" },
    { "SPACE", -30.f, 0.9f, 1.f, 0.f, nullptr, 18, 3, 0.20f, "Nebulae and a ringed planet.", "space" },
    { "DREAMSCAPE", -40.f, 0.55f, 1.f, 0.02f, nullptr, 19, 3, 0.55f, "Lavender clouds and a crescent.", "dream" },
    { "FLORAL", 15.f, 0.85f, 1.f, 0.f, nullptr, 20, 3, 0.20f, "Glowing lotus flowers drifting slowly.", "floral" },
    { "FLORAL DAWN", 25.f, 0.7f, 1.f, 0.02f, nullptr, 21, 3, 0.55f, "The lotus garden in morning pink.", "floral-dawn" },
    { "SOFT PASTEL", -20.f, 0.45f, 1.f, 0.04f, nullptr, 22, 3, 0.55f, "Soft blurred candy colours.", "pastel" },
    { "MONOCHROME", 0.f, 0.f, 1.25f, 0.f, nullptr, 23, 3, 0.20f, "Elegant black and white print.", "mono" },
    { "MY PICTURE", 0.f, 1.f, 1.f, 0.f, nullptr, -1, 4, 0.35f, "Your own image behind the menu.", "picture" },
    // v1.66.0: the menu's own scene (the default)
    { "SAKURA DREAM", 6.f, 1.05f, 1.f, 0.f, "synca-sakura-bg.jpg", 24, 0, 0.16f, "Moonlit cherry blossoms over a pagoda.", "sakura-dream" },
    { "YOUR THEME", 0.f, 1.f, 1.f, 0.f, nullptr, -1, 5, 0.25f, "A theme from your themes folder.", "local" },
    // the hexagon redesign: live 3D scenes (sora_shaders.hpp). New ones go at the end: the numbers above are used in the code
    { "EVENT HORIZON", 62.f, 0.95f, 1.f, 0.f, nullptr, 18, 0, 0.10f, "A black hole swallowing its light.", "event-horizon", 1 },
    { "STARWHEEL", -58.f, 0.9f, 1.f, 0.f, nullptr, 18, 0, 0.10f, "A spiral galaxy turning slowly.", "starwheel", 2 },
    { "TIDE", -108.f, 0.8f, 1.f, 0.f, nullptr, 12, 0, 0.12f, "A moonlit ocean, wave after wave.", "tide", 3 },
    { "SOURCE", -174.f, 0.95f, 1.f, 0.f, nullptr, 14, 0, 0.12f, "Falling lines of glowing code.", "source", 4 },
    { "INFERNO", 50.f, 1.05f, 1.f, 0.f, nullptr, 14, 0, 0.12f, "Fire, embers and rising heat.", "inferno", 5 },
    { "HYPERCUBE", -132.f, 0.95f, 1.f, 0.f, nullptr, 14, 0, 0.12f, "A cube turning in four dimensions.", "hypercube", 6 },
    { "CATHEDRAL", 66.f, 0.65f, 1.f, 0.f, nullptr, 3, 0, 0.12f, "Endless arches in warm light.", "cathedral", 7 },
    { "HEAVEN", 76.f, 0.5f, 1.f, 0.02f, nullptr, 2, 0, 0.34f, "Golden rings above the clouds.", "heaven", 8 },
    { "PORCELAIN", -112.f, 0.55f, 1.f, 0.01f, nullptr, 20, 0, 0.28f, "Blue painted flowers and gold.", "porcelain", 9 },
    { "PRISM", 0.f, 0.85f, 1.f, 0.f, nullptr, 17, 0, 0.12f, "Light split by turning glass.", "prism", 10 },
    { "DOWNPOUR", 10.f, 1.05f, 1.f, 0.f, nullptr, 1, 0, 0.12f, "Neon city lights through the rain.", "downpour", 11 },
    // v1.0.9: the owner's three songs, AFTERFLOW and NIGHT STAR (what they do and how they sound: theme_fx.hpp)
    { "EVERLASTING ETERNITY", -108.f, 0.72f, 1.f, 0.f, "synca-eternity-bg.jpg", -1, 0, 0.56f, "Flowers in the wind, petals in the light.", "eternity", 12, nullptr, "synca-song-eternity.mp3" },
    { "ECHOES OF MEMORIA", -60.f, 0.10f, 1.f, 0.f, "synca-memoria-bg.jpg", -1, 0, 0.24f, "White ink turning round a black moon.", "memoria", 13, nullptr, "synca-song-memoria.mp3" },
    { "DEMON SHOT", 22.f, 1.12f, 1.f, 0.f, "synca-demon-bg.jpg", -1, 0, 0.30f, "Red club lights, print and noise.", "demon-shot", -1, "synca-demon-loop.mp4", "synca-song-demon.mp3" },
    { "AFTERFLOW", -62.f, 0.82f, 1.f, 0.f, nullptr, 11, 0, 0.06f, "Near black, slow violet ribbons.", "afterflow", 14, nullptr, "synca-song-afterflow.mp3" },
    { "NIGHT STAR", -48.f, 0.28f, 1.f, 0.f, nullptr, 18, 0, 0.12f, "A heavy metal star before a cold light.", "night-star", 15, nullptr, "synca-song-nightstar.mp3" },
    // v1.0.40: after a video of the owner
    { "ALYA", 14.f, 0.86f, 1.f, 0.f, "synca-alya-bg.jpg", -1, 1, 0.52f, "Lollipops, little hearts and a big chu.", "alya", -1, "synca-alya.mp4", "synca-song-alya.mp3", 89.6f },
};

inline int themeIndexById(std::string const& id) {
    for (int i = 0; i < THEME_COUNT; ++i) {
        if (id == STUDIO_THEMES[i].id) return i;
    }
    return -1;
}

// the themes of v1.53..v1.63 (saved as a number) on their closest new theme
inline int themeFromOldIndex(int old) {
    static constexpr int MAP[12] = { 0, 13, 14, 9, 13, 24, 24, 2, 6, 17, 12, 1 };
    return old >= 0 && old < 12 ? MAP[old] : 0;
}

// v1.64.0 ACCENT: shifts every theme's colours around the colour wheel (degrees) and makes them stronger or paler (1 = as the theme is)
inline float g_accentHue = 0.f;
inline float g_accentSat = 1.f;
inline ccColor3B themeColor(ccColor3B c) {
    int index = studio.themeIndex;
    if (index < 0 || index >= THEME_COUNT) index = 0;
    float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
    float maxV = std::max(r, std::max(g, b));
    float minV = std::min(r, std::min(g, b));
    float delta = maxV - minV;
    float h = 0.f;
    if (delta > 1e-5f) {
        if (maxV == r) h = std::fmod((g - b) / delta, 6.f);
        else if (maxV == g) h = (b - r) / delta + 2.f;
        else h = (r - g) / delta + 4.f;
        h *= 60.f;
        if (h < 0.f) h += 360.f;
    }
    float s = maxV > 1e-5f ? delta / maxV : 0.f;
    float v = maxV;
    if (STUDIO_THEMES[index].contrast != 1.f) {
        // ink: the brightness of the colour (not its strongest channel) is pushed away from the middle, so a dark plum panel becomes near
        // black and a pink label near white, like ink on paper
        float luma = 0.30f * r + 0.59f * g + 0.11f * b;
        v = std::clamp((luma - 0.5f) * STUDIO_THEMES[index].contrast + 0.5f + STUDIO_THEMES[index].lift, 0.f, 1.f);
    }
    if (s > 0.12f && h >= 200.f && h <= 335.f) {
        h = 300.f + (h - 200.f) * (35.f / 135.f);
        s = std::min(1.f, s * 1.06f);
    }
    float localShift = 0.f, localSat = 1.f;
    if (index == THEME_LOCAL) {   // the menu's pink (about 320) turned to the picture's colour
        localShift = ::synca::lt::g_localHue - 320.f;
        localSat = ::synca::lt::g_localSat;
    }
    h = std::fmod(h + STUDIO_THEMES[index].hueShift + g_accentHue + localShift + 720.f, 360.f);
    s = std::clamp(s * STUDIO_THEMES[index].saturation * g_accentSat * localSat, 0.f, 1.f);
    float chroma = v * s;
    float x = chroma * (1.f - std::abs(std::fmod(h / 60.f, 2.f) - 1.f));
    float m = v - chroma;
    float rr = 0.f, gg = 0.f, bb = 0.f;
    int sector = static_cast<int>(h / 60.f) % 6;
    switch (sector) {
        case 0: rr = chroma; gg = x; break;
        case 1: rr = x; gg = chroma; break;
        case 2: gg = chroma; bb = x; break;
        case 3: gg = x; bb = chroma; break;
        case 4: rr = x; bb = chroma; break;
        default: rr = chroma; bb = x; break;
    }
    auto out = [&](float f) { return static_cast<GLubyte>(std::clamp((f + m) * 255.f + 0.5f, 0.f, 255.f)); };
    return { out(rr), out(gg), out(bb) };
}

inline ccColor4B themeColor4(ccColor4B c) {
    auto t = themeColor({ c.r, c.g, c.b });
    return { t.r, t.g, t.b, c.a };
}

namespace spam { void load(); }   // (engine_spam.cpp)

inline void studioReadSettings() {
    auto* mod = Mod::get();
    spam::load();
    for (int i = 0; i < SM_COUNT; ++i) {
        auto const& info = STUDIO_MODES[i];
        studio.modeTicks[i] = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>(info.key)), 0, info.maxTicks);
    }
    {
        int mask = static_cast<int>(mod->getSavedValue<int64_t>("studio-p2-modes", 0xFF));
        for (int i = 0; i < SM_COUNT; ++i) studio.modeP2[i] = (mask >> i) & 1;
    }
    studio.altOn = mod->getSavedValue<bool>("studio-alt-enabled", false);
#ifdef GEODE_IS_MOBILE
    studio.routeAssist = mod->getSavedValue<bool>("studio-route-assist", false);
#else
    studio.routeAssist = mod->getSavedValue<bool>("studio-route-assist", true);
#endif
    studio.fxLevel = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-fx-level", 1)), 0, 2);
    studio.nextModeHud = mod->getSavedValue<bool>("studio-next-mode", false);
    studio.autoTagHidden = mod->getSavedValue<bool>("studio-auto-tag-hidden", false);
    studio.autoTagCompact = mod->getSavedValue<bool>("studio-auto-tag-compact", false);
    studio.autoTagOpacity = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-auto-tag-opacity", 60)), 25, 100);
    studio.funAny = false;
    for (int i = 0; i < FUN_COUNT; ++i) {
        studio.fun[i] = mod->getSavedValue<bool>(fmt::format("studio-fun2-{}", i), false);
        studio.funAny = studio.funAny || studio.fun[i];
    }
#ifdef GEODE_IS_MOBILE
    for (int i = 0; i < FUN_COUNT; ++i) studio.fun[i] = false;
    studio.funAny = false;
#endif
    studio.moversAuto = mod->getSavedValue<bool>("studio-movers-auto", true);
    studio.modesLinked = mod->getSavedValue<bool>("studio-modes-linked", false);
    studio.shipGuard = mod->getSavedValue<bool>("studio-ship-guard", false);
    studio.shipGuardFrom = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-ship-guard-from", 0)), 0, 99);
    studio.shipGuardTo = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-ship-guard-to", 100)), 1, 100);
    studio.sfOn = mod->getSavedValue<bool>("studio-sf-enabled", false);
    studio.sfStrength = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-strength", 100)), 10, 100);
    studio.sfDead = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-dead", 1)), 0, 6);
    studio.sfCps = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-cps", 13)), 6, 20);
    studio.sfHeight = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-height", 0)), -60, 60);
    studio.sfLook = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-look", 100)), 48, 120);
    studio.sfDrift = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-drift", 1)), 0, 12);
    studio.sfRoom = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-sf-room", 120)), 40, 300);
    studio.clickBias = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-click-bias", 0)), -8, 8);
    studio.orbMargin = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-orb-margin", 1)), 0, 4);
    studio.orbConfOn = mod->getSavedValue<bool>("studio-orb-conf", true);
    studio.swingLook = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-swing-look", 48)), 16, 96);
    studio.adaptiveOn = mod->getSavedValue<bool>("studio-adaptive", false);
    studio.adaptiveMax = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-adaptive-max", 12)), 2, 32);
    studio.frontierOn = mod->getSavedValue<bool>("studio-frontier", false);
    studio.stageBypass = mod->getSavedValue<bool>("studio-stage-bypass", false);
    studio.terminalScale = std::clamp(static_cast<float>(mod->getSavedValue<double>("studio-terminal-scale", 1.0)), 0.6f, 1.8f);
    studio.longBypass = mod->getSavedValue<bool>("studio-long-bypass", true);
    studio.centerSaves = mod->getSavedValue<bool>("studio-center-saves", true);
    studio.frontierTicks = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-frontier-ticks", 8)), 2, 32);
    studio.p2Buffer = mod->getSavedValue<bool>("studio-p2-buffer", true);
    studio.perfGuardOn = mod->getSavedValue<bool>("studio-perf-guard", false);
    studio.perfGuardMs = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-perf-guard-ms", 20)), 8, 60);
    {
        // v1.64.0: saved by id; an older save (a number) is moved to its closest new theme
        int byId = themeIndexById(mod->getSavedValue<std::string>("studio-theme-id", "synca"));
        // v1.66.0: the new menu opens once in its own scene (any theme can be picked again after)
        // the hexagon redesign: the same once more, in the 3D hexagons
        if (!mod->getSavedValue<bool>("theme-hex-default", false)) {
            mod->setSavedValue("theme-hex-default", true);
            mod->setSavedValue("theme-166-default", true);
            byId = themeIndexById("synca");
            mod->setSavedValue("studio-theme-id", std::string("synca"));
        }
        studio.themeIndex = byId >= 0 ? byId : themeFromOldIndex(static_cast<int>(mod->getSavedValue<int64_t>("studio-theme", 0)));
        g_accentHue = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-accent-hue", 0.0)), -180.f, 180.f);
        g_accentSat = std::clamp(static_cast<float>(mod->getSavedValue<double>("theme-accent-sat", 1.0)), 0.f, 1.6f);
    }
    {
        static constexpr char const* HUD_KEYS[6] = { "studio-hud-wm-x", "studio-hud-wm-y", "studio-hud-panel-x",
            "studio-hud-panel-y", "studio-hud-dot-x", "studio-hud-dot-y" };
        // v1.0.9: the terminal is measured from the top right corner now (before: the top left): it starts there once
        if (!mod->getSavedValue<bool>("hud-panel-from-right", false)) {
            mod->setSavedValue("hud-panel-from-right", true);
            mod->setSavedValue<int64_t>("studio-hud-panel-x", 0);
            mod->setSavedValue<int64_t>("studio-hud-panel-y", 0);
        }
        for (int i = 0; i < 6; ++i) {
            studio.hudOff[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(HUD_KEYS[i], 0)), -900, 900);
        }
    }
    studio.progressStageBands = mod->getSavedValue<bool>("studio-progress-stage-bands", false);
    {

        static constexpr char const* LEGACY_START[2] = { "studio-progress-stage4-start", "studio-progress-stage7-start" };
        static constexpr char const* LEGACY_END[2] = { "studio-progress-stage4-end", "studio-progress-stage7-end" };
        static constexpr int DEFAULT_START[PROGRESS_BANDS] = { 30, 60 };
        static constexpr int DEFAULT_END[PROGRESS_BANDS] = { 60, 80 };
        static constexpr int DEFAULT_STAGE[PROGRESS_BANDS] = { 3, 6 };
        for (int i = 0; i < PROGRESS_BANDS; ++i) {
            int startFallback = i < 2 ? static_cast<int>(mod->getSavedValue<int64_t>(LEGACY_START[i], DEFAULT_START[i])) : DEFAULT_START[i];
            int endFallback = i < 2 ? static_cast<int>(mod->getSavedValue<int64_t>(LEGACY_END[i], DEFAULT_END[i])) : DEFAULT_END[i];
            studio.bandStart[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(fmt::format("studio-band{}-start", i + 1), startFallback)), 0, 99);
            studio.bandEnd[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(fmt::format("studio-band{}-end", i + 1), endFallback)), 0, 100);
            studio.bandStage[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(fmt::format("studio-band{}-stage", i + 1), DEFAULT_STAGE[i])), 0, STAGE_COUNT - 1);
        }
        // how many there are. A save (or a setup code) from before the bands could be added: the ones of the first four that were in use. The bands
        // behind the last one are empty, whatever an old save says about them
        if (!mod->hasSavedValue("studio-bands-shown")) {
            int used = 1;
            for (int i = 0; i < 4; ++i) if (studio.bandStart[i] < studio.bandEnd[i]) used = i + 1;
            mod->setSavedValue<int64_t>("studio-bands-shown", used);
        }
        studio.bandCount = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-bands-shown", 2)), 1, PROGRESS_BANDS);
        for (int i = studio.bandCount; i < PROGRESS_BANDS; ++i) studio.bandStart[i] = studio.bandEnd[i] = 0;
    }
    studio.progressBaseStage = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("studio-progress-base-stage", buf.stage)), 0, STAGE_COUNT - 1);
    for (int i = 0; i < SO_COUNT; ++i) {
        studio.orbTicks[i] = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>(STUDIO_ORBS[i].key)), 0, ORB_MAX_TICKS);
    }
    studio.orbTicksLinked = mod->getSettingValue<bool>("orb-ticks-linked");
    studio.releaseTicks[0] = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("wave-release-window")), 0, 64);
    studio.releaseTicks[1] = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("robot-release-window")), 0, 64);
    studio.releaseTicks[2] = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("dash-release-window")), 0, 64);
    for (int group = 0; group < 3; ++group) {
        int64_t mask = mod->getSavedValue<int64_t>(studioRandomMaskKey(group), 0);
        for (int i = 0; i < studioGroupCount(group); ++i) {
            int high = studioGroupHigh(group, i);
            int64_t saved = mod->getSavedValue<int64_t>(studioRandomMinKey(group, i), INT64_MIN);
            int low = saved == INT64_MIN ? high / 2 : static_cast<int>(std::clamp<int64_t>(saved, 0, 1000));
            low = high <= 0 ? 0 : std::clamp(low, 1, high);
            bool random = ((mask >> i) & 1) != 0;
            if (group == 0) { studio.modeRand[i] = random; studio.modeMin[i] = low; }
            else if (group == 1) { studio.orbRand[i] = random; studio.orbMin[i] = low; }
            else { studio.relRand[i] = random; studio.relMin[i] = low; }
        }
    }
    studioRollWindows();
}

// with "link all modes" / "link all orbs" on, a change to one row goes to every row of that group
inline bool studioGroupLinked(int group) {
    return (group == 0 && studio.modesLinked) || (group == 1 && studio.orbTicksLinked);
}

inline void studioSetRandom(int group, int index, bool on) {
    if (group < 0 || group > 2 || index < 0 || index >= studioGroupCount(group)) return;
    auto* mod = Mod::get();
    bool linked = studioGroupLinked(group);
    int64_t mask = mod->getSavedValue<int64_t>(studioRandomMaskKey(group), 0);
    for (int i = 0; i < studioGroupCount(group); ++i) {
        if (i != index && !linked) continue;
        if (on) mask |= (static_cast<int64_t>(1) << i);
        else mask &= ~(static_cast<int64_t>(1) << i);
        // the first time a row goes random, "from" starts at half of the normal value
        if (on && mod->getSavedValue<int64_t>(studioRandomMinKey(group, i), INT64_MIN) == INT64_MIN) {
            mod->setSavedValue<int64_t>(studioRandomMinKey(group, i), std::max(1, studioGroupHigh(group, i) / 2));
        }
    }
    mod->setSavedValue<int64_t>(studioRandomMaskKey(group), mask);
    studioReadSettings();
}

inline void studioSetRandomLow(int group, int index, int low) {
    if (group < 0 || group > 2 || index < 0 || index >= studioGroupCount(group)) return;
    if (!studioGroupRandom(group, index)) return;
    bool linked = studioGroupLinked(group);
    for (int i = 0; i < studioGroupCount(group); ++i) {
        if (i != index && !linked) continue;
        // never stored above the row's own top, so raising the top later doesn't bring an old, higher "from" back
        Mod::get()->setSavedValue<int64_t>(studioRandomMinKey(group, i), std::clamp(low, 1, std::max(1, studioGroupHigh(group, i))));
    }
    studioReadSettings();
}

// ---- Display: colour adjustments drawn over the whole game (display.cpp, Windows). 50 = unchanged for every slider ----
struct DisplaySettings {
    bool on = true;
    // "Only on my monitor": the colours are changed on the screen itself, so OBS / Discord / any capture of the game does not see them
    bool monitor = true;
    int brightness = 50, contrast = 50, gamma = 50, vibrance = 50, hue = 50;
};
inline DisplaySettings display;
// How the colours are really being applied right now (written by display.cpp, shown on the Display tab):
//   tone  = brightness / contrast / gamma:  0 nothing to do, 1 the monitor's own colour table (no capture can see it), 2 the game picture
//   color = vibrance / hue:                 0 nothing to do, 2 the game picture, 3 a screen effect (OBS game capture and window shares miss it,
//                                           a whole-screen capture shows it)
struct DisplayRoute {
    int tone = 0;
    int color = 0;
    bool softened = false;   // Windows refused the full brightness / contrast / gamma table, so a milder one is on the monitor
};
inline DisplayRoute displayRoute;
inline char const* const DISPLAY_KEYS[5] = { "display-brightness", "display-contrast", "display-gamma", "display-vibrance", "display-hue" };
inline int& displayValue(int which) {
    switch (which) {
        case 0: return display.brightness;
        case 1: return display.contrast;
        case 2: return display.gamma;
        case 3: return display.vibrance;
        default: return display.hue;
    }
}
inline void displayLoad() {
    auto* mod = Mod::get();
    display.on = mod->getSavedValue<bool>("display-on", true);
    display.monitor = mod->getSavedValue<bool>("display-monitor", true);
    for (int i = 0; i < 5; ++i) displayValue(i) = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(DISPLAY_KEYS[i], 50)), 0, 100);
}
inline void displaySet(int which, int value) {
    value = std::clamp(value, 0, 100);
    displayValue(which) = value;
    Mod::get()->setSavedValue<int64_t>(DISPLAY_KEYS[which], value);
}
inline bool displayNeutral() {
    return display.brightness == 50 && display.contrast == 50 && display.gamma == 50 && display.vibrance == 50 && display.hue == 50;
}
inline bool displayToneNeutral() {
    return display.brightness == 50 && display.contrast == 50 && display.gamma == 50;
}
inline bool displayColorNeutral() {
    return display.vibrance == 50 && display.hue == 50;
}


constexpr int ADAPT_BUCKETS = 101;

struct AdaptiveState {
    std::array<int, ADAPT_BUCKETS> bonus {};
    std::array<int, ADAPT_BUCKETS> deaths {};
    std::array<int, ADAPT_BUCKETS> clears {};
    int lastBucket = -1;
};

inline AdaptiveState adaptive;

inline void adaptiveLoad(std::string const& levelKey) {
    adaptive = {};
    if (levelKey.empty()) return;
    std::string text = Mod::get()->getSavedValue<std::string>("adaptive2-" + levelKey, "");
    size_t pos = 0;
    int index = 0;
    while (pos < text.size() && index < ADAPT_BUCKETS) {
        size_t end = text.find(',', pos);
        if (end == std::string::npos) break;
        try {
            adaptive.bonus[index] = std::clamp(std::stoi(text.substr(pos, end - pos)), 0, 32);
        }
        catch (...) {
        }
        ++index;
        pos = end + 1;
    }
}

inline void adaptiveSave(std::string const& levelKey) {
    if (levelKey.empty() || !studio.adaptiveOn) return;
    std::string text;
    bool any = false;
    for (int value : adaptive.bonus) {
        text += fmt::format("{},", value);
        any = any || value > 0;
    }
    Mod::get()->setSavedValue("adaptive2-" + levelKey, any ? text : std::string());
}

inline int adaptBucket(float percent) {
    return std::clamp(static_cast<int>(percent), 0, ADAPT_BUCKETS - 1);
}

inline void adaptiveReset() {
    adaptive = {};
}

inline int adaptiveBonusAt(float percent) {
    if (!studio.adaptiveOn) return 0;
    int bucket = adaptBucket(percent);
    int best = 0;
    for (int d = -1; d <= 1; ++d) {
        best = std::max(best, adaptive.bonus[std::clamp(bucket + d, 0, ADAPT_BUCKETS - 1)]);
    }
    return std::min(best, studio.adaptiveMax);
}

// `points`: 2 = an ordinary death (two of them raise the window of this part by 2 ticks), 4 = the last decision was "no save" with the best delay
// at the very edge of the window (a bigger window could have saved it: raised at once), 0 = the last decision was "no save" and no delay in
// the window came close, so a bigger window would not have helped and this death says nothing about the window
inline void adaptiveDeath(float percent, int points = 2) {
    if (!studio.adaptiveOn) return;
    int bucket = adaptBucket(percent);
    adaptive.clears[bucket] = 0;
    adaptive.deaths[bucket] += std::max(0, points);
    if (adaptive.deaths[bucket] >= 4) {
        adaptive.deaths[bucket] = 0;
        adaptive.bonus[bucket] = std::min(adaptive.bonus[bucket] + 2, studio.adaptiveMax);
    }
    adaptive.lastBucket = -1;
}

inline void adaptiveProgress(float percent) {
    if (!studio.adaptiveOn) return;
    int bucket = adaptBucket(percent);
    if (adaptive.lastBucket >= 0 && bucket > adaptive.lastBucket) {
        for (int i = adaptive.lastBucket; i < bucket; ++i) {
            adaptive.deaths[i] = std::max(0, adaptive.deaths[i] - 2);
            if (++adaptive.clears[i] >= 3 && adaptive.bonus[i] > 0) {
                adaptive.bonus[i] = std::max(0, adaptive.bonus[i] - 2);
                adaptive.clears[i] = 0;
            }
        }
    }
    adaptive.lastBucket = bucket;
}

struct PerfGuardState {
    float avgMs = 0.f;
    int level = 0;
    int cooldown = 0;
};

inline PerfGuardState perfGuard;

inline float perfGuardScale() {
    if (!studio.perfGuardOn) return 1.f;
    static constexpr float SCALE[3] = { 1.f, 0.7f, 0.45f };
    return SCALE[std::clamp(perfGuard.level, 0, 2)];
}

inline void perfGuardTick(float frameMs) {
    if (!studio.perfGuardOn) {
        perfGuard.level = 0;
        perfGuard.avgMs = 0.f;
        return;
    }
    perfGuard.avgMs = perfGuard.avgMs <= 0.f ? frameMs : perfGuard.avgMs * 0.97f + frameMs * 0.03f;
    if (--perfGuard.cooldown > 0) return;
    perfGuard.cooldown = 90;
    if (perfGuard.avgMs > static_cast<float>(studio.perfGuardMs)) {
        perfGuard.level = std::min(perfGuard.level + 1, 2);
    }
    else if (perfGuard.avgMs < static_cast<float>(studio.perfGuardMs) * 0.7f) {
        perfGuard.level = std::max(perfGuard.level - 1, 0);
    }
}

constexpr int PRESET_SLOTS = 6;

// one letter a key: i = a saved number, n = a saved number that is always written, b / t = a saved switch (off / on when it was never touched),
// I / B / D = a number, a switch or a decimal of the mod's settings
inline std::vector<std::pair<std::string, char>> studioPresetKeys() {
    std::vector<std::pair<std::string, char>> keys;
    auto add = [&](std::string key, char type) { keys.emplace_back(std::move(key), type); };
    for (char const* key : { "studio-sf-strength", "studio-sf-dead", "studio-sf-room", "studio-sf-drift", "studio-sf-height", "studio-sf-look", "studio-sf-cps",
             "studio-click-bias", "studio-orb-margin", "studio-swing-look", "studio-adaptive-max", "studio-perf-guard-ms", "studio-frontier-ticks",
             "studio-ship-guard-from", "studio-ship-guard-to" }) {
        add(key, 'i');
    }
    for (char const* key : { "studio-alt-enabled", "studio-sf-enabled", "studio-progress-stage-bands", "studio-adaptive", "studio-frontier", "studio-stage-bypass",
             "studio-perf-guard", "studio-ship-guard", "studio-modes-linked" }) {
        add(key, 'b');
    }
    for (char const* key : { "studio-center-saves", "studio-long-bypass", "studio-orb-conf", "studio-p2-buffer", "studio-movers-auto", "spam-orbs" }) add(key, 't');
#ifdef GEODE_IS_MOBILE
    add("studio-route-assist", 'b');
#else
    add("studio-route-assist", 't');
#endif
    for (char const* mode : SPAM_MODE_KEYS) {
        for (char const* what : { "level", "start", "wait", "cps" }) add(fmt::format("spam-{}-{}", what, mode), 'i');
    }    add("studio-bands-shown", 'i');
    for (int band = 1; band <= PROGRESS_BANDS; ++band) {
        for (char const* field : { "start", "end", "stage" }) {
            add(fmt::format("studio-band{}-{}", band, field), 'i');
        }
    }
    for (int i = 0; i < SM_COUNT; ++i) add(STUDIO_MODES[i].key, 'I');
    for (int i = 0; i < SO_COUNT; ++i) add(STUDIO_ORBS[i].key, 'I');
    add("orb-ticks-linked", 'B');
    add("best-effort-buffer", 'B');
    add("light-clicks", 'B');
    add("wave-release-window", 'I');
    add("robot-release-window", 'I');
    add("dash-release-window", 'I');
    for (int group = 0; group < 3; ++group) {
        add(studioRandomMaskKey(group), 'n');
        for (int i = 0; i < studioGroupCount(group); ++i) add(studioRandomMinKey(group, i), 'i');
    }
    add("sim-budget-ms", 'D');
    add("ground-horizon", 'I');
    add("wave-horizon", 'I');
    add("performance-mode", 'B');
    add("learn-moving-objects", 'B');
    add("orb-safety", 'B');
    add("click-lexicon", 'B');
    add("click-fp-care", 'B');
    add("click-ledge-hold", 'B');
    add("cube-spam", 'B');
    add("cube-spam-margin", 'I');
    add("cube-spam-max-delay", 'I');
    add("auto-release-normal-runs", 'B');
    add("robust-saves", 'B');
    return keys;
}

inline std::string studioPresetSnapshot() {
    auto* mod = Mod::get();
    std::string out;
    for (auto const& [key, type] : studioPresetKeys()) {
        switch (type) {
            case 'i': {
                int64_t value = mod->getSavedValue<int64_t>(key, INT64_MIN);
                if (value != INT64_MIN) out += fmt::format("{}={};", key, value);
                break;
            }
            case 'b': out += fmt::format("{}={};", key, mod->getSavedValue<bool>(key, false) ? 1 : 0); break;
            case 't': out += fmt::format("{}={};", key, mod->getSavedValue<bool>(key, true) ? 1 : 0); break;
            case 'n': out += fmt::format("{}={};", key, mod->getSavedValue<int64_t>(key, 0)); break;
            case 'I': out += fmt::format("{}={};", key, mod->getSettingValue<int64_t>(key)); break;
            case 'B': out += fmt::format("{}={};", key, mod->getSettingValue<bool>(key) ? 1 : 0); break;
            case 'D': out += fmt::format("{}={:.2f};", key, mod->getSettingValue<double>(key)); break;
            default: break;
        }
    }
    return out;
}

// A setup code from before v1.0.15 has the old spam assist's settings (fifty of them) and the path view's: they become a level, a start and Full's
// speed for every gamemode, and are left out. A newer code comes back as it is
inline std::string studioModernCode(std::string const& text) {
    auto retired = [](std::string const& key) {
        if (key == "studio-alt-enabled") return false;
        for (char const* start : { "studio-alt-", "studio-path-", "studio-follow-", "studio-spam-", "a2-", "rhythm-", "follow-" })
            if (key.rfind(start, 0) == 0) return true;
        for (char const* one : { "alt-spam-cps", "alt-steady-pct", "human-min-gap", "path-follow-ball", "path-trajectory", "studio-sf-gap" })
            if (key == one) return true;
        return false;
    };
    std::string out;
    std::unordered_map<std::string, int> old;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(';', pos);
        if (end == std::string::npos) end = text.size();
        std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        if (item.empty()) continue;
        size_t eq = item.find('=');
        std::string key = item.substr(0, eq);
        if (!retired(key)) out += item + ";";
        if (eq == std::string::npos) continue;
        try {
            old[key] = static_cast<int>(std::lround(std::stod(item.substr(eq + 1))));
        }
        catch (...) {
        }
    }
    auto get = [&](char const* key, int fallback) {
        auto found = old.find(key);
        return found == old.end() ? fallback : found->second;
    };
    if (!old.count("studio-alt-max-delay") && !old.count("studio-alt-imminent") && !old.count("a2-target-cps")) return out;
    if (out.find("spam-level-") != std::string::npos) return out;
    int moves = get("studio-alt-imminent", 12);   // (how early the old assist stepped in: 64 = every click)
    int level = moves <= 4 ? 1 : moves >= 40 && get("studio-path-follow", 1) ? 3 : 2;
    int start = std::clamp(get("alt-spam-cps", 8), 4, 20), cps = std::clamp(get("a2-target-cps", 15), 8, 20);
    for (int m = 0; m < SM_COUNT; ++m) {
        if (m == SM_ROBOT || (m == SM_CUBE && !old.count("cube-spam"))) continue;   // (it had nothing for them)
        bool on = m == SM_CUBE ? get("cube-spam", 1) != 0 : get(fmt::format("studio-alt-{}", SPAM_MODE_KEYS[m]).c_str(), 1) != 0;
        out += fmt::format("spam-level-{}={};spam-start-{}={};spam-wait-{}=0;spam-cps-{}={};", SPAM_MODE_KEYS[m], on ? level : 0, SPAM_MODE_KEYS[m],
            m == SM_CUBE ? std::clamp(get("cube-spam-cps", start), 4, 20) : start, SPAM_MODE_KEYS[m], SPAM_MODE_KEYS[m], cps);
    }
    if (old.count("a2-orb-spam")) out += fmt::format("spam-orbs={};", get("a2-orb-spam", 1) ? 1 : 0);
    return out;
}

inline void studioPresetApply(std::string const& code, bool keepBackup = true) {
    auto* mod = Mod::get();
    std::string text = studioModernCode(code);
    if (keepBackup) mod->setSavedValue("studio-backup-setup", studioPresetSnapshot());
    std::unordered_map<std::string, char> types;
    for (auto const& [key, type] : studioPresetKeys()) types[key] = type;
    // (a code from before the bands could be added has four of them: they are counted again)
    if (text.find("studio-band1-") != std::string::npos && text.find("studio-bands-shown") == std::string::npos) mod->getSaveContainer().erase("studio-bands-shown");
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(';', pos);
        if (end == std::string::npos) end = text.size();
        std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::string key = item.substr(0, eq);
        auto found = types.find(key);
        if (found == types.end()) continue;
        int64_t value = 0;
        double number = 0.0;
        try {
            number = std::stod(item.substr(eq + 1));
            value = static_cast<int64_t>(std::llround(number));
        }
        catch (...) {
            continue;
        }
        switch (found->second) {
            case 'i': mod->setSavedValue<int64_t>(key, value); break;
            case 'n': mod->setSavedValue<int64_t>(key, value); break;
            case 'b':
            case 't': mod->setSavedValue<bool>(key, value != 0); break;
            case 'I': mod->setSettingValue<int64_t>(key, value); break;
            case 'B': mod->setSettingValue<bool>(key, value != 0); break;
            case 'D': mod->setSettingValue<double>(key, number); break;
            default: break;
        }
    }
}

inline bool studioUndoSetup() {
    auto* mod = Mod::get();
    std::string before = mod->getSavedValue<std::string>("studio-backup-setup", "");
    if (before.empty()) return false;
    std::string now = studioPresetSnapshot();
    studioPresetApply(before, false);
    mod->setSavedValue("studio-backup-setup", now);
    return true;
}

inline std::string studioBuiltinPreset(int index) {
    index = std::clamp(index, 0, 3);
    auto pick = [index](int safe, int balanced, int aggressive, int performance) {
        int values[4] = { safe, balanced, aggressive, performance };
        return values[index];
    };
    std::string text;
    auto add = [&text](std::string const& key, int64_t value) { text += fmt::format("{}={};", key, value); };

    int ground = pick(8, 16, 48, 8);
    int ship = pick(2, 4, 8, 2);
    int wave = pick(8, 8, 16, 8);
    for (int i = 0; i < SM_COUNT; ++i) {
        int ticks = i == SM_WAVE ? wave : (i == SM_SHIP ? ship : ground);
        add(STUDIO_MODES[i].key, std::clamp(ticks, 0, STUDIO_MODES[i].maxTicks));
    }

    for (int i = 0; i < SO_COUNT; ++i) add(STUDIO_ORBS[i].key, pick(8, 16, 32, 8));
    add("orb-ticks-linked", 1);
    add("wave-release-window", 0);
    add("robot-release-window", pick(16, 24, 32, 16));
    add("dash-release-window", 0);

    add("studio-route-assist", pick(1, 1, 1, 0));
    add("studio-click-bias", 0);
    add("studio-orb-margin", pick(2, 1, 1, 1));
    add("studio-swing-look", pick(48, 48, 48, 32));
    add("studio-adaptive", pick(0, 0, 1, 0));
    add("studio-adaptive-max", pick(8, 8, 16, 4));
    add("studio-frontier", pick(0, 0, 1, 0));
    add("studio-frontier-ticks", pick(4, 6, 8, 4));
    add("studio-center-saves", pick(1, 1, 1, 0));
    add("studio-p2-buffer", 1);

    text += fmt::format("sim-budget-ms={:.2f};", static_cast<double>(pick(10, 8, 8, 4)));
    add("ground-horizon", pick(160, 130, 130, 80));
    add("wave-horizon", pick(80, 65, 65, 40));
    add("robust-saves", pick(1, 1, 1, 0));
    add("performance-mode", pick(0, 0, 0, 1));
    add("studio-perf-guard", pick(0, 0, 0, 1));
    add("studio-perf-guard-ms", 16);
    return text;
}
