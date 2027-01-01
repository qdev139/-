#pragma once

// MACRO 2.0, milestone 2: THE GHOST (macro_ghost.cpp). A hidden copy of your icons plays a whole macro through the real level with the
// game's own player physics (the input buffer's ghost code: every gamemode, orbs, pads, gravity, size and speed portals, collisions), from
// the exact copy of your icons taken at 0% when the level started. Gamemode portals, dual and solo portals and teleport portals are taken
// from the ghost's own collisions. It runs in time slices (a few ms per frame) and keeps a saved state every few seconds of level, so an edit
// only runs again from the saved state before it, and AutoFix can try a timing from there. The real icons and the level are never changed:
// everything a slice touches is put back before it returns.

#include "corridor.hpp"
#include "late_save.hpp"
#include "macro_core.hpp"

#include <string>
#include <unordered_set>
#include <vector>

class PlayLayer;
class PlayerObject;
class GameObject;

namespace synca::mc {

    struct GhostSample {
        int stamp = 0;            // the step counter this step has in an uninterrupted run from 0%
        float x = 0.f, y = 0.f;
        bool second = false;      // Player 2 is in the level at this step (a dual section)
        float x2 = 0.f, y2 = 0.f;
        uint8_t mode = 0;
        uint8_t mode2 = 0;
        bool held = false;
        bool jump = false;        // a teleport: no line is drawn from the step before
        float rot = 0.f;
        // v1.82.0: the full state, so an edited path can be saved and followed like a recorded one
        float mx = 0.f, my = 0.f;
        double vy = 0.0;
        bool held2 = false;
        float rot2 = 0.f, mx2 = 0.f, my2 = 0.f;
        double vy2 = 0.0;
        bool flip = false, flip2 = false, mini = false;   // (for the icon the editor shows)
    };

    struct GhostResult {
        enum class Kind { Running, Completed, Failed, Uncertain, NoStart, Cancelled };
        Kind kind = Kind::Running;
        int hitStep = -1;         // the first collision (steps from the start), -1 = none
        int hitStamp = -1;
        int hitPlayer = 0;        // 1 or 2
        float hitX = 0.f, hitY = 0.f, hitPct = 0.f;
        int hitMode = 0;
        int killerId = 0;         // the object it hit (its object id), 0 = not known
        int lastEvent = -1;       // index (in the macro's events) of the last input before the collision: the one to look at first
        int steps = 0;
        bool movers = false;      // the level has moving objects: the ghost does not run their triggers
        int teleports = 0;
        int duals = 0;
        std::string why;          // for Uncertain / NoStart
        std::string killNote;     // v1.63.0: what the ghost touched and its state at the hit (the editor shows it and logs it)
        std::string text() const;
    };

    class GhostRun {
    public:
        GhostRun() = default;
        ~GhostRun();
        GhostRun(GhostRun const&) = delete;
        GhostRun& operator=(GhostRun const&) = delete;

        // set up from the level's start copy and a macro (nothing runs yet); false when there is no start copy (see result().why)
        bool begin(PlayLayer* layer, Macro const& source);
        // the events changed from `fromStamp` on: run again from the saved state before it
        void edit(std::vector<Event> const& events, int fromStamp);
        // a separate run that starts at `base`'s saved state before `fromStamp` with other events (AutoFix), stopping at `stopAtStep`
        // steps (-1 = the end of the level) or at its first collision when `stopOnHit`. A fork keeps no saved states and keeps only its
        // own samples (from startStep() on).
        bool forkFrom(PlayLayer* layer, GhostRun const& base, std::vector<Event> const& events, int fromStamp, int stopAtStep, bool stopOnHit);
        // a short run from any saved state of Player 1 (late click rescue): `from` is copied, the game held the button as `held`, the
        // `events`' frames are steps from 0, the state after `keepAtStep` steps is kept (keptState). Never dual, never 2-player.
        // `settleSteps` > 0: after the kept step, the run also ends (alive) once the icon has been in the air and then stayed on a surface
        // that many steps (a jump that landed safely: what comes after it needs your next click)
        bool beginFrom(PlayLayer* layer, PlayerObject* from, bool held, std::vector<Event> const& events, int stopAtStep, bool stopOnHit, int keepAtStep,
            int settleSteps = 0);
        void bendWave(late::Bend b) { m_bend = b; }   // after beginFrom (late click rescue)
        PlayerObject* keptState() const { return m_kept; }
        // advance for up to `budgetMs`; true while there is more to do
        bool step(PlayLayer* layer, double budgetMs);
        void cancel();
        // v1.0.33 MAKE PATH: the ghost goes no further than `step` (-1 = no such end) and takes your button while it runs. `live` = an input
        // on the step it stands on, after every other input of the macro
        void runTo(int step) { m_runTo = step; }
        void live(Event const& e) { m_events.push_back(e); }

        bool done() const { return m_done; }
        GhostResult const& result() const { return m_result; }
        std::vector<GhostSample> const& samples() const { return m_samples; }
        int sampleBase() const { return m_sampleBase; }   // the step of samples()[0]
        std::vector<Event> const& events() const { return m_events; }
        int unit() const { return m_unit; }
        int startStep() const { return m_startStep; }   // a fork's first own step
        int stepNow() const { return m_step; }
        float levelLength() const { return m_levelLength; }
        float progress() const;                          // 0..1 by the icon's x
        // where the ghost is at a stamp (the nearest sample at or before it); false if not reached yet
        bool positionAt(int stamp, float& x, float& y, int player = 1) const;

    private:
        struct Memory {
            std::unordered_set<GameObject*> used, orbs, harmless;
        };
        struct Snapshot {
            int step = 0;
            PlayerObject* a = nullptr;
            PlayerObject* b = nullptr;
            bool held1 = false, held2 = false, active2 = false;
            Memory mem1, mem2;
            std::unordered_set<GameObject*> disabled;
            corridor::Run floor;
        };

        bool takePlayers(PlayLayer* layer);
        void givePlayersBack();
        bool valid() const;
        void clearSnapshots();
        void takeSnapshot();
        void restoreSnapshot(Snapshot const& s);
        void finish(GhostResult::Kind kind, std::string why = {});
        void resetRun();
        void enterDual();
        void portalHit(GameObject* object, int player, bool pressedNow);
        size_t eventIndexFor(int step) const;

        PlayLayer* m_layer = nullptr;
        unsigned m_generation = 0;
        PlayerObject* m_g1 = nullptr;
        PlayerObject* m_g2 = nullptr;
        bool m_held1 = false, m_held2 = false;
        bool m_active2 = false;
        bool m_startDual = false;
        bool m_twoPlayer = false;
        std::vector<Event> m_events;
        std::vector<PathPoint> m_path;     // the recorded path (kept for the editor)
        size_t m_eventIndex = 0;
        int m_unit = 1;
        int m_step = 0;
        int m_startStep = 0;
        int m_sampleBase = 0;
        int m_stopAtStep = -1;
        int m_runTo = -1;
        bool m_stopOnHit = false;
        bool m_snapshotsOn = false;
        int m_nextSnap = 0;
        int m_afterHit = 0;
        int m_maxSteps = 240 * 900;
        int m_keepAt = -1;
        PlayerObject* m_kept = nullptr;
        int m_settle = 0;
        bool m_sawAir = false;
        int m_groundRun = 0;
        float m_levelLength = 0.f;
        float m_lastX = -1e9f;
        int m_stuckSteps = 0;
        bool m_done = false;
        late::Bend m_bend;
        Memory m_mem1, m_mem2;
        corridor::Run m_floor;   // v1.0.28: the floor and the ceiling of the part it is in (the live ghosts have their own)
        std::unordered_set<GameObject*> m_disabled;
        std::vector<GhostSample> m_samples;
        std::vector<Snapshot> m_snapshots;
        GhostResult m_result;
    };

    // the hidden players of the ghost runs live as long as the level (like the input buffer's own); freed when the level closes
    // `current` = the level that is open now: the players are freed when they belong to it, and only dropped (left alone) when they
    // belong to an older level that may be gone already
    void freeGhostPlayers(PlayLayer* current);
}
