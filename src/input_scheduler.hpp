#pragma once

// THE TIMING ENGINE (v1.76.3, milestone M3).
//
// ONE EXIT TO THE GAME. Every press / release Synca gives the game (the buffer, the assists, the drive, macro playback, the click guide)
// goes through sched::execute; your own clicks that pass through untouched are reported with noteDelivered. So one place knows every
// game-facing edge: it refuses an edge that conflicts with the owner of the button (a macro that plays owns it), refuses the same edge
// sent twice in one tick by two subsystems, and records each edge with a fractional tick stamp.
//
// FRACTIONAL TIMING, honestly. GD 2.2 applies a button at a physics step: without Click Between Frames every input lands ON a tick (the
// fraction the stamp shows is when your click ARRIVED inside that tick, measured with the clock, not where the physics used it). With
// CBF the input is used inside the step: then the stamp's fraction is the physics one (CBF's own position inside the step). The lag map
// line "timing" reports what was measured (how many clicks arrived mid-tick, and whether CBF was there to use it).
//
// OPTIONS (menu: under Performance guard; phone: Alternate Assist 2.0 list)
//   - Delta-time normalization: after a lag spike the level does not jump: the late time is given to the game over the next frames (the total
//     stays exact, so the music fits again a moment later; a pause over 0.25 s passes as it is). The game still runs its own whole physics
//     steps, only when they run changes. Frames without a spike pass untouched. Off while Click Between Frames is on (it times the frames).
//   - Sub-frame interpolator: the icon's position at the moment of a click is estimated between two physics steps: the click marks of the
//     input trail stand there, and the explain log says it (never used as a physics state).
//   - Auto-safety gate: no buffered edge waits longer than 0.1 s; every time the gate acts it says why. Edges are never dropped by it.
//   - Lag map: per physics tick the time of each Synca job: live bars on the Engine page, a spike is written to the log with the job that
//     caused it, and a summary goes to lagmap.txt at the end of a level.
//   - Crash-proof runs: see run_progress.hpp.

#include <Geode/Geode.hpp>
#include <string>

namespace synca::sched {

    enum class Source : uint8_t { Buffer, Assist, Drive, Macro, Guide, Rescue, Other };
    char const* sourceName(Source s);

    struct Stamp {
        int tick = 0;
        float frac = 0.f;   // 0..1 inside the tick
        double value() const { return tick + static_cast<double>(frac); }
    };

    // ---- the one exit: false = refused (the reason is logged)
    bool execute(GJBaseGameLayer* layer, bool down, bool player1, Source src);
    bool allowed(bool down, bool player1, Source src);   // what execute would decide (nothing is sent)
    // an edge reached the game (from execute or your own click passed through)
    void noteDelivered(bool down, bool player1, bool injected);
    // your physical click arrived (stamped)
    Stamp noteRaw(bool down);
    float fracNow();   // where inside the current tick this moment is (clock; 0 when unknown)

    // ---- per physics tick / frame
    void onTick(PlayerObject* p1);          // Player 1's update, first thing
    float evenFrame(float seconds);         // the level's own update, once a frame: the time it gets (see the options)
    float frameDt(float rawDt);             // the frame time for Synca's measures (ms; the evened one when the option is on)
    void attemptStart();                    // a new attempt: no late time is carried into it

    // ---- interpolation (an estimate between two physics samples, never a physics state)
    bool interpolate(float frac, float& x, float& y);
    bool clickMark(float& x, float& y);     // where the icon was when you clicked (the last click, if it is a tick old at most)

    // ---- the safety gate
    int gateMaxWait();                       // ticks (at the running rate); 0 = gate off
    void gateNote(char const* why, int waited);

    // ---- the lag map
    struct TickCost {
        double update = 0.0, predictor = 0.0, path = 0.0, scheduler = 0.0, state = 0.0, click = 0.0;
        int objects = 0;
    };
    TickCost& costNow();                     // the jobs of this tick add their time here
    void endTick(float frameMs);             // after the per-tick jobs
    void levelEnd(std::string const& levelName);
    std::string statusText();
    struct LagView {
        std::string level;
        long ticks = 0, spikes = 0;
        double mean[6] {}, worst[6] {};      // ms per tick: game update, predictor, path, delivery, state, click
        double frameMean = 0.0, frameWorst = 0.0;
        bool live = false;                   // this level is running
    };
    LagView lagView();                       // this level, or the last one that was measured
    char const* jobName(int i);

    // ---- crash-proof runs: a backup of the best normal / practice % and the attempts per level (runs/progress.json, written
    // atomically when they change); on level open a backup higher than the game's save is put back (never a 100 %), and
    // runs/recovery.txt says what was put back
    void progressLevelOpen(GJGameLevel* level);
    void progressTick(bool now = false);

    // ---- the options (index into TIMING)
    constexpr int TIMING_COUNT = 5;
    struct TimingInfo {
        char const* key;
        char const* label;
        bool def;
    };
    extern TimingInfo const TIMING[TIMING_COUNT];
    bool option(int index);
    void setOption(int index, bool on);
    std::string optionStatus(int index);     // one line for the menu: what it is doing now
    enum : int { OPT_DT_NORMALIZE = 0, OPT_INTERPOLATE = 1, OPT_SAFETY_GATE = 2, OPT_LAG_MAP = 3, OPT_CRASH_PROOF = 4 };
}
