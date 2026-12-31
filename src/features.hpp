#pragma once

// the alpha's Experimental extras (features.cpp): death warning, showcase mode, explain every death (on screen), replay ghost
namespace synca::features {
    void load();
    bool showcase();                                       // hide every Synca visual in the level
    void afterStep(PlayLayer* layer);
    void onDeath(PlayLayer* layer, GameObject* object);
    void onReset(PlayLayer* layer);
    void onQuit();
}
