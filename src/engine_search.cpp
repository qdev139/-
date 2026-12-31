#include "engine.hpp"

namespace synca {

    // A DASH ORB: the ghost held on until the dash hit something, so no timing ever looked safe and the click was left alone. You let go in time: the
    // same timing with a release a few ticks before the crash.
    int dashOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold, int lived) {
        if (nextOff || lived >= horizon || buf.simAborted) return lived;
        bool dashed = buf.dashSeen;
        if (!dashed) return lived;
        int best = lived;
        int used = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        for (int margin : { 0, 10, 20, 34, 50, 70 }) {
            int cut = margin == 0 ? (nextNow.hold > 0 ? nextNow.hold : -1) : lived - st(margin);
            if (cut < 0) continue;
            if (cut < st(4)) break;
            if (clickOverTime()) {
                dashShort = true;
                break;
            }
            buf.dashCut = cut;
            SimEnd e;
            int ret = simulate(layer, p1, p2, dual, delay, true, horizon, std::min(hold > 0 ? hold : cut, cut), horizon, &e);
            buf.dashCut = -1;
            if (buf.simAborted) dashShort = true;
            if (e == SimEnd::StopSearch || buf.simAborted) break;
            best = std::max(best, ret);
            if (best >= horizon) break;
        }
        buf.orbUsedTick = used;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        return best;
    }

    // ONE ORB TIMING: press k ticks from now, does it use an orb and where does that throw you? orbSoft: it lives, but not together with the click
    // you usually make next (a yellow orb that throws you past the blue one behind it).
    int orbTry(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int k, int horizon, int releaseAfter, bool* used, SimEnd* end) {
        struct Reset {
            ~Reset() {
                buf.orbClick = buf.assumeOrbs;
                buf.orbAfterFirst = false;
                buf.orbClickDelay = 0;
            }
        } reset;
        buf.orbClick = false;
        *used = orbSoft = false;
        int best = -1;
        if (!nextOff) {
            // first with nothing after the orb, then with your next click, and only then with the ghost clicking the orbs behind it
            buf.orbAfterFirst = false;
            int ret = simulate(layer, p1, p2, dual, k, true, horizon, releaseAfter, horizon, end);
            bool more = buf.laterOrbTouched;
            *used = buf.orbUsedTick >= 0;
            if (*used && ret < horizon && *end != SimEnd::StopSearch) {
                ret = dashOn(layer, p1, p2, dual, k, horizon, releaseAfter, ret);
                int alone = ret;
                ret = liveOn(layer, p1, p2, dual, k, true, horizon, releaseAfter, ret);
                orbSoft = alone < horizon && ret >= horizon && liveTight;
            }
            else if (*used && ret >= horizon && nextNow.next >= 0 && !clickOverTime()) {
                orbSoft = (liveOn(layer, p1, p2, dual, k, true, horizon, releaseAfter, horizon - 1, 70) < horizon || liveTight) && !clickOverTime() && !buf.simAborted;
            }
            if (ret >= horizon || !*used || !more || *end == SimEnd::StopSearch || clickOverTime()) return ret;
            best = ret;
            // v1.0.12: the ghost does not click the orbs behind this one on the very first tick for you. "It lives if you do" let nearly every
            // timing pass, and the click after it had no chance any more (a chain: 9 of 40 instead of 30).
            return best;
        }
        buf.orbAfterFirst = true;
        for (int late : { 0, 3, 6, 10 }) {
            buf.orbClickDelay = st(late);
            int ret = simulate(layer, p1, p2, dual, k, true, horizon, releaseAfter, horizon, end);
            buf.orbClickDelay = 0;
            if (late == 0) *used = buf.orbUsedTick >= 0;
            best = std::max(best, ret);
            if (ret >= horizon || buf.orbUsedTick < 0 || !buf.laterOrbTouched || !buf.orbTiming || *end == SimEnd::StopSearch) break;
        }
        return best;
    }

    int alignOrb(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, int releaseAfter, int learned, int maxDelay,
        int* landed, int reach) {

        if (!nextOff && usPerGhostTick() > 25.0) horizon = std::min(horizon, st(150));
        int window = st(std::clamp(buf.orbWindow, 1, 120));
        window = std::max(window, std::min(maxDelay, st(120)));
        // v1.0.12 A FAR ORB: a press in the air that does nothing by itself may wait up to its own window of the Orbs page (240 ticks). The way
        // there is one ghost run without a press; it may be as long as the time of the click allows.
        bool canHold = !nextOff && !holdOff && !buf.train && !buf.lowLatency && !g_p2.active;
        if (!nextOff) {
            window = maxDelay;
            if (canHold && reach > maxDelay) window = std::clamp(static_cast<int>(buf.budgetMs * 2000.0 / std::max(1.0, usPerGhostTick())), maxDelay, reach);
        }
        int found = 0;
        SimEnd end;
        buf.orbClick = false;
        buf.orbWasTiming = false;
        buf.orbAfterFirst = true;
        struct Reset {
            ~Reset() {
                buf.orbClick = buf.assumeOrbs;
                buf.orbAfterFirst = false;
                buf.orbClickDelay = 0;
                buf.ghostShiftX = 0.f;
            }
        } reset;

        bool& soft = orbSoft;
        auto tryAt = [&](int k, bool* used) { return orbTry(layer, p1, p2, dual, k, horizon, releaseAfter, used, &end); };
        auto robustAt = [&](int k) {
            if (!buf.robustSaves) {
                return true;
            }

            float unit = (311.58f / 240.f) * (std::abs(p1->m_playerSpeed) / 0.9f);
            float shift = std::max(0.3f, static_cast<float>(studio.orbMargin) * unit);
            float bias = static_cast<float>(studio.clickBias) * unit;
            for (float off : { bias + shift, bias - shift }) {
                buf.ghostShiftX = off;
                bool used;
                int ret = tryAt(k, &used);
                buf.ghostShiftX = 0.f;
                if (ret < horizon || !used) {
                    return false;
                }
            }
            return true;
        };

        if (learned > 0 && learned <= maxDelay) {
            bool used;
            int ret = tryAt(learned, &used);
            if (used && ret >= horizon && !soft) {
                *landed = ret;
                buf.orbConf = 2;
                buf.orbConfAge = 0;
                return learned;
            }
        }

        buf.skipPress = true;
        buf.orbAfterFirst = false;
        int probeLen = nextOff ? std::min(maxDelay, std::max(window, st(40))) + 2 : window + st(6);
        std::vector<char> ground;
        buf.recordGround = &ground;
        simulate(layer, p1, p2, dual, 0, true, probeLen, -1, probeLen, &end);
        buf.recordGround = nullptr;
        buf.skipPress = false;
        buf.orbAfterFirst = true;
        int touch = buf.firstOrbTick;
        int leave = buf.lastOrbTick;
        std::string trace;
        if (touch < 0 || touch > window) {
            return 0;
        }
        bool distant = false;
        bool dashOrb = buf.firstRingType == GameObjectType::DashRing || buf.firstRingType == GameObjectType::GravityDashRing;
        if (!nextOff) {
            // the window of the orb you are flying into (0 on the Orbs page = the shared one)
            int near0 = maxDelay, own = st(studioOrbWait(buf.firstRingType));
            if (own > 0) maxDelay = reach > near0 ? own : std::min(own, near0);
            if (touch > maxDelay) {
                if (buf.explain) say("orb: you touch it in {}t, its window is {}t: the press stays as you made it", touch, maxDelay);
                return 0;
            }
            if (touch > near0) {
                // you land on the way there: that press is your next jump, not the orb
                for (int t = 0; t < touch - 1 && t < static_cast<int>(ground.size()); ++t) if (ground[static_cast<size_t>(t)]) return 0;
                leave = buf.firstRingLeave;   // (only this orb, not the ones behind it)
            }
            else leave = std::max(buf.firstRingLeave, std::min(leave, near0));
            distant = canHold && touch > st(60);
            maxDelay += st(6);   // (touched on the last tick of the window: still a few ticks to choose from)
        }
        if (distant) {
            HoldRequest r;
            r.dual = dual;
            r.orb = r.distant = true;
            r.dash = dashOrb;
            r.orbFrom = touch - 1;
            r.orbTo = std::max(leave + 2, touch + st(6));
            r.maxDelay = maxDelay;
            r.horizon = horizon;
            r.releaseAfter = releaseAfter;
            r.early = orbEarly;
            r.slice = sliceOf(p1);
            say("ORB press waits: you touch the orb in {}t", touch);
            return holdStart(layer, p1, p2, r) == HoldResult::Held ? -1 : 0;
        }

        bool nowUsed;
        int now = tryAt(0, &nowUsed);
        if (!nextOff && nowUsed && now < horizon && liveOpen && usPerGhostTick() > 25.0) {   // (your next click may well take care of it)
            if (buf.explain) say("orb: no time to look at your next click, this one stays as you made it");
            return 0;
        }
        bool nowSoft = nowUsed && now >= horizon && soft;
        int softAt = -1;   // the first timing that lives on its own
        if (buf.explain) say("orb: touched in {}t (until {}t), as you made it {} and lives {}t of {}{} | your next click in {}t | {:.1f} of {:.1f} ms", touch, leave,
            nowUsed ? "it is used" : "it is missed", now, horizon, nowSoft ? ", but not with your next click" : "", nextNow.next, clickMs(), buf.budgetMs);
        if (nowUsed && ((now >= horizon && !nowSoft) || !buf.orbTiming)) {
            buf.orbConf = 3;
            buf.orbConfAge = 0;
            return 0;
        }

        int from = nowUsed ? 1 : std::max(1, touch - 1);
        int to = std::min(maxDelay, std::max(leave + (nextOff ? 0 : 2), touch + st(6)));   // (the orb still fires right after the last touch)
        int safeStart = -1, safeEnd = -1;
        int bestRet = -1, bestK = 0;
        int bestScore = -1000000;   // survival after the click, minus a quarter tick for every tick of waiting

        // THE SEARCH GOES ON WHILE THE PRESS WAITS (engine_hold.cpp): in the click there is time for a few timings, in a crowded level for one
        if (!nextOff && !holdOff && !buf.train && !buf.lowLatency && !g_p2.active && !buf.simAborted) {
            HoldRequest r;
            r.dual = dual;
            r.orb = true;
            r.dash = dashOrb;
            r.orbFrom = from;
            r.orbTo = to;
            r.orbNow = nowUsed;
            r.fallback = nowSoft;
            r.maxDelay = maxDelay;
            r.horizon = horizon;
            r.releaseAfter = releaseAfter;
            r.base = std::max(now, 0);
            r.early = orbEarly;
            r.slice = sliceOf(p1);
            r.learned = learned;
            if (holdStart(layer, p1, p2, r) == HoldResult::Held) return -1;
            return 0;
        }
        double orbBudget = buf.budgetMs * 1.75;
        for (int k = from; k <= to; ++k) {
            if (clickMs() > orbBudget) {
                trace += " (budget)";
                break;
            }
            bool used;
            int ret = tryAt(k, &used);
            if (buf.explain) {
                trace += fmt::format(" +{}:{}{}", k, ret, used ? (soft && ret >= horizon ? "~" : "o") : "-");
            }
            if (end == SimEnd::StopSearch) {
                break;
            }
            if (!used) {
                if (safeStart >= 0) {
                    break;
                }
                continue;
            }
            if (ret >= horizon && soft) {
                if (softAt < 0) softAt = k;
                if (safeStart >= 0) break;
                continue;
            }
            if (ret >= horizon) {
                if (safeStart < 0) {
                    safeStart = k;
                }
                safeEnd = k;
                if (!nextOff && k - safeStart >= st(3)) break;   // (enough to choose from: what comes later is not wanted)
            }
            else if (safeStart >= 0) {
                break;
            }

            // WAITING ALWAYS MAKES THE CRASH LATER (k + ret grows with k), so that is no gain: the old rule picked +16t for one more
            // tick of life (27 -> 28) and pushed the whole spam behind it. Only the survival after the click counts, and a longer wait
            // has to pay for itself.
            int score = ret * 4 - k;
            if (score > bestScore) {
                bestScore = score;
                bestRet = ret;
                bestK = k;
            }
        }
        if (safeStart >= 0) {

            // THE FIRST TOUCH THAT WORKS (v1.0.8). The middle of the safe stretch was used before: always later than the orb is touched, and in a chain
            // every orb came a little later than the one before. One tick inside when the stretch does not begin with the touch itself.
            int mid = (safeStart + safeEnd) / 2;
            if (!nextOff && safeEnd - safeStart >= 3) mid = safeStart <= std::max(1, touch) ? safeStart : safeStart + 1;   // (a narrow one: its middle)
            found = mid;
            for (int off = 0; off <= safeEnd - safeStart; ++off) {
                int k = !nextOff && safeEnd - safeStart >= 3 ? mid + off : off % 2 == 0 ? mid + off / 2 : mid - (off + 1) / 2;
                if (k < safeStart || k > safeEnd) {
                    continue;
                }
                if (!nextOff && clickMs() > orbBudget) break;   // no time left to check the neighbours: it stays where it is
                if (clickMs() > buf.budgetMs * 2.0 || robustAt(k)) {
                    found = k;
                    break;
                }
            }
            *landed = horizon;
        }
        else if (nowSoft) {
            found = 0;   // your click lives, and no other timing goes better with your next one
        }
        else if (softAt > 0) {
            found = softAt;
            *landed = horizon;
        }
        else if (bestK > 0 && bestRet >= std::max(now, 0) + st(8)) {
            found = bestK;
            *landed = bestRet;
        }
        buf.orbWasTiming = found > 0 && nowUsed;

        if (safeStart >= 0 && found > 0) {
            int width = safeEnd - safeStart + 1;
            buf.orbConf = width >= st(6) ? 3 : (width >= st(3) ? 2 : 1);
        }
        else {
            buf.orbConf = 1;
        }
        buf.orbConfAge = 0;

        if (buf.explain) {
            say("orb: inside t{}-t{}, press now {} -> {}t |{} => {}{}", touch, leave, nowUsed ? "uses it" : "misses it", now,
                trace.empty() ? " (nothing to try)" : trace, found > 0 ? fmt::format("+{}t", found) : std::string("no pick"),
                safeStart >= 0 ? fmt::format(" (safe +{}..+{}t)", safeStart, safeEnd) : std::string());
        }
        return found;
    }

    int waveScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int target,
        SimEnd* end) {
        int ret = simulateOrbs(layer, p1, p2, dual, delay, down, horizon, -1, target, end);
        if (ret >= target || *end == SimEnd::StopSearch) {
            return ret;
        }
        for (int margin : WAVE_TURN_MARGINS) {
            int turnAt = ret - st(margin);
            if (turnAt < st(WAVE_MIN_TURN)) {
                break;
            }
            int length = std::min(horizon, turnAt + st(WAVE_ESCAPE));
            SimEnd turnEnd;
            int turned = simulateOrbs(layer, p1, p2, dual, delay, down, length, turnAt, length, &turnEnd);
            if (turned >= length) {
                if (buf.captureKiller && buf.baseEscape < 0) {
                    buf.baseEscape = turnAt;
                    buf.baseCrash = ret;
                }
                return horizon;
            }
        }
        return ret;
    }

    int robotScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int target, SimEnd* end) {
        int usual = nextNow.hold > 0 ? nextNow.hold : robotHold.pick(st(20), 50);
        int best = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, usual, target, end);
        robotUsedHold = usual;
        if (best >= target || *end == SimEnd::StopSearch || quickScore) {
            return best;
        }
        for (int hold : ROBOT_HOLDS) {
            if (std::abs(st(hold) - usual) < st(3)) {
                continue;
            }
            SimEnd e;
            int ret = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, st(hold), target, &e);
            if (ret > best) {
                best = ret;
                robotUsedHold = st(hold);
            }
            if (best >= target) {
                break;
            }
        }
        return best;
    }

    // You never hold exactly as long as last time: does this timing also live when you let go 4 ticks earlier or later than you usually do?
    bool robotSteady(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon) {
        int usual = nextNow.hold > 0 ? nextNow.hold : robotHold.pick(-1, 50);
        if (nextOff || usual < 0) return true;
        bool weak = simWeak, steady = true;
        for (int off : { -4, 4 }) {
            if (!steady || clickOverTime()) break;
            SimEnd e;
            int hold = std::max(st(3), usual + st(off));
            int ret = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, hold, horizon, &e);
            if (ret < horizon && !buf.simAborted) ret = liveOn(layer, p1, p2, dual, delay, true, horizon, hold, ret);
            steady = ret >= horizon || buf.simAborted;
        }
        simWeak = weak;
        return steady;
    }

    int spiderScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int releaseAfter, int target,
        SimEnd* end) {
        int ret = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, releaseAfter, target, end);
        if (ret >= target || *end == SimEnd::StopSearch || quickScore) {
            return ret;
        }
        for (int margin : SPIDER_RETAP) {
            int at = ret - st(margin);
            if (at < st(SPIDER_MIN_RETAP)) {
                break;
            }
            int length = std::min(horizon, at + st(16));
            buf.retapAt = at;
            SimEnd e;
            int retapped = simulateOrbs(layer, p1, p2, dual, delay, true, length, releaseAfter, length, &e);
            buf.retapAt = -1;
            if (retapped >= length) {
                if (buf.captureKiller && buf.baseEscape < 0) {
                    buf.baseEscape = at;
                    buf.baseCrash = ret;
                }
                return horizon;
            }
        }
        return ret;
    }

    bool sameCrash(int k, int ret, int base, int& streak) {
        if (longDelayBypass) {
            return false;
        }
        if (streak >= 0 && std::abs(k + ret - base) <= 1) {
            ++streak;
        }
        else {
            streak = -1;
        }
        if (streak >= SAME_CRASH_TRIES) {
            crashFixed = true;
            return true;
        }
        return false;
    }

    int delayStep(int k) {
        if (longDelayBypass) {
            return 1;
        }
        return k < st(16) ? 1 : std::max(1, st(4));
    }

    int nextDelay(int k, int maxDelay) {
        int n = k + delayStep(k);
        return (n > maxDelay && k < maxDelay) ? maxDelay : n;
    }

    // Past st(16) the normal sweep looks only at every st(4)-th delay, so a safe window narrower than that step can be
    // stepped over. When the sweep found nothing and there is still time, look at the delays it skipped.
    static int scanSkippedDelays(int maxDelay, int target, int* landed, std::function<int(int, int, SimEnd*)> const& score,
        std::function<bool()> const& overBudget) {
        for (int k = 1; k <= maxDelay; k = nextDelay(k, maxDelay)) {
            int const next = nextDelay(k, maxDelay);
            for (int j = k + 1; j < next && j <= maxDelay; ++j) {
                if (overBudget()) return 0;
                SimEnd end;
                int ret = score(j, target, &end);
                if (end == SimEnd::StopSearch) return 0;
                if (ret > dbgBestRet) {
                    dbgBestRet = ret;
                    dbgBestK = j;
                }
                if (ret >= target) {
                    *landed = ret;
                    return j;
                }
            }
        }
        return 0;
    }

    int searchSmallest(int horizon, int maxDelay, int base, int* landed, std::function<int(int, int, SimEnd*)> const& score,
        double budget, bool quiet, bool needFull) {
        if (budget < 0.0) {
            budget = buf.budgetMs;
        }
        budget = std::min(budget, searchBudget());
        using clock = std::chrono::steady_clock;
        auto start = clock::now();
        int target = needFull ? horizon : std::min(horizon, base + st(12));
        dbgBestK = 0;
        dbgBestRet = -1;
        int streak = 0;
        int lastFail = 0;
        for (int k = 1; k <= maxDelay; k = nextDelay(k, maxDelay)) {
            SimEnd end;
            int ret = score(k, target, &end);
            if (ret > dbgBestRet) {
                dbgBestRet = ret;
                dbgBestK = k;
            }
            if (end == SimEnd::StopSearch) {
                return 0;
            }
            if (ret >= target) {
                for (int j = lastFail + 1; j < k; ++j) {
                    SimEnd e2;
                    int r2 = score(j, target, &e2);
                    if (e2 == SimEnd::StopSearch) {
                        break;
                    }
                    if (r2 >= target) {
                        *landed = r2;
                        return j;
                    }
                }
                *landed = ret;
                return k;
            }
            lastFail = k;
            if (sameCrash(k, ret, base, streak)) {
                return 0;
            }
            if (std::chrono::duration<double, std::milli>(clock::now() - start).count() > budget) {
                if (!quiet) {
                    say("prediction budget hit at +{} ticks", k);
                }
                return 0;
            }
        }
        if (!quickScore) {
            return scanSkippedDelays(maxDelay, target, landed, score, [&] {
                return std::chrono::duration<double, std::milli>(clock::now() - start).count() > budget;
            });
        }
        return 0;
    }

    int searchTwoPass(int horizon, int maxDelay, int base, int* landed, std::function<int(int, int, SimEnd*)> const& score,
        bool needFull) {
        quickScore = true;
        int k = searchSmallest(horizon, maxDelay, base, landed, score, searchBudget() * 0.5, true, needFull);
        quickScore = false;
        if (k > 0) {
            return k;
        }
        crashFixed = false;
        double left = buf.budgetMs - clickMs();
        if (left < 0.5) {
            say("prediction budget hit (quick pass only)");
            return 0;
        }
        return searchSmallest(horizon, maxDelay, base, landed, score, left, false, needFull);
    }

    int shipScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int target,
        SimEnd* end) {
        int ret = simulateOrbs(layer, p1, p2, dual, delay, down, horizon, -1, target, end);
        if (ret >= target || *end == SimEnd::StopSearch) {
            return ret;
        }
        for (int margin : SHIP_RECOVER) {
            int turnAt = ret - st(margin);
            if (turnAt < st(WAVE_MIN_TURN)) {
                break;
            }
            int length = std::min(horizon, turnAt + st(WAVE_ESCAPE));
            SimEnd turnEnd;
            int turned = simulateOrbs(layer, p1, p2, dual, delay, down, length, turnAt, length, &turnEnd);
            if (turned >= length) {
                if (buf.captureKiller && buf.baseEscape < 0) {
                    buf.baseEscape = turnAt;
                    buf.baseCrash = ret;
                }
                return horizon;
            }
        }
        return ret;
    }

    int ufoScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int releaseAfter, int target,
        SimEnd* end) {
        int ret = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, releaseAfter, target, end);
        if (ret >= target || *end == SimEnd::StopSearch || quickScore) {
            return ret;
        }
        for (int margin : UFO_REFLAP) {
            int at = ret - st(margin);
            if (at < st(4)) {
                break;
            }
            int length = std::min(horizon, at + st(20));
            buf.retapAt = at;
            SimEnd e;
            int reflapped = simulateOrbs(layer, p1, p2, dual, delay, true, length, releaseAfter, length, &e);
            buf.retapAt = -1;
            if (reflapped >= length) {
                if (buf.captureKiller && buf.baseEscape < 0) {
                    buf.baseEscape = at;
                    buf.baseCrash = ret;
                }
                return horizon;
            }
        }
        return ret;
    }

    int searchWave(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay, int base,
        int* landed) {
        marginUsed = false;
        using clock = std::chrono::steady_clock;
        auto start = clock::now();
        double budget = searchBudget();
        int target = std::min(horizon, base + st(12));
        dbgBestK = 0;
        dbgBestRet = -1;
        for (int k = 1; k <= maxDelay; ++k) {
            SimEnd end;
            int ret = waveScore(layer, p1, p2, dual, k, down, horizon, target, &end);
            if (ret > dbgBestRet) {
                dbgBestRet = ret;
                dbgBestK = k;
            }
            if (end == SimEnd::StopSearch) {
                return 0;
            }
            if (ret >= target) {
                *landed = ret;

                if (buf.waveMargin && k + 2 <= maxDelay) {
                    SimEnd e1, e2;
                    int const next = waveScore(layer, p1, p2, dual, k + 1, down, horizon, target, &e1);
                    if (next >= target && waveScore(layer, p1, p2, dual, k + 2, down, horizon, target, &e2) >= target) {
                        *landed = next;
                        marginUsed = true;
                        return k + 1;
                    }
                }
                return k;
            }
            if (std::chrono::duration<double, std::milli>(clock::now() - start).count() > budget) {
                say("prediction budget hit at +{} ticks", k);
                return 0;
            }
        }
        return 0;
    }

    static int searchLongRange(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay,
        int releaseAfter, int target, int* landed, std::function<bool()> const& overBudget) {
        std::vector<char> tested(static_cast<size_t>(maxDelay) + 1, 0);
        int limit = maxDelay;
        int bestK = 0;
        int bestRet = 0;
        int runs = 0;
        // THE ORDER OF THE LOOK. Nearly every save is a few ticks (a click a little early), so the small delays are looked at first and
        // one by one, the far ones sparsely. The old sweep began at every 8th tick (8, 16, 24 ...) and, with a tight budget, ran out of
        // time before it had looked at 1 to 7 at all ("5 of 48 delays tried, every 8t") and then held a click for 40 ticks instead.
        std::vector<char> queued(static_cast<size_t>(maxDelay) + 1, 0);
        std::vector<int> order;
        order.reserve(static_cast<size_t>(maxDelay));
        auto queue = [&](int k) {
            if (k >= 1 && k <= maxDelay && !queued[static_cast<size_t>(k)]) {
                queued[static_cast<size_t>(k)] = 1;
                order.push_back(k);
            }
        };
        for (int k = 1; k <= st(8); ++k) queue(k);
        for (int k = st(8) + 2; k <= st(16); k += 2) queue(k);
        for (int k = st(16) + 4; k <= st(32); k += 4) queue(k);
        for (int k = st(32) + 8; k <= maxDelay; k += 8) queue(k);
        for (int k = 1; k <= maxDelay; ++k) queue(k);   // whatever is left, when there is time for it
        auto run = [&](int k, int* ret, SimEnd* end) {
            tested[static_cast<size_t>(k)] = 1;
            *ret = simulateOrbs(layer, p1, p2, dual, k, down, horizon, releaseAfter, target, end);
            ++runs;
            if (*ret > dbgBestRet) {
                dbgBestRet = *ret;
                dbgBestK = k;
            }
        };
        for (int k : order) {
            if (k > limit || tested[static_cast<size_t>(k)]) continue;
            int ret;
            SimEnd end;
            run(k, &ret, &end);
            if (end == SimEnd::StopSearch) {
                limit = k - 1;   // nothing from here on can be simulated
                continue;
            }
            if (ret >= target) {
                bestK = k;
                bestRet = ret;
                break;
            }
            if (overBudget()) {
                say("prediction budget hit: {} of {} delays tried, the small ones first", runs, limit);
                return 0;
            }
        }
        // a safe delay was found somewhere sparse: look at the smaller ones in order, the first safe one is the answer (the smallest)
        if (bestK > 1) {
            for (int k = 1; k < bestK && !overBudget(); ++k) {
                if (k > limit || tested[static_cast<size_t>(k)]) continue;
                int ret;
                SimEnd end;
                run(k, &ret, &end);
                if (end == SimEnd::StopSearch) break;
                if (ret >= target) {
                    bestK = k;
                    bestRet = ret;
                    break;
                }
            }
        }
        if (bestK > 0) *landed = bestRet;
        return bestK;
    }

    int searchDelay(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool anyWave, int horizon, int maxDelay,
        int releaseAfter, int base, int* landed, bool needFull) {
        using clock = std::chrono::steady_clock;
        auto start = clock::now();
        double budget = searchBudget();
        auto overBudget = [&] {
            return std::chrono::duration<double, std::milli>(clock::now() - start).count() > budget;
        };

        int target = needFull ? horizon : std::min(horizon, base + st(12));
        dbgBestK = 0;
        dbgBestRet = -1;
        int sameStreak = 0;
        int waveBestK = 0;
        int waveBestRet = base;
        if (longDelayBypass && !anyWave) {
            return searchLongRange(layer, p1, p2, dual, down, horizon, maxDelay, releaseAfter, target, landed, overBudget);
        }
        int lastFail = 0;
        bool sweptAll = true;   // false when the sweep was cut short: nothing is gained by filling its gaps then
        for (int k = 1; k <= maxDelay; k = anyWave ? k + 1 : nextDelay(k, maxDelay)) {
            SimEnd end;

            int ret = simulateOrbs(layer, p1, p2, dual, k, down, horizon, releaseAfter, anyWave ? horizon : target, &end);
            if (ret > dbgBestRet) {
                dbgBestRet = ret;
                dbgBestK = k;
            }
            if (end == SimEnd::StopSearch) {
                sweptAll = false;
                break;
            }
            if (anyWave) {

                if (ret >= horizon && ret - base >= k * 2 + 6) {
                    waveBestK = k;
                    waveBestRet = ret;
                    break;
                }
                if (ret >= base + k * 2 + 10 && ret > waveBestRet + 2) {
                    waveBestK = k;
                    waveBestRet = ret;
                    if (ret >= horizon) {
                        break;
                    }
                }
            }
            else if (ret < target && sameCrash(k, ret, base, sameStreak)) {
                sweptAll = false;
                break;
            }
            else if (ret >= target) {
                for (int j = lastFail + 1; j < k && !overBudget(); ++j) {
                    SimEnd e2;
                    int r2 = simulateOrbs(layer, p1, p2, dual, j, down, horizon, releaseAfter, target, &e2);
                    if (e2 == SimEnd::StopSearch) {
                        break;
                    }
                    if (r2 >= target) {
                        k = j;
                        ret = r2;
                        break;
                    }
                }

                SimEnd full;
                if (ret < horizon && simulateOrbs(layer, p1, p2, dual, k, down, horizon, releaseAfter, horizon, &full) < horizon) {
                    for (int j = k + 1; j <= maxDelay && !overBudget(); ++j) {
                        SimEnd e;
                        int r = simulateOrbs(layer, p1, p2, dual, j, down, horizon, releaseAfter, horizon, &e);
                        if (e == SimEnd::StopSearch) {
                            break;
                        }
                        if (r >= horizon) {
                            *landed = r;
                            return j;
                        }
                    }
                }
                *landed = ret;
                return k;
            }
            lastFail = k;
            if (overBudget()) {
                say("prediction budget hit at +{} ticks", k);
                sweptAll = false;
                break;
            }
        }
        if (!anyWave && sweptAll) {
            auto score = [&](int k, int want, SimEnd* end) {
                return simulateOrbs(layer, p1, p2, dual, k, down, horizon, releaseAfter, want, end);
            };
            return scanSkippedDelays(maxDelay, target, landed, score, overBudget);
        }
        if (anyWave && waveBestK > 0) {
            *landed = waveBestRet;
            return waveBestK;
        }
        return 0;
    }

}
