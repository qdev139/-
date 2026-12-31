#pragma once

// THE MACRO WINDOW (macro_window.cpp, v1.60.0): the bot's own menu, apart from the Synca menu. F3 or MACRO in the pause menu. Tabs:
// MACRO (record, play, save, load, editor, ghost), TOOLS (speedhack, TPS, frame stepper), LATE CLICK, GUIDE, RENDER, SETTINGS (the buffer
// and Click Between Frames off for the bot, AutoFix). It can stay open while you play: it only takes clicks that land on it.

namespace cocos2d {
    class CCPoint;
}

namespace synca::mc::window {
    void toggle();
    void open(int tab = -1);
    // opened out of a button: the window grows from that point (screen space) and goes back into it when it closes
    void open(int tab, cocos2d::CCPoint const& from);
    void close();
    bool isOpen();
    // the MACRO / EDITOR buttons of the pause menu ([ or the window's SETTINGS)
    bool pauseButtonsShown();
    void setPauseButtonsShown(bool shown);
}

// the speedhack: the whole game runs slower or faster (the music pitched with it when "music follows" is on); 1.00x = normal
namespace synca::mc::tools {
    float speed();
    void setSpeed(float value);
    bool musicFollows();
    void setMusicFollows(bool on);
    // the frame time a scheduler update gets (the speedhack in a level; the recorder's fixed step wins over it)
    float scaledDt(float dt);
    // the music's pitch for the speed (a level opened / closed, the speed changed)
    void applyPitch(bool inLevel);
}
