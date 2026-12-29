#include "engine.hpp"
#include "spam2.hpp"

#include <deque>

namespace synca {

    namespace {

        struct Token {
            int tick = 0;
            bool down = false;
        };

        struct Follow {
            bool active = false;
            std::deque<Token> tokens;
            std::vector<int> flips;
            std::vector<Token> used;
            size_t assigned = 0;
            int coverage = -1;
            int lastValidate = 0;
            int nextPlan = 0;
            int lastEdge = -1000000;
            int failures = 0;
            int cooldownUntil = -1000000;
            int firedFlips = 0;
            int usedEdges = 0;
            int droppedEdges = 0;
            int wrongKind = 0;
            int missedFlips = 0;
            int plans = 0;
            double avgGap = 0.0;
            int missWindow = 0;
            int missCount = 0;
            bool rhythm = false;
            double rhythmCps = 0.0;
        };
        Follow f;
        int lastAnyEdge = -1000000;

        float speedFactor(PlayerObject* p) {
            return std::max(1.f, std::abs(p->m_playerSpeed) / 0.9f);
        }

        int followLengthTicks() {
            // v1.85.4: the Path horizon slider lengthens the planned route too (it is what the yellow path shows), up to 300 ticks
            return st(std::clamp(std::max(studio.followLength, std::min(studio.pathHorizon, 300)), 40, 300));
        }

        int followMinGap(PlayerObject* p1) {
            int base = std::clamp(static_cast<int>(Mod::get()->getSettingValue<int64_t>("follow-min-gap")), 2, 8);
            int gap = std::max(2, static_cast<int>(std::lround(st(base) / speedFactor(p1))));
            // a route may only flip as fast as a person can click (the speed divides the setting, which used to allow 2 ticks at 3x
            // speed: 60 clicks a second), and never faster than half of the gap of your own edges: flips that close together are
            // never carried, they only show up as "flips missed"
            gap = std::max(gap, humanMinGap());
            if (f.avgGap > 0.0) gap = std::max(gap, static_cast<int>(std::lround(f.avgGap * 0.5)));
            return gap;
        }

        int tokenLife(PlayerObject* p1) {
            return std::max(4, static_cast<int>(std::lround(st(std::clamp(studio.spamHold, 4, 60)) / speedFactor(p1))));
        }

        // On a phone every tap is a press and a release edge, but the route needs its release flips at exact ticks, so the
        // releases are delivered right after their press (only your taps are needed). On PC this is the setting.
        bool releaseFree() {
            return IS_PHONE || Mod::get()->getSettingValue<bool>("follow-release-free");
        }

        double followBudget() {
            if (buf.light) {
                // The route search is not a click: it runs every ~100 ms while you spam. A phone needs more time than the small
                // click budget to finish a route (a half-finished route is what sends the wave out of the corridor).
                return std::clamp(buf.userBudget * 1.4, 6.0, 12.0);
            }
            return std::clamp(buf.budgetMs, 2.0, 10.0);
        }

        bool followAllowed(PlayLayer* layer, PlayerObject* p1) {
            // the ball (a copter like Anathema's) is an opt-in: it is planned like the spider and the UFO, tap by tap
            bool ballOn = p1 && p1->m_isBall && Mod::get()->getSettingValue<bool>("path-follow-ball");
            if (!studio.pathFollow || !layer || !p1 || p1->m_isDead || !(p1->m_isDart || p1->m_isSpider || p1->m_isBird || ballOn) || layer->m_isPlatformer || buf.train || buf.waveV46) {
                return false;
            }
            if (!studioAltActive(p1, nullptr) || g_p2.active) {
                return false;
            }

            if (!layer->m_isPracticeMode && !buf.autoNormalRuns) {
                static int noted = -1000000;
                if (tickCount - noted > st(2400)) {
                    noted = tickCount;
                    say("path follow is waiting: it needs Practice mode or 'Allow in normal runs' (Studio > Auto assists)");
                }
                return false;
            }
            return !layer->m_gameState.m_isDualMode;
        }

        WaveFlipPlan plan(PlayLayer* layer, PlayerObject* p1, int now, bool keepSeed) {
            std::vector<int> fixedRel;
            std::vector<int> seedRel;
            for (size_t i = 0; i < f.flips.size(); ++i) {
                int rel = f.flips[i] - now;
                if (i < f.assigned) {
                    fixedRel.push_back(rel);
                }
                else if (keepSeed && rel >= 0) {
                    seedRel.push_back(rel);
                }
            }
            WaveFlipPlan result;
            auto* mod = Mod::get();
            if (p1->m_isSpider || p1->m_isBird || p1->m_isBall) {
                // tap-style modes (spider teleport, UFO flap, ball flip): a press / release pair per click, found by a depth-first search
                result = planSpiderFlips(layer, p1, nullptr, false, fixedRel, followLengthTicks(), followMinGap(p1), std::max(3, st(4)), followBudget());
                f.rhythm = false;
                f.flips.clear();
                for (int rel : result.flips) {
                    f.flips.push_back(now + rel);
                }
                f.coverage = now + (result.survives ? followLengthTicks() : result.reach);
                f.lastValidate = now;
                ++f.plans;
                return result;
            }
            // The wave assist prefers a steady zigzag at 15-18 CPS. If you spam slower than that, the zigzag follows YOUR tap rate
            // (down to 8 CPS), because every flip of the route needs a click of yours. Where no steady zigzag fits and the gap is
            // tight, the full route is used (USKC / Mesmerized at speed cannot be passed with a steady zigzag); wider gaps let go.
            // ALTERNATE ASSIST 2.0: the corridor planner (no ghost runs, a fraction of a millisecond); the ghost planner below is the fallback
            {
                auto fast = spam2::followPlan(layer, p1, fixedRel, followLengthTicks(), followMinGap(p1));
                if (!fast.fallback) {
                    result = fast.plan;
                    f.rhythm = result.rhythm;
                    if (result.rhythm) f.rhythmCps = result.cps;
                    f.flips.clear();
                    for (int rel : result.flips) f.flips.push_back(now + rel);
                    f.coverage = now + (result.survives ? followLengthTicks() : result.reach);
                    f.lastValidate = now;
                    ++f.plans;
                    return result;
                }
            }
            int margin = std::clamp(studio.followMargin, 1, 12);
            RhythmParams rhythm;
            // THE CPS CAP: the assist never plans a rate above it (16 by default: 21 CPS came out of the 15-21 band for no reason), and no two
            // presses of a route are closer than one period of it. Your own clicks are never slowed down by it.
            double ceilCps = static_cast<double>(std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-cps-cap")), 8, RHYTHM_CPS_HIGH));
            double floorCps = std::min(static_cast<double>(RHYTHM_CPS_LOW), ceilCps);
            int minPeriod = capPeriodTicks(ceilCps, st(240));
            // STAY OFF THE WALLS: how many ticks away from the floor, the ceiling and the hazards a wide gap keeps the wave (0 = off)
            int comfort = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-wall-comfort")), 0, 30);
            rhythm.rateCeil = ceilCps;
            rhythm.rateFloor = floorCps;
            rhythm.comfort = comfort;
            // ONE band, one click higher than its low edge: 15 = 15-16 CPS ... 20 = 20-21 CPS
            int band = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-band")), 0, RHYTHM_CPS_HIGH - 1);
            bool followMe = band == 0 || mod->getSettingValue<bool>("rhythm-follow-me");   // 0 = the route runs at YOUR click rate and corrects your clicks onto the path
            if (band > 0) band = std::max(band, RHYTHM_CPS_LOW);
            rhythm.cpsMax = std::min(ceilCps, static_cast<double>((followMe ? static_cast<int>(floorCps) : band) + 1));
            rhythm.cpsMin = std::min(rhythm.cpsMax, followMe ? floorCps : static_cast<double>(band));
            rhythm.preferRate = f.rhythm ? f.rhythmCps : 0.0;
            rhythm.maxRoom = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-room-limit")), 6, 80);
            rhythm.drift = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-drift")), 0, 12);
            rhythm.steady = yourRhythmSteady();
            rhythm.firstWanted = fixedRel.empty() ? 0 : -1;
            rhythm.userCps = yourCps();
            if (IS_PHONE && releaseFree()) {
                // every tap of yours gives a press and a release edge to ride the route, so a tap rate of N can carry about 1.8 N clicks
                rhythm.userCps *= 1.8;
            }
            // under 12 CPS you are not trying for the 15+ band: the route runs at YOUR rate (a plan at double your rate cannot be carried)
            rhythm.ownOnly = followMe && rhythm.userCps >= 3.5 && rhythm.userCps < 12.0;
            if (followMe) {
                // FOLLOW MY CPS: you spam at the rate you like (15 to 21), the route is planned at that rate and your clicks are
                // corrected onto the path, instead of the path dictating a rate. The rate of the running route is kept while you
                // stay within 1 CPS of it, so it does not wander.
                double target = std::clamp(rhythm.userCps > 0.0 ? rhythm.userCps : floorCps, floorCps, std::max(floorCps, ceilCps - 0.5));
                if (f.rhythm && std::abs(f.rhythmCps - target) <= 1.0) {
                    target = f.rhythmCps;
                }
                rhythm.cpsMin = std::clamp(target - 0.5, floorCps, std::max(floorCps, ceilCps - 1.0));
                rhythm.cpsMax = std::min(ceilCps, rhythm.cpsMin + 1.0);
            }
            // FASTER START: what worked at this spot before is tried first (kept for this level while the game runs)
            static std::unordered_map<int, RhythmHint> hints;
            static std::string hintsLevel;
            if (hintsLevel != memoryKey) {
                hintsLevel = memoryKey;
                hints.clear();
            }
            int hintSlice = sliceOf(p1);
            if (buf.learn) {
                for (int s : { hintSlice, hintSlice - 1, hintSlice + 1 }) {
                    auto found = hints.find(s);
                    if (found != hints.end()) {
                        rhythm.hint = found->second;
                        break;
                    }
                }
            }
            result = planWaveRhythm(layer, p1, nullptr, false, fixedRel, followLengthTicks(), followMinGap(p1), followBudget() * 0.7, rhythm);
            if (result.rhythm && result.survives && result.chosen.valid && buf.learn) {
                hints[hintSlice] = result.chosen;
                if (result.warm && buf.explain) {
                    say("path: faster start, the zigzag that worked at this spot before worked again ({:.1f} cps, {} runs)", result.cps, result.runs);
                }
            }
            if (!result.rhythm) {
                if (buf.explain && result.graze >= 0.f) {
                    say("path: the steady zigzag in this wide gap ({}t of room) comes within {:.1f} units of a hazard or a wall, closer than it keeps in wide gaps, the full route is tried",
                        result.room, result.graze);
                }
                int fallbackRoom = std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-fallback-room")), 0, 80);
                // wide gaps (the double clicks of USKC at 66%) get the full route too, up to this much room
                if (fallbackRoom > 0) fallbackRoom = std::max(fallbackRoom, std::clamp(static_cast<int>(mod->getSettingValue<int64_t>("rhythm-wide-room")), 0, 120));
                bool needed = fallbackRoom > 0 && result.room > 0 && result.room <= st(fallbackRoom);
                if (!needed) {
                    WaveFlipPlan gone;
                    gone.letGo = true;
                    gone.flips = fixedRel;
                    gone.room = result.room;
                    gone.runs = result.runs;
                    gone.timedOut = result.timedOut;
                    gone.graze = result.graze;
                    result = gone;
                }
                else {
                    int room = result.room;
                    // STAY OFF THE WALLS: the full route used to turn 3 or 4 ticks before the crash, so in a wide gap it rode along the floor, the
                    // ceiling and the sawblades. From a gap of about 28 ticks it now likes to turn well before them: the wider the gap the earlier
                    // (up to the Stay off the walls setting, reached at 52 ticks), but never so early that the stroke gets shorter than a calm 14
                    // ticks in the middle. The plain margin is always among the choices, so a gap that narrows is still passed.
                    int prefer = margin;
                    int maxMargin = 14;
                    if (comfort > 0) {
                        double wideness = std::clamp(static_cast<double>(room - st(28)) / std::max(1, st(24)), 0.0, 1.0);
                        int want = static_cast<int>(std::lround(margin + wideness * (st(comfort) - margin)));
                        int calm = (room - st(14)) / 2;
                        prefer = std::max(margin, std::min(want, calm));
                        maxMargin = std::max(14, st(comfort) + 12);
                    }
                    result = planWaveFlips(layer, p1, nullptr, false, fixedRel, seedRel, followLengthTicks(), followMinGap(p1), margin, followBudget(),
                        minPeriod, maxMargin, prefer);
                    result.room = room;
                    // a route that only just fits in a WIDE gap is not followed: it is the one that ends in a sawblade when the ghost is a few ticks off
                    float refused = -1.f;
                    if (comfort > 0 && result.survives && room >= st(WIDE_GAP_ROOM)) {
                        float graze = std::clamp(static_cast<float>(comfort) * 0.5f, 3.f, 8.f);
                        float startClear = 1000.f;
                        float clear = routeGrazeClearance(layer, p1, result.flips, followLengthTicks(), &startClear);
                        if (routeGrazes(clear, startClear, graze)) {
                            refused = clear;
                        }
                    }
                    if (refused >= 0.f) {
                        WaveFlipPlan gone;
                        gone.letGo = true;
                        gone.flips = fixedRel;
                        gone.room = room;
                        gone.runs = result.runs;
                        gone.timedOut = result.timedOut;
                        gone.graze = refused;
                        result = gone;
                    }
                    else if (buf.explain && !result.survives && minPeriod > 0) {
                        // is the CPS cap the reason? (only looked up for the log: it costs a second search)
                        auto open = planWaveFlips(layer, p1, nullptr, false, fixedRel, seedRel, followLengthTicks(), followMinGap(p1), margin, followBudget(),
                            0, maxMargin, prefer);
                        result.capBlocked = open.survives;
                    }
                    if (buf.explain && f.rhythm) {
                        say("path: the gap is too tight for a steady zigzag ({}t of room), using the full route", room);
                    }
                    if (buf.explain && result.survives && prefer > margin) {
                        static int noted = -1000000;
                        if (tickCount - noted > st(120)) {
                            noted = tickCount;
                            say("path: wide gap ({}t of room), the full route turns about {}t before the walls and hazards (the plain margin is {}t)", room, prefer, margin);
                        }
                    }
                }
            }
            if (result.rhythm && (!f.rhythm || std::abs(result.cps - f.rhythmCps) >= 0.9)) {
                if (buf.explain) {
                    say("path: steady zigzag at {:.1f} cps ({}t of room{}{})", result.cps, result.room,
                        result.bias ? fmt::format(", leaning {}t", result.bias) : std::string(),
                        result.drift ? fmt::format(", drifting up and down by {}t", result.drift) : std::string());
                }
            }
            f.rhythm = result.rhythm;
            if (result.rhythm) {
                f.rhythmCps = result.cps;
            }
            f.flips.clear();
            for (int rel : result.flips) {
                f.flips.push_back(now + rel);
            }
            f.coverage = now + (result.survives ? followLengthTicks() : result.reach);
            f.lastValidate = now;
            ++f.plans;
            return result;
        }

        std::string flipsText(int now) {
            std::string text;
            for (size_t i = 0; i < f.flips.size() && i < 8; ++i) {
                text += fmt::format("{}{}", i ? ", " : "", f.flips[i] - now);
            }
            return text;
        }

    }

    bool pathFollowActive() {
        return f.active;
    }

    void resetPathFollow() {
        f = Follow {};
        lastAnyEdge = -1000000;
        resetSpamNow();
    }

    void endPathFollow(PlayLayer* layer, char const* why) {
        if (!f.active) {
            return;
        }
        f.active = false;
        buf.queue.clear();
        buf.shift = 0;
        bool dead = layer && layer->m_player1 && layer->m_player1->m_isDead;
        if (layer && !dead && buf.appliedInput != buf.realInput) {
            sendButton(layer, buf.realInput);
        }
        say("path follow off: {} ({} flips fired for {} of your edges, {} edges not needed, {} of the wrong kind, {} flips missed)", why,
            f.firedFlips, f.usedEdges, f.droppedEdges, f.wrongKind, f.missedFlips);
        f.tokens.clear();
        f.flips.clear();
        f.used.clear();
        f.assigned = 0;
        f.coverage = -1;
    }

    // v1.46.4: a takeover that failed is not tried again on every spam click at the same spot (each try is a full route plan inside
    // your click, 8-16 ms with a slow ghost, and ends the same way): the wait doubles while the tries fail within ~6 blocks, up to 0.5 s
    static float g_followFailX = -1e9f;
    static int g_followFailStreak = 0;
    static int followBackoff(PlayerObject* p1, int base) {
        float x = p1 ? p1->getPositionX() : 0.f;
        g_followFailStreak = std::abs(x - g_followFailX) < 240.f ? std::min(g_followFailStreak + 1, 3) : 0;
        g_followFailX = x;
        return std::min(base << g_followFailStreak, std::max(base, st(120)));
    }

    bool followOnEdge(PlayLayer* layer, PlayerObject* p1, bool down) {
        int edgeGap = tickCount - lastAnyEdge;
        lastAnyEdge = tickCount;
        if (!followAllowed(layer, p1)) {
            return false;
        }
        if (f.active) {
            int gap = tickCount - f.lastEdge;
            if (gap > 0 && gap < st(60)) {
                f.avgGap = f.avgGap > 0.0 ? f.avgGap * 0.7 + gap * 0.3 : static_cast<double>(gap);
            }
            f.tokens.push_back({ tickCount + 1, down });
            f.lastEdge = tickCount;
            return true;
        }
        if (tickCount < f.cooldownUntil || buf.appliedInput == down || buf.simulating || !spamNow() || edgeGap > st(30) || edgeGap < 0) {
            if (buf.explain && !buf.simulating && !spamNow() && p1 && p1->m_isDart) {
                // the silent reason nothing was buffered in a wave spam: the assist never took over (an 8 CPS gate in the log of Grief)
                static int lastNote = -1000000;
                if (tickCount - lastNote > st(240)) {
                    lastNote = tickCount;
                    say("path follow: waiting for a spam, {}", spamStatus());
                }
            }
            return false;
        }
        buf.queue.clear();
        buf.shift = 0;
        int now = tickCount + 1;
        f = Follow {};
        f.tokens.push_back({ now, down });
        auto result = plan(layer, p1, now, false);
        if (result.letGo) {
            f = Follow {};
            f.cooldownUntil = tickCount + followBackoff(p1, st(20));
            if (buf.explain) {
                if (result.graze >= 0.f) {
                    say("path follow: the only route through this wide gap ({}t of room) passes {:.1f} units from a hazard or a wall, closer than it keeps in wide gaps, the input stays yours",
                        result.room, result.graze);
                }
                else if (result.room > 0) {
                    say("path follow: no steady zigzag fits here and the gap is too wide for the full route ({}t of room, {} runs{}), the input stays yours",
                        result.room, result.runs, result.timedOut ? ", the search ran out of time" : "");
                }
                else {
                    say("path follow: open space here, the input stays yours");
                }
            }
            return false;
        }
        if (result.portalAhead) {
            f = Follow {};
            f.cooldownUntil = tickCount + followBackoff(p1, st(20));
            if (buf.explain) {
                say("path follow: a mode portal is inside the route, the input stays yours");
            }
            return false;
        }
        if (result.flips.empty()) {
            // v1.46.3: a route of 0 flips has nothing to follow; taking over then swallowed every click of a spam
            f = Follow {};
            f.cooldownUntil = tickCount + followBackoff(p1, st(20));
            if (buf.explain) {
                say("path follow: the route needs no clicks here, the input stays yours");
            }
            return false;
        }
        if (!result.survives && result.reach < st(16)) {
            f = Follow {};
            f.cooldownUntil = tickCount + followBackoff(p1, st(16));
            if (buf.explain) {
                say("path follow: no route through the next {}t (best {}t after {} runs{}), the normal assist decides", followLengthTicks(), result.reach, result.runs,
                    result.capBlocked ? ", a route exists but it needs more clicks per second than the CPS cap" : "");
            }
            return false;
        }
        g_followFailStreak = 0;
        f.active = true;
        f.lastEdge = tickCount;
        f.nextPlan = now;
        say("path follow ON: route of {} flips over {}t{} (flips at +{}t) in {} runs{}", result.flips.size(), f.coverage - now,
            result.survives ? "" : ", only partly through", flipsText(now), result.runs, result.timedOut ? ", out of time" : "");
        return true;
    }

    static void drawFollowRoute(PlayLayer* layer, PlayerObject* p1, int now) {
        if (!buf.showPath || !buf.pathNode || buf.simulating) {
            return;
        }
        auto time = std::chrono::steady_clock::now();
        if (buf.lastPathUpdate.time_since_epoch().count() != 0 &&
            time - buf.lastPathUpdate < std::chrono::milliseconds(std::clamp(studio.pathRefreshMs, buf.light ? 90 : 8, 100))) {
            return;
        }
        buf.lastPathUpdate = time;
        std::vector<int> rel;
        for (int step : f.flips) {
            int r = step - now;
            if (r >= 0) rel.push_back(r);
        }
        int horizon = std::clamp(f.coverage - now + st(12), st(24), st(300));
        int hit = -1;
        std::vector<CCPoint> path;
        if (!spam2::tracePlan(layer, p1, rel, horizon, path, &hit)) path = traceFlips(layer, p1, nullptr, false, rel, horizon, &hit);
        buf.pathNode->clear();
        drawRealTrail();
        drawPath(path, 0, ccColor4F { 1.f, 0.76f, 0.2f, 0.98f }, hit);
        size_t unusedBefore = f.assigned;
        size_t index = 0;
        for (size_t i = 0; i < f.flips.size(); ++i) {
            int r = f.flips[i] - now;
            if (r < 0) {
                continue;
            }
            size_t at = static_cast<size_t>(std::max(0, r - 1));
            if (at < path.size()) {
                bool waiting = i < unusedBefore;
                neonDisc(buf.pathNode, path[at], waiting ? 3.2f : 2.4f,
                    waiting ? neonPremul({ 1.f, 0.82f, 0.18f, 1.f }) : neonPremul({ 1.f, 1.f, 1.f, 0.85f }), 12);
            }
            ++index;
        }
    }

    void tickPathFollow(PlayLayer* layer, PlayerObject* p1) {
        if (!f.active) {
            return;
        }
        int now = tickCount;
        if (!followAllowed(layer, p1)) {
            endPathFollow(layer, p1 && p1->m_isDead ? "you died" : "left the wave or switched off");
            return;
        }

        size_t waiting = buf.queue.size();
        if (f.assigned > waiting) {
            size_t fired = std::min(f.assigned - waiting, f.flips.size());
            f.flips.erase(f.flips.begin(), f.flips.begin() + static_cast<long>(fired));
            size_t dropUsed = std::min(fired, f.used.size());
            f.used.erase(f.used.begin(), f.used.begin() + static_cast<long>(dropUsed));
            f.assigned = waiting;
            f.firedFlips += static_cast<int>(fired);
        }
        int life = tokenLife(p1);
        while (!f.tokens.empty() && now - f.tokens.front().tick > life) {
            if (f.assigned >= f.flips.size()) {
                // v1.46.3: your click found no flip to wait for (the route needs none): give the input back, never swallow a spam
                endPathFollow(layer, "the route has no flip for your clicks, the input is yours");
                f.cooldownUntil = tickCount + st(20);
                return;
            }
            f.tokens.pop_front();
            ++f.droppedEdges;
        }
        int idleLimit = f.avgGap > 0.0 ? std::clamp(static_cast<int>(std::lround(f.avgGap * 2.2)), st(14), st(26)) : st(20);
        if (now - f.lastEdge > idleLimit) {
            endPathFollow(layer, "your spam stopped, the input buffer takes over");
            return;
        }

        if (!spamNow() && f.tokens.empty() && now - f.lastEdge > st(16)) {
            endPathFollow(layer, "you slowed down, the normal input buffer is back");
            return;
        }

        bool overdue = f.assigned < f.flips.size() && f.flips[f.assigned] < now;
        int minAhead = std::max(st(24), followLengthTicks() / 3);
        bool needExtend = f.coverage - now < minAhead;
        // the 2.0 planner is cheap: it checks the route every 6 ticks (the ghost planner every 24)
        bool needCheck = now - f.lastValidate >= (spam2::waveReady(layer, p1, nullptr, false) ? st(6) : st(24));

        bool wantPlan = overdue ? !f.tokens.empty() : (needExtend || needCheck);
        if (wantPlan && now >= f.nextPlan) {
            auto planStart = std::chrono::steady_clock::now();
            auto result = plan(layer, p1, now, !overdue);
            double planMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - planStart).count();
            if (result.letGo) {
                endPathFollow(layer, result.graze >= 0.f ? "the only route through this wide gap grazes a hazard, the input is yours"
                                                          : (result.room > 0 ? "no steady zigzag fits here, the input is yours" : "open space, the input is yours"));
                f.cooldownUntil = tickCount + st(20);
                return;
            }
            if (result.portalAhead) {
                endPathFollow(layer, "a mode portal is inside the route, the input is yours");
                f.cooldownUntil = tickCount + st(20);
                return;
            }
            if (result.flips.empty() && !f.tokens.empty()) {
                endPathFollow(layer, "the route needs no clicks here, the input is yours");
                f.cooldownUntil = tickCount + st(20);
                return;
            }
            if (overdue) {
                ++f.missedFlips;
                if (now - f.missWindow > st(120)) {
                    f.missWindow = now;
                    f.missCount = 0;
                }
                if (++f.missCount >= 8) {
                    endPathFollow(layer, "the route keeps missing your clicks, the input buffer decides");
                    f.cooldownUntil = tickCount + st(36);
                    return;
                }
                if (buf.explain) {
                    say("path: a flip went by without an edge of yours; route planned again: {} flips, flips at +{}t ({} runs)",
                        result.flips.size(), flipsText(now), result.runs);
                }
            }
            else if (buf.explain && (needExtend || !result.survives)) {
                say("path: route {} to +{}t: flips at +{}t ({} runs{})", result.survives ? "extended" : "only partly through", f.coverage - now,
                    flipsText(now), result.runs, result.timedOut ? ", out of time" : "");
            }
            // a plan must never take more than about a quarter of the time: after an expensive one, wait before planning again
            int costTicks = static_cast<int>(std::ceil(planMs * 3.0 * std::max(1, st(240)) / 1000.0));
            f.nextPlan = now + std::max(result.survives ? 1 : 3, costTicks);
            if (planMs > 16.0 && buf.explain) {
                say("LAG plan: the route search took {:.1f} ms ({} runs{})", planMs, result.runs, result.timedOut ? ", out of time" : "");
            }
            if (!result.survives && result.reach < st(12)) {
                if (++f.failures >= 3) {
                    endPathFollow(layer, "no route through the next ticks");
                    f.cooldownUntil = tickCount + st(24);
                    return;
                }
            }
            else {
                f.failures = 0;
            }
        }

        // A steady zigzag only takes a click for the flip that is about to happen (within 5 ticks), not for any flip up to your hold
        // limit ahead: assigning that far ahead kept a queue of flips 11 ticks in front of real time, so every click of a spam waited
        // 11 ticks (the log showed ten `waits 11t` in a row) and the wave ran a constant 11 ticks behind your fingers.
        int lead = life;
        if (f.rhythm) {
            lead = std::min(life, std::max(2, static_cast<int>(std::lround(st(5) / speedFactor(p1)))));
        }
        while (f.assigned < f.flips.size()) {
            int k = f.flips[f.assigned] - now;
            if (k < 0 || k > lead) {
                break;
            }
            bool needed = buf.queue.empty() ? !buf.appliedInput : !buf.queue.back().down;
            if (!needed && releaseFree()) {
                queueInput(k, false);
                f.used.push_back({ now, false });
                ++f.assigned;
                if (buf.explain) {
                    say("path: release flip in {}t follows your press", k);
                }
                continue;
            }
            bool strictKind = Mod::get()->getSettingValue<bool>("follow-strict-kind");
            while (strictKind && !f.tokens.empty() && f.tokens.front().down != needed) {
                if (buf.explain) {
                    say("path: your {} is not what the route needs next ({}), dropped", f.tokens.front().down ? "press" : "release", needed ? "press" : "release");
                }
                f.tokens.pop_front();
                ++f.wrongKind;
            }
            if (f.tokens.empty()) {
                break;
            }
            Token edge = f.tokens.front();
            f.tokens.pop_front();
            queueInput(k, needed);
            f.used.push_back(edge);
            ++f.assigned;
            ++f.usedEdges;
            if (buf.explain) {
                say("path: your {} from {}t ago waits {}t for its flip", needed ? "press" : "release", now - edge.tick, k);
            }
        }
        drawFollowRoute(layer, p1, now);
    }

}
