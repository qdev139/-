#pragma once

// v1.57.0: THE MACRO, THE MACRO EDITOR, THE MACRO WINDOW AND RENDER ARE REMOVED (their sources are in backups/removed-v1.56.0).
// What is left under this name is what the rest of Synca still uses (core.cpp): the physics step hook, the step an input belongs to,
// hidden player copies, the gamemode names and the frame stepper's keys and HUD.

#include "engine.hpp"

namespace synca::macro {

    struct Input {
        int frame = 0;
        bool down = false;
        bool p2 = false;
        bool locked = false;
    };

    enum class Mode { Idle };
    inline Mode mode = Mode::Idle;
    inline bool sending = false;

    // the frame stepper
    inline bool stepper = false;
    inline int stepRequests = 0;

    PlayerObject* makeSeedPlayer(PlayLayer* layer);
    void freeSeedPlayer(PlayerObject* p);
    int frameNow(GJBaseGameLayer* layer);
    int inputFrame(GJBaseGameLayer* layer);
    // a physics step is running right now (an input now lands inside it, not between two steps)
    bool insideStep();
    char const* modeName(int sm);
    void toast(std::string const& text, bool warn = false);
    void refreshStepperHud(PlayLayer* layer);
    inline bool editorOpen() { return false; }
}
