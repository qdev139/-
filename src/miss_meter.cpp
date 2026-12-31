#include "death_log.hpp"
#include "macro.hpp"
#include "late_save.hpp"
#include "macro_ghost.hpp"
#include "macro_session.hpp"
#include "miss_meter.hpp"

#include <array>
#include <chrono>

// TOO EARLY / TOO LATE. While you play, a copy of your icon is kept every few ticks, and every input the game took is written down with its
// step. When you die, the ghost (the game's own physics, macro_ghost.cpp) plays the end again:
//   1. as it was. If the ghost does not die where you died, nothing is said: a wrong number is worse than none.
//   2. with your last click moved by 1, 2, 3 ... ticks, earlier and later, up to the ticks of that gamemode. The smallest move that lives is the
//      answer: it had to come earlier = you were too late, it had to come later = you were too early.
//   3. inside that last tick: the icon is put a part of a tick further along its way, halved again and again, down to 0.01 frames.
// A click that came just after the death counts too: it was that much too late. Everything runs in small slices after the death, never while you
// play, and it changes nothing in the level.

namespace synca::miss {

    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr int SLOTS = 44, EVERY = 8;        // a copy every 8 ticks: a little more than a second back
        constexpr double WAIT_S = 0.13;             // a click this soon after the death may still be the one you were late with
        constexpr double MOST_MS = 320.0;           // all the work of one death
        constexpr int SETTLE = 8;                   // a jump that lands and stays this long lives
        constexpr int HORIZON[SM_COUNT] = { 130, 26, 80, 80, 22, 130, 80, 32 };
        constexpr bool SETTLES[SM_COUNT] = { true, false, true, true, false, true, true, false };

        struct Slot {
            PlayerObject* p = nullptr;
            long long seq = -1;
            bool held = false;
            CCPoint speed;      // how far the icon moves in a step
        };
        std::array<Slot, SLOTS> slots {};
        PlayerObject* nudged = nullptr;
        PlayLayer* owner = nullptr;
        long long seqNow = 0;
        int lastFrame = -1;
        CCPoint lastPos;
        bool havePos = false;

        struct Edge {
            long long seq = 0;
            bool down = false;
            int tick = 0;        // when and where the game got it (for the reason of the death)
            float x = 0.f;
        };
        std::vector<Edge> edges;

        // ---- after a death
        enum class Phase { Idle, Wait, Check, Search, Down, Part };
        Phase phase = Phase::Idle;
        struct Try {
            int first = -1, last = -1;   // the edges that move (first = -1: a new one is put in before the death)
            int dir = -1;                // -1 earlier, +1 later
            bool over = false;           // it cannot go any further
            int dead = 0;                // the biggest move that died so far (ticks)
        };
        std::vector<Try> tries;
        std::vector<int> moves;
        size_t moveAt = 0, tryAt = 0;
        int foundMove = 0;
        size_t foundTry = 0;
        float lo = 0.f, hi = 1.f;
        int halves = 0;
        long long deathSeq = 0;
        int deathMode = 0;
        bool heldAtDeath = false, lateClick = false;
        double lateTicks = 0.0, spentMs = 0.0;
        Clock::time_point diedAt;
        bool running = false;
        long long startSeq = 0;     // the step the run on its way began at

        mc::GhostRun& runner() {
            static auto* r = new mc::GhostRun();
            return *r;
        }

        bool shown() { return studio.fun[FUN_INDEX]; }        // the big text on the screen
        bool on() { return shown() || deaths::on(); }         // (v1.0.35: the reasons of your deaths need the check too)
        // (a gamemode without a delay is still looked at)
        int farthest() { return std::max(studio.modeTicks[deathMode], 16); }
        void noAnswer(deaths::Answer::Kind kind) {
            deaths::Answer a;
            a.kind = kind;
            a.most = farthest();
            deaths::answer(a);
        }

        bool supported(PlayLayer* layer) {
            if (!layer || !layer->m_player1 || layer->m_isPlatformer || layer->m_gameState.m_isDualMode) return false;
            if (layer->m_level && layer->m_level->m_twoPlayerMode) return false;
            return mc::state() != mc::State::Playing && !macro::stepper;
        }

        void stopWork() {
            if (running) runner().cancel();
            running = false;
            phase = Phase::Idle;
            tries.clear();
        }
        void forget() {
            stopWork();
            for (auto& s : slots) s.seq = -1;
            edges.clear();
            havePos = false;
        }
        void clearAll(bool give) {
            forget();
            for (auto& s : slots) {
                if (give) macro::freeSeedPlayer(s.p);
                s = {};
            }
            if (give) macro::freeSeedPlayer(nudged);
            nudged = nullptr;
            owner = nullptr;
            seqNow = 0;
            lastFrame = -1;
        }

        // the newest copy from before that step
        Slot const* before(long long seq) {
            Slot const* best = nullptr;
            for (auto const& s : slots) if (s.p && s.seq >= 0 && s.seq < seq && (!best || s.seq > best->seq)) best = &s;
            return best;
        }

        // starts one run: `t` moved by `ticks`, `part` of a tick less (nullptr = as it was). false = that move is not possible
        bool begin(PlayLayer* layer, Try const* t, int ticks, float part) {
            auto list = edges;
            long long from = deathSeq - 1, latest = deathSeq;
            int by = t ? st(ticks) * t->dir : 0;
            if (t && t->first < 0) {
                Edge e { deathSeq + by, !heldAtDeath };
                if (!list.empty() && e.seq <= list.back().seq) return false;
                list.push_back(e);
                from = e.seq;
            }
            else if (t) {
                size_t a = static_cast<size_t>(t->first), b = static_cast<size_t>(t->last);
                from = std::min(list[a].seq, list[a].seq + by);
                for (size_t i = a; i <= b; ++i) list[i].seq += by;
                if (a > 0 && list[a].seq <= list[a - 1].seq) return false;
                if (b + 1 < list.size() && list[b].seq >= list[b + 1].seq) return false;
                latest = std::max(latest, list[b].seq);
            }
            else for (auto const& e : list) if (e.down) from = e.seq;   // (as it was: from just before the last press)
            auto const* s = before(from);
            if (!s) return false;
            std::vector<mc::Event> events;
            int id = 0;
            for (auto const& e : list) {
                if (e.seq <= s->seq) continue;
                mc::Event ev;
                ev.id = ++id;
                ev.frame = static_cast<int>(e.seq - s->seq);
                ev.down = e.down;
                events.push_back(ev);
            }
            auto* icon = s->p;
            if (part > 0.f) {
                if (std::abs(s->speed.x) > 40.f || std::abs(s->speed.y) > 40.f) return false;
                if (!nudged) nudged = macro::makeSeedPlayer(layer);
                if (!nudged) return false;
                late::copyIcon(nudged, s->p);
                CCPoint go = s->speed * (part * static_cast<float>(st(1)) * (t && t->dir > 0 ? -1.f : 1.f));
                nudged->setPosition(nudged->getPosition() + go);
                nudged->m_position = nudged->m_position + go;
                nudged->m_lastPosition = nudged->m_lastPosition + go;
                icon = nudged;
            }
            int keep = static_cast<int>(latest - s->seq);
            running = runner().beginFrom(layer, icon, s->held, events, keep + std::max(1, st(HORIZON[deathMode])), true, keep, SETTLES[deathMode] ? st(SETTLE) : 0);
            startSeq = s->seq;
            return running;
        }

        bool lived() {
            auto const& r = runner().result();
            return r.kind == mc::GhostResult::Kind::Completed && r.hitStep < 0;
        }

        // 0.94 -> "0.94", 1.20 -> "1.2", 3.00 -> "3"
        std::string number(double v) {
            auto s = fmt::format("{:.2f}", v);
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
            return s;
        }

        void tell() {
            auto const& t = tries[foundTry];
            double ticks = std::max(0.04, static_cast<double>(foundMove) - lo) + (t.first < 0 ? lateTicks : 0.0);
            double frames = std::max(0.01, ticks / 4.0);
            auto n = number(frames);
            std::string text = fmt::format("Too {}! off by {} frame{}", t.dir > 0 ? "early" : "late", n, n == "1" ? "" : "s");
            say("MISS METER: {} ({}, {:.2f} ticks at 240, {:.0f} ms of work)", text, t.first < 0 ? "the click came after the death" : edges[static_cast<size_t>(t.first)].down ? "the last press" : "the last release", ticks, spentMs);
            {
                deaths::Answer a;
                a.kind = deaths::Answer::Kind::Moved;
                a.dir = t.dir;
                a.ticks = ticks;
                a.afterDeath = t.first < 0;
                Edge e = t.first >= 0 ? edges[static_cast<size_t>(t.first)] : Edge {};
                a.press = t.first < 0 ? !heldAtDeath : e.down;
                a.tick = e.tick;
                a.x = t.first < 0 && owner && owner->m_player1 ? owner->m_player1->getPositionX() : e.x;
                deaths::answer(a);
            }
            if (!shown()) return stopWork();
            if (studio.fun[17] && buf.funFlash && buf.funFlash->isVisible()) text += std::string("\n") + buf.funFlash->getString();   // (the recap stays under it)
            funFlash(text);
            stopWork();
        }

        void nextSearch(PlayLayer* layer) {
            int most = farthest();
            while (true) {
                if (moveAt >= moves.size() || moves[moveAt] > most) {
                    say("MISS METER: no move of the last click up to {} ticks lives ({:.0f} ms of work)", most, spentMs);
                    noAnswer(deaths::Answer::Kind::NoMove);
                    stopWork();
                    return;
                }
                if (tryAt >= tries.size()) {
                    tryAt = 0;
                    ++moveAt;
                    continue;
                }
                auto& t = tries[tryAt];
                if (!t.over && begin(layer, &t, moves[moveAt], 0.f)) return;
                t.over = true;
                ++tryAt;
            }
        }
        // the smallest move is known: how much of its last tick was needed
        void nextPart(PlayLayer* layer) {
            phase = Phase::Part;
            if (halves++ >= 5 || !begin(layer, &tries[foundTry], foundMove, (lo + hi) / 2.f)) tell();
        }
        void nextDown(PlayLayer* layer) {
            phase = Phase::Down;
            int gap = foundMove - tries[foundTry].dead;
            if (gap > 1 && begin(layer, &tries[foundTry], foundMove - 1, 0.f)) return;
            nextPart(layer);
        }

        void judge(PlayLayer* layer) {
            running = false;
            bool alive = lived();
            switch (phase) {
                case Phase::Check: {
                    long long hit = runner().result().hitStep < 0 ? -1 : startSeq + runner().result().hitStep;
                    if (hit < 0 || std::llabs(hit - deathSeq) > st(4)) {
                        noAnswer(hit < 0 ? deaths::Answer::Kind::Lives : deaths::Answer::Kind::Elsewhere);
                        say("MISS METER: the ghost {}, so nothing is said", hit < 0 ? std::string("lives with your own clicks") : fmt::format("dies {} steps away from you", hit - deathSeq));
                        stopWork();
                        return;
                    }
                    phase = Phase::Search;
                    nextSearch(layer);
                    return;
                }
                case Phase::Search:
                    if (alive) {
                        foundTry = tryAt;
                        foundMove = moves[moveAt];
                        lo = 0.f;
                        hi = 1.f;
                        halves = 0;
                        nextDown(layer);
                        return;
                    }
                    tries[tryAt].dead = moves[moveAt];
                    ++tryAt;
                    nextSearch(layer);
                    return;
                case Phase::Down:
                    if (alive) {
                        --foundMove;
                        nextDown(layer);
                    }
                    else nextPart(layer);
                    return;
                case Phase::Part:
                    (alive ? lo : hi) = (lo + hi) / 2.f;
                    nextPart(layer);
                    return;
                default: return;
            }
        }

        void prepare(PlayLayer* layer) {
            tries.clear();
            moves.clear();
            moveAt = tryAt = 0;
            int most = std::min(farthest(), SLOTS * EVERY - 40);
            for (int m = 1; m <= most; m += m < 6 ? 1 : m < 12 ? 2 : m < 30 ? 3 : 5) moves.push_back(m);
            if (!moves.empty() && moves.back() < most) moves.push_back(most);
            if (lateClick) tries.push_back({ -1, -1, -1 });
            int press = -1, release = -1;
            for (size_t i = 0; i < edges.size(); ++i) (edges[i].down ? press : release) = static_cast<int>(i);
            if (press >= 0) {
                int end = release > press ? release : press;
                tries.push_back({ press, end, -1 });
                tries.push_back({ press, end, 1 });
            }
            // where letting go steers you as well
            if (release >= 0 && (deathMode == SM_SHIP || deathMode == SM_WAVE || deathMode == SM_ROBOT)) {
                tries.push_back({ release, release, -1 });
                tries.push_back({ release, release, 1 });
            }
            phase = Phase::Check;
            if (tries.empty() || moves.empty() || !begin(layer, nullptr, 0, 0.f)) {
                noAnswer(tries.empty() ? deaths::Answer::Kind::NoMove : deaths::Answer::Kind::NotChecked);
                stopWork();
            }
        }
    }

    void beforeStep(PlayLayer* layer) {
        if (!layer || !layer->m_player1 || buf.simulating) return;
        if (!on()) {
            if (owner) clearAll(owner == layer);
            return;
        }
        if (owner != layer) {
            if (owner) clearAll(false);
            owner = layer;
        }
        auto* p1 = layer->m_player1;
        int f = macro::frameNow(layer);
        if (lastFrame >= 0 && f < lastFrame) forget();   // back in time: another attempt
        lastFrame = f;
        if (p1->m_isDead || phase != Phase::Idle || !supported(layer)) return;
        CCPoint pos = p1->getPosition();
        if (seqNow % std::max(1, st(EVERY)) == 0) {
            Slot* slot = &slots[0];
            for (auto& s : slots) if (s.seq < slot->seq) slot = &s;
            if (!slot->p) slot->p = macro::makeSeedPlayer(layer);
            if (slot->p) {
                late::copyIcon(slot->p, p1);
                slot->p->setVisible(false);
                slot->seq = seqNow;
                slot->held = gameHolds(p1);
                slot->speed = havePos ? pos - lastPos : CCPoint(0.f, 0.f);
            }
        }
        lastPos = pos;
        havePos = true;
        ++seqNow;
    }

    void onDelivered(PlayLayer* layer, bool down, bool isPlayer1) {
        if (owner != layer || !on() || buf.simulating || !isPlayer1 || !layer->m_player1 || layer->m_player1->m_isDead || phase != Phase::Idle) return;
        if (!edges.empty() && edges.back().down == down) return;
        edges.push_back({ macro::insideStep() ? seqNow - 1 : seqNow, down, tickCount, layer->m_player1->getPositionX() });
        if (edges.size() > 64) edges.erase(edges.begin(), edges.begin() + 32);
    }

    void onRaw(PlayLayer* layer, bool down, bool isPlayer1) {
        if (phase != Phase::Wait || owner != layer || !isPlayer1 || lateClick || down == heldAtDeath) return;
        lateClick = true;
        lateTicks = std::chrono::duration<double>(Clock::now() - diedAt).count() * 240.0;
    }

    void onDeath(PlayLayer* layer) {
        if (!on() || owner != layer || buf.simulating || !supported(layer) || phase != Phase::Idle || seqNow < 2) return noAnswer(deaths::Answer::Kind::NotChecked);
        deathSeq = seqNow - 1;
        deathMode = std::clamp(studioModeOf(layer->m_player1), 0, SM_COUNT - 1);
        heldAtDeath = !edges.empty() ? edges.back().down : gameHolds(layer->m_player1);
        diedAt = Clock::now();
        lateClick = false;
        lateTicks = spentMs = 0.0;
        phase = Phase::Wait;
    }

    void onReset() { forget(); }
    void onQuit() { clearAll(true); }

    void frame(float dt) {
        if (phase == Phase::Idle || buf.simulating) return;
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer || layer != owner || !on()) {
            stopWork();
            return;
        }
        auto began = Clock::now();
        if (phase == Phase::Wait) {
            if (!lateClick && std::chrono::duration<double>(began - diedAt).count() < WAIT_S) return;
            prepare(layer);
        }
        double slice = std::clamp(static_cast<double>(dt) * 350.0, 1.5, 6.0);
        auto spent = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - began).count(); };
        while (phase != Phase::Idle) {
            double left = slice - spent();
            if (left <= 0.1) break;
            if (running && !runner().done()) runner().step(layer, left);
            if (runner().done()) judge(layer);
        }
        spentMs += spent();
        if (phase != Phase::Idle && spentMs > MOST_MS) {
            if (phase == Phase::Down || phase == Phase::Part) tell();
            else {
                say("MISS METER: too slow here ({:.0f} ms), nothing is said", spentMs);
                noAnswer(deaths::Answer::Kind::NotChecked);
                stopWork();
            }
        }
    }
}