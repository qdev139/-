#include "click.hpp"
#include "practice_fix.hpp"

// THE CUBE (and every release that belongs to no other gamemode). A jump is good when the cube lands and stands there with a way on: a landing in front of
// a wall is no landing (engine_landing.cpp). The search itself is shared: click_judge.cpp, engine_hold.cpp.

namespace synca {

    namespace {
        // IT LANDS, BUT WHERE? (v1.0.20) A landing counted as safe the moment the icon stood. In front of a wall that is no landing: a jump two frames
        // later would have made it onto the block. Such a press gets the search like one that dies.
        void first(Click& c, Look& l) {
            bool ground = !nextOff && c.down && c.changed && !c.dual && buf.smart && !buf.train && !buf.lowLatency && !g_p2.active && (c.cubeSpam <= 0 || c.spamJump) &&
                !isFlying(c.p1) && !c.p1->m_isRobot && !c.p1->m_isSpider && !c.p1->m_isBall && !c.wave && usPerGhostTick() <= 25.0;
            if (ground) simLookOn = st(24);
            l.base = plainScore(c, 0, c.horizon, &l.end);
            simLookOn = 0;
            buf.captureKiller = false;
            if (!ground || l.base < c.horizon || !simWeak || buf.ghostHitPortal || buf.simAborted || l.end == SimEnd::StopSearch) return;
            int lives = simSafeTicks;
            // (v1.0.31: a jump would get it out, but yours usually comes long after that)
            bool late = spamJumps && nextNow.next > lives + st(10);
            if (!late && deadEnd(c.layer, c.p1, c.p2, c.dual, c.hold) <= 0) return;
            l.doomed = true;
            l.base = std::min(lives, c.horizon - 1);
            if (buf.explain) say("it lands and dies {}t after the press, {}: is there a better moment?", lives,
                late ? fmt::format("your next click usually comes {}t after it", nextNow.next) : std::string("and no jump gets it out of there"));
        }
    }
    Brain const CUBE { Who::Cube, plainScore, plainSearch, first };

    // the practice fix for the cube (practice_fix.cpp)
    Go stage::practiceCube(Click& c) {
        auto* p = c.p1;
        if (!c.down || !c.changed || isFlying(p) || p->m_isBall || p->m_isRobot || p->m_isSpider || rejudging || c.dual || c.p2 || c.wave || c.ship || g_p2.active || buf.train ||
            buf.lowLatency || !buf.smart || nextOff || c.cubeSpam > 0) return Go::Next;
        int k = pfix::pressWait(c.layer, p, c.most);
        if (k <= 0) return Go::Next;
        noteSave(c.layer, k);
        clickSaved(k, -1, false);
        say("SAVED press +{}t ({:g}f)  practice fix: it waits for its place on your way", k, k * TICK);
        return save(c, Who::Practice, k, "its place on your way");
    }

    // you let go just before the orb or the landing: the jump you wanted never comes. The button stays down until then (engine_landing.cpp)
    Go stage::letGoEarly(Click& c) {
        if (c.wave || c.down || c.ship || c.p1->m_isDashing || (c.p2 && c.p2->m_isDashing)) return Go::Next;
        if (c.changed && !c.p2 && !rejudging && !g_p2.active && !buf.train && !buf.lowLatency && buf.smart && buf.orbAlign && !nextOff) {
            int wait = orbRelease(c.layer, c.p1, st(24));
            if (wait > buf.releaseShift) {
                buf.releaseShift = 0;
                noteSave(c.layer, wait);
                return hold(c, Who::Orb, wait, "you reach the orb in a moment: the button is still down then");
            }
        }
        if (c.robot) return Go::Next;
        if (buf.releaseShift > 0) {
            int keep = buf.releaseShift;
            buf.releaseShift = 0;
            verdict(judgedId, whoOf(c), keep, "as late as its press was", true);
            buf.shift = keep;
            queueInput(keep, false);
            return Go::Hold;
        }
        if (c.changed && !c.p2 && !rejudging && !g_p2.active && !buf.train && !buf.lowLatency && buf.smart && !nextOff) {
            int wait = landingRelease(c.layer, c.p1, st(combinedTicks(c.p1, c.p2)));
            if (wait > 0) {
                noteSave(c.layer, wait);
                return hold(c, whoOf(c), wait, "you land in a moment: the jump you wanted still comes");
            }
        }
        return pass(c, whoOf(c), "a release changes nothing here");
    }
}
