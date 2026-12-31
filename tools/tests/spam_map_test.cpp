// The spam map on its own: exact against a plain search, alive in tight gaps and between saws, quick enough.
#include "../../src/spam_map.hpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <random>

using namespace synca::spam;

#ifndef WAIT_COST
#define WAIT_COST 0.05f
#endif

static int g_ok = 0, g_bad = 0;
static void check(bool ok, char const* what) {
    (ok ? g_ok : g_bad)++;
    if (!ok) std::printf("FAILED: %s\n", what);
}

struct Saw { float x, y, r; };
// a made-up level: a corridor (top and bottom by x) and saws; the wave is a box of half
struct World {
    std::function<std::pair<float, float>(float)> gap;
    std::vector<Saw> saws;
    float half = 5.f, dx = 1.298f, slope = 1.f;
    bool span(Saw const& s, float x, float& lo, float& hi) const {
        float d = std::max(0.f, std::abs(x - s.x) - half);
        if (d >= s.r) return false;
        float h = std::sqrt(s.r * s.r - d * d);
        lo = s.y - h - half;
        hi = s.y + h + half;
        return true;
    }
    bool dead(float x, float y) const {
        auto [lo, hi] = gap(x);
        if (y < lo + half || y > hi - half) return true;
        for (auto const& s : saws) {
            float a, b;
            if (span(s, x, a, b) && y > a && y < b) return true;
        }
        return false;
    }
    int beat = 0;   // (v1.0.31: Full of the spam assist clicks in an even beat)
    void map(Map& m, float x, float y, int ticks, int full) const {
        size_t n = static_cast<size_t>(ticks);
        MapSetup s;
        s.ticks = ticks;
        s.y0 = y;
        s.full = full;
        s.beat = beat;
        s.up.assign(n, dx * slope);
        s.down.assign(n, -dx * slope);
        s.dx.assign(n, dx);
        for (int t = 0; t < ticks; ++t) {
            auto [lo, hi] = gap(x + dx * static_cast<float>(t + 1));
            s.line.push_back((lo + hi) * 0.5f);
        }
        m.start(s);
        for (int t = 0; t < ticks; ++t) {
            float at = x + dx * static_cast<float>(t + 1);
            auto [lo, hi] = gap(at);
            m.wall(t, lo - 300.f, lo + half, false);
            m.wall(t, hi - half, hi + 300.f, false);
            for (auto const& w : saws) {
                float a, b;
                if (span(w, at, a, b)) m.wall(t, a, b, false);
            }
        }
        m.solve();
    }
};

struct Fly { int ticks = 0, presses = 0, shortest = 999, quick = 0; float off = 0.f, nearest = 1e9f; double ms = 0, top = 0; int maps = 0; bool alive = true; double uneven = 0; int pairs = 0; };

static Fly fullRun(World const& w, float y, int length, int full) {
    Fly r;
    Map m;
    float x = 0.f;
    bool held = false;
    int since = 20, at = 1000, before = -1, period = 0, lastPeriod = 0;
    for (int t = 0; t < length; ++t) {
        if (at >= 12) {
            auto a = std::chrono::steady_clock::now();
            w.map(m, x, y, 144, full);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
            r.ms += ms;
            r.top = std::max(r.top, ms);
            ++r.maps;
            at = 0;
        }
        auto c = m.choose(at, y, held, since, before);
        if (c.flip < c.stay) {
            held = !held;
            if (held) {
                if (lastPeriod > 0) {
                    r.uneven += std::abs(period - lastPeriod) / static_cast<double>(lastPeriod);
                    ++r.pairs;
                }
                if (r.presses > 0) lastPeriod = period;
                period = 0;
            }
            before = since;
            r.presses += held;
            r.shortest = std::min(r.shortest, since);
            r.quick += since < 4;
            since = 0;
        }
        ++since;
        ++period;
        ++at;
        x += w.dx;
        y += held ? w.dx * w.slope : -w.dx * w.slope;
        auto [lo, hi] = w.gap(x);
        r.off += std::abs(y - (lo + hi) * 0.5f);
        r.nearest = std::min({ r.nearest, hi - w.half - y, y - lo - w.half });
        ++r.ticks;
        if (w.dead(x, y)) {
            r.alive = false;
            break;
        }
    }
    r.off /= static_cast<float>(std::max(1, r.ticks));
    return r;
}

int main() {
    std::mt19937 dice(5);
    auto roll = [&](float a, float b) { return a + (b - a) * static_cast<float>(dice() % 10001u) / 10000.f; };
    {   // 1. does a way live, and if none does, how long does the longest one last: the same as trying everything
        int same = 0, runs = 0, living = 0;
        for (int n = 0; n < 400; ++n) {
            int T = 16;
            size_t size = static_cast<size_t>(T);
            MapSetup s;
            s.ticks = T;
            s.y0 = 0.f;
            s.full = 6;
            s.up.assign(size, 1.f);
            s.down.assign(size, -1.f);
            s.dx.assign(size, 1.f);
            std::vector<std::vector<std::pair<float, float>>> w(size);
            Map m;
            m.start(s);
            for (int t = 2; t < T; ++t) for (int k = 0; k < 1 + n % 3; ++k) {
                float lo = std::floor(roll(-12.f, 12.f)) + 0.5f, hi = lo + std::floor(roll(2.f, 9.f));
                w[static_cast<size_t>(t)].push_back({ lo, hi });
                m.wall(t, lo, hi, false);
            }
            m.solve();
            std::function<int(int, int, bool)> best = [&](int t, int y, bool held) {   // (the most ticks anybody survives)
                if (t >= T) return T;
                int most = t;
                for (int f = 0; f < 2; ++f) {
                    bool h = f ? !held : held;
                    int to = y + (h ? 1 : -1);
                    bool dead = false;
                    for (auto const& b : w[static_cast<size_t>(t)]) dead = dead || (static_cast<float>(to) > b.first && static_cast<float>(to) < b.second);
                    if (!dead) most = std::max(most, best(t + 1, to, h));
                }
                return most;
            };
            int most = best(0, 0, false);
            auto c = m.choose(0, 0.f, false, 6);
            float v = std::min(c.stay, c.flip);
            // (dead at the end of tick k + 1 costs DEAD + (T - k - 1) * DEAD_TICK, plus what the strokes cost on the way)
            int mine = v < Map::DEAD ? T : T - 1 - static_cast<int>((v - Map::DEAD) / Map::DEAD_TICK + 0.0001f);
            living += most == T;
            ++runs;
            same += (most == T) == (mine == T) && std::abs(most - mine) <= 1;
            if (((most == T) != (mine == T) || std::abs(most - mine) > 1) && runs - same < 6) std::printf("  search %d, map %d (value %.0f)\n", most, mine, v);
        }
        std::printf("search against map: %d of %d the same (%d of them live)\n", same, runs, living);
        check(same == runs && living > 40 && living < 380, "the map finds what a full search finds");
    }
    {   // 2. straight gaps, every speed and both sizes: it stays alive, in the middle, at its clicks a second
        for (float speed : { 311.58f, 468.f, 576.f }) for (int mini = 0; mini < 2; ++mini) for (float air : { 60.f, 30.f, 18.f }) {
            World w;
            w.dx = speed / 240.f;
            w.slope = mini ? 1.963f : 1.f;
            w.half = mini ? 3.f : 5.f;
            float high = air * (mini ? 1.6f : 1.f) * w.dx / 1.298f + 2.f * w.half;   // (as tight for every speed)
            w.gap = [high](float) { return std::pair { -high * 0.5f, high * 0.5f }; };
            auto r = fullRun(w, 4.f, 2400, 8);
            double cps = r.presses / (r.ticks / 240.0);
            std::printf("gap %5.1f speed %3.0f mini %d: %s %4d ticks, %4.1f cps, off %.1f, nearest %.1f, shortest stroke %d, map %.2f ms (top %.2f)\n", high, speed, mini, r.alive ? "lives" : "DIES", r.ticks,
                cps, r.off, r.nearest, r.shortest, r.ms / r.maps, r.top);
            check(r.alive, "a straight gap");
            check(cps < 24.0 && cps > 9.0, "its clicks a second");
        }
    }
    {   // 3. a gap that goes up and down (slanted corridors)
        for (float every : { 220.f, 400.f }) {
            World w;
            w.gap = [every](float x) {
                float u = std::fmod(x, 2.f * every), m = u < every ? u * 0.55f : (2.f * every - u) * 0.55f;
                return std::pair { m - 26.f, m + 26.f };
            };
            auto r = fullRun(w, 0.f, 2400, 8);
            std::printf("slanted every %.0f: %s %d ticks, %.1f cps, off %.1f, nearest %.1f, %d quick strokes\n", every, r.alive ? "lives" : "DIES", r.ticks, r.presses / (r.ticks / 240.0), r.off, r.nearest, r.quick);
            check(r.alive, "a slanted gap");
        }
    }
    {   // 4. saws above and below, not opposite each other (the Silent Silhouette kind)
        int lived = 0, runs = 0;
        double ms = 0, top = 0;
        for (int n = 0; n < 40; ++n) {
            World w;
            w.gap = [](float) { return std::pair { -150.f, 150.f }; };
            float open = roll(30.f, 44.f), x = 120.f;
            for (int i = 0; i < 60; ++i) {
                float r = roll(12.f, 32.f), up = i % 2 ? 1.f : -1.f, wander = 14.f * std::sin(static_cast<float>(i) * 0.4f);
                w.saws.push_back({ x, wander + up * (open * 0.5f + r), r });
                x += roll(34.f, 50.f);
            }
            auto r = fullRun(w, 0.f, 1800, 8);
            ++runs;
            lived += r.alive;
            ms += r.ms / r.maps;
            top = std::max(top, r.top);
            if (!r.alive) std::printf("  saws %d: dead after %d ticks\n", n, r.ticks);
        }
        std::printf("saw corridors: %d of %d live, a map %.2f ms (top %.2f)\n", lived, runs, ms / runs, top);
        check(lived >= runs - 1, "saw corridors");
    }
    // 4b. THE BEAT (v1.0.31): the same corridors in an even beat. It has to live as often, click evenly and make no tiny strokes
    for (int beat : { 0, 16, 12 }) {
        int lived = 0, runs = 0, quick = 0, presses = 0;
        double uneven = 0, ms = 0;
        std::mt19937 own(11);
        auto any = [&](float a, float b) { return a + (b - a) * static_cast<float>(own() % 10001u) / 10000.f; };
        for (int n = 0; n < 60; ++n) {
            World w;
            w.beat = beat;
            float x = 120.f, open = any(34.f, 50.f), every = any(180.f, 420.f);
            if (n % 2) {
                w.gap = [every, open](float x) {
                    float u = std::fmod(x, 2.f * every), m = u < every ? u * 0.5f : (2.f * every - u) * 0.5f;
                    return std::pair { m - open * 0.6f, m + open * 0.6f };
                };
            }
            else {
                w.gap = [](float) { return std::pair { -150.f, 150.f }; };
                for (int i = 0; i < 40; ++i) {
                    float r = any(12.f, 32.f), up = i % 2 ? 1.f : -1.f, wander = 14.f * std::sin(static_cast<float>(i) * 0.4f);
                    w.saws.push_back({ x, wander + up * (open * 0.5f + r), r });
                    x += any(34.f, 50.f);
                }
            }
            auto r = fullRun(w, 0.f, 1200, 8);
            ++runs;
            lived += r.alive;
            quick += r.quick;
            presses += r.presses;
            uneven += r.uneven / std::max(1, r.pairs);
            ms += r.ms / r.maps;
        }
        std::printf("beat %2d: %d of %d live, %.0f%% uneven, %d strokes under 4 ticks in %d clicks, a map %.2f ms\n", beat, lived, runs, 100.0 * uneven / runs, quick, presses, ms / runs);
        if (beat > 0) {
            check(lived >= runs - 1, "it lives in a beat too");
            check(uneven / runs < 0.15, "an even beat");
            check(quick * 100 <= presses, "no tiny strokes");
        }
    }
    // 5. YOUR clicks: 13 a second with shaky fingers, raw and with the best tick for every click
    for (float shake : { 2.5f, 4.f, 5.5f }) for (float air : { 46.f, 34.f, 26.f, 20.f }) {
        int raw = 0, helped = 0, runs = 60;
        double ms = 0, asks = 0, waited = 0, clicks = 0, livedRaw = 0, livedHelp = 0;
        for (int n = 0; n < runs; ++n) for (int help = 0; help < 2; ++help) {
            std::mt19937 d(100u + static_cast<unsigned>(n));
            auto shaky = [&](float a) { return (static_cast<float>(d() % 2001u) / 1000.f - 1.f) * a; };
            World w;
            float high = air + 10.f;
            w.gap = [high](float) { return std::pair { -high * 0.5f, high * 0.5f }; };
            Map m;
            float x = 0.f, y = 0.f;
            bool held = false, finger = false, alive = true;
            int since = 9, at = 1000, next = 3, lastEdge = 0, t = 0;
            std::vector<int> wait;   // (made at)
            for (; t < 1440; ++t) {
                if (at >= 12) {
                    w.map(m, x, y, 144, 9);
                    at = 0;
                }
                if (t >= next) {   // the finger: the stroke that would bring it back to the middle, and a mistake
                    finger = !finger;
                    float want = 9.f - (finger ? 1.f : -1.f) * y / w.dx * 0.6f + shaky(shake);
                    if (help) want = 9.f - (finger ? 1.f : -1.f) * y / w.dx * 0.35f + shaky(shake);
                    next = t + std::max(3, static_cast<int>(std::lround(want)));
                    lastEdge = t;
                    ++clicks;
                    if (!help) {
                        held = finger;
                        since = 0;
                    }
                    else wait.push_back(t);
                }
                if (help && !wait.empty()) {
                    Map::Edge e[Map::EDGES];
                    int c = 0;
                    for (int q : wait) if (c < 3) e[c++] = { at, at + std::max(0, q + 14 - t) };
                    for (int f = lastEdge + 9; c < 4; f += 9) {
                        e[c] = { at + std::max(1, f - t), at + std::max(1, f - t) + 14 };
                        ++c;
                    }
                    auto a = std::chrono::steady_clock::now();
                    auto v = m.yours(at, y, held, since, e, c, WAIT_COST);
                    ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
                    ++asks;
                    if (v.go <= v.wait) {
                        waited += t - wait.front();
                        wait.erase(wait.begin());
                        held = !held;
                        since = 0;
                    }
                }
                ++since;
                ++at;
                x += w.dx;
                y += held ? w.dx : -w.dx;
                if (w.dead(x, y)) {
                    alive = false;
                    break;
                }
            }
            (help ? helped : raw) += alive;
            (help ? livedHelp : livedRaw) += t / 240.0;
        }
        std::printf("your clicks +-%.1ft, gap with %.0f units of air: raw %2d of %d live (%.1f s), helped %2d (%.1f s); a click waits %.1f ticks, one look %.3f ms\n", shake, air, raw, runs, livedRaw / runs, helped, livedHelp / runs,
            waited / clicks * 2, ms / asks);
        check(livedHelp >= livedRaw * 0.98, "helped clicks live longer");
    }    std::printf("%d ok, %d failed\n", g_ok, g_bad);
    return g_bad != 0;
}
