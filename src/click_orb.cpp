#include "click.hpp"
#include "shapes.hpp"
#include "spam.hpp"

// ORBS, in every gamemode: a press that came before the orb waits until it gets it. (alignOrb: engine_next.cpp and engine_search.cpp; the wait itself is
// the hold search of engine_hold.cpp)

namespace synca {

    // you touch one right now: that click is never moved
    Go stage::touchingOrb(Click& c) {
        if (!buf.orbSafety || !buf.orbSafetyTouching || !c.down || !buf.queue.empty() || pathFollowActive() || spam::driving()) return Go::Next;
        auto on = [](PlayerObject* p) { return p && p->m_touchingRings && p->m_touchingRings->count() > 0; };
        if (!on(c.p1) && !on(c.p2)) return Go::Next;
        buf.sinceInput = 0;
        return pass(c, Who::Orb, "you are touching an orb, a click on an orb is never moved");
    }

    Go stage::orbs(Click& c) {
        // A DOUBLE CLICK (a press within 14 ticks of your previous press) is never held for an orb: the second click of a double
        // click is yours, it is not the orb click the alignment goes looking for
        int lastGap = c.down && c.changed ? yourLastPressGap() : -1;
        c.quickDouble = lastGap > 0 && lastGap <= st(14);
        // ORB SPAM (2.0): inside a chain of orbs a quick double click IS the orb spam: it may be aligned
        // v1.0.12: "the level has two orbs somewhere" counted as a chain. Now: a chain right here, or a press that does nothing without the orb
        // (a cube, ball, robot or spider in the air)
        auto idle = [](PlayerObject* p) { return !isFlying(p) && !p->m_isOnGround && !p->m_isDashing; };
        c.idle = !nextOff && idle(c.p1) && (!c.p2 || idle(c.p2));
        if (c.quickDouble && buf.orbAlign && studio.spamOrbs && shapes::orbSpamAllowed(c.layer, c.p1, c.p2, c.most, c.idle)) c.quickDouble = false;
        if (c.quickDouble && buf.explain && buf.orbAlign) say("orb: double click ({}t after your last press), not held for an orb", lastGap);
        // ORB SPAM: no orb within reach = no ghost probe for this press (it ran on every airborne press); with an orb in reach it also works in wave and ship; the last orb of a chain looks further past it (post-orb direction)
        // v1.0.12 HOW LONG IT MAY WAIT: a press that does nothing by itself up to the window of the orb (Orbs page, 240 ticks at most), every other
        // press (a flap, a jump from the ground, a wave) only as long as its gamemode allows
        int reach = std::max(c.most, st(std::clamp(buf.orbWindow, 1, nextOff ? 120 : ORB_MAX_TICKS)));
        int most = c.idle ? reach : c.most;
        if (c.idle) reach = std::max(reach, st(studioOrbWaitMost()));
        else if (!nextOff) reach = c.most;
        // v1.0.23: a ship, a wave, a UFO or a swing flies on while its click waits. For an orb a few ticks away that is fine; a ship held back 30 ticks
        // for the next orb was in the wall long before.
        if (!nextOff && (isFlying(c.p1) || (c.p2 && isFlying(c.p2)))) reach = most = std::min(reach, st(8));
        if (!c.down || !buf.orbAlign || !buf.smart || c.quickDouble || (c.grounded && !buf.orbAlignGround) || !shapes::orbInReach(c.layer, c.p1, c.p2, reach)) return Go::Next;

        int landed = 0, look = c.horizon + shapes::orbExtraLook(c.layer, c.p1, nextOff ? st(40) : reach);
        orbEarly = c.early;
        holdWho = Who::Orb;
        int slice = sliceOf(c.p1);
        int k = memorySaysSkip(slice) ? 0 : alignOrb(c.layer, c.p1, c.p2, c.dual, look, c.hold, memoryDelay(slice, true), most, &landed, c.idle ? reach : 0);
        if (k < 0) return held(Who::Orb, "too early for the orb: it waits for it");   // the search goes on (engine_hold.cpp)
        if (buf.simAborted || k == 0) return Go::Next;
        if (trainInstead(c.layer, k, c.down, "orb")) return let(c, Who::You, "training: only shown, not moved");
        say("ORB {} +{}t ({:g}f) -> {}t", buf.orbWasTiming ? "timing" : "press", k, k * TICK, landed);
        noteSave(c.layer, k);
        clickSaved(k, -1, false);
        return save(c, Who::Orb, k, buf.orbWasTiming ? "a better moment on the orb" : "too early for the orb: it goes out when it gets it");
    }
}
