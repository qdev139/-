#pragma once

// TOO EARLY / TOO LATE (v1.0.19, Fun tab): after a death it says how far off your last click was. miss_meter.cpp explains how it finds out.

class PlayLayer;

namespace synca::miss {
    // the setting's place in FUN_NAMES
    inline constexpr int FUN_INDEX = 20;

    void beforeStep(PlayLayer* layer);
    // an input the game took (after the buffer), and one of your fingers (it also comes while you are dead)
    void onDelivered(PlayLayer* layer, bool down, bool isPlayer1);
    void onRaw(PlayLayer* layer, bool down, bool isPlayer1);
    void onDeath(PlayLayer* layer);
    void onReset();
    void onQuit();
    void frame(float dt);
}