#include "corridor.hpp"
#include "engine.hpp"
#include "air_way.hpp"
#include "spam.hpp"
#include "straight.hpp"
#include "game_state.hpp"
#include "macro_session.hpp"
#include "late_save.hpp"

using namespace synca;

// the orbs this icon left are still to be forgotten this tick (see ringsLate)
static bool g_ringsWait[2] = {}, g_ringsNow = false;

class $modify(BufPlayerObject, PlayerObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayerObject::playSpiderDashEffect", HOOK_PRIORITY);

        (void)self.setHookPriority("PlayerObject::update", HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::incrementJumps", HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::ringJump", HOOK_PRIORITY);
    }

    void update(float dt) {
        if (buf.simulating) {
            float before = getPositionY();
            PlayerObject::update(dt);
            late::bendStep(this, before);
            return;
        }
        auto* layer = GameManager::get()->m_playLayer;
        if (layer && this == layer->m_player1) {
            ++tickCount;
            ++logClock;
            if (buf.enabled) {
                buf.usedThisAttempt = true;
            }
            if (buf.panelDirty) {
                buf.panelDirty = false;
                refreshPanel();
            }
            if (benchNeedStart) {
                benchNeedStart = false;
                if (benchPending) {
                    benchPending = false;
                    benchCheck(layer, this);
                }
                benchStart(layer, this);
            }
            driftStep(this);
            memoryTick();
            updateProgressStageBand(layer);
            ensureLevelScan(layer);
            sched::onTick(this);   // v1.76.3 (M3): the tick clock (click fractions), interpolation samples, the progress backup
            using lagClk = std::chrono::steady_clock;
            auto lagMs = [](lagClk::time_point a) { return std::chrono::duration<double, std::milli>(lagClk::now() - a).count(); };
            auto stateStart = lagClk::now();
            state::capture(layer, this);   // v1.76.0: the one copy of this tick's state, before any assist reads it
            sched::costNow().state += lagMs(stateStart);
            sched::costNow().objects = state::now().moversNear + state::now().triggerPlans;
            adaptiveProgress(layer->getCurrentPercent());
            frontierBest = std::max(frontierBest, layer->getCurrentPercent());
            perfGuardTick(sched::frameDt(CCDirector::get()->getDeltaTime() * 1000.f));
            if (buf.orbConfAge < 100000) ++buf.orbConfAge;
            refreshOrbDot();
            updateAutoTagFade();
            updateNextModeHud(layer);
            funTick(layer);
            auto predStart = lagClk::now();
            predictionTick();
            sched::costNow().predictor += lagMs(predStart);
            if (buf.enabled) {
                using clk = std::chrono::steady_clock;
                auto t0 = clk::now();
                straight::learn(this);
                spam::tick(layer, this);
                air::watch(layer, this);
                tickPathFollow(layer, this);
                auto t1 = clk::now();
                deliverPending(layer, this);
                auto t2 = clk::now();
                if (!spam::driving() && !pathFollowActive()) backgroundRoute(layer, this);   // (no ghost runs while Full flies)
                auto t4 = clk::now();
                auto ms = [](clk::time_point a, clk::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
                sched::costNow().path += ms(t0, t1) + ms(t2, t4);
                sched::costNow().scheduler += ms(t1, t2);
                if (ms(t0, t4) > 10.0) {
                    // lag report for the log: which per-tick job was slow
                    static int lastTickLag = -1000000;
                    if (tickCount - lastTickLag > st(120)) {
                        lastTickLag = tickCount;
                        say("LAG tick: {:.1f} ms (spam assist {:.1f}, delivery {:.1f}, background route {:.1f})", ms(t0, t4), ms(t0, t1), ms(t1, t2), ms(t2, t4));
                    }
                }
            }
        }

        if (layer && this == layer->m_player2 && p2OwnBuffer(layer)) {
            P2Context context(layer);
            if (buf.enabled) {
                deliverPending(layer, this);
            }
        }

        if (int who = !layer ? -1 : this == layer->m_player1 ? 0 : this == layer->m_player2 ? 1 : -1; who >= 0 && g_ringsWait[who]) {
            g_ringsWait[who] = false;
            g_ringsNow = true;   // (the call runs through the hook below again)
            PlayerObject::resetTouchedRings(false);
            g_ringsNow = false;
        }

        bool isP1 = layer && this == layer->m_player1;
        if (isP1) {

            buf.tickStartX = getPosition().x;
            buf.inRealUpdate = true;
        }
        auto updateStart = std::chrono::steady_clock::now();
        float before = getPositionY();
        PlayerObject::update(dt);
        if (isP1) {
            late::bendStep(this, before);
            sched::costNow().update += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - updateStart).count();
            sched::endTick(CCDirector::get()->getDeltaTime() * 1000.f);   // the lag map (when on)
            benchStep(this);
            buf.inRealUpdate = false;
            float dx = getPosition().x - buf.tickStartX;
            if (std::abs(dx) > 0.01f) {
                buf.tickDx = dx;
            }

            if (dt > 0.f) {
                float avg = buf.tickLength;
                buf.tickLength = (avg > 0.f && std::abs(dt - avg) < avg * 0.3f) ? avg * 0.9f + dt * 0.1f : dt;
            }
        }
    }

    void resetTouchedRings(bool clear) {
        if (!clear && !g_ringsNow && !buf.simulating && ringsLate && !nextOff && buf.enabled && !buf.queue.empty()) {
            auto* layer = GameManager::get()->m_playLayer;
            bool first = layer && this == layer->m_player1, second = layer && this == layer->m_player2 && layer->m_gameState.m_isDualMode;
            if ((first || second) && !layer->m_playerDied) {
                g_ringsWait[second] = true;
                return;
            }
        }
        if (clear) g_ringsWait[0] = g_ringsWait[1] = false;
        PlayerObject::resetTouchedRings(clear);
    }

    void incrementJumps() {
        if (buf.simulating) {
            return;
        }
        PlayerObject::incrementJumps();
    }

    bool ghostEffect() {
        return buf.simulating && isGhost(this);
    }

    void spawnCircle() {
        if (!ghostEffect()) PlayerObject::spawnCircle();
    }

    void spawnDualCircle() {
        if (!ghostEffect()) PlayerObject::spawnDualCircle();
    }

    void spawnPortalCircle(ccColor3B color, float startRadius) {
        if (!ghostEffect()) PlayerObject::spawnPortalCircle(color, startRadius);
    }

    void spawnScaleCircle() {
        if (!ghostEffect()) PlayerObject::spawnScaleCircle();
    }

    void playBumpEffect(int objectType, GameObject* object) {
        if (!ghostEffect()) PlayerObject::playBumpEffect(objectType, object);
    }

    void playSpawnEffect() {
        if (!ghostEffect()) PlayerObject::playSpawnEffect();
    }

    void createFadeOutDartStreak() {
        if (!ghostEffect()) PlayerObject::createFadeOutDartStreak();
    }

    void fadeOutStreak2(float duration) {
        if (!ghostEffect()) PlayerObject::fadeOutStreak2(duration);
    }

    void playDynamicSpiderRun() {
        if (!ghostEffect()) PlayerObject::playDynamicSpiderRun();
    }

    void animatePlatformerJump(float scale) {
        if (!ghostEffect()) PlayerObject::animatePlatformerJump(scale);
    }

    void runBallRotation(float speed) {
        if (!ghostEffect()) PlayerObject::runBallRotation(speed);
    }

    void runBallRotation2() {
        if (!ghostEffect()) PlayerObject::runBallRotation2();
    }

    void runNormalRotation(bool notNormalMode, float speed) {
        if (!ghostEffect()) PlayerObject::runNormalRotation(notNormalMode, speed);
    }

    void toggleGhostEffect(GhostType type) {
        if (!ghostEffect()) PlayerObject::toggleGhostEffect(type);
    }

    void activateStreak() {
        if (!ghostEffect()) PlayerObject::activateStreak();
    }

    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (buf.simulating) {
            return;
        }
        PlayerObject::playSpiderDashEffect(from, to);
    }

    void ringJump(RingObject* ring, bool skipCheck) {
        if (buf.simulating) {
            if (!buf.smart || !isGhost(this)) {
                return;
            }
            bool const own = corridor::exact && buf.haveStartRects;   // (in a dual each icon uses an orb for itself)
            if (own ? buf.iconUsed[this == buf.ghost2].contains(ring) : buf.orbsUsed.contains(ring)) {
                return;
            }
            snapshotObject(ring);

            double vy = m_yVelocity;
            bool upsideDown = m_isUpsideDown;
            bool dashing = m_isDashing;
            PlayerObject::ringJump(ring, skipCheck);
            if (m_yVelocity != vy || m_isUpsideDown != upsideDown || m_isDashing != dashing) {
                buf.orbsUsed.insert(ring);
                if (own) buf.iconUsed[this == buf.ghost2].insert(ring);
                if (buf.orbUsedTick < 0) {
                    buf.orbUsedTick = buf.simTick;
                    buf.firstUsedRing = ring;
                }
            }
            return;
        }
        double vy = m_yVelocity;
        bool upsideDown = m_isUpsideDown;
        bool dashing = m_isDashing;
        PlayerObject::ringJump(ring, skipCheck);
        // v1.77.0 (M4): an orb the real icon used is a marker of the macro being recorded (never an input)
        if (ring && (m_yVelocity != vy || m_isUpsideDown != upsideDown || m_isDashing != dashing)) {
            mc::onOrbUsed(GameManager::get()->m_playLayer, this, ring->m_objectID);
        }
    }

    void startDashing(DashRingObject* ring) {
        if (buf.simulating && isGhost(this)) {
            buf.orbsUsed.insert(ring);
            if (corridor::exact && buf.haveStartRects) buf.iconUsed[this == buf.ghost2].insert(ring);
            if (buf.orbUsedTick < 0) {
                buf.orbUsedTick = buf.simTick;
                buf.firstUsedRing = ring;
            }
        }
        PlayerObject::startDashing(ring);
    }
};
