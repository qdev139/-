#include "click.hpp"
#include "air_way.hpp"
#include "straight.hpp"

// THE SHIP. In a tight gap the straight fly's middle line decides (engine_straight.cpp). Everywhere else the way ahead, by arithmetic (air_way.cpp,
// v1.0.31): is there still a way on with your next clicks where you usually make them? What it does not know (a dual, orbs) goes to the ghost: does this
// press or release leave a way to catch the ship (shipScore, engine_search.cpp).

namespace synca {

    namespace {
        int score(Click const& c, int k, int target, SimEnd* end) {
            return shipScore(c.layer, c.p1, c.p2, c.dual, k, c.down, c.horizon, target, end);
        }
        int search(Click const& c, int base, int* landed) {
            return searchSmallest(c.horizon, c.most, base, landed, [&](int k, int target, SimEnd* e) { return score(c, k, target, e); });
        }
        void first(Click& c, Look& l) {
            l.base = score(c, 0, c.horizon, &l.end);
        }
    }
    Brain const SHIP { Who::Ship, score, search, first };

    // v1.0.11 THE SHIP IN A TIGHT GAP: your click waits the few ticks that keep you on the middle line (engine_straight.cpp)
    Go stage::shipCentre(Click& c) {
        if (!c.p1->m_isShip || c.p2 || !c.changed || rejudging || g_p2.active || buf.train || pathFollowActive()) return Go::Next;
        int wait = straight::centre(c.layer, c.p1, c.down);
        if (wait < 0) return Go::Next;
        if (wait == 0) return pass(c, Who::Ship, "tight gap: right for the middle line");
        if (buf.explain) say("straight fly: your {} waits {}t for the middle of the gap", c.down ? "press" : "release", wait);
        verdict(judgedId, Who::Ship, wait, "tight gap: the middle line", true);
        buf.shift = wait;
        queueInput(std::max(0, wait - c.early), c.down);
        return Go::Hold;
    }
}
