#include "engine.hpp"
#include "click.hpp"
#include "spam.hpp"

// FULL of the spam assist for the ball, the UFO, the spider and the swing (the wave has its own, engine_spam.cpp). While you spam, a route of clicks through
// the next part is looked for with the ghost and flown; your own clicks only say that you still spam. When you stop, the buffer is back.
// v1.0.15, written new: the route is kept and grown a small slice of time per tick instead of being looked for again from nothing (TapSearch).
namespace synca {

    namespace {

        // how far the route reaches (240-ticks), below what is left of it it is grown, and the first part of it, found inside your click.
        // v1.0.35: the swing and the UFO plan further, they flew into dead ends (the ball and the spider gain nothing by it)
        struct Reach {
            int look, growAt, first;
        };
        constexpr Reach SHORT { 170, 120, 80 }, LONG { 260, 200, 130 };
        Reach const& reachOf(PlayerObject* p) { return p->m_isSwing || p->m_isBird ? LONG : SHORT; }
        constexpr int SEND_AHEAD = 4;    // a click of the route is handed to the queue this long before
        constexpr double TOO_SLOW_US = 22.0;   // a ghost tick this dear (a very crowded level): no route, the buffer has your clicks
        constexpr int FASTEST_FLIP = 3;

        struct Follow {
            bool active = false;
            std::vector<int> flips;      // absolute ticks where the button turns
            size_t assigned = 0;         // the first of them wait in the queue
            std::vector<int> past;       // the ones that went out since the search began
            int coverage = -1;
            int lastCheck = 0;
            int nextSearch = 0;
            int lastEdge = -1000000;
            int failures = 0;
            bool quick = false;          // no way through with clicks like yours: quicker ones are allowed
            int cooldownUntil = -1000000;
            int fired = 0;
            int edges = 0;
            double topMs = 0.0;
        };
        Follow f;
        TapSearch search;
        int lastAnyEdge = -1000000;

        float speedFactor(PlayerObject* p) {
            return std::max(1.f, std::abs(p->m_playerSpeed) / 0.9f);
        }

        int followMinGap(PlayerObject* p1) {
            int gap = std::max(2, static_cast<int>(std::lround(st(FASTEST_FLIP) / speedFactor(p1))));
            // a route may only flip as fast as a person can click (the speed divides the number, which used to allow 2 ticks at 3x speed:
            // 60 clicks a second)
            return std::max({ gap, humanMinGap(), f.quick || !spam::evenOn ? 0 : st(6) });
        }

        // v1.0.31: it holds the button like a person does. (4 ticks, 17 ms, for every click: only when nothing else gets through)
        int followHold() { return f.quick || !spam::evenOn ? std::max(3, st(4)) : st(8); }

        // the time a tick may spend on the route: more when it is about to run out
        double sliceMs(int left, bool wide) {
            double ms = left < st(wide ? 60 : 40) ? 2.0 : left < st(wide ? 110 : 70) ? 1.2 : 0.7;
            return buf.light ? ms * 1.6 : ms;
        }

        bool followAllowed(PlayLayer* layer, PlayerObject* p1) {
            if (!layer || !p1 || p1->m_isDead || !(p1->m_isSpider || p1->m_isBird || p1->m_isBall || p1->m_isSwing) || layer->m_isPlatformer || buf.train || g_p2.active) return false;
            return spam::levelNow(studioModeOf(p1)) == spam::L_FULL && !layer->m_gameState.m_isDualMode;
        }

        // no edge of yours for this long means that you stopped: your next press is overdue. These gamemodes are tapped slower and less evenly than
        // the wave, so they get a little more patience than it (spam::resting)
        int quietLimit() {
            int gap = yourPressGap();
            return gap > 0 ? std::clamp(gap + std::clamp(gap * 45 / 100, st(8), st(28)), st(20), st(100)) : st(30);
        }

        // would your own press, as you made it, get through all of this
        bool yoursLives(PlayLayer* layer, PlayerObject* p1, int now, int goal) {
            std::vector<int> way = { now, now + followHold() };
            return TapSearch::check(layer, p1, now, way, goal) >= goal - st(2);
        }

        std::string flipsText(int now) {
            std::string text;
            for (size_t i = 0; i < f.flips.size() && i < 8; ++i) {
                text += fmt::format("{}{}", i ? ", " : "", f.flips[i] - now);
            }
            return text;
        }

        // a way that was looked for still begins with the clicks that went out or wait in the queue
        bool agrees(std::vector<int> const& way) {
            size_t sure = f.past.size() + f.assigned;
            if (way.size() < sure) return false;
            for (size_t i = 0; i < sure; ++i) {
                if (way[i] != (i < f.past.size() ? f.past[i] : f.flips[i - f.past.size()])) return false;
            }
            return true;
        }

        void look(PlayLayer* layer, PlayerObject* p1, int now, int goal) {
            f.past.clear();
            search.begin(layer, p1, now, f.flips, f.assigned, goal, followMinGap(p1), followHold());
        }

        // the search is done: its way is the route now
        bool take(int now) {
            if (!agrees(search.best) || (search.best.size() > f.past.size() + f.assigned && search.best[f.past.size() + f.assigned] < now)) return false;
            f.flips.assign(search.best.begin() + static_cast<long>(f.past.size()), search.best.end());
            f.coverage = search.bestReach;
            f.lastCheck = now;
            return true;
        }

    }

    bool pathFollowActive() {
        return f.active;
    }

    void resetPathFollow() {
        f = Follow {};
        search = TapSearch {};
        lastAnyEdge = -1000000;
        resetYourPresses();
    }

    void endPathFollow(PlayLayer* layer, char const* why) {
        if (!f.active) {
            return;
        }
        f.active = false;
        search = TapSearch {};
        queueClear('h', "the way of the spam assist ended");
        bool dead = layer && layer->m_player1 && layer->m_player1->m_isDead;
        if (layer && !dead && buf.appliedInput != buf.realInput) {
            sendButton(layer, buf.realInput);
        }
        say("spam assist FULL off: {} ({} clicks of the route, {} of yours, {:.1f} ms the most in a tick)", why, (f.fired + 1) / 2, (f.edges + 1) / 2, f.topMs);
        f.flips.clear();
        f.past.clear();
        f.assigned = 0;
        f.coverage = -1;
    }

    // v1.46.4: a takeover that failed is not tried again on every spam click at the same spot: the wait doubles while the tries fail within
    // ~6 blocks, up to 0.5 s
    static float g_followFailX = -1e9f;
    static int g_followFailStreak = 0;
    static int followBackoff(PlayerObject* p1, int base) {
        float x = p1 ? p1->getPositionX() : 0.f;
        g_followFailStreak = std::abs(x - g_followFailX) < 240.f ? std::min(g_followFailStreak + 1, 3) : 0;
        g_followFailX = x;
        return std::min(base << g_followFailStreak, std::max(base, st(120)));
    }

    bool followOnEdge(PlayLayer* layer, PlayerObject* p1, bool down) {
        int edgeGap = tickCount - lastAnyEdge;
        lastAnyEdge = tickCount;
        if (!followAllowed(layer, p1)) {
            return false;
        }
        if (f.active) {
            // a part whose way needs no click, or you click slower now: a press of yours that does no harm is yours again, one that would
            // kill you is left out
            bool slower = !spam::spamming(studioModeOf(p1));
            if (down && ((!search.on && f.flips.empty()) || slower) && buf.queue.empty() && !buf.appliedInput && f.coverage - tickCount > st(40) &&
                yoursLives(layer, p1, tickCount + 1, std::min(f.coverage, tickCount + st(reachOf(p1).first)))) {
                say("spam assist FULL off: {}, the input is yours ({:.1f} ms the most in a tick)", slower ? "you slowed down" : "the way needs no clicks here", f.topMs);
                f = Follow {};
                search = TapSearch {};
                return false;
            }            ++f.edges;
            f.lastEdge = tickCount;
            return true;
        }
        if (tickCount < f.cooldownUntil || buf.appliedInput == down || buf.simulating || !spam::spamming(studioModeOf(p1)) || edgeGap > quietLimit() || edgeGap < 0) {
            return false;
        }
        auto notNow = [&](int wait, std::string const& why) {
            f = Follow {};
            search = TapSearch {};
            if (wait > 0) f.cooldownUntil = tickCount + followBackoff(p1, st(wait));
            if (buf.explain) say("spam assist FULL: {}", why);
            return false;
        };
        if (usPerGhostTick() > TOO_SLOW_US && !IS_PHONE) return notNow(60, fmt::format("this part is too crowded to plan ({:.0f} us a ghost tick), the buffer helps", usPerGhostTick()));
        int now = tickCount + 1;
        f = Follow {};
        if (!down) f.flips.push_back(now);   // (you let go: the way begins with that)
        look(layer, p1, now, now + st(reachOf(p1).first));
        search.step(layer, p1, now, buf.light ? 5.0 : 3.0);
        if (spam::evenOn && !search.on && !search.survives) {
            auto calm = search;
            f.quick = true;
            look(layer, p1, now, now + st(reachOf(p1).first));
            search.step(layer, p1, now, buf.light ? 4.0 : 2.0);
            if (search.bestReach <= calm.bestReach) {
                search = calm;
                f.quick = false;
            }
        }
        // v1.46.3: a way without clicks has nothing to follow; taking over then swallowed every click of a spam. Now your click is tried first,
        // and only one that would kill you is left out
        if (search.best.size() < (down ? 1u : 2u) && (down ? yoursLives(layer, p1, now, search.goal) : search.survives)) {
            return notNow(0, "the way needs no clicks here, the input stays yours");
        }        if (search.bestReach - now < st(24)) {
            return notNow(16, fmt::format("no route through the next ticks (best {}t after {} runs), the buffer decides", search.bestReach - now, search.runs));
        }
        // (a search that is not done goes on in the next ticks)
        if (!take(now)) return notNow(16, "the route was too late, the buffer decides");
        queueClear('h', "the spam assist (Full) clicks from here on");
        g_followFailStreak = 0;
        f.active = true;
        f.edges = 1;
        f.lastEdge = tickCount;
        say("spam assist FULL on: the route begins with clicks at +{}t, {}t long after {} runs", flipsText(now), f.coverage - now, search.runs);
        return true;
    }

    void tickPathFollow(PlayLayer* layer, PlayerObject* p1) {
        if (!f.active) {
            return;
        }
        int now = tickCount;
        if (!followAllowed(layer, p1)) {
            endPathFollow(layer, p1 && p1->m_isDead ? "you died" : "another gamemode, or switched off");
            return;
        }

        size_t waiting = buf.queue.size();
        while (f.assigned > waiting && !f.flips.empty()) {
            f.past.push_back(f.flips.front());
            f.flips.erase(f.flips.begin());
            --f.assigned;
            ++search.fired;
            ++f.fired;
        }
        if (now - f.lastEdge > quietLimit()) {
            endPathFollow(layer, "your spam stopped, the buffer takes over");
            return;
        }

        auto started = std::chrono::steady_clock::now();
        int left = f.coverage - now;
        if (!search.on && now - f.lastCheck >= st(20)) {
            // is the route still right (moving parts, a click that came a tick later)?
            f.lastCheck = now;
            int goal = std::max(f.coverage, now + st(30));
            int reach = TapSearch::check(layer, p1, now, f.flips, goal);
            if (reach < f.coverage - st(3)) {
                f.coverage = reach;
                f.nextSearch = now;
                left = reach - now;
                if (buf.explain) say("route: it ends at +{}t now, looking for another way", left);
            }
        }
        else if (search.on) {
            if (agrees(search.route)) {
                if (search.step(layer, p1, now, sliceMs(left, p1->m_isSwing || p1->m_isBird))) {
                    bool longer = search.bestReach > f.coverage || search.survives;
                    if (longer && take(now)) {
                        if (buf.explain) say("route: to +{}t: clicks at +{}t ({} runs)", f.coverage - now, flipsText(now), search.runs);
                    }
                    f.failures = search.survives ? 0 : f.failures + 1;
                    f.quick = !search.survives;
                    f.nextSearch = now + (search.survives ? 1 : st(4));
                }
            }
            else {
                search.on = false;   // (a click went out that this way does not have)
                f.nextSearch = now;
            }
        }
        else if (left < st(reachOf(p1).growAt) && now >= f.nextSearch) {
            look(layer, p1, now, now + st(reachOf(p1).look));
            if (!search.on && !take(now)) f.nextSearch = now + st(4);
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        f.topMs = std::max(f.topMs, ms);

        if (f.coverage - now < st(6) && f.failures >= 2) {
            endPathFollow(layer, "no way through the next ticks, the buffer decides");
            f.cooldownUntil = tickCount + st(16);
            return;
        }

        while (f.assigned < f.flips.size()) {
            int k = f.flips[f.assigned] - now;
            if (k < 0) {
                // it could not go out in time: plan again from here
                f.flips.resize(f.assigned);
                f.coverage = now;
                search.on = false;
                f.nextSearch = now;
                break;
            }
            if (k > st(SEND_AHEAD)) break;
            bool needed = buf.queue.empty() ? !buf.appliedInput : !buf.queue.back().down;
            queueInput(k, needed);
            ++f.assigned;
        }
    }

}
