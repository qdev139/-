#pragma once

// THE SPAM MAP (v1.0.15): the brain of the spam assist. No game code in here, so it can be tested on its own (tools/tests/spam_map_test.cpp).
//
// The wave has no speed of its own: it goes up while the button is held and down while it is not, by the same step every tick. So everything
// that can happen in the next half second fits into a small table: every tick ahead, every height it can reach by then, holding or not, and how
// long the last stroke has been going on. The table is filled from the end back to now, and every entry says how good the rest of the way is
// from there: how close it comes to spikes, saws and blocks, how even the strokes are, and, where nothing lives, how long it lasts.
//  - THE BEAT (v1.0.31): a spammer clicks in an even beat, whatever the way does. In a slope only the split changes (long down, short up), the time from one
//    press to the next stays, and no stroke gets under a third of it. Before, the table only knew single strokes and spammed twice as fast in tight places.
//  - It always has an answer. When no way lives, the one that lasts longest is the best one: nobody has to "give up" and hand the wave back.
//  - It is exact and quick (a few tenths of a millisecond for 0.6 s ahead) and stays good for many ticks: every later tick only reads it.
// Two questions can be asked: what would the assist itself do now (choose), and when is the best tick for a click YOU made, given the clicks
// you will make after it (yours).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace synca::spam {

    struct MapSetup {
        int ticks = 0;
        float y0 = 0.f;                      // where the icon's middle is now
        std::vector<float> up, down;         // per tick: how far it goes with the button held / let go (signed: gravity is in there)
        std::vector<float> dx;               // per tick: how far it flies
        std::vector<float> line;             // per tick (end of it): the height it would like to be at; NAN = no wish
        float floorY = -1e9f, ceilY = 1e9f;  // the ground and the ceiling (the wave slides along them)
        float leap = 0.f;                    // the furthest a teleport portal on the way takes it up or down

        int full = 8;                        // the stroke it aims for (ticks)
        int least = 4;                       // a stroke shorter than this only to stay alive
        float shortCost = 4.f;               // what a stroke of nearly nothing costs next to a full one
        int beat = 0;                        // ticks from one press to the next (0 = no beat, only strokes as above)
        float beatCost = 1.5f;               // a press that comes early costs this much times the square of the ticks
        int quick = 5;                       // your own clicks: a stroke shorter than this is one nobody makes while spamming
        float quickCost = 3.f;               // ... and costs this much times the square of the missing ticks
        float tinyCost = 6.f;                // the same for a stroke under a third of the beat
        float comfort = 14.f, comfortCost = 1.f;   // walls and spikes start to count at this distance (units)
        float skin = 3.f, skinCost = 14.f;         // ... and this close it is really dangerous
        float pull = 0.35f;                  // towards the line
    };

    class Map {
    public:
        static constexpr float DEAD = 1000000.f;
        static constexpr float DEAD_TICK = 2000.f;   // every tick longer alive is worth this much
        static constexpr int KEEP = 48;             // the table is good for this many ticks
        static constexpr int MAX_FULL = 24, MAX_BEAT = 28, MAX_HALF = 460, LEAP_HALF = 760;   // (LEAP_HALF: with a teleport portal on the way)

        void quick(int n) { in.quick = std::clamp(n, 1, SINCE); }   // (your rhythm changes, the table stays)
        void start(MapSetup const& s) {
            in = s;
            T = s.ticks;
            S = std::clamp(s.full, 1, MAX_FULL);
            P = s.beat > 0 ? std::clamp(s.beat, 10, MAX_BEAT) : 0;
            third = std::max(4, static_cast<int>(std::lround(P * 0.31f)));
            if (P > 0) S = P + 3;
            walls.resize(static_cast<size_t>(T) + 1);
            for (auto& w : walls) w.clear();
            softs.clear();
            jumps.clear();
            float least = 1e9f;
            float above = 0.f, below = 0.f;
            for (int t = 0; t < T; ++t) {
                least = std::min({ least, std::abs(s.up[t]), std::abs(s.down[t]) });
                above += std::max({ 0.f, s.up[t], s.down[t] });
                below -= std::min({ 0.f, s.up[t], s.down[t] });
            }
            // A step is a whole number of cells: then the wave is always exactly on one of them, however often it turns (with cells of any other
            // size a tight gap looked open that was a unit too narrow). Only behind a speed portal it can be half a cell off.
            float room = static_cast<float>((s.leap > 0.f ? LEAP_HALF : MAX_HALF) - PAD - 8), most1 = std::max(above, below) + s.leap;
            int parts = std::clamp(static_cast<int>(std::ceil(least / 1.4f)), 1, 4);
            while (parts > 1 && most1 * static_cast<float>(parts) > least * room) --parts;
            H = std::max({ least / static_cast<float>(parts), most1 / room, 0.05f });
            shU.assign(static_cast<size_t>(T), 0);
            shD.assign(static_cast<size_t>(T), 0);
            double cu = 0.0, cd = 0.0;
            long ou = 0, od = 0;
            int most = 0, least0 = 0, p = 0;   // (how far the cells go up and down)
            for (int t = 0; t < T; ++t) {
                cu += s.up[t];
                cd += s.down[t];
                long nu = std::lround(cu / H), nd = std::lround(cd / H);
                shU[t] = static_cast<int>(nu - ou);
                shD[t] = static_cast<int>(nd - od);
                ou = nu;
                od = nd;
                most += std::max({ 0, shU[t], shD[t] });
                least0 += std::min({ 0, shU[t], shD[t] });
            }
            p = std::max(most, -least0) + PAD + 2 + (s.leap > 0.f ? static_cast<int>(std::ceil(s.leap / H)) + 1 : 0);
            mid = p;
            N = 2 * p + 1;
            base = s.y0 - static_cast<float>(mid) * H;
        }

        // the heights from..to are taken at the end of tick t (0 = the next one); slide = it only stops the wave there
        void wall(int t, float from, float to, bool slide) {
            if (t >= 0 && t < T && to > from) walls[static_cast<size_t>(t) + 1].push_back({ from, to, slide });
        }

        // A TELEPORT PORTAL (v1.0.30): who is between from and to at the end of tick t is at the height `target` instead
        void jump(int t, float from, float to, float target) {
            if (t < 0 || t >= T || to <= from) return;
            int c = cellOf(target);
            if (c < PAD || c > N - 1 - PAD) return;
            jumps.push_back({ t + 1, from, to, target, c });
        }

        // the heights from..to at the end of tick t are free, but cost something (a way that went wrong before)
        void soft(int t, float from, float to, float price) {
            if (t >= 0 && t < T && to > from) softs.push_back({ t + 1, from, to, price });
        }

        void solve() {
            ranges();
            clearances();
            backwards();
        }

        int ticks() const { return T; }
        float cell() const { return H; }
        float yOf(int i) const { return base + static_cast<float>(i) * H; }
        int cellOf(float y) const { return static_cast<int>(std::lround((y - base) / H)); }
        // how far this height is from the nearest cell (after a slide the wave can be between two of them: time for a new table)
        float offGrid(float y) const { return std::abs(y - yOf(cellOf(y))); }
        // how far a wall or a spike is from this height at the end of tick `at` - 1 (big = nothing close)
        float clearance(int at, float y) const {
            int i = cellOf(y);
            if (at < 0 || at > T || i < a[at] || i > b[at]) return 0.f;
            return clr[idx(at, i)];
        }
        bool deadAt(int at, float y) const {
            int i = cellOf(y);
            return at >= 1 && at <= T && (i < lo[at] || i > hi[at] || kills(occ[idx(at, i)]));
        }

        struct Choice {
            float stay = 0.f, flip = 0.f;
            bool lives() const { return std::min(stay, flip) < DEAD; }
        };
        // the assist itself: go on as now, or switch now? held for `since` ticks already, the stroke before that was `before` long (-1 = not known)
        Choice choose(int at, float y, bool held, int since, int before = -1) const {
            Choice c;
            int i = std::clamp(cellOf(y), 0, N - 1), n = rowOf(held, since, before);
            c.stay = kept(at + 1, held, std::min(n + 1, S), i + (held ? shU : shD)[at]);
            c.flip = penalty(held, n) + kept(at + 1, !held, after(held, n), i + (held ? shD : shU)[at]);
            return c;
        }
        // the switches of the way it would take from there (ticks from `at`, 0 = now), and how far it lives
        int route(int at, float y, bool held, int since, std::vector<int>& flips, float* least = nullptr) const {
            flips.clear();
            if (least) *least = 1e9f;
            int from = at, before = -1;
            for (; at < std::min(T, KEEP - 1); ++at) {
                auto c = choose(at, y, held, since, before);
                if (c.flip < c.stay) {
                    flips.push_back(at - from);
                    held = !held;
                    before = since;
                    since = 0;
                }
                ++since;
                y = moved(at, y, held);
                if (deadAt(at + 1, y)) return at - from;
                if (least) *least = std::min(*least, clearance(at + 1, y));
            }
            return at - from;
        }
        // one tick further (slides included)
        float moved(int at, float y, bool held) const {
            float to = y + (held ? in.up : in.down)[at];
            bool rising = (held ? in.up : in.down)[at] > 0.f;
            for (auto const& w : walls[static_cast<size_t>(at) + 1]) {
                if (w.slide && to > w.lo && to < w.hi && (!frontKills || (rising ? to - w.lo : w.hi - to) <= SLIDE_DEEP)) to = rising ? w.lo : w.hi;
            }
            to = std::clamp(to, in.floorY, in.ceilY);
            for (auto const& z : jumps) if (z.t == at + 1 && to > z.lo && to < z.hi) return z.target;
            return to;
        }

        // YOUR CLICKS. Edge 0 waits right now (from <= at); the later ones wait too, or are the ones you will most likely make next.
        struct Edge {
            int from = 0, until = 0;   // the first and the last tick (of this map) it can go to the game
        };
        struct Yours {
            float go = 0.f, wait = 0.f;    // the best that can come out when the first one goes now / waits one more tick
            float raw = 0.f;               // ... when it goes now and every later one goes the moment you make it
            float rawClear = 0.f;          // how close that comes to a wall
            bool lives() const { return std::min(go, wait) < DEAD; }
        };
        // v1.0.30: how deep in a wall with a D block the wave may be and still slide along its face. (It was the whole wall: who flew into the front of
        // it came out at the top, and the map saw a way through solid blocks)
        static constexpr float SLIDE_DEEP = 9.f;
        inline static bool frontKills = true;          // (the test bench turns it off to compare)
        static constexpr int EDGES = 5;
        inline static bool tightEnd = true;            // (the test bench turns it off to compare)
        Yours yours(int at, float y, bool held, int since, Edge const* edges, int count, float waitCost) {
            count = std::clamp(count, 1, EDGES);
            Yours out;
            int i0 = std::clamp(cellOf(y), 0, N - 1);
            Edge e[EDGES];
            int end = at + 1;
            for (int j = 0; j < count; ++j) {
                e[j] = edges[j];
                e[j].from = std::max(e[j].from, at);
                e[j].until = std::max(e[j].until, e[j].from);
                if (j > 0) e[j].until = std::max(e[j].until, e[j - 1].until);
                end = std::max(end, e[j].until + 1);
            }
            // (it does not fit into the table: fewer of them. v1.0.30: but never the first one behind its end, close to a ship portal it was forgotten that
            // your next click comes that late, and a release went out that only a quick click of nobody could have saved)
            while (count > 1 && end > T - 2 && (!tightEnd || e[count - 2].from >= T - 2)) {
                --count;
                end = at + 1;
                for (int j = 0; j < count; ++j) end = std::max(end, e[j].until + 1);
            }
            end = std::min(end, T - 1);
            for (int j = 0; j < count; ++j) {
                e[j].until = std::min(e[j].until, end - 1);
                e[j].from = std::min(e[j].from, e[j].until);
            }
            // the cone that can be reached
            size_t span = static_cast<size_t>(end - at) + 1;
            ca.assign(span, i0);
            cb.assign(span, i0);
            cl.assign(span, i0);
            ch.assign(span, i0);
            for (int t = at; t < end; ++t) {
                size_t k = static_cast<size_t>(t - at);
                ca[k + 1] = std::max(0, cl[k] + std::min(shU[t], shD[t]));
                cb[k + 1] = std::min(N - 1, ch[k] + std::max(shU[t], shD[t]));
                for (auto const& z : jumps) {
                    if (z.t != t + 1) continue;
                    ca[k + 1] = std::max(std::min(ca[k + 1], z.cell), a[t + 1]);
                    cb[k + 1] = std::min(std::max(cb[k + 1], z.cell), b[t + 1]);
                }
                cl[k + 1] = std::max(ca[k + 1], lo[t + 1]);
                ch[k + 1] = std::min(cb[k + 1], hi[t + 1]);
            }
            size_t rows = static_cast<size_t>(count * SINCE);
            size_t stride = static_cast<size_t>(N + 2 * GUARD);
            yn.assign(rows * stride, 2.f * DEAD);
            yc.assign(rows * stride, 2.f * DEAD);
            auto row = [&](std::vector<float>& buf, int j, int q) { return buf.data() + static_cast<size_t>((j * SINCE + q - 1)) * stride + GUARD; };
            auto heldIn = [&](int j) { return (j % 2 == 0) == held; };   // (before edge j goes out)
            float pen[SINCE + 1];
            for (int q = 1; q <= SINCE; ++q) pen[q] = q >= in.quick ? 0.f : in.quickCost * static_cast<float>((in.quick - q) * (in.quick - q));
            for (int t = end; t > at; --t) {
                size_t k = static_cast<size_t>(t - at);
                float dead = deadCost(t);
                float const* c = cost.data() + off[t] - a[t];
                uint8_t const* o = occ.data() + off[t] - a[t];
                int l = cl[k], h1 = ch[k];
                for (int j = 0; j < count; ++j) {
                    bool h = heldIn(j), last = j + 1 >= count;
                    bool canWait = t < e[j].until && t < end, canGo = t >= e[j].from && t < T && (last || t < end);
                    int sStay = t < T ? (h ? shU : shD)[t] : 0, sGo = t < T ? (h ? shD : shU)[t] : 0;
                    float late = waitCost * static_cast<float>(std::max(0, t - e[j].from));
                    float const* go = !canGo ? nullptr : last ? first[h ? 0 : 1].data() + off[t + 1] - a[t + 1] : row(yn, j + 1, 1);
                    for (int q = 1; q <= SINCE; ++q) {
                        float* to = row(yc, j, q);
                        for (int i = ca[k]; i <= cb[k]; ++i) to[i] = dead;
                        float p = pen[q] + late;
                        if (canWait && go) {
                            float const* stay = row(yn, j, std::min(q + 1, SINCE)) + sStay;
                            float const* g = go + sGo;
                            for (int i = l; i <= h1; ++i) {
                                float x = stay[i], w = g[i] + p;
                                to[i] = c[i] + (w < x ? w : x);
                            }
                        }
                        else if (canWait) {
                            float const* stay = row(yn, j, std::min(q + 1, SINCE)) + sStay;
                            for (int i = l; i <= h1; ++i) to[i] = c[i] + stay[i];
                        }
                        else if (go) {
                            float const* g = go + sGo;
                            for (int i = l; i <= h1; ++i) to[i] = c[i] + g[i] + p;
                        }
                        for (int i = l; i <= h1; ++i) if (kills(o[i])) to[i] = dead;
                        int s = (h ? shU : shD)[t - 1];
                        for (auto const& r : slides[static_cast<size_t>(t)]) {
                            int face = r.face >= 0 ? r.face : s > 0 ? r.first - 1 : r.second + 1;
                            float v = face >= l && face <= h1 ? to[face] : dead;
                            for (int i = std::max(ca[k], r.first); i <= std::min(cb[k], r.second); ++i) to[i] = v;
                        }
                    }
                }
                yn.swap(yc);
            }
            int q = std::clamp(since, 1, SINCE), sStay = (held ? shU : shD)[at], sGo = (held ? shD : shU)[at];
            float dead = deadCost(at);
            auto read = [&](int j, int qq, int x) { return x >= ca[1] && x <= cb[1] ? row(yn, j, qq)[x] : dead; };
            out.wait = at < e[0].until ? read(0, std::min(q + 1, SINCE), i0 + sStay) : dead + DEAD;
            out.go = pen[q] + (count > 1 ? read(1, 1, i0 + sGo) : one(at + 1, !held, i0 + sGo));
            // as you made them: every one of them at once
            {
                float py = y;
                bool h = !held;
                out.rawClear = 1000.f;
                for (int t = at, j = 1;; ++t) {
                    if (j >= count) {
                        out.raw += one(t + 1, h, cellOf(py) + (h ? shU : shD)[t]);
                        break;
                    }
                    py = moved(t, py, h);
                    if (t + 1 >= T || deadAt(t + 1, py)) {
                        out.raw += deadCost(t + 1);
                        out.rawClear = 0.f;
                        break;
                    }
                    out.raw += cost[idxSafe(t + 1, cellOf(py))];
                    out.rawClear = std::min(out.rawClear, clearance(t + 1, py));
                    if (t + 1 >= e[j].from) {
                        h = !h;
                        ++j;
                    }
                }
            }
            return out;
        }

    private:
        static constexpr int PAD = 6, SINCE = 7, GUARD = 40;   // (GUARD: a step off the edge of the table reads a dead cell, not somebody else's)
        struct Wall {
            float lo, hi;
            bool slide;
        };
        MapSetup in;
        int T = 0, S = 1, N = 0, mid = 0;
        int P = 0, third = 4;                          // the beat, and the shortest stroke in it
        float H = 1.f, base = 0.f;
        std::vector<std::vector<Wall>> walls;
        struct Soft {
            int t;
            float lo, hi, price;
        };
        std::vector<Soft> softs;
        struct Jump {
            int t;
            float lo, hi, target;
            int cell;
        };
        std::vector<Jump> jumps;
        struct Slide {
            int first, second, face = -1;              // (face: the cell it goes on from; -1 = the side it came from)
        };
        std::vector<int> shU, shD;
        std::vector<int> a, b, lo, hi;                 // per tick: the cells that can be reached, and the hull of the free ones
        std::vector<size_t> off;
        std::vector<uint8_t> occ;                      // 0 free, 1 kills, 2 slides, 3 a teleport portal, 4 the inside of a wall to slide on (kills)
        static bool kills(uint8_t o) { return o == 1 || o == 4; }
        std::vector<float> clr, cost;
        std::vector<std::vector<Slide>> slides;
        std::vector<float> cur, nxt;                   // 2 x S rows
        std::vector<float> keep, first[2];             // the rows that are read later: all of them up to KEEP, the "just switched" ones up to the end
        std::vector<size_t> keepOff;
        std::vector<int> ca, cb, cl, ch;
        std::vector<float> yn, yc;

        size_t idx(int t, int i) const { return off[static_cast<size_t>(t)] + static_cast<size_t>(i - a[static_cast<size_t>(t)]); }
        size_t idxSafe(int t, int i) const { return idx(t, std::clamp(i, a[static_cast<size_t>(t)], b[static_cast<size_t>(t)])); }
        float deadCost(int t) const { return DEAD + DEAD_TICK * static_cast<float>(T - t); }
        // WHERE IN THE BEAT: held = ticks since the press; let go = the same count goes on, but whoever held for longer than two thirds still gets a third of rest
        int rested(int n) const { return std::min(n, P - third); }
        int rowOf(bool held, int since, int before) const {
            if (P <= 0 || held) return std::clamp(since, 1, S);
            return std::clamp(rested(before > 0 ? before : P / 2) + std::max(1, since), 1, S);
        }
        int after(bool held, int n) const { return P > 0 && held ? rested(n) + 1 : 1; }   // (the row right after a switch)
        float penalty(bool held, int n) const {
            if (P > 0 && held) return n >= third ? 0.f : in.tinyCost * static_cast<float>((third - n) * (third - n)) + (n < 3 ? 40.f : 0.f) + (n < 2 ? 400.f : 0.f);
            if (P > 0) return n >= P ? 0.15f * static_cast<float>((n - P) * (n - P)) : in.beatCost * static_cast<float>((P - n) * (P - n));
            if (n >= S) return 0.f;
            float f = static_cast<float>(S - n) / static_cast<float>(S);
            return in.shortCost * f * f + (n < in.least ? 40.f : 0.f) + (n < 2 ? 400.f : 0.f);
        }
        float kept(int t, bool held, int n, int i) const {
            if (t > KEEP || t > T || i < a[t] || i > b[t]) return deadCost(std::min(t, T));
            return keep[keepOff[t] + static_cast<size_t>((held ? S : 0) + n - 1) * width(t) + static_cast<size_t>(i - a[t])];
        }
        float one(int t, bool held, int i) const {
            if (t > T || i < a[t] || i > b[t]) return deadCost(std::min(t, T));
            return first[held ? 1 : 0][idx(t, i)];
        }
        size_t width(int t) const { return static_cast<size_t>(b[t] - a[t] + 1); }

        void ranges() {
            size_t n = static_cast<size_t>(T) + 1;
            a.assign(n, 0);
            b.assign(n, 0);
            lo.assign(n, 0);
            hi.assign(n, 0);
            off.assign(n + 1, 0);
            slides.resize(n);
            for (auto& s : slides) s.clear();
            occ.clear();
            a[0] = lo[0] = mid - PAD;
            b[0] = hi[0] = mid + PAD;
            occ.resize(static_cast<size_t>(b[0] - a[0] + 1), 0);
            off[1] = occ.size();
            for (int t = 1; t <= T; ++t) {
                int s0 = std::min(shU[t - 1], shD[t - 1]), s1 = std::max(shU[t - 1], shD[t - 1]);
                a[t] = std::clamp(lo[t - 1] + s0, 0, N - 1);
                b[t] = std::clamp(hi[t - 1] + s1, a[t], N - 1);
                for (auto const& z : jumps) if (z.t == t) {
                    a[t] = std::min(a[t], z.cell);
                    b[t] = std::max(b[t], z.cell);
                }
                size_t w = width(t);
                occ.resize(off[t] + w, 0);
                uint8_t* o = occ.data() + off[t];
                auto mark = [&](float from, float to, uint8_t what) {
                    int i0 = std::max(a[t], static_cast<int>(std::ceil((from - base) / H))), i1 = std::min(b[t], static_cast<int>(std::floor((to - base) / H)));
                    for (int i = i0; i <= i1; ++i) if (what == 1 || !o[i - a[t]] || (what == 4 && o[i - a[t]] == 2)) o[i - a[t]] = what;
                };
                if (in.floorY > -1e8f) mark(in.floorY - 4000.f, in.floorY - 0.05f, 2);
                if (in.ceilY < 1e8f) mark(in.ceilY + 0.05f, in.ceilY + 4000.f, 2);
                for (auto const& wa : walls[t]) {
                    if (wa.slide) {
                        mark(wa.lo + 0.05f, wa.hi - 0.05f, 2);
                        if (frontKills && wa.hi - wa.lo > 2.f * SLIDE_DEEP) mark(wa.lo + SLIDE_DEEP, wa.hi - SLIDE_DEEP, 4);
                    }
                    else mark(wa.lo - 0.15f, wa.hi + 0.15f, 1);
                }
                for (auto const& z : jumps) if (z.t == t) mark(z.lo, z.hi, 3);
                lo[t] = a[t];
                hi[t] = b[t];
                if (t < T) {   // (never out of the table)
                    lo[t] = std::max(lo[t], -std::min(shU[t], shD[t]));
                    hi[t] = std::min(hi[t], N - 1 - std::max(shU[t], shD[t]));
                }
                while (lo[t] <= hi[t] && o[lo[t] - a[t]]) ++lo[t];
                while (hi[t] > lo[t] && o[hi[t] - a[t]]) --hi[t];
                if (lo[t] > hi[t]) {   // (nothing is free here: everybody ends at this tick)
                    lo[t] = a[t];
                    hi[t] = b[t];
                }
                for (int i = a[t]; i <= b[t]; ++i) {
                    if (o[i - a[t]] != 2) continue;
                    int e = i;
                    while (e < b[t] && o[e + 1 - a[t]] == 2) ++e;
                    slides[t].push_back({ i, e });
                    i = e;
                }
                for (auto const& z : jumps) {
                    if (z.t != t) continue;
                    for (int i = a[t]; i <= b[t]; ++i) {
                        float y = yOf(i);
                        if (o[i - a[t]] != 3 || y < z.lo || y > z.hi) continue;
                        int e = i;
                        while (e < b[t] && o[e + 1 - a[t]] == 3 && yOf(e + 1) <= z.hi) ++e;
                        slides[t].push_back({ i, e, z.cell });
                        i = e;
                    }
                }
                off[t + 1] = occ.size();
            }
        }

        void clearances() {
            clr.assign(occ.size(), 1000.f);
            cost.resize(occ.size());
            float soft = in.comfort * 0.55f;   // (a floor to slide on is no danger, but it is not the middle either)
            for (int t = 0; t <= T; ++t) {
                float* c = clr.data() + off[t];
                uint8_t const* o = occ.data() + off[t];
                int w = static_cast<int>(width(t));
                float below = 1000.f, above = 1000.f, yl = yOf(a[t]), yh = yOf(b[t]);
                auto edge = [&](float from, float to, float add) {
                    if (to <= yl) below = std::min(below, yl - to + add);
                    if (from >= yh) above = std::min(above, from - yh + add);
                };
                for (auto const& wa : walls[t]) edge(wa.lo, wa.hi, wa.slide ? soft : 0.f);
                if (in.floorY > -1e8f) edge(in.floorY - 4000.f, in.floorY, soft);
                if (in.ceilY < 1e8f) edge(in.ceilY, in.ceilY + 4000.f, soft);
                float d = below - H;
                for (int i = 0; i < w; ++i) {
                    d = o[i] == 1 ? 0.f : o[i] == 2 || o[i] == 4 ? std::min(d + H, soft) : d + H;
                    c[i] = d;
                }
                d = above - H;
                for (int i = w - 1; i >= 0; --i) {
                    d = o[i] == 1 ? 0.f : o[i] == 2 || o[i] == 4 ? std::min(d + H, soft) : d + H;
                    c[i] = std::min(c[i], d);
                }
            }
            // ... and in the direction of flight: a saw that comes in two ticks is as close as one two ticks below
            for (int t = 1; t <= T; ++t) spread(t - 1, t, in.dx[t - 1]);
            for (int t = T - 1; t >= 0; --t) spread(t + 1, t, in.dx[t]);
            float cd = 1.f / std::max(0.5f, in.comfort), cs = 1.f / std::max(0.2f, in.skin);
            for (int t = 0; t <= T; ++t) {
                float const* c = clr.data() + off[t];
                float* k = cost.data() + off[t];
                int w = static_cast<int>(width(t));
                float line = t > 0 && !in.line.empty() ? in.line[t - 1] : NAN;
                bool wish = !std::isnan(line) && in.pull > 0.f;
                float y = yOf(a[t]) - (wish ? line : 0.f), pull = wish ? in.pull / (30.f * 30.f) : 0.f;
                for (int i = 0; i < w; ++i) {
                    float m = 1.f - c[i] * cd, n = 1.f - c[i] * cs;
                    m = m > 0.f ? m : 0.f;
                    n = n > 0.f ? n : 0.f;
                    float q = y + static_cast<float>(i) * H;
                    q = q * q;
                    q = q < 3600.f ? q : 3600.f;
                    k[i] = in.comfortCost * m * m + in.skinCost * n * n + pull * q;
                }
            }
            for (auto const& z : softs) {
                int i0 = std::max(a[z.t], static_cast<int>(std::ceil((z.lo - base) / H))), i1 = std::min(b[z.t], static_cast<int>(std::floor((z.hi - base) / H)));
                for (int i = i0; i <= i1; ++i) cost[idx(z.t, i)] += z.price;
            }
        }
        void spread(int from, int to, float dx) {
            int i0 = std::max(a[from], a[to]), i1 = std::min(b[from], b[to]);
            float const* f = clr.data() + off[from] + (i0 - a[from]);
            float* t = clr.data() + off[to] + (i0 - a[to]);
            for (int i = 0; i <= i1 - i0; ++i) {
                float v = f[i] + dx;
                t[i] = v < t[i] ? v : t[i];
            }
        }

        void backwards() {
            size_t rows = static_cast<size_t>(2 * S);
            size_t stride = static_cast<size_t>(N + 2 * GUARD);
            cur.assign(rows * stride, 2.f * DEAD);
            nxt.assign(rows * stride, 2.f * DEAD);
            keepOff.assign(static_cast<size_t>(std::min(T, KEEP)) + 2, 0);
            for (int t = 1; t <= std::min(T, KEEP); ++t) keepOff[t + 1] = keepOff[t] + rows * width(t);
            keep.resize(keepOff.back());
            first[0].resize(occ.size());
            first[1].resize(occ.size());
            auto row = [&](std::vector<float>& buf, bool held, int n) { return buf.data() + (static_cast<size_t>((held ? S : 0) + n - 1)) * stride + GUARD; };
            float pen[2][MAX_BEAT + 4];
            for (int n = 1; n <= S; ++n) for (int held = 0; held < 2; ++held) pen[held][n] = penalty(held != 0, n);
            for (int t = T; t >= 1; --t) {
                float dead = deadCost(t);
                int l = lo[t], h = hi[t];
                float const* c = cost.data() + off[t] - a[t];
                uint8_t const* o = occ.data() + off[t] - a[t];
                bool plain = true;
                for (int i = l; i <= h; ++i) plain = plain && !o[i];
                for (int held = 0; held < 2; ++held) {
                    for (int n = 1; n <= S; ++n) {
                        float* to = row(cur, held != 0, n);
                        for (int i = a[t]; i < l; ++i) to[i] = dead;
                        for (int i = h + 1; i <= b[t]; ++i) to[i] = dead;
                        if (t == T) {
                            for (int i = l; i <= h; ++i) to[i] = c[i];
                        }
                        else {
                            float const* stay = row(nxt, held != 0, std::min(n + 1, S)) + (held ? shU : shD)[t];
                            float const* flip = row(nxt, held == 0, after(held != 0, n)) + (held ? shD : shU)[t];
                            float p = pen[held][n];
                            for (int i = l; i <= h; ++i) {
                                float x = stay[i], y = flip[i] + p;
                                to[i] = c[i] + (y < x ? y : x);
                            }
                        }
                        if (!plain) for (int i = l; i <= h; ++i) if (kills(o[i])) to[i] = dead;
                        int s = (held ? shU : shD)[t - 1];
                        for (auto const& r : slides[t]) {
                            int face = r.face >= 0 ? r.face : s > 0 ? r.first - 1 : r.second + 1;
                            float v = face >= l && face <= h ? to[face] : dead;
                            for (int i = r.first; i <= r.second; ++i) to[i] = v;
                        }
                    }
                    std::memcpy(first[held].data() + off[t], row(cur, held != 0, P > 0 && !held ? rested(P / 2) + 1 : 1) + a[t], width(t) * sizeof(float));
                }
                if (t <= KEEP) {
                    size_t w = width(t);
                    for (int held = 0; held < 2; ++held) for (int n = 1; n <= S; ++n)
                        std::memcpy(keep.data() + keepOff[t] + static_cast<size_t>((held ? S : 0) + n - 1) * w, row(cur, held != 0, n) + a[t], w * sizeof(float));
                }
                cur.swap(nxt);
            }
        }
    };
}
