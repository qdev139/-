#include "click.hpp"

// THE ROBOT. How high it jumps is how long you hold, so a press is judged with the hold you usually make here, and a little shorter and longer.
// (robotScore, robotSteady: engine_search.cpp; robotOrbOn: an orb on the way of the jump)

namespace synca {

    namespace {
        int score(Click const& c, int k, int target, SimEnd* end) {
            return robotScore(c.layer, c.p1, c.p2, c.dual, k, c.horizon, target, end);
        }
        int search(Click const& c, int base, int* landed) {
            return searchTwoPass(c.horizon, c.most, base, landed, [&](int k, int target, SimEnd* e) { return score(c, k, target, e); }, true);
        }
        void first(Click& c, Look& l) {
            quickScore = c.ownHold;
            l.base = score(c, 0, c.horizon, &l.end);
            quickScore = false;
        }
    }
    Brain const ROBOT { Who::Robot, score, search, first };
}
