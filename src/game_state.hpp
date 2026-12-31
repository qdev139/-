#pragma once

// SHARED GAMEPLAY STATE (v1.76.0, milestone M1). One owned copy of what the game looks like this physics tick, taken once at the top of
// Player 1's update (hooks_player.cpp), before any assist runs. Every planner reads the same picture (the wave planner, the drive, the
// confidence report, the HUD) instead of each one reading the live PlayerObject at a slightly different moment of the tick.
//
// Rules:
//   - plain values only: no GameObject* / PlayerObject* is kept (nothing here can dangle or be read from another thread)
//   - written on the main thread only, by capture(); now() hands out a const reference
//   - "valid" is false outside a level and on the first tick of an attempt (nothing was captured yet)

#include <cstdint>

class PlayLayer;
class PlayerObject;

namespace synca::state {

    enum class Mode : uint8_t { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing, Unknown };

    struct PlayerSnap {
        bool present = false;
        float x = 0.f, y = 0.f;
        float vx = 0.f;            // units per physics tick (measured: the x step of the last tick)
        double vy = 0.0;           // the game's own y velocity
        float rot = 0.f;
        float halfW = 0.f, halfH = 0.f;
        Mode mode = Mode::Unknown;
        bool mini = false, upsideDown = false, sideways = false, dead = false, onGround = false;
        bool held = false;         // the input the game has now (after Synca's edits)
        bool realHeld = false;     // the button as you hold it
        float speed = 1.f;         // the player speed factor (portal speed)
    };

    struct GameSnap {
        bool valid = false;
        int tick = 0;              // Synca's physics tick counter
        int tps = 240;             // the physics rate now
        int attemptTick = 0;       // the tick the attempt started
        bool platformer = false, dual = false, twoPlayer = false, practice = false;
        float percent = 0.f;
        PlayerSnap p1, p2;
        // what is around (counts, for the confidence report)
        int moversNear = 0;        // objects seen moving within 360 units of the player this tick
        int fastestMoverX = 0;     // the x step (units per tick, rounded) of the fastest mover near the player
        int triggerPlans = 0;      // objects the level's triggers will move in the next seconds (trigger_plan)
        bool triggersKnown = false;   // the level's triggers were read (trigger_plan is ready)
        long long serial = 0;      // +1 per capture
    };

    // take the copy (Player 1's update, before the assists)
    void capture(PlayLayer* layer, PlayerObject* p1);
    // the copy of this tick (valid = false when nothing was captured this attempt)
    GameSnap const& now();
    // forget everything (level start / quit)
    void reset();
    char const* modeName(Mode mode);
}
