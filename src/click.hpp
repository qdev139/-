#pragma once

// ONE CLICK ON ITS WAY THROUGH THE INPUT LOGIC (v1.0.31, the rework).
//
// Before, one function of 1200 lines decided every click of every gamemode, with 65 ways out. Now:
//   - Click        everything that is known about the click being judged, filled in once (engine_intercept.cpp)
//   - the ORDER    a fixed list of stages (engine_intercept.cpp). A click goes through it from the top; the first stage that says something decides
//   - Brain        what is special about a gamemode, each one in a file of its own (brain_*.cpp): a change in one of them can not touch another
//   - the gate     pass() and hold() are the only ways a stage can end (click_gate.cpp). They write down WHO decided and WHY; the exported console
//                  has it for the last 40 clicks, "Explain inputs" shows it at once
//
//   1 the button is not ours (OFF, platformer, dead, a macro)      5 your own clicks on a known way (practice fix, pattern lock)
//   2 the straight fly has the ship                                6 the gamemode's own rules (corridor, middle of a gap, ball way, landing)
//   3 the spam assist, while you really spam                       7 orbs
//   4 direct input                                                 8 the search: does it live, and if not, when would it?

#include "engine.hpp"

namespace synca {

    enum class Who : uint8_t { You, Off, Filter, StraightFly, Direct, Spam, Practice, Wave, Ship, Cube, Ball, Ufo, Robot, Spider, Swing, Orb, Route, Behind, COUNT };
    char const* whoName(Who who);

    enum class Go : uint8_t { Next, Pass, Hold };   // not decided here / it goes to the game now / it waits

    struct Click {
        GJBaseGameLayer* base = nullptr;
        PlayLayer* layer = nullptr;
        PlayerObject* p1 = nullptr;
        PlayerObject* p2 = nullptr;    // the second icon of a dual you steer with one button, else null
        bool dual = false, down = false, changed = false;
        float mid = 0.f;               // where inside the physics step it came (Click Between Frames)
        int early = 0;
        std::string tag;               // the same for the log

        // which gamemodes are in it (one of the two icons is enough)
        bool wave1 = false, wave = false, ship = false, ufo = false, ball = false, swing = false, robot = false, spider = false, flyer = false, mini = false;
        int mode = 0;                  // SM_*

        // how you click
        bool spamHelps = false;        // the spam assist is on for this gamemode and you click faster than it starts at
        bool spamGoesOn = false;       // ... and it decides click by click (every gamemode but the wave)
        bool waveEdge = false;         // a controlled wave edge
        int gap = 0, spamGap = 0;      // ticks since the edge before this one; from which gap on it counts as a spam

        // what may happen with it
        int horizon = 0, most = 0;     // how far the ghost looks; the longest it may wait
        int hold = -1;                 // how long the ghost holds the button after a press (-1 = to the end)
        int cubeSpam = -1;             // a fast clicked cube: the gap of your clicks
        bool spamJump = false;         // and no orb is in it: it is judged like any other jump, only the wait stays short
        int cubeLook = 0;              // (the look-ahead without that)
        bool doubts = false;           // the ghost was wrong here before
        bool ledge = false;            // a press on a platform with an edge in reach
        bool grounded = false;
        bool idle = false;             // it does nothing by itself (a cube, ball, robot or spider in the air)
        bool quickDouble = false;      // the second click of a double click
        int airPick = -1;              // swing: the timing air_way.cpp likes best

        // which brain judges it
        bool waveJudge = false, robotPress = false, spiderPress = false, flap = false, shipEdge = false, groundPress = false;
        bool ownHold = false;          // robot: judged with the hold you usually make here
    };

    // ---- the gate (click_gate.cpp): how a stage ends
    Go pass(Click& c, Who who, std::string const& why);              // to the game, now, as you made it
    Go let(Click& c, Who who, std::string const& why);               // the same, and the memory of this place hears of it
    Go hold(Click& c, Who who, int ticks, std::string const& why);   // it goes out in this many ticks
    Go save(Click& c, Who who, int ticks, std::string const& why);   // the same for a click that would have died
    Go held(Who who, std::string const& why);                        // somebody else sends it (the hold search, the spam assist)
    void verdict(uint32_t id, Who who, int ticks, std::string const& why, bool now);
    inline uint32_t judgedId = 0;                                    // the ledger entry of the click being judged
    inline Who holdWho = Who::You;                                   // who the hold search works for

    // the queue: only these move what waits in it
    void queueShift(int left);          // the first one goes out in this many ticks, the ones behind it keep their distance
    void queueFlush(int from = 0);      // all of it goes out from this many ticks on, one a tick
    void queueCatchUp();                // all of it goes out as early as it can without a stroke shorter than yours (spam::leastStroke)
    void queueDrop(char status);        // the first one is taken out
    void queueClear(char status, std::string const& why = {});   // all of it is taken out (the ledger says what became of it)
    void queueWhy(int at, std::string const& why);

    // ---- the gamemodes
    struct Look {
        int base = 0;                   // ticks it lives as you made it
        SimEnd end = SimEnd::Ok;
        int air = -1;                   // (swing: known by arithmetic)
        bool usesOrb = false, orbKnown = false;
        bool doomed = false;            // it lands in a place nothing gets out of
        bool flapWish = false;          // it lives, another timing would suit your next click better
        bool steadyWish = false;        // it lives only with a click or a hold that is right on time
        bool byOrb = false;             // robot: it lives because of an orb on the way
        bool otherHold = false;         // robot: it lives, but only with another hold than you usually make here
        bool wish() const { return flapWish || steadyWish || doomed; }
    };
    struct Brain {
        Who who;
        int (*score)(Click const& c, int k, int target, SimEnd* end);          // how long it lives when it waits k ticks
        int (*search)(Click const& c, int base, int* landed);                  // all of it inside the click (releases, ship, spam)
        void (*first)(Click& c, Look& l);                                      // the click as you made it
    };
    Brain const& brainOf(Click const& c);
    Who whoOf(Click const& c);
    int plainScore(Click const& c, int k, int target, SimEnd* end);
    int plainSearch(Click const& c, int base, int* landed);
    extern Brain const CUBE, BALL, ROBOT, SPIDER, UFO, SWING, SHIP, WAVE;

    bool wayPlans(Click const& c);      // the way ahead decides about this click (ship, UFO, swing)

    namespace stage {
        // brain_wave.cpp
        Go spamWave(Click& c);          // the spam assist has the wave
        Go directWave(Click& c);        // your clicks, untouched
        Go waveBehind(Click& c);        // the edge before this one still waits
        Go waveYours(Click& c);         // fast wave clicks are yours when you say so
        Go practiceWave(Click& c);      // it has a place on your own way
        Go waveCorridor(Click& c);      // a death corridor: the walls say where it belongs
        Go waveHold(Click& c);          // every other controlled wave edge
        Go waveRaw(Click& c);           // it survives the whole look as it is
        // brain_ship.cpp
        Go shipCentre(Click& c);        // the middle of a tight gap
        // the others
        Go touchingOrb(Click& c);
        Go rhythm(Click& c);
        Go spamFollow(Click& c);        // Full flies the ball, the UFO and the spider
        Go spamPass(Click& c);          // a spam nobody helps with goes through as it is
        Go behind(Click& c);            // a click behind a waiting one
        Go letGoEarly(Click& c);        // a release just before the landing
        Go limits(Click& c);            // how far to look, how long it may wait
        Go usual(Click& c);             // what you usually do next here
        Go ballWay(Click& c);           // brain_ball.cpp
        Go airWay(Click& c);            // brain_air.cpp: the way ahead of a ship, a UFO or a swing, with your next clicks
        Go orbs(Click& c);              // click_orb.cpp
        Go practiceCube(Click& c);      // brain_cube.cpp
        Go judge(Click& c);             // click_judge.cpp
    }
}
