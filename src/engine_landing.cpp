#include "engine.hpp"
#include "shapes.hpp"

// LANDINGS (v1.0.20), both found on the user's own practice level "2 late jumps":
//   deadEnd         a jump that lands in front of a wall: it stands, so it counted as safe, and ten ticks later it is over
//   landingRelease  a click in the air, let go a few ticks before the landing: nothing jumps at all, and the next spike is the end
//   orbRelease      the same a few ticks before an orb (v1.0.31)
namespace synca {

    namespace {
        int g_airSince = -1;   // the tick of a click made in the air that has not done anything yet
    }

    // The last run stood (simStoodAt) and died soon after (simSafeTicks). 0 = a jump from there still gets it out (or there was no time to look)
    int deadEnd(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int releaseAfter) {
        int stands = simStoodAt, dies = simSafeTicks;
        // (v1.0.31: a landing that is over in the very tick it counts as one was taken for "no time to look" and went out as a safe jump)
        if (stands < 0 || dies < stands || (dies == stands && !wallNow)) return 0;
        bool click = buf.orbClick, portal = buf.ghostHitPortal;
        int usedAt = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        std::vector<int> edges;
        bool out = false;
        int length = dies + st(24);
        int hold = std::clamp(releaseAfter > 0 ? releaseAfter : st(8), 1, std::max(1, stands - st(4)));
        for (int at = std::max(hold + 1, stands - st(dies == stands ? 3 : 1)); at < dies && !out; at += st(2)) {
            if (clickOverTime()) {
                out = true;   // (not finished: nothing is known against it)
                break;
            }
            edges = { hold, at, at + st(8) };
            buf.routeEdges = &edges;
            SimEnd end;
            int lived = simulate(layer, p1, p2, dual, 0, true, length, -1, length, &end);
            buf.routeEdges = nullptr;
            out = lived >= length || buf.ghostHitPortal || buf.simAborted;
        }
        buf.simAborted = false;
        buf.orbClick = click;
        buf.ghostHitPortal = portal;
        buf.orbUsedTick = usedAt;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        simWeak = true;
        return out ? 0 : dies;
    }

    void airClick(bool on) {
        g_airSince = on ? tickCount : -1;
    }

    // every physics tick: once the icon stood, that click has done what it could
    void airTick(PlayerObject* p1) {
        if (g_airSince < 0) return;
        if (!p1 || p1->m_isOnGround || isFlying(p1) || tickCount < g_airSince || tickCount - g_airSince > st(120)) g_airSince = -1;
    }

    // You let go now, after a click in the air that did nothing yet, and the orb it was made for comes in a few ticks: the button has to be down when the
    // icon touches it (v1.0.31). How many ticks should it stay down (0 = none)? Only when letting go now is the end and the orb is the way on.
    int orbRelease(PlayLayer* layer, PlayerObject* p1, int reach) {
        if (!orbKeep || g_airSince < 0 || reach <= 0 || p1->m_isOnGround || isFlying(p1) || p1->m_isDashing || usPerGhostTick() > 25.0) return 0;
        reach = std::min(reach, st(24));
        if (!shapes::orbInReach(layer, p1, nullptr, reach)) return 0;
        auto fly = [&](int wait, int look, SimEnd* end) {
            bool click = buf.orbClick;
            buf.orbClick = false;
            int lives = simulate(layer, p1, nullptr, false, wait, false, look, -1, look, end);
            buf.orbClick = click;
            return lives;
        };
        SimEnd end;
        int touch = fly(reach, reach, &end) > 0 ? buf.orbUsedTick : -1;
        if (buf.simAborted || touch < 0 || touch >= reach) {
            buf.simAborted = false;
            return 0;
        }
        int horizon = st(130), dies = fly(0, horizon, &end);
        bool same = buf.orbUsedTick >= 0;   // (it is used without it as well)
        if (buf.simAborted || same || dies >= horizon || end == SimEnd::StopSearch) {
            buf.simAborted = false;
            return 0;
        }
        // (you usually click again in time for it)
        if (auto next = nextClicksAt(p1, false); next.next > (tapNow ? st(12) : 0) && next.next <= touch) return 0;
        int wait = touch + 2, lives = fly(wait, horizon, &end);
        bool good = !buf.simAborted && buf.orbUsedTick >= 0 && lives >= std::min(horizon, dies + st(24));
        buf.simAborted = false;
        if (!good) return 0;
        g_airSince = -1;
        say("SAVED release +{}t ({:g}f)  you let go {}t before the orb: the button stays down until it is used (without it: dead {}t from now)", wait, wait * TICK, touch, dies);
        return wait;
    }

    // THE ROBOT LETS GO A LITTLE TOO EARLY (v1.0.31). The jump ends in the spikes, just below an orb that a few more ticks of hold would have reached. "keep" is
    // the wait its press gives it anyway. Returns how long the button should stay down (0 = leave it): only when the orb is out of reach as it is, stays in reach
    // for a few ticks with that hold, and a click on it lives.
    int robotLift(PlayLayer* layer, PlayerObject* p1, int keep, int most) {
        if (!robotLiftOn || nextOff || !p1->m_isRobot || p1->m_isOnGround || p1->m_isDashing || usPerGhostTick() > 25.0 || clickOverTime()) return 0;
        most = std::min(most, keep + st(10));
        if (most <= keep || !shapes::orbInReach(layer, p1, nullptr, st(120))) return 0;
        bool click = buf.orbClick, after = buf.orbAfterFirst, portal = buf.ghostHitPortal, weak = simWeak;
        int usedAt = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        buf.orbClick = buf.orbAfterFirst = false;
        std::vector<int> edges;
        auto fly = [&](int wait, int length, bool tap) {
            SimEnd end;
            buf.routeEdges = &edges;
            if (!tap) edges.clear();
            int lives = simulate(layer, p1, nullptr, false, wait, false, length, -1, length, &end);
            buf.routeEdges = nullptr;
            return end == SimEnd::StopSearch || buf.simAborted ? -1 : lives;
        };
        int pick = 0, look = st(120), alone = fly(keep, look, false);
        if (alone >= 0 && alone < look && buf.firstOrbTick < 0) {
            for (int wait = keep + st(2); wait <= most && !clickOverTime(); wait += st(2)) {
                int lives = fly(wait, look, false);
                if (lives < 0) break;
                int from = buf.firstOrbTick, to = std::max(buf.firstRingLeave, from);
                if (from < 0 || to - from < st(5)) continue;
                int at = from + (to - from) / 2;
                edges = { at, at + st(6) };
                int length = std::max(at - wait + st(45), lives + st(20));
                if (fly(wait, length, true) < length) continue;
                pick = wait;
                break;
            }
        }
        buf.simAborted = false;
        buf.orbClick = click;
        buf.orbAfterFirst = after;
        buf.ghostHitPortal = portal;
        buf.orbUsedTick = usedAt;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        simWeak = weak;
        return pick;
    }

    // You let go now. How many ticks should the button stay down (0 = none)? Only when all of this is true: the click was made in the air and did
    // nothing yet, the landing is close, without a jump there it is over soon after, and with the jump right on the landing it is not.
    int landingRelease(PlayLayer* layer, PlayerObject* p1, int reach) {
        bool air = g_airSince >= 0;
        g_airSince = -1;
        if (!air || reach <= 0 || p1->m_isOnGround || isFlying(p1) || p1->m_isRobot || p1->m_isSpider || p1->m_isBall || p1->m_isDashing) return 0;
        if (usPerGhostTick() > 25.0) return 0;
        reach = std::min(reach, st(32));   // (however long the delays are set: a button that stays down for longer than this feels stuck)
        auto next = nextClicksAt(p1, false);
        std::vector<char> ground;
        int look = std::min(reach, st(48)) + st(72);
        bool click = buf.orbClick;
        buf.orbClick = false;
        buf.recordGround = &ground;
        buf.runOn = true;
        SimEnd end;
        int dies = simulate(layer, p1, nullptr, false, 0, false, look, -1, look, &end);
        buf.recordGround = nullptr;
        buf.runOn = false;
        buf.orbClick = click;
        if (buf.simAborted || buf.ghostHitPortal || end == SimEnd::StopSearch || dies >= look) {
            buf.simAborted = false;
            return 0;
        }
        int lands = -1;
        for (size_t t = 0; t < ground.size() && lands < 0; ++t) if (ground[t]) lands = static_cast<int>(t);
        if (lands < 0 || lands >= reach || dies - lands > st(60)) return 0;
        // (you usually click again before that: this one was only a tap. v1.0.31: but a usual click that is due right now is the one you just made, too early)
        if (next.next > (tapNow ? st(12) : 0) && next.next < dies) return 0;
        int wait = lands + 2;
        simLookOn = st(24);
        int horizon = st(150);
        int lives = simulate(layer, p1, nullptr, false, wait, false, horizon, -1, horizon, &end);
        simLookOn = 0;
        bool good = !buf.simAborted && end != SimEnd::StopSearch && lives >= horizon && !simWeak;
        buf.simAborted = false;
        if (!good) return 0;
        say("SAVED release +{}t ({:g}f)  you let go {}t before the landing: the button stays down until you land, or nothing jumps (dead {}t from now)", wait, wait * TICK, lands, dies);
        return wait;
    }
}