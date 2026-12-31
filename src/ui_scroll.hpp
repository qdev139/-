#pragma once

// THE WHEEL OVER SYNCA (v1.63.0). Zoom mods (Zoooom!) hook CCMouseDispatcher::dispatchScrollMSG and zoom the game on every wheel turn, so
// scrolling a Synca list or zooming the path editor zoomed the game too. Now a wheel turn over a Synca panel goes to that panel only: a hook
// that runs before the others gives it to the panel under the mouse and stops there. Anywhere else the wheel goes on as before.

namespace cocos2d {
    class CCNode;
}

namespace synca::ui {
    // the wheel over `node` (its box on the screen, while it is shown) goes to it alone; `node` must be a CCMouseDelegate (a ScrollLayer,
    // a CCLayer with scrollWheel). Forgotten by itself when the node goes.
    void claimWheel(cocos2d::CCNode* node);
}
