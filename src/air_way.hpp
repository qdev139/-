#pragma once

// THE WAY THROUGH THE AIR (v1.0.28; the ship and the UFO since v1.0.31). "Is there still a way on after this click?" took dozens of ghost runs, far more
// time than one click has, so the answer was "don't know" nearly every time. A swing, a ball, a ship and a UFO fly by a few numbers (measured in the
// game), so the question is answered here by plain arithmetic along the level's shapes, in microseconds. The ghost still flies the timing that gets
// chosen.

#include "engine.hpp"

namespace synca::air {

    inline int on = 1;          // (test bench) 0: as before v1.0.28
    inline int ball = 1;        // (test bench) 0: without the ball
    inline int ship = 1;        // (test bench) 0: without the ship
    inline int ufo = 1;         // (test bench) 0: without the UFO
    // what a wait is worth, by gamemode (measured on many made-up levels, with clicks up to 8 and up to 14 ticks early)
    struct Taste {
        int late;      // so many ticks later than usual your next click may come: more room than that is worth nothing (240-ticks)
        float cost;    // what a tick of waiting costs, in ticks of that room
        float gain;    // a wait has to be worth this much
        float share;   // a click may wait this part of the time to your next one
        int fine;      // your click leaves this much room as you made it: it is not moved at all
        int calm;      // your next click is not known: a timing with so many ticks without another click is as good as it gets (0: any)
    };
    inline Taste swingTaste { 14, 0.5f, 2.f, 0.33f, 99, 0 }, ballTaste { 8, 0.5f, 2.f, 0.33f, 99, 0 }, shipTaste { 16, 0.2f, 1.f, 1.f, 99, 80 }, ufoTaste { 12, 0.5f, 1.f, 0.33f, 99, 0 };
    Taste const& tasteOf(PlayerObject* p1);
    inline int direct = 3;      // (test bench) bit 1: the swing, bit 2: the UFO is decided like the ship
    inline int two = 1;         // (test bench) 0: only your next click counts, not the ones after it
    inline int own = 10;        // a remembered press further away than this is another click of yours, not this one
    inline int past = 130;      // it looks at least this far past your next click
    inline int mostSteps = 60000;   // ticks flown for one timing at most
    inline double pickMs = 2.5;     // no more time than this for one click
    inline float edge = 0.4f;        // so close to something deadly is too close in the flight after your click (units)
    inline int plans = 5;           // your next click is tried at so many moments for the one after it
    inline bool trace_ = false;     // (test bench)
    inline int blind = 0;       // your next click is not known: this much room is asked of the best stretch for it (0 = any way on will do)

    // your next clicks, in ticks from now (a ship: presses and releases, everything else: presses)
    struct Next {
        int count = 0;
        std::array<int, 4> at {};
        void add(int tick) { if (count < 4) at[static_cast<size_t>(count++)] = tick; }
        int first() const { return count > 0 ? at[0] : -1; }
    };
    Next nextOf(PlayerObject* p1, bool down);

    struct Way {
        bool known = false;     // false: another gamemode, orbs, a dual ... the ghost has to do it alone
        int alone = 0;          // ticks it lives after the click when you never click again
        int reach = 0;          // ticks some way with more clicks lives after it
        int look = 0;           // how far was looked
        int wide = 0;           // for how many ticks in a row your next click lives on (the best stretch)
        int last = 0;           // the last tick (after the click) at which it does
        int room = -60;         // how much later than usual your next clicks may come (below 0: it dies there, by so many ticks)
        int vague = -1;         // ticks after the click at which it touches a slope or an orb: what comes after it is not known (-1: it does not)
        bool ok() const { return known && reach >= look; }
        bool half() const { return known && reach >= look * 6 / 10; }
    };
    // "delay" ticks from now the button goes down (or up)
    Way after(PlayLayer* layer, PlayerObject* p1, bool dual, bool down, int delay, Next const& next);
    // every timing up to "most" ticks from now against the others: the best one (0 = your click is right as it is, -1 = not known, -2 = no way on at all).
    // "yours" = where you pressed when you got through here (-1 = not known)
    int pick(PlayLayer* layer, PlayerObject* p1, bool dual, bool down, int most, Next const& next, int yours);
    // once a physics tick: does the icon really fly the way this file thinks it does?
    void watch(PlayLayer* layer, PlayerObject* p1);
    void forget();

    // for the test bench
    struct Stats {
        long long looks = 0, maps = 0, steps = 0, watched = 0, off = 0;
        double ms = 0.0, build = 0.0;   // (build: reading the shapes, a part of ms)
    };
    inline Stats stats;
}
