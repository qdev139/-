#include "engine.hpp"

namespace synca {

    std::filesystem::path benchFile() {
        return synca::compat::saveDir() / "bench" / (memoryKey + ".txt");
    }

    size_t benchSavedTicks() {
        std::ifstream in(benchFile());
        float x, y, dt;
        size_t ticks = 0;
        if (in >> x >> y >> dt >> ticks) {
            return ticks;
        }
        return 0;
    }

    bool benchLoad(BenchRun& r) {
        std::ifstream in(benchFile());
        size_t ticks = 0, inputs = 0;
        if (!(in >> r.startX >> r.startY >> r.dt >> ticks >> inputs)) {
            return false;
        }
        for (size_t i = 0; i < inputs; ++i) {
            int t, d;
            if (!(in >> t >> d)) {
                return false;
            }
            r.inputs.push_back({ t, d != 0 });
        }
        for (size_t i = 0; i < ticks; ++i) {
            float x, y;
            if (!(in >> x >> y)) {
                return false;
            }
            r.track.push_back({ x, y });
        }
        return !r.track.empty();
    }

    void benchStart(PlayLayer* layer, PlayerObject* p1) {
        benchLive = {};
        benchLive.startX = p1->getPosition().x;
        benchLive.startY = p1->getPosition().y;
        benchLive.dt = buf.tickLength;

        bool fromCheckpoint = layer->m_isPracticeMode && layer->m_checkpointArray && layer->m_checkpointArray->count() > 0;
        benchRecording = !memoryKey.empty() && !fromCheckpoint;
    }

    void benchInput(bool down) {
        if (benchRecording) {
            benchLive.inputs.push_back({ static_cast<int>(benchLive.track.size()), down });
        }
    }

    void benchStep(PlayerObject* p1) {
        if (benchRecording) {
            benchLive.track.push_back(p1->getPosition());
            if (benchLive.track.size() > 200000) {
                benchRecording = false;
            }
        }
    }

    void benchFinish() {
        if (!benchRecording) {
            return;
        }
        benchRecording = false;
        if (benchLive.track.size() < 240 || benchLive.track.size() <= benchBestTicks) {
            return;
        }
        benchBestTicks = benchLive.track.size();
        benchBest = std::move(benchLive);
        benchLive = {};
        benchBestDirty = true;
    }

    void benchFlush() {
        if (!benchBestDirty || memoryKey.empty()) {
            return;
        }
        benchBestDirty = false;
        std::error_code ec;
        std::filesystem::create_directories(benchFile().parent_path(), ec);
        std::ofstream out(benchFile(), std::ios::trunc);
        out << benchBest.startX << ' ' << benchBest.startY << ' ' << benchBest.dt << ' ' << benchBest.track.size() << ' '
            << benchBest.inputs.size() << '\n';
        for (auto const& [t, d] : benchBest.inputs) {
            out << t << ' ' << (d ? 1 : 0) << '\n';
        }
        for (auto const& p : benchBest.track) {
            out << p.x << ' ' << p.y << '\n';
        }
    }

    void benchCheck(PlayLayer* layer, PlayerObject* p1) {
        benchFlush();
        BenchRun r;
        if (!benchLoad(r)) {
            say("run check: no recorded run for this level yet (play one attempt from the start first)");
            return;
        }
        if (std::abs(r.startX - p1->getPosition().x) > 0.5f || std::abs(r.startY - p1->getPosition().y) > 0.5f) {
            say("run check: this attempt doesn't start where the recording did (start from the beginning, no checkpoint)");
            benchPending = true;
            return;
        }
        buf.simulating = true;
        markLevelNodes(layer);
        buf.ghostDied = false;
        buf.ghostHitPortal = false;
        buf.haveRealRect = false;
        buf.harmless.clear();
        buf.orbClick = false;
        buf.retapAt = -1;
        copyState(buf.ghost1, p1);
        buf.held1 = false;
        buf.auto1 = false;
        buf.autoAt1 = -1;
        size_t next = 0;
        int firstOff = -1;
        float maxErr = 0.f;
        int t = 0;
        char const* end = "end of the recording";
        auto clockStart = std::chrono::steady_clock::now();
        for (; t < static_cast<int>(r.track.size()); ++t) {
            while (next < r.inputs.size() && r.inputs[next].first <= t) {
                pressGhost(buf.ghost1, r.inputs[next].second);
                ++next;
            }
            buf.simTick = t;
            advanceGhost(buf.ghost1, r.dt);
            releaseAutoClicks();
            if (!buf.ghostDied) {
                checkGhost(layer, buf.ghost1, r.dt);
            }
            if (buf.ghostDied) {
                end = "the ghost died";
                break;
            }
            if (buf.ghostHitPortal) {
                end = "a mode portal (predictions stop there)";
                break;
            }
            auto g = buf.ghost1->getPosition();
            float err = std::hypot(g.x - r.track[t].x, g.y - r.track[t].y);
            maxErr = std::max(maxErr, err);
            if (err > 3.f && firstOff < 0) {
                firstOff = t;
            }
        }
        restoreObjects();
        buf.ghost1->stopAllActions();
        buf.simulating = false;
        buf.orbClick = buf.assumeOrbs;
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - clockStart).count();
        int matched = firstOff < 0 ? t : firstOff;
        lastBench = fmt::format("{}/{} steps ({:.0f}%) match, stopped at {}", matched, r.track.size(),
            100.0 * matched / r.track.size(), end);
        say("run check: {} | max error {:.1f}u{} | {:.0f} ms", lastBench, maxErr,
            std::abs(r.dt - buf.tickLength) > 1e-4f ? " | recorded at another frame rate" : "", ms);
        std::error_code ec;
        std::filesystem::create_directories(synca::compat::saveDir(), ec);
        std::ofstream(synca::compat::saveDir() / "run-check-results.txt", std::ios::app)
            << Mod::get()->getVersion().toVString() << ' ' << memoryKey << ": " << lastBench << '\n';
    }

    bool pathTrajectoryOn() {
        static int cachedTick = -1000000;
        static bool cached = true;
        if (tickCount != cachedTick) {
            cachedTick = tickCount;
            cached = Mod::get()->getSettingValue<bool>("path-trajectory");
        }
        return cached;
    }

    // TRAJECTORY PATH (v1.46.2, like Mega Hack's trajectory): two lines from where you are, "click now" (green, red if it dies) and
    // "do nothing" (white), each ending in a red cross where it would die. ONE of the two is worked out per refresh (they take turns)
    // and a line is only as long as about 4 ms of ghost on this device, so it never freezes the game. The pink best-run route shows
    // the clicks after that.
    static void drawTrajectory(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int releaseAfter) {
        static std::vector<CCPoint> idle, click;
        static int idleHit = -1, clickHit = -1;
        static bool idleNext = false;
        static int lastTick = -1000000;
        static bool lastHeld = false;
        bool held = buf.appliedInput;
        if (tickCount - lastTick > st(48) || tickCount < lastTick || held != lastHeld) {
            idle.clear();
            click.clear();
        }
        lastHeld = held;
        int ticks = std::min(st(std::clamp(studio.pathHorizon, 60, 480)), std::max(st(24), static_cast<int>(4000.0 / std::max(1.0, usPerGhostTick()))));
        if (idleNext || idle.empty()) {
            buf.skipPress = true;
            idle = recordRun(layer, p1, p2, dual, 0, held, ticks, -1, nullptr, true, &idleHit);
            buf.skipPress = false;
            idleNext = false;
        }
        else {
            click = recordRun(layer, p1, p2, dual, 0, !held, ticks, held ? -1 : releaseAfter, nullptr, true, &clickHit);
            idleNext = true;
        }
        lastTick = tickCount;
        auto line = [](std::vector<CCPoint> const& path, int hit, ccColor4F color) {
            if (path.size() < 2) return;
            size_t end = hit >= 0 ? std::min(path.size(), static_cast<size_t>(hit) + 1) : path.size();
            for (size_t i = 1; i < end; ++i) {
                buf.pathNode->drawSegment(path[i - 1], path[i], 1.5f, { 0.f, 0.f, 0.f, 0.4f });
                buf.pathNode->drawSegment(path[i - 1], path[i], 0.9f, color);
            }
            if (hit >= 0 && end >= 1) {
                CCPoint at = path[end - 1];
                ccColor4F red { 1.f, 0.2f, 0.2f, 1.f };
                buf.pathNode->drawSegment({ at.x - 5.f, at.y - 5.f }, { at.x + 5.f, at.y + 5.f }, 1.2f, red);
                buf.pathNode->drawSegment({ at.x - 5.f, at.y + 5.f }, { at.x + 5.f, at.y - 5.f }, 1.2f, red);
            }
        };
        line(idle, idleHit, { 0.85f, 0.85f, 0.9f, 0.8f });
        line(click, clickHit, clickHit >= 0 ? ccColor4F { 1.f, 0.45f, 0.35f, 0.95f } : ccColor4F { 0.3f, 1.f, 0.45f, 0.95f });
    }

    // GHOST TEST (v1.46.2): 8 idle ghost runs from where you are, timed part by part, to see where the time of a ghost tick goes
    std::string ghostSpeedTest() {
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer || !layer->m_player1 || !buf.ghost1 || layer->m_player1->m_isDead || layer->m_isPlatformer) {
            return "Open a level (a classic one, not platformer), pause it, then press TEST.";
        }
        profAdvanceUs = profUpdateUs = profFilterUs = profOrigUs = profCollideUs = 0.0;
        profObjects = profChecks = 0;
        long ticksBefore = buf.simTicks;
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 8; ++i) {
            buf.skipPress = true;
            SimEnd end;
            simulate(layer, layer->m_player1, nullptr, false, 0, buf.appliedInput, st(120), -1, st(120), &end);
            buf.skipPress = false;
        }
        double totalUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        long ticks = std::max(1L, static_cast<long>(buf.simTicks - ticksBefore));
        double per = totalUs / ticks;
        double upd = profUpdateUs / ticks, rot = (profAdvanceUs - profUpdateUs) / ticks, filt = profFilterUs / ticks, orig = profOrigUs / ticks;
        double coll = profCollideUs / ticks;
        double objs = profChecks > 0 ? static_cast<double>(profObjects) / profChecks : 0.0;
        double rest = std::max(0.0, per - upd - rot - coll);
        std::string mods;
        static constexpr std::pair<char const*, char const*> HOOKERS[] = {
            { "peony.silicate", "Silicate" }, { "absolllute.megahack", "Mega Hack" }, { "eclipse.eclipse-menu", "Eclipse" },
            { "syzzi.click_between_frames", "Click Between Frames" }, { "hiimjustin000.more_icons", "More Icons" },
            { "weebify.separate_dual_icons", "Separate Dual Icons" }, { "afterflow.prsevend", "afterflow" },
            { "c5least.input-buffer", "c5least input-buffer" }, { "c5least.spam-buffer", "c5least spam-buffer" },
            { "khronophobia.inputs_viewer", "Inputs Viewer" },
        };
        for (auto const& [id, name] : HOOKERS) {
            if (Loader::get()->isModLoaded(id)) mods += (mods.empty() ? "" : ", ") + std::string(name);
        }
        if (mods.empty()) mods = "none";
        say("GHOST TEST: {:.1f} us/tick ({} ticks) | update {:.1f} | rotation {:.1f} | collision {:.1f} (Sora filter {:.1f}, game + mods {:.1f}, {:.0f} objects) | rest {:.1f} | mods: {}",
            per, ticks, upd, rot, coll, filt, orig, objs, rest, mods);
        return fmt::format(
            "{:.1f} us per ghost tick ({} ticks; a normal PC: 10-15)\n\n"
            "player update: {:.1f} us\nrotation: {:.1f} us\ncollision check: {:.1f} us\n"
            "   Sora's object filter: {:.1f} us ({:.0f} objects a tick)\n   the game + other mods: {:.1f} us\n"
            "the rest (Sora): {:.1f} us\n\n"
            "Mods loaded that hook the ghost's update or collision:\n{}\n\n"
            "The same line is in the log (F8 COPY LOG).",
            per, ticks, upd, rot, coll, filt, objs, orig, rest, mods);
    }

    void livePath(PlayLayer* layer, PlayerObject* p1) {
        if (!buf.showPath || buf.perfMode || !buf.pathNode || !buf.ghost1 || buf.simulating || p1->m_isDead || layer->m_isPlatformer || pathFollowActive()) {
            return;
        }
        if (tickCount < buf.pathHoldUntil || !buf.queue.empty()) {
            return;
        }
        auto now = std::chrono::steady_clock::now();

        static double lastRouteMs = 0.0;
        double wanted = static_cast<double>(studio.pathRefreshMs) / perfGuardScale();
        wanted = std::max(std::max(wanted, buf.light ? 120.0 : 40.0), lastRouteMs * 12.0);
        auto refreshEvery = std::chrono::milliseconds(std::clamp(static_cast<int>(wanted), 8, 400));
        if (buf.lastPathUpdate.time_since_epoch().count() != 0 && now - buf.lastPathUpdate < refreshEvery) {
            return;
        }
        bool twoPlayer = layer->m_level && layer->m_level->m_twoPlayerMode;
        bool dual = !twoPlayer && layer->m_gameState.m_isDualMode && layer->m_player2;
        auto* p2 = dual ? layer->m_player2 : nullptr;
        bool wave = p1->m_isDart || (p2 && p2->m_isDart);
        bool ship = p1->m_isShip || (p2 && p2->m_isShip);
        bool flyer = isFlying(p1) || (p2 && isFlying(p2));
        bool mini = (p1->m_isDart && p1->m_vehicleSize < 1.f) || (p2 && p2->m_isDart && p2->m_vehicleSize < 1.f);
        bool predictAlt = wave && studio.pathForecast && studioAltActive(p1, p2) &&
            (buf.altDownSampleCount > 0 || buf.altUpSampleCount > 0);
        int horizon = wave ? fullWaveHorizon(mini, predictAlt) : st(flyer ? 48 : std::clamp(buf.groundHorizon, 48, 240));

        int windowTicks = st(combinedTicks(p1, p2));
        if (!wave && !flyer) horizon = std::max(horizon, std::min(st(320), windowTicks + st(110)));
        horizon = std::min(horizon, std::max(st(studio.pathHorizon), std::min(st(320), windowTicks + st(110))));
        // v1.84.8: the idle path is for your eyes: one run of it must fit about 2 ms (at 480 fps a frame is 2 ms). A long wave look-ahead
        // (up to 480 ticks on a dense level) was a 10-40 ms ghost run a moment after a spam ended: the "lag a second after you release"
        // v1.85.4: the Path horizon slider wins: the 2 ms cap only trims what goes past it (it made the path short whatever you set)
        // v1.86.0 PATH TIME BUDGET (after Afterflow's budgeted prediction): one refresh is a fixed job of a few
        // milliseconds. The look-ahead is fitted to that budget with the measured cost of a ghost tick on this
        // device, and the ghost loop cuts any run that still goes over (simulate, PathTimeScope).
        double pathBudgetMs = buf.light ? 1.8 : std::clamp(2.4 + static_cast<double>(studio.pathRefreshMs) * 0.05, 2.4, 5.5);
        int fitTicks = static_cast<int>(pathBudgetMs * 1000.0 / std::max(1.0, usPerGhostTick()));
        horizon = std::min(horizon, std::max(st(48), fitTicks));
        if (wave) horizon = std::min(st(std::clamp(studio.pathHorizon, 24, 480)), std::max(st(48), fitTicks));
        bool down = !buf.appliedInput;
        int releaseAfter = down && !wave && !ship ? holdEstimate() : -1;

        int altDown = predictAlt ? buf.altDownEvery : -1;
        int altUp = predictAlt ? buf.altUpEvery : -1;
        int altPeriod = predictAlt ? (altDown + altUp + 1) / 2 : -1;
        auto downForecast = predictAlt ? alternatePhaseForecast(true) : AlternatePhaseForecast{};
        auto upForecast = predictAlt ? alternatePhaseForecast(false) : AlternatePhaseForecast{};
        AlternatePredictionScope alternatePathScope(altPeriod, altDown, altUp, downForecast, upForecast);

        buf.pathNode->clear();
        drawRealTrail();

        PathTimeScope pathScope(pathBudgetMs);
        auto pathLeft = [&] { return std::max(0.3, pathBudgetMs - pathElapsedMs()); };
        if (pathTrajectoryOn()) {
            auto started = std::chrono::steady_clock::now();
            drawTrajectory(layer, p1, p2, dual, down && !wave && !ship ? holdEstimate() : -1);
            lastRouteMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            buf.lastPathUpdate = std::chrono::steady_clock::now();
            return;
        }

        if (wave && studio.pathOptions && studio.altOn) {
            int optionLook = st(std::clamp(studio.altWaveLook, 8, 64)) + st(16);
            for (int which = 0; which < 2; ++which) {
                int hit = -1;
                auto option = recordRun(layer, p1, p2, dual, 0, which == 0, optionLook, -1, nullptr, true, &hit);
                if (hit >= 0 && hit + 1 < static_cast<int>(option.size())) option.resize(static_cast<size_t>(hit) + 1);
                drawPath(option, 0, which == 0 ? ccColor4F { 0.12f, 0.82f, 1.f, 0.9f } : ccColor4F { 1.f, 0.62f, 0.18f, 0.9f }, hit);
            }
        }

        if (wave && studio.altOn && studio.altDirect && studioAltActive(p1, p2) && spamNow()) {
            auto verdict = judgeWaveEdge(layer, p1, p2, dual, down, {}, 0, 3.0, studio.pathCandidates);
            drawWaveVerdict(layer, p1, p2, dual, verdict, studio.pathCandidates);
            buf.lastPathUpdate = std::chrono::steady_clock::now();
            return;
        }
        if (studio.pathShowIdle || studio.pathShowClick) {

            int maxDelay = st(combinedTicks(p1, p2));
            auto routeStart = std::chrono::steady_clock::now();

            std::vector<CCPoint> shown;
            bool planned = false;
            {
                int routeHorizon = wave ? horizon : std::min(st(ROUTE_LOOK), std::max(horizon, fitTicks));
                double planBudget = std::min(buf.light ? (wave ? 2.0 : 4.0) : (wave ? 4.0 : 7.0), pathLeft());
                auto plan = liveRoute(layer, p1, p2, dual, routeHorizon, planBudget);
                if (plan.reach >= 0) {
                    int hitAt = -1;
                    std::vector<CCPoint> second;
                    shown = recordWaveRoute(layer, p1, p2, dual, plan, routeHorizon, &hitAt, dual ? &second : nullptr);
                    // dual: Player 2's line first (under), then Player 1's (v1.45.0: only Player 1 was drawn)
                    if (second.size() > 1) {
                        drawWaveRoute(second, plan.edges, plan.tapStyle, plan.survives, hitAt < static_cast<int>(second.size()) ? hitAt : -1);
                    }
                    drawWaveRoute(shown, plan.edges, plan.tapStyle, plan.survives, hitAt);
                    planned = true;
                }
            }
            if (!planned) {
                bool heavy = p1->m_isBall || (p2 && p2->m_isBall);
                double chooseBudget = std::min(heavy ? 2.5 : (buf.light ? 2.0 : (maxDelay > st(32) ? 7.0 : 3.5)), pathLeft());
                auto route = chooseRoute(layer, p1, p2, dual, down, horizon, releaseAfter, maxDelay, chooseBudget);
                ccColor4F yellow { 1.f, 0.86f, 0.22f, 0.95f };
                drawPath(route.path, route.idle ? 0 : route.delay, yellow, route.hit);
                if (!route.idle && route.delay == 0 && !route.path.empty()) {
                    neonDisc(buf.pathNode, p1->getPosition(), 3.4f, { 1.f, 1.f, 1.f, 1.f }, 12);
                }
                shown = std::move(route.path);
            }
            lastRouteMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - routeStart).count();
            auto& route = shown;

            if (!route.empty() && levelScan.done) {
                float x0 = route.front().x;
                float x1 = route.back().x;
                for (auto const& [portalX, portalId] : levelScan.portals) {
                    if (portalX < x0 || portalX > x1) continue;
                    CCPoint at = route.back();
                    for (auto const& point : route) {
                        if (point.x >= portalX) { at = point; break; }
                    }
                    neonDisc(buf.pathNode, { portalX, at.y }, 4.2f, neonPremul({ 0.3f, 0.9f, 1.f, 0.95f }), 4);
                }
            }
            if (!wave && !route.empty() && !hazardPts.empty()) {
                float x0 = route.front().x - 20.f;
                float x1 = route.back().x + 20.f;
                auto it = std::lower_bound(hazardPts.begin(), hazardPts.end(), x0, [](CCPoint const& a, float x) { return a.x < x; });
                int drawn = 0;
                for (; it != hazardPts.end() && it->x <= x1 && drawn < 60; ++it) {
                    float nearest = 1000.f;
                    for (size_t i = 0; i < route.size(); i += 3) {
                        nearest = std::min(nearest, std::hypot(it->x - route[i].x, it->y - route[i].y));
                    }
                    if (nearest > 90.f) continue;
                    bool close = nearest < 26.f;
                    neonDisc(buf.pathNode, *it, close ? 3.2f : 2.2f,
                        neonPremul(close ? ccColor4F { 1.f, 0.5f, 0.1f, 0.95f } : ccColor4F { 1.f, 0.95f, 0.55f, 0.6f }), 10);
                    ++drawn;
                }
            }
        }
        buf.lastPathUpdate = std::chrono::steady_clock::now();
    }

    namespace {
        InputEvent* ledgerFind(uint32_t id) {
            if (id == 0) return nullptr;
            for (auto it = inputLedger.rbegin(); it != inputLedger.rend(); ++it) {
                if (it->id == id) return &*it;
            }
            return nullptr;
        }
    }

    // The press / release that handleButton is judging right now gets an entry; queueInput claims it when the edge is delayed.
    void ledgerOpen(bool down, bool p2Side) {
        InputEvent e;
        e.id = ++nextInputEventId;
        e.capturedTick = e.targetTick = tickCount;
        e.down = down;
        e.p2Side = p2Side;
        inputLedger.push_back(e);
        while (inputLedger.size() > 40) inputLedger.pop_front();
        ledgerCurrent = e.id;
        ledgerCurrentDown = down;
    }

    void ledgerClose(bool held) {
        // nobody queued this edge: it went to the game at once, or something else is holding it back
        if (auto* e = ledgerFind(ledgerCurrent)) {
            e->status = held ? 'h' : 'p';
            e->doneTick = tickCount;
        }
        ledgerCurrent = 0;
    }

    void ledgerMark(uint32_t id, char status) {
        if (auto* e = ledgerFind(id)) {
            e->status = status;
            e->doneTick = tickCount;
        }
    }

    std::string ledgerText() {
        if (inputLedger.empty()) {
            return {};
        }
        int counts[128] = {};
        int outOfOrder = 0;
        int lastDone = -1;
        std::string lines;
        for (auto const& e : inputLedger) {
            ++counts[static_cast<unsigned char>(e.status) & 127];
            if (e.status == 'x' || e.status == 'n') {
                if (e.doneTick < lastDone) ++outOfOrder;
                lastDone = e.doneTick;
            }
            char const* what = "?";
            switch (e.status) {
                case 'p': what = "passed to the game at once"; break;
                case 'q': what = "still waiting in the queue"; break;
                case 'x': what = "sent to the game"; break;
                case 'n': what = "sent, the game was already in that state"; break;
                case 'd': what = "DROPPED, the queue was full"; break;
                case 'r': what = "cancelled by a reset (death, pause, restart)"; break;
                case 'h': what = "held back (not by the queue)"; break;
            }
            int wait = e.targetTick - e.capturedTick;
            lines += fmt::format("#{} {} {} at t{}{}{}: {}\n", e.id, e.down ? "press" : "release", e.p2Side ? "(P2 side)" : "(P1 side)", e.capturedTick,
                wait > 0 ? fmt::format(", waited {}t", wait) : std::string(), (e.status == 'x' || e.status == 'n') && e.doneTick - e.targetTick > 0
                    ? fmt::format(" ({}t later than planned)", e.doneTick - e.targetTick) : std::string(), what);
        }
        return fmt::format("---- input ledger: the last {} presses / releases | sent {} | already in that state {} | dropped {} | reset {} | passed at once {} | held {} | out of order {} ----\n",
            inputLedger.size(), counts['x'], counts['n'], counts['d'], counts['r'], counts['p'], counts['h'], outOfOrder) + lines;
    }

    void queueInput(int ticks, bool down) {
        if (!buf.queue.empty()) {
            ticks = std::max(ticks, buf.queue.back().ticksLeft + 1);
        }
        if (buf.queue.size() >= 24) {

            ledgerMark(buf.queue.front().id, 'd');
            buf.queue.pop_front();
            for (size_t i = 0; i < buf.queue.size(); ++i) {
                buf.queue[i].ticksLeft = std::min(buf.queue[i].ticksLeft, static_cast<int>(i));
            }
            ticks = std::max(ticks, static_cast<int>(buf.queue.size()));
        }
        uint32_t id = 0;
        if (ledgerCurrent != 0 && down == ledgerCurrentDown) {
            // this queued edge IS the press / release being judged: remember when it is due
            id = ledgerCurrent;
            if (auto* e = ledgerFind(id)) {
                e->status = 'q';
                e->targetTick = tickCount + ticks;
            }
            ledgerCurrent = 0;
        }
        buf.queue.push_back({ ticks, down, id, tickCount, ticks });
    }

    void noteAlternateResult(AlternateResult result, int delay) {
        altRecent.push_back({ tickCount, result, delay });
        while (altRecent.size() > 8) altRecent.pop_front();
        for (auto* s : { &attemptStats, &sessionStats }) {
            ++s->altEdges;
            switch (result) {
                case AlternateResult::Adjusted:
                    ++s->altAdjusted;
                    s->altDelaySum += delay;
                    break;
                case AlternateResult::NoGain: ++s->altNoGain; break;
                case AlternateResult::MarginRejected: ++s->altMarginRejected; break;
                case AlternateResult::PortalPass: ++s->altPortalPass; break;
            }
        }
    }

    void altDeathReport(float percent) {
        if (!studio.altOn || altRecent.empty() || tickCount - altRecent.back().tick > st(240)) {
            return;
        }
        std::string text;
        for (auto const& edge : altRecent) {
            if (tickCount - edge.tick > st(480)) continue;
            char const* name = edge.result == AlternateResult::Adjusted ? "moved" : edge.result == AlternateResult::NoGain ? "no gain"
                : edge.result == AlternateResult::MarginRejected ? "margin rejected" : "portal pass";
            text += fmt::format(" [{} {}t ago{}]", name, static_cast<int>(std::lround((tickCount - edge.tick) / stepScale())),
                edge.result == AlternateResult::Adjusted ? fmt::format(" +{}t", edge.delay) : std::string());
        }
        say("alt assist death at {:.0f}%:{}", percent, text);
        std::error_code ec;
        std::filesystem::create_directories(synca::compat::saveDir(), ec);
        std::ofstream(synca::compat::saveDir() / "alt-deaths.txt", std::ios::app)
            << memoryKey << " " << fmt::format("{:.0f}%", percent) << text << '\n';
        altRecent.clear();
    }

    void noteSave(PlayLayer* layer, int ticks) {
        int t = static_cast<int>(std::lround(ticks / stepScale()));
        int pct = std::clamp(static_cast<int>(layer->getCurrentPercent()), 0, 100);
        for (auto* s : { &attemptStats, &sessionStats }) {
            ++s->saves;
            s->earlySum += t;
            ++s->savesAt[pct];
        }
        if (studio.funAny) {
            ++fun.saveCount;
            ++fun.attemptSaves;
            fun.earlySum += t;
            fun.verdict = fmt::format("saved +{}t", t);
            fun.verdictTick = tickCount;
            fun.savePcts.push_back(pct);
            while (fun.savePcts.size() > 5) fun.savePcts.pop_front();
            if (studio.fun[16] && !buf.train) {
                funFlash(fmt::format("BUFFERED +{}t", t));
            }
        }

        if (buf.saveDing && !buf.train) {
            FMODAudioEngine::sharedEngine()->playEffect("counter003.ogg");
        }
    }

    void deathSnapshot(PlayLayer* layer, float percent) {
        auto* p1 = layer ? layer->m_player1 : nullptr;
        if (!p1) {
            return;
        }
        std::string last = tickCount - fun.verdictTick < st(480) ? fun.verdict : std::string("no recent click");
        std::string line = fmt::format("{} {:.0f}% | {} {}{} | stage {} | last click: {}", memoryKey.empty() ? std::string("?") : memoryKey, percent,
            scanModeName(studioModeOf(p1)), scanSpeedName(p1->m_playerSpeed), p1->m_isUpsideDown ? " upside-down" : "", stageShortText(), last);
        if (studio.altOn) {
            line += " | " + forecastText();
        }
        std::error_code ec;
        std::filesystem::create_directories(synca::compat::saveDir(), ec);
        std::ofstream(synca::compat::saveDir() / "death-log.txt", std::ios::app) << line << "\n";
    }

    std::string attemptSummary() {
        auto const& a = attemptStats;
        std::string text = fmt::format("{} {} | avg {:.1f}t ({:.2f}f) early", a.saves, buf.train ? (a.saves == 1 ? "early click" : "early clicks")
            : (a.saves == 1 ? "save" : "saves"), static_cast<double>(a.earlySum) / a.saves, a.earlySum * TICK / a.saves);
        if (a.altEdges > 0) {
            text += fmt::format(" | alt {}/{} adjusted", a.altAdjusted, a.altEdges);
        }
        return text;
    }

    void endAttempt() {
        if (attemptStats.saves > 0) {
            ++sessionStats.attempts;
            say("attempt: {}", attemptSummary());
        }
        attemptStats = {};
    }

    bool trainInstead(PlayLayer* layer, int ticks, bool down, char const* what) {
        if (!buf.train) {
            return false;
        }
        noteSave(layer, ticks);
        say("TRAIN {} {}: {}t ({:g}f) early", what, down ? "press" : "release", ticks, ticks * TICK);
        if (buf.hintLabel) {
            buf.hintLabel->setString(fmt::format("{} {:g}f early", down ? "click" : "release", ticks * TICK).c_str());
            buf.hintLabel->stopAllActions();
            buf.hintLabel->setOpacity(230);
            buf.hintLabel->setScale(0.5f);
            buf.hintLabel->runAction(CCSequence::create(CCEaseBackOut::create(CCScaleTo::create(0.12f, 0.6f)), CCDelayTime::create(0.5f),
                CCFadeOut::create(0.4f), nullptr));
        }
        return true;
    }

    std::string profileKey() {
        return memoryKey.empty() ? std::string() : "profile-" + memoryKey;
    }

    void saveProfile() {
        if (!buf.perLevel || profileKey().empty() || !globals.have) {
            return;
        }
        auto v = matjson::Value::object();
        for (auto* key : PROFILE_KEYS) {
            v[key] = Mod::get()->getSettingValue<bool>(key);
        }
        v["setup"] = studioPresetSnapshot();
        Mod::get()->setSavedValue(profileKey(), v);
    }

    void restoreGlobals() {
        if (!globals.have) {
            return;
        }
        auto* mod = Mod::get();
        for (size_t i = 0; i < std::size(PROFILE_KEYS); ++i) {
            mod->setSettingValue<bool>(PROFILE_KEYS[i], globals.values[i]);
        }
        if (!globals.setup.empty()) {
            studioPresetApply(globals.setup, false);
            studioReadSettings();
        }
        globals = {};
        mod->setSavedValue("profile-globals", matjson::Value(nullptr));
        readSettings();
        applyStage();
    }

    void loadProfile() {
        if (!buf.perLevel || profileKey().empty()) {
            return;
        }
        auto* mod = Mod::get();
        globals.have = true;
        globals.values.clear();
        auto backup = matjson::Value::object();
        for (auto* key : PROFILE_KEYS) {
            bool value = mod->getSettingValue<bool>(key);
            globals.values.push_back(value);
            backup[key] = value;
        }
        globals.setup = studioPresetSnapshot();
        backup["setup"] = globals.setup;

        mod->setSavedValue("profile-globals", backup);
        if (!mod->hasSavedValue(profileKey())) {
            return;
        }
        auto v = mod->getSavedValue<matjson::Value>(profileKey());
        if (!v.isObject()) {
            return;
        }
        for (auto* key : PROFILE_KEYS) {
            if (v.contains(key)) {
                mod->setSettingValue<bool>(key, v[key].asBool().unwrapOr(mod->getSettingValue<bool>(key)));
            }
        }
        if (v.contains("setup")) {
            studioPresetApply(v["setup"].asString().unwrapOr(""), false);
            studioReadSettings();
        }
        readSettings();
        applyStage();
        say("level settings loaded: {}", stageText());
    }

    void recoverGlobals() {
        auto* mod = Mod::get();
        if (!mod->hasSavedValue("profile-globals")) {
            return;
        }
        auto v = mod->getSavedValue<matjson::Value>("profile-globals");
        if (!v.isObject()) {
            return;
        }
        for (auto* key : PROFILE_KEYS) {
            if (v.contains(key)) {
                mod->setSettingValue<bool>(key, v[key].asBool().unwrapOr(mod->getSettingValue<bool>(key)));
            }
        }
        if (v.contains("setup")) {
            studioPresetApply(v["setup"].asString().unwrapOr(""), false);
        }
        mod->setSavedValue("profile-globals", matjson::Value(nullptr));
    }

    void refreshHeatmap() {
        auto* layer = GameManager::get()->m_playLayer;
        if (!buf.heatNode || !layer || !layer->m_progressBar) {
            return;
        }
        buf.heatNode->clear();
        float length = layer->m_levelLength;
        if (!buf.heatmap || length <= 0.f) {
            return;
        }
        auto size = layer->m_progressBar->getContentSize();
        uint32_t most = 0;
        for (auto const& [slice, spot] : memory) {
            most = std::max(most, spot.deaths);
        }
        if (most == 0) {
            return;
        }
        for (auto const& [slice, spot] : memory) {
            if (spot.deaths == 0) {
                continue;
            }
            float pct = std::clamp((slice + 0.5f) * SLICE / length, 0.f, 1.f);
            float x = 2.f + pct * (size.width - 4.f);
            float heat = static_cast<float>(spot.deaths) / most;
            buf.heatNode->drawSegment({ x, 2.f }, { x, size.height - 2.f }, 0.7f, { 1.f, 0.35f + 0.3f * (1.f - heat), 0.55f, 0.35f + 0.6f * heat });
        }
    }

    std::string statsText() {
        auto const& s = sessionStats;
        std::string text;
        if (s.saves == 0) {
            text += "No early clicks yet this session.\n";
        }
        else {
            text += fmt::format("<cp>{}</c> {} in <cp>{}</c> attempts, on average <cp>{:.1f}t</c> ({:.2f}f) early.\n",
                s.saves, buf.train ? "early clicks" : "saves", s.attempts, static_cast<double>(s.earlySum) / s.saves, s.earlySum * TICK / s.saves);
            std::vector<std::pair<int, int>> spots(s.savesAt.begin(), s.savesAt.end());
            std::sort(spots.begin(), spots.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
            text += "Most early clicks at:";
            for (size_t i = 0; i < std::min<size_t>(3, spots.size()); ++i) {
                text += fmt::format(" <cy>{}%</c> ({}x)", spots[i].first, spots[i].second);
            }
            text += "\n";
        }
        auto* layer = GameManager::get()->m_playLayer;
        if (layer && layer->m_levelLength > 0.f) {
            std::map<int, uint32_t> deathsAt;
            for (auto const& [slice, spot] : memory) {
                if (spot.deaths > 0) {
                    deathsAt[std::clamp(static_cast<int>((slice + 0.5f) * SLICE / layer->m_levelLength * 100.f), 0, 100)] += spot.deaths;
                }
            }
            std::vector<std::pair<int, uint32_t>> spots(deathsAt.begin(), deathsAt.end());
            std::sort(spots.begin(), spots.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
            if (!spots.empty()) {
                text += "Most deaths at:";
                for (size_t i = 0; i < std::min<size_t>(3, spots.size()); ++i) {
                    text += fmt::format(" <cr>{}%</c> ({}x)", spots[i].first, spots[i].second);
                }
                text += "\n";
            }
        }
        if (!lastBench.empty()) {
            text += "Run check: " + lastBench + "\n";
        }
        return text;
    }

}
