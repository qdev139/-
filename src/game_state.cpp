#include "game_state.hpp"
#include "engine.hpp"
#include "trigger_plan.hpp"

// v1.76.0 (M1): the one copy of the game state per physics tick. See game_state.hpp.

namespace synca::state {

namespace {
    GameSnap g_snap;
    long long g_serial = 0;

    Mode modeOf(PlayerObject* p) {
        if (p->m_isShip) return Mode::Ship;
        if (p->m_isBall) return Mode::Ball;
        if (p->m_isBird) return Mode::Ufo;
        if (p->m_isDart) return Mode::Wave;
        if (p->m_isRobot) return Mode::Robot;
        if (p->m_isSpider) return Mode::Spider;
        if (p->m_isSwing) return Mode::Swing;
        return Mode::Cube;
    }

    void fill(PlayerSnap& s, PlayerObject* p, float measuredDx, bool held, bool realHeld) {
        s = {};
        if (!p) return;
        s.present = true;
        s.x = p->getPositionX();
        s.y = p->getPositionY();
        s.vx = measuredDx;
        s.vy = p->m_yVelocity;
        s.rot = p->getRotation();
        auto box = p->getObjectRect();
        s.halfW = box.size.width * 0.5f;
        s.halfH = box.size.height * 0.5f;
        s.mode = modeOf(p);
        s.mini = p->m_vehicleSize < 1.f;
        s.upsideDown = p->m_isUpsideDown;
        s.sideways = p->m_isSideways;
        s.dead = p->m_isDead;
        s.onGround = p->m_isOnGround;
        s.held = held;
        s.realHeld = realHeld;
        s.speed = p->m_playerSpeed;
    }
}

void capture(PlayLayer* layer, PlayerObject* p1) {
    if (!layer || !p1) {
        g_snap.valid = false;
        return;
    }
    // the movers' speeds are measured here, once per tick and before any planner (they used to be measured inside the edge delivery,
    // after the wave planner had already run, and not at all while the drive ran)
    if ((buf.avoidMovers || buf.predictMovers) && !watched.empty() && !g_p2.active) updateWatched();

    GameSnap s;
    s.valid = true;
    s.tick = tickCount;
    s.tps = st(240);
    s.attemptTick = buf.attemptTick;
    s.platformer = layer->m_isPlatformer;
    s.twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
    s.dual = !s.twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;
    s.practice = layer->m_isPracticeMode;
    s.percent = layer->getCurrentPercent();
    fill(s.p1, p1, buf.tickDx, buf.appliedInput, buf.realInput);
    if (layer->m_player2 && (s.dual || s.twoPlayer)) fill(s.p2, layer->m_player2, buf.tickDx, buf.appliedInput, buf.realInput);

    float fastest = 0.f;
    for (auto* object : movingNow) {
        if (!object) continue;
        // v1.77.3: only an object still watched is read (watched is emptied with the level; movingNow may lag a tick behind)
        auto it = watched.find(object);
        if (it == watched.end() || tickCount - it->second.movedTick > 1) continue;
        if (std::abs(object->m_positionX - s.p1.x) > 360.0 || std::abs(object->m_positionY - s.p1.y) > 240.0) continue;
        ++s.moversNear;
        fastest = std::max(fastest, static_cast<float>(std::abs(it->second.vx)));
    }
    s.fastestMoverX = static_cast<int>(std::lround(fastest));
    s.triggersKnown = tp::ready();
    if (s.triggersKnown) {
        // the same arguments as the mover collection (engine_core.cpp collectMovers): plansNear caches one answer per tick, other
        // arguments would replace the list the movers point into
        auto const& plans = tp::plansNear(p1->getPosition().x, p1->getPosition().y, buf.tickDx, static_cast<double>(st(240)),
            static_cast<long long>(tickCount));
        s.triggerPlans = static_cast<int>(plans.size());
    }
    // v1.76.3 (M2): a real teleport (a jump of the icon in one tick next to a teleport portal / past a teleport trigger) teaches the
    // ghost where that teleport really puts you
    auto const& before = g_snap;
    if (before.valid && before.attemptTick == s.attemptTick && before.tick == s.tick - 1 && !s.p1.dead && !before.p1.dead &&
        (std::abs(s.p1.x - before.p1.x) > 60.f || std::abs(s.p1.y - before.p1.y) > 60.f) && !tp::teleports().empty()) {
        tp::Teleport const* t = tp::teleportNear(before.p1.x, before.p1.y, 60.0);
        if (!t) {
            for (auto const& c : tp::teleports()) {
                if (c.trigger && c.x > before.p1.x - 1.0 && c.x <= before.p1.x + std::abs(before.p1.vx) + 40.0) {
                    t = &c;
                    break;
                }
            }
        }
        if (t) tp::teleportObserved(*t, before.p1.x, before.p1.y, s.p1.x, s.p1.y);
    }
    s.serial = ++g_serial;
    g_snap = s;
}

GameSnap const& now() {
    return g_snap;
}

void reset() {
    g_snap = {};
}

char const* modeName(Mode mode) {
    switch (mode) {
        case Mode::Cube: return "cube";
        case Mode::Ship: return "ship";
        case Mode::Ball: return "ball";
        case Mode::Ufo: return "ufo";
        case Mode::Wave: return "wave";
        case Mode::Robot: return "robot";
        case Mode::Spider: return "spider";
        case Mode::Swing: return "swing";
        default: return "?";
    }
}

}
