#include "engine.hpp"
#include "wait_tape.hpp"
#include "corridor.hpp"

namespace synca {

    void ghostAudit(PlayerObject* real, PlayerObject* ghost) {
        static int lastAudit = -1000000;
        if (!real || !ghost || tickCount - lastAudit < st(240)) {
            return;
        }
        lastAudit = tickCount;
        std::string diff;
        auto check = [&](char const* name, bool a, bool b) { if (a != b) diff += fmt::format(" {}({}->{})", name, a, b); };
        check("ship", real->m_isShip, ghost->m_isShip);
        check("ball", real->m_isBall, ghost->m_isBall);
        check("ufo", real->m_isBird, ghost->m_isBird);
        check("wave", real->m_isDart, ghost->m_isDart);
        check("robot", real->m_isRobot, ghost->m_isRobot);
        check("spider", real->m_isSpider, ghost->m_isSpider);
        check("swing", real->m_isSwing, ghost->m_isSwing);
        check("upside-down", real->m_isUpsideDown, ghost->m_isUpsideDown);
        if (std::abs(real->m_vehicleSize - ghost->m_vehicleSize) > 0.01f) diff += " size";
        if (std::abs(real->m_playerSpeed - ghost->m_playerSpeed) > 0.01f) diff += " speed";
        if (std::abs(real->m_yVelocity - ghost->m_yVelocity) > 0.05) diff += fmt::format(" yvel({:.2f}->{:.2f})", real->m_yVelocity, ghost->m_yVelocity);
        if (ccpDistance(real->getPosition(), ghost->getPosition()) > 0.5f) diff += " position";
        say("ghost audit: {}", diff.empty() ? std::string("the ghost matches the real player") : "MISMATCH:" + diff);
    }

    static int simulateRun(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter,
        int stopAt, SimEnd* end, int* from) {
        *end = SimEnd::Ok;
        if (!buf.ghost1) {
            return horizon;
        }
        int played = 0;
        CalibScope calib;
        buf.simulating = true;
        markLevelNodes(layer);
        buf.ghostDied = false;
        buf.ghostHitPortal = false;
        buf.firstOrbTick = -1;
        buf.lastOrbTick = -1;
        buf.firstRing = nullptr;
        buf.firstRingLeave = -1;
        buf.laterOrbTouched = false;
        buf.orbUsedTick = -1;
        buf.dashSeen = false;
        buf.firstUsedRing = nullptr;

        bool second = dual && buf.ghost2 && p2;
        buf.haveRealRect = buf.ignoreTouching;
        buf.harmless.clear();
        buf.portalUsed[0].clear();
        buf.portalUsed[1].clear();
        buf.ghostNoTape = false;
        buf.ghostSwitched = false;
        corridor::startRun();
        bool const twoPlayers = layer->m_level && layer->m_level->m_twoPlayerMode, dualBefore = layer->m_gameState.m_isDualMode;
        buf.ghostDual = second;
        buf.ghostDualOk = corridor::exact && !nextOff && buf.portalPredict && buf.fullState && !twoPlayers && buf.ghost2;
        buf.ghostDualTo = 0;
        buf.ghostDualPortal = second ? layer->m_gameState.m_lastActivatedPortal2 : nullptr;
        buf.ghostLastPortal = layer->m_gameState.m_lastActivatedPortal1;

        buf.haveStartRects = true;
        buf.realRect1 = p1->getObjectRect();
        buf.realRect2 = second ? p2->getObjectRect() : buf.realRect1;
        // (the game moves the floor and the ceiling one tick after the portal: a look that starts in between knows them already)
        if (buf.ghostDualOk) {
            for (auto* p : { p1, second ? p2 : nullptr }) {
                auto* portal = p ? p->m_lastActivatedPortal : nullptr;
                if (!portal || !portal->getObjectRect().intersectsRect(p->getObjectRect())) continue;
                auto type = portal->m_objectType;
                if (second && buf.ghostDualPortal && (type == GameObjectType::DualPortal || isMode(p, type)))
                    corridor::ghostGround(layer, p->getPositionX(), buf.ghostDualPortal, std::max({ 270.f, corridor::heightOf(p1), corridor::heightOf(p2) }), true);
                else if (!second && type != GameObjectType::CubePortal && type != GameObjectType::RobotPortal && isMode(p, type))
                    corridor::ghostGround(layer, p->getPositionX(), portal, corridor::heightOf(p));
            }
        }
        copyState(buf.ghost1, p1);
        if (buf.explain) {
            ghostAudit(p1, buf.ghost1);
        }
        if (second) {
            copyState(buf.ghost2, p2);
        }
        buf.held1 = buf.held2 = buf.appliedInput;
        buf.auto1 = buf.auto2 = false;
        buf.autoAt1 = buf.autoAt2 = -1;

        bool waveRun = p1->m_isDart || (second && p2->m_isDart);
        if (buf.waveV46 && waveRun && delay > 0 && !buf.skipPress) {
            pressGhost(buf.ghost1, !down);
            if (second) {
                pressGhost(buf.ghost2, !down);
            }
        }

        float dt = buf.tickLength;
        if (!(dt > 0.001f && dt < 2.0f)) {
            dt = TICK;
        }

        bool flying = isFlying(p1) || (dual && p2 && isFlying(p2));
        bool spiderRun = buf.spiderSmart && (p1->m_isSpider || (second && p2->m_isSpider));

        bool ufoRun = buf.ufoSmart && (p1->m_isBird || (second && p2->m_isBird));

        bool ballRun = buf.ballSmart && (p1->m_isBall || (second && p2->m_isBall));
        int total = delay + horizon;
        int survived = 0;
        int airTicks = 0;
        int groundTicks = 0;
        // dual: the same count for each icon on its own (see the end of the tick loop)
        int air1 = 0, ground1 = 0, air2 = 0, ground2 = 0;
        bool done1 = false, done2 = false;
        // an icon that stood after this press and dies later needed your NEXT click: it is out, the run goes on for the other one
        bool gone1 = false, gone2 = false;
        bool stood = false;   // the run would be over here, it only looks on (simLookOn)
        auto diedNow = [&](bool settled, bool& gone) {
            if (!buf.ghostDied || !second || !settled || stood) return;
            buf.ghostDied = false;
            gone = true;
        };
        auto settleOne = [](bool onGround, bool ball, int& air, int& ground, bool& done) {
            if (done) return;
            if (!onGround) {
                ++air;
                ground = 0;
                return;
            }
            // never left the ground: a flat stretch is settled after 12 ticks; otherwise it must have been up for a few ticks first
            int needAir = air == 0 ? 0 : st(ball ? 2 : 6);
            if (air < needAir) return;
            int needGround = air == 0 ? st(12) : st(ball ? 8 : 2);
            if (ground > needGround) {
                done = true;
                return;
            }
            ++ground;
        };
        // v1.0.28: a dual or a solo portal on the way. The game's way: the second icon starts where the first one is, falling the other way and
        // with the opposite speed; at a solo portal the icon that touched it stays
        auto dualStep = [&] {
            int to = buf.ghostDualTo;
            buf.ghostDualTo = 0;
            if (to == 0) return;
            buf.ghostSwitched = true;
            if (to == 1) {
                // (your resting Player 2 with what the game itself hands over, not a full copy: it does not take everything along)
                if (layer->m_player2) copyState(buf.ghost2, layer->m_player2);
                buf.ghost2->copyAttributes(buf.ghost1);
                buf.ghost2->setPosition(buf.ghost1->getPosition());
                buf.ghost2->m_position = buf.ghost1->m_position;
                buf.ghost2->m_isSecondPlayer = true;
                buf.ghost2->flipGravity(!buf.ghost1->m_isUpsideDown, true);
                buf.ghost2->m_yVelocity = -buf.ghost1->m_yVelocity;
                buf.ghost2->m_isOnGround = false;
                buf.held2 = buf.held1;
                buf.auto2 = false;
                buf.autoAt2 = -1;
                buf.realRect2 = CCRect {};
                gone2 = done2 = false;
                second = true;
                buf.ghostDualPortal = buf.ghostLastPortal = buf.ghostPortal;
                corridor::ghostGround(layer, buf.ghost1->getPositionX(), buf.ghostPortal, std::max(270.f, corridor::heightOf(buf.ghost1)), true);
            }
            else {
                if (buf.ghostDualBy == buf.ghost2) {
                    buf.ghost1->copyAttributes(buf.ghost2);
                    buf.ghost1->setPosition(buf.ghost2->getPosition());
                    buf.ghost1->m_position = buf.ghost2->m_position;
                    buf.ghost1->m_isSecondPlayer = false;
                    gone1 = false;
                }
                second = false;
                buf.ghostDualPortal = nullptr;
                auto* g = buf.ghost1;
                if (isFlying(g) || g->m_isBall || g->m_isSpider) corridor::ghostGround(layer, g->getPositionX(), buf.ghostLastPortal, corridor::heightOf(g));
            }
            buf.ghostDual = second;
            layer->m_gameState.m_isDualMode = second;
        };
        int tick = 0;
        calib.ticks = &played;
        bool died = false;
        bool safe = false;
        int lookOn = simLookOn;
        simWeak = false;
        simStoodAt = -1;
        bool routeHeld = buf.appliedInput;
        size_t routeIndex = 0;

        collectMovers();
        // what an earlier run of this moment went through as well is not played again (wait_tape.cpp)
        bool const taped = tape::ready(layer, p1, p2, second, dt);
        if (taped) {
            static std::vector<tape::Event> events;
            events.clear();
            if (!buf.skipPress) events.push_back({ delay, down });
            if (buf.routeEdges) {
                bool held = buf.skipPress ? routeHeld : down;
                for (int edge : *buf.routeEdges) if (edge > (buf.skipPress ? -1 : delay)) events.push_back({ edge, held = !held });
            }
            if (releaseAfter >= 0) events.push_back({ delay + releaseAfter, !down });
            if (buf.retapAt >= 0) for (int t : { 0, 1, 5 }) events.push_back({ delay + buf.retapAt + t, t == 1 });
            std::stable_sort(events.begin(), events.end(), [](auto const& a, auto const& b) { return a.tick < b.tick; });
            // (after the press a run also counts where the icon stands: only the runs that do not may begin there)
            bool free = (buf.routeEdges || buf.runOn) && !buf.captureKiller && releaseAfter < 0;
            tick = tape::start(events, free ? std::min(total, delay + std::min(horizon, stopAt)) - 1 : delay, second);
            survived = std::max(0, tick - delay);
            if (buf.routeEdges) {
                if (!buf.skipPress && delay < tick) routeHeld = down;
                while (routeIndex < buf.routeEdges->size() && (*buf.routeEdges)[routeIndex] < tick) {
                    if ((*buf.routeEdges)[routeIndex] > (buf.skipPress ? -1 : delay)) routeHeld = !routeHeld;
                    ++routeIndex;
                }
            }
        }
        *from = tick;
        for (; tick < total; ++tick) {
            ++played;
            if (taped) tape::write(tick, second);
            if (!movers.empty()) {
                placeMovers(tick + 1, buf.ghost1->getPosition().x);
            }
            buf.simTick = tick;

            // Hard deadline for a click: a prediction that has run far past the click budget is given up (the input then stays
            // yours) instead of freezing the game. Path drawing and route planning are not clicks and are never cut here.
            if (clickTimed && !buf.recordPath && (tick & 7) == 7) {
                double hard = buf.light ? buf.budgetMs * 1.5 + 1.0 : std::max(buf.budgetMs, std::min(buf.userBudget, 3.0)) * 3.0 + 4.0;
                if (clickMs() > hard) {
                    if (stood) {   // it already landed: that is an answer, only the look after it is cut
                        safe = true;
                        break;
                    }
                    buf.simAborted = true;
                    *end = SimEnd::StopSearch;
                    break;
                }
            }
            // v1.86.0: the same mid-run deadline for the path view (PathTimeScope). A path refresh or route plan has a few
            // milliseconds; a run that goes over is cut here and the rest of the refresh stops, so a dense level cannot freeze.
            if (buf.pathTimed && (tick & 7) == 7) {
                double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - buf.pathStart).count();
                if (elapsed > buf.pathBudgetMs * 1.4 + 0.4) {
                    buf.pathAborted = true;
                    *end = SimEnd::StopSearch;
                    break;
                }
            }

            if (buf.autoAt1 >= 0 && tick >= buf.autoAt1) {
                if (!buf.held1 && buf.ghost1->m_touchingRings->count() > 0) {
                    buf.ghost1->pushButton(PlayerButton::Jump);
                    buf.auto1 = true;
                }
                buf.autoAt1 = -2;
            }
            if (second && buf.autoAt2 >= 0 && tick >= buf.autoAt2) {
                if (!buf.held2 && buf.ghost2->m_touchingRings->count() > 0) {
                    buf.ghost2->pushButton(PlayerButton::Jump);
                    buf.auto2 = true;
                }
                buf.autoAt2 = -2;
            }
            if (tick == delay && !buf.skipPress) {
                pressGhost(buf.ghost1, down);
                if (second) {
                    pressGhost(buf.ghost2, down);
                }
            }

            if (buf.routeEdges) {
                if (tick == delay && !buf.skipPress) routeHeld = down;
                auto const& edges = *buf.routeEdges;
                while (routeIndex < edges.size() && edges[routeIndex] <= tick) {
                    if (edges[routeIndex] > (buf.skipPress ? -1 : delay)) {
                        routeHeld = !routeHeld;
                        pressGhost(buf.ghost1, routeHeld);
                        if (second) {
                            pressGhost(buf.ghost2, routeHeld);
                        }
                    }
                    ++routeIndex;
                }
            }
            if (buf.retapAt >= 0) {

                int t = tick - delay - buf.retapAt;
                if (t == 0 || t == 1 || t == 5) {
                    pressGhost(buf.ghost1, t == 1);
                    if (second) {
                        pressGhost(buf.ghost2, t == 1);
                    }
                }
            }

            bool dashing = buf.ghost1->m_isDashing || (second && buf.ghost2->m_isDashing);
            if (dashing) buf.dashSeen = true;
            if (down && releaseAfter >= 0 && tick == delay + releaseAfter && dashing && (buf.dashCut < 0 || releaseAfter < buf.dashCut)) {
                ++releaseAfter;
            }
            if (releaseAfter >= 0 && tick == delay + releaseAfter) {

                pressGhost(buf.ghost1, !down);
                if (second) {
                    pressGhost(buf.ghost2, !down);
                }
            }

            // an orb you left stays usable for one tick and is gone then. The game does that itself for you; for the ghost it never happened, so it
            // still "used" orbs it had passed long before.
            if (!nextOff) {
                buf.ghost1->resetTouchedRings(false);
                if (second) buf.ghost2->resetTouchedRings(false);
            }
            float stepDt = tick == 0 ? dt * buf.firstStep : dt;
            auto profA = std::chrono::steady_clock::now();
            if (!gone1) advanceGhost(buf.ghost1, stepDt);
            diedNow(done1, gone1);
            // v1.0.28: the game's order. Icon 1 moves and touches, then icon 2 moves and touches (what icon 1 turned counts for icon 2 in the
            // same tick); in the tick a dual starts in, icon 2 does not run yet. Before, both moved first
            bool const pair = second && corridor::exact;
            if (second && !pair && !gone2 && !buf.ghostDied) {
                advanceGhost(buf.ghost2, stepDt);
                diedNow(done2, gone2);
            }
            profAdvanceUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - profA).count();
            releaseAutoClicks(pair ? 1 : 0);
            if (buf.ghostDied) {
                died = true;
                break;
            }

            auto profC = std::chrono::steady_clock::now();
            if (!gone1) checkGhost(layer, buf.ghost1, dt);
            diedNow(done1, gone1);
            if (buf.ghostDualTo && !buf.ghostDied) dualStep();
            if (pair && second && !gone2 && !buf.ghostDied) {
                advanceGhost(buf.ghost2, stepDt);
                diedNow(done2, gone2);
                releaseAutoClicks(2);
            }
            if (!buf.ghostDied && second && !gone2 && (pair || !corridor::exact)) {
                checkGhost(layer, buf.ghost2, dt);
                diedNow(done2, gone2);
                if (buf.ghostDualTo && !buf.ghostDied) dualStep();
            }
            profCollideUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - profC).count();
            if (buf.ghostDied) {
                died = true;
                break;
            }
            // v1.0.12: how long the icon stays on the first orb. The game reports a touch only when it begins, so a click made while you were on the
            // orb already looked as if you left it at once, and the search stopped 6 ticks later.
            if (!nextOff && buf.firstRing) {
                auto const& ring = buf.firstRing->getObjectRect();
                if (buf.ghost1->getObjectRect().intersectsRect(ring) || (second && buf.ghost2->getObjectRect().intersectsRect(ring))) {
                    buf.firstRingLeave = tick;
                    buf.lastOrbTick = std::max(buf.lastOrbTick, tick);
                }
            }
            if (buf.recordPath) {
                buf.recordPath->push_back(buf.ghost1->getPosition());
                if (buf.recordPath2) buf.recordPath2->push_back(second ? buf.ghost2->getPosition() : CCPoint { -1.f, 0.f });
            }
            if (buf.recordGround) {
                buf.recordGround->push_back(buf.ghost1->m_isOnGround ? 1 : 0);
            }
            if (buf.ghostHitPortal) {
                safe = tick >= delay;
                break;
            }

            if (tick < delay) {
                continue;
            }
            ++survived;
            if (survived >= stopAt) {
                break;
            }

            if (buf.routeEdges || buf.runOn) {
                continue;
            }
            if (stood) {
                if (--lookOn <= 0) {
                    safe = true;
                    break;
                }
                continue;
            }

            if ((flying && !ufoRun) || buf.ghostSwitched) {
                continue;
            }

            bool grounded = buf.ghost1->m_isOnGround && (!second || buf.ghost2->m_isOnGround);
            if (grounded && airTicks > 0 && buf.captureKiller) {
                buf.baseTouchedDown = true;
            }
            if (second && !spiderRun) {
                // DUAL: each icon settles on its own (it was in the air, landed, and has stayed on a surface for a few ticks; an icon that never
                // leaves the ground settles after 12 ticks), and the run is safe once BOTH have. Before, both had to be on a surface in the same
                // tick for 8 ticks (the ball's numbers applied to both), which a cube + ball dual almost never has: nearly every run went on for
                // the whole look-ahead, so every later obstacle counted as a death of this click.
                settleOne(buf.ghost1->m_isOnGround, buf.ballSmart && p1->m_isBall, air1, ground1, done1);
                settleOne(buf.ghost2->m_isOnGround, buf.ballSmart && p2->m_isBall, air2, ground2, done2);
                if (done1 && done2) {
                    if (lookOn > 0) {
                        stood = true;
                        continue;
                    }
                    safe = true;
                    break;
                }
                if (!grounded) {
                    ++airTicks;
                    groundTicks = 0;
                }
                continue;
            }
            if (!grounded) {
                ++airTicks;
                groundTicks = 0;
                continue;
            }

            if (spiderRun) {
                if (++groundTicks >= st(SPIDER_LAND)) {
                    if (lookOn > 0) {
                        stood = true;
                        continue;
                    }
                    safe = true;
                    break;
                }
                continue;
            }
            if (airTicks < st(ballRun ? 2 : 6)) {
                continue;
            }
            if (groundTicks > st(ballRun ? 8 : 2)) {
                if (lookOn > 0) {
                    stood = true;
                    simStoodAt = survived;
                    continue;
                }
                safe = true;
                break;
            }
            ++groundTicks;
        }

        if (stood && !safe) {   // it stood and died soon after: still a landing, but only the second choice
            safe = true;
            simWeak = died;
        }
        layer->m_gameState.m_isDualMode = dualBefore;
        buf.ghostDualOk = buf.ghostDual = false;
        if (!movers.empty()) {
            placeMovers(0);
            movers.clear();
        }
        ++buf.simRuns;
        buf.simTicks += played;

        if ((died || buf.ghostHitPortal) && tick < delay) {
            *end = SimEnd::StopSearch;
        }
        restoreObjects();
        buf.ghost1->stopAllActions();
        if (buf.ghost2) {
            buf.ghost2->stopAllActions();
        }

        if (buf.firstOrbTick >= 0) {
            buf.ghost1->stopParticles();
            if (buf.ghost2) {
                buf.ghost2->stopParticles();
            }
        }
        buf.simulating = false;
        if (safe) simSafeTicks = survived;
        return safe ? horizon : survived;
    }

    int simulate(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter,
        int stopAt, SimEnd* end) {
        int from = 0;
        int ret = simulateRun(layer, p1, p2, dual, delay, down, horizon, releaseAfter, stopAt, end, &from);
        if (!tape::check || from <= 0 || buf.simAborted) return ret;
        auto now = [&](int value) {
            auto at = buf.ghost1->getPosition();
            return fmt::format("{} end {} died {} weak {} orb {}/{} leave {} used {} at {:.3f} {:.3f} v {:.3f} rot {:.1f}", value, static_cast<int>(*end), buf.ghostDied, simWeak,
                buf.firstOrbTick, buf.lastOrbTick, buf.firstRingLeave, buf.orbUsedTick, at.x, at.y, buf.ghost1->m_yVelocity, buf.ghost1->getRotation());
        };
        auto taped = now(ret);
        int before = tape::on;
        tape::on = 0;
        ret = simulateRun(layer, p1, p2, dual, delay, down, horizon, releaseAfter, stopAt, end, &from);
        tape::on = before;
        if (buf.simAborted) return ret;
        ++tape::checks;
        if (auto whole = now(ret); whole != taped) {
            if (tape::wrong++ == 0) tape::firstWrong = fmt::format("delay {} x {:.1f}: tape {} | full {}", delay, p1->getPositionX(), taped, whole);
        }
        return ret;
    }

    double clickMs() {
        return clickTimed ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - clickStart).count() : 0.0;
    }

    bool clickOverTime() {
        return clickMs() > buf.budgetMs * 1.25;
    }

    double searchBudget() {
        return clickTimed ? buf.budgetMs - clickMs() : buf.budgetMs;
    }

    int simulateOrbs(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter,
        int stopAt, SimEnd* end) {
        buf.orbClick = buf.assumeOrbs;
        buf.touchedOrb = false;
        int first = simulate(layer, p1, p2, dual, delay, down, horizon, releaseAfter, stopAt, end);
        if (!buf.tryBothOrbs || !buf.smart || !buf.touchedOrb || first >= stopAt || clickOverTime()) {
            return first;
        }
        SimEnd firstEnd = *end;
        buf.orbClick = !buf.assumeOrbs;
        int second = simulate(layer, p1, p2, dual, delay, down, horizon, releaseAfter, stopAt, end);
        buf.orbClick = buf.assumeOrbs;
        if (firstEnd != SimEnd::StopSearch) {
            *end = SimEnd::Ok;
        }
        int best = std::max(first, second);

        if (nextOff && buf.orbTiming && best < stopAt && !clickOverTime()) {
            for (int late : { 3, 6 }) {
                buf.orbClick = true;
                buf.orbClickDelay = st(late);
                SimEnd lateEnd;
                int ret = simulate(layer, p1, p2, dual, delay, down, horizon, releaseAfter, stopAt, &lateEnd);
                buf.orbClickDelay = 0;
                buf.orbClick = buf.assumeOrbs;
                best = std::max(best, ret);
                if (best >= stopAt || clickOverTime()) {
                    break;
                }
            }
        }
        return best;
    }

    std::vector<CCPoint> recordRun(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon,
        int releaseAfter, bool* died, bool traceThroughHits, int* collisionAt) {
        std::vector<CCPoint> path;
        int firstCollision = -1;
        buf.recordPath = &path;
        buf.recordThroughHits = traceThroughHits;
        buf.recordPathCollision = traceThroughHits ? (collisionAt ? collisionAt : &firstCollision) : nullptr;
        if (collisionAt) *collisionAt = -1;
        buf.orbClick = buf.assumeOrbs;
        SimEnd end;
        simulate(layer, p1, p2, dual, delay, down, horizon, releaseAfter, delay + horizon, &end);
        buf.recordPath = nullptr;
        buf.recordPathCollision = nullptr;
        buf.recordThroughHits = false;
        if (died) {
            *died = traceThroughHits
                ? (collisionAt ? *collisionAt >= 0 : firstCollision >= 0)
                : buf.ghostDied;
        }
        return path;
    }

    // The rect lists are sorted by CENTRE x, so a scan window has to be widened by the widest half-width in the level,
    // or a long (scaled) block / hazard whose centre is far away is never seen although its edge is right next to you.
    static float g_maxHalfWidth = 0.f;

    void ensureHazards(PlayLayer* layer) {
        if (hazardsScanned) {
            return;
        }
        hazardsScanned = true;
        hazardRects.clear();
        solidRects.clear();
        if (!layer || !layer->m_objects) {
            return;
        }
        for (auto* node : CCArrayExt<GameObject*>(layer->m_objects)) {
            if (!node) continue;
            if (node->m_objectType == GameObjectType::Hazard) {
                auto r = node->getObjectRect();
                if (r.size.width > 0.f && r.size.height > 0.f) hazardRects.push_back(r);
            }
            else if (node->m_objectType == GameObjectType::Solid) {
                auto r = node->getObjectRect();
                if (r.size.width > 0.f && r.size.height > 0.f) solidRects.push_back(r);
            }
        }
        auto byMid = [](CCRect const& a, CCRect const& b) { return a.getMidX() < b.getMidX(); };
        std::sort(hazardRects.begin(), hazardRects.end(), byMid);
        std::sort(solidRects.begin(), solidRects.end(), byMid);
        g_maxHalfWidth = 0.f;
        for (auto const* rects : { &hazardRects, &solidRects }) {
            for (auto const& r : *rects) g_maxHalfWidth = std::max(g_maxHalfWidth, r.size.width * 0.5f);
        }
    }

    float pointClearance(CCPoint at, float halfW, float halfH) {
        float best = 1000.f;
        auto scan = [&](std::vector<CCRect> const& rects) {
            float const reach = 60.f + halfW + g_maxHalfWidth;
            auto it = std::lower_bound(rects.begin(), rects.end(), at.x - reach,
                [](CCRect const& r, float x) { return r.getMidX() < x; });
            for (; it != rects.end() && it->getMidX() < at.x + reach; ++it) {
                float dx = std::max(0.f, std::abs(it->getMidX() - at.x) - (it->size.width * 0.5f + halfW));
                float dy = std::max(0.f, std::abs(it->getMidY() - at.y) - (it->size.height * 0.5f + halfH));
                best = std::min(best, std::hypot(dx, dy));
            }
        };
        scan(hazardRects);
        scan(solidRects);
        return best;
    }

    void startDrift(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter) {
        finishDrift("");
        if (!buf.driftCheck && !buf.explain) {
            return;
        }
        drift.path = recordRun(layer, p1, p2, dual, delay, down, horizon, releaseAfter);
        drift.active = !drift.path.empty();

        drift.index = buf.firstStep < 1.f ? 0 : -1;
        drift.compared = 0;
        drift.maxErr = 0.f;
        drift.maxAt = 0;
    }

    void decided(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter) {
        if (g_p2.active) return;
        if (delay <= 0) pathBestEffort = false;
        if (!pathBestEffort) memoryNote(p1, delay, down);
        fun.lastDelay = delay;
        fun.lastDelayTick = tickCount;
        if (buf.simAborted) {
            finishDrift("");
            return;
        }
        if (fun.verdictTick != tickCount) {
            fun.verdict = delay > 0 ? fmt::format("saved +{}t", static_cast<int>(std::lround(delay / stepScale()))) : std::string("passed");
            fun.verdictTick = tickCount;
        }
        fun.lastMs = clickMs();
        if (clickMs() > std::max(20.0, buf.userBudget * 3.0)) {
            if (++watchdogStrikes >= 3 && tickCount >= watchdogUntil) {
                watchdogUntil = tickCount + st(2400);
                watchdogStrikes = 0;
                say("watchdog: clicks are taking {:.0f} ms, so the prediction budget is cut to 3 ms for 10 seconds", clickMs());
            }
        }
        else {
            watchdogStrikes = 0;
        }
        // v1.46.3: the drift check is only for the log; it never changes the decision. It is one more full ghost run INSIDE the click
        // (10-27 ms on a slow ghost: a lag spike on every click, orbs included), so it runs only when it still fits the click's time.
        double limit = buf.budgetMs * 1.25;
        if (!(buf.light && clickMs() > buf.budgetMs * 0.25) && ghostRunFits(clickMs(), delay + horizon, limit)) {
            startDrift(layer, p1, p2, dual, delay, down, horizon, releaseAfter);
        }
        else {
            finishDrift("");
        }
    }

    int fullWaveHorizon(bool mini) {
        int wh = std::clamp(buf.waveHorizon, 20, 240);
        return scaledHorizon(st(mini ? std::max(20, wh - 15) : wh), 24);
    }

}
