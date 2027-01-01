// THE LATE CLICK BENCH (lab NAME rescue=1 wave=1 ...): one press comes 1, 2, 3 ... ticks later than the last tick that lives, first without the
// late click rescue, then with it (the buffer stays off). It writes down which ones live, how far the icon moves in one tick (in normal wave ticks:
// a jump shows at once) and what the press costs.   pic=1 the owner's picture | test = the press | limit ticks | budget ms | past ticks
    std::string pictureObjects(float step, float rise, float tight) {
        auto ticks = [&](float units) { return static_cast<int>(std::lround(units / rise)); };
        int up = WAVE_START + ticks(113.f), turn = up + ticks(52.5f);
        g_edges = { WAVE_START, up, turn, turn + ticks(55.5f) };
        g_end = step * static_cast<float>(g_edges[3] + 5);
        float flat = 0.3f * step / rise;
        std::string o;
        float peak = step * static_cast<float>(up);
        auto put = [&](int id, float px, float py, int rot = 0) {   // (pixels of the picture: a block is 100 wide)
            o += fmt::format("1,{},2,{:.2f},3,{:.2f}{};", id, peak + (px - 215.f) * flat, (700.f - py) * 0.3f + (py > 350.f ? tight : 0.f), rot ? ",6,180" : "");
        };
        for (float y : { 25.f, 125.f, 225.f }) put(1, 310.f, y);
        put(1, 411.f, 225.f);
        put(39, 310.f, 298.f, 180);
        put(39, 411.f, 298.f, 180);
        for (float y : { 475.f, 575.f, 675.f }) {   // (down to the ground: no way under it)
            put(1, 613.f, y);
            put(1, 512.f, y);
        }
        put(39, 512.f, 402.f);
        put(39, 613.f, 402.f);
        return o;
    }

    struct LateTry {
        bool alive = false;
        double ms = 0.0;
        float most = 0.f;   // the biggest step up or down of one tick, 1 = the wave's own
    };
    LateTry lateAttempt(PlayLayer* l, Scene const& s, int when, bool rescue) {
        LateTry out;
        std::string row;
        auto& set = synca::late::settings;
        set.rescue = rescue;
        set.show = false;
        set.budgetMs = static_cast<int>(s.get("budget", 10));
        set.maxLimit = set.limit[4] = static_cast<int>(s.get("limit", 16));
        set.pastDeath = static_cast<int>(s.get("past", 14));
        bool buffer = s.get("buffer", 0) > 0.f;   // (the rescue needs the buffer switched on or set aside by a macro)
        synca::buf.enabled = buffer;
        synca::buf.suspended = !buffer;
        synca::memory.clear();
        synca::waveRhythmForget();
        synca::resetYourPresses();
        synca::buf.queue.clear();
        synca::buf.appliedInput = synca::buf.realInput = false;
        synca::buf.sinceInput = 999;
        l->resetLevel();
        l->m_resumeTimer = 0;
        g_ticks = 0;
        size_t test = static_cast<size_t>(s.get("test", 2)), next = 0;
        float own = stepOf(static_cast<int>(s.get("speed", 0))) * (s.get("mini", 0) > 0.f ? 2.f : 1.f), y = 0.f;
        for (int guard = 0; guard < 2400; ++guard) {
            auto* p = icon(l);
            if (p->m_isDead) break;
            if (p->getPositionX() >= g_end) {
                out.alive = true;
                break;
            }
            if (g_ticks > WAVE_START + 2) out.most = std::max(out.most, std::abs(p->getPositionY() - y) / own);
            y = p->getPositionY();
            if (g_ticks == 3) send(l, false, 0.f);   // (a try that ended in a death left the button down)
            if (g_ticks == g_edges[1] && y < 40.f) note("{} | NOT STARTED: the first press did nothing", s.name);
            Director::setDelta(CCDirector::get(), 1.f / 480.f);
            // (switching the rescue on puts the buffer back on by itself)
            synca::buf.enabled = buffer;
            synca::buf.suspended = !buffer;
            while (next < g_edges.size() && (next == test ? when : g_edges[next]) <= g_ticks) {
                bool down = next % 2 == 0;
                auto t0 = std::chrono::steady_clock::now();
                send(l, down, 0.f);
                if (next == test) out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                ++next;
            }
            if (s.get("trace", 0) > 0.f && g_ticks >= g_edges[1] - 2 && g_ticks % 4 == 0) row += fmt::format(" {}:{:.0f},{:.0f}{}", g_ticks, p->getPositionX(), y, synca::gameHolds(p) ? "^" : "v");
            tick(l);
        }
        if (s.get("trace", 0) > 0.f) note("{} | press {} rescue {} -> {} at t{} x {:.0f} y {:.0f} noclip {} |{}", s.name, when, rescue, out.alive ? "lives" : "dies", g_ticks, icon(l)->getPositionX(), icon(l)->getPositionY(), synca::buf.suspended, row);
        set.rescue = false;
        synca::buf.enabled = synca::buf.suspended = false;
        return out;
    }

    void lateBench(PlayLayer* l, Scene const& s) {
        int edge = g_edges[static_cast<size_t>(s.get("test", 2))], last = -1, first = -1;
        if (s.get("trace", 0) > 0.f) {
            for (bool rescue : { false, false, false, true, false, true }) lateAttempt(l, s, edge + static_cast<int>(s.get("trace", 0)), rescue);
            return;
        }
        for (int k = edge - 20; k <= edge + 8; ++k) {
            if (!lateAttempt(l, s, k, false).alive) continue;
            if (first < 0) first = k;
            last = k;
        }
        if (last < 0) {
            note("{} | no press tick lives: not a test", s.name);
            return;
        }
        int lost = 0, touched = 0, saved = 0;
        double worst = 0.0, calm = 0.0;
        float most = 0.f;
        std::string row;
        for (int k = first; k <= last; ++k) {
            bool was = lateAttempt(l, s, k, false).alive;
            auto t = lateAttempt(l, s, k, true);
            calm = std::max(calm, t.ms);
            if (was && !t.alive) ++lost;
            if (was && t.most > 1.05f) ++touched;
        }
        int dead = 0;
        for (int k = 1; k <= 20; ++k) {
            if (lateAttempt(l, s, last + k, false).alive) {   // (not late at all)
                row += '-';
                continue;
            }
            ++dead;
            auto t = lateAttempt(l, s, last + k, true);
            worst = std::max(worst, t.ms);
            row += t.alive ? 'O' : '.';
            if (!t.alive) continue;
            ++saved;
            most = std::max(most, t.most);
        }
        note("{} | LATE window {} ticks | late 1..20 saved {} of {} {} | good presses lost {} changed {} | most in one tick {:.1f} | {:.2f} ms worst, {:.2f} a good press", s.name, last - first + 1, saved, dead, row,
            lost, touched, most, worst, calm);
    }