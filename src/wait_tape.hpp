#pragma once

// THE TAPE (v1.0.27). Every delay that is tried goes through the same ticks until its press, and every "is there a way on after it" goes through the
// same flight until its next click. They were played again for each one. Now a run writes them down and the next one starts where it differs.
// Nothing is guessed: a run from the tape has to end exactly like a full one (tapeCheck plays both and counts the differences).

#include "engine.hpp"

namespace synca::tape {
    inline int on = 1;          // (test bench) 0: every run from the start
    inline int full = 1;        // (test bench) 0: the ghost starts without the fields below, as before v1.0.27
    inline int check = 0;       // (test bench) 1: every run twice, with and without the tape
    inline long checks = 0, wrong = 0, savedTicks = 0;
    inline std::string firstWrong;

    // what the ghost did not take over from you at the start of a run
    void completeState(PlayerObject* ghost, PlayerObject* real);
    // one thing the button does in a run
    struct Event {
        int tick;
        bool down;
        bool operator==(Event const&) const = default;
    };
    // may this run use the tape; it is thrown away when anything about the moment is different
    bool ready(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool second, float dt);
    // puts the ghosts to where this run differs from an earlier one, at most to "most"; the tick (0 = from the start)
    int start(std::vector<Event> const& events, int most, bool second);
    // the ghosts as they are right before this tick, and before what the button does in it
    void write(int tick, bool second);
    void drop();
    // while this stands the ticks after the press are written down too
    struct Branches {
        Branches() { ++depth; }
        ~Branches() { --depth; }
        inline static int depth = 0;
    };
}