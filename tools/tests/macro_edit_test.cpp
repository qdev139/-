// Unit tests for src/macro_edit.hpp (no game needed).
// Build + run: tools/tests/run_tests.ps1

#include "../../src/macro_edit.hpp"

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

static Event const* byId(std::vector<Event> const& list, int id) {
    for (auto const& e : list) if (e.id == id) return &e;
    return nullptr;
}

static Macro twoClicks() {
    // click A: 10-14, click B: 20-26 (player 1)
    Macro m;
    edit::addClick(m, m.events, 1, 10, 4, 0, 0);
    edit::addClick(m, m.events, 1, 20, 6, 0, 0);
    return m;
}

static void testAddClick() {
    Macro m;
    auto r = edit::addClick(m, m.events, 1, 100, 5, 0, 4);
    CHECK(r.ok);
    CHECK(r.from == 100);
    CHECK(m.events.size() == 2);
    CHECK(m.events[0].down && !m.events[1].down);
    CHECK(m.events[1].frame == 105);
    CHECK(m.events[0].pair == m.events[1].id && m.events[1].pair == m.events[0].id);
    CHECK(m.events[0].mode == 4);
    CHECK(r.select.size() == 2);
    // inside the hold: a re-click (let go there, pressed again the next step), never refused
    auto in = edit::addClick(m, m.events, 1, 102, 2, 0, 0);
    CHECK(in.ok);
    CHECK(m.events.size() == 4);
    CHECK(heldAt(m.events, 1, 101) && !heldAt(m.events, 1, 102) && heldAt(m.events, 1, 103) && heldAt(m.events, 1, 104) &&
        !heldAt(m.events, 1, 105));
    // a hold longer than the room before the next click: it ends one step before it
    auto over = edit::addClick(m, m.events, 1, 90, 12, 0, 0);
    CHECK(over.ok);
    CHECK(heldAt(m.events, 1, 98) && !heldAt(m.events, 1, 99) && heldAt(m.events, 1, 100));
    // right after the release, on its step: release, then the new press
    auto after = edit::addClick(m, m.events, 1, 105, 3, 0, 0);
    CHECK(after.ok);
    CHECK(heldAt(m.events, 1, 105) && heldAt(m.events, 1, 107) && !heldAt(m.events, 1, 108));
    // the other player is not in the way
    m.twoPlayer = true;
    auto p2 = edit::addClick(m, m.events, 2, 101, 2, 0, 0);
    CHECK(p2.ok);
    CHECK(heldAt(m.events, 2, 102) && !heldAt(m.events, 2, 103));
    // before the start
    CHECK(!edit::addClick(m, m.events, 1, 3, 2, 0, 0, 5).ok);
    // 120 CPS at 240 TPS: a click every 2 steps, each one step long, nothing refused
    Macro s;
    for (int f = 0; f < 20; f += 2) CHECK(edit::addClick(s, s.events, 1, f, 1, 0, 0).ok);
    CHECK(s.events.size() == 20);
    CHECK(heldAt(s.events, 1, 0) && !heldAt(s.events, 1, 1) && heldAt(s.events, 1, 2) && !heldAt(s.events, 1, 3));
    // a spam click added between two of them takes the room there is
    CHECK(edit::addClick(s, s.events, 1, 21, 6, 0, 0).ok);
    CHECK(heldAt(s.events, 1, 21) && !heldAt(s.events, 1, 27));
}

static void testRemove() {
    auto m = twoClicks();
    // a release alone goes alone: A's hold then lasts until B's release
    int releaseOfA = m.events[1].id;
    auto r = edit::remove(m.events, { releaseOfA });
    CHECK(r.ok);
    CHECK(r.from == 14);
    CHECK(m.events.size() == 3);
    CHECK(heldAt(m.events, 1, 18) && !heldAt(m.events, 1, 26));
    // a press takes its release with it
    auto m2 = twoClicks();
    auto r2 = edit::remove(m2.events, { m2.events[0].id });
    CHECK(r2.ok);
    CHECK(r2.from == 10);
    CHECK(m2.events.size() == 2);
    CHECK(m2.events[0].frame == 20);
    CHECK(!edit::remove(m2.events, {}).ok);
}

static void testMove() {
    auto m = twoClicks();
    int a = m.events[0].id;
    // A later by 5 (with its release): 15-19, before B
    auto r = edit::move(m.events, { a }, 5, true);
    CHECK(r.ok);
    CHECK(r.from == 10);
    CHECK(byId(m.events, a)->frame == 15);
    CHECK(byId(m.events, byId(m.events, a)->pair)->frame == 19);
    // A's release alone later by 3: it lands on 22, past B's press: allowed (free); the timeline's order decides: held 15-22, B's press
    // inside it does nothing, the hold ends at 22
    int releaseOfA = byId(m.events, a)->pair;
    auto past = edit::move(m.events, { releaseOfA }, 3, false);
    CHECK(past.ok);
    CHECK(heldAt(m.events, 1, 21) && !heldAt(m.events, 1, 22) && heldAt(m.events, 1, 20));
    // a press alone moved freely (independent of its release)
    auto m2 = twoClicks();
    int b = m2.events[2].id;
    auto pressOnly = edit::move(m2.events, { b }, -3, false);
    CHECK(pressOnly.ok);
    CHECK(byId(m2.events, b)->frame == 17);
    CHECK(heldAt(m2.events, 1, 17) && heldAt(m2.events, 1, 25) && !heldAt(m2.events, 1, 26));
    // before the start
    CHECK(!edit::move(m2.events, { b }, -100, false, 0).ok);
}

static void testHold() {
    auto m = twoClicks();
    int a = m.events[0].id;
    auto longer = edit::changeHold(m.events, { a }, 2);
    CHECK(longer.ok);
    CHECK(byId(m.events, byId(m.events, a)->pair)->frame == 16);
    CHECK(!edit::changeHold(m.events, { a }, -10).ok);   // shorter than 0
    auto zero = edit::changeHold(m.events, { a }, -6);
    CHECK(zero.ok);
    CHECK(byId(m.events, byId(m.events, a)->pair)->frame == 10);
}

static void testCopyPaste() {
    auto m = twoClicks();
    auto clip = edit::copy(m.events, { m.events[0].id });
    CHECK(clip.events.size() == 2);
    CHECK(clip.events[0].frame == 0 && clip.events[1].frame == 4);
    auto r = edit::paste(m, m.events, clip, 40);
    CHECK(r.ok);
    CHECK(m.events.size() == 6);
    CHECK(m.events[4].frame == 40 && m.events[5].frame == 44);
    CHECK(m.events[4].pair == m.events[5].id);
    CHECK(r.select.size() == 2);
    // onto B: allowed (free), the timeline's order decides
    CHECK(edit::paste(m, m.events, clip, 18).ok);
    CHECK(m.events.size() == 8);
    // before the start: refused
    CHECK(!edit::paste(m, m.events, clip, 2, 5).ok);
    // the new ids are new
    CHECK(m.events[4].id != m.events[0].id);
}

static void testHistory() {
    auto m = twoClicks();
    edit::History h(3);
    auto before = m.events;
    h.push(m.events);
    edit::move(m.events, { m.events[0].id }, 2, true);
    CHECK(h.undo(m.events));
    CHECK(m.events.size() == before.size() && m.events[0].frame == 10);
    CHECK(h.redo(m.events));
    CHECK(m.events[0].frame == 12);
    CHECK(!h.redo(m.events));
    // the limit
    for (int i = 0; i < 5; ++i) h.push(m.events);
    CHECK(h.undoCount() == 3);
    CHECK(edit::firstDifference(before, m.events) == 10);
    CHECK(edit::firstDifference(m.events, m.events) == -1);
}

// v1.77.0 (M5 D): a click and its release 5 apart, the click dragged 10 later: the release must not stay before it
static void testPairKeptOnDrag() {
    Macro m;
    edit::addClick(m, m.events, 1, 100, 5, 0, 0);
    int press = m.events[0].id, release = m.events[1].id;
    auto base = m.events;
    for (int d = 1; d <= 20; ++d) {
        auto list = base;
        auto r = edit::move(list, { press }, d, false);
        CHECK(r.ok);
        auto const* p = byId(list, press);
        auto const* q = byId(list, release);
        CHECK(p && q && p->frame == 100 + d);
        CHECK(q && p && q->frame >= p->frame);
        CHECK(p && p->pair == release && q && q->pair == press);
        if (d > 5) CHECK(q && q->frame == 100 + d + 5);   // past its release: the release came along, the hold stayed 5
        else CHECK(q && q->frame == 105);                  // inside the hold: the release stays (a shorter hold)
        CHECK(pairsValid(list));
    }
    // the release dragged before its press: it stops one step after the press
    auto list = base;
    CHECK(edit::move(list, { release }, -12, false).ok);
    CHECK(byId(list, release)->frame == 101 && byId(list, press)->frame == 100);
    CHECK(pairsValid(list));
    // dragging back and forth never makes an orphan or a duplicate release
    list = base;
    for (int d : { 7, -3, 9, -20, 4 }) edit::move(list, { press }, d, false);
    auto c = count(list);
    CHECK(c.presses == 1 && c.releases == 1 && c.open == 0 && list.size() == 2);
}

// v1.77.0 (M5 D): a click dragged over a neighbour: both clicks keep their own halves, the neighbour is not touched
static void testNeighbourUntouched() {
    Macro m = twoClicks();   // A 10-14, B 20-26
    int aPress = m.events[0].id, aRelease = m.events[1].id, bPress = m.events[2].id, bRelease = m.events[3].id;
    auto r = edit::move(m.events, { aPress }, 12, false);   // A's press to 22: past its release (14) -> release to 26
    CHECK(r.ok);
    CHECK(byId(m.events, bPress)->frame == 20 && byId(m.events, bRelease)->frame == 26);
    CHECK(byId(m.events, aPress)->pair == aRelease && byId(m.events, bPress)->pair == bRelease);
    CHECK(byId(m.events, aRelease)->frame == 26 && byId(m.events, aPress)->frame == 22);
    CHECK(pairsValid(m.events));
}

int main() {
    testPairKeptOnDrag();
    testNeighbourUntouched();
    testAddClick();
    testRemove();
    testMove();
    testHold();
    testCopyPaste();
    testHistory();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
