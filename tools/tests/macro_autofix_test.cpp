// Unit tests for src/macro_autofix.hpp (no game needed).
// Build + run: tools/tests/run_tests.ps1

#include "../../src/macro_autofix.hpp"

#include <cstdio>

using namespace synca::mc;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++checks;                                                                      \
        if (!(cond)) {                                                                 \
            ++failures;                                                                \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

static Macro three() {
    Macro m;
    edit::addClick(m, m.events, 1, 10, 4, 0, 0);
    edit::addClick(m, m.events, 1, 30, 4, 0, 0);
    edit::addClick(m, m.events, 1, 50, 4, 0, 0);
    return m;
}

static void testOrder() {
    auto m = three();
    fix::Search s;
    s.start(m.events, 45, 3, fix::Direction::Both, 1, 2);
    // two clicks before the death (30 and 10, the latest first) x 3 parts x 6 shifts
    CHECK(s.total() == 2 * 3 * 6);
    fix::Candidate c;
    CHECK(s.next(c));
    CHECK(c.clickFrame == 30 && c.part == fix::Part::Whole && c.delta == -1);
    CHECK(s.next(c) && c.delta == 1);
    CHECK(s.next(c) && c.delta == -2);
    for (int i = 0; i < 3; ++i) s.next(c);
    CHECK(s.next(c) && c.part == fix::Part::Release && c.delta == -1);
    // the click at 50 is after the death: never tried
    fix::Search all;
    all.start(m.events, 45, 1, fix::Direction::Later, 2, 10);
    CHECK(all.total() == 2 * 3);
    CHECK(all.next(c) && c.delta == 2 && c.clickFrame == 30);
    size_t n = 1;
    while (all.next(c)) ++n;
    CHECK(n == all.total() && all.tried() == all.total());
}

static void testApply() {
    auto m = three();
    fix::Search s;
    s.start(m.events, 45, 20, fix::Direction::Later, 1, 1);
    fix::Candidate c;
    std::vector<Event> out;
    int from = -1;
    // the click at 30 moved later by 1: fine
    CHECK(s.next(c));
    CHECK(fix::apply(m.events, c, out, from));
    CHECK(from == 30 && out[2].frame == 31 && out[3].frame == 35);
    CHECK(m.events[2].frame == 30);   // the original is untouched
    // moved 17 later it would run into the click at 50: not possible
    c.delta = 17;
    CHECK(!fix::apply(m.events, c, out, from));
    // its release alone 3 later: a longer hold
    c.part = fix::Part::Release;
    c.delta = 3;
    CHECK(fix::apply(m.events, c, out, from));
    CHECK(out[2].frame == 30 && out[3].frame == 37 && from == 34);
    // its press alone 5 later: past its release, not possible
    c.part = fix::Part::Press;
    c.delta = 5;
    CHECK(!fix::apply(m.events, c, out, from));
}

int main() {
    testOrder();
    testApply();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
