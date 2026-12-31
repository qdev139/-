#pragma once

// TRIGGER-AWARE MOVERS (v1.64.0). A hazard moved by a trigger does not have to be seen moving to be predicted: the level says when it will
// move (the x of the trigger, or the spawn trigger that starts it and its delay), by how much, for how long and with which easing. The level
// scan reads every move, rotate, toggle, stop and spawn trigger once (level_scan.cpp); during a decision the ghost only looks up the few
// triggers around you (a binary search) and lets the hazards of their groups move as the triggers will move them.
//
// v1.0.31: what a toggle trigger switches ON is known as well (before, the ghost flew through blocks that appear right in front of you).
// Not followed: moves locked to the player or camera, move-to-target, dynamic moves, touch-started triggers, triggers started by collisions or counters. Those hazards keep the older prediction (their speed,
// and the recordings of earlier tries).

#include <Geode/Geode.hpp>
#include <functional>
#include <vector>

namespace synca::tp {

    // the scan
    void reset();
    void noteObject(GameObject* object);   // every object (triggers are recognised by their id; collidable objects by their type)
    void finish();
    bool ready();
    // v1.0.8: the game set this trigger off in this tick (every trigger, also the ones a spawn trigger starts); a new attempt forgets them
    void fired(GameObject* trigger, long long tick);
    void newAttempt();
    std::string summary();

    // a segment of what an object will do: from `start` ticks from now, for `len` ticks (start may be < 0: it began already)
    struct Seg {
        int kind = 0;           // 0 move, 1 rotate, 2 off (toggle), 3 stop marker (already applied), 4 scale (v1.76.2), 5 on (toggle, v1.0.31)
        double sx = 1.0, sy = 1.0;   // scale: the factor at the end
        bool onlyMove = false;       // scale: only the position spreads from the centre, the object keeps its size
        int start = 0;
        int len = 1;
        int cut = 1 << 30;      // a stop trigger ends it here (ticks from now)
        double dx = 0.0, dy = 0.0;
        double degrees = 0.0;
        bool hasCenter = false;
        double cx = 0.0, cy = 0.0;
        int easing = 0;
        float rate = 2.f;
    };
    struct Plan {
        GameObject* object = nullptr;
        double x0 = 0.0, y0 = 0.0, rot0 = 0.0;
        double sx0 = 1.0, sy0 = 1.0;   // v1.76.2: its scale now
        bool scales = false;           // a scale segment changes its size
        bool asleep = false;           // v1.0.31: switched off right now, a trigger switches it on before you are there
        std::vector<Seg> segs;
    };

    // the plans of the objects near the player: px, py where you are now, dxPerTick how far you move a ghost tick, ticksPerSecond the
    // physics rate. Cheap (no allocation once warm).
    // stamp: the physics tick (the same stamp again returns the plans already made: a decision runs many ghosts in one tick)
    std::vector<Plan> const& plansNear(double px, double py, double dxPerTick, double ticksPerSecond, long long stamp = -1);
    // v1.77.1 (M5 B, the editor): every moved object of the level from where it was when the level loaded; a segment's start is an
    // absolute tick: tickAtX(the trigger's x) + its delay (the editor maps x to ticks with the ghost's path)
    std::vector<Plan> wholeLevel(std::function<double(double)> const& tickAtX, double ticksPerSecond);
    // the plans of the last plansNear (the engine places its movers from them)
    std::vector<Plan> const& lastPlans();
    // where a planned object is after `steps` ticks (position and rotation; offY > 0 = switched off: moved out of the way)
    void evaluate(Plan const& plan, int steps, double& x, double& y, double& rot, bool& off);
    // v1.76.2 (M2): the same, with the object's scale (x and y) at that tick
    void evaluateFull(Plan const& plan, int steps, double& x, double& y, double& rot, double& sx, double& sy, bool& off);

    inline bool switchOn = true;   // (test bench: false = as before v1.0.31)

    // the unit of the move triggers' offsets is checked against what moving hazards really do (observed per tick vs planned per tick)
    void calibrate(double observed, double planned);
    double unitScale();

    // v1.76.3 (M2) TELEPORTS: blue teleport portals (with their orange exit) and teleport triggers (go to a group's object when you
    // reach their x). Where you land is predicted from where you enter (the offset from the portal is kept), corrected by what the real
    // game did at that teleport earlier (learned per teleport).
    struct Teleport {
        GameObject* from = nullptr;   // the blue portal / the trigger
        double x = 0.0, y = 0.0;      // where it is
        bool trigger = false;
        int gravity = 0;              // the portal's gravity setting (0 keep, 1 normal, 2 flipped, 3 toggle)
    };
    std::vector<Teleport> const& teleports();   // sorted by x
    // where a player at (px, py) entering `t` comes out; false = the exit is not known
    bool teleportLanding(Teleport const& t, double px, double py, double& nx, double& ny);
    // what the teleport does besides moving you: gravity, a set force, a turned force (the player is already at the exit)
    void afterTeleport(Teleport const& t, PlayerObject* player);
    // the real game teleported the player from (px, py) through `t` to (rx, ry): learn the difference to the prediction
    void teleportObserved(Teleport const& t, double px, double py, double rx, double ry);
    Teleport const* teleportNear(double x, double y, double radius);

    // easing (GD's 19 kinds), t 0..1
    double ease(int type, double rate, double t);
}
