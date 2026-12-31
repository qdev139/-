#pragma once

// THE FRAME STEPPER with history (stepper.cpp): forward one step, BACK one step as far as the start of the attempt, hold either key to
// keep going, click while it stands still.
namespace synca::stepper {
    inline bool replaying = false;      // the stepper is handing logged inputs to the game (they are not logged again)
    inline bool rewinding = false;      // a backward step is loading a checkpoint (resetLevel must not throw the history away)

    void toggle(PlayLayer* layer);
    void stepBack(PlayLayer* layer, int steps);
    void holdForward(bool down);
    void holdBack(bool down);
    // per display frame while the stepper is on (holding a key keeps stepping)
    void frame(PlayLayer* layer, float dt);
    // physics step hooks (macro.cpp, processCommands)
    void beforeStep(PlayLayer* layer);
    void afterStep(PlayLayer* layer);
    // every press / release that reaches the game (hooks_basegame.cpp)
    void noteInput(GJBaseGameLayer* layer, bool down, bool isPlayer1);
    void onReset(PlayLayer* layer);
    void onQuit();
    int historyStart();
    int historyCheckpoints();
    size_t historyBytes();                   // v1.65.0: what the history weighs
    size_t emergencyFree(char const* why);   // the Crash Guard: the older half goes (memory short); returns the bytes freed
}
