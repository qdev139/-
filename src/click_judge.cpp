#include "click.hpp"
#include "practice_fix.hpp"

// THE LAST STAGE: does the click live as you made it, and if not, when would it? What is special about a gamemode comes from its brain (click.hpp);
// a press waits in the hold search (engine_hold.cpp), everything else is looked for right here.

namespace synca {

    Who whoOf(Click const& c) {
        static constexpr Who BY_MODE[] = { Who::Cube, Who::Ship, Who::Ball, Who::Ufo, Who::Wave, Who::Robot, Who::Spider, Who::Swing };
        auto* p = c.p1;
        int mode = p->m_isShip ? 1 : p->m_isBall ? 2 : p->m_isBird ? 3 : p->m_isDart ? 4 : p->m_isRobot ? 5 : p->m_isSpider ? 6 : p->m_isSwing ? 7 : 0;
        return BY_MODE[mode];
    }

    int plainScore(Click const& c, int k, int target, SimEnd* end) {
        return simulateOrbs(c.layer, c.p1, c.p2, c.dual, k, c.down, c.horizon, c.hold, target, end);
    }

    int plainSearch(Click const& c, int base, int* landed) {
        return searchDelay(c.layer, c.p1, c.p2, c.dual, c.down, c.wave, c.horizon, c.most, c.hold, base, landed, c.groundPress || (!c.down && c.robot));
    }

    Brain const& brainOf(Click const& c) {
        return c.waveJudge ? WAVE : c.robotPress ? ROBOT : c.spiderPress ? SPIDER : c.flap ? (c.swing && !c.ufo ? SWING : UFO) : c.shipEdge ? SHIP : c.p1->m_isBall ? BALL : CUBE;
    }

    namespace {
        std::string edgeName(Click const& c) {
            return fmt::format("{}{}", c.down ? "press" : "release", c.tag);
        }

        // what the ghost died in (for the log)
        void sayKiller(Click const& c, int base) {
            if (!buf.killerSeen || !(base <= st(3) || (buf.deathLog && base < c.horizon))) return;
            auto* p1 = c.p1;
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
                if (!p) return std::string("none");
                char const* mode = p->m_isDart ? "wave" : p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball"
                    : p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
                return fmt::format("{}{}{}", mode, p->m_controlsDisabled ? " controls-off" : "", p->isVisible() ? "" : " hidden");
            };
            say("  players: P1 {} | P2 {} | dual {} | predicted {}", desc(c.layer->m_player1), desc(c.layer->m_player2),
                c.layer->m_gameState.m_isDualMode, p1 == c.layer->m_player1 ? "P1" : "P2");
        }

        // ---- 1. as you made it. false = no time to know, it stays yours
        bool firstLook(Click& c, Brain const& brain, Look& l) {
            buf.sawMover = false;
            buf.trackMovers = buf.avoidMovers || buf.predictMovers;
            buf.captureKiller = true;
            buf.baseTouchedDown = false;
            buf.killerSeen = false;
            buf.baseEscape = -1;
            brain.first(c, l);
            buf.captureKiller = false;
            if (!l.orbKnown) l.usesOrb = buf.orbUsedTick >= 0 && buf.orbUsedTick <= st(2);
            auto open = [&] { return !buf.simAborted && l.end != SimEnd::StopSearch; };
            bool tight = false;
            // it dies when you never click again: does it live with your next click?
            if (l.base < c.horizon && !l.flapWish && l.air < 0 && c.changed && !c.wave && open()) {
                int alone = l.base;
                l.base = liveOn(c.layer, c.p1, c.p2, c.dual, 0, c.down, c.horizon, c.robotPress ? robotUsedHold : c.hold, l.base);
                tight = l.base >= c.horizon && alone < c.horizon && liveTight;
                if (l.base < c.horizon && liveOpen && !nextOff && usPerGhostTick() > 25.0) {
                    if (buf.explain) say("no time to look at your next click (usually {}t later): this one stays as you made it", nextNow.next);
                    return false;
                }
                if (l.base >= c.horizon && alone < c.horizon && buf.explain) say("your next click (usually {}t later here) takes care of the crash at t{}", nextNow.next, alone);
                if (c.robotPress && l.base < c.horizon && !buf.simAborted) {
                    l.base = robotOrbOn(c.layer, c.p1, c.p2, c.dual, 0, c.horizon, l.base);
                    l.byOrb = robotByOrb && l.base >= c.horizon;
                    if (l.byOrb && buf.explain) say("robot: an orb on the way takes care of the crash at t{}", alone);
                }
            }
            // it lives, but only when your next click, or the release of the robot, is right on time
            if (tight && l.base >= c.horizon && c.down && !buf.simAborted) {
                l.steadyWish = true;
                l.base = c.horizon - 1;
                if (buf.explain) say("it lives only if your next click is right on time: is there a safer moment close by?");
            }
            if (c.ownHold && !l.byOrb && l.base >= c.horizon && !buf.ghostHitPortal && open() && !robotSteady(c.layer, c.p1, c.p2, c.dual, 0, c.horizon)) {
                l.steadyWish = true;
                l.base = c.horizon - 1;
                if (buf.explain) say("robot: it lives with your usual hold, but not 4t shorter or longer: is there a safer moment close by?");
            }
            if (c.ownHold && nextNow.hold <= 0 && clickLedgeTicks <= 0 && !l.steadyWish && l.base < c.horizon && !buf.simAborted && !clickOverTime() && l.end != SimEnd::StopSearch) {
                SimEnd e;
                l.otherHold = brain.score(c, 0, c.horizon, &e) >= c.horizon;
            }
            buf.trackMovers = false;
            if (buf.ghostHitPortal && c.changed) clickPortal();
            return true;
        }

        // ---- 2. it lives: does it leave you more time to react a little later (a spot you died at)?
        Go lives(Click& c, Brain const&) {
            bool react = c.waveJudge || c.shipEdge || c.flap || c.spiderPress;
            if (buf.moreTime && buf.learn && react && buf.baseEscape >= 0 && spotAround(sliceOf(c.p1)).deaths >= 2) {
                int crash0 = buf.baseCrash, bestK = 0, bestCrash = crash0;
                bool edge = c.waveJudge || c.shipEdge;
                int own = edge ? -1 : c.hold, most = edge ? std::min(c.most, st(4)) : c.most;
                for (int k = 1; k <= most && !clickOverTime(); ++k) {
                    SimEnd e;
                    int ret = simulateOrbs(c.layer, c.p1, c.p2, c.dual, k, c.down, c.horizon, own, c.horizon, &e);
                    if (e == SimEnd::StopSearch) break;
                    if (ret >= c.horizon) {
                        bestK = k;
                        bestCrash = -1;
                        break;
                    }
                    if (int at = k + ret; at >= crash0 + st(8) && at > bestCrash) {
                        bestK = k;
                        bestCrash = at;
                    }
                }
                if (bestK > 0 && !buf.train) {
                    noteSave(c.layer, bestK);
                    say("MORE TIME {} +{}t: crash t{} -> {} (died here {}x)", edgeName(c), bestK, crash0,
                        bestCrash < 0 ? std::string("none") : fmt::format("t{}", bestCrash), spotAround(sliceOf(c.p1)).deaths);
                    return save(c, whoOf(c), bestK, "more time for your next click (you died here before)");
                }
            }
            if (c.down && c.changed) clickPassed();
            if (c.down && c.changed && c.idle && !c.dual) airClick(true);
            return let(c, whoOf(c), buf.baseEscape >= 0 ? fmt::format("safe if you react by t{} (else a crash at t{})", buf.baseEscape, buf.baseCrash)
                : fmt::format("safe as you made it ({}t looked at)", c.horizon));
        }

        // Let go as made, the jump ends in a crash right away: is it a little too low for what is in front of you (the sawblade in Thinking Space II)?
        // Then the button stays down until it clears that. "keep" = the wait it would have anyway, "ret" = how long it lives after that
        Go higher(Click& c, int keep, int ret, int base) {
            if (!robotHigher || ret >= c.horizon || ret >= st(40)) return Go::Next;
            double const budget = buf.budgetMs;
            buf.budgetMs = std::max(budget, clickMs() + 3.0);   // (a time of its own: the looks before this one may have used it all)
            buf.simAborted = false;
            auto lives = [&](int k) {
                SimEnd to;
                int r = simulateOrbs(c.layer, c.p1, c.p2, c.dual, k, false, c.horizon, -1, c.horizon, &to);
                return to == SimEnd::StopSearch || buf.simAborted ? -1 : r >= c.horizon ? c.horizon + k : k + r;
            };
            int found = 0;
            int const most = std::min(c.most, keep + st(12));
            for (int k = keep + 1; k <= most && found == 0 && !clickOverTime() && !buf.simAborted; ++k) {
                int at = lives(k);
                if (at >= std::max(keep + ret, base) + st(24)) found = k + st(2) <= most && lives(k + st(2)) >= at - st(2) ? k + st(2) : k;   // (not on the very edge)
            }
            buf.budgetMs = budget;
            buf.simAborted = false;
            if (found == 0) return Go::Next;
            noteSave(c.layer, found);
            say("robot release: +{}t, the jump clears what is in front of you (as you made it: a crash in {}t)", found, keep + ret);
            return save(c, Who::Robot, found, "a little higher, so you clear what is in front of you");
        }
        // ROBOT: a press that was held back has to keep your hold, or the jump gets lower than you made it (that is how it ended in the saws). The
        // release waits as long as its press did, unless that dies: then the search looks for a better moment.
        Go keepHold(Click& c, int base) {
            if (nextOff || c.down || !c.robot || !c.changed || c.wave) return Go::Next;
            if (!c.p2 && !g_p2.active && !buf.train && !buf.lowLatency && base < c.horizon) {
                if (int lift = robotLift(c.layer, c.p1, std::max(buf.releaseShift, 0), c.most); lift > 0) {
                    noteSave(c.layer, lift);
                    clickSaved(lift, -1, false);
                    say("SAVED release +{}t ({:g}f)  the jump is too low for the orb on its way: the button stays down a little longer", lift, lift * TICK);
                    buf.releaseShift = 0;
                    return save(c, Who::Robot, lift, "a little higher, so you reach the orb on the way");
                }
            }
            if (buf.releaseShift <= 0) return higher(c, 0, base, base);
            int keep = buf.releaseShift;
            buf.releaseShift = 0;
            SimEnd e;
            int ret = simulateOrbs(c.layer, c.p1, c.p2, c.dual, keep, false, c.horizon, -1, c.horizon, &e);
            if (e != SimEnd::StopSearch) ret = liveOn(c.layer, c.p1, c.p2, c.dual, keep, false, c.horizon, -1, ret);
            if (buf.explain) say("robot release: +{}t like its press lives {}t, right now {}t", keep, ret, base);
            // (both counted from now: living 57t after a wait of 8t is the same crash as living 65t without it, and then your hold decides)
            if (!(ret >= c.horizon || (base < c.horizon && keep + ret >= base - st(2)) || buf.simAborted)) return Go::Next;
            if (Go go = higher(c, keep, ret, base); go != Go::Next) return go;
            return save(c, Who::Robot, keep, "as late as its press was: your hold stays as long as you made it");
        }

        // ---- 3. the timing found by the search inside the click
        struct Found {
            int k = 0, lives = 0;
            bool memory = false, effort = false, robust = false;
            int window = -1;
        };

        void searchAll(Click& c, Brain const& brain, int base, int needed, int learned, Found& f) {
            if (learned > 0 && learned <= c.most && !(c.wave && buf.waveV46)) {
                SimEnd e;
                int ret = brain.score(c, learned, needed, &e);
                if (ret >= needed) {
                    f.k = learned;
                    f.lives = ret;
                    f.memory = true;
                }
            }
            // LEDGE FIRST: the safe timing of a ledge jump is at the edge, often 1-2 ticks wide; the normal search steps over long windows
            // in bigger strides and can step over it. The last ticks on the platform are tried one by one first.
            if (f.k <= 0 && c.ledge && !buf.simAborted) {
                int edge = std::min(clickLedgeTicks, c.most);
                for (int k = edge; k >= std::max(1, edge - st(10)) && !clickOverTime(); --k) {
                    SimEnd e;
                    int ret = brain.score(c, k, needed, &e);
                    if (e == SimEnd::StopSearch) break;
                    if (ret < needed) continue;
                    f.k = k;
                    f.lives = ret;
                    say("ledge: jump at +{}t, {}t before the edge", k, clickLedgeTicks - k);
                    break;
                }
            }
            if (f.k <= 0) f.k = brain.search(c, base, &f.lives);
        }

        // Best effort: nothing survives the whole look-ahead (the next clicks of a sequence are unknown to the ghost),
        // but one timing still lives clearly longer than your own click. Take it, on the LAST frame of its window.
        // A best-effort save is a GUESS (the ghost does not know your next click), so it may only move a click a little and only
        // when the crash is close: 5 USKC logs showed a press held 44 to 48 ticks (11 frames) for a crash 38 to 45 ticks away that
        // no timing avoids ("lives 55t longer" = the same crash at the same time), and the click right before the wave portal died
        // of it. Longer moves need a save that survives the whole look-ahead.
        void bestEffort(Click& c, Brain const& brain, int base, bool patient, Found& f) {
            int cap = std::min(c.most, st(24));
            bool tooFar = dbgBestK > cap || base > st(32);
            if (f.k > 0 || !buf.bestEffort || (!c.down && !c.robot) || c.wave || c.ship || buf.train || c.most <= 0 || base >= c.horizon || dbgBestK <= 0 ||
                dbgBestRet < base + st(8) || buf.simAborted) return;
            if (tooFar && buf.explain) say("best effort not used: +{}t is a long move for a guess and the crash is {}t away, your click goes through as you made it", dbgBestK, base);
            if (tooFar || patient) return;
            int bestK = dbgBestK, bestRet = dbgBestRet;
            for (int j = bestK + 1; j <= std::min(cap, bestK + st(buf.light ? 3 : 8)) && !clickOverTime(); ++j) {
                SimEnd e;
                int r = brain.score(c, j, c.horizon, &e);
                if (e == SimEnd::StopSearch || r < bestRet) break;
                bestK = j;
                bestRet = r;
            }
            f.k = bestK;
            f.lives = bestRet;
            f.effort = pathBestEffort = true;
        }

        Go noSave(Click& c, int base) {
            if (buf.explain && c.dual && c.p2 && !c.wave && !buf.simAborted && !clickOverTime()) {
                // DUAL: which icon is the one that dies? Each one alone, with your timing (only for the log, the decision is made)
                auto modeName = [](PlayerObject* p) {
                    return p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball" : p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
                };
                SimEnd firstEnd, secondEnd;
                int firstLife = simulateOrbs(c.layer, c.p1, nullptr, false, 0, c.down, c.horizon, c.hold, c.horizon, &firstEnd);
                int secondLife = simulateOrbs(c.layer, c.p2, nullptr, false, 0, c.down, c.horizon, c.hold, c.horizon, &secondEnd);
                say("dual: P1 {} lives {}t, P2 {} lives {}t on their own (together {}t, look {}t)", modeName(c.p1), firstLife, modeName(c.p2), secondLife, base, c.horizon);
            }
            if (studio.funAny) {
                fun.lastWhy = crashFixed ? "same crash at any timing"
                    : clickMs() > buf.budgetMs ? fmt::format("time ran out at +{}t", dbgBestK)
                    : c.most <= 0 ? "max delay 0"
                    : fmt::format("no delay up to +{}t works", static_cast<int>(std::lround(c.most / stepScale())));
                fun.lastWhyTick = tickCount;
                fun.verdict = "no save: " + fun.lastWhy;
                fun.verdictTick = tickCount;
            }
            buf.lastNoSaveTick = tickCount;
            clickNoSave(crashFixed && base < st(30));
            buf.lastNoSaveEdge = dbgBestK > 0 && dbgBestK >= c.most - st(1) && dbgBestRet > base + st(4);
            char const* why = !crashFixed ? "" : base < st(30) ? " - too late: waiting only makes it crash sooner" : " - same crash at any timing (next obstacle)";
            say("no save: {} dies in {}t (max {}t, best +{}t -> {}t of {}){}{}", edgeName(c), base, c.most,
                dbgBestK, dbgBestRet, c.horizon, buf.simAborted ? " - the click budget ran out mid-prediction (raise it or use a faster preset)" : "", why);
            return let(c, whoOf(c), fmt::format("it dies in {}t at any timing up to +{}t{}", base, c.most, why));
        }

        // THE SAFE WINDOW. How many timings around the save also survive: it says what kind of timing this is (a 1-tick window
        // is a 240 fps frame perfect, 2 ticks a 120 fps one...) and lets a precise click be placed in the middle of it instead of
        // on its first tick. The window is measured both ways (the search does not always try the delays in order).
        void centre(Click& c, Brain const& brain, int needed, Found& f) {
            bool want = ((studio.centerSaves || c.doubts) && c.groundPress) || (clickWantsCentre() && !c.wave && !c.shipEdge);
            bool measure = clickFpCare() && !c.wave;
            if ((!want && !measure) || f.memory || f.effort || f.k <= 0 || (buf.light && clickMs() >= buf.budgetMs * 0.35)) return;
            int span = st(buf.light ? 4 : 8), last = f.k, from = f.k;
            auto fits = [&](int k, int* ret = nullptr) {
                SimEnd e;
                int lives = brain.score(c, k, needed, &e);
                if (ret) *ret = lives;
                return e != SimEnd::StopSearch && lives >= needed;
            };
            for (int k = f.k + 1; k <= f.k + span && !clickOverTime() && fits(k); ++k) last = k;
            for (int k = f.k - 1; k >= 1 && k >= f.k - span && !clickOverTime() && fits(k); --k) from = k;
            if (!clickOverTime() && last < f.k + span && from > f.k - span) f.window = last - from + 1;
            int room = std::min(last, c.most) - from;
            if (want && room >= 2) {
                int pick = from + std::min(room / 2, st(4)), ret = 0;
                if (pick != f.k && fits(pick, &ret)) {
                    say("centred in the safe window: +{}t -> +{}t (window +{}t..+{}t{})", f.k, pick, from, last,
                        clickNow >= 0 ? fmt::format(", {}", clickName(clickNow)) : std::string());
                    f.k = pick;
                    f.lives = ret;
                }
            }
            if (int tag = clickWindowTag(f.window); tag >= 0 && buf.explain) {
                say("timing: {} ({} tick{} of +{}t..+{}t survive)", clickName(tag), f.window, f.window == 1 ? "" : "s", from, last);
            }
        }

        // does it also live a little to the left and to the right? If not: the next one that does
        void robust(Click& c, Brain const& brain, int needed, Found& f) {
            if (f.effort || !(buf.robustSaves || c.doubts || clickWantsRobust()) || (c.wave && buf.waveV46)) return;
            float shift = std::max(0.3f, 0.5f * (311.58f / 240.f) * (std::abs(c.p1->m_playerSpeed) / 0.9f));
            auto steady = [&](int k) {
                for (float off : { shift, -shift }) {
                    if (clickOverTime()) return false;
                    buf.ghostShiftX = off;
                    SimEnd e;
                    int ret = brain.score(c, k, needed, &e);
                    buf.ghostShiftX = 0.f;
                    if (ret < needed) return false;
                }
                return true;
            };
            if (clickMs() >= buf.budgetMs || steady(f.k)) return;
            for (int k = f.k + 1; k <= std::min(c.most, f.k + st(3)) && !clickOverTime(); ++k) {
                SimEnd e;
                int ret = brain.score(c, k, needed, &e);
                if (ret < needed || !steady(k)) continue;
                f.k = k;
                f.lives = ret;
                f.robust = true;
                return;
            }
        }

        // would the waiting change which orb the click uses?
        bool otherOrb(Click& c, Found const& f) {
            if (!buf.orbSafety || !buf.smart || !c.down || c.wave || c.ship || f.k <= 0 || clickOverTime()) return false;
            auto ringOf = [&](int delay) {
                bool previous = buf.orbClick;
                buf.orbClick = false;
                SimEnd e;
                simulate(c.layer, c.p1, c.p2, c.dual, delay, true, st(10), c.hold, st(10), &e);
                buf.orbClick = previous;
                return buf.firstUsedRing;
            };
            RingObject* now = ringOf(0);
            RingObject* later = clickOverTime() ? now : ringOf(f.k);
            if (later == now) return false;
            say("orb safety: the +{}t save is dropped, it would {} (your own click {})", f.k,
                later ? (now ? "use a different orb" : "use an orb your click does not use") : "miss the orb your click hits", now ? "hits an orb" : "uses none");
            return true;
        }
    }

    Go stage::judge(Click& c) {
        c.waveJudge = c.wave && !buf.waveV46;
        c.robotPress = c.down && c.robot && !c.wave && buf.robotSmart;
        c.spiderPress = c.down && c.spider && !c.wave && !c.robotPress && buf.spiderSmart;
        c.flap = c.down && !c.wave && !c.ship && ((c.ufo && buf.ufoSmart) || (c.swing && buf.swingSmart));
        c.shipEdge = c.ship && !c.wave;
        c.groundPress = c.down && !c.flyer && !c.robot && !c.spider && !c.wave;
        // (robot: with your own hold. Another hold that would live is no reason to let the press through as it is)
        c.ownHold = !nextOff && c.robotPress && c.changed && (nextNow.hold > 0 || robotHold.pick(-1, 50) > 0);
        airGoal = -1;
        Brain const& brain = brainOf(c);
        Who const who = whoOf(c);

        Look l;
        if (!firstLook(c, brain, l)) return let(c, who, "no time to look at your next click: it stays as you made it");
        if (buf.simAborted) {
            if (buf.explain) say("pass {}: the click budget ran out while predicting ({:.1f} ms of {:.1f}), the input stays yours", c.down ? "press" : "release", clickMs(), buf.budgetMs);
            return pass(c, who, "no time left to look at it: it stays as you made it");
        }
        sayKiller(c, l.base);
        if (c.down && !c.wave && !c.ship && !buf.train && c.most > 0) {
            std::string why;
            int own = c.robot ? robotHold.pick(st(20), 50) : (c.hold > 0 ? c.hold : st(6));
            int k = routeGuidedPress(c.layer, c.p1, c.p2, c.dual, c.most, own, &why);
            if (buf.simAborted) k = -1;
            if (k == 0) return let(c, Who::Route, why);
            if (k > 0) {
                noteSave(c.layer, k);
                clickSaved(k, -1, false);
                say("SAVED {} +{}t ({:g}f)  route: {}", edgeName(c), k, k * TICK, why);
                return save(c, Who::Route, k, why);
            }
        }
        if (l.base >= c.horizon) return lives(c, brain);

        // THE HOLD SEARCH (engine_hold.cpp): cube, ball, robot, spider and duals of them. A run that ends before the icon stands is a real
        // death of this press, however far away it is, so none of the shortcuts for "the next obstacle" below apply to it.
        bool flapPress = !nextOff && c.flap && buf.rapid < buf.spamStreak && !c.ship;
        bool patient = !holdOff && c.down && c.changed && buf.smart && !c.wave && ((!c.flyer && !c.flap) || flapPress) && !g_p2.active && !buf.train &&
            !buf.lowLatency && (c.cubeSpam <= 0 || c.spamJump) && !l.usesOrb && !c.quickDouble && !(buf.avoidMovers && !buf.predictMovers && buf.sawMover);
        bool longRange = !patient && studio.longBypass && c.groundPress && c.most >= st(48);
        longDelayBypass = longRange;
        if (longRange && !buf.perfMode && tickCount >= watchdogUntil) buf.budgetMs = std::max(buf.budgetMs, std::min(buf.userBudget * 1.25, 10.0));
        // A crash far away (99 of 130 ticks) is almost always the NEXT obstacle, which your next click handles: searching all the
        // delays for it only costs 15 ms per click (the LAG click lines of 1.40.5) and finds nothing. A short, cheap look instead.
        if (!patient && c.groundPress && l.base >= st(70) && !buf.simAborted) {
            buf.budgetMs = std::min(buf.budgetMs, 5.0);
            c.most = std::min(c.most, st(24));
        }
        if (!patient && !longRange && c.groundPress && buf.lateCrash > 0 && l.base >= st(buf.lateCrash) && buf.baseTouchedDown) {
            return let(c, who, fmt::format("it crashes only at {}t, after the jump would land (late crash rule)", l.base));
        }
        int slice = sliceOf(c.p1);
        if (patient ? holdSpotBroken(slice) : memorySaysSkip(slice)) {
            say("memory: saves here failed before, input left alone");
            decided(c.layer, c.p1, c.p2, c.dual, 0, c.down, c.horizon, c.hold);
            pending.skipped = true;
            return pass(c, who, "saves failed at this place before, it is left alone");
        }
        crashFixed = false;
        if (Go go = keepHold(c, l.base); go != Go::Next) return go;

        int needed = (c.groundPress || c.robotPress || c.flap || (!c.down && c.robot)) ? c.horizon : std::min(c.horizon, l.base + st(12));
        int learned = memoryDelay(slice, c.down);
        // (your own press here on the way of the practice fix is looked at first)
        if (patient && c.down && !c.dual) if (int own = pfix::pressNear(c.p1, true).press; own > 0 && own <= c.most) learned = own;
        if (c.airPick > 0) learned = c.airPick;
        if (patient) {
            HoldRequest r;
            r.dual = c.dual;
            r.robot = c.robotPress;
            r.spider = c.spiderPress;
            r.flaps = flapPress;
            r.fallback = l.otherHold || l.flapWish || l.steadyWish;
            r.centre = studio.centerSaves || c.doubts || clickWantsCentre();
            r.grow = clickLedgeHoldOn();
            r.doomed = l.doomed;
            r.maxDelay = c.most;
            r.horizon = c.horizon;
            r.releaseAfter = c.hold;
            r.base = l.base;
            r.early = c.early;
            r.slice = slice;
            r.learned = learned;
            r.tag = c.tag;
            holdWho = who;
            if (holdStart(c.layer, c.p1, c.p2, r) == HoldResult::Held) return held(who, l.wish() ? "a safer moment is close by: it waits for it" : fmt::format("it dies in {}t as made: it waits for the moment that lives", l.base));
        }
        if (l.wish()) {   // nothing suits it better: it goes through as you made it
            clickPassed();
            if (c.down && c.idle && !c.dual) airClick(true);
            return let(c, who, "nothing better close by: it goes out as you made it");
        }

        struct EffortReset {
            ~EffortReset() { pathBestEffort = false; }
        } effortReset;
        Found f;
        if (!patient) searchAll(c, brain, l.base, needed, learned, f);
        bestEffort(c, brain, l.base, patient, f);
        if (f.k <= 0) return noSave(c, l.base);
        centre(c, brain, needed, f);
        robust(c, brain, needed, f);
        if (buf.avoidMovers) {
            buf.trackMovers = true;
            SimEnd e;
            simulateOrbs(c.layer, c.p1, c.p2, c.dual, f.k, c.down, c.horizon, c.hold, c.horizon, &e);
            buf.trackMovers = false;
        }
        if (buf.avoidMovers && !buf.predictMovers && buf.sawMover) return let(c, who, fmt::format("moving objects ahead: the +{}t save is skipped", f.k));
        if (otherOrb(c, f)) return let(c, who, "waiting would change which orb it uses");
        if (trainInstead(c.layer, f.k, c.down, c.flap && c.swing ? "swing" : "")) return let(c, Who::You, "training: only shown, not moved");

        if (c.robotPress) c.hold = robotUsedHold;
        noteSave(c.layer, f.k);
        clickSaved(f.k, f.window, f.effort);
        say("SAVED {} +{}t ({:g}f)  {}->{}  [max {}]{}{}", edgeName(c), f.k, f.k * TICK, l.base, f.lives, c.most,
            f.effort ? fmt::format("  (best effort: lives {}t longer, not the whole {}t look-ahead)", f.lives - l.base, c.horizon)
            : f.robust ? std::string("  (robust)")
            : f.memory ? std::string("  (memory)")
            : c.waveJudge && marginUsed ? std::string("  +margin")
            : c.robotPress ? fmt::format("  hold {}t", robotUsedHold) : std::string(),
            clickWindowTag(f.window) >= 0 ? fmt::format("  [{}]", clickName(clickWindowTag(f.window))) : std::string());
        decided(c.layer, c.p1, c.p2, c.dual, f.k, c.down, c.horizon, c.hold);
        pathBestEffort = false;
        // the promise ends where the ghost stood: what comes after it is your next click, not this one
        notePrediction(f.lives >= c.horizon && !c.wave && !c.flyer ? std::min(f.lives, simSafeTicks) : f.lives, f.effort, slice);
        return hold(c, who, f.k, fmt::format("it dies in {}t as made, {}t later it lives {}", l.base, f.k, f.lives >= c.horizon ? std::string("the whole look") : fmt::format("{}t", f.lives)));
    }
}
