#include "engine.hpp"
#include "spam2.hpp"
#include "macro.hpp"

namespace synca {

    bool intercept(GJBaseGameLayer* self, bool down, bool isPlayer1) {
        ClickTimer timer;
        longDelayBypass = false;
        buf.simAborted = false;
        predictionEdge();
        studioRollWindows();
        clickBudget();
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer) {
            return false;
        }
        if (layer->m_isPaused) {
            buf.realInput = down;
            buf.appliedInput = down;
            return false;
        }

        auto* level = layer->m_level;
        bool twoPlayer = level && level->m_twoPlayerMode;

        if (twoPlayer && !isPlayer1 && layer->m_gameState.m_isDualMode && !g_p2.active) {

            if (!p2OwnBuffer(layer)) {
                return false;
            }
            // v1.84.3: P2 buffer switched off for Player 2's gamemode (Gamemodes page): Player 2's click goes to the game raw
            if (layer->m_player2 && !studio.modeP2[studioModeOf(layer->m_player2)]) {
                return false;
            }
            P2Context context(layer);
            return intercept(self, down, false);
        }

        bool dual = !twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;

        buf.isPlayer1 = isPlayer1;

        {
            int filter = static_cast<int>(Mod::get()->getSettingValue<int64_t>("input-filter-ticks"));
            if (filter > 0 && isPlayer1 && !g_p2.active) {
                static bool ignoring = false;
                static int lastRelease = -1000000;
                if (down && tickCount - lastRelease <= st(filter)) {
                    ignoring = true;
                    return true;
                }
                if (down) {
                    ignoring = false;
                }
                else {
                    if (ignoring) {
                        ignoring = false;
                        return true;
                    }
                    lastRelease = tickCount;
                }
            }
        }
        bool previousRealInput = buf.realInput;
        bool changedInput = previousRealInput != down;
        buf.realInput = down;
        if (down && changedInput) {
            noteYourPress(tickCount);
        }
        if (buf.autoReleased) {

            buf.autoReleased = false;
            buf.autoDash = false;
            if (down == buf.appliedInput) {
                return true;
            }
        }
        if (!buf.enabled) {
            refreshAutoTag();
            buf.appliedInput = down;
            return false;
        }

        if (layer->m_isPlatformer) {
            refreshAutoTag();
            buf.appliedInput = down;
            return false;
        }
        auto* p1 = g_p2.active ? layer->m_player2 : self->m_player1;
        auto* p2 = dual ? layer->m_player2 : nullptr;

        float midTick = 0.f;
        if (buf.cbfSync && buf.inRealUpdate && p1 && std::abs(buf.tickDx) > 0.01f) {
            midTick = std::clamp((p1->getPosition().x - buf.tickStartX) / buf.tickDx, 0.f, 0.999f);
        }
        if (!g_p2.active) {
            buf.cbfHistory = (buf.cbfHistory << 1) | (midTick > 0.f ? 1u : 0u);
            buf.cbfSeen = std::min(buf.cbfSeen + 1, 16);
            if (buf.explain) {
                say("click: {} (inside the physics step: {}, step length {:.2f})", midTick > 0.f ? fmt::format("mid-tick @{:.2f}", midTick) : std::string("on the tick"),
                    buf.inRealUpdate, buf.tickDx);
                if (!isPlayer1) say("  (that click came from the Player 2 side; it steers Player 1 here)");
            }
        }
        buf.firstStep = 1.f - midTick;
        struct FirstStepReset {
            ~FirstStepReset() {
                buf.firstStep = 1.f;
            }
        } firstStepReset;
        int early = midTick > 0.f ? 1 : 0;

        bool anyShip = p1 && (p1->m_isShip || (p2 && p2->m_isShip));
        bool customShipBuffer = studio.perMode && studio.modeTicks[SM_SHIP] > 0;
        if (!p1 || p1->m_isDead || (anyShip && !buf.shipBuffer && !customShipBuffer)) {
            refreshAutoTag();
            resetPending();
            buf.appliedInput = down;
            return false;
        }

        if (down && buf.queue.empty()) {
            buf.releaseShift = 0;
        }
        // the click catalogue: what kind of click this is (engine_clicks.cpp); the kind tunes the hold, the limit and the care below
        if (changedInput) readClick(layer, p1, p2, dual, down, midTick);
        else { clickNow = -1; clickLedgeTicks = -1; }

        if (buf.orbSafety && buf.orbSafetyTouching && down && buf.queue.empty() && !pathFollowActive()) {
            bool onOrb = p1->m_touchingRings && p1->m_touchingRings->count() > 0;
            if (!onOrb && p2 && p2->m_touchingRings && p2->m_touchingRings->count() > 0) {
                onOrb = true;
            }
            if (onOrb) {
                if (buf.explain) {
                    say("pass press: you are touching an orb, a click on an orb is never moved");
                }
                buf.sinceInput = 0;
                buf.appliedInput = down;
                return false;
            }
        }

        bool p1Wave = p1->m_isDart;
        bool anyWave = p1Wave || (p2 && p2->m_isDart);
        if (anyWave && buf.waveDirectSpam) {
            resetAlternateRhythm();
            refreshAutoTag();
            resetPending();
            buf.appliedInput = down;
            return false;
        }
        bool mini = (p1Wave && p1->m_vehicleSize < 1.f) || (p2 && p2->m_isDart && p2->m_vehicleSize < 1.f);
        // v1.70.0 THE DRIVE: while it drives a wave spam, your edges are absorbed as intent and the planned pattern is all the game gets
        if (p1Wave && spam2::onPhysicalEdge(layer, p1, p2, dual, down, changedInput)) {
            if (buf.explain) say("drive: your {} absorbed (the plan sends the flips)", down ? "press" : "release");
            return true;
        }

        int spamGap = st(anyShip && !anyWave ? std::clamp(buf.shipSpamGap, 2, 40) : std::clamp(buf.spamGap, 4, 40));
        int observedGap = buf.sinceInput;
        if (observedGap < spamGap) {
            ++buf.rapid;
        }
        else {
            buf.rapid = 0;
        }
        buf.sinceInput = 0;
        bool anyUfo = p1->m_isBird || (p2 && p2->m_isBird);
        bool anyBall = p1->m_isBall || (p2 && p2->m_isBall);
        bool anySwing = p1->m_isSwing || (p2 && p2->m_isSwing);

        bool altAssist = studioAltActive(p1, p2);
        bool a2Every = altAssist && anyWave && spam2::everyEdge();
        int alternateGap = anyWave ? st(studio.altBurstGap) : spamGap;
        if (altAssist && changedInput) {
            if (observedGap < alternateGap) {

                buf.altRapid = std::min(buf.altRapid + 1, 1000);
                updateAlternatePhase(!down, observedGap);
            }
            else {

                resetAlternateRhythm();
            }
        }
        else if (!altAssist && changedInput) {
            resetAlternateRhythm();
        }
        int alternateRapid = anyWave ? buf.altRapid : buf.rapid;
        int alternateEvery = -1;
        int alternatePredictionEvery = -1;
        int alternateDownEvery = -1;
        int alternateUpEvery = -1;
        int alternateActivation = anyWave ? 1 : buf.spamStreak;
        if (altAssist && changedInput && alternateRapid >= alternateActivation && observedGap < alternateGap) {
            int fallback = std::clamp(observedGap, st(2), st(40));
            int learnedDown = buf.altDownSampleCount ? buf.altDownEvery : fallback;
            int learnedUp = buf.altUpSampleCount ? buf.altUpEvery : fallback;
            alternateEvery = std::clamp((learnedDown + learnedUp + 1) / 2, st(2), st(40));
            alternateDownEvery = learnedDown;
            alternateUpEvery = learnedUp;
            alternatePredictionEvery = alternateEvery;
        }

        // The new wave assist (Simple mode and Path follow) only takes over while you spam. Below that the normal input buffer works as usual.
        bool directMode = altAssist && anyWave && studio.altDirect;
        bool directWave = directMode && spamNow();
        if (directMode) {

            alternateEvery = alternatePredictionEvery = alternateDownEvery = alternateUpEvery = -1;
        }
        auto downForecast = alternatePredictionEvery > 0 ? alternatePhaseForecast(true) : AlternatePhaseForecast{};
        auto upForecast = alternatePredictionEvery > 0 ? alternatePhaseForecast(false) : AlternatePhaseForecast{};
        AlternatePredictionScope alternatePredictionScope(alternatePredictionEvery, alternateDownEvery, alternateUpEvery,
            downForecast, upForecast);
        bool fullAlternateWave = altAssist && anyWave && changedInput && (directWave || (!directMode && observedGap < alternateGap && alternateRapid >= 1)) &&
            !layer->m_isPlatformer && !buf.train && !buf.waveV46 &&
            !buf.autoReleased && !buf.autoDash;
        if (buf.explain && alternateEvery > 0) {
            if (alternatePredictionEvery > 0) {
                say("alternate ghost: hold {}t / release {}t ({} / {} phase samples)", alternateDownEvery, alternateUpEvery,
                    downForecast.count, upForecast.count);
            }
        }

        if (altAssist && p1Wave && !p2 && !g_p2.active && changedInput && buf.queue.empty() && !pathFollowActive() && spamNow()) {
            std::string strictWhy;
            if (strictSpamBlocks(layer, p1, &strictWhy)) {
                if (buf.explain) say("{}", strictWhy);
                buf.appliedInput = down;
                return false;
            }
        }
        // v1.85.3 WAVE PASS-THROUGH FIRST: a wave edge that already survives the whole look-ahead as you made it (no further input)
        // goes to the game untouched, before Path follow or the alternate assist can move it. In a tight part holding one way for the
        // whole look-ahead always dies, so this never steals the controlled spam's edges; in open parts your clicks stay 100% raw.
        if (anyWave && changedInput && buf.queue.empty() && !g_p2.active && !layer->m_isPlatformer && !buf.train && !buf.waveV46 &&
            !spam2::driving() && !a2Every) {
            SimEnd rawEnd;
            int look = fullWaveHorizon(mini, false);
            int lived = simulateOrbs(layer, p1, p2, dual, 0, down, look, -1, look, &rawEnd);
            if (lived >= look && rawEnd != SimEnd::StopSearch) {
                if (buf.explain) say("wave: your {} survives {}t as made, passed through untouched", down ? "press" : "release", look);
                buf.appliedInput = down;
                return false;
            }
        }
        if (altAssist && (p1Wave || p1->m_isSpider || p1->m_isBird || p1->m_isBall) && !p2 && !g_p2.active && followOnEdge(layer, p1, down)) {
            return true;
        }

        if (directWave && !changedInput && !g_p2.active && !layer->m_isPlatformer && !buf.train && !buf.waveV46) {
            if (buf.queue.empty()) {
                buf.appliedInput = down;
                return false;
            }
            queueInput(std::max(0, buf.queue.back().ticksLeft), down);
            return true;
        }
        // v1.68.3: with Alternate Assist 2.0 on, EVERY wave edge is judged by its corridor planner (no ghost runs); the ghost judge / buffer below only runs where the model gives up
        if ((directWave || a2Every) && changedInput && !g_p2.active && !layer->m_isPlatformer && !buf.train &&

            !buf.waveV46 && !buf.autoReleased) {
            bool queued = !buf.queue.empty();
            std::vector<int> pending;
            for (auto const& waiting : buf.queue) pending.push_back(waiting.ticksLeft);
            int queueEnd = queued ? buf.queue.back().ticksLeft : -1;

            int usual = queued ? ((buf.lowLatency && down) ? queueEnd + 1 : std::max(buf.shift, queueEnd + 1)) : 0;
            double judgeBudget = std::clamp(buf.budgetMs * 0.8, 1.0, 6.0);
            WaveVerdict verdict;
            // ALTERNATE ASSIST 2.0 first (the corridor planner, no ghost runs); the ghost judge only where the model is not trusted
            bool fast = spam2::judgeEdge(layer, p1, p2, dual, down, pending, usual, observedGap, verdict);
            if (fast || directWave) {
            // a 2.0 decision skips the drift check's ghost run inside the click (decided() leaves it out while simAborted is set)
            struct SkipDrift {
                bool on, was;
                SkipDrift(bool o) : on(o), was(buf.simAborted) { if (on) buf.simAborted = true; }
                ~SkipDrift() { if (on) buf.simAborted = was; }
            } skipDrift(fast);
            if (!fast) {
                verdict = judgeWaveEdge(layer, p1, p2, dual, down, pending, usual, judgeBudget, false, observedGap);
            }
            char const* edgeName = down ? "press" : "release";
            if (!verdict.changed) {
                if (buf.explain) {
                    say("pass {}{}: {} ({} runs{})", edgeName, queued ? " (queued)" : "", verdict.why, verdict.runs, verdict.timedOut ? ", out of time" : "");
                }
                if (!verdict.portal && !verdict.planned && verdict.lifeNow < verdict.look && verdict.lifeNow <= st(studio.altImminent)) {
                    noteAlternateResult(AlternateResult::NoGain);
                }
                if (!queued) {
                    decided(layer, p1, p2, dual, 0, down, verdict.look, -1);
                    buf.appliedInput = down;
                    return false;
                }
                queueInput(std::max(0, usual - early), down);
                return true;
            }
            say("SAVED {}{} +{}t ({:g}f)  {} ({} runs{})", edgeName, queued ? " (queued)" : "", verdict.fire, verdict.fire * TICK, verdict.why,
                verdict.runs, verdict.timedOut ? ", out of time" : "");
            noteAlternateResult(AlternateResult::Adjusted, verdict.fire);
            noteSave(layer, verdict.fire);
            if (!queued) {
                decided(layer, p1, p2, dual, verdict.fire, down, verdict.look, -1);
            }
            buf.shift = verdict.fire;
            queueInput(std::max(0, verdict.fire - early), down);
            return true;
            }
        }

        if (studio.spamControl && !directWave && altAssist && p1Wave && !p2 && changedInput && buf.isPlayer1 && !g_p2.active && !buf.train && !buf.waveV46 &&
            !buf.autoReleased && observedGap < alternateGap) {
            if (!buf.queue.empty()) {
                if (buf.queue.size() == 1 && buf.queue.front().down != down && tickCount <= buf.spamHeldUntil) {
                    buf.queue.clear();
                    buf.spamHeldUntil = -1000000;
                    buf.shift = 0;
                    if (buf.explain) say("spam control: the waiting {} and this {} cancel", down ? "release" : "press", down ? "press" : "release");
                    return true;
                }
            }
            else if (down != buf.appliedInput) {

                float speedF = std::max(1.f, std::abs(p1->m_playerSpeed) / 0.9f);
                int limit = std::max(2, static_cast<int>(std::lround(st(studio.spamHold) / speedF)));
                int look = std::min(fullWaveHorizon(mini, true), st(std::max(40, studio.altWaveLook * 4)));
                std::vector<int> routeEdges;
                int wait;
                {
                    AlternatePredictionScope noRhythm(-1, -1, -1, AlternatePhaseForecast{}, AlternatePhaseForecast{});
                    wait = routeEdgeDelay(layer, p1, nullptr, false, down, look, limit, &routeEdges, true);
                }
                if (wait == 0) {
                    if (buf.explain) say("spam control: {} goes through (a route stays open)", down ? "press" : "release");
                    buf.appliedInput = down;
                    return false;
                }
                if (wait > 0) {
                    say("spam control: {} +{}t, on the route ({} flips planned after it)", down ? "press" : "release", wait, routeEdges.size());
                    noteAlternateResult(AlternateResult::Adjusted, wait);
                    buf.shift = 0;
                    buf.spamHeldUntil = tickCount + wait + 1;
                    queueInput(std::max(0, wait - early), down);
                    return true;
                }
                if (buf.explain) say("spam control: no wait up to +{}t keeps a route open, the alternate assist decides", limit);
            }
        }
        // DUAL WITH A GROUND ICON (v1.45.0): in Silent Clubstep's cube + ball, the clicks come fast because two icons need them,
        // not because you spam the ball. The ball / swing spam rule passed every one of those clicks untouched, so the cube was
        // never buffered. With a cube, robot or spider in the dual, that rule is off (wave and ship spam are unchanged).
        bool groundIconInDual = p2 && (!(isFlying(p1) || p1->m_isBall) || !(isFlying(p2) || p2->m_isBall));
        if (!altAssist &&
            (anyWave || anyShip || (((anyBall && buf.ballSmart) || (anySwing && buf.swingSmart)) && !groundIconInDual)) &&
            buf.rapid >= buf.spamStreak) {
            if (buf.explain) {
                say("pass {}: spam ({} fast inputs in a row, gap < {}t)", down ? "press" : "release", buf.rapid, spamGap);
            }

            if (buf.showPath && buf.pathNode) {
                buf.pathNode->clear();
                neonDisc(buf.pathNode, p1->getPosition(), 3.6f, neonPremul({ 0.6f, 0.6f, 0.65f, 0.9f }), 12);
            }

            if (!buf.queue.empty()) {
                for (size_t i = 0; i < buf.queue.size(); ++i) {
                    buf.queue[i].ticksLeft = static_cast<int>(i);
                }
                if (buf.queue.back().down != down) {
                    queueInput(static_cast<int>(buf.queue.size()), down);
                }
                buf.shift = 0;
                return true;
            }
            buf.appliedInput = down;
            return false;
        }

        if (!buf.queue.empty() && anyWave && buf.waveV46) {
            auto first = buf.queue.front();
            buf.queue.erase(buf.queue.begin() + 1, buf.queue.end());
            if (down != first.down) {
                queueInput(first.ticksLeft + 1, down);
            }
            return true;
        }

        if (!buf.queue.empty()) {
            int after = buf.queue.back().ticksLeft;

            queueInput(buf.lowLatency && down ? after : std::max(buf.shift - early, after), down);
            return true;
        }

        if (!p1Wave) {
            bool robot = p1->m_isRobot;
            bool wave2 = false;
            if (p2 && !robot) {
                wave2 = p2->m_isDart;
                if (!wave2) {
                    robot = p2->m_isRobot;
                }
            }

            bool dashing = p1->m_isDashing || (p2 && p2->m_isDashing);
            if (!wave2 && !down && !robot && !dashing && !anyShip) {
                if (buf.releaseShift > 0) {

                    buf.shift = buf.releaseShift;
                    buf.releaseShift = 0;
                    queueInput(buf.shift, false);
                    return true;
                }
                buf.appliedInput = false;
                return false;
            }
        }

        bool anyFlyer = isFlying(p1) || (p2 && isFlying(p2));
        int horizon = scaledHorizon(st(anyFlyer ? (anySwing ? studio.swingLook : 48) : std::clamp(buf.groundHorizon, 48, 240)), 36);
        if (anyWave) {
            if (fullAlternateWave) {

                horizon = st(studio.altWaveLook);
            }
            else {
                horizon = fullWaveHorizon(mini);
            }
        }

        bool straightFly = false;
        int gapHold = -1;
        int gapIdle = -1;
        if (fullAlternateWave && studio.sfOn && !clickOverTime() && (!buf.light || clickMs() < buf.budgetMs * 0.3)) {
            int holdLife = 0;
            int idleLife = 0;
            straightFly = probeGap(layer, p1, p2, dual, holdLife, idleLife);
            if (straightFly) {
                gapHold = holdLife;
                gapIdle = idleLife;
            }
        }
        if (studio.perfGuardOn) {
            float guard = perfGuardScale();
            if (guard < 1.f) {
                horizon = std::max(st(8), static_cast<int>(static_cast<float>(horizon) * guard));
            }
        }
        // CUBE SPAM METHOD. A cube you click fast (about 8-10 clicks per second) cannot be judged over the normal look-ahead: the ghost
        // jumps once and then does nothing, so it always dies at the next spike that YOUR next click would have cleared, and no timing
        // "survives" (that was the "no save" / "dies in Nt" of fast cube spam). Here the look-ahead is cut to the gap between your own
        // clicks (plus a little), and the wait is kept well under that gap so the rhythm of the spam is not pushed out of shape.
        int cubeSpamGap = -1;
        int cubeSpamFullHorizon = horizon;
        {
            bool cubeNow = !anyFlyer && !anyBall && !anyWave && !anyShip && !anyUfo && !anySwing && !p1->m_isRobot && !p1->m_isSpider &&
                !(p2 && (p2->m_isRobot || p2->m_isSpider));
            if (buf.cubeSpam && down && changedInput && cubeNow && !fullAlternateWave && !buf.train) {
                int gap = yourPressGap();
                int slowest = std::max(1, st(240) / std::clamp(buf.cubeSpamCps, 3, 30));
                if (gap > 0 && gap <= slowest) {
                    cubeSpamGap = gap;
                    horizon = std::min(horizon, std::max(st(16), gap + st(buf.cubeSpamMargin)));
                }
            }
        }
        // A spot where an earlier save promised you would live and you died anyway: the ghost was wrong here. The save found is
        // checked with a small sideways shift and the middle of its safe window is picked instead of the earliest timing. This can
        // only move a save to another timing that survives just as long; it never turns a save into no save (the look-ahead is NOT
        // made longer: a longer one makes fewer timings survive it).
        bool doubts = !fullAlternateWave && memoryDoubts(sliceOf(p1));
        if (doubts && buf.explain) {
            say("memory: the ghost was wrong here before, extra care (safety check, centred timing)");
        }
        int maxDelay = st(combinedTicks(p1, p2));
        if (buf.explain && studio.perMode && down) {
            int rolledMode = studioModeFor(p1, p2);
            if (studio.modeRand[rolledMode]) {
                say("random window: {}t (from {} to {}, {})", studio.modeRolled[rolledMode], studio.modeMin[rolledMode],
                    studio.modeTicks[rolledMode], STUDIO_MODES[rolledMode].name);
            }
        }
        if (altAssist && anyWave && changedInput && observedGap < alternateGap && alternateRapid < 1 && !directMode) {

            maxDelay = 0;
        }
        else if (fullAlternateWave) {

            int phaseRoom = directWave ? st(studio.altMaxTicks) : std::max(1, std::min(alternateDownEvery, alternateUpEvery) - 1);
            maxDelay = std::min(st(studio.altMaxTicks), phaseRoom);
            if (directWave) {

                float speedF = std::max(1.f, std::abs(p1->m_playerSpeed) / 0.9f);
                maxDelay = std::max(1, static_cast<int>(std::lround(maxDelay / speedF)));
            }
        }
        else if (altAssist && alternateRapid >= buf.spamStreak) {

            int phaseRoom = std::max(1, std::min(buf.altDownEvery, buf.altUpEvery) - 1);
            if (anyUfo) phaseRoom = std::max(phaseRoom, st(3));
            maxDelay = std::min({ maxDelay, st(studio.altMaxTicks), phaseRoom });
        }
        else if (down && !altAssist && anyUfo && buf.ufoSmart && !anyWave && !anyShip && buf.rapid >= buf.spamStreak) {
            // UFO machine gun: every flap is still checked against the spikes, but only 1-2 frames of shift so the rhythm survives
            maxDelay = std::min(maxDelay, st(8));
        }
        else if (!down && !fullAlternateWave) {
            // Release ticks: how long one of YOUR releases may be held back (wave / robot / dash). 0 = the mode's own delay.
            bool robotNow = p1->m_isRobot || (p2 && p2->m_isRobot);
            bool dashNow = p1->m_isDashing || (p2 && p2->m_isDashing);
            int window = anyWave ? studio.relRolled[0] : robotNow ? studio.relRolled[1] : dashNow ? studio.relRolled[2] : 0;
            if (window > 0) {
                maxDelay = st(window);
                if (buf.explain) {
                    int row = anyWave ? 0 : robotNow ? 1 : 2;
                    if (studio.relRand[row]) say("random release window: {}t (from {} to {})", window, studio.relMin[row], studio.releaseTicks[row]);
                }
            }
        }
        if (buf.lowLatency) {
            maxDelay = std::min(maxDelay, st(4));
        }
        if (studio.adaptiveOn && maxDelay > 0 && !fullAlternateWave && !buf.lowLatency) {
            maxDelay += st(adaptiveBonusAt(layer->getCurrentPercent()));
        }
        if (studio.frontierOn && maxDelay > 0 && !fullAlternateWave && !buf.lowLatency && frontierBest >= 5.f &&
            layer->getCurrentPercent() >= frontierBest - 3.f) {
            maxDelay += st(studio.frontierTicks);
        }
        if (cubeSpamGap > 0 && maxDelay > 0) {
            int cap = std::min(st(buf.cubeSpamMaxDelay), std::max(st(4), cubeSpamGap * 2 / 5));
            if (buf.explain) {
                say("cube spam: {:.1f} cps (a click every {}t): look-ahead {}t instead of {}t, wait up to +{}t instead of +{}t",
                    static_cast<double>(std::max(1, st(240))) / cubeSpamGap, cubeSpamGap, horizon, cubeSpamFullHorizon, std::min(cap, maxDelay), maxDelay);
            }
            maxDelay = std::min(maxDelay, cap);
        }
        if (!fullAlternateWave && cubeSpamGap <= 0 && maxDelay > 0) {
            int kindCap = clickCapTicks();
            if (kindCap > 0 && kindCap < maxDelay) {
                if (buf.explain) say("click kind: a {} is moved at most +{}t (instead of +{}t)", clickName(clickNow), kindCap, maxDelay);
                maxDelay = kindCap;
            }
        }
        // LEDGE JUMPS (v1.45.0, the Slaughterhouse 31 % jump): on a platform under a ceiling spike the only jump that works is in the
        // last tick or two before the edge. A click made early there needs to be held up to the edge, often longer than the buffer
        // window, so it was never saved. The ledge probe (engine_clicks.cpp) knows how many ticks are left on the platform: the
        // window grows to reach the edge (up to 12 frames) and the search looks at the edge first (see LEDGE FIRST below).
        bool ledgeHold = false;
        if (down && clickLedgeTicks > 0 && !fullAlternateWave && maxDelay > 0 && clickLedgeHoldOn() && cubeSpamGap <= 0) {
            int reach = std::min(clickLedgeTicks, st(48));
            if (reach > maxDelay) {
                if (buf.explain) say("ledge: {}t left on this platform, the window grows from +{}t to +{}t", clickLedgeTicks, maxDelay, reach);
                maxDelay = reach;
            }
            ledgeHold = true;
        }
        if (maxDelay > st(32) && !buf.perfMode && !buf.lowLatency && !buf.light) {
            buf.budgetMs = std::min(buf.budgetMs * 1.5, 16.0);
        }
        if (maxDelay <= 0) {
            if (buf.explain) {
                say("pass {}: max delay is 0 for this mode", down ? "press" : "release");
            }
            if (fullAlternateWave) {
                buf.altWaveDelay = 0;
            }
            buf.appliedInput = down;
            return false;
        }

        bool anyRobot = p1->m_isRobot || (p2 && p2->m_isRobot);
        int releaseAfter = -1;
        if (down && !anyWave && !anyShip) {
            releaseAfter = anyRobot ? robotHold.pick(-1, 50) : holdEstimate();
            if (!anyRobot) {
                int kindHold = clickHoldFor(releaseAfter);
                if (kindHold != releaseAfter && buf.explain) say("click kind: the ghost holds {}t after this {} (instead of {}t)", kindHold, clickName(clickNow), releaseAfter);
                releaseAfter = kindHold;
            }
        }
        if (alternateEvery > 0 && down && !anyWave && !anyShip && !anyRobot && (anyUfo || anyBall || anySwing)) {
            releaseAfter = alternateEvery;
        }

        bool grounded = p1->m_isOnGround && (!p2 || p2->m_isOnGround);
        if (buf.explain && down && grounded && !buf.orbAlignGround && !anyWave && !anyShip && buf.orbAlign && buf.smart) {

            SimEnd probeEnd;
            buf.skipPress = true;
            buf.orbClick = false;
            int window = st(std::clamp(buf.orbWindow, 1, 120));
            simulate(layer, p1, p2, dual, 0, true, window + 2, -1, window + 2, &probeEnd);
            buf.skipPress = false;
            buf.orbClick = buf.assumeOrbs;
            if (buf.firstOrbTick >= 0 && buf.firstOrbTick <= window) {
                say("orb: you'd touch an orb at t{}, but this press is from the ground ('also from the ground' is off)",
                    buf.firstOrbTick);
            }
        }
        // A DOUBLE CLICK (a press within 14 ticks of your previous press) is never held for an orb: the second click of a double
        // click is yours, it is not the orb click the alignment goes looking for
        int lastPressGap = down && changedInput ? yourLastPressGap() : -1;
        bool quickDouble = lastPressGap > 0 && lastPressGap <= st(14);
        // ORB SPAM (2.0): inside a chain of orbs a quick double click IS the orb spam: it may be aligned
        if (quickDouble && buf.orbAlign && spam2::orbSpamAllowed(layer, p1, p2, maxDelay)) quickDouble = false;
        if (quickDouble && buf.explain && buf.orbAlign) {
            say("orb: double click ({}t after your last press), not held for an orb", lastPressGap);
        }
        // ORB ALTERNATE ASSIST 2.0: no orb within reach = no ghost probe for this press (it ran on every airborne press); with an orb in reach it also works in wave and ship; the last orb of a chain looks further past it (post-orb direction)
        int orbReach = std::max(maxDelay, st(std::clamp(buf.orbWindow, 1, 120)));
        bool orbModeOk = (!anyWave && !anyShip) || spam2::orbAllModes(layer, p1, p2, orbReach);
        if (down && orbModeOk && buf.orbAlign && buf.smart && !quickDouble && (!grounded || buf.orbAlignGround) && spam2::orbInReach(layer, p1, p2, orbReach)) {
            int orbLanded = 0;
            int orbHorizon = horizon + spam2::orbExtraLook(layer, p1);
            int k = memorySaysSkip(sliceOf(p1)) ? 0 : alignOrb(layer, p1, p2, dual, orbHorizon, releaseAfter, memoryDelay(sliceOf(p1)), maxDelay, &orbLanded);
            if (buf.simAborted) k = 0;
            if (k > 0 && trainInstead(layer, k, down, "orb")) {
                decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
                buf.appliedInput = down;
                return false;
            }
            if (k > 0) {
                say("ORB {} +{}t ({:g}f) -> {}t", buf.orbWasTiming ? "timing" : "press", k, k * TICK, orbLanded);
                noteSave(layer, k);
                clickSaved(k, -1, false);
                decided(layer, p1, p2, dual, k, down, horizon, releaseAfter);
                buf.shift = k;
                queueInput(k - early, down);
                return true;
            }
        }

        buf.sawMover = false;
        buf.trackMovers = buf.avoidMovers || buf.predictMovers;
        SimEnd end;
        bool cubeStyleWave = anyWave && !buf.waveV46;
        bool robotPress = down && anyRobot && !anyWave && buf.robotSmart;
        bool anySpider = p1->m_isSpider || (p2 && p2->m_isSpider);
        bool spiderPress = down && anySpider && !anyWave && !robotPress && buf.spiderSmart;
        bool ufoPress = down && anyUfo && !anyWave && !anyShip && buf.ufoSmart;

        bool swingPress = down && anySwing && !anyWave && !anyShip && !ufoPress && buf.swingSmart;
        ufoPress = ufoPress || swingPress;
        bool shipInput = anyShip && !anyWave;
        buf.captureKiller = true;
        buf.baseTouchedDown = false;
        buf.killerSeen = false;
        buf.baseEscape = -1;
        int base = cubeStyleWave ? waveScore(layer, p1, p2, dual, 0, down, horizon, horizon, &end)
                 : robotPress    ? robotScore(layer, p1, p2, dual, 0, horizon, horizon, &end)
                 : spiderPress   ? spiderScore(layer, p1, p2, dual, 0, horizon, releaseAfter, horizon, &end)
                 : ufoPress      ? ufoScore(layer, p1, p2, dual, 0, horizon, releaseAfter, horizon, &end)
                 : shipInput     ? shipScore(layer, p1, p2, dual, 0, down, horizon, horizon, &end)
                                 : simulateOrbs(layer, p1, p2, dual, 0, down, horizon, releaseAfter, horizon, &end);
        buf.captureKiller = false;
        buf.trackMovers = false;
        if (buf.ghostHitPortal && changedInput) clickPortal();

        if (buf.simAborted) {
            if (buf.explain) {
                say("pass {}: the click budget ran out while predicting ({:.1f} ms of {:.1f}), the input stays yours", down ? "press" : "release", clickMs(), buf.budgetMs);
            }
            buf.altWaveDelay = 0;
            buf.appliedInput = down;
            return false;
        }

        if (altAssist && buf.ghostHitPortal) {
            if (buf.explain) {
                say("pass {}: alternate assist leaves the input untouched at an unsimulated portal", down ? "press" : "release");
            }
            if (fullAlternateWave) {
                noteAlternateResult(AlternateResult::PortalPass);
            }
            buf.altWaveDelay = 0;
            buf.appliedInput = down;
            return false;
        }

        int minGainTicks = st(studio.altWaveMinGain);
        if (directWave) minGainTicks = std::max(minGainTicks, st(3));
        int alternateWaveTarget = fullAlternateWave
            ? std::min(horizon, base + minGainTicks)
            : horizon;

        int waveMargin = studio.altMargin;
        float unitX = (311.58f / 240.f) * (std::abs(p1->m_playerSpeed) / 0.9f);
        float biasShift = static_cast<float>(studio.clickBias) * unitX;
        auto alternateWaveHasMargin = [&](int delay) {
            if (waveMargin == 0 && studio.clickBias == 0) {
                return true;
            }
            float shift = 0.5f * waveMargin * unitX;
            float offsets[2] = { biasShift + shift, biasShift - shift };
            int offsetCount = waveMargin == 0 ? 1 : 2;
            for (int i = 0; i < offsetCount; ++i) {
                if (clickOverTime()) {
                    buf.ghostShiftX = 0.f;
                    return false;
                }
                buf.ghostShiftX = offsets[i];
                SimEnd marginEnd;
                int marginRoute = cubeStyleWave
                    ? waveScore(layer, p1, p2, dual, delay, down, horizon, horizon, &marginEnd)
                    : simulateOrbs(layer, p1, p2, dual, delay, down, horizon, releaseAfter, horizon, &marginEnd);
                buf.ghostShiftX = 0.f;
                if (marginRoute < alternateWaveTarget || marginEnd == SimEnd::StopSearch) {
                    return false;
                }
            }

            if (studio.altJitter && waveMargin > 0 && cubeStyleWave && buf.altPredictionDownEvery > 0 && buf.altPredictionUpEvery > 0) {
                for (int jitter : { -st(1), st(1) }) {
                    if (clickOverTime()) {
                        buf.altNextEdgeShift = 0;
                        return false;
                    }
                    buf.altNextEdgeShift = jitter;
                    SimEnd jitterEnd;
                    int jitterRoute = waveScore(layer, p1, p2, dual, delay, down, horizon, horizon, &jitterEnd);
                    buf.altNextEdgeShift = 0;
                    if (jitterRoute < alternateWaveTarget || jitterEnd == SimEnd::StopSearch) {
                        return false;
                    }
                }
            }
            return true;
        };

        // The shortest life this timing has under every margin variant (a little earlier / later on the track, the next edge of the
        // rhythm one tick off), and the plain life as it is. -1 = ran out of time. This is what the margin check compares, as a number
        // instead of a yes / no, so a timing can be ranked against YOUR OWN click under the same variants.
        auto alternateWaveWorst = [&](int delay, int* nominalOut) {
            int worst = horizon;
            auto run = [&](float shiftX, int edgeShift) {
                if (clickOverTime()) return false;
                buf.ghostShiftX = shiftX;
                buf.altNextEdgeShift = edgeShift;
                SimEnd e;
                int life = cubeStyleWave
                    ? waveScore(layer, p1, p2, dual, delay, down, horizon, horizon, &e)
                    : simulateOrbs(layer, p1, p2, dual, delay, down, horizon, releaseAfter, horizon, &e);
                buf.ghostShiftX = 0.f;
                buf.altNextEdgeShift = 0;
                if (e == SimEnd::StopSearch) return false;
                worst = std::min(worst, life);
                if (nominalOut && shiftX == 0.f && edgeShift == 0) *nominalOut = life;
                return true;
            };
            if (!run(0.f, 0)) return -1;
            float shift = 0.5f * waveMargin * unitX;
            if (waveMargin > 0 || studio.clickBias != 0) {
                for (float offset : { biasShift + shift, biasShift - shift }) {
                    if (!run(offset, 0)) return -1;
                }
            }
            if (studio.altJitter && waveMargin > 0 && cubeStyleWave && buf.altPredictionDownEvery > 0 && buf.altPredictionUpEvery > 0) {
                for (int jitter : { -st(1), st(1) }) {
                    if (!run(0.f, jitter)) return -1;
                }
            }
            return worst;
        };

        if (buf.killerSeen && (base <= st(3) || (buf.deathLog && base < horizon))) {
            auto real = p1->getObjectRect();
            auto const& g = buf.ghostDeathRect;
            if (buf.killerType >= 0) {
                auto const& k = buf.killerRect;
                say("ghost killed at t{} by obj {} (type {}{}{}) at dx {:.1f} dy {:.1f} size {:.1f}x{:.1f}", buf.killerTick, buf.killerId,
                    buf.killerType, buf.killerNoTouch ? ", no-touch" : "", buf.killerDisabled ? ", disabled" : "",
                    k.getMidX() - real.getMidX(), k.getMidY() - real.getMidY(), k.size.width, k.size.height);
            }
            else {
                say("ghost killed at t{} by no object (crushed / out of bounds / slope)", buf.killerTick);
                // data for the next look at this: does the real player touch a slope, and does the ghost think it does?
                auto* ghost = buf.ghost1;
                say("  ghost state at death: {}", buf.killerNote);
                say("  slopes: you onSlope {} touching {} current {} | ghost onSlope {} touching {} current {} | you at y {:.1f} x {:.1f}",
                    p1->m_isOnSlope, p1->m_isCollidingWithSlope, p1->m_currentSlope != nullptr,
                    ghost ? ghost->m_isOnSlope : false, ghost ? ghost->m_isCollidingWithSlope : false, ghost && ghost->m_currentSlope != nullptr,
                    p1->getPositionY(), p1->getPositionX());
            }
            say("  hitbox ghost {:.1f}x{:.1f} vs you {:.1f}x{:.1f}, ghost moved dx {:.1f} dy {:.1f}{}", g.size.width, g.size.height,
                real.size.width, real.size.height, g.getMidX() - real.getMidX(), g.getMidY() - real.getMidY(),
                buf.predictMovers ? " (moving objects predicted)" : "");

            auto desc = [](PlayerObject* p) {
                if (!p) {
                    return std::string("none");
                }
                char const* mode = p->m_isDart ? "wave" : p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball"
                    : p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
                return fmt::format("{}{}{}", mode, p->m_controlsDisabled ? " controls-off" : "", p->isVisible() ? "" : " hidden");
            };
            say("  players: P1 {} | P2 {} | dual {} | predicted {}", desc(layer->m_player1), desc(layer->m_player2),
                layer->m_gameState.m_isDualMode, p1 == layer->m_player1 ? "P1" : "P2");
        }

        std::string tickTag = midTick > 0.f ? fmt::format(" @{:.2f}", midTick) : std::string();

        int smoothWant = -1;
        if (fullAlternateWave && studio.altSmooth && maxDelay > 0 && buf.lastAppliedEdgeTick > -1000000) {
            int endingPhase = down ? alternateUpEvery : alternateDownEvery;
            int sinceApplied = tickCount - buf.lastAppliedEdgeTick;
            if (endingPhase > 0 && sinceApplied < endingPhase * 4) {
                smoothWant = studio.altSmoothPct <= 0 ? -1
                    : std::clamp(static_cast<int>(std::lround((endingPhase - sinceApplied) * studio.altSmoothPct / 100.0)), 0, maxDelay);
            }
        }

        if (down && !anyWave && !anyShip && !buf.train && !(altAssist && anyUfo) && maxDelay > 0) {
            std::string why;
            int hold = anyRobot ? robotHold.pick(st(20), 50) : (releaseAfter > 0 ? releaseAfter : st(6));
            int routeDelay = routeGuidedPress(layer, p1, p2, dual, maxDelay, hold, &why);
            if (buf.simAborted) routeDelay = -1;
            if (routeDelay == 0) {
                if (buf.explain) say("pass press{}: {}", tickTag, why);
                decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
                buf.appliedInput = down;
                return false;
            }
            if (routeDelay > 0) {
                noteSave(layer, routeDelay);
                clickSaved(routeDelay, -1, false);
                say("SAVED press{} +{}t ({:g}f)  route: {}", tickTag, routeDelay, routeDelay * TICK, why);
                decided(layer, p1, p2, dual, routeDelay, down, horizon, releaseAfter);
                buf.shift = routeDelay;
                queueInput(routeDelay - early, down);
                return true;
            }
        }

        float roomNow = 1000.f;
        float halfW = 0.f, halfH = 0.f;
        if (anyWave && base >= horizon) {
            ensureHazards(layer);
            auto box = p1->getObjectRect();
            halfW = box.size.width * 0.5f;
            halfH = box.size.height * 0.5f;
            roomNow = pointClearance(p1->getPosition(), halfW, halfH);
        }
        auto keepsRoom = [&](int delay, char const* what) {
            if (!anyWave || delay <= 0 || roomNow >= 1000.f) return true;
            auto path = recordRun(layer, p1, p2, dual, delay, down, 1, -1);
            if (path.size() < static_cast<size_t>(delay)) return true;
            float room = pointClearance(path[static_cast<size_t>(delay - 1)], halfW, halfH);
            bool ok = room >= std::min(10.f, roomNow - 0.5f);
            if (!ok && buf.explain) {
                say("{}: +{}t would turn {:.0f} units from a wall (your timing: {:.0f}), not used", what, delay, room, roomNow);
            }
            return ok;
        };
        int passAt = horizon;
        if (directWave && studio.altImminent < studio.altWaveLook) {
            passAt = std::min(horizon, st(studio.altImminent));
        }
        if (base >= passAt) {

            if (straightFly && gapHold >= 0 && gapIdle >= 0 && maxDelay > 0) {
                int height = (gapIdle - gapHold) / 2;
                int follow = down ? alternateDownEvery : alternateUpEvery;
                if (follow <= 0) follow = st(8);
                int ideal = follow / 2;

                ideal = std::min(ideal, std::max(1, (gapHold + gapIdle) / 2 - st(2)));
                int extend = down ? height + ideal : ideal - height;
                extend = static_cast<int>(std::lround(static_cast<double>(extend) * studio.sfStrength / 100.0));
                if (extend >= std::max(1, st(studio.sfDead))) {

                    int centerTries = 0;
                    for (int centerDelay = std::min(extend, maxDelay); centerDelay >= 1; centerDelay -= (buf.light ? 2 : 1)) {
                        if (clickOverTime() || (buf.light && ++centerTries > 4)) break;
                        SimEnd centerEnd;
                        int centerRoute = cubeStyleWave
                            ? waveScore(layer, p1, p2, dual, centerDelay, down, horizon, horizon, &centerEnd)
                            : simulateOrbs(layer, p1, p2, dual, centerDelay, down, horizon, releaseAfter, horizon, &centerEnd);
                        if (centerRoute >= horizon && centerEnd != SimEnd::StopSearch && alternateWaveHasMargin(centerDelay)) {

                            say("gap centering: {} +{}t (wanted +{}t, {}t {} the middle)", down ? "press" : "release", centerDelay, extend,
                                std::abs(height), height >= 0 ? "above" : "below");
                            noteAlternateResult(AlternateResult::Adjusted, centerDelay);
                            buf.altWaveDelay = 0;
                            decided(layer, p1, p2, dual, centerDelay, down, horizon, releaseAfter);
                            buf.shift = centerDelay;
                            queueInput(centerDelay - early, down);
                            return true;
                        }
                    }
                }
            }

            if (smoothWant >= 1) {
                int smoothTries = 0;
                for (int smoothDelay = smoothWant; smoothDelay >= 1; smoothDelay -= (buf.light ? 2 : 1)) {
                    if (clickOverTime() || (buf.light && ++smoothTries > 4)) break;
                    SimEnd smoothEnd;
                    int smoothRoute = cubeStyleWave
                        ? waveScore(layer, p1, p2, dual, smoothDelay, down, horizon, horizon, &smoothEnd)
                        : simulateOrbs(layer, p1, p2, dual, smoothDelay, down, horizon, releaseAfter, horizon, &smoothEnd);
                    if (smoothRoute >= horizon && smoothEnd != SimEnd::StopSearch && alternateWaveHasMargin(smoothDelay) && keepsRoom(smoothDelay, "even zigzag")) {
                        say("alternate wave: even zigzag, {} +{}t ({}t since the last edge, a {}t phase)", down ? "press" : "release",
                            smoothDelay, tickCount - buf.lastAppliedEdgeTick, down ? alternateUpEvery : alternateDownEvery);
                        noteAlternateResult(AlternateResult::Adjusted, smoothDelay);
                        buf.altWaveDelay = 0;
                        decided(layer, p1, p2, dual, smoothDelay, down, horizon, releaseAfter);
                        buf.shift = smoothDelay;
                        queueInput(smoothDelay - early, down);
                        return true;
                    }
                }
            }

            if (fullAlternateWave && !directWave && smoothWant < 0 && buf.altWaveDelay > 0 && buf.altWaveDelay <= maxDelay) {
                SimEnd steadyEnd;
                int steadyRoute = cubeStyleWave
                    ? waveScore(layer, p1, p2, dual, buf.altWaveDelay, down, horizon, horizon, &steadyEnd)
                    : simulateOrbs(layer, p1, p2, dual, buf.altWaveDelay, down, horizon, releaseAfter, horizon, &steadyEnd);
                if (steadyRoute >= horizon && steadyEnd != SimEnd::StopSearch && alternateWaveHasMargin(buf.altWaveDelay) && keepsRoom(buf.altWaveDelay, "carried offset")) {
                    int steadyDelay = buf.altWaveDelay;
                    say("alternate wave: kept the {}t phase offset", steadyDelay);
                    decided(layer, p1, p2, dual, steadyDelay, down, horizon, releaseAfter);
                    buf.shift = steadyDelay;
                    queueInput(steadyDelay - early, down);
                    return true;
                }
            }
            buf.altWaveDelay = 0;

            bool reactMode = cubeStyleWave || shipInput || ufoPress || spiderPress;
            if (buf.moreTime && buf.learn && reactMode && buf.baseEscape >= 0 && spotAround(sliceOf(p1)).deaths >= 2) {
                int crash0 = buf.baseCrash;
                int bestK = 0;
                int bestCrash = crash0;
                int hold = (cubeStyleWave || shipInput) ? -1 : releaseAfter;

                int moreMax = (cubeStyleWave || shipInput) ? std::min(maxDelay, st(4)) : maxDelay;
                for (int k = 1; k <= moreMax; ++k) {
                    SimEnd e;
                    if (clickOverTime()) {
                        break;
                    }
                    int ret = simulateOrbs(layer, p1, p2, dual, k, down, horizon, hold, horizon, &e);
                    if (e == SimEnd::StopSearch) {
                        break;
                    }
                    if (ret >= horizon) {
                        bestK = k;
                        bestCrash = -1;
                        break;
                    }
                    int crashAt = k + ret;
                    if (crashAt >= crash0 + st(8) && crashAt > bestCrash) {
                        bestK = k;
                        bestCrash = crashAt;
                    }
                }
                if (bestK > 0 && !buf.train) {
                    noteSave(layer, bestK);
                    say("MORE TIME {}{} +{}t: crash t{} -> {} (died here {}x)", down ? "press" : "release", tickTag, bestK, crash0,
                        bestCrash < 0 ? std::string("none") : fmt::format("t{}", bestCrash), spotAround(sliceOf(p1)).deaths);
                    decided(layer, p1, p2, dual, bestK, down, horizon, releaseAfter);
                    buf.shift = bestK;
                    queueInput(bestK - early, down);
                    return true;
                }
            }
            if (buf.explain) {
                if (buf.baseEscape >= 0) {
                    say("pass {}{}: safe only if you react by t{} (else crash at t{})", down ? "press" : "release", tickTag,
                        buf.baseEscape, buf.baseCrash);
                }
                else {
                    say("pass {}{}: safe now (survives the {}t look-ahead)", down ? "press" : "release", tickTag, horizon);
                }
            }
            if (down && changedInput) clickPassed();
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            buf.appliedInput = down;
            return false;
        }

        bool groundPress = down && !anyFlyer && !anyRobot && !anySpider && !anyWave;

        bool longRange = studio.longBypass && groundPress && maxDelay >= st(48);
        longDelayBypass = longRange;
        if (longRange && !buf.perfMode && tickCount >= watchdogUntil) {
            buf.budgetMs = std::max(buf.budgetMs, std::min(buf.userBudget * 1.25, 10.0));
        }
        // A crash far away (99 of 130 ticks) is almost always the NEXT obstacle, which your next click handles: searching all the
        // delays for it only costs 15 ms per click (the LAG click lines of 1.40.5) and finds nothing. A short, cheap look instead.
        if (groundPress && base >= st(70) && base < horizon && !buf.simAborted) {
            buf.budgetMs = std::min(buf.budgetMs, 5.0);
            maxDelay = std::min(maxDelay, st(24));
        }
        if (!longRange && groundPress && buf.lateCrash > 0 && base >= st(buf.lateCrash) && buf.baseTouchedDown) {
            if (buf.explain) {
                say("pass press: crash only at {}t, after the jump would land (late crash rule)", base);
            }
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            buf.appliedInput = down;
            return false;
        }

        int slice = sliceOf(p1);
        if (memorySaysSkip(slice)) {
            say("memory: saves here failed before, input left alone");
            buf.altWaveDelay = 0;
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            pending.skipped = true;
            buf.appliedInput = down;
            return false;
        }

        int landed = 0;
        int saved = 0;
        bool fromMemory = false;
        crashFixed = false;

        auto scoreAt = [&](int k, int target, SimEnd* e) {
            return cubeStyleWave ? waveScore(layer, p1, p2, dual, k, down, horizon, target, e)
                 : robotPress    ? robotScore(layer, p1, p2, dual, k, horizon, target, e)
                 : spiderPress   ? spiderScore(layer, p1, p2, dual, k, horizon, releaseAfter, target, e)
                 : ufoPress      ? ufoScore(layer, p1, p2, dual, k, horizon, releaseAfter, target, e)
                 : shipInput     ? shipScore(layer, p1, p2, dual, k, down, horizon, target, e)
                                 : simulateOrbs(layer, p1, p2, dual, k, down, horizon, releaseAfter, target, e);
        };

        int needed = fullAlternateWave ? alternateWaveTarget
            : (ufoPress && alternateEvery > 0) ? std::min(horizon, base + st(16))
            : (groundPress || robotPress || ufoPress || (!down && anyRobot)) ? horizon : std::min(horizon, base + st(12));
        int learned = memoryDelay(slice);
        if (learned > 0 && learned <= maxDelay && !(anyWave && buf.waveV46)) {
            int target = needed;
            SimEnd e;
            int ret = scoreAt(learned, target, &e);
            if (ret >= target) {
                saved = learned;
                landed = ret;
                fromMemory = true;
            }
        }
        // LEDGE FIRST: the safe timing of a ledge jump is at the edge, often 1-2 ticks wide; the normal search steps over long windows
        // in bigger strides and can step over it. The last ticks on the platform are tried one by one first.
        if (saved <= 0 && ledgeHold && !buf.simAborted) {
            int edge = std::min(clickLedgeTicks, maxDelay);
            for (int k = edge; k >= std::max(1, edge - st(10)) && !clickOverTime(); --k) {
                SimEnd e;
                int ret = scoreAt(k, needed, &e);
                if (e == SimEnd::StopSearch) break;
                if (ret >= needed) {
                    saved = k;
                    landed = ret;
                    say("ledge: jump at +{}t, {}t before the edge", k, clickLedgeTicks - k);
                    break;
                }
            }
        }
        if (saved <= 0) {
            saved = fullAlternateWave
                ? searchAlternateWave(layer, p1, p2, dual, down, horizon, maxDelay, base, directWave ? 0 : buf.altWaveDelay, &landed, smoothWant)
                : cubeStyleWave ? searchWave(layer, p1, p2, dual, down, horizon, maxDelay, base, &landed,
                        fullAlternateWave, fullAlternateWave ? buf.altWaveDelay : 0)
                  : robotPress    ? searchTwoPass(horizon, maxDelay, base, &landed, [&](int k, int target, SimEnd* e) {
                        return robotScore(layer, p1, p2, dual, k, horizon, target, e);
                    }, true)
                  : spiderPress   ? searchTwoPass(horizon, maxDelay, base, &landed, [&](int k, int target, SimEnd* e) {
                        return spiderScore(layer, p1, p2, dual, k, horizon, releaseAfter, target, e);
                    })
                  : shipInput     ? searchSmallest(horizon, maxDelay, base, &landed, [&](int k, int target, SimEnd* e) {
                        return shipScore(layer, p1, p2, dual, k, down, horizon, target, e);
                    })
                  : ufoPress      ? searchTwoPass(horizon, maxDelay, base, &landed, [&](int k, int target, SimEnd* e) {
                        return ufoScore(layer, p1, p2, dual, k, horizon, releaseAfter, target, e);
                    }, !(alternateEvery > 0))
                                  : searchDelay(layer, p1, p2, dual, down, anyWave, horizon, maxDelay, releaseAfter, base, &landed,
                                        groundPress || fullAlternateWave || (!down && anyRobot), fullAlternateWave ? buf.altWaveDelay : 0);
        }

        if (saved <= 0 && fullAlternateWave && studio.altPlan && cubeStyleWave && maxDelay >= 1 &&
            buf.altPredictionDownEvery > 0 && buf.altPredictionUpEvery > 0 && clickMs() < buf.budgetMs * 0.6) {
            struct PlanShiftReset {
                ~PlanShiftReset() { buf.altNextEdgeShift = 0; }
            } planShiftReset;
            struct PlanCandidate {
                int delay;
                int score;
            };
            std::vector<PlanCandidate> planCandidates;
            for (int firstDelay = 1; firstDelay <= maxDelay; ++firstDelay) {
                if (clickOverTime()) break;
                SimEnd firstEnd;
                int firstScore = waveScore(layer, p1, p2, dual, firstDelay, down, horizon, horizon, &firstEnd);
                if (firstEnd == SimEnd::StopSearch) break;
                planCandidates.push_back({ firstDelay, firstScore });
            }
            std::stable_sort(planCandidates.begin(), planCandidates.end(),
                [](PlanCandidate const& a, PlanCandidate const& b) { return a.score > b.score; });
            if (planCandidates.size() > static_cast<size_t>(studio.altPlanWidth)) {
                planCandidates.resize(static_cast<size_t>(studio.altPlanWidth));
            }
            int planFirst = 0;
            int planSecond = 0;
            for (auto const& candidate : planCandidates) {
                for (int secondDelay = 0; secondDelay <= maxDelay && planFirst == 0; ++secondDelay) {
                    if (clickOverTime()) break;

                    buf.altNextEdgeShift = secondDelay - candidate.delay;
                    SimEnd planEnd;
                    int planScore = waveScore(layer, p1, p2, dual, candidate.delay, down, horizon, horizon, &planEnd);
                    if (planEnd == SimEnd::StopSearch) break;
                    if (planScore >= horizon && alternateWaveHasMargin(candidate.delay)) {
                        planFirst = candidate.delay;
                        planSecond = secondDelay;
                    }
                }
                buf.altNextEdgeShift = 0;
                if (planFirst > 0 || clickOverTime()) break;
            }
            buf.altNextEdgeShift = 0;
            if (planFirst > 0) {
                say("alternate wave plan: {} +{}t now, then the next edge +{}t", down ? "press" : "release", planFirst, planSecond);
                noteAlternateResult(AlternateResult::Adjusted, planFirst);
                buf.altWaveDelay = 0;
                decided(layer, p1, p2, dual, planFirst, down, horizon, releaseAfter);
                buf.shift = planFirst;
                queueInput(planFirst - early, down);
                return true;
            }
        }

        if (saved <= 0 && fullAlternateWave && studio.altRoute && cubeStyleWave && maxDelay >= 1 && clickMs() < buf.budgetMs * 0.8) {
            std::vector<int> routeEdges;
            AlternatePredictionScope noRhythm(-1, -1, -1, AlternatePhaseForecast{}, AlternatePhaseForecast{});
            int routeDelay = routeEdgeDelay(layer, p1, p2, dual, down, horizon, maxDelay, &routeEdges);
            if (routeDelay > 0) {
                say("alternate wave: route through the corridor, {} +{}t (then {} more flips)", down ? "press" : "release",
                    routeDelay, routeEdges.size());
                noteAlternateResult(AlternateResult::Adjusted, routeDelay);
                buf.altWaveDelay = 0;
                decided(layer, p1, p2, dual, routeDelay, down, horizon, releaseAfter);
                buf.shift = routeDelay;
                queueInput(routeDelay - early, down);
                return true;
            }
            if (routeDelay == 0 && buf.explain) {
                say("alternate wave: your {} keeps a route open, it goes through as it is", down ? "press" : "release");
            }
        }
        // Best effort: nothing survives the whole look-ahead (the next clicks of a sequence are unknown to the ghost),
        // but one timing still lives clearly longer than your own click. Take it, on the LAST frame of its window.
        bool bestEffortNow = false;
        struct EffortReset {
            ~EffortReset() { pathBestEffort = false; }
        } effortReset;
        // A best-effort save is a GUESS (the ghost does not know your next click), so it may only move a click a little and only
        // when the crash is close: 5 USKC logs showed a press held 44 to 48 ticks (11 frames) for a crash 38 to 45 ticks away that
        // no timing avoids ("lives 55t longer" = the same crash at the same time), and the click right before the wave portal died
        // of it. Longer moves need a save that survives the whole look-ahead.
        int effortCap = std::min(maxDelay, st(24));
        bool effortTooFar = dbgBestK > effortCap || base > st(32);
        if (saved <= 0 && buf.bestEffort && (down || anyRobot) && !anyWave && !anyShip && !fullAlternateWave && !buf.train &&
            maxDelay > 0 && base < horizon && dbgBestK > 0 && dbgBestRet >= base + st(8) && !buf.simAborted && effortTooFar && buf.explain) {
            say("best effort not used: +{}t is a long move for a guess and the crash is {}t away, your click goes through as you made it", dbgBestK, base);
        }
        if (saved <= 0 && buf.bestEffort && (down || anyRobot) && !anyWave && !anyShip && !fullAlternateWave && !buf.train &&
            maxDelay > 0 && base < horizon && dbgBestK > 0 && dbgBestRet >= base + st(8) && !buf.simAborted && !effortTooFar) {
            int bestK = dbgBestK;
            int bestRet = dbgBestRet;
            for (int j = bestK + 1; j <= std::min(effortCap, bestK + st(buf.light ? 3 : 8)) && !clickOverTime(); ++j) {
                SimEnd e;
                int r = scoreAt(j, horizon, &e);
                if (e == SimEnd::StopSearch || r < bestRet) break;
                bestK = j;
                bestRet = r;
            }
            saved = bestK;
            landed = bestRet;
            bestEffortNow = true;
            pathBestEffort = true;
        }
        if (saved <= 0) {
            if (buf.explain && dual && p2 && !anyWave && !buf.simAborted && !clickOverTime()) {
                // DUAL: which icon is the one that dies? Each one alone, with your timing (only for the log, the decision is made)
                auto modeName = [](PlayerObject* p) {
                    return p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball" : p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
                };
                SimEnd firstEnd, secondEnd;
                int firstLife = simulateOrbs(layer, p1, nullptr, false, 0, down, horizon, releaseAfter, horizon, &firstEnd);
                int secondLife = simulateOrbs(layer, p2, nullptr, false, 0, down, horizon, releaseAfter, horizon, &secondEnd);
                say("dual: P1 {} lives {}t, P2 {} lives {}t on their own (together {}t, look {}t)", modeName(p1), firstLife, modeName(p2), secondLife, base, horizon);
            }
            if (fullAlternateWave) {
                say("alternate wave: no delay gained {}t within {}t lookahead; input left unchanged",
                    st(studio.altWaveMinGain), horizon);
                noteAlternateResult(AlternateResult::NoGain);
            }
            buf.altWaveDelay = 0;
            if (studio.funAny) {
                fun.lastWhy = crashFixed ? "same crash at any timing"
                    : clickMs() > buf.budgetMs ? fmt::format("time ran out at +{}t", dbgBestK)
                    : maxDelay <= 0 ? "max delay 0"
                    : fmt::format("no delay up to +{}t works", static_cast<int>(std::lround(maxDelay / stepScale())));
                fun.lastWhyTick = tickCount;
                fun.verdict = "no save: " + fun.lastWhy;
                fun.verdictTick = tickCount;
            }
            buf.lastNoSaveTick = tickCount;
            clickNoSave(crashFixed && base < st(30));
            buf.lastNoSaveEdge = dbgBestK > 0 && dbgBestK >= maxDelay - st(1) && dbgBestRet > base + st(4);
            say("no save: {}{} dies in {}t (max {}t, best +{}t -> {}t of {}){}{}", down ? "press" : "release", tickTag, base, maxDelay,
                dbgBestK, dbgBestRet, horizon, buf.simAborted ? " - the click budget ran out mid-prediction (raise it or use a faster preset)" : "", !crashFixed ? "" : base < st(30) ? " - too late: waiting only makes it crash sooner" : " - same crash at any timing (next obstacle)");
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            buf.appliedInput = down;
            return false;
        }

        // THE SAFE WINDOW. How many timings around the save also survive: it says what kind of timing this is (a 1-tick window
        // is a 240 fps frame perfect, 2 ticks a 120 fps one...) and lets a precise click be placed in the middle of it instead of
        // on its first tick. The window is measured both ways (the search does not always try the delays in order).
        int windowTicks = -1;
        bool wantCentre = ((studio.centerSaves || doubts) && groundPress) || (clickWantsCentre() && !anyWave && !shipInput);
        bool measureWindow = clickFpCare() && !anyWave && !fullAlternateWave;
        if ((wantCentre || measureWindow) && !fromMemory && !fullAlternateWave && !bestEffortNow && saved > 0 &&
            (!buf.light || clickMs() < buf.budgetMs * 0.35)) {
            int span = st(buf.light ? 4 : 8);
            int windowEnd = saved;
            for (int k = saved + 1; k <= saved + span && !clickOverTime(); ++k) {
                SimEnd e;
                int ret = scoreAt(k, needed, &e);
                if (e == SimEnd::StopSearch || ret < needed) break;
                windowEnd = k;
            }
            int windowStart = saved;
            for (int k = saved - 1; k >= 1 && k >= saved - span && !clickOverTime(); --k) {
                SimEnd e;
                int ret = scoreAt(k, needed, &e);
                if (e == SimEnd::StopSearch || ret < needed) break;
                windowStart = k;
            }
            bool measured = !clickOverTime();
            if (measured && windowEnd < saved + span && windowStart > saved - span) {
                windowTicks = windowEnd - windowStart + 1;
            }
            int top = std::min(windowEnd, maxDelay);
            int room = top - windowStart;
            if (wantCentre && room >= 2) {
                int pick = windowStart + std::min(room / 2, st(4));
                if (pick != saved) {
                    SimEnd e;
                    int ret = scoreAt(pick, needed, &e);
                    if (ret >= needed && e != SimEnd::StopSearch) {
                        say("centred in the safe window: +{}t -> +{}t (window +{}t..+{}t{})", saved, pick, windowStart, windowEnd,
                            clickNow >= 0 ? fmt::format(", {}", clickName(clickNow)) : std::string());
                        saved = pick;
                        landed = ret;
                    }
                }
            }
            int tag = clickWindowTag(windowTicks);
            if (tag >= 0 && buf.explain) {
                say("timing: {} ({} tick{} of +{}t..+{}t survive)", clickName(tag), windowTicks, windowTicks == 1 ? "" : "s", windowStart, windowEnd);
            }
        }

        bool robustNote = false;

        bool fullySafe = directWave && fullAlternateWave && landed >= horizon;
        if (fullySafe) alternateWaveTarget = horizon;
        if (!bestEffortNow && (fullAlternateWave || ((buf.robustSaves || doubts || clickWantsRobust()) && !(anyWave && buf.waveV46)))) {
            int target = fullySafe ? horizon : needed;

            float shift = std::max(0.3f, 0.5f * (311.58f / 240.f) * (std::abs(p1->m_playerSpeed) / 0.9f));
            auto robust = [&](int k) {
                if (fullAlternateWave) {
                    return alternateWaveHasMargin(k);
                }
                for (float off : { shift, -shift }) {
                    if (clickOverTime()) {
                        buf.ghostShiftX = 0.f;
                        return false;
                    }
                    buf.ghostShiftX = off;
                    SimEnd e;
                    int ret = scoreAt(k, target, &e);
                    buf.ghostShiftX = 0.f;
                    if (ret < target) {
                        return false;
                    }
                }
                return true;
            };
            if (fullAlternateWave) {

                bool foundRobust = clickMs() < buf.budgetMs && robust(saved);
                if (foundRobust) {
                    robustNote = true;
                }
                else {
                    std::vector<int> candidates;
                    candidates.reserve(maxDelay);
                    for (int k = 1; k <= maxDelay; ++k) {
                        candidates.push_back(k);
                    }
                    int phaseAnchor = buf.altWaveDelay > 0 ? buf.altWaveDelay : saved;
                    std::stable_sort(candidates.begin(), candidates.end(), [phaseAnchor](int a, int b) {
                        int da = std::abs(a - phaseAnchor);
                        int db = std::abs(b - phaseAnchor);
                        return da == db ? a < b : da < db;
                    });
                    for (int k : candidates) {
                        if (clickOverTime()) {
                            break;
                        }
                        SimEnd e;
                        int ret = scoreAt(k, target, &e);
                        if (ret >= target && e != SimEnd::StopSearch && robust(k)) {
                            saved = k;
                            landed = ret;
                            robustNote = true;
                            foundRobust = true;
                            break;
                        }
                    }
                }
                if (!foundRobust && saved > 0 && !clickOverTime()) {
                    // GRADED FALLBACK. No timing survives every margin variant, but one that is clearly better than YOUR OWN click under
                    // the very same variants is still better than leaving the click alone: most deaths after the alternate assist were
                    // "margin rejected" a few ticks earlier, the click was left as it was and it died. The pick has to reach the gain
                    // without any margin, live at least 2 frames in its worst case and beat the worst case of your own click by 3 ticks.
                    int unchangedWorst = alternateWaveWorst(0, nullptr);
                    int bestK = 0, bestWorst = -1, bestNominal = 0;
                    if (unchangedWorst >= 0) {
                        std::vector<int> tries { saved };
                        for (int d = 1; d <= st(3); ++d) {
                            if (saved + d <= maxDelay) tries.push_back(saved + d);
                            if (saved - d >= 1) tries.push_back(saved - d);
                        }
                        for (int k : tries) {
                            if (clickOverTime()) break;
                            int nominal = 0;
                            int worst = alternateWaveWorst(k, &nominal);
                            if (worst >= 0 && nominal >= target && worst > bestWorst) {
                                bestWorst = worst;
                                bestK = k;
                                bestNominal = nominal;
                            }
                        }
                    }
                    if (bestK > 0 && bestWorst >= unchangedWorst + st(3) && bestWorst >= st(8)) {
                        say("alternate wave: no timing passes every margin variant; +{}t is the most robust (worst case {}t, your own click {}t)",
                            bestK, bestWorst, unchangedWorst);
                        saved = bestK;
                        landed = bestNominal;
                        foundRobust = true;
                    }
                }
                if (!foundRobust) {
                    say("alternate wave: no timing meets the {}t gain with a small margin; input left unchanged",
                        st(studio.altWaveMinGain));
                    noteAlternateResult(AlternateResult::MarginRejected);
                    buf.altWaveDelay = 0;
                    decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
                    buf.appliedInput = down;
                    return false;
                }
            }
            else if (clickMs() < buf.budgetMs && !robust(saved)) {
                for (int k = saved + 1; k <= std::min(maxDelay, saved + st(3)) && !clickOverTime(); ++k) {
                    SimEnd e;
                    int ret = scoreAt(k, target, &e);
                    if (ret >= target && robust(k)) {
                        saved = k;
                        landed = ret;
                        robustNote = true;
                        break;
                    }
                }
            }
        }

        if (buf.avoidMovers) {

            buf.trackMovers = true;
            simulateOrbs(layer, p1, p2, dual, saved, down, horizon, releaseAfter, horizon, &end);
            buf.trackMovers = false;
        }
        if (buf.avoidMovers && !buf.predictMovers && buf.sawMover) {
            say("skip +{}t save: moving objects ahead", saved);
            if (fullAlternateWave) {
                noteAlternateResult(AlternateResult::MarginRejected);
            }
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            buf.appliedInput = down;
            return false;
        }

        if (buf.orbSafety && buf.smart && down && !anyWave && !anyShip && saved > 0 && !clickOverTime()) {
            auto ringOf = [&](int delay) {
                bool previousClick = buf.orbClick;
                buf.orbClick = false;
                SimEnd verifyEnd;
                simulate(layer, p1, p2, dual, delay, true, st(10), releaseAfter, st(10), &verifyEnd);
                buf.orbClick = previousClick;
                return buf.firstUsedRing;
            };
            RingObject* usedNow = ringOf(0);
            RingObject* usedLater = clickOverTime() ? usedNow : ringOf(saved);
            if (usedLater != usedNow) {
                say("orb safety: the +{}t save is dropped, it would {} (your own click {})", saved,
                    usedLater ? (usedNow ? "use a different orb" : "use an orb your click does not use") : "miss the orb your click hits",
                    usedNow ? "hits an orb" : "uses none");
                decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
                buf.altWaveDelay = 0;
                buf.appliedInput = down;
                return false;
            }
        }

        if (trainInstead(layer, saved, down, swingPress ? "swing" : "")) {
            buf.altWaveDelay = 0;
            decided(layer, p1, p2, dual, 0, down, horizon, releaseAfter);
            buf.appliedInput = down;
            return false;
        }
        if (robotPress) {
            releaseAfter = robotUsedHold;
        }
        noteSave(layer, saved);
        clickSaved(saved, windowTicks, bestEffortNow);
        if (fullAlternateWave) {
            noteAlternateResult(AlternateResult::Adjusted, saved);
        }
        say("SAVED {}{} +{}t ({:g}f)  {}->{}  [max {}]{}{}", down ? "press" : "release", tickTag, saved, saved * TICK, base, landed, maxDelay,
            bestEffortNow ? fmt::format("  (best effort: lives {}t longer, not the whole {}t look-ahead)", landed - base, horizon)
            : robustNote ? std::string("  (robust)")
            : fromMemory ? std::string("  (memory)")
            : cubeStyleWave && marginUsed ? std::string("  +margin")
            : robotPress ? fmt::format("  hold {}t", robotUsedHold) : std::string(),
            clickWindowTag(windowTicks) >= 0 ? fmt::format("  [{}]", clickName(clickWindowTag(windowTicks))) : std::string());
        decided(layer, p1, p2, dual, saved, down, horizon, releaseAfter);
        pathBestEffort = false;
        notePrediction(landed, bestEffortNow, sliceOf(p1));
        buf.shift = saved;
        buf.altWaveDelay = fullAlternateWave ? saved : 0;
        queueInput(saved - early, down);
        return true;
    }

    void cycleStage(int dir) {
        buf.stage = (buf.stage + dir + STAGE_COUNT) % STAGE_COUNT;
        if (studio.progressStageBands && GameManager::get()->m_playLayer && !bandsPausedByHand) {
            bandsPausedByHand = true;
            say("auto switch by level %: paused for this level (you picked a stage by hand)");
        }
        if (studio.progressStageBands && buf.stage < STAGE_COUNT - 1) {
            studio.progressBaseStage = buf.stage;
            Mod::get()->setSavedValue("studio-progress-base-stage", static_cast<int64_t>(buf.stage));
        }

        Mod::get()->setSavedValue("stage", buf.stage);
        resetPending();

        auto* layer = GameManager::get()->m_playLayer;
        if (layer && !buf.autoReleased && buf.appliedInput != buf.realInput) {
            sendButton(layer, buf.realInput);
        }
        applyStage();
        readSettings();
        saveProfile();
        say("stage -> {}", stageText());
        refreshAutoTag();
        refreshWatermark();
        refreshPanel();
    }

}
