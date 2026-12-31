#pragma once

// THE TERMINAL (the hexagon redesign): the panel over the level that shows what the buffer does with each click.
// It only shows: every line, number and colour comes from the engine (say / sayLine, lastPerf...), nothing here changes an input.

#include <Geode/Geode.hpp>

namespace synca::terminal {
    // builds buf.panel (hidden or shown as buf.panelOpen says) and adds it to the level's layer
    void build(cocos2d::CCNode* level);
    // what a line of the log is: 0 = information, 1 = a fix (the buffer or an assist changed something for you), 2 = an error (nothing could be
    // done, something was wrong or slow, a death), and its colour
    int kindOf(std::string const& line);
    cocos2d::ccColor3B colorOf(std::string const& line);
    // the newest lines, the stage and the timing bars (called when something new was said)
    void refresh();
    // the test copy's own mouse button: -1 = read the real one, 0 up, 1 down
    inline int testButton = -1;
}
