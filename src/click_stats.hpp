#pragma once

// YOUR CLICKS, COUNTED (the Click graph page): for every level and for all of them together: how early each click was (= how far the buffer
// moved it), the ones that came too late, where in the level, in which gamemode, and what the last click before a death was.
// It only watches: nothing in here changes a click, a delay or a decision of the buffer.

#include <Geode/Geode.hpp>
#include <array>
#include <string>
#include <vector>

namespace synca::clickstats {
    constexpr int EARLY = 33;     // 0 (on time) .. 31, 32 = 32 or more ticks early
    constexpr int PLACES = 50;    // the level in steps of 2 %
    constexpr int MODES = 8;
    constexpr int CAUSES = 4;     // no click near it, a click too late, after a moved click, after a click on time
    constexpr int RECENT = 72;
    constexpr int LATE = 127;     // in `recent`: it came too late

    struct Rec {
        std::string key, name;
        uint32_t clicks = 0, moved = 0, late = 0, deaths = 0, attempts = 0, seconds = 0, best = 0;
        uint64_t early = 0;       // the sum of all ticks early
        int64_t last = 0;         // when it was played last (unix seconds)
        std::array<uint32_t, EARLY> hist {};
        std::array<uint32_t, PLACES> where {}, whereMoved {}, whereDeaths {};
        std::array<uint32_t, MODES> modeClicks {}, modeMoved {}, modeLate {};
        std::array<uint32_t, CAUSES> cause {};
        std::vector<int> recent;  // the newest last
    };

    void open(PlayLayer* layer);              // a level was opened
    void attempt();
    void onRaw(PlayLayer* layer, bool down, bool p2);        // you pressed
    void onDelivered(PlayLayer* layer, bool down, bool p2);  // the game got it
    void onDeath(PlayLayer* layer);
    void close();                             // the level is left: written to the disk
    void flush();                             // the game closes

    Rec const& all();                         // every level together
    std::vector<Rec const*> levels();         // the last played first
    Rec const* find(std::string const& key);
    std::string currentKey();                 // the level that is open ("" = none)
    void forget(std::string const& key);      // "" = everything
    // the text of a record and back (one line; tools/tests check it)
    std::string write(Rec const& rec);
    bool read(std::string const& line, Rec& rec);
}
