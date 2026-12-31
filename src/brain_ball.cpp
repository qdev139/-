#include "click.hpp"
#include "air_way.hpp"
#include "practice_fix.hpp"

// THE BALL. First by arithmetic (air_way.cpp): is there a way on after this flip, with your next clicks where you usually make them? What the ghost says
// against it still counts. Everything it does not know goes to the search (click_judge.cpp, engine_hold.cpp).

namespace synca {

    namespace {
        void first(Click& c, Look& l) {
            l.base = plainScore(c, 0, c.horizon, &l.end);
        }
    }
    Brain const BALL { Who::Ball, plainScore, plainSearch, first };

    // BALL (v1.0.28), on the ground and in blue orbs (a ball that flies like a copter): "it dies in 86t" was only true because the ghost never
    // clicked again. A good click was held for something better that did not exist, and you came late to the next saw.
    Go stage::ballWay(Click& c) {
        airGoal = -1;
        if (nextOff || !c.down || !c.changed || !c.p1->m_isBall || !buf.ballSmart || !buf.smart || c.dual || c.wave || g_p2.active || rejudging || buf.train || buf.lowLatency ||
            buf.rapid >= buf.spamStreak || memorySaysSkip(sliceOf(c.p1))) return Go::Next;
        auto next = air::nextOf(c.p1, true);
        int k = air::pick(c.layer, c.p1, c.dual, true, std::min(c.most, st(40)), next, pfix::pressNear(c.p1, true).press);
        auto way = k >= 0 ? air::after(c.layer, c.p1, c.dual, true, k, next) : air::Way {};
        if (!way.known) return Go::Next;
        SimEnd e;
        int length = std::clamp(way.alone - st(3), st(6), st(60));
        bool there = simulateOrbs(c.layer, c.p1, c.p2, c.dual, k, c.down, length, c.hold, length, &e) >= length && !buf.simAborted;
        buf.simAborted = false;
        if (buf.explain) say("the way ahead: {}t without another click, {} of {}t with more of them, room for your next click {}t{}{}", way.alone, way.reach, way.look, way.room,
            next.count > 0 ? fmt::format(" (usually {}t later)", next.first()) : std::string(), there ? "" : ", but the ghost says no");
        if (!there) return Go::Next;
        if (k == 0) {
            clickPassed();
            return let(c, Who::Ball, "the way ahead is open as it is");
        }
        noteSave(c.layer, k);
        clickSaved(k, -1, false);
        say("SAVED press +{}t ({:g}f)  the way ahead: {} of {}t", k, k * TICK, way.reach, way.look);
        return save(c, Who::Ball, k, fmt::format("the way ahead is open for {} of {}t then", way.reach, way.look));
    }
}
