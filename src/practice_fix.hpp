#pragma once
#include "synca.hpp"

// THE PRACTICE FIX FOR THE BUFFER (v1.0.20), the way a macro is fixed in practice mode: every click the game gets is kept with its place; at a
// respawn everything after that checkpoint is thrown away. What is left is one clean way through the level. The buffer uses it to know where your
// clicks belong: an early click waits for its place on that way (the ghost has to agree), instead of for a guess of what you do next.
// It never clicks for you and never makes a click earlier. A death teaches it nothing: the clicks before it may be the ones that led there
// (measured: learning from failed runs made it worse than knowing nothing), so only checkpoints and finished runs count.
namespace synca::pfix {
    void load(GJGameLevel* level);           // the level opens
    void save();
    void forget();
    void onSent(PlayLayer* layer, bool down, bool player1);   // the game gets this edge
    void onDeath(PlayLayer* layer);
    void onStored(PlayLayer* layer, CheckpointObject* checkpoint);
    void onLoaded(CheckpointObject* checkpoint);
    void onReset(PlayLayer* layer);
    void onComplete(PlayLayer* layer);

    // a wave edge that was just made: ticks it should wait (0 = goes now, it is right), -1 = the way does not know
    // locks: the pattern lock may answer too (not while the spam assist decides)
    int waveWait(PlayLayer* layer, PlayerObject* p1, bool down, int most, bool locks);
    char const* source();
                    // who answered last: "practice fix" or "pattern lock"
    // the same for an edge behind one that still waits: its place in the queue, -1 = not known
    int waveFollow(bool down, int most);
    // cube, ball, robot ...: ticks until the press of the way near here (-1 = none), and how it goes on from there
    struct Next {
        int press = -1, hold = -1, next = -1, nextHold = -1, second = -1;
    };
    Next pressNear(PlayerObject* p1, bool down);
    // THE PATTERN LOCK (v1.0.25+, the user: "i do the click pattern correctly 4 times and then next time it just goes on a different route"). A press
    // or a release the game got at the same place on three tries, and that you lived through, is locked: one other try no longer changes what is
    // known here. It goes when another way lived five times with no good try of the old one between, or when it killed you four times in a row.
    Next lockedNear(PlayerObject* p1, bool down);
    int lockedNext(float x, bool down, float* out, int most);   // the x of your next wave edges after one made here
    size_t lockedCount();
    size_t learnedCount();
    // a cube press: ticks it should wait. Only when it dies as it was made, with your own next clicks, and lives at its place on the way;
    // -1 = nothing to say
    int pressWait(PlayLayer* layer, PlayerObject* p1, int most);
    size_t count();                          // clicks on the way
    void onNoclip();                         // a crash that noclip hid: this run teaches nothing any more
    std::string statusText();                // "known up to 43 %"
    std::string percentText();               // "43 %", "-" when nothing is known
}