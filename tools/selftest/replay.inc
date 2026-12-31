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
    }
    bool same = p->m_isDead && std::abs(ticks - g_kept.step) <= 2;
    note("{} | replay {} | {} died at {:.1f}% x {:.0f} step {} ({}) | here: {} at x {:.0f} step {} -> {}{}", s.name, s.kept, g_kept.version, g_kept.percent, g_kept.x, g_kept.step, g_kept.why,
        p->m_isDead ? "dies" : "lives", x, ticks, same ? "the same death" : ticks > g_kept.step ? "FURTHER" : "EARLIER",
        std::abs(from - g_kept.start) > 40.f ? fmt::format(" | the start differs: {:.0f} here, {:.0f} then", from, g_kept.start) : std::string());
    synca::buf.enabled = false;
    synca::studioPresetApply(before, false);
    synca::studioReadSettings();
    synca::readSettings();
    return true;
}
