#include "engine.hpp"


// Your clicks a second, and the route of clicks Full of the spam assist follows as a ball, a UFO or a spider (engine_follow.cpp)
namespace synca {

    namespace {

        struct EdgesScope {
            explicit EdgesScope(std::vector<int> const* edges) { buf.routeEdges = edges; }
            ~EdgesScope() { buf.routeEdges = nullptr; }
        };

        // one ghost run along the route from this tick on: the tick it lives to
        int routeReach(PlayLayer* layer, PlayerObject* p1, TapSearch const& s, int now) {
            std::vector<int> edges;
            edges.reserve(s.route.size());
            for (size_t i = s.fired; i < s.route.size(); ++i) edges.push_back(s.route[i] - now);
            int look = std::max(1, s.goal - now);
            EdgesScope scope(&edges);
            buf.skipPress = true;
            buf.orbClick = buf.assumeOrbs;
            SimEnd end = SimEnd::Ok;
            int lived = simulate(layer, p1, nullptr, false, 0, buf.appliedInput, look, -1, look, &end);
            buf.skipPress = false;
            return end == SimEnd::StopSearch ? now : now + lived;
        }

    }
    namespace {
        int g_presses[4] = { 0, 0, 0, 0 };
        int g_pressCount = 0;
    }

    void noteYourPress(int tick) {
        if (g_pressCount > 0 && tick - g_presses[g_pressCount - 1] > st(60)) {
            g_pressCount = 0;
        }
        if (g_pressCount == 4) {
            for (int i = 0; i < 3; ++i) g_presses[i] = g_presses[i + 1];
            g_pressCount = 3;
        }
        g_presses[g_pressCount++] = tick;
    }

    int yourLastPressGap() {
        if (g_pressCount < 2) {
            return -1;
        }
        return std::max(1, g_presses[g_pressCount - 1] - g_presses[g_pressCount - 2]);
    }

    int yourPressGap() {
        if (g_pressCount < 2) {
            return -1;
        }
        int span = g_presses[g_pressCount - 1] - g_presses[0];
        return std::max(1, span / (g_pressCount - 1));
    }

    int quickPresses(int slowest) {
        int n = std::min(g_pressCount, 1);
        for (int i = g_pressCount - 1; i > 0 && g_presses[i] - g_presses[i - 1] <= slowest; --i) ++n;
        return n;
    }

    void resetYourPresses() {
        g_pressCount = 0;
    }

    double yourCps() {

        if (g_pressCount < 4 || tickCount - g_presses[3] > st(60)) {
            return 0.0;
        }
        int span = std::max(1, g_presses[3] - g_presses[0]);
        return 3.0 * std::max(1, st(240)) / span;
    }

    // THE ROUTE SEARCH (v1.0.15, written new). The old one began from nothing every 0.1 s and took up to 10 ms at once, which you felt as a
    // stutter in every tight part. This one keeps the way it has, looks only for its next part, and stops after a small slice of time to go on
    // exactly there on the next tick.
    void TapSearch::begin(PlayLayer* layer, PlayerObject* p1, int now, std::vector<int> way, size_t fixedFlips, int goalTick, int gapTicks, int holdTicks) {
        *this = TapSearch {};
        on = true;
        goal = goalTick;
        gap = std::max(2, gapTicks);
        hold = std::max(2, holdTicks);
        fixed = fixedFlips;
        route = std::move(way);
        int reach = routeReach(layer, p1, *this, now);
        ++runs;
        best = route;
        bestReach = reach;
        if (reach >= through()) {
            on = false;
            survives = true;
            return;
        }
        // clicks behind the crash mean nothing any more
        while (route.size() > fixed && route.back() >= reach) route.pop_back();
        open(now, reach);
    }

    // a new step of the search: the clicks that could carry the way on from where it ends now
    void TapSearch::open(int now, int reach) {
        auto* layer = GameManager::get()->m_playLayer;
        bool p1Swing = layer && layer->m_player1 && layer->m_player1->m_isSwing;   // (its curves are long: the click that counts lies further back)
        Node n;
        n.reach = reach;
        bool held = buf.appliedInput != (((route.size() - fired) & 1) != 0);
        int last = route.size() > fired ? route.back() : now - gap;
        int earliest = last + gap + (held ? hold : 0);
        n.lo = std::max({ earliest, reach - st(p1Swing ? 80 : 48), now + 1 + (held ? hold : 0) });
        n.hi = reach - 1;
        n.held = held;
        n.step = n.hi - n.lo > 12 ? 2 : 1;
        n.at = n.lo;
        stack.push_back(std::move(n));
    }

    bool TapSearch::step(PlayLayer* layer, PlayerObject* p1, int now, double ms) {
        if (!on) return true;
        auto start = std::chrono::steady_clock::now();
        auto spent = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
        auto finish = [&](bool ok) {
            on = false;
            survives = ok;
            if (ok) {
                best = route;
                bestReach = goal;
            }
            return true;
        };
        bool any = false;
        while (true) {
            if (stack.empty()) {
                // nothing from here: the click before was the wrong one
                if (runs > 900 || ++drops > 5 || route.size() < std::max(fixed, fired) + 2 || route[route.size() - 2] <= now + st(6)) return finish(false);
                route.resize(route.size() - 2);
                int reach = routeReach(layer, p1, *this, now);
                ++runs;
                any = true;
                if (reach >= through()) return finish(true);
                open(now, reach);
                if (spent() >= ms) return false;
                continue;
            }
            Node& n = stack.back();
            if (!n.sorted) {
                if (n.at > n.hi && n.step == 2 && n.found.empty() && !n.odd) {
                    n.odd = true;   // (every second click found nothing: the ones between)
                    n.at = n.lo + 1;
                }
                if (n.at <= n.hi) {
                    if (any && (spent() >= ms || !ghostRunFits(spent(), goal - now, ms * 1.3))) return false;
                    int click = n.at;
                    n.at += n.step;
                    route.push_back(n.held ? click - hold : click);
                    route.push_back(n.held ? click : click + hold);
                    int r = routeReach(layer, p1, *this, now);
                    ++runs;
                    any = true;
                    if (r > bestReach) {
                        bestReach = r;
                        best = route;
                    }
                    route.resize(route.size() - 2);
                    if (r > n.reach) n.found.emplace_back(click, r);
                    continue;
                }
                n.sorted = true;
                int top = 0;
                for (auto const& f : n.found) top = std::max(top, f.second);
                std::vector<int> window;
                for (auto const& f : n.found) if (f.second == top) window.push_back(f.first);
                if (!window.empty()) {
                    std::sort(window.begin(), window.end());
                    int middle = window[window.size() / 2];
                    std::stable_sort(n.found.begin(), n.found.end(), [&](auto const& a, auto const& b) {
                        if (a.second != b.second) return a.second > b.second;
                        return std::abs(a.first - middle) < std::abs(b.first - middle);
                    });
                    // the tries of a step are really different ones: two clicks a tick apart end the same way
                    std::vector<std::pair<int, int>> picks;
                    for (auto const& c : n.found) {
                        if (picks.size() >= 4) break;
                        if (std::none_of(picks.begin(), picks.end(), [&](auto const& p) { return std::abs(p.first - c.first) < st(6); })) picks.push_back(c);
                    }
                    n.found = std::move(picks);                }
            }
            if (n.tries > 0) route.resize(route.size() - 2);   // (the last try led nowhere)
            if (n.tries >= static_cast<int>(n.found.size()) || runs > 900) {
                stack.pop_back();
                continue;
            }
            auto [click, reach] = n.found[static_cast<size_t>(n.tries++)];
            route.push_back(n.held ? click - hold : click);
            route.push_back(n.held ? click : click + hold);
            if (reach >= through()) return finish(true);
            if (stack.size() > 24) {
                route.resize(route.size() - 2);
                stack.pop_back();
                continue;
            }
            open(now, reach);
        }
    }

    int TapSearch::check(PlayLayer* layer, PlayerObject* p1, int now, std::vector<int> const& way, int goalTick) {
        TapSearch one;
        one.goal = goalTick;
        one.route = way;
        return routeReach(layer, p1, one, now);
    }

}
