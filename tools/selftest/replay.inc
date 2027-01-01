// A KEPT DEATH, PLAYED AGAIN (lab name replay=FILE.death; lab.inc includes this). The mod keeps the last deaths in its save folder (deaths\, see
// src\death_log.cpp): the level, the settings and every raw click since the attempt began. Copy that folder to SORA_TEST_LEVELS\deaths.
//   The same fingers go through the buffer of THIS build: does it end where it ended for the player, or does it get further?
//   setup = 0: with the settings of the test copy instead of the player's | plus = other settings on top (room, str, look: the Straight fly page)
struct Kept {
    struct Click { int step; float part; bool down, p1; };
    bool ok = false;
    std::string level, setup, why, version;
    float percent = 0.f, x = 0.f, start = 0.f;
    int step = 0, stage = 0;
    std::vector<Click> clicks;
};
Kept g_kept;

std::string keptPath(std::string const& file) {
    char dir[1024] = {};
    GetEnvironmentVariableA("SORA_TEST_LEVELS", dir, sizeof(dir));
    return std::string(dir) + "\\deaths\\" + file;
}

// false = the file or its level is missing; `text` is the level as the game keeps it (packed)
bool readKept(std::string const& file, std::string& text) {
    g_kept = {};
    std::ifstream in(keptPath(file), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        std::string key;
        s >> key;
        auto rest = [&] { return line.size() > key.size() + 1 ? line.substr(key.size() + 1) : std::string(); };
        if (key == "level") g_kept.level = rest();
        else if (key == "version") g_kept.version = rest();
        else if (key == "setup") g_kept.setup = rest();
        else if (key == "why") g_kept.why = rest();
        else if (key == "percent") s >> g_kept.percent;
        else if (key == "x") s >> g_kept.x;
        else if (key == "start") s >> g_kept.start;
        else if (key == "step") s >> g_kept.step;
        else if (key == "stage") s >> g_kept.stage;
        else if (!key.empty() && std::isdigit(static_cast<unsigned char>(key[0]))) {
            Kept::Click c {};
            int down = 0, side = 1;
            c.step = std::atoi(key.c_str());
            if (s >> c.part >> down >> side) {
                c.down = down != 0;
                c.p1 = side == 1;
                g_kept.clicks.push_back(c);
            }
        }
    }
    std::ifstream level(keptPath(g_kept.level), std::ios::binary);
    text.assign((std::istreambuf_iterator<char>(level)), std::istreambuf_iterator<char>());
    g_kept.ok = !text.empty() && !g_kept.clicks.empty();
    return g_kept.ok;
}

// know=1: with the clicks the player's game had learned (LEVEL_lock.txt beside the deaths): a copy goes into the test game's own folder
void giveLocks(PlayLayer* l) {
    auto level = g_kept.level.substr(0, g_kept.level.rfind('-'));
    std::ifstream in(keptPath(level + "_lock.txt"));
    std::string word, rest;
    size_t hash = 0;
    if (!(in >> word >> hash)) return;
    std::getline(in, rest, '\0');
    auto dir = synca::compat::saveDir() / "practice";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / (synca::memoryKey + "_lock.txt")) << word << ' ' << std::hash<std::string>{}(std::string(l->m_level->m_levelString)) << rest;
    synca::pfix::load(l->m_level);
}

// edge=STEP: the click the player made at that step, moved by from .. to ticks. Every one is played with the buffer off from `cut` ticks before it on (what
// the game allows) and with the buffer. teach=N: N good runs first (moved by good). goal = the x that counts as through, gmax / gmin: and below / above this y
void sweepEdge(PlayLayer* l, Scene const& s) {
    int edge = static_cast<int>(s.get("edge", 0)), from = static_cast<int>(s.get("from", -30)), to = static_cast<int>(s.get("to", 30)), cut = static_cast<int>(s.get("cut", 12));
    float goal = s.get("goal", 0.f);
    synca::waveRoomOn = s.get("wroom", 1) > 0.f;
    struct End { bool through = false; int sent = -1; float x = 0.f, y = 0.f; std::string why, asked, went; };
    int const first = static_cast<int>(s.get("first", static_cast<float>(edge)));   // (learn=N: every click from this step on has a mistake of its own)
    auto run = [&](int by, bool help, unsigned dice = 0) {
        End e;
        std::mt19937 r(dice);
        int early = static_cast<int>(s.get("early", 8)), late = static_cast<int>(s.get("late", 4)), last = 0;
        std::vector<int> when;
        for (auto const& c : g_kept.clicks) {
            int at = c.step == edge && !dice ? c.step + by : c.step;
            if (dice && c.step >= first && c.step <= edge) at = std::max(last + 1, at + static_cast<int>(r() % static_cast<unsigned>(early + late + 1)) - early);
            when.push_back(last = at);
            if (c.step >= first && c.step <= edge) e.asked += fmt::format("{} ", at);
        }
        synca::buf.explain = true;
        synca::buf.enabled = false;
        l->resetLevel();
        l->m_resumeTimer = 0;
        synca::buf.queue.clear();
        synca::buf.appliedInput = synca::buf.realInput = false;
        synca::buf.sinceInput = 999;
        synca::buf.enabled = true;
        synca::buf.patternLock = s.get("lock", 1) > 0.f;
        auto* p = icon(l);
        size_t at = 0;
        bool heldBefore = false, heldNow = false;
        for (int ticks = 0; ticks < g_kept.step + 900 && !p->m_isDead; ++ticks) {
            if (!help && ticks == (dice ? first - 12 : edge - cut)) {
                synca::buf.queue.clear();
                synca::buf.enabled = false;
            }
            bool ticked = false;
            for (; at < g_kept.clicks.size(); ++at) {
                auto const& c = g_kept.clicks[at];
                if (when[at] > ticks) break;
                if (c.step > edge && p->getPositionX() > goal && s.get("after", 1) <= 0.f) break;
                if (!c.p1) l->handleButton(c.down, 1, false);
                else if (c.part > 0.f && !ticked) { send(l, c.down, c.part); ticked = true; }
                else send(l, c.down, 0.f);
                if (c.step == edge) heldBefore = true;
            }
            if (!ticked) tick(l);
            bool holds = synca::gameHolds(p), want = false;
            if (holds != heldNow && ticks >= first - 12) e.went += fmt::format("{} ", ticks);
            heldNow = holds;
            for (auto const& c : g_kept.clicks) if (c.step == edge) want = c.down;
            if (heldBefore && e.sent < 0 && holds == want) e.sent = ticks;
            if (p->getPositionX() >= goal && !e.through && !p->m_isDead) {
                e.through = true;
                if (s.get("after", 1) <= 0.f) break;
            }
        }
        e.x = p->getPositionX();
        e.y = p->getPositionY() - 90.f;
        for (auto it = synca::buf.logLines.rbegin(); it != synca::buf.logLines.rend(); ++it) if (it->find("decided by WAVE") != std::string::npos || it->find("decided by PRACTICE") != std::string::npos || it->find("decided by CLICK") != std::string::npos) { e.why = it->substr(0, 150); break; }
        return e;
    };
    synca::memory.clear();
    synca::waveRhythmForget();
    synca::nextForget();
    synca::pfix::forget();
    bool const know = s.get("know", 0) > 0.f;
    if (know) giveLocks(l);
    if (know) note("{} | {} clicks locked, from the player", s.name, synca::pfix::lockedCount());
    if (int teach = static_cast<int>(s.get("teach", 0)); teach > 0) {
        std::string how;
        for (int n = 0; n < teach; ++n) { auto e = run(static_cast<int>(s.get("good", 0)) + n % 3 - 1, true); how += e.through ? fmt::format("S{:.0f} ", e.x) : fmt::format("x{:.0f} ", e.x); }
        note("{} | taught {}| {} clicks locked", s.name, how, synca::pfix::lockedCount());
    }
    // why a try died: what the mod said about the clicks of this part
    auto tell = [&](std::string const& head) {
        note("{}   {}", s.name, head);
        size_t n = synca::buf.logLines.size();
        for (size_t i = n > 26 ? n - 26 : 0; i < n; ++i) if (synca::buf.logLines[i].find("ghost audit") == std::string::npos) note("{}      {}", s.name, synca::buf.logLines[i].substr(0, 260));
    };
    if (int tries = static_cast<int>(s.get("learn", 0)); tries > 0) {   // every try with the buffer off and on, the same mistakes; nothing is forgotten between the tries (forget=1: everything is)
        std::string rowOff, rowOn;
        int off = 0, on = 0, saved = 0, lost = 0, told = 0;
        for (int n = 1; n <= tries; ++n) {
            End a;
            if (s.get("both", 0) > 0.f) a = run(0, false, static_cast<unsigned>(n));
            if (s.get("forget", 0) > 0.f) { synca::memory.clear(); synca::waveRhythmForget(); synca::nextForget(); synca::pfix::forget(); }
            auto e = run(0, true, static_cast<unsigned>(n));
            rowOff += a.through ? 'S' : '.';
            rowOn += e.through ? 'S' : '.';
            off += a.through;
            on += e.through;
            saved += e.through && !a.through;
            lost += a.through && !e.through;
            if (e.through && s.get("all", 0) <= 0.f) continue;
            if (n >= static_cast<int>(s.get("tfrom", 0)) && told < static_cast<int>(s.get("tell", 0))) { ++told; tell(fmt::format("try {} died at ({:.0f}, {:.0f}) | clicked {}| went {}", n, e.x, e.y, e.asked, e.went)); }
        }
        note("LEARN {:<10} off {} on {} of {} saved {} lost {} | off {} | on {} | {} clicks locked", s.name, off, on, tries, saved, lost, rowOff, rowOn, synca::pfix::lockedCount());
        synca::buf.enabled = false;
        return;
    }
    std::string off, on;
    int open = 0, saved = 0, lost = 0;
    for (int by = from; by <= to; ++by) {
        bool forget = s.get("teach", 0) <= 0.f;
        auto a = run(by, false);
        if (forget) { synca::memory.clear(); synca::waveRhythmForget(); synca::nextForget(); synca::pfix::forget(); if (know) giveLocks(l); }
        auto b = run(by, true);
        if (forget) { synca::memory.clear(); synca::waveRhythmForget(); synca::nextForget(); synca::pfix::forget(); if (know) giveLocks(l); }
        off += a.through ? 'S' : '.';
        on += b.through ? 'S' : '.';
        open += a.through;
        saved += b.through && !a.through;
        lost += a.through && !b.through;
        if (s.get("show", 0) > 0.f) note("{}   {:+}t | off {} ({:.0f}, {:.0f}) went {:+} | on {} ({:.0f}, {:.0f}) went {:+} | {}", s.name, by, a.through ? "S" : ".", a.x, a.y, a.sent - edge, b.through ? "S" : ".", b.x, b.y, b.sent - edge, b.why);
    }
    note("SWEEP {:<16} {:+}..{:+} | off {} | on {} | open {} saved {} lost {}", s.name, from, to, off, on, open, saved, lost);
    synca::buf.enabled = false;
}

// one time through; the settings come back afterwards
bool replayStep(PlayLayer* l, Scene const& s) {
    if (!g_kept.ok) {
        note("{} | the kept death {} (or its level) could not be read", s.name, s.kept);
        return true;
    }
    auto before = synca::studioPresetSnapshot();
    if (s.get("setup", 1) > 0.f && !g_kept.setup.empty()) synca::studioPresetApply(g_kept.setup, false);
    synca::studioReadSettings();
    synca::readSettings();
    spamReset(l);
    synca::straight::forget();
    synca::studio.sfRoom = static_cast<int>(s.get("room", static_cast<float>(synca::studio.sfRoom)));
    synca::studio.sfLook = static_cast<int>(s.get("look", static_cast<float>(synca::studio.sfLook)));
    synca::studio.sfStrength = static_cast<int>(s.get("str", static_cast<float>(synca::studio.sfStrength)));
    synca::buf.enabled = s.get("off", 0) <= 0.f;
    bool guard0 = synca::studio.shipGuard, normal0 = synca::buf.autoNormalRuns;
    if (s.get("guard", 0) > 0.f) synca::studio.shipGuard = synca::buf.autoNormalRuns = true;   // ("Switch the ship for me")
    synca::shapes::pastPortals = s.get("past", 1) > 0.f;
    if (s.get("edge", 0) > 0.f) {
        if (float w = s.get("window", 0); w > 0.f) for (int& t : synca::studio.modeTicks) t = static_cast<int>(w);
        sweepEdge(l, s);
        synca::studioPresetApply(before, false);
        synca::studioReadSettings();
        synca::readSettings();
        return true;
    }
    auto* p = icon(l);
    float from = p->getPositionX(), x = from;
    size_t at = 0;
    int ticks = 0, limit = g_kept.step + 720;
    while (ticks < limit && !p->m_isDead) {
        bool ticked = false;
        for (; at < g_kept.clicks.size() && g_kept.clicks[at].step <= ticks; ++at) {
            auto const& c = g_kept.clicks[at];
            if (!c.p1) l->handleButton(c.down, 1, false);
            else if (c.part > 0.f && !ticked) {
                send(l, c.down, c.part);
                ticked = true;
            }
            else send(l, c.down, 0.f);
        }
        if (!ticked) tick(l);
        ++ticks;
        x = p->getPositionX();
        if (float t = s.get("trace", 0); t > 0.f && x > t) note("{} | t{} x {:.1f} y {:.1f} v {:.3f} held {} down {} mini {}", s.name, ticks, x, p->getPositionY() - 90.f, p->m_yVelocity, synca::gameHolds(p), p->m_isUpsideDown, p->m_vehicleSize < 1.f);
    }
    bool same = p->m_isDead && std::abs(ticks - g_kept.step) <= 2;
    note("{} | replay {} | {} died at {:.1f}% x {:.0f} step {} ({}) | here: {} at x {:.0f} step {} -> {}{}", s.name, s.kept, g_kept.version, g_kept.percent, g_kept.x, g_kept.step, g_kept.why,
        p->m_isDead ? "dies" : "lives", x, ticks, same ? "the same death" : ticks > g_kept.step ? "FURTHER" : "EARLIER",
        std::abs(from - g_kept.start) > 40.f ? fmt::format(" | the start differs: {:.0f} here, {:.0f} then", from, g_kept.start) : std::string());
    synca::buf.enabled = false;
    synca::shapes::pastPortals = true;
    synca::studio.shipGuard = guard0, synca::buf.autoNormalRuns = normal0;
    synca::studioPresetApply(before, false);
    synca::studioReadSettings();
    synca::readSettings();
    return true;
}
