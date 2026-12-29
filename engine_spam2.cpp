#include "spam2.hpp"
#include "game_state.hpp"
#include "trigger_plan.hpp"

#include <array>
#include <cmath>
#include <chrono>
#include <deque>
#include <sstream>
#include <unordered_map>

// ALTERNATE ASSIST 2.0 (v1.68.0): see spam2.hpp.

namespace synca::spam2 {

    // ================================================================ settings
    ToggleInfo const TOGGLES[TOGGLE_COUNT] = {
        { "a2-on", "Alternate Assist 2.0 (fast)", true },
        { "a2-wave", "Wave alternate assist", true },
        { "a2-orb", "Orb alternate assist", true },
        { "a2-auto", "Automatic activation", true },
        { "a2-fallback", "Safe fallback (old planner)", true },
        { "a2-verify", "Ghost check when cheap", true },
        { "a2-adaptive", "Adaptive cadence", true },
        { "a2-gap", "Gap detection", true },
        { "a2-direction", "Direction awareness", true },
        { "a2-mini", "Mini-wave handling", true },
        { "a2-one-block", "One-block consistency", true },
        { "a2-narrow", "Narrow-gap consistency", true },
        { "a2-blue", "Blue orb assistance", true },
        { "a2-other-orbs", "Other orb types", true },
        { "a2-orb-spam", "Orb spam detection", true },
        { "a2-chain", "Orb sequence detection", true },
        { "a2-post-orb", "Post-orb direction", true },
        { "a2-end-hazard", "End-of-sequence hazards", true },
        { "a2-dual", "Dual-player handling", true },
        { "a2-hud", "Diagnostics on screen", false },
        { "a2-drive", "Drive the spam (plan is final)", true },
        { "a2-straight", "Straight spam (flat corridors)", true },
        { "a2-controlled", "Controlled spam (slanted corridors)", true },
        { "a2-hybrid", "Hybrid: 2.0 path + classic buffer", true },
        { "a2-fill", "Fill straight spam to target CPS", true },   // v1.83.0
        { "a2-intent", "Spam intent detection", true },             // v1.83.0
    };
    NumberInfo const NUMBERS[NUMBER_COUNT] = {
        { "a2-target-cps", "Target CPS", 6, 30, 16, 1, " cps" },
        { "a2-min-cps", "Minimum CPS", 4, 24, 12, 1, " cps" },
        { "a2-max-cps", "Maximum CPS", 6, 30, 18, 1, " cps" },
        { "a2-confidence", "Prediction confidence", 0, 100, 60, 5, "%" },
        { "a2-open-room", "Spam section below", 40, 400, 120, 10, "u" },
        { "a2-custom-hold", "Custom: hold share", 10, 90, 50, 5, "%" },
        { "a2-custom-cadence", "Custom: steady rhythm", 0, 30, 10, 1, "" },
        { "a2-custom-center", "Custom: stay centred", 0, 30, 10, 1, "" },
        { "a2-custom-margin", "Custom: wall margin", 0, 12, 2, 1, "u" },
        { "a2-horizon", "Plan length", 60, 240, 144, 12, "t" },
        { "a2-drift", "Drift (up and down)", 0, 100, 45, 5, "%" },
        { "a2-start-cps", "Straight spam starts at", 4, 30, 8, 1, " cps" },
    };

    namespace {
        Config g_cfg;
        bool g_loaded = false;
        int g_loadedAt = -1000000;

        struct Profile {
            float cadenceW = 1.f, centerW = 1.f, margin = 1.f, flatW = 0.f, holdPct = 50.f;
            bool doubles = false;
            int lead = 6;
        };

        Profile profileFor(int preset) {
            Profile p;
            switch (preset) {
                // v1.68.2: every pattern rides the MIDDLE of the corridor with short, even strokes (the owner's drawings: a tight zigzag on the
                // centre line that follows the corridor up and down slopes), they differ in how strict the rhythm, the centre and the strokes are
                // fields: rhythm, centre, wall margin (units), stroke shortness, hold share, doubles, lead
                case 0: p = { 1.0f, 1.5f, 2.0f, 0.6f, 50.f, false, 4 }; break;    // Normal alternating
                case 1: p = { 1.2f, 5.0f, 4.0f, 1.0f, 50.f, false, 8 }; break;    // Controlled alternating (v1.71.5: the middle, not the walls)
                case 2: p = { 0.6f, 2.5f, 2.0f, 1.2f, 50.f, true, 10 }; break;    // USKC controlled spam (quick direction changes, doubles)
                case 3: p = { 2.0f, 2.0f, 2.0f, 0.8f, 50.f, false, 6 }; break;    // Mesmerized alternating (a steady rhythm first)
                case 4: p = { 1.0f, 4.0f, 3.0f, 1.2f, 50.f, false, 8 }; break;    // One-block consistency
                case 5: p = { 0.6f, 4.0f, 1.5f, 1.5f, 50.f, true, 10 }; break;    // Narrow-gap consistency
                case 6: p = { 0.8f, 3.5f, 1.5f, 1.5f, 50.f, true, 10 }; break;    // Mini-wave consistency
                case 7: p = { 1.2f, 5.0f, 4.0f, 2.5f, 50.f, false, 4 }; break;    // Straight-wave spam (short, even strokes, in the middle)
                default: {
                    auto const& c = cfg();
                    p.cadenceW = c.customCadence / 10.f;
                    p.centerW = c.customCenter / 10.f;
                    p.margin = static_cast<float>(c.customMargin);
                    p.holdPct = static_cast<float>(c.customHold);
                    p.doubles = true;
                    p.lead = 8;
                }
            }
            auto const& c = cfg();
            if (!c.adaptive) p.cadenceW *= 2.5f;
            if (!c.gap) {
                p.margin = 0.f;
                p.centerW *= 0.3f;
            }
            if (!c.direction) p.lead = 0;
            // STRAIGHT FLY (gap centering) works WITH the spam: its strength pulls the zigzag to the middle harder
            if (studio.sfOn) p.centerW *= 1.f + studio.sfStrength / 100.f;
            return p;
        }

        // ---- the diagnostics
        struct Stats {
            int plans = 0, rescheduled = 0, passed = 0, fallbacks = 0, verifyFails = 0, noRoute = 0, lowConf = 0;
            int hybridOk = 0, hybridNo = 0;   // v1.76.1: 2.0 routes the classic ghost confirmed / refused
            int quickPlans = 0;               // v1.83.6: drive plans that needed quicker strokes to get through
            int candidates = 0, cycles = 0;
            float strokeStd = 0.f, pressStd = 0.f;
            double lastMs = 0.0, avgMs = 0.0;
            float corridor = -1.f, predictedY = 0.f, confidence = 100.f, error = 0.f;
            int dir = 0;
            std::string why, pattern;
            std::deque<int> delivered;   // ticks of delivered flips (effective CPS)
            int attempt = -1;
        };
        Stats g_stats;

        // ---- the live model check: one step of the real wave against the model
        float g_slope[2] = { 1.f, 1.9626f };   // normal 45 degrees; mini about 63 degrees (tan 63 = 1.96), measured live after   // normal, mini (vertical units per horizontal unit), measured
        bool g_driveActiveFlag = false;   // (mirrors the drive, for code above it)
        int g_lastFlipTick = -1000000, g_lastPressTick = -1000000;   // the game's own input (every planner starts from them)
        float g_lastX = 0.f, g_lastY = 0.f;
        bool g_lastHeld = false, g_haveLast = false;
        float g_floorY = -1e9f, g_ceilY = 1e9f;
        float g_errEma = 0.f;
        int g_verifyPenaltyUntil = -1000000;

        // ---- the level's orbs and portals (scanned once per level)
        struct Orb {
            CCRect rect;
            GameObjectType type;
        };
        std::vector<Orb> g_orbs;           // sorted by min x
        // v1.68.3: the level's own collision shapes (the shared hazard list counted no-touch hazards and passable blocks, and had no slopes)
        struct Geo {
            CCRect r;
            uint8_t kind = 0;   // 0 hazard, 1 solid block, 2 slope
            bool floorTop = true, uphill = true, hazard = false;
            bool poly = false;                 // v1.71.5: a rotated block / spike: its real oriented box (Mesmerized's walls are rotated tiles)
            std::array<CCPoint, 4> c {};
            GameObject* obj = nullptr;         // v1.76.0: the object (owned by the PlayLayer; the scan is dropped with the level)
            float px = 0.f, py = 0.f;          // its position at the scan (a different position now = it was moved)
            float radius = 0.f;                // v1.76.1: a ROUND hitbox (saws): the game collides with a circle, not the square around it
            bool safe = false;                 // v1.76.2: a block inside a D block: the wave may touch it anywhere (no head-on death)
        };
        std::vector<Geo> g_geo;            // sorted by middle x
        // v1.76.0 (M1): the scan is a picture of the level at its start; objects moved by triggers since then are followed apart
        std::unordered_map<GameObject*, int> g_geoIndex;   // object -> index in g_geo
        std::vector<int> g_movedIds;       // shapes seen away from their scanned place (checked at every corridor, wherever they went)
        std::vector<int> g_dynSerial;      // per shape: the corridor that already placed it as a moving shape
        int g_corrSerial = 0;
        float g_geoHalfW = 0.f;            // the widest half width (the search window)
        std::vector<float> g_portals;      // x of every portal that changes the wave's motion (mode, size, gravity, speed, mirror, teleport)
        PlayLayer* g_scannedLayer = nullptr;
        size_t g_scannedCount = 0;

        bool isPortal(GameObject* o) {
            switch (o->m_objectType) {
                case GameObjectType::InverseGravityPortal:
                case GameObjectType::NormalGravityPortal:
                case GameObjectType::ShipPortal:
                case GameObjectType::CubePortal:
                case GameObjectType::InverseMirrorPortal:
                case GameObjectType::NormalMirrorPortal:
                case GameObjectType::BallPortal:
                case GameObjectType::RegularSizePortal:
                case GameObjectType::MiniSizePortal:
                case GameObjectType::UfoPortal:
                case GameObjectType::DualPortal:
                case GameObjectType::SoloPortal:
                case GameObjectType::WavePortal:
                case GameObjectType::RobotPortal:
                case GameObjectType::TeleportPortal:
                case GameObjectType::SpiderPortal:
                case GameObjectType::SwingPortal:
                case GameObjectType::GravityTogglePortal:
                    return true;
                default: break;
            }
            int id = o->m_objectID;
            return id == 200 || id == 201 || id == 202 || id == 203 || id == 1334;   // speed portals
        }

        bool isOrb(GameObjectType t) {
            switch (t) {
                case GameObjectType::YellowJumpRing:
                case GameObjectType::PinkJumpRing:
                case GameObjectType::GravityRing:
                case GameObjectType::RedJumpRing:
                case GameObjectType::DropRing:
                case GameObjectType::GreenRing:
                case GameObjectType::SpiderOrb:
                case GameObjectType::DashRing:
                case GameObjectType::GravityDashRing:
                case GameObjectType::CustomRing:
                case GameObjectType::TeleportOrb:
                    return true;
                default: return false;
            }
        }

        void scanLevel(PlayLayer* layer) {
            size_t count = layer && layer->m_objects ? layer->m_objects->count() : 0;
            if (layer == g_scannedLayer && count == g_scannedCount) return;
            g_scannedLayer = layer;
            g_scannedCount = count;
            g_orbs.clear();
            g_portals.clear();
            g_geo.clear();
            g_geoIndex.clear();
            g_movedIds.clear();
            g_dynSerial.clear();
            g_geoHalfW = 0.f;
            if (!layer || !layer->m_objects) return;
            std::vector<CCRect> dBlocks;   // v1.76.2: D blocks (id 1755)
            for (auto* o : CCArrayExt<GameObject*>(layer->m_objects)) {
                if (!o) continue;
                auto type = o->m_objectType;
                if (o->m_objectID == 1755) {
                    dBlocks.push_back(o->getObjectRect());
                    continue;
                }
                auto orient = [&](Geo& g) {
                    float rot = std::fmod(std::abs(o->getObjectRotation()), 90.f);
                    if (rot > 0.5f && rot < 89.5f) {
                        o->updateOrientedBox();
                        if (auto* obb = o->getOrientedBox()) {
                            g.poly = true;
                            g.c = obb->m_corners;
                        }
                    }
                };
                if ((type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard) && !o->m_isNoTouch) {
                    auto r = o->getObjectRect();
                    if (r.size.width > 0.f && r.size.height > 0.f) {
                        Geo g { r, 0 };
                        if (o->m_objectRadius > 0.f) {
                            // v1.76.1: a saw is a circle (it used to be its square, and a spinning one the even bigger square its corners
                            // sweep: corridors of saws had "no full route" in the model)
                            float scale = std::max(std::abs(o->getScaleX()), std::abs(o->getScaleY()));
                            g.radius = o->m_objectRadius * (scale > 0.01f ? scale : 1.f);
                        }
                        else {
                            orient(g);
                        }
                        g.obj = o;
                        g.px = o->m_positionX;
                        g.py = o->m_positionY;
                        g_geo.push_back(g);
                    }
                    continue;
                }
                if ((type == GameObjectType::Solid || type == GameObjectType::Slope) && !o->m_isPassable) {
                    auto r = o->getObjectRect();
                    if (r.size.width <= 0.f || r.size.height <= 0.f) continue;
                    Geo g { r, static_cast<uint8_t>(type == GameObjectType::Slope ? 2 : 1) };
                    if (type != GameObjectType::Slope) orient(g);
                    if (type == GameObjectType::Slope) {
                        g.floorTop = o->slopeFloorTop();
                        g.uphill = o->m_slopeUphill;
                        g.hazard = o->m_slopeIsHazard;
                    }
                    g.obj = o;
                    g.px = o->m_positionX;
                    g.py = o->m_positionY;
                    g_geo.push_back(g);
                    continue;
                }
                if (isOrb(o->m_objectType)) {
                    auto r = o->getObjectRect();
                    if (r.size.width > 0.f && r.size.height > 0.f) g_orbs.push_back({ r, o->m_objectType });
                }
                else if (isPortal(o)) {
                    g_portals.push_back(o->getPositionX());
                }
            }
            std::sort(g_orbs.begin(), g_orbs.end(), [](Orb const& a, Orb const& b) { return a.rect.getMinX() < b.rect.getMinX(); });
            std::sort(g_portals.begin(), g_portals.end());
            std::sort(g_geo.begin(), g_geo.end(), [](Geo const& a, Geo const& b) { return a.r.getMidX() < b.r.getMidX(); });
            for (auto const& g : g_geo) g_geoHalfW = std::max({ g_geoHalfW, g.r.size.width * 0.5f, g.radius });
            if (!dBlocks.empty()) {
                // v1.76.2 D BLOCKS: a block that a D block touches is safe for the wave (it slides on any face, a head-on hit included)
                std::sort(dBlocks.begin(), dBlocks.end(), [](CCRect const& a, CCRect const& b) { return a.getMinX() < b.getMinX(); });
                float widest = 0.f;
                for (auto const& d : dBlocks) widest = std::max(widest, d.size.width);
                int marked = 0;
                for (auto& g : g_geo) {
                    if (g.kind != 1) continue;
                    CCRect grown(g.r.origin.x - 3.f, g.r.origin.y - 3.f, g.r.size.width + 6.f, g.r.size.height + 6.f);
                    auto it = std::lower_bound(dBlocks.begin(), dBlocks.end(), grown.getMinX() - widest, [](CCRect const& d, float v) { return d.getMinX() < v; });
                    for (; it != dBlocks.end() && it->getMinX() <= grown.getMaxX(); ++it) {
                        if (it->intersectsRect(grown)) {
                            g.safe = true;
                            ++marked;
                            break;
                        }
                    }
                }
                say("alternate assist 2.0: {} D blocks, {} blocks the wave may touch", dBlocks.size(), marked);
            }
            g_geoIndex.reserve(g_geo.size());
            for (size_t i = 0; i < g_geo.size(); ++i) if (g_geo[i].obj) g_geoIndex[g_geo[i].obj] = static_cast<int>(i);
            g_dynSerial.assign(g_geo.size(), -1);
        }

        // ---- the wave model
        struct WaveModel {
            float x0 = 0.f, y0 = 0.f, vx = 0.f, vy = 0.f;
            float upK = 1.f, downK = 1.f;   // v1.71.4: the mini wave climbs at 63.10 degrees and falls at 62.90 (the owner's measure)
            int holdSign = 1;
            bool held = false;
            float halfW = 4.f, halfH = 4.f;
            float floorY = -1e9f, ceilY = 1e9f;
            bool mini = false;
        };

        bool makeModel(PlayerObject* p, bool held, WaveModel& m, std::string& why) {
            if (!p || !p->m_isDart) {
                why = "not a wave";
                return false;
            }
            if (p->m_isSideways) {
                why = "a sideways wave is not modelled";
                return false;
            }
            float vx = buf.tickDx;
            if (std::abs(vx) < 0.05f || std::abs(vx) > 40.f) {
                why = "no speed measured yet";
                return false;
            }
            m.mini = p->m_vehicleSize < 1.f;
            m.x0 = p->getPositionX();
            m.y0 = p->getPositionY();
            m.vx = vx;
            m.vy = std::abs(vx) * g_slope[m.mini ? 1 : 0];
            if (!m.mini) {
                m.upK = std::tan(45.10f * 0.0174533f);
                m.downK = std::tan(44.90f * 0.0174533f);
            }
            if (m.mini) {
                float base = std::tan(63.0f * 0.0174533f);
                m.upK = std::tan(63.10f * 0.0174533f) / base;
                m.downK = std::tan(62.90f * 0.0174533f) / base;
            }
            m.holdSign = p->m_isUpsideDown ? -1 : 1;
            m.held = held;
            auto box = p->getObjectRect();
            m.halfW = std::max(1.f, box.size.width * 0.5f);
            m.halfH = std::max(1.f, box.size.height * 0.5f);
            m.floorY = g_floorY;
            m.ceilY = g_ceilY;
            return true;
        }

        // the corridor: per tick, the y ranges the wave's centre may not enter (the rects grown by its hitbox)
        // kind 0 = death (hazards, hazard slopes), 1 = a block or slope: the 2.2 wave slides along its top or bottom, its side kills
        struct Iv {
            float lo, hi;
            int id;
            uint8_t kind;
        };
        struct Corridor {
            int ticks = 0;
            std::vector<std::vector<Iv>> blocked;
            int portalAt = -1;
            float room = 1e9f;   // the narrowest gap around the wave's start height over the first part
            // v1.76.0 (M1): moving shapes inside this corridor
            int planned = 0;     // moved by the level's triggers (known ahead: when, how far, which easing)
            int guessed = 0;     // seen moving with no trigger that explains it (straight line from their speed, uncertain)
            int displaced = 0;   // moved earlier and standing still now (placed where they are)
            int firstGuess = -1; // the first tick a guessed shape is in the corridor (-1 none)
        };

        // the y span a shape blocks in the wave's x strip at wave x `x`, the shape moved by (ox, oy); spin = it turns (its scanned
        // orientation is not known any more: the square its corners can sweep is used). false = the strip misses it
        bool shapeSpan(Geo const& g, float ox, float oy, bool spin, float x, WaveModel const& m, float& lo, float& hi, float grow = 1.f) {
            float xa = x - m.halfW, xb = x + m.halfW;
            if (g.radius > 0.f) {
                // a circle (turning does not change it): its height over the part of the strip closest to its centre
                float cx = g.r.getMidX() + ox, cy = g.r.getMidY() + oy;
                float rad = g.radius * grow;
                float dx = std::max(0.f, std::max(xa - cx, cx - xb));
                if (dx >= rad) return false;
                float half = std::sqrt(rad * rad - dx * dx);
                lo = cy - half;
                hi = cy + half;
                return true;
            }
            if (std::abs(grow - 1.f) > 1e-3f) {
                // v1.76.2 (M2) a scaled shape: its box grown about its centre (a turned or slanted one: the square its corners sweep)
                float cx = g.r.getMidX() + ox, cy = g.r.getMidY() + oy;
                float hw = g.r.size.width * 0.5f * grow, hh = g.r.size.height * 0.5f * grow;
                if (spin || g.poly || g.kind == 2) hw = hh = std::hypot(hw, hh);
                if (cx + hw < xa || cx - hw > xb) return false;
                lo = cy - hh;
                hi = cy + hh;
                return true;
            }
            if (spin) {
                float cx = g.r.getMidX() + ox, cy = g.r.getMidY() + oy;
                float d = 0.5f * std::hypot(g.r.size.width, g.r.size.height);
                if (cx + d < xa || cx - d > xb) return false;
                lo = cy - d;
                hi = cy + d;
                return true;
            }
            if (g.r.getMaxX() + ox < xa || g.r.getMinX() + ox > xb) return false;
            lo = g.r.getMinY() + oy;
            hi = g.r.getMaxY() + oy;
            if (g.poly) {
                // the oriented box cut by the wave's x strip: the lowest and highest point of it inside the strip
                float ylo = 1e9f, yhi = -1e9f;
                for (int k = 0; k < 4; ++k) {
                    CCPoint p = g.c[k], q = g.c[(k + 1) % 4];
                    p.x += ox;
                    p.y += oy;
                    q.x += ox;
                    q.y += oy;
                    if (p.x >= xa && p.x <= xb) {
                        ylo = std::min(ylo, p.y);
                        yhi = std::max(yhi, p.y);
                    }
                    for (float sx : { xa, xb }) {
                        if ((p.x - sx) * (q.x - sx) < 0.f) {
                            float u = (sx - p.x) / (q.x - p.x);
                            float y = p.y + u * (q.y - p.y);
                            ylo = std::min(ylo, y);
                            yhi = std::max(yhi, y);
                        }
                    }
                }
                if (ylo > yhi) return false;   // the strip misses the box at this tick
                lo = ylo;
                hi = yhi;
            }
            else if (g.kind == 2) {
                // a slope: only the triangle under (or over) its diagonal is solid; over the wave's width the highest (lowest) point counts
                float w = std::max(1.f, g.r.size.width), h = g.r.size.height;
                float minX = g.r.getMinX() + ox, minY = g.r.getMinY() + oy, maxY = g.r.getMaxY() + oy;
                auto surface = [&](float xs) {
                    float f = std::clamp((xs - minX) / w, 0.f, 1.f);
                    return g.uphill ? minY + f * h : maxY - f * h;
                };
                float sA = surface(xa), sB = surface(xb);
                if (g.floorTop) hi = std::max(sA, sB);
                else lo = std::min(sA, sB);
            }
            return true;
        }

        // v1.71.4: a slope is a wall for the plan (the ghost said no to routes that rode them: 226 of 390 plans in Mesmerized)
        uint8_t ivKind(Geo const& g) {
            if (g.kind == 1 && g.safe) return 3;   // v1.76.2: inside a D block
            return g.kind == 0 || g.kind == 2 ? 0 : 1;
        }

        // a shape that stands still (maybe moved away from its scanned place), every tick of the corridor whose strip meets it
        void placeStill(int id, float ox, float oy, WaveModel const& m, Corridor& c) {
            auto const& g = g_geo[static_cast<size_t>(id)];
            float hw = std::max(g.r.size.width * 0.5f, g.radius);
            float rx0 = g.r.getMidX() - hw + ox - m.halfW, rx1 = g.r.getMidX() + hw + ox + m.halfW;
            float t0f = (rx0 - m.x0) / m.vx - 1.f, t1f = (rx1 - m.x0) / m.vx - 1.f;
            if (t0f > t1f) std::swap(t0f, t1f);
            int t0 = std::max(0, static_cast<int>(std::floor(t0f))), t1 = std::min(c.ticks - 1, static_cast<int>(std::ceil(t1f)));
            for (int t = t0; t <= t1; ++t) {
                float lo, hi;
                if (!shapeSpan(g, ox, oy, false, m.x0 + m.vx * (t + 1), m, lo, hi)) continue;
                c.blocked[static_cast<size_t>(t)].push_back({ lo - m.halfH, hi + m.halfH, id, ivKind(g) });
            }
        }

        bool displacedNow(Geo const& g, float& ox, float& oy) {
            if (!g.obj) return false;
            ox = g.obj->m_positionX - g.px;
            oy = g.obj->m_positionY - g.py;
            return std::abs(ox) > 0.01f || std::abs(oy) > 0.01f;
        }

        void noteMoved(int id) {
            if (std::find(g_movedIds.begin(), g_movedIds.end(), id) == g_movedIds.end()) {
                if (g_movedIds.size() > 2048) g_movedIds.erase(g_movedIds.begin());
                g_movedIds.push_back(id);
            }
        }

        // v1.76.0 (M1) THE MOVING SHAPES: the corridor used to be the level as it was scanned at its start, so a block or spike moved by a
        // trigger stood where it began. Now: a shape the level's triggers will move follows its trigger plan tick by tick (when, how far,
        // easing, toggled off); a shape seen moving with no trigger behind it goes on in a straight line from its measured speed (counted as
        // a guess: the confidence report pays for it); a shape that moved earlier and stands still is placed where it stands now.
        void addMovers(PlayLayer* layer, WaveModel const& m, Corridor& c) {
            if (g_geo.empty() || g_dynSerial.size() != g_geo.size()) return;
            int serial = g_corrSerial;
            float stripLo = std::min(m.x0, m.x0 + m.vx * (c.ticks + 1)) - m.halfW - 400.f;
            float stripHi = std::max(m.x0, m.x0 + m.vx * (c.ticks + 1)) + m.halfW + 400.f;
            auto* p1 = layer ? layer->m_player1 : nullptr;
            // 1) trigger plans (the same call as the mover collection: one cached answer per tick)
            if (p1 && tp::ready()) {
                auto const& plans = tp::plansNear(p1->getPosition().x, p1->getPosition().y, buf.tickDx, static_cast<double>(st(240)),
                    static_cast<long long>(tickCount));
                for (auto const& plan : plans) {
                    auto found = g_geoIndex.find(plan.object);
                    if (found == g_geoIndex.end()) continue;   // not a shape that collides
                    int id = found->second;
                    auto const& g = g_geo[static_cast<size_t>(id)];
                    if (g_dynSerial[static_cast<size_t>(id)] == serial) continue;
                    g_dynSerial[static_cast<size_t>(id)] = serial;
                    noteMoved(id);
                    ++c.planned;
                    // coarse pass every 6 ticks: only the ticks where the shape can be near the wave's strip are evaluated exactly
                    double lastX = plan.x0;
                    for (int t = 0; t < c.ticks; ++t) {
                        float wx = m.x0 + m.vx * (t + 1);
                        if (t % 6 == 0) {
                            double ry, rr;
                            bool off;
                            tp::evaluate(plan, std::min(c.ticks, t + 6), lastX, ry, rr, off);
                        }
                        float reachX = 0.5f * std::hypot(g.r.size.width, g.r.size.height) + m.halfW + 240.f;   // ("near" is a Windows macro)
                        float objX = static_cast<float>(lastX) + (g.r.getMidX() - g.px);
                        float objNow = g.obj ? g.obj->m_positionX + (g.r.getMidX() - g.px) : objX;
                        if (std::abs(objX - wx) > reachX && std::abs(objNow - wx) > reachX) continue;
                        double x, y, rot, sx, sy;
                        bool off = false;
                        tp::evaluateFull(plan, t + 1, x, y, rot, sx, sy, off);
                        if (off) continue;
                        float ox = static_cast<float>(x) - g.px, oy = static_cast<float>(y) - g.py;
                        bool spin = std::abs(std::remainder(rot - plan.rot0, 360.0)) > 0.5;
                        // v1.76.2 (M2): a scale trigger's growth (the larger axis, so the shape is never drawn too small)
                        float grow = 1.f;
                        if (plan.scales) {
                            double gx = std::abs(plan.sx0) > 1e-4 ? std::abs(sx / plan.sx0) : 1.0, gy = std::abs(plan.sy0) > 1e-4 ? std::abs(sy / plan.sy0) : 1.0;
                            grow = static_cast<float>(std::max(gx, gy));
                        }
                        float lo, hi;
                        if (!shapeSpan(g, ox, oy, spin, wx, m, lo, hi, grow)) continue;
                        c.blocked[static_cast<size_t>(t)].push_back({ lo - m.halfH, hi + m.halfH, id, ivKind(g) });
                    }
                }
            }
            // 2) seen moving this tick, no trigger plan: a straight line from the measured speed (the uncertain kind)
            for (auto* object : movingNow) {
                auto w = watched.find(object);   // v1.77.3: first, so an object of a left level is never read
                if (w == watched.end() || tickCount - w->second.movedTick > 1) continue;
                auto found = g_geoIndex.find(object);
                if (found == g_geoIndex.end()) continue;
                int id = found->second;
                if (static_cast<size_t>(id) >= g_dynSerial.size() || static_cast<size_t>(id) >= g_geo.size()) continue;
                if (g_dynSerial[static_cast<size_t>(id)] == serial) continue;
                auto const& g = g_geo[static_cast<size_t>(id)];
                if (object->m_positionX < stripLo || object->m_positionX > stripHi) continue;
                g_dynSerial[static_cast<size_t>(id)] = serial;
                noteMoved(id);
                ++c.guessed;
                float ox0 = object->m_positionX - g.px, oy0 = object->m_positionY - g.py;
                bool spin = std::abs(w->second.vrot) > 0.01;
                int hold = st(60);   // past 0.25 s a straight-line guess is worth nothing: the shape stays where the guess ended
                for (int t = 0; t < c.ticks; ++t) {
                    int k = std::min(t + 1, hold);
                    float ox = ox0 + static_cast<float>(w->second.vx) * k, oy = oy0 + static_cast<float>(w->second.vy) * k;
                    float lo, hi;
                    if (!shapeSpan(g, ox, oy, spin, m.x0 + m.vx * (t + 1), m, lo, hi)) continue;
                    c.blocked[static_cast<size_t>(t)].push_back({ lo - m.halfH, hi + m.halfH, id, ivKind(g) });
                    if (c.firstGuess < 0 || t < c.firstGuess) c.firstGuess = t;
                }
            }
            // 3) moved earlier, standing still now: where it stands
            for (int id : g_movedIds) {
                if (id < 0 || static_cast<size_t>(id) >= g_geo.size() || g_dynSerial[static_cast<size_t>(id)] == serial) continue;
                auto const& g = g_geo[static_cast<size_t>(id)];
                if (!g.obj || g.obj->m_positionX < stripLo || g.obj->m_positionX > stripHi) continue;
                g_dynSerial[static_cast<size_t>(id)] = serial;
                ++c.displaced;
                placeStill(id, g.obj->m_positionX - g.px, g.obj->m_positionY - g.py, m, c);
            }
        }

        void addGeometry(WaveModel const& m, Corridor& c) {
            if (g_geo.empty()) return;
            bool track = g_dynSerial.size() == g_geo.size();
            float xa = std::min(m.x0, m.x0 + m.vx * (c.ticks + 1)), xb = std::max(m.x0, m.x0 + m.vx * (c.ticks + 1));
            float reach = g_geoHalfW + m.halfW + 2.f;
            auto it = std::lower_bound(g_geo.begin(), g_geo.end(), xa - reach, [](Geo const& g, float x) { return g.r.getMidX() < x; });
            for (; it != g_geo.end() && it->r.getMidX() < xb + reach; ++it) {
                auto const& g = *it;
                int id = static_cast<int>(it - g_geo.begin());
                if (track && g_dynSerial[static_cast<size_t>(id)] == g_corrSerial) continue;   // placed as a moving shape already
                float ox = 0.f, oy = 0.f;
                if (track && displacedNow(g, ox, oy)) {
                    // moved since the scan (by a trigger before the plans could see it): where it is now, and remembered
                    g_dynSerial[static_cast<size_t>(id)] = g_corrSerial;
                    noteMoved(id);
                    ++c.displaced;
                    placeStill(id, ox, oy, m, c);
                    continue;
                }
                float hw = std::max(g.r.size.width * 0.5f, g.radius);
                float rx0 = g.r.getMidX() - hw - m.halfW, rx1 = g.r.getMidX() + hw + m.halfW;
                if (rx1 < xa || rx0 > xb) continue;
                placeStill(id, 0.f, 0.f, m, c);
            }
        }
        void buildCorridor(PlayLayer* layer, WaveModel const& m, int ticks, Corridor& c) {
            ensureHazards(layer);
            scanLevel(layer);
            c.ticks = ticks;
            c.blocked.assign(static_cast<size_t>(ticks), {});
            // a portal inside the plan: the model stops there (speed, size, gravity or mode change)
            float xEnd = m.x0 + m.vx * ticks;
            for (float px : g_portals) {
                bool ahead = m.vx > 0.f ? (px > m.x0 + 2.f && px < xEnd) : (px < m.x0 - 2.f && px > xEnd);
                if (ahead) {
                    int at = static_cast<int>((px - m.x0) / m.vx);
                    if (c.portalAt < 0 || at < c.portalAt) c.portalAt = at;
                }
            }
            if (c.portalAt >= 0) {
                c.ticks = std::max(1, c.portalAt);
                c.blocked.resize(static_cast<size_t>(c.ticks));
            }
            // a mini wave squeezes through more: its hitbox is already the small one, nothing else to do; the one-block and narrow
            // consistency options keep the corridor exact (no extra safety in x)
            ++g_corrSerial;
            addMovers(layer, m, c);
            addGeometry(m, c);
            // the room around the start height in the first 60 ticks (the eligibility of a spam section, and the diagnostics)
            int look = std::min(c.ticks, st(60));
            for (int t = 0; t < look; ++t) {
                float below = -1e9f, above = 1e9f;
                for (auto const& iv : c.blocked[static_cast<size_t>(t)]) {
                    float lo = iv.lo, hi = iv.hi;
                    if (hi <= m.y0) below = std::max(below, hi);
                    else if (lo >= m.y0) above = std::min(above, lo);
                    else {
                        below = above = m.y0;   // the start height itself is blocked there: the route has to leave it
                    }
                }
                if (m.floorY > -1e8f) below = std::max(below, m.floorY);
                if (m.ceilY < 1e8f) above = std::min(above, m.ceilY);
                if (below > -1e8f && above < 1e8f) c.room = std::min(c.room, above - below);
            }
        }

        // ---- the beam search
        struct PlanIn {
            std::vector<int> fixed;   // flips that are already decided (queued edges)
            int ticks = 120;
            int minGap = 3;           // fewest ticks between two flips
            int minPress = 8;         // fewest ticks between two presses (the max CPS)
            int period = 15;          // the target press period (the target CPS)
            int edgeLo = -1, edgeHi = -1;   // the next free flip must be inside this window (one edge of yours), -1 = free
            float drift = 0.f;        // 0..1: how far the zigzag's line wanders up and down through the gap
            std::vector<int> prev;    // v1.70.0: the flips of the plan in force (relative): a new plan stays close to it (no flip-flopping)
            bool hardCadence = false; // v1.70.0: the drive: no press closer than minPress even in doubles patterns
            // v1.83.0 ALTITUDE BALANCE: with no floor or no ceiling ahead (open space) the zigzag is held around this height (where
            // the spam started), so even strokes cannot add up to a slow climb or fall. NAN = off
            float anchorY = NAN;
            bool hug = false;   // v1.83.7: controlled spam follows the nearer slope (a tight path) instead of the middle of a wide gap
            // v1.70.0: how long ago the game's input last flipped / was last pressed (-1 = long ago). A plan used to start as if the last
            // press were long ago, so its FIRST press could follow the real last press at once: re-planning every few ticks gave 20-30 CPS
            int sinceFlip0 = -1, sincePress0 = -1;
        };
        struct PlanOut {
            bool survives = false;
            int reach = 0;
            std::vector<int> flips;
            float cost = 0.f;
            float minClear = 1e9f;
            double ms = 0.0;
            int edgeAt = -1;
            float endY = 0.f;
            // v1.76.0 (M1): the candidates that lived to the end were scored on the whole future trajectory
            int candidates = 0;       // distinct surviving routes compared
            int cycles = 0;           // press / release pairs in the chosen route
            float strokeStd = 0.f;    // smoothness: how uneven its strokes are (ticks)
            float pressStd = 0.f;     // timing consistency: how far its press intervals stray from the target period (ticks)
        };
        struct Node {
            float y = 0.f, y2 = 0.f;
            float cost = 0.f, minClear = 1e9f;
            int trace = -1;
            int16_t sinceFlip = 0, sincePress = 0, lastHold = 0;
            bool held = false, pressed = false, edgeDone = false;
        };
        struct FlipRec {
            int tick;
            int prev;
        };

        // the move of one tick against the shapes: a hazard kills; a block or slope the wave already runs along (it was there the tick
        // before) is slid on (top or bottom, whichever side the wave came from); a block face met head on kills
        float resolveMove(float yPrev, float y, std::vector<Iv> const& now, std::vector<Iv> const* before, bool& dead, bool& slid) {
            for (int pass = 0; pass < 2; ++pass) {
                bool moved = false;
                for (auto const& iv : now) {
                    if (!(y > iv.lo && y < iv.hi)) continue;
                    if (iv.kind == 0) {
                        dead = true;
                        return y;
                    }
                    bool was = before == nullptr;
                    if (before) {
                        for (auto const& b : *before) {
                            if (b.id == iv.id) {
                                was = true;
                                break;
                            }
                        }
                    }
                    if (!was && iv.kind != 3) {   // (kind 3: a block inside a D block, met head on: slid on, not a death)
                        dead = true;
                        return y;
                    }
                    y = std::abs(yPrev - iv.hi) <= std::abs(yPrev - iv.lo) ? iv.hi : iv.lo;
                    slid = true;
                    moved = true;
                }
                if (!moved) break;
            }
            for (auto const& iv : now) {
                if (y > iv.lo + 0.01f && y < iv.hi - 0.01f) {
                    dead = true;
                    break;
                }
            }
            return y;
        }

        float clearanceAt(std::vector<Iv> const& blocked, float y, bool& dead, float& gapLo, float& gapHi) {
            float clear = 1e9f;
            gapLo = -1e9f;
            gapHi = 1e9f;
            for (auto const& iv : blocked) {
                float lo = iv.lo, hi = iv.hi;
                if (y > lo + 0.01f && y < hi - 0.01f) {
                    dead = true;
                    return 0.f;
                }
                if (y <= lo) {
                    clear = std::min(clear, lo - y);
                    gapHi = std::min(gapHi, lo);
                }
                else {
                    clear = std::min(clear, y - hi);
                    gapLo = std::max(gapLo, hi);
                }
            }
            return clear;
        }

        PlanOut planWave(WaveModel const& m, Corridor const& c, WaveModel const* m2, Corridor const* c2, PlanIn const& in, Profile const& prof) {
            auto started = std::chrono::steady_clock::now();
            PlanOut out;
            int H = std::min(in.ticks, c.ticks);
            if (c2) H = std::min(H, c2->ticks);
            // A wider beam avoids pruning the only route that clears a later slope or block.
            constexpr size_t WIDTH = 96;
            std::vector<FlipRec> recs;
            recs.reserve(512);
            std::vector<Node> cur, next;
            cur.reserve(WIDTH * 2 + 4);
            next.reserve(WIDTH * 2 + 4);
            Node start;
            start.y = m.y0;
            start.y2 = m2 ? m2->y0 : 0.f;
            start.held = m.held;
            start.sinceFlip = static_cast<int16_t>(in.sinceFlip0 >= 0 ? std::min(in.sinceFlip0, 400) : 40);
            start.sincePress = static_cast<int16_t>(in.sincePress0 >= 0 ? std::min(in.sincePress0, 400) : 40);
            start.pressed = in.sincePress0 >= 0 && in.sincePress0 < 400;
            cur.push_back(start);
            int lastFixed = in.fixed.empty() ? -1 : *std::max_element(in.fixed.begin(), in.fixed.end());
            // v1.83.0: the wall margin grows with the speed (one tick of vertical movement is bigger at 4x than at 1x)
            float marginU = std::max(0.f, prof.margin) + 0.5f * std::abs(m.vy);
            float targetHold = in.period * prof.holdPct / 100.f;
            Node bestDead;
            int bestDeadT = -1;
            // v1.76.0: the "one node per key" table: a fixed open-addressing table reused every tick (it was an unordered_map rebuilt
            // every tick of every plan: thousands of small allocations a plan)
            struct Slot {
                uint64_t key;
                uint32_t gen;
                uint32_t idx;
            };
            static std::array<Slot, 1024> table {};
            static uint32_t gen = 0;
            auto seenFind = [&](uint64_t key, size_t& idx) -> Slot* {
                size_t h = static_cast<size_t>((key * 0x9E3779B97F4A7C15ull) >> 54) & 1023u;
                for (size_t probe = 0; probe < 1024; ++probe, h = (h + 1) & 1023u) {
                    auto& s = table[h];
                    if (s.gen != gen) return &s;   // free slot: not found
                    if (s.key == key) {
                        idx = s.idx;
                        return nullptr;
                    }
                }
                return nullptr;   // (never: at most 2 * WIDTH + 2 keys a tick in 1024 slots)
            };
            auto step = [&](Node n, bool flip, int t, bool fixedFlip) -> bool {
                if (flip) {
                    if (!fixedFlip) {
                        if (n.sinceFlip < in.minGap) return false;
                        if (!n.held && n.pressed && n.sincePress < in.minPress) return false;
                    }
                    if (n.held) {   // a release: how long the hold was
                        n.cost += prof.cadenceW * 0.08f * std::abs(n.sinceFlip - targetHold);
                        n.lastHold = n.sinceFlip;
                    }
                    else {          // a press: the rhythm of the presses
                        if (n.pressed) n.cost += prof.cadenceW * 0.15f * std::abs(n.sincePress - in.period);
                        n.sincePress = 0;
                        n.pressed = true;
                    }
                    n.cost += 0.3f;
                    // CONTINUITY: near the start a flip far from the plan in force costs a little (the pattern does not jump between two solutions)
                    // v1.76.0: over the whole horizon (weaker past the first 48 ticks): a re-plan bends the plan in force instead of
                    // replacing it (prev is ascending: a binary search, not a loop over every flip)
                    if (!in.prev.empty() && !fixedFlip) {
                        auto at = std::lower_bound(in.prev.begin(), in.prev.end(), t);
                        int dmin = 99;
                        if (at != in.prev.end()) dmin = std::min(dmin, *at - t);
                        if (at != in.prev.begin()) dmin = std::min(dmin, t - *(at - 1));
                        n.cost += (t < 48 ? 0.15f : 0.06f) * std::min(dmin, 8);
                    }
                    n.held = !n.held;
                    n.sinceFlip = 0;
                    recs.push_back({ t, n.trace });
                    n.trace = static_cast<int>(recs.size()) - 1;
                    if (!fixedFlip && in.edgeLo >= 0 && !n.edgeDone) {
                        n.edgeDone = true;
                        n.cost += 0.6f * static_cast<float>(t - in.edgeLo);
                    }
                }
                auto move = [&](float y, WaveModel const& mm) {
                    y += (n.held ? mm.upK : -mm.downK) * mm.holdSign * mm.vy;
                    if (mm.floorY > -1e8f) y = std::max(y, mm.floorY);
                    if (mm.ceilY < 1e8f) y = std::min(y, mm.ceilY);
                    return y;
                };
                bool dead = false, slid = false;
                {
                    float prev = n.y;
                    n.y = resolveMove(prev, move(n.y, m), c.blocked[static_cast<size_t>(t)], t > 0 ? &c.blocked[static_cast<size_t>(t - 1)] : nullptr, dead, slid);
                }
                float gLo = -1e9f, gHi = 1e9f;
                float clear = dead ? 0.f : clearanceAt(c.blocked[static_cast<size_t>(t)], n.y, dead, gLo, gHi);
                if (m2 && c2 && !dead) {
                    float prev = n.y2;
                    n.y2 = resolveMove(prev, move(n.y2, *m2), c2->blocked[static_cast<size_t>(t)], t > 0 ? &c2->blocked[static_cast<size_t>(t - 1)] : nullptr, dead, slid);
                    float g2Lo, g2Hi;
                    if (!dead) clear = std::min(clear, clearanceAt(c2->blocked[static_cast<size_t>(t)], n.y2, dead, g2Lo, g2Hi));
                }
                if (slid) n.cost += 0.4f;   // sliding is allowed, a zigzag in the air is nicer
                if (dead) {
                    if (t > bestDeadT) {
                        bestDeadT = t;
                        bestDead = n;
                    }
                    return false;
                }
                if (clear < marginU) n.cost += prof.centerW * (marginU - clear) * (marginU - clear) / std::max(0.5f, marginU);
                if (gLo > -1e8f && gHi < 1e8f) {
                    // DIRECTION: the middle of the gap pulls a little, more so in the ticks ahead of a narrowing (the lead)
                    float mid = (gLo + gHi) * 0.5f, half = std::max(1.f, (gHi - gLo) * 0.5f);
                    // DRIFT: the line the zigzag follows wanders up and down through the gap (a long wave over the level, the same at every
                    // re-plan because it is tied to the level's x), so the spam goes up and down instead of sitting flat on the centre
                    float x = m.x0 + m.vx * (t + 1);
                    float wander = in.drift * std::max(0.f, half - 6.f) * std::sin(x * 0.0262f);   // one swing every 240 units (8 blocks)
                    float hugOff = marginU + 8.f;
                    if (in.hug && half > hugOff * 1.5f) {
                        // HUG: the line sits a safe margin off the nearer slope (the tight controlled path), not in the empty middle
                        float line = (n.y - gLo < gHi - n.y) ? gLo + hugOff : gHi - hugOff;
                        float d = (n.y - line) / 15.f;
                        n.cost += prof.centerW * 0.6f * d * d;
                    }
                    else {
                        float d = (n.y - (mid + wander)) / half;
                        n.cost += prof.centerW * 0.6f * d * d;
                    }
                }
                else if (!std::isnan(in.anchorY)) {
                    // open on one side or both: the start height pulls (half a block off costs like the edge of a gap)
                    float d = (n.y - in.anchorY) / 15.f;
                    n.cost += 0.6f * d * d;
                }
                // SHORT, EVEN STROKES: a stroke longer than its share of the rhythm costs a little more every tick (a slope still gets its long
                // strokes when the centre needs them, a flat corridor gets the tight zigzag)
                if (prof.flatW > 0.f) {
                    float share = n.held ? prof.holdPct / 100.f : 1.f - prof.holdPct / 100.f;
                    float stroke = std::max(2.f, in.period * share);
                    if (n.sinceFlip > stroke) n.cost += prof.flatW * 0.12f * (n.sinceFlip - stroke);
                }
                n.minClear = std::min(n.minClear, clear);
                ++n.sinceFlip;
                ++n.sincePress;
                if (n.sinceFlip > 400) n.sinceFlip = 400;
                if (n.sincePress > 400) n.sincePress = 400;
                // one node per (input, height, stroke length, edge used): the cheapest
                uint64_t key = (static_cast<uint64_t>(n.held) << 63) | (static_cast<uint64_t>(n.edgeDone) << 62) |
                    (static_cast<uint64_t>(static_cast<int64_t>(std::floor(n.y * 0.5f)) & 0xFFFFFF) << 24) |
                    (static_cast<uint64_t>(std::min<int>(n.sinceFlip, 60) / 3) << 8) | static_cast<uint64_t>(std::min<int>(n.sincePress, 60) / 6);
                size_t idx = 0;
                if (Slot* free = seenFind(key, idx)) {
                    *free = { key, gen, static_cast<uint32_t>(next.size()) };
                    next.push_back(n);
                }
                else if (idx < next.size()) {
                    if (next[idx].cost > n.cost) next[idx] = n;
                }
                else {
                    next.push_back(n);
                }
                return true;
            };
            int t = 0;
            for (; t < H; ++t) {
                next.clear();
                if (++gen == 0) {   // wrapped: every slot looks used by generation 0, clear them once
                    table.fill({});
                    gen = 1;
                }
                bool fixedHere = std::find(in.fixed.begin(), in.fixed.end(), t) != in.fixed.end();
                for (auto const& n : cur) {
                    if (fixedHere) {
                        step(n, true, t, true);
                        continue;
                    }
                    bool windowOpen = in.edgeLo < 0 || n.edgeDone || t >= in.edgeLo;
                    bool mustFlip = in.edgeLo >= 0 && !n.edgeDone && t >= in.edgeHi;
                    if (!mustFlip) step(n, false, t, false);
                    if (t > lastFixed && windowOpen) step(n, true, t, false);
                }
                if (next.empty()) break;
                if (next.size() > WIDTH) {
                    std::nth_element(next.begin(), next.begin() + WIDTH, next.end(), [](Node const& a, Node const& b) { return a.cost < b.cost; });
                    next.resize(WIDTH);
                }
                std::swap(cur, next);
            }
            Node const* best = nullptr;
            // v1.76.0 (M1) THE CANDIDATES: the routes alive at the end of the horizon are compared on their whole future trajectory, not
            // only on the running cost: collision risk (the closest they come to a wall), smoothness (even strokes), timing consistency
            // (press intervals on the target period). Up to 8 distinct routes (different flip ticks) are scored.
            auto metrics = [&](Node const& n, int& cycles, float& strokeStd, float& pressStd) {
                std::vector<int> f;
                for (int r = n.trace; r >= 0; r = recs[static_cast<size_t>(r)].prev) f.push_back(recs[static_cast<size_t>(r)].tick);
                std::reverse(f.begin(), f.end());
                bool held = m.held;
                int presses = 0, releasesAfterPress = 0, lastPress = -1;
                double sS = 0.0, sS2 = 0.0, sP = 0.0;
                int nS = 0, nP = 0;
                for (size_t i = 0; i < f.size(); ++i) {
                    held = !held;
                    if (i > 0) {
                        double len = f[i] - f[i - 1];
                        sS += len;
                        sS2 += len * len;
                        ++nS;
                    }
                    if (held) {
                        if (lastPress >= 0) {
                            double d = (f[i] - lastPress) - in.period;
                            sP += d * d;
                            ++nP;
                        }
                        lastPress = f[i];
                        ++presses;
                    }
                    else if (presses > 0) {
                        ++releasesAfterPress;
                    }
                }
                cycles = std::min(presses, releasesAfterPress);
                strokeStd = nS > 1 ? static_cast<float>(std::sqrt(std::max(0.0, sS2 / nS - (sS / nS) * (sS / nS)))) : 0.f;
                pressStd = nP > 0 ? static_cast<float>(std::sqrt(sP / nP)) : 0.f;
            };
            float bestScore = 1e30f;
            if (t >= H && !cur.empty()) {
                out.survives = true;
                out.reach = H;
                std::vector<Node const*> pool;
                for (auto const& n : cur) {
                    if (in.edgeLo >= 0 && !n.edgeDone) continue;
                    pool.push_back(&n);
                }
                if (pool.empty()) for (auto const& n : cur) pool.push_back(&n);
                std::sort(pool.begin(), pool.end(), [](Node const* a, Node const* b) { return a->cost < b->cost; });
                std::vector<int> traces;
                float safe = std::max(2.f, marginU + 2.f);
                for (auto const* n : pool) {
                    if (traces.size() >= 8) break;
                    if (std::find(traces.begin(), traces.end(), n->trace) != traces.end()) continue;   // the same route (same flips)
                    traces.push_back(n->trace);
                    int cycles;
                    float sStd, pStd;
                    metrics(*n, cycles, sStd, pStd);
                    float risk = std::max(0.f, safe - n->minClear);
                    float score = n->cost + 1.5f * risk * risk + 0.04f * prof.flatW * sStd + 0.08f * prof.cadenceW * pStd;
                    if (score < bestScore) {
                        bestScore = score;
                        best = n;
                        out.cycles = cycles;
                        out.strokeStd = sStd;
                        out.pressStd = pStd;
                    }
                }
                out.candidates = static_cast<int>(traces.size());
            }
            else {
                out.reach = std::max(0, bestDeadT);
                if (bestDeadT >= 0) {
                    best = &bestDead;
                    metrics(bestDead, out.cycles, out.strokeStd, out.pressStd);
                }
            }
            if (best) {
                out.cost = best->cost;
                out.minClear = best->minClear;
                out.endY = best->y;
                for (int r = best->trace; r >= 0; r = recs[static_cast<size_t>(r)].prev) out.flips.push_back(recs[static_cast<size_t>(r)].tick);
                std::reverse(out.flips.begin(), out.flips.end());
                if (in.edgeLo >= 0) {
                    for (int f : out.flips) {
                        if (std::find(in.fixed.begin(), in.fixed.end(), f) == in.fixed.end()) {
                            out.edgeAt = f;
                            break;
                        }
                    }
                }
            }
            out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            g_stats.candidates = out.candidates;
            g_stats.cycles = out.cycles;
            g_stats.strokeStd = out.strokeStd;
            g_stats.pressStd = out.pressStd;
            return out;
        }

        // ---- v1.70.0 THE DRIVE: the one scheduler of Controlled Wave / Tight Gap spam (pure: no game objects, tested offline)
        // While it drives, the plan's flips are what the game gets, at their planned ticks; your physical edges are the intent that keeps it
        // running (each is counted and absorbed, never queued: no backlog can build up, whatever your CPS).
        struct DriveCore {
            bool active = false, held = false;
            std::vector<int> plan;   // absolute ticks of the future flips, ascending
            size_t next = 0;
            int lastIntent = -1000000, lastPlanAt = -1000000, startedAt = 0, lastPress = -1, lastRelease = -1;
            long captured = 0, dispatched = 0, reconciled = 0, late = 0, lateTicks = 0, plans = 0, cancelled = 0;
            std::deque<int> presses;
            int tokens = 0;          // v1.71.5: your edges not yet used: a planned flip waits for one (nothing is ever played without you)
            float holdAvg = 0.f, releaseAvg = 0.f, intervalAvg = 0.f;

            void reset() { *this = DriveCore {}; }
            void setPlan(std::vector<int> const& absFlips, int now) {
                plan.clear();
                for (int t : absFlips) if (t >= now) plan.push_back(t);
                next = 0;
                ++plans;
                lastPlanAt = now;
            }
            // the flips due this tick: 1 = send one flip, 0 = none (two late flips due together cancel: they are counted, never doubled)
            int due(int now) {
                int n = 0;
                while (next < plan.size() && plan[next] <= now) {
                    if (plan[next] < now) {
                        ++late;
                        lateTicks += now - plan[next];
                    }
                    ++next;
                    ++n;
                }
                if (n >= 2) cancelled += n - (n % 2);
                return n % 2;
            }
            void onFlip(int now) {
                held = !held;
                ++dispatched;
                if (held) {
                    if (lastPress >= 0) intervalAvg = intervalAvg > 0.f ? intervalAvg * 0.8f + (now - lastPress) * 0.2f : static_cast<float>(now - lastPress);
                    if (lastRelease >= 0) releaseAvg = releaseAvg > 0.f ? releaseAvg * 0.8f + (now - lastRelease) * 0.2f : static_cast<float>(now - lastRelease);
                    lastPress = now;
                    presses.push_back(now);
                }
                else {
                    if (lastPress >= 0) holdAvg = holdAvg > 0.f ? holdAvg * 0.8f + (now - lastPress) * 0.2f : static_cast<float>(now - lastPress);
                    lastRelease = now;
                }
            }
            int pressesIn(int now, int window) {
                while (!presses.empty() && now - presses.front() > window) presses.pop_front();
                return static_cast<int>(presses.size());
            }
            // the flips already committed: the next few ticks are not re-planned (relative ticks)
            std::vector<int> committed(int now, int window) const {
                std::vector<int> out;
                for (size_t i = next; i < plan.size() && plan[i] < now + window; ++i) out.push_back(plan[i] - now);
                return out;
            }
            std::vector<int> future(int now) const {
                std::vector<int> out;
                for (size_t i = next; i < plan.size(); ++i) out.push_back(plan[i] - now);
                return out;
            }
            int remaining() const { return static_cast<int>(plan.size() - next); }
            bool dueNow(int now) const { return next < plan.size() && plan[next] <= now; }
        };

        int ticksFor(double cps) {
            return std::max(1, static_cast<int>(std::lround(static_cast<double>(st(240)) / std::max(1.0, cps))));
        }

        // v1.71.4 THE PATTERN FROM THE SHAPES: slopes ahead (a slanted corridor) or only blocks / spikes (a flat corridor)
        bool slopesAhead(Corridor const& corr, int limit = 1 << 30) {
            // v1.83.5: the whole plan ahead (it looked at the first half second only: a slope a little further on was "a flat corridor")
            // v1.84.1: the zone owner asks about the next 0.5 s only (a slope 2 s away handed a straight spam back at once)
            for (int t = 0; t < std::min(corr.ticks, limit); ++t) {
                for (auto const& iv : corr.blocked[static_cast<size_t>(t)]) {
                    if (iv.id >= 0 && static_cast<size_t>(iv.id) < g_geo.size() && (g_geo[static_cast<size_t>(iv.id)].kind == 2 || g_geo[static_cast<size_t>(iv.id)].poly)) {
                        return true;
                    }
                }
            }
            return false;
        }

        // v1.84.2: blocks or spikes (level objects that are not slopes) in the next `limit` ticks: straight spam is only for those
        bool objectsAhead(Corridor const& corr, int limit) {
            for (int t = 0; t < std::min(corr.ticks, limit); ++t) {
                for (auto const& iv : corr.blocked[static_cast<size_t>(t)]) {
                    // v1.85.1: blocks inside a D block do not count (the wave slides on them: a wave consistency part, not a straight spam)
                    if (iv.id >= 0 && static_cast<size_t>(iv.id) < g_geo.size() && g_geo[static_cast<size_t>(iv.id)].kind != 2 && !g_geo[static_cast<size_t>(iv.id)].poly &&
                        !g_geo[static_cast<size_t>(iv.id)].safe) {
                        return true;
                    }
                }
            }
            return false;
        }

        PlanIn baseInput(PlayerObject* p1, int ticks, Profile const& prof) {
            auto const& c = cfg();
            PlanIn in;
            in.ticks = ticks;
            int maxCps = std::max(c.maxCps, c.minCps);
            if (prof.doubles) maxCps = static_cast<int>(maxCps * 1.4);
            in.minPress = ticksFor(maxCps);
            in.minGap = std::max(2, humanMinGap());
            if (p1 && p1->m_vehicleSize < 1.f && c.mini) in.minGap = std::max(2, in.minGap - 1);
            double target = std::clamp(static_cast<double>(c.targetCps), static_cast<double>(c.minCps), static_cast<double>(std::max(c.minCps, c.maxCps)));
            if (c.adaptive) {
                // ADAPTIVE CADENCE: you spam faster or slower than the target: the target leans toward you (inside min / max)
                double yours = yourCps();
                if (yours > 3.0) target = std::clamp(target * 0.6 + yours * 0.4, static_cast<double>(c.minCps), static_cast<double>(std::max(c.minCps, c.maxCps)));
            }
            in.period = ticksFor(target);
            in.drift = std::clamp(c.drift / 100.f, 0.f, 1.f) * 0.75f;
            in.sinceFlip0 = g_lastFlipTick > -1000000 ? tickCount - g_lastFlipTick : -1;
            in.sincePress0 = g_lastPressTick > -1000000 ? tickCount - g_lastPressTick : -1;
            return in;
        }

        // ---- v1.76.0 (M1) THE CONFIDENCE REPORT. The old number was the model's slope error and a ghost-check penalty only. Now every
        // plan is rated by what it rests on, each factor 0..1, and the confidence is their product (one weak factor is enough to doubt):
        //   geometry    the shapes are known (scanned; none of them away from its scanned place without being followed)
        //   triggers    the level's move / rotate / toggle triggers were read (moving shapes are known ahead)
        //   movers      moving shapes in the corridor: planned ones cost a little, guessed ones (no trigger behind them) cost a lot,
        //               more when the guess is close
        //   model       the wave's measured slope against the model (the simulation's own uncertainty)
        //   ghost       a ghost check disagreed with the model recently
        //   path        the route lives to the end of the horizon, and how close it comes to a wall
        //   transition  a portal (mode, size, gravity, speed) inside the horizon: the model stops there
        // Below the "Prediction confidence" setting nothing uncertain is treated as safe: with Safe fallback the old ghost planner
        // decides, without it your own timing goes through untouched; the drive does not take over (and lets go after two weak plans).
        struct ConfidenceReport {
            float geometry = 1.f, triggers = 1.f, movers = 1.f, model = 1.f, ghost = 1.f, path = 1.f, transition = 1.f;
            float total = 100.f;
            int tick = -1000000;
            char const* weakest = "-";
        };
        ConfidenceReport g_conf;
        int g_lowPlans = 0;   // drive plans in a row under the threshold

        float baseFactors(ConfidenceReport& r) {
            r.model = 1.f - std::min(0.8f, g_errEma * 0.25f);
            r.ghost = tickCount < g_verifyPenaltyUntil ? 0.65f : 1.f;
            r.triggers = tp::ready() ? 1.f : 0.8f;
            return r.model * r.ghost * r.triggers;
        }

        // before a plan (is the model worth asking at all)
        float confidence() {
            ConfidenceReport r;
            return std::clamp(baseFactors(r) * 100.f, 0.f, 100.f);
        }

        ConfidenceReport assess(Corridor const& c, PlanOut const& out, int wanted) {
            ConfidenceReport r;
            baseFactors(r);
            r.geometry = g_geo.empty() ? 0.7f : 1.f;
            if (c.displaced > 0) r.geometry *= std::max(0.85f, 1.f - 0.02f * c.displaced);
            if (!tp::ready()) r.triggers = c.planned + c.guessed > 0 ? 0.6f : 0.85f;
            float mv = std::pow(0.98f, static_cast<float>(c.planned));
            if (c.guessed > 0) {
                mv *= std::max(0.35f, 1.f - 0.15f * c.guessed);
                if (c.firstGuess >= 0 && c.firstGuess < st(30)) mv *= 0.8f;   // a guessed shape meets the route within 1/8 s
            }
            r.movers = mv;
            int horizon = std::max(1, c.ticks);
            r.path = out.survives ? 1.f : 0.25f + 0.65f * std::clamp(static_cast<float>(out.reach) / horizon, 0.f, 1.f);
            if (out.survives && out.minClear < 1.f) r.path *= 0.85f;
            r.transition = 1.f;
            if (c.portalAt >= 0) r.transition = 0.7f + 0.3f * std::clamp(static_cast<float>(c.portalAt) / std::max(1, wanted), 0.f, 1.f);
            std::pair<float, char const*> f[] = { { r.geometry, "geometry" }, { r.triggers, "triggers" }, { r.movers, "moving objects" },
                { r.model, "model error" }, { r.ghost, "ghost disagreed" }, { r.path, "no full route" }, { r.transition, "portal ahead" } };
            float total = 1.f;
            float low = 2.f;
            for (auto const& [v, name] : f) {
                total *= v;
                if (v < low) {
                    low = v;
                    r.weakest = v < 0.999f ? name : "-";
                }
            }
            r.total = std::clamp(total * 100.f, 0.f, 100.f);
            r.tick = tickCount;
            return r;
        }

        // five press / release pairs at the planned period, with half a period to spare (the M1 minimum), capped at 2 s
        int fiveCycles(int period) {
            return std::min(st(480), static_cast<int>(std::ceil(5.5 * std::max(1, period))));
        }

        // the plan's horizon grows while plans are cheap and shrinks while they are dear, never under five cycles (rolling horizon)
        float g_horizonScale = 1.f;
        void budgetHorizon(double ms) {
            constexpr double BUDGET_MS = 0.6;   // one plan, main thread (the drive plans every 12 ticks)
            if (ms < BUDGET_MS * 0.4) g_horizonScale = std::min(1.6f, g_horizonScale * 1.05f);
            else if (ms > BUDGET_MS) g_horizonScale = std::max(1.f, g_horizonScale * 0.85f);
        }

        bool lowConfidence(ConfidenceReport const& r) {
            return r.total < static_cast<float>(cfg().confidence);
        }

        // a ghost check of the plan, only when one ghost run of that length is cheap (dense levels skip it: that run IS the lag)
        bool ghostDisagrees(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& flips, int reach) {
            if (!cfg().verify || g_driveActiveFlag) return false;
            int n = std::min(reach, st(48));
            if (n < st(8) || ghostRunMs(n) > 0.8) return false;
            int hit = -1;
            traceFlips(layer, p1, p2, dual, flips, n, &hit);
            if (hit >= 0 && hit < n - st(2)) {
                ++g_stats.verifyFails;
                g_verifyPenaltyUntil = tickCount + st(240);
                return true;
            }
            return false;
        }

        // v1.76.1 HYBRID: 2.0 draws the route, the classic ghost checks it where 2.0 is unsure (low confidence, no full route in the model:
        // round saws, rotating parts, shapes the model draws too wide). 1 = the ghost lives along the route, 0 = it dies (the classic
        // judge / planner decides), -1 = not checked (too short, or one run would cost too much)
        int ghostConfirm(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& flips, int reach, int& checked) {
            checked = 0;
            int n = std::min(reach, st(72));
            if (n < st(16)) return -1;
            constexpr double BUDGET_MS = 2.5;   // one run, shortened to fit (the classic judge spends more than this on one edge, with many runs)
            double est = ghostRunMs(n);
            if (est > BUDGET_MS) n = static_cast<int>(n * BUDGET_MS / est);
            if (n < st(16)) return -1;
            int hit = -1;
            traceFlips(layer, p1, p2, dual, flips, n, &hit);
            checked = n;
            if (hit >= 0 && hit < n - st(2)) return 0;
            return 1;
        }

        std::string patternName() {
            return presetName(cfg().preset);
        }
    }

    // ================================================================ settings access
    Config const& cfg() {
        if (!g_loaded || tickCount - g_loadedAt > 60 || tickCount < g_loadedAt) reload();
        return g_cfg;
    }

    void reload() {
        auto* mod = Mod::get();
        bool* flags[TOGGLE_COUNT] = { &g_cfg.on, &g_cfg.wave, &g_cfg.orb, &g_cfg.autoOn, &g_cfg.fallback, &g_cfg.verify, &g_cfg.adaptive, &g_cfg.gap,
            &g_cfg.direction, &g_cfg.mini, &g_cfg.oneBlock, &g_cfg.narrow, &g_cfg.blue, &g_cfg.otherOrbs, &g_cfg.orbSpam, &g_cfg.chain, &g_cfg.postOrb,
            &g_cfg.endHazard, &g_cfg.dual, &g_cfg.hud, &g_cfg.drive, &g_cfg.straight, &g_cfg.controlled, &g_cfg.hybrid, &g_cfg.fill, &g_cfg.intent };
        for (int i = 0; i < TOGGLE_COUNT; ++i) *flags[i] = mod->getSavedValue<bool>(TOGGLES[i].key, TOGGLES[i].def);
        int* nums[NUMBER_COUNT] = { &g_cfg.targetCps, &g_cfg.minCps, &g_cfg.maxCps, &g_cfg.confidence, &g_cfg.openRoom, &g_cfg.customHold,
            &g_cfg.customCadence, &g_cfg.customCenter, &g_cfg.customMargin, &g_cfg.horizon, &g_cfg.drift, &g_cfg.startCps };
        for (int i = 0; i < NUMBER_COUNT; ++i) {
            *nums[i] = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>(NUMBERS[i].key, NUMBERS[i].def)), NUMBERS[i].lo, NUMBERS[i].hi);
        }
        if (g_cfg.maxCps < g_cfg.minCps) g_cfg.maxCps = g_cfg.minCps;
        g_cfg.preset = std::clamp(static_cast<int>(mod->getSavedValue<int64_t>("a2-preset", 1)), 0, PRESET_COUNT - 1);
        g_loaded = true;
        g_loadedAt = tickCount;
    }

    char const* presetName(int preset) {
        static constexpr char const* NAMES[PRESET_COUNT] = { "Normal Alternating", "Controlled Alternating", "USKC Controlled Spam",
            "Mesmerized Alternating", "One-Block Consistency", "Narrow-Gap Consistency", "Mini-Wave Consistency", "Straight-Wave Spam", "Custom Pattern" };
        return NAMES[std::clamp(preset, 0, PRESET_COUNT - 1)];
    }

    bool toggleValue(int index) {
        reload();
        return Mod::get()->getSavedValue<bool>(TOGGLES[index].key, TOGGLES[index].def);
    }
    int numberValue(int index) {
        return std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>(NUMBERS[index].key, NUMBERS[index].def)), NUMBERS[index].lo, NUMBERS[index].hi);
    }
    void setToggle(int index, bool value) {
        Mod::get()->setSavedValue(TOGGLES[index].key, value);
        reload();
    }
    void setNumber(int index, int value) {
        Mod::get()->setSavedValue<int64_t>(NUMBERS[index].key, std::clamp(value, NUMBERS[index].lo, NUMBERS[index].hi));
        reload();
    }
    void setPreset(int preset) {
        Mod::get()->setSavedValue<int64_t>("a2-preset", std::clamp(preset, 0, PRESET_COUNT - 1));
        reload();
        say("alternate assist 2.0: pattern {}", presetName(preset));
    }
    void saveCustom(int slot) {
        auto const& c = cfg();
        Mod::get()->setSavedValue(fmt::format("a2-custom-slot-{}", slot), fmt::format("{} {} {} {}", c.customHold, c.customCadence, c.customCenter, c.customMargin));
        say("alternate assist 2.0: custom pattern saved in slot {}", slot + 1);
    }
    bool loadCustom(int slot) {
        std::istringstream in(Mod::get()->getSavedValue<std::string>(fmt::format("a2-custom-slot-{}", slot), ""));
        int hold, cadence, center, margin;
        if (!(in >> hold >> cadence >> center >> margin)) return false;
        setNumber(5, hold);
        setNumber(6, cadence);
        setNumber(7, center);
        setNumber(8, margin);
        setPreset(8);
        return true;
    }

    // ================================================================ the wave
    bool waveReady(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual) {
        auto const& c = cfg();
        if (!c.on || !c.wave || !layer || !p1 || !p1->m_isDart || layer->m_isPlatformer) return false;
        if (dual && p2 && (!c.dual || !p2->m_isDart)) return false;   // a dual with another mode: the ghost planner (both icons) decides
        if (p1->m_vehicleSize < 1.f && !c.mini) return false;
        if (confidence() < static_cast<float>(c.confidence)) {
            if (c.fallback) return false;
        }
        return true;
    }

    FollowPlan followPlan(PlayLayer* layer, PlayerObject* p1, std::vector<int> const& fixedRel, int goalRel, int minGap) {
        FollowPlan result;
        if (!waveReady(layer, p1, nullptr, false)) return result;
        bool held = buf.appliedInput;
        WaveModel m;
        std::string why;
        if (!makeModel(p1, held, m, why)) return result;
        auto prof = profileFor(cfg().preset);
        int wanted = fiveCycles(baseInput(p1, 0, prof).period);   // v1.76.0: at least five press / release pairs ahead
        int ticks = std::max({ goalRel, st(std::clamp(cfg().horizon, 60, 240)), wanted });
        Corridor corr;
        buildCorridor(layer, m, ticks, corr);
        g_stats.corridor = corr.room;
        WaveFlipPlan& plan = result.plan;
        plan.room = corr.room < 1e8f ? static_cast<int>(corr.room / std::max(0.1f, m.vy)) : 0;   // in ticks of travel (the old planner's unit)
        if (corr.ticks < st(20) && corr.portalAt >= 0) {
            plan.portalAhead = true;
            result.fallback = false;
            return result;
        }
        if (cfg().autoOn && corr.room > static_cast<float>(cfg().openRoom)) {
            // open space: not a spam section, the input stays yours
            plan.letGo = true;
            plan.flips = fixedRel;
            result.fallback = false;
            g_stats.why = "open space";
            return result;
        }
        auto in = baseInput(p1, ticks, prof);
        // v1.76.4: a flat corridor (blocks / spikes, no slopes) gets the straight spam: no up-and-down drift (only the drive did this)
        if (!slopesAhead(corr)) {
            in.drift = 0.f;
            // v1.84.7 YOUR RHYTHM IN FLAT CORRIDORS: a 7-9 CPS spam got a route planned at ~12 CPS (the target blended with yours) with
            // free stroke lengths (long, short, long). Below the target, the route runs at YOUR rate with even strokes; where no even
            // route lives, the free route below is used as before.
            double yours = yourCps();
            if (yours > 3.0 && yours < cfg().targetCps) {
                auto even = in;
                even.period = ticksFor(yours);
                even.minPress = ticksFor(std::min(30.0, yours + 2.0));
                even.hardCadence = true;
                even.minGap = std::max(even.minGap, minGap);
                for (int f : fixedRel) if (f >= 0) even.fixed.push_back(f);
                auto evenOut = planWave(m, corr, nullptr, nullptr, even, profileFor(7));
                if (evenOut.survives) {
                    ++g_stats.plans;
                    g_conf = assess(corr, evenOut, wanted);
                    plan.flips = evenOut.flips;
                    plan.survives = true;
                    plan.reach = goalRel;
                    plan.rhythm = true;
                    plan.runs = 0;
                    plan.cps = static_cast<double>(st(240)) / std::max(1, even.period);
                    result.fallback = false;
                    g_stats.why = fmt::format("{} flips at your {:.1f} CPS, even strokes, {:.2f} ms", evenOut.flips.size(), yours, evenOut.ms);
                    return result;
                }
            }
        }
        in.minGap = std::max(in.minGap, minGap);
        for (int f : fixedRel) if (f >= 0) in.fixed.push_back(f);
        auto out = planWave(m, corr, nullptr, nullptr, in, prof);
        ++g_stats.plans;
        g_stats.lastMs = out.ms;
        g_stats.avgMs = g_stats.avgMs * 0.9 + out.ms * 0.1;
        bool hybrid = cfg().hybrid;
        // v1.76.1 HYBRID: an unsure 2.0 route is ghost-checked by the classic engine instead of thrown away (alive = followed)
        int checkedTicks = 0;
        auto confirmed = [&]() {
            if (!hybrid || out.flips.empty()) return false;
            int r = ghostConfirm(layer, p1, nullptr, false, out.flips, std::max(out.reach, st(48)), checkedTicks);
            r == 1 ? ++g_stats.hybridOk : ++g_stats.hybridNo;
            return r == 1;
        };
        bool ok = false;
        if (!out.survives && (out.reach < st(16) || hybrid)) {
            ++g_stats.noRoute;
            ok = confirmed();
            if (!ok && (cfg().fallback || hybrid)) {
                ++g_stats.fallbacks;
                g_stats.why = "no route in the model, the classic planner decides";
                return result;   // the old planner tries (it knows floors you can ride)
            }
            // ok: the ghost lived along it (the model's walls were too wide here); it is followed as far as the ghost checked
        }
        if (!ok && ghostDisagrees(layer, p1, nullptr, false, out.flips, out.reach)) {
            if (cfg().fallback || hybrid) {
                ++g_stats.fallbacks;
                g_stats.why = "the ghost disagrees with the model here";
                return result;
            }
        }
        g_conf = assess(corr, out, wanted);
        if (!ok && lowConfidence(g_conf) && !confirmed()) {
            // v1.76.0: an uncertain route is not followed: the old planner decides, or your edges go through as you make them
            ++g_stats.lowConf;
            g_stats.why = fmt::format("low confidence {:.0f}% ({})", g_conf.total, g_conf.weakest);
            if (cfg().fallback || hybrid) {
                ++g_stats.fallbacks;
                return result;
            }
            plan.letGo = true;
            plan.flips = fixedRel;
            result.fallback = false;
            return result;
        }
        plan.flips = out.flips;
        plan.survives = out.survives || ok;
        plan.reach = out.survives ? goalRel : ok ? std::max(out.reach, checkedTicks) : out.reach;
        plan.rhythm = true;
        plan.runs = 0;
        plan.cps = static_cast<double>(st(240)) / std::max(1, in.period);
        result.fallback = false;
        g_stats.why = fmt::format("{} flips, {:.2f} ms{}", out.flips.size(), out.ms, checkedTicks > 0 ? fmt::format(" (2.0 path, ghost-checked {}t)", checkedTicks) : std::string());
        return result;
    }

    bool judgeEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, std::vector<int> const& pending, int usual,
        int userGap, WaveVerdict& v) {
        if (!waveReady(layer, p1, p2, dual)) return false;
        // the state after the edges that are already waiting
        bool held = buf.appliedInput;
        for (size_t i = 0; i < pending.size(); ++i) held = buf.queue[i].down;
        if (held == down) {
            // this edge does not change the input (it repeats the last waiting one): nothing to plan
            v.fire = usual;
            v.why = "repeats the waiting edge";
            return true;
        }
        WaveModel m, m2;
        std::string why;
        if (!makeModel(p1, buf.appliedInput, m, why)) return false;
        bool two = dual && p2 && cfg().dual;
        if (two && !makeModel(p2, buf.appliedInput, m2, why)) return false;
        auto prof = profileFor(cfg().preset);
        int wanted = fiveCycles(baseInput(p1, 0, prof).period);   // v1.76.0: at least five press / release pairs ahead
        int ticks = std::max(st(std::clamp(cfg().horizon, 60, 240)) / 2 + st(24), wanted);
        Corridor corr, corr2;
        buildCorridor(layer, m, ticks, corr);
        if (two) buildCorridor(layer, m2, ticks, corr2);
        g_stats.corridor = corr.room;
        v.look = corr.ticks;
        v.fire = usual;
        if (corr.ticks < st(16) && corr.portalAt >= 0) {
            v.portal = true;
            v.why = "a portal is right ahead: left alone";
            return true;
        }
        int maxWait = st(studio.altMaxTicks);
        if (buf.lowLatency) maxWait = std::min(maxWait, st(4));
        if (userGap > 0) maxWait = std::min(maxWait, std::max(st(4), userGap));
        auto in = baseInput(p1, corr.ticks, prof);
        if (!slopesAhead(corr) && (!two || !slopesAhead(corr2))) in.drift = 0.f;   // v1.76.4: straight spam in a flat corridor
        in.fixed = pending;
        bool open = cfg().autoOn && corr.room > static_cast<float>(cfg().openRoom) && (!two || corr2.room > static_cast<float>(cfg().openRoom));
        if (open) {
            // OPEN SPACE: your timing, unless it dies (then the edge is moved like in a spam section)
            in.edgeLo = in.edgeHi = usual;
            auto plain = planWave(m, corr, two ? &m2 : nullptr, two ? &corr2 : nullptr, in, prof);
            g_stats.lastMs = plain.ms;
            if (plain.survives) {
                v.why = fmt::format("open space ({:.0f} units of room), your timing lives ({:.2f} ms)", std::min(corr.room, 999.f), plain.ms);
                ++g_stats.passed;
                return true;
            }
        }
        in.edgeLo = usual;
        in.edgeHi = usual + maxWait;
        auto out = planWave(m, corr, two ? &m2 : nullptr, two ? &corr2 : nullptr, in, prof);
        ++g_stats.plans;
        g_stats.lastMs = out.ms;
        g_stats.avgMs = g_stats.avgMs * 0.9 + out.ms * 0.1;
        g_stats.predictedY = out.endY;
        bool hybrid = cfg().hybrid;
        // v1.76.1 HYBRID: where 2.0 is unsure, its route is not thrown away: the classic ghost runs it. Alive = 2.0's route is used (the
        // classic buffer queues the edge as always); dead = the classic judge decides from scratch, exactly as before
        std::string checkedNote;
        auto confirmed = [&](char const* doubt) {
            if (!hybrid || out.edgeAt < 0) return false;
            int checked = 0;
            int r = ghostConfirm(layer, p1, two ? p2 : nullptr, two, out.flips, std::max(out.reach, out.edgeAt + st(16)), checked);
            if (r == 1) {
                ++g_stats.hybridOk;
                checkedNote = fmt::format(" | {}, ghost-checked {}t", doubt, checked);
                return true;
            }
            ++g_stats.hybridNo;
            return false;
        };
        if (!out.survives || out.edgeAt < 0) {
            ++g_stats.noRoute;
            if (!confirmed("no full route in the model")) {
                if ((cfg().fallback || hybrid) && (hybrid || out.reach < st(12))) {
                    ++g_stats.fallbacks;
                    g_stats.why = "no route in the model, the classic judge decides";
                    return false;
                }
                v.why = fmt::format("no wait up to +{}t keeps a route open in the model (best {}t): your timing", maxWait, out.reach);
                v.lifeNow = out.reach;
                ++g_stats.passed;
                return true;
            }
        }
        else if (ghostDisagrees(layer, p1, two ? p2 : nullptr, two, out.flips, out.reach)) {
            if (cfg().fallback || hybrid) {
                ++g_stats.fallbacks;
                return false;
            }
            v.why = "the ghost disagrees with the model: your timing";
            ++g_stats.passed;
            return true;
        }
        else {
            g_conf = assess(corr, out, wanted);
            if (two) {
                auto r2 = assess(corr2, out, wanted);
                if (r2.total < g_conf.total) g_conf = r2;
            }
            if (lowConfidence(g_conf) && !confirmed("low confidence")) {
                // v1.76.0: an uncertain plan never moves your edge unchecked
                ++g_stats.lowConf;
                g_stats.why = fmt::format("low confidence {:.0f}% ({})", g_conf.total, g_conf.weakest);
                if (cfg().fallback || hybrid) {
                    ++g_stats.fallbacks;
                    return false;
                }
                v.why = g_stats.why + ": your timing";
                ++g_stats.passed;
                return true;
            }
        }
        v.plan = out.flips;
        v.planSurvives = true;
        v.planned = true;
        v.lifeAfter = corr.ticks;
        if (out.edgeAt != usual) {
            v.fire = out.edgeAt;
            v.changed = true;
            ++g_stats.rescheduled;
            v.why = fmt::format("2.0 {}: on the pattern at +{}t ({:.0f} units of room, {:.2f} ms){}", patternName(), out.edgeAt,
                std::min(corr.room, 999.f), out.ms, checkedNote);
        }
        else {
            ++g_stats.passed;
            v.why = fmt::format("2.0 {}: already on the pattern ({:.2f} ms){}", patternName(), out.ms, checkedNote);
        }
        g_stats.why = v.why;
        return true;
    }

    bool everyEdge() {
        auto const& c = cfg();
        return c.on && c.wave;
    }

    bool tracePlan(PlayLayer* layer, PlayerObject* p1, std::vector<int> const& flipsRel, int horizon, std::vector<CCPoint>& path, int* hit) {
        if (!waveReady(layer, p1, nullptr, false)) return false;
        WaveModel m;
        std::string why;
        if (!makeModel(p1, buf.appliedInput, m, why)) return false;
        Corridor corr;
        buildCorridor(layer, m, horizon, corr);
        path.clear();
        if (hit) *hit = -1;
        float y = m.y0;
        bool held = m.held;
        size_t next = 0;
        auto flips = flipsRel;
        std::sort(flips.begin(), flips.end());
        for (int t = 0; t < corr.ticks; ++t) {
            while (next < flips.size() && flips[next] <= t) {
                held = !held;
                ++next;
            }
            float prev = y;
            y += (held ? m.upK : -m.downK) * m.holdSign * m.vy;
            if (m.floorY > -1e8f) y = std::max(y, m.floorY);
            if (m.ceilY < 1e8f) y = std::min(y, m.ceilY);
            bool dead = false, slid = false;
            y = resolveMove(prev, y, corr.blocked[static_cast<size_t>(t)], t > 0 ? &corr.blocked[static_cast<size_t>(t - 1)] : nullptr, dead, slid);
            path.push_back({ m.x0 + m.vx * (t + 1), y });
            if (dead) {
                if (hit) *hit = t;
                break;
            }
        }
        return true;
    }

    // ================================================================ v1.70.0 the drive
    namespace {
        DriveCore g_drive;
        double g_driveMaxMs = 0.0, g_driveLastMs = 0.0;
        int g_driveHorizon = 0;
        std::string g_driveWhy;
        int g_driveAttempt = -1;
        bool g_driveStopLow = false;   // v1.76.0: the last plan was too uncertain to keep driving
        // v1.83.0: the spam intent, the height the spam started at (open-space balance), the kind of the plan in force, flips sent for
        // your edges and flips added to reach the target CPS, and "hand the spam back" (this corridor belongs to the hybrid)
        SpamIntent g_intent;
        // v1.84.0 one owner per zone (arbiter), the safety gate's view of the plan in force, the synthetic budget
        Arbiter g_arb;
        Owner g_owner = Owner::Baseline;
        SynthBudget g_budget;
        long g_planVersion = 0;
        int g_planAt = -1000000;
        bool g_planSurvives = false;
        float g_planMinClear = 0.f;
        float g_planNeed = 0.f;
        long g_rejected = 0;
        std::string g_rejectWhy = "-", g_invalidWhy = "-";
        float g_anchorY = NAN;
        bool g_driveStraight = false, g_handBack = false;
        long g_yourFlips = 0, g_addedFlips = 0;

        bool fillNow() {
            return cfg().fill && g_driveStraight && (!cfg().intent || g_intent.on);
        }

        bool driveAllowed(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual) {
            auto const& c = cfg();
            // v1.76.1: in hybrid mode the classic buffer redirects your clicks onto 2.0's route. v1.83.0: straight spam (a flat corridor
            // or open space) is driven in hybrid mode too when Fill is on; drivePlan hands a slanted corridor back to the hybrid
            if (!c.on || !c.wave || !c.drive || (c.hybrid && !c.straight) || !studio.altOn || !layer || !p1 || !p1->m_isDart || p1->m_isDead || layer->m_isPlatformer) return false;
            if (p1->m_vehicleSize < 1.f && !c.mini) return false;
            if (g_p2.active || (dual && p2)) return false;   // one icon (a dual stays with the edge-by-edge planner)
            return true;
        }

        // plan from the game's state now; committed flips (the next 3 ticks) are kept, the plan in force is the continuity reference
        bool drivePlan(PlayLayer* layer, PlayerObject* p1, int now) {
            auto started = std::chrono::steady_clock::now();
            WaveModel m;
            std::string why;
            if (!makeModel(p1, buf.appliedInput, m, why)) {
                g_driveWhy = why;
                return false;
            }
            // THE CADENCE: the target CPS (15 by default) as the rhythm, never faster than the maximum (capped at 17): the old route ran up
            // to 20+ because the target leaned toward YOUR click rate and the doubles patterns allowed 1.4x the maximum
            int target = std::clamp(cfg().targetCps, 8, 17);
            // you spam slower than the target: the pattern is planned at YOUR rate (every flip needs an edge of yours)
            if (double yours = yourCps(); yours > 3.0 && yours < target) target = std::max(6, static_cast<int>(std::floor(yours)));
            int maxCps = std::clamp(std::max(cfg().maxCps, target), target, 17);
            if (target < std::clamp(cfg().targetCps, 8, 17)) maxCps = target + 1;
            // v1.83.0 FILL: the target is the TOTAL (cycles a second, yours included), up to 30; it does not lean toward your own rate
            int fillTarget = std::clamp(cfg().targetCps, 6, 30);
            int fillMax = std::clamp(std::max(cfg().maxCps, fillTarget), fillTarget, 30);
            // v1.76.0 (M1) THE HORIZON: at least five press / release pairs at the planned rate (a slow spam used to get fewer than five
            // in the fixed 0.6 s), at least 0.6 s, grown while plans are cheap (rolling horizon, capped at 2 s)
            int wanted = fiveCycles(ticksFor(target));
            int ticks = std::min(st(480), std::max(st(144), static_cast<int>(wanted * g_horizonScale)));
            Corridor corr;
            buildCorridor(layer, m, ticks, corr);
            g_stats.corridor = corr.room;
            // v1.71.4 THE PATTERN FROM THE SHAPES: slopes ahead (a slanted corridor) = CONTROLLED spam that follows the slope; only blocks
            // (a flat corridor) = STRAIGHT spam (short, even strokes)
            bool slopes = slopesAhead(corr);
            // v1.71.6: the two are separate switches: a corridor whose kind is switched off is not driven (your clicks go through)
            // v1.83.4: a flat stretch INSIDE a controlled spam (Straight off) keeps the controlled pattern instead of letting go (it used to
            // drop the spam at every flat part between two slopes); a slope with Controlled off still hands back
            // v1.83.5 CONTROLLED FIRST: slopes make a controlled spam; it stays controlled until no slope has been ahead for 0.75 s
            // (a short flat part between slopes is still the controlled spam). Straight spam only where there are no slopes at all
            // (blocks, spikes or open space)
            // ONE OWNER PER ZONE: recognised spam in slope geometry belongs to the controlled drive, even in hybrid mode;
            // straight spam is reserved for flat/object/open sections. This keeps the controlled predictor in charge on Mesmerized.
            {
                ArbiterIn ai;
                auto const& c = cfg();
                ai.hybrid = c.hybrid;
                ai.straightOn = c.straight;
                ai.controlledOn = c.controlled;
                ai.intentOn = c.intent;
                ai.recognised = g_intent.on;
                // Classify over the same full corridor the route planner will actually drive.
                // A short 0.5 s ownership window was switching to Straight while slopes were
                // still present later in this very plan (visible as the purple route handoff).
                ai.slopes = slopes;
                ai.objects = objectsAhead(corr, corr.ticks);
                Owner before = g_owner;
                g_owner = g_arb.decide(ai, now, st(240));
                if (g_owner != before && g_drive.active) g_invalidWhy = fmt::format("owner changed: {}", g_arb.why);
            }
            if (g_owner == Owner::Baseline) {
                g_driveWhy = g_arb.why;
                g_stats.pattern = "baseline (hybrid)";
                g_handBack = true;
                return false;
            }
            bool asControlled = g_owner == Owner::Controlled;
            g_handBack = false;
            // v1.83.5: straight spam that begins after a controlled part holds the height it begins at (not the spam's first height)
            if (!asControlled && !g_driveStraight && g_drive.active) g_anchorY = m.y0;
            g_driveStraight = !asControlled;
            if (fillNow()) {
                target = fillTarget;
                maxCps = fillMax;
                // the planned rate may not be under your own (your cycles are never thinned out)
                if (double yours = g_intent.cps; yours > target) target = std::min(30, static_cast<int>(std::ceil(yours)));
                maxCps = std::max(maxCps, target);
                wanted = fiveCycles(ticksFor(target));
                ticks = std::min(st(480), std::max(st(144), static_cast<int>(wanted * g_horizonScale)));
                if (ticks != corr.ticks) {
                    corr = Corridor {};
                    buildCorridor(layer, m, ticks, corr);
                    g_stats.corridor = corr.room;
                    // the longer Fill horizon reaches a slope: the zone is the hybrid's
                    if (!asControlled && slopesAhead(corr, st(120))) {
                        g_arb.lastSlope = now;
                        g_owner = Owner::Baseline;
                        g_driveWhy = "slopes in the Fill horizon: controlled spam owns this section";
                        g_stats.pattern = "baseline (hybrid)";
                        g_handBack = true;
                        return false;
                    }
                }
            }
            auto prof = profileFor(asControlled ? 1 : 7);
            g_stats.pattern = asControlled ? (slopes ? "controlled (slopes)" : "controlled (flat part)") : "straight (blocks)";
            auto in = baseInput(p1, corr.ticks, prof);
            if (!asControlled) in.drift = 0.f;
            else in.hug = true;
            in.period = ticksFor(target);
            in.minPress = ticksFor(maxCps);
            in.hardCadence = true;
            if (!asControlled) in.anchorY = g_anchorY;
            in.fixed = g_drive.committed(now, st(3));
            in.sinceFlip0 = g_lastFlipTick > -1000000 ? now - g_lastFlipTick : -1;
            in.sincePress0 = g_lastPressTick > -1000000 ? now - g_lastPressTick : -1;
            in.prev = g_drive.future(now);
            auto out = planWave(m, corr, nullptr, nullptr, in, prof);
            // v1.83.6 TIGHT PARTS: the cadence (your own rate, about 11 a second = presses 20t apart at least) has no route through a
            // tight slope part that needs quicker strokes: "no full route", the confidence fell and the drive let go (path follow took
            // over with its own, emptier route). Planned again with quicker strokes allowed (up to 24 a second); the deeper one is kept
            if (!out.survives) {
                auto quick = in;
                quick.minPress = ticksFor(24);
                quick.minGap = std::max(2, in.minGap - 1);
                quick.hardCadence = false;
                auto out2 = planWave(m, corr, nullptr, nullptr, quick, prof);
                if (out2.survives || out2.reach > out.reach) {
                    out = std::move(out2);
                    ++g_stats.quickPlans;
                }
            }
            // Never install the deepest partial route as a drive plan. It is useful for
            // diagnostics, but it ends in a predicted collision and was being drawn and
            // executed as the pink route anyway. Keep the current safe plan if one exists;
            // otherwise hand input back instead of knowingly steering into geometry.
            if (!out.survives) {
                ++g_stats.noRoute;
                g_driveWhy = fmt::format("no collision-free route across {}t (best reaches {}t)", corr.ticks, out.reach);
                g_driveStopLow = g_drive.active;
                return false;
            }
            g_driveLastMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            g_driveMaxMs = std::max(g_driveMaxMs, g_driveLastMs);
            g_stats.lastMs = out.ms;
            ++g_stats.plans;
            g_driveHorizon = corr.ticks;
            budgetHorizon(g_driveLastMs);
            g_driveStopLow = false;
            // v1.76.0 (M1): the confidence of this plan. It does not take over on a weak one; while it drives, two weak plans in a row
            // (10 points of slack against flickering) hand the button back to you
            g_conf = assess(corr, out, wanted);
            float need = static_cast<float>(cfg().confidence) - (g_drive.active ? 10.f : 0.f);
            // Controlled wave takeover is driven by the route search itself: if a full
            // controlled route survives the scanned corridor, don't reject it solely
            // because the generic confidence score penalized irregular 16 CPS input.
            // The route still has to survive; an impossible route is never forced.
            if (asControlled && out.survives) need = 0.f;
            // v1.83.3: straight spam with NOTHING in the corridor ahead (open space) has nothing to be unsure about: the confidence gate
            // (whose "no shapes scanned" and "triggers unread" factors alone put it near 60%) does not stop it there
            bool emptyAhead = !slopes && corr.portalAt < 0 && std::all_of(corr.blocked.begin(), corr.blocked.end(), [](auto const& v) { return v.empty(); });
            if (emptyAhead && fillNow()) need = 0.f;
            if (g_conf.total < need) {
                ++g_stats.lowConf;
                // v1.83.4: while it drives, a weak plan that still has a full route keeps going (it let go after two weak plans even when
                // the route lived: the path showed for a moment and was dropped)
                if (!g_drive.active || (++g_lowPlans >= 2 && !out.survives)) {
                    g_driveWhy = fmt::format("low confidence {:.0f}% ({})", g_conf.total, g_conf.weakest);
                    g_driveStopLow = g_drive.active;
                    return false;
                }
            }
            else {
                g_lowPlans = 0;
            }
            std::vector<int> abs;
            for (int f : out.flips) abs.push_back(now + f);
            g_drive.setPlan(abs, now);
            // v1.84.0: what the safety gate checks synthetic flips against (this plan, its route, its clearance, its age)
            ++g_planVersion;
            g_planAt = now;
            g_planSurvives = out.survives;
            g_planMinClear = out.minClear;
            g_planNeed = need;   // v1.84.1: the gate uses the plan's own bar (0 in open space, like the drive itself)
            g_driveWhy = fmt::format("{} flips ({} cycles) over {}t, {:.2f} ms, confidence {:.0f}%",
                out.flips.size(), out.cycles, corr.ticks, g_driveLastMs, g_conf.total);
            // the route on screen (no ghost run: the model's own path)
            if (buf.showPath && buf.pathNode && !buf.simulating) {
                std::vector<CCPoint> path;
                int hit = -1;
                if (tracePlan(layer, p1, out.flips, corr.ticks, path, &hit)) {
                    buf.pathNode->clear();
                    // v1.83.0: the assist's own route in cyan while it adds cycles (Fill), pink while it only moves your edges
                    drawPath(path, 0, fillNow() ? ccColor4F { 0.35f, 0.95f, 1.f, 0.95f } : ccColor4F { 1.f, 0.55f, 0.9f, 0.95f }, hit);
                }
            }
            return true;
        }
    }

    void onLevelStart() {
        // a new PlayLayer can reuse the old one's address with the same object count: the shapes must be read again
        g_scannedLayer = nullptr;
        g_scannedCount = 0;
        g_geo.clear();
        g_geoIndex.clear();
        g_movedIds.clear();
        g_dynSerial.clear();
        g_orbs.clear();
        g_portals.clear();
        g_conf = ConfidenceReport {};
        g_lowPlans = 0;
        g_horizonScale = 1.f;
        g_driveStopLow = false;
        state::reset();
        g_drive.reset();
        g_intent.reset();
        g_arb.reset();
        g_owner = Owner::Baseline;
        g_budget.reset();
        g_planVersion = 0;
        g_planAt = -1000000;
        g_planSurvives = false;
        g_planMinClear = 0.f;
        g_rejected = 0;
        g_rejectWhy = g_invalidWhy = "-";
        g_anchorY = NAN;
        g_driveStraight = g_handBack = false;
        g_yourFlips = g_addedFlips = 0;
        g_driveActiveFlag = false;
        g_driveAttempt = -1;
        g_driveMaxMs = 0.0;
        g_floorY = -1e9f;
        g_ceilY = 1e9f;
        g_haveLast = false;
        g_errEma = 0.f;
        g_lastFlipTick = g_lastPressTick = -1000000;
        g_verifyPenaltyUntil = -1000000;
        g_stats = Stats {};
    }

    bool driving() {
        return g_drive.active;
    }

    void stopDrive(PlayLayer* layer, char const* why) {
        if (!g_drive.active) return;
        g_drive.active = false;
        g_driveActiveFlag = false;
        // hand the button back exactly as your finger is now (never left held)
        bool dead = layer && layer->m_player1 && layer->m_player1->m_isDead;
        if (layer && !dead && buf.appliedInput != buf.realInput) sendButton(layer, buf.realInput);
        say("drive off: {} ({} of your edges absorbed, {} flips sent: {} for your edges + {} added by Fill, {} late, {} plans)", why, g_drive.captured,
            g_drive.dispatched, g_yourFlips, g_addedFlips, g_drive.late, g_drive.plans);
        g_drive.plan.clear();
        g_drive.next = 0;
    }

    bool onPhysicalEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool changed) {
        // v1.83.0: every press of yours in a wave feeds the spam intent detector
        if (changed && down && p1 && p1->m_isDart) {
            g_intent.press(tickCount, st(240));
            g_intent.update(tickCount, st(240), cfg().startCps);
        }
        if (!driveAllowed(layer, p1, p2, dual)) {
            static int s_noted = -1000000;
            if ((buf.explain || g_intent.on) && tickCount - s_noted > st(240) && p1 && p1->m_isDart) {
                s_noted = tickCount;
                auto const& c = cfg();
                say("drive: not allowed here (2.0 {} | wave {} | drive {} | alt assist {} | two icons {})", c.on, c.wave, c.drive, studio.altOn, g_p2.active || (dual && p2));
            }
            if (g_drive.active) stopDrive(layer, "left the wave or switched off");
            return false;
        }
        int now = tickCount;
        if (!g_drive.active) {
            // it takes over when you spam (the same spam rule as the rest of the assist) and a route exists
            // v1.71.3: it takes over on any quick wave edge (two of your edges within 0.2 s), not only after the CPS gate
            static int s_lastPress = -1000000;
            int gap = now - s_lastPress;
            if (changed && down) s_lastPress = now;
            if (!changed) return false;
            // With intent detection, wait for a steady rhythm that reaches the user's Start CPS; one or two quick clicks do not take over.
            if (cfg().intent ? (!g_intent.on || g_intent.cps < cfg().startCps) : (!(down && gap <= st(40)) && !spamNow())) return false;
            // v1.84.0: the hybrid's state (Path follow, the queue) is only touched AFTER the drive has a plan and owns the zone; it was
            // cleared before the plan, so every press of a recognised spam on a slope disturbed the baseline even when the drive then
            // declined
            long keepCaptured = g_drive.captured, keepDispatched = g_drive.dispatched, keepLate = g_drive.late, keepPlans = g_drive.plans;
            g_drive.reset();
            g_drive.captured = keepCaptured;
            g_drive.dispatched = keepDispatched;
            g_drive.late = keepLate;
            g_drive.plans = keepPlans;
            g_drive.held = buf.appliedInput;
            g_lowPlans = 0;
            g_anchorY = p1->getPositionY();
            if (!drivePlan(layer, p1, now)) {
                // v1.83.3: in the log while you spam (at most once a second), so a spam that is not straightened says why
                static int s_saidNo = -1000000;
                if (buf.explain || now - s_saidNo > st(240)) {
                    s_saidNo = now;
                    say("drive: not taking over, {} (intent {:.0f}%, you {:.1f} CPS)", g_driveWhy, g_intent.confidence * 100.f, g_intent.cps);
                }
                return false;
            }
            if (pathFollowActive()) endPathFollow(layer, "the drive takes over");
            buf.queue.clear();
            buf.shift = 0;
            g_drive.active = true;
            g_driveActiveFlag = true;
            g_drive.startedAt = now;
            say("drive ON [{}]: {} (target {} CPS{}, intent {:.0f}%, you {:.1f} CPS)", g_stats.pattern, g_driveWhy, fillNow() ? std::clamp(cfg().targetCps, 6, 30) : std::clamp(cfg().targetCps, 8, 17),
                fillNow() ? ", filling" : "", g_intent.confidence * 100.f, g_intent.cps);
        }
        // the edge is your intent: counted, absorbed (no queue)
        ++g_drive.captured;
        ++g_drive.reconciled;
        g_drive.tokens = std::min(g_drive.tokens + 1, 2);   // at most 2 kept: a faster spam is coalesced, never queued
        g_drive.lastIntent = now;
        return true;
    }

    void tickDrive(PlayLayer* layer, PlayerObject* p1) {
        if (!g_drive.active) return;
        if (layer->m_attempts != g_driveAttempt) {
            g_driveAttempt = layer->m_attempts;
            if (tickCount - g_drive.startedAt > 0) {
                stopDrive(layer, "a new attempt");
                return;
            }
        }
        if (!p1 || p1->m_isDead) {
            stopDrive(layer, "you died");
            return;
        }
        if (!driveAllowed(layer, p1, nullptr, false)) {
            stopDrive(layer, "left the wave or switched off");
            return;
        }
        int now = tickCount;
        // A brief uneven stretch at high CPS should not immediately drop the drive. Keep the
        // existing route alive through a short detector wobble; stop after 0.4 s without an
        // actual edge so this never turns into unattended autoplay.
        if (cfg().intent) {
            g_intent.update(now, st(240), cfg().startCps);
            if (!g_intent.on && now - g_drive.lastIntent > st(96)) {
                stopDrive(layer, fmt::format("your spam stopped (intent {:.0f}%)", g_intent.confidence * 100.f).c_str());
                return;
            }
        }
        else if (now - g_drive.lastIntent > st(48)) {
            stopDrive(layer, "your spam stopped");
            return;
        }
        g_drive.held = buf.appliedInput;
        // re-plan every 8 ticks, or when the plan runs short (bounded work: one plan of about a millisecond)
        // re-plan every 12 ticks (the plan reaches 0.8 s ahead), or when it runs short; bounded work: one model plan, never a ghost run
        if (now - g_drive.lastPlanAt >= st(12) || g_drive.remaining() < 6) {
            bool planned = drivePlan(layer, p1, now);
            if (!planned && (g_driveStopLow || g_handBack)) {
                stopDrive(layer, g_driveWhy.c_str());
                return;
            }
            if (!planned && g_drive.remaining() == 0) {
                stopDrive(layer, g_driveWhy.c_str());
                return;
            }
        }
        // a planned flip goes to the game only with an edge of yours for it (it waits otherwise: no autoplay)
        // v1.83.0 FILL: in straight spam, while you are spamming, the flips between your edges are added (the target is the total)
        bool fill = fillNow();
        // v1.84.0 HYBRID SAFETY GATE: an added (synthetic) flip goes out only if the plan it belongs to is current, has a full route
        // with room to spare, is confident, is in a straight zone and the synthetic budget has room. A rejected one is not sent: the
        // flip waits for an edge of yours (your edges are never rejected) and the drive plans again at once.
        if (fill && g_drive.tokens == 0 && g_drive.dueNow(now) && g_drive.due(now)) {
            GateIn gi;
            gi.planAge = now - g_planAt;
            gi.maxAge = st(24);
            gi.survives = g_planSurvives;
            gi.minClear = g_planMinClear;
            gi.needClear = 3.f;
            gi.trajConf = g_conf.total;
            gi.needConf = std::min(g_planNeed, 60.f);
            int fillTarget = std::clamp(cfg().targetCps, 6, 30);
            gi.budgetOk = g_budget.room(now, st(240), fillTarget, g_intent.cps);
            gi.ownerStraight = g_owner == Owner::Straight;
            auto go = gate(gi);
            if (!go.ok) {
                fill = false;
                ++g_rejected;
                if (g_rejectWhy != go.why && buf.explain) say("gate: synthetic flip rejected ({})", go.why);
                g_rejectWhy = go.why;
                g_drive.lastPlanAt = std::min(g_drive.lastPlanAt, now - st(9));   // plan again in 3 ticks (not every tick: bounded work)
            }
        }
        if (g_drive.dueNow(now) && (g_drive.tokens > 0 || fill) && g_drive.due(now)) {
            if (g_drive.tokens > 0) {
                --g_drive.tokens;
                ++g_yourFlips;
            }
            else {
                ++g_addedFlips;
                g_budget.note(now);
            }
            sendButton(layer, !buf.appliedInput);
            g_drive.onFlip(now);
            g_lastFlipTick = now;
            if (g_drive.held) g_lastPressTick = now;
            g_lastHeld = buf.appliedInput;   // (the model check sees it as already counted)
            noteDelivered(true);
        }
    }

    // ================================================================ orbs
    namespace {
        bool orbKindOn(GameObjectType t) {
            auto const& c = cfg();
            return t == GameObjectType::GravityRing ? c.blue : c.otherOrbs;
        }
        // the first orb ahead of the player inside the x reach of `ticks` ticks (and not too far up or down)
        Orb const* orbAhead(PlayerObject* p, int ticks, float* atTicks = nullptr) {
            if (!p || g_orbs.empty()) return nullptr;
            float vx = std::abs(buf.tickDx) > 0.05f ? buf.tickDx : 5.2f;
            float x = p->getPositionX(), y = p->getPositionY();
            float reach = std::abs(vx) * (ticks + 2) + 30.f;
            float xa = vx > 0.f ? x - 30.f : x - reach, xb = vx > 0.f ? x + reach : x + 30.f;
            auto it = std::lower_bound(g_orbs.begin(), g_orbs.end(), xa - 80.f, [](Orb const& o, float v) { return o.rect.getMinX() < v; });
            for (; it != g_orbs.end() && it->rect.getMinX() < xb; ++it) {
                if (it->rect.getMaxX() < xa) continue;
                if (std::abs(it->rect.getMidY() - y) > 260.f) continue;
                if (!orbKindOn(it->type)) continue;
                if (atTicks) *atTicks = std::max(0.f, (it->rect.getMidX() - x) / vx);
                return &*it;
            }
            return nullptr;
        }
        bool lastOfChain(Orb const* o) {
            if (!o || g_orbs.empty() || o < g_orbs.data() || o >= g_orbs.data() + g_orbs.size()) return false;
            // v1.76.0: from the orb onward only (the list is sorted by left edge; it used to walk every orb of the level per question)
            float mid = o->rect.getMidX();
            for (size_t i = static_cast<size_t>(o - g_orbs.data()) + 1; i < g_orbs.size(); ++i) {
                auto const& other = g_orbs[i];
                if (other.rect.getMinX() > mid + 150.f) break;
                float dx = other.rect.getMidX() - mid;
                if (dx > 0.f && dx < 150.f && std::abs(other.rect.getMidY() - o->rect.getMidY()) < 260.f) return false;
            }
            // orbs that start left of this one but are wide enough to reach past its middle (rare): the few just before it
            for (size_t i = static_cast<size_t>(o - g_orbs.data()); i-- > 0;) {
                auto const& other = g_orbs[i];
                if (other.rect.getMinX() < mid - 300.f) break;
                float dx = other.rect.getMidX() - mid;
                if (dx > 0.f && dx < 150.f && std::abs(other.rect.getMidY() - o->rect.getMidY()) < 260.f) return false;
            }
            return true;
        }
    }

    bool orbInReach(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks) {
        auto const& c = cfg();
        if (!c.on || !c.orb) return true;   // 2.0 off: the old behaviour (always probe)
        scanLevel(layer);
        if (orbAhead(p1, ticks)) return true;
        return c.dual && p2 && orbAhead(p2, ticks);
    }

    int orbExtraLook(PlayLayer* layer, PlayerObject* p1) {
        auto const& c = cfg();
        if (!c.on || !c.orb || !c.chain) return 0;
        scanLevel(layer);
        auto const* o = orbAhead(p1, st(40));
        if (!o || !lastOfChain(o)) return 0;
        return (c.postOrb ? st(30) : 0) + (c.endHazard ? st(20) : 0);
    }

    bool orbAllModes(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks) {
        auto const& c = cfg();
        if (!c.on || !c.orb) return false;
        scanLevel(layer);
        return orbAhead(p1, ticks) || (c.dual && p2 && orbAhead(p2, ticks));
    }

    bool orbSpamAllowed(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks) {
        auto const& c = cfg();
        if (!c.on || !c.orb || !c.orbSpam) return false;
        scanLevel(layer);
        // a run of orbs (a chain) right ahead: a quick double click there is the orb spam, not a double jump of yours
        auto const* o = orbAhead(p1, ticks);
        if (!o) return false;
        return !lastOfChain(o) || g_orbs.size() > 1;
    }

    // ================================================================ every tick
    void noteDelivered(bool generated) {
        (void)generated;
        g_stats.delivered.push_back(tickCount);
        while (!g_stats.delivered.empty() && tickCount - g_stats.delivered.front() > st(240)) g_stats.delivered.pop_front();
    }

    std::string statusText() {
        auto const& c = cfg();
        int presses = static_cast<int>(g_stats.delivered.size());
        return fmt::format(
            "ALT 2.0 {} | {}\nCPS you {:.1f} | effective {:.1f} | target {} ({}-{})\nmode {} | dir {} | corridor {}\nplans {} ({:.2f} ms, avg {:.2f}) | moved {} | passed {} | fallback {} | ghost said no {}\nconfidence {:.0f}% (model error {:.2f}) | next orb {}\n{}",
            c.on ? "ON" : "OFF", presetName(c.preset), yourCps(), presses / 2.0, c.targetCps, c.minCps, c.maxCps,
            buf.appliedInput ? "holding" : "released", g_stats.dir > 0 ? "up" : g_stats.dir < 0 ? "down" : "-",
            g_stats.corridor > 0.f && g_stats.corridor < 1e8f ? fmt::format("{:.0f} u ({:.1f} blocks)", g_stats.corridor, g_stats.corridor / 30.f) : std::string("open"),
            g_stats.plans, g_stats.lastMs, g_stats.avgMs, g_stats.rescheduled, g_stats.passed, g_stats.fallbacks, g_stats.verifyFails,
            confidence(), g_errEma, g_stats.pattern.empty() ? "-" : g_stats.pattern, g_stats.why) +
            fmt::format("\nDRIVE {} | press CPS {} (target {}) | interval {:.1f}t hold {:.1f}t release {:.1f}t\nhorizon {}t | future flips {} | queue 0 | captured {} sent {} absorbed {} late {} (avg {:.1f}t) cancelled {}\nplan {:.2f} ms, max {:.2f} ms | {}",
                g_drive.active ? "ON" : "off", g_drive.pressesIn(tickCount, st(240)), std::clamp(c.targetCps, 8, 17), g_drive.intervalAvg, g_drive.holdAvg, g_drive.releaseAvg,
                g_driveHorizon, g_drive.remaining(), g_drive.captured, g_drive.dispatched, g_drive.reconciled, g_drive.late,
                g_drive.late ? static_cast<double>(g_drive.lateTicks) / g_drive.late : 0.0, g_drive.cancelled, g_driveLastMs, g_driveMaxMs, g_driveWhy) +
            // v1.76.0 (M1): what the last plan's confidence rests on, and how its route was chosen
            fmt::format("\nCONF {:.0f}% (need {}) weakest: {} | geo {:.2f} trig {:.2f} movers {:.2f} model {:.2f} ghost {:.2f} path {:.2f} portal {:.2f} | low {} | hybrid {} (ghost ok {} / no {})\n"
                "route: {} candidates, {} cycles, strokes +-{:.1f}t, presses +-{:.1f}t | horizon x{:.2f} | state: {} {} tick {} movers {} triggers {}",
                g_conf.total, c.confidence, g_conf.weakest, g_conf.geometry, g_conf.triggers, g_conf.movers, g_conf.model, g_conf.ghost, g_conf.path,
                g_conf.transition, g_stats.lowConf, c.hybrid ? "on" : "off", g_stats.hybridOk, g_stats.hybridNo, g_stats.candidates, g_stats.cycles, g_stats.strokeStd, g_stats.pressStd, g_horizonScale,
                state::now().valid ? state::modeName(state::now().p1.mode) : "-", state::now().p1.mini ? "mini" : "", state::now().tick,
                state::now().moversNear, state::now().triggerPlans) +
            // v1.83.0: the spam intent and Fill (what you clicked, what was added, the output against the target)
            fmt::format("\nINTENT {} {:.0f}% | you {:.1f} CPS (every {:.1f}t) | FILL {} | output {:.1f} CPS of target {} | flips: {} yours + {} added | plan {} | anchor {}",
                g_intent.on ? "SPAM" : "-", g_intent.confidence * 100.f, g_intent.cps, g_intent.interval, fillNow() ? "ON" : "off",
                presses / 2.0, c.targetCps, g_yourFlips, g_addedFlips, g_drive.active ? (g_driveStraight ? "straight" : "controlled") : "-",
                std::isnan(g_anchorY) ? std::string("-") : fmt::format("y {:.0f}", g_anchorY)) +
            // v1.84.0 HYBRID: who owns the zone, the separate confidences, requested vs achieved, the gate
            fmt::format("\nHYBRID owner {} ({}) switches {} | intent {:.0f}% (median {:.1f}t, agree {:.2f}, changes {}) | trajectory {:.0f}% | model err {:.2f} | "
                        "plan v{} age {}t min clear {:.1f} | requested {} CPS, you {:.1f} + synthetic {:.1f} | rejected {} (last: {}) | invalidated: {}",
                g_owner == Owner::Straight ? "STRAIGHT" : g_owner == Owner::Controlled ? "CONTROLLED" : "BASELINE", g_arb.why, g_arb.switches,
                g_intent.confidence * 100.f, g_intent.median, g_intent.agreement, g_intent.changes, g_conf.total, g_errEma,
                g_planVersion, g_planAt > -1000000 ? tickCount - g_planAt : -1, g_planMinClear > 1e8f ? -1.f : g_planMinClear,
                c.targetCps, g_intent.cps, g_budget.cps(tickCount, st(240)), g_rejected, g_rejectWhy, g_invalidWhy);
    }

    void tick(PlayLayer* layer, PlayerObject* p1) {
        if (!layer || !p1) return;
        auto const& c = cfg();
        if (layer->m_attempts != g_stats.attempt) {
            int attempt = layer->m_attempts;
            g_stats = Stats {};
            g_stats.attempt = attempt;
            g_haveLast = false;
            g_floorY = -1e9f;
            g_ceilY = 1e9f;
            g_errEma = 0.f;
        }
        // THE MODEL CHECK: one step of the real wave against the model (slope learned; floors and ceilings it rode on remembered)
        float x = p1->getPositionX(), y = p1->getPositionY();
        bool held = buf.appliedInput;
        if (g_haveLast && held != g_lastHeld) {
            noteDelivered(false);   // a flip reached the game (effective CPS)
            g_lastFlipTick = tickCount;
            if (held) g_lastPressTick = tickCount;
        }
        if (p1->m_isDart && !p1->m_isDead && g_haveLast) {
            float dx = x - g_lastX, dy = y - g_lastY;
            bool mini = p1->m_vehicleSize < 1.f;
            if (std::abs(dx) > 0.05f && std::abs(dx) < 40.f && held == g_lastHeld) {
                float slope = std::abs(dy) / std::abs(dx);
                if (std::abs(dy) < 0.01f) {
                    // flat: riding a floor or a ceiling
                    int sign = (held ? 1 : -1) * (p1->m_isUpsideDown ? -1 : 1);
                    if (sign < 0) g_floorY = y;
                    else g_ceilY = y;
                }
                else if (slope > 0.3f && slope < 3.5f) {
                    float& s = g_slope[mini ? 1 : 0];
                    float predicted = s * std::abs(dx);
                    float err = std::abs(std::abs(dy) - predicted);
                    g_errEma = g_errEma * 0.92f + err * 0.08f;
                    s = s * 0.97f + slope * 0.03f;
                    g_stats.dir = dy > 0.f ? 1 : -1;
                }
            }
            // the floor / ceiling memory fades when the wave moves far from it (another part of the level)
            if (g_floorY > -1e8f && y - g_floorY > 400.f) g_floorY = -1e9f;
            if (g_ceilY < 1e8f && g_ceilY - y > 400.f) g_ceilY = 1e9f;
        }
        if (!p1->m_isDart) {
            g_floorY = -1e9f;
            g_ceilY = 1e9f;
        }
        g_lastX = x;
        g_lastY = y;
        g_lastHeld = held;
        g_haveLast = true;
        g_stats.confidence = confidence();

        // the next orb (diagnostics)
        if (tickCount % 6 == 0) {
            scanLevel(layer);
            float at = 0.f;
            if (auto const* o = orbAhead(p1, st(240), &at)) {
                static constexpr std::pair<GameObjectType, char const*> NAMES[] = { { GameObjectType::YellowJumpRing, "yellow" }, { GameObjectType::PinkJumpRing, "pink" },
                    { GameObjectType::GravityRing, "blue" }, { GameObjectType::RedJumpRing, "red" }, { GameObjectType::DropRing, "black" },
                    { GameObjectType::GreenRing, "green" }, { GameObjectType::SpiderOrb, "spider" }, { GameObjectType::DashRing, "green dash" },
                    { GameObjectType::GravityDashRing, "pink dash" } };
                char const* name = "orb";
                for (auto const& [t, n] : NAMES) if (t == o->type) name = n;
                g_stats.pattern = fmt::format("{} in {:.0f}t{}", name, at, lastOfChain(o) ? " (last of its chain)" : "");
            }
            else {
                g_stats.pattern.clear();
            }
        }

        // the HUD
        static Ref<CCLabelBMFont> s_hud;
        static PlayLayer* s_hudLayer = nullptr;
        if (!c.hud) {
            if (s_hud && s_hudLayer == layer) s_hud->setVisible(false);
            return;
        }
        if (s_hud && (s_hudLayer != layer || !s_hud->getParent())) s_hud = nullptr;
        if (!s_hud) {
            s_hud = CCLabelBMFont::create("", "chatFont.fnt");
            s_hud->setAnchorPoint({ 1.f, 1.f });
            s_hud->setScale(0.42f);
            s_hud->setAlignment(kCCTextAlignmentRight);
            s_hud->setID("synca-alt2-hud");
            layer->addChild(s_hud, 9999);
            s_hudLayer = layer;
        }
        s_hud->setVisible(true);
        if (tickCount % 6 == 0) {
            auto win = CCDirector::get()->getWinSize();
            s_hud->setPosition({ win.width - 6.f, win.height - 30.f });
            s_hud->setString(statusText().c_str());
        }
    }

    $on_mod(Loaded) {
        reload();
    }
}
