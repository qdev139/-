#include "straight.hpp"
#include "shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <random>

namespace synca::straight {
    namespace {
        struct Line {
            std::vector<std::pair<float, float>> free;   // where the ship's middle should be, tick by tick (the walls reach into the air beside them)
            std::vector<std::pair<float, float>> hard;   // ... and where the walls really are
            std::vector<float> at;                       // the line
            int firstTight = -1, lastTight = -1;
            std::vector<shapes::Turn> way;               // v1.0.39: its gravity and size, tick by tick (empty = as now, the preview)
            Kin kins[2];                                 // normal, mini
        };

        float g_scale[2][4] = { { 1.f, 1.f, 1.f, 1.f }, { 1.f, 1.f, 1.f, 1.f } };   // learned against the formula: normal, mini
        bool g_have = false, g_held = false, g_down = false, g_mini = false;
        double g_v = 0.0;
        float g_y = 0.f;
        int g_learnTick = -1;

        int g_driveTick = -1000000;        // the last tick the line holder had the button
        int g_flipTick = -1000000, g_pressTick = -1000000;
        int g_planTick = -1000000, g_nextFlip = -1;
        int g_yourEdge = -1000000;
        float g_yourHold = 9.f, g_yourIdle = 9.f;
        float g_off = 1e9f;

        Kin kinOf(bool mini) {
            Kin k;
            float dt = buf.tickLength > 0.001f && buf.tickLength < 2.f ? buf.tickLength : TICK;
            float size = mini ? 0.85f : 1.f;
            float g = 0.958199f * dt * 0.9f / size;
            auto const& s = g_scale[mini ? 1 : 0];
            k.holdUp = 0.4f * g * s[0];
            k.holdFall = 0.5f * g * s[1];
            k.letUp = -0.48f * g * s[2];
            k.letFall = -0.32f * g * s[3];
            k.move = dt * 0.9f;
            k.top = 8.f / size;
            k.low = -6.4f / size;
            return k;
        }
        void stepShip(Kin const& k, float& y, float& v, bool held) {
            v = faster(k, v, held);
            y += v * k.move;
        }

        // one tick of the plan, in the gravity and the size the ship has there (v: against its gravity)
        void flyOn(Line const& line, int t, Kin const& k, float sign, float& y, float& v, bool held) {
            Kin const* own = &k;
            if (!line.way.empty()) {
                auto const& here = line.way[static_cast<size_t>(t)];
                own = &line.kins[here.mini ? 1 : 0];
                sign = here.upside ? -1.f : 1.f;
                if (t > 0 && here.upside != line.way[static_cast<size_t>(t - 1)].upside) v *= -flipKeeps;
            }
            float up = y * sign;
            stepShip(*own, up, v, held);
            y = up * sign;
        }

        bool usable(PlayLayer* layer, PlayerObject* p) {
            return layer && p && p->m_isShip && !p->m_isDead && !p->m_isSideways && !p->m_isDashing && !layer->m_isPlatformer &&
                std::abs(buf.tickDx) > 0.05f && std::abs(buf.tickDx) < 40.f;
        }

        // the free room ahead and the line through it; false = no tight gap here
        struct Known { float at = 0.f, half = -1.f; };   // the gap the ship was in a moment ago
        bool lineOf(std::vector<std::pair<float, float>> const& raw, float dx, float body, Line& line, Known* known = nullptr) {
            line.hard = raw;
            int n = static_cast<int>(raw.size());
            // single spikes with air between them are one wall: the walls reach half a block to both sides
            auto ticksOf = [&](float units) { return std::clamp(static_cast<int>(std::lround(units / std::abs(dx))), 1, 60); };
            line.free.assign(static_cast<size_t>(n), { -1e9f, 1e9f });
            for (int i = 0; i < n; ++i) {
                auto& own = line.free[static_cast<size_t>(i)];
                own = raw[static_cast<size_t>(i)];
                // (v1.0.35: loose pieces with holes between them as well, as far as a way is left between them)
                for (float units = static_cast<float>(std::max(15, bridge)); units >= 15.f; units -= 15.f) {
                    int reach = ticksOf(units);
                    float lo = -1e9f, hi = 1e9f;
                    for (int j = std::max(0, i - reach); j <= std::min(n - 1, i + reach); ++j) {
                        lo = std::max(lo, raw[static_cast<size_t>(j)].first);
                        hi = std::min(hi, raw[static_cast<size_t>(j)].second);
                    }
                    if (lo + (units > 15.f ? 6.f : 0.f) >= hi) continue;
                    own = { lo, hi };
                    break;
                }
            }
            float limit = static_cast<float>(studio.sfRoom);
            float share = std::clamp(studio.sfHeight, -60, 60) / 100.f;
            line.at.assign(static_cast<size_t>(n), NAN);
            for (int i = 0; i < n; ++i) {
                auto [lo, hi] = line.free[static_cast<size_t>(i)];
                if (lo < -1e8f || hi > 1e8f || hi - lo + body > limit) continue;
                if (line.firstTight < 0) line.firstTight = i;
                line.lastTight = i;
                line.at[static_cast<size_t>(i)] = (lo + hi) * 0.5f + (hi - lo) * 0.5f * share;
            }
            bool kept = line.firstTight < 0 && oneSide && known && known->half >= 0.f;
            if (line.firstTight < 0 && !kept) return false;
            // v1.0.35 LOOSE STRUCTURES. A wall on one side alone, near a tight spot: as far away from it as in that tight spot. (Without it the line
            // ended at every piece that has nothing above or below it, and the ship fell out of the structure there.)
            if (oneSide) {
                int found = 0;
                auto fill = [&](int from, int to, int step) {
                    float half = kept ? known->half : 0.f, beside = kept ? known->at : 0.f;
                    for (int i = from; i != to; i += step) {
                        auto [lo, hi] = line.free[static_cast<size_t>(i)];
                        auto& at = line.at[static_cast<size_t>(i)];
                        if (!std::isnan(at)) {
                            if (lo > -1e8f && hi < 1e8f) half = (hi - lo) * 0.5f;
                            beside = at;
                            continue;
                        }
                        float want = lo > -1e8f && lo > beside - half - 30.f ? lo + half : hi < 1e8f && hi < beside + half + 30.f ? hi - half : NAN;
                        if (bothWalls && lo > -1e8f && hi < 1e8f && hi - lo > 2.f * half) want = std::clamp(beside, lo + half, hi - half);   // (v1.0.39: wide, but walled on both sides)
                        if (std::isnan(want) || std::abs(want - beside) > 30.f) continue;
                        at = beside = want;
                        ++found;
                        if (kept && line.firstTight < 0) line.firstTight = i;
                    }
                };
                if (kept) {   // (a few loose pieces in a row and no full gap in sight: the gap before them still counts)
                    fill(0, n, 1);
                    if (!found) return false;
                }
                else {
                    fill(line.firstTight, n, 1);
                    fill(line.firstTight, -1, -1);
                }
                while (line.firstTight > 0 && !std::isnan(line.at[static_cast<size_t>(line.firstTight - 1)])) --line.firstTight;
            }
            // the open spots between two tight ones: straight from one to the other
            for (int i = 0; i < n; ++i) {
                auto& at = line.at[static_cast<size_t>(i)];
                if (!std::isnan(at)) continue;
                if (i < line.firstTight) at = line.at[static_cast<size_t>(line.firstTight)];
                else {
                    int next = i;
                    while (next < n && std::isnan(line.at[static_cast<size_t>(next)])) ++next;
                    float from = line.at[static_cast<size_t>(i - 1)];
                    at = next < n ? from + (line.at[static_cast<size_t>(next)] - from) / static_cast<float>(next - i + 1) : from;
                }
            }
            // steps become ramps
            int soft = std::max(1, st(10));
            std::vector<float> flat(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i) {
                float sum = 0.f;
                int count = 0;
                for (int j = std::max(0, i - soft); j <= std::min(n - 1, i + soft); ++j, ++count) sum += line.at[static_cast<size_t>(j)];
                flat[static_cast<size_t>(i)] = sum / static_cast<float>(count);
            }
            line.at = std::move(flat);
            if (known) {
                known->at = line.at.front();
                for (int i = line.firstTight; i < n && !kept; ++i) {
                    auto [lo, hi] = line.free[static_cast<size_t>(i)];
                    if (lo < -1e8f || hi > 1e8f || hi - lo + body > limit) continue;
                    known->half = (hi - lo) * 0.5f;
                    break;
                }
            }
            return true;
        }

        bool readLine(PlayLayer* layer, PlayerObject* p, int ticks, Line& line) {
            std::vector<std::pair<float, float>> raw;
            if (!shapes::freeAround(layer, p, ticks, raw, line.way) || raw.empty()) return false;
            line.kins[0] = kinOf(false);
            line.kins[1] = kinOf(true);
            static Known known;
            static int knownAt = -1000000;
            if (knownAt > tickCount || tickCount - knownAt > st(30)) known = {};
            bool there = lineOf(raw, buf.tickDx, p->getObjectRect().size.height, line, &known);
            if (there) knownAt = tickCount;
            return there;
        }

        // the ship as the plans see it (v goes against its gravity, sinceFlip / sincePress in ticks)
        struct Ship {
            float y = 0.f, v = 0.f, sign = 1.f;
            bool held = false;
            int sinceFlip = 0, sincePress = 0;
        };
        Ship shipOf(PlayerObject* p, bool held) {
            float sign = p->m_isUpsideDown ? -1.f : 1.f;
            return { p->getPositionY(), static_cast<float>(p->m_yVelocity) * sign, sign, held, tickCount - g_flipTick, tickCount - g_pressTick };
        }

        float costAt(Line const& line, int t, float y, float drift) {
            auto [lo, hi] = line.free[static_cast<size_t>(t)];
            float off = y - line.at[static_cast<size_t>(t)];
            float past = std::max(0.f, std::abs(off) - drift);
            float cost = off * off * 0.05f + past * past;
            float outside = std::max(lo - y, y - hi);
            if (outside > 0.f) {   // (in the air beside a wall it is only a bad place, in the wall it is over)
                auto [low, high] = line.hard[static_cast<size_t>(t)];
                float in = std::max(low - y, y - high);
                cost += in > 0.f ? 10000.f + in * 100.f : 300.f + outside * 100.f;
            }
            else if (outside > -1.5f) cost += (outside + 1.5f) * 30.f;   // nearly touching
            return cost;
        }

        struct Node {
            float y, v, cost;
            int16_t since, press, first;
            bool held;
        };

        // the best next flip of a steady rhythm along the line: ticks from now, -1 = none in the look, -2 = nothing gets through
        int planFlip(Kin const& k, Ship const& ship, Line const& line) {
            float sign = ship.sign;
            float period = static_cast<float>(st(240)) / static_cast<float>(std::clamp(studio.sfCps, 5, 25));
            int shortest = std::max(2, static_cast<int>(period * 0.3f));
            int again = std::max(3, static_cast<int>(std::floor(period * 0.85f)));
            float drift = studio.sfDrift * 0.5f;
            constexpr size_t WIDE = 72;
            static std::vector<Node> cur, next;
            cur.clear();
            auto capped = [](int v) { return static_cast<int16_t>(std::clamp(v, 0, 2000)); };
            cur.push_back({ ship.y, ship.v, 0.f, capped(ship.sinceFlip), capped(ship.sincePress), -1, ship.held });
            int n = static_cast<int>(line.at.size());
            for (int t = 0; t < n; ++t) {
                next.clear();
                for (auto const& from : cur) {
                    for (int flip = 0; flip < 2; ++flip) {
                        Node to = from;
                        if (flip) {
                            if (from.since < shortest || (!from.held && from.press < again)) continue;
                            to.held = !from.held;
                            to.since = 0;
                            if (to.held) {
                                float miss = std::min(static_cast<float>(from.press), period * 1.7f) - period;
                                to.cost += miss * miss * 0.04f;
                                to.press = 0;
                            }
                            if (to.first < 0) to.first = static_cast<int16_t>(t);
                        }
                        flyOn(line, t, k, sign, to.y, to.v, to.held);
                        to.cost += costAt(line, t, to.y, drift);
                        ++to.since;
                        ++to.press;
                        next.push_back(to);
                    }
                }
                if (next.size() > WIDE) {
                    // what counts is where it goes: the speed is judged along with the place
                    auto better = [](Node const& a, Node const& b) { return a.cost + a.v * a.v * 2.f < b.cost + b.v * b.v * 2.f; };
                    std::nth_element(next.begin(), next.begin() + WIDE, next.end(), better);
                    next.resize(WIDE);
                }
                cur.swap(next);
            }
            Node const* best = nullptr;
            float bestCost = 0.f;
            for (auto const& e : cur) {
                float off = e.y - line.at.back();
                float cost = e.cost + e.v * e.v * 12.f + off * off * 2.f;
                if (!best || cost < bestCost) {
                    best = &e;
                    bestCost = cost;
                }
            }
            if (!best || bestCost >= 10000.f) return -2;
            return best->first;
        }

        int lookTicks() { return st(std::clamp(studio.sfLook, 48, 120)); }   // (v1.0.39: less than 48 is too short to plan past a portal)
    }

    Kin kinOf(PlayerObject* p) { return kinOf(p->m_vehicleSize < 1.f); }

    void forget() {
        g_have = false;
        g_driveTick = g_flipTick = g_pressTick = g_planTick = g_yourEdge = -1000000;
        g_nextFlip = -1;
        g_yourHold = g_yourIdle = static_cast<float>(st(9));
        g_off = 1e9f;
    }

    float offLine() { return g_off; }
    bool owns() { return g_driveTick <= tickCount && tickCount - g_driveTick <= 1; }

    void learn(PlayerObject* p) {
        bool held = gameHolds(p);
        if (!p->m_isShip || p->m_isDead) {
            g_have = false;
            return;
        }
        if (held != g_held) {
            g_flipTick = g_learnTick;   // (the flip was in the tick before this one)
            if (held) g_pressTick = g_learnTick;
        }
        bool mini = p->m_vehicleSize < 1.f, down = p->m_isUpsideDown;
        double v = p->m_yVelocity;
        if (g_have && tickCount - g_learnTick == 1 && held == g_held && down == g_down && mini == g_mini) {
            float sign = down ? -1.f : 1.f;
            float before = static_cast<float>(g_v) * sign, change = static_cast<float>(v - g_v) * sign;
            Kin k = kinOf(p);
            int kind = held ? (before > FALLS ? 0 : 1) : (before > FALLS ? 2 : 3);
            float expect = kind == 0 ? k.holdUp : kind == 1 ? k.holdFall : kind == 2 ? k.letUp : k.letFall;
            float ratio = std::abs(expect) > 1e-5f ? change / expect : 0.f;
            if (ratio > 0.4f && ratio < 2.5f) {
                float& s = g_scale[mini ? 1 : 0][kind];
                s = std::clamp(s * (1.f + (ratio - 1.f) * 0.25f), 0.2f, 5.f);
            }
        }
        g_have = true;
        g_held = held;
        g_down = down;
        g_mini = mini;
        g_v = v;
        g_y = p->getPositionY();
        g_learnTick = tickCount;
    }

    bool drive(PlayLayer* layer, PlayerObject* p) {
        if (nextOff || !usable(layer, p)) return false;
        bool mine = tickCount - g_driveTick <= 1;
        // the plan made a few ticks ago is still good: only its flip has to go out
        bool fresh = mine && tickCount - g_planTick < std::max(1, st(3)) && g_nextFlip != tickCount;
        if (fresh) {
            g_driveTick = tickCount;
            return true;
        }
        Line line;
        // (no tight gap, or the next one is still far away)
        bool there = readLine(layer, p, lookTicks(), line);
        if (!there || line.firstTight > std::max(st(24), lookTicks() / 2)) {
            g_off = 1e9f;
            return false;
        }
        g_off = p->getPositionY() - line.at.front();
        bool cur = buf.appliedInput;
        int flip = planFlip(kinOf(p), shipOf(p, cur), line);
        if (flip == -2) {
            if (mine) say("STRAIGHT FLY: no way along the line here, the ship guard goes on");
            return false;
        }
        if (!mine) say("STRAIGHT FLY: on the line, {:.0f} units to go", -g_off);
        g_driveTick = g_planTick = tickCount;
        g_nextFlip = flip < 0 ? -1 : tickCount + flip;
        buf.autoReleased = true;
        buf.autoDash = false;
        buf.autoTagLast = tickCount;
        if (flip == 0) {
            sendButton(layer, !cur);
            g_flipTick = tickCount;
            if (!cur) g_pressTick = tickCount;
            g_nextFlip = -1;
            g_planTick = -1000000;   // (a new plan in the next tick)
        }
        return true;
    }

    namespace {
        struct Waiting { int left; bool down; int most = 0; };   // an edge of yours that still waits (`most` = it may wait this much longer)

        // v1.0.35 ALL YOUR CLICKS TOGETHER. The one you just made, the ones that still wait and the ones you usually make next: each of them may wait
        // a little, none can come sooner than your finger. The old plan moved one click and took the next ones as they come, which lost the
        // line wherever it bends. Changes the waits in the queue, gives the wait of the new click.
        int waitTogether(Kin const& k, Ship const& ship, Line const& line, std::vector<Waiting>& queue, float hold, float idle, bool down) {
            struct Edge { int from, to; };
            constexpr size_t OWN = 5, WIDE = 96;
            struct Way {
                float y, v, cost;
                int16_t since;
                uint8_t next;
                bool held;
                std::array<int8_t, OWN> at;
            };
            int n = std::min(static_cast<int>(line.at.size()), st(planLook));
            int most = std::max(1, static_cast<int>(std::lround(st(waitMost) * studio.sfStrength / 100.0)));
            std::vector<Edge> edges;
            for (auto const& e : queue) edges.push_back({ 0, std::max(e.left, e.most) });
            size_t mine = edges.size();
            if (mine >= OWN || n < 4) return queue.empty() ? 0 : queue.back().left + 1;
            edges.push_back({ 0, most });
            float at = 0.f;
            for (bool d = down; edges.size() < 40; d = !d) {
                at += std::max(2.f, d ? hold : idle);
                if (at >= static_cast<float>(n)) break;
                int from = static_cast<int>(std::lround(at)) + st(lateGuess);
                edges.push_back({ from, from + most });
            }
            float drift = studio.sfDrift * 0.5f, sign = ship.sign;
            static std::vector<Way> cur, next;
            cur.clear();
            Way start { ship.y, ship.v, 0.f, static_cast<int16_t>(std::clamp(ship.sinceFlip, 0, 2000)), 0, ship.held, {} };
            cur.push_back(start);
            for (int t = 0; t < n; ++t) {
                next.clear();
                for (auto const& from : cur) {
                    bool more = from.next < edges.size();
                    for (int flip = 0; flip < 2; ++flip) {
                        if (flip ? !more || t < edges[from.next].from : more && t >= edges[from.next].to) continue;
                        Way to = from;
                        if (flip) {
                            float close = static_cast<float>(std::max(0, st(4) - from.since));
                            to.cost += close * close * 3.f;
                            if (from.next <= mine) {
                                to.at[from.next] = static_cast<int8_t>(std::min(t, 120));
                                to.cost += static_cast<float>(t * t) * 0.05f;
                            }
                            to.held = !from.held;
                            to.since = 0;
                            ++to.next;
                        }
                        flyOn(line, t, k, sign, to.y, to.v, to.held);
                        to.cost += costAt(line, t, to.y, drift);
                        ++to.since;
                        next.push_back(to);
                    }
                }
                if (next.size() > WIDE) {
                    auto better = [](Way const& a, Way const& b) { return a.cost + a.v * a.v * 2.f < b.cost + b.v * b.v * 2.f; };
                    std::nth_element(next.begin(), next.begin() + WIDE, next.end(), better);
                    next.resize(WIDE);
                }
                cur.swap(next);
            }
            Way const* best = nullptr;
            Way const* asIs = nullptr;   // (the best way on which the new click goes as early as it can)
            float bestCost = 0.f, asIsCost = 0.f;
            for (auto const& e : cur) {
                if (e.next <= mine) continue;
                float off = e.y - line.at[static_cast<size_t>(n - 1)];
                float cost = e.cost + e.v * e.v * 6.f + off * off;
                if (!best || cost < bestCost) best = &e, bestCost = cost;
                int first = mine ? e.at[mine - 1] + 1 : 0;
                if (e.at[mine] == first && (!asIs || cost < asIsCost)) asIs = &e, asIsCost = cost;
            }
            if (!best) return queue.empty() ? 0 : queue.back().left + 1;
            if (asIs && best != asIs) {
                int first = mine ? best->at[mine - 1] + 1 : 0;
                if (best->at[mine] - first < st(studio.sfDead)) best = asIs;
            }
            for (size_t i = 0; i < mine; ++i) queue[i].left = best->at[i];
            return best->at[mine];
        }
        // how many ticks your click should wait. hold / idle = how long you usually hold and let go
        int waitFor(Kin const& k, Ship const& ship, Line const& line, std::vector<Waiting> const& queue, float hold, float idle, bool down) {
            int n = std::min(static_cast<int>(line.at.size()), st(48));
            int from = queue.empty() ? 0 : queue.back().left + 1;
            int most = std::max(1, static_cast<int>(std::lround(st(12) * studio.sfStrength / 100.0)));
            if (from > most) most = from;
            // (two edges on top of each other are one wasted click: a little air between them, unless the way asks for it)
            int last = queue.empty() ? -ship.sinceFlip : queue.back().left;
            float drift = studio.sfDrift * 0.5f, sign = ship.sign;
            auto flight = [&](int wait, int waitNext) {
                float y = ship.y, v = ship.v, cost = 0.f;
                bool held = ship.held;
                size_t queued = 0;
                int after = static_cast<int>(std::lround(down ? hold : idle)), phase = 0;
                int at = wait;
                for (int t = 0; t < n; ++t) {
                    while (queued < queue.size() && queue[queued].left <= t) held = queue[queued++].down;
                    if (t == at) {
                        held = phase % 2 == 0 ? down : !down;
                        ++phase;
                        if (phase == 1) at = std::max(wait + 1, after + waitNext);   // (your next click comes when you make it, not later)
                        else at += std::max(2, static_cast<int>(std::lround(phase % 2 == 1 ? (down ? hold : idle) : (down ? idle : hold))));
                    }
                    flyOn(line, t, k, sign, y, v, held);
                    cost += costAt(line, t, y, drift);
                }
                float off = y - line.at[static_cast<size_t>(n - 1)];
                return cost + v * v * 6.f + off * off;
            };
            int best = from;
            float bestCost = 1e18f, asIs = 1e18f;
            for (int wait = from; wait <= most; ++wait) {
                float cost = 1e18f;
                for (int next : { 0, 3, 6, 10 }) cost = std::min(cost, flight(wait, st(next)));
                cost += static_cast<float>((wait - from) * (wait - from)) * 0.15f;
                float close = static_cast<float>(std::max(0, st(4) - (wait - last)));
                cost += close * close * 3.f;
                if (wait == from) asIs = cost;
                if (cost < bestCost) {
                    bestCost = cost;
                    best = wait;
                }
            }
            if (best > from && (best - from < st(studio.sfDead) || bestCost > asIs * 0.9f - 1.f)) best = from;
            return best;
        }
    }

    int centre(PlayLayer* layer, PlayerObject* p, bool down) {
        // how long you usually hold and let go
        int since = tickCount - g_yourEdge;
        g_yourEdge = tickCount;
        if (since > 0 && since < st(40)) {
            float& own = down ? g_yourIdle : g_yourHold;
            own = own * 0.7f + static_cast<float>(since) * 0.3f;
        }
        if (nextOff || !studio.sfOn || !usable(layer, p)) return -1;
        Line line;
        if (!readLine(layer, p, lookTicks(), line) || line.firstTight > st(planAhead ? enterTicks : 12)) return -1;
        g_off = p->getPositionY() - line.at.front();
        std::vector<Waiting> queue;
        int most = std::max(1, static_cast<int>(std::lround(st(waitMost) * studio.sfStrength / 100.0)));
        for (auto const& e : buf.queue) queue.push_back({ e.ticksLeft, e.down, most - (tickCount - e.queuedAt) });
        if (planAhead) {
            int wait = waitTogether(kinOf(p), shipOf(p, buf.appliedInput), line, queue, g_yourHold, g_yourIdle, down);
            for (size_t i = 0; i < queue.size(); ++i) buf.queue[i].ticksLeft = queue[i].left;
            return wait;
        }
        return waitFor(kinOf(p), shipOf(p, buf.appliedInput), line, queue, g_yourHold, g_yourIdle, down);
    }

    // THE PREVIEW (v1.0.12): a tunnel in three parts (wide, tighter, tight), flown by a made-up player (13 clicks a second, eyes a tenth of a second
    // late, shaky fingers), once alone and once with your settings. The very same plans as in a level decide here.
    Rehearsal rehearse(bool automatic) {
        Rehearsal r;
        constexpr float BODY = 30.f;
        float dx = 311.58f / static_cast<float>(st(240));
        int n = st(440), look = lookTicks();
        auto part = [&](int t) { return static_cast<float>(t) / static_cast<float>(n); };
        auto open = [&](int t) { return part(t) < 0.24f ? 134.f : part(t) < 0.62f ? 84.f : 58.f; };
        auto middle = [&](int t) {
            float s = std::max(0.f, part(t) - 0.24f) / 0.76f;
            return 11.f * std::sin(s * 6.2832f * 1.25f) * std::min(1.f, s * 6.f);
        };
        auto roomAt = [&](int t) {
            float half = (open(t) - BODY) * 0.5f, m = middle(t);
            return std::pair { m - half, m + half };
        };
        for (int t = 0; t < n; ++t) r.room.push_back(roomAt(t));
        r.body = BODY;
        r.dx = dx;
        Kin k = kinOf(false);
        std::vector<Line> lines;
        for (int t = 0; t < n; ++t) {
            std::vector<std::pair<float, float>> raw;
            for (int j = 0; j < look; ++j) raw.push_back(roomAt(t + j));
            Line line;
            if (!lineOf(raw, dx, BODY, line)) line.firstTight = -1;
            lines.push_back(std::move(line));
        }
        for (bool help : { false, true }) {
            std::mt19937 dice(511u);
            auto roll = [&](float a) { return (static_cast<float>(dice() % 2001u) / 1000.f - 1.f) * a; };
            Ship ship;
            ship.y = 24.f;
            ship.sinceFlip = ship.sincePress = st(20);
            std::deque<std::pair<float, float>> seen;
            std::vector<Waiting> queue;
            float period = static_cast<float>(st(240)) / 13.f, hold = static_cast<float>(st(9)), idle = hold;
            int nextDown = st(4), nextUp = -1, edge = -1000, planned = -1000, flipAt = -1;
            bool mine = false, finger = false;
            auto& way = help ? r.with : r.alone;
            double off = 0.0;
            int counted = 0;
            auto flip = [&](int t, bool down, int waited, bool byAssist) {
                if (ship.held == down) return;
                ship.held = down;
                ship.sinceFlip = 0;
                if (down) ship.sincePress = 0;
                if (help) r.dots.push_back({ t, ship.y, down, waited, byAssist });
            };
            for (int t = 0; t < n; ++t) {
                auto const& line = lines[static_cast<size_t>(t)];
                seen.emplace_back(ship.y - middle(t), ship.v);
                if (seen.size() > static_cast<size_t>(st(22))) seen.pop_front();
                // the assist that switches by itself (as in drive())
                bool drives = false;
                if (help && automatic && line.firstTight >= 0 && line.firstTight <= std::max(st(24), look / 2)) {
                    drives = true;
                    if (!(mine && t - planned < std::max(1, st(3)) && flipAt != t)) {
                        int f = planFlip(k, ship, line);
                        if (f == -2) drives = false;
                        else {
                            planned = t;
                            flipAt = f < 0 ? -1 : t + f;
                            if (f == 0) {
                                flip(t, !ship.held, 0, true);
                                flipAt = -1;
                                planned = -1000;
                            }
                        }
                    }
                }
                if (mine && !drives) flip(t, finger, 0, false);   // (you have it again)
                mine = drives;
                // your finger
                bool click = false;
                if (t >= nextDown && nextUp < 0) {
                    auto [o, v] = seen.front();
                    float len = period * std::clamp(0.45f - (o * 0.005f + v * 0.12f), 0.12f, 0.88f) + roll(static_cast<float>(st(2)));
                    finger = click = true;
                    nextUp = t + std::max(2, static_cast<int>(std::lround(len)));
                    nextDown = std::max(nextUp + 2, t + static_cast<int>(std::lround(period + roll(static_cast<float>(st(2))))));
                }
                else if (nextUp >= 0 && t >= nextUp) {
                    finger = false;
                    click = true;
                    nextUp = -1;
                }
                if (drives) queue.clear();
                else if (click) {
                    if (int since = t - edge; since > 0 && since < st(40)) {
                        float& own = finger ? idle : hold;
                        own = own * 0.7f + static_cast<float>(since) * 0.3f;
                    }
                    edge = t;
                    bool tight = help && !automatic && line.firstTight >= 0 && line.firstTight <= st(12);
                    int wait = tight ? waitFor(k, ship, line, queue, hold, idle, finger) : queue.empty() ? 0 : queue.back().left + 1;
                    if (wait <= 0) flip(t, finger, 0, false);
                    else queue.push_back({ wait, finger });
                    if (tight) (wait > 0 ? r.moved : r.kept)++;
                }
                while (!queue.empty() && queue.front().left <= 0) {
                    flip(t, queue.front().down, 1, true);
                    queue.erase(queue.begin());
                }
                for (auto& e : queue) --e.left;
                stepShip(k, ship.y, ship.v, ship.held);
                ++ship.sinceFlip;
                ++ship.sincePress;
                auto [lo, hi] = r.room[static_cast<size_t>(t)];
                if (ship.y < lo || ship.y > hi) {   // (it slides along the blocks)
                    ship.y = std::clamp(ship.y, lo, hi);
                    ship.v = 0.f;
                }
                way.push_back(ship.y);
                if (help) r.tilt.push_back(ship.v * k.move / dx);
                bool on = line.firstTight >= 0 && line.firstTight <= (automatic ? std::max(st(24), look / 2) : st(12));
                if (help) r.line.push_back(on ? line.at.front() : NAN);
                if (part(t) > 0.34f) {   // (the two tight parts, once the ship is in)
                    off += std::abs(ship.y - (middle(t) + (open(t) - BODY) * 0.5f * static_cast<float>(std::clamp(studio.sfHeight, -60, 60)) / 100.f));
                    ++counted;
                }
            }
            (help ? r.offWith : r.offAlone) = static_cast<float>(off / std::max(1, counted));
        }
        return r;
    }
}