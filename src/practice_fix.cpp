#include "practice_fix.hpp"
#include "engine.hpp"
#include "spam.hpp"

namespace synca::pfix {

    namespace {
        struct Edge {
            float x = 0.f, y = 0.f;
            bool down = false;
            int mode = 0;
            bool joined = true;        // it follows the one before it directly
            float before = -1.f;       // x of the edge before it (the pattern lock: also when that one is not locked)
        };
        // the way that is known
        std::vector<Edge> g_way;
        float g_to = 0.f;              // it is trusted up to here
        std::string g_key;
        size_t g_hash = 0;
        bool g_dirty = false;
        // this attempt
        std::vector<Edge> g_live;
        struct Mark {
            CheckpointObject* what = nullptr;   // (only compared)
            size_t clicks = 0;
            float x = 0.f;
        };
        std::vector<Mark> g_marks;
        bool g_mine = false;           // the end of the way was made in this practice run
        CheckpointObject* g_loaded = nullptr;
        bool g_broken = false, g_ended = false;
        // where on the way the wave is
        size_t g_next = 0;
        float g_lastX = 0.f;
        // the last edge that waits, for the ones behind it
        struct Planned {
            bool on = false;
            size_t index = 0;
            int tick = 0;              // when it goes out
            float x = 0.f, y = 0.f, dx = 0.f, slope = 1.f;
            bool upside = false;
        } g_plan;
        // a way the wave can follow: the one of the practice fix, or the locked clicks
        struct Way {
            std::vector<Edge> const& edges;
            float to;
            size_t& next;
            float& lastX;
            Planned& plan;
            char const* name;
        };

        // ---- the pattern lock
        constexpr int LOCK_AT = 3, REPLACE_AT = 5, DROP_AT = 4;
        struct Place {
            Edge e;
            float before = -1.f;       // x of the edge before it
            int good = 0, fail = 0;
            bool locked = false;
        };
        struct Sent {
            Edge e;
            int tick = 0;
            float dx = 1.f;
        };
        std::vector<Place> g_places;
        std::vector<Sent> g_run;       // this attempt
        bool g_runBad = false, g_placesDirty = false;
        std::vector<Edge> g_lockWay;   // the locked ones from left to right
        size_t g_lockNext = 0;
        float g_lockLastX = 0.f;
        Planned g_lockPlan;
        char const* g_source = "practice fix";

        void buildLockWay() {
            std::vector<Place const*> in;
            for (auto const& p : g_places) if (p.locked) in.push_back(&p);
            std::sort(in.begin(), in.end(), [](Place const* a, Place const* b) { return a->e.x < b->e.x; });
            g_lockWay.clear();
            for (auto const* p : in) {
                Edge e = p->e;
                e.before = p->before;
                e.joined = !g_lockWay.empty() && p->before >= 0.f && g_lockWay.back().down != e.down && std::abs(g_lockWay.back().x - p->before) < 25.f;
                g_lockWay.push_back(e);
            }
            g_lockNext = 0;
            g_lockPlan.on = false;
        }

        bool sameKind(Edge const& a, Edge const& b) { return a.down == b.down && a.mode == b.mode; }

        int placeOfEdge(Sent const& s) {
            float reach = s.dx * st(6), best = 1e9f;
            int found = -1;
            for (size_t i = 0; i < g_places.size(); ++i) {
                auto const& e = g_places[i].e;
                if (!sameKind(e, s.e)) continue;
                float ax = std::abs(e.x - s.e.x), ay = std::abs(e.y - s.e.y);
                if (ax > reach || ay > (s.e.mode == SM_WAVE ? reach * 1.5f : 45.f)) continue;
                float off = ax + ay - (g_places[i].locked ? reach : 0.f);
                if (off < best) {
                    best = off;
                    found = static_cast<int>(i);
                }
            }
            return found;
        }

        // the others of this kind around here are what you do instead of it
        void dropRivals(Place const keep, float reach) {
            std::erase_if(g_places, [&](Place const& p) {
                bool same = p.e.x == keep.e.x && p.e.y == keep.e.y;
                return !same && sameKind(p.e, keep.e) && std::abs(p.e.x - keep.e.x) < reach;
            });
        }

        bool goodEdge(size_t i) {
            auto const& s = g_run[i];
            float before = i > 0 ? g_run[i - 1].e.x : -1.f, reach = s.dx * st(14);
            int at = placeOfEdge(s);
            if (at < 0) {
                if (g_places.size() < 6000) g_places.push_back({ s.e, before, 1, 0, false });
                return false;
            }
            auto& p = g_places[static_cast<size_t>(at)];
            p.fail = 0;
            if (p.locked) {
                bool relink = false;
                if (before >= 0.f && p.before < 0.f) {
                    p.before = before;
                    relink = true;
                }
                dropRivals(p, reach);
                return relink;
            }
            float n = static_cast<float>(p.good);
            p.e.x = (p.e.x * n + s.e.x) / (n + 1.f);
            p.e.y = (p.e.y * n + s.e.y) / (n + 1.f);
            if (before >= 0.f) p.before = p.before < 0.f ? before : (p.before * n + before) / (n + 1.f);
            ++p.good;
            bool rival = false;
            for (auto const& q : g_places) rival = rival || (q.locked && sameKind(q.e, p.e) && std::abs(q.e.x - p.e.x) < reach);
            if (p.good < (rival ? REPLACE_AT : LOCK_AT)) return false;
            p.locked = true;
            if (buf.explain) say("pattern lock: your {} at x {:.0f} is locked now ({} good tries{})", p.e.down ? "press" : "release", p.e.x, p.good, rival ? ", it takes the place of the old one" : "");
            dropRivals(p, reach);
            return true;
        }

        // the attempt is over (or goes on from somewhere else): what you lived through counts
        void learnRun(bool died) {
            bool changed = false;
            if (!g_runBad && buf.patternLock) {
                for (size_t i = 0; i < g_run.size(); ++i) {
                    int age = tickCount - g_run[i].tick;
                    bool last = i + 1 >= g_run.size();
                    if (age >= st(last ? 120 : 60)) {
                        changed |= goodEdge(i);
                        g_placesDirty = true;
                    }
                    else if (died && last && age >= 0) {
                        int at = placeOfEdge(g_run[i]);
                        if (at < 0) continue;
                        auto& p = g_places[static_cast<size_t>(at)];
                        g_placesDirty = true;
                        if (++p.fail < DROP_AT) continue;
                        if (p.locked && buf.explain) say("pattern lock: your {} at x {:.0f} is open again (you died right after it {} times in a row)", p.e.down ? "press" : "release", p.e.x, p.fail);
                        changed |= p.locked;
                        g_places.erase(g_places.begin() + at);
                    }
                }
            }
            g_run.clear();
            g_runBad = false;
            if (changed) buildLockWay();
        }

        std::filesystem::path lockFile() { return synca::compat::saveDir() / "practice" / (g_key + "_lock.txt"); }

        void saveLocks() {
            if (!g_placesDirty || g_key.empty()) return;
            std::error_code ec;
            std::filesystem::create_directories(lockFile().parent_path(), ec);
            auto temp = lockFile();
            temp += ".tmp";
            {
                std::ofstream out(temp, std::ios::trunc);
                if (!out) return;
                out << "synca-lock-1 " << g_hash << ' ' << g_places.size() << '\n';
                for (auto const& p : g_places) {
                    out << p.e.x << ' ' << p.e.y << ' ' << (p.e.down ? 1 : 0) << ' ' << p.e.mode << ' ' << p.before << ' ' << p.good << ' ' << p.fail << ' ' << (p.locked ? 1 : 0) << '\n';
                }
                out.close();
                if (!out) return;
            }
            std::filesystem::rename(temp, lockFile(), ec);
            if (!ec) g_placesDirty = false;
        }

        void loadLocks() {
            g_places.clear();
            g_run.clear();
            g_runBad = g_placesDirty = false;
            std::ifstream in(g_key.empty() ? std::filesystem::path() : lockFile());
            std::string word;
            size_t hash = 0, count = 0;
            if (in && (in >> word >> hash >> count) && word == "synca-lock-1" && hash == g_hash) {
                for (size_t i = 0; i < std::min<size_t>(count, 6000); ++i) {
                    Place p;
                    int down = 0, locked = 0;
                    if (!(in >> p.e.x >> p.e.y >> down >> p.e.mode >> p.before >> p.good >> p.fail >> locked)) break;
                    p.e.down = down != 0;
                    p.locked = locked != 0;
                    g_places.push_back(p);
                }
            }
            buildLockWay();
            if (!g_lockWay.empty()) say("pattern lock: {} clicks of yours are locked in this level", g_lockWay.size());
        }

        bool active() { return buf.practiceFix && !g_key.empty(); }

        std::filesystem::path file() { return synca::compat::saveDir() / "practice" / (g_key + ".txt"); }

        float stepX(PlayerObject* p) {
            return std::max(0.2f, std::abs(buf.tickDx) > 0.05f ? std::abs(buf.tickDx) : (311.58f / 240.f) * (std::abs(p->m_playerSpeed) / 0.9f));
        }

        // the clicks of this attempt up to x are good
        void trust(float to) {
            if (g_broken || g_live.empty() || to <= 0.f) return;
            size_t n = 0;
            while (n < g_live.size() && g_live[n].x < to) ++n;
            if (n == 0) return;
            float from = g_live.front().x;
            // a run that got as far as the way does is the newer one of the two; a shorter one changes nothing
            if (to < g_to) return;
            std::vector<Edge> way;
            for (auto const& e : g_way) {
                if (e.x >= from - 1.f) break;
                way.push_back(e);
            }
            // (a start position in the middle: what stands before it stays; press and release have to go on in turns)
            if (!way.empty() && way.back().down == g_live.front().down) way.pop_back();
            way.insert(way.end(), g_live.begin(), g_live.begin() + static_cast<long>(n));
            if (way.size() > 20000) return;
            bool further = to > g_to + 30.f;
            g_way = std::move(way);
            g_to = to;
            g_dirty = g_mine = true;
            if (further && buf.explain) say("practice fix: your clicks are known up to x {:.0f} now ({})", g_to, g_way.size());
        }

        // the turn from the place (x, y), after an edge that sends the wave the way "rises", until the edge "to": in ticks
        int turnTicks(float x, float y, bool rises, float slope, float dx, Edge const& to) {
            float out = rises ? 1.f : -1.f;
            // the line the wave flies on after the edge "to" (it goes the other way there): y + out * slope * x
            float have = y + out * slope * x, want = to.y + out * slope * to.x;
            int line = static_cast<int>(std::lround((want - have) * out / (2.f * slope * dx)));
            int flat = static_cast<int>(std::lround((to.x - x) / dx));
            // (riding along a floor or a ceiling there is no such line: the place counts)
            int ticks = line >= 1 && std::abs(line - flat) <= st(12) ? line : flat;
            // (v1.0.32: while you spam no stroke gets shorter than yours are; the next one finds back to your way)
            return ticks < 1 ? ticks : std::max(ticks, spam::leastStroke(to.down));
        }
    }

    void load(GJGameLevel* level) {
        g_way.clear();
        g_live.clear();
        g_marks.clear();
        g_to = 0.f;
        g_dirty = g_broken = g_ended = g_mine = false;
        g_loaded = nullptr;
        g_next = 0;
        g_plan = {};
        g_key = memoryKey;
        g_hash = level ? std::hash<std::string>{}(std::string(level->m_levelString)) : 0;
        loadLocks();
        if (g_key.empty()) return;
        std::ifstream in(file());
        std::string word;
        size_t hash = 0, count = 0;
        float to = 0.f;
        if (!(in >> word >> hash >> to >> count) || word != "synca-practice-1") return;
        if (hash != g_hash) {
            say("practice fix: the level was changed, its old clicks are left out");
            return;
        }
        std::vector<Edge> way;
        for (size_t i = 0; i < std::min<size_t>(count, 20000); ++i) {
            Edge e;
            int down = 0;
            if (!(in >> e.x >> e.y >> down >> e.mode)) return;   // (a file that was cut off)
            e.down = down != 0;
            way.push_back(e);
        }
        g_way = std::move(way);
        g_to = to;
        if (!g_way.empty()) say("practice fix: {} clicks known, up to x {:.0f}", g_way.size(), g_to);
    }

    void save() {
        saveLocks();
        if (!g_dirty || g_key.empty()) return;
        std::error_code ec;
        std::filesystem::create_directories(file().parent_path(), ec);
        auto temp = file();
        temp += ".tmp";
        {
            std::ofstream out(temp, std::ios::trunc);
            if (!out) return;
            out << "synca-practice-1 " << g_hash << ' ' << g_to << ' ' << g_way.size() << '\n';
            for (auto const& e : g_way) out << e.x << ' ' << e.y << ' ' << (e.down ? 1 : 0) << ' ' << e.mode << '\n';
            out.close();
            if (!out) return;
        }
        std::filesystem::rename(temp, file(), ec);
        if (!ec) g_dirty = false;
    }

    void forget() {
        g_places.clear();
        g_run.clear();
        buildLockWay();
        g_placesDirty = true;
        g_runBad = true;
        g_way.clear();
        g_live.clear();
        g_to = 0.f;
        g_next = 0;
        g_plan = {};
        g_broken = true;   // (from the next attempt on)
        g_dirty = true;
        save();
    }

    static void noteRun(PlayLayer* layer, bool down) {
        if (!buf.patternLock || g_key.empty() || g_runBad || g_ended || buf.owner != layer || !layer->m_player1 || layer->m_player1->m_isDead || layer->m_isPlatformer) return;
        auto* p = layer->m_player1;
        if (layer->m_gameState.m_isDualMode || p->m_isGoingLeft || spam::driving()) {   // (not your own way, or not one way)
            g_runBad = true;
            return;
        }
        auto at = p->getPosition();
        if (!g_run.empty() && at.x < g_run.back().e.x - 1.f) {
            g_runBad = true;
            return;
        }
        if (g_run.empty() ? !down : g_run.back().e.down == down) return;
        g_run.push_back({ { at.x, at.y, down, studioModeOf(p) }, tickCount, stepX(p) });
    }

    void onSent(PlayLayer* layer, bool down, bool player1) {
        if (player1) noteRun(layer, down);
        if (!player1 || !active() || buf.owner != layer || g_broken || g_ended || !layer->m_player1 || layer->m_player1->m_isDead || layer->m_isPlatformer) return;
        auto* p = layer->m_player1;
        auto at = p->getPosition();
        if (!g_live.empty() && at.x < g_live.back().x - 1.f) {   // (it goes backwards: places do not tell the order any more)
            g_broken = true;
            return;
        }
        if (!g_live.empty() && g_live.back().down == down) return;
        if (g_live.empty() && !down) return;
        g_live.push_back({ at.x, at.y, down, studioModeOf(p) });
    }

    void onDeath(PlayLayer* layer) {
        if (buf.owner == layer && !g_ended) learnRun(true);
        if (buf.owner == layer) g_ended = true;   // (what still comes is no part of the run)
    }

    void onNoclip() { g_broken = g_runBad = true; }

    void onStored(PlayLayer* layer, CheckpointObject* checkpoint) {
        if (!active() || buf.owner != layer || !checkpoint || !layer->m_player1 || layer->m_player1->m_isDead) return;
        std::erase_if(g_marks, [&](Mark const& m) { return m.what == checkpoint; });
        g_marks.push_back({ checkpoint, g_live.size(), layer->m_player1->getPositionX() });
        trust(layer->m_player1->getPositionX());
    }

    void onLoaded(CheckpointObject* checkpoint) {
        g_loaded = checkpoint;
    }

    void onReset(PlayLayer* layer) {
        if (!g_ended) learnRun(false);
        g_run.clear();
        g_runBad = false;
        g_lockPlan = {};
        g_lockNext = 0;
        g_lockLastX = 0.f;
        g_plan = {};
        g_next = 0;
        g_lastX = 0.f;
        bool known = false;
        if (g_loaded) {
            for (size_t i = 0; i < g_marks.size(); ++i) {
                if (g_marks[i].what != g_loaded) continue;
                known = true;
                if (g_live.size() > g_marks[i].clicks) g_live.resize(g_marks[i].clicks);
                // you took the last checkpoint away and went back: what came after this one was no good
                if (g_mine && g_to > g_marks[i].x) {
                    g_to = g_marks[i].x;
                    g_dirty = true;
                }
                g_marks.resize(i + 1);
                break;
            }
        }
        if (!known) {
            g_live.clear();
            g_mine = false;
            if (!g_loaded) g_marks.clear();
        }
        g_loaded = nullptr;
        g_broken = g_ended = false;
        // held at the checkpoint and not any more (or the other way round): the respawn is where that changed
        if (known && layer->m_player1) {
            bool holds = gameHolds(layer->m_player1), was = !g_live.empty() && g_live.back().down;
            auto at = layer->m_player1->getPosition();
            if (holds != was) g_live.push_back({ at.x, at.y, holds, studioModeOf(layer->m_player1) });
        }
    }

    void onComplete(PlayLayer* layer) {
        if (!g_ended && buf.owner == layer) learnRun(false);
        if (!active() || g_ended || buf.owner != layer || !layer->m_player1 || layer->m_player1->m_isDead) return;
        float to = layer->m_player1->getPositionX();
        g_to = std::min(g_to, to);   // (a finished run always counts)
        trust(to);
        g_ended = true;
        save();
    }

    static int waitOn(Way const& way, PlayLayer* layer, PlayerObject* p1, bool down, int most) {
        auto const& g_way = way.edges;
        float const g_to = way.to;
        auto& g_next = way.next;
        auto& g_lastX = way.lastX;
        auto& g_plan = way.plan;
        g_plan.on = false;
        if (g_way.empty() || !p1->m_isDart || most <= 0 || p1->m_isGoingLeft) return -1;
        float x = p1->getPositionX(), y = p1->getPositionY(), dx = stepX(p1);
        if (x < g_lastX - 5.f) g_next = 0;
        g_lastX = x;
        // the edge of this kind that comes next on the way
        size_t i = g_next;
        while (i < g_way.size() && (g_way[i].x < x - dx * st(10) || g_way[i].down != down || g_way[i].mode != SM_WAVE)) ++i;
        if (i >= g_way.size() || g_way[i].x > std::min(g_to, x + dx * (most + st(6)))) {
            if (buf.explain) say("{}: no {} known here", way.name, down ? "press" : "release");
            return -1;
        }
        // v1.0.35: the edge before that place is still ahead of you, so it belongs to one of your next clicks and not to this one (the places in
        // between are not locked yet: a release waited 30 ticks for the place of the next release)
        // (v1.0.38: a few ticks ahead are enough when the place itself is far away. A short tap was held 30 ticks, for the long hold after it)
        if (g_way[i].before > x + dx * st(g_way[i].x > x + dx * st(15) ? 1 : 8)) {
            if (buf.explain) say("{}: the {} {:.0f}t ahead is the place of a later click", way.name, down ? "press" : "release", (g_way[i].x - x) / dx);
            return -1;
        }
        // fast taps: a tap that comes much too early for its place is an extra one, it does not wait for the next one's
        for (size_t k = i; k-- > 0;) {
            if (g_way[k].down != down) continue;
            if (float gap = (g_way[i].x - g_way[k].x) / dx; gap < st(40)) most = std::min(most, std::max(st(3), static_cast<int>(gap * 0.75f)));
            break;
        }
        if (g_way[i].x > x + dx * (most + st(3))) {
            if (buf.explain) say("{}: an extra tap, it does not wait", way.name);
            return -1;
        }
        auto const& e = g_way[i];
        float slope = p1->m_vehicleSize < 1.f ? 2.f : 1.f;
        bool upside = p1->m_isUpsideDown, rises = down != upside;
        // where the icon is while the edge waits
        std::vector<CCPoint> path;
        int limit = most + 1;
        buf.recordPath = &path;
        buf.skipPress = true;
        SimEnd end;
        simulate(layer, p1, nullptr, false, 0, down, limit, -1, limit, &end);
        buf.recordPath = nullptr;
        buf.skipPress = false;
        if (buf.simAborted) {
            buf.simAborted = false;
            return -1;
        }
        // the tick from which it flies on along the line it had on the way
        float out = rises ? 1.f : -1.f;
        int best = 0;
        float least = 1e9f;
        std::vector<CCPoint> at { { x, y } };
        at.insert(at.end(), path.begin(), path.end());
        for (size_t k = 0; k < at.size() && static_cast<int>(k) <= most; ++k) {
            float off = std::abs((at[k].y - out * slope * at[k].x) - (e.y - out * slope * e.x));
            if (off < least - 0.01f) {
                least = off;
                best = static_cast<int>(k);
            }
        }
        int soonest = std::max(0, spam::leastStroke(down) - spam::strokeNow());   // (never a tiny stroke behind the last switch)
        best = std::max(best, soonest);
        if (least > slope * dx * st(3)) {   // (it is somewhere else than last time)
            if (buf.explain) say("{}: you are {:.0f} units beside your way", way.name, least);
            return -1;
        }
        bool more = i + 1 < g_way.size() && g_way[i + 1].joined && g_way[i + 1].x < g_to && g_way[i + 1].mode == SM_WAVE;
        std::string tried;
        auto lives = [&](int wait) {
            auto const& p = at[static_cast<size_t>(wait)];
            int turn = more ? turnTicks(p.x, p.y, rises, slope, dx, g_way[i + 1]) : std::clamp(static_cast<int>((g_to - p.x) / dx), 1, st(30));
            if (turn < 1) return false;
            // (never past the edge after the next one: that one gets you out of what comes there)
            int after = st(12);
            if (more && i + 2 < g_way.size() && g_way[i + 2].joined && g_way[i + 2].x < g_to) {
                float px = p.x + dx * turn, py = p.y + (rises ? 1.f : -1.f) * slope * dx * turn;
                after = std::clamp(turnTicks(px, py, !rises, slope, dx, g_way[i + 2]) - st(1), 1, after);
            }
            int length = turn + (more ? after : 0);
            SimEnd e2;
            int got = simulateOrbs(layer, p1, nullptr, false, wait, down, length, more ? turn : -1, length, &e2);
            bool ok = !buf.simAborted && e2 != SimEnd::StopSearch && (got >= length || buf.ghostHitPortal);
            buf.simAborted = false;
            if (buf.explain) tried += fmt::format(" +{}t lives {}/{}", wait, got, length);
            return ok;
        };
        int wait = -1;
        for (int off : { 0, 1, -1, 2, -2 }) {
            int k = best + off;
            if (k < soonest || k > most || k >= static_cast<int>(at.size())) continue;
            if (lives(k)) {
                wait = k;
                break;
            }
            if (clickOverTime()) break;
        }
        if (wait < 0) {
            if (buf.explain) say("{}: not from here, its place is {:.0f}t away:{}", way.name, (e.x - x) / dx, tried);
            return -1;
        }
        g_next = i + 1;
        auto const& p = at[static_cast<size_t>(wait)];
        g_plan = { wait > 0 && more, i, tickCount + wait, p.x, p.y, dx, slope, upside };
        return wait;
    }

    int waveWait(PlayLayer* layer, PlayerObject* p1, bool down, int most, bool locks) {
        g_plan.on = g_lockPlan.on = false;
        if (active()) {
            g_source = "practice fix";
            if (int at = waitOn({ g_way, g_to, g_next, g_lastX, g_plan, g_source }, layer, p1, down, most); at >= 0) return at;
        }
        if (!locks || !buf.patternLock || g_lockWay.empty()) return -1;
        g_source = "pattern lock";
        return waitOn({ g_lockWay, 1e9f, g_lockNext, g_lockLastX, g_lockPlan, g_source }, layer, p1, down, most);
    }

    char const* source() { return g_source; }

    static int followOn(Way const& way, bool down, int most) {
        auto const& g_way = way.edges;
        float const g_to = way.to;
        auto& g_next = way.next;
        auto& g_plan = way.plan;
        if (!g_plan.on) return -1;
        size_t i = g_plan.index + 1;
        if (i >= g_way.size() || g_way[i].down != down || !g_way[i].joined) {
            g_plan.on = false;
            return -1;
        }
        bool rises = g_way[g_plan.index].down != g_plan.upside;
        int turn = turnTicks(g_plan.x, g_plan.y, rises, g_plan.slope, g_plan.dx, g_way[i]);
        int wait = g_plan.tick + turn - tickCount;
        if (turn < 1 || wait < 1 || wait > most) {
            g_plan.on = false;
            return -1;
        }
        g_plan.x += g_plan.dx * turn;
        g_plan.y += (rises ? 1.f : -1.f) * g_plan.slope * g_plan.dx * turn;
        g_plan.index = i;
        g_plan.tick += turn;
        g_next = i + 1;
        g_plan.on = i + 1 < g_way.size() && g_way[i + 1].joined && g_way[i + 1].x < g_to && g_way[i + 1].mode == SM_WAVE;
        return wait;
    }

    int waveFollow(bool down, int most) {
        if (g_plan.on && active()) return followOn({ g_way, g_to, g_next, g_lastX, g_plan, "practice fix" }, down, most);
        if (g_lockPlan.on && buf.patternLock) return followOn({ g_lockWay, 1e9f, g_lockNext, g_lockLastX, g_lockPlan, "pattern lock" }, down, most);
        return -1;
    }

    int lockedNext(float x, bool down, float* out, int most) {
        if (!buf.patternLock || g_lockWay.empty()) return 0;
        float dx = std::max(0.2f, std::abs(buf.tickDx)), best = 1e9f;
        size_t at = g_lockWay.size();
        auto first = std::lower_bound(g_lockWay.begin(), g_lockWay.end(), x - dx * st(10), [](Edge const& e, float v) { return e.x < v; });
        for (auto it = first; it != g_lockWay.end() && it->x < x + dx * st(20); ++it) {
            if (it->down != down || it->mode != SM_WAVE || std::abs(it->x - x) >= best) continue;
            best = std::abs(it->x - x);
            at = static_cast<size_t>(it - g_lockWay.begin());
        }
        int n = 0;
        for (size_t i = at + 1; n < most && i < g_lockWay.size() && g_lockWay[i].joined && g_lockWay[i].mode == SM_WAVE; ++i) {
            if (g_lockWay[i].x <= x + 1.f) break;
            out[n++] = g_lockWay[i].x;
        }
        return n;
    }

    size_t lockedCount() { return g_lockWay.size(); }
    size_t learnedCount() { return g_places.size(); }

    static Next nearOn(std::vector<Edge> const& g_way, float g_to, PlayerObject* p1, bool down) {
        Next out;
        if (g_way.empty() || !p1 || p1->m_isDart || p1->m_isGoingLeft) return out;
        float x = p1->getPositionX(), dx = stepX(p1);
        auto ticks = [&](size_t i) { return static_cast<int>(std::lround((g_way[i].x - x) / dx)); };
        int mode = studioModeOf(p1);
        size_t best = g_way.size();
        auto first = std::lower_bound(g_way.begin(), g_way.end(), x - dx * st(down ? 10 : 60), [](Edge const& e, float at) { return e.x < at; });
        for (size_t i = static_cast<size_t>(first - g_way.begin()); i < g_way.size() && g_way[i].x < std::min(g_to, x + dx * st(40)); ++i) {
            if (!g_way[i].down || g_way[i].mode != mode) continue;
            if (!down && g_way[i].x > x) break;   // (a release: the press before it)
            if (best == g_way.size() || std::abs(ticks(i)) < std::abs(ticks(best))) best = i;
        }
        if (best == g_way.size()) return out;
        auto known = [&](size_t i) { return i < g_way.size() && g_way[i].x < g_to; };
        out.press = ticks(best);
        if (!known(best + 1) || !g_way[best + 1].joined) return out;
        out.hold = ticks(best + 1) - ticks(best);
        if (!known(best + 2) || !g_way[best + 2].joined) return out;
        out.next = ticks(best + 2);
        if (!known(best + 3) || !g_way[best + 3].joined) return out;
        out.nextHold = ticks(best + 3) - ticks(best + 2);
        if (known(best + 4) && g_way[best + 4].joined) out.second = ticks(best + 4);
        return out;
    }

    Next pressNear(PlayerObject* p1, bool down) { return active() ? nearOn(g_way, g_to, p1, down) : Next {}; }
    Next lockedNear(PlayerObject* p1, bool down) { return buf.patternLock ? nearOn(g_lockWay, 1e9f, p1, down) : Next {}; }

    int pressWait(PlayLayer* layer, PlayerObject* p1, int most) {
        if (!active() || g_way.empty() || most <= 0 || usPerGhostTick() > 25.0) return -1;
        auto way = pressNear(p1, true);
        if (way.press < 1 || way.press > most || way.hold < 1) return -1;
        float x = p1->getPositionX(), dx = stepX(p1);
        int length = std::min(st(180), static_cast<int>((g_to - x) / dx));
        if (length < way.press + st(24)) return -1;
        std::vector<int> later;
        for (auto const& e : g_way) {
            int t = static_cast<int>(std::lround((e.x - x) / dx));
            if (t >= way.press + way.hold + 1 && t < length) later.push_back(t);
        }
        std::string tried;
        auto lives = [&](int wait) {
            std::vector<int> edges { wait + way.hold };
            for (int t : later) if (t > edges.back()) edges.push_back(t);
            buf.routeEdges = &edges;
            buf.runOn = true;
            SimEnd end;
            int got = wait + simulate(layer, p1, nullptr, false, wait, true, length - wait, -1, length - wait, &end);
            buf.routeEdges = nullptr;
            buf.runOn = false;
            bool ok = !buf.ghostDied || buf.ghostHitPortal || got >= length;
            if (buf.simAborted || end == SimEnd::StopSearch) ok = wait == 0;   // (not looked at to its end: nothing is known against yours)
            buf.simAborted = false;
            if (buf.explain) tried += fmt::format(" +{}t lives {}/{}", wait, got, length);
            return ok;
        };
        if (lives(0)) return -1;
        for (int off : { 0, 1, -1, 2, -2 }) {
            int k = way.press + off;
            if (k < 1 || k > most) continue;
            if (clickOverTime()) break;
            if (lives(k)) return k;
        }
        if (buf.explain) say("practice fix: not from here, its place is {}t away:{}", way.press, tried);
        return -1;
    }

    size_t count() { return g_way.size(); }

    std::string percentText() {
        if (!buf.practiceFix || g_way.empty() || g_to <= 0.f || !levelScan.done || levelScan.lastX <= 0.f) return "-";
        return fmt::format("{} %", std::clamp(static_cast<int>(g_to / levelScan.lastX * 100.f), 0, 100));
    }

    std::string statusText() {
        if (!buf.practiceFix) return "off";
        if (g_way.empty() || g_to <= 0.f) return "nothing known yet";
        if (levelScan.done && levelScan.lastX > 0.f) return fmt::format("known up to {} %", std::clamp(static_cast<int>(g_to / levelScan.lastX * 100.f), 0, 100));
        return fmt::format("{} clicks known", g_way.size());
    }
}

// the checkpoints of practice mode
class $modify(PracticeFixLayer, PlayLayer) {
    void storeCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::storeCheckpoint(checkpoint);
        synca::pfix::onStored(this, checkpoint);
    }
    void loadFromCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::loadFromCheckpoint(checkpoint);
        synca::pfix::onLoaded(checkpoint);
    }
    void levelComplete() {
        synca::pfix::onComplete(this);
        PlayLayer::levelComplete();
    }
};