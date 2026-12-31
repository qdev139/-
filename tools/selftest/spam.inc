// THE SPAM BENCH (lab name raw=LEVEL ...; lab.inc includes this): a real level from its text (SORA_TEST_LEVELS\LEVEL.txt), flown as a wave.
//   probe=1  the map against the game: deaths are switched off, the wave flies at random, and every tick the game's verdict is compared with the
//            heights the map calls blocked (that is where "it flies me into a saw" would come from)
//   else     a made-up player: sees the way through, wants the best next switch, but the fingers are off by err ticks (one sigma) and only
//            every switch is a new look. cps = how fast they spam. The same mistakes for every way of helping.
//   end = where it stops (0 = the last object) | runs | ways = which ones (a digit each, 0123456) | start = the spam guard | aim = Full's CPS
struct Killed { int tick; int id; GameObject* obj; };
std::vector<Killed> g_kills;
bool g_noclip = false;
std::string g_raw;
float g_rawEnd = 0.f;

std::string rawLevel(Scene const& s) {
    char dir[1024] = {};
    GetEnvironmentVariableA("SORA_TEST_LEVELS", dir, sizeof(dir));
    std::ifstream in(std::string(dir) + "\\" + s.raw + ".txt", std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (!text.empty() && text.back() != ';') text += ';';
    // the last object
    g_rawEnd = 0.f;
    size_t from = text.find(';');
    while (from != std::string::npos && from + 1 < text.size()) {
        size_t to = text.find(';', from + 1);
        std::string_view o(text.data() + from + 1, to - from - 1);
        size_t k = o.rfind("2,", 0) == 0 ? 0 : o.find(",2,");
        if (k != std::string_view::npos) g_rawEnd = std::max(g_rawEnd, static_cast<float>(std::atof(std::string(o.substr(k + (k ? 3 : 2), 12)).c_str())));
        from = to;
    }
    float end = s.get("end", 0);
    g_end = end > 0.f ? end : g_rawEnd + 20.f;
    if (text.empty()) note("{} | the level {} could not be read", s.name, s.raw);
    return text + fmt::format("1,1,2,{:.2f},3,15;", g_rawEnd + 1500.f);
}

void spamReset(PlayLayer* l) {
    synca::buf.enabled = false;
    l->resetLevel();
    l->m_resumeTimer = 0;
    synca::memory.clear();
    synca::waveRhythmForget();
    synca::resetYourPresses();
    synca::buf.queue.clear();
    synca::buf.appliedInput = synca::buf.realInput = synca::buf.autoReleased = false;
    synca::buf.sinceInput = 999;
    synca::buf.isPlayer1 = true;
    g_ticks = 0;
    g_out.clear();
    g_fingerAt.clear();
    g_kills.clear();
}

// ---------------------------------------------------------------- the map against the game
struct Verdicts {
    long ticks = 0, bothFree = 0, bothDead = 0, onlyGame = 0, onlyMap = 0;
    std::map<int, std::array<double, 4>> gameOnly, mapOnly;   // by object id: how often, how deep (sum, most), an x
    double dx = 0, dxTop = 0;
    std::map<std::string, std::array<double, 5>> steps;       // how the wave moves: count, sum, least, most, expected
    std::map<int, std::array<double, 3>> later;               // the way further ahead: count, sum, most
};
Verdicts g_v;

void spamProbe(PlayLayer* l, Scene const& s, int seed) {
    spamReset(l);
    synca::studio.altOn = false;
    synca::buf.enabled = true;
    g_noclip = true;
    std::mt19937 dice(100u + static_cast<unsigned>(seed));
    bool held = false;
    int next = 5, since = 1;
    std::vector<synca::shapes::Leg> way(1);
    synca::shapes::Ahead ahead;
    std::multimap<int, std::pair<float, int>> guess;
    float wild = s.get("wild", 0.35f);
    float minY = 1e9f, maxY = -1e9f;
    int calm = 0, stuck = 0, shown = 0;   // (calm: ticks since anybody called anything deadly; only the first touch says something)
    for (int guard = 0; guard < 60000; ++guard) {
        auto* p = icon(l);
        float x = synca::shapes::placeOf(p).x, y = synca::shapes::placeOf(p).y;
        if (x >= g_end) break;
        Director::setDelta(CCDirector::get(), 1.f / 480.f);
        if (!p->m_isDart) {
            tick(l);
            continue;
        }
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
        int at = 0;
        bool flip = false;
        if (auto const* m = synca::spam::mapFor(l, p, nullptr, 9, &at)) {
            auto c = m->choose(at, y, held, since);
            flip = c.flip < c.stay;
            if (at == 0) {
                auto const& w = synca::spam::testWay();
                for (int a : { 10, 40, 100 }) if (a <= static_cast<int>(w.size())) guess.emplace(g_ticks + a, std::pair { w[static_cast<size_t>(a - 1)].x, a });
            }
        }
        if (g_ticks >= next) {   // (now and then something else than the map would like)
            flip = static_cast<float>(dice() % 1000u) / 1000.f < wild ? !flip : flip;
            next = g_ticks + 1 + static_cast<int>(dice() % 14u);
        }
        if (flip) {
            held = !held;
            since = 0;
            l->handleButton(held, 1, true);
        }
        ++since;
        auto box = p->getObjectRect();
        bool mini = p->m_vehicleSize < 1.f, upside = p->m_isUpsideDown;
        way[0] = { x + synca::buf.tickDx, box.size.width * 0.5f, box.size.height * 0.5f };
        synca::shapes::blockedAhead(l, way, ahead);
        g_kills.clear();
        tick(l);
        float x1 = synca::shapes::placeOf(p).x, y1 = synca::shapes::placeOf(p).y;
        if (std::abs(x1 - x) < 0.01f) {
            if (++stuck == 200) {
                note("{} | the icon stands still at x {:.1f} y {:.1f}: sideways {} dashing {} dead {} finished {} speed {}", s.name, x1, y1, p->m_isSideways, p->m_isDashing, p->m_isDead, l->m_hasCompletedLevel, p->m_playerSpeed);
                break;
            }
            continue;
        }
        stuck = 0;
        if (!p->m_isDart) continue;
        if (float w = s.get("watch", 0); w > 0.f && seed == 0 && std::abs(x1 - w) < s.get("around", 12)) note("{} watch t{} x {:.2f} y {:.2f} -> {:.2f} {:.2f} vx {:.3f} upside {} mirror {} rev {} dual {} kills {} {} spans {}", s.name, g_ticks, x, y, x1, y1, synca::buf.tickDx, p->m_isUpsideDown, l->m_gameState.m_unkBool8, p->m_isGoingLeft, l->m_gameState.m_isDualMode, g_kills.size(), g_kills.empty() ? 0 : g_kills.front().id, ahead.at[0].size());
        if (std::abs(x1 - way[0].x) > 3.f && shown++ < 3) note("{} | jump: x {:.1f} -> {:.1f}, y {:.1f} -> {:.1f} (step {:.3f})", s.name, x, x1, y, y1, synca::buf.tickDx);
        auto range = guess.equal_range(g_ticks);
        for (auto it = range.first; it != range.second; ++it) {
            auto& e = g_v.later[it->second.second];
            double d = std::abs(it->second.first - x1);
            e[0] += 1; e[1] += d; e[2] = std::max(e[2], d);
        }
        guess.erase(g_ticks);
        ++g_v.ticks;
        double off = std::abs(x1 - way[0].x);
        g_v.dx += off;
        g_v.dxTop = std::max(g_v.dxTop, off);
        {   // how it moves
            float dx = std::abs(x1 - x), dy = y1 - y;
            std::string key = fmt::format("{} {}", mini ? "mini" : "normal", std::abs(dy) < 0.01f ? "rides" : dy > 0.f ? "up" : "down");
            if (dx > 0.1f) {
                double v = std::abs(dy) / dx;
                auto& e = g_v.steps[key];
                if (e[0] == 0) { e[2] = 1e9; e[3] = -1e9; }
                e[0] += 1; e[1] += v; e[2] = std::min(e[2], v); e[3] = std::max(e[3], v);
                bool rises = held != upside;
                if (std::abs(dy) < 0.01f && s.get("rides", 0) > 0.f && g_ticks % 5 == 0) note("rides at y {:.2f} (portal floor {:.2f}, ceiling {:.2f}) x {:.1f} rises {}", y1, l->getMinPortalY(), l->getMaxPortalY(), x1, rises);
            }
        }
        // (the map looks at the height the wave got to; a slide block only stops it)
        int inside = -1;
        double deep = 0.0;
        for (auto const& b : ahead.at[0]) {
            if (b.kind == 3 || y1 <= b.lo || y1 >= b.hi) continue;
            double d = std::min(y1 - b.lo, b.hi - y1);
            if (d > deep) { deep = d; inside = b.id; }
        }
        bool killed = !g_kills.empty();
        if (!killed && inside < 0) ++calm;
        else if (calm < 6) {
            calm = 0;
            continue;
        }
        else calm = 0;
        if (killed && inside >= 0) ++g_v.bothDead;
        else if (!killed && inside < 0) ++g_v.bothFree;
        else if (killed) {
            ++g_v.onlyGame;
            double away = 999.0;
            for (auto const& b : ahead.at[0]) away = std::min(away, static_cast<double>(std::max({ b.lo - y1, y1 - b.hi, 0.f })));
            auto& e = g_v.gameOnly[g_kills.front().id];
            e[0] += 1; e[1] += away; e[2] = std::max(e[2], away); e[3] = x1;
            if (shown++ < 14) note("{}   GAME ONLY x {:.2f} y {:.2f} (from {:.2f}) held {} upside {} by {}: {:.2f} away, {} spans", s.name, x1, y1, y, held, upside, g_kills.front().id, away, ahead.at[0].size());
        }
        else {
            ++g_v.onlyMap;
            auto* o = synca::shapes::objectOf(inside);
            auto& e = g_v.mapOnly[o ? o->m_objectID : -1];
            e[0] += 1; e[1] += deep; e[2] = std::max(e[2], deep); e[3] = x1;
            if (shown++ < 14 && o) { auto q = o->getObjectRect(); note("{}   MAP ONLY x {:.2f} y {:.2f} by {}: {:.2f} deep, its box x {:.2f}..{:.2f} y {:.2f}..{:.2f} radius {:.2f} rot {:.1f}, icon {:.1f} x {:.1f}", s.name, x1, y1, o->m_objectID, deep, q.getMinX(), q.getMaxX(), q.getMinY(), q.getMaxY(), o->m_objectRadius, o->getObjectRotation(), box.size.width, box.size.height); }
        }
    }
    if (seed == 0 && s.get("slopes", 0) > 0.f) {
        std::set<std::string> seen;
        for (auto* o : CCArrayExt<GameObject*>(l->m_objects)) {
            if (o->m_objectType != GameObjectType::Slope) continue;
            seen.insert(fmt::format("id {} rot {:.0f} flip {}{} | game: floorTop {} uphill {} direction {} type {} wallLeft {}", o->m_objectID, o->getObjectRotation(), o->isFlipX() ? "X" : "", o->isFlipY() ? "Y" : "", o->slopeFloorTop(), o->m_slopeUphill, o->m_slopeDirection, static_cast<int>(o->m_objectType), o->slopeWallLeft()));
        }
        for (auto const& k : seen) note("{}   SLOPE {}", s.name, k);
    }
    if (seed == 0) note("{} | flew y {:.1f}..{:.1f}, portal floor {:.1f} ceiling {:.1f}, {} shapes", s.name, minY, maxY, l->getMinPortalY(), l->getMaxPortalY(), synca::shapes::count());
    g_noclip = false;
    synca::buf.enabled = false;
}

void probeReport(Scene const& s) {
    note("{} | PROBE {} ticks: free for both {}, dead for both {}, only the game kills {}, only the map says dead {} | next x off {:.4f} mean {:.4f} most", s.name, g_v.ticks, g_v.bothFree, g_v.bothDead,
        g_v.onlyGame, g_v.onlyMap, g_v.dx / std::max(1L, g_v.ticks), g_v.dxTop);
    for (auto const& [id, e] : g_v.gameOnly) note("{}   only the game: object {} x{:.0f}, {:.2f} units outside on average, {:.2f} most (x {:.0f})", s.name, id, e[0], e[1] / e[0], e[2], e[3]);
    for (auto const& [id, e] : g_v.mapOnly) note("{}   only the map: object {} x{:.0f}, {:.2f} units inside on average, {:.2f} most (x {:.0f})", s.name, id, e[0], e[1] / e[0], e[2], e[3]);
    for (auto const& [k, e] : g_v.steps) note("{}   {}: {:.0f} ticks, slope {:.4f} ({:.4f}..{:.4f})", s.name, k, e[0], e[1] / e[0], e[2], e[3]);
    for (auto const& [k, e] : g_v.later) note("{}   {} ticks ahead: x off {:.3f} mean, {:.3f} most ({:.0f} looks)", s.name, k, e[1] / e[0], e[2], e[0]);
    g_v = {};
}

// ---------------------------------------------------------------- the made-up player
struct SpamRes {
    Rhythm in, out;
    int runs = 0, alive = 0;
    double reach = 0, clickMs = 0, clickTop = 0, tickMs = 0, tickTop = 0, secs = 0;
    long clicks = 0, ticks = 0, sent = 0, slowClicks = 0, slowTicks = 0;
    std::string row, note;
    std::map<int, int> died;
    std::vector<std::string> why;
    std::vector<int> off;      // stop=X: ticks from the last click until Full let go
    int lost = 0;              // Full let go although the player still spammed
    int after = 0;             // clicks for the game after the stop
    long hurt = 0;             // noclip=1: ticks inside something deadly
    int over = 0, gates = 0;   // col=X every=N: how often it took another way than the middle one (60 units off) at these columns
    double high = 0;           // ... and the sum of the heights off the middle (240)
    std::map<int, int> hurtAt;
    size_t locked = 0;         // the pattern lock knows this many clicks
    std::map<std::string, int> tinyBy;   // who ended the strokes under 4 ticks that the finger did not make
};
constexpr int SPAM_WAYS = 7;   // (2 and 3 were the old spam assist, gone since v1.0.15)
SpamRes g_spam[SPAM_WAYS];
char const* const SPAM_NAMES[SPAM_WAYS] = { "raw", "buffer only", "-", "-", "NEW Safe", "NEW Aggressive", "NEW Full" };

void spamWay(Scene const& s, int way) {
    using namespace synca;
    auto* mod = Mod::get();
    studio.altOn = way >= 2;
    studio.sfOn = studio.shipGuard = false;
    if (way >= 4) {
        for (auto& m : studio.spam) {
            m = SpamMode {};
            m.level = way - 3;
            m.start = static_cast<int>(s.get("start", 10));
            m.cps = static_cast<int>(s.get("aim", 15));
            m.wait = static_cast<int>(s.get("wait", 0));
        }
    }
    buf.autoNormalRuns = s.get("add", 1) > 0.f; lab::g_lose = static_cast<int>(s.get("lose", 0)); synca::checkLetGo = lab::g_lose < 100;
    buf.userBudget = buf.budgetMs = s.get("budget", 8.f);
    buf.patternLock = s.get("lock", 1) > 0.f;
    studio.perMode = true;
    studio.modeRand[SM_WAVE] = studio.relRand[0] = false;
    studio.modeTicks[SM_WAVE] = studio.modeRolled[SM_WAVE] = studio.releaseTicks[0] = studio.relRolled[0] = static_cast<int>(s.get("window", 32));
}

void spamRun(PlayLayer* l, Scene const& s, int way, int seed) {
    auto& r = g_spam[way];
    spamReset(l);
    synca::buf.enabled = way > 0;
    g_record = true;
    std::mt19937 dice(900u + static_cast<unsigned>(seed));
    float err = s.get("err", 2.f);
    auto shaky = [&] {   // (a bell curve, one sigma = err ticks)
        float sum = 0.f;
        for (int i = 0; i < 6; ++i) sum += static_cast<float>(dice() % 2001u) / 1000.f - 1.f;
        return sum * err / 1.4142f;
    };
    int full = std::clamp(static_cast<int>(std::lround(120.f / s.get("cps", 13.f))), 3, 24);
    bool finger = false, alive = false, trace = s.get("trace", -1) == static_cast<float>(way) && seed == static_cast<int>(s.get("tseed", 0));
    int next = -1, lastSwitch = 0, beats = 0, lastStroke = -1;
    float nextX = 0.f;
    float x0 = synca::shapes::placeOf(icon(l)).x, x = x0;
    // the next switch of a spammer: the best one there is, but no stroke gets much longer than usual unless the way needs it
    int cap = static_cast<int>(std::lround(full * s.get("long", 1.6f)));
    auto plan = [&] {
        next = g_ticks + std::max(2, static_cast<int>(std::lround(static_cast<float>(full) + shaky())));
        if (synca::spam::driving() || s.get("rhythm", 0) > 0.f) return;   // (the icon flies by itself: only the rhythm is left)
        int at = 0;
        auto* p = icon(l);
        auto const* m = synca::spam::mapFor(l, p, nullptr, full, &at);
        if (!m) return;
        float y = synca::shapes::placeOf(p).y;
        int since = std::max(1, g_ticks - lastSwitch), want = 0, before = s.get("human", 0) > 0.f ? lastStroke : -1;
        for (; at + want < std::min(m->ticks() - 1, synca::spam::Map::KEEP - 1); ++want, ++since) {
            auto c = m->choose(at + want, y, finger, since, before);
            if (c.flip < c.stay + (since >= cap ? 3.f : 0.f)) break;
            y = m->moved(at + want, y, finger);
        }
        next = std::max(g_ticks + 1, lastSwitch + std::max(2, static_cast<int>(std::lround(static_cast<float>(g_ticks - lastSwitch + want) + shaky()))));
    };
    float stopAt = s.get("stop", 0);
    bool stopped = false, flew = false;
    int stopTick = 0, offTick = -1;
    size_t sentThen = 0;
    bool ghostly = s.get("noclip", 0) > 0.f;
    g_noclip = stopAt > 0.f || ghostly;
    auto flying = [] { return synca::spam::driving() || synca::pathFollowActive(); };
    bool saw = true;   // (the icon does what the finger does; when a click is held back, the next one is planned when it finally turned)
    for (int guard = 0; guard < 60000; ++guard) {
        auto* p = icon(l);
        x = synca::shapes::placeOf(p).x;
        if (p->m_isDead) break;
        if (x >= g_end) {
            alive = true;
            break;
        }
        Director::setDelta(CCDirector::get(), 1.f / 480.f);
        if (stopAt > 0.f && !stopped && x >= stopAt && !finger) {   // (the last click was the release before this)
            stopped = true;
            stopTick = lastSwitch + (s.get("beat", 0) > 0.f ? static_cast<int>(s.get("hold", 5)) : 0);
            sentThen = g_out.size();
            if (!flying()) offTick = -2;
        }
        if (stopped && offTick == -1 && !flying()) {
            offTick = g_ticks;
            r.off.push_back(g_ticks - stopTick);
            r.after += static_cast<int>(g_out.size() - sentThen);
        }
        if (stopped && g_ticks - stopTick > 480) break;
        if (stopped) goto fly;
        if (float from = s.get("from", 0); from > 0.f && x < from) {   // (no clicks before this: held up to the ceiling, or let go)
            bool want = s.get("up", 1) > 0.f;
            if (finger != want) {
                finger = want;
                send(l, finger, 0.f);
            }
            lastSwitch = g_ticks;
            goto fly;
        }
        if (flew && !flying() && !p->m_isDead) ++r.lost;
        flew = flying();
        if (float beat = s.get("beat", 0); beat > 0.f) {   // (clicks at fixed places, off by err ticks)
            if (next < 0) next = 0;
            if (next == 0) {
                nextX = s.get("first", 200) + beat * static_cast<float>(beats++) + shaky() * std::abs(synca::buf.tickDx);
                next = 1;
            }
            if (!finger && x >= nextX) {
                finger = true;
                lastSwitch = g_ticks;
                next = 0;
            }
            else if (finger && g_ticks - lastSwitch >= static_cast<int>(s.get("hold", 5))) finger = false;
            else goto fly;
            auto a = std::chrono::steady_clock::now();
            send(l, finger, 0.f);
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
            r.clickMs += ms;
            r.clickTop = std::max(r.clickTop, ms);
            r.slowClicks += ms > 2.0;
            ++r.clicks;
        }
        else if (p->m_isDart || s.get("rhythm", 0) > 0.f) {
            if (next < 0) plan();
            if (!saw && (synca::spam::driving() || synca::buf.queue.empty() || !synca::buf.enabled)) {
                saw = true;
                plan();
            }
            if (saw && g_ticks >= next) {
                finger = !finger;
                lastStroke = g_ticks - lastSwitch;
                lastSwitch = g_ticks;
                auto a = std::chrono::steady_clock::now();
                send(l, finger, 0.f);
                double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
                r.clickMs += ms;
                r.clickTop = std::max(r.clickTop, ms);
                r.slowClicks += ms > 2.0;
                ++r.clicks;
                saw = synca::spam::driving() || synca::buf.queue.empty() || !synca::buf.enabled || s.get("blind", 0) > 0.f;   // (blind: a finger with a beat of its own waits for nothing)
                if (saw) plan();
            }
        }
        fly:
        if (trace && g_ticks >= static_cast<int>(s.get("tfrom", 0)) && g_ticks <= static_cast<int>(s.get("tto", 100000))) note("t{} x {:.1f} y {:.1f} finger {} game {} queue {} {} | {}", g_ticks, x, synca::shapes::placeOf(p).y, finger, synca::buf.appliedInput, synca::buf.queue.size(), synca::spam::driving() ? "FLYING" : "", way >= 4 ? synca::spam::debugLine() : std::string());
        auto t0 = std::chrono::steady_clock::now();
        if (ghostly) g_kills.clear();
        tick(l);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        for (static size_t seen = 0; seen != g_out.size(); seen = seen > g_out.size() ? 0 : seen + 1) {
            if (seen < 2 || seen >= g_out.size() || g_out[seen].first - g_out[seen - 1].first >= 4) continue;
            std::string by = "?";
            for (auto const& e : synca::inputLedger) if (e.down == g_out[seen].second && e.status != 0x71) by = fmt::format("{}: {}{}", synca::whoName(static_cast<synca::Who>(e.who)), e.why.substr(0, 60), e.doneTick > e.capturedTick ? " (waited)" : "");
            ++r.tinyBy[by];
            if (s.get("tinylog", 0) > 0.f && seed == static_cast<int>(s.get("tseed", 0))) {
                std::string row;
                for (size_t k = synca::inputLedger.size() > 6 ? synca::inputLedger.size() - 6 : 0; k < synca::inputLedger.size(); ++k) {
                    auto const& e = synca::inputLedger[k];
                    row += fmt::format("\n        {} made t{} target t{} done t{} {} | {}: {}", e.down ? "press" : "release", e.capturedTick, e.targetTick, e.doneTick, e.status, synca::whoName(static_cast<synca::Who>(e.who)), e.why);
                }
                note("{}     TINYLOG {} run {} t{} (mod t{}): {} then {} | least press {} release {} | cps {:.1f}{}", s.name, SPAM_NAMES[way], seed, g_ticks, synca::tickCount, g_out[seen - 1].first, g_out[seen].first,
                    synca::spam::leastStroke(true), synca::spam::leastStroke(false), synca::spam::fingerCps(), row);
            }
        }
        if (ghostly && !g_kills.empty()) {
            ++r.hurt;
            ++r.hurtAt[static_cast<int>(x) / 60 * 60];
        }
        if (float col = s.get("col", 0); col > 0.f) {
            float every = s.get("every", 600), x1 = synca::shapes::placeOf(p).x;
            if (x1 >= col && std::floor((x1 - col) / every) != std::floor((x - col) / every)) {
                ++r.gates;
                r.over += std::abs(synca::shapes::placeOf(p).y - 240.f) > 60.f;
            }
        }
        if (ghostly) r.high += std::abs(synca::shapes::placeOf(p).y - 240.f);
        r.tickMs += ms;
        r.slowTicks += ms > 2.0;
        if (g_ticks > 3) r.tickTop = std::max(r.tickTop, ms);
        ++r.ticks;
    }
    g_record = false;
    g_noclip = false;
    ++r.runs;
    r.alive += alive;
    r.locked = synca::pfix::lockedCount();
    r.reach += std::clamp((x - x0) / std::max(1.f, g_end - x0), 0.f, 1.f);
    r.secs += g_ticks / 240.0;
    for (auto const& [when, down] : g_out) r.sent += down;
    r.in.add(g_fingerAt);
    r.out.add(g_out);
    r.row += alive ? (char)83 : (char)120;
    if (!alive) {
        ++r.died[static_cast<int>(x) / 30 * 30];
        if (way >= 2 && r.why.size() < static_cast<size_t>(s.get("why", 0))) {
            std::string text = fmt::format("run {} died t{} x {:.0f} y {:.0f} by object {}", seed, g_ticks, x, synca::shapes::placeOf(icon(l)).y, g_kills.empty() ? -1 : g_kills.back().id);
            size_t n = synca::exportLines.size();
            for (size_t i = n > 5 ? n - 5 : 0; i < n; ++i) text += "\n        " + synca::exportLines[i].substr(0, 240);
            r.why.push_back(text);
        }
    }
    if (way >= 4) r.note = synca::spam::statusText();
    if (synca::spam::driving()) synca::spam::stop(l, "the bench is over");
    synca::buf.enabled = false;
}

bool spamStep(PlayLayer* l, Scene const& s) {
    if (s.get("probe", 0) > 0.f) {
        spamProbe(l, s, g_run++);
        if (g_run < static_cast<int>(s.get("runs", 6))) return false;
        probeReport(s);
        return true;
    }
    int runs = static_cast<int>(s.get("runs", 30));
    std::string ways = fmt::format("{:.0f}", s.get("ways", 1123456.f));   // (a leading 1 would eat the 0: "1123456" = 0123456 plus the first 1 as raw)
    if (g_series == 0 && g_run == 0) for (auto& r : g_spam) r = {};
    if (g_series == 0 && g_run == 0) note("{}     KNOWN from the last time: {}", s.name, synca::spam::learned());
    static int const ORDER[SPAM_WAYS] = { 0, 1, 4, 5, 6, 2, 3 };
    int way = ORDER[g_series];
    if (g_series > 0 && ways.find(static_cast<char>('0' + way), 1) == std::string::npos) runs = 0;
    if (g_run < runs) {
        if (g_run == 0) {
            spamWay(s, way);
            synca::pfix::forget();
            synca::spam::learnForget();
            synca::spam::g_learnNote.clear();
            synca::spam::g_learnOn = s.get("learn", 1) > 0.f;
    synca::spam::followLeaps = static_cast<int>(s.get("leaps", 1));
    synca::spam::beatOn = s.get("beaton", 1) > 0.f;
    synca::spam::beatCost = s.get("beatc", 1.5f);
    synca::spam::tinyCost = s.get("tinyc", 6.f);
    synca::spam::quickCost = s.get("quickc", 20.f);
    synca::spam::waveLow = static_cast<int>(s.get("wlow", 5));
    synca::spam::waveHigh = static_cast<int>(s.get("whigh", 5));
    synca::spam::evenOn = s.get("even", 1) > 0.f;
    synca::spam::testBeat = s.get("human", 0) > 0.f ? 2 * std::clamp(static_cast<int>(std::lround(120.f / s.get("cps", 13.f))), 3, 24) : 0;
    synca::spam::evenPart = s.get("evenp", 0.6f);
    synca::spam::evenMost = static_cast<int>(s.get("evenm", 7));
    synca::spam::Map::frontKills = s.get("front", 1) > 0.f;
    synca::spam::Map::tightEnd = s.get("tend", 1) > 0.f;
    synca::spam::dutyByCps = s.get("duty", 1) > 0.f;
        }
        spamRun(l, s, way, g_run++);
        return false;
    }
    g_run = 0;
    if (++g_series < SPAM_WAYS) return false;
    synca::studio.altOn = false;
    for (int i = 0; i < SPAM_WAYS; ++i) {
        auto const& a = g_spam[i];
        if (!a.runs) continue;
        std::string where;
        for (auto const& [at, n] : a.died) where += fmt::format("{}:{} ", at, n);
        note("{} | {:15} lives {:2}/{} | gets {:3.0f}% far | click {:.3f} ms mean {:.2f} most, {} over 2 ms | tick {:.3f} mean {:.2f} most, {} over 2 ms | {:.1f} clicks/s to the game | died at {}", s.name, SPAM_NAMES[i], a.alive, a.runs,
            100.0 * a.reach / a.runs, a.clickMs / std::max(1L, a.clicks), a.clickTop, a.slowClicks, a.tickMs / std::max(1L, a.ticks), a.tickTop, a.slowTicks, a.sent / std::max(0.01, a.secs), where);
        note("{}     RHYTHM {:15} finger: {} | game: {} | {} locked", s.name, SPAM_NAMES[i], a.in.text(), a.out.text(), a.locked);
        std::vector<std::pair<int, std::string>> by;
        for (auto const& [what, n] : a.tinyBy) by.push_back({ n, what });
        std::sort(by.rbegin(), by.rend());
        for (size_t k = 0; k < std::min<size_t>(by.size(), 6); ++k) note("{}     TINY {:15} {}x {}", s.name, SPAM_NAMES[i], by[k].first, by[k].second);
        if (a.gates) note("{}     WAY {} of {} times not through the middle", s.name, a.over, a.gates);
        if (s.get("noclip", 0) > 0.f) {
            std::string at;
            for (auto const& [x, n] : a.hurtAt) at += fmt::format("{}:{} ", x, n);
            note("{}     NOCLIP {} ticks of {} inside something ({:.1f}%), {:.0f} units off the middle on average | at {}", s.name, a.hurt, a.ticks, 100.0 * a.hurt / std::max(1L, a.ticks), a.high / std::max(1L, a.ticks), at);
        }
        if (a.lost || !a.off.empty()) {
            std::string offs;
            for (int o : a.off) offs += fmt::format("{} ", o);
            note("{}     STOP died let go too early {} times | after the stop it flew on for (ticks): {} | {} button changes in that time", s.name, a.lost, offs, a.after);
        }
        if (s.get("learn", 1) > 0.f && i == 6) note("{}     ROW {} | learned {} | last {}", s.name, a.row, synca::spam::learned(), synca::spam::g_learnNote);
        if (!a.note.empty() && s.get("say", 0) > 0.f) note("{}     {}", s.name, a.note);
        for (auto const& w : a.why) note("{}     {}", s.name, w);
    }
    return true;
}
