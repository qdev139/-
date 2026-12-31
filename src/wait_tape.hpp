#pragma once

// THE TAPE (v1.0.27). Every delay that is tried goes through the same ticks until its press, and every "is there a way on after it" goes through the
// same flight until its next click. They were played again for each one. Now a run writes them down and the next one starts where it differs.
// Nothing is guessed: a run from the tape has to end exactly like a full one (tapeCheck plays both and counts the differences).
//
// The idea and the list of the player's fields come from Afterflow 2.30.18 (github.com/prsevend/afterflow), used under its license:
//   MIT License. Copyright (c) 2026 prsevend (Afterflow)
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the
//   "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
//   following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
//   Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
//   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
//   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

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