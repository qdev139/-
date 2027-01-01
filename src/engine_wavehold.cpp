#include "click.hpp"
#include "practice_fix.hpp"
#include "spam.hpp"
#include <array>

// THE WAVE HOLD: a wave press or release that comes too early waits until it fits your next edge.
//
// The old check let an edge through as soon as SOME turn a few ticks before the crash would live ("safe only if you react by t22"): nobody
// reacts to that, so most early releases died untouched. And with the alternate assist on, slow wave clicks were judged as if a 15 CPS spam
// came after them. Here the ghost plays YOUR next edge: where you usually make it at this spot (learned while you play), or after your usual
// gap. The edge is good when the icon lives until that edge and through the turn. If it is not, it waits in the queue like a held jump
// (engine_hold.cpp) and every physics tick looks at a few more timings. A fast spam never comes here: it stays with the spam assist.

namespace synca {

    namespace {
        enum : signed char { UNKNOWN = 0, DEAD = 1, GOOD = 2 };
        constexpr int WAVE_HOLD_MAX = 160;
        constexpr float SPOT_REACH = 40.f;   // units around a place where your next edge was seen

        struct WaveHold {
            bool on = false, down = false, dual = false;
            int firstTick = 0, last = 0, crash = -1, queuedAt = 0;
            int nextEdge = -1;      // ticks from the click to your next edge at this spot (-1 = not known here)
            int gap = 0;            // else: your usual ticks from this edge to the next one
            bool known = false;     // your next edge came while this one waited: gap is the real one
            int base = 0, slice = 0, click = -1, clickDualKind = -1, horizon = 0;
            int runs = 0, guess = -1;
            int roomy = 0;          // this place is not known: the wait that leaves room for the most next edges (0 = none picked)
            int patience = WAVE_HOLD_MAX;   // with nothing good found by then it goes out: every tick of waiting takes you further off your way
            double spent = 0.0, debt = 0.0;
            float x0 = 0.f, y0 = 0.f, dx = 0.f, vy = 0.f;   // the icon's way while it waits, per tick
            std::string tag;
            std::array<signed char, WAVE_HOLD_MAX> state {};
            std::array<short, WAVE_HOLD_MAX> life {};
        };
        WaveHold w;
        bool g_chain = false, g_chainDown = false;   // edges that wait behind a held one: which kind the held one was
        int g_chainTick = 0;                          // when the last of them was clicked

        // ---- your rhythm
        struct Phase {
            int gaps[4] = {};
            int count = 0;
            void add(int ticks) {
                for (int i = 3; i > 0; --i) gaps[i] = gaps[i - 1];
                gaps[0] = ticks;
                count = std::min(count + 1, 4);
            }
            int median() const {
                int sorted[4];
                std::copy(gaps, gaps + count, sorted);
                std::sort(sorted, sorted + count);
                return sorted[(count - 1) / 2];
            }
        };
        struct Seen {
            float x = 0.f, next = 0.f;
        };
        float g_phaseSpeed = 0.f, g_phaseSize = 0.f;
        Phase g_phase[2];   // [0] ticks after a release until the next press, [1] ticks a press is held
        std::unordered_map<int, Seen> g_spots[2];
        std::string g_spotsLevel;
        int g_edgeTick = -1000000;
        bool g_edgeDown = false;
        float g_edgeX = 0.f;
        int g_freshPhase = -1, g_freshGap = 0;   // the phase that just ended: it counts from the next edge on (the edge being judged may be the early one)

        // your usual ticks from this kind of edge to the next one; one long hold (the way up into a corridor) is not a rhythm yet
        int usualGap(bool down) {
            auto const& own = g_phase[down ? 1 : 0];
            auto const& other = g_phase[down ? 0 : 1];
            if (own.count >= 2) return own.median();
            if (own.count > 0 && other.count > 0) return std::min(own.gaps[0], other.gaps[0]);
            if (own.count + other.count > 0) return std::min((own.count > 0 ? own : other).gaps[0], st(30));
            return st(22);
        }

        // the x where you made the edge after this one the last times (0 = never seen)
        float nextSeen(bool down, float x) {
            if (float locked = 0.f; pfix::lockedNext(x, down, &locked, 1) > 0) return locked;
            auto const& spots = g_spots[down ? 1 : 0];
            int slice = static_cast<int>(std::floor(x / SPOT_REACH));
            float best = SPOT_REACH, next = 0.f;
            for (int s = slice - 1; s <= slice + 1; ++s) {
                auto it = spots.find(s);
                if (it == spots.end()) continue;
                float away = std::abs(it->second.x - x);
                if (away < best) {
                    best = away;
                    next = it->second.next;
                }
            }
            return next;
        }

        // ---- one timing: the edge after i ticks, then your next edge
        int turnAfter(int i) {
            if (w.known) return w.gap;   // (it waits behind this one and keeps its distance)
            // (only your usual gap is known: your edge may come a little later than that)
            return w.nextEdge > 0 ? std::max(st(3), w.nextEdge - i) : w.gap + st(3);
        }

        int run(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int delay, int turn, SimEnd* end) {
            int length = turn + st(12);
            buf.captureKiller = !w.dual;
            buf.killerSeen = false;
            int lived;
            if (w.down) {
                lived = simulateOrbs(layer, p1, p2, w.dual, delay, true, length, turn, length, end);
            }
            else {
                lived = simulateOrbs(layer, p1, p2, w.dual, delay, false, length, turn, length, end);
            }
            buf.captureKiller = false;
            return lived;
        }

        // The block that stopped this timing says how long the wait has to be: high enough to get past its far corner, or to be still off it
        // when your next edge comes. One such step usually lands on the first timing that works.
        int guessFrom(int now, int i) {
            if (w.dual || !buf.killerSeen || buf.killerType < 0 || std::abs(w.vy) < 0.05f || w.dx < 0.05f) return -1;
            auto const& k = buf.killerRect;
            auto const& g = buf.ghostDeathRect;
            float v = std::abs(w.vy);
            bool up = w.vy > 0.f;
            float need = up ? k.getMaxY() + g.size.height * 0.5f - w.y0 : w.y0 - k.getMinY() + g.size.height * 0.5f;
            float pass = (k.getMaxX() + g.size.width * 0.5f - w.x0) / w.dx;
            float beyond = (need + v * pass) / (2.f * v);
            float turn = w.nextEdge > 0 ? (need + v * w.nextEdge) / (2.f * v) : need / v + w.gap;
            int guess = static_cast<int>(std::ceil(std::min(beyond, turn) + 0.2f));
            return guess > i && guess <= w.last && guess >= now ? guess : -1;
        }

        bool look(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, int i) {
            SimEnd end = SimEnd::Ok;
            buf.simAborted = false;
            int turn = turnAfter(i);
            int lived = run(layer, p1, p2, i - now, turn, &end);
            ++w.runs;
            if (buf.simAborted) {
                buf.simAborted = false;
                return false;
            }
            if (end == SimEnd::StopSearch) {   // it crashes while it waits
                w.state[i] = DEAD;
                w.life[i] = 0;
                w.last = std::min(w.last, i - 1);
                return true;
            }
            w.state[i] = lived >= turn + st(12) ? GOOD : DEAD;
            w.life[i] = static_cast<short>(std::min(lived, 30000));
            if (w.state[i] == DEAD) w.guess = guessFrom(now, i);
            return true;
        }

        bool stretch(int now, int& from, int& to) {
            for (int i = std::max(0, now); i <= w.last; ++i) {
                if (w.state[i] != GOOD) continue;
                from = to = i;
                while (from > 0 && w.state[from - 1] == GOOD) --from;
                while (to < w.last && w.state[to + 1] == GOOD) ++to;
                return true;
            }
            return false;
        }

        // a little inside the good stretch: half of it, at most 3 ticks
        int pickAt(int now) {
            int from, to;
            if (!stretch(now, from, to)) return -1;
            return std::clamp(from + std::min((to - from) / 2, st(w.nextEdge > 0 ? 3 : 2)), std::max(from, now), to);
        }

        int nextTry(int now) {
            int from, to;
            if (stretch(now, from, to)) {
                if (from - 1 >= std::max(1, now) && w.state[from - 1] == UNKNOWN) return from - 1;
                if (to + 1 <= w.last && w.state[to + 1] == UNKNOWN && to - from < st(6)) return to + 1;
                return -1;
            }
            if (w.guess >= now && w.guess <= w.last && w.guess >= 0 && w.state[w.guess] == UNKNOWN) return w.guess;
            for (int i = std::max(1, now); i <= w.last; i += 3) if (w.state[i] == UNKNOWN) return i;
            for (int i = std::max(1, now); i <= w.last; ++i) if (w.state[i] == UNKNOWN) return i;
            return -1;
        }

        void lookFor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int now, double ms) {
            auto start = std::chrono::steady_clock::now();
            auto elapsed = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
            double one = 0.0;
            for (int tries = 0; tries < 200; ++tries) {
                int i = nextTry(now);
                if (i < 0 || (tries > 0 && elapsed() + one * 0.8 > ms)) break;
                double before = elapsed();
                if (!look(layer, p1, p2, now, i)) break;
                one = std::max(one * 0.7, elapsed() - before);
            }
            w.spent += elapsed();
        }

        // v1.0.38 A PLACE NOT KNOWN YET. One guess (your usual gap, or 22 ticks) let a release go that only lived with a next edge far earlier than yours,
        // or with a bounce that ended in the next spikes. How many moments your next edge could come at are fine with a wait of i ticks? `straight` is how
        // long that timing lives with no next edge at all: one that comes later is too late, and a long clean way counts by itself (a far next edge).
        // Your usual gap counts twice.
        int roomFor(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int i, int straight) {
            int room = std::max(0, straight - st(46)) / st(4);
            bool rhythm = g_phase[w.down ? 1 : 0].count > 0;
            for (int at = 14; at <= 46; at += 4) {
                SimEnd end = SimEnd::Ok;
                int turn = st(at) - i;
                if (turn > straight) break;
                if (turn < st(3)) continue;
                int lived = run(layer, p1, p2, i, turn, &end);
                ++w.runs;
                if (buf.simAborted) return -1;
                if (lived >= turn + st(12)) room += rhythm && std::abs(st(at) - w.gap) <= st(5) ? 2 : 1;
            }
            return room;
        }

        // the shortest wait that leaves the most room (0 = as you made it)
        int roomiest(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, double ms) {
            auto start = std::chrono::steady_clock::now();
            auto enough = [&] {
                w.spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                return w.spent * 1.2 > ms;
            };
            int const look = st(74), most = std::min(w.last, st(w.base < st(30) ? 24 : 12));
            std::vector<std::pair<int, int>> waits;   // (lives straight on, the wait)
            for (int i = 0; i <= most && !enough(); i += st(3)) {
                SimEnd end = SimEnd::Ok;
                int lived = i == 0 ? std::min(w.base, look) : simulateOrbs(layer, p1, p2, w.dual, i, w.down, look, -1, look, &end);
                ++w.runs;
                if (buf.simAborted || end == SimEnd::StopSearch) break;
                waits.emplace_back(lived, i);
            }
            buf.simAborted = false;
            if (waits.size() < 2) return 0;
            int own = roomFor(layer, p1, p2, 0, waits[0].first), top = own, best = 0;
            std::string seen = fmt::format("0t {} (lives {}t)", own, waits[0].first);
            std::stable_sort(waits.begin(), waits.end(), [](auto const& a, auto const& b) { return a.first > b.first; });   // (time may run out: the promising ones first)
            for (auto const& [lived, i] : waits) {
                if (own < 0 || enough()) break;
                if (i == 0) continue;
                int room = roomFor(layer, p1, p2, i, lived);
                if (room < 0) break;
                if (buf.explain) seen += fmt::format(", {}t {} ({}t)", i, room, lived);
                if (room > own && (room > top || (room == top && i < best))) {
                    top = room;
                    best = i;
                }
            }
            buf.simAborted = false;
            if (buf.explain) say("new place: room for your next edge after a wait of {} -> {}t", seen, best);
            return best;
        }

        // nothing lives through your next edge: the first timing that lives clearly longer than your own
        int bestEffort(int now) {
            for (int i = std::max(1, now); i <= std::min(w.last, st(12)); ++i) {
                if (w.state[i] == DEAD && w.life[i] >= w.life[0] + st(12)) return i;
            }
            return -1;
        }

        void retime(int left, int total) {
            queueShift(left);
            buf.shift = total;
        }

        void sent(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int at, bool effort) {
            w.on = false;
            char const* name = w.down ? "press" : "release";
            int kind = clickNow, kindDual = clickDual;
            clickNow = w.click;
            clickDual = w.clickDualKind;
            bool good = w.state[at] == GOOD || effort;
            queueWhy(0, w.roomy > 0 ? fmt::format("this place is not known yet: it waited {}t, that leaves the most room for your next edge", at) : good ? fmt::format("it died in {}t as made, now it lives through your next edge", w.base) : fmt::format("no timing lives through your next edge ({} looked at), it went out after {}t", w.runs, at));
            if (good) {
                noteSave(layer, at);
                clickSaved(at, -1, effort);
                say("SAVED {}{} +{}t ({:g}f)  wave hold: {} ({} timings, {:.1f} ms{})", name, w.tag, at, at * TICK,
                    w.roomy > 0 ? std::string("a new place, the most room for your next edge") : w.nextEdge > 0 ? fmt::format("lives through your next edge, usually {}t after it here", std::max(0, w.nextEdge - at))
                                   : fmt::format("lives through your next edge ({}t later, your usual gap)", w.gap),
                    w.runs, w.spent, effort ? ", best effort" : "");
                notePrediction(std::min<int>(w.life[at], turnAfter(at)), effort, w.slice);
            }
            else {
                buf.lastNoSaveTick = tickCount;
                clickNoSave(false);
                say("no save: {}{} dies in {}t (wave hold, waited {}t, no timing up to +{}t lives through your next edge, {} looked at, {:.1f} ms)", name, w.tag,
                    w.base, at, w.last, w.runs, w.spent);
            }
            decided(layer, p1, p2, w.dual, 0, w.down, w.horizon, -1);
            if (pending.active && pending.tick == tickCount) {
                pending.slice = w.slice;
                pending.delay = good ? at : 0;
            }
            clickNow = kind;
            clickDual = kindDual;
        }
    }

    // every wave edge of yours: how long the last phase was, and where the edge after it came
    void waveRhythmEdge(PlayerObject* p1, bool down) {
        if (g_spotsLevel != memoryKey) {
            g_spotsLevel = memoryKey;
            g_spots[0].clear();
            g_spots[1].clear();
        }
        int ago = tickCount - g_edgeTick;
        float x = p1->getPositionX();
        if (waveRoomOn && (p1->m_playerSpeed != g_phaseSpeed || p1->m_vehicleSize != g_phaseSize)) {   // (behind a speed or size portal the old rhythm says nothing)
            g_phaseSpeed = p1->m_playerSpeed;
            g_phaseSize = p1->m_vehicleSize;
            g_phase[0] = g_phase[1] = Phase {};
            g_freshPhase = -1;
        }
        if (g_freshPhase >= 0) g_phase[g_freshPhase].add(g_freshGap);
        g_freshPhase = -1;
        if (down != g_edgeDown && ago >= 2 && ago <= st(120) && x > g_edgeX) {
            if (ago <= st(90)) {
                g_freshPhase = g_edgeDown ? 1 : 0;
                g_freshGap = ago;
            }
            auto& spots = g_spots[g_edgeDown ? 1 : 0];
            if (spots.size() > 6000) spots.clear();
            auto& spot = spots[static_cast<int>(std::floor(g_edgeX / SPOT_REACH))];
            bool known = spot.next > 0.f && std::abs(spot.next - x) < SPOT_REACH;
            spot = { known ? (spot.x + g_edgeX) * 0.5f : g_edgeX, known ? (spot.next + x) * 0.5f : x };
        }
        g_edgeTick = tickCount;
        g_edgeDown = down;
        g_edgeX = x;
    }

    // where your next edges usually come after one of this kind made here (x of each, as many as are known)
    int waveUsualNext(bool down, float x, float* out, int most) {
        int n = 0;
        while (n < most) {
            float next = g_spotsLevel == memoryKey ? nextSeen(down, x) : 0.f;
            if (next <= x + 1.f) break;
            out[n++] = x = next;
            down = !down;
        }
        return n;
    }

    // two short phases in a row (faster than the spam assist starts at): a spam, also before the CPS counter has seen enough clicks of it
    bool waveTapsFast() {
        int const half = st(120) / std::max(9, studio.spam[SM_WAVE].start);
        if (g_freshPhase < 0 || g_freshGap >= half) return false;
        auto const& before = g_phase[g_freshPhase == 1 ? 0 : 1];
        return before.count > 0 && before.gaps[0] < half;
    }

    void waveRhythmForget() {
        g_phase[0] = g_phase[1] = Phase {};
        g_spots[0].clear();
        g_spots[1].clear();
        g_edgeTick = -1000000;
        g_freshPhase = -1;
    }

    bool waveHoldActive() {
        return w.on;
    }

    void waveHoldCancel() {
        w.on = g_chain = false;
    }

    // An edge while others still wait. The partner of the held edge keeps its distance to it (late by the same time, the icon is back on the way you
    // meant). An edge of the held kind starts a new pair: it catches up, or one wait would make every click of a fast part late.
    bool waveHoldFollow(bool down, int early) {
        if (!g_chain || buf.queue.empty()) return false;
        int back = buf.queue.back().ticksLeft, own = back + (tickCount - g_chainTick);
        if (down == g_chainDown) own = std::min(own, back + std::max(st(3), spam::leastStroke(down)));
        if (w.on && !w.known && down != w.down) {
            // now the gap is no guess any more: look at the timings again with the real one
            w.known = true;
            w.roomy = 0;
            w.gap = std::clamp(tickCount - g_chainTick, 2, st(70));
            w.state.fill(UNKNOWN);
            w.state[0] = DEAD;
            w.guess = -1;
            w.debt = 0.0;
        }
        g_chainTick = tickCount;
        queueInput(std::max(back, own - (own > back ? early : 0)), down);
        return true;
    }

    WaveHoldResult waveHoldStart(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int maxDelay, int horizon, int early,
        int slice, std::string const& tag) {
        w = WaveHold {};
        g_chain = false;
        w.down = down;
        w.dual = dual && p2;
        w.slice = slice;
        w.tag = tag;
        w.horizon = horizon;
        w.click = clickNow;
        w.clickDualKind = clickDual;
        w.firstTick = tickCount + (early ? 0 : 1);
        w.x0 = p1->getPositionX();
        w.y0 = p1->getPositionY();
        char const* name = down ? "press" : "release";

        // open space: nothing in the way for the whole look-ahead
        SimEnd end = SimEnd::Ok;
        w.base = simulateOrbs(layer, p1, p2, w.dual, 0, down, horizon, -1, horizon, &end);
        if (buf.simAborted || end == SimEnd::StopSearch) return WaveHoldResult::Unknown;
        if (w.base >= horizon || buf.ghostHitPortal) {
            if (buf.explain) say("pass {}{}: safe now (survives the {}t look-ahead)", name, tag, horizon);
            return WaveHoldResult::Pass;
        }

        // the way while it waits
        std::vector<CCPoint> path;
        int limit = std::clamp(maxDelay, 1, WAVE_HOLD_MAX - 2);
        buf.recordPath = &path;
        buf.skipPress = true;
        int lived = simulate(layer, p1, p2, w.dual, 0, down, limit + 2, -1, limit + 2, &end);
        buf.recordPath = nullptr;
        buf.skipPress = false;
        if (path.size() >= 4) {
            w.dx = path[3].x - path[2].x;
            w.vy = path[3].y - path[2].y;
        }
        w.crash = lived < limit + 2 ? lived : -1;
        w.last = w.crash >= 0 ? std::min(limit, w.crash) : limit;

        w.gap = std::clamp(usualGap(down), st(5), st(70));
        if (float next = nextSeen(down, w.x0); next > w.x0 && w.dx > 0.05f) {
            int ticks = static_cast<int>(std::lround((next - w.x0) / w.dx));
            if (ticks >= st(4) && ticks <= st(110)) w.nextEdge = ticks;
        }
        // (a crash far away, or a rhythm of yours that is known: your clicks need no help from here)
        if (waveRoomOn && w.nextEdge < 0 && w.base < st(36) && g_phase[down ? 1 : 0].count < 2) {
            double most = std::max(buf.budgetMs, 4.5) - clickMs();
            w.roomy = roomiest(layer, p1, p2, std::max(0.2, most));
            if (w.roomy > 0) {
                buf.shift = w.roomy;
                queueInput(w.roomy - early, down);
                w.queuedAt = tickCount;
                w.on = g_chain = true;
                g_chainDown = down;
                g_chainTick = tickCount;
                return WaveHoldResult::Held;
            }
        }
        bool reach = w.base >= turnAfter(0);
        {
            // does your next edge take care of it? Your usual one, or (not known here) anything between your shortest and your longest gap
            bool fine = false;
            std::array<int, 5> turns { turnAfter(0), -1, -1, -1, -1 };
            auto const& own = g_phase[down ? 1 : 0];
            // the first clicks of a part never seen before: no guessing, any next edge that saves you counts
            bool blind = w.nextEdge < 0 && (own.count == 0 || (own.count == 1 && own.gaps[0] > st(40)));
            if (blind) turns = { turnAfter(0), st(8), st(12), st(17), st(34) };
            if (!blind && w.nextEdge < 0 && own.count > 0) {
                int lo = *std::min_element(own.gaps, own.gaps + own.count), hi = *std::max_element(own.gaps, own.gaps + own.count);
                if (w.gap - lo > st(4)) turns[1] = std::max(st(5), lo);
                if (hi - w.gap > st(4)) turns[2] = std::min(hi, st(70));
            }
            for (int& turn : turns) if (turn > w.base) turn = -1;   // you would be dead before that edge
            w.life[0] = static_cast<short>(w.base);
            for (int turn : turns) {
                if (turn < 0 || fine) continue;
                int through = run(layer, p1, p2, 0, turn, &end);
                ++w.runs;
                if (buf.simAborted) return WaveHoldResult::Unknown;
                fine = through >= turn + st(12);
                if (turn == turns[0]) w.life[0] = static_cast<short>(through);
            }
            if (fine) {
                if (buf.explain) say("pass {}{}: your next edge takes care of the crash at t{} ({})", name, tag, w.base,
                    w.nextEdge > 0 ? fmt::format("you usually make it {}t later here", w.nextEdge) : fmt::format("your usual gap is {}t", w.gap));
                return WaveHoldResult::Pass;
            }
            // the crash comes after your usual edge and this place is not known: only a short wait
            if (reach && w.nextEdge < 0) w.last = std::min(w.last, st(16));
        }
        w.state[0] = DEAD;
        w.guess = guessFrom(1, 0);
        if (w.last < 1) return WaveHoldResult::Unknown;

        int learned = memoryDelay(slice, down);
        if (w.guess < 0 && learned > 0 && learned <= w.last) w.guess = learned;
        // You die before your next edge comes: worth a little more time inside the click, so that it does not have to wait for the search.
        double most = reach || buf.light ? buf.budgetMs : std::max(buf.budgetMs, 4.5);
        double own = buf.budgetMs;
        buf.budgetMs = most;
        lookFor(layer, p1, p2, 0, std::max(0.2, most - clickMs()));
        buf.budgetMs = own;
        int pick = pickAt(1);
        bool more = nextTry(1) >= 0;
        // v1.0.23 NO WAITING FOR NOTHING. It was held while the search went on, up to 13 ticks, and when nothing was found it went out late: the wave had
        // flown on the old way all that time (a press that had 62 ticks to live was dead 6 ticks after it went out).
        w.patience = st(2);
        if (pick < 0 && more && reach) {
            buf.lastNoSaveTick = tickCount;
            clickNoSave(false);
            say("no save: {}{} dies in {}t, after your next edge: it goes out as you made it ({} timings looked at, {:.1f} ms)", name, tag, w.base, w.runs, w.spent);
            return WaveHoldResult::Pass;
        }
        if (pick < 0 && !more && (pick = bestEffort(1)) < 0) {
            buf.lastNoSaveTick = tickCount;
            clickNoSave(false);
            say("no save: {}{} dies in {}t (wave hold, no timing up to +{}t lives through your next edge, {} looked at, {:.1f} ms)", name, tag, w.base, w.last, w.runs, w.spent);
            return WaveHoldResult::Pass;
        }
        if (pick < 0) pick = w.last;
        if (buf.explain && more) say("held: {}{} dies in {}t, {} timings looked at so far, the search goes on while it waits (up to +{}t)", name, tag, w.base, w.runs, w.last);
        buf.shift = pick;
        queueInput(pick - early, down);
        w.queuedAt = tickCount;
        w.on = g_chain = true;
        g_chainDown = down;
        g_chainTick = tickCount;
        return WaveHoldResult::Held;
    }

    // once a physics tick, before the queue is sent
    void waveHoldTick(PlayLayer* layer) {
        if (!w.on || g_p2.active) return;
        auto* p1 = layer->m_player1;
        if (buf.queue.empty() || buf.queue.front().down != w.down || buf.queue.front().queuedAt != w.queuedAt || !p1) {
            w.on = false;   // somebody else took the queue over
            return;
        }
        auto* p2 = w.dual ? layer->m_player2 : nullptr;
        int now = tickCount - w.firstTick;
        if (now < 0) return;
        bool wave = p1->m_isDart || (p2 && p2->m_isDart);
        if (now > w.last || !wave || (w.dual && (!p2 || !layer->m_gameState.m_isDualMode))) {
            retime(0, now);
            sent(layer, p1, p2, std::clamp(now, 0, WAVE_HOLD_MAX - 1), false);
            return;
        }
        if (w.roomy > 0) {
            retime(std::max(0, w.roomy - now), std::max(w.roomy, now));
            if (now >= w.roomy) sent(layer, p1, p2, now, true);
            return;
        }
        ClickTimer timer;
        double slice = buf.light ? 0.7 : 1.25;
        double budget = buf.budgetMs;
        buf.budgetMs = slice;
        buf.trackMovers = buf.predictMovers;
        int pick = pickAt(now);
        if (w.debt > 0.0) {
            w.debt = std::max(0.0, w.debt - slice);
        }
        else {
            double before = w.spent;
            if (pick == now) {   // about to go: once more from the state it really goes out from
                auto start = std::chrono::steady_clock::now();
                look(layer, p1, p2, now, now);
                w.spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            }
            else if (nextTry(now) >= 0) {
                lookFor(layer, p1, p2, now, slice);
            }
            w.debt = std::max(0.0, w.spent - before - slice);
            pick = pickAt(now);
        }
        buf.trackMovers = false;

        bool effort = false;
        if (pick < 0 && nextTry(now) < 0) {
            pick = bestEffort(now);
            effort = pick >= 0;
            if (!effort) pick = now;
        }
        if (pick < 0 && (now >= w.patience || (now + 1 <= w.last && w.state[now + 1] == DEAD && now + 1 + w.life[now + 1] < w.life[0] - st(2)))) {
            pick = bestEffort(now);
            effort = pick >= 0;
            if (!effort) pick = now;
        }
        if (pick < 0) pick = std::max(now, w.last);
        retime(pick - now, pick);
        if (pick <= now) sent(layer, p1, p2, now, effort);
        buf.budgetMs = budget;
    }

}