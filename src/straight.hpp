#pragma once

#include "engine.hpp"

// SHIP STRAIGHT FLY (v1.0.11, engine_straight.cpp): the middle line of a tight gap, for the ship.
//   drive()  "Switch the ship for me": holds the ship on the line with a steady click rate (13 CPS by default)
//   centre() "Center me in tight gaps": your own ship clicks, each moved a few ticks so that you stay on the line
namespace synca::straight {
    // the ship's motion, per physics tick, "up" = against its gravity. The game gives a ship that goes up faster than FALLS another acceleration
    // than one that is slower or falls (v1.0.31: measured tick by tick; it was taken for 0 before)
    struct Kin {
        float holdUp = 0.f, holdFall = 0.f, letUp = 0.f, letFall = 0.f;   // change of the speed: holding / let go, while it goes up / falls
        float move = 0.f;                                                // units per tick for a speed of 1
        float top = 8.f, low = -6.4f;
    };
    inline float FALLS = 1.916f;
    inline float flipKeeps = 0.5f;   // (a gravity portal leaves this much of the speed)
    Kin kinOf(PlayerObject* p);
    inline float faster(Kin const& k, float v, bool held) {   // the speed a tick later
        return std::clamp(v + (held ? (v > FALLS ? k.holdUp : k.holdFall) : (v > FALLS ? k.letUp : k.letFall)), k.low, k.top);
    }
    // every tick of Player 1: learns the ship's real acceleration
    void learn(PlayerObject* p1);
    // true = the line holder has the button in this tick
    bool drive(PlayLayer* layer, PlayerObject* p1);
    // the line holder has the button (your clicks are kept as what you want to do afterwards)
    bool owns();
    // your ship edge: how many ticks it should wait (0 = goes now), -1 = not a tight gap, somebody else decides
    int centre(PlayLayer* layer, PlayerObject* p1, bool down);
    // (the test bench: the numbers of the plan for your own clicks)
    inline int planAhead = 1, enterTicks = 24, waitMost = 12, lateGuess = 2, planLook = 72;
    inline bool bothWalls = true;    // (false = a wide room is followed along its floor, as before v1.0.39)
    inline int bridge = 30, oneSide = 1;   // units of air between two pieces that still count as one wall; 1 = a wall on one side alone gives a line too
    void forget();
    // how far the ship is from the line right now (the test bench), 1e9 = no line here
    float offLine();

    // v1.0.12 the preview on the Straight fly page: one flight through a test tunnel, tick by tick (heights from the tunnel's middle)
    struct Rehearsal {
        struct Dot { int t; float y; bool down; int waited; bool assist; };
        std::vector<std::pair<float, float>> room;   // where the ship's middle may be
        std::vector<float> line;                     // NAN = the assist does nothing here
        std::vector<float> with, alone, tilt;
        std::vector<Dot> dots;                       // every press and release of the flight with the assist
        float body = 30.f, dx = 1.3f, offWith = 0.f, offAlone = 0.f;
        int moved = 0, kept = 0;                     // your clicks in the tight parts: made to wait / left alone
    };
    Rehearsal rehearse(bool automatic);   // true = "Switch the ship for me"
}