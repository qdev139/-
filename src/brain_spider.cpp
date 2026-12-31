#include "click.hpp"

// THE SPIDER. A press is a teleport to the other side: it is good when the spider stands there and can teleport again in time (spiderScore,
// engine_search.cpp).

namespace synca {

    namespace {
        int score(Click const& c, int k, int target, SimEnd* end) {
            return spiderScore(c.layer, c.p1, c.p2, c.dual, k, c.horizon, c.hold, target, end);
        }
        int search(Click const& c, int base, int* landed) {
            return searchTwoPass(c.horizon, c.most, base, landed, [&](int k, int target, SimEnd* e) { return score(c, k, target, e); });
        }
        void first(Click& c, Look& l) {
            l.base = score(c, 0, c.horizon, &l.end);
        }
    }
    Brain const SPIDER { Who::Spider, score, search, first };
}
