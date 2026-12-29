#include "engine.hpp"

// THE CLICK CATALOGUE (v1.44.0)
//
// Every click you make is read before the buffer decides on it: which gamemode, from the ground or the air, on an orb (which
// one), a double click, spam, mini, on a slope, dual (same or mixed modes), a release after a short tap or a long boost... One
// of the 132 kinds below is picked (v1.45.0: + 60 scene kinds for cube and robot jumps), and the kind changes how the click is handled:
//
//  - HOLD LEARNING. The ghost has to guess how long you will hold the button after a press. Before this it used one number for
//    all taps (and one for robot). Now it learns YOUR hold for each kind: a cube buffer click from the air is held until the
//    landing, a ball double flip is a quick tap, a robot boost is long. Four samples of a kind and the ghost uses your median.
//  - LIMITS. A kind that is part of a fast pattern (double clicks, re-flips) may only be moved a little, so the second click is
//    not pushed into the third.
//  - CARE. Kinds that are known to be precise (mini cube, slopes, orbs, robot releases, dash releases) get the safe-window check
//    (a little earlier / later on the track) and are placed in the middle of their safe window.
//  - FRAME-PERFECT TAGS. After a save, the width of the safe window is measured. A 1-tick window is a 240 fps frame perfect, 2
//    ticks a 120 fps one (the Slaughterhouse kind), up to 4 ticks a 60 fps one. The log says so and the CLICK LIST counts them.
//
// Explain inputs prints "click kind: ..." for every click. The CLICK LIST (Studio tab, phone menu) shows every kind with how often
// it was seen, saved, not saved and how often you died right after one.

namespace synca {

    namespace {
        struct ClickProfile {
            int capTicks = -1;   // the most this kind may be moved (240-ticks), -1 = the mode's own window
            int holdFloor = -1;  // the ghost holds at least this long after the press (240-ticks) until it has learned your hold
            bool centre = false; // placed in the middle of its safe window
            bool robust = false; // a save must also survive a little earlier / later on the track
        };

        struct ClickInfo {
            char const* key;
            char const* name;
            char const* mode;
            char const* what;
            ClickProfile profile;
        };

        // the order is the CK_* enum in engine.hpp
        constexpr ClickInfo BASE_CLICKS[CK_SCENE_BASE] = {
            // ---- orbs (any gamemode, a press while touching the orb) ----
            { "orb-yellow", "Yellow orb", "orb", "a jump the height of a cube jump; the click is a timing on the orb", { -1, -1, true, false } },
            { "orb-pink", "Pink orb", "orb", "a small jump; often chained, so it is centred in its window", { -1, -1, true, false } },
            { "orb-red", "Red orb", "orb", "the biggest jump; late red orbs hit the ceiling", { -1, -1, true, false } },
            { "orb-blue", "Blue orb", "orb", "flips gravity with no jump; the classic orb timing", { -1, -1, true, true } },
            { "orb-green", "Green orb", "orb", "flips gravity and jumps the other way; height depends on your speed", { -1, -1, true, true } },
            { "orb-black", "Black orb", "orb", "slams you down; only works in the air", { -1, -1, true, false } },
            { "orb-dash-green", "Green dash orb", "orb", "dashes while you HOLD; the release is the real timing", { -1, 24, true, false } },
            { "orb-dash-pink", "Pink dash orb", "orb", "dashes while you hold, flips gravity when you let go", { -1, 24, true, false } },
            { "orb-spider", "Spider orb", "orb", "teleports you to the next surface like a spider", { -1, -1, true, true } },
            { "orb-teleport", "Teleport orb", "orb", "moves you to its target; the ghost cannot see past it well", { 4, -1, false, false } },
            { "orb-toggle", "Toggle orb", "orb", "starts a trigger; what it does is up to the level", { 4, -1, false, false } },
            { "dash-release", "Dash release", "orb", "letting go of a dash orb: sets where the dash ends", { -1, -1, true, true } },
            // ---- cube ----
            { "cube-ground", "Cube jump", "cube", "a jump from the ground", { -1, -1, false, false } },
            { "cube-air-buffer", "Cube buffer click", "cube", "pressed in the air, jumps on landing (held until then)", { -1, 30, false, false } },
            { "cube-double", "Cube double click", "cube", "a second press within 14 ticks of the last one", { 6, -1, false, false } },
            { "cube-spam", "Cube spam", "cube", "fast clicks (the cube spam method decides)", { -1, -1, false, false } },
            { "cube-slope", "Slope jump", "cube", "a jump off a slope; slopes are where the ghost is least sure", { -1, -1, true, true } },
            { "cube-mini", "Mini cube jump", "cube", "the short, fast mini jump (the Silent Clubstep kind)", { -1, -1, true, true } },
            { "cube-upside", "Upside-down jump", "cube", "a jump with gravity flipped", { -1, -1, false, false } },
            { "cube-release", "Cube release", "cube", "letting go; a cube release changes nothing, it is never moved", { -1, -1, false, false } },
            // ---- ship ----
            { "ship-press", "Ship lift", "ship", "starts climbing", { -1, -1, false, false } },
            { "ship-release", "Ship drop", "ship", "starts falling; the hardest frame perfects are ship releases", { -1, -1, false, true } },
            { "ship-tap", "Ship micro tap", "ship", "a press right after a release: straight fly", { 4, -1, false, false } },
            { "ship-mini", "Mini ship", "ship", "the twitchy mini ship", { -1, -1, false, true } },
            { "ship-spam", "Ship spam", "ship", "fast taps through a tunnel", { -1, -1, false, false } },
            // ---- ball ----
            { "ball-ground", "Ball flip", "ball", "a gravity flip from a surface", { -1, -1, false, false } },
            { "ball-air-buffer", "Ball buffer click", "ball", "pressed in the air: flips when it lands (held until then)", { -1, 30, false, false } },
            { "ball-double", "Ball re-flip", "ball", "a second flip right after the first", { 6, -1, false, false } },
            { "ball-mini", "Mini ball", "ball", "the fast mini ball", { -1, -1, true, false } },
            { "ball-spam", "Ball spam", "ball", "fast flips", { -1, -1, false, false } },
            { "ball-release", "Ball release", "ball", "letting go; never moved", { -1, -1, false, false } },
            // ---- ufo ----
            { "ufo-ground", "UFO hop", "ufo", "a flap from the ground", { -1, -1, false, false } },
            { "ufo-air", "UFO flap", "ufo", "a flap in the air", { -1, -1, false, false } },
            { "ufo-double", "UFO double flap", "ufo", "two flaps close together", { 6, -1, false, false } },
            { "ufo-spam", "UFO spam", "ufo", "the machine gun", { -1, -1, false, false } },
            { "ufo-mini", "Mini UFO", "ufo", "the small UFO", { -1, -1, true, false } },
            // ---- wave ----
            { "wave-press", "Wave up", "wave", "turns the wave up", { -1, -1, false, false } },
            { "wave-release", "Wave down", "wave", "turns the wave down", { -1, -1, false, false } },
            { "wave-spam", "Wave spam", "wave", "the zigzag (Path follow / wave assist decide)", { -1, -1, false, false } },
            { "wave-mini", "Mini wave", "wave", "the steep mini wave", { -1, -1, false, false } },
            { "wave-tap", "Wave micro tap", "wave", "a release after 3 ticks or less: a straight-fly tap", { -1, -1, false, false } },
            // ---- robot ----
            { "robot-ground", "Robot jump", "robot", "a jump from the ground (height set by the hold)", { -1, -1, false, false } },
            { "robot-air-buffer", "Robot buffer click", "robot", "pressed in the air, jumps on landing", { -1, 30, false, false } },
            { "robot-release-short", "Robot hop release", "robot", "letting go after a short hold: a low hop", { -1, -1, true, true } },
            { "robot-release-boost", "Robot boost release", "robot", "letting go after a long boost: sets the height", { -1, -1, true, true } },
            { "robot-mini", "Mini robot", "robot", "the small robot", { -1, -1, true, false } },
            { "robot-double", "Robot double jump", "robot", "a jump right after landing from the last one", { 6, -1, false, false } },
            // ---- spider ----
            { "spider-ground", "Spider teleport", "spider", "a teleport from a surface", { -1, -1, false, false } },
            { "spider-air", "Spider buffer click", "spider", "pressed in the air: teleports on landing (held until then)", { -1, 30, false, false } },
            { "spider-double", "Spider back-teleport", "spider", "a teleport straight back", { 6, -1, false, false } },
            { "spider-mini", "Mini spider", "spider", "the small spider", { -1, -1, true, false } },
            { "spider-spam", "Spider spam", "spider", "fast teleports", { -1, -1, false, false } },
            // ---- swing ----
            { "swing-flip", "Swing flip", "swing", "turns the swing around", { -1, -1, false, false } },
            { "swing-double", "Swing double flip", "swing", "two flips close together", { 6, -1, false, false } },
            { "swing-spam", "Swing spam", "swing", "fast flips", { -1, -1, false, false } },
            { "swing-mini", "Mini swing", "swing", "the small swing", { -1, -1, true, false } },
            { "swing-release", "Swing release", "swing", "letting go; never moved", { -1, -1, false, false } },
            // ---- dual (counted next to the click's own kind) ----
            { "dual-same", "Dual, same mode", "dual", "both icons in the same mode", { -1, -1, false, false } },
            { "dual-mixed", "Dual, mixed modes", "dual", "two different modes (cube + ball...): both must live", { -1, -1, false, true } },
            { "dual-mirror", "Dual, mirrored", "dual", "same mode, opposite gravity", { -1, -1, false, false } },
            // ---- what the save turned out to be (measured after the save) ----
            { "fp-240", "Frame perfect (240 fps)", "tag", "only 1 tick works", {} },
            { "fp-120", "Frame perfect (120 fps)", "tag", "a 2-tick window: one 120 fps frame", {} },
            { "fp-60", "Frame perfect (60 fps)", "tag", "a 3-4 tick window: one 60 fps frame", {} },
            { "tight", "Tight timing", "tag", "a 5-8 tick window", {} },
            { "portal-click", "Click into a portal", "tag", "the ghost met a portal it does not simulate", {} },
            { "fast-speed", "Fast speed click", "tag", "3x speed or faster: every tick is more distance", {} },
            { "mid-tick", "Between-frames click", "tag", "the click landed inside a physics step", {} },
            { "best-effort", "Best-effort save", "tag", "nothing survived the whole look-ahead; the longest life was taken", {} },
            { "early", "Early click (held)", "tag", "you clicked early and the buffer held it 4 ticks or more", {} },
            { "on-time", "On-time click", "tag", "your click was already safe and went through as you made it", {} },
            { "late", "Late click", "tag", "too late: no later timing exists, waiting only made it crash sooner", {} },
            { "ledge-hold", "Held to the ledge", "tag", "a ledge jump held to the last ticks of the platform", {} },
        };

        // ---- the scenes in front of a cube / robot jump (readScene). The kind is scene x variant. ----
        enum Scene { SC_LEDGE, SC_CEILING, SC_SAW, SC_GAP, SC_SPIKE4, SC_SPIKE3, SC_SPIKE2, SC_SPIKE1, SC_STEP, SC_FREE, SC_COUNT };
        struct SceneInfo { char const* key; char const* name; char const* what; ClickProfile profile; };
        constexpr SceneInfo SCENES[SC_COUNT] = {
            { "ledge", "ledge jump", "a jump off the end of a platform: the last ticks before the edge (the Slaughterhouse 31 % kind); held to the edge, the edge is searched first", { -1, -1, false, false } },
            { "ceiling", "jump under a ceiling hazard", "a spike or block hangs over the jump: too early or too late hits it", { -1, -1, true, true } },
            { "saw", "saw jump", "a saw ahead: round hitboxes punish a little off", { -1, -1, true, true } },
            { "gap", "in-between jump", "landing between two groups of spikes", { -1, -1, true, false } },
            { "spike4", "quad+ spike jump", "4 or more spikes in a row: the longest jump, a tight timing", { -1, -1, true, false } },
            { "spike3", "triple spike jump", "3 spikes in a row: tight", { -1, -1, true, false } },
            { "spike2", "double spike jump", "2 spikes in a row", { -1, -1, false, false } },
            { "spike1", "single spike jump", "1 spike", { -1, -1, false, false } },
            { "step", "jump onto a block", "a block or step ahead to land on", { -1, -1, false, false } },
            { "free", "free jump", "nothing dangerous right ahead (a jump for the rhythm, or something further away)", { -1, -1, false, false } },
        };
        constexpr char const* CUBE_VARIANTS[4] = { "Cube", "Mini cube", "Upside-down cube", "Fast cube" };
        constexpr char const* ROBOT_VARIANTS[2] = { "Robot", "Mini robot" };

        struct Row {
            std::string key, name, mode, what;
            ClickProfile profile;
        };
        std::vector<Row> const& rows() {
            static std::vector<Row> all = [] {
                std::vector<Row> out;
                for (auto const& c : BASE_CLICKS) out.push_back({ c.key, c.name, c.mode, c.what, c.profile });
                for (int sc = 0; sc < SC_COUNT; ++sc) {
                    for (int v = 0; v < 4; ++v) {
                        ClickProfile p = SCENES[sc].profile;
                        if (v == 1) p.centre = true;   // mini: shorter jumps, smaller windows
                        if (v == 3) p.robust = p.robust || sc <= SC_GAP;
                        out.push_back({ fmt::format("cube-{}-{}", SCENES[sc].key, v), fmt::format("{} {}", CUBE_VARIANTS[v], SCENES[sc].name), "cube scenes",
                            SCENES[sc].what, p });
                    }
                }
                for (int sc = 0; sc < SC_COUNT; ++sc) {
                    for (int v = 0; v < 2; ++v) {
                        ClickProfile p = SCENES[sc].profile;
                        if (v == 1) p.centre = true;
                        out.push_back({ fmt::format("robot-{}-{}", SCENES[sc].key, v), fmt::format("{} {}", ROBOT_VARIANTS[v], SCENES[sc].name), "robot scenes",
                            SCENES[sc].what, p });
                    }
                }
                return out;
            }();
            return all;
        }
        int sceneKind(bool robot, int scene, int variant) {
            return robot ? CK_SCENE_BASE + SC_COUNT * 4 + scene * 2 + variant : CK_SCENE_BASE + scene * 4 + variant;
        }
        static_assert(CK_COUNT == CK_SCENE_BASE + SC_COUNT * 6, "CK_COUNT must cover every scene kind");

        // WHAT IS IN FRONT OF THIS JUMP, from the level's hazard and block boxes (no ghost run). Positions are in the level's units,
        // "up" is away from the surface the icon stands on (upside down: down).
        int readSceneGeo(PlayerObject* p);
        int readSceneGeo(PlayerObject* p) {
            if (hazardRects.empty() && solidRects.empty()) return SC_FREE;
            auto box = p->getObjectRect();
            bool flip = p->m_isUpsideDown;
            float feet = flip ? box.getMaxY() : box.getMinY();
            float front = box.getMaxX();
            float unit = std::max(0.5f, std::abs(p->m_playerSpeed) / 0.9f);
            float reach = 150.f * unit;   // about 5 blocks at normal speed, further when faster
            auto up = [&](float y) { return flip ? feet - y : y - feet; };
            auto ahead = [&](std::vector<CCRect> const& rects, auto&& take) {
                auto it = std::lower_bound(rects.begin(), rects.end(), front - 60.f, [](CCRect const& r, float x) { return r.getMidX() < x; });
                for (; it != rects.end() && it->getMinX() < front + reach; ++it) {
                    if (it->getMaxX() < box.getMinX()) continue;
                    take(*it);
                }
            };
            std::vector<CCRect> floorSpikes;
            bool ceiling = false, saw = false, step = false;
            ahead(hazardRects, [&](CCRect const& r) {
                float lo = up(flip ? r.getMaxY() : r.getMinY());
                float hi = up(flip ? r.getMinY() : r.getMaxY());
                bool big = r.size.width > 34.f && r.size.height > 34.f;
                if (lo > 28.f && lo < 80.f && r.getMinX() < front + 60.f) ceiling = true;
                else if (big && lo < 60.f && hi > 0.f) saw = true;
                else if (lo > -6.f && lo < 14.f && r.getMinX() > front - 4.f) floorSpikes.push_back(r);
            });
            ahead(solidRects, [&](CCRect const& r) {
                float lo = up(flip ? r.getMaxY() : r.getMinY());
                float hi = up(flip ? r.getMinY() : r.getMaxY());
                if (lo > 28.f && lo < 70.f && r.getMinX() < front + 30.f && r.getMaxX() > box.getMinX()) ceiling = true;
                else if (lo < 4.f && hi > 6.f && hi < 100.f && r.getMinX() > front - 2.f) step = true;
            });
            if (ceiling) return SC_CEILING;
            if (saw) return SC_SAW;
            if (!floorSpikes.empty()) {
                std::sort(floorSpikes.begin(), floorSpikes.end(), [](CCRect const& a, CCRect const& b) { return a.getMinX() < b.getMinX(); });
                int group = 1;
                float end = floorSpikes[0].getMaxX();
                size_t i = 1;
                for (; i < floorSpikes.size(); ++i) {
                    if (floorSpikes[i].getMinX() - end > 10.f) break;
                    end = std::max(end, floorSpikes[i].getMaxX());
                    ++group;
                }
                float width = end - floorSpikes[0].getMinX();
                if (i < floorSpikes.size() && floorSpikes[i].getMinX() - end < 75.f) return SC_GAP;
                if (group >= 4 || width > 100.f) return SC_SPIKE4;
                if (group == 3 || width > 72.f) return SC_SPIKE3;
                if (group == 2 || width > 42.f) return SC_SPIKE2;
                return SC_SPIKE1;
            }
            if (step) return SC_STEP;
            return SC_FREE;
        }

        // How many ticks until the icon walks off the platform it stands on, if nothing is pressed: one short ghost run.
        // -1 when it never leaves the ground in that time, dies first, or is not on a platform.
        int probeLedge(PlayLayer* layer, PlayerObject* p) {
            if (!layer || !buf.ghost1 || !p->m_isOnGround || p->m_isOnSlope) return -1;
            std::vector<char> ground;
            bool orbClick = buf.orbClick;
            buf.recordGround = &ground;
            buf.skipPress = true;
            buf.orbClick = false;
            SimEnd end;
            int look = st(56);
            int lived = simulate(layer, p, nullptr, false, 0, true, look, -1, look, &end);
            buf.recordGround = nullptr;
            buf.skipPress = false;
            buf.orbClick = orbClick;
            for (size_t t = 0; t < ground.size(); ++t) {
                if (!ground[t]) {
                    int left = static_cast<int>(t);
                    // it must still be alive when it gets there, and the platform must not end right now
                    return left >= 2 && lived >= left ? left : -1;
                }
            }
            return -1;
        }

        // v1.46.3: the scene is read first (no ghost); the ledge probe (a 56-tick ghost run) only runs when the scene can be a ledge at
        // all (nothing ahead, or a ceiling hazard). The result is the same as before, without a ghost run on every other cube jump.
        int sceneWithLedge(PlayLayer* layer, PlayerObject* p) {
            int geo = readSceneGeo(p);
            clickLedgeTicks = (geo == SC_FREE || geo == SC_CEILING) ? probeLedge(layer, p) : -1;
            return clickLedgeTicks > 0 ? SC_LEDGE : geo;
        }

        struct ClickStats {
            uint32_t seen = 0;
            uint32_t saved = 0;
            uint32_t noSave = 0;
            uint32_t deaths = 0;
            uint32_t delaySum = 0;
        };
        ClickStats g_stats[CK_COUNT];
        HoldStats g_holds[CK_COUNT];
        int g_pressKind = -1;     // kind of the press you are holding (for hold learning)
        int g_lastHeld = -1;      // ticks the last press was held (set on release)
        int g_lastKind = -1;      // the last click's kind (deaths are blamed on it)
        int g_lastDual = -1;
        int g_lastTick = -1000000;
        int g_lastReleaseTick = -1000000;

        bool isMini(PlayerObject* p) { return p && p->m_vehicleSize < 1.f; }

        int modeKey(PlayerObject* p) {
            if (!p) return -1;
            if (p->m_isShip) return 1;
            if (p->m_isBall) return 2;
            if (p->m_isBird) return 3;
            if (p->m_isDart) return 4;
            if (p->m_isRobot) return 5;
            if (p->m_isSpider) return 6;
            if (p->m_isSwing) return 7;
            return 0;
        }

        int orbKind(PlayerObject* p) {
            if (!p || !p->m_touchingRings || p->m_touchingRings->count() == 0) return -1;
            auto* ring = typeinfo_cast<GameObject*>(p->m_touchingRings->objectAtIndex(0));
            if (!ring) return -1;
            switch (ring->m_objectType) {
                case GameObjectType::YellowJumpRing: return CK_ORB_YELLOW;
                case GameObjectType::PinkJumpRing: return CK_ORB_PINK;
                case GameObjectType::RedJumpRing: return CK_ORB_RED;
                case GameObjectType::GravityRing: return CK_ORB_BLUE;
                case GameObjectType::GreenRing: return CK_ORB_GREEN;
                case GameObjectType::DropRing: return CK_ORB_BLACK;
                case GameObjectType::DashRing: return CK_ORB_DASH_GREEN;
                case GameObjectType::GravityDashRing: return CK_ORB_DASH_PINK;
                case GameObjectType::SpiderOrb: return CK_ORB_SPIDER;
                case GameObjectType::TeleportOrb: return CK_ORB_TELEPORT;
                case GameObjectType::CustomRing: return CK_ORB_TOGGLE;
                default: return -1;
            }
        }

        void count(int kind) {
            if (kind >= 0 && kind < CK_COUNT) ++g_stats[kind].seen;
        }

        bool lexiconOn() {
            static int cachedTick = -1000000;
            static bool cached = true;
            if (tickCount != cachedTick) {
                cachedTick = tickCount;
                cached = Mod::get()->getSettingValue<bool>("click-lexicon");
            }
            return cached;
        }
    }

    bool clickLedgeHoldOn() {
        static int cachedTick = -1000000;
        static bool cached = true;
        if (tickCount != cachedTick) {
            cachedTick = tickCount;
            cached = Mod::get()->getSettingValue<bool>("click-ledge-hold");
        }
        return cached && lexiconOn();
    }

    int readClick(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, float midTick) {
        clickNow = -1;
        clickDual = -1;
        clickLedgeTicks = -1;
        if (!p1) return -1;
        int mode = modeKey(p1);
        bool mini = isMini(p1);
        bool ground = p1->m_isOnGround;
        int pressGap = down ? yourLastPressGap() : -1;
        bool quick = pressGap > 0 && pressGap <= st(14);
        int spamGapTicks = st(std::clamp(buf.spamGap, 4, 40));
        bool spam = pressGap > 0 && pressGap < spamGapTicks && buf.rapid + 1 >= buf.spamStreak;
        int kind = -1;

        if (down) {
            int orb = orbKind(p1);
            if (orb < 0 && p2) orb = orbKind(p2);
            if (orb >= 0) {
                kind = orb;
            }
            else switch (mode) {
                case 0:
                    kind = spam && buf.cubeSpam ? CK_CUBE_SPAM : quick ? CK_CUBE_DOUBLE : !ground ? CK_CUBE_AIR_BUFFER
                         : p1->m_isOnSlope ? CK_CUBE_SLOPE : mini ? CK_CUBE_MINI : p1->m_isUpsideDown ? CK_CUBE_UPSIDE : CK_CUBE_GROUND;
                    // a plain jump from the ground: what is in front of it (v1.45.0)
                    if (lexiconOn() && (kind == CK_CUBE_GROUND || kind == CK_CUBE_MINI || kind == CK_CUBE_UPSIDE) && !dual) {
                        ensureHazards(layer);
                        int variant = mini ? 1 : p1->m_isUpsideDown ? 2 : std::abs(p1->m_playerSpeed) >= 1.2f ? 3 : 0;
                        int scene = sceneWithLedge(layer, p1);
                        kind = sceneKind(false, scene, variant);
                    }
                    break;
                case 1:
                    kind = spam ? CK_SHIP_SPAM : mini ? CK_SHIP_MINI
                         : (g_lastReleaseTick > -1000000 && tickCount - g_lastReleaseTick <= st(4)) ? CK_SHIP_TAP : CK_SHIP_PRESS;
                    break;
                case 2:
                    kind = spam ? CK_BALL_SPAM : quick ? CK_BALL_DOUBLE : !ground ? CK_BALL_AIR_BUFFER : mini ? CK_BALL_MINI : CK_BALL_GROUND;
                    break;
                case 3:
                    kind = spam ? CK_UFO_SPAM : quick ? CK_UFO_DOUBLE : mini ? CK_UFO_MINI : ground ? CK_UFO_GROUND : CK_UFO_AIR;
                    break;
                case 4:
                    kind = spam ? CK_WAVE_SPAM : mini ? CK_WAVE_MINI : CK_WAVE_PRESS;
                    break;
                case 5:
                    kind = quick ? CK_ROBOT_DOUBLE : !ground ? CK_ROBOT_AIR_BUFFER : mini ? CK_ROBOT_MINI : CK_ROBOT_GROUND;
                    if (lexiconOn() && (kind == CK_ROBOT_GROUND || kind == CK_ROBOT_MINI) && !dual && !p1->m_isOnSlope) {
                        ensureHazards(layer);
                        int scene = sceneWithLedge(layer, p1);
                        kind = sceneKind(true, scene, mini ? 1 : 0);
                    }
                    break;
                case 6:
                    kind = spam ? CK_SPIDER_SPAM : quick ? CK_SPIDER_DOUBLE : !ground ? CK_SPIDER_AIR : mini ? CK_SPIDER_MINI : CK_SPIDER_GROUND;
                    break;
                case 7:
                    kind = spam ? CK_SWING_SPAM : quick ? CK_SWING_DOUBLE : mini ? CK_SWING_MINI : CK_SWING_FLIP;
                    break;
                default: break;
            }
        }
        else {
            bool dashing = p1->m_isDashing || (p2 && p2->m_isDashing);
            int held = g_lastHeld;
            if (dashing) kind = CK_DASH_RELEASE;
            else switch (mode) {
                case 0: kind = CK_CUBE_RELEASE; break;
                case 1: kind = CK_SHIP_RELEASE; break;
                case 2: kind = CK_BALL_RELEASE; break;
                case 4: kind = held >= 0 && held <= st(3) ? CK_WAVE_TAP : CK_WAVE_RELEASE; break;
                case 5: kind = held >= 0 && held < st(10) ? CK_ROBOT_RELEASE_SHORT : CK_ROBOT_RELEASE_BOOST; break;
                case 7: kind = CK_SWING_RELEASE; break;
                default: kind = -1; break;
            }
        }

        if (dual && p2) {
            int mode2 = modeKey(p2);
            clickDual = mode2 != mode ? CK_DUAL_MIXED : p1->m_isUpsideDown != p2->m_isUpsideDown ? CK_DUAL_MIRROR : CK_DUAL_SAME;
            count(clickDual);
        }
        if (std::abs(p1->m_playerSpeed) >= 1.2f) count(CK_FAST_SPEED);
        if (midTick > 0.f) count(CK_MID_TICK);

        clickNow = kind;
        count(kind);
        if (down) g_pressKind = kind;
        g_lastKind = kind;
        g_lastDual = clickDual;
        g_lastTick = tickCount;
        if (buf.explain && kind >= 0) {
            auto const& info = rows()[kind];
            say("click kind: {}{}{}{}{}", info.name, clickDual >= 0 ? fmt::format(" + {}", rows()[clickDual].name) : std::string(),
                pressGap > 0 && down ? fmt::format(" ({}t after your last press)", pressGap) : std::string(),
                !down && g_lastHeld >= 0 ? fmt::format(" (held {}t)", g_lastHeld) : std::string(),
                clickLedgeTicks > 0 ? fmt::format(" ({}t left on the platform)", clickLedgeTicks) : std::string());
        }
        return kind;
    }

    void clickRelease(int heldTicks) {
        g_lastHeld = heldTicks;
        if (g_pressKind >= 0 && g_pressKind < CK_COUNT && !buf.autoReleased) {
            g_holds[g_pressKind].add(heldTicks);
        }
        g_lastReleaseTick = tickCount;
    }

    int clickCapTicks() {
        if (!lexiconOn()) return -1;
        int cap = clickNow >= 0 ? rows()[clickNow].profile.capTicks : -1;
        return cap > 0 ? st(cap) : -1;
    }

    // the ghost's hold after this press: your own median for this kind (4+ samples), else at least the kind's floor
    int clickHoldFor(int fallback) {
        if (!lexiconOn() || clickNow < 0 || fallback < 0) return fallback;
        auto const& holds = g_holds[clickNow];
        if (holds.count >= 4) return holds.pick(fallback, 50);
        int floor = rows()[clickNow].profile.holdFloor;
        return floor > 0 ? std::max(fallback, st(floor)) : fallback;
    }

    bool clickWantsCentre() {
        if (!lexiconOn() || clickNow < 0) return false;
        return rows()[clickNow].profile.centre || (clickDual >= 0 && rows()[clickDual].profile.centre);
    }

    bool clickWantsRobust() {
        if (!lexiconOn() || clickNow < 0) return false;
        return rows()[clickNow].profile.robust || (clickDual >= 0 && rows()[clickDual].profile.robust);
    }

    bool clickFpCare() {
        static int cachedTick = -1000000;
        static bool cached = true;
        if (tickCount != cachedTick) {
            cachedTick = tickCount;
            cached = Mod::get()->getSettingValue<bool>("click-fp-care");
        }
        return cached;
    }

    char const* clickName(int kind) {
        return kind >= 0 && kind < CK_COUNT ? rows()[kind].name.c_str() : "unknown click";
    }

    int clickWindowTag(int windowTicks) {
        if (windowTicks <= 0) return -1;
        // the width in 240-ticks, so the tag means the same at any tick rate
        float w240 = static_cast<float>(windowTicks) / std::max(0.25f, stepScale());
        return w240 <= 1.4f ? CK_FP_240 : w240 <= 2.4f ? CK_FP_120 : w240 <= 4.4f ? CK_FP_60 : w240 <= 8.4f ? CK_TIGHT : -1;
    }

    void clickSaved(int delay, int windowTicks, bool bestEffort) {
        if (clickNow >= 0) {
            ++g_stats[clickNow].saved;
            g_stats[clickNow].delaySum += static_cast<uint32_t>(std::max(0, delay));
        }
        if (bestEffort) count(CK_BEST_EFFORT);
        if (delay >= st(4)) count(CK_TIMING_EARLY);
        if (clickLedgeTicks > 0 && delay > 0) count(CK_LEDGE_HOLD);
        int tag = clickWindowTag(windowTicks);
        if (tag >= 0) {
            count(tag);
            ++g_stats[tag].saved;
        }
    }

    void clickNoSave(bool late) {
        if (clickNow >= 0) ++g_stats[clickNow].noSave;
        if (late) count(CK_TIMING_LATE);
    }

    void clickPassed() {
        count(CK_TIMING_ONTIME);
    }

    void clickPortal() {
        count(CK_PORTAL_CLICK);
    }

    void clickDeath() {
        if (g_lastKind < 0 || tickCount - g_lastTick > st(120)) return;
        ++g_stats[g_lastKind].deaths;
        if (g_lastDual >= 0) ++g_stats[g_lastDual].deaths;
        say("death {}t after a {}{}", tickCount - g_lastTick, rows()[g_lastKind].name,
            g_lastDual >= 0 ? fmt::format(" ({})", rows()[g_lastDual].name) : std::string());
        g_lastKind = -1;
    }

    void clickStatsReset() {
        for (auto& s : g_stats) s = {};
    }

    std::string clickSummaryLine() {
        // the five kinds you used most, for the console export
        std::vector<int> order;
        for (int i = 0; i < CK_COUNT; ++i) if (g_stats[i].seen > 0) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [](int a, int b) { return g_stats[a].seen > g_stats[b].seen; });
        std::string out = "clicks:";
        for (size_t i = 0; i < order.size() && i < 8; ++i) {
            auto const& s = g_stats[order[i]];
            out += fmt::format(" {} {}x (saved {}, died {})", rows()[order[i]].key, s.seen, s.saved, s.deaths);
            if (i + 1 < std::min<size_t>(order.size(), 8)) out += ",";
        }
        if (order.empty()) out += " none yet";
        return out;
    }

    std::string clickListMarkdown() {
        std::string md;
        md += "Every click is read before the buffer decides on it. The kind sets how long the ghost holds the button (it learns YOUR hold per kind), "
              "how far the click may be moved, and whether it gets the extra safety check and the middle of its safe window.\n\n";
        md += fmt::format("**Click catalogue: {}** - **frame-perfect care: {}** (Studio tab)\n\n", lexiconOn() ? "on" : "off", clickFpCare() ? "on" : "off");
        std::string lastMode;
        for (int i = 0; i < CK_COUNT; ++i) {
            auto const& info = rows()[i];
            if (info.mode != lastMode) {
                lastMode = info.mode;
                std::string head = info.mode;
                for (auto& c : head) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                if (head == "TAG") head = "WHAT THE SAVE WAS";
                md += fmt::format("\n## {}\n\n", head);
            }
            auto const& s = g_stats[i];
            std::string tune;
            if (info.profile.capTicks > 0) tune += fmt::format(" moved at most {}t.", info.profile.capTicks);
            if (info.profile.holdFloor > 0) tune += " held until landing.";
            if (info.profile.centre) tune += " centred.";
            if (info.profile.robust) tune += " safety check.";
            if (g_holds[i].count >= 4) tune += fmt::format(" your hold: {}t.", g_holds[i].pick(0, 50));
            std::string numbers = s.seen == 0 ? std::string("not seen yet")
                : fmt::format("seen **{}**, saved {}, no save {}, died after {}{}", s.seen, s.saved, s.noSave, s.deaths,
                    s.saved > 0 && info.mode != "tag" ? fmt::format(", avg +{:.1f}t", static_cast<double>(s.delaySum) / s.saved) : std::string());
            md += fmt::format("**{}** - {}.{}  \n<cy>{}</c>\n\n", info.name, info.what, tune, numbers);
        }
        md += "\nCounts are for this session. Explain inputs prints the kind of every click.";
        return md;
    }
}
