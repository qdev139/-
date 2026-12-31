#pragma once

#include <string>

// UI-only models for the Sora desktop shell. Gameplay remains in Studio / BufferState;
// these structs describe presentation and never feed values back into prediction code.
namespace synca::gui {

enum class Tab : int {
    Buffer = 0,
    Prediction = 1,
    Visuals = 2,
    Gamemodes = 3,
    OrbTiming = 4,
    Keybinds = 5,
    ClickGraph = 6,
    Path = 7,
    Advanced = 8,
    AltAssist = 9,
    StraightFlight = 10,
    Fun = 11,
    Display = 12,
    Language = 13,
    Presets = 14,
    Macro = 15,
    Engine = 16,
    PerLevel = 17,
    Experimental = 18,
    Themes = 19,
    ClickSync = 20,
    StageSwitch = 21,
    Home = 22,
};

struct MediaState {
    int opacity = 45;
    int blur = 8;
    std::string themeName = "Sakura Red";
    std::string detail = "Embedded theme";
};

struct BufferCardState {
    bool rescue = true;
    bool releaseSave = true;
    bool landingQueue = true;
    bool subTick = true;
    bool rejectDeathJump = false;
    int rescueTicks = 16;
    int landingTicks = 8;
};

struct AssistCardState {
    bool altAssist = false;
    bool spamStabilizer = false;
    bool straightFlight = false;
    bool dualProtection = true;
    int targetCps = 14;
    bool competitive = false;
};

struct SoraGuiState {
    Tab activeTab = Tab::Home;
    int scalePercent = 100;
    bool lightMode = false;
    MediaState media;
    BufferCardState buffer;
    AssistCardState assist;
};

} // namespace synca::gui
