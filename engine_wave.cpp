#include "engine.hpp"

#include <functional>
#include <map>

namespace synca {

    namespace {

        struct EdgesScope {
            explicit EdgesScope(std::vector<int> const* edges) { buf.routeEdges = edges; }
            ~EdgesScope() { buf.routeEdges = nullptr; }
        };

        struct WaveSim {
            PlayLayer* layer = nullptr;
            PlayerObject* p1 = nullptr;
            PlayerObject* p2 = nullptr;
            bool dual = false;
            std::vector<int> base;
            int goal = 0;
            int runs = 0;
            bool timedOut = false;
            double budgetMs = 3.0;
            std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            std::map<std::vector<int>, int> memo;
            std::map<std::vector<int>, bool> portals;

            bool outOfTime() {
                if (!timedOut && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() > budgetMs) {
                    timedOut = true;
                }
                return timedOut;
            }

            void rebase(std::vector<int> edges, int newGoal) {
                base = std::move(edges);
                goal = newGoal;
                memo.clear();
                portals.clear();
            }

            int reach(std::vector<int> const& extra) {
                auto found = memo.find(extra);
                if (found != memo.end()) {
                    return found->second;
                }
                std::vector<int> edges = base;
                edges.insert(edges.end(), extra.begin(), extra.end());
                ++runs;
                EdgesScope scope(&edges);
                buf.skipPress = true;
                buf.orbClick = buf.assumeOrbs;
                SimEnd end = SimEnd::Ok;
                int survived = simulate(layer, p1, p2, dual, 0, buf.appliedInput, goal, -1, goal, &end);
                buf.skipPress = false;
                int r = end == SimEnd::StopSearch ? 0 : survived;
                memo[extra] = r;
                portals[extra] = buf.ghostHitPortal || buf.ghostSwitched;
                return r;
            }

            std::vector<CCPoint> trace(std::vector<int> const& extra, int horizon, int* hit) {
                std::vector<int> edges = base;
                edges.insert(edges.end(), extra.begin(), extra.end());
                std::vector<CCPoint> path;
                *hit = -1;
                EdgesScope scope(&edges);
                buf.skipPress = true;
                buf.orbClick = buf.assumeOrbs;
                buf.recordPath = &path;
                buf.recordThroughHits = true;
                buf.recordPathCollision = hit;
                SimEnd end = SimEnd::Ok;
                simulate(layer, p1, p2, dual, 0, buf.appliedInput, horizon, -1, horizon, &end);
                buf.recordPath = nullptr;
                buf.recordThroughHits = false;
                buf.recordPathCollision = nullptr;
                buf.skipPress = false;
                if (*hit >= 0 && *hit + 1 < static_cast<int>(path.size())) {
                    path.resize(static_cast<size_t>(*hit) + 1);
                }
                return path;
            }
        };

        struct Node {
            std::vector<int> flips;
            int reach = 0;
        };

        struct BeamResult {
            bool survives = false;
            std::vector<int> flips;
            int reach = 0;
            int tolerance = -1;
            int rejected = 0;
            std::vector<WavePlanAlt> alts;
        };

        float gapSpread(std::vector<int> const& flips, int lastEdge) {
            if (flips.size() < 2) {
                return 0.f;
            }
            std::vector<float> gaps;
            int previous = lastEdge;
            for (int t : flips) {
                gaps.push_back(static_cast<float>(t - previous));
                previous = t;
            }
            float mean = 0.f;
            for (float g : gaps) mean += g;
            mean /= static_cast<float>(gaps.size());
            float spread = 0.f;
            for (float g : gaps) spread += (g - mean) * (g - mean);
            return spread / static_cast<float>(gaps.size());
        }

        BeamResult beamSearch(WaveSim& sim, int lastEdge, int depth, int width, int minGap, bool keepAlts) {
            BeamResult out;
            int r0 = sim.reach({});
            out.reach = r0;
            if (r0 >= sim.goal) {
                out.survives = true;
                return out;
            }
            static constexpr int OFFSETS[] = { 1, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 28 };
            std::vector<Node> beam;
            beam.push_back({ {}, r0 });
            std::vector<Node> survivors;
            for (int level = 0; level < depth && !sim.outOfTime(); ++level) {
                std::vector<Node> next;
                for (auto const& node : beam) {
                    int last = node.flips.empty() ? lastEdge : node.flips.back();
                    int lo = last + minGap;
                    int hi = node.reach - 1;
                    if (lo > hi) {
                        ++out.rejected;
                        continue;
                    }

                    std::vector<int> ticks;
                    for (int offset : OFFSETS) {
                        int t = node.reach - offset;
                        if (t >= lo && t <= hi && std::find(ticks.begin(), ticks.end(), t) == ticks.end()) {
                            ticks.push_back(t);
                        }
                    }
                    if (ticks.size() > 7) {
                        ticks.resize(7);
                    }
                    if (std::find(ticks.begin(), ticks.end(), lo) == ticks.end()) {
                        ticks.push_back(lo);
                    }
                    for (int t : ticks) {
                        if (sim.outOfTime()) {
                            break;
                        }
                        Node child { node.flips, 0 };
                        child.flips.push_back(t);
                        child.reach = sim.reach(child.flips);
                        bool survived = child.reach >= sim.goal;
                        if (survived) {
                            survivors.push_back(child);
                        }
                        else if (child.reach > node.reach) {
                            next.push_back(child);
                        }
                        else {
                            ++out.rejected;
                        }
                        if (keepAlts && out.alts.size() < 7) {
                            out.alts.push_back({ child.flips, child.reach, survived });
                        }
                    }
                }
                if (!survivors.empty()) {
                    break;
                }
                std::stable_sort(next.begin(), next.end(), [](Node const& a, Node const& b) {
                    if (a.reach != b.reach) return a.reach > b.reach;
                    return a.flips.size() < b.flips.size();
                });
                if (!next.empty() && next.front().reach > out.reach) {
                    out.reach = next.front().reach;
                    out.flips = next.front().flips;
                }
                beam.clear();
                std::map<int, int> perBucket;
                for (auto const& node : next) {
                    int bucket = node.flips.back() / 3;
                    if (perBucket[bucket] >= 2) {
                        continue;
                    }
                    ++perBucket[bucket];
                    beam.push_back(node);
                    if (static_cast<int>(beam.size()) >= width) {
                        break;
                    }
                }
                if (beam.empty()) {
                    break;
                }
            }
            if (survivors.empty()) {
                return out;
            }

            std::stable_sort(survivors.begin(), survivors.end(), [](Node const& a, Node const& b) { return a.flips.size() < b.flips.size(); });
            if (survivors.size() > 3) {
                survivors.resize(3);
            }
            auto toleranceOf = [&](std::vector<int> const& flips) {
                int tolerance = 0;
                for (int k = 1; k <= 2; ++k) {
                    bool ok = true;
                    for (size_t i = 0; i < flips.size() && ok; ++i) {
                        for (int sign : { -1, 1 }) {
                            auto shifted = flips;
                            shifted[i] += sign * k;
                            bool ordered = (i == 0 ? shifted[i] > lastEdge : shifted[i] > shifted[i - 1]) &&
                                (i + 1 == shifted.size() || shifted[i] < shifted[i + 1]);
                            if (!ordered) {
                                continue;
                            }
                            if (sim.outOfTime()) {
                                return tolerance;
                            }
                            if (sim.reach(shifted) < sim.goal) {
                                ok = false;
                                break;
                            }
                        }
                    }
                    if (!ok) {
                        break;
                    }
                    tolerance = k;
                }
                return tolerance;
            };
            int bestTolerance = -1;
            float bestSpread = 0.f;
            for (auto const& node : survivors) {
                int tolerance = toleranceOf(node.flips);
                float spread = gapSpread(node.flips, lastEdge);
                if (tolerance > bestTolerance || (tolerance == bestTolerance && spread < bestSpread)) {
                    bestTolerance = tolerance;
                    bestSpread = spread;
                    out.flips = node.flips;
                    out.reach = node.reach;
                }
            }
            out.survives = true;
            out.tolerance = bestTolerance;
            return out;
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

    namespace {
        int g_spamUntil = -1000000;
        int g_spamTrigger = 8;
        int g_steadyPct = 65;
        int g_spamTriggerTick = -1000000;

        // CONSISTENCY SPAM: four presses whose three gaps are all within a third of each other. A rhythm that even is not a
        // person reacting to the level, it is a spam, so it counts from a lower speed than an uneven one (see alt-steady-pct).
        bool steadyRhythm() {
            if (g_pressCount < 4) return false;
            int a = g_presses[1] - g_presses[0];
            int b = g_presses[2] - g_presses[1];
            int c = g_presses[3] - g_presses[2];
            int lo = std::min({ a, b, c });
            int hi = std::max({ a, b, c });
            return lo > 0 && hi * 100 <= lo * 135;
        }

        void refreshSpamSettings() {
            if (tickCount - g_spamTriggerTick > st(120) || tickCount < g_spamTriggerTick) {
                g_spamTrigger = std::clamp(static_cast<int>(Mod::get()->getSettingValue<int64_t>("alt-spam-cps")), 1, 40);
                g_steadyPct = std::clamp(static_cast<int>(Mod::get()->getSettingValue<int64_t>("alt-steady-pct")), 30, 100);
                // a thumb on a screen taps slower than a keyboard: the phone takes over at about two thirds of the PC speed
                if (IS_PHONE) g_spamTrigger = std::max(3, static_cast<int>(std::lround(g_spamTrigger * 0.65)));
                g_spamTriggerTick = tickCount;
            }
        }
    }

    bool spamNow() {
        refreshSpamSettings();
        double cps = yourCps();
        if (cps > 0.0 && g_pressCount >= 4) {
            int sinceLast = std::max(1, tickCount - g_presses[3]);
            int usualGap = std::max(1, (g_presses[3] - g_presses[0]) / 3);
            if (sinceLast > usualGap) {
                cps = std::min(cps, static_cast<double>(std::max(1, st(240))) / sinceLast);
            }
        }
        double trigger = static_cast<double>(g_spamTrigger);
        double steadyTrigger = trigger * g_steadyPct / 100.0;
        bool steady = g_steadyPct < 100 && steadyRhythm();
        if (cps >= trigger || (steady && cps >= steadyTrigger) || (tickCount < g_spamUntil && cps >= trigger * 0.6)) {
            g_spamUntil = tickCount + st(36);
        }
        else if (cps < trigger * 0.6) {
            g_spamUntil = -1000000;
        }
        return tickCount < g_spamUntil;
    }

    bool yourRhythmSteady() {
        return steadyRhythm();
    }

    bool strictSpamBlocks(PlayLayer* layer, PlayerObject* p1, std::string* why) {
        auto* mod = Mod::get();
        if (!layer || !p1 || !p1->m_isDart || !buf.ghost1 || !mod->getSettingValue<bool>("rhythm-strict")) {
            return false;
        }
        double band = static_cast<double>(std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-band")), 0, RHYTHM_CPS_HIGH - 1));
        if (band < RHYTHM_CPS_LOW) band = RHYTHM_CPS_LOW;   // 0 = follow my CPS: the lowest legit rate counts
        // the assist never plays above the CPS cap, so a corridor is never "strict" about a rate above it
        band = std::min(band, static_cast<double>(std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-cps-cap")), 8, RHYTHM_CPS_HIGH)));
        double bandNeed = band * 0.8;
        double own = yourCps();
        if (IS_PHONE) own *= 1.8;
        if (own >= bandNeed) {
            return false;
        }
        // a very steady slow spam (the consistency part of Grief) is not a fast-spam corridor: it keeps its help
        if (steadyRhythm() && own >= 5.0 && own < 10.0) {
            return false;
        }
        int tight = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-strict-room")), 6, 80);
        AlternatePredictionScope plain(-1, -1, -1);
        int probe = st(40);
        SimEnd holdEnd = SimEnd::Ok;
        SimEnd idleEnd = SimEnd::Ok;
        int holdLife = simulateOrbs(layer, p1, nullptr, false, 0, true, probe, -1, probe, &holdEnd);
        int idleLife = simulateOrbs(layer, p1, nullptr, false, 0, false, probe, -1, probe, &idleEnd);
        if (holdEnd == SimEnd::StopSearch || idleEnd == SimEnd::StopSearch || holdLife >= probe || idleLife >= probe) {
            return false;   // open space (or not predictable): not a tight corridor
        }
        int room = holdLife + idleLife;
        if (room > st(tight)) {
            return false;
        }
        // The ghost dying at once both held and released is a glitch of the ghost (a slope, a crush), not a corridor
        // that tight: it is no reason to take the help away.
        if (room < st(3)) {
            return false;
        }
        // A corridor of `room` ticks can be crossed in `room` ticks, so a press every 2 * room ticks is the least that
        // survives it: 120 / room clicks a second. Only a corridor that needs more than the player gives is strict;
        // a wide one (44t needs under 3 cps) never blocks a 11 cps spam.
        double roomNeed = 1.15 * (static_cast<double>(std::max(1, st(240))) / 2.0) / std::max(1, room);
        double need = std::min(bandNeed, roomNeed);
        if (own >= need) {
            return false;
        }
        if (why) {
            *why = fmt::format("strict spam: this corridor is tight ({}t of room, it needs {:.1f} cps) and your clicks are {:.1f} cps (band {}-{}), the input stays yours", room, need, own, static_cast<int>(band), static_cast<int>(band) + 1);
        }
        return true;
    }

    std::string spamStatus() {
        refreshSpamSettings();
        double steadyTrigger = static_cast<double>(g_spamTrigger) * g_steadyPct / 100.0;
        return fmt::format("{:.1f} cps over your last 4 presses, {} rhythm; it takes over at {} cps, or at {:.1f} cps when the rhythm is steady",
            yourCps(), steadyRhythm() ? "a steady" : "an uneven", g_spamTrigger, steadyTrigger);
    }

    void resetSpamNow() {
        g_spamUntil = -1000000;
        g_pressCount = 0;
    }

    double yourCps() {

        if (g_pressCount < 4 || tickCount - g_presses[3] > st(60)) {
            return 0.0;
        }
        int span = std::max(1, g_presses[3] - g_presses[0]);
        return 3.0 * std::max(1, st(240)) / span;
    }

    int waveLook(PlayLayer* layer, PlayerObject* p1) {

        int minLook = std::clamp(studio.altWaveLook, 4, 64);
        int maxLook = std::clamp(studio.altLookMax, minLook, 96);
        if (!studio.altPlanner || !studio.altLookAdaptive || maxLook <= minLook || !layer || !p1) {
            return st(minLook);
        }
        ensureHazards(layer);
        auto pos = p1->getPosition();
        float speedF = std::max(0.5f, std::abs(p1->m_playerSpeed) / 0.9f);
        float ahead = 1.3f * speedF * static_cast<float>(maxLook) * 2.f;
        int nearby = 0;
        auto count = [&](std::vector<CCRect> const& rects) {
            auto it = std::lower_bound(rects.begin(), rects.end(), pos.x - 30.f, [](CCRect const& r, float x) { return r.getMidX() < x; });
            for (; it != rects.end() && it->getMidX() < pos.x + ahead; ++it) {
                if (std::abs(it->getMidY() - pos.y) < 70.f) ++nearby;
            }
        };
        count(hazardRects);
        count(solidRects);
        float complexity = std::clamp(static_cast<float>(nearby) / 14.f, 0.f, 1.f);
        return st(minLook + static_cast<int>(std::lround(static_cast<float>(maxLook - minLook) * complexity)));
    }

    WaveVerdict judgeWaveEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, std::vector<int> const& pending,
        int defaultFire, double budgetMs, bool wantAlts, int userGap) {
        AlternatePredictionScope plain(-1, -1, -1);
        (void)down;
        WaveVerdict v;
        bool explain = buf.explain;
        bool planner = studio.altPlanner;
        int look = planner ? waveLook(layer, p1) : st(std::clamp(studio.altWaveLook, 4, 64));
        int imminent = std::min(look, st(studio.altImminent));
        int maxWait = st(studio.altMaxTicks);
        if (buf.lowLatency) {
            maxWait = std::min(maxWait, st(4));
        }
        int gain = st(studio.altWaveMinGain);
        auto* settings = Mod::get();
        if (settings->getSettingValue<bool>("cps-profile") && yourCps() >= static_cast<double>(settings->getSettingValue<int64_t>("cps-trigger"))) {
            look = st(std::clamp(static_cast<int>(settings->getSettingValue<int64_t>("cps-look")), 4, 64));
            maxWait = st(std::clamp(static_cast<int>(settings->getSettingValue<int64_t>("cps-max-delay")), 1, 64));
            imminent = std::min(look, imminent);
        }
        // An edge that waits longer than the gap between your own edges does not just move: the next edges pile up behind it and the whole
        // spam shifts (waits of 9 - 13 ticks while spamming every 8 were the "goes too far up" in the logs). So a wait never goes much past
        // one gap of your own spam.
        if (userGap > 0) {
            maxWait = std::min(maxWait, std::max(st(4), userGap));
        }
        // YOUR OWN RHYTHM decides what is imminent. Your next edge arrives about one gap of yours from now, so a crash that comes BEFORE
        // it cannot be saved by it: "dies in 11t, not imminent (acts within 10t)" passed every click of a spam with 15 ticks between its
        // edges (8 clicks a second), and then the next edge came at tick 15, after the crash.
        if (userGap > 0 && userGap <= st(40)) {
            imminent = std::max(imminent, std::min(look, userGap + st(2)));
        }
        float speedF = std::max(1.f, std::abs(p1->m_playerSpeed) / 0.9f);
        int minGap = std::max({ 2, static_cast<int>(std::lround(st(3) / speedF)), humanMinGap() });
        int depth = std::clamp(studio.altEdges, 1, 6);
        int width = std::clamp(studio.altBeam, 1, 8);
        int after = pending.empty() ? -1 : pending.back();
        v.look = look;
        v.fire = defaultFire;

        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.budgetMs = budgetMs;
        auto basePlus = [&](int f) {
            auto edges = pending;
            edges.push_back(f);
            return edges;
        };
        auto lifeAt = [&](int f, bool* diedBefore) {
            sim.rebase(basePlus(f), f + look);
            int r = sim.reach({});
            if (diedBefore) *diedBefore = r < f;
            return std::max(0, r - f);
        };
        auto attach = [&](int f) {
            if (!planner) {
                return;
            }
            sim.rebase(basePlus(f), f + look);
            auto beam = beamSearch(sim, f, depth, width, minGap, wantAlts);
            v.plan = beam.flips;
            v.planSurvives = beam.survives;
            v.tolerance = beam.tolerance;
            v.alts = beam.alts;
        };
        auto finish = [&]() {
            v.runs = sim.runs;
            v.timedOut = sim.timedOut;
            return v;
        };

        bool before = false;
        int life0 = lifeAt(defaultFire, &before);
        if (buf.ghostHitPortal) {
            v.portal = true;
            if (explain) v.why = "a portal ahead is not simulated: left alone";
            return finish();
        }
        v.lifeNow = life0;
        v.lifeAfter = life0;
        if (!before && life0 >= look) {
            if (explain) v.why = fmt::format("survives the {}t look", look);
            if (wantAlts) attach(defaultFire);
            return finish();
        }
        if (!before && life0 > imminent) {
            if (explain) v.why = fmt::format("dies in {}t, not imminent (acts within {}t) [look {}t]", life0, imminent, look);
            if (wantAlts) attach(defaultFire);
            return finish();
        }

        std::string plannerNote;
        // the usual timing may still have a route (your next edge can turn it): then nothing needs to wait
        if (planner && !before && !sim.outOfTime()) {
            sim.rebase(basePlus(defaultFire), defaultFire + look);
            auto usual = beamSearch(sim, defaultFire, depth, width, minGap, wantAlts);
            if (usual.survives && usual.tolerance >= 1) {
                v.plan = usual.flips;
                v.planSurvives = true;
                v.tolerance = usual.tolerance;
                v.alts = usual.alts;
                v.planned = true;
                if (explain) v.why = fmt::format("dies in {}t but a route exists ({} flips, tolerance {}t) [look {}t]", life0, usual.flips.size(), usual.tolerance, look);
                return finish();
            }
            if (explain) plannerNote = fmt::format("usual timing: best {}t of {}t", std::max(0, usual.reach - defaultFire), look);
        }

        // Candidate timings, the smallest wait first. Behind waiting edges the earliest timing is right after them (that is also tried when
        // the usual one, which keeps your rhythm, is too late: before, such an edge was given up on with "dies before it could even fire").
        std::vector<int> cands;
        int firstCand = std::max(1, after + 1);
        int lastCand = (pending.empty() ? 0 : defaultFire) + maxWait;
        for (int f = firstCand; f <= lastCand; ++f) {
            if (f != defaultFire) cands.push_back(f);
        }

        int firstPlain = -1;
        int firstPlainLife = 0;
        int limitF = INT_MAX;
        int bestPartial = 0;
        int bestAbsolute = before ? 0 : defaultFire + life0;
        int bestPartialLife = life0;
        for (int f : cands) {
            if (sim.outOfTime()) {
                break;
            }
            bool died = false;
            int life = lifeAt(f, &died);
            if (died) {
                limitF = f;
                break;
            }
            if (life >= look) {
                firstPlain = f;
                firstPlainLife = life;
                break;
            }
            if (f + life >= bestAbsolute + gain) {
                bestPartial = f;
                bestAbsolute = f + life;
                bestPartialLife = life;
            }
        }

        int weakFire = -1;
        BeamResult weak;
        if (planner && !sim.outOfTime()) {
            int beams = 0;
            for (int f : cands) {
                if ((firstPlain >= 0 && f >= firstPlain) || f >= limitF || beams >= 8 || sim.outOfTime()) {
                    break;
                }
                sim.rebase(basePlus(f), f + look);
                ++beams;
                auto beam = beamSearch(sim, f, depth, width, minGap, wantAlts);
                if (!beam.survives) {
                    continue;
                }
                if (beam.tolerance >= 1) {
                    v.fire = f;
                    v.changed = true;
                    v.plan = beam.flips;
                    v.planSurvives = true;
                    v.tolerance = beam.tolerance;
                    v.alts = beam.alts;
                    v.planned = true;
                    v.lifeAfter = look;
                    if (explain) v.why = fmt::format("{} -> a route exists ({} flips, tolerance {}t) [look {}t]", before ? "the usual timing is too late" : fmt::format("dies in {}t", life0), beam.flips.size(), beam.tolerance, look);
                    return finish();
                }
                if (weakFire < 0) {
                    weakFire = f;
                    weak = beam;
                }
            }
        }

        if (firstPlain >= 0) {
            v.fire = firstPlain;
            v.changed = true;
            v.lifeAfter = firstPlainLife;
            if (explain) v.why = fmt::format("{} -> survives the {}t look", before ? "the usual timing is too late" : fmt::format("dies in {}t", life0), look);
            if (wantAlts) attach(firstPlain);
            return finish();
        }
        if (weakFire >= 0) {
            v.fire = weakFire;
            v.changed = true;
            v.plan = weak.flips;
            v.planSurvives = true;
            v.tolerance = 0;
            v.alts = weak.alts;
            v.planned = true;
            v.lifeAfter = look;
            if (explain) v.why = fmt::format("a route exists but with no timing slack ({} flips) [look {}t]", weak.flips.size(), look);
            return finish();
        }
        if (bestPartial > 0) {
            v.fire = bestPartial;
            v.changed = true;
            v.partial = true;
            v.lifeAfter = bestPartialLife;
            if (explain) v.why = fmt::format("{}t after the wait (no wait survives the {}t look; gain {}t)", bestPartialLife, look, bestAbsolute - defaultFire - std::max(0, life0));
            if (wantAlts) attach(bestPartial);
            return finish();
        }
        if (explain) {
            v.why = fmt::format("{}; no wait up to +{}t survives the {}t look or gains {}t{}{}",
                before ? std::string("the usual timing dies before it could fire") : fmt::format("dies in {}t", life0), maxWait, look, gain,
                plannerNote.empty() ? "" : "; ", plannerNote);
        }
        if (wantAlts) attach(defaultFire);
        return finish();
    }


    void drawWaveVerdict(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, WaveVerdict const& v, bool candidates) {
        AlternatePredictionScope plain(-1, -1, -1);
        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.rebase({ v.fire }, 0);
        int horizon = v.fire + v.look + st(24);
        if (candidates) {
            for (auto const& alt : v.alts) {
                int hit = -1;
                auto path = sim.trace(alt.flips, horizon, &hit);
                ccColor4F faint = alt.survives ? ccColor4F { 0.85f, 1.f, 0.85f, 0.30f } : ccColor4F { 1.f, 0.55f, 0.45f, 0.26f };
                drawPath(path, 0, faint, alt.survives ? -1 : hit);
            }
        }
        int hit = -1;
        auto path = sim.trace(v.plan, horizon, &hit);
        ccColor4F pink = v.planSurvives || v.lifeAfter >= v.look ? ccColor4F { 1.f, 0.45f, 0.85f, 0.95f } : ccColor4F { 1.f, 0.62f, 0.4f, 0.95f };
        drawPath(path, v.fire, pink, hit);

        if (buf.pathNode) {
            for (int t : v.plan) {
                if (t > 0 && t <= static_cast<int>(path.size())) {
                    neonDisc(buf.pathNode, path[static_cast<size_t>(t) - 1], 2.4f, neonPremul({ 1.f, 1.f, 1.f, 0.85f }), 10);
                }
            }
        }
    }

}

namespace synca {

    float routeGrazeClearance(PlayLayer* layer, PlayerObject* p1, std::vector<int> const& flipsRel, int horizon, float* startClear) {
        if (startClear) {
            *startClear = 1000.f;
        }
        if (!layer || !p1 || horizon <= 0) {
            return 1000.f;
        }
        ensureHazards(layer);
        int hit = -1;
        auto path = traceFlips(layer, p1, nullptr, false, flipsRel, horizon, &hit);
        if (hit >= 0) {
            return -1.f;
        }
        auto box = p1->getObjectRect();
        float halfW = box.size.width * 0.5f;
        float halfH = box.size.height * 0.5f;
        if (startClear) {
            *startClear = pointClearance(p1->getPosition(), halfW, halfH);
        }
        float clear = 1000.f;
        for (size_t k = 0; k < path.size(); k += 2) {
            clear = std::min(clear, pointClearance(path[k], halfW, halfH));
        }
        return clear;
    }

    WaveFlipPlan planWaveFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel,
        std::vector<int> const& seedRel, int goalRel, int minGap, int margin, double budgetMs, int minPeriod, int maxMargin, int preferMargin) {
        AlternatePredictionScope plain(-1, -1, -1);
        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.budgetMs = budgetMs;
        sim.rebase(fixedRel, goalRel);
        WaveFlipPlan out;
        int fixedLast = fixedRel.empty() ? -minGap : fixedRel.back();
        maxMargin = std::max(14, maxMargin);
        // the flip two places back (the same kind of flip as the next one): the CPS cap keeps the next one at least minPeriod ticks after it
        auto flipBefore = [&](std::vector<int> const& extra, size_t back) -> int {
            size_t total = fixedRel.size() + extra.size();
            if (total < back) {
                return INT_MIN / 2;
            }
            size_t index = total - back;
            return index < fixedRel.size() ? fixedRel[index] : extra[index - fixedRel.size()];
        };

        std::vector<int> work;
        for (int t : seedRel) {
            if (t >= fixedLast + minGap && (work.empty() || t >= work.back() + minGap) && t < goalRel && t >= flipBefore(work, 2) + minPeriod) {
                work.push_back(t);
            }
        }
        int reach = sim.reach(work);
        int bestReach = reach;
        std::vector<int> bestExtra = work;
        int nodes = 0;
        bool ok = reach >= goalRel;

        std::function<bool(std::vector<int>&, int, int, int)> dfs = [&](std::vector<int>& cur, int curReach, int pref, int depth) -> bool {
            if (curReach >= goalRel) {
                return true;
            }
            if (depth > 56 || nodes > 600 || sim.outOfTime()) {
                return false;
            }
            ++nodes;
            int last = cur.empty() ? fixedLast : cur.back();
            int lo = std::max(0, last + minGap);
            if (minPeriod > 0) {
                // the CPS cap: this flip is the same kind as the one two places back, and the two may not be closer than one period
                lo = std::max(lo, flipBefore(cur, 2) + minPeriod);
            }
            int hi = curReach - 1;
            if (lo > hi) {
                return false;
            }
            std::vector<std::pair<int, int>> candidates;
            auto add = [&](int m) {
                if (m < 1 || m > maxMargin) return;
                int t = curReach - m;
                if (t < lo || t > hi) return;
                for (auto const& c : candidates) {
                    if (c.first == t) return;
                }
                candidates.emplace_back(t, m);
            };
            add(pref);
            for (int d = 1; d <= 12; ++d) {
                add(pref - d);
                add(pref + d);
            }
            if (maxMargin > 14) {
                // a wide gap that narrows: the margin that was kept so far may be far too big for the next wall, so the plain margins are
                // always among the candidates (they come last: the roomy turn is tried first)
                for (int m : { margin, 2, 3, 4, 6, 8, 10, 12 }) {
                    add(m);
                }
            }
            int explored = 0;
            for (auto const& [t, m] : candidates) {
                if (sim.outOfTime()) {
                    return false;
                }
                cur.push_back(t);
                int r = sim.reach(cur);
                if (r > bestReach) {
                    bestReach = r;
                    bestExtra = cur;
                }
                if (r >= goalRel) {
                    return true;
                }
                if (r > curReach) {
                    if (dfs(cur, r, m, depth + 1)) {
                        return true;
                    }
                    if (++explored >= 3) {
                        cur.pop_back();
                        return false;
                    }
                }
                cur.pop_back();
            }
            return false;
        };

        if (!ok) {

            while (!work.empty() && work.back() >= reach - minGap) {
                work.pop_back();
            }
            for (int attempt = 0; attempt < 4 && !sim.outOfTime(); ++attempt) {
                std::vector<int> cur = work;
                int r = sim.reach(cur);
                if (dfs(cur, r, std::max(margin, preferMargin), 0)) {
                    work = cur;
                    ok = true;
                    break;
                }
                if (work.empty()) {
                    break;
                }
                work.pop_back();
            }
        }
        out.flips = fixedRel;
        auto const& chosen = ok ? work : bestExtra;
        out.flips.insert(out.flips.end(), chosen.begin(), chosen.end());
        out.survives = ok;
        out.reach = ok ? goalRel : bestReach;
        out.runs = sim.runs;
        out.nodes = nodes;
        out.timedOut = sim.timedOut;
        auto portalFound = sim.portals.find(chosen);
        out.portalAhead = portalFound != sim.portals.end() && portalFound->second;
        return out;
    }

    WaveFlipPlan planWaveRhythm(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel, int goalRel,
        int minGap, double budgetMs, RhythmParams const& params) {
        AlternatePredictionScope plain(-1, -1, -1);
        WaveFlipPlan out;
        if (!buf.ghost1 || params.cpsMin <= 0.0 || goalRel <= 0) {
            return out;
        }

        int probe = st(std::max(32, params.maxRoom));
        SimEnd holdEnd = SimEnd::Ok;
        SimEnd idleEnd = SimEnd::Ok;
        int holdLife = simulateOrbs(layer, p1, p2, dual, 0, true, probe, -1, probe, &holdEnd);
        bool portal = buf.ghostHitPortal || buf.ghostSwitched;
        int idleLife = simulateOrbs(layer, p1, p2, dual, 0, false, probe, -1, probe, &idleEnd);
        portal = portal || buf.ghostHitPortal || buf.ghostSwitched;
        if (holdEnd == SimEnd::StopSearch || idleEnd == SimEnd::StopSearch || portal || holdLife >= probe || idleLife >= probe) {
            return out;
        }
        int room = holdLife + idleLife;
        out.room = room;
        if (room > st(std::max(6, params.maxRoom)) || room < st(3)) {
            return out;
        }

        double tps = static_cast<double>(std::max(1, st(240)));
        // never above the CPS cap (16 by default, never above 21), whatever the band says, and never below the floor (15, or the cap when it is lower)
        double rateCeil = std::clamp(params.rateCeil, 4.0, static_cast<double>(RHYTHM_CPS_HIGH));
        double rateFloor = std::clamp(params.rateFloor, 4.0, rateCeil);
        double cpsLow = std::clamp(params.cpsMin, rateFloor, rateCeil);
        double cpsMax = std::clamp(std::max(cpsLow, params.cpsMax), cpsLow, rateCeil);
        double wanted = std::clamp(tps / (2.0 * 0.62 * room), cpsLow, cpsMax);
        // the same cap as a rule for every flip: a press and the next press are at least one period apart (240 / cap ticks, none at a cap of 21)
        int minPeriod = capPeriodTicks(rateCeil, static_cast<int>(tps));
        std::vector<double> rates;
        auto addRate = [&](double rate) {
            rate = std::clamp(rate, cpsLow, cpsMax);
            for (double known : rates) {
                if (std::abs(known - rate) < 0.25) return;
            }
            rates.push_back(rate);
        };
        if (params.ownOnly && params.userCps >= 3.5) {
            // you spam slower than the band: the ONLY zigzag your clicks can carry is one at your own rate. Never a faster one, and no
            // remembered faster zigzag ("faster start") either: it would miss every other flip, and the wave would spam for no reason
            double own = params.userCps;
            if (params.preferRate > 0.0 && std::abs(params.preferRate - own) <= 1.0) own = params.preferRate;
            rates.push_back(std::min(own, rateCeil));
        }
        else {
            if (params.steady && params.userCps >= 5.0 && params.userCps < 10.0 && params.userCps < cpsLow - 0.5) {
                // you spam slower than the band: a zigzag at your own rate is the only one your clicks can carry
                rates.push_back(params.userCps);
            }
            // the route that runs now keeps its rate, so a re-plan does not wander from 13 to 16 and back to 14
            if (params.preferRate > 0.0) addRate(params.preferRate);
            addRate(wanted);
            addRate(cpsLow + 0.5);
            addRate(wanted - 1.0);
            addRate(wanted + 1.0);
            // then the rest of the band, so a corridor that one rate cannot pass can still be tried at another
            for (double rate = cpsLow; rate <= cpsMax + 0.01; rate += 1.0) {
                addRate(rate);
            }
        }

        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.budgetMs = budgetMs;
        sim.rebase(fixedRel, goalRel);

        bool stateBefore = buf.appliedInput;
        for (size_t i = 0; i < fixedRel.size(); ++i) {
            stateBefore = !stateBefore;
        }
        int last = fixedRel.empty() ? -1 : fixedRel.back();

        // DRIFT: the lean of the zigzag (longer holds, then longer releases) swings slowly up and down while the click rate stays
        // the same, so in a wide corridor the wave wanders up and down through it instead of buzzing on one line.
        // One slow swing of the centre takes DRIFT_FLIPS flips (6 clicks).
        constexpr int DRIFT_FLIPS = 8;
        constexpr int PHASES[] = { 0, 3, 6, 9 };
        // drift only as far as the corridor allows: none in a tight one (a drifting zigzag leaves it and the search wastes its time),
        // more where there is room to wander in
        int roomDrift = std::max(0, (room - st(14)) / 4);
        int driftTicks = std::min(std::clamp(params.drift, 0, 12), roomDrift);
        double driftScale = tps / 240.0;
        auto build = [&](int first, double half, int bias, int drift, int phase) {
            std::vector<int> flips;
            double carry[2] = { 0.0, 0.5 };
            bool held = !stateBefore;
            int t = first;
            // the drift never makes one side of the zigzag more than about twice as long as the other: your clicks have to land on
            // these flips, and a very uneven rhythm is the first thing a random spam cannot follow
            int cap = std::max(1, static_cast<int>(std::floor(half / 2.0)));
            while (t < goalRel - 1 && flips.size() < 64) {
                {
                    // the CPS cap: this flip is the same kind as the one two places back (a press after a press), one period apart at the least
                    size_t before = fixedRel.size() + flips.size();
                    if (before >= 2) {
                        int sameKind = before - 2 < fixedRel.size() ? fixedRel[before - 2] : flips[before - 2 - fixedRel.size()];
                        t = std::max(t, sameKind + minPeriod);
                        if (t >= goalRel - 1) {
                            break;
                        }
                    }
                }
                int lean = bias;
                if (drift > 0) {
                    double ph = std::fmod(static_cast<double>(flips.size() + phase) / DRIFT_FLIPS, 1.0);
                    double tri = ph < 0.5 ? ph * 4.0 - 1.0 : 3.0 - ph * 4.0;
                    lean += std::clamp(static_cast<int>(std::lround(drift * driftScale * tri)), -cap, cap);
                }
                flips.push_back(t);
                int side = held ? 1 : 0;
                double span = half + carry[side];
                int base = static_cast<int>(std::floor(span));
                carry[side] = span - base;
                int gap = std::max(std::max(1, minGap), base + (held ? lean : -lean));
                t += gap;
                held = !held;
            }
            return flips;
        };

        struct Candidate {
            std::vector<int> extra;
            double cps = 0.0;
            int bias = 0;
            int drift = 0;
            int phase = 0;
        };
        std::vector<Candidate> survivors;
        constexpr int BIASES[] = { 0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5 };
        // STAY OFF THE WALLS: in a wide gap (36 ticks of room or more) a flat zigzag would stay wherever the wave happens to be, which can be
        // right on the floor. The room above and below the wave is known from the two probes, so the lean that walks the zigzag toward the
        // middle of the gap is tried first (2 ticks of lean per click is about 24 ticks of room walked in 100 ticks). Once the wave is in
        // the middle the lean is 0 and the zigzag is flat again. Tight gaps are searched exactly as before.
        bool wideGap = params.comfort > 0 && room >= st(WIDE_GAP_ROOM);
        int centre = 0;
        if (wideGap) {
            centre = std::clamp(static_cast<int>(std::lround(static_cast<double>(holdLife - idleLife) / (24.0 * tps / 240.0))), -3, 3);
        }
        std::vector<int> biasOrder(std::begin(BIASES), std::end(BIASES));
        if (centre != 0) {
            std::vector<int> order;
            int toward = centre > 0 ? -1 : 1;
            for (int b = centre; b != 0; b += toward) {
                order.push_back(b);
            }
            order.push_back(0);
            for (int b : BIASES) {
                if (std::find(order.begin(), order.end(), b) == order.end()) {
                    order.push_back(b);
                }
            }
            biasOrder = std::move(order);
        }
        // Drifting needs space: in a tight gap there is nowhere to drift to, so only wide corridors try it first. If no drifting
        // zigzag survives (or it takes too long to find), the plain steady zigzag is searched exactly as before.
        bool tryDrift = driftTicks > 0;
        bool warm = false;
        // A fresh route starts within 4 ticks of your click: the first flip used to be searched anywhere in the first half period
        // and the SAFEST one won, so every spam started 8 to 11 ticks late and stayed that late (every click `waits 11t`). A later
        // start is only searched when nothing survives with an early one.
        bool freshCap = fixedRel.empty() && params.firstWanted >= 0;
        // FASTER START: what worked at this spot last time (rate, lean, drift, swing phase) is tried first, with every starting
        // tick. A hit costs a few ghost runs instead of the whole search; a miss only costs those few runs.
        if (params.hint.valid && centre == 0) {
            double hintRate = params.hint.rate;
            bool known = false;
            for (double r : rates) {
                if (std::abs(r - hintRate) < 0.6) {
                    known = true;
                }
            }
            if (known) {
                double half = tps / (2.0 * hintRate);
                int hintDrift = tryDrift ? std::min(params.hint.drift, driftTicks) : 0;
                int lowStart = fixedRel.empty() ? 0 : std::max(last + std::max(1, minGap), last + static_cast<int>(std::floor(half)) - 1);
                int highStart = fixedRel.empty() ? static_cast<int>(std::ceil(half)) : last + static_cast<int>(std::ceil(half)) + 1;
                if (freshCap) highStart = std::min(highStart, st(4));
                // every starting tick of the remembered zigzag is tried and the best of them is chosen below by its distance to the
                // walls, exactly like the normal search does: the hint only skips the search for the right rate, lean and drift
                for (int first = lowStart; first <= highStart && !sim.outOfTime(); ++first) {
                    auto extra = build(first, half, params.hint.bias, hintDrift, params.hint.phase);
                    if (sim.reach(extra) >= goalRel) {
                        survivors.push_back({ std::move(extra), hintRate, params.hint.bias, hintDrift, params.hint.phase });
                        warm = true;
                        if (survivors.size() >= 4) {
                            break;
                        }
                    }
                }
            }
        }
        for (int stage = freshCap ? 0 : 1; stage < 2 && survivors.empty() && !sim.outOfTime(); ++stage) {
        int firstCap = stage == 0 ? st(4) : (1 << 20);
        for (int pass = tryDrift ? 0 : 1; pass < 2 && survivors.empty() && !sim.outOfTime(); ++pass) {
            bool useDrift = pass == 0;
            int passDrift = useDrift ? driftTicks : 0;
            int phases = useDrift ? 4 : 1;
            auto passOut = [&]() {
                if (sim.outOfTime()) return true;
                return useDrift && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sim.started).count() > budgetMs * 0.35;
            };
            for (int bias : biasOrder) {
                for (double rate : rates) {
                    if (useDrift && rate < cpsLow - 0.01) {
                        // a zigzag at your own (slower) tap rate has to stay even: your clicks carry it
                        continue;
                    }
                    double half = tps / (2.0 * rate);
                    int lowStart = fixedRel.empty() ? 0 : std::max(last + std::max(1, minGap), last + static_cast<int>(std::floor(half)) - 1);
                    int highStart = fixedRel.empty() ? static_cast<int>(std::ceil(half)) : last + static_cast<int>(std::ceil(half)) + 1;
                    highStart = std::min(highStart, std::max(lowStart, firstCap));
                    for (int first = lowStart; first <= highStart; ++first) {
                        for (int p = 0; p < phases; ++p) {
                            if (passOut()) {
                                break;
                            }
                            auto extra = build(first, half, bias, passDrift, PHASES[p]);
                            if (sim.reach(extra) >= goalRel) {
                                survivors.push_back({ std::move(extra), rate, bias, passDrift, PHASES[p] });
                                if (survivors.size() >= 4) {
                                    break;
                                }
                            }
                        }
                        if (survivors.size() >= 4 || passOut()) {
                            break;
                        }
                    }
                    if (survivors.size() >= 4 || passOut()) {
                        break;
                    }
                    // a rate that already works is kept: no wandering to another rate just because it is a bit safer
                    if (!survivors.empty() && params.preferRate > 0.0 && std::abs(rate - params.preferRate) < 0.01) {
                        break;
                    }
                }
                if (!survivors.empty() || passOut()) {
                    break;
                }
            }
        }
        }
        out.runs = sim.runs;
        out.timedOut = sim.timedOut;
        if (survivors.empty()) {
            return out;
        }

        ensureHazards(layer);
        auto box = p1->getObjectRect();
        float halfW = box.size.width * 0.5f;
        float halfH = box.size.height * 0.5f;
        size_t best = 0;
        float bestScore = -1e9f;
        float bestClear = 1000.f;
        for (size_t i = 0; i < survivors.size(); ++i) {
            if (i > 0 && sim.outOfTime()) {
                break;
            }
            int hit = -1;
            auto path = sim.trace(survivors[i].extra, goalRel, &hit);
            float clear = hit >= 0 ? -1.f : 1000.f;
            for (size_t k = 0; k < path.size() && hit < 0; k += 2) {
                clear = std::min(clear, pointClearance(path[k], halfW, halfH));
            }
            float score = clear - static_cast<float>(std::abs(survivors[i].cps - wanted)) * 0.5f - static_cast<float>(std::abs(survivors[i].bias));
            if (params.firstWanted >= 0 && fixedRel.empty() && !survivors[i].extra.empty()) {
                // a click should wait as little as possible for its flip: 11 ticks of waiting on every click is what made the spam slow
                score -= 0.8f * static_cast<float>(std::abs(survivors[i].extra.front() - params.firstWanted));
            }
            if (score > bestScore) {
                bestScore = score;
                best = i;
                bestClear = clear;
            }
        }
        out.runs = sim.runs;
        out.timedOut = sim.timedOut;
        if (wideGap) {
            // A zigzag that only just fits (a few units from a sawblade or a wall) is not followed in a wide gap: there is room to keep away,
            // and the ghost is a few ticks off the real game now and then. The full route is tried next, then the input stays yours.
            // A wave that already sits close to a wall is not held against it: only a route that gets closer than the wave is now is refused.
            float graze = std::clamp(static_cast<float>(params.comfort) * 0.5f, 3.f, 8.f);
            float startClear = pointClearance(p1->getPosition(), halfW, halfH);
            if (routeGrazes(bestClear, startClear, graze)) {
                out.graze = bestClear;
                return out;
            }
        }
        out.flips = fixedRel;
        out.flips.insert(out.flips.end(), survivors[best].extra.begin(), survivors[best].extra.end());
        out.survives = true;
        out.reach = goalRel;
        out.rhythm = true;
        out.cps = survivors[best].cps;
        out.bias = survivors[best].bias;
        out.drift = survivors[best].drift;
        out.warm = warm;
        out.chosen = { true, survivors[best].cps, survivors[best].bias, survivors[best].drift, survivors[best].phase };
        auto portalFound = sim.portals.find(survivors[best].extra);
        out.portalAhead = portalFound != sim.portals.end() && portalFound->second;
        return out;
    }

    WaveFlipPlan planSpiderFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel, int goalRel,
        int minGap, int hold, double budgetMs) {
        AlternatePredictionScope plain(-1, -1, -1);
        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.budgetMs = budgetMs;
        sim.rebase(fixedRel, goalRel);

        WaveFlipPlan out;
        hold = std::max(2, hold);
        int gap = std::max(2, minGap);
        bool heldBefore = buf.appliedInput != ((fixedRel.size() & 1) != 0);
        int through = std::max(1, goalRel - std::max(1, st(2)));
        int nodes = 0;

        std::vector<int> extra;
        int bestReach = sim.reach(extra);
        std::vector<int> bestExtra = extra;

        auto pairFor = [&](int click) {
            return heldBefore ? std::make_pair(click - hold, click) : std::make_pair(click, click + hold);
        };

        std::function<bool(int, int, int)> dfs = [&](int curReach, int lastToggle, int depth) -> bool {
            if (curReach >= through) {
                return true;
            }
            if (depth > 24 || nodes > 300 || sim.outOfTime()) {
                return false;
            }
            ++nodes;
            int earliest = heldBefore ? lastToggle + gap + hold : lastToggle + gap;
            int lo = std::max(earliest, curReach - st(48));
            int hi = curReach - 1;
            if (lo > hi) {
                return false;
            }
            std::vector<std::pair<int, int>> found;
            for (int click = lo; click <= hi && !sim.outOfTime(); ++click) {
                auto pair = pairFor(click);
                extra.push_back(pair.first);
                extra.push_back(pair.second);
                int r = sim.reach(extra);
                if (r > bestReach) {
                    bestReach = r;
                    bestExtra = extra;
                }
                extra.pop_back();
                extra.pop_back();
                if (r > curReach) {
                    found.emplace_back(click, r);
                }
            }
            if (found.empty()) {
                return false;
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
            for (auto const& [click, r] : found) {
                if (++tries > 3 || sim.outOfTime()) {
                    break;
                }
                auto pair = pairFor(click);
                extra.push_back(pair.first);
                extra.push_back(pair.second);
                if (dfs(r, pair.second, depth + 1)) {
                    return true;
                }
                extra.pop_back();
                extra.pop_back();
            }
            return false;
        };

        int lastFixed = fixedRel.empty() ? -gap : fixedRel.back();
        bool ok = bestReach >= through;
        if (!ok) {
            ok = dfs(bestReach, lastFixed, 0);
        }
        auto const& chosen = ok ? extra : bestExtra;
        out.flips = fixedRel;
        out.flips.insert(out.flips.end(), chosen.begin(), chosen.end());
        out.survives = ok;
        out.reach = ok ? goalRel : bestReach;
        out.runs = sim.runs;
        out.nodes = nodes;
        out.timedOut = sim.timedOut;
        auto portalFound = sim.portals.find(chosen);
        out.portalAhead = portalFound != sim.portals.end() && portalFound->second;
        return out;
    }

    std::vector<CCPoint> traceFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& flipsRel, int horizon,
        int* hit) {
        AlternatePredictionScope plain(-1, -1, -1);
        WaveSim sim;
        sim.layer = layer;
        sim.p1 = p1;
        sim.p2 = p2;
        sim.dual = dual;
        sim.rebase(flipsRel, horizon);
        return sim.trace({}, horizon, hit);
    }

}
