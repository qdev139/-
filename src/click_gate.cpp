#include "click.hpp"
#include "shapes.hpp"
#include "spam.hpp"

// THE GATE: every decision about a click ends here (click.hpp). The functions at the end are the only ones that move a waiting click; deliverPending
// (engine_assists.cpp) sends the ones that are due. What leaves for the game goes through sendButton (engine_core.cpp) and from there through the one exit
// of input_scheduler.cpp.

namespace synca {

    char const* whoName(Who who) {
        static constexpr char const* NAMES[] = { "YOU", "OFF", "INPUT FILTER", "STRAIGHT FLY", "DIRECT INPUT", "SPAM ASSIST", "PRACTICE FIX", "WAVE", "SHIP", "CUBE",
            "BALL", "UFO", "ROBOT", "SPIDER", "SWING", "ORB", "ROUTE", "CLICK BEFORE" };
        static_assert(std::size(NAMES) == static_cast<size_t>(Who::COUNT));
        return NAMES[std::min(static_cast<size_t>(who), std::size(NAMES) - 1)];
    }

    namespace {
        InputEvent* ledgerFind(uint32_t id) {
            if (id == 0) return nullptr;
            for (auto it = inputLedger.rbegin(); it != inputLedger.rend(); ++it) {
                if (it->id == id) return &*it;
            }
            return nullptr;
        }
    }

    // ---- decisions

    void verdict(uint32_t id, Who who, int ticks, std::string const& why, bool now) {
        auto* e = ledgerFind(id);
        if (e) {
            e->who = static_cast<uint8_t>(who);
            e->why = why;
        }
        if (now && buf.explain) say("decided by {}: {}{}", whoName(who), ticks < 0 ? std::string("it waits, ") : ticks > 0 ? fmt::format("it waits {}t, ", ticks) : std::string("it goes out now, "), why);
    }

    namespace {
        // NO TINY DOUBLE CLICKS (v1.0.31). A press that was held back came so close to your next one that the game got two clicks a few ticks apart, which
        // nobody makes. While you spam, a click waits until the stroke it ends is at least about as long as yours are, when that lives as long as going out
        // now. Every gamemode comes through here; the spam assist has the same rule for the wave in its own map (engine_spam.cpp)
        int evenOut(Click& c, Who who, int ticks) {
            if (!spam::evenOn || !c.changed || c.down == buf.appliedInput || (c.robot && !c.down) || g_p2.active || (c.horizon <= 0 && !c.wave) || buf.lowLatency || buf.train || buf.simAborted) return ticks;
            if (who == Who::Off || who == Who::Filter || who == Who::StraightFly || who == Who::Direct || who == Who::Practice || who == Who::Route) return ticks;
            if (c.wave && who == Who::Spam) return ticks;
            int missing = (c.wave ? spam::leastStroke(c.down) : spam::evenStroke(c.down)) - spam::strokeNow() - ticks;
            if (missing <= 0 || (c.down && shapes::orbInReach(c.layer, c.p1, c.p2, st(20)))) return ticks;
            if (c.horizon <= 0) c.horizon = fullWaveHorizon(c.mini);   // (a wave edge that was decided before the limits were)
            SimEnd end;
            int as = brainOf(c).score(c, ticks, c.horizon, &end);
            if (end == SimEnd::StopSearch) return ticks;
            for (; missing > 0 && !clickOverTime(); missing /= 2) {
                int k = ticks + missing, lives = brainOf(c).score(c, k, c.horizon, &end);
                if (end == SimEnd::StopSearch) break;
                if (lives >= c.horizon || (as < c.horizon && k + lives >= ticks + as)) return k;
            }
            return ticks;
        }
        char const* const EVEN = ", kept apart from the one before it like your own clicks";

        Go passNow(Click& c, Who who, std::string const& why) {
            verdict(judgedId, who, 0, why, true);
            buf.appliedInput = c.down;
            return Go::Pass;
        }
        Go holdNow(Click& c, Who who, int ticks, std::string const& why) {
            verdict(judgedId, who, ticks, why, true);
            buf.shift = ticks;
            queueInput(ticks - c.early, c.down);
            return Go::Hold;
        }
        Go end(Click& c, Who who, int ticks, std::string const& why, bool remember) {
            int k = evenOut(c, who, ticks);
            if (remember) decided(c.layer, c.p1, c.p2, c.dual, k, c.down, c.horizon, c.hold);
            std::string text = k == ticks ? why : why + EVEN;
            return k > 0 ? holdNow(c, who, k, text) : passNow(c, who, text);
        }
    }

    Go pass(Click& c, Who who, std::string const& why) { return end(c, who, 0, why, false); }
    Go let(Click& c, Who who, std::string const& why) { return end(c, who, 0, why, true); }
    Go hold(Click& c, Who who, int ticks, std::string const& why) { return ticks > 0 ? end(c, who, ticks, why, false) : holdNow(c, who, ticks, why); }
    Go save(Click& c, Who who, int ticks, std::string const& why) {
        if (ticks > 0) return end(c, who, ticks, why, true);
        decided(c.layer, c.p1, c.p2, c.dual, ticks, c.down, c.horizon, c.hold);
        return holdNow(c, who, ticks, why);
    }

    Go held(Who who, std::string const& why) {
        verdict(judgedId, who, -1, why, true);
        return Go::Hold;
    }

    // ---- the ledger: what became of the last presses and releases

    // The press / release that handleButton is judging right now gets an entry; queueInput claims it when the edge is delayed.
    void ledgerOpen(bool down, bool p2Side) {
        InputEvent e;
        e.id = ++nextInputEventId;
        e.capturedTick = e.targetTick = tickCount;
        e.down = down;
        e.p2Side = p2Side;
        inputLedger.push_back(e);
        while (inputLedger.size() > 40) inputLedger.pop_front();
        ledgerCurrent = judgedId = e.id;
        ledgerCurrentDown = down;
    }

    void ledgerClose(bool held) {
        // nobody queued this edge: it went to the game at once, or something else is holding it back
        if (auto* e = ledgerFind(ledgerCurrent)) {
            e->status = held ? 'h' : 'p';
            e->doneTick = tickCount;
        }
        ledgerCurrent = judgedId = 0;
    }

    void ledgerMark(uint32_t id, char status) {
        if (auto* e = ledgerFind(id)) {
            e->status = status;
            e->doneTick = tickCount;
        }
    }

    std::string ledgerText() {
        if (inputLedger.empty()) {
            return {};
        }
        int counts[128] = {};
        int outOfOrder = 0;
        int lastDone = -1;
        std::map<std::string, int> deciders;
        std::string lines;
        for (auto const& e : inputLedger) {
            ++counts[static_cast<unsigned char>(e.status) & 127];
            if (e.status == 'x' || e.status == 'n') {
                if (e.doneTick < lastDone) ++outOfOrder;
                lastDone = e.doneTick;
            }
            char const* what = "?";
            switch (e.status) {
                case 'p': what = "passed to the game at once"; break;
                case 'q': what = "still waiting in the queue"; break;
                case 'x': what = "sent to the game"; break;
                case 'n': what = "sent, the game was already in that state"; break;
                case 'd': what = "DROPPED, the queue was full"; break;
                case 'r': what = "cancelled by a reset (death, pause, restart)"; break;
                case 'h': what = "held back (not by the queue)"; break;
            }
            int wait = (e.status == 'x' || e.status == 'n' ? e.doneTick : e.targetTick) - e.capturedTick;
            if (e.why.size()) ++deciders[whoName(static_cast<Who>(e.who))];
            lines += fmt::format("#{} {} {} at t{}{}: {}{}\n", e.id, e.down ? "press" : "release", e.p2Side ? "(P2 side)" : "(P1 side)", e.capturedTick,
                wait > 0 ? fmt::format(", waited {}t", wait) : std::string(), what, e.why.empty() ? std::string() : fmt::format(" | {}: {}", whoName(static_cast<Who>(e.who)), e.why));
        }
        std::string who;
        for (auto const& [name, n] : deciders) who += fmt::format("{}{} {}", who.empty() ? "" : ", ", name, n);
        return fmt::format("---- input ledger: the last {} presses / releases | sent {} | already in that state {} | dropped {} | reset {} | passed at once {} | held {} | out of order {} ----\n"
            "decided by: {}\n", inputLedger.size(), counts['x'], counts['n'], counts['d'], counts['r'], counts['p'], counts['h'], outOfOrder, who.empty() ? "-" : who) + lines;
    }

    // ---- the queue

    void queueInput(int ticks, bool down) {
        if (!buf.queue.empty()) {
            ticks = std::max(ticks, buf.queue.back().ticksLeft + 1);
        }
        if (buf.queue.size() >= 24) {
            queueDrop('d');
            for (size_t i = 0; i < buf.queue.size(); ++i) {
                buf.queue[i].ticksLeft = std::min(buf.queue[i].ticksLeft, static_cast<int>(i));
            }
            ticks = std::max(ticks, static_cast<int>(buf.queue.size()));
        }
        uint32_t id = 0;
        if (ledgerCurrent != 0 && down == ledgerCurrentDown) {
            // this queued edge IS the press / release being judged: remember when it is due
            id = ledgerCurrent;
            if (auto* e = ledgerFind(id)) {
                e->status = 'q';
                e->targetTick = tickCount + ticks;
            }
            ledgerCurrent = 0;
        }
        buf.queue.push_back({ ticks, down, id, tickCount, ticks });
    }

    void queueShift(int left) {
        if (buf.queue.empty()) return;
        int delta = buf.queue.front().ticksLeft - left;
        for (auto& q : buf.queue) {
            q.ticksLeft -= delta;
            q.planned = tickCount - q.queuedAt + q.ticksLeft;   // the safety gate goes by the new plan, not the first one
        }
    }

    void queueFlush(int from) {
        for (auto& q : buf.queue) q.ticksLeft = from++;
    }

    void queueCatchUp() {
        int at = -spam::strokeNow();   // (the last switch the game got)
        for (size_t i = 0; i < buf.queue.size(); ++i) {
            auto& q = buf.queue[i];
            at = std::max(static_cast<int>(i), at + spam::leastStroke(q.down));
            q.ticksLeft = at;
            q.planned = tickCount - q.queuedAt + at;
        }
    }

    void queueDrop(char status) {
        if (buf.queue.empty()) return;
        ledgerMark(buf.queue.front().id, status);
        buf.queue.pop_front();
    }

    void queueClear(char status, std::string const& why) {
        for (size_t i = 0; i < buf.queue.size(); ++i) {
            if (!why.empty()) queueWhy(static_cast<int>(i), why);
            ledgerMark(buf.queue[i].id, status);
        }
        buf.queue.clear();
        buf.shift = 0;
    }

    void queueWhy(int at, std::string const& why) {
        if (at < 0 || at >= static_cast<int>(buf.queue.size())) return;
        if (auto* e = ledgerFind(buf.queue[static_cast<size_t>(at)].id)) e->why = why;
    }
}
