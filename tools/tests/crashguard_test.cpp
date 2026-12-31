// Unit + stress tests for the Crash Guard's breadcrumbs (src/crash_ring.hpp), the frame stepper's history budget (src/history_budget.hpp)
// and macro recovery (src/macro_recover.hpp, with macro_core's write / read). Build + run: tools/tests/run_tests.ps1

#include "../../src/crash_ring.hpp"
#include "../../src/history_budget.hpp"
#include "../../src/macro_recover.hpp"

#include <chrono>
#include <cstdio>
#include <random>
#include <string>

using namespace synca;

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

static cg::Ring<256, 160> g_ring;   // the size the game uses (static: 40 KB)

static void ringTests() {
    auto& ring = g_ring;
    CHECK(ring.size() == 0);
    CHECK(ring.last().empty());
    ring.push("first");
    CHECK(ring.size() == 1 && ring.last() == "first");
    // a line longer than a slot is cut, never overflows
    std::string longLine(1000, 'x');
    ring.push(longLine.c_str());
    CHECK(ring.last().size() == 159);
    // 100 000 lines: the ring keeps the newest 256, oldest first, in order
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 100000; ++i) {
        char line[64];
        int n = std::snprintf(line, sizeof line, "[%06d] checkpoint CP_%d stored", i, i);
        ring.push(line, static_cast<size_t>(n));
    }
    double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 100000.0;
    std::printf("  breadcrumb push: %.3f us each\n", us);
    CHECK(us < 2.0);   // cheap enough for the input path
    CHECK(ring.size() == 256);
    std::string all = ring.dumpString();
    CHECK(all.find("[099999]") != std::string::npos);
    CHECK(all.find("[099744]") != std::string::npos);
    CHECK(all.find("[099743]") == std::string::npos);
    CHECK(all.find("[099744]") < all.find("[099999]"));
    // a dump into a small buffer stops cleanly
    char small[100];
    size_t n = ring.dump(small, sizeof small);
    CHECK(n < sizeof small && small[n < sizeof small ? n : sizeof small - 1] == '\0');
}

static void budgetTests() {
    using hb::Entry;
    // within the budget: nothing goes
    {
        std::vector<Entry> list = { { 0, 10 }, { 60, 10 }, { 120, 10 } };
        CHECK(hb::toDrop(list, 100, 2).empty());
    }
    // 5000 checkpoints of a heavy level (3 MB each), budget 384 MB: after every insertion the history is cut back under it, the newest
    // 16 always stay, and the oldest kept state still reaches far back (thinned, not just cut)
    {
        std::vector<Entry> list;
        constexpr size_t MB = 1024 * 1024;
        size_t budget = 384 * MB, peak = 0;
        bool newestKept = true;
        for (int i = 0; i < 5000; ++i) {
            list.push_back({ i * 60, 3 * MB });
            auto drop = hb::toDrop(list, budget, 16);
            for (size_t d : drop) newestKept = newestKept && d < list.size() - 16;
            for (size_t k = drop.size(); k-- > 0;) list.erase(list.begin() + static_cast<long>(drop[k]));
            peak = std::max(peak, hb::total(list));
        }
        CHECK(peak <= budget);
        CHECK(newestKept);
        CHECK(list.back().frame == 4999 * 60);
        CHECK(list.size() >= 100);
        CHECK(list.front().frame < 4999 * 60 / 2);   // still reaches into the first half of the attempt
        std::printf("  5000 heavy checkpoints: %zu kept, %zu MB, oldest at step %d\n", list.size(), hb::total(list) / MB, list.front().frame);
    }
    // a single huge entry that alone is over the budget: the newest ones are never dropped, nothing loops forever
    {
        std::vector<Entry> list = { { 0, 1000 }, { 60, 1000 } };
        auto drop = hb::toDrop(list, 10, 2);
        CHECK(drop.empty());
        drop = hb::toDrop(list, 10, 1);
        CHECK(drop.size() == 1 && drop[0] == 0);
    }
    // spacing grows with heavy copies, never past 32 times
    CHECK(hb::spacing(60, 1000, 1'000'000, 200) == 60);
    CHECK(hb::spacing(60, 4 * 1024 * 1024, 384u * 1024 * 1024, 200) == 180);
    CHECK(hb::spacing(60, 1u << 30, 1u << 20, 200) == 60 * 32);
}

static mc::Event ev(int id, int frame, bool down, int player = 1) {
    mc::Event e;
    e.id = id;
    e.frame = frame;
    e.down = down;
    e.player = static_cast<uint8_t>(player);
    return e;
}

static void recoverTests() {
    using namespace synca::mc;
    // a clean recording survives write -> read -> repair unchanged
    {
        Macro m;
        m.name = "clean";
        m.events = { ev(1, 10, true), ev(2, 20, false), ev(3, 30, true), ev(4, 41, false) };
        relink(m.events);
        m.nextId = 5;
        std::string error;
        auto back = read(write(m), error);
        CHECK(back.has_value());
        auto r = repair(*back);
        CHECK(r.usable && r.removed() == 0 && r.closedPresses == 0 && back->events.size() == 4);
    }
    // a corrupted live save: out of order, a doubled press, an orphan release, a bad player, a negative step, an open press at the end
    {
        Macro m;
        m.events = { ev(1, 50, true), ev(2, 10, true), ev(3, 20, false), ev(4, 25, false), ev(5, 30, true), ev(6, 35, true),
                     ev(7, -4, true), ev(8, 60, true, 7), ev(9, 40, false) };
        auto r = repair(m);
        CHECK(r.badFrames == 1);
        CHECK(r.badPlayers == 1);
        CHECK(r.orphanReleases == 1);    // 25: the button was already up
        CHECK(r.doubledPresses == 1);    // 35: the button was already down since 30 (50 is fine: up at 40)
        CHECK(r.closedPresses == 1);     // the press at 50 never released
        bool ordered = true, alternates = true;
        bool held = false;
        for (size_t i = 0; i < m.events.size(); ++i) {
            if (i && m.events[i].frame < m.events[i - 1].frame) ordered = false;
            if (m.events[i].player == 1) {
                if (m.events[i].down == held) alternates = false;
                held = m.events[i].down;
            }
        }
        CHECK(ordered);
        CHECK(alternates);
        CHECK(!held);
    }
    // a big macro (200 000 events, 2 players): write / read round trip, repair keeps everything, and a file cut in the middle (a crash
    // while writing) is refused or repaired, never crashes the reader
    {
        Macro m;
        m.name = "big";
        m.twoPlayer = true;
        std::mt19937 rng(7);
        int frame = 0;
        int id = 1;
        for (int i = 0; i < 100000; ++i) {
            frame += 2 + static_cast<int>(rng() % 6);
            int player = 1 + static_cast<int>(i % 2);
            m.events.push_back(ev(id++, frame, true, player));
            m.events.push_back(ev(id++, frame + 1, false, player));
        }
        std::stable_sort(m.events.begin(), m.events.end(), [](Event const& a, Event const& b) { return a.frame < b.frame; });
        relink(m.events);
        m.nextId = id;
        auto t0 = std::chrono::steady_clock::now();
        std::string text = write(m);
        std::string error;
        auto back = read(text, error);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  200000 events: %zu KB, write + read %.0f ms\n", text.size() / 1024, ms);
        CHECK(back.has_value() && back->events.size() == m.events.size());
        auto r = repair(*back);
        CHECK(r.removed() == 0 && back->events.size() == m.events.size());
        int crashes = 0;
        for (size_t cut : { text.size() / 3, text.size() / 2, text.size() - 7, size_t(10), size_t(0) }) {
            std::string part = text.substr(0, cut);
            try {
                auto partial = read(part, error);
                if (partial) repair(*partial);
            }
            catch (...) {
                ++crashes;
            }
        }
        CHECK(crashes == 0);
    }
    // stress: 1000 random broken lists, repair always ends with ordered, alternating, closed inputs
    {
        std::mt19937 rng(11);
        bool allGood = true;
        for (int t = 0; t < 1000; ++t) {
            Macro m;
            int n = static_cast<int>(rng() % 200);
            for (int i = 0; i < n; ++i) m.events.push_back(ev(i + 1, static_cast<int>(rng() % 500) - 20, (rng() & 1) != 0, 1 + static_cast<int>(rng() % 3)));
            repair(m);
            bool held[3] = { false, false, false };
            int last = -1;
            for (auto const& e : m.events) {
                if (e.frame < last || e.frame < 0 || e.player < 1 || e.player > 2 || e.down == held[e.player]) allGood = false;
                held[e.player] = e.down;
                last = e.frame;
            }
            if (held[1] || held[2]) allGood = false;
        }
        CHECK(allGood);
    }
}

int main() {
    ringTests();
    budgetTests();
    recoverTests();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
