#include "engine.hpp"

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

    int simulate(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter,
        int stopAt, SimEnd* end) {
        *end = SimEnd::Ok;
        if (!buf.ghost1) {
            return horizon;
        }
        CalibScope calib;
        buf.simulating = true;
        markLevelNodes(layer);
        buf.ghostDied = false;
        buf.ghostHitPortal = false;
        buf.firstOrbTick = -1;
        buf.lastOrbTick = -1;
        buf.laterOrbTouched = false;
        buf.orbUsedTick = -1;
        buf.firstUsedRing = nullptr;

        bool second = dual && buf.ghost2 && p2;
        buf.haveRealRect = buf.ignoreTouching;
        buf.harmless.clear();
        buf.ghostSwitched = false;

        buf.haveStartRects = true;
        buf.realRect1 = p1->getObjectRect();
        buf.realRect2 = second ? p2->getObjectRect() : buf.realRect1;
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
        int tick = 0;
        calib.ticks = &tick;
        bool died = false;
        bool safe = false;
        bool variableAlternation = !buf.routeEdges && buf.altPredictionDownEvery > 0 && buf.altPredictionUpEvery > 0;
        bool routeHeld = buf.appliedInput;
        size_t routeIndex = 0;
        bool predictedDown = down;
        int downPatternIndex = 0;
        int upPatternIndex = 0;
        auto nextPhaseInterval = [&](bool holding) {
            auto const& pattern = holding ? buf.altPredictionDownPattern : buf.altPredictionUpPattern;
            int count = holding ? buf.altPredictionDownPatternCount : buf.altPredictionUpPatternCount;
            int& index = holding ? downPatternIndex : upPatternIndex;
            if (count > 0) {
                int interval = pattern[index % count];
                ++index;
                return std::max(1, interval);
            }
            return holding ? buf.altPredictionDownEvery : buf.altPredictionUpEvery;
        };
        int nextAlternation = delay + (variableAlternation ? nextPhaseInterval(down) + buf.altNextEdgeShift : 0);

        collectMovers();
        for (; tick < total; ++tick) {
            if (!movers.empty()) {
                placeMovers(tick + 1);
            }
            buf.simTick = tick;

            // Hard deadline for a click: a prediction that has run far past the click budget is given up (the input then stays
            // yours) instead of freezing the game. Path drawing and route planning are not clicks and are never cut here.
            if (clickTimed && !buf.recordPath && (tick & 7) == 7) {
                double hard = buf.light ? buf.budgetMs * 1.5 + 1.0 : buf.budgetMs * 3.0 + 4.0;
                if (clickMs() > hard) {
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

            if (variableAlternation && !buf.skipPress && tick > delay && tick >= nextAlternation) {
                predictedDown = !predictedDown;
                pressGhost(buf.ghost1, predictedDown);
                if (second) {
                    pressGhost(buf.ghost2, predictedDown);
                }
                nextAlternation += nextPhaseInterval(predictedDown);
            }
            else if (!buf.routeEdges && buf.altPredictionEvery > 0 && !buf.skipPress && tick > delay &&
                (tick - delay) % buf.altPredictionEvery == 0) {
                int phase = (tick - delay) / buf.altPredictionEvery;
                bool periodicDown = phase % 2 == 1 ? !down : down;
                pressGhost(buf.ghost1, periodicDown);
                if (second) {
                    pressGhost(buf.ghost2, periodicDown);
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

            if (down && releaseAfter >= 0 && tick == delay + releaseAfter && (buf.ghost1->m_isDashing || (second && buf.ghost2->m_isDashing))) {
                ++releaseAfter;
            }
            if (releaseAfter >= 0 && tick == delay + releaseAfter) {

                pressGhost(buf.ghost1, !down);
                if (second) {
                    pressGhost(buf.ghost2, !down);
                }
            }

            float stepDt = tick == 0 ? dt * buf.firstStep : dt;
            auto profA = std::chrono::steady_clock::now();
            advanceGhost(buf.ghost1, stepDt);
            if (second) {
                advanceGhost(buf.ghost2, stepDt);
            }
            profAdvanceUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - profA).count();
            releaseAutoClicks();
            if (buf.ghostDied) {
                died = true;
                break;
            }

            auto profC = std::chrono::steady_clock::now();
            checkGhost(layer, buf.ghost1, dt);
            if (!buf.ghostDied && second) {
                checkGhost(layer, buf.ghost2, dt);
            }
            profCollideUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - profC).count();
            if (buf.ghostDied) {
                died = true;
                break;
            }
            if (buf.recordPath) {
                buf.recordPath->push_back(buf.ghost1->getPosition());
            }
            if (buf.recordGround) {
                buf.recordGround->push_back(buf.ghost1->m_isOnGround ? 1 : 0);
            }
            if (buf.recordPath2 && second) {
                buf.recordPath2->push_back(buf.ghost2->getPosition());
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

            if (buf.routeEdges) {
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
                    safe = true;
                    break;
                }
                continue;
            }
            if (airTicks < st(ballRun ? 2 : 6)) {
                continue;
            }
            if (groundTicks > st(ballRun ? 8 : 2)) {
                safe = true;
                break;
            }
            ++groundTicks;
        }

        if (!movers.empty()) {
            placeMovers(0);
            movers.clear();
        }
        ++buf.simRuns;
        buf.simTicks += tick + 1;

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
        return safe ? horizon : survived;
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

        if (buf.orbTiming && best < stopAt && !clickOverTime()) {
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

    // ---- what the path view shows besides the line: heat, the object that kills, the tightest squeeze ----
    // The line warms up where it passes close to a hazard or a wall: orange when it is a few units away, red when it nearly touches.
    static ccColor4F heatColor(ccColor4F base, float clearance) {
        if (clearance >= 14.f) return base;
        float warm = clearance < 3.f ? 0.85f : clearance < 8.f ? 0.55f : 0.22f;
        ccColor4F hot = clearance < 3.f ? ccColor4F { 1.f, 0.22f, 0.2f, base.a } : ccColor4F { 1.f, 0.6f, 0.18f, base.a };
        return { base.r + (hot.r - base.r) * warm, base.g + (hot.g - base.g) * warm, base.b + (hot.b - base.b) * warm, base.a };
    }

    // The rect lists are sorted by CENTRE x, so a scan window has to be widened by the widest half-width in the level,
    // or a long (scaled) block / hazard whose centre is far away is never seen although its edge is right next to you.
    static float g_maxHalfWidth = 0.f;

    static float distanceToRect(CCRect const& r, CCPoint p) {
        float dx = std::max({ r.getMinX() - p.x, 0.f, p.x - r.getMaxX() });
        float dy = std::max({ r.getMinY() - p.y, 0.f, p.y - r.getMaxY() });
        return std::hypot(dx, dy);
    }

    // a pulsing red outline around the hazard (or wall) the path ends in: the thing that would kill you
    static void outlineKiller(CCDrawNode* node, CCPoint crash) {
        CCRect const* best = nullptr;
        float bestDistance = 28.f;
        auto scan = [&](std::vector<CCRect> const& rects, float prefer) {
            float const reach = 30.f + g_maxHalfWidth;
            auto it = std::lower_bound(rects.begin(), rects.end(), crash.x - reach, [](CCRect const& r, float x) { return r.getMidX() < x; });
            for (; it != rects.end() && it->getMidX() < crash.x + reach; ++it) {
                float d = distanceToRect(*it, crash) - prefer;   // a hazard wins over a wall that is just as close
                if (d < bestDistance) {
                    bestDistance = d;
                    best = &*it;
                }
            }
        };
        scan(hazardRects, 3.f);
        scan(solidRects, 0.f);
        if (!best) return;
        float pulse = 0.55f + 0.35f * std::sin(static_cast<float>(tickCount) * 0.10f);
        CCPoint corners[4] = { { best->getMinX(), best->getMinY() }, { best->getMaxX(), best->getMinY() },
            { best->getMaxX(), best->getMaxY() }, { best->getMinX(), best->getMaxY() } };
        for (int i = 0; i < 4; ++i) {
            node->drawSegment(corners[i], corners[(i + 1) % 4], 2.6f, neonPremul({ 1.f, 0.1f, 0.24f, 0.18f * pulse }));
            node->drawSegment(corners[i], corners[(i + 1) % 4], 1.0f, neonPremul({ 1.f, 0.35f, 0.42f, pulse }));
        }
    }

    static void drawGlowSegment(CCDrawNode* node, CCPoint a, CCPoint b, ccColor4F c, bool haze) {
        // a dark edge under the line: it reads on bright and busy backgrounds too (v1.45.0)
        node->drawSegment(a, b, 2.6f, { 0.f, 0.f, 0.f, 0.42f * c.a });
        if (haze) {
            node->drawSegment(a, b, 9.f, neonPremul({ c.r, c.g, c.b, c.a * 0.06f }));
        }
        node->drawSegment(a, b, 5.4f, neonPremul({ c.r, c.g, c.b, c.a * 0.16f }));
        node->drawSegment(a, b, 3.2f, neonPremul({ c.r, c.g, c.b, c.a * 0.38f }));
        node->drawSegment(a, b, 1.5f, neonPremul({ c.r + (1.f - c.r) * 0.6f, c.g + (1.f - c.g) * 0.6f, c.b + (1.f - c.b) * 0.6f, c.a }));
    }

    void drawWaveRoute(std::vector<CCPoint> const& path, std::vector<int> const& edges, bool tapStyle, bool survives, int hitAt) {
        auto* node = buf.pathNode;
        if (!node || path.size() < 2) return;
        ccColor4F color = survives ? ccColor4F { 0.36f, 1.f, 0.56f, 0.95f } : ccColor4F { 1.f, 0.78f, 0.25f, 0.95f };
        size_t end = path.size();
        if (hitAt >= 0 && hitAt + 1 < static_cast<int>(end)) end = static_cast<size_t>(hitAt) + 1;
        if (!hazardsScanned) ensureHazards(GameManager::get()->m_playLayer);
        float clearance = 1000.f;
        for (size_t i = 1; i < end; ++i) {
            // the route warms up where it passes close to a hazard or a wall (every second point is measured)
            if (i % 2 == 1) clearance = pointClearance(path[i], 4.f, 4.f);
            auto c = heatColor(color, clearance);
            c.a *= 1.f - 0.45f * static_cast<float>(i) / static_cast<float>(end);
            drawGlowSegment(node, path[i - 1], path[i], c, i % 2 == 0);
        }
        bool first = true;
        for (size_t n = 0; n < edges.size(); ++n) {
            if (tapStyle && n % 2 == 1) continue;
            int t = edges[n];
            if (t < 0 || t >= static_cast<int>(end)) continue;
            CCPoint at = path[static_cast<size_t>(std::max(0, t - 1))];
            if (first) {
                // THE NEXT PRESS: a pulsing ring and a short bar standing on the line, so "click here" can be read at a glance
                float pulse = 0.75f + 0.25f * std::sin(static_cast<float>(tickCount) * 0.12f);
                neonDisc(node, at, 7.5f * pulse, neonPremul({ 1.f, 1.f, 1.f, 0.14f }), 20);
                node->drawSegment({ at.x, at.y + 5.f }, { at.x, at.y + 15.f }, 1.4f, { 0.f, 0.f, 0.f, 0.5f });
                node->drawSegment({ at.x, at.y + 5.f }, { at.x, at.y + 15.f }, 0.8f, { 1.f, 1.f, 1.f, 0.95f });
                neonDisc(node, at, 3.6f, { 0.f, 0.f, 0.f, 0.55f }, 14);
                neonDisc(node, at, 2.8f, { 1.f, 1.f, 1.f, 1.f }, 14);
                first = false;
            }
            else {
                neonDisc(node, at, 2.4f, neonPremul({ color.r, color.g, color.b, 0.35f }), 12);
                neonDisc(node, at, 1.3f, neonPremul({ 1.f, 1.f, 1.f, 0.85f }), 10);
            }
        }
        if (hitAt >= 0 && hitAt < static_cast<int>(path.size())) {
            neonDisc(node, path[static_cast<size_t>(hitAt)], 5.f, neonPremul({ 1.f, 0.1f, 0.24f, 0.25f }), 14);
            neonDisc(node, path[static_cast<size_t>(hitAt)], 3.f, { 1.f, 0.1f, 0.24f, 1.f }, 12);
            outlineKiller(node, path[static_cast<size_t>(hitAt)]);
        }
        else {
            neonDisc(node, path[end - 1], 2.4f, neonPremul({ color.r, color.g, color.b, 0.9f }), 12);
        }
    }

    void drawPath(std::vector<CCPoint> const& path, int delay, ccColor4F color, int collisionAt, CCDrawNode* node) {
        if (!node) node = buf.pathNode;
        if (!node) return;
        if (!path.empty()) {
            neonDisc(node, path.front(), 6.5f, neonPremul({ 1.f, 0.55f, 0.1f, 0.22f }), 16);
            neonDisc(node, path.front(), 3.4f, neonPremul({ 1.f, 0.55f, 0.1f, 1.f }), 14);
        }

        if (!hazardsScanned) ensureHazards(GameManager::get()->m_playLayer);
        float clearance = 1000.f;
        float tightest = 1000.f;
        size_t tightAt = 0;
        for (size_t i = 1; i < path.size(); ++i) {
            bool pastHit = collisionAt >= 0 && static_cast<int>(i) > collisionAt;
            // HEAT: the path warms up (orange, then red) where it passes close to a hazard or a wall; every second point is measured
            if (i % 2 == 1 && !pastHit) {
                clearance = pointClearance(path[i], 4.f, 4.f);
                if (clearance < tightest) {
                    tightest = clearance;
                    tightAt = i;
                }
            }
            auto segmentColor = pastHit ? color : heatColor(color, clearance);
            if (pastHit) segmentColor.a *= 0.32f;
            segmentColor.a *= 1.f - 0.55f * static_cast<float>(i) / static_cast<float>(path.size());
            drawGlowSegment(node, path[i - 1], path[i], segmentColor, i % 2 == 0);
            if (i % 16 == 0) {
                neonDisc(node, path[i], 1.5f, neonPremul({ color.r, color.g, color.b, pastHit ? color.a * 0.36f : color.a }), 8);
            }
        }
        if (delay > 0 && delay <= static_cast<int>(path.size())) {
            neonDisc(node, path[delay - 1], 3.2f, { 1.f, 0.82f, 0.18f, 1.f }, 12);
        }
        // the tightest squeeze of the path (a close call, not a crash): a yellow ring
        if (tightAt > 0 && tightest < 5.f && (collisionAt < 0 || static_cast<int>(tightAt) + 6 < collisionAt)) {
            neonDisc(node, path[tightAt], 5.6f, neonPremul({ 1.f, 0.85f, 0.2f, 0.20f }), 16);
            neonDisc(node, path[tightAt], 2.2f, { 1.f, 0.9f, 0.3f, 1.f }, 12);
        }
        if (collisionAt >= 0 && collisionAt < static_cast<int>(path.size())) {
            neonDisc(node, path[collisionAt], 3.6f, { 1.f, 0.1f, 0.24f, 1.f }, 12);
            // and the thing that kills: a pulsing red outline around the hazard or wall the path ends in
            outlineKiller(node, path[collisionAt]);
        }
        if (!path.empty()) {
            neonDisc(node, path.back(), 2.2f, neonPremul({ color.r, color.g, color.b, 0.95f }), 10);
        }
    }

    void ensureHazards(PlayLayer* layer) {
        if (hazardsScanned) {
            return;
        }
        hazardsScanned = true;
        hazardPts.clear();
        solidPts.clear();
        hazardRects.clear();
        solidRects.clear();
        if (!layer || !layer->m_objects) {
            return;
        }
        for (auto* node : CCArrayExt<GameObject*>(layer->m_objects)) {
            if (!node) continue;
            if (node->m_objectType == GameObjectType::Hazard) {
                hazardPts.push_back(node->getPosition());
                auto r = node->getObjectRect();
                if (r.size.width > 0.f && r.size.height > 0.f) hazardRects.push_back(r);
            }
            else if (node->m_objectType == GameObjectType::Solid || node->m_objectType == GameObjectType::Slope) {
                solidPts.push_back(node->getPosition());

                auto r = node->getObjectRect();
                if (node->m_objectType == GameObjectType::Solid && r.size.width > 0.f && r.size.height > 0.f) solidRects.push_back(r);
            }
        }
        std::sort(hazardPts.begin(), hazardPts.end(), [](CCPoint const& a, CCPoint const& b) { return a.x < b.x; });
        std::sort(solidPts.begin(), solidPts.end(), [](CCPoint const& a, CCPoint const& b) { return a.x < b.x; });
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

    float routeClearance(std::vector<CCPoint> const& path) {
        float best = 1000.f;
        for (size_t i = 0; i < path.size(); i += 3) {
            best = std::min(best, pointClearance(path[i], 4.f, 4.f));
        }
        return best;
    }

    RouteChoice chooseRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int releaseAfter,
        int maxDelay, double limitMs) {
        ensureHazards(layer);
        RouteChoice best;
        int bestScore = -2;
        auto started = std::chrono::steady_clock::now();
        auto elapsed = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); };
        auto consider = [&](bool idle, int delay) {
            RouteChoice c;
            c.idle = idle;
            c.delay = delay;
            buf.skipPress = idle;
            c.path = recordRun(layer, p1, p2, dual, delay, down, horizon, idle ? -1 : releaseAfter, nullptr, true, &c.hit);
            buf.skipPress = false;
            c.survives = c.hit < 0;
            if (c.survives) {
                c.clear = routeClearance(c.path);
            }
            int score = c.survives ? INT_MAX : c.hit;

            bool better = score > bestScore;
            if (!better && c.survives && best.survives) {
                better = c.clear > best.clear + 5.f || (c.clear >= best.clear - 5.f && c.delay < best.delay);
            }
            if (better) {
                bestScore = score;
                best = std::move(c);
            }
            return score == INT_MAX;
        };

        if (consider(true, 0) && best.clear >= 12.f) {
            return best;
        }

        std::vector<int> tried;
        for (int t = 0; t <= 120; t += (t < 8 ? 1 : 2)) tried.push_back(t);
        bool oneRoute = limitMs <= 2.5;
        int lastFailDelay = 0;
        int survivors = 0;
        for (int ticks : tried) {
            int delay = st(ticks);
            if (ticks > 0 && delay > maxDelay) {
                break;
            }
            if (ticks > 0 && elapsed() > limitMs) {
                break;
            }
            if (consider(false, delay)) {
                if (++survivors == 1) {

                    int lo = lastFailDelay + 1;
                    int hi = delay;
                    while (lo < hi && elapsed() < limitMs * 2.0) {
                        int mid = (lo + hi) / 2;
                        if (consider(false, mid)) hi = mid;
                        else lo = mid + 1;
                    }
                }
                if (survivors >= (oneRoute ? 1 : 3)) {
                    break;
                }
            }
            else {
                lastFailDelay = delay;
            }
        }
        if (best.hit >= 0 && best.hit + 1 < static_cast<int>(best.path.size())) {
            best.path.resize(static_cast<size_t>(best.hit) + 1);
        }
        return best;
    }

    void drawRealTrail() {
        CCDrawNode* node = buf.trailNode ? buf.trailNode : buf.pathNode;
        if (!node) return;
        if (buf.trailNode) buf.trailNode->clear();
        if (realTrail.size() < 2) {
            return;
        }
        for (size_t i = 1; i < realTrail.size(); ++i) {
            float err = realTrail[i].err;
            ccColor4F color = err < 0.f ? ccColor4F { 1.f, 1.f, 1.f, 0.30f }
                : err < 1.5f ? ccColor4F { 0.3f, 1.f, 0.5f, 0.75f }
                : err < 4.f ? ccColor4F { 1.f, 0.9f, 0.3f, 0.8f }
                : ccColor4F { 1.f, 0.3f, 0.3f, 0.9f };
            node->drawSegment(realTrail[i - 1].pos, realTrail[i].pos, 0.9f, neonPremul(color));
        }
    }

    namespace {
        struct DeferredPath {
            bool pending = false;
            int delay = 0;
            bool down = false;
            int horizon = 0, releaseAfter = -1, at = 0;
            bool dual = false;
        };
        DeferredPath g_deferredPath;
    }

    void showPaths(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int chosen, bool down, int horizon, int releaseAfter, bool force) {
        if (!buf.showPath || !buf.pathNode) {
            return;
        }

        static std::chrono::steady_clock::time_point lastShown {};
        auto shownNow = std::chrono::steady_clock::now();
        if (chosen <= 0 && lastShown.time_since_epoch().count() != 0 &&
            shownNow - lastShown < std::chrono::milliseconds(std::clamp(studio.pathRefreshMs, 8, 100) * 2)) {
            return;
        }
        lastShown = shownNow;
        bool slowDecision = !force && clickMs() > buf.budgetMs;
        bool alternateWave = (p1->m_isDart || (p2 && p2->m_isDart)) && studioAltActive(p1, p2);
        if (alternateWave) {
            bool mini = (p1->m_isDart && p1->m_vehicleSize < 1.f) || (p2 && p2->m_isDart && p2->m_vehicleSize < 1.f);
            horizon = std::max(horizon, fullWaveHorizon(mini, true));
        }
        {
            int windowTicks = st(combinedTicks(p1, p2));
            horizon = std::min(horizon, std::max(st(studio.pathHorizon), std::min(st(320), windowTicks + st(110))));
        }
        buf.pathNode->clear();
        drawRealTrail();

        buf.pathHoldUntil = tickCount + st(3);
        ccColor4F coral { 1.f, 0.38f, 0.28f, 0.92f };
        ccColor4F cyan { 0.12f, 0.82f, 1.f, 0.96f };
        if (pathBestEffort) {
            // best-effort timing: amber, it does not survive the whole look-ahead but lives clearly longer
            cyan = ccColor4F { 1.f, 0.74f, 0.18f, 0.96f };
        }

        std::vector<CCPoint> now;
        bool wantRoute = studio.pathShowIdle || studio.pathShowClick;
        auto trimAtHit = [](std::vector<CCPoint>& path, int hit) {
            if (hit >= 0 && hit + 1 < static_cast<int>(path.size())) path.resize(static_cast<size_t>(hit) + 1);
        };
        if (wantRoute && chosen > 0) {
            int delayedHit = -1;
            auto delayed = recordRun(layer, p1, p2, dual, chosen, down, horizon, releaseAfter, nullptr, true, &delayedHit);
            trimAtHit(delayed, delayedHit);
            drawPath(delayed, chosen, cyan, delayedHit);
            if (buf.keepNode) {
                buf.keepNode->clear();
                drawPath(delayed, chosen, ccColor4F { 0.12f, 0.82f, 1.f, 0.55f }, delayedHit, buf.keepNode);
                buf.keepTick = tickCount;
            }
            now = std::move(delayed);
        }
        else if (wantRoute && !slowDecision) {
            int nowHit = -1;
            now = recordRun(layer, p1, p2, dual, 0, down, horizon, releaseAfter, nullptr, true, &nowHit);
            trimAtHit(now, nowHit);
            drawPath(now, 0, coral, nowHit);
        }

        if (studio.pathShowIdle && buf.learn && !memory.empty()) {
            int last = INT_MIN;
            for (auto const& point : now) {
                int slice = static_cast<int>(std::floor(point.x / SLICE));
                if (slice != last && memoryRisky(slice)) {
                    neonDisc(buf.pathNode, point, 3.2f, neonPremul({ 1.f, 0.6f, 0.1f, 0.95f }), 12);
                }
                last = slice;
            }
        }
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
        if (!pathBestEffort) memoryNote(p1, delay);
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
        // v1.46.3: the drift check and the click's own path are only for your eyes and the log; they never change the decision. Each is
        // one more full ghost run INSIDE the click (10-27 ms on a slow ghost: a lag spike on every click, orbs included). They run only
        // when they still fit the click's time; otherwise the path view shows it on its next refresh. Everything else is as in 1.45.0.
        double limit = buf.budgetMs * 1.25;
        if (!(buf.light && clickMs() > buf.budgetMs * 0.25) && ghostRunFits(clickMs(), delay + horizon, limit)) {
            startDrift(layer, p1, p2, dual, delay, down, horizon, releaseAfter);
        }
        else {
            finishDrift("");
        }
        // v1.85.1: a wave (or a run too long to fit) keeps the pre-1.84.6 behaviour: no click path, the live route is redrawn at once.
        // The deferred click path of a wave spam is one press without the next flips: a short line into the slope that wiped the
        // controlled route on every click (the path "disappeared" in controlled wave spam).
        bool waveNow = (p1 && p1->m_isDart) || (p2 && p2->m_isDart);
        if (pathTrajectoryOn() || waveNow || !ghostRunFits(0.0, delay + horizon, limit)) {
            buf.pathHoldUntil = 0;
            buf.lastPathUpdate = {};
            return;
        }
        // v1.84.6 SMOOTH CLICKS: the click's path is one more full ghost run, and it ran INSIDE the click (the frame of a buffered click
        // dropped from 480 to ~200 fps on every gamemode). It is only for your eyes: it now runs on the next physics tick instead,
        // from the state then (the delay counted down by the ticks that passed), so the click frame does the decision only.
        g_deferredPath = { true, delay, down, horizon, releaseAfter, tickCount, dual };
        buf.pathHoldUntil = tickCount + st(4);
    }

    void runDeferredPath(PlayLayer* layer, PlayerObject* p1) {
        if (!g_deferredPath.pending || !layer || !p1 || p1->m_isDead || buf.simulating) return;
        if (tickCount == g_deferredPath.at) return;   // never in the click's own frame
        auto d = g_deferredPath;
        g_deferredPath.pending = false;
        if (tickCount - d.at > st(12)) return;   // too old to be worth drawing
        PlayerObject* p2 = d.dual ? layer->m_player2 : nullptr;
        int left = std::max(0, d.delay - (tickCount - d.at));
        // a click already sent: the route from now on with the button as it is
        bool sent = d.delay > 0 && left == 0;
        showPaths(layer, p1, p2, d.dual, sent ? 0 : left, sent ? buf.appliedInput : d.down, d.horizon, d.releaseAfter, true);
    }

    int fullWaveHorizon(bool mini, bool alternate) {
        int wh = alternate ? std::clamp(studio.altWaveHorizon, 20, 480) : std::clamp(buf.waveHorizon, 20, 240);
        return scaledHorizon(st(mini ? std::max(20, wh - 15) : wh), 24);
    }

}
