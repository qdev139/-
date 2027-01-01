// THE SHIP BENCH (lab name ship=1 ...; lab.inc includes this): a tight corridor of spikes, flown by the old and the new straight fly and by a
// made-up player with 13 clicks a second, late eyes and shaky fingers.
//   gap = free units between the tips | len ticks | shape 0 flat, 1 steps, 2 a curve, 3 spikes far apart (top and bottom not opposite),
//   4 walls of blocks, 5 a drop through loose pieces (seed) | amp units, every ticks | off = units off the middle at the start | cps, jit (ticks), skill of the player | runs
struct Corr { float from = 0.f, to = 0.f; };
Corr g_corr;
struct Piece { float from, to, mid; bool top, low; };
std::vector<Piece> g_pieces;

float shipMid(Scene const& s, float x) {
    float step = stepOf(static_cast<int>(s.get("speed", 0)));
    float t = (x - g_corr.from) / step, amp = s.get("amp", 20.f), every = s.get("every", 90.f);
    int shape = static_cast<int>(s.get("shape", 0));
    if (shape == 6) return s.get("my", 135.f);   // (a real level, raw=FILE: from sx, sy with the speed sv to end; down / mini / speed as they are there)
    if (t <= 0.f) return 150.f;
    if (shape == 1) {   // up, level, down, level
        float ramp = std::max(1.f, amp / step * 3.f), u = std::fmod(t, 2.f * every);
        float k = u < every ? std::min(1.f, u / ramp) : 1.f - std::min(1.f, (u - every) / ramp);
        return 150.f + amp * k;
    }
    if (shape == 2) return 150.f + amp * std::sin(t / every * 3.14159f);
    if (shape == 5) {   // (between two pieces: straight from one to the other)
        for (size_t i = 0; i < g_pieces.size(); ++i) {
            auto const& a = g_pieces[i];
            if (x <= a.to) {
                if (x >= a.from || !i) return a.mid;
                auto const& b = g_pieces[i - 1];
                return b.mid + (a.mid - b.mid) * (x - b.to) / std::max(1.f, a.from - b.to);
            }
        }
        return g_pieces.empty() ? 150.f : g_pieces.back().mid;
    }
    return 150.f;
}

std::string shipObjects(Scene const& s) {
    int speed = static_cast<int>(s.get("speed", 0)), shape = static_cast<int>(s.get("shape", 0));
    bool real = shape == 6;
    float step = stepOf(speed);
    g_corr = { 60.f + step * 50.f, 60.f + step * (50.f + s.get("len", 480.f)) };
    float half = s.get("gap", 46.f) * 0.5f, by = shape == 3 ? 60.f : shape == 4 ? 30.f : 10.f;
    std::string o = fmt::format("1,31,2,{:.2f},3,{:.2f},kA2,1,kA3,{},kA8,0,kA4,{},kA9,1,kA10,0,kA22,0,kA23,0,kA24,0,kA27,1,kA40,1,kA41,1,kA42,1,kA28,0,kA29,0,kA31,1,"
        "kA32,1,kA36,0,kA43,0,kA44,0,kA45,1,kA33,1,kA34,1,kA35,0,kA37,1,kA38,1,kA39,1,kA19,0,kA26,0,kA20,0,kA21,0,kA11,{};",
        real ? s.get("sx", 60) : 60.f, real ? s.get("sy", 135) : 150.f + s.get("off", 0), s.get("mini", 0) > 0.f ? 1 : 0, speed, s.get("down", 0) > 0.f ? 1 : 0);
    g_pieces.clear();
    if (real) {
        g_corr = { s.get("sx", 60), s.get("end", 1000) };
        g_end = g_corr.to;
        return o;
    }
    if (shape == 5) {
        std::mt19937 dice(static_cast<unsigned>(s.get("seed", 1)) * 7919u);
        auto pick = [&](int a, int b) { return a + static_cast<int>(dice() % static_cast<unsigned>(b - a + 1)); };
        float mid = 150.f, x = g_corr.from;
        while (x < g_corr.to) {
            int blocks = pick(1, 3), hole = pick(0, 3) ? pick(1, 2) : 0, sides = pick(0, 5);
            Piece a { x, x + 30.f * static_cast<float>(blocks), mid, sides != 0, sides != 1 };
            g_pieces.push_back(a);
            bool sharp = dice() % 2u;
            if (sharp) for (float at = x + 5.f; at < a.to; at += 10.f) {
                if (a.top) o += fmt::format("1,8,2,{:.2f},3,{:.2f},6,180;", at, mid + half + 6.f);
                if (a.low) o += fmt::format("1,8,2,{:.2f},3,{:.2f};", at, mid - half - 6.f);
            }
            else for (int i = 0; i < blocks; ++i) {
                float at = x + 15.f + 30.f * static_cast<float>(i);
                if (a.top) o += fmt::format("1,1,2,{:.2f},3,{:.2f};", at, mid + half + 15.f);
                if (a.low) o += fmt::format("1,1,2,{:.2f},3,{:.2f};", at, mid - half - 15.f);
            }
            x = a.to + 30.f * static_cast<float>(hole);
            // (steeper only where there is air to do it in)
            mid = std::clamp(mid + static_cast<float>(pick(-2, 1)) * (hole ? 6.f : 3.f), 60.f, 200.f);
        }
    }
    else for (float x = g_corr.from; x < g_corr.to; x += by) {
        float wall = shape == 4 ? 15.f : 6.f, x2 = shape == 3 ? x + 30.f : x;
        int id = shape == 4 ? 1 : 8;
        // (shape 7: a wide room, walled on both sides, before the gap)
        if (shape == 7 && (x - g_corr.from) / step < s.get("every", 90.f)) wall += s.get("amp", 20.f);
        o += fmt::format("1,{},2,{:.2f},3,{:.2f};", id, x, shipMid(s, x) - half - wall);
        o += fmt::format("1,{},2,{:.2f},3,{:.2f},6,180;", id, x2, shipMid(s, x2) + half + wall);
    }
    g_end = g_corr.to;
    return o;
}

struct ShipRes {
    int runs = 0, alive = 0;
    double off = 0, n = 0, worst = 0, presses = 0, secs = 0, ms = 0, top = 0, ticks = 0, quick = 0;
    std::string row;
};
ShipRes g_ship[5];
bool g_still = false;   // the run never moved (a real level starts a moment after it opens): flown again

// way 0 automatic old, 1 automatic NEW, 2 own clicks without the buffer, 3 own clicks old, 4 own clicks NEW
void shipRun(PlayLayer* l, Scene const& s, int way, int seed) {
    auto& r = g_ship[way];
    bool automatic = way < 2;
    std::mt19937 dice(500u + static_cast<unsigned>(seed));
    auto roll = [&](float a) { return (static_cast<float>(dice() % 2001u) / 1000.f - 1.f) * a; };
    synca::buf.enabled = false;
    l->resetLevel();
    l->m_resumeTimer = 0;
    synca::memory.clear();
    synca::resetYourPresses();
    synca::buf.queue.clear();
    synca::buf.appliedInput = synca::buf.realInput = synca::buf.autoReleased = false;
    synca::buf.sinceInput = 999;
    synca::buf.isPlayer1 = true;
    synca::straight::forget();
    synca::air::ship = static_cast<int>(s.get("airship", 1));
    synca::straight::FALLS = s.get("falls", 1.916f);
    bool guard0 = synca::studio.shipGuard, sf0 = synca::studio.sfOn, normal0 = synca::buf.autoNormalRuns;
    synca::Studio was = synca::studio;   // (room, str, dead, drift, look, high, auto = the settings of the Straight fly page)
    synca::studio.sfRoom = static_cast<int>(s.get("room", static_cast<float>(was.sfRoom)));
    synca::studio.sfStrength = static_cast<int>(s.get("str", static_cast<float>(was.sfStrength)));
    synca::studio.sfDead = static_cast<int>(s.get("dead", static_cast<float>(was.sfDead)));
    synca::studio.sfDrift = static_cast<int>(s.get("drift", static_cast<float>(was.sfDrift)));
    synca::studio.sfLook = static_cast<int>(s.get("look", static_cast<float>(was.sfLook)));
    synca::studio.sfCps = static_cast<int>(s.get("auto", static_cast<float>(was.sfCps)));
    synca::straight::planAhead = static_cast<int>(s.get("plan", 1));
    synca::straight::enterTicks = static_cast<int>(s.get("enter", 24));
    synca::straight::waitMost = static_cast<int>(s.get("wmost", 12));
    synca::straight::lateGuess = static_cast<int>(s.get("guess", 2));
    synca::straight::planLook = static_cast<int>(s.get("plook", 72));
    synca::straight::bothWalls = s.get("walls", 1) > 0.f;
    synca::straight::bridge = static_cast<int>(s.get("bridge", 30));
    synca::straight::oneSide = static_cast<int>(s.get("side", 1));
    synca::studio.shipGuard = automatic;
    synca::studio.sfOn = !automatic;
    synca::buf.autoNormalRuns = true;
    synca::nextOff = (way == 0 || way == 3) && s.get("shape", 0) != 6.f;
    synca::shapes::pastPortals = !(way == 0 || way == 3);   // (old = the look ends at the first portal)
    if (s.get("shape", 0) == 6.f) icon(l)->m_yVelocity = s.get("sv", 0) + roll(s.get("svary", 0));
    synca::buf.enabled = way != 2;
    g_ticks = 0;
    g_out.clear();
    g_record = true;
    float period = 240.f / s.get("cps", 13.f), jit = s.get("jit", 2.f), skill = s.get("skill", 1.f);
    std::deque<std::pair<float, float>> seen;
    int nextDown = 4, nextUp = -1;
    bool trace = s.get("trace", -1) == static_cast<float>(way) && seed == 0;
    bool alive = false;
    g_still = false;
    float from = icon(l)->getPositionX();
    double off = 0, n = 0, worst = 0;
    for (int guard = 0; guard < 4000; ++guard) {
        auto* p = icon(l);
        if (p->m_isDead) break;
        float x = p->getPositionX(), y = p->getPositionY() - 90.f;
        if (guard == 60 && x - from < 5.f) {
            g_still = true;
            break;
        }
        if (x >= g_end) {
            alive = true;
            break;
        }
        Director::setDelta(CCDirector::get(), 1.f / 480.f);
        float d = y - shipMid(s, x);
        if (s.get("shape", 0) == 5.f && x > g_corr.from + 30.f && std::abs(d) > s.get("gap", 46.f) * 0.5f + 10.f) break;   // (around the outside is no way through)
        seen.emplace_back(d, static_cast<float>(p->m_yVelocity));
        if (seen.size() > 22) seen.pop_front();   // (what you see is a tenth of a second old)
        if (trace && g_ticks < 400) note("ship trace t{} x {:.1f} off {:.3f} vy {:.4f} held {} dt {}", g_ticks, x, d, p->m_yVelocity, synca::gameHolds(p), synca::buf.tickLength);
        if (x > g_corr.from + 30.f) {
            off += std::abs(d);
            ++n;
            worst = std::max(worst, static_cast<double>(std::abs(d)));
        }
        if (automatic) {   // (one tap: the level only starts with it)
            if (g_ticks == 4 || g_ticks == 9) send(l, g_ticks == 4, 0.f);
        }
        else {
            if (g_ticks >= nextDown && nextUp < 0) {
                auto [o, v] = seen.front();
                if (p->m_isUpsideDown) o = -o, v = -v;   // (you know the gravity portals)
                float hold = period * std::clamp(0.45f - (o * 0.005f + v * 0.12f) * skill, 0.12f, 0.88f) + roll(jit);
                send(l, true, 0.f);
                nextUp = g_ticks + std::max(2, static_cast<int>(std::lround(hold)));
                nextDown = std::max(nextUp + 2, g_ticks + static_cast<int>(std::lround(period + roll(jit))));
            }
            else if (nextUp >= 0 && g_ticks >= nextUp) {
                send(l, false, 0.f);
                nextUp = -1;
            }
        }
        auto t0 = std::chrono::steady_clock::now();
        tick(l);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        r.ms += ms;
        r.ticks += 1;
        if (g_ticks > 5) r.top = std::max(r.top, ms);
    }
    if (!alive && !g_still && s.get("where", 0) > 0.f && seed < 3) {
        auto* p = icon(l);
        float x = p->getPositionX(), y = p->getPositionY() - 90.f, m = shipMid(s, x);
        note("{} | way {} seed {} dies t{} x {:.0f} ({:.0f}t into it), {:.1f} off, going {:.1f}, middle in 20t {:+.1f}, dead {}, edges {}", s.name, way, seed, g_ticks, x, (x - g_corr.from) / stepOf(static_cast<int>(s.get("speed", 0))),
            y - m, p->m_yVelocity, shipMid(s, x + 26.f) - m, p->m_isDead, g_out.size());
    }
    if (!alive && s.get("why", 0) > 0.f) {   // (the reason of the death is found in the frames after it)
        auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
        while (std::chrono::steady_clock::now() < until) synca::miss::frame(1.f / 60.f);
        for (auto it = synca::exportLines.rbegin(); it != synca::exportLines.rend(); ++it) {
            if (it->find("DEATH ") == std::string::npos || it->find("DEATHS") != std::string::npos) continue;
            note("{} | way {} seed {} at step {} | {}", s.name, way, seed, g_ticks, *it);
            break;
        }
    }
    g_record = false;
    int last = -100;
    for (auto const& [when, down] : g_out) {
        r.presses += down;
        if (when - last < 4) r.quick += 1;
        last = when;
    }
    r.secs += g_ticks / 240.0;
    r.off += off;
    r.n += n;
    r.worst = std::max(r.worst, worst);
    if (!g_still) ++r.runs;
    r.alive += alive;
    if (!g_still) r.row += alive ? (char)83 : (char)120;
    synca::buf.enabled = false;
    synca::nextOff = false;
    synca::shapes::pastPortals = true;
    synca::studio.shipGuard = guard0;
    synca::studio.sfOn = sf0;
    synca::studio.sfRoom = was.sfRoom, synca::studio.sfStrength = was.sfStrength, synca::studio.sfDead = was.sfDead;
    synca::studio.sfDrift = was.sfDrift, synca::studio.sfLook = was.sfLook, synca::studio.sfCps = was.sfCps;
    synca::buf.autoNormalRuns = normal0;
}

bool shipStep(PlayLayer* l, Scene const& s) {
    int runs = static_cast<int>(s.get("runs", 20));
    if (g_series == 0 && g_run == 0) {
        for (auto& r : g_ship) r = {};
        for (auto* o : CCArrayExt<GameObject*>(l->m_objects)) {
            if (o->m_objectID != 8) continue;
            auto b = o->getObjectRect();
            note("{} | first spike x {:.1f} y {:.1f}..{:.1f}, ship box {:.1f}", s.name, b.getMidX(), b.getMinY(), b.getMaxY(), icon(l)->getObjectRect().size.height);
            break;
        }
    }
    int ways = static_cast<int>(s.get("ways", 11111));   // (10101 = only 0, 2 and 4)
    for (int k = 0; k < g_series; ++k) ways /= 10;
    if (ways % 10 && g_run < (g_series < 2 ? 1 : runs)) {   // (the automatic ones have no dice: one run says it all)
        shipRun(l, s, g_series, g_run);
        static int tries = 0;
        if (g_still && ++tries < 300) return false;
        tries = 0;
        ++g_run;
        return false;
    }
    g_run = 0;
    if (++g_series < 5) return false;
    static char const* names[] = { "AUTO old", "AUTO new", "own, no buffer", "own, old", "own, NEW" };
    if (s.get("why", 0) > 0.f) for (auto const& line : synca::exportLines) if (line.find("HINT") != std::string::npos || line.find("DEATHS") != std::string::npos) note("{} | said: {}", s.name, line);
    for (int i = 0; i < 5; ++i) {
        auto const& a = g_ship[i];
        if (!a.runs) continue;
        note("{} | {:14} lives {}/{} | off the middle {:.2f} mean {:.2f} most | {:.1f} clicks/s, {} edges closer than 4t | tick {:.3f} ms mean {:.2f} most | {}", s.name, names[i],
            a.alive, a.runs, a.off / std::max(1.0, a.n), a.worst, a.presses / std::max(0.01, a.secs), a.quick, a.ms / std::max(1.0, a.ticks), a.top, a.row);
    }
    return true;
}
