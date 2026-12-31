#pragma once

// MACRO 2.0, milestone 6: THE CLICK GUIDE (macro_guide.cpp). The loaded macro's own clicks (only the ones recorded or edited: never the
// ones added to match the game's held state) drawn on the level while you play it yourself: osu-style approach circles that close over
// 3 seconds onto where the macro pressed, a vertical line through that spot, a rhythm lane at the top of the screen, notes sized by the
// click's measured window (the editor's WINDOWS) and a red "!" where the window is 2 ticks or less. SNAP (early only): a press of yours a
// few ticks before the macro's press is held and given at the macro's step. LET GO: a hold of yours that matches a macro click ends at the
// macro's release.

class PlayLayer;

namespace synca::mc::guide {
    void load();
    bool isOn();
    void beforeStep(PlayLayer* layer);
    // your press / release (before the buffer); true = Synca took it (a snapped press waits for the macro's step)
    bool onRawInput(PlayLayer* layer, bool down, bool isPlayer1);
    void onQuit();
}
