#include "click.hpp"
#include <array>

// THE HOLD SEARCH: a press that dies as you made it is held back while the search goes on.
//
// The old search had to be done inside the click. At 480 fps that is 1.25 ms, about one ghost run in a crowded level: it never got as far
// as the edge of a platform, and a 1 or 2 tick jump was lost although the time to find it was there (the press waits for the edge anyway).
// Here the click only does what fits. If that is not enough the press waits in the queue, and every physics tick looks at a few more
// timings, from the real state of that tick. Both ends are looked at first: the ticks right after your click (most saves are there) and the
// last ticks before the ground ends or the icon would crash (that is where the frame perfects are). Then everything in between.
//
// A timing is good when the ghost lands and stands (simulate). In a dual both icons have to: the press waits for the tick that suits both.

namespace synca {

    namespace {
        // WEAK: it lands but dies right after it (a pit in front of a wall), or only with another robot hold than yours
        enum : signed char { UNKNOWN = 0, DEAD = 1, GOOD = 2, WEAK = 3 };
        constexpr int HOLD_MAX = 512;

        struct Hold {
            bool on = false;
            bool dual = false, robot = false, spider = false, centre = false, flaps = false;
            bool orb = false;       // an orb press: only timings that use an orb count, the first one that works is taken
            int patience = HOLD_MAX;   // with nothing good found by then it goes out
            int orbFrom = 0;        // the first tick the icon touches it
            bool distant = false;       // the orb is a long way off: nothing to look at yet, only the way there
            bool aimed = false;     // (the way there was run again when it came near)
            bool doomed = false;    // as made it lands where nothing gets it out (engine_landing.cpp)
            bool dash = false;      // a dash orb: the length of the hold matters
            bool usedOrb = false;
            bool anyHold = false;   // robot: no timing works with your usual hold, the other holds are tried too
            int firstTick = 0;      // the physics tick a press without any delay goes into
            int last = 0;           // the last timing worth a look
            int edge = -1;          // ticks until the ground ends (-1 = it does not)
            int anchor = 0;         // where the search from the back begins
            int crash = -1;         // the tick the icon crashes in when nothing is pressed (-1 = not within the look)
            double cost = 0.0;      // what one timing costs lately (ms)
            int horizon = 0, releaseAfter = -1, base = 0;
            int slice = 0, click = -1, clickDualKind = -1, ledge = -1;
            int queuedAt = 0;
            int runs = 0;
            double spent = 0.0, debt = 0.0;
            std::string tag;
            std::array<signed char, HOLD_MAX> state {};
            std::array<short, HOLD_MAX> life {};
            std::array<bool, HOLD_MAX> vague {};    // it may live longer than that: the look was cut short
            std::array<short, HOLD_MAX> claim {};   // how long the ghost really lived in a good run (until it stood)
        };
        Hold g;

        int scoreAt(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int delay, SimEnd* end) {
            struct LookOn {
                LookOn() { simLookOn = st(g.cost > 2.5 ? 8 : 24); quickScore = g.robot && !g.anyHold; }
                ~LookOn() { simLookOn = 0; quickScore = false; }
            } lookOn;
            if (g.orb) {
                bool used = false;
                int ret = orbTry(layer, p1, p2, g.dual, delay, g.horizon, g.releaseAfter, &used, end);
                simWeak = orbSoft;
                g.usedOrb = used;
                return used ? ret : std::min(ret, g.horizon - 1);
            }
            if (g.flaps) {
                if (int air = airScore(layer, p1, p2, g.dual, delay, g.horizon, g.releaseAfter, end); air >= 0) {
                    simWeak = flapSoft && air >= g.horizon;
                    return air;
                }
            }
            int ret = g.robot  ? robotScore(layer, p1, p2, g.dual, delay, g.horizon, g.horizon, end)
                    : g.spider ? spiderScore(layer, p1, p2, g.dual, delay, g.horizon, g.releaseAfter, g.horizon, end)
                    : g.flaps && nextNow.next < 0 ? ufoScore(layer, p1, p2, g.dual, delay, g.horizon, g.releaseAfter, g.horizon, end)
                               : simulateOrbs(layer, p1, p2, g.dual, delay, true, g.horizon, g.releaseAfter, g.horizon, end);
            if (g.flaps && ret >= g.horizon && !buf.simAborted && !buf.ghostHitPortal && *end != SimEnd::StopSearch) {
                ret = flapLive(layer, p1, p2, g.dual, delay, g.horizon, g.releaseAfter);
                if (flapSoft) simWeak = true;
            }
            if (g.robot && !g.anyHold && ret >= g.horizon && !simWeak && *end != SimEnd::StopSearch && !buf.simAborted && !buf.ghostHitPortal &&
                !robotSteady(layer, p1, p2, g.dual, delay, g.horizon)) simWeak = true;
            if (ret >= g.horizon || *end == SimEnd::StopSearch) return ret;
            ret = liveOn(layer, p1, p2, g.dual, delay, true, g.horizon, g.robot ? robotUsedHold : g.releaseAfter, ret);
            if (ret >= g.horizon && liveTight) {
                simWeak = true;
                return ret;
            }
            if (g.robot && ret < g.horizon && !buf.simAborted) {
                ret = robotOrbOn(layer, p1, p2, g.dual, delay, g.horizon, ret);
                if (robotByOrb) return ret;
            }
            if (g.robot && !g.anyHold && ret >= g.horizon && !buf.simAborted && !robotSteady(layer, p1, p2, g.dual, delay, g.horizon)) simWeak = true;
            return ret;
        }

        // the first good stretch that is not over yet
        bool stretch(int now, int& from, int& to) {
            for (int i = std::max(0, now); i <= g.last; ++i) {
                if (g.state[i] != GOOD) continue;
                from = to = i;
                while (from > 0 && g.state[from - 1] == GOOD) --from;
                while (to < g.last && g.state[to + 1] == GOOD) ++to;
                return true;
            }
            return false;
        }

        // the timing to use as far as it is known: the first tick of a 1 or 2 tick window, a little inside a wider one
        // (nothing good: the last tick of a weak stretch, so the search has the most time to find something better)
        int nextTry(int now);
        int pickAt(int now) {
            int from, to;
            if (!stretch(now, from, to)) {
                if (g.doomed && nextTry(now) < 0) return now;   // (nothing better anywhere: no wait for nothing)
                for (int i = std::max(0, now); i <= g.last; ++i) {
                    if (g.state[i] != WEAK) continue;
                    if (g.orb) return i;
                    while (i < g.last && g.state[i + 1] == WEAK) ++i;
                    return i;
                }
                return -1;
            }
            if (g.orb) return std::clamp(from <= g.orbFrom || to == from ? from : from + 1, std::max(from, now), to);   // (the first touch that works)
            int inside = to - from < 2 ? 0 : g.centre ? std::min((to - from) / 2, st(4)) : 1;
            return std::clamp(from + inside, std::max(from, now), to);
        }

        int firstUnknown(int from, int to, int step = 1) {
            for (int i = std::max(0, from); i <= std::min(to, g.last); i += step) if (g.state[i] == UNKNOWN) return i;
            return -1;
        }

        int lastUnknown(int from, int to) {
            for (int i = std::min(to, g.last); i >= std::max(0, from); --i) if (g.state[i] == UNKNOWN) return i;
            return -1;
        }

        int widestGap(int now) {
            int best = -1, length = 0;
            for (int i = std::max(0, now); i <= g.last;) {
                int end = i;
                while (end <= g.last && g.state[end] == UNKNOWN) ++end;
                if (end - i > length) {
                    length = end - i;
                    best = i + length / 2;
                }
                i = end + 1;
            }
            return best;
        }

        // A press that dies in the crash you would have without it came too late; every other one that dies came too early (it lands in
        // something). The good timings are between the last "too early" and the first "too late": the middle of that is looked at first.
        int between(int now) {
            int early = -1, late = g.last + 1;
            for (int i = 0; i <= g.last; ++i) {
                if (g.state[i] != DEAD) continue;
                if (g.crash > 0 && i + g.life[i] >= g.crash - st(2) && i + g.life[i] <= g.crash + st(6)) {
                    late = std::min(late, i);
                    break;
                }
                early = i;
            }
            early = std::max(early, now - 1);
            if (late - early < 2) return -1;
            int middle = (early + late) / 2;
            for (int off = 0; off < late - early; ++off) {
                for (int i : { middle - off, middle + off }) {
                    if (i > early && i < late && i >= now && g.state[i] == UNKNOWN) return i;
                }
            }
            return -1;
        }

        // which timing to look at next; -1 = everything that matters is known
        int nextTry(int now) {
            int from, to;
            if (stretch(now, from, to)) {
                if (from - 1 >= now && g.state[from - 1] == UNKNOWN) return from - 1;
                if (g.orb) return to == from && to < g.last && g.state[to + 1] == UNKNOWN ? to + 1 : firstUnknown(std::max(now, from - st(3)), from - 1);
                if (to + 1 <= g.last && g.state[to + 1] == UNKNOWN && to - from < st(9)) return to + 1;
                return firstUnknown(now, from - 1);   // an earlier window is closer to your click
            }
            if (g.orb) {   // every third one first (no window worth having is narrower for long), then what is left
                // (v1.0.28: the thirds stay where they are while the click waits. Counted from "now" a slow search only ever looked at this very tick and
                // did not see the place after which the click is worth nothing)
                int start = std::max(now, g.orbFrom);
                if (orbGrid) start = g.orbFrom + (start - g.orbFrom + 2) / 3 * 3;
                int i = firstUnknown(start, g.last, 3);
                return i >= 0 ? i : firstUnknown(std::max(now, g.orbFrom), g.last);
            }
            // in turns: right after your click, back from the edge, and the middle of the widest stretch nobody looked at yet
            int near8 = firstUnknown(now, st(8));
            int back = lastUnknown(std::max(now, g.anchor - st(12)), g.anchor);
            int middle = between(now);
            if (middle < 0) middle = widestGap(now);
            int order[3] = { back, middle, near8 };
            for (int n = 0; n < 3; ++n) {
                int i = order[(g.runs + n) % 3];
                if (i >= 0) return i;
            }
            return firstUnknown(now, g.last);        }

        // false = the time ran out in the middle of the run, nothing is known about this timing
        bool look(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, int i) {
            SimEnd end = SimEnd::Ok;
            buf.simAborted = dashShort = false;
            int ret = scoreAt(layer, p1, p2, i - now, &end);
            g.vague[i] = dashShort && ret < g.horizon;
            ++g.runs;
            if (buf.simAborted) {
                buf.simAborted = false;
                return false;
            }
            if (end == SimEnd::StopSearch) {   // the icon does not get that far without a press
                g.state[i] = DEAD;
                g.life[i] = 0;
                g.last = std::min(g.last, i - 1);
                g.anchor = std::min(g.anchor, g.last);
                return true;
            }
            // a press that would go into an orb your own click does not touch is not the jump you made
            bool wrongOrb = !g.orb && buf.orbSafety && buf.orbUsedTick >= i - now && buf.orbUsedTick <= i - now + st(2);
            g.state[i] = ret < g.horizon || wrongOrb ? DEAD : simWeak || g.anyHold ? WEAK : GOOD;
            // ROBOT: dies soon with your usual hold, but would live a good while with a little longer one: the release can still see to that (click_judge.cpp,
            // higher()). It stays a second choice, but it must not go by unused for a wait that ends behind the platform.
            if (robotHigher && !nextOff && g.robot && !g.orb && !g.anyHold && g.state[i] == DEAD && !wrongOrb && ret < st(40)) {
                SimEnd e = SimEnd::Ok;
                int longer = simulateOrbs(layer, p1, p2, g.dual, i - now, true, g.horizon, robotUsedHold + st(8), g.horizon, &e);
                if (!buf.simAborted && e != SimEnd::StopSearch && longer >= ret + st(24)) ret = std::min(longer, g.horizon - 1);
                buf.simAborted = false;
            }
            g.life[i] = static_cast<short>(std::min(ret, 30000));
            g.claim[i] = static_cast<short>(std::clamp(buf.simTick - (i - now), 0, 30000));
            return true;
        }

        // v1.0.23: a click that lives for a good while the way you made it, nothing better found yet, and the next timings are known to die much sooner:
        // it has to go before that. A black orb you clicked right was held while the search went on and went out late, down behind the block.
        // v1.0.31: the same for a timing the search found on the way. One that lives five times as long as your click went by, unused, while the search looked for
        // one that lives the whole look, and then it was too late for any.
        int drop(int now) {
            int until = g.life[0] >= st(60) ? g.life[0] : -1;
            if (cliffNow && now > 0 && g.state[now] == DEAD && !g.vague[now] && g.life[now] >= std::max(st(60), g.base + st(30))) until = std::max(until, now + g.life[now]);
            if (until < 0) return -1;
            for (int k = std::max(now + 1, g.orb ? g.orbFrom : 0); k <= std::min(now + std::max(1, st(3)), g.last); ++k) {
                if (g.state[k] != UNKNOWN && !g.vague[k]) return g.state[k] == DEAD && k + g.life[k] < until - st(4) ? k : -1;
            }
            return -1;
        }
        bool cliff(int now) { return drop(now) >= 0; }

        // v1.0.31: a jump that works on two ticks only lies right in front of such a drop. The ticks up to it are looked at before the click is given up.
        void upTo(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now) {
            if (!cliffNow) return;
            for (int k = drop(now), i = now + 1; i < k; ++i) {
                if (g.state[i] != UNKNOWN) continue;
                if (!look(layer, p1, p2, now, i) || g.state[i] == GOOD) return;
            }
        }

        // everything was looked at with your usual robot hold and nothing works: once more with the other holds
        void otherHolds(int now) {
            if (!g.robot || g.anyHold || g.last <= now) return;
            int from, to;
            if (stretch(now, from, to) || pickAt(now) >= 0 || nextTry(now) >= 0) return;
            g.anyHold = true;
            for (int i = std::max(1, now); i <= g.last; ++i) g.state[i] = UNKNOWN;
        }

        // as many timings as fit (at least one)
        void lookFor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, double ms) {
            auto start = std::chrono::steady_clock::now();
            auto elapsed = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
            double one = 0.0;
            for (int tries = 0; tries < 400; ++tries) {
                int i = nextTry(now);
                if (i < 0 || (tries > 0 && elapsed() + one * 0.8 > ms)) break;
                double before = elapsed();
                if (!look(layer, p1, p2, now, i)) break;
                one = std::max(one * 0.7, elapsed() - before);
                g.cost = one;
            }
            g.spent += elapsed();
        }

        // the queued press (and everything behind it) moves so that the press goes out in "left" ticks
        void retime(int left, int total) {
            queueShift(left);
            buf.shift = total;
        }

        // nothing survives: the timing that lives clearly longer than your own click, if it is close, else -1
        int bestEffort(int now) {
            int best = -1;
            if (g.orb) {   // waiting has to pay for itself: it lives clearly longer after that click
                int score = 0;
                for (int i = std::max(1, now); i <= g.last; ++i) {
                    if (g.state[i] != DEAD || g.life[i] < g.base + st(8) || g.life[i] * 4 - i <= score) continue;
                    score = g.life[i] * 4 - i;
                    best = i;
                }
                return best;
            }
            if (!buf.bestEffort || g.base > st(32)) return -1;
            for (int i = std::max(1, now); i <= std::min(g.last, st(24)); ++i) {
                if (g.state[i] == DEAD && g.life[i] >= g.base + st(8) && (best < 0 || g.life[i] >= g.life[best])) best = i;
            }
            return best;
        }

        int windowSize(int at) {
            int from, to;
            if (g.state[at] != GOOD || !stretch(at, from, to)) return -1;
            bool closed = (from == 0 || g.state[from - 1] == DEAD) && (to == g.last || g.state[to + 1] == DEAD);
            return closed ? to - from + 1 : -1;
        }

        // A far orb comes near: the way there once more, from where the icon really is now (a moving orb, a block in the way). false = no orb any more
        bool aim(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now) {
            int length = g.last - now + st(12);
            bool click = buf.orbClick, after = buf.orbAfterFirst;
            buf.skipPress = true;
            buf.orbClick = buf.orbAfterFirst = false;
            SimEnd end;
            simulate(layer, p1, p2, g.dual, 0, true, length, -1, length, &end);
            buf.skipPress = false;
            buf.orbClick = click;
            buf.orbAfterFirst = after;
            if (buf.simAborted) {   // no time: the first run counts
                buf.simAborted = false;
                return true;
            }
            if (buf.firstOrbTick < 0) return false;
            g.orbFrom = now + std::max(buf.firstOrbTick - 1, 0);
            g.last = std::clamp(now + std::max(buf.firstRingLeave + 2, buf.firstOrbTick + st(6)), g.orbFrom, HOLD_MAX - 2);
            for (int i = 0; i < HOLD_MAX; ++i) g.state[i] = i < g.orbFrom ? DEAD : UNKNOWN;
            g.patience = g.orbFrom + st(usPerGhostTick() <= 25.0 ? 12 : 4);
            return true;
        }

        void retime(int left, int total);
        void sent(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int at, bool effort);

        // the orb this press waited for is not coming (you landed, a portal, the orb is gone). Still held: it goes out now. A tap you made long
        // ago is dropped instead: sent now it would be a jump you did not ask for.
        void noOrb(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, char const* why) {
            if (buf.queue.size() >= 2 && !buf.queue[1].down) {
                say("ORB press dropped after {}t: {}", now, why);
                for (int i = 0; i < 2; ++i) {
                    queueWhy(0, why);
                    queueDrop((char)104);
                }
                buf.shift = 0;
                g.on = false;
                queueShift(0);
                return;
            }
            say("ORB press sent after {}t: {}", now, why);
            retime(0, now);
            sent(layer, p1, p2, std::clamp(now, 0, HOLD_MAX - 1), false);
        }

        void sent(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int at, bool effort) {
            g.on = false;
            {
                int size = windowSize(at);
                bool lives = g.state[at] == GOOD || g.state[at] == WEAK;
                queueWhy(0, lives ? fmt::format("it died in {}t as made; this one lives{}{}", g.base, size > 0 ? fmt::format(", the window is {}t", size) : std::string(), g.dual ? ", for both icons" : "")
                    : effort ? fmt::format("nothing lives the whole look, this one lives longest ({}t instead of {}t)", g.life[at], g.base) : fmt::format("no timing lives ({} looked at), it went out after {}t", g.runs, at));
            }
            int kind = clickNow, kindDual = clickDual, ledge = clickLedgeTicks;
            clickNow = g.click;
            clickDual = g.clickDualKind;
            clickLedgeTicks = g.ledge;
            bool good = g.state[at] == GOOD || g.state[at] == WEAK;
            if (good || effort) {
                int window = windowSize(at);
                noteSave(layer, at);
                clickSaved(at, window, effort);
                say("{} press{} +{}t ({:g}f)  {}->{}  (held{}, {} timings, {:.1f} ms{}{}{})", g.orb ? "ORB" : "SAVED", g.tag, at, at * TICK, g.base, g.life[at],
                    g.dual ? " for both icons" : "", g.runs, g.spent, window > 0 ? fmt::format(", window {}t", window) : std::string(),
                    g.edge > 0 ? fmt::format(", {}t before the edge", g.edge - at) : std::string(), effort ? ", best effort" : "");
                if (good) notePrediction(g.claim[at], false, g.slice);
                else notePrediction(g.life[at], true, g.slice);
            }
            else {
                buf.lastNoSaveTick = tickCount;
                clickNoSave(false);
                say("no save: press{} dies in {}t (held {}t, no timing up to +{}t works, {} looked at, {:.1f} ms)", g.tag, g.base, at, g.last, g.runs, g.spent);
                if (buf.explain) {
                    std::string lives;
                    for (int i = 0; i <= std::min(g.last, 40); ++i) lives += g.state[i] == UNKNOWN ? std::string(" ?") : fmt::format(" {}", g.life[i]);
                    say("  ticks each timing lives:{}", lives);
                }
            }
            decided(layer, p1, p2, g.dual, 0, true, g.horizon, g.releaseAfter);
            if (pending.active && pending.tick == tickCount) {
                pending.slice = g.slice;
                pending.delay = good || effort ? at : 0;
            }
            clickNow = kind;
            clickDual = kindDual;
            clickLedgeTicks = ledge;
        }
    }

    bool holdActive() {
        return g.on;
    }

    void holdCancel() {
        g.on = false;
    }

    // SPAMMING TOWARDS A FAR ORB (v1.0.12). Every click used to queue behind the waiting one, so the orb got the first and the rest came late, one
    // after the other. There is one orb, so there is one press: the new click takes the place of the old one, and its release is the one that counts.
    bool holdOrbAgain(bool secondOrb) {
        if (!g.on || !g.orb || secondOrb || buf.queue.size() != 2 || !buf.queue[0].down || buf.queue[1].down) return false;
        if (g.orbFrom - (tickCount - g.firstTick) <= st(14)) return false;
        ledgerMark(buf.queue.back().id, (char)104);
        buf.queue.pop_back();
        auto& press = buf.queue.front();
        press.queuedAt = g.queuedAt = tickCount;
        press.planned = press.ticksLeft;
        if (buf.explain) say("orb: clicked again on the way there, the waiting press stays one press");
        return true;
    }

    int holdLastTick() {
        return g.on ? std::max(1, g.last - (tickCount - g.firstTick)) : 1;
    }

    int holdOrbLength(int held) {
        if (!g.on || !g.orb || !g.distant || g.dash) return held;
        return std::min(held, st(30));   // (you held it because you were early: all of that behind the orb is a second jump on landing)
    }

    HoldResult holdStart(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, HoldRequest const& r) {
        g = Hold {};
        g.dual = r.dual && p2;
        g.robot = r.robot;
        g.spider = r.spider;
        g.flaps = r.flaps;
        g.orb = r.orb;
        g.orbFrom = r.orbFrom;
        g.distant = r.distant;
        g.dash = r.dash;
        g.doomed = r.doomed;
        g.centre = r.centre && !r.flaps;   // (between saws the first good moment, not the middle: you already made the click)
        g.horizon = r.horizon;
        g.releaseAfter = r.releaseAfter;
        g.base = r.base;
        g.slice = r.slice;
        g.tag = r.tag;
        g.click = clickNow;
        g.clickDualKind = clickDual;
        g.ledge = clickLedgeTicks;
        g.firstTick = tickCount + (r.early || rejudging ? 0 : 1);
        g.state[0] = DEAD;
        g.life[0] = static_cast<short>(std::min(r.base, 30000));

        // what happens without any press: where the ground ends and where the icon would crash
        int limit = std::clamp(r.maxDelay, 1, HOLD_MAX - 2);
        int look0 = std::min(std::max(limit, r.grow ? st(48) : 0) + 2, HOLD_MAX - 1);
        if (r.orb) {   // (alignOrb looked already: only while the icon touches the orb)
            g.last = std::clamp(r.orbTo, 1, HOLD_MAX - 2);
            for (int i = 1; i < std::min(r.orbFrom, HOLD_MAX); ++i) g.state[i] = DEAD;
        }
        else {
            std::vector<char> ground;
            bool orbClick = buf.orbClick;
            buf.recordGround = &ground;
            buf.skipPress = buf.runOn = true;
            buf.orbClick = false;
            SimEnd end;
            int lived = simulate(layer, p1, p2, g.dual, 0, true, look0, -1, look0, &end);
            buf.recordGround = nullptr;
            buf.skipPress = buf.runOn = false;
            buf.orbClick = orbClick;
            if (buf.simAborted) {
                buf.simAborted = false;
                lived = look0;
            }
            if (!g.dual && p1->m_isOnGround) {
                for (size_t t = 0; t < ground.size(); ++t) {
                    if (!ground[t]) {
                        g.edge = static_cast<int>(t);
                        break;
                    }
                }
            }
            if (r.grow && g.edge > limit && g.edge <= st(48)) limit = g.edge;
            g.last = lived < look0 ? std::min(limit, lived) : limit;
            g.crash = lived < look0 ? lived : -1;
            // v1.0.27: a flap in the air belongs to its moment. It was held for the whole window (84 ticks once, with a window of 120), long after the
            // time it would have lived for, and the click after it came late as well.
            if (flapCap && g.flaps && !p1->m_isOnGround) g.last = std::min(g.last, std::max(st(flapCap == 1 ? 40 : flapCap), std::min(r.base, st(48))));
        }
        // A wait for nothing makes it worse (v1.0.8). Only the jump off an edge has a moment worth waiting for blindly.
        bool quick = usPerGhostTick() <= 25.0;   // (the search gets through the timings in time: it may look at more of them)
        if (g.orb) g.patience = r.orbNow ? st(quick ? 14 : nextNow.next >= 0 ? 10 : 6) : std::max(r.orbFrom, 1) + st(quick ? 12 : 4);
        else if ((g.flaps || g.robot) && !nextOff) g.patience = g.edge > 0 && g.robot ? std::max(st(10), std::min(g.edge, quick ? HOLD_MAX : st(24))) : st(10);
        // v1.0.28: a jump that already lives for a while was held to the edge of the platform (27 ticks, into the saw at its end) although every later
        // timing died sooner. Your next click comes before that crash: it waits a moment for something better and goes.
        if (g.robot && !nextOff && robotCalm > 0 && r.base >= st(36)) g.patience = std::min(g.patience, st(robotCalm));
        if (r.fallback) g.last = std::min(g.last, st(16));   // (your click lives: never far away from it)
        g.anchor = g.edge > 0 ? std::min(g.edge, g.last) : g.last;
        // a click that already took its time leaves the rest to the next ticks, unless there are hardly any left
        bool full = g.distant || (clickMs() > buf.budgetMs && g.last > st(5));
        if (g.last < 1) return HoldResult::Nothing;

        if (!full && r.learned > 0 && r.learned <= g.last && g.state[r.learned] == UNKNOWN && !look(layer, p1, p2, 0, r.learned)) g.state[r.learned] = UNKNOWN;
        if (!full) lookFor(layer, p1, p2, 0, std::max(0.0, buf.budgetMs - clickMs()));

        if (!r.fallback) otherHolds(1);
        if (!r.fallback && pickAt(1) < 0) upTo(layer, p1, p2, 0);
        int pick = pickAt(1);
        bool more = nextTry(1) >= 0;
        if (r.fallback) {   // the click is fine as it is: only a timing that is known to be better, never a wait to look for one
            int from, to;
            if (!stretch(1, from, to)) return HoldResult::Nothing;
            more = false;
        }
        if (pick < 0 && !more) {
            pick = bestEffort(1);
            if (pick < 0) {
                // for the "no save" line of the log
                dbgBestK = 1;
                for (int i = 1; i <= g.last; ++i) if (g.life[i] > g.life[dbgBestK]) dbgBestK = i;
                dbgBestRet = g.life[dbgBestK];
                return HoldResult::Nothing;
            }
        }
        if (pick < 0 && (g.patience <= 0 || cliff(0))) {
            pick = bestEffort(1);
            if (pick < 0) {
                if (buf.explain) say("it dies in {}t and nothing better was found in time: it goes out as you made it ({} timings looked at)", g.base, g.runs);
                return HoldResult::Nothing;
            }
            more = false;
        }
        if (pick < 0) pick = g.last;
        if (buf.explain && more) say("held: press{} dies in {}t, {} timings looked at so far, the search goes on while it waits (up to +{}t)", g.tag, g.base, g.runs, g.last);
        buf.shift = pick;
        queueInput(pick - r.early, true);
        g.queuedAt = tickCount;
        g.on = true;
        return HoldResult::Held;
    }

    // once a physics tick, before the queue is sent
    void holdTick(PlayLayer* layer) {
        if (!g.on || g_p2.active) return;
        auto* p1 = layer->m_player1;
        if (buf.queue.empty() || !buf.queue.front().down || buf.queue.front().queuedAt != g.queuedAt || !p1) {
            g.on = false;   // somebody else took the queue over
            return;
        }
        auto* p2 = g.dual ? layer->m_player2 : nullptr;
        int now = tickCount - g.firstTick;
        if (now < 0) return;
        if (g.distant && !g.aimed) {
            if (p1->m_isOnGround || (p2 && p2->m_isOnGround)) return noOrb(layer, p1, p2, now, "you landed before the orb");
            if (isFlying(p1) || (p2 && isFlying(p2))) return noOrb(layer, p1, p2, now, "another gamemode");
            if (g.dual && (!p2 || !layer->m_gameState.m_isDualMode)) return noOrb(layer, p1, p2, now, "the dual ended");
            if (g.orbFrom - now > st(50)) return;
            ClickTimer look;
            buf.trackMovers = buf.predictMovers;
            bool there = aim(layer, p1, p2, now);
            buf.trackMovers = false;
            if (!there) return noOrb(layer, p1, p2, now, "the orb is not on your way any more");
            g.aimed = true;
            retime(g.last - now, g.last);
            return;
        }
        if (now > g.last || (g.dual && (!p2 || !layer->m_gameState.m_isDualMode)) || (!g.orb && (isFlying(p1) || (p2 && isFlying(p2))) != g.flaps)) {
            retime(0, now);
            sent(layer, p1, p2, std::clamp(now, 0, HOLD_MAX - 1), false);
            return;
        }

        ClickTimer timer;
        double slice = buf.light ? 0.7 : 1.25;
        int pick = pickAt(now);
        if (pick < 0 && g.cost > 1.5 && !buf.light) slice = 2.2;   // a crowded level and nothing found yet: a little more per tick
        double budget = buf.budgetMs;
        buf.budgetMs = slice;
        buf.trackMovers = buf.predictMovers;
        if (g.debt > 0.0) {
            g.debt = std::max(0.0, g.debt - slice);
        }
        else {
            double before = g.spent;
            // about to go: once more from the state it really goes out from (a moving object, a rounding)
            if (pick == now && g.runs > 0) {
                auto start = std::chrono::steady_clock::now();
                look(layer, p1, p2, now, now);
                g.spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            }
            else if (nextTry(now) >= 0) {
                lookFor(layer, p1, p2, now, slice);
            }
            g.debt = std::max(0.0, g.spent - before - slice);
            if (pickAt(now) < 0) upTo(layer, p1, p2, now);
            otherHolds(now);
            pick = pickAt(now);
        }
        // this very tick lives much longer than your click: is the next one worse? cliff() can only send it in time when that is known, so this look is
        // made also when the time of the last looks is not paid back yet
        if (cliffNext && !nextOff && pick < 0 && now > 0 && now < g.last && g.state[now] == DEAD && g.life[now] >= std::max(st(60), g.base + st(30)) && g.state[now + 1] == UNKNOWN) {
            look(layer, p1, p2, now, now + 1);
            pick = pickAt(now);
        }
        buf.trackMovers = false;

        bool effort = false;
        if (pick < 0 && nextTry(now) < 0) {
            pick = bestEffort(now);
            effort = pick >= 0;
            if (!effort) pick = now;
        }
        if (pick < 0 && (now >= g.patience || cliff(now))) {
            int best = bestEffort(now);
            pick = best >= 0 ? best : now;
            effort = best >= 0;
        }
        if (pick < 0) pick = std::max(now, g.last);
        retime(pick - now, pick);
        if (pick <= now) sent(layer, p1, p2, now, effort);
        buf.budgetMs = budget;
    }

}
