#include "click.hpp"
#include "practice_fix.hpp"
#include "spam.hpp"

// THE WAVE. Everything that is special about a wave press or release is decided here, in the order of the stages below (engine_intercept.cpp).
// What the stages use: the wall map and the corridors (engine_spam.cpp, spam_map.hpp), your own way (practice_fix.cpp), your rhythm and the wait for
// your next edge (engine_wavehold.cpp), the ghost searches (engine_wave.cpp).

namespace synca {

    namespace {
        // how long this edge may wait: a release has its own setting when there is one
        int mayWait(Click const& c) {
            return !c.down && studio.relRolled[0] > 0 ? st(studio.relRolled[0]) : st(combinedTicks(c.p1, c.p2));
        }
        void moreTime() {
            if (!buf.light && tickCount >= watchdogUntil) buf.budgetMs = std::max(buf.budgetMs, std::min(buf.userBudget, 3.0));
        }
        bool fast() {
            return yourCps() >= std::max(9, studio.spam[SM_WAVE].start) || waveTapsFast();
        }
        int score(Click const& c, int k, int target, SimEnd* end) {
            return waveScore(c.layer, c.p1, c.p2, c.dual, k, c.down, c.horizon, target, end);
        }
        int search(Click const& c, int base, int* landed) {
            return searchWave(c.layer, c.p1, c.p2, c.dual, c.down, c.horizon, c.most, base, landed);
        }
        void first(Click& c, Look& l) {
            l.base = waveScore(c.layer, c.p1, c.p2, c.dual, 0, c.down, c.horizon, c.horizon, &l.end);
        }
    }
    Brain const WAVE { Who::Wave, score, search, first };

    // v1.0.15 THE SPAM ASSIST (engine_spam.cpp): from your "starts at" clicks a second on it has the wave's edges
    Go stage::spamWave(Click& c) {
        if (!c.wave1 || rejudging || g_p2.active || buf.train) return Go::Next;
        if (!c.changed) return spam::driving() ? held(Who::Spam, "Full is flying") : Go::Next;
        auto whose = spam::onEdge(c.layer, c.p1, c.p2, c.dual, c.down);
        if (whose == spam::Edge::Held) return held(Who::Spam, "it goes out where the walls leave the most room");
        if (whose == spam::Edge::NotMine) return Go::Next;
        buf.sinceInput = 0;
        buf.shift = 0;
        return pass(c, Who::Spam, "right as it is");
    }

    // the direct input key: your own clicks, but never past the spam assist (v1.0.19: one press of that key took it away without a word)
    Go stage::directWave(Click& c) {
        if (!c.wave || !buf.waveDirectSpam || spam::driving()) return Go::Next;
        resetRhythm();
        refreshAutoTag();
        resetPending();
        return pass(c, Who::Direct, "direct input is on for the wave");
    }

    // the edge before this one still waits
    Go stage::waveBehind(Click& c) {
        if (!c.waveEdge) return Go::Next;
        if (!c.dual && !buf.queue.empty() && !waveHoldActive()) {
            int wait = pfix::waveFollow(c.down, mayWait(c));
            if (wait >= 0) {   // (it has its own place on your way)
                verdict(judgedId, Who::Practice, wait, "its own place on your way, behind the one before", true);
                queueInput(wait - c.early, c.down);
                return Go::Hold;
            }
        }
        if (!buf.queue.empty() && waveHoldFollow(c.down, c.early)) return held(Who::Behind, "it keeps its distance to the waiting one before it");
        return Go::Next;
    }

    // v1.0.26: fast wave clicks with the spam assist off are yours when you say so (the buffer has helped there since v1.0.23)
    Go stage::waveYours(Click& c) {
        if (!c.waveEdge || buf.fastWaveHelp || !buf.queue.empty() || !spam::offDuty() || !fast()) return Go::Next;
        buf.shift = 0;
        return pass(c, Who::You, "fast wave clicks are yours (Help fast wave clicks is off)");
    }

    // THE PRACTICE FIX (practice_fix.cpp): where this edge belongs is known from your own clicks here, however fast they come
    Go stage::practiceWave(Click& c) {
        if (!c.waveEdge || c.dual || !buf.queue.empty()) return Go::Next;
        moreTime();
        int at = pfix::waveWait(c.layer, c.p1, c.down, mayWait(c), spam::level(SM_WAVE) == spam::L_OFF || !c.spamHelps);
        if (at < 0) return Go::Next;
        if (at == 0) {
            decided(c.layer, c.p1, c.p2, c.dual, 0, c.down, fullWaveHorizon(c.mini), -1);
            return pass(c, Who::Practice, fmt::format("right on your way ({})", pfix::source()));
        }
        noteSave(c.layer, at);
        clickSaved(at, -1, false);
        say("SAVED {} +{}t ({:g}f)  {}: it waits for its place on your way", c.down ? "press" : "release", at, at * TICK, pfix::source());
        return hold(c, Who::Practice, at, fmt::format("its place on your way ({})", pfix::source()));
    }

    // v1.0.23: fast clicks in a death corridor used to count as a spam and went through untouched with the assist off
    Go stage::waveCorridor(Click& c) {
        if (!c.waveEdge || !buf.queue.empty() || !spam::offDuty() || st(combinedTicks(c.p1, c.p2)) <= 0) return Go::Next;
        bool corridor = fast() || spam::inCorridor(c.layer, c.p1, c.p2, c.dual);
        if (!corridor && !(spam::patternOn > 0 && spam::knowsPattern(c.p1, c.down))) return Go::Next;
        auto whose = spam::corridorEdge(c.layer, c.p1, c.p2, c.dual, c.down, !corridor);
        if (whose == spam::Edge::Held) return held(Who::Wave, corridor ? "tight corridor: it goes to the middle of its gap" : "your next clicks here are known: it goes where they fit best");
        if (whose == spam::Edge::NotMine) return Go::Next;
        decided(c.layer, c.p1, c.p2, c.dual, 0, c.down, fullWaveHorizon(c.mini), -1);
        buf.shift = 0;
        return pass(c, Who::Wave, corridor ? "tight corridor: right as it is" : "it fits your next clicks here as it is");
    }

    // THE WAVE HOLD (engine_wavehold.cpp): every controlled wave edge. The spam detector can be set as low as 1 CPS, so nearly all wave clicks were
    // treated as a spam. (v1.0.15: up to where the spam assist starts; in a dual it does not fly, a wave with another gamemode, at any speed)
    Go stage::waveHold(Click& c) {
        double upTo = std::max(9.0, static_cast<double>(studio.spam[SM_WAVE].start));   // (never given up before the assist starts)
        if (!c.waveEdge || !buf.queue.empty() || !((yourCps() < upTo && !waveTapsFast()) || (c.dual && c.spamHelps))) return Go::Next;
        int wait = mayWait(c);
        if (int cap = clickCapTicks(); cap > 0) wait = std::min(wait, cap);
        if (wait <= 0) return Go::Next;
        moreTime();
        int slice = sliceOf(c.p1), look = fullWaveHorizon(c.mini);
        c.horizon = look;
        c.hold = -1;
        if (holdSpotBroken(slice)) {
            say("memory: saves here failed before, input left alone");
            decided(c.layer, c.p1, c.p2, c.dual, 0, c.down, look, -1);
            pending.skipped = true;
            return pass(c, Who::Wave, "saves failed at this place before, it is left alone");
        }
        auto result = waveHoldStart(c.layer, c.p1, c.p2, c.dual, c.down, wait, look, c.early, slice, c.tag);
        if (result == WaveHoldResult::Held) return held(Who::Wave, "it dies as made: it waits until it fits your next edge");
        bool late = buf.simAborted;
        if (late && buf.explain) say("pass {}: the click budget ran out while predicting ({:.1f} ms of {:.1f}), the input stays yours", c.down ? "press" : "release", clickMs(), buf.budgetMs);
        return let(c, Who::Wave, late ? "no time left to look at it" : result == WaveHoldResult::Pass ? "it lives, or nothing would be better" : "nothing known against it");
    }

    // v1.85.3 WAVE PASS-THROUGH FIRST: a wave edge that already survives the whole look-ahead as you made it (no further input)
    // goes to the game untouched. In a tight part holding one way for the
    // whole look-ahead always dies, so this never steals the controlled spam's edges; in open parts your clicks stay 100% raw.
    Go stage::waveRaw(Click& c) {
        if (!c.wave || !c.changed || !buf.queue.empty() || g_p2.active || c.layer->m_isPlatformer || buf.train || buf.waveV46) return Go::Next;
        SimEnd end;
        int look = fullWaveHorizon(c.mini);
        int lived = simulateOrbs(c.layer, c.p1, c.p2, c.dual, 0, c.down, look, -1, look, &end);
        if (lived < look || end == SimEnd::StopSearch) return Go::Next;
        return pass(c, Who::Wave, fmt::format("it survives {}t as you made it", look));
    }
}
