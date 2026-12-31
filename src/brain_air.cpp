#include "click.hpp"
#include "air_way.hpp"
#include "practice_fix.hpp"

// THE UFO AND THE SWING: icons that live from the next flap. "It lives for the whole look" is not enough, there has to be a way on with your next click.
// Both are known by arithmetic first (air_way.cpp; the UFO since v1.0.31), then by the ghost (ufoScore, flapLive: engine_search.cpp, engine_next.cpp).
// Each has its own brain; what they have in common stands in "flap" and "wayFirst" only.

namespace synca {

    namespace {
        int score(Click const& c, int k, int target, SimEnd* end) {
            return ufoScore(c.layer, c.p1, c.p2, c.dual, k, c.horizon, c.hold, target, end);
        }
        int search(Click const& c, int base, int* landed) {
            return searchTwoPass(c.horizon, c.most, base, landed, [&](int k, int target, SimEnd* e) { return score(c, k, target, e); }, true);
        }

        void flap(Click& c, Look& l) {
            bool calm = c.changed && buf.rapid < buf.spamStreak;
            l.air = calm ? airScore(c.layer, c.p1, c.p2, c.dual, 0, c.horizon, c.hold, &l.end) : -1;
            l.base = l.air >= 0 ? l.air : score(c, 0, c.horizon, &l.end);
            buf.captureKiller = false;
            l.usesOrb = buf.orbUsedTick >= 0 && buf.orbUsedTick <= st(2);
            l.orbKnown = true;
            if (!calm || l.base < c.horizon || l.usesOrb || buf.ghostHitPortal || buf.simAborted || l.end == SimEnd::StopSearch) return;
            if (l.air < 0) l.base = flapLive(c.layer, c.p1, c.p2, c.dual, 0, c.horizon, c.hold);
            if (l.base < c.horizon && buf.explain) say("it lives the {}t look, but no next click gets it further than that", c.horizon);
            if (l.base >= c.horizon && flapSoft) {
                l.flapWish = true;
                l.base = c.horizon - 1;
                if (buf.explain) say("there is a way on after it, but not with your next click where you usually make it ({}t later)", nextNow.next);
            }
        }

        // which timing keeps the most room for your next clicks
        void wayFirst(Click& c, Look& l) {
            airGoal = c.airPick = -1;
            if (!nextOff && c.changed && buf.smart && !c.dual && buf.rapid < buf.spamStreak && !buf.lowLatency && !g_p2.active) {
                auto next = air::nextOf(c.p1, true);
                auto before = std::chrono::steady_clock::now();
                c.airPick = air::pick(c.layer, c.p1, c.dual, true, std::min(c.most, st(40)), next, pfix::pressNear(c.p1, true).press);
                if (c.airPick >= 0) airGoal = tickCount + c.airPick;
                clickStart += std::chrono::steady_clock::now() - before;   // (the ghost still gets its time to try that one)
                if (buf.explain && c.airPick != -1) {
                    auto way = air::after(c.layer, c.p1, c.dual, true, 0, next);
                    say("the way ahead: {}t without another click, {} of {}t with more of them, room for your next click {}t{} -> {}", way.alone, way.reach, way.look, way.room,
                        next.count > 0 ? fmt::format(" (usually {}t later)", next.first()) : std::string(), c.airPick < 0 ? std::string("no timing gets any further")
                        : c.airPick == 0 ? std::string("right as it is") : fmt::format("+{}t is better", c.airPick));
                }
            }
            flap(c, l);
        }
    }
    // THE WAY AHEAD (v1.0.31), for the ship, the UFO and the swing. "Some turn a few ticks before the crash would still save it" let nearly every ship
    // click through, and nobody makes that turn. Now a click waits until your next ones, made where you usually make them, get the icon through.
    bool wayPlans(Click const& c) {
        bool mine = (c.p1->m_isShip && air::ship) || (c.p1->m_isSwing && (air::direct & 1) && buf.swingSmart) || (c.p1->m_isBird && air::ufo && (air::direct & 2) && buf.ufoSmart);
        return mine && !nextOff && air::on && !c.p2 && !c.wave && buf.smart && !g_p2.active && !buf.train && !buf.lowLatency && !pathFollowActive() && (buf.rapid < buf.spamStreak || (c.p1->m_isShip && c.spamHelps));
    }
    Go stage::airWay(Click& c) {
        bool ship = c.p1->m_isShip;
        if (!c.changed || (!ship && !c.down) || !wayPlans(c) || memorySaysSkip(sliceOf(c.p1))) return Go::Next;
        Who const who = whoOf(c);
        auto next = air::nextOf(c.p1, c.down);
        int k = air::pick(c.layer, c.p1, c.dual, c.down, std::min(c.most, st(40)), next, ship ? -1 : pfix::pressNear(c.p1, true).press);
        auto way = k >= 0 ? air::after(c.layer, c.p1, c.dual, c.down, k, next) : air::Way {};
        if (buf.explain && k == -2) say("the way ahead: no timing gets it much further");
        if (!way.known) return Go::Next;
        SimEnd e;
        // (what a slope or an orb on the way does: only the ghost knows)
        int length = way.vague >= 0 ? std::clamp(way.vague + st(30), st(30), st(100)) : std::clamp(way.alone - st(3), st(6), st(60));
        bool there = simulateOrbs(c.layer, c.p1, c.p2, c.dual, k, c.down, length, ship ? -1 : c.hold, length, &e) >= length && !buf.simAborted;
        buf.simAborted = false;
        if (buf.explain) say("the way ahead: {}t without another click, {} of {}t with more of them, room for your next click {}t{}{}", way.alone, way.reach, way.look, way.room,
            next.count > 0 ? fmt::format(" (usually {}t later)", next.first()) : std::string(), (way.vague >= 0 ? fmt::format(", unknown from {}t on (a slope or an orb)", way.vague) : std::string()) + (there ? "" : ", but the ghost says no"));
        if (!there) return Go::Next;
        if (k == 0) {
            if (c.down) clickPassed();
            return let(c, who, "the way ahead is open as it is");
        }
        noteSave(c.layer, k);
        clickSaved(k, -1, false);
        say("SAVED {} +{}t ({:g}f)  the way ahead: {} of {}t", c.down ? "press" : "release", k, k * TICK, way.reach, way.look);
        return save(c, who, k, fmt::format("your next clicks get it through then ({} of {}t looked at)", way.reach, way.look));
    }

    Brain const UFO { Who::Ufo, score, search, wayFirst };
    Brain const SWING { Who::Swing, score, search, wayFirst };
}
