// Unit tests for src/macro_core.hpp (no game needed).
// Build + run: tools/tests/run_tests.ps1

#include "../../src/macro_core.hpp"

#include <cstdio>
#include <string>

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

static Event ev(int frame, bool down, int player = 1, uint8_t flags = 0) {
    Event e;
    e.frame = frame;
    e.down = down;
    e.player = static_cast<uint8_t>(player);
    e.flags = flags;
    return e;
}

static Event const* byId(std::vector<Event> const& list, int id) {
    for (auto const& e : list) if (e.id == id) return &e;
    return nullptr;
}

static void testRapidInputsAreNeverMerged() {
    Macro m;
    // press, release, press, release all in the same step, then one more press in the next
    append(m, m.events, ev(10, true));
    append(m, m.events, ev(10, false));
    append(m, m.events, ev(10, true));
    append(m, m.events, ev(10, false));
    append(m, m.events, ev(11, true));
    CHECK(m.events.size() == 5);
    auto c = count(m.events);
    CHECK(c.presses == 3);
    CHECK(c.releases == 2);
    CHECK(c.open == 1);
    // order inside the step is the arrival order
    CHECK(m.events[0].down && !m.events[1].down && m.events[2].down && !m.events[3].down);
    // pairs: 1-2, 3-4, 5 open
    CHECK(m.events[0].pair == m.events[1].id && m.events[1].pair == m.events[0].id);
    CHECK(m.events[2].pair == m.events[3].id && m.events[3].pair == m.events[2].id);
    CHECK(m.events[4].pair == -1);
}

static void testPairsPerPlayer() {
    Macro m;
    m.twoPlayer = true;
    append(m, m.events, ev(5, true, 1));
    append(m, m.events, ev(6, true, 2));
    append(m, m.events, ev(7, false, 1));
    append(m, m.events, ev(9, false, 2));
    CHECK(byId(m.events, 1)->pair == 3);
    CHECK(byId(m.events, 2)->pair == 4);
    CHECK(heldAt(m.events, 1, 6) == true);
    CHECK(heldAt(m.events, 1, 7) == false);
    CHECK(heldAt(m.events, 2, 8) == true);
    CHECK(heldAt(m.events, 2, 9) == false);
    // a release without a press is kept, unlinked
    append(m, m.events, ev(12, false, 1));
    CHECK(m.events.back().pair == -1);
}

static void testPracticeRollbackKeepsOnePath() {
    Macro m;
    // 0..20%: press 100, release 140; checkpoint at 200; then the failed try: press 250 (held when you died)
    append(m, m.events, ev(100, true));
    append(m, m.events, ev(140, false));
    append(m, m.events, ev(250, true));
    m.path.push_back({ 150, 1.f, 2.f, 0, false, 0.f, 0.f });
    m.path.push_back({ 260, 3.f, 4.f, 0, false, 0.f, 0.f });
    // respawn at step 200: the failed try goes
    CHECK(truncateFrom(m.events, 200) == 1);
    truncatePath(m.path, 200);
    CHECK(m.events.size() == 2);
    CHECK(m.path.size() == 1);
    // the game holds nothing there: nothing is added
    CHECK(!syncHeld(m, m.events, 200, 1, false));
    // the next try: press 230, release 260
    append(m, m.events, ev(230, true));
    append(m, m.events, ev(260, false));
    CHECK(m.events.size() == 4);
    CHECK(m.events[2].pair == m.events[3].id);
    // a respawn where the game still holds (the checkpoint was taken during a hold): the macro gets a press there
    truncateFrom(m.events, 240);   // drops the release at 260; the press at 230 is open again
    CHECK(m.events.size() == 3);
    CHECK(m.events[2].pair == -1);
    CHECK(!syncHeld(m, m.events, 240, 1, true));   // already held: nothing added
    CHECK(syncHeld(m, m.events, 240, 1, false));   // the game does not hold: a release is added
    CHECK(m.events.back().flags & FLAG_SYNC);
    CHECK(m.events.back().frame == 240 && !m.events.back().down);
    CHECK(m.events[2].pair == m.events.back().id);
}

static void testFinalizeClosesEveryPress() {
    Macro m;
    m.twoPlayer = true;
    append(m, m.events, ev(10, true, 1));
    append(m, m.events, ev(12, true, 2));
    CHECK(finalize(m, m.events, 50) == 2);
    auto c = count(m.events);
    CHECK(c.open == 0);
    CHECK(!heldAt(m.events, 1, 50) && !heldAt(m.events, 2, 50));
    // nothing open: nothing added
    CHECK(finalize(m, m.events, 60) == 0);
}

static void testInsertInTheMiddleRelinks() {
    Macro m;
    append(m, m.events, ev(10, true));
    append(m, m.events, ev(30, false));
    // an event that arrives for an earlier step (sorted in, links rebuilt)
    append(m, m.events, ev(20, false));
    CHECK(m.events[1].frame == 20);
    CHECK(m.events[0].pair == m.events[1].id);
    CHECK(m.events[2].pair == -1);
}

static void testFileRoundTrip() {
    Macro m;
    m.name = "Stereo Madness 11-29 18-51";
    m.levelId = 1;
    m.levelName = "Stereo Madness";
    m.tps = 240;
    m.startFrame = 0;
    m.source = 2;
    m.created = 1764400000;
    append(m, m.events, ev(10, true, 1, FLAG_SHARED));
    append(m, m.events, ev(14, false, 1, FLAG_SHARED));
    append(m, m.raw, ev(9, true));
    append(m, m.raw, ev(13, false));
    m.events[0].x = 123.456f;
    m.events[0].y = 105.f;
    m.events[0].mode = 4;
    m.path.push_back({ 10, 123.456f, 105.f, 4, true, 124.f, 300.f });
    m.anchors.push_back(200);
    std::string text = write(m);
    std::string error;
    auto back = read(text, error);
    CHECK(back.has_value());
    if (!back) {
        std::printf("  read error: %s\n", error.c_str());
        return;
    }
    CHECK(back->name == m.name);
    CHECK(back->levelId == 1 && back->levelName == "Stereo Madness");
    CHECK(back->tps == 240 && back->source == 2 && back->created == m.created);
    CHECK(back->events.size() == 2 && back->raw.size() == 2);
    CHECK(back->events[0].flags == FLAG_SHARED);
    CHECK(back->events[0].mode == 4);
    CHECK(std::fabs(back->events[0].x - 123.456f) < 0.001f);
    CHECK(back->events[0].pair == back->events[1].id);
    CHECK(back->path.size() == 1 && back->path[0].second && std::fabs(back->path[0].y2 - 300.f) < 0.001f);
    CHECK(back->anchors.size() == 1 && back->anchors[0] == 200);
    CHECK(back->nextId > 4);
    CHECK(back->windows.empty());
    // measured windows round trip (an optional section)
    m.windows.push_back({ m.events[0].id, 3, 2 });
    auto withWindows = read(write(m), error);
    CHECK(withWindows && withWindows->windows.size() == 1);
    CHECK(withWindows && withWindows->windows[0].id == m.events[0].id && withWindows->windows[0].early == 3 && withWindows->windows[0].late == 2);
    m.windows.clear();
    // a name with a line break is written on one line
    m.name = "two\nlines";
    auto again = read(write(m), error);
    CHECK(again && again->name == "two lines");
}

static void testBrokenFilesAreRefused() {
    std::string error;
    CHECK(!read("hello", error));
    CHECK(!read("SYNCA-MACRO 1\nname x\n", error));
    CHECK(error.find("format 1") != std::string::npos);
    Macro m;
    append(m, m.events, ev(10, true));
    append(m, m.events, ev(14, false));
    std::string text = write(m);
    // cut short
    CHECK(!read(text.substr(0, text.size() / 2), error));
    // events out of order
    std::string bad = text;
    size_t at = bad.find("2 14 ");
    if (at != std::string::npos) bad.replace(at, 5, "2 4 ");
    CHECK(!read(bad, error));
}

static void testCheckpointCountTruncation() {
    Macro m;
    append(m, m.events, ev(10, true));
    append(m, m.events, ev(20, false));
    append(m, m.events, ev(30, true));          // held when the checkpoint is placed
    size_t atCheckpoint = m.events.size();       // the checkpoint keeps these 3
    append(m, m.events, ev(30, false));         // same step as the checkpoint, but after it: dropped on respawn
    append(m, m.events, ev(40, true));
    CHECK(m.events[2].pair == m.events[3].id);
    CHECK(truncateToCount(m.events, atCheckpoint) == 2);
    CHECK(m.events.size() == 3);
    CHECK(m.events[2].down && m.events[2].pair == -1);   // the press is open again: the game holds at the checkpoint
    CHECK(heldAt(m.events, 1, 30) == true);
    CHECK(truncateToCount(m.events, 10) == 0);           // nothing above: nothing changes
    // the long-macro case stays fast (no quadratic pair check)
    Macro big;
    for (int i = 0; i < 200000; ++i) append(big, big.events, ev(i, i % 2 == 0));
    CHECK(truncateFrom(big.events, 100000) == 100000);
    CHECK(big.events.back().frame == 99999);
    CHECK(truncateToCount(big.events, 50001) == 49999);
    CHECK(big.events.back().down && big.events.back().pair == -1);
}

static void testStepUnitAndPathLookup() {
    Macro m;
    CHECK(stepUnit(m) == 2);   // (no path: the game's own)
    for (int i = 0; i < 50; ++i) m.path.push_back({ i * 4, static_cast<float>(i), 0.f, 0, false, 0.f, 0.f });
    m.path.push_back({ 400, 99.f, 0.f, 0, false, 0.f, 0.f });   // a jump (a respawn renumbering) does not change the unit
    CHECK(stepUnit(m) == 4);
    CHECK(pathAt(m, -1) == nullptr);
    CHECK(pathAt(m, 0) != nullptr && pathAt(m, 0)->frame == 0);
    CHECK(pathAt(m, 6)->frame == 4);
    CHECK(pathAt(m, 1000)->frame == 400);
}

// v1.0.33: a macro made in the old editor counted 1 a step
static void testRepairUnit() {
    Macro m;
    append(m, m.events, ev(51, true));
    append(m, m.events, ev(60, false));
    CHECK(repairUnit(m));
    CHECK(m.events[0].frame == 102 && m.events[1].frame == 120 && m.events[0].pair == m.events[1].id);
    CHECK(!repairUnit(m));
    Macro r;   // a recording is never touched, whatever its inputs
    for (int i = 0; i < 50; ++i) r.path.push_back({ i * 2, static_cast<float>(i), 0.f, 0, false, 0.f, 0.f });
    append(r, r.events, ev(51, true));
    CHECK(!repairUnit(r) && r.events[0].frame == 51);
}

// v1.82.0: the exact state of each step survives a save bit for bit (playback puts these values back)
static void testStateRoundTrip() {
    Macro m;
    m.name = "s";
    append(m, m.events, ev(5, true));
    append(m, m.events, ev(9, false));
    for (int f = 0; f < 4; ++f) {
        PathPoint p;
        p.frame = f;
        p.x = 100.123456f + f;
        p.y = 105.f;
        if (f != 2) {
            p.exact = true;
            p.held = f == 1;
            p.mx = p.x + 0.000123f;
            p.my = 104.987654f;
            p.rot = 33.3333f;
            p.vy = 7.123456789012345;
            p.second = f == 3;
            p.vy2 = -1.0000000001;
            p.rot2 = 12.5f;
        }
        m.path.push_back(p);
    }
    std::string error;
    auto back = read(write(m), error);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(back->path.size() == 4);
    CHECK(back->path[0].exact && !back->path[0].held && back->path[1].held && !back->path[2].exact && back->path[3].exact);
    CHECK(back->path[1].x == m.path[1].x && back->path[1].mx == m.path[1].mx && back->path[1].my == m.path[1].my);
    CHECK(back->path[1].vy == m.path[1].vy && back->path[1].rot == m.path[1].rot);
    CHECK(back->path[3].second && back->path[3].vy2 == m.path[3].vy2 && back->path[3].rot2 == 12.5f);
    CHECK(write(*back) == write(m));
}
// v1.77.0 (M4): markers, fractions, pins and the environment survive a save; kept links survive too (overlapping clicks stay yours)
static void testNewSectionsRoundTrip() {
    Macro m;
    m.name = "t";
    m.tps = 240;
    auto& p1 = append(m, m.events, ev(10, true));
    p1.frac = 0.25f;
    append(m, m.events, ev(20, true));
    append(m, m.events, ev(30, false));
    append(m, m.events, ev(40, false));
    // overlapping clicks made in the editor: 10-40 and 20-30 (by order the links would be 20-30 and 10 open / 40 orphan)
    m.events[0].pair = m.events[3].id;
    m.events[3].pair = m.events[0].id;
    m.events[1].pair = m.events[2].id;
    m.events[2].pair = m.events[1].id;
    CHECK(pairsValid(m.events));
    Marker k;
    k.frame = 15;
    k.kind = MarkerKind::Teleport;
    k.x = 300.f;
    k.y = 120.f;
    m.markers.push_back(k);
    m.pins.push_back({ 500.f, 200.f });
    m.cbf = 1;
    m.speed = 0.5f;
    std::string error;
    auto back = read(write(m), error);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(back->events.size() == 4 && back->events[0].frac > 0.24f && back->events[0].frac < 0.26f);
    CHECK(back->events[0].pair == back->events[3].id && back->events[1].pair == back->events[2].id);
    CHECK(back->markers.size() == 1 && back->markers[0].kind == MarkerKind::Teleport && back->markers[0].frame == 15);
    CHECK(back->pins.size() == 1 && back->pins[0].x == 500.f);
    CHECK(back->cbf == 1 && back->speed == 0.5f);
    // a broken link in the file: rebuilt from the order
    auto text = write(m);
    auto pos = text.find("pairs\n");
    CHECK(pos != std::string::npos);
    m.events[0].pair = 999;
    auto broken = read(write(m), error);
    CHECK(broken && broken->events[1].pair == broken->events[2].id && broken->events[0].pair == -1);
}

// v1.77.0 (M4): 100 clicks a second at 240 TPS: nothing merged or clamped, and the report says what it is
static void testHundredCps() {
    Macro m;
    m.tps = 240;
    // 100 clicks in 240 steps: a press every 2.4 steps, released 1 step later
    for (int i = 0; i < 100; ++i) {
        int f = 1000 + (i * 24) / 10;
        append(m, m.events, ev(f, true));
        append(m, m.events, ev(f + 1, false));
    }
    CHECK(m.events.size() == 200);
    auto r = rates(m.events, 240);
    CHECK(r.peakClicks == 100 && r.peakEdges == 200 && r.sameStepTaps == 0);
    std::string error;
    auto back = read(write(m), error);
    CHECK(back && back->events.size() == 200 && count(back->events).open == 0);
    // a press and its release on one step: reported
    Macro t;
    append(t, t.events, ev(50, true));
    append(t, t.events, ev(50, false));
    CHECK(rates(t.events, 240).sameStepTaps == 1);
}

int main() {
    testNewSectionsRoundTrip();
    testStateRoundTrip();
    testHundredCps();
    testRapidInputsAreNeverMerged();
    testPairsPerPlayer();
    testPracticeRollbackKeepsOnePath();
    testFinalizeClosesEveryPress();
    testInsertInTheMiddleRelinks();
    testFileRoundTrip();
    testBrokenFilesAreRefused();
    testCheckpointCountTruncation();
    testStepUnitAndPathLookup();
    testRepairUnit();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
