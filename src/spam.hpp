#pragma once

// THE SPAM ASSIST (v1.0.15, written new). One brain instead of five that took the wave from each other: engine_spam.cpp keeps a map of the next
// 0.6 seconds (spam_map.hpp) and asks it for every click.
//  - THE SPAM GUARD: below your "starts at" clicks a second nothing here does anything, the normal buffer has every click.
//  - SAFE: your clicks stay as you make them; one that would kill you waits a little.
//  - AGGRESSIVE: every click goes out at the tick that keeps you in the middle, away from spikes and saws. When you are late it clicks for you at
//    the last moment (practice mode, or with "Allow assists in normal runs"), and your own click then counts as that one.
//  - FULL: while you spam the assist flies the zigzag itself (the same rule; without it it works as Aggressive).
// The longest wait of a click is the buffer's own window for the gamemode. The other gamemodes use the buffer with the same levels.

#include "engine.hpp"
#include "shapes.hpp"

namespace synca::spam {
    // v1.0.30: the wave is the buffer's: the spam assist is off, or you click slower than it starts at (it used to be enough that it was switched on)
    bool offDuty();
    inline bool dutyByCps = true;   // (the test bench turns it off to compare)
    inline bool askLog = false;
    inline bool beatOn = true;    // v1.0.31: the even beat of a spammer (spam_map.hpp); the test bench turns it off to compare
    inline float beatCost = 1.5f, tinyCost = 6.f, quickCost = 20.f;
    // v1.0.31 NO TINY DOUBLE CLICKS: while you spam, a click that was held back must not leave a stroke behind that is much shorter than the ones you make
    inline int testBeat = 0;       // (the made-up player of the test bench clicks in a beat too)
    inline bool evenOn = true;
    inline float evenPart = 0.6f;  // the least of your usual stroke that stays
    inline int evenMost = 7;       // (and never more than this is asked for, 240-ticks)
    inline int waveLow = 5, waveHigh = 5;   // the same for the wave, whose map weighs it against the room it leaves
    int strokeNow();               // ticks since the button changed for the game
    int evenStroke(bool down);     // how long the stroke that this edge ends has to be; 0 = you do not spam
    int leastStroke(bool down);    // ... for clicks that wait behind each other: at least 1, and known from your first click on
    inline int followLeaps = 1;   // (the test bench turns it off to compare)
    enum Level : int { L_OFF = 0, L_SAFE, L_AGGRESSIVE, L_FULL, L_COUNT };
    inline constexpr char const* LEVEL_NAMES[L_COUNT] = { "Off", "Safe", "Aggressive", "Full" };

    inline constexpr int START_LOW = 4, START_HIGH = 20, WAIT_HIGH = 32, CPS_LOW = 8, CPS_HIGH = 20;

    // the settings: read from the saved values (older setups are taken over), written one gamemode at a time
    void load();
    void save(int mode);
    void saveAll();
    // Safe, Aggressive or Full in every gamemode
    void preset(int level);
    // the preset all gamemodes stand on now, or -1 when they differ
    int presetNow();

    // the help this gamemode is set to (0 when the whole assist is off)
    int level(int mode);
    // what it does right now: Full without the permission to add clicks works as Aggressive
    int levelNow(int mode);
    // may clicks be added here (practice mode, or "Allow assists in normal runs")
    bool mayAdd();
    // does this level press the button by itself in this gamemode; and does it anywhere, as it is set now (the AUTO INPUTS ON text)
    bool canAdd(int mode, int level);
    bool adds();
    // the spam guard: you click fast enough for this gamemode's help
    bool spamming(int mode);
    // LEARNING (v1.0.18): the spots where Full crashed, kept per level
    void learnLoad(std::string const& key);
    void learnSave(bool always = false);
    void learnCrash(PlayLayer* layer, GameObject* object);
    void learnForget();             // (the test bench)
    size_t learned();
    extern bool g_learnOn;
    extern std::string g_learnNote;
    bool resting();                 // your next click is overdue: you stopped
    bool fresh();                   // you spam right now: three presses without a rest
    double fingerCps();
    // the longest a click may wait in this gamemode (physics ticks)
    int longestWait(int mode, bool down);
    // the assist is on for the icons as they are now, and you spam (every gamemode but the wave asks this)
    bool helps(PlayerObject* p1, PlayerObject* p2);

    // every edge of your finger, whatever the gamemode (the guard counts here)
    void finger(PlayerObject* p1, PlayerObject* p2, bool down);

    // a wave edge of yours
    enum class Edge { NotMine, Pass, Held };
    // v1.0.23 DEATH CORRIDORS: the assist is off and you click fast between two walls. No usual rhythm says where such a click belongs, the walls do:
    // your own click waits the few ticks to the best place. Nothing is ever clicked for you here.
    // pattern: a wider passage, but where your next clicks usually come here is known: judged with those
    Edge corridorEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool pattern = false);
    inline int patternOn = 2;   // 0 = off, 1 = a click that lives stays where you made it, 2 = it also leaves your next clicks their room
    bool knowsPattern(PlayerObject* p1, bool down);
    // v1.0.25, the map finds no way: 0 = the edge goes out at once, 1 = the ghost judges it (engine_wavehold.cpp, with your whole window)
    inline int ladder = 1;
    inline int hopeless = 1;   // v1.0.24, no way lives (assist off): 0 = the longest way, 1 = the edge goes out as you made it, 2 = only a release does
    // it goes into a wall this soon (240-ticks), and so does every turn it could make before that? Then it is one, however fast you click
    inline int corridorLife = 26;
    bool inCorridor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual);
    Edge onEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down);
    // every physics tick of Player 1, before the queue is delivered
    void tick(PlayLayer* layer, PlayerObject* p1);
    // Full flies the wave now (your clicks only say that you still spam)
    bool driving();
    void stop(PlayLayer* layer, char const* why);
    void onLevelStart();

    // for the screen and the log
    std::string statusText();
    std::string settingsLine();
    std::string debugLine();
    // Aggressive made a click before your finger did (you were late): the game's button is one click ahead of it
    bool ahead();
    struct Counters {
        long edges = 0, moved = 0, waited = 0, flips = 0, maps = 0;
        double mapMs = 0.0, mapTop = 0.0, askMs = 0.0;
        long asks = 0;
    };
    Counters& counters();
    // the test bench: the map as it is now, made new when needed (nullptr = no wave)
    class Map const* mapFor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int full, int* at);
    std::vector<shapes::Leg> const& testWay();
}
