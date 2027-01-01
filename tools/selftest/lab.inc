// THE JUMP BENCH (selftest.cpp includes this; a test build only). It builds a small level with one jump, plays EVERY press tick with the
// buffer off (so the true window of the jump is known, from the game itself), then plays every early click with the buffer on and writes
// down where the buffer put it and whether the icon lived.
//   lab name key=value ...        one jump, put in the list          labrun      plays the list (the plan goes on when it is done)
//   speed 0..4 (0 = 1x, 1 = 0.5x, 2 = 2x, 3 = 3x, 4 = 4x) | mini 0/1 | mode 0 cube 2 ball 5 robot | gap units between the platforms
//   plat length of the platform | ceil units before the edge where the ceiling spikes end (-1 = none) | next units after the landing where the
//   next spike stands (-1 = none) | hold ticks | early how many ticks before the window the first click is | frac 0..0.99 inside the tick
//   (as Click Between Frames gives it) | spikes 1 = a row of this many ground spikes instead of the platforms | mem 1 = the memory stays
namespace lab {
    template <class... A>
    void note(fmt::format_string<A...> f, A&&... a) {
        char dir[1024] = {};
        GetEnvironmentVariableA("SORA_TEST_OUT", dir, sizeof(dir));
        std::ofstream(std::string(dir) + "\\lab.txt", std::ios::app) << fmt::format(f, std::forward<A>(a)...) << "\n";
    }

    struct Scene {
        std::string name;
        std::map<std::string, float> v;
        std::string file;   // a drawn scene (tools\selftest\scenes)
        std::string raw;    // a real level from its text (spam.inc)
        std::string kept;   // a death the mod kept (replay.inc)
        float get(char const* key, float fallback) const {
            auto it = v.find(key);
            return it == v.end() ? fallback : it->second;
        }
    };
    struct Try {
        bool alive = false;
        int sent = -1;          // the tick (since the start) in which the game got the press
        double ms = 0.0;        // the click itself
        double worstTick = 0.0; // the slowest tick between the click and the press
        std::string why;
        int runs = 0, ticks = 0;
        int moved = 0;          // wave: edges on time that the buffer moved anyway
        int diedAt = -1;
    };

    std::vector<Scene> g_list;
    size_t g_at = 0;
    int g_state = 0;            // 0 nothing, 1 load, 2 wait, 3 truth, 4 the buffer
    int g_waited = 0;
    bool g_driving = false;     // an update of the bench itself
    bool g_hold = false;        // the level stands still for everybody else
    int g_slow = 0;             // microseconds added to every predicted tick (what a crowded level costs)
    float g_frac = 0.f;         // a click inside the next physics step
    bool g_fracDown = false;
    int g_lose = 0;   // this many of ten releases never reach the game (100 more: and the mod does not look)
    int g_ticks = 0, g_sent = -1;
    bool g_waveRun = false, g_watch = false, g_wantUp = false;   // wave: the edge being tested was made, what the game gets now is noted
    float g_edge = 0.f, g_end = 0.f, g_pre = 0.f;
    int g_edgeTick = 0, g_landTick = 0, g_k = 0, g_from = 0, g_to = 0;
    int g_first = -1, g_last = -1, g_diedOnTime = -1;
    std::set<int> g_good;
    std::map<int, Try> g_tries;
    double g_real = 0.0;

    struct Director : CCDirector {
        static void setDelta(CCDirector* d, float v) { d->*(&Director::m_fDeltaTime) = v; }
    };

    bool busy() { return g_state != 0; }

    float stepOf(int speed) {
        static float const units[] = { 311.58f, 251.16f, 387.42f, 468.f, 576.f };
        return units[std::clamp(speed, 0, 4)] / 240.f;
    }

    // THE WAVE BENCH (wave=1): a zigzag the way a person clicks it. turns edges, gap ticks apart, a block "clear" units above every upper turn and
    // below every lower one ("off" ticks before the turn), "wide" blocks each. Edge number "test" is made early, all the others on time (+- jit),
    // and the ticks of the later edges stay as they are: exactly what happens when one release comes too early.
    std::vector<int> g_edges;   // the ticks of the edges as they should be (0 = press, 1 = release, ...)
    constexpr int WAVE_START = 60;

    std::string waveObjects(Scene const& s) {
        float step = stepOf(static_cast<int>(s.get("speed", 0)));
        bool mini = s.get("mini", 0) > 0.f;
        float rise = step * (mini ? 2.f : 1.f), half = mini ? 6.f : 10.f;
        int turns = static_cast<int>(s.get("turns", 6)), gap = static_cast<int>(s.get("gap", 24));
        int uneven = static_cast<int>(s.get("uneven", 0));
        float clear = s.get("clear", 8.f);
        int off = static_cast<int>(s.get("off", 0)), wide = static_cast<int>(s.get("wide", 1));
        int first = static_cast<int>(s.get("first", 60));   // the first rise, up to the middle of the screen
        int start = static_cast<int>(s.get("start", WAVE_START));
        g_edges = { start };
        std::string o;
        float y = s.get("y0", mini ? 6.f : 10.f) + first * rise;
        int at = start + first;
        for (int i = 0; i < turns; ++i) {
            bool top = i % 2 == 0;   // (the edge after the first press is a release at an upper turn)
            g_edges.push_back(at);
            float sign = top ? 1.f : -1.f;
            float x = step * (at - off);
            float reach = 15.f * wide;
            // the path goes towards the block until the turn: the block has to clear the nearest point of it
            float nearest = off <= 0 ? y : y - sign * std::max(0.f, (off * step - reach) * rise / step);
            float face = nearest + sign * (half + clear);
            for (int b = 0; b < wide; ++b) for (int h = 0; h < 2; ++h)
            {
                float by = face + sign * (15.f + 30.f * h);
                o += fmt::format("1,1,2,{:.2f},3,{:.2f};", x - reach + 15.f + 30.f * b, by);
                if (s.get("dual", 0) > 0.f) o += fmt::format("1,1,2,{:.2f},3,{:.2f};", x - reach + 15.f + 30.f * b, 300.f - by);
            }
            static int const pattern[] = { -6, 9, 4, -9, 11, -3, -8, 6 };
            int length = gap + (s.get("vary", 0) > 0.f ? pattern[i % 8] : i % 2 ? uneven : -uneven);
            y -= sign * length * rise;
            at += length;
        }
        g_edges.push_back(at + 400);
        g_end = step * (at + 6);
        return o;
    }

    std::string shipObjects(Scene const& s);   // (ship.inc)
    std::string pictureObjects(float step, float rise, float tight);   // (late.inc)
    std::string build(Scene const& s) {
        int speed = static_cast<int>(s.get("speed", 0)), mode = static_cast<int>(s.get("mode", 0));
        bool mini = s.get("mini", 0) > 0.f;
        float step = stepOf(speed);
        std::string o;
        if (s.get("wave", 0) > 0.f) mode = 4;
        auto add = [&](int id, float x, float y, int rot = 0) {
            o += fmt::format("1,{},2,{:.2f},3,{:.2f}{};", id, x, y, rot ? fmt::format(",6,{}", rot) : std::string());
        };
        std::string head = fmt::format("kA13,0,kA15,0,kA16,0,kA14,,kA6,0,kA7,0,kA17,0,kA18,0,kS39,0,kA2,{},kA3,{},kA8,{},kA4,{},kA9,0,kA10,0,"
            "kA22,0,kA23,0,kA24,0,kA27,1,kA40,1,kA41,1,kA42,1,kA28,0,kA29,0,kA31,1,kA32,1,kA36,0,kA43,0,kA44,0,kA45,1,kA33,1,kA34,1,kA35,0,"
            "kA37,1,kA38,1,kA39,1,kA19,0,kA26,0,kA20,0,kA21,0,kA11,0;", mode, mini ? 1 : 0, s.get("dual", 0) > 0.f ? 1 : 0, speed);
        if (s.get("ship", 0) > 0.f) return head + shipObjects(s) + fmt::format("1,1,2,{:.2f},3,15;", g_end + 900.f);
        if (s.get("pic", 0) > 0.f) return head + pictureObjects(step, step * (mini ? 2.f : 1.f), s.get("tight", 0));
        if (s.get("wave", 0) > 0.f) return head + waveObjects(s);
        float next = s.get("next", -1.f);
        int spikes = static_cast<int>(s.get("spikes", 0));
        // SILENT CLUBSTEP'S DUAL: the cube below jumps over a row of spikes, the ball above (on the ceiling) flips onto the middle block with
        // the SAME click. "low" = a spike on the middle block the ball may not flip into, "high" = one on the ceiling it may not wait for,
        // "ball2" = the ball's next spike, which needs a click of its own while the cube is still in the air
        if (s.get("dual", 0) > 0.f) {
            float x = step * 230.f;
            for (float b = step * 30.f; b < x + 1500.f; b += 30.f) add(1, b, 225.f);
            add(47, step * 110.f, 150.f);
            for (float b = x - 45.f; b < x + 1500.f; b += 30.f) {
                add(1, b, 120.f);
            }
            for (int i = 0; i < spikes; ++i) add(8, x + 15.f + 30.f * i, 15.f);
            if (s.get("low", -1000.f) > -1000.f) add(8, x + s.get("low", 0), 150.f);
            if (s.get("high", -1000.f) > -1000.f) add(8, x + s.get("high", 0), 195.f, 180);
            g_pre = -1.f;
            g_edge = x;
            g_end = x + 30.f * spikes + 24.f;
            if (s.get("ball2", -1.f) >= 0.f) {
                add(8, g_end + 40.f + s.get("ball2", 0), 150.f);
                add(8, g_end + 70.f + s.get("ball2", 0), 150.f);
            }
            return head + o;
        }
        if (spikes > 0) {
            float x = step * 260.f;
            for (int i = 0; i < spikes; ++i) add(8, x + 15.f + 30.f * i, 15.f);
            g_pre = -1.f;
            g_edge = x;
            float air = step * 104.f;
            g_end = x + 30.f * spikes + (next >= 0.f ? std::min(next - 24.f, air) : air);
            if (next >= 0.f) for (int i = 0; i < 2; ++i) add(8, x + 30.f * spikes + next + 15.f + 30.f * i, 15.f);
            add(1, g_end + 900.f, 15.f);
            return head + o;
        }
        // on the ground, a jump of the bench's own onto the platform, the edge, the pit, the platform behind it
        g_pre = step * 60.f;
        float from = g_pre + step * (mini ? 34.f : 40.f);
        float plat = s.get("plat", step * 170.f), gap = s.get("gap", 200.f);
        int blocks = std::max(3, static_cast<int>(std::ceil(plat / 30.f)));
        for (int i = 0; i < blocks; ++i) add(1, from + 15.f + 30.f * i, 15.f);
        g_edge = from + 30.f * blocks;
        for (float x = g_edge + 20.f; x < g_edge + gap - 14.f; x += 30.f) add(8, x, 15.f);
        add(8, g_edge + gap - 15.f, 15.f);
        float ceil = s.get("ceil", -1.f);
        if (ceil >= 0.f) {   // spikes hanging over the platform: a jump under them dies
            float high = 30.f + s.get("high", 75.f);
            for (float x = g_edge - ceil - 15.f; x > from + step * 90.f; x -= 30.f) add(8, x, high, 180);
        }
        float land = g_edge + gap;
        for (int i = 0; i < 40; ++i) add(1, land + 15.f + 30.f * i, 15.f);
        if (next >= 0.f) for (int i = 0; i < 2; ++i) add(8, land + next + 15.f + 30.f * i, 45.f);
        g_end = land + (next >= 0.f ? std::max(20.f, next - 24.f) : 260.f);
        return head + o;
    }

    PlayerObject* icon(PlayLayer* l) { return l->m_player1; }

    void tick(PlayLayer* l) {
        g_driving = true;
        l->update(1.f / 240.f);
        g_driving = false;
        ++g_ticks;
    }

    bool g_record = false;
    std::vector<std::pair<int, bool>> g_fingerAt;   // everything the finger did

    void send(PlayLayer* l, bool down, float frac) {
        if (frac > 0.f) {
            g_frac = frac;
            g_fracDown = down;
            tick(l);
            g_frac = 0.f;
            return;
        }
        if (g_record) g_fingerAt.push_back({ g_ticks, down });
        l->handleButton(down, 1, true);
    }

    // one whole attempt; press < 0 = no press
    Try attempt(PlayLayer* l, Scene const& s, int press, bool buffer, int* edgeTick = nullptr, int* landTick = nullptr) {
        Try out;
        synca::buf.enabled = false;
        g_slow = static_cast<int>(s.get("slow", 0));
        synca::holdOff = s.get("old", 0) > 0.f;
        l->resetLevel();
        l->m_resumeTimer = 0;
        if (s.get("mem", 0) <= 0.f) { synca::memory.clear(); synca::waveRhythmForget(); }
        g_ticks = 0;
        g_sent = -1;
        int hold = static_cast<int>(s.get("hold", 8));
        float frac = s.get("frac", 0.f);
        bool pre = g_pre < 0.f, wasAir = false;
        int release = -1, preRelease = -1;
        for (int guard = 0; guard < static_cast<int>(s.get("ticks", 2400)); ++guard) {
            auto* p = icon(l);
            if (p->m_isDead) break;
            float x = p->getPositionX();
            if (x >= g_end) {
                out.alive = true;
                break;
            }
            Director::setDelta(CCDirector::get(), 1.f / 480.f);
            if (!pre && x >= g_pre) {
                pre = true;
                l->handleButton(true, 1, true);
                preRelease = g_ticks + (s.get("mode", 0) == 5.f ? hold : 6);
            }
            if (preRelease == g_ticks) l->handleButton(false, 1, true);
            if (g_pre >= 0.f && pre && landTick && *landTick < 0 && g_ticks > preRelease) {
                if (!p->m_isOnGround) wasAir = true;
                else if (wasAir) *landTick = g_ticks;
            }
            if (edgeTick && *edgeTick < 0 && landTick && *landTick >= 0 && !p->m_isOnGround) *edgeTick = g_ticks;
            if (press >= 0 && g_ticks == press) {
                g_sent = -1;
                synca::buf.enabled = buffer;
                synca::buf.queue.clear();
                synca::buf.appliedInput = synca::buf.realInput = false;
                synca::buf.sinceInput = 999;
                auto start = std::chrono::steady_clock::now();
                int before = g_ticks;
                send(l, true, frac);
                out.ms = synca::buf.lastPerfMs;
                out.runs = synca::buf.lastPerfRuns;
                out.ticks = synca::buf.lastPerfTicks;
                (void)start;
                release = press + hold;
                if (g_ticks != before) continue;   // (the click was inside that step)
            }
            if (release == g_ticks) {
                int before = g_ticks;
                release = -1;
                send(l, false, frac);
                if (g_ticks != before) continue;
            }
            if (s.get("trace", 0) > 0.f && press < 0 && g_ticks % 10 == 0) note("trace t{} step {} x {:.1f} y {:.1f} vy {:.2f} ground {} held {} dead {} | P2 y {:.1f} ball {} ground {}", g_ticks, synca::tickCount, x, p->getPositionY(), p->m_yVelocity, p->m_isOnGround, synca::gameHolds(p), p->m_isDead, l->m_player2 ? l->m_player2->getPositionY() : 0.f, l->m_player2 && l->m_player2->m_isBall, l->m_player2 && l->m_player2->m_isOnGround);
            bool waiting = press >= 0 && g_ticks >= press && g_sent < 0;
            auto t0 = std::chrono::steady_clock::now();
            tick(l);
            if (waiting) out.worstTick = std::max(out.worstTick, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        out.sent = g_sent;
        if (buffer) {
            if (float show = s.get("show", 0); show > 0.f && g_edgeTick - press == static_cast<int>(show)) {
                size_t n = synca::exportLines.size();
                for (size_t i = n > 22 ? n - 22 : 0; i < n; ++i) note("{} show | {}", s.name, synca::exportLines[i].substr(0, 500));
            }
            for (auto it = synca::buf.logLines.rbegin(); it != synca::buf.logLines.rend(); ++it) {
                if (it->find("SAVED") != std::string::npos || it->find("no save") != std::string::npos || it->rfind("pass", 0) == 0) {
                    out.why = *it;
                    break;
                }
            }
        }
        synca::buf.enabled = false;
        return out;
    }

    // one whole wave attempt: edge "test" at tick "when", the others as planned; the buffer is on the whole time or not at all
    Try attemptWave(PlayLayer* l, Scene const& s, int when, bool buffer) {
        Try out;
        g_slow = static_cast<int>(s.get("slow", 0));
        synca::holdOff = s.get("old", 0) > 0.f;
        synca::buf.enabled = false;
        l->resetLevel();
        l->m_resumeTimer = 0;
        if (s.get("mem", 0) <= 0.f) { synca::memory.clear(); synca::waveRhythmForget(); }
        synca::resetYourPresses();
        synca::buf.queue.clear();
        synca::buf.appliedInput = synca::buf.realInput = false;
        synca::buf.sinceInput = 999;
        synca::buf.enabled = buffer;
        g_ticks = 0;
        g_sent = -1;
        size_t test = static_cast<size_t>(s.get("test", 1)), next = 0;
        int jit = static_cast<int>(s.get("jit", 0));
        float frac = s.get("frac", 0.f);
        auto tickOf = [&](size_t i) {
            if (i == test) return when;
            int j = jit > 0 && i > 0 ? (static_cast<int>(i * 7 + 3) % (2 * jit + 1)) - jit : 0;
            return g_edges[i] + j;
        };
        g_wantUp = test % 2 == 1;
        g_waveRun = true;
        std::string path;
        for (int guard = 0; guard < static_cast<int>(s.get("ticks", 2400)); ++guard) {
            auto* p = icon(l);
            if (p->m_isDead) {
                out.diedAt = g_ticks;
                break;
            }
            if (p->getPositionX() >= g_end) {
                out.alive = true;
                break;
            }
            Director::setDelta(CCDirector::get(), 1.f / 480.f);
            if (next < g_edges.size() && tickOf(next) <= g_ticks) {
                bool down = next % 2 == 0;
                int before = g_ticks;
                if (next == test) g_watch = true;
                ++next;
                send(l, down, frac);
                if (next - 1 == test) {
                    out.ms = synca::buf.lastPerfMs;
                    out.runs = synca::buf.lastPerfRuns;
                    out.ticks = synca::buf.lastPerfTicks;
                }
                else if (buffer && !synca::buf.queue.empty()) ++out.moved;
                if (g_ticks != before) continue;
            }
            if (s.get("trace", 0) > 0.f && !buffer && when == g_edges[test] && g_ticks % 6 == 0) note("trace t{} x {:.1f} y {:.1f} held {}", g_ticks, p->getPositionX(), p->getPositionY(), synca::gameHolds(p));
            auto t0 = std::chrono::steady_clock::now();
            tick(l);
            if (buffer) out.worstTick = std::max(out.worstTick, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        g_watch = g_waveRun = false;
        out.sent = g_sent;
        if (buffer) {
            int shown = 0;
            for (auto it = synca::buf.logLines.rbegin(); it != synca::buf.logLines.rend() && shown < 400; ++it, ++shown) {
                if (it->find(g_wantUp ? "release" : "press") == std::string::npos) continue;
                if (it->find("SAVED") != std::string::npos || it->find("no save") != std::string::npos || it->find("pass") != std::string::npos) {
                    out.why = *it;
                    break;
                }
            }
        }
        synca::buf.enabled = false;
        return out;
    }

    // ---- DRAWN SCENES (scene=NAME): a small level from a file. The bench finds clicks that get through it on its own (buffer off), measures how
    // wide every click is, and then plays it the way a person does: every click a few ticks early or late, the same mistakes without the buffer,
    // with the code before v1.0.8 (nextOff) and with the new one.
    //   start mode speed mini x y | end x | clicks n | holds a b c | o id x y [rot] [more keys] | row id x0 y x1 [step] [rot] | plan t t t ...
    struct Drawn {
        int mode = 0, speed = 0, mini = 0, clicks = 3;
        float x = 0.f, y = -1.f, end = 1000.f;
        std::vector<int> holds { 8 }, plan;
        std::string objects, raw;   // (raw: a whole level from its text instead of the objects)
        bool ok = false, solved = false;   // (solved: the plan is a way through with every click in the middle of its window)
    };
    Drawn g_d;
    std::vector<std::pair<int, bool>> g_out;     // everything the game got

    // HOW IT IS SPAMMED: the strokes (from one switch of the button to the next), how many are tiny, how uneven the clicks are
    struct Rhythm {
        long strokes = 0, tiny[4] = {};   // under 3, 4, 5, 6 ticks
        long pairs = 0;
        double spread = 0;                // from one press to the next: how far off the one before (in parts of it)
        void add(std::vector<std::pair<int, bool>> const& edges) {
            int press = -1, last = -1;
            for (size_t i = 0; i + 1 < edges.size(); ++i) {
                int len = edges[i + 1].first - edges[i].first;
                if (len <= 40) {
                    ++strokes;
                    for (int k = 0; k < 4; ++k) tiny[k] += len < k + 3;
                }
                if (!edges[i].second) continue;
                if (press >= 0) {
                    int gap = edges[i].first - press;
                    if (last > 0 && last <= 40 && gap <= 40) {
                        ++pairs;
                        spread += std::abs(gap - last) / static_cast<double>(last);
                    }
                    last = gap;
                }
                press = edges[i].first;
            }
        }
        std::string text() const {
            double n = std::max(1L, strokes) / 100.0;
            return fmt::format("{} strokes, under 3t {:.1f}%, 4t {:.1f}%, 5t {:.1f}%, 6t {:.1f}%, uneven {:.0f}%", strokes, tiny[0] / n, tiny[1] / n, tiny[2] / n, tiny[3] / n, 100.0 * spread / std::max(1L, pairs));
        }
    };
    std::mt19937 g_rng(7);
    std::vector<int> g_best, g_try;
    int g_bestTick = -1, g_solveRuns = 0, g_stale = 0, g_series = 0, g_run = 0, g_edgeAt = 0;
    std::vector<std::pair<int, int>> g_windows;
    struct Series { long ghost = 0; double us = 0.0; int alive = 0, runs = 0, delay = 0, presses = 0, worst = 0; std::map<int, int> died; std::string row; double ms = 0.0; std::vector<std::string> why; std::map<int, int> off[2]; std::map<int, int> made; std::map<int, std::map<int, int>> each; };
    Series g_res[3];

    Drawn readScene(std::string const& name) {
        Drawn d;
        char dir[1024] = {};
        GetEnvironmentVariableA("SORA_TEST_SCENES", dir, sizeof(dir));
        std::ifstream in(std::string(dir) + "\\" + name + ".txt");
        for (std::string line; std::getline(in, line);) {
            std::istringstream w(line);
            std::string what;
            w >> what;
            if (what == "start") { w >> d.mode >> d.speed >> d.mini >> d.x >> d.y; d.ok = true; }
            else if (what == "end") w >> d.end;
            else if (what == "raw") {
                std::string file;
                w >> file;
                char levels[1024] = {};
                GetEnvironmentVariableA("SORA_TEST_LEVELS", levels, sizeof(levels));
                std::ifstream text(std::string(levels) + "\\" + file + ".txt", std::ios::binary);
                d.raw.assign(std::istreambuf_iterator<char>(text), std::istreambuf_iterator<char>());
                while (!d.raw.empty() && (d.raw.back() == '\n' || d.raw.back() == '\r')) d.raw.pop_back();
                if (!d.raw.empty() && d.raw.back() != ';') d.raw += ';';
                d.ok = d.ok && !d.raw.empty();
            }
            else if (what == "solved") d.solved = true;
            else if (what == "clicks") w >> d.clicks;
            else if (what == "holds") { d.holds.clear(); for (int h; w >> h;) d.holds.push_back(h); }
            else if (what == "plan") { for (int h; w >> h;) d.plan.push_back(h); }
            else if (what == "o") {
                int id = 0; float x = 0.f, y = 0.f, rot = 0.f; std::string more;
                w >> id >> x >> y; w >> rot; w >> more;
                d.objects += fmt::format("1,{},2,{:.2f},3,{:.2f}{}{};", id, x, y, rot != 0.f ? fmt::format(",6,{}", rot) : std::string(), more.empty() ? std::string() : "," + more);
            }
            else if (what == "row") {
                int id = 0; float x0 = 0.f, y = 0.f, x1 = 0.f, by = 30.f, rot = 0.f; std::string more;
                w >> id >> x0 >> y >> x1; if (!(w >> by)) by = 30.f; else { w >> rot; w >> more; }
                for (float x = x0; x <= x1 + 0.1f; x += by) d.objects += fmt::format("1,{},2,{:.2f},3,{:.2f}{}{};", id, x, y, rot != 0.f ? fmt::format(",6,{}", rot) : std::string(), more.empty() ? std::string() : "," + more);
            }
        }
        return d;
    }

    std::string drawnLevel(Drawn const& d, int dense) {
        if (!d.raw.empty()) return d.raw + d.objects + fmt::format("1,1,2,{:.2f},3,15;", d.end + 900.f);
        auto keys = [&](bool pos) {
            return fmt::format("kA2,{},kA3,{},kA8,0,kA4,{},kA9,{},kA10,0,kA22,0,kA23,0,kA24,0,kA27,1,kA40,1,kA41,1,kA42,1,kA28,0,kA29,0,kA31,1,kA32,1,kA36,0,"
                "kA43,0,kA44,0,kA45,1,kA33,1,kA34,1,kA35,0,kA37,1,kA38,1,kA39,1,kA19,0,kA26,0,kA20,0,kA21,0,kA11,0", d.mode, d.mini, d.speed, pos ? 1 : 0);
        };
        std::string o = "kA13,0,kA15,0,kA16,0,kA14,,kA6,0,kA7,0,kA17,0,kA18,0,kS39,0," + keys(false) + ";";
        if (d.y >= 0.f) o += fmt::format("1,31,2,{:.2f},3,{:.2f},{};", d.x, d.y, keys(true));
        // a crowded level: decoration all over the place (it touches nothing)
        std::string deco;
        std::mt19937 dice(11);
        int const kinds[] = { 1764, 503, 1011, 211, 1888 };
        for (int i = 0; i < dense; ++i) deco += fmt::format("1,{},2,{},3,{},121,1;", kinds[dice() % 5], static_cast<int>(dice() % 1300), static_cast<int>(dice() % 420));
        return o + d.objects + deco + fmt::format("1,1,2,{:.2f},3,15;", d.end + 900.f);
    }

    // mcheck=1: where the plans of the triggers say an object will be, against where the game really puts it
    struct Guess { GameObject* o; double x, y; int ahead; bool moving; };
    std::multimap<int, Guess> g_guess;
    struct Miss { double n = 0, sum = 0, worst = 0; };
    std::map<std::string, Miss> g_miss;
    int g_shown = 0, g_gateFrom = -1;
    void moverCheck(PlayLayer* l) {
        auto range = g_guess.equal_range(synca::tickCount);
        for (auto it = range.first; it != range.second; ++it) {
            auto const& e = it->second;
            double d = std::hypot(e.o->m_positionX - e.x, e.o->m_positionY - e.y);
            auto& m = g_miss[fmt::format("{}t ahead, {}", e.ahead, e.moving ? "already moving" : "not started yet")];
            m.n += 1;
            m.sum += d;
            m.worst = std::max(m.worst, d);
            int group = e.o->m_groups && e.o->m_groupCount > 0 ? (*e.o->m_groups)[0] : 0;
            auto& own = g_miss[fmt::format("group {}", group)];
            own.n += 1;
            own.sum += d;
            if (d > own.worst) own.worst = d;
            if (d > 0.3 && own.n < 1e6 && ++g_shown <= 14) note("mover group {} {}t ahead: now ({:.1f}, {:.1f}), guessed ({:.1f}, {:.1f}), icon x {:.1f}", group, e.ahead, e.o->m_positionX, e.o->m_positionY, e.x, e.y, icon(l)->getPositionX());
        }
        g_guess.erase(synca::tickCount);
        auto at = icon(l)->getPosition();
        for (auto const& p : synca::tp::plansNear(at.x, at.y, synca::buf.tickDx, 240.0, synca::tickCount)) {
            bool moving = false;
            for (auto const& s : p.segs) moving = moving || s.start <= 0;
            for (int ahead : { 1, 4, 20, 60 }) {
                double x, y, r;
                bool off;
                synca::tp::evaluate(p, ahead, x, y, r, off);
                if (std::hypot(x - p.x0, y - p.y0) < 0.01) continue;
                g_guess.emplace(synca::tickCount + ahead, Guess { p.object, x, y, ahead, moving });
            }
        }
    }

    // pcheck=1: every few ticks the ghost is asked where you will be (with the clicks that really come), then the game says where you were
    struct Look { int at; float x; std::vector<CCPoint> path; bool died, portal; std::string state; std::vector<CCPoint> path2; };
    struct Been { CCPoint p1, p2; bool two; std::string state; };
    std::vector<Look> g_looks;
    std::vector<Been> g_been;
    std::string stateText(PlayerObject* p) {
        char const* mode = p->m_isShip ? "ship" : p->m_isBall ? "ball" : p->m_isBird ? "ufo" : p->m_isDart ? "wave" : p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
        return fmt::format("vy {:.3f} {} {} {} speed {:.2f}", p->m_yVelocity, mode, p->m_isUpsideDown ? "upside-down" : "normal", p->m_vehicleSize < 1.f ? "mini" : "big", p->m_playerSpeed);
    }
    int g_traceAt = 0, g_traceFrom = 0;   // ptrace=tick pfrom=n: from that tick, both icons of the ghost after n .. n + 9 ticks, and of the game
    void portalLook(PlayLayer* l, std::vector<int> const& edges, size_t next, int every, int length) {
        auto* p = icon(l);
        bool two = l->m_gameState.m_isDualMode && l->m_player2;
        g_been.resize(static_cast<size_t>(g_ticks) + 1);
        g_been[static_cast<size_t>(g_ticks)] = { p->getPosition(), two ? l->m_player2->getPosition() : CCPoint {}, two, stateText(p) + fmt::format(" ground {:.0f}/{:.0f} last {:.0f}", synca::corridor::now(l).y, l->m_gameState.m_lastModeHeight, l->m_gameState.m_lastActivatedPortal1 ? l->m_gameState.m_lastActivatedPortal1->getPositionY() : 0.f) };
        if (g_traceAt > 0) {
            int n = g_ticks - g_traceAt;
            if (n >= g_traceFrom && n < g_traceFrom + 10) note("TRACE real  {:>3} | ({:.2f}, {:.2f}) {} | ({:.2f}, {:.2f}) {}", n, p->getPositionX(), p->getPositionY() - 90.f, stateText(p), l->m_player2->getPositionX(), l->m_player2->getPositionY() - 90.f, stateText(l->m_player2));
        }
        bool const trace = g_traceAt > 0 && g_ticks == g_traceAt;
        if (g_ticks % every != 3 && !trace) return;
        std::vector<int> later;
        for (size_t i = next; i < edges.size(); ++i) later.push_back(edges[i] - g_ticks);
        auto& b = synca::buf;
        bool applied = b.appliedInput, skip = b.skipPress, click = b.orbClick, after = b.orbAfterFirst, assume = b.assumeOrbs;
        b.orbClick = b.orbAfterFirst = b.assumeOrbs = false;   // (the clicks are known)
        b.appliedInput = synca::gameHolds(p);
        b.skipPress = true;
        b.routeEdges = &later;
        bool died = false;
        std::vector<CCPoint> path2;
        if (trace) for (int n = g_traceFrom; n < g_traceFrom + 10; ++n) {
            synca::recordRun(l, p, l->m_player2, two, 0, false, n, -1, &died, false, nullptr);
            note("TRACE ghost {:>3} | ({:.2f}, {:.2f}) {} | ({:.2f}, {:.2f}) {}", n, b.ghost1->getPositionX(), b.ghost1->getPositionY() - 90.f, stateText(b.ghost1), b.ghost2->getPositionX(), b.ghost2->getPositionY() - 90.f, stateText(b.ghost2));
        }
        b.recordPath2 = &path2;
        auto path = synca::recordRun(l, p, l->m_player2, two, 0, false, length, -1, &died, false, nullptr);
        std::string state = b.ghost1 ? stateText(b.ghost1) : "no ghost";
        if (b.ghost1) { auto g = synca::corridor::at(l, b.ghost1->getPositionX(), synca::corridor::now(l)); state += fmt::format(" ground {:.0f}/{:.0f}", g.y, g.height); }
        g_looks.push_back({ g_ticks, p->getPositionX(), std::move(path), died, b.ghostHitPortal, state, std::move(path2) });
        b.recordPath2 = nullptr;
        b.routeEdges = nullptr;
        b.orbClick = click;
        b.orbAfterFirst = after;
        b.assumeOrbs = assume;
        b.skipPress = skip;
        b.appliedInput = applied;
    }
    void portalReport(std::string const& name, int length, bool alive) {
        for (size_t i = 1; i < g_been.size(); ++i) if (std::abs(g_been[i].p1.x - g_been[i - 1].p1.x) > 6.f || std::abs(g_been[i].p1.y - g_been[i - 1].p1.y) > 25.f)
            note("{} |   jump at tick {}: ({:.2f}, {:.2f}) to ({:.2f}, {:.2f})", name, i, g_been[i - 1].p1.x, g_been[i - 1].p1.y - 90.f, g_been[i].p1.x, g_been[i].p1.y - 90.f);
        int good = 0, stopped = 0, wrong = 0, fell = 0, shown = 0;
        double worst = 0.0;
        for (auto const& k : g_looks) {
            int bad = -1;
            double far_ = 0.0;
            int real = static_cast<int>(g_been.size()) - 1 - k.at, n = std::min(static_cast<int>(k.path.size()), real);
            for (int i = 0; i < n; ++i) {
                auto const& now = g_been[static_cast<size_t>(k.at + i + 1)];
                auto const& r = now.p1;
                double d = std::hypot(r.x - k.path[static_cast<size_t>(i)].x, r.y - k.path[static_cast<size_t>(i)].y);
                if (static_cast<size_t>(i) < k.path2.size()) {   // the second icon: there when it should be, and at its place
                    auto const& q = k.path2[static_cast<size_t>(i)];
                    if (now.two != (q.x >= 0.f)) d = std::max(d, 999.0);
                    else if (now.two) d = std::max(d, static_cast<double>(std::hypot(now.p2.x - q.x, now.p2.y - q.y)));
                }
                if (d > 1.0 && bad < 0) bad = i;
                far_ = std::max(far_, d);
            }
            worst = std::max(worst, far_);
            bool cut = static_cast<int>(k.path.size()) < std::min(length, real - 2);
            if (bad >= 0) ++wrong;
            else if (cut && k.portal) ++stopped;
            else if (cut) ++fell;
            else ++good;
            if ((bad >= 0 || cut) && ++shown <= 3) {
                size_t at = static_cast<size_t>(k.at + 1 + (bad >= 0 ? bad : static_cast<int>(k.path.size())));
                at = std::min(at, g_been.size() - 1);
                auto const& r = g_been[at];
                auto g = k.path.empty() ? CCPoint {} : k.path[bad >= 0 ? static_cast<size_t>(bad) : k.path.size() - 1];
                note("{} |   look from x {:.0f}: {} at x {:.0f} | real ({:.1f}, {:.1f}) {} | ghost ({:.1f}, {:.1f}), it ends as {} | off by up to {:.0f}", name, k.x,
                    bad >= 0 ? "goes wrong" : k.portal ? "stops" : "dies alone", r.p1.x, r.p1.x, r.p1.y - 90.f, r.state, g.x, g.y - 90.f, k.state, far_);
                if (r.two || !k.path2.empty()) {
                    auto q = k.path2.empty() ? CCPoint { -1.f, 0.f } : k.path2[std::min(k.path2.size() - 1, static_cast<size_t>(std::max(0, bad)))];
                    if (r.two || q.x >= 0.f) note("{} |      second icon: real ({:.1f}, {:.1f}) {} | ghost ({:.1f}, {:.1f})", name, r.p2.x, r.p2.y - 90.f, r.two ? "there" : "not there", q.x, q.y - 90.f);
                }
            }
        }
        note("PCHECK {:<18} looks {:<4} right {:<4} wrong {:<4} stops at a portal {:<4} dies alone {:<4} worst {:.1f} | the run {} after {} ticks", name, g_looks.size(), good, wrong, stopped, fell, worst,
            alive ? "lived" : "ended", g_been.size());
        g_looks.clear();
        g_been.clear();
    }

    int g_cpAt = -1;
    // way 0 = buffer off, 1 = the code before v1.0.8, 2 = now
    Try play(PlayLayer* l, Scene const& s, std::vector<int> const& edges, int way) {
        Try out;
        g_slow = static_cast<int>(s.get("slow", 0));
        synca::holdOff = false;
        bool prac = s.get("prac", 0) > 0.f;   // prac=1: "v1.0.7" is the code of now without the practice fix, "NEW" with it
        synca::nextOff = way == 1 && !prac;
        synca::buf.practiceFix = prac && way >= 2;
        synca::buf.patternLock = s.get("lock", 1) > 0.f && way >= 2;
        synca::buf.enabled = false;
        l->resetLevel();
        l->m_resumeTimer = 0;
        synca::resetYourPresses();
        synca::buf.queue.clear();
        synca::buf.appliedInput = synca::buf.realInput = false;
        synca::buf.sinceInput = 999;
        synca::buf.enabled = way == 1 || way == 2;
        if (int most = static_cast<int>(s.get("window", 0)); most > 0) for (int& t : synca::studio.modeTicks) t = most;   // every gamemode's delay
        if (int most = static_cast<int>(s.get("window", 0)); most > 0) for (int& t : synca::studio.modeRolled) t = most;
        if (int o = static_cast<int>(s.get("orb", -1)); o >= 0) for (int i = 0; i < synca::SO_COUNT; ++i) synca::studio.orbTicks[i] = synca::studio.orbRolled[i] = o;
        // alt=1..3: the spam assist helps in every gamemode (Safe, Aggressive, Full), from altstart clicks a second on
        synca::spam::ladder = static_cast<int>(s.get("lad", 1)); synca::liveMoves = static_cast<int>(s.get("live", 1)); if (s.get("noplan", 0) > 0.f) synca::tp::reset(); synca::spam::hopeless = static_cast<int>(s.get("nl", 1)); lab::g_lose = static_cast<int>(s.get("lose", 0)); synca::checkLetGo = lab::g_lose < 100; synca::spam::patternOn = static_cast<int>(s.get("pat", 2)); synca::spam::corridorLife = static_cast<int>(s.get("clife", 26));
        int alt = way == 2 ? static_cast<int>(s.get("alt", 0)) : 0;
        synca::studio.altOn = alt > 0;
        synca::buf.autoNormalRuns = true;
        for (auto& m : synca::studio.spam) { m = synca::SpamMode {}; m.level = alt; m.start = static_cast<int>(s.get("altstart", 4)); }
        // off=1: everything is set, but the buffer is OFF; off=2: it is turned off in the middle of the run (tick 120)
        int const offTest = way == 2 ? static_cast<int>(s.get("off", 0)) : 0, stageBefore = synca::buf.stage;
        synca::buf.fastWaveHelp = s.get("fast", 1) > 0.f;
        synca::tape::on = static_cast<int>(s.get("tape", 1));
        synca::tape::full = static_cast<int>(s.get("full", 1));
        synca::tape::check = static_cast<int>(s.get("check", 0));
        synca::flapCap = static_cast<int>(s.get("flap", 1));
        synca::robotCalm = static_cast<int>(s.get("rcalm", 3));
        synca::robotOrb = static_cast<int>(s.get("rorb", 1));
        synca::air::on = static_cast<int>(s.get("air", 1));
        synca::air::ball = static_cast<int>(s.get("airball", 1));
        synca::air::ship = static_cast<int>(s.get("airship", 1));
        synca::air::ufo = static_cast<int>(s.get("airufo", 1));
        synca::air::blind = static_cast<int>(s.get("ablind", 0));
        synca::air::mostSteps = static_cast<int>(s.get("asteps", 60000));
        for (auto* taste : { &synca::air::swingTaste, &synca::air::ballTaste, &synca::air::shipTaste, &synca::air::ufoTaste }) {
            static std::map<void*, synca::air::Taste> own;
            auto t = own.try_emplace(taste, *taste).first->second;
            *taste = { static_cast<int>(s.get("alate", static_cast<float>(t.late))), s.get("acost", t.cost), s.get("again", t.gain), s.get("ashare", t.share), static_cast<int>(s.get("afine", static_cast<float>(t.fine))), static_cast<int>(s.get("acalm", static_cast<float>(t.calm))) };
        }
        synca::air::direct = static_cast<int>(s.get("direct", 3));
        synca::air::two = static_cast<int>(s.get("atwo", 1));
        synca::nextApart = static_cast<int>(s.get("apart", 1));
        synca::air::pickMs = s.get("ams", 2.5f);
        synca::air::edge = s.get("aedge", 0.4f);
        synca::air::plans = std::clamp(static_cast<int>(s.get("aplans", 5)), 1, 5);
        synca::air::trace_ = s.get("atrace", 0.f) > 0.5f;
        synca::cliffNow = s.get("cliff", 1.f) > 0.5f;
        synca::tapNow = s.get("tapnow", 1.f) > 0.5f;
        synca::spam::evenOn = s.get("even", 1.f) > 0.5f;
        synca::wallNow = s.get("wallnow", 1.f) > 0.5f;
        synca::robotLiftOn = s.get("rlift", 1.f) > 0.5f;
        synca::robotHigher = s.get("rhigh", 1.f) > 0.5f;
        synca::cliffNext = s.get("cnext", 1.f) > 0.5f;
        synca::moversOnce = s.get("monce", 1.f) > 0.5f;
        synca::tp::switchOn = s.get("swon", 1.f) > 0.5f;
        synca::orbKeep = s.get("orbkeep", 1.f) > 0.5f;
        synca::waveRoomOn = s.get("wroom", 1) > 0.f; synca::spamJumps = s.get("spamjumps", 1.f) > 0.5f;
        synca::air::own = static_cast<int>(s.get("aown", 10));
        synca::air::past = static_cast<int>(s.get("apast", 130));
        synca::corridor::exact = static_cast<int>(s.get("portals", 1));
        synca::spam::followLeaps = static_cast<int>(s.get("leaps", 1));
        synca::spam::askLog = s.get("asks", 0) > 0.f && way == 2;
        synca::spam::Map::frontKills = s.get("front", 1) > 0.f;
        synca::spam::dutyByCps = s.get("duty", 1) > 0.f;
        for (auto& m : synca::studio.spam) m.wait = static_cast<int>(s.get("altwait", 0));
        synca::spam::Map::tightEnd = s.get("tend", 1) > 0.f;
        synca::orbGrid = static_cast<int>(s.get("grid", 1));
        synca::ringsLate = static_cast<int>(s.get("rings", 1));
        synca::cubeSpamFrom = static_cast<int>(s.get("cspam", 4));
        g_traceAt = static_cast<int>(s.get("ptrace", 0));
        g_traceFrom = static_cast<int>(s.get("pfrom", 1));
        synca::air::forget();
        if (float ms = s.get("budget", 0); ms > 0.f) synca::buf.userBudget = ms;   // (your setting; the test copy runs with less)
        if (offTest == 1) synca::studioSetStage(synca::STUDIO_STAGE_OFF);
        int offWrong = 0;
        bool droveAtOff = false;
        g_ticks = 0;
        g_out.clear();
        g_record = true;
        size_t next = 0;
        float frac = s.get("frac", 0.f);
        bool trace = s.get("trace", 0) > 0.f && way == 0 && g_state == 6 && g_run == 0;
        for (int guard = 0; guard < static_cast<int>(s.get("ticks", 2400)); ++guard) {
            auto* p = icon(l);
            if (p->m_isDead) {
                out.diedAt = g_ticks;
                break;
            }
            if (p->getPositionX() >= g_d.end) {
                out.alive = true;
                break;
            }
            Director::setDelta(CCDirector::get(), 1.f / 480.f);
            if (way == 3 && g_cpAt >= 0 && g_ticks == g_cpAt) {
                l->markCheckpoint();
                int at = g_ticks;
                bool held = synca::gameHolds(p);
                for (int i = 0; i < 20; ++i) {
                    if (i == 4 || i == 12) send(l, (i == 4) != held, frac);
                    if (!icon(l)->m_isDead) tick(l);
                }
                l->resetLevel();
                l->m_resumeTimer = 0;
                if (held != synca::gameHolds(icon(l))) send(l, held, frac);
                g_ticks = at;
                g_cpAt = -2;
                continue;
            }
            if (offTest == 2 && g_ticks == 120 && synca::buf.stage != synca::STUDIO_STAGE_OFF) {
                droveAtOff = synca::spam::driving();
                synca::studioSetStage(synca::STUDIO_STAGE_OFF);
            }
            if (offTest && g_ticks > (offTest == 1 ? 1 : 122) && (synca::buf.enabled || synca::gameHolds(p) != synca::buf.realInput || !synca::buf.queue.empty())) ++offWrong;
            if (way == 2 && s.get("mcheck", 0) > 0.f) {
                static int seen = -1;
                if (seen != synca::tickCount) moverCheck(l);
                seen = synca::tickCount;
            }
            // gate=1: a stuck click (its plan was 5 ticks, it never comes) must go after 0.1 s; gate=2: a wait planned for 60 ticks must not be cut
            if (int g = static_cast<int>(s.get("gate", 0)); g > 0 && way == 2) {
                static int put = -1;
                if (g_ticks == 20 && put != g_run) {
                    put = g_run;
                    synca::QueuedInput e {};
                    e.ticksLeft = g == 1 ? 1000 : 60;
                    e.planned = g == 1 ? 5 : 60;
                    e.queuedAt = synca::tickCount;
                    e.down = !synca::buf.appliedInput;
                    synca::buf.queue.push_back(e);
                    g_gateFrom = g_ticks;
                }
                if (g_gateFrom >= 0 && synca::buf.queue.empty()) {
                    note("GATE test {}: the click went {} ticks after it was queued", g, g_ticks - g_gateFrom);
                    g_gateFrom = -1;
                }
            }
            if (s.get("pcheck", 0) > 0.f && way == 0) portalLook(l, edges, next, static_cast<int>(s.get("every", 9)), static_cast<int>(s.get("look", 170)));
            if (trace && (g_ticks % 6 == 0 || (s.get("trace", 0) > 1.f && g_ticks >= s.get("tfrom", 0)))) note("trace t{} x {:.1f} y {:.1f} vy {:.2f} ground {} down {} held {}", g_ticks, p->getPositionX(), p->getPositionY() - 90.f, p->m_yVelocity, p->m_isOnGround, p->m_isUpsideDown, synca::gameHolds(p));
            if (next < edges.size() && edges[next] <= g_ticks) {
                int before = g_ticks;
                bool down = next % 2 == 0;
                ++next;
                send(l, down, frac);
                out.ms = std::max(out.ms, synca::buf.lastPerfMs);
                if (way > 0) { g_res[g_series].ghost += synca::buf.lastPerfTicks; g_res[g_series].us += synca::buf.lastPerfMs * 1000.0; }
                if (g_ticks != before) continue;
            }
            tick(l);
        }
        g_record = false;
        if (way > 0 && way < 3 && !out.alive) {
            int shown = 0;
            for (auto it = synca::buf.logLines.rbegin(); it != synca::buf.logLines.rend() && shown < 12; ++it) {
                if (it->find("click:") != std::string::npos || it->find("ghost audit") != std::string::npos || it->find("click release at") != std::string::npos || it->find("click kind: Cube rel") != std::string::npos || it->find("drift ") != std::string::npos || it->find("the real run") != std::string::npos || it->find("death ") == 0 || it->find("attempt:") != std::string::npos) continue;
                out.why = it->substr(0, 300) + "\n        " + out.why;
                ++shown;
            }
        }
        if (way == 2 && g_state == 6 && g_run == static_cast<int>(s.get("dump", -1))) {
            size_t n = synca::exportLines.size(), from = n > 22 ? n - 22 : 0;
            for (size_t i = from; i < n; ++i) note("{} dump | {}", s.name, synca::exportLines[i].substr(0, 700));
        }
        g_guess.clear();
        if (offTest) {
            static int bad = 0, drove = 0;
            if (g_run == 0) bad = drove = 0;
            bad += offWrong;
            drove += droveAtOff;
            if (g_run + 1 == static_cast<int>(s.get("runs", 80))) note("{} | OFF test {}: {} ticks where the game did not have your finger, Full was flying in {} runs when it was turned off", s.name, offTest, bad, drove);
            synca::studioSetStage(stageBefore);
        }
        synca::buf.enabled = false;
        synca::nextOff = false;
        return out;
    }

    int pickOf(std::vector<int> const& from) { return from[g_rng() % from.size()]; }
    int between(int a, int b) { return b <= a ? a : a + static_cast<int>(g_rng() % static_cast<unsigned>(b - a + 1)); }

    // one step of finding a way through; true = found (or given up)
    bool solveStep(PlayLayer* l, Scene const& s) {
        if (g_solveRuns == 0) {
            g_best = g_d.plan;
            g_rng.seed(static_cast<unsigned>(s.get("seed", 7)));
            g_bestTick = -1;
            g_stale = 0;
            g_try = g_best;
        }
        else {
            g_try = g_best;
            int presses = static_cast<int>(g_try.size()) / 2, how = static_cast<int>(g_rng() % 10);
            int lastEnd = g_try.empty() ? 2 : g_try.back() + 3;
            if (presses < g_d.clicks && (how < 6 || presses == 0) && lastEnd < g_bestTick - 1) {
                int at = between(std::max(lastEnd, g_bestTick - between(20, 150)), g_bestTick - 1);
                g_try.push_back(at);
                g_try.push_back(at + pickOf(g_d.holds));
            }
            else if (presses > 0) {
                int back = std::min(presses, 1 + static_cast<int>(g_rng() % 3) * static_cast<int>(g_rng() % 2));
                size_t i = static_cast<size_t>(presses - back) * 2;
                int at = std::max(i > 0 ? g_try[i - 1] + 3 : 2, g_try[i] + between(-22, 22));
                g_try.resize(i);
                g_try.push_back(at);
                g_try.push_back(at + pickOf(g_d.holds));
            }
        }
        auto t = play(l, s, g_try, 0);
        ++g_solveRuns;
        int reached = t.alive ? 1000000 : t.diedAt;
        if (reached >= g_bestTick || (g_stale > 500 && reached > 0 && g_rng() % 40 == 0)) {
            if (reached > g_bestTick) g_stale = 0;
            g_bestTick = reached;
            g_best = g_try;
        }
        ++g_stale;
        return t.alive || g_solveRuns >= static_cast<int>(s.get("solve", 9000));
    }

    std::vector<int> moved(std::vector<int> e, size_t press, int by) {
        e[press * 2] += by;
        e[press * 2 + 1] += by;
        return e;
    }

    // how wide click number i is (all the others as they are), and it is put in the middle
    void measure(PlayLayer* l, Scene const& s, size_t i) {
        int lo = 0, hi = 0;
        auto fits = [&](int by) {
            auto e = moved(g_best, i, by);
            if (e[i * 2] < 2 || (i > 0 && e[i * 2] <= e[i * 2 - 1]) || (i * 2 + 2 < e.size() && e[i * 2 + 1] >= e[i * 2 + 2])) return false;
            return play(l, s, e, 0).alive;
        };
        while (lo > -60 && fits(lo - 1)) --lo;
        while (hi < 60 && fits(hi + 1)) ++hi;
        g_best = moved(g_best, i, (lo + hi) / 2);
        g_windows.push_back({ g_best[i * 2] + lo - (lo + hi) / 2, g_best[i * 2] + hi - (lo + hi) / 2 });
    }

    // the same mistakes for all three ways
    std::vector<int> human(Scene const& s, int run) {
        std::mt19937 r(1000u + static_cast<unsigned>(run));
        int early = static_cast<int>(s.get("early", 14)), late = static_cast<int>(s.get("late", 3));
        auto e = g_best;
        int last = 1;
        if (s.get("wavy", 0) > 0.f) {   // (a wave: every press and every release has a mistake of its own)
            for (auto& at : e) {
                at = std::max(last + 1, at + static_cast<int>(r() % static_cast<unsigned>(early + late + 1)) - early);
                last = at;
            }
            return e;
        }
        for (size_t i = 0; i + 1 < e.size(); i += 2) {
            int by = static_cast<int>(r() % static_cast<unsigned>(early + late + 1)) - early, hold = std::max(3, e[i + 1] - e[i] + static_cast<int>(r() % 5u) - 2);
            e[i] = std::max(last + 1, e[i] + by);
            e[i + 1] = e[i] + hold;
            if (i + 2 < e.size()) e[i + 1] = std::min(e[i + 1], std::max(e[i] + 2, e[i + 2] - early - 1));
            last = e[i + 1];
        }
        // mash=N: N more clicks in front of the first one, 18 ticks apart (somebody who spams towards an orb)
        if (int mash = static_cast<int>(s.get("mash", 0)); mash > 0 && !e.empty()) {
            std::vector<int> more;
            for (int k = mash; k > 0; --k) if (int at = e[0] - 18 * k; at > 2) { more.push_back(at); more.push_back(at + 7); }
            e.insert(e.begin(), more.begin(), more.end());
        }
        return e;
    }

    // true = the scene is done
    bool drawnStep(PlayLayer* l, Scene const& s) {
        int const runs = static_cast<int>(s.get("runs", 80));
        if (g_state == 5 && s.get("pcheck", 0) > 0.f) {
            bool lived = play(l, s, g_d.plan, 0).alive;
            portalReport(s.name, static_cast<int>(s.get("look", 170)), lived);
            return true;
        }
        if (g_state == 5 && g_d.solved && s.get("resolve", 0) <= 0.f) {
            g_best = g_d.plan;
            g_windows.clear();
            for (auto& r : g_res) r = {};
            g_series = g_run = 0;
            g_state = 6;
            return false;
        }
        if (g_state == 5) {
            if (!solveStep(l, s)) return false;
            if (g_bestTick < 1000000) {
                std::string at;
                for (int e : g_best) at += fmt::format("{} ", e);
                note("{} | NO WAY THROUGH in {} tries, best t{} with {}", s.name, g_solveRuns, g_bestTick, at);
                g_state = 6;
                g_run = 0;
                play(l, s, g_best, 0);
                note("{}   it ended at x {:.1f} y {:.1f}", s.name, icon(l)->getPositionX(), icon(l)->getPositionY() - 90.f);
                return true;
            }
            g_windows.clear();
            g_edgeAt = 0;
            g_state = 7;
            return false;
        }
        if (g_state == 7) {
            size_t n = g_best.size() / 2;
            if (g_edgeAt < static_cast<int>(n)) {
                measure(l, s, static_cast<size_t>(g_edgeAt++));
                return false;
            }
            std::string at, wide;
            for (int e : g_best) at += fmt::format("{} ", e);
            for (auto const& [a, b] : g_windows) wide += fmt::format("{}..{} ({}t) ", a, b, b - a + 1);
            bool lives = play(l, s, g_best, 0).alive;
            note("{} | way found after {} tries: plan {}| windows {}| in the middle it {}", s.name, g_solveRuns, at, wide, lives ? "lives" : "DIES");
            for (auto& r : g_res) r = {};
            g_series = g_run = 0;
            g_state = 6;
            return false;
        }
        if (int m = static_cast<int>(s.get("map", -1)); m >= 0 && g_run == 0 && g_series == 0) {   // map=N: click N at other times (rows) and lengths (columns), the others as they are: what lives
            size_t i = static_cast<size_t>(m) * 2;
            int from = static_cast<int>(s.get("mfrom", 4)), to = static_cast<int>(s.get("mto", 44)), stop = static_cast<int>(s.get("mpast", 0));
            for (int by = -12; by <= 14; by += 1) {
                std::string line;
                for (int len = from; len <= to; len += std::max(1, static_cast<int>(s.get("mstep", 2)))) {
                    auto e = g_best;
                    e[i] += by;
                    e[i + 1] = e[i] + len;
                    auto r = play(l, s, e, 0);
                    line += r.alive ? 'S' : stop > 0 && icon(l)->getPositionX() >= stop ? 'o' : '.';
                }
                note("{} map t{} ({:+}) len {}..{}: {}", s.name, g_best[i] + by, by, from, to, line);
            }
        }
        if (g_run == 0) {
            synca::memory.clear();
            synca::waveRhythmForget();
            synca::nextForget();
        }
        if (g_run == 0) synca::pfix::forget();
        if (s.get("forget", 0) > 0.f && g_run > 0) {   // forget=1: every try is the first one (you always die there, so nothing about it is known)
            synca::memory.clear();
            synca::nextForget();
            synca::pfix::forget();
            synca::robotHold = {};
            if (s.get("forget", 0) > 1.f) synca::waveRhythmForget();   // (2: nor the rhythm of your wave clicks)
        }
        if (g_run == 0 && g_series == 2 && s.get("prac", 0) == 3.f) {   // in practice mode: a checkpoint, wrong clicks, a respawn, then on
            g_cpAt = static_cast<int>(s.get("cp", 150));
            l->togglePracticeMode(true);
            auto t = play(l, s, g_best, 3);
            synca::pfix::onComplete(l);
            note("{} | practice mode: checkpoint at t{}, {} wrong clicks after it, the rest lived {} | {} clicks kept of {} | {}", s.name, g_cpAt, 2, t.alive, synca::pfix::count(), g_best.size(), synca::pfix::statusText());
            l->togglePracticeMode(false);
            g_cpAt = -1;
        }
        if (g_run == 0 && g_series == 2 && (s.get("prac", 0) == 1.f || s.get("prac", 0) == 4.f)) {   // one good run is known, like after practice mode
            auto way = g_best;
            // prac=4: not the way the clicks aim at, but one of its own that is up to 2 ticks off everywhere
            for (int i = 0; s.get("prac", 0) == 4.f && i < 400; ++i) {
                way = g_best;
                for (size_t k = 0; k < way.size(); ++k) way[k] = std::max(k ? way[k - 1] + 1 : 0, way[k] + between(-2, 2));
                if (play(l, s, way, 0).alive) break;
            }
            int off = 0;
            for (size_t k = 0; k < way.size(); ++k) off += std::abs(way[k] - g_best[k]);
            note("{} | the way known is {} ticks off in {} clicks", s.name, off, way.size());
            play(l, s, way, 3);
            synca::pfix::onComplete(l);
            note("{} | {}", s.name, synca::pfix::statusText());
        }
        if (int teach = static_cast<int>(s.get("teach", 0)); g_run == 0 && g_series > 0 && teach > 0) {   // the right pattern a few times, each click up to 1 tick off
            std::string how;
            std::mt19937 dice(77);
            for (int n = 0; n < teach; ++n) {
                auto way = g_best;
                for (size_t k = 0; k < way.size(); ++k) way[k] = std::max(k ? way[k - 1] + 1 : 1, way[k] + static_cast<int>(dice() % 3) - 1);
                how += play(l, s, way, g_series).alive ? (char)83 : (char)120;
            }
            note("{} | taught {} | {} clicks locked of {}", s.name, how, synca::pfix::lockedCount(), g_best.size());
        }
        auto e = human(s, g_run);
        auto t = play(l, s, e, g_series);
        // the most any buffer could do: is there a set of delays with which these clicks live?
        if (int tries = static_cast<int>(s.get("oracle", 0)); tries > 0 && g_series == 0) {
            static std::string g_possible;
            if (g_run == 0) g_possible.clear();
            bool can = t.alive;
            std::mt19937 dice(static_cast<unsigned>(g_run * 977 + 5));
            for (int n = 0; n < tries && !can; ++n) {
                auto moved = e;
                int before = -10;
                for (size_t i = 0; i + 1 < moved.size(); i += 2) {
                    int d = dice() % 3 == 0 ? 0 : static_cast<int>(dice() % (dice() % 2 ? 12 : 34));
                    int hold = moved[i + 1] - moved[i];
                    moved[i] = std::max(moved[i] + d, before + 2);
                    moved[i + 1] = moved[i] + hold;
                    before = moved[i + 1];
                }
                can = play(l, s, moved, 0).alive;
            }
            g_possible += can ? 'S' : 'x';
            if (g_run + 1 == runs) note("{} | possible  {}/{} | {}", s.name, std::count(g_possible.begin(), g_possible.end(), 'S'), runs, g_possible);
        }
        auto& r = g_res[g_series];
        ++r.runs;
        r.alive += t.alive;
        r.row += t.alive ? (char)83 : (char)120;
        r.ms = std::max(r.ms, t.ms);
        // how far every press [1] and release [0] the game got is from the middle of its window (g_best), and how far the ones you made were
        for (size_t i = 2; i < g_best.size(); ++i) {
            int best = 99;
            for (auto const& [when, down] : g_out) if (down == (i % 2 == 0) && std::abs(when - g_best[i]) < std::abs(best)) best = when - g_best[i];
            if (std::abs(best) <= 12) { ++r.off[i % 2 == 0][best]; ++r.each[static_cast<int>(i)][best]; }
            if (i < e.size() && (t.alive || e[i] < t.diedAt)) ++r.made[e[i] - g_best[i]];
        }
        size_t k = 0;
        std::string shifts;
        for (auto const& [when, down] : g_out) {
            if (!down || k * 2 >= e.size()) continue;
            int d = when - e[k * 2];
            r.delay += d;
            r.worst = std::max(r.worst, d);
            ++r.presses;
            shifts += fmt::format("{}(+{}) ", e[k * 2], d);
            ++k;
        }
        if (g_series >= 0 && s.get("all", 0) > 0.f) note("ALL {} series {} run {}: {}{}", s.name, g_series, g_run, shifts, t.alive ? "lived" : "died");   // all=1: every try
        if (!t.alive) {
            ++r.died[static_cast<int>(icon(l)->getPositionX()) / 15 * 15];
            if (g_series == 2 && g_run == static_cast<int>(s.get("log", -1))) {   // log=N: everything the terminal said in try N
                size_t n = synca::exportLines.size(), i = n > 60 ? n - 60 : 0;
                for (size_t k = i; k < n; ++k) if (synca::exportLines[k].find("run 0 ends") != std::string::npos) i = k;
                for (; i < n; ++i) note("{} log | {}", s.name, synca::exportLines[i].substr(0, 400));
            }
            if (g_series > 0 && r.why.size() < static_cast<size_t>(s.get("why", 3)) && g_run >= static_cast<int>(s.get("from", 0)))
                r.why.push_back(fmt::format("run {}: clicks {}died t{} x {:.0f} y {:.0f}\n        {}", g_run, shifts, t.diedAt, icon(l)->getPositionX(), icon(l)->getPositionY() - 90.f, t.why));
        }
        if (++g_run < runs) return false;
        g_run = 0;
        if (++g_series == 1 && s.get("skip1", 0) > 0.f) ++g_series;   // (skip1: without the old code)
        if (g_series < 3) return false;
        if (synca::profChecks > 0) note("{} | GHOST per tick: move {:.1f} us, collision {:.1f} us (our filter {:.1f}, the game {:.1f}), {:.0f} objects, {} checks", s.name, synca::profAdvanceUs / synca::profChecks, synca::profCollideUs / synca::profChecks, synca::profFilterUs / synca::profChecks, synca::profOrigUs / synca::profChecks, static_cast<double>(synca::profObjects) / synca::profChecks, synca::profChecks);
        static char const* names[] = { "no buffer", "v1.0.7", "NEW" };
        static char const* prac[] = { "no buffer", "no way", "PRACTICE" };
        for (int i = 0; i < 3; ++i) {
            auto const& a = g_res[i];
            std::string where;
            for (auto const& [x, n] : a.died) where += fmt::format("{}:{} ", x, n);
            note("{} | {:9} lives {}/{} | held {:.1f}t mean, {}t most | slowest click {:.1f} ms, {:.0f} us a ghost tick | died at x {}| {}", s.name, s.get("prac", 0) > 0.f ? prac[i] : names[i], a.alive, a.runs,
                a.presses ? static_cast<double>(a.delay) / a.presses : 0.0, a.worst, a.ms, a.ghost ? a.us / static_cast<double>(a.ghost) : 0.0, where, a.row);
        }
        for (int i = 0; i < 3; ++i) {
            auto line = [](std::map<int, int> const& m) {
                std::string text;
                int n = 0, sum = 0;
                for (auto const& [d, c] : m) { text += fmt::format("{:+}:{} ", d, c); n += c; sum += std::abs(d) * c; }
                return fmt::format("{:.2f}t off ({})", static_cast<double>(sum) / std::max(1, n), text);
            };
            int same = 0, all = 0;   // (how many of the clicks go out in the tick their place gets most of the time)
            for (auto const& [k, m] : g_res[i].each) {
                int top = 0;
                for (auto const& [d, c] : m) { top = std::max(top, c); all += c; }
                same += top;
            }
            note("{} | MIDDLE {:9} same tick {:.0f}% | you {} | press {} | release {}", s.name, names[i], 100.0 * same / std::max(1, all), line(g_res[i].made), line(g_res[i].off[1]), line(g_res[i].off[0]));
        }
        note("{} | at the end {} clicks locked, {} places", s.name, synca::pfix::lockedCount(), synca::pfix::learnedCount());
        for (auto const& [n, m] : g_miss) note("{} | MOVERS {}: {:.0f} checks, {:.2f} units off on average, {:.1f} at worst", s.name, n, m.n, m.sum / std::max(1.0, m.n), m.worst);
        g_miss.clear();
        int cut = 0;
        for (auto const& line : synca::exportLines) if (line.find("GATE: delivered") != std::string::npos) ++cut;
        note("{} | GATE let go {} clicks so far", s.name, cut);
        note("{} | TAPE {} runs checked, {} differ, {} ticks not played again | {}", s.name, synca::tape::checks, synca::tape::wrong, synca::tape::savedTicks, synca::tape::firstWrong);
        auto& air = synca::air::stats;
        note("{} | AIR {} looks, {:.1f} us each, {:.0f} steps each, {} maps, {:.0f} us to read one | {} ticks watched, switched off {} times", s.name, air.looks, air.ms * 1000.0 / std::max(1LL, air.looks),
            static_cast<double>(air.steps) / std::max(1LL, air.looks), air.maps, air.build * 1000.0 / std::max(1LL, air.maps), air.watched, air.off);
        air = {};
        synca::tape::checks = synca::tape::wrong = synca::tape::savedTicks = 0;
        synca::tape::firstWrong.clear();
        for (int i = 1; i < 3; ++i) for (auto const& w : g_res[i].why) note("{}   {} {}", s.name, names[i], w);
        return true;
    }

#include "ship.inc"
#include "spam.inc"
#include "replay.inc"
#include "late.inc"
    std::string shipLevel(Scene const& s) {   // (ship=1 shape=6 raw=FILE: a real level, flown from a start position of ours)
        auto text = rawLevel(s);
        return text + shipObjects(s);
    }

    void report(Scene const& s) {
        int early = static_cast<int>(s.get("early", 44));
        int lo = g_first - early, tries = 0, saved = 0, lastFrame = 0;
        double worst = 0.0, sum = 0.0, worstTick = 0.0;
        std::string row, where;
        int runs = 0, ghost = 0;
        std::map<int, int> to;
        for (auto const& [k, t] : g_tries) {
            row += t.alive ? 'S' : 'x';
            if (k == g_first - 1) row += '|';
            if (k == g_last) row += '|';
            if (k >= lo && k <= g_last) {
                ++tries;
                saved += t.alive;
                ++to[t.sent - g_last];
                if (t.sent == g_last && t.alive) ++lastFrame;
            }
            worst = std::max(worst, t.ms);
            runs += t.runs;
            ghost += t.ticks;
            worstTick = std::max(worstTick, t.worstTick);
            sum += t.ms;
        }
        for (auto const& [d, n] : to) where += fmt::format("{}:{} ", d, n);
        note("{} | window {} ticks ({}..{} from the edge tick {}) | early clicks saved {}/{} | click {:.2f} ms mean {:.2f} worst, tick {:.2f} worst | {} runs {} ghost ticks a click | {}", s.name,
            g_good.size(), g_first - g_edgeTick, g_last - g_edgeTick, g_edgeTick, saved, tries, sum / std::max<size_t>(1, g_tries.size()), worst, worstTick, runs / static_cast<int>(g_tries.size()), ghost / static_cast<int>(g_tries.size()), row);
        note("{}   put at (ticks from the last good one): {}", s.name, where);
        if (s.get("wave", 0) > 0.f) {
            int moved = 0, lost = 0;
            for (auto const& [k, t] : g_tries) {
                moved += t.moved;
                if (k >= g_first && k <= g_last && !t.alive) ++lost;
            }
            note("{}   on-time edges moved: {} in {} attempts | right clicks lost: {}", s.name, moved, g_tries.size(), lost);
        }
        std::string old;
        int shown = 0;
        for (auto const& [k, t] : g_tries) {
            if (t.alive || k > g_last || shown >= 5) continue;
            std::string why = t.why.substr(0, 210);
            if (why.substr(0, 14) == old) continue;
            old = why.substr(0, 14);
            ++shown;
            note("{}   died: click {} ticks early, sent at {}: {}", s.name, g_last - k, t.sent - g_last, why);
        }
    }

    // does anything get released too often? (the reference counts of everything in the level, before and after)
    std::map<cocos2d::CCObject*, unsigned> g_refs;
    std::vector<std::pair<std::string, cocos2d::CCObject*>> named(PlayLayer* l) {
        std::vector<std::pair<std::string, cocos2d::CCObject*>> out;
        out.push_back({ "level", l->m_level });
        out.push_back({ "layer", l });
        out.push_back({ "scene", l->getParent() });
        out.push_back({ "p1", l->m_player1 });
        out.push_back({ "p2", l->m_player2 });
        out.push_back({ "ghost1", synca::buf.ghost1 });
        out.push_back({ "ghost2", synca::buf.ghost2 });
        out.push_back({ "ghostLayer", synca::buf.ghostLayer });
        for (auto* p : { l->m_player1, l->m_player2 }) {
            if (!p) continue;
            for (auto* c : CCArrayExt<CCNode*>(p->getChildren())) out.push_back({ fmt::format("icon child {}", typeid(*c).name()), c });
        }
        return out;
    }
    void refsStart(PlayLayer* l) {
        g_refs.clear();
        for (auto const& [n, o] : named(l)) if (o) g_refs[o] = o->retainCount();
        if (l->m_objects) for (auto* o : CCArrayExt<GameObject*>(l->m_objects)) g_refs[o] = o->retainCount();
    }
    void refsCheck(PlayLayer* l, char const* when) {
        int less = 0, more = 0;
        auto look = [&](std::string const& n, cocos2d::CCObject* o) {
            auto it = o ? g_refs.find(o) : g_refs.end();
            if (it == g_refs.end() || it->second == o->retainCount()) return;
            (o->retainCount() < it->second ? less : more)++;
            if (less + more <= 6) note("REFS {} | {}: {} -> {}", when, n, it->second, o->retainCount());
        };
        for (auto const& [n, o] : named(l)) look(n, o);
        if (l->m_objects) for (auto* o : CCArrayExt<GameObject*>(l->m_objects)) look(fmt::format("object {}", o->m_objectID), o);
        note("REFS {} | {} things, {} lower, {} higher", when, g_refs.size(), less, more);
    }

    void (*g_before)() = nullptr;
    void (*g_sweep)() = nullptr;   // (heapcheck.inc)
    void step() {
        if (g_state == 1) {
            if (auto* open = GameManager::get()->m_playLayer) {   // (leave the last one the normal way first)
                if (g_hold) {
                    g_hold = false;
                    g_waited = 0;
                    if (g_before) g_before();
                refsCheck(open, "after the runs");
                    synca::dropGhosts();
                    refsCheck(open, "after the ghosts");
                    open->onQuit();
                }
                return;
            }
            if (g_waited == 60 && g_sweep) g_sweep();
            if (++g_waited < 90 || dynamic_cast<CCTransitionScene*>(CCDirector::get()->getRunningScene())) return;   // (never into a fade)
            if (g_at >= g_list.size()) {
                g_state = 0;
                g_hold = false;
                g_list.clear();
                note("done");
                return;
            }
            auto const& s = g_list[g_at];
            auto* level = GJGameLevel::create();
            if (s.get("keep", 0) > 0.f) level->retain();   // (is it the level itself that is freed too often?)
            level->m_levelName = "lab";
            level->m_levelType = GJLevelType::Editor;
            if (!s.file.empty()) g_d = readScene(s.file);
            level->m_levelString = cocos2d::ZipUtils::compressString(!s.raw.empty() && s.get("ship", 0) > 0.f ? shipLevel(s) : !s.raw.empty() ? rawLevel(s) : s.file.empty() ? build(s) : drawnLevel(g_d, static_cast<int>(s.get("dense", 0))), false, 0, 11);
            if (!s.kept.empty()) {
                std::string text;
                readKept(s.kept, text);
                if (!text.empty()) level->m_levelString = text;
            }
            level->m_audioTrack = 0;
            g_hold = false;   // (the level starts by itself first)
            {
                auto* sc = CCDirector::get()->getRunningScene();
                auto* first = sc && sc->getChildrenCount() ? static_cast<CCNode*>(sc->getChildren()->objectAtIndex(0)) : nullptr;
                note("swap: from {} / {}, play layer {}, refs {}", sc ? typeid(*sc).name() : "-", first ? typeid(*first).name() : "-", GameManager::get()->m_playLayer != nullptr, sc ? sc->retainCount() : 0u);
            }
            CCDirector::get()->setAnimationInterval(1.0 / 480.0);
            CCDirector::get()->replaceScene(PlayLayer::scene(level, false));
            g_state = 2;
            g_waited = 0;
            return;
        }
        auto* l = GameManager::get()->m_playLayer;
        if (g_state == 2) {
            if (!l || ++g_waited < 5 || (icon(l)->getPositionX() < (!g_list[g_at].kept.empty() ? g_kept.start : g_list[g_at].get("ship", 0) > 0.f ? 60.f : g_list[g_at].file.empty() || g_d.y < 0.f ? 0.f : g_d.x) + 5.f && g_waited < 1500)) return;
            g_hold = true;
            refsStart(l);
            auto const& s = g_list[g_at];
            g_good.clear();
            g_tries.clear();
            g_first = g_last = -1;
            g_edgeTick = g_landTick = -1;
            if (float q = s.get("quick", 0); q > 0.f) {   // only in, one attempt (2 = with the buffer), and out again
                for (int n = static_cast<int>(s.get("n", 1)); q > 1.f && n > 0; --n) attemptWave(l, s, g_edges[1] - (s.get("live", 0) > 0.f ? 0 : 8), q > 2.f);
                ++g_at;
                g_state = 1;
                g_waited = 0;
                return;
            }
            if (!s.file.empty()) {
                if (!g_d.ok) note("{} | the scene file {} could not be read", s.name, s.file);
                note("{} | scene {} objects {}", s.name, s.file, l->m_objects ? l->m_objects->count() : 0u);
                if (s.get("dense", 0) > 0.f || s.get("speedtest", 0) > 0.f) note("{} | {}", s.name, synca::ghostSpeedTest());
                g_solveRuns = 0;
                g_rng.seed(static_cast<unsigned>(s.get("seed", 7)));
                g_state = 5;
                return;
            }
            if (!s.kept.empty()) {
                g_state = 10;
                return;
            }
            if (!s.raw.empty() && s.get("ship", 0) <= 0.f) {
                g_series = g_run = 0;
                g_state = 9;
                return;
            }
            if (s.get("rescue", 0) > 0.f) {
                lateBench(l, s);
                ++g_at;
                g_state = 1;
                g_waited = 0;
                return;
            }
            if (s.get("ship", 0) > 0.f) {
                g_series = g_run = 0;
                g_state = 8;
                return;
            }
            if (s.get("wave", 0) > 0.f) {
                g_edgeTick = g_edges[static_cast<size_t>(s.get("test", 1))];
                g_landTick = 0;
                g_from = std::max(WAVE_START + 2, g_edgeTick - static_cast<int>(s.get("early", 30)));
                if (s.get("test", 1) > 1.f) g_from = std::max(g_from, g_edges[static_cast<size_t>(s.get("test", 1)) - 1] + 2);
                g_to = g_edgeTick + 12;
                g_k = g_from;
                g_state = 3;
                return;
            }
            auto idle = attempt(l, s, -1, false, &g_edgeTick, &g_landTick);
            if (g_pre < 0.f) {
                g_edgeTick = static_cast<int>(g_edge / stepOf(static_cast<int>(s.get("speed", 0))));
                g_landTick = 10;
            }
            note("{} | objects {} | landed on the platform at t{}, walks off at t{}, without a press {}", s.name, l->m_objects ? l->m_objects->count() : 0u, g_landTick,
                g_edgeTick, idle.alive ? "it lives" : "it dies");
            if (g_edgeTick < 0) {
                ++g_at;
                g_state = 1;
                return;
            }
            g_from = std::max(g_landTick + 2, g_edgeTick - 90);
            g_to = g_edgeTick + 6;
            g_k = g_from;
            g_state = 3;
            return;
        }
        auto const& s = g_list[g_at];
        auto start = std::chrono::steady_clock::now();
        while (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < 0.15) {
            if (g_state >= 5) {
                if (g_state == 10 ? !replayStep(l, s) : g_state == 9 ? !spamStep(l, s) : g_state == 8 ? !shipStep(l, s) : !drawnStep(l, s)) continue;
                ++g_at;
                g_state = 1;
                return;
            }
            if (g_state == 3) {
                auto t = s.get("wave", 0) > 0.f ? attemptWave(l, s, g_k, false) : attempt(l, s, g_k, false);
                if (t.alive) g_good.insert(g_k);
                if (g_k == g_edgeTick) g_diedOnTime = t.diedAt;
                if (++g_k > g_to) {
                    if (g_good.empty()) {
                        note("{} | no press tick lives: not a jump (on time it died at t{})", s.name, g_diedOnTime);
                        ++g_at;
                        g_state = 1;
                        return;
                    }
                    g_last = *g_good.rbegin();
                    g_first = g_last;
                    while (g_good.contains(g_first - 1)) --g_first;
                    if (static_cast<int>(g_good.size()) != g_last - g_first + 1) note("{} | {} good ticks in more than one piece, the last piece counts", s.name, g_good.size());
                    std::erase_if(g_good, [](int k) { return k < g_first; });
                    g_k = std::max(g_from, g_first - static_cast<int>(s.get("early", 44)));
                    g_state = 4;
                }
            }
            else {
                g_tries[g_k] = s.get("wave", 0) > 0.f ? attemptWave(l, s, g_k, true) : attempt(l, s, g_k, true);
                if (++g_k > g_last + 1) {
                    report(s);
                    ++g_at;
                    g_state = 1;
                    return;
                }
            }
        }
    }

    void add(std::istringstream& line) {
        Scene s;
        line >> s.name;
        for (std::string part; line >> part;) {
            auto eq = part.find('=');
            if (eq != std::string::npos && part.substr(0, eq) == "scene") s.file = part.substr(eq + 1);
            else if (eq != std::string::npos && part.substr(0, eq) == "raw") s.raw = part.substr(eq + 1);
            else if (eq != std::string::npos && part.substr(0, eq) == "replay") s.kept = part.substr(eq + 1);
            else if (eq != std::string::npos) s.v[part.substr(0, eq)] = std::stof(part.substr(eq + 1));
        }
        g_list.push_back(s);
    }
}

class $modify(LabLayer, GJBaseGameLayer) {
    static void onModify(auto& self) { (void)self.setHookPriority("GJBaseGameLayer::update", -2000000); }
    void update(float dt) {
        if (lab::g_hold && !lab::g_driving) return;
        GJBaseGameLayer::update(dt);
    }
    void handleButton(bool down, int button, bool isPlayer1) {   // (what the game gets, drawn scenes)
        if (lab::g_record && !synca::buf.simulating && button == 1) lab::g_out.push_back({ lab::g_ticks, down });
        handleOne(down, button, isPlayer1);
    }
    void handleOne(bool down, int button, bool isPlayer1) {   // (behind Sora's own hook: what really reaches the game)
        if (lab::g_hold && !synca::buf.simulating && button == 1 && lab::g_sent < 0 && (lab::g_waveRun ? lab::g_watch && down != lab::g_wantUp : down)) lab::g_sent = lab::g_ticks;
        static int lost = 0;
        if (lab::g_lose > 0 && !synca::buf.simulating && button == 1 && !down && lost++ % 10 < lab::g_lose % 100) return;   // (the game never gets it)
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(LabDeath, PlayLayer) {   // (the probe: nobody dies, but what would have killed is written down)
    static void onModify(auto& self) { (void)self.setHookPriority("PlayLayer::destroyPlayer", -2000000); }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (lab::g_hold && !synca::buf.simulating && object != m_anticheatSpike && player == m_player1) lab::g_kills.push_back({ lab::g_ticks, object ? object->m_objectID : 0, object });
        if (lab::g_noclip && !synca::buf.simulating && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
    }
};

class $modify(LabMenuGame, MenuGameLayer) {
    void update(float dt) {
        static int said = 0;
        if (lab::g_state >= 2 && said++ < 3) lab::note("MENU GAME STILL RUNS: parent {} running {} refs {}", getParent() != nullptr, isRunning(), retainCount());
        MenuGameLayer::update(dt);
    }
};

class $modify(LabCost, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, gd::vector<GameObject*>* objects, int count, float dt) {
        GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
        if (lab::g_slow <= 0 || !synca::buf.simulating) return;
        auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(lab::g_slow);
        while (std::chrono::steady_clock::now() < until) {}
    }
};

class $modify(LabPlayer, PlayerObject) {
    void update(float dt) {
        auto* layer = GameManager::get()->m_playLayer;
        if (lab::g_frac > 0.f && !synca::buf.simulating && layer && this == layer->m_player1) {   // (a click inside the step, the way CBF splits it)
            float f = lab::g_frac;
            lab::g_frac = 0.f;
            bool ground = m_isOnGround;
            PlayerObject::update(dt * f);
            if ((m_yVelocity < 0) != m_isUpsideDown) m_isOnGround = ground;
            layer->handleButton(lab::g_fracDown, 1, true);
            PlayerObject::update(dt * (1.f - f));
            return;
        }
        PlayerObject::update(dt);
    }
};

// THE MISS SWEEP: presses at one known step per attempt in a real level (sweep from to step hold), so the right "off by" is known
#include "macro.hpp"
namespace sweep {
    int g_from = 0, g_to = -1, g_step = 1, g_hold = 12, g_now = 0;
    int g_waited = 0, g_goal = 0;
    bool g_over = false, g_did = false;
    std::chrono::steady_clock::time_point g_died;   // (a press after the death: in real time)
    int g_diedAt = 0;
}
class $modify(SweepLayer, GJBaseGameLayer) {
    void processCommands(float dt, bool half, bool last) {
        auto* play = typeinfo_cast<PlayLayer*>(this);
        if (play && !synca::buf.simulating && sweep::g_now <= sweep::g_to && !sweep::g_over) {
            int f = synca::macro::frameNow(this);
            if (!sweep::g_did && f == sweep::g_now) { sweep::g_did = true; play->handleButton(true, 1, true); }
            if (sweep::g_did && f == sweep::g_now + sweep::g_hold) play->handleButton(false, 1, true);
            if (f >= sweep::g_goal) { sweep::g_over = true; sweep::g_waited = 100; log::info("SWEEP press {} LIVES", sweep::g_now); }
        }
        GJBaseGameLayer::processCommands(dt, half, last);
    }
};
class $modify(SweepDeath, PlayLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool was = m_player1 && m_player1->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (synca::buf.simulating || sweep::g_now > sweep::g_to || sweep::g_over || was || !m_player1->m_isDead) return;
        sweep::g_over = true;
        sweep::g_waited = 0;
        sweep::g_died = std::chrono::steady_clock::now();
        sweep::g_diedAt = synca::macro::frameNow(this);
        log::info("SWEEP press {} dies at step {} x {:.0f}", sweep::g_now, synca::macro::frameNow(this), m_player1->getPositionX());
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        static size_t told = 0;
        while (told < synca::exportLines.size() && synca::exportLines.size() < 2000) {
            auto const& line = synca::exportLines[told++];
            if (line.find("MISS METER") != std::string::npos) log::info("{}", line);
        }
        if (sweep::g_over && !sweep::g_did && std::chrono::duration<double>(std::chrono::steady_clock::now() - sweep::g_died).count() * 480.0 >= sweep::g_now - sweep::g_diedAt) {
            sweep::g_did = true;
            this->handleButton(true, 1, true);
        }
        if (!sweep::g_over || sweep::g_now > sweep::g_to || ++sweep::g_waited < 45) return;
        sweep::g_over = sweep::g_did = false;
        sweep::g_now += sweep::g_step;
        this->handleButton(false, 1, true);
        this->resetLevel();
    }
};