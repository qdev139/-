#pragma once

// MACRO 2.0, milestone 1: the recorder and the player in the game (macro_session.cpp). The timeline itself is macro_core.hpp.

#include "macro_core.hpp"

#include <filesystem>
#include <string>
#include <vector>

class PlayLayer;
class PlayerObject;

namespace synca::mc {

    enum class State { Idle, ArmedRecord, Recording, ArmedPlay, Playing };

    State state();
    float playFraction();   // v1.66.0: 0..1 of the playback
    Macro const& macro();
    bool sending();          // playback is handing an input to the game right now
    bool blocksInput();      // a macro plays: your own clicks are left out

    // the controls (Macro tab, record / play keys)
    void toggleRecord();
    void togglePlay();
    bool save();
    bool loadNext();
    void clear();
    void openFolder();

    // the Macro tab's live lines
    std::string stateLine();
    std::string macroLine();
    std::string messageLine();
    std::string timingLine();

    // hooks
    void onLevelInit(PlayLayer* layer);
    void onReset(PlayLayer* layer);
    void onQuit(PlayLayer* layer);
    void onComplete();
    void beforeStep(PlayLayer* layer);
    void afterStep(PlayLayer* layer);
    void onRawInput(PlayLayer* layer, bool down, bool isPlayer1);
    void onDeliveredInput(PlayLayer* layer, bool down, bool isPlayer1);
    // v1.70.7 the library: saved macros (this level's first), load one, delete one (only inside the macros folder)
    std::vector<std::filesystem::path> library();
    bool loadPath(std::filesystem::path const& path);
    bool deletePath(std::filesystem::path const& path);
    void restoreCbfIfPending();
    // the buffer and Click Between Frames off while a session, late click rescue or the click guide needs them off (`force` = now)
    void updateEnvironment(bool force = false);
    void restoreEnvironmentNow(char const* why);   // v1.77.0: the main menu / the game closing
    void onOrbUsed(PlayLayer* layer, PlayerObject* player, int objectId);   // v1.77.0: a marker (recording only)
    std::string environmentLine();

    // the exact copy of your icons at 0% of the open level (the ghost starts from it); nullptr before the level's first step
    PlayerObject* startCopy(int player);
    bool startIsDual();
    // the editor's SAVE: the edited macro becomes the loaded one (refused while recording or playing)
    bool replaceMacro(Macro const& edited);
    // late click rescue: the press the game took at `takenFrame` really counts from `usedFrame` (recording: it moves there)
    void onRescuedPress(PlayLayer* layer, int takenFrame, int usedFrame);
    // late click rescue (v1.63.0): the release the game took around `takenFrame` really came `later` steps later (recording: it moves)
    void onRescuedRelease(PlayLayer* layer, int takenFrame, int later);
    // the path editor (macro_editor.cpp)
    void openEditor();
    bool editorOpen();
    // a line for the Macro tab (and the log)
    void postMessage(std::string const& text);
    // the ghost plays the loaded macro through the open level and reports (macro_ghost.cpp)
    void ghostTest();
    std::string ghostLine();
}
