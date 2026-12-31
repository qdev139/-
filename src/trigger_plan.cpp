#include "trigger_plan.hpp"
#include "corridor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

using namespace geode::prelude;

// TRIGGER-AWARE MOVERS (v1.64.0): see trigger_plan.hpp.

namespace synca::tp {

namespace {

    constexpr int ID_MOVE = 901;
    constexpr int ID_ROTATE = 1346;
    constexpr int ID_TOGGLE = 1049;
    constexpr int ID_STOP = 1616;
    constexpr int ID_SPAWN = 1268;
    constexpr int ID_TELEPORT = 3022;     // v1.0.28
constexpr int ID_SCALE = 2067;        // v1.76.2 (M2)
    constexpr int ID_KEYFRAME_ANIM = -1;  // v1.76.2 (M2): recognised by its class (KeyframeAnimTriggerObject), expanded into moves / turns / scales

    struct Trig {
        GameObject* object = nullptr;
        long long firedAt = -1;   // the physics tick the game set it off in this attempt (v1.0.8), -1 = not yet
        int id = 0;
        double x = 0.0;
        int target = 0;
        int center = 0;
        double dx = 0.0, dy = 0.0;
        double dur = 0.0;
        int easing = 0;
        float rate = 2.f;
        double degrees = 0.0;
        bool activate = true;
        double delay = 0.0;    // a spawn trigger's own delay (seconds)
        bool spawned = false;  // started by a spawn trigger (not by its x)
        std::vector<short> groups;
        // v1.76.2 (M2)
        double sx = 1.0, sy = 1.0;   // scale trigger: the factor it multiplies the size by
        bool onlyMove = false;       // scale trigger: only the positions spread (objects keep their size)
        double baseDelay = 0.0;      // seconds after its activation that this part starts (a keyframe step)
        bool moveTarget = false;     // move trigger in target mode: the offset is found when the level is read
        int targetPos = 0, anchor = 0, targetMode = 0;
        int keyGroup = 0;            // keyframe animation: the keyframe group it plays
        double timeMod = 1.0, posXMod = 1.0, posYMod = 1.0, rotMod = 1.0, scaleXMod = 1.0, scaleYMod = 1.0;
    };
    // v1.76.2 (M2): one keyframe of a keyframe group (in index order they make the animation)
    struct Key {
        int index = 0;
        double x = 0.0, y = 0.0, rot = 0.0, sx = 1.0, sy = 1.0;
        double dur = 0.0, delay = 0.0;
        int easing = 0;
        float rate = 2.f;
        int direction = 0, revolutions = 0;
    };
    // a trigger going off: when you reach `x`, `delay` seconds later
    struct Act {
        double x = 0.0;
        double delay = 0.0;
        int trig = 0;
        int root = -1;   // the trigger your x sets off (the first of a spawn chain)
    };

    struct Index {
        std::vector<Trig> trigs;
        std::vector<Act> acts;                                        // sorted by x
        std::unordered_map<int, std::vector<GameObject*>> groupObjects;   // collidable objects by group, sorted by x
        std::unordered_map<int, GameObject*> groupFirst;             // any object of a group (rotation centres)
        double longest = 0.0;                                        // the longest duration (seconds): how far back a trigger can still act
        bool ready = false;
        int moves = 0, rotates = 0, toggles = 0, stops = 0, spawns = 0, skipped = 0;
        int scales = 0, targets = 0, keyAnims = 0, keyframes = 0;   // v1.76.2 (M2)
        std::unordered_map<int, std::vector<Key>> keys;              // keyframe group -> its keyframes
        std::unordered_map<int, int> modifiers;                      // special blocks (D / H / J / S / F...) by object id, for the log
        std::vector<Teleport> teleports;                             // v1.76.3 (M2)
        std::unordered_map<GameObject*, std::vector<int>> byObject;   // the entries of a trigger (a keyframe animation has several)
        std::unordered_map<GameObject*, int> teleTarget;             // a teleport trigger's destination group
        // v1.77.1 (M5 B): where each moving object was when the level loaded (the editor draws whole-level paths from there)
        std::unordered_map<GameObject*, std::array<double, 5>> startPos;
    };
    std::unordered_map<GameObject*, std::pair<double, double>> g_teleFix;   // learned landing corrections (kept for the level)
    Index g;

    std::vector<Plan> g_plans;
    std::unordered_map<GameObject*, size_t> g_planOf;

    double g_logRatio = 0.0;   // the observed / planned movement (log), smoothed
    int g_samples = 0;

    bool collidable(GameObject* o) {
        auto type = o->m_objectType;
        return type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard || type == GameObjectType::Solid || type == GameObjectType::Slope;
    }

    // v1.0.8: what else a trigger can bring into your way (or out of it): orbs, pads, gravity portals
    bool touchable(GameObject* o) {
        switch (o->m_objectType) {
            case GameObjectType::YellowJumpPad: case GameObjectType::PinkJumpPad: case GameObjectType::RedJumpPad: case GameObjectType::GravityPad:
            case GameObjectType::SpiderPad: case GameObjectType::YellowJumpRing: case GameObjectType::PinkJumpRing: case GameObjectType::RedJumpRing:
            case GameObjectType::GravityRing: case GameObjectType::GreenRing: case GameObjectType::DropRing: case GameObjectType::DashRing:
            case GameObjectType::GravityDashRing: case GameObjectType::SpiderOrb: case GameObjectType::InverseGravityPortal:
            case GameObjectType::NormalGravityPortal: case GameObjectType::GravityTogglePortal: return true;
            default: return false;
        }
    }

    bool hasGroup(std::vector<short> const& groups, int group) {
        return std::find(groups.begin(), groups.end(), static_cast<short>(group)) != groups.end();
    }

    double bounceOut(double t) {
        if (t < 1.0 / 2.75) return 7.5625 * t * t;
        if (t < 2.0 / 2.75) {
            t -= 1.5 / 2.75;
            return 7.5625 * t * t + 0.75;
        }
        if (t < 2.5 / 2.75) {
            t -= 2.25 / 2.75;
            return 7.5625 * t * t + 0.9375;
        }
        t -= 2.625 / 2.75;
        return 7.5625 * t * t + 0.984375;
    }

    double elasticOut(double t, double period) {
        if (t <= 0.0 || t >= 1.0) return t;
        double s = period / 4.0;
        return std::pow(2.0, -10.0 * t) * std::sin((t - s) * 6.283185307179586 / period) + 1.0;
    }
}

double ease(int type, double rate, double t) {
    t = std::clamp(t, 0.0, 1.0);
    rate = rate > 0.0 ? rate : 2.0;
    constexpr double PI = 3.141592653589793;
    switch (type) {
        case 1: {   // ease in out
            double u = t * 2.0;
            return u < 1.0 ? 0.5 * std::pow(u, rate) : 1.0 - 0.5 * std::pow(2.0 - u, rate);
        }
        case 2: return std::pow(t, rate);
        case 3: return std::pow(t, 1.0 / rate);
        case 4: {   // elastic in out
            double period = rate > 0.05 ? rate : 0.45;   // (v1.0.8: the rate is the period, also from 2 on)
            return t < 0.5 ? 0.5 * (1.0 - elasticOut(1.0 - 2.0 * t, period)) : 0.5 * elasticOut(2.0 * t - 1.0, period) + 0.5;
        }
        case 5: {
            double period = rate > 0.05 ? rate : 0.3;
            return 1.0 - elasticOut(1.0 - t, period);
        }
        case 6: {
            double period = rate > 0.05 ? rate : 0.3;
            return elasticOut(t, period);
        }
        case 7: return t < 0.5 ? (1.0 - bounceOut(1.0 - 2.0 * t)) * 0.5 : bounceOut(2.0 * t - 1.0) * 0.5 + 0.5;
        case 8: return 1.0 - bounceOut(1.0 - t);
        case 9: return bounceOut(t);
        case 10: {
            if (t <= 0.0 || t >= 1.0) return t;
            return t < 0.5 ? 0.5 * std::pow(2.0, 10.0 * (2.0 * t - 1.0)) : 0.5 * (2.0 - std::pow(2.0, -10.0 * (2.0 * t - 1.0)));
        }
        case 11: return t <= 0.0 ? 0.0 : std::pow(2.0, 10.0 * (t - 1.0));
        case 12: return t >= 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * t);
        case 13: return -0.5 * (std::cos(PI * t) - 1.0);
        case 14: return 1.0 - std::cos(t * PI / 2.0);
        case 15: return std::sin(t * PI / 2.0);
        case 16: {
            double s = 1.70158 * 1.525;
            double u = t * 2.0;
            if (u < 1.0) return 0.5 * (u * u * ((s + 1.0) * u - s));
            u -= 2.0;
            return 0.5 * (u * u * ((s + 1.0) * u + s) + 2.0);
        }
        case 17: {
            double s = 1.70158;
            return t * t * ((s + 1.0) * t - s);
        }
        case 18: {
            double s = 1.70158;
            double u = t - 1.0;
            return u * u * ((s + 1.0) * u + s) + 1.0;
        }
        default: return t;
    }
}

void reset() {
    g = Index {};
    g_teleFix.clear();
    g_plans.clear();
    g_planOf.clear();
}

void noteObject(GameObject* object) {
    if (!object) return;
    int count = object->m_groups ? std::clamp(static_cast<int>(object->m_groupCount), 0, 10) : 0;
    for (int i = 0; i < count; ++i) {
        int group = (*object->m_groups)[static_cast<size_t>(i)];
        if (group <= 0) continue;
        g.groupFirst.try_emplace(group, object);
        if (collidable(object) || touchable(object)) g.groupObjects[group].push_back(object);
    }
    if (count > 0 && collidable(object)) {
        g.startPos.try_emplace(object, std::array<double, 5> { object->m_positionX, object->m_positionY, static_cast<double>(object->getRotation()),
            static_cast<double>(object->getScaleX()), static_cast<double>(object->getScaleY()) });
    }
    int id = object->m_objectID;
    if (object->m_objectType == GameObjectType::Modifier) ++g.modifiers[id];
    // v1.76.3 (M2): teleport portals (the blue one knows its orange exit) and teleport triggers (the same class, used as a trigger)
    if (auto* tpo = typeinfo_cast<TeleportPortalObject*>(object)) {
        if (object->m_objectType == GameObjectType::TeleportPortal) {
            // (v1.0.28: the newer portals may lead to a group instead of an orange portal, and the teleport TRIGGER has the portal's type too, so it was
            // looked for an orange portal and left out)
            bool trigger = id == ID_TELEPORT && corridor::exact;
            if (tpo->m_orangePortal || (corridor::exact && tpo->m_targetGroupID > 0 && (!trigger || (!tpo->m_isTouchTriggered && !tpo->m_isSpawnTriggered)))) {
                g.teleports.push_back({ object, object->m_positionX, object->m_positionY, trigger, tpo->m_gravityMode });
                if (!tpo->m_orangePortal) g.teleTarget[object] = tpo->m_targetGroupID;
            }
        }
        else if (tpo->m_targetGroupID > 0 && !tpo->m_isTouchTriggered && !tpo->m_isSpawnTriggered) {
            g.teleports.push_back({ object, object->m_positionX, object->m_positionY, true, tpo->m_gravityMode });
            g.teleTarget[object] = tpo->m_targetGroupID;
        }
        return;
    }
    // v1.76.2 (M2): keyframes (the points of a keyframe animation) and the keyframe animation trigger
    if (auto* k = typeinfo_cast<KeyframeGameObject*>(object)) {
        if (k->m_keyframeGroup > 0) {
            Key key;
            key.index = k->m_keyframeIndex;
            key.x = k->m_positionX;
            key.y = k->m_positionY;
            key.rot = k->getRotation();
            key.sx = k->getScaleX();
            key.sy = k->getScaleY();
            key.dur = std::max(0.0, static_cast<double>(k->m_duration));
            key.delay = std::max(0.0, static_cast<double>(k->m_spawnDelay));
            key.easing = static_cast<int>(k->m_easingType);
            key.rate = k->m_easingRate;
            key.direction = k->m_direction;
            key.revolutions = k->m_revolutions;
            g.keys[k->m_keyframeGroup].push_back(key);
            ++g.keyframes;
        }
        return;
    }
    bool keyAnim = typeinfo_cast<KeyframeAnimTriggerObject*>(object) != nullptr;
    if (!keyAnim && id != ID_MOVE && id != ID_ROTATE && id != ID_TOGGLE && id != ID_STOP && id != ID_SPAWN && id != ID_SCALE) return;
    auto* e = typeinfo_cast<EffectGameObject*>(object);
    if (!e || e->m_isTouchTriggered || e->m_targetGroupID <= 0) return;
    Trig t;
    t.object = object;
    t.id = keyAnim ? ID_KEYFRAME_ANIM : id;
    t.x = e->m_positionX;
    t.target = e->m_targetGroupID;
    t.spawned = e->m_isSpawnTriggered;
    for (int i = 0; i < count; ++i) t.groups.push_back((*object->m_groups)[static_cast<size_t>(i)]);
    if (keyAnim) {
        auto* ka = static_cast<KeyframeAnimTriggerObject*>(object);
        t.keyGroup = ka->m_animationID;
        t.center = e->m_centerGroupID;
        auto mod = [](float v) { return std::abs(v) > 1e-4f ? static_cast<double>(v) : 1.0; };
        t.timeMod = mod(ka->m_timeMod);
        t.posXMod = mod(ka->m_positionXMod);
        t.posYMod = mod(ka->m_positionYMod);
        t.rotMod = mod(ka->m_rotationMod);
        t.scaleXMod = mod(ka->m_scaleXMod);
        t.scaleYMod = mod(ka->m_scaleYMod);
        ++g.keyAnims;
        g.trigs.push_back(std::move(t));
        return;
    }
    switch (id) {
        case ID_MOVE:
            if (e->m_lockToPlayerX || e->m_lockToPlayerY || e->m_lockToCameraX || e->m_lockToCameraY || e->m_isDynamicMode) {
                ++g.skipped;
                return;
            }
            if (e->m_useMoveTarget) {
                // v1.76.2 (M2) MOVE TO TARGET: the group goes so that its centre object lands on the target object (both axes, or one);
                // the offset is measured when the level is read (finish), from where both objects stand at the start
                t.moveTarget = true;
                t.targetPos = e->m_centerGroupID;
                t.anchor = e->m_targetModCenterID;
                t.targetMode = static_cast<int>(e->m_moveTargetMode);
                ++g.targets;
            }
            else {
                t.dx = e->m_moveOffset.x;
                t.dy = e->m_moveOffset.y;
            }
            t.dur = std::max(0.0, static_cast<double>(e->m_duration));
            t.easing = static_cast<int>(e->m_easingType);
            t.rate = e->m_easingRate;
            ++g.moves;
            break;
        case ID_SCALE: {
            auto* s = typeinfo_cast<TransformTriggerGameObject*>(object);
            if (!s) {
                ++g.skipped;
                return;
            }
            t.sx = std::abs(s->m_objectScaleX) > 1e-4f ? s->m_objectScaleX : 1.0;
            t.sy = std::abs(s->m_objectScaleY) > 1e-4f ? s->m_objectScaleY : 1.0;
            if (s->m_divideX) t.sx = 1.0 / t.sx;
            if (s->m_divideY) t.sy = 1.0 / t.sy;
            t.onlyMove = s->m_onlyMove;
            t.center = e->m_centerGroupID;
            t.dur = std::max(0.0, static_cast<double>(e->m_duration));
            t.easing = static_cast<int>(e->m_easingType);
            t.rate = e->m_easingRate;
            ++g.scales;
            break;
        }
        case ID_ROTATE:
            if (e->m_isDynamicMode) {
                ++g.skipped;
                return;
            }
            t.degrees = e->m_rotationDegrees + 360.0 * e->m_times360;
            t.center = e->m_centerGroupID;
            t.dur = std::max(0.0, static_cast<double>(e->m_duration));
            t.easing = static_cast<int>(e->m_easingType);
            t.rate = e->m_easingRate;
            ++g.rotates;
            break;
        case ID_TOGGLE:
            t.activate = e->m_activateGroup;
            ++g.toggles;
            break;
        case ID_STOP:
            ++g.stops;
            break;
        case ID_SPAWN:
            t.delay = std::max(0.0, static_cast<double>(e->m_spawnTriggerDelay));
            // v1.0.8: the delay you set on a spawn trigger is a field of its own (the one above read 0: everything it started was predicted too early)
            if (auto* sp = typeinfo_cast<SpawnTriggerGameObject*>(object); sp && sp->m_spawnDelay > 0.f) t.delay = sp->m_spawnDelay;
            ++g.spawns;
            break;
        default: break;
    }
    g.trigs.push_back(std::move(t));
}

void finish() {
    for (auto& [group, list] : g.groupObjects) {
        std::sort(list.begin(), list.end(), [](GameObject* a, GameObject* b) { return a->m_positionX < b->m_positionX; });
    }
    // v1.76.2 (M2) MOVE TO TARGET: the offset from the group's centre object (or its first object) to the target object
    for (auto& t : g.trigs) {
        if (!t.moveTarget) continue;
        auto to = g.groupFirst.find(t.targetPos);
        auto from = g.groupFirst.find(t.anchor > 0 ? t.anchor : t.target);
        if (to == g.groupFirst.end() || from == g.groupFirst.end() || !to->second || !from->second) {
            t.dx = t.dy = 0.0;   // nothing to go to: dropped below
            continue;
        }
        if (t.targetMode != 2) t.dx = to->second->m_positionX - from->second->m_positionX;
        if (t.targetMode != 1) t.dy = to->second->m_positionY - from->second->m_positionY;
    }
    // v1.76.2 (M2) KEYFRAME ANIMATIONS: each step between two keyframes (in index order) becomes a move, a turn and a scale of the
    // animated group, started at the step's time after the trigger (the keyframe's delay, then its duration). Straight lines between the
    // keyframes (a curved path is followed by its chords).
    for (auto& [group, list] : g.keys) {
        std::sort(list.begin(), list.end(), [](Key const& a, Key const& b) { return a.index < b.index; });
    }
    size_t baseCount = g.trigs.size();
    for (size_t i = 0; i < baseCount; ++i) {
        if (g.trigs[i].id != ID_KEYFRAME_ANIM) continue;
        Trig anim = g.trigs[i];
        auto keys = g.keys.find(anim.keyGroup);
        if (keys == g.keys.end() || keys->second.size() < 2) continue;
        auto const& k = keys->second;
        double at = 0.0;
        for (size_t s = 0; s + 1 < k.size(); ++s) {
            at += k[s].delay * anim.timeMod;
            double dur = std::max(0.0, k[s].dur * anim.timeMod);
            Trig base = anim;
            base.baseDelay = at;
            base.dur = dur;
            base.easing = k[s].easing;
            base.rate = k[s].rate;
            double dx = (k[s + 1].x - k[s].x) * anim.posXMod, dy = (k[s + 1].y - k[s].y) * anim.posYMod;
            if (dx != 0.0 || dy != 0.0) {
                Trig mv = base;
                mv.id = ID_MOVE;
                mv.dx = dx;
                mv.dy = dy;
                g.trigs.push_back(mv);
            }
            double turn = (k[s + 1].rot - k[s].rot) + 360.0 * k[s].revolutions * (k[s].direction == 2 ? -1.0 : k[s].direction == 1 ? 1.0 : 0.0);
            if (std::abs(turn) > 1e-3) {
                Trig rt = base;
                rt.id = ID_ROTATE;
                rt.degrees = turn * anim.rotMod;
                g.trigs.push_back(rt);
            }
            double fx = std::abs(k[s].sx) > 1e-4 ? k[s + 1].sx / k[s].sx : 1.0, fy = std::abs(k[s].sy) > 1e-4 ? k[s + 1].sy / k[s].sy : 1.0;
            if (std::abs(fx - 1.0) > 1e-3 || std::abs(fy - 1.0) > 1e-3) {
                Trig sc = base;
                sc.id = ID_SCALE;
                sc.sx = 1.0 + (fx - 1.0) * anim.scaleXMod;
                sc.sy = 1.0 + (fy - 1.0) * anim.scaleYMod;
                g.trigs.push_back(sc);
            }
            at += dur;
        }
    }
    // spawn-started triggers by the group they are in
    std::unordered_map<int, std::vector<int>> spawnedIn;
    for (int i = 0; i < static_cast<int>(g.trigs.size()); ++i) {
        auto const& t = g.trigs[static_cast<size_t>(i)];
        if (!t.spawned || t.id == ID_KEYFRAME_ANIM) continue;
        for (short group : t.groups) spawnedIn[group].push_back(i);
    }
    // the triggers your x sets off, then what their spawn triggers set off (a few levels deep, a delay added at each)
    std::vector<Act> queue;
    for (int i = 0; i < static_cast<int>(g.trigs.size()); ++i) {
        auto const& t = g.trigs[static_cast<size_t>(i)];
        if (t.id == ID_KEYFRAME_ANIM) continue;   // (its steps were added as their own triggers)
        if (t.moveTarget && t.dx == 0.0 && t.dy == 0.0) continue;
        if (!t.spawned) queue.push_back({ t.x, t.baseDelay, i, i });
    }
    std::vector<std::pair<Act, int>> work;
    for (auto const& a : queue) work.push_back({ a, 0 });
    size_t head = 0;
    while (head < work.size() && work.size() < 60000) {
        auto [act, depth] = work[head++];
        auto const& t = g.trigs[static_cast<size_t>(act.trig)];
        if (t.id == ID_SPAWN) {
            if (depth >= 5) continue;
            if (auto it = spawnedIn.find(t.target); it != spawnedIn.end()) {
                for (int j : it->second) work.push_back({ Act { act.x, act.delay + t.delay + g.trigs[static_cast<size_t>(j)].baseDelay, j, act.root }, depth + 1 });
            }
            continue;
        }
        g.acts.push_back(act);
        g.longest = std::max(g.longest, t.dur + act.delay);
    }
    for (int i = 0; i < static_cast<int>(g.trigs.size()); ++i) g.byObject[g.trigs[static_cast<size_t>(i)].object].push_back(i);
    std::sort(g.acts.begin(), g.acts.end(), [](Act const& a, Act const& b) { return a.x < b.x; });
    std::sort(g.teleports.begin(), g.teleports.end(), [](Teleport const& a, Teleport const& b) { return a.x < b.x; });
    g.ready = true;
}

std::vector<Teleport> const& teleports() {
    return g.teleports;
}

bool teleportLanding(Teleport const& t, double px, double py, double& nx, double& ny) {
    if (!t.from) return false;
    auto* tpo = static_cast<TeleportPortalObject*>(t.from);
    GameObject* exit = t.trigger ? nullptr : tpo->m_orangePortal;
    if (!exit) {
        auto group = g.teleTarget.find(t.from);
        if (group == g.teleTarget.end()) return false;
        auto to = g.groupFirst.find(group->second);
        if (to == g.groupFirst.end() || !to->second) return false;
        exit = to->second;
    }
    if (corridor::exact) {
        // the game's own rule (GJBaseGameLayer::teleportPlayer): the first kind of portal (747) keeps your x and puts you at the height of the exit,
        // all others put you ON the exit; "save offset" adds where you were in the portal, "ignore x / y" keeps yours
        bool old = tpo->m_objectID == 747 && tpo->m_orangePortal;
        nx = old ? px : exit->m_positionX;
        ny = old ? t.from->m_positionY + (exit->m_positionY - t.from->m_positionY) : exit->m_positionY;
        if (tpo->m_saveOffset) {
            nx += px - t.from->m_positionX;
            ny += py - t.from->m_positionY;
        }
        if (tpo->m_ignoreX) nx = px;
        if (tpo->m_ignoreY) ny = py;
    }
    else if (t.trigger) {
        nx = exit->m_positionX;
        ny = exit->m_positionY;
    }
    else {
        // the offset from the blue portal is kept on the orange one (the axes it ignores stay as they are)
        nx = tpo->m_ignoreX ? px : exit->m_positionX + (px - t.from->m_positionX);
        ny = tpo->m_ignoreY ? py : exit->m_positionY + (py - t.from->m_positionY) + tpo->m_teleportYOffset;
    }
    if (auto fix = g_teleFix.find(t.from); fix != g_teleFix.end()) {
        nx += fix->second.first;
        ny += fix->second.second;
    }
    return true;
}

void afterTeleport(Teleport const& t, PlayerObject* player) {
    auto* tpo = static_cast<TeleportPortalObject*>(t.from);
    GameObject* exit = t.trigger ? nullptr : tpo->m_orangePortal;
    if (!exit) if (auto group = g.teleTarget.find(t.from); group != g.teleTarget.end()) if (auto to = g.groupFirst.find(group->second); to != g.groupFirst.end()) exit = to->second;
    if (t.gravity == 1) player->flipGravity(false, true);
    else if (t.gravity == 2) player->flipGravity(true, true);
    else if (t.gravity == 3) player->flipGravity(!player->m_isUpsideDown, true);
    if (!tpo->m_redirectForceEnabled && !tpo->m_staticForceEnabled) return;
    // the way the exit looks
    float angle = tpo->isFlipX() ? 180.f : 0.f;
    if (exit) {
        int id = exit->m_objectID;
        angle += id == 38 || id == 747 || id == 749 || id == 2064 || id == 2902 ? 180.f : 90.f;
        angle += (exit->isFlipX() ? 180.f : 0.f) - (tpo->isFlipX() ? 180.f : 0.f) - exit->getRotation();
    }
    else angle -= tpo->getRotation();
    if (tpo->m_redirectForceEnabled) player->redirectPlayerForce(angle, tpo->m_redirectForceMod, tpo->m_redirectForceMin, tpo->m_redirectForceMax);
    else if (tpo->m_staticForce == 0.f && !tpo->m_staticForceAdditive) player->m_yVelocity = 0.0;
    else {
        double up = std::sin(angle * 0.017453292519943295) * tpo->m_staticForce;
        player->m_yVelocity = tpo->m_staticForceAdditive ? player->m_yVelocity + up : up;
    }
}

void teleportObserved(Teleport const& t, double px, double py, double rx, double ry) {
    double nx, ny;
    if (corridor::exact) {   // (the rule is the game's own, and what is seen here is one tick of flight off)
        if (teleportLanding(t, px, py, nx, ny)) geode::log::info("TELEPORT CHECK ({}): predicted ({:.1f}, {:.1f}), the game put you at ({:.1f}, {:.1f})", t.trigger ? "trigger" : "portal", nx, ny, rx, ry);
        return;
    }
    auto saved = g_teleFix.find(t.from);
    std::pair<double, double> old = saved != g_teleFix.end() ? saved->second : std::pair<double, double> { 0.0, 0.0 };
    g_teleFix.erase(t.from);
    if (!teleportLanding(t, px, py, nx, ny)) return;
    std::pair<double, double> fix { rx - nx, ry - ny };
    if (saved != g_teleFix.end()) fix = { old.first * 0.5 + fix.first * 0.5, old.second * 0.5 + fix.second * 0.5 };
    g_teleFix[t.from] = fix;
    geode::log::info("TELEPORT CHECK ({}): predicted ({:.1f}, {:.1f}), the game put you at ({:.1f}, {:.1f}); learned correction ({:.1f}, {:.1f})",
        t.trigger ? "trigger" : "portal", nx, ny, rx, ry, fix.first, fix.second);
}

Teleport const* teleportNear(double x, double y, double radius) {
    auto it = std::lower_bound(g.teleports.begin(), g.teleports.end(), x - radius, [](Teleport const& t, double v) { return t.x < v; });
    Teleport const* best = nullptr;
    double bestD = radius;
    for (; it != g.teleports.end() && it->x <= x + radius; ++it) {
        double d = std::hypot(it->x - x, it->trigger ? 0.0 : it->y - y);
        if (d <= bestD) {
            bestD = d;
            best = &*it;
        }
    }
    return best;
}

bool ready() {
    return g.ready;
}

std::string summary() {
    std::string mods;
    for (auto const& [id, n] : g.modifiers) mods += fmt::format("{}{}x{}", mods.empty() ? "" : ", ", n, id);
    return fmt::format("{} move ({} to a target), {} rotate, {} scale, {} toggle, {} stop, {} spawn triggers, {} keyframe animations ({} keyframes) "
        "({} followed in time, {} not followable) | special blocks by id: {} | teleports: {} portals, {} triggers", g.moves, g.targets, g.rotates, g.scales, g.toggles,
        g.stops, g.spawns, g.keyAnims, g.keyframes, g.acts.size(), g.skipped, mods.empty() ? "none" : mods,
        std::count_if(g.teleports.begin(), g.teleports.end(), [](Teleport const& t) { return !t.trigger; }),
        std::count_if(g.teleports.begin(), g.teleports.end(), [](Teleport const& t) { return t.trigger; }));
}

void calibrate(double observed, double planned) {
    if (planned < 0.05 || observed < 0.02) return;
    double r = observed / planned;
    if (r < 0.15 || r > 7.0) return;
    double lr = std::log(r);
    g_logRatio = g_samples == 0 ? lr : g_logRatio * 0.9 + lr * 0.1;
    ++g_samples;
}

double unitScale() {
    if (g_samples < 6) return 1.0;
    // the offsets are either in the game's units (1) or in the editor's thirds of them (3); anything else is noise
    double r = std::exp(g_logRatio);
    double best = 1.0;
    for (double c : { 1.0 / 3.0, 1.0, 3.0 }) {
        if (std::abs(std::log(r / c)) < std::abs(std::log(r / best))) best = c;
    }
    return best;
}

std::vector<Plan> wholeLevel(std::function<double(double)> const& tickAtX, double ticksPerSecond) {
    std::vector<Plan> out;
    std::unordered_map<GameObject*, size_t> of;
    if (!g.ready || g.acts.empty()) return out;
    double tps = std::max(30.0, ticksPerSecond);
    double scale = unitScale();
    struct StopAt {
        int group;
        int tick;
    };
    std::vector<StopAt> stops;
    for (auto const& a : g.acts) {
        auto const& t = g.trigs[static_cast<size_t>(a.trig)];
        if (t.id == ID_STOP) stops.push_back({ t.target, static_cast<int>(std::lround(tickAtX(a.x) + a.delay * tps)) });
    }
    for (auto const& a : g.acts) {
        auto const& t = g.trigs[static_cast<size_t>(a.trig)];
        if (t.id == ID_STOP || (t.id == ID_TOGGLE && t.activate)) continue;
        auto objects = g.groupObjects.find(t.target);
        if (objects == g.groupObjects.end()) continue;
        Seg seg;
        seg.start = static_cast<int>(std::lround(tickAtX(a.x) + a.delay * tps));
        seg.len = std::max(1, static_cast<int>(std::lround(t.dur * tps)));
        seg.easing = t.easing;
        seg.rate = t.rate;
        for (auto const& s : stops) {
            if (s.tick > seg.start && s.tick < seg.cut && hasGroup(t.groups, s.group)) seg.cut = s.tick;
        }
        if (t.id == ID_MOVE) {
            seg.kind = 0;
            seg.dx = t.dx * scale;
            seg.dy = t.dy * scale;
            if (seg.dx == 0.0 && seg.dy == 0.0) continue;
        }
        else if (t.id == ID_ROTATE) {
            seg.kind = 1;
            seg.degrees = t.degrees;
            if (seg.degrees == 0.0) continue;
            if (t.center > 0) {
                if (auto c = g.groupFirst.find(t.center); c != g.groupFirst.end() && c->second) {
                    seg.hasCenter = true;
                    auto sp = g.startPos.find(c->second);
                    seg.cx = sp != g.startPos.end() ? sp->second[0] : c->second->m_positionX;
                    seg.cy = sp != g.startPos.end() ? sp->second[1] : c->second->m_positionY;
                }
            }
        }
        else if (t.id == ID_SCALE) {
            seg.kind = 4;
            seg.sx = t.sx;
            seg.sy = t.sy;
            seg.onlyMove = t.onlyMove;
            if (seg.sx == 1.0 && seg.sy == 1.0) continue;
            if (t.center > 0) {
                if (auto c = g.groupFirst.find(t.center); c != g.groupFirst.end() && c->second) {
                    seg.hasCenter = true;
                    auto sp = g.startPos.find(c->second);
                    seg.cx = sp != g.startPos.end() ? sp->second[0] : c->second->m_positionX;
                    seg.cy = sp != g.startPos.end() ? sp->second[1] : c->second->m_positionY;
                }
            }
        }
        else {
            seg.kind = 2;
        }
        for (GameObject* object : objects->second) {
            auto found = of.find(object);
            size_t index;
            if (found == of.end()) {
                if (out.size() >= 6000) continue;
                index = out.size();
                of.emplace(object, index);
                Plan p;
                p.object = object;
                auto sp = g.startPos.find(object);
                p.x0 = sp != g.startPos.end() ? sp->second[0] : object->m_positionX;
                p.y0 = sp != g.startPos.end() ? sp->second[1] : object->m_positionY;
                p.rot0 = sp != g.startPos.end() ? sp->second[2] : object->getRotation();
                p.sx0 = sp != g.startPos.end() ? sp->second[3] : object->getScaleX();
                p.sy0 = sp != g.startPos.end() ? sp->second[4] : object->getScaleY();
                out.push_back(std::move(p));
            }
            else index = found->second;
            if (out[index].segs.size() < 96) out[index].segs.push_back(seg);
        }
    }
    for (auto& p : out) {
        std::sort(p.segs.begin(), p.segs.end(), [](Seg const& a, Seg const& b) { return a.start < b.start; });
    }
    return out;
}

void fired(GameObject* trigger, long long tick) {
    if (!g.ready) return;
    auto it = g.byObject.find(trigger);
    if (it == g.byObject.end()) return;
    for (int i : it->second) g.trigs[static_cast<size_t>(i)].firedAt = tick;
}

void newAttempt() {
    for (auto& t : g.trigs) t.firedAt = -1;
}

// When a trigger starts, in ticks from now (negative: it began already). From your x it is only known to a tick or so, and a fast move goes
// 30 units in one tick; once the game has set it off, or the trigger that spawns it, the tick is exact.
static int startOf(Act const& a, double px, double step, double tps, long long now) {
    auto const& t = g.trigs[static_cast<size_t>(a.trig)];
    double guess = (a.x - px) / step + a.delay * tps;
    int start = static_cast<int>(a.x > px ? std::ceil(guess) : std::lround(guess));
    bool spawned = a.root >= 0 && a.root != a.trig;
    if (!spawned) start += 1;   // (measured: the group stands still for the tick the trigger goes off in; one with a spawn delay does not)
    if (now < 0) return start;
    if (spawned) {
        auto const& root = g.trigs[static_cast<size_t>(a.root)];
        if (root.firedAt >= 0) start = static_cast<int>(root.firedAt - now) + static_cast<int>(std::lround(a.delay * tps));
    }
    if (t.firedAt >= 0) {
        int own = static_cast<int>(t.firedAt - now) + 1 + static_cast<int>(std::lround(t.baseDelay * tps));
        if (std::abs(own - start) <= static_cast<int>(tps / 8.0)) start = own;   // (a trigger that is spawned again and again: only the right time)
    }
    return start;
}

// an object in several groups is there only when all of them are on
static bool onlyOffBy(GameObject* object, int group) {
    auto* layer = GameManager::get()->m_gameLayer;
    auto* effects = layer ? layer->m_effectManager : nullptr;
    if (!effects || !object->m_groups || object->m_groupCount < 2) return true;
    for (int i = 0; i < std::min<int>(object->m_groupCount, 10); ++i) {
        int id = (*object->m_groups)[static_cast<size_t>(i)];
        if (id > 0 && id != group && !effects->isGroupEnabled(id)) return false;
    }
    return true;
}

std::vector<Plan> const& plansNear(double px, double py, double dxPerTick, double ticksPerSecond, long long stamp) {
    static long long lastStamp = -2;
    static double lastPx = 0.0, lastPy = 0.0;
    if (stamp >= 0 && stamp == lastStamp && px == lastPx && py == lastPy) return g_plans;
    lastStamp = stamp;
    lastPx = px;
    lastPy = py;
    for (auto& p : g_plans) p.segs.clear();
    g_plans.clear();
    g_planOf.clear();
    if (!g.ready || g.acts.empty()) return g_plans;
    double step = std::max(0.2, std::abs(dxPerTick));
    double tps = std::max(30.0, ticksPerSecond);
    constexpr int HORIZON = 720;   // ticks ahead that matter to a decision
    double back = g.longest * tps * step + 60.0;   // a trigger this far behind may still be moving its group
    double ahead = HORIZON * step;
    auto lo = std::lower_bound(g.acts.begin(), g.acts.end(), px - back, [](Act const& a, double v) { return a.x < v; });
    auto hi = std::upper_bound(g.acts.begin(), g.acts.end(), px + ahead, [](double v, Act const& a) { return v < a.x; });
    double scale = unitScale();

    // stops first (they cut what they reach)
    struct StopAt {
        int group;
        int tick;
    };
    std::vector<StopAt> stops;
    for (auto it = lo; it != hi; ++it) {
        auto const& t = g.trigs[static_cast<size_t>(it->trig)];
        if (t.id != ID_STOP) continue;
        stops.push_back({ t.target, startOf(*it, px, step, tps, stamp) });
    }

    for (auto it = lo; it != hi; ++it) {
        auto const& t = g.trigs[static_cast<size_t>(it->trig)];
        if (t.id == ID_STOP) continue;
        int start = startOf(*it, px, step, tps, stamp);
        int len = std::max(1, static_cast<int>(std::lround(t.dur * tps)));
        if (start > HORIZON) continue;
        if (t.id != ID_TOGGLE && start + len < 0) continue;   // finished
        if (t.id == ID_TOGGLE && start < 0) continue;         // already switched
        bool const on = t.id == ID_TOGGLE && t.activate;
        if (on && !switchOn) continue;
        auto objects = g.groupObjects.find(t.target);
        if (objects == g.groupObjects.end()) continue;
        Seg seg;
        seg.start = start;
        seg.len = len;
        seg.easing = t.easing;
        seg.rate = t.rate;
        for (auto const& s : stops) {
            if (s.tick > start && s.tick < seg.cut && hasGroup(t.groups, s.group)) seg.cut = s.tick;
        }
        if (t.id == ID_MOVE) {
            seg.kind = 0;
            seg.dx = t.dx * scale;
            seg.dy = t.dy * scale;
            if (seg.dx == 0.0 && seg.dy == 0.0) continue;
        }
        else if (t.id == ID_ROTATE) {
            seg.kind = 1;
            seg.degrees = t.degrees;
            if (seg.degrees == 0.0) continue;
            if (t.center > 0) {
                if (auto c = g.groupFirst.find(t.center); c != g.groupFirst.end() && c->second) {
                    seg.hasCenter = true;
                    seg.cx = c->second->m_positionX;
                    seg.cy = c->second->m_positionY;
                }
            }
        }
        else if (t.id == ID_SCALE) {
            seg.kind = 4;
            seg.sx = t.sx;
            seg.sy = t.sy;
            seg.onlyMove = t.onlyMove;
            if (seg.sx == 1.0 && seg.sy == 1.0) continue;
            if (t.center > 0) {
                if (auto c = g.groupFirst.find(t.center); c != g.groupFirst.end() && c->second) {
                    seg.hasCenter = true;
                    seg.cx = c->second->m_positionX;
                    seg.cy = c->second->m_positionY;
                }
            }
        }
        else {
            seg.kind = on ? 5 : 2;
        }
        // the objects of the group near you (sorted by x: a window)
        // (v1.0.8: a structure that comes from far away counts too: the window is as much wider as the trigger moves it)
        auto const& list = objects->second;
        double reachX = seg.kind == 0 ? std::abs(seg.dx) : 0.0, reachY = seg.kind == 0 ? std::abs(seg.dy) : 0.0;
        if (seg.hasCenter) reachX = reachY = 400.0;
        auto from = std::lower_bound(list.begin(), list.end(), px - 600.0 - reachX, [](GameObject* o, double v) { return o->m_positionX < v; });
        int taken = 0, deep = 0;
        for (auto o = from; o != list.end() && (*o)->m_positionX < px + 900.0 + reachX && taken < 400; ++o) {
            GameObject* object = *o;
            if (on && !object->m_isGroupDisabled && !g_planOf.count(object)) continue;   // (it is on already)
            if (on && object->m_isGroupDisabled && !onlyOffBy(object, t.target)) continue;
            if (double high = std::abs(object->m_positionY - py) - 420.0 - reachY; high > 0.0) {
                // v1.0.12: a long fall or jump takes you there until you reach its x (3.4 units a tick at most)
                double ticks = std::max(0.0, object->m_positionX + reachX - px) / step;
                if (high > std::min(800.0, 3.4 * ticks) || ++deep > 100) continue;
            }
            else ++taken;
            auto found = g_planOf.find(object);
            size_t index;
            if (found == g_planOf.end()) {
                index = g_plans.size();
                g_planOf.emplace(object, index);
                Plan p;
                p.object = object;
                p.x0 = object->m_positionX;
                p.y0 = object->m_positionY;
                p.rot0 = object->getRotation();
                p.sx0 = object->getScaleX();
                p.sy0 = object->getScaleY();
                p.asleep = switchOn && object->m_isGroupDisabled;
                g_plans.push_back(std::move(p));
            }
            else index = found->second;
            g_plans[index].segs.push_back(seg);
            if (seg.kind == 4 && !seg.onlyMove) g_plans[index].scales = true;
        }
        if (g_plans.size() > 600) break;
    }
    for (auto& p : g_plans) {
        std::sort(p.segs.begin(), p.segs.end(), [](Seg const& a, Seg const& b) { return a.start < b.start; });
    }
    return g_plans;
}

std::vector<Plan> const& lastPlans() {
    return g_plans;
}

void evaluate(Plan const& plan, int steps, double& x, double& y, double& rot, bool& off) {
    double sx, sy;
    evaluateFull(plan, steps, x, y, rot, sx, sy, off);
}

void evaluateFull(Plan const& plan, int steps, double& x, double& y, double& rot, double& sx, double& sy, bool& off) {
    x = plan.x0;
    y = plan.y0;
    rot = plan.rot0;
    sx = plan.sx0;
    sy = plan.sy0;
    off = plan.asleep;
    for (auto const& s : plan.segs) {
        auto progress = [&](int at) {
            int clipped = std::min(at, s.cut);
            return ease(s.easing, s.rate, static_cast<double>(clipped - s.start) / static_cast<double>(s.len));
        };
        if (s.kind == 2) {
            if (steps >= s.start) off = true;
            continue;
        }
        if (s.kind == 5) {
            if (steps >= s.start) off = false;
            continue;
        }
        if (s.kind == 4) {
            // v1.76.2 (M2) SCALE: the factor grows from 1 to its end value along the easing; the position spreads from the centre
            double p0 = progress(0), p1 = progress(steps);
            if (p0 == p1) continue;
            double fx = (1.0 + (s.sx - 1.0) * p1) / std::max(1e-6, 1.0 + (s.sx - 1.0) * p0);
            double fy = (1.0 + (s.sy - 1.0) * p1) / std::max(1e-6, 1.0 + (s.sy - 1.0) * p0);
            if (!s.onlyMove) {
                sx *= fx;
                sy *= fy;
            }
            if (s.hasCenter) {
                x = s.cx + (x - s.cx) * fx;
                y = s.cy + (y - s.cy) * fy;
            }
            continue;
        }
        double delta = progress(steps) - progress(0);
        if (delta == 0.0) continue;
        if (s.kind == 0) {
            x += s.dx * delta;
            y += s.dy * delta;
        }
        else {
            double theta = s.degrees * delta;
            rot += theta;
            if (s.hasCenter) {
                double a = theta * 3.141592653589793 / 180.0;
                double c = std::cos(a), sn = std::sin(a);
                double rx = x - s.cx, ry = y - s.cy;
                // GD turns clockwise for positive degrees
                x = s.cx + rx * c + ry * sn;
                y = s.cy - rx * sn + ry * c;
            }
        }
    }
}

}
