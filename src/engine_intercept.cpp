#include "click.hpp"
#include "macro.hpp"
#include "practice_fix.hpp"
#include "shapes.hpp"
#include "spam.hpp"
#include "straight.hpp"

// EVERY PRESS AND RELEASE COMES IN HERE (click.hpp says how the input logic is built). intercept() finds out whose click it is and fills in what is known
// about it, then it goes through the ORDER from the top. true = it is held back, false = the game gets it now.

namespace synca {

    namespace {
        struct Stage {
            char const* name;
            Go (*decide)(Click& c);
        };
        // THE ORDER. The first one that decides has the last word: nothing below it is asked any more.
        constexpr Stage ORDER[] = {
            { "an orb you touch", stage::touchingOrb },
            { "spam assist (wave)", stage::spamWave },
            { "direct input", stage::directWave },
            { "rhythm", stage::rhythm },
            { "wave: behind a waiting edge", stage::waveBehind },
            { "wave: fast clicks are yours", stage::waveYours },
            { "wave: practice fix", stage::practiceWave },
            { "wave: tight corridor", stage::waveCorridor },
            { "wave: your next edge", stage::waveHold },
            { "ship: middle of a tight gap", stage::shipCentre },
            { "wave: lives as it is", stage::waveRaw },
            { "spam assist (Full)", stage::spamFollow },
            { "spam nobody helps with", stage::spamPass },
            { "behind a waiting click", stage::behind },
            { "release before the landing", stage::letGoEarly },
            { "how far, how long", stage::limits },
            { "what you usually do next", stage::usual },
            { "ball: the way ahead", stage::ballWay },
            { "ship, UFO, swing: the way ahead", stage::airWay },
            { "orbs", stage::orbs },
            { "cube: practice fix", stage::practiceCube },
            { "the search", stage::judge },
        };

        bool filtered(bool down, bool isPlayer1) {
            int filter = static_cast<int>(Mod::get()->getSettingValue<int64_t>("input-filter-ticks"));
            if (filter <= 0 || !buf.enabled || !isPlayer1 || g_p2.active || rejudging) return false;
            static bool ignoring = false;
            static int lastRelease = -1000000;
            if (down) {
                ignoring = tickCount - lastRelease <= st(filter);
                return ignoring;
            }
            if (ignoring) {
                ignoring = false;
                return true;
            }
            lastRelease = tickCount;
            return false;
        }

        // where inside the physics step the click came (Click Between Frames)
        float midOf(PlayerObject* p1) {
            if (!buf.cbfSync || !buf.inRealUpdate || rejudging || !p1 || std::abs(buf.tickDx) <= 0.01f) return 0.f;
            return std::clamp((p1->getPosition().x - buf.tickStartX) / buf.tickDx, 0.f, 0.999f);
        }
    }

    bool intercept(GJBaseGameLayer* self, bool down, bool isPlayer1) {
        ClickTimer timer;
        longDelayBypass = false;
        buf.simAborted = false;
        predictionEdge();
        studioRollWindows();
        clickBudget();
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer) return false;
        if (layer->m_isPaused) {
            buf.realInput = buf.appliedInput = down;
            return false;
        }

        bool twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
        if (twoPlayer && !isPlayer1 && layer->m_gameState.m_isDualMode && !g_p2.active) {
            if (!p2OwnBuffer(layer)) return false;
            // v1.84.3: P2 buffer switched off for Player 2's gamemode (Gamemodes page): Player 2's click goes to the game raw
            if (layer->m_player2 && !studio.modeP2[studioModeOf(layer->m_player2)]) return false;
            P2Context context(layer);
            return intercept(self, down, false);
        }

        Click c;
        c.base = self;
        c.layer = layer;
        c.down = down;
        c.dual = !twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;
        buf.isPlayer1 = isPlayer1;
        if (filtered(down, isPlayer1)) {
            held(Who::Filter, "too close to the release before it");
            return true;
        }
        c.changed = buf.realInput != down;
        buf.realInput = down;
        if (down && c.changed && !rejudging) noteYourPress(tickCount);

        // ---- the button is somebody else's, or nobody's
        // v1.0.11: the straight fly has the ship. What you hold is remembered and counts again when the gap is over
        if (buf.enabled && buf.autoReleased && !g_p2.active && straight::owns()) {
            held(Who::StraightFly, "it has the ship in this gap");
            return true;
        }
        if (buf.autoReleased) {
            buf.autoReleased = buf.autoDash = false;
            if (down == buf.appliedInput) {
                held(Who::StraightFly, "the button is there already");
                return true;
            }
        }
        if (!buf.enabled || layer->m_isPlatformer) {
            refreshAutoTag();
            verdict(judgedId, Who::Off, 0, buf.enabled ? "platformer level" : "the buffer is off", false);
            buf.appliedInput = down;
            return false;
        }
        c.p1 = g_p2.active ? layer->m_player2 : self->m_player1;
        c.p2 = c.dual ? layer->m_player2 : nullptr;

        c.mid = midOf(c.p1);
        if (!g_p2.active) {
            buf.cbfHistory = (buf.cbfHistory << 1) | (c.mid > 0.f ? 1u : 0u);
            buf.cbfSeen = std::min(buf.cbfSeen + 1, 16);
            if (buf.explain) {
                say("click: {} (inside the physics step: {}, step length {:.2f})", c.mid > 0.f ? fmt::format("mid-tick @{:.2f}", c.mid) : std::string("on the tick"),
                    buf.inRealUpdate, buf.tickDx);
                if (!isPlayer1) say("  (that click came from the Player 2 side; it steers Player 1 here)");
            }
        }
        buf.firstStep = 1.f - c.mid;
        struct FirstStepReset {
            ~FirstStepReset() { buf.firstStep = 1.f; }
        } firstStepReset;
        c.early = c.mid > 0.f ? 1 : 0;
        if (c.early) c.tag = fmt::format(" @{:.2f}", c.mid);

        auto any = [&](auto&& is) { return c.p1 && (is(c.p1) || (c.p2 && is(c.p2))); };
        c.ship = any([](PlayerObject* p) { return p->m_isShip; });
        if (!c.p1 || c.p1->m_isDead || (c.ship && !buf.shipBuffer && !(studio.perMode && studio.modeTicks[SM_SHIP] > 0))) {
            refreshAutoTag();
            resetPending();
            verdict(judgedId, Who::Off, 0, c.p1 && !c.p1->m_isDead ? "the ship buffer is off" : "no living icon", false);
            buf.appliedInput = down;
            return false;
        }
        c.wave1 = c.p1->m_isDart;
        c.wave = any([](PlayerObject* p) { return p->m_isDart; });
        c.ufo = any([](PlayerObject* p) { return p->m_isBird; });
        c.ball = any([](PlayerObject* p) { return p->m_isBall; });
        c.swing = any([](PlayerObject* p) { return p->m_isSwing; });
        c.robot = any([](PlayerObject* p) { return p->m_isRobot; });
        c.spider = any([](PlayerObject* p) { return p->m_isSpider; });
        c.flyer = any([](PlayerObject* p) { return isFlying(p); });
        c.mini = any([](PlayerObject* p) { return p->m_isDart && p->m_vehicleSize < 1.f; });

        // ---- what everybody below wants to know
        if (c.changed && !rejudging && !g_p2.active) {
            nextEdge(c.p1, down);
            spam::finger(c.p1, c.p2, down);
        }
        if (down && buf.queue.empty()) buf.releaseShift = 0;
        // the click catalogue: what kind of click this is (engine_clicks.cpp); the kind tunes the hold, the limit and the care below
        if (c.changed) readClick(layer, c.p1, c.p2, c.dual, down, c.mid);
        else clickNow = clickLedgeTicks = -1;
        // The time for one click is not cut down to a fraction of a 480 fps frame outside the wave and the ship: that is one ghost run in a
        // crowded level. What does not fit is done while the press waits (engine_hold.cpp).
        if (!c.wave && !c.ship && !buf.light && tickCount >= watchdogUntil) buf.budgetMs = std::max(buf.budgetMs, std::min(buf.userBudget, 3.0));

        for (auto const& stage : ORDER) {
            Go go = stage.decide(c);
            if (go != Go::Next) return go == Go::Hold;
        }
        return pass(c, Who::You, "nothing to do") == Go::Hold;
    }

    // how fast you click, and what that means for the click at hand
    Go stage::rhythm(Click& c) {
        c.mode = studioModeFor(c.p1, c.p2);
        c.spamHelps = !g_p2.active && spam::helps(c.p1, c.p2);   // (the guard: you click faster than "starts at")
        c.spamGap = st(c.ship && !c.wave ? 6 : 16);
        c.gap = buf.sinceInput;
        if (!rejudging) {
            // v1.0.35: a spam begins at the clicks a second the spam assist starts at ("Starts at" of this gamemode), for the buffer too: there the
            // assist takes over at once. With the assist off nobody does, so the clicks also have to come close together, several in a row.
            buf.rapid = !spam::spamming(c.mode) ? 0 : c.spamHelps ? std::max(buf.rapid + 1, buf.spamStreak) : c.gap < c.spamGap ? buf.rapid + 1 : 0;
            buf.sinceInput = 0;
        }
        // Outside the wave the assist IS the buffer: it goes on deciding every click while you spam (without it a fast ball, swing or ship click
        // goes through untouched), waits no longer than your rhythm allows, and Full flies the ball, the UFO and the spider (engine_follow.cpp)
        c.spamGoesOn = c.spamHelps && !c.wave && buf.rapid >= buf.spamStreak;
        // the rhythm of your clicks, for the click graph
        if (c.changed) {
            if (c.gap < (c.wave ? st(30) : c.spamGap)) updateRhythm(!c.down, c.gap);
            else resetRhythm();
        }
        c.waveEdge = !holdOff && c.wave && c.changed && !g_p2.active && !buf.train && !buf.waveV46 && !buf.lowLatency && buf.smart && !buf.autoReleased && !buf.autoDash &&
            !pathFollowActive();
        if (c.wave && c.changed && !g_p2.active) waveRhythmEdge(c.p1, c.down);
        return Go::Next;
    }

    Go stage::spamFollow(Click& c) {
        auto* p = c.p1;
        if ((!c.spamHelps && !pathFollowActive()) || c.wave || !(p->m_isSpider || p->m_isBird || p->m_isBall || p->m_isSwing) || c.p2 || g_p2.active) return Go::Next;
        return followOnEdge(c.layer, p, c.down) ? held(Who::Spam, "Full clicks for you while you spam") : Go::Next;
    }

    // DUAL WITH A GROUND ICON (v1.45.0): in Silent Clubstep's cube + ball, the clicks come fast because two icons need them,
    // not because you spam the ball. The ball / swing spam rule passed every one of those clicks untouched, so the cube was
    // never buffered. With a cube, robot or spider in the dual, that rule is off (wave and ship spam are unchanged).
    Go stage::spamPass(Click& c) {
        auto air = [](PlayerObject* p) { return isFlying(p) || p->m_isBall; };
        bool groundIcon = c.p2 && (!air(c.p1) || !air(c.p2));
        bool rule = c.wave || c.ship || (((c.ball && buf.ballSmart) || (c.swing && buf.swingSmart)) && !groundIcon);
        if (!c.spamGoesOn && rule && buf.rapid >= buf.spamStreak) {
            std::string why = fmt::format("spam (faster than the {} clicks a second the spam assist starts at)", studio.spam[c.mode].start);
            if (buf.queue.empty()) return pass(c, Who::You, why);
            queueCatchUp();   // (v1.0.32: they went out one tick apart, which made tiny double clicks)
            if (buf.queue.back().down != c.down) queueInput(buf.queue.back().ticksLeft + spam::leastStroke(c.down), c.down);
            buf.shift = 0;
            return held(Who::You, why + ", behind the ones that waited");
        }
        if (!buf.queue.empty() && c.wave && buf.waveV46) {
            auto front = buf.queue.front();
            buf.queue.erase(buf.queue.begin() + 1, buf.queue.end());
            if (c.down != front.down) queueInput(front.ticksLeft + 1, c.down);
            return held(Who::Behind, "right behind the waiting one");
        }
        return Go::Next;
    }

    // A CLICK BEHIND A WAITING ONE. It used to get the same delay as the first one without a look at where it would land (a yellow orb clicked
    // 20 ticks later made the blue orb after it 20 ticks late as well). Now a second press goes out as early as it can and gets a decision of its
    // own at that moment, from the real place of the icon (engine_assists.cpp); a release keeps the length you held.
    Go stage::behind(Click& c) {
        if (buf.queue.empty()) return Go::Next;
        auto& back = buf.queue.back();
        if (c.changed && c.p1->m_isShip && wayPlans(c)) {   // (a ship: every press and every release is judged when its turn comes)
            queueInput(0, c.down);
            buf.queue.back().fresh = true;
            return held(Who::Behind, "right behind the waiting one, judged when its turn comes");
        }
        if (nextOff || !c.changed || c.wave || c.ship || g_p2.active || buf.lowLatency) {
            int after = back.ticksLeft;
            if (c.changed) after += std::min(tickCount - back.queuedAt, c.wave ? spam::leastStroke(c.down) : spam::evenStroke(c.down));
            queueInput(buf.lowLatency && c.down ? after : std::max(buf.shift - c.early, after), c.down);
            return held(Who::Behind, "as late as the one before it");
        }
        if (!c.down) {
            queueInput(back.down ? back.ticksLeft + holdOrbLength(tickCount - back.queuedAt) : back.ticksLeft + 1, false);
            return held(Who::Behind, "the button stays down as long as you held it");
        }
        if (holdOrbAgain(shapes::orbCount(c.layer, c.p1, c.p2, holdLastTick()) > 1)) return held(Who::Orb, "one press for the orb you are waiting for");
        bool longHold = c.robot || c.p1->m_isDashing || (c.p2 && c.p2->m_isDashing);
        if (!back.down && !longHold) {
            int before = buf.queue.size() > 1 ? buf.queue[buf.queue.size() - 2].ticksLeft + std::max(st(3), spam::evenStroke(false)) : 0;
            back.ticksLeft = std::min(back.ticksLeft, std::max(before, 0));
        }
        queueInput(0, true);
        buf.queue.back().fresh = true;
        nextNow.next = 0;   // (your next click is known now: it waits)
        nextNow.stamp = tickCount;
        return held(Who::Behind, "right behind the waiting one, judged when its turn comes");
    }

    // how far the ghost looks and how long this click may wait
    Go stage::limits(Click& c) {
        c.horizon = c.wave ? fullWaveHorizon(c.mini) : scaledHorizon(st(c.flyer ? (c.swing ? studio.swingLook : 48) : std::clamp(buf.groundHorizon, 48, 240)), 36);
        if (studio.perfGuardOn) {
            if (float guard = perfGuardScale(); guard < 1.f) c.horizon = std::max(st(8), static_cast<int>(static_cast<float>(c.horizon) * guard));
        }
        c.cubeLook = c.horizon;
        // CUBE SPAM METHOD. A cube you click fast (about 8-10 clicks per second) cannot be judged over the normal look-ahead: the ghost
        // jumps once and then does nothing, so it always dies at the next spike that YOUR next click would have cleared, and no timing
        // "survives" (that was the "no save" / "dies in Nt" of fast cube spam). Here the look-ahead is cut to the gap between your own
        // clicks (plus a little), and the wait is kept well under that gap so the rhythm of the spam is not pushed out of shape.
        bool cube = !c.flyer && !c.ball && !c.wave && !c.ship && !c.ufo && !c.swing && !c.robot && !c.spider;
        // (not among orbs: two orb clicks behind each other are no spam, and what comes after the orb is exactly what has to be seen)
        // v1.0.15: with the spam assist on, its cube settings decide (from how many clicks a second on, how long a click may wait)
        if ((studio.altOn ? c.spamHelps : buf.cubeSpam) && c.down && c.changed && cube && !buf.train && !(!nextOff && !c.p1->m_isOnGround && shapes::orbInReach(c.layer, c.p1, c.p2, st(60)))) {
            int gap = yourPressGap();
            int slowest = std::max(1, st(240) / std::max(1, studio.spam[SM_CUBE].start));
            // (v1.0.28: two quick clicks are no spam. A jump up and the next one over the spikes behind it was looked at for less than half its way)
            if (gap > 0 && (studio.altOn || (gap <= slowest && (nextOff || quickPresses(slowest) >= cubeSpamFrom)))) {
                c.cubeSpam = gap;
                // (v1.0.31: without an orb in reach a jump is looked at up to its landing: none of the clicks you make in the air changes anything about it)
                c.spamJump = spamJumps && !c.dual;
                if (!c.spamJump) c.horizon = std::min(c.horizon, std::max(st(16), gap + st(buf.cubeSpamMargin)));
            }
        }
        // A spot where an earlier save promised you would live and you died anyway: the ghost was wrong here. The save found is
        // checked with a small sideways shift and the middle of its safe window is picked instead of the earliest timing. This can
        // only move a save to another timing that survives just as long; it never turns a save into no save (the look-ahead is NOT
        // made longer: a longer one makes fewer timings survive it).
        c.doubts = memoryDoubts(sliceOf(c.p1));
        if (c.doubts && buf.explain) say("memory: the ghost was wrong here before, extra care (safety check, centred timing)");

        int& most = c.most;
        most = st(combinedTicks(c.p1, c.p2));
        if (buf.explain && studio.perMode && c.down && studio.modeRand[c.mode]) {
            say("random window: {}t (from {} to {}, {})", studio.modeRolled[c.mode], studio.modeMin[c.mode], studio.modeTicks[c.mode], STUDIO_MODES[c.mode].name);
        }
        if (c.spamGoesOn && c.down) {
            most = std::min({ most, spam::longestWait(c.mode, true), std::max(st(3), yourPressGap() * (spam::level(c.mode) == spam::L_SAFE ? 4 : 6) / 10) });
        }
        else if (c.down && c.ufo && buf.ufoSmart && !c.wave && !c.ship && buf.rapid >= buf.spamStreak) {
            // UFO machine gun: every flap is still checked against the spikes, but only 1-2 frames of shift so the rhythm survives
            most = std::min(most, st(8));
        }
        else if (!c.down) {
            // Release ticks: how long one of YOUR releases may be held back (wave / robot / dash). 0 = the mode's own delay.
            bool dash = c.p1->m_isDashing || (c.p2 && c.p2->m_isDashing);
            int row = c.wave ? 0 : c.robot ? 1 : dash ? 2 : -1;
            if (row >= 0 && studio.relRolled[row] > 0) {
                most = st(studio.relRolled[row]);
                if (buf.explain && studio.relRand[row]) say("random release window: {}t (from {} to {})", studio.relRolled[row], studio.relMin[row], studio.releaseTicks[row]);
            }
        }
        if (buf.lowLatency) most = std::min(most, st(4));
        if (studio.adaptiveOn && most > 0 && !buf.lowLatency) most += st(adaptiveBonusAt(c.layer->getCurrentPercent()));
        if (studio.frontierOn && most > 0 && !buf.lowLatency && frontierBest >= 5.f && c.layer->getCurrentPercent() >= frontierBest - 3.f) most += st(studio.frontierTicks);
        if (c.cubeSpam > 0 && most > 0) {
            int cap = studio.altOn ? std::min(spam::longestWait(SM_CUBE, true), std::max(st(4), c.cubeSpam * (spam::level(SM_CUBE) == spam::L_SAFE ? 4 : 5) / 10))
                : std::min(st(buf.cubeSpamMaxDelay), std::max(st(4), c.cubeSpam * 2 / 5));
            if (buf.explain) {
                say("cube spam: {:.1f} cps (a click every {}t): look-ahead {}t instead of {}t, wait up to +{}t instead of +{}t",
                    static_cast<double>(std::max(1, st(240))) / c.cubeSpam, c.cubeSpam, c.horizon, c.cubeLook, std::min(cap, most), most);
            }
            most = std::min(most, cap);
        }
        if (c.cubeSpam <= 0 && most > 0) {
            if (int cap = clickCapTicks(); cap > 0 && cap < most) {
                if (buf.explain) say("click kind: a {} is moved at most +{}t (instead of +{}t)", clickName(clickNow), cap, most);
                most = cap;
            }
        }
        // LEDGE JUMPS (v1.45.0, the Slaughterhouse 31 % jump): on a platform under a ceiling spike the only jump that works is in the
        // last tick or two before the edge. A click made early there needs to be held up to the edge, often longer than the buffer
        // window, so it was never saved. The ledge probe (engine_clicks.cpp) knows how many ticks are left on the platform: the
        // window grows to reach the edge (up to 12 frames) and the search looks at the edge first (see LEDGE FIRST in click_judge.cpp).
        if (c.down && clickLedgeTicks > 0 && most > 0 && clickLedgeHoldOn() && c.cubeSpam <= 0) {
            int reach = std::min(clickLedgeTicks, st(48));
            if (reach > most) {
                if (buf.explain) say("ledge: {}t left on this platform, the window grows from +{}t to +{}t", clickLedgeTicks, most, reach);
                most = reach;
            }
            c.ledge = true;
        }
        if (most > st(32) && !buf.perfMode && !buf.lowLatency && !buf.light) buf.budgetMs = std::min(buf.budgetMs * 1.5, 16.0);
        if (most <= 0) return pass(c, whoOf(c), "the longest delay is 0 for this gamemode");
        return Go::Next;
    }

    // what you usually do next at this place: how long you hold, when your next click comes
    Go stage::usual(Click& c) {
        if (c.down && !c.wave && !c.ship) {
            c.hold = c.robot ? robotHold.pick(-1, 50) : holdEstimate();
            if (!c.robot) {
                int own = clickHoldFor(c.hold);
                if (own != c.hold && buf.explain) say("click kind: the ghost holds {}t after this {} (instead of {}t)", own, clickName(clickNow), c.hold);
                c.hold = own;
            }
        }
        nextNow = c.changed && !c.wave && !g_p2.active ? nextClicksAt(c.p1, c.down) : NextClicks {};
        if (rejudging && !buf.queue.empty()) nextNow.next = -1;
        if (c.hold > 0 && nextNow.hold > 0) c.hold = nextNow.hold;
        c.grounded = c.p1->m_isOnGround && (!c.p2 || c.p2->m_isOnGround);
        if (buf.explain && c.down && c.grounded && !buf.orbAlignGround && !c.wave && !c.ship && buf.orbAlign && buf.smart) {
            SimEnd end;
            buf.skipPress = true;
            buf.orbClick = false;
            int window = st(std::clamp(buf.orbWindow, 1, ORB_MAX_TICKS));
            simulate(c.layer, c.p1, c.p2, c.dual, 0, true, window + 2, -1, window + 2, &end);
            buf.skipPress = false;
            buf.orbClick = buf.assumeOrbs;
            if (buf.firstOrbTick >= 0 && buf.firstOrbTick <= window) {
                say("orb: you'd touch an orb at t{}, but this press is from the ground ('also from the ground' is off)", buf.firstOrbTick);
            }
        }
        return Go::Next;
    }
    void cycleStage(int dir) {
        buf.stage = (buf.stage + dir + STAGE_COUNT) % STAGE_COUNT;
        handsOff(GameManager::get()->m_playLayer);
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
