#include "engine.hpp"
#include "wait_tape.hpp"
#include "practice_fix.hpp"
#include "air_way.hpp"
#include <array>
#include <functional>
#include <deque>

// YOUR NEXT CLICKS. The ghost used to press once and then never again: whatever stood further on counted as a death of this click, so a good
// click was held back or not let through at all. Here Sora learns, for every place in a level where you press, how long you hold and when your
// next clicks come. The judging (engine_hold.cpp, alignOrb, the swing and UFO search) lets the ghost play them.

namespace synca {

    namespace {
        constexpr float REACH = 40.f;   // units around a place where you pressed before
        constexpr int EDGES = 5;        // release, next press, its release, the press after it, its release

        struct Spot {
            float x = 0.f;
            int count = 0;
            std::array<int, EDGES> at {};   // ticks after the press
        };
        struct Open {
            int slice = 0, tick = 0, edges = 0;
        };
        std::unordered_map<int, Spot> g_places;
        std::vector<Open> g_open;
        std::string g_level;
        int g_lastTick = -1000000;
        float g_lastX = 0.f;

        int sliceAt(float x) { return static_cast<int>(std::floor(x / REACH)); }

        Spot const* placeAt(float x) {
            Spot const* best = nullptr;
            float reach = REACH;
            for (int s = (sliceAt(x) - 1) * 4; s < (sliceAt(x) + 2) * 4; ++s) {
                auto it = g_places.find(s);
                if (it == g_places.end() || it->second.count == 0) continue;
                float away = std::abs(it->second.x - x);
                if (away < reach) {
                    reach = away;
                    best = &it->second;
                }
            }
            return best;
        }
    }

    static std::deque<int> g_presses;
    int yourUsualGap() {
        if (g_presses.size() < 2) return -1;
        return (g_presses.back() - g_presses.front()) / static_cast<int>(g_presses.size() - 1);
    }

    void nextForget() {
        g_presses.clear();
        g_places.clear();
        g_open.clear();
        g_lastTick = -1000000;
    }

    // every real click of yours (the moment you made it, not the moment the game got it)
    void nextEdge(PlayerObject* p1, bool down) {
        if (g_level != memoryKey) {
            g_level = memoryKey;
            nextForget();
        }
        float x = p1->getPositionX();
        if (tickCount < g_lastTick || x < g_lastX - 5.f) g_open.clear();   // a new attempt
        g_lastTick = tickCount;
        g_lastX = x;
        for (size_t i = 0; i < g_open.size();) {
            auto& o = g_open[i];
            int ago = tickCount - o.tick;
            bool expected = (o.edges % 2 == 0) == !down;
            if (ago > st(300) || o.edges >= EDGES || !expected) {
                g_open.erase(g_open.begin() + static_cast<long>(i));
                continue;
            }
            auto& place = g_places[o.slice];
            size_t n = static_cast<size_t>(o.edges++);
            bool same = place.count > static_cast<int>(n) && std::abs(place.at[n] - ago) <= st(20);
            if (same) place.at[n] = (place.at[n] + ago + 1) / 2;
            else {
                place.at[n] = ago;
                place.count = static_cast<int>(n) + 1;   // you play it differently now: what came after it is not known any more
            }
            ++i;
        }
        if (!down) return;
        if (!g_presses.empty() && (tickCount < g_presses.back() || tickCount - g_presses.back() > st(300))) g_presses.clear();
        g_presses.push_back(tickCount);
        if (g_presses.size() > 5) g_presses.pop_front();
        if (g_places.size() > 6000) nextForget();
        // (v1.0.28: two clicks close behind each other had one place together, the second one wrote over what comes after the first one)
        int key = sliceAt(x) * 4, before = 0;
        if (nextApart) for (auto const& o : g_open) if (o.slice >= key && o.slice < key + 4) ++before;
        key += std::min(before, 3);
        auto& place = g_places[key];
        place.x = place.count > 0 ? (place.x + x) * 0.5f : x;
        g_open.push_back({ key, tickCount, 0 });
    }

    static NextClicks fromYou(PlayerObject* p1, bool down);
    // what you usually do after a press made here (or, for a release, after the press it belongs to). The ticks count from now; next = -1: not known
    NextClicks nextClicksAt(PlayerObject* p1, bool down) {
        // (locked: one other try does not change what you do here)
        if (auto way = nextOff || !p1 ? pfix::Next {} : pfix::lockedNear(p1, down); way.next >= 0) {
            NextClicks locked;
            locked.stamp = tickCount;
            locked.hold = way.hold;
            locked.next = way.next;
            locked.nextHold = way.nextHold;
            locked.second = way.second;
            // (v1.0.28: a try in which one click waited into the next one was locked with one click less. The clicks you really make know better)
            if (nextApart) if (auto own = fromYou(p1, down); own.next > 0 && own.next < locked.next - st(12)) return own;
            return locked;
        }
        auto out = fromYou(p1, down);
        if (out.next >= 0 || nextOff || !p1) return out;
        // not seen since you opened the level: the way of the practice fix knows it
        auto way = pfix::pressNear(p1, down);
        if (way.next < 0) return out;
        if (out.hold < 0) out.hold = way.hold;
        out.next = way.next;
        out.nextHold = way.nextHold;
        out.second = way.second;
        return out;
    }
    static NextClicks fromYou(PlayerObject* p1, bool down) {
        NextClicks out;
        out.stamp = tickCount;
        if (nextOff || !p1) return out;
        if (!down) {
            if (g_open.empty()) return out;
            auto const& o = g_open.back();
            auto it = g_places.find(o.slice);
            if (it == g_places.end() || it->second.count < 2) return out;
            out.next = it->second.at[1] - (tickCount - o.tick);
            if (it->second.count > 2) out.nextHold = it->second.at[2] - it->second.at[1];
            if (it->second.count > 3) out.second = it->second.at[3] - (tickCount - o.tick);
            return out;
        }
        auto const* place = placeAt(p1->getPositionX());
        if (!place) return out;
        float dx = std::max(0.2f, std::abs(buf.tickDx) > 0.05f ? std::abs(buf.tickDx) : (311.58f / 240.f) * (std::abs(p1->m_playerSpeed) / 0.9f));
        int off = static_cast<int>(std::lround((p1->getPositionX() - place->x) / dx));   // (you pressed a little earlier or later this time)
        out.hold = place->at[0];
        if (place->count > 1) out.next = place->at[1] - off;
        if (place->count > 2) out.nextHold = place->at[2] - place->at[1];
        if (place->count > 3) out.second = place->at[3] - off;
        return out;
    }

    int airScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold, SimEnd* end) {
        if (nextOff || !(p1->m_isSwing || p1->m_isBird) || buf.simAborted) return -1;
        auto way = air::after(layer, p1, dual, true, delay, air::nextOf(p1, true));
        if (!way.known) return -1;
        *end = SimEnd::Ok;
        flapSoft = false;
        if (!way.half()) return std::min(way.reach, horizon - 1);
        int lived = simulateOrbs(layer, p1, p2, dual, delay, true, horizon, hold, horizon, end);
        if (*end == SimEnd::StopSearch || buf.simAborted || buf.ghostHitPortal) return lived;
        // (dead sooner than the arithmetic says: something is there it does not know)
        bool wrong = lived < horizon && lived < way.alone - st(3);
        if (airGoal >= 0) {
            flapSoft = std::abs(tickCount + delay - airGoal) > 1;   // (one timing is the best one, the others only stand in for it)
            if (wrong && !flapSoft) airGoal = -1;
        }
        else flapSoft = !way.ok();
        return wrong ? lived : horizon;
    }

    // SWING AND UFO: "it lives the next 49 ticks" is not enough between saws, the crash this click leads to often comes later, before you could turn
    // again. A timing is good when there is still a way on after it: your next click where you usually make it, or some click before the crash.
    int flapLive(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold) {
        flapSoft = false;
        if (nextOff || buf.simAborted || clickOverTime()) return horizon;
        bool click = buf.orbClick, after = buf.orbAfterFirst, portal = buf.ghostHitPortal, weak = simWeak;
        int usedAt = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        bool killer = buf.captureKiller;
        buf.captureKiller = false;
        tape::Branches branches;
        int far_ = st(170), tap = hold > 0 ? hold : st(8);
        SimEnd end;
        int lived = simulate(layer, p1, p2, dual, delay, true, far_, hold, far_, &end);
        bool ok = lived >= far_ || buf.ghostHitPortal || buf.simAborted || end == SimEnd::StopSearch;
        bool cut = buf.simAborted;
        if (!ok) {
            std::vector<int> edges;
            int runs = 0;
            // how long the ghost lives (ticks after this press) with the flips in "edges"
            auto play = [&](int length) {
                buf.routeEdges = &edges;
                buf.orbClick = buf.orbAfterFirst = false;
                SimEnd e;
                int got = simulate(layer, p1, p2, dual, delay, true, length, -1, length, &e);
                buf.routeEdges = nullptr;
                buf.orbClick = click;
                buf.orbAfterFirst = after;
                ++runs;
                if (buf.simAborted) cut = true;
                return buf.ghostHitPortal ? length : got;
            };
            // Is there a flip after the one at "last" that gets past the crash at "dies"? Too late: it crashes right after that flip, still falling.
            // Too early: it gets to the other side and crashes there. So the gap is closed in on. deeper: and one more flip after that one.
            std::function<bool(int, int, int)> wayOn = [&](int last, int dies, int deeper) {
                int lo = last + tap + st(3), hi = dies;
                for (int n = 0, at = dies - st(12); n < 7 && hi - lo > 2 && runs < 60 && !cut && !clickOverTime(); ++n) {
                    at = std::clamp(at, lo + 1, hi - 1);
                    int length = std::max(at + st(deeper > 0 ? 130 : 45), dies + st(20));
                    edges.push_back(delay + at);
                    edges.push_back(delay + at + tap);
                    int got = play(length);
                    bool good = got >= length || cut || (deeper > 0 && got >= std::max(at + st(45), dies + st(20)) && wayOn(at, got, deeper - 1));
                    edges.pop_back();
                    edges.pop_back();
                    if (good) return true;
                    (got - at < st(24) ? hi : lo) = at;
                    at = (lo + hi) / 2;
                }
                return cut || clickOverTime();   // (not finished: nothing is known against it)
            };
            edges.push_back(delay + tap);
            int usual = nextNow.next >= 0 ? nextNow.next - (tickCount - nextNow.stamp) - delay : -1;
            // (a little later than usual: a click you make early can wait for that, one you make late cannot be made earlier)
            for (int off : { 8, 14, 22 }) {
                int at = usual + st(off);
                if (ok || usual <= 0 || at <= tap + st(3) || at >= lived || clickOverTime()) continue;
                int length = std::max(at + st(45), lived + st(20));
                edges.push_back(delay + at);
                edges.push_back(delay + at + tap);
                ok = play(length) >= length || cut;
                edges.pop_back();
                edges.pop_back();
            }
            bool yours = ok;
            if (!ok) ok = wayOn(0, lived, 1);
            flapSoft = usual > 0 && ok && !yours && !cut && !clickOverTime();
            // not known where you click next: a timing after which you have as long as you usually take between two clicks
            if (int gap = yourUsualGap(); usual <= 0 && gap > 0 && ok && !cut && !clickOverTime()) flapSoft = lived < std::min(gap * 4 / 3, st(165));
        }
        if (cut) buf.simAborted = false;
        buf.captureKiller = killer;
        buf.ghostHitPortal = portal;
        buf.orbUsedTick = usedAt;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        simWeak = weak;
        return ok ? horizon : std::min(lived, horizon - 1);
    }

    // ROBOT, AN ORB ON THE WAY (v1.0.28). A jump into a green orb: when nothing is known about your next click yet, the ghost clicked the orb on the
    // first tick it touched it or not at all, both died, and the jump was held back into the saw. Here it clicks at different moments of the touch.
    int robotOrbOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int lived) {
        robotByOrb = false;
        if (nextOff || !robotOrb || lived >= horizon || nextNow.next >= 0 || buf.simAborted || clickOverTime()) return lived;
        tape::Branches branches;
        bool click = buf.orbClick, after = buf.orbAfterFirst, portal = buf.ghostHitPortal, weak = simWeak, killer = buf.captureKiller;
        int usedAt = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        buf.orbClick = buf.orbAfterFirst = buf.captureKiller = false;
        std::vector<int> edges;
        int const tap = st(6), usual = nextNow.hold > 0 ? nextNow.hold : robotHold.pick(-1, 50);
        int const look = std::min(horizon, st(120));
        std::vector<int> holds;
        if (usual > 0) holds.push_back(usual);
        else for (int h : { 30, 45, 20 }) holds.push_back(st(h));
        auto play = [&](int length) {
            buf.routeEdges = &edges;
            SimEnd end;
            int got = simulate(layer, p1, p2, dual, delay, true, length, -1, length, &end);
            buf.routeEdges = nullptr;
            return end == SimEnd::StopSearch && !buf.simAborted ? -1 : got;
        };
        for (int hold : holds) {
            if (robotByOrb || buf.simAborted || clickOverTime()) break;
            edges = { delay + hold };
            int got = play(look);
            int from = buf.firstOrbTick, to = buf.firstRingLeave;
            if (got < 0) break;
            if (from < 0) continue;
            from = std::max(from, delay + hold + st(2));
            to = std::max(to, from);
            for (int at : { from + (to - from) / 2, from + st(2), to - st(2) }) {
                if (robotByOrb || buf.simAborted || clickOverTime()) break;
                at = std::clamp(at, from, to);
                edges = { delay + hold, at, at + tap };
                int length = std::max(at - delay + st(45), got < look ? got + st(20) : 0);
                robotByOrb = play(length) >= length && !buf.simAborted;
            }
        }
        buf.orbClick = click;
        buf.orbAfterFirst = after;
        buf.captureKiller = killer;
        buf.orbUsedTick = usedAt;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        buf.ghostHitPortal = portal;
        simWeak = robotByOrb ? false : weak;
        return robotByOrb ? horizon : lived;
    }

    // This timing dies in "lived" ticks when nothing else is pressed. Does it live when you make your next click where you usually make it? (A few
    // ticks later counts too: that click is judged and can wait as well.) Returns horizon when it does, else "lived" as it was.
    int liveOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int hold, int lived, int past) {
        liveTight = liveOpen = false;
        if (nextOff || lived >= horizon || nextNow.next < 0 || buf.simAborted) return lived;
        if (clickOverTime()) {
            liveOpen = delay + lived > nextNow.next - (tickCount - nextNow.stamp);
            return lived;
        }
        int gone = tickCount - nextNow.stamp;
        int next = std::max(nextNow.next - gone, delay + st(4));   // (a click that comes while this one waits goes right behind it)
        int tap = nextNow.nextHold > 0 ? nextNow.nextHold : st(12);
        int second = nextNow.second > 0 ? nextNow.second - gone : -1;
        tape::Branches branches;
        std::vector<int> edges;
        bool click = buf.orbClick, after = buf.orbAfterFirst;
        buf.orbClick = buf.orbAfterFirst = false;   // (your clicks are known: the ghost does not click by itself)
        int best = lived, usedAt = buf.orbUsedTick, firstAt = buf.firstOrbTick, lastAt = buf.lastOrbTick;
        bool portal = buf.ghostHitPortal, weak = simWeak;
        // the late ones first: a click you make early can still be held back, one you make late cannot be made earlier (tight = only when you are on time)
        for (int later : { 11, 18, 5, 0 }) {
            int at = next + st(later);
            if (clickOverTime()) {
                liveOpen = true;
                break;
            }
            if (delay + lived <= at) continue;   // dead before that click
            int length = at - delay + st(past);
            if (lived < horizon - 1) length = std::max(length, lived + st(20));   // (past the crash it is meant to take care of)
            if (second > at + st(6) && second - delay > lived) length = std::min(length, second - delay);
            edges.clear();
            if (down) edges.push_back(std::clamp(delay + (hold > 0 ? hold : st(12)), delay + 1, at - 1));
            edges.push_back(at);
            edges.push_back(at + tap);
            buf.routeEdges = &edges;
            SimEnd end;
            int through = simulate(layer, p1, p2, dual, delay, down, length, -1, length, &end);
            buf.routeEdges = nullptr;
            if (buf.simAborted) liveOpen = true;
            if (buf.simAborted || end == SimEnd::StopSearch) break;
            if (through >= length || buf.ghostHitPortal) {
                liveTight = later < 11;
                best = horizon;
                break;
            }
        }
        if (best >= horizon) liveOpen = false;
        buf.orbClick = click;
        buf.orbAfterFirst = after;
        buf.orbUsedTick = usedAt;
        buf.firstOrbTick = firstAt;
        buf.lastOrbTick = lastAt;
        buf.ghostHitPortal = portal;
        simWeak = best >= horizon ? false : weak;
        return best;
    }

}