#include "engine.hpp"

namespace synca {

    namespace {
        struct RouteEdgesScope {
            explicit RouteEdgesScope(std::vector<int> const* edges) { buf.routeEdges = edges; }
            ~RouteEdgesScope() { buf.routeEdges = nullptr; }
        };

        struct CachedRoute {
            std::vector<int> edges;
            bool held = false;
            int levelId = -1;
            bool tapStyle = false;
            int planTick = -1000000;
        };
        CachedRoute cached;
    }

    static int runRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int firstDelay, bool down,
        std::vector<int> const& edges, int horizon, std::vector<CCPoint>* record = nullptr) {
        RouteEdgesScope scope(&edges);
        struct RecordScope {
            explicit RecordScope(std::vector<CCPoint>* p) { buf.recordPath = p; }
            ~RecordScope() { buf.recordPath = nullptr; }
        } recordScope(record);
        bool idle = firstDelay < 0;
        buf.skipPress = idle;
        buf.orbClick = buf.assumeOrbs;
        SimEnd end;
        int start = idle ? 0 : firstDelay;
        int survived = simulate(layer, p1, p2, dual, start, down, horizon, -1, horizon, &end);
        buf.skipPress = false;
        if (end == SimEnd::StopSearch) {
            return 0;
        }
        return start + survived;
    }

    WaveRoute planWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int firstDelay, bool down,
        std::vector<int> seed, int horizon, double budgetMs) {
        auto started = std::chrono::steady_clock::now();
        auto outOfTime = [&] {
            return buf.pathAborted || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() > budgetMs ||
                (clickTimed && clickOverTime());
        };
        int start = firstDelay < 0 ? 0 : firstDelay;
        int goal = start + horizon;

        float speedF = std::max(1.f, std::abs(p1->m_playerSpeed) / 0.9f);
        int minGap = std::max({ 2, static_cast<int>(std::lround(st(3) / speedF)), humanMinGap() });
        int runs = 0;
        WaveRoute best;
        best.reach = -1;

        auto run = [&](std::vector<int> const& e, std::vector<CCPoint>* record = nullptr) {
            ++runs;
            return runRoute(layer, p1, p2, dual, firstDelay, down, e, horizon, record);
        };
        ensureHazards(layer);
        auto hitbox = p1->getObjectRect();
        float halfW = hitbox.size.width * 0.5f;
        float halfH = hitbox.size.height * 0.5f;

        float const ROOM_WANTED = 10.f * speedF;
        auto note = [&](std::vector<int> const& e, int reach) {
            if (reach > best.reach) {
                best.edges = e;
                best.reach = reach;
                best.survives = reach >= goal;
            }
        };

        std::function<bool(std::vector<int>&, int, int)> dfs = [&](std::vector<int>& e, int parentReach, int depth) -> bool {
            std::vector<CCPoint> path;
            int reach = run(e, &path);
            if (reach <= parentReach) {
                return false;
            }
            note(e, reach);
            if (reach >= goal) {
                return true;
            }
            if (depth > 48 || runs > 900 || outOfTime()) {
                return false;
            }
            int lo = e.empty() ? (firstDelay < 0 ? 0 : start + minGap) : e.back() + minGap;
            lo = std::max(lo, reach - st(64));
            int hi = reach;
            if (lo > hi) {
                return false;
            }
            int from = std::max(0, e.empty() ? start : e.back());
            int last = std::min(hi, static_cast<int>(path.size()) - 1);
            int flipAt = std::max(lo, hi - std::max(1, st(2)));
            float widest = 0.f;
            for (int i = from; i <= last; ++i) {
                float room = pointClearance(path[static_cast<size_t>(i)], halfW, halfH);
                widest = std::max(widest, room);
                if (i >= lo && room < std::min(ROOM_WANTED, widest * 0.5f) && room < widest - 1.f) {
                    flipAt = std::max(lo, i - 1);
                    break;
                }
            }
            flipAt = std::clamp(flipAt, lo, hi);
            int tried = 0;
            int branches = 0;
            for (int k = 0; tried < 24 && branches < 3; ++k) {
                int a = flipAt - k;
                int b = flipAt + k;
                bool any = false;
                for (int t : { a, b }) {
                    if ((k == 0 && t == b) || t < lo || t > hi) continue;
                    any = true;
                    if (outOfTime() || tried >= 24) break;
                    ++tried;
                    e.push_back(t);
                    int runsBefore = runs;
                    bool ok = dfs(e, reach, depth + 1);
                    if (ok) return true;
                    e.pop_back();
                    if (runs > runsBefore + 1) ++branches;
                }
                if (!any || outOfTime()) break;
            }
            return false;
        };

        std::vector<int> e;
        int lastKept = firstDelay < 0 ? -minGap : start;
        for (int t : seed) {
            if (t >= lastKept + minGap && t < goal) {
                e.push_back(t);
                lastKept = t;
            }
        }
        int reach = run(e);
        note(e, reach);
        if (reach >= goal) {
            best.runs = runs;
            return best;
        }

        while (!e.empty() && e.back() >= reach - minGap) e.pop_back();
        for (int pops = 0; pops < 4 && !outOfTime(); ++pops) {
            if (dfs(e, -1, 0)) {
                break;
            }
            if (e.empty()) {
                break;
            }
            e.pop_back();
        }
        best.runs = runs;
        return best;
    }

    WaveRoute planTapRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> seed, int horizon,
        int hold, double budgetMs, int fixedPairs, int slack) {
        auto started = std::chrono::steady_clock::now();
        auto outOfTime = [&] {
            return buf.pathAborted || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() > budgetMs;
        };
        int goal = horizon;
        int through = std::max(1, horizon - std::max(0, slack));
        size_t keep = static_cast<size_t>(std::max(0, fixedPairs)) * 2;
        hold = std::max(1, hold);
        int minGap = std::max({ 2, st(3), humanMinGap() });
        int runs = 0;
        WaveRoute best;
        best.reach = -1;
        best.tapStyle = true;
        auto run = [&](std::vector<int> const& e) {
            ++runs;
            return runRoute(layer, p1, p2, dual, -1, false, e, horizon);
        };
        auto note = [&](std::vector<int> const& e, int reach) {
            if (reach > best.reach) {
                best.edges = e;
                best.reach = reach;
                best.survives = reach >= through;
            }
        };
        auto tryPress = [&](std::vector<int>& e, int t) {
            e.push_back(t);
            e.push_back(t + hold);
            int r = run(e);
            e.pop_back();
            e.pop_back();
            return r;
        };

        std::function<bool(std::vector<int>&, int, int)> dfs = [&](std::vector<int>& e, int reach, int depth) -> bool {
            note(e, reach);
            if (reach >= through) {
                return true;
            }
            if (depth > 40 || runs > 700 || outOfTime()) {
                return false;
            }
            int lo = e.empty() ? 0 : e.back() + minGap;
            lo = std::max(lo, reach - st(96));
            if (e.size() < keep) return false;
            int hi = reach;
            if (lo > hi) {
                return false;
            }
            int step = (hi - lo > st(32) && std::abs(p1->m_playerSpeed) < 1.0f) ? std::max(1, st(3)) : 1;
            std::vector<std::pair<int, int>> found;
            std::vector<char> seen(static_cast<size_t>(hi - lo + 1), 0);
            auto test = [&](int t) {
                if (t < lo || t > hi || seen[static_cast<size_t>(t - lo)]) return;
                seen[static_cast<size_t>(t - lo)] = 1;
                int r = tryPress(e, t);
                if (r > reach) found.emplace_back(t, r);
            };
            for (int t = lo; t <= hi && !outOfTime(); t += step) test(t);
            if (found.empty()) {
                return false;
            }
            if (step > 1) {
                int top = 0;
                for (auto const& f : found) top = std::max(top, f.second);
                std::vector<int> around;
                for (auto const& f : found) {
                    if (f.second == top) around.push_back(f.first);
                }
                for (int t : around) {
                    for (int k = 1; k < step && !outOfTime(); ++k) {
                        test(t - k);
                        test(t + k);
                    }
                }
            }
            int top = 0;
            for (auto const& f : found) top = std::max(top, f.second);
            std::vector<int> window;
            for (auto const& f : found) {
                if (f.second == top) window.push_back(f.first);
            }
            std::sort(window.begin(), window.end());
            int middle = window[window.size() / 2];
            std::stable_sort(found.begin(), found.end(), [&](auto const& a, auto const& b) {
                if (a.second != b.second) return a.second > b.second;
                return std::abs(a.first - middle) < std::abs(b.first - middle);
            });
            int tries = 0;
            for (auto const& [t, r] : found) {
                if (++tries > 3 || outOfTime()) break;
                e.push_back(t);
                e.push_back(t + hold);
                if (dfs(e, r, depth + 1)) {
                    return true;
                }
                e.pop_back();
                e.pop_back();
            }
            return false;
        };

        std::vector<int> e;
        for (size_t i = 0; i + 1 < seed.size(); i += 2) {
            if (seed[i] < 0 || seed[i] >= goal) break;
            if (!e.empty() && seed[i] < e.back() + minGap) break;
            e.push_back(seed[i]);
            e.push_back(seed[i + 1]);
        }
        int reach = run(e);
        note(e, reach);
        if (reach < through) {

            while (e.size() >= keep + 2 && e[e.size() - 2] >= reach - minGap) {
                e.pop_back();
                e.pop_back();
            }
            for (int pops = 0; pops < 3 && !outOfTime(); ++pops) {
                if (dfs(e, run(e), 0)) break;
                if (e.size() < keep + 2) break;
                e.pop_back();
                e.pop_back();
            }
        }
        best.runs = runs;
        return best;
    }

    WaveRoute liveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, double budgetMs) {
        bool flip = p1->m_isDart || p1->m_isShip || (p2 && (p2->m_isDart || p2->m_isShip));
        if (flip) {
            if (cached.tapStyle) cached = {};
            auto route = liveWaveRoute(layer, p1, p2, dual, horizon, budgetMs);
            cached.tapStyle = false;
            return route;
        }
        if (buf.appliedInput) {
            WaveRoute none;
            none.reach = -1;
            return none;
        }
        int levelId = layer && layer->m_level ? layer->m_level->m_levelID.value() : -1;
        std::vector<int> seed;
        if (cached.tapStyle && cached.levelId == levelId && !cached.held) {
            bool midPress = false;
            for (int abs : cached.edges) {
                int rel = abs - tickCount;
                if (rel < 0) {
                    midPress = !midPress;
                    continue;
                }
                seed.push_back(rel);
            }
            if (midPress && !seed.empty()) {
                seed.erase(seed.begin());
            }
        }
        bool robot = p1->m_isRobot || (p2 && p2->m_isRobot);
        int hold = robot ? robotHold.pick(st(20), 50) : std::clamp(tapHold.pick(st(6), 50), st(2), st(12));
        auto route = planTapRoute(layer, p1, p2, dual, seed, horizon, hold, budgetMs, 0, st(60));
        cached.levelId = levelId;
        cached.held = false;
        cached.tapStyle = true;
        cached.planTick = tickCount;
        cached.edges.clear();
        for (int t : route.edges) cached.edges.push_back(t + tickCount);
        return route;
    }

    WaveRoute liveWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, double budgetMs) {
        int levelId = layer && layer->m_level ? layer->m_level->m_levelID.value() : -1;
        bool held = buf.appliedInput;
        std::vector<int> seed;
        if (cached.levelId == levelId && !cached.edges.empty()) {
            bool expected = cached.held;
            for (int abs : cached.edges) {
                int rel = abs - tickCount;
                if (rel < 0) {
                    expected = !expected;
                    continue;
                }
                seed.push_back(rel);
            }
            if (expected != held) {
                seed.clear();
            }
        }
        auto route = planWaveRoute(layer, p1, p2, dual, -1, held, seed, horizon, budgetMs);
        cached.levelId = levelId;
        cached.held = held;
        cached.edges.clear();
        for (int t : route.edges) cached.edges.push_back(t + tickCount);
        return route;
    }

    void forgetWaveRoute() {
        cached = {};
    }

    std::vector<CCPoint> recordWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, WaveRoute const& route,
        int horizon, int* hitAt, std::vector<CCPoint>* second) {
        RouteEdgesScope scope(&route.edges);
        buf.skipPress = true;
        buf.recordPath2 = second;
        auto path = recordRun(layer, p1, p2, dual, 0, buf.appliedInput, horizon, -1, nullptr, true, hitAt);
        buf.recordPath2 = nullptr;
        buf.skipPress = false;
        return path;
    }

    int routeEdgeDelay(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay,
        std::vector<int>* routeOut, bool preferRoute) {

        std::vector<int> later;
        bool expected = cached.held;
        for (int abs : cached.edges) {
            int rel = abs - tickCount;
            if (rel < 0) {
                expected = !expected;
                continue;
            }
            later.push_back(rel);
        }
        if (cached.tapStyle) later.clear();
        int routeFlip = -1;
        if (!later.empty() && expected != down) {
            routeFlip = later.front();
            later.erase(later.begin());
        }

        if (preferRoute && routeFlip > 0 && routeFlip <= maxDelay && !clickOverTime()) {
            auto route = planWaveRoute(layer, p1, p2, dual, routeFlip, down, later, horizon, std::max(0.3, (buf.budgetMs - clickMs()) * 0.3));
            if (route.survives) {
                if (routeOut) *routeOut = route.edges;
                return routeFlip;
            }
        }
        for (int d = 0; d <= maxDelay; ++d) {
            if (clickOverTime()) {
                break;
            }
            double left = buf.budgetMs - clickMs();
            if (left <= 0.0) {
                break;
            }
            double slice = std::max(0.3, left / static_cast<double>(maxDelay - d + 1) * 2.0);
            auto route = planWaveRoute(layer, p1, p2, dual, d, down, later, horizon, slice);
            if (route.reach <= d) {
                break;
            }
            if (route.survives) {
                if (routeOut) *routeOut = route.edges;
                return d;
            }
        }
        return -1;
    }

    void backgroundRoute(PlayLayer* layer, PlayerObject* p1) {
        if (buf.showPath || buf.perfMode || !buf.ghost1 || buf.simulating || !p1 || p1->m_isDead ||
            layer->m_isPlatformer || !buf.queue.empty()) {
            return;
        }
        bool twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
        bool dual = !twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;
        auto* p2 = dual ? layer->m_player2 : nullptr;
        bool waveSpam = studio.spamControl && studio.altOn && p1->m_isDart && !p2;
        if (!waveSpam) {
            if (!studio.routeAssist || buf.appliedInput) {
                return;
            }
            if (isFlying(p1) || p1->m_isShip || (p2 && (isFlying(p2) || p2->m_isShip))) {
                return;
            }
        }
        static auto last = std::chrono::steady_clock::time_point {};
        static double lastMs = 0.0;
        auto now = std::chrono::steady_clock::now();
        double every = std::max(60.0, lastMs * 12.0) / perfGuardScale();
        if (last.time_since_epoch().count() != 0 && std::chrono::duration<double, std::milli>(now - last).count() < every) {
            return;
        }
        int horizon = waveSpam ? std::min(fullWaveHorizon(p1->m_vehicleSize < 1.f, true), st(std::max(40, studio.altWaveLook * 4))) : st(ROUTE_LOOK);
        // v1.86.0: the background route has its own deadline too, so a dense level cannot hold a frame
        double routeBudget = (waveSpam && std::abs(p1->m_playerSpeed) > 1.0f) ? 4.0 : 2.5;
        PathTimeScope routeScope(routeBudget);
        liveRoute(layer, p1, p2, dual, horizon, routeBudget);
        last = std::chrono::steady_clock::now();
        lastMs = std::chrono::duration<double, std::milli>(last - now).count();
    }

    int routeGuidedPress(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int maxDelay, int hold, std::string* why) {
        if (!studio.routeAssist || !cached.tapStyle || cached.edges.empty() || cached.planTick < tickCount - st(48) ||
            buf.appliedInput) {
            return -1;
        }
        int levelId = layer && layer->m_level ? layer->m_level->m_levelID.value() : -1;
        if (cached.levelId != levelId) {
            return -1;
        }
        std::vector<int> rel;
        for (int abs : cached.edges) rel.push_back(abs - tickCount);
        size_t i = 0;
        while (i + 1 < rel.size() && rel[i + 1] < 0) i += 2;
        if (i + 1 >= rel.size()) {
            return -1;
        }
        int planned = std::max(0, rel[i]);
        std::vector<int> later(rel.begin() + static_cast<long>(i) + 2, rel.end());
        hold = std::max(1, hold);
        int look = st(ROUTE_LOOK - 120);
        auto with = [&](int k) {
            std::vector<int> e { k, k + hold };
            for (size_t j = 0; j + 1 < later.size(); j += 2) {
                if (later[j] > e.back() + 1) {
                    e.push_back(later[j]);
                    e.push_back(later[j + 1]);
                }
            }
            return e;
        };

        auto now = with(0);
        if (runRoute(layer, p1, p2, dual, -1, false, now, look) >= look) {
            if (why) *why = fmt::format("the planned route continues {}t past it", look);
            return 0;
        }
        double left = std::max(0.5, (buf.budgetMs - clickMs()) * 0.4);
        auto repaired = planTapRoute(layer, p1, p2, dual, now, look, hold, left, 1, 0);
        if (repaired.survives) {
            if (why) *why = fmt::format("a route through the next {}t still exists ({} more presses)", look, repaired.edges.size() / 2 - 1);
            return 0;
        }
        if (clickOverTime()) {
            return -1;
        }

        auto works = [&](int k) { return !clickOverTime() && runRoute(layer, p1, p2, dual, -1, false, with(k), look) >= look; };
        int step = std::max(1, st(4));
        int found = -1;
        int lastBad = 0;
        int tried = 0;
        for (int k = step; k <= maxDelay && !clickOverTime(); k += step) {
            ++tried;
            if (works(k)) { found = k; break; }
            lastBad = k;
        }
        if (found < 0 && planned > 0 && planned <= maxDelay && planned % step != 0 && works(planned)) {
            found = planned;
        }
        if (found < 0 && maxDelay % step != 0 && works(maxDelay)) {
            found = maxDelay;
        }
        if (found < 0) {
            return -1;
        }
        int first = found;
        for (int j = lastBad + 1; j < found && !clickOverTime(); ++j) {
            if (works(j)) { first = j; break; }
        }
        int end = first;
        for (int j = first + 1; j <= std::min(maxDelay, first + st(8)) && !clickOverTime(); ++j) {
            if (!works(j)) break;
            end = j;
        }
        int pick = first + std::min((end - first) / 2, st(4));
        if (why) {
            *why = fmt::format("pressing now leaves no way through the next {}t; +{}t does (works from +{}t to +{}t, {} delays tried)",
                look, pick, first, end, tried);
        }
        return pick;
    }

}
