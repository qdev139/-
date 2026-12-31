#include "spam.hpp"
#include "click.hpp"
#include "air_way.hpp"
#include "shapes.hpp"
#include "spam_map.hpp"
#include "trigger_plan.hpp"

#include <cmath>
#include <deque>

// THE SPAM ASSIST (v1.0.15): see spam.hpp

namespace synca::spam {
    namespace {
        // ================================================================ your finger
        std::deque<int> g_presses;           // the ticks of your last presses
        int g_edgeTick = -1000000;
        bool g_edgeDown = false;
        float g_holdLen = 9.f, g_idleLen = 9.f;   // how long you usually hold and let go while you spam
        bool g_on[SM_COUNT] = {};            // the guard, per gamemode
        // v1.0.16: the rhythm you have right now, so that a stop is seen as soon as your next click is overdue
        int g_lens[2][2] = {};               // the last two pauses [0] and holds [1]
        int g_fresh = 0;                     // presses since you last rested

        // how long your finger may stay as it is before you have stopped: the longer of the last two such strokes and a bit
        int restAfter() {
            int usual = std::max(g_lens[g_edgeDown][0], g_lens[g_edgeDown][1]);
            if (usual <= 0) return st(70);   // (not known yet)
            return std::max(st(16), usual + std::clamp(usual, st(8), st(16)));
        }

        double cpsNow() {
            size_t n = std::min<size_t>(g_presses.size(), 4);
            if (n < 3) return 0.0;
            int span = std::max(1, g_presses.back() - g_presses[g_presses.size() - n]);
            double cps = static_cast<double>(n - 1) * std::max(1, st(240)) / span;
            // a pause: the clicks a second can only be fewer than one press since then
            int quiet = tickCount - g_presses.back();
            return quiet > 0 ? std::min(cps, 1.6 * std::max(1, st(240)) / quiet) : cps;
        }
        void refreshGuard(int mode) {
            double cps = cpsNow(), start = studio.spam[mode].start;
            if (!g_on[mode]) g_on[mode] = cps >= start - 0.25;
            else if (cps < start * 0.62) g_on[mode] = false;   // (one uneven click does not switch it off)
        }

        // ================================================================ the wave as it really moves
        constexpr float SLOPE[2] = { 1.f, 2.f };   // normal / mini: units up or down per unit forward (measured in the game: exactly that)
        float g_error = 0.f;                 // how far off the steps were lately (units)
        float g_floor = -1e9f, g_ceil = 1e9f;
        float g_lastX = 0.f, g_lastY = 0.f;
        float g_speed = 0.f;                 // the speed the last tick was flown with
        bool g_have = false, g_held = false;
        int g_before = -1;                   // the stroke before that
        int g_since = 1000;                  // ticks since the button changed for the game
        int g_attempt = -1;

        // ================================================================ the map of the next ticks
        struct Look {
            Map map;
            MapSetup setup;
            int tick = -1000000;             // the tick its first step belongs to
            int level = -1, full = 0, step = 1;
            bool dual = false, movers = false, upside = false, mini = false;
            std::vector<shapes::Leg> way;
            shapes::Ahead ahead, ahead2;
            struct Leap { int t; float lo, hi, to; };
            std::vector<Leap> leaps;         // teleport portals on the way: who is between lo and hi at the end of tick t is at the height "to"
        };
        Look g_look, g_test;                 // (g_test: the made-up player of the test bench has eyes of its own)
        float g_anchor = NAN;                // where the spam is in open space

        bool g_timing = false;               // edges of yours wait in the queue for this assist
        bool g_corridor = false;             // ... only because of the walls, the assist itself is off (corridorEdge)
        bool g_pattern = false;              // ... with your usual next clicks at this place
        std::array<float, 3> g_usual {};     // (the x of each)
        int g_usualCount = 0;
        bool g_noWay = false;                // the last look found nothing that lives
        constexpr int g_reach = 10;          // the longest wait it looks at with the assist off (240-ticks)
        bool g_drive = false;                // Full has the button
        int g_driveTick = 0, g_leaving = -1;
        bool g_lost = false;                 // Full flies inside a wall (noclip): it steers back to the road
        int g_ahead = -1;                    // Aggressive clicked for you at this tick (your own click is still on its way)
        Counters g_count;
        std::string g_why = "-", g_debug;

        // the next tick's way forward: the last one, or what the speed portal that was just touched makes of it
        float stepX(PlayerObject* p) {
            float was = shapes::unitsPerSecond(g_speed), is = shapes::unitsPerSecond(p->m_playerSpeed);
            return g_speed > 0.f && was != is ? buf.tickDx * is / was : buf.tickDx;
        }
        // the wave stops at the level's floor and ceiling (10 units above it, the mini wave 6)
        float rideHalf(PlayerObject* p) { return p->m_vehicleSize < 1.f ? 6.f : 10.f; }

        bool waveOk(PlayLayer* layer, PlayerObject* p) {
            return layer && p && p->m_isDart && !p->m_isDead && !p->m_isSideways && !p->m_isDashing && !layer->m_isPlatformer && std::abs(buf.tickDx) > 0.05f && std::abs(buf.tickDx) < 40.f;
        }
        // two waves of one size fly the same steps: one table is enough for both
        bool dualOk(PlayerObject* p1, PlayerObject* p2) {
            return p2 && p2->m_isDart && !p2->m_isDead && !p2->m_isDashing && std::abs(p1->m_vehicleSize - p2->m_vehicleSize) < 0.01f && std::abs(shapes::placeOf(p1).x - shapes::placeOf(p2).x) < 1.f;
        }

        // v1.0.30 TELEPORT PORTALS THAT KEEP YOUR X (the lanes of GRIEF): the height they put you at. The map ended at every one of them, so the last click
        // before it was only right for the lane you were about to leave
        bool leapTo(GameObject* o, float& to) {
            if (!followLeaps || !o || o->m_objectType != GameObjectType::TeleportPortal) return false;
            auto const* t = tp::teleportNear(o->m_positionX, o->m_positionY, 1.0);
            if (!t || t->trigger || t->gravity != 0) return false;
            double x0, y0, x1, y1;   // (from two heights: one that keeps yours is no fixed exit)
            if (!tp::teleportLanding(*t, t->x, t->y, x0, y0) || !tp::teleportLanding(*t, t->x + 5.0, t->y + 5.0, x1, y1)) return false;
            if (std::abs(x0 - t->x) > 0.5 || std::abs(x1 - t->x - 5.0) > 0.5 || std::abs(y1 - y0) > 0.01) return false;
            to = static_cast<float>(y0);
            return true;
        }

        // what the wave does on its way: speed, size and gravity change in the portals it flies through
        void layWay(Look& k, PlayLayer* layer, PlayerObject* p, int ticks) {
            auto box = p->getObjectRect();
            bool mini = p->m_vehicleSize < 1.f, upside = p->m_isUpsideDown;
            float step = static_cast<float>(k.step);
            float dx = stepX(p), x = shapes::placeOf(p).x, units = shapes::unitsPerSecond(p->m_playerSpeed);
            float hw = std::max(1.f, box.size.width * 0.5f), hh = std::max(1.f, box.size.height * 0.5f);
            float bigW = mini ? hw / 0.6f : hw, bigH = mini ? hh / 0.6f : hh;
            k.way.clear();
            k.setup.up.clear();
            k.setup.down.clear();
            k.setup.dx.clear();
            k.setup.leap = 0.f;
            k.leaps.clear();
            float const height = shapes::placeOf(p).y;
            auto const& portals = shapes::portals(layer);
            bool right = dx > 0.f;
            std::vector<uint8_t> used;
            auto inside = [&](CCRect const& r, float at, float w) { return at + w > r.getMinX() && at - w < r.getMaxX(); };
            float reach = 0.f;
            size_t first = 0;
            if (right) first = static_cast<size_t>(std::partition_point(portals.begin(), portals.end(), [&](auto const& q) { return q.rect.getMinX() < x - 120.f; }) - portals.begin());
            std::vector<size_t> nearby;
            float end = x + dx * 2.f * step * static_cast<float>(ticks);
            for (size_t i = first; i < portals.size() && (!right || portals[i].rect.getMinX() < end); ++i) {
                auto const& r = portals[i].rect;
                if (!right && (r.getMaxX() < end || r.getMinX() > x)) continue;
                if (inside(r, x, hw)) continue;   // (already in it: it did what it does)
                if (portals[i].obj->m_objectType == GameObjectType::WavePortal || portals[i].obj->m_isGroupDisabled) continue;
                nearby.push_back(i);
            }
            used.assign(nearby.size(), 0);
            for (int t = 0; t < ticks; ++t) {
                float slope = SLOPE[mini ? 1 : 0];
                float d = std::abs(dx) * step;
                x += dx * step;
                // held = against its gravity
                k.setup.up.push_back(upside ? -d * slope : d * slope);
                k.setup.down.push_back(upside ? d * slope : -d * slope);
                k.setup.dx.push_back(d);
                reach += d * slope;
                k.way.push_back({ x, mini ? bigW * 0.6f : bigW, mini ? bigH * 0.6f : bigH });
                bool stop = false;
                for (size_t n = 0; n < nearby.size(); ++n) {
                    if (used[n]) continue;
                    auto const& q = portals[nearby[n]];
                    if (!inside(q.rect, x, k.way.back().halfW)) continue;
                    if (float to = 0.f; q.what == shapes::P_END && !k.dual && k.step == 1 && leapTo(q.obj, to)) {
                        k.leaps.push_back({ t, q.rect.getMinY() - k.way.back().halfH, q.rect.getMaxY() + k.way.back().halfH, to });
                        k.setup.leap = std::max(k.setup.leap, std::abs(to - height));
                        continue;   // (as long as it is in the portal, every tick)
                    }
                    used[n] = 1;
                    float y0 = shapes::placeOf(p).y;
                    if (q.rect.getMinY() - k.way.back().halfH > y0 + reach || q.rect.getMaxY() + k.way.back().halfH < y0 - reach) continue;
                    switch (q.what) {
                        case shapes::P_GRAV_UP: upside = true; break;
                        case shapes::P_GRAV_DOWN: upside = false; break;
                        case shapes::P_GRAV_TOGGLE: upside = !upside; break;
                        case shapes::P_MINI: mini = true; break;
                        case shapes::P_BIG: mini = false; break;
                        case shapes::P_SPEED:
                            dx *= q.speed / units;
                            units = q.speed;
                            break;
                        default: stop = true; break;
                    }
                }
                if (stop) break;
            }
            k.setup.ticks = static_cast<int>(k.way.size());
        }

        // ================================================================ learning (v1.0.18)
        // What the wave crashed into while Full was flying is remembered as a box. The next time, being in that box costs something, so another
        // way that lives is taken; where there is none it changes nothing. A crash at the same spot again: it is seen earlier (the box grows back).
        struct Crash {
            float x0, y0, x1, y1;
            int times = 1, fine = 0;
            float from() const { return x0 - 60.f * static_cast<float>(times - 1); }
        };
        constexpr int CRASH_TIMES = 5;
        std::vector<Crash> g_crashes;
        std::string g_learnKey;
        bool g_learnDirty = false;
        int g_lastDrive = -1000000;

        void avoidCrashes(Look& k) {
            if (k.level != L_FULL) return;
            for (auto const& c : g_crashes) {
                for (size_t t = 0; t < k.way.size(); ++t) {
                    float x = k.way[t].x;
                    if (x >= c.from() && x <= c.x1) k.map.soft(static_cast<int>(t), c.y0, c.y1, 4.f);
                }
            }
        }
        // ================================================================ the road (v1.0.17)
        // The table only knows what lives. The road looks further, over a second ahead: all gaps between the walls,
        // which of them lead into each other, and of those the way that goes on the longest and stays the widest.
        constexpr int ROAD_STEP = 3, ROAD_LEN = 110;
        struct Gap {
            float lo, hi;                    // free for the icon's middle
            float rlo = 1.f, rhi = 0.f;      // the part of it the wave can get to (rlo > rhi: none)
            float cost = 0.f;
            int next = -1;
        };
        Look g_far;
        std::vector<std::vector<Gap>> g_gaps;
        std::vector<float> g_road;           // per step of it: the height to be at, NAN = open space

        // only for a wave that is inside a wall (noclip): every gap counts as reached, the near ones a little more. In normal flight the table finds
        // the easy way by itself (measured: never the narrow one of two), and a second opinion only made it worse
        void findRoad(int step, PlayLayer* layer, PlayerObject* p1, float y0) {
            auto& k = g_far;
            k.step = step * ROAD_STEP;
            layWay(k, layer, p1, ROAD_LEN);
            g_road.clear();
            int n = static_cast<int>(k.way.size());
            if (n < 2) return;
            shapes::blockedAhead(layer, k.way, k.ahead);
            if (g_gaps.size() < static_cast<size_t>(n)) g_gaps.resize(static_cast<size_t>(n));
            static std::vector<std::pair<float, float>> taken;
            float low = std::max(g_floor, y0 - 700.f), high = std::min(g_ceil, y0 + 700.f);
            auto dy = [&](int t) { return std::abs(k.setup.up[static_cast<size_t>(t)]) * 1.05f; };
            for (int t = 0; t < n; ++t) {
                auto& gaps = g_gaps[static_cast<size_t>(t)];
                gaps.clear();
                taken.clear();
                for (auto const& w : k.ahead.at[static_cast<size_t>(t)]) taken.emplace_back(w.lo, w.hi);
                std::sort(taken.begin(), taken.end());
                float at = low;
                auto add = [&](float to) { if (to - at > 2.f) gaps.push_back({ at, to }); };
                for (auto const& w : taken) {
                    if (w.first > at) add(std::min(w.first, high));
                    at = std::max(at, w.second);
                    if (at >= high) break;
                }
                if (at < high) add(high);
                // what can be reached
                for (auto& g : gaps) {
                    auto reach = [&](float a, float b) {
                        a = std::max(a - dy(t), g.lo);
                        b = std::min(b + dy(t), g.hi);
                        if (a > b) return;
                        g.rlo = g.rlo > g.rhi ? a : std::min(g.rlo, a);
                        g.rhi = std::max(g.rhi, b);
                    };
                    if (t == 0) {
                        g.rlo = g.lo;
                        g.rhi = g.hi;
                    }
                    else for (auto const& f : g_gaps[static_cast<size_t>(t - 1)]) if (f.rlo <= f.rhi) reach(f.rlo, f.rhi);
                }
            }
            for (int t = n - 1; t >= 0; --t) {
                for (auto& g : g_gaps[static_cast<size_t>(t)]) {
                    float tight = std::max(0.f, 1.f - (g.hi - g.lo) / 50.f), best = t == n - 1 ? 0.f : 50.f * static_cast<float>(n - 1 - t);
                    g.next = -1;
                    if (t < n - 1) {
                        auto const& then = g_gaps[static_cast<size_t>(t + 1)];
                        float d = dy(t + 1);
                        for (size_t i = 0; i < then.size(); ++i) {
                            auto const& h = then[i];
                            if (h.rlo > h.rhi || g.rlo - d > h.hi || g.rhi + d < h.lo || h.cost >= best) continue;
                            best = h.cost;
                            g.next = static_cast<int>(i);
                        }
                    }
                    g.cost = best + tight * tight;
                }
            }
            int at = -1;
            float best = 1e9f;
            auto const& start = g_gaps[0];
            for (size_t i = 0; i < start.size(); ++i) {
                if (start[i].rlo > start[i].rhi) continue;
                float c = start[i].cost + 0.05f * std::max({ 0.f, start[i].lo - y0, y0 - start[i].hi });
                if (c < best) { best = c; at = static_cast<int>(i); }
            }
            if (at < 0) return;
            static std::vector<int> way;
            way.clear();
            for (int t = 0; t < n && at >= 0; ++t) {
                way.push_back(at);
                at = g_gaps[static_cast<size_t>(t)][static_cast<size_t>(at)].next;
            }
            // the middle of each; in open space it gets ready for the next gap
            g_road.assign(static_cast<size_t>(n), NAN);
            float then = NAN;
            for (int t = static_cast<int>(way.size()) - 1; t >= 0; --t) {
                auto const& g = g_gaps[static_cast<size_t>(t)][static_cast<size_t>(way[static_cast<size_t>(t)])];
                if (g.hi - g.lo < 170.f) then = (g.lo + g.hi) * 0.5f;
                else if (!std::isnan(then)) then = std::clamp(then, g.lo + 30.f, g.hi - 30.f);
                g_road[static_cast<size_t>(t)] = then;
            }
        }

        // the middle of the gap it flies through (the way goes on in the nearest free height), and nothing where there is no gap
        void layLine(Look& k, float y0, bool lost) {
            size_t n = k.way.size();
            std::vector<float> mid(n, NAN);
            float at = y0;
            for (size_t t = 0; t < n; ++t) {
                auto const& walls = k.ahead.at[t];
                for (int pass = 0; pass < 6; ++pass) {
                    bool moved = false;
                    for (auto const& w : walls) {
                        if (at <= w.lo || at >= w.hi) continue;
                        at = at - w.lo < w.hi - at ? w.lo - 0.01f : w.hi + 0.01f;
                        moved = true;
                    }
                    if (!moved) break;
                }
                float lo = g_floor, hi = g_ceil;
                for (auto const& w : walls) {
                    if (w.hi <= at) lo = std::max(lo, w.hi);
                    else if (w.lo >= at) hi = std::min(hi, w.lo);
                }
                if (lo > -1e8f && hi < 1e8f && hi - lo < 170.f) mid[t] = at = (lo + hi) * 0.5f;
            }
            // out of a wall: not the nearest gap, but the wide one that goes on
            if (lost && !g_road.empty()) {
                for (size_t t = 0; t < n; ++t) mid[t] = g_road[std::min(g_road.size() - 1, t / ROAD_STEP)];
            }
            // the spots between two spikes belong to the gap; steps become ramps
            int soft = st(12) / k.step;
            k.setup.line.assign(n, NAN);
            for (int t = 0; t < static_cast<int>(n); ++t) {
                float sum = 0.f;
                int c = 0;
                for (int j = std::max(0, t - soft); j <= std::min(static_cast<int>(n) - 1, t + soft); ++j) {
                    if (std::isnan(mid[static_cast<size_t>(j)])) continue;
                    sum += mid[static_cast<size_t>(j)];
                    ++c;
                }
                k.setup.line[static_cast<size_t>(t)] = c ? sum / static_cast<float>(c) : g_anchor;
            }
            // (behind a teleport the middle of the lane it came from means nothing)
            if (!k.leaps.empty()) for (size_t t = static_cast<size_t>(k.leaps.front().t); t < n; ++t) k.setup.line[t] = NAN;
        }

        // how a level wants the wave to fly
        void taste(Look& k, int level, int full) {
            float step = std::abs(buf.tickDx) * static_cast<float>(k.step) * SLOPE[k.mini ? 1 : 0];
            k.setup.full = std::clamp(full, 3, Map::MAX_FULL);
            k.setup.least = 4;
            // the quicker the wave goes up and down, the more air it needs around a saw
            k.setup.comfort = std::clamp(step * 9.f, 12.f, 26.f);
            k.setup.skin = std::clamp(step * 2.2f, 2.5f, 8.f) + std::min(2.f, g_error * 2.f);
            k.setup.comfortCost = level == L_SAFE ? 0.12f : 1.f;
            k.setup.skinCost = level == L_SAFE ? 6.f : 14.f;
            k.setup.pull = level == L_SAFE ? 0.f : 0.35f;
            k.setup.shortCost = 4.f;
            // Full clicks in a beat of its own (the CPS you set); Aggressive and Safe have your clicks, and those have a beat already
            k.setup.beat = beatOn && level == L_FULL && &k == &g_look ? static_cast<int>(std::lround(240.0 / std::clamp(studio.spam[SM_WAVE].cps, CPS_LOW, CPS_HIGH))) : 0;
            k.setup.quickCost = quickCost;
            k.setup.quick = 5;
            if (&k != &g_look) k.setup.beat = testBeat;
            k.setup.beatCost = beatCost;
            k.setup.tinyCost = tinyCost;
        }

        // the table for the wave as it is now; its first step is the tick `from`
        bool build(Look& k, PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int level, int full, int from) {
            auto began = std::chrono::steady_clock::now();
            k.step = std::max(1, static_cast<int>(std::lround(st(240) / 240.f)));
            k.mini = p1->m_vehicleSize < 1.f;
            k.upside = p1->m_isUpsideDown;
            k.dual = p2 != nullptr;
            k.level = level;
            k.full = full;
            k.tick = from;
            layWay(k, layer, p1, 144);
            if (k.setup.ticks < 2) return false;
            shapes::blockedAhead(layer, k.way, k.ahead);
            k.movers = k.ahead.planned + k.ahead.guessed > 0;
            k.setup.y0 = shapes::placeOf(p1).y;
            g_floor = layer->getMinPortalY() + rideHalf(p1);
            g_ceil = layer->getMaxPortalY() - rideHalf(p1);
            if (g_ceil - g_floor < 30.f || k.setup.y0 < g_floor - 1.f || k.setup.y0 > g_ceil + 1.f) {   // (not where the wave is: no floor to count on)
                g_floor = -1e9f;
                g_ceil = 1e9f;
            }
            k.setup.floorY = g_floor;
            k.setup.ceilY = g_ceil;
            bool lost = &k == &g_look && g_lost && !p2;
            if (lost) findRoad(k.step, layer, p1, k.setup.y0);
            layLine(k, k.setup.y0, lost);
            taste(k, level, full);
            k.map.start(k.setup);
            // a block the wave already runs along lets it run on
            int riding = -1;
            for (auto const& w : k.ahead.at[0]) if (w.kind == 1 && (std::abs(k.setup.y0 - w.lo) < 1.2f || std::abs(k.setup.y0 - w.hi) < 1.2f)) riding = w.id;
            for (int t = 0; t < k.setup.ticks; ++t) for (auto const& w : k.ahead.at[static_cast<size_t>(t)]) k.map.wall(t, w.lo, w.hi, w.kind == 3 || (w.kind == 1 && w.id == riding));
            for (auto const& leap : k.leaps) k.map.jump(leap.t, leap.lo, leap.hi, leap.to);
            if (p2) {   // the other wave keeps its distance (same gravity) or is the mirror picture: its walls, seen from this one
                bool same = p1->m_isUpsideDown == p2->m_isUpsideDown;
                float c = same ? shapes::placeOf(p2).y - k.setup.y0 : shapes::placeOf(p2).y + k.setup.y0;
                shapes::blockedAhead(layer, k.way, k.ahead2);
                for (int t = 0; t < k.setup.ticks; ++t) for (auto const& w : k.ahead2.at[static_cast<size_t>(t)]) {
                    if (same) k.map.wall(t, w.lo - c, w.hi - c, w.kind == 3);
                    else k.map.wall(t, c - w.hi, c - w.lo, w.kind == 3);
                }
            }
            if (&k == &g_look && g_learnOn) avoidCrashes(k);
            k.map.solve();
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
            ++g_count.maps;
            g_count.mapMs += ms;
            g_count.mapTop = std::max(g_count.mapTop, ms);
            return true;
        }

        // the tick of the table that is "now", or -1 when it does not fit the wave any more
        int placeIn(Look& k, PlayerObject* p1, PlayerObject* p2, int now, int level, int full) {
            int ago = now - k.tick;
            if (ago < 0 || k.level != level || k.full != full || k.dual != (p2 != nullptr) || k.way.empty()) return -1;
            int at = ago / k.step;
            if (at >= k.setup.ticks - 1 || at >= Map::KEEP - 4) return -1;
            if (at >= (k.movers ? 6 : 14)) return -1;
            // v1.0.25: something moves around here: a new picture of the walls every tick (while Full flies: every third)
            if (liveMoves && at >= (offDuty() ? 1 : 3)) {
                float here = shapes::placeOf(p1).x, far1 = here + buf.tickDx * 150.f;
                if (shapes::movingBetween(std::min(here, far1) - 60.f, std::max(here, far1) + 60.f) > 0) return -1;
            }
            float x = at > 0 ? k.way[static_cast<size_t>(at - 1)].x : k.way[0].x - stepX(p1) * static_cast<float>(k.step);
            float late = static_cast<float>(ago - at * k.step) * buf.tickDx;
            if (std::abs(shapes::placeOf(p1).x - late - x) > std::abs(buf.tickDx) * 0.6f + 0.2f) return -1;
            if (at > 0 && k.map.offGrid(shapes::placeOf(p1).y) > 0.12f) return -1;
            if (at == 0 && (k.upside != p1->m_isUpsideDown || k.mini != (p1->m_vehicleSize < 1.f))) return -1;
            return at;
        }
        int ensureMap(Look& k, PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, int level, int full) {
            int at = placeIn(k, p1, p2, now, level, full);
            if (at >= 0) {
                // the gravity or the size is not what the table expected: a portal was missed, or it was never one for us
                float up = k.setup.up[static_cast<size_t>(at)];
                bool upside = up < 0.f, mini = std::abs(up) > k.setup.dx[static_cast<size_t>(at)] * 1.5f;
                if (upside == p1->m_isUpsideDown && mini == (p1->m_vehicleSize < 1.f)) return at;
            }
            return build(k, layer, p1, p2, level, full, now) ? 0 : -1;
        }

        int since() { return std::max(1, g_since / g_look.step); }
        int before() { return g_before > 0 ? std::max(1, g_before / g_look.step) : -1; }

        // the shortest stroke that still looks like yours, in steps of the map
        int quickStroke() {
            if (!evenOn) return 5;
            return std::clamp(static_cast<int>(std::lround(std::min(g_holdLen, g_idleLen) * evenPart)) / g_look.step, waveLow, waveHigh);
        }

        // your next clicks, as far as anybody can know them: the ones that wait, then the usual length of a hold and a pause
        int yourEdges(int at, int now, bool extra, bool down, Map::Edge* e) {
            int n = 0;
            int wait = 0;
            // (a longest wait of a few ticks is no reason for a tiny stroke: every one may wait until the one before it is long enough)
            int least = evenOn ? quickStroke() * g_look.step : 0, before = evenOn ? -g_since : -1000;
            auto add = [&](int from, int until) {
                if (n < Map::EDGES) {
                    until = std::max(until, before + least);
                    before = until;
                    e[n] = { at + std::max(0, from) / g_look.step, at + std::max(0, until) / g_look.step };
                    ++n;
                }
            };
            for (auto const& q : buf.queue) {
                wait = longestWait(SM_WAVE, q.down);
                if (n < 3) add(0, q.queuedAt + wait - now);
            }
            if (extra) add(0, longestWait(SM_WAVE, down));
            if (g_pattern) {
                float x = shapes::placeOf(GameManager::get()->m_playLayer->m_player1).x, dx = std::max(0.05f, std::abs(buf.tickDx));
                bool next = extra ? !down : !buf.queue.back().down;
                for (int i = n - 1; i < g_usualCount && n < Map::EDGES - 1; ++i, next = !next) {   // (n - 1: the ones you made already)
                    int from = static_cast<int>(std::lround((g_usual[static_cast<size_t>(i)] - x) / dx));
                    add(from, from + longestWait(SM_WAVE, next));
                }
                return n;
            }
            float t = static_cast<float>(g_edgeTick - now);
            bool d = g_edgeDown;
            while (n < 4) {
                t += d ? g_holdLen : g_idleLen;
                d = !d;
                int from = std::max(n, static_cast<int>(std::lround(t)));   // (late already: any moment now)
                add(from, from + longestWait(SM_WAVE, d));
            }
            return n;
        }

        // the stroke you usually make
        int yourStroke() { return std::clamp(static_cast<int>(std::lround((g_holdLen + g_idleLen) * 0.5f)) / g_look.step, 6, 14); }

        // now, or one more tick?
        bool goesNow(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, int level, bool extra, bool down, bool held) {
            g_noWay = false;
            int at = ensureMap(g_look, layer, p1, p2, now, level, yourStroke());
            if (at < 0) {
                g_noWay = offDuty();
                g_why = "no look ahead here";
                return true;
            }
            auto began = std::chrono::steady_clock::now();
            g_look.map.quick(quickStroke());
            Map::Edge e[Map::EDGES];
            int n = yourEdges(at, now, extra, down, e);
            auto v = g_look.map.yours(at, shapes::placeOf(p1).y, held, since(), e, n, level == L_SAFE ? 0.6f : 0.05f);
            g_debug = fmt::format("at {} since {} held {} go {:.1f} wait {:.1f} raw {:.1f} clear {:.1f} edges", at, since(), held, v.go, v.wait, v.raw, v.rawClear);
            for (int i = 0; i < n; ++i) g_debug += fmt::format(" {}..{}", e[i].from - at, e[i].until - at);
            if (askLog) say("ASK t{} x {:.1f} y {:.1f} pattern {} L{} extra {} down {} | {}", now, shapes::placeOf(p1).x, shapes::placeOf(p1).y, g_pattern, level, extra, down, g_debug);
            g_count.askMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
            ++g_count.asks;
            if (level == L_SAFE && v.raw < Map::DEAD && v.rawClear > g_look.setup.comfort * 0.8f) {
                g_why = "fine as you made it";
                return true;
            }
            g_noWay = v.go >= Map::DEAD && v.wait >= Map::DEAD;
            g_why = v.go >= Map::DEAD && v.wait >= Map::DEAD ? "nothing lives, the longest way" : v.go < Map::DEAD ? "the best tick" : "now it would die";
            // v1.0.24: no timing is known to live. Waiting for "the longest way" held releases up to ten ticks into the slopes of Tidal Wave
            if (offDuty() && hopeless > 0 && v.go >= Map::DEAD && v.wait >= Map::DEAD && (hopeless == 1 || !down)) {
                g_why = "no way is known to live, it is yours";
                return !evenOn || g_since >= quickStroke() * g_look.step;   // (as you made it, and not right behind the one before it)
            }
            return v.go <= v.wait;
        }

        void flipped(bool held) {
            g_held = held;
            g_before = g_since < st(60) ? g_since : -1;
            g_since = 0;
        }
        // (v1.0.32: a click that came in the tick of the last switch still saw the long stroke before it, and went out right behind it)
        void seeSwitch() {
            if (buf.appliedInput != g_held) flipped(buf.appliedInput);
        }

        // ================================================================ Full
        int fullStroke() { return std::max(3, static_cast<int>(std::lround(120.0 / std::clamp(studio.spam[SM_WAVE].cps, CPS_LOW, CPS_HIGH)))); }

        void driveOn(PlayerObject* p1) {
            g_drive = true;
            g_ahead = -1;
            g_driveTick = tickCount;
            g_leaving = -1;
            g_lost = false;
            g_anchor = shapes::placeOf(p1).y;
            g_timing = false;
            waveHoldCancel();
            queueClear('h', "the spam assist (Full) flies from here on");
            buf.autoTagLast = tickCount;
            if (pathFollowActive()) endPathFollow(GameManager::get()->m_playLayer, "the spam assist flies the wave");
            say("spam assist FULL: you spam {:.1f} CPS, it flies the wave ({} CPS)", cpsNow(), studio.spam[SM_WAVE].cps);
        }

        void driveStep(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2) {
            bool held = buf.appliedInput;
            g_lastDrive = tickCount;
            int at = ensureMap(g_look, layer, p1, p2, tickCount, L_FULL, fullStroke());
            if (at < 0) {
                stop(layer, "no look ahead here");
                return;
            }
            float y = shapes::placeOf(p1).y;
            auto c = g_look.map.choose(at, y, held, since(), before());
            g_debug = fmt::format("at {} since {} held {} stay {:.1f} flip {:.1f} full {} line {:.1f} floor {:.0f} ceil {:.0f} p2 {:.1f} lost {}", at, since(), held, c.stay, c.flip, g_look.full, g_look.setup.line[static_cast<size_t>(at)], g_floor, g_ceil, p2 ? shapes::placeOf(p2).y : -1.f, g_lost);
            // inside a wall and still alive (noclip): nothing in the table lives, so it would just go on up to the ceiling. Back to the road instead
            if (!g_lost && !p2 && !c.lives()) {
                for (auto const& w : g_look.ahead.at[static_cast<size_t>(at)]) if (w.kind != 3 && y > w.lo + 1.f && y < w.hi - 1.f) g_lost = true;
                if (g_lost) learnCrash(layer, nullptr);
                if (g_lost) g_look.tick = -1000000;   // (a new look, with the road from in here)
                if (g_lost && buf.explain) say("spam assist FULL: inside a wall, back to the way");
            }
            else if (g_lost && c.lives()) {
                g_lost = false;
                g_look.tick = -1000000;
            }
            // you stopped: the button is yours again at once; only where that is a crash it steers round it first, for 0.05 s and no longer
            bool over = resting() || !spamming(SM_WAVE);
            if (over && g_leaving < 0) g_leaving = tickCount;
            if (!over) g_leaving = -1;
            if (g_leaving >= 0) {
                int left = tickCount - g_leaving;
                bool yours = buf.realInput;
                // what your finger does now, held for the next 0.15 s
                float py = y;
                bool safe = true;
                for (int t = at; t < std::min(at + st(36) / g_look.step, g_look.map.ticks() - 1) && safe; ++t) {
                    py = g_look.map.moved(t, py, yours);
                    safe = !g_look.map.deadAt(t + 1, py);
                }
                if (safe || left >= st(12)) {
                    stop(layer, "your spam is over");
                    return;
                }
            }
            bool turn = c.flip < c.stay;
            if (g_lost) {
                float to = g_look.setup.line[std::min(g_look.setup.line.size() - 1, static_cast<size_t>(at + 8))];
                bool rises = (held ? g_look.setup.up : g_look.setup.down)[static_cast<size_t>(at)] > 0.f;
                float slack = std::abs(g_look.setup.up[static_cast<size_t>(at)]) * 4.f;
                turn = !std::isnan(to) && since() >= 4 && (rises ? y > to + slack : y < to - slack);
            }
            if (turn) {
                sendButton(layer, !held);
                flipped(!held);
                ++g_count.flips;
                buf.autoTagLast = tickCount;
            }
        }
    }

    namespace {
        // ================================================================ Aggressive: your finger is late
        constexpr float LATE = 8.f;   // (what one more tick of waiting has to cost before it clicks for you)
        void lateStep(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2) {
            bool held = buf.appliedInput;
            if (g_ahead < 0 && (held != buf.realInput || !buf.queue.empty() || !spamming(SM_WAVE) || resting())) return;
            int at = ensureMap(g_look, layer, p1, p2, tickCount, L_AGGRESSIVE, yourStroke());
            if (at < 0) {
                if (g_ahead >= 0) {
                    g_ahead = -1;   // (the button goes back to your finger, engine_assists.cpp)
                }
                return;
            }
            auto c = g_look.map.choose(at, shapes::placeOf(p1).y, held, since(), before());
            bool must = c.flip + LATE < c.stay;
            if (g_ahead >= 0) {
                // your click never came: back to your finger as soon as that is fine
                int waited = tickCount - g_ahead;
                // (v1.0.31: while you spam your click is only a little late. Handing the button back right before it came made two tiny strokes out of one)
                int patience = evenOn && !resting() ? std::max(st(14), g_edgeTick + static_cast<int>((g_edgeDown ? g_holdLen : g_idleLen) * 1.5f) + st(4) - g_ahead) : st(14);
                if (!must && !(waited > patience && c.flip <= c.stay + 1.f) && waited < st(60)) return;
                g_ahead = -1;
            }
            else {
                if (!must) return;
                if (evenOn && c.flip >= Map::DEAD && g_since < quickStroke() * g_look.step) return;   // (nothing lives either way: no second click right behind yours)
                g_ahead = tickCount;
            }
            sendButton(layer, !held);
            flipped(!held);
            ++g_count.flips;
            buf.autoTagLast = tickCount;
            if (buf.explain) say("spam assist: {} for you (one tick later {})", held ? "released" : "pressed", c.stay >= Map::DEAD ? "is a crash" : "is too close");
        }
    }

    // ================================================================ settings
    void load() {
        auto* mod = Mod::get();
        bool fresh = !mod->hasSavedValue("spam-level-wave");
        if (fresh) {
            // a setup from before v1.0.15: its preset (0-9) and the gamemodes that were on
            int old = static_cast<int>(mod->getSavedValue<int64_t>("alt-engine-preset", -1));
            int level = old < 0 ? L_AGGRESSIVE : old == 0 ? L_SAFE : old == 3 || old >= 10 ? L_FULL : L_AGGRESSIVE;
            int start = static_cast<int>(mod->getSavedValue<int64_t>("a2-start-cps", 8));
            int cps = static_cast<int>(mod->getSavedValue<int64_t>("a2-target-cps", 15));
            for (int m = 0; m < SM_COUNT; ++m) {
                auto& s = studio.spam[m];
                s = SpamMode {};
                bool was = m == SM_CUBE ? mod->getSettingValue<bool>("cube-spam")
                    : mod->getSavedValue<bool>(fmt::format("studio-alt-{}", SPAM_MODE_KEYS[m]), m != SM_ROBOT);
                s.level = was ? level : L_OFF;
                s.start = std::clamp(m == SM_CUBE ? static_cast<int>(mod->getSettingValue<int64_t>("cube-spam-cps")) : start, START_LOW, START_HIGH);
                s.cps = std::clamp(cps, CPS_LOW, CPS_HIGH);
            }
            studio.spamOrbs = mod->getSavedValue<bool>("a2-orb-spam", true);
            saveAll();
        }
        else {
            SpamMode const def;
            for (int m = 0; m < SM_COUNT; ++m) {
                auto& s = studio.spam[m];
                auto get = [&](char const* what, int fallback, int lo, int hi) {
                    return static_cast<int>(std::clamp<int64_t>(mod->getSavedValue<int64_t>(fmt::format("spam-{}-{}", what, SPAM_MODE_KEYS[m]), fallback), lo, hi));
                };
                s.level = get("level", m == SM_ROBOT ? L_OFF : def.level, L_OFF, L_FULL);
                s.start = get("start", def.start, START_LOW, START_HIGH);
                s.wait = get("wait", def.wait, 0, WAIT_HIGH);
                s.cps = get("cps", def.cps, CPS_LOW, CPS_HIGH);
            }
            studio.spamOrbs = mod->getSavedValue<bool>("spam-orbs", true);
        }
        g_look.tick = -1000000;
    }

    void save(int mode) {
        auto* mod = Mod::get();
        auto const& s = studio.spam[mode];
        auto put = [&](char const* what, int value) { mod->setSavedValue<int64_t>(fmt::format("spam-{}-{}", what, SPAM_MODE_KEYS[mode]), value); };
        put("level", s.level);
        put("start", s.start);
        put("wait", s.wait);
        put("cps", s.cps);
        g_look.tick = -1000000;
    }

    void saveAll() {
        for (int m = 0; m < SM_COUNT; ++m) save(m);
        Mod::get()->setSavedValue("spam-orbs", studio.spamOrbs);
    }

    void preset(int level) {
        level = std::clamp(level, static_cast<int>(L_SAFE), static_cast<int>(L_FULL));
        for (auto& m : studio.spam) m.level = level;
        saveAll();
    }

    int presetNow() {
        int level = studio.spam[SM_WAVE].level;
        for (int m = 0; m < SM_COUNT; ++m) if (studio.spam[m].level != level) return -1;
        return level;
    }

    int level(int mode) { return studio.altOn && buf.enabled ? studio.spam[std::clamp(mode, 0, SM_COUNT - 1)].level : static_cast<int>(L_OFF); }

    bool mayAdd() {
        auto* layer = GameManager::get()->m_playLayer;
        return buf.autoNormalRuns || (layer && layer->m_isPracticeMode);
    }

    bool canAdd(int mode, int level) {
        return mode == SM_WAVE ? level >= L_AGGRESSIVE : level == L_FULL && (mode == SM_BALL || mode == SM_UFO || mode == SM_SPIDER || mode == SM_SWING);
    }

    bool adds() {
        for (int m = 0; m < SM_COUNT; ++m) if (canAdd(m, level(m))) return true;
        return false;
    }

    std::string settingsLine() {
        std::string text = fmt::format("spam assist {}{}:", studio.altOn ? "on" : "off", studio.spamOrbs ? "" : ", orb spam off");
        for (int m = 0; m < SM_COUNT; ++m) {
            auto const& s = studio.spam[m];
            text += fmt::format("{} {} {} from {} CPS", m ? "," : "", SPAM_MODE_KEYS[m], LEVEL_NAMES[s.level], s.start);
            if (s.wait > 0) text += fmt::format(" wait {}t", s.wait);
            if (m == SM_WAVE && buf.waveDirectSpam) text += " (direct input key is on)";
            if (m == SM_WAVE) text += fmt::format(" flies at {}", s.cps);
        }
        return text;
    }

    int levelNow(int mode) {
        int l = level(mode);
        return l == L_FULL && !mayAdd() ? static_cast<int>(L_AGGRESSIVE) : l;
    }

    double fingerCps() { return cpsNow(); }

    int strokeNow() {
        seeSwitch();
        return g_since;
    }
    int evenStroke(bool down) {
        if (!evenOn || g_fresh < 3 || resting() || cpsNow() < 6.0) return 0;
        return std::clamp(static_cast<int>(std::lround((down ? g_idleLen : g_holdLen) * evenPart)), st(3), st(evenMost));
    }

    int leastStroke(bool down) {
        if (int even = evenStroke(down); even > 0 || !evenOn) return std::max(1, even);
        return std::clamp(static_cast<int>(std::lround(g_lens[!down][1] * evenPart)), 1, st(waveLow));   // (no rhythm known yet: the stroke you just made)
    }

    bool spamming(int mode) {
        refreshGuard(mode);
        return g_on[mode];
    }

    bool offDuty() { return level(SM_WAVE) == L_OFF || (dutyByCps && !g_drive && !(g_timing && !g_corridor) && !spamming(SM_WAVE)); }

    bool resting() { return tickCount - g_edgeTick > restAfter(); }
    bool fresh() { return g_fresh >= 3 && !resting(); }

    int longestWait(int mode, bool down) {
        int own = studio.spam[mode].wait;
        bool buffer = mode == SM_WAVE && offDuty();   // (the longest wait of the spam assist is not the buffer's)
        if (own > 0 && !buffer) return st(own);
        // the buffer's window of this gamemode (a wave release has its own)
        int window = studio.perMode ? studio.modeRolled[mode] : mode == SM_WAVE ? buf.ticksWave : mode == SM_SHIP ? buf.shipMaxDelay : buf.ticksAll;
        if (mode == SM_WAVE && !down && studio.relRolled[0] > 0) window = studio.relRolled[0];
        // (v1.0.25: the first look used 18 and the ones after it 10, so one and the same click came out this way or that)
        if (buffer) return st(std::clamp(window, 6, g_reach));
        return st(std::clamp(window, 6, studio.spam[mode].level == L_SAFE ? 10 : 18));
    }

    bool helps(PlayerObject* p1, PlayerObject* p2) {
        if (!p1) return false;
        int mode = studioModeFor(p1, p2);
        return level(mode) > L_OFF && spamming(mode);
    }

    void finger(PlayerObject* p1, PlayerObject* p2, bool down) {
        int now = tickCount, ago = now - g_edgeTick;
        if (resting()) {   // (a new spam: its rhythm is learned again)
            g_fresh = 0;
            for (auto& two : g_lens) two[0] = two[1] = 0;
        }
        else if (ago > 0 && g_edgeDown != down) {
            auto& two = g_lens[g_edgeDown];
            two[0] = two[1];
            two[1] = ago;
        }
        if (down) ++g_fresh;
        if (ago > 0 && ago < st(40) && g_edgeDown != down) {
            float& len = g_edgeDown ? g_holdLen : g_idleLen;
            len = len * 0.6f + static_cast<float>(ago) * 0.4f;
        }
        else if (ago >= st(40)) g_holdLen = g_idleLen = static_cast<float>(st(9));
        g_edgeTick = now;
        g_edgeDown = down;
        if (down) {
            g_presses.push_back(now);
            while (g_presses.size() > 6) g_presses.pop_front();
        }
        if (p1) refreshGuard(studioModeFor(p1, p2));
    }

    Edge onEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down) {
        if (offDuty() && g_corridor && g_timing && !buf.queue.empty()) {   // (the click before this one still waits for its place)
            queueInput(buf.queue.back().ticksLeft + 1, down);
            buf.queue.back().planned = longestWait(SM_WAVE, down);
            return Edge::Held;
        }
        if (g_p2.active || !waveOk(layer, p1) || level(SM_WAVE) == L_OFF) return Edge::NotMine;
        seeSwitch();
        g_corridor = false;
        auto* other = dual ? p2 : nullptr;
        if (other && !dualOk(p1, other)) {
            if (g_drive) stop(layer, "the other icon is no wave");
            return Edge::NotMine;
        }
        ++g_count.edges;
        if (g_drive) return Edge::Held;
        if (g_ahead >= 0) {   // (this click was made for you already)
            g_ahead = -1;
            if (down == buf.appliedInput) return Edge::Held;
        }
        bool mine = g_timing && !buf.queue.empty();
        if (!spamming(SM_WAVE) && !mine) return Edge::NotMine;
        int now = levelNow(SM_WAVE);
        if (now == L_FULL && spamming(SM_WAVE) && fresh()) {
            driveOn(p1);
            return Edge::Held;
        }
        // the clicks of the normal buffer that still wait are taken over
        g_pattern = false;
        if (!mine) {
            waveHoldCancel();
            g_timing = true;
        }
        if (!buf.queue.empty()) {
            queueInput(buf.queue.back().ticksLeft + 1, down);
            buf.queue.back().planned = longestWait(SM_WAVE, down);
            return Edge::Held;
        }
        if (down == buf.appliedInput) return Edge::Pass;
        int tickOf = buf.inRealUpdate ? tickCount : tickCount + 1;
        if (goesNow(layer, p1, other, tickOf, now, true, down, buf.appliedInput)) {
            if (buf.explain) say("spam assist: your {} goes at once ({})", down ? "press" : "release", g_why);
            return Edge::Pass;
        }
        queueInput(1, down);
        buf.queue.back().planned = longestWait(SM_WAVE, down);
        return Edge::Held;
    }

    bool inCorridor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual) {
        auto* other = dual ? p2 : nullptr;
        if (g_p2.active || !waveOk(layer, p1) || !offDuty() || (other && !dualOk(p1, other))) return false;
        int at = ensureMap(g_look, layer, p1, other, buf.inRealUpdate ? tickCount : tickCount + 1, L_AGGRESSIVE, yourStroke());
        if (at < 0) return false;
        int most = st(corridorLife) / g_look.step, last = g_look.map.ticks() - 1;
        float y = shapes::placeOf(p1).y;
        bool held = buf.appliedInput;
        for (int turn = at; turn - at <= most; ++turn) {
            float py = y;
            int t = turn;
            while (t - turn <= most && t < last) {
                py = g_look.map.moved(t++, py, !held);
                if (g_look.map.deadAt(t, py)) break;
            }
            if (t - turn > most || t >= last) return false;
            y = g_look.map.moved(turn, y, held);
            if (g_look.map.deadAt(turn + 1, y)) return true;
        }
        return false;
    }

    bool knowsPattern(PlayerObject* p1, bool down) {
        g_usualCount = waveUsualNext(down, p1->getPositionX(), g_usual.data(), static_cast<int>(g_usual.size()));
        return g_usualCount >= 2 && (g_usual[0] - p1->getPositionX()) / std::max(0.05f, std::abs(buf.tickDx)) < static_cast<float>(st(90));
    }

    Edge corridorEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool pattern) {
        auto* other = dual ? p2 : nullptr;
        if (g_p2.active || !waveOk(layer, p1) || !offDuty() || (other && !dualOk(p1, other)) || !buf.queue.empty() || down == buf.appliedInput) return Edge::NotMine;
        seeSwitch();
        int tickOf = buf.inRealUpdate ? tickCount : tickCount + 1;
        g_pattern = pattern;
        // (judged as strictly as Aggressive does it: "fine" is not enough here, the next click needs all the room there is)
        bool goes = goesNow(layer, p1, other, tickOf, pattern && patternOn == 1 ? L_SAFE : L_AGGRESSIVE, true, down, buf.appliedInput);
        if (g_noWay && ladder >= 1) {
            // seen in Tidal Wave: "no way lives", and you flew on for a second. The map is only a drawing of the walls; the ghost flies the real thing
            if (buf.explain) say("the wall map finds no way for your {}, the ghost looks at it", down ? "press" : "release");
            g_pattern = g_timing = false;
            return Edge::NotMine;
        }
        if (goes) {
            if (buf.explain) say("{}: your {} goes at once ({})", pattern ? "your pattern" : "death corridor", down ? "press" : "release", g_why);
            g_pattern = false;
            return Edge::Pass;
        }
        g_timing = g_corridor = true;
        queueInput(1, down);
        buf.queue.back().planned = longestWait(SM_WAVE, down);
        return Edge::Held;
    }

    void tick(PlayLayer* layer, PlayerObject* p1) {
        if (!layer || !p1) return;
        bool held = buf.appliedInput;
        if (layer->m_attempts != g_attempt) {
            g_attempt = layer->m_attempts;
            if (g_drive) stop(layer, "a new attempt");
            g_have = false;
            g_error = 0.f;
            g_look.tick = -1000000;
            g_timing = false;
            g_ahead = -1;
        }
        if (held != g_held) flipped(held);
        // the real step of the last tick against the one that was expected
        float x = shapes::placeOf(p1).x, y = shapes::placeOf(p1).y;
        if (p1->m_isDart && !p1->m_isDead && g_have && g_since >= 1) {
            float dx = std::abs(x - g_lastX), dy = std::abs(y - g_lastY);
            if (dx > 0.05f && dx < 40.f && dy > 0.01f && dy < 40.f) g_error = g_error * 0.94f + std::min(2.f, std::abs(dy - SLOPE[p1->m_vehicleSize < 1.f ? 1 : 0] * dx)) * 0.06f;
        }
        // flown right through an old spot without a crash: two of those take one crash back (a way around it says nothing about it)
        if (g_drive && !g_lost && p1->m_isDart && !p1->m_isDead && std::abs(x - g_lastX) < 60.f) for (auto it = g_crashes.begin(); it != g_crashes.end();) {
            bool through = g_lastX < it->x1 && x >= it->x1 && y >= it->y0 && y <= it->y1;
            if (through && ++it->fine >= 2) {
                it->fine = 0;
                g_learnDirty = true;
                if (--it->times <= 0) {
                    it = g_crashes.erase(it);
                    continue;
                }
            }
            ++it;
        }
        g_speed = p1->m_playerSpeed;
        g_lastX = x;
        g_lastY = y;
        g_have = true;

        bool dual = !(layer->m_level && layer->m_level->m_twoPlayerMode) && layer->m_gameState.m_isDualMode && layer->m_player2;
        auto* p2 = dual ? layer->m_player2 : nullptr;
        bool corridor = g_corridor && g_timing && offDuty();
        bool ok = waveOk(layer, p1) && (level(SM_WAVE) > L_OFF || corridor) && (!p2 || dualOk(p1, p2));
        if (g_drive) {
            if (!ok || levelNow(SM_WAVE) != L_FULL) stop(layer, p1->m_isDead ? "you died" : "the wave is over");
            else driveStep(layer, p1, p2);
        }
        else if (g_timing) {
            if (buf.queue.empty()) g_timing = g_pattern = false;
            else if (!ok) {   // (another gamemode: what still waits goes out)
                queueWhy(0, "another gamemode: it goes out now");
                queueFlush();
                g_timing = false;
            }
            else {
                auto& front = buf.queue.front();
                int waited = tickCount - front.queuedAt;
                bool quick = evenOn && g_since < quickStroke() * g_look.step && waited < longestWait(SM_WAVE, front.down) + st(evenMost);
                bool go = front.down == held || (waited > longestWait(SM_WAVE, front.down) && !quick) || goesNow(layer, p1, p2, tickCount, corridor ? static_cast<int>(g_pattern && patternOn == 1 ? L_SAFE : L_AGGRESSIVE) : levelNow(SM_WAVE), false, front.down, held);
                queueFlush(go ? 0 : 1);
                if (go && front.down != held) {
                    queueWhy(0, fmt::format("{}: {}", corridor ? g_pattern ? "your pattern" : "tight corridor" : "spam assist", g_why));
                    if (waited > 0) {
                        ++g_count.moved;
                        g_count.waited += waited;
                        noteSpamMove(waited);
                        noteSave(layer, waited);
                        say("SAVED {} +{}t  {} ({})", front.down ? "press" : "release", waited, corridor ? g_pattern ? "your pattern" : "death corridor" : "spam assist", g_why);
                    }
                    flipped(front.down);
                }
                if (go && corridor && buf.queue.size() == 1) g_timing = g_pattern = false;   // (v1.0.32: the click that waits next may be somebody else's)
            }
        }
        else if (ok && levelNow(SM_WAVE) >= L_AGGRESSIVE && mayAdd()) lateStep(layer, p1, p2);
        else g_ahead = -1;
        ++g_since;
    }

    bool driving() { return g_drive; }
    bool ahead() { return g_ahead >= 0; }

    void stop(PlayLayer* layer, char const* why) {
        if (!g_drive) return;
        g_drive = false;
        g_lost = false;
        g_leaving = -1;
        g_anchor = NAN;
        bool dead = !layer || !layer->m_player1 || layer->m_player1->m_isDead;
        if (!dead && buf.appliedInput != buf.realInput) {   // back to what your finger does (never left held)
            sendButton(layer, buf.realInput);
            flipped(buf.realInput);
        }
        say("spam assist FULL off: {} ({:.1f} s)", why, (tickCount - g_driveTick) / static_cast<double>(std::max(1, st(240))));
    }

    bool g_learnOn = true;
    std::string g_learnNote;        // (the test bench)

    void learnCrash(PlayLayer* layer, GameObject* object) {
        auto* p1 = layer ? layer->m_player1 : nullptr;
        if (!g_learnOn || !p1) return;
        g_learnNote = fmt::format("dart {} | {} ticks since it flew", p1->m_isDart, tickCount - g_lastDrive);
        if (!p1->m_isDart || tickCount - g_lastDrive > st(6)) return;
        // (noclip: the same crash goes on for many ticks and counts once)
        static int last = -1000000;
        bool again = std::abs(tickCount - last) < st(60);
        last = tickCount;
        if (again) return;
        float x = shapes::placeOf(p1).x, y = shapes::placeOf(p1).y;
        Crash now { x - 15.f, y - 15.f, x + 15.f, y + 15.f };
        if (object) {   // (the block itself, but no more of a very big one than what is around the wave)
            auto r = object->getObjectRect();
            now = { std::clamp(r.getMinX(), x - 45.f, x), std::clamp(r.getMinY(), y - 30.f, y), std::clamp(r.getMaxX(), x, x + 45.f), std::clamp(r.getMaxY(), y, y + 30.f) };
        }
        now.y0 -= 6.f;
        now.y1 += 6.f;
        g_learnDirty = true;
        for (auto& c : g_crashes) {
            if (x >= c.x0 - 20.f && x <= c.x1 + 20.f && y >= c.y0 - 10.f && y <= c.y1 + 10.f) {
                c.x0 = std::max(std::min(c.x0, now.x0), c.x1 - 90.f);
                c.y0 = std::max(std::min(c.y0, now.y0), y - 60.f);
                c.y1 = std::min(std::max(c.y1, now.y1), y + 60.f);
                c.times = std::min(c.times + 1, CRASH_TIMES);
                c.fine = 0;
                return;
            }
        }
        if (g_crashes.size() >= 80) g_crashes.erase(g_crashes.begin());
        g_crashes.push_back(now);
        say("spam assist FULL: learned a spot that went wrong at x {:.0f} y {:.0f} ({} on this level)", x, y, g_crashes.size());
    }
    void learnForget() {
        g_crashes.clear();
        g_learnDirty = false;
    }

    size_t learned() { return g_crashes.size(); }

    static std::filesystem::path learnFile() { return synca::compat::saveDir() / "memory" / (g_learnKey + "_spam1.txt"); }

    void learnSave(bool always) {
        if ((!g_learnDirty && !always) || g_learnKey.empty()) return;
        std::error_code ec;
        auto file = learnFile(), temp = file;
        temp += ".tmp";
        std::filesystem::create_directories(file.parent_path(), ec);
        {
            std::ofstream out(temp, std::ios::trunc);
            if (!out) return;
            for (auto const& c : g_crashes) {
                out << c.x0 << ' ' << c.y0 << ' ' << c.x1 << ' ' << c.y1 << ' ' << c.times << ' ' << c.fine << '\n';
            }
            out.flush();
            if (!out) return;
        }
        std::filesystem::rename(temp, file, ec);
        if (!ec) g_learnDirty = false;
    }

    void learnLoad(std::string const& key) {
        learnForget();
        g_learnKey = key;
        if (key.empty()) return;
        std::ifstream in(learnFile());
        std::string line;
        while (in && std::getline(in, line) && g_crashes.size() < 80) {
            std::istringstream f(line);
            Crash c;
            if (!(f >> c.x0 >> c.y0 >> c.x1 >> c.y1 >> c.times >> c.fine)) continue;
            if (!std::isfinite(c.x0 + c.y0 + c.x1 + c.y1) || c.x1 <= c.x0 || c.y1 <= c.y0) continue;
            c.times = std::clamp(c.times, 1, CRASH_TIMES);
            c.fine = std::clamp(c.fine, 0, 1);
            g_crashes.push_back(c);
        }
        if (!g_crashes.empty()) say("spam assist FULL: {} spots that went wrong are known on this level", g_crashes.size());
    }

    void onLevelStart() {
        shapes::forget();
        air::forget();
        g_drive = g_timing = g_corridor = g_pattern = false;
        g_ahead = -1;
        g_leaving = -1;
        g_anchor = NAN;
        g_have = false;
        g_look.tick = -1000000;
        g_attempt = -1;
        g_speed = 0.f;
        g_error = 0.f;
        g_since = 1000;
        g_before = -1;
        g_presses.clear();
        g_fresh = 0;
        for (auto& two : g_lens) two[0] = two[1] = 0;
        g_edgeTick = -1000000;
        for (bool& on : g_on) on = false;
        g_count = {};
        g_why = "-";
    }

    Counters& counters() { return g_count; }

    Map const* mapFor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int full, int* at) {
        if (!waveOk(layer, p1)) return nullptr;
        *at = ensureMap(g_test, layer, p1, p2, tickCount + 1, L_AGGRESSIVE, full);
        return *at < 0 ? nullptr : &g_test.map;
    }

    std::vector<shapes::Leg> const& testWay() { return g_test.way; }

    std::string debugLine() { return std::exchange(g_debug, std::string()); }

    std::string statusText() {
        int l = level(SM_WAVE), n = levelNow(SM_WAVE);
        return fmt::format("SPAM ASSIST {}{} | you {:.1f} CPS, starts at {} | {}\nlook ahead {:.2f} ms (most {:.2f}), one click {:.3f} ms | {} of {} clicks moved, {:.1f}t each | step error {:.2f}u | {}",
            LEVEL_NAMES[l], l == n ? "" : fmt::format(" (now {})", LEVEL_NAMES[n]), cpsNow(), studio.spam[SM_WAVE].start, g_drive ? "FLYING" : g_on[SM_WAVE] ? "helping" : "waiting",
            g_count.maps ? g_count.mapMs / g_count.maps : 0.0, g_count.mapTop, g_count.asks ? g_count.askMs / g_count.asks : 0.0, g_count.moved, g_count.edges,
            g_count.moved ? static_cast<double>(g_count.waited) / g_count.moved : 0.0, g_error, g_why);
    }
}
