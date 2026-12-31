// THE MACRO BENCH: records made-up key presses (through the game's own click queue, at any moment and any frame length), plays the recording
// back at other frame lengths and compares every physics step: position, speed, the button, and every touch of something deadly.
//   macro name level=1 (a main level) | raw=NAME (a level text) | secs=20 | seed=1 | fix=0/1 (the position fix) | prac=1 (checkpoints and
//   respawns while recording) | cbs=1 (the game's own Click Between Steps) | fps0 / fps1 (frames a second, recording / playback) | clean=1 (the
//   player's keys go on during the playback, they must not count)
#include "macro.hpp"
namespace maclab {
    struct Row { float x, y, x2, y2, rot; double vy, vy2; bool held; };
    std::map<int, Row> g_rows[2];
    std::set<std::pair<int, int>> g_hits[2];   // step, object
    std::map<std::pair<int, int>, std::array<float, 5>> g_at[2];   // where that object stood, and the icon
    std::vector<std::array<int, 2>> g_back;   // respawns: step died at, step gone back to
    int g_side = -1;
    std::deque<lab::Scene> g_list;
    int g_state = 0, g_waited = 0;
    bool g_on = false;
    std::mt19937 g_rng(1);

    void key(bool down) { CCKeyboardDispatcher::get()->dispatchKeyboardMSG(KEY_Space, down, false, 0.0); }

    float frame(float fps) {
        std::uniform_real_distribution<float> r(0.7f, 1.4f);
        float dt = r(g_rng) / fps;
        return g_rng() % 400 == 0 ? dt + 0.03f : dt;   // (now and then a hitch)
    }

    bool g_tell = false;
    int g_trace = 0;   // (this many more steps are written down)
    void trace(PlayLayer* l, char const* what) {
        auto* q = l->m_player1;
        lab::note("  trace {}: counter {} x {:.3f} y {:.3f} m {:.3f} {:.3f} last {:.3f} {:.3f} vy {:.3f} ground {} time {:.5f} held {} instep {}", what, l->m_gameState.m_currentProgress, q->getPositionX(), q->getPositionY(), q->m_position.x, q->m_position.y, q->m_lastPosition.x, q->m_lastPosition.y, q->m_yVelocity, q->m_isOnGround, l->m_gameState.m_levelTime, synca::gameHolds(q), synca::macro::insideStep());
    }
    void run(PlayLayer* l, lab::Scene const& s, bool play) {
        auto start = std::chrono::steady_clock::now();
        g_side = play ? 1 : 0;
        g_tell = s.get("log", 0) > 0.f;
        g_rows[g_side].clear();
        g_hits[g_side].clear();
        g_at[g_side].clear();
        if (!play) g_back.clear();
        bool prac = s.get("prac", 0) > 0.f && !play;
        if (l->m_isPracticeMode != prac) l->togglePracticeMode(prac);
        key(false);
        l->removeAllCheckpoints();
        l->resetLevel();
        l->m_resumeTimer = 0;
        l->m_clickBetweenSteps = s.get("cbs", 0) > 0.f;
        Mod::get()->setSavedValue<bool>("mc-fix-position", s.get("fix", 0) > 0.f);
        if (play) synca::mc::togglePlay();
        else if (s.get("rec", 1) > 0.f) synca::mc::toggleRecord();
        double t = 0, secs = s.get("secs", 20), next = 0.3, mark = 1.0, die = 2.2;
        bool down = false;
        int respawns = 0;
        std::exponential_distribution<double> gap(s.get("rate", 6.f));
        while (t < secs * (prac ? 2.0 : 1.0) && l->m_player1->getPositionX() < l->m_levelLength - 200.f) {
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > 25.0) { lab::note("{} | too slow", s.name); break; }
            float dt = frame(s.get(play ? "fps1" : "fps0", play ? 170.f : 480.f));
            if ((!play || s.get("clean", 0) > 0.f) && t >= next) {
                down = !down;
                key(down);
                next = t + 0.012 + gap(g_rng);
            }
            if (prac && t >= mark) { if (s.get("log", 0) > 0.f && respawns < 40) { g_trace = 2; trace(l, "before the checkpoint"); } l->markCheckpoint(); if (g_trace) trace(l, "after the checkpoint"); mark = t + 1.0 + (g_rng() % 100) / 100.0; }
            if (prac && t >= die) { int from = l->m_gameState.m_currentProgress; if (g_tell) { g_trace = 3; trace(l, "BEFORE the respawn"); } l->resetLevel(); if (s.get("log", 0) > 0.f && respawns < 40) { g_trace = 3; trace(l, "after the respawn"); } l->m_resumeTimer = 0; ++respawns; g_back.push_back({ from, static_cast<int>(l->m_gameState.m_currentProgress) }); die = t + 1.5 + (g_rng() % 200) / 100.0; }
            lab::Director::setDelta(CCDirector::get(), dt);
            lab::g_driving = true;
            l->update(dt);
            lab::g_driving = false;
            t += dt;
            if (play && synca::mc::state() == synca::mc::State::Idle) break;
        }
        key(false);
        if (s.get("hits", 0) > 0.f) {
            std::string row;
            int from = 0, n = 0;
            for (auto const& h : g_hits[g_side]) { if (h.first / 400 != from) { row += fmt::format("{}:{} ", from * 400, n); from = h.first / 400; n = 0; } ++n; }
            lab::note("{} | HITS {} {} | {}", s.name, play ? "playback" : "practice", g_hits[g_side].size(), row);
        }
        if (s.get("log", 0) > 0.f) for (auto const& e : synca::exportLines) if (e.find("MACRO") != std::string::npos) lab::note("{} |   {}", s.name, e.substr(0, 420));
        if (!play) {
            if (synca::mc::state() == synca::mc::State::Recording) synca::mc::toggleRecord();
            auto c = synca::mc::count(synca::mc::macro().events);
            lab::note("{} | recorded {} presses, {} steps, unit {}, {} respawns, to x {:.0f} | {}", s.name, c.presses, synca::mc::macro().path.size(), synca::mc::stepUnit(synca::mc::macro()), respawns, l->m_player1->getPositionX(), synca::mc::messageLine());
            return;
        }
        if (synca::mc::state() == synca::mc::State::Playing) synca::mc::togglePlay();
        lab::note("{} | {}", s.name, synca::mc::messageLine());
    }

    void compare(lab::Scene const& s);
    // real=1: the way a macro is really made: random clicks, real deaths, respawns at checkpoints until the time is up; then it is played with
    // real deaths too and has to come as far as the recording
    void real(PlayLayer* l, lab::Scene const& s) {
        auto start = std::chrono::steady_clock::now();
        auto spent = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
        lab::g_noclip = false;
        if (!l->m_isPracticeMode) l->togglePracticeMode(true);
        key(false);
        l->removeAllCheckpoints();
        l->resetLevel();
        l->m_resumeTimer = 0;
        Mod::get()->setSavedValue<bool>("mc-fix-position", s.get("fix", 0) > 0.f);
        synca::mc::toggleRecord();
        auto go = [&](float dt) {
            lab::Director::setDelta(CCDirector::get(), dt);
            lab::g_driving = true;
            l->update(dt);
            lab::g_driving = false;
        };
        double t = 0, since = 0, next = 0;
        int deaths = 0, row = 0;
        bool down = false;
        double rate = 5;
        while (spent() < s.get("secs", 20) && l->m_player1->getPositionX() < l->m_levelLength - 200.f) {
            float dt = frame(s.get("fps0", 480.f));
            if (l->m_player1->m_isDead) {
                ++deaths;
                if (++row > 6) { l->removeCheckpoint(false); row = 0; }   // (a checkpoint nobody can live from)
                l->resetLevel();
                l->m_resumeTimer = 0;
                since = 0;
                rate = 2 + g_rng() % 12;
                continue;
            }
            if (t >= next) {
                std::exponential_distribution<double> gap(rate);
                down = !down;
                key(down);
                next = t + 0.012 + gap(g_rng);
            }
            go(dt);
            t += dt;
            since += dt;
            if (since > 0.55 && !l->m_player1->m_isDead) { l->markCheckpoint(); since = 0; row = 0; }
        }
        // the last piece of the recording has to be one that lives: back to the last checkpoint, and stop there
        key(false);
        l->resetLevel();
        l->m_resumeTimer = 0;
        go(1.f / 240.f);
        synca::mc::toggleRecord();
        float end = l->m_player1->getPositionX();
        int last = synca::mc::lastFrame(synca::mc::macro());
        l->togglePracticeMode(false);
        l->removeAllCheckpoints();
        l->resetLevel();
        l->m_resumeTimer = 0;
        g_side = 1;
        g_rows[1].clear();
        synca::mc::togglePlay();
        while (synca::mc::state() == synca::mc::State::Playing && !l->m_player1->m_isDead && static_cast<int>(l->m_gameState.m_currentProgress) < last && spent() < s.get("secs", 20) * 2 + 10) go(frame(s.get("fps1", 170.f)));
        bool dead = l->m_player1->m_isDead;
        int at = static_cast<int>(l->m_gameState.m_currentProgress);
        if (synca::mc::state() == synca::mc::State::Playing) synca::mc::togglePlay();
        lab::note("{} | REAL recorded to x {:.0f} ({} steps) with {} deaths, {} inputs | playback {} at x {:.0f}, step {}", s.name, end, last / 2, deaths, synca::mc::macro().events.size(), dead ? "DIED" : "lived", l->m_player1->getPositionX(), at);
        compare(s);
        lab::g_noclip = true;
    }
    // keep=1: the macro that is loaded now (made in the editor, never played) in a fresh level, with real deaths, against its own path
    void kept(PlayLayer* l, lab::Scene const& s) {
        auto start = std::chrono::steady_clock::now();
        lab::g_noclip = false;
        if (l->m_isPaused) l->resume();
        l->resetLevel();
        l->m_resumeTimer = 0;
        Mod::get()->setSavedValue<bool>("mc-fix-position", s.get("fix", 0) > 0.f);
        if (s.get("nopath", 0) > 0.f) {   // (as an old macro file)
            auto old = synca::mc::macro();
            old.path.clear();
            synca::mc::replaceMacro(old);
        }
        g_side = 1;
        g_rows[1].clear();
        auto const& m = synca::mc::macro();
        int last = m.path.empty() ? synca::mc::lastFrame(m) : m.path.back().frame;
        synca::mc::togglePlay();
        while (synca::mc::state() == synca::mc::State::Playing && !l->m_player1->m_isDead && static_cast<int>(l->m_gameState.m_currentProgress) < last && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() < 30.0) {
            lab::Director::setDelta(CCDirector::get(), frame(s.get("fps1", 170.f)));
            lab::g_driving = true;
            l->update(CCDirector::get()->getDeltaTime());
            lab::g_driving = false;
        }
        lab::note("{} | KEPT {} | {} inputs, unit {}, path of {} steps to step {} | playback {} at x {:.0f}, step {} | {}", s.name, m.name, m.events.size(), synca::mc::stepUnit(m), m.path.size(), last, l->m_player1->m_isDead ? "DIED" : "lived", l->m_player1->getPositionX(), static_cast<int>(l->m_gameState.m_currentProgress), synca::mc::messageLine());
        if (synca::mc::state() == synca::mc::State::Playing) synca::mc::togglePlay();
        compare(s);
        lab::g_noclip = true;
    }
    // mac record | play | resume | state: the macro buttons in the running game, frame by frame as you play
    void press(std::string const& what) {
        auto* l = GameManager::get()->m_playLayer;
        if (!l) return;
        if (what == "record") synca::mc::toggleRecord();
        else if (what == "play") synca::mc::togglePlay();
        else if (what == "resume") l->resume();
        auto const& m = synca::mc::macro();
        lab::note("MAC {}: state {}, step {}, x {:.0f}, dead {} | macro {}: from {}, {} inputs, path from {} ({} points) | {}", what, static_cast<int>(synca::mc::state()), static_cast<int>(l->m_gameState.m_currentProgress), l->m_player1->getPositionX(), l->m_player1->m_isDead, m.name, m.startFrame, m.events.size(), m.path.empty() ? -1 : m.path.front().frame, m.path.size(), synca::mc::messageLine());
    }
    void openLevel(lab::Scene const& s) {
        GJGameLevel* level = nullptr;
        if (!s.raw.empty()) {
            level = GJGameLevel::create();
            level->m_levelName = "lab " + s.raw;
            level->m_levelType = GJLevelType::Editor;
            level->m_levelString = cocos2d::ZipUtils::compressString(lab::rawLevel(s), false, 0, 11);
        }
        else level = GameLevelManager::get()->getMainLevel(static_cast<int>(s.get("level", 1)), false);
        CCDirector::get()->replaceScene(PlayLayer::scene(level, false));
    }
    void compare(lab::Scene const& s) {
        if (s.get("log", 0) > 0.f) {
            auto const& path = synca::mc::macro().path;
            int shown = 0;
            for (int a : synca::mc::macro().anchors) {
                if (++shown > 3) break;
                std::string row;
                for (auto const& q : path) if (std::abs(q.frame - a) <= 6) row += fmt::format("[{} x {:.3f} y {:.3f} vy {:.3f}{}] ", q.frame, q.x, q.y, q.vy, q.held ? " H" : "");
                lab::note("{} |   anchor {}: {}", s.name, a, row);
            }
        }
        std::map<int, Row> want;
        for (auto const& p : synca::mc::macro().path) want[p.frame] = { p.x, p.y, p.second ? p.x2 : 0.f, p.second ? p.y2 : 0.f, p.rot, p.vy, p.vy2, p.held };
        long both = 0, off = 0, heldOff = 0;
        int first = -1, firstHeld = -1;
        float worst = 0.f;
        std::string at;
        for (auto const& [f, a] : want) {
            auto it = g_rows[1].find(f);
            if (it == g_rows[1].end()) continue;
            auto const& b = it->second;
            ++both;
            float d = std::max(std::hypot(a.x - b.x, a.y - b.y), a.x2 != 0.f && b.x2 != 0.f ? std::hypot(a.x2 - b.x2, a.y2 - b.y2) : 0.f);
            if (a.held != b.held) { ++heldOff; if (firstHeld < 0) firstHeld = f; }
            if (d > 0.01f || std::abs(a.vy - b.vy) > 0.001) {
                ++off;
                if (first < 0) { first = f; at = fmt::format("step {}: x {:.3f} y {:.3f} vy {:.3f} held {} | recorded x {:.3f} y {:.3f} vy {:.3f} held {}", f, b.x, b.y, b.vy, b.held, a.x, a.y, a.vy, a.held); }
            }
            worst = std::max(worst, d);
        }
        // the deadly touches only in the steps both sides have (practice keeps those of the dropped tries: left out there)
        int more = 0, less = 0;
        for (auto const& h : g_hits[1]) if (!g_hits[0].count(h) && want.count(h.first)) ++more;
        for (auto const& h : g_hits[0]) if (!g_hits[1].count(h) && g_rows[1].count(h.first)) ++less;
        lab::note("{} | RESULT steps {} of {}, off {} (first {}), worst {:.2f}, button off {} (first {}), new deaths {}, missing {}{}", s.name, both, want.size(), off, first, worst, heldOff, firstHeld, more, less, first >= 0 ? " | " + at : std::string());
        if (more > 0) {
            int shown = 0, lastObject = -1;
            for (auto const& h : g_hits[1]) if (!g_hits[0].count(h) && want.count(h.first) && h.second != lastObject && shown < 8) {
                lastObject = h.second;
                ++shown;
                auto const& a = g_at[1][h];
                std::string other = "never touched in the recording";
                for (int d = 1; d < 40; ++d) for (int sg : { -2, 2 }) if (auto it = g_at[0].find({ h.first + d * sg, h.second }); it != g_at[0].end()) { other = fmt::format("recording: step {} object at {:.2f} {:.2f}", h.first + d * sg, it->second[1], it->second[2]); d = 40; break; }
                int back = -1;
                for (auto const& b : g_back) if (b[1] <= h.first) back = std::max(back, b[1]);
                lab::note("{} |   new touch step {} object {} at {:.2f} {:.2f}, icon {:.2f} {:.2f} | {} | last respawn {}", s.name, h.first, a[0], a[1], a[2], a[3], a[4], other, back);
            }
        }
        if (first >= 0) {
            for (int a : synca::mc::macro().anchors) if (std::abs(a - first) <= 300) lab::note("{} |   respawn near: step {}", s.name, a);
            std::string row;
            for (auto const& q : synca::mc::macro().path) if (q.frame >= first - 8 && q.frame <= first + 4) {
                auto it = g_rows[1].find(q.frame);
                row += fmt::format("[{} rec y {:.3f} vy {:.3f}{} | play y {:.3f} vy {:.3f}{}] ", q.frame, q.y, q.vy, q.held ? " H" : "", it == g_rows[1].end() ? 0.f : it->second.y, it == g_rows[1].end() ? 0.0 : it->second.vy, it != g_rows[1].end() && it->second.held ? " H" : "");
            }
            lab::note("{} |   {}", s.name, row);
        }
        if (first >= 0) for (auto const& e : synca::mc::macro().events) if (std::abs(e.frame - first) <= 300) lab::note("{} |   input near: step {} {} P{}", s.name, e.frame, e.down ? "press" : "release", e.player);
    }

    void step() {
        if (g_state == 1) {
            if (auto* open = GameManager::get()->m_playLayer) {
                if (g_on) { g_on = lab::g_hold = lab::g_noclip = false; g_waited = 0; open->onQuit(); }
                return;
            }
            if (++g_waited < 60 || dynamic_cast<CCTransitionScene*>(CCDirector::get()->getRunningScene())) return;
            if (g_list.empty()) { g_state = 0; lab::note("done"); return; }
            auto const& s = g_list.front();
            openLevel(s);

            g_state = 2;
            g_waited = 0;
            return;
        }
        auto* l = GameManager::get()->m_playLayer;
        if (g_state == 2) {
            if (!l || !l->m_player1 || ++g_waited < 200) return;
            g_on = lab::g_hold = lab::g_noclip = true;
            Mod::get()->setSavedValue<int64_t>("mc-source", 2);
            auto s = g_list.front();
            g_rng.seed(static_cast<unsigned>(s.get("seed", 1)));
            if (s.get("keep", 0) > 0.f) kept(l, s);
            else if (s.get("real", 0) > 0.f) real(l, s);
            else run(l, s, false);
            if (s.get("real", 0) <= 0.f && s.get("keep", 0) <= 0.f && s.get("rec", 1) > 0.f) {
                run(l, s, true);
                compare(s);
            }
            g_side = -1;
            g_list.pop_front();
            // the same level again with other settings: no need to load it anew
            g_state = !g_list.empty() && g_list.front().raw == s.raw && g_list.front().get("level", 1) == s.get("level", 1) ? 2 : 1;
            g_waited = g_state == 2 ? 500 : 0;
        }
    }

    void add(std::istringstream& line) {
        lab::Scene s;
        line >> s.name;
        for (std::string part; line >> part;) {
            auto eq = part.find('=');
            if (eq == std::string::npos) continue;
            if (part.substr(0, eq) == "raw") s.raw = part.substr(eq + 1);
            else s.v[part.substr(0, eq)] = std::stof(part.substr(eq + 1));
        }
        g_list.push_back(s);
        lab::note("{} | waits", s.name);
    }
}

class $modify(MacroLabLayer, GJBaseGameLayer) {
    static void onModify(auto& self) { (void)self.setHookPriority("GJBaseGameLayer::processCommands", -2000000); }
    void processCommands(float dt, bool half, bool last) {
        int f = static_cast<int>(m_gameState.m_currentProgress);
        auto* pl = maclab::g_trace > 0 && !synca::buf.simulating ? typeinfo_cast<PlayLayer*>(this) : nullptr;
        if (pl) maclab::trace(pl, "step begins");
        GJBaseGameLayer::processCommands(dt, half, last);
        if (pl) { maclab::trace(pl, "commands done"); --maclab::g_trace; std::string ev; auto const& m = synca::mc::macro().events; for (size_t i = m.size() > 6 ? m.size() - 6 : 0; i < m.size(); ++i) ev += fmt::format("{}{} ", m[i].frame, m[i].down ? "D" : "U"); lab::note("  events {} (source {}): {}", m.size(), synca::mc::macro().source, ev); }
        if (maclab::g_side < 0 || synca::buf.simulating || !m_player1) return;
        maclab::g_rows[maclab::g_side][f] = { m_player1->getPositionX(), m_player1->getPositionY(), m_gameState.m_isDualMode ? m_player2->getPositionX() : 0.f,
            m_gameState.m_isDualMode ? m_player2->getPositionY() : 0.f, m_player1->getRotation(), m_player1->m_yVelocity, m_player2 ? m_player2->m_yVelocity : 0.0, synca::gameHolds(m_player1) };
        static int told = 0;
        if (told < 12) { ++told; lab::note("  order: step {} -> {} dt {:.5f} half {} last {}", f, m_gameState.m_currentProgress, dt, half, last); }
    }
    void handleButton(bool down, int button, bool isPlayer1) {
        static int told = 0;
        if (maclab::g_side >= 0 && !synca::buf.simulating && button == 1 && (told < 12 || maclab::g_trace > 0)) { ++told; lab::note("  order: {} at step {} in a step {} x {:.3f}", down ? "press" : "release", m_gameState.m_currentProgress, synca::macro::insideStep(), m_player1->getPositionX()); }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};
class $modify(MacroLabPush, PlayerObject) {
    bool pushButton(PlayerButton b) {
        if (maclab::g_trace > 0 && !synca::buf.simulating) lab::note("  push {} (real {})", static_cast<int>(b), GameManager::get()->m_playLayer && this == GameManager::get()->m_playLayer->m_player1);
        return PlayerObject::pushButton(b);
    }
    bool releaseButton(PlayerButton b) {
        if (maclab::g_trace > 0 && !synca::buf.simulating) lab::note("  let go {} (real {})", static_cast<int>(b), GameManager::get()->m_playLayer && this == GameManager::get()->m_playLayer->m_player1);
        return PlayerObject::releaseButton(b);
    }
};
class $modify(MacroLabDeath, PlayLayer) {
    void storeCheckpoint(CheckpointObject* c) {
        PlayLayer::storeCheckpoint(c);
        if (maclab::g_side == 0 && maclab::g_tell) { maclab::g_trace = 2; maclab::trace(this, "STORED"); }
    }
    static void onModify(auto& self) { (void)self.setHookPriority("PlayLayer::destroyPlayer", -2000001); }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (maclab::g_side >= 0 && !synca::buf.simulating && object != m_anticheatSpike) {
            std::pair<int, int> k { static_cast<int>(m_gameState.m_currentProgress), object ? object->m_uniqueID : 0 };
            maclab::g_hits[maclab::g_side].insert(k);
            if (object) maclab::g_at[maclab::g_side][k] = { static_cast<float>(object->m_objectID), object->getPositionX(), object->getPositionY(), player->getPositionX(), player->getPositionY() };
        }
        PlayLayer::destroyPlayer(player, object);
    }
};