#include "engine.hpp"

namespace synca {

    int alignOrb(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, int releaseAfter, int learned, int maxDelay,
        int* landed) {

        int window = st(std::clamp(buf.orbWindow, 1, 120));
        window = std::max(window, std::min(maxDelay, st(120)));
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

        auto tryAt = [&](int k, bool* used) {
            int best = -1;
            *used = false;
            for (int late : { 0, 3, 6, 10 }) {
                buf.orbClickDelay = st(late);
                int ret = simulate(layer, p1, p2, dual, k, true, horizon, releaseAfter, horizon, &end);
                buf.orbClickDelay = 0;
                if (late == 0) {
                    *used = buf.orbUsedTick >= 0;
                }
                best = std::max(best, ret);
                if (ret >= horizon || buf.orbUsedTick < 0 || !buf.laterOrbTouched || !buf.orbTiming || end == SimEnd::StopSearch) {
                    break;
                }
            }
            return best;
        };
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
            if (used && ret >= horizon) {
                *landed = ret;
                buf.orbConf = 2;
                buf.orbConfAge = 0;
                return learned;
            }
        }

        buf.skipPress = true;
        buf.orbAfterFirst = false;
        int probeLen = std::min(maxDelay, std::max(window, st(40))) + 2;
        simulate(layer, p1, p2, dual, 0, true, probeLen, -1, probeLen, &end);
        buf.skipPress = false;
        buf.orbAfterFirst = true;
        int touch = buf.firstOrbTick;
        int leave = buf.lastOrbTick;
        std::string trace;
        if (touch < 0 || touch > window) {
            return 0;
        }

        bool nowUsed;
        int now = tryAt(0, &nowUsed);
        if (nowUsed && (now >= horizon || !buf.orbTiming)) {
            buf.orbConf = 3;
            buf.orbConfAge = 0;
            return 0;
        }

        int from = nowUsed ? 1 : std::max(1, touch - 1);
        int to = std::min(maxDelay, std::max(leave, touch + st(6)));
        int safeStart = -1, safeEnd = -1;
        int bestRet = -1, bestK = 0;
        int bestScore = -1000000;   // survival after the click, minus a quarter tick for every tick of waiting

        double orbBudget = buf.budgetMs * 1.75;
        for (int k = from; k <= to; ++k) {
            if (clickMs() > orbBudget) {
                trace += " (budget)";
                break;
            }
            bool used;
            int ret = tryAt(k, &used);
            if (buf.explain) {
                trace += fmt::format(" +{}:{}{}", k, ret, used ? "o" : "-");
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
            if (ret >= horizon) {
                if (safeStart < 0) {
                    safeStart = k;
                }
                safeEnd = k;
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

            int mid = (safeStart + safeEnd) / 2;
            found = mid;
            for (int off = 0; off <= safeEnd - safeStart; ++off) {
                int k = off % 2 == 0 ? mid + off / 2 : mid - (off + 1) / 2;
                if (k < safeStart || k > safeEnd) {
                    continue;
                }
                if (clickMs() > buf.budgetMs * 2.0 || robustAt(k)) {
                    found = k;
                    break;
                }
            }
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

    bool probeGap(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int& holdLife, int& idleLife) {
        if (!buf.ghost1 || clickOverTime()) {
            return false;
        }
        int probe = st(32);
        holdLife = probe;
        idleLife = probe;
        {
            AlternatePredictionScope plainRun(-1, -1, -1);
            SimEnd holdEnd = SimEnd::Ok;
            SimEnd idleEnd = SimEnd::Ok;
            holdLife = simulateOrbs(layer, p1, p2, dual, 0, true, probe, -1, probe, &holdEnd);
            if (holdEnd == SimEnd::StopSearch || clickOverTime()) {
                return false;
            }
            idleLife = simulateOrbs(layer, p1, p2, dual, 0, false, probe, -1, probe, &idleEnd);
            if (idleEnd == SimEnd::StopSearch) {
                return false;
            }
        }
        float speedScale = 0.9f / std::max(0.3f, std::abs(p1->m_playerSpeed));
        int gapLimit = std::max(st(4), static_cast<int>(std::lround(st(studio.sfGap) * speedScale)));
        return holdLife < probe && idleLife < probe && holdLife + idleLife <= gapLimit;
    }

    int waveScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int target,
        SimEnd* end) {
        int ret = simulateOrbs(layer, p1, p2, dual, delay, down, horizon, -1, target, end);
        if (ret >= target || *end == SimEnd::StopSearch || buf.altPredictionEvery > 0) {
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
        int usual = robotHold.pick(st(20), 50);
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
        if (ret >= target || *end == SimEnd::StopSearch || buf.altPredictionEvery > 0) {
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
        if (ret >= target || *end == SimEnd::StopSearch || quickScore || buf.altPredictionEvery > 0) {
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
        int* landed, bool requireFullSurvival, int preferredDelay) {
        marginUsed = false;
        using clock = std::chrono::steady_clock;
        auto start = clock::now();
        double budget = searchBudget();
        int target = requireFullSurvival ? horizon : std::min(horizon, base + st(12));
        dbgBestK = 0;
        dbgBestRet = -1;
        if (requireFullSurvival && preferredDelay > 0 && preferredDelay <= maxDelay) {
            SimEnd preferredEnd;
            int preferredRet = waveScore(layer, p1, p2, dual, preferredDelay, down, horizon, target, &preferredEnd);
            if (preferredEnd == SimEnd::StopSearch) {
                return 0;
            }
            if (preferredRet >= target && preferredEnd != SimEnd::StopSearch) {
                *landed = preferredRet;
                return preferredDelay;
            }
        }
        for (int k = 1; k <= maxDelay; ++k) {
            if (requireFullSurvival && k == preferredDelay) {
                continue;
            }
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

    int searchAlternateWave(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down,
        int horizon, int maxDelay, int base, int preferredDelay, int* landed, int smoothTarget) {
        int target = std::min(horizon, base + st(std::max(studio.altWaveMinGain, studio.altDirect ? 3 : 0)));
        using clock = std::chrono::steady_clock;
        auto start = clock::now();
        double budget = searchBudget();
        dbgBestK = 0;
        dbgBestRet = base;

        int bestDelay = 0;
        int bestScore = target - 1;
        std::vector<int> safeDelays;
        std::vector<std::pair<int, int>> partial;
        auto consider = [&](int delay) {
            SimEnd end;
            int score = waveScore(layer, p1, p2, dual, delay, down, horizon, horizon, &end);
            if (score > dbgBestRet) {
                dbgBestRet = score;
                dbgBestK = delay;
            }
            if (end == SimEnd::StopSearch || score < target) {
                return false;
            }
            if (score < horizon) {
                partial.emplace_back(delay, score);
            }
            if (score >= horizon) {
                safeDelays.push_back(delay);
                if (bestScore < horizon) {
                    bestDelay = delay;
                    bestScore = horizon;
                }
                return static_cast<int>(safeDelays.size()) >= studio.altSafeKeep;
            }
            if (score > bestScore) {
                bestDelay = delay;
                bestScore = score;
            }
            return false;
        };

        std::vector<int> order;
        for (int delay = 1; delay <= maxDelay; ++delay) {
            order.push_back(delay);
        }
        if (smoothTarget >= 1) {
            std::stable_sort(order.begin(), order.end(), [smoothTarget](int a, int b) {
                return std::abs(a - smoothTarget) < std::abs(b - smoothTarget);
            });
        }
        else if (preferredDelay > 0 && preferredDelay <= maxDelay) {
            order.erase(std::remove(order.begin(), order.end(), preferredDelay), order.end());
            order.insert(order.begin(), preferredDelay);
        }
        bool enough = false;
        for (int delay : order) {
            if (enough || clickOverTime()) break;
            enough = consider(delay);
            if (!enough && std::chrono::duration<double, std::milli>(clock::now() - start).count() > budget) {
                say("alternate wave search budget hit at +{}t", delay);
                break;
            }
        }

        if (safeDelays.empty() && partial.size() >= 2 && !clickOverTime()) {
            ensureHazards(layer);
            auto hitbox = p1->getObjectRect();
            int pickedDelay = bestDelay;
            int pickedScore = bestScore;
            float pickedRoom = -1.f;
            for (auto const& [delay, score] : partial) {
                if (clickOverTime()) break;
                auto path = recordRun(layer, p1, p2, dual, delay, down, 1, -1);
                if (path.size() < static_cast<size_t>(delay)) continue;
                CCPoint at = path[static_cast<size_t>(std::max(0, delay - 1))];
                float room = std::min(10.f, pointClearance(at, hitbox.size.width * 0.5f, hitbox.size.height * 0.5f));
                if (room > pickedRoom + 0.5f || (std::abs(room - pickedRoom) <= 0.5f && score > pickedScore)) {
                    pickedRoom = room;
                    pickedDelay = delay;
                    pickedScore = score;
                }
            }
            if (pickedRoom >= 0.f && buf.explain && pickedDelay != bestDelay) {
                say("alternate wave: +{}t keeps {:.0f} units of room (the longest survivor +{}t was closer)", pickedDelay, pickedRoom, bestDelay);
            }
            bestDelay = pickedDelay;
            bestScore = pickedScore;
        }
        if (safeDelays.size() >= 2) {

            float unit = (311.58f / 240.f) * (std::abs(p1->m_playerSpeed) / 0.9f);
            float bias = static_cast<float>(studio.clickBias) * unit;
            int chosen = safeDelays.front();
            int chosenSlack = -1;
            // slack only counts up to 2 (the bucket below), so wider shifts cannot change the pick
            int const levels = std::min(static_cast<int>(studio.altRoomLevels), 2);
            for (int delay : safeDelays) {
                int slack = 0;
                for (int level = 1; level <= levels && !clickOverTime(); ++level) {
                    float shift = 0.5f * static_cast<float>(level) * unit;
                    bool ok = true;
                    for (float offset : { bias + shift, bias - shift }) {
                        buf.ghostShiftX = offset;
                        SimEnd slackEnd;
                        int route = waveScore(layer, p1, p2, dual, delay, down, horizon, horizon, &slackEnd);
                        buf.ghostShiftX = 0.f;
                        if (route < horizon || slackEnd == SimEnd::StopSearch) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) break;
                    slack = level;
                }

                int bucket = std::min(slack, 2);
                if (bucket > chosenSlack) {
                    chosen = delay;
                    chosenSlack = bucket;
                }
                // a later delay has to be strictly better to win, and none can beat the cap
                if (chosenSlack >= levels) break;
            }
            bestDelay = chosen;
            bestScore = horizon;
            if (buf.explain) {
                say("alternate wave: {} corrections survive, +{}t has the most room ({} steps)", safeDelays.size(), chosen, chosenSlack);
            }
        }
        if (bestDelay > 0) {
            *landed = bestScore;
            return bestDelay;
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
        int releaseAfter, int base, int* landed, bool needFull, int preferredDelay) {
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
        if (needFull && preferredDelay > 0 && preferredDelay <= maxDelay) {
            SimEnd preferredEnd;
            int preferredRet = simulateOrbs(layer, p1, p2, dual, preferredDelay, down, horizon, releaseAfter, target, &preferredEnd);
            if (preferredEnd == SimEnd::StopSearch) {
                return 0;
            }
            if (preferredRet >= target) {
                *landed = preferredRet;
                return preferredDelay;
            }
        }
        if (longDelayBypass && !anyWave) {
            return searchLongRange(layer, p1, p2, dual, down, horizon, maxDelay, releaseAfter, target, landed, overBudget);
        }
        int lastFail = 0;
        bool sweptAll = true;   // false when the sweep was cut short: nothing is gained by filling its gaps then
        for (int k = 1; k <= maxDelay; k = anyWave ? k + 1 : nextDelay(k, maxDelay)) {
            if (needFull && k == preferredDelay) {
                continue;
            }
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
