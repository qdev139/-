#pragma once

// WHY YOU DIED (v1.0.35). After every death the check of miss_meter.cpp plays the end again with your last click moved. What it finds comes here and
// is put next to what the buffer did with that click, so a death gets a reason instead of a guess:
//   you were late / you were early / the mod held it too long / the mod let it go too early / an assist made the click / something the check could
//   not see / no single click would have saved it / it could not be repeated
// The reason stands in the terminal and in death-log.txt. The last deaths are kept as files (deaths\...): your raw clicks since the attempt began,
// your settings and the level, so the same death can be played again in a test (tools\selftest\replay.inc). All of it stays on this PC.

#include <string>

class PlayLayer;
class GameObject;

namespace synca::deaths {
    enum class Why { YouLate, YouEarly, ModLate, ModEarly, Assist, Unseen, NoWay, Unsure, COUNT };

    struct Answer {
        enum class Kind { Moved, Lives, Elsewhere, NoMove, NotChecked } kind = Kind::NotChecked;
        int dir = 0;            // -1: the click had to come earlier, +1 later
        double ticks = 0.0;     // ... by this many (at 240 a second)
        bool press = true, afterDeath = false;
        int tick = -1;          // when the game got that click
        float x = 0.f;
        int most = 0;           // how far the clicks were moved
    };

    bool on();                  // the reasons and the kept deaths ("why-died")
    bool hintsOn();             // "a bit sooner here" ("late-hints")
    void beforeStep(PlayLayer* layer);
    void onRaw(PlayLayer* layer, bool down, bool isPlayer1);
    void onDeath(PlayLayer* layer, GameObject* object);   // the check begins (or cannot)
    void answer(Answer const& a);
    void onReset(PlayLayer* layer);
    void onQuit();
}
