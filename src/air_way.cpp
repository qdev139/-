#include "air_way.hpp"
#include "shapes.hpp"
#include "straight.hpp"
#include <array>

namespace synca::air {
    namespace {
        constexpr int LOOK = 170;       // ticks after the click
        constexpr int MOST = 460;       // ticks of the map
        constexpr float STEP = 0.225f;  // units a tick for a speed of 1

        enum class Kind : uint8_t { None, Swing, Ball, Ship, Ufo };
        Kind kindOf(PlayerObject* p) {
            return p->m_isSwing ? Kind::Swing : ball && p->m_isBall ? Kind::Ball : ship && p->m_isShip ? Kind::Ship : ufo && p->m_isBird ? Kind::Ufo : Kind::None;
        }

        struct Wall {
            float lo, hi;
            uint8_t kind;   // 0 kills | 1 a block: it can be landed on | 2 a slope: not known what happens there | 3 an orb: only when the button is down in it
        };
        struct Icon {
            float y = 0.f, v = 0.f;      // (v: up is up, whatever the gravity)
            bool up = false;             // which way it is pulled
            bool ground = false, held = false;
            int used = -1, used2 = -1;   // the last two orbs that were clicked (each works once)
            int tap = 0;                 // (swing, UFO) so long the button is still down after a click
        };
        struct Map {
            int tick = -1000000;
            float y = 0.f, v = 0.f;
            bool up = false, good = false, mini = false;
            Kind kind = Kind::None;
            float pull = 0.f, slow = 0.f, top = 8.f, low = -8.f, jump = 7.f;   // (top / low: against its gravity / with it)
            straight::Kin kin;
            float floor = -1e9f, ceil = 1e9f, half = 15.f;
            int ticks = 0;
            int gap = 14, tap = 14;   // free clicks: not faster than this for long; the first one after a click of yours
            std::vector<shapes::Leg> way;
            shapes::Ahead ahead;
            std::vector<std::vector<Wall>> walls;
            std::vector<uint64_t> busy;                        // per tick: in which eighths (of 8 units each, from "base" on) there is any wall at all
            float base = 0.f;
            std::vector<std::vector<shapes::OrbTouch>> orbs;   // per tick: the heights an orb is touched from
            std::array<int, 7> ends {};                        // how far the looks went that are noted in g_seen
            int endCount = 0;
        };
        Map g_map;

        // what is known already about a place in the air: how far it goes on from there at best
        struct Seen {
            uint32_t key = 0;
            uint16_t stamp = 0;
            short reach = 0;
        };
        constexpr int SEEN_BITS = 16;
        constexpr size_t SEEN = 1u << SEEN_BITS;
        std::array<Seen, SEEN> g_seen;
        uint16_t g_stamp = 0;
        int g_steps = 0;

        // the real flight against the expected one
        bool g_have = false;
        Icon g_last;
        int g_wrong = 0, g_offUntil = -1000000, g_lastTick = -1000000;
        Kind g_lastKind = Kind::None;

        bool mine(PlayLayer* layer, PlayerObject* p) {
            return layer && p && !p->m_isDead && kindOf(p) != Kind::None && !p->m_isSideways && !p->m_isDashing && !layer->m_isPlatformer && st(240) == 240 &&
                std::abs(buf.tickDx) > 0.05f && std::abs(buf.tickDx) < 20.f && std::abs(p->m_gravityMod - 1.f) < 0.001f;
        }

        // the numbers of a gamemode
        void numbers(Map& m, PlayerObject* p) {
            m.kind = kindOf(p);
            m.mini = p->m_vehicleSize < 1.f;
            float size = m.mini ? 0.85f : 1.f;
            m.gap = m.tap = 14;
            if (m.kind == Kind::Ship) {
                m.kin = straight::kinOf(p);
                m.top = m.kin.top;
                m.low = m.kin.low;
                m.gap = 9;
                m.tap = 3;
            }
            else if (m.kind == Kind::Ufo) {
                m.pull = 0.12936f / size;
                m.slow = 0.08624f / size;   // (once it goes up slower than FALLS)
                m.jump = m.mini ? 6.8f : 7.f;
                m.top = 8.f / size;
                m.low = -6.4f / size;
                m.gap = m.tap = 12;
            }
            else {
                m.pull = m.kind == Kind::Ball || m.mini ? 0.129f : 0.086f;
                m.top = m.kind == Kind::Ball ? 15.f : 8.f;
                m.low = -m.top;
            }
        }

        template <Kind K>
        inline float faster(Map const& m, float v, bool up, bool held) {
            float sign = up ? -1.f : 1.f, rel = v * sign;
            if constexpr (K == Kind::Ship) rel = straight::faster(m.kin, rel, held);
            else if constexpr (K == Kind::Ufo) rel = std::clamp(rel - (rel < straight::FALLS ? m.slow : m.pull), m.low, m.top);
            else rel = std::clamp(rel - m.pull, m.low, m.top);
            return rel * sign;
        }

        constexpr float CELL = 8.f;
        inline uint64_t cellsOf(Map const& m, float lo, float hi) {
            int a = static_cast<int>(std::floor((lo - m.base) / CELL)), b = static_cast<int>(std::floor((hi - m.base) / CELL));
            if (b < 0 || a > 63) return 0;
            a = std::max(a, 0);
            b = std::min(b, 63);
            return (b - a >= 63 ? ~0ull : ((1ull << (b - a + 1)) - 1ull)) << a;
        }

        // one tick. false = it dies in it; what = 2 when a slope is touched
        template <Kind K>
        inline bool step(Map const& m, Icon& i, int t, float margin, int* what) {
            ++g_steps;
            float was = i.y;
            i.v = faster<K>(m, i.v, i.up, i.held);
            i.y += i.v * STEP;
            i.ground = false;
            if constexpr (K == Kind::Swing || K == Kind::Ufo) if (i.tap > 0) --i.tap;
            if (i.y <= m.floor) {
                i.y = m.floor;
                i.v = 0.f;
                i.ground = !i.up;
            }
            else if (i.y >= m.ceil) {
                i.y = m.ceil;
                i.v = 0.f;
                i.ground = i.up;
            }
            float cell = (i.y - m.base) * (1.f / CELL);
            if (cell >= 0.f && cell < 64.f && !(m.busy[static_cast<size_t>(t)] >> static_cast<int>(cell) & 1ull)) return true;
            for (auto const& w : m.walls[static_cast<size_t>(t)]) {
                float grow = w.kind == 0 ? margin : 0.f;
                if (i.y <= w.lo - grow || i.y >= w.hi + grow) continue;
                if (w.kind == 0) return false;
                if (w.kind == 3 && !(K == Kind::Ship ? i.held : i.tap > 0)) continue;
                if (w.kind >= 2) {
                    *what = 2;
                    return true;
                }
                // a block: from above or below the icon lands on it, head on it dies
                bool above = was >= w.hi - 6.f, below = was <= w.lo + 6.f;
                if (!above && !below) return false;
                i.y = above ? w.hi : w.lo;
                if (above ? i.v <= 0.f : i.v >= 0.f) i.v = 0.f;
                i.ground = above ? !i.up : i.up;
            }
            return true;
        }

        // a press in an orb: the orb is used, what comes after it is not known here
        template <Kind K>
        inline bool onOrb(Map const& m, Icon const& i, int t) {
            if constexpr (K == Kind::Ball) return false;
            if (K == Kind::Ship && i.held) return false;
            for (auto const& orb : m.orbs[static_cast<size_t>(t)]) if (i.y > orb.lo && i.y < orb.hi) return true;
            return false;
        }

        constexpr int TAP = 8;
        // a click at this moment: false = it does nothing here
        template <Kind K>
        inline bool flip(Map const& m, Icon& i, int t) {
            if constexpr (K == Kind::Ship) {
                i.held = !i.held;
                return true;
            }
            if constexpr (K == Kind::Ufo) {
                i.v = i.up ? -m.jump : m.jump;
                i.ground = false;
                i.tap = TAP;
                return true;
            }
            if constexpr (K == Kind::Swing) {
                i.up = !i.up;
                i.v *= 0.8f;
                i.tap = TAP;
                return true;
            }
            bool in = false;
            for (auto const& orb : m.orbs[static_cast<size_t>(t)]) {
                if (!orb.blue || orb.id == i.used || orb.id == i.used2 || i.y <= orb.lo || i.y >= orb.hi) continue;
                in = true;
                i.used2 = i.used;
                i.used = orb.id;
                break;
            }
            if (!in && !i.ground) return false;
            float speed = in ? (m.mini ? 2.504f : 3.13f) : (m.mini ? 2.683f : 3.354f);
            i.up = !i.up;
            i.v = i.up ? speed : -speed;
            i.ground = false;
            return true;
        }

        void build(PlayLayer* layer, PlayerObject* p) {
            auto& m = g_map;
            auto at = shapes::placeOf(p);
            m.tick = tickCount;
            m.y = at.y;
            m.v = static_cast<float>(p->m_yVelocity);
            m.up = p->m_isUpsideDown;
            numbers(m, p);
            m.good = false;
            m.endCount = 0;
            ++stats.maps;
            struct Clock {
                std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
                ~Clock() { stats.build += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(); }
            } clock;
            if (++g_stamp == 0) {
                for (auto& s : g_seen) s.stamp = 0;
                g_stamp = 1;
            }
            auto box = p->getObjectRect();
            float hw = std::max(1.f, box.size.width * 0.5f), hh = std::max(1.f, box.size.height * 0.5f);
            m.half = hh;
            // another gamemode, size, speed or gravity on the way: the look ends there
            float dx = buf.tickDx, end = 1e9f;
            for (auto const& portal : shapes::portals(layer)) {
                if (portal.obj->m_isGroupDisabled) continue;
                float edge = dx > 0.f ? portal.rect.getMinX() - at.x : at.x - portal.rect.getMaxX();
                float past = dx > 0.f ? at.x - portal.rect.getMaxX() : portal.rect.getMinX() - at.x;
                if (past < 0.f && edge > -hw) end = std::min(end, edge - hw);
            }
            m.way.clear();
            for (int t = 0; t < MOST; ++t) {
                float away = std::abs(dx) * static_cast<float>(t + 1);
                if (away > end) break;
                m.way.push_back({ at.x + dx * static_cast<float>(t + 1), hw, hh });
            }
            m.ticks = static_cast<int>(m.way.size());
            if (m.ticks < 20) return;
            shapes::blockedAhead(layer, m.way, m.ahead);
            if (m.kind == Kind::Ball && m.ahead.planned + m.ahead.guessed > 0) return;   // (a ball rides on what moves under it: the ghost knows that better)
            if (m.walls.size() < m.way.size()) m.walls.resize(m.way.size());
            for (size_t t = 0; t < m.way.size(); ++t) {
                auto& to = m.walls[t];
                to.clear();
                for (auto const& b : m.ahead.at[t]) {
                    uint8_t kind = b.kind == 0 ? 0 : 1;
                    if (kind == 0) if (auto* o = shapes::objectOf(b.id); o && o->m_objectType == GameObjectType::Slope) kind = 2;
                    to.push_back({ b.lo, b.hi, kind });
                }
            }
            m.floor = layer->getMinPortalY() + hh;
            m.ceil = layer->getMaxPortalY() - hh;
            if (m.ceil - m.floor < 30.f || m.y < m.floor - 1.f || m.y > m.ceil + 1.f) {
                m.floor = -1e9f;
                m.ceil = 1e9f;
            }
            // (an orb that does something else: what comes after it is not known here)
            shapes::orbTouches(p, m.way, m.orbs);
            for (size_t t = 0; t < m.way.size(); ++t) for (auto const& orb : m.orbs[t]) if (m.kind != Kind::Ball || !orb.blue) m.walls[t].push_back({ orb.lo, orb.hi, static_cast<uint8_t>(m.kind == Kind::Ball ? 2 : 3) });
            // where there is nothing at all, so that a step there costs nothing
            m.base = m.y - 256.f;
            m.busy.assign(m.way.size(), 0ull);
            for (size_t t = 0; t < m.way.size(); ++t) for (auto const& w : m.walls[t]) m.busy[t] |= cellsOf(m, w.lo - 1.5f, w.hi + 1.5f);
            m.good = true;
        }

        uint32_t endIndex(int end) {
            auto& m = g_map;
            for (int i = 0; i < m.endCount; ++i) if (m.ends[static_cast<size_t>(i)] == end) return static_cast<uint32_t>(i);
            if (m.endCount >= static_cast<int>(m.ends.size())) return 7u;   // (too many: this look notes nothing)
            m.ends[static_cast<size_t>(m.endCount)] = end;
            return static_cast<uint32_t>(m.endCount++);
        }

        // how far (map tick) it gets from here at best, with as many more clicks as it likes. Every place in the air (height, speed, button) is flown on from
        // only once for a map, whatever asks for it (v1.0.31: it counted the clicks, and the same places were flown again and again)
        template <Kind K>
        int furthest(Map const& m, Icon i, int t, int since, int end, uint32_t ending) {
            int best = t;
            uint32_t key = 0;
            size_t slot = 0;
            bool noted = false;
            for (; t < end; ++t) {
                if (since >= m.gap && t % 3 == 0) {
                    uint32_t place = static_cast<uint32_t>(std::clamp(static_cast<int>((i.y + 200.f) * 0.5f), 0, 4095));
                    constexpr bool fine = K == Kind::Ship || K == Kind::Ufo;
                    uint32_t fast = static_cast<uint32_t>(std::clamp(static_cast<int>(fine ? (i.v + 9.5f) * 3.3f : (i.v + 16.f) * 2.f), 0, 63));
                    bool way = K == Kind::Ship ? i.held : i.up;
                    uint32_t here = (ending << 29) | (static_cast<uint32_t>(t / 3) << 21) | (place << 9 & 0x1FFE00u) | (fast << 3) | (way ? 2u : 0u) | (i.ground ? 1u : 0u);
                    size_t at = (here * 2654435761u) >> (32 - SEEN_BITS);
                    auto& s = g_seen[at];
                    if (ending < 7u && s.stamp == g_stamp && s.key == here) {
                        best = std::max(best, static_cast<int>(s.reach));
                        break;
                    }
                    if (!noted) {
                        noted = true;
                        key = here;
                        slot = at;
                    }
                    else s = { here, g_stamp, static_cast<short>(t) };
                    if (onOrb<K>(m, i, t)) {
                        best = end;
                        break;
                    }
                    Icon other = i;
                    if (g_steps < mostSteps && flip<K>(m, other, t)) {
                        int got = furthest<K>(m, other, t, 0, end, ending);
                        best = std::max(best, got);
                        if (best >= end) break;
                    }
                }
                int what = 0;
                if (!step<K>(m, i, t, 1.f, &what)) break;
                ++since;
                best = std::max(best, t + 1);
                if (what == 2) {   // (a slope: what comes after it is the ghost's thing)
                    best = end;
                    break;
                }
            }
            if (noted) g_seen[slot] = { key, g_stamp, static_cast<short>(best) };
            return best;
        }

        // the flight from here on, and your next click at every tick of it
        std::string* traceTo = nullptr;   // (test bench)
        struct Scan {
            int alone = 0, reach = 0, wide = 0, last = 0, room = -60, vague = -1;
            // your click at its usual tick and a little later (it can wait as well when its turn comes), and where that leaves the icon
            struct Click {
                int at = 0;
                Icon after;
            };
            std::array<Click, 5> clicks;
            int count = 0;
        };
        template <Kind K>
        Scan scan(Map const& m, Icon i, int const begin, int const end, int const wish) {
            Scan w;
            uint32_t const ending = endIndex(end);
            int from = -1;
            // (a click you make early can wait, one you make late cannot be made earlier: the stretch has to go on after your usual moment)
            auto over = [&](int to) {   // a stretch of good ticks ends
                if (from < 0) return;
                w.wide = std::max(w.wide, to - from + 1);
                w.last = to;
                if (wish > 0 && to - from >= 3) w.room = std::max(w.room, from <= wish + 24 ? to - std::max(wish, from) : wish + 24 - from);
                from = -1;
            };
            int t = begin;
            bool good = false;
            for (int since = 0; t < end; ++t, ++since) {
                if (since >= m.tap && (since & 1)) {   // (every second tick is enough)
                    good = false;
                    Icon other = i;
                    if (onOrb<K>(m, i, t)) {
                        w.reach = end - begin;
                        good = true;
                    }
                    else if (flip<K>(m, other, t)) {
                        int got = furthest<K>(m, other, t, 0, end, ending);
                        w.reach = std::max(w.reach, got - begin);
                        good = got >= end;
                        if (good && wish > 0 && since >= wish && (w.count == 0 || (w.count < plans && since <= wish + 20 && t - w.clicks[static_cast<size_t>(w.count - 1)].at >= 4)))
                            w.clicks[static_cast<size_t>(w.count++)] = { t, other };
                    }
                }
                if (traceTo && since < 90) *traceTo += since < m.tap ? "." : good ? "+" : "-";
                if (good) {
                    if (from < 0) from = since;
                }
                else over(since - 1);
                int what = 0;
                if (!step<K>(m, i, t, since < 6 ? 0.f : edge, &what)) break;
                if (what == 2) {   // (a slope or an orb: from there on it is not known)
                    w.vague = t - begin;
                    t = end;
                    break;
                }
            }
            over(t >= end ? 100000 : t - begin - 1);
            w.alone = t - begin;
            w.reach = std::max(w.reach, w.alone);
            if (t >= end) {
                w.wide = end - begin;
                if (wish <= 0 || wish >= end - begin) w.room = end - begin;
            }
            w.room = std::min(w.room, end - begin);
            return w;
        }
    }

    void forget() {
        g_map.tick = -1000000;
        g_have = false;
        g_wrong = 0;
        g_offUntil = -1000000;
    }

    void watch(PlayLayer* layer, PlayerObject* p) {
        if (!on || !mine(layer, p)) {
            g_have = false;
            return;
        }
        Icon now { shapes::placeOf(p).y, static_cast<float>(p->m_yVelocity), p->m_isUpsideDown, p->m_isOnGround, gameHolds(p) };
        Kind kind = kindOf(p);
        if (g_have && g_lastKind == kind && tickCount - g_lastTick == 1 && !now.ground && !g_last.ground && now.up == g_last.up && now.held == g_last.held) {
            static Map m;
            numbers(m, p);
            float want = kind == Kind::Ship ? faster<Kind::Ship>(m, g_last.v, now.up, now.held) : kind == Kind::Ufo ? faster<Kind::Ufo>(m, g_last.v, now.up, now.held)
                : faster<Kind::Swing>(m, g_last.v, now.up, now.held);
            ++stats.watched;
            // (a pad, an orb or a landing is one odd tick; something that flies differently is odd all the time)
            if (std::abs(want - now.v) > 0.02f) g_wrong += 2;
            else g_wrong = std::max(0, g_wrong - 1);
            if (g_wrong >= 8) {
                if (tickCount > g_offUntil) ++stats.off;
                g_offUntil = tickCount + 240;
                g_wrong = 0;
            }
        }
        g_last = now;
        g_lastKind = kind;
        g_lastTick = tickCount;
        g_have = true;
    }

    // what you usually do next (engine_next.cpp), from now on
    Next nextOf(PlayerObject* p1, bool down) {
        Next out;
        int gone = tickCount - nextNow.stamp;
        if (!p1->m_isShip) {
            if (nextNow.next >= 0) out.add(std::max(0, nextNow.next - gone));
            if (nextNow.next >= 0 && nextNow.second > nextNow.next) out.add(nextNow.second - gone);
            return out;
        }
        for (int i = 0; i < clicksBehind; ++i) out.add(0);   // (they are made already and wait behind this one)
        if (clicksBehind > 0) return out;
        if (down) {
            if (nextNow.hold <= 0) return out;
            out.add(std::max(1, nextNow.hold - gone));
            if (nextNow.next <= nextNow.hold) return out;
        }
        if (nextNow.next < 0) return out;
        out.add(std::max(1, nextNow.next - gone));
        if (nextNow.nextHold <= 0) return out;
        out.add(nextNow.next + nextNow.nextHold - gone);
        if (nextNow.second > nextNow.next + nextNow.nextHold) out.add(nextNow.second - gone);
        return out;
    }

    Taste const& tasteOf(PlayerObject* p1) { return p1->m_isShip ? shipTaste : p1->m_isBird ? ufoTaste : p1->m_isBall ? ballTaste : swingTaste; }

    int pick(PlayLayer* layer, PlayerObject* p1, bool dual, bool down, int most, Next const& next, int yours) {
        if (yours > own) yours = -1;
        auto const [late, cost, gain, share, fine, calm] = tasteOf(p1);
        int const first = next.first();
        if (first > 0) most = std::min(most, static_cast<int>(static_cast<float>(first) * share));
        // (a slope or an orb it flies into before your next click: not known, and that is never better than what is known)
        bool vague = false;
        std::string seen;
        struct Say {
            std::string& seen;
            ~Say() { if (!seen.empty()) say("room for your next click by timing (x: no way on, ?: not known):{}", seen); }
        } sayAll { seen };
        auto worth = [&, late = late, cost = cost, calm = calm](int k, bool* ok) {
            auto w = after(layer, p1, dual, down, k, next);
            vague = w.known && w.vague >= 0 && w.vague < (first > 0 ? first - k : 60);
            *ok = w.known && !vague;
            if (buf.explain) seen += fmt::format(" {}:{}", k, !w.known ? "?" : vague ? "??" : !w.half() ? "x" : fmt::format("{}{}", w.room, w.ok() ? "" : "x"));
            if (!w.known || vague) return -1000.f;
            if (!w.half()) return -500.f + static_cast<float>(w.reach);
            // (not known when you click next: every timing that has a way on is as good as the others)
            float room = static_cast<float>(first >= 0 ? std::min(w.room, late) : blind > 0 ? std::min(late, w.wide * late / blind) : late);
            if (first < 0 && calm > 0) room = static_cast<float>(late) * std::min(1.f, static_cast<float>(w.alone) / static_cast<float>(calm));
            if (!w.ok()) room -= 40.f;
            if (yours >= 0) room += std::max(0.f, 6.f - static_cast<float>(std::abs(k - yours)));
            return room - cost * static_cast<float>(k);
        };
        bool ok = false;
        float base = worth(0, &ok);
        if (ok && base >= static_cast<float>(fine)) return 0;
        if (vague) return -1;   // (your click goes into it as it is: the ghost knows what that does)
        if (!ok && p1->m_isBall) return -1;   // (a click that does nothing yet: it is meant for an orb further on)
        int best = 0;
        float top = base;
        auto start = std::chrono::steady_clock::now();
        for (int k = 2; k <= most; k += 2) {
            if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() > pickMs || top >= static_cast<float>(late) - cost * static_cast<float>(k) + (yours >= 0 ? 6.f : 0.f)) break;   // (a longer wait cannot win any more)
            bool known = false;
            float is = worth(k, &known);
            ok = ok || known;
            if (is > top) {
                top = is;
                best = k;
            }
        }
        for (int k : { best - 1, best + 1 }) {
            if (best == 0 || k < 1 || k > most) continue;
            bool known = false;
            if (float is = worth(k, &known); is > top) {
                top = is;
                best = k;
                break;
            }
        }
        if (!ok) return -1;
        if (top < -300.f) return -2;
        return top - base < gain ? 0 : best;
    }

    Way after(PlayLayer* layer, PlayerObject* p1, bool dual, bool down, int delay, Next const& next) {
        Way w;
        if (!on || dual || !mine(layer, p1) || tickCount < g_offUntil) return w;
        if (tickCount < g_lastTick) g_offUntil = -1000000;
        auto start = std::chrono::steady_clock::now();
        auto& m = g_map;
        float y = shapes::placeOf(p1).y, v = static_cast<float>(p1->m_yVelocity);
        if (m.tick != tickCount || m.y != y || m.v != v || m.up != p1->m_isUpsideDown || m.kind != kindOf(p1)) build(layer, p1);
        // (the same end for every timing: what is found out for one of them is good for the others)
        auto endOf = [&](int from, int click) { return std::min(m.ticks, std::max(from + LOOK, click > 0 ? std::min(click, from + 180) + past : 0)); };
        int const end = std::max(endOf(0, next.first()), std::min(m.ticks, delay + LOOK - 40));
        if (!m.good || end - delay < 20) return w;
        ++stats.looks;
        g_steps = 0;
        // delay, your click, then your next ones: how much room is there for them?
        auto fly = [&]<Kind K>() {
            Icon i { m.y, m.v, m.up, p1->m_isOnGround, K == Kind::Ship && !down };
            for (int t = 0; t < delay; ++t) {
                int what = 0;
                if (!step<K>(m, i, t, 0.f, &what) || what == 2) return;   // (dead before it, or a slope: the ghost says what that means)
            }
            if (!flip<K>(m, i, delay)) return;   // (a click that does nothing)
            w.known = true;
            w.look = end - delay;
            std::string trace;
            if (trace_ && buf.explain) traceTo = &trace;
            auto one = scan<K>(m, i, delay, end, next.count > 0 ? std::max(next.at[0] - delay, 1) : -1);
            w.alone = one.alone;
            w.reach = std::min(one.reach, w.look);
            w.wide = one.wide;
            w.last = one.last;
            w.room = one.room;
            w.vague = one.vague;
            // the ones after it: your click goes to where they still get through (v1.0.31: it was played on one tick only, and good ways did not count)
            auto rest = [&](auto&& self, Scan const& s, int n) -> int {
                if (n >= next.count || !two || s.count == 0) return 1000;
                int best = -1000, click = next.at[static_cast<size_t>(n)];
                int const until = endOf(next.at[static_cast<size_t>(n - 1)], click);
                for (int i = 0; i < (n == 1 ? s.count : 1); ++i) {
                    int from = s.clicks[static_cast<size_t>(i)].at;
                    if (m.ticks - from <= 60 || until - from < 20) return std::max(best, 1000);
                    auto one = scan<K>(m, s.clicks[static_cast<size_t>(i)].after, from, until, std::max(click - from, 1));
                    int room = std::min(one.room, self(self, one, n + 1)) - i;
                    if (traceTo) trace += fmt::format(" | at {} click {} wish {} room {} ", from, n, click - from, room);
                    best = std::max(best, room);
                    if (best >= 16) break;
                }
                return best;
            };
            if (w.ok()) w.room = std::min(w.room, rest(rest, one, 1));
            if (traceTo) say("trace +{}: end {} wish {} room {} alone {} floor {:.0f} ceil {:.0f} y {:.0f}: {}", delay, end, next.first() - delay, w.room, w.alone, m.floor, m.ceil, m.y, trace);
            traceTo = nullptr;
        };
        switch (m.kind) {
            case Kind::Swing: fly.template operator()<Kind::Swing>(); break;
            case Kind::Ball: fly.template operator()<Kind::Ball>(); break;
            case Kind::Ship: fly.template operator()<Kind::Ship>(); break;
            case Kind::Ufo: fly.template operator()<Kind::Ufo>(); break;
            default: break;
        }
        stats.steps += g_steps;
        stats.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return w;
    }
}
