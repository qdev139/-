#include "engine.hpp"
#include "click.hpp"
#include "practice_fix.hpp"
#include "spam.hpp"
#include "straight.hpp"

namespace synca {

    void updateAutoTagFade() {
        if (!buf.autoTag || !buf.autoTag->isVisible()) {
            return;
        }
        if (studio.autoTagCompact) {

            static int checkCounter = 0;
            static bool screenUp = false;
            if (++checkCounter >= 10) {
                checkCounter = 0;
                auto* scene = CCDirector::get()->getRunningScene();
                screenUp = scene && (scene->getChildByType<PauseLayer>(0) || scene->getChildByType<EndLevelLayer>(0));
            }
            bool show = (tickCount - buf.attemptTick) < st(720) || screenUp;
            buf.autoTag->setOpacity(show ? 255 : 0);
            return;
        }
        float resting = static_cast<float>(std::clamp(studio.autoTagOpacity, 25, 100));
        int age = tickCount - buf.autoTagLast;
        int bright = st(720);
        int fade = st(240);
        float percent = age < bright ? 100.f
            : (age < bright + fade ? 100.f - (100.f - resting) * static_cast<float>(age - bright) / static_cast<float>(fade) : resting);
        buf.autoTag->setOpacity(static_cast<GLubyte>(std::clamp(percent, 25.f, 100.f) * 255.f / 100.f));
    }

    void updateNextModeHud(PlayLayer* layer) {
        if (!buf.nextModeLabel) {
            return;
        }
        if (!studio.nextModeHud || !levelScan.done || levelScan.sections.size() < 2 || !layer->m_player1) {
            buf.nextModeLabel->setVisible(false);
            return;
        }
        static int counter = 0;
        if (++counter < 6) {
            return;
        }
        counter = 0;
        float x = layer->m_player1->getPosition().x;
        auto const& sections = levelScan.sections;
        size_t index = 0;
        while (index + 1 < sections.size() && sections[index + 1].startX <= x) {
            ++index;
        }
        if (index + 1 >= sections.size()) {
            buf.nextModeLabel->setVisible(false);
            return;
        }
        auto const& next = sections[index + 1];
        float speed = std::max(0.3f, std::abs(layer->m_player1->m_playerSpeed));
        float seconds = (next.startX - x) / (311.58f * speed / 0.9f);
        buf.nextModeLabel->setString(fmt::format("NEXT: {}{} in {:.1f}s", sectionName(next), next.busy ? " (busy)" : "", seconds).c_str());
        buf.nextModeLabel->setVisible(true);
    }

    void tryShipGuard(PlayLayer* layer, PlayerObject* p1) {
        if (!studio.shipGuard || !buf.enabled || layer->m_isPlatformer || p1->m_isDead) {
            return;
        }
        if (!layer->m_isPracticeMode && !buf.autoNormalRuns) {
            return;
        }
        if (!buf.queue.empty() || !buf.isPlayer1 || !buf.ghost1 || (layer->m_level && layer->m_level->m_twoPlayerMode)) {
            return;
        }
        bool dual = layer->m_gameState.m_isDualMode && layer->m_player2;
        auto* p2 = dual ? layer->m_player2 : nullptr;
        if (!(p1->m_isShip || (p2 && p2->m_isShip))) {
            return;
        }
        float percent = layer->getCurrentPercent();
        if (percent < static_cast<float>(studio.shipGuardFrom) || percent > static_cast<float>(studio.shipGuardTo)) {
            return;
        }

        // v1.0.11: in a tight gap the ship stays on the middle line with a steady click rate; the guard below is for everything else
        if (!dual && straight::drive(layer, p1)) return;

        // THE GUARD DOES NOT LOOK ON EVERY TICK. With the input unchanged, the time to the next crash only shrinks by one tick per
        // tick, so after a look that found no crash within `window` ticks the guard can sleep, and it only has to be awake again
        // when the crash could be within the margin it acts in. A look costs one to three ghost runs, 240 times a second: that was
        // the lag of the automatic straight fly on a phone. It wakes at once when you click, when the speed or the mode changes, and
        // it sleeps less where objects move.
        static int s_wakeAt = 0;
        static bool s_wakeInput = false;
        static float s_wakeSpeed = 0.f;
        if (s_wakeAt > tickCount + st(240)) s_wakeAt = 0;   // the tick counter restarted
        bool cur = buf.appliedInput;
        if (tickCount < s_wakeAt && cur == s_wakeInput && p1->m_playerSpeed == s_wakeSpeed && !buf.autoReleased) {
            return;
        }
        auto sleepTicks = [&](int ticks) {
            s_wakeAt = tickCount + std::clamp(ticks, 0, st(24));
            s_wakeInput = cur;
            s_wakeSpeed = p1->m_playerSpeed;
        };
        // With the input unchanged the time to the crash drops by exactly one tick per tick, so the guard can skip every tick at which
        // it would not have looked into an escape anyway: until the crash comes inside the window (20 ticks) it acts in.
        auto sleepFor = [&](int ticksToCrash) {
            int quiet = ticksToCrash - (st(20) + AUTO_MARGIN + 1);
            if (buf.predictMovers && !movers.empty()) quiet /= 2;   // moving objects can close in faster than the unchanged input says
            sleepTicks(quiet);
        };

        // STRIDE (v1.45.0). In a tight corridor the crash is always within the window, so the sleep above never kicks in and the
        // guard ran three ghost runs on EVERY physics tick: about 27 000 ghost ticks a second, which a phone cannot do (the lag
        // you saw on mobile, not on PC). The cost of each look is measured; a slow device looks every 2 to 4 ticks instead. To
        // stay exact, the "switching later is still safe" probe then looks that many ticks further, so the guard switches at the
        // last look BEFORE the safe moment ends and never sleeps past it. Phones never go below every 2nd tick.
        static double s_lookMs = 0.0;
        int stride = s_lookMs < 0.35 ? 1 : s_lookMs < 0.9 ? 2 : s_lookMs < 1.8 ? 3 : 4;
#ifdef GEODE_IS_MOBILE
        stride = std::max(stride, 2);
#endif
        stride = std::max(1, st(stride));
        auto lookStart = std::chrono::steady_clock::now();
        struct GuardReset {
            int* wake;
            int stride;
            std::chrono::steady_clock::time_point start;
            float speed;
            ~GuardReset() {
                buf.skipPress = false;
                buf.trackMovers = false;
                double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                s_lookMs = s_lookMs * 0.8 + ms * 0.2;
                // never look again sooner than the stride (a switch or a hand-back sets the wake to 0 and is not delayed)
                if (*wake != 0 && *wake < tickCount + stride) *wake = tickCount + stride;
                else if (*wake == 0 && stride > 1 && !buf.autoReleased) *wake = tickCount + stride;
                if (*wake != 0) { s_wakeInput = buf.appliedInput; s_wakeSpeed = speed; }
            }
        } guardReset { &s_wakeAt, stride, lookStart, p1->m_playerSpeed };
        buf.sawMover = false;
        buf.trackMovers = buf.avoidMovers || buf.predictMovers;
        int horizon = st(buf.light ? 30 : 36);
        SimEnd end = SimEnd::Ok;
        static int s_switched = -1000000;
        if (s_switched > tickCount) s_switched = -1000000;
        // (not back and forth within a few ticks: that was the fluttering)
        if (buf.autoReleased && buf.realInput != cur && (nextOff || tickCount - s_switched >= st(8))) {
            int back = simulateOrbs(layer, p1, p2, dual, 0, buf.realInput, horizon, -1, horizon, &end);
            if (back >= horizon && end != SimEnd::StopSearch) {
                buf.autoReleased = false;
                sendButton(layer, buf.realInput);
                s_wakeAt = 0;
                say("SHIP GUARD: your {} is safe again, handed back", buf.realInput ? "hold" : "release");
                return;
            }
        }
        int window = st(20);
        buf.skipPress = true;
        buf.orbClick = buf.assumeOrbs;
        int look = st(40);
        int nothing = simulate(layer, p1, p2, dual, 0, cur, look, -1, look, &end);
        buf.skipPress = false;
        if (nothing >= window || buf.ghostHitPortal) {
            if (buf.ghostHitPortal) sleepTicks(st(2));
            else sleepFor(nothing);
            return;
        }
        int now = simulateOrbs(layer, p1, p2, dual, 0, !cur, horizon, -1, horizon, &end);
        int later = simulateOrbs(layer, p1, p2, dual, AUTO_MARGIN + stride - 1, !cur, horizon, -1, horizon, &end);
        bool safeNow = now >= horizon;
        bool safeLater = later >= horizon;
        if (buf.avoidMovers && !buf.predictMovers && buf.sawMover) {
            return;
        }
        bool lastResort = !safeNow && nothing <= st(2) && now > nothing + st(4);
        if (!((safeNow && !safeLater) || lastResort)) {
            // Near a crash the guard sleeps only as long as switching LATER would still be safe (its own acting rule decides, not a
            // guess): it can then never sleep past the last safe moment.
            if (safeNow && safeLater) {
                int k = std::min(std::max(0, (nothing - AUTO_MARGIN - st(6)) / 2), st(24));
                if (k >= 1) {
                    int probe = simulateOrbs(layer, p1, p2, dual, k + AUTO_MARGIN, !cur, horizon, -1, horizon, &end);
                    if (probe >= horizon && end != SimEnd::StopSearch) sleepTicks(k);
                }
            }
            return;
        }
        s_wakeAt = 0;
        s_switched = tickCount;
        buf.autoReleased = true;
        buf.autoDash = false;
        buf.autoTagLast = tickCount;
        sendButton(layer, !cur);
        say("SHIP GUARD {}: crash in {}t at {:.0f}%, {}", cur ? "release" : "press", nothing, percent,
            safeNow ? "this is the last safe moment" : "best chance left");
    }

    // A click that waited behind another one is due: it gets the same decision as a click made right now, and what was clicked after it keeps its
    // distance (how long you held it).
    static void judgeWaiting(PlayLayer* layer) {
        auto edge = buf.queue.front();
        auto rest = buf.queue;
        rest.pop_front();
        buf.queue.clear();
        buf.shift = 0;
        bool real = buf.realInput, before = buf.appliedInput;
        buf.realInput = !edge.down;
        rejudging = true;
        judgedId = edge.id;   // (what is decided about it now belongs to that click in the ledger)
        clicksBehind = static_cast<int>(rest.size());
        bool held = intercept(layer, edge.down, buf.isPlayer1);
        clicksBehind = 0;
        judgedId = 0;
        rejudging = false;
        buf.realInput = real;
        if (!held) {
            ledgerMark(edge.id, before == edge.down ? (char)110 : (char)120);
            if (edge.down) buf.shift = buf.releaseShift = tickCount - edge.queuedAt;   // (a release you make later keeps the length of your hold)
            sendButton(layer, edge.down);
        }
        else if (!buf.queue.empty()) buf.queue.back().id = edge.id;
        int at = held && !buf.queue.empty() ? buf.queue.back().ticksLeft : 0;
        int last = edge.queuedAt;
        for (auto q : rest) {
            at = q.fresh ? at + 1 : std::max(at + 1, at + (q.queuedAt - last));
            last = q.queuedAt;
            q.ticksLeft = at;
            q.planned = tickCount - q.queuedAt + at;
            buf.queue.push_back(q);
        }
    }

    void deliverPending(PlayLayer* layer, PlayerObject* player) {
        if (buf.sinceInput <= 998) {
            ++buf.sinceInput;
        }

        if (player->m_isDead) {
            refreshAutoTag();
            return;
        }
        if (player == layer->m_player1) {
            verifyDelivery(layer, player);
        }
        if (spam::driving()) return;   // Full of the spam assist has the button: nothing else sends edges meanwhile
        if ((buf.avoidMovers || buf.predictMovers) && !watched.empty() && !g_p2.active) {
            updateWatched();
        }

        bool twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
        bool dual = !twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;
        bool customShipBuffer = studio.perMode && studio.modeTicks[SM_SHIP] > 0;
        if (!buf.shipBuffer && !customShipBuffer && !studio.shipGuard &&
            (player->m_isShip || (dual && layer->m_player2->m_isShip))) {
            resetPending();
            buf.autoReleased = false;
            if (buf.appliedInput != buf.realInput) {
                sendButton(layer, buf.realInput);
            }
            return;
        }

        bool autoMode = player->m_isDart || player->m_isRobot || (studio.shipGuard && player->m_isShip) ||
            (dual && (layer->m_player2->m_isDart || layer->m_player2->m_isRobot || (studio.shipGuard && layer->m_player2->m_isShip)));
        if (buf.autoReleased && !buf.autoDash && !autoMode) {
            buf.autoReleased = false;
        }

        if (buf.queue.empty()) {
            if (pathFollowActive()) {
                sweepGhostLayer();
                return;
            }
            static int heldWithoutYou = 0;
            if (buf.autoReleased && buf.appliedInput && !buf.realInput && !straight::owns()) {
                if (++heldWithoutYou > st(30)) {
                    heldWithoutYou = 0;
                    buf.autoReleased = false;
                    buf.autoDash = false;
                    sendButton(layer, false);
                    say("auto assist: the game was still holding after you let go for 30t, released it");
                }
            }
            else {
                heldWithoutYou = 0;
            }
            if (buf.appliedInput != buf.realInput && !buf.autoReleased && !spam::ahead()) {
                sendButton(layer, buf.realInput);
            }
            tryShipGuard(layer, player);
            sweepGhostLayer();
            return;
        }

        airTick(layer->m_player1);
        holdTick(layer);
        waveHoldTick(layer);
        // v1.76.3 (M3) the auto-safety gate: an edge never waits without end (a planner that keeps pushing it back, a stuck count).
        // The overdue edge and every edge queued before it go now, in order; nothing is dropped.
        if (int maxWait = sched::gateMaxWait(); maxWait > 0) {
            int overdue = -1, waited = 0;
            for (int i = 0; i < static_cast<int>(buf.queue.size()); ++i) {
                auto const& q = buf.queue[static_cast<size_t>(i)];
                int w = tickCount - q.queuedAt;
                // past its planned time (a route may plan a long wait on purpose: only the time beyond the plan counts)
                if (q.ticksLeft > 0 && w > std::max(maxWait, q.planned + st(6))) {
                    overdue = i;
                    waited = std::max(waited, w);
                }
            }
            for (int i = 0; i <= overdue; ++i) buf.queue[static_cast<size_t>(i)].ticksLeft = 0;
            if (overdue >= 0) sched::gateNote(buf.queue[static_cast<size_t>(overdue)].down ? "a press was held back too long" : "a release was held back too long", waited);
        }
        while (!buf.queue.empty() && buf.queue.front().ticksLeft <= 0) {
            if (buf.queue.front().fresh) {
                judgeWaiting(layer);
                break;
            }
            bool down = buf.queue.front().down;
            uint32_t eventId = buf.queue.front().id;
            buf.queue.pop_front();
            buf.releaseShift = down ? buf.shift : 0;
            ledgerMark(eventId, down != buf.appliedInput ? 'x' : 'n');
            if (down != buf.appliedInput) {
                sendButton(layer, down);
            }
        }
        for (auto& q : buf.queue) {
            --q.ticksLeft;
        }
        if (buf.queue.empty()) {
            buf.shift = 0;
        }
    }

    std::string levelHardestText() {
        int bestSlice = 0;
        uint32_t most = 0;
        for (auto const& [slice, spot] : memory) {
            if (spot.deaths > most) {
                most = spot.deaths;
                bestSlice = slice;
            }
        }
        if (most == 0) {
            return "Most deaths: none recorded here yet";
        }
        float x = static_cast<float>(bestSlice) * SLICE;
        if (!levelScan.done || levelScan.lastX <= 0.f) {
            return fmt::format("Most deaths: x {:.0f} ({} deaths)", x, most);
        }
        int percent = std::clamp(static_cast<int>(x / levelScan.lastX * 100.f), 0, 100);
        std::string where;
        for (auto const& section : levelScan.sections) {
            if (x >= section.startX && x < section.endX) {
                where = " " + sectionName(section);
                break;
            }
        }
        return fmt::format("Most deaths: {}%{} ({} deaths)", percent, where, most);
    }

    void forgetLevelMemory() {
        memory.clear();
        pending.active = false;
        memoryDirty = true;
        saveMemory();
        pfix::forget();
        spam::learnForget();
        spam::learnSave(true);
        refreshHeatmap();
        say("memory for this level cleared");
    }

    void requestRunCheck() {
        benchPending = true;
        say("run check: runs at the start of your next attempt from the beginning (restart the level)");
    }

    MenuTelemetry sessionTelemetry() {
        return { sessionStats.spamMoved, sessionStats.saves, memory.size() };
    }

    void applyHudLayout() {
        auto win = CCDirector::get()->getWinSize();
        if (buf.watermark) {
            buf.watermark->setPosition({ 6.f + studio.hudOff[0], 4.f + studio.hudOff[1] });
        }
        if (buf.panel) {
            // the top right corner, moved by as much as you dragged it, never out of the screen
            float w = PANEL_W * studio.terminalScale, h = PANEL_H * studio.terminalScale;
            buf.panel->setScale(studio.terminalScale);
            buf.panel->setPosition({ std::clamp(win.width - w - 8.f + studio.hudOff[2], std::min(0.f, win.width - w), std::max(0.f, win.width - w)),
                std::clamp(win.height - h - 8.f + studio.hudOff[3], std::min(0.f, win.height - h), std::max(0.f, win.height - h)) });
        }
        if (buf.orbDot) {
            buf.orbDot->setPosition({ win.width / 2.f + studio.hudOff[4], 26.f + studio.hudOff[5] });
        }
    }

    void refreshOrbDot() {
        if (!buf.orbDot) return;
        bool show = studio.orbConfOn && buf.enabled && buf.orbConf > 0 && buf.orbConfAge < st(120);
        int state = show ? buf.orbConf : 0;
        if (state == buf.orbConfShown) return;
        buf.orbConfShown = state;
        buf.orbDot->clear();
        if (state == 0) return;
        ccColor4F color = state == 3 ? ccColor4F { 0.31f, 0.90f, 0.47f, 1.f }
            : (state == 2 ? ccColor4F { 1.f, 0.80f, 0.31f, 1.f } : ccColor4F { 1.f, 0.35f, 0.35f, 1.f });
        neonDisc(buf.orbDot, { 0.f, 0.f }, 9.f, neonPremul({ color.r, color.g, color.b, 0.22f }), 16);
        neonDisc(buf.orbDot, { 0.f, 0.f }, 5.5f, color, 14);
    }

}
