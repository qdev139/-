#include "engine.hpp"
#include "corridor.hpp"
#include "trigger_plan.hpp"

namespace synca {

    int sliceOf(PlayerObject* p) {
        return static_cast<int>(std::floor(p->getPosition().x / SLICE));
    }

    Spot spotAround(int slice) {
        Spot sum;
        for (int s = slice - 1; s <= slice + 1; ++s) {
            auto it = memory.find(s);
            if (it == memory.end()) {
                continue;
            }
            sum.ok += it->second.ok;
            sum.bad += it->second.bad;
            sum.deaths += it->second.deaths;
            sum.broken += it->second.broken;
            sum.delaySum += it->second.delaySum;
            sum.upOk += it->second.upOk;
            sum.upSum += it->second.upSum;
        }
        return sum;
    }

    std::filesystem::path memoryFile() {

        return synca::compat::saveDir() / "memory" / (memoryKey + "_v3.txt");
    }

    size_t memorySpots() {
        return memory.size();
    }

    namespace {
        int g_lastMemorySave = 0;
    }

    // Written to a temporary file first and moved over the real one only when it is complete, and the last good file is kept as a
    // backup: a crash (or a full disk) in the middle of a save can no longer leave a half-written memory of the level behind.
    void saveMemory() {
        if (!memoryDirty || memoryKey.empty()) {
            return;
        }
        auto file = memoryFile();
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        auto temp = file;
        temp += ".tmp";
        {
            std::ofstream out(temp, std::ios::trunc);
            if (!out) {
                return;
            }
            // marks a complete file even when it holds no spots (old versions skip the line)
            out << "# synca memory v3\n";
            for (auto const& [slice, spot] : memory) {
                out << slice << ' ' << spot.ok << ' ' << spot.bad << ' ' << spot.deaths << ' ' << spot.delaySum << ' ' << spot.last << ' ' << spot.broken << ' ' << spot.upOk << ' ' << spot.upSum << ' ' << spot.upLast << '\n';
            }
            out.flush();
            if (!out) {
                out.close();
                std::filesystem::remove(temp, ec);
                return;
            }
        }
        auto backup = file;
        backup += ".bak";
        if (std::filesystem::exists(file, ec) && std::filesystem::file_size(file, ec) > 0) {
            std::filesystem::copy_file(file, backup, std::filesystem::copy_options::overwrite_existing, ec);
        }
        std::filesystem::rename(temp, file, ec);
        if (ec) {
            std::filesystem::remove(temp, ec);
            return;
        }
        memoryDirty = false;
        g_lastMemorySave = tickCount;
    }

    // saves a dirty memory now and then (every 20 seconds of play), not only every tenth change and when you leave the level
    void memoryAutosave() {
        if (!memoryDirty) {
            return;
        }
        if (g_lastMemorySave > tickCount) g_lastMemorySave = tickCount;   // the tick counter restarted
        if (tickCount - g_lastMemorySave >= st(240 * 20)) {
            saveMemory();
            g_lastMemorySave = tickCount;
        }
    }

    static bool parseMemoryFile(std::filesystem::path const& path, std::unordered_map<int, Spot>& into) {
        std::ifstream in(path);
        if (!in) {
            return false;
        }
        std::string line;
        bool any = false;
        while (std::getline(in, line)) {
            if (line.rfind("# synca memory", 0) == 0) {
                any = true;
                continue;
            }
            std::istringstream fields(line);
            int slice;
            Spot spot;
            if (!(fields >> slice >> spot.ok >> spot.bad >> spot.deaths >> spot.delaySum)) {
                continue;
            }
            fields >> spot.last;
            fields >> spot.broken; // older files have no such column: stays 0
            fields >> spot.upOk >> spot.upSum >> spot.upLast;
            into[slice] = spot;
            any = true;
        }
        return any;
    }

    void loadMemory(GJGameLevel* level) {
        bandsPausedByHand = false;
        frontierBest = 0.f;
        memory.clear();
        memoryDirty = false;
        memoryUpdates = 0;
        pending.active = false;
        memoryKey.clear();
        if (!level) {
            return;
        }
        int id = level->m_levelID.value();
        if (id > 0) {
            memoryKey = fmt::format("level_{}", id);
        }
        else {
            std::string name = level->m_levelName;
            for (auto& c : name) {
                if (!std::isalnum(static_cast<unsigned char>(c))) {
                    c = '_';
                }
            }
            memoryKey = "local_" + name;
        }
        // the file, or the backup of the last good one when the file is missing, empty or broken (a crash while it was written)
        if (!parseMemoryFile(memoryFile(), memory)) {
            auto backup = memoryFile();
            backup += ".bak";
            if (parseMemoryFile(backup, memory)) {
                say("memory: the file was empty or broken, the backup of the last good save was loaded");
                memoryDirty = true;
            }
        }

        std::error_code ec;
        auto written = std::filesystem::last_write_time(memoryFile(), ec);
        if (!ec && std::filesystem::file_time_type::clock::now() - written > std::chrono::hours(12)) {
            for (auto it = memory.begin(); it != memory.end();) {
                auto& s = it->second;
                uint32_t ok = s.ok * 3 / 4;
                s.delaySum = s.ok > 0 ? static_cast<uint32_t>(static_cast<uint64_t>(s.delaySum) * ok / s.ok) : 0;
                uint32_t up = s.upOk * 3 / 4;
                s.upSum = s.upOk > 0 ? static_cast<uint32_t>(static_cast<uint64_t>(s.upSum) * up / s.upOk) : 0;
                s.upOk = up;
                if (up == 0) s.upLast = 0;
                s.ok = ok;
                if (ok == 0) {
                    s.last = 0;
                }
                s.bad = s.bad * 3 / 4;
                s.deaths = s.deaths * 3 / 4;
                s.broken = s.broken * 3 / 4;
                it = (s.ok | s.bad | s.deaths | s.broken) == 0 ? memory.erase(it) : std::next(it);
            }
            memoryDirty = true;
            saveMemory();
        }
        if (!memory.empty()) {
            say("memory: {} spots learned on this level", memory.size());
        }
    }

    void memoryChanged() {
        memoryDirty = true;
        if (++memoryUpdates % 10 == 0) {
            saveMemory();
        }
    }

    void creditPending() {
        if (!pending.active) {
            return;
        }
        pending.active = false;
        if (pending.delay > 0) {
            auto& spot = memory[pending.slice];
            auto delay = static_cast<uint32_t>(std::lround(pending.delay / stepScale()));
            ++spot.ok;
            if (pending.down) {
                spot.delaySum += delay;
                spot.last = delay;
            }
            else {
                ++spot.upOk;
                spot.upSum += delay;
                spot.upLast = delay;
            }
            if (spot.bad > 0) {
                --spot.bad;
            }
            if (spot.broken > 0 && (spot.ok & 1u) == 0) {
                // a save that held: the doubt about this spot fades after every second good one
                --spot.broken;
            }
            memoryChanged();
        }
    }

    // A save promised you would live and you died anyway: the ghost was wrong at this spot. Remembered, and used to be more careful here.
    void memoryBroken(int slice) {
        if (g_p2.active || !buf.learn || memoryKey.empty()) {
            return;
        }
        auto& spot = memory[slice];
        if (spot.broken < 8) {
            ++spot.broken;
        }
        memoryChanged();
    }

    bool memoryDoubts(int slice) {
        if (g_p2.active || !buf.learn) {
            return false;
        }
        return spotAround(slice).broken >= 1;
    }

    void memoryNote(PlayerObject* p1, int delay, bool down) {
        if (g_p2.active) return;
        if (!buf.learn || memoryKey.empty()) {
            return;
        }

        if (pending.active && tickCount - pending.tick >= st(30)) {
            creditPending();
        }
        pending = { true, sliceOf(p1), tickCount, delay, false, down };
    }

    void memoryTick() {
        memoryAutosave();
        if (pending.active && tickCount - pending.tick >= st(OUTCOME_TICKS)) {
            creditPending();
        }
    }

    void memoryDeath() {
        if (!pending.active) {
            return;
        }
        pending.active = false;
        auto& spot = memory[pending.slice];
        ++spot.deaths;
        if (pending.delay > 0) {
            ++spot.bad;
            // do not offer the very delay that just failed as the first guess next attempt
            auto const failed = static_cast<uint32_t>(std::lround(pending.delay / stepScale()));
            for (int s = pending.slice - 1; s <= pending.slice + 1; ++s) {
                auto it = memory.find(s);
                if (it == memory.end()) continue;
                auto& last = pending.down ? it->second.last : it->second.upLast;
                if (last == failed) last = 0;
            }
        }

        if (pending.skipped) {
            int worst = pending.slice;
            for (int s = pending.slice - 1; s <= pending.slice + 1; ++s) {
                auto it = memory.find(s);
                if (it != memory.end() && it->second.bad > memory[worst].bad) {
                    worst = s;
                }
            }
            if (memory[worst].bad > 0) {
                --memory[worst].bad;
            }
            if (!memorySaysSkip(pending.slice)) {
                say("memory: died with the input left alone, saves will be tried here again");
            }
        }
        memoryChanged();
    }

    bool memorySaysSkip(int slice) {
        if (g_p2.active) return false;
        if (!buf.learn) {
            return false;
        }
        auto spot = spotAround(slice);
        // A failed prediction promise is tracked in `broken`, while a death with a
        // delayed input is tracked in `bad`. Both mean the saved route failed, but
        // the same death can update both counters, so use the larger count instead
        // of adding them. After two failed saves with no stronger record of saves
        // that held, stop applying the same bad delay at this spot.
        auto failures = std::max(spot.bad, spot.broken);
        return failures >= 2 && failures > spot.ok;
    }

    // the hold search only gives a spot up when its own promises were broken there again and again (the ghost is wrong at that spot)
    bool holdSpotBroken(int slice) {
        if (g_p2.active || !buf.learn) return false;
        auto spot = spotAround(slice);
        return spot.broken >= 4 && spot.broken > spot.ok * 2;
    }

    int memoryDelay(int slice, bool down) {
        if (g_p2.active) return 0;
        if (!buf.learn) {
            return 0;
        }
        for (int sl : { slice, slice - 1, slice + 1 }) {
            auto it = memory.find(sl);
            if (it == memory.end()) continue;
            if (auto last = down ? it->second.last : it->second.upLast; last > 0) return st(static_cast<int>(last));
        }
        auto spot = spotAround(slice);
        uint32_t n = down ? spot.ok - std::min(spot.ok, spot.upOk) : spot.upOk;
        if (n < 2) {
            return 0;
        }
        return st(static_cast<int>(std::lround(static_cast<double>(down ? spot.delaySum : spot.upSum) / n)));
    }

    float memoryHardestX() {
        uint32_t most = 0;
        int slice = 0;
        for (auto const& [sliceIndex, spot] : memory) {
            if (spot.deaths > most) {
                most = spot.deaths;
                slice = sliceIndex;
            }
        }
        return most >= 3 ? static_cast<float>(slice) * SLICE : -1.f;
    }

    bool memoryRisky(int slice) {
        auto spot = spotAround(slice);
        return spot.deaths >= 3;
    }

    void snapshotObject(GameObject* object) {
        if (!object || buf.simUsed.contains(object)) {
            return;
        }
        buf.simUsed.insert(object);
        ObjSnapshot s { object, object->m_isActivated, nullptr, false, false, false };
        if (auto* effect = typeinfo_cast<EffectGameObject*>(object)) {
            s.effect = effect;
            s.activated = effect->m_activated;
            s.byP1 = effect->m_activatedByPlayer1;
            s.byP2 = effect->m_activatedByPlayer2;
        }
        buf.snapshots.push_back(s);
    }

    void markLevelNodes(PlayLayer* layer) {
        levelMarks.clear();
        auto add = [](CCNode* n) {
            if (n) {
                levelMarks.push_back({ n, n->getChildrenCount() });
            }
        };
        add(layer);
        add(layer->m_objectLayer);
        if (layer->m_aboveShaderObjectLayer != layer->m_objectLayer) {
            add(layer->m_aboveShaderObjectLayer);
        }
        if (layer->m_objectLayer && layer->m_objectLayer->getChildren()) {
            for (auto* child : CCArrayExt<CCNode*>(layer->m_objectLayer->getChildren())) {
                add(child);
            }
        }
    }

    void sweepLevelNodes() {
        for (auto const& m : levelMarks) {
            auto* kids = m.node->getChildren();
            while (kids && kids->count() > m.count) {
                m.node->removeChild(static_cast<CCNode*>(kids->lastObject()), true);
            }
        }
        levelMarks.clear();
    }

    void restoreObjects() {
        sweepLevelNodes();
        // newest first: when one object was saved twice (the macro ghost saves per icon), the oldest state is the one left
        for (auto it = buf.snapshots.rbegin(); it != buf.snapshots.rend(); ++it) {
            auto const& s = *it;
            s.object->m_isActivated = s.isActivated;
            if (s.effect) {
                s.effect->m_activated = s.activated;
                s.effect->m_activatedByPlayer1 = s.byP1;
                s.effect->m_activatedByPlayer2 = s.byP2;
            }
        }
        buf.snapshots.clear();
        buf.simUsed.clear();
        buf.iconUsed[0].clear();
        buf.iconUsed[1].clear();
        buf.orbsUsed.clear();
        buf.simDisabled.clear();
    }

    void advanceGhost(PlayerObject* ghost, float dt) {
        auto a = std::chrono::steady_clock::now();
        corridor::There there(GameManager::get()->m_playLayer, ghost->getPositionX());
        ghost->update(dt);
        profUpdateUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
        ghost->updateRotation(dt);
    }

    // teleport triggers: a ghost that passes one is put where it leads (v1.0.28: looked at in every tick; before, only where blocks were around, and with
    // two icons never)
    static void ghostTriggers(PlayerObject* ghost) {
        static float before[2] = {};
        static int last[2] = { -1, -1 };
        auto const& list = tp::teleports();
        if (!corridor::exact || !buf.portalPredict || list.empty()) return;
        int who = ghost == buf.ghost2;
        float x = ghost->getPositionX();
        if (buf.simTick <= 0 || buf.simTick != last[who] + 1) before[who] = buf.simTick <= 0 && buf.haveStartRects && !who ? buf.realRect1.getMidX() : x;
        last[who] = buf.simTick;
        for (auto it = std::upper_bound(list.begin(), list.end(), static_cast<double>(before[who]), [](double v, tp::Teleport const& t) { return v < t.x; });
             it != list.end() && it->x <= x; ++it) {
            auto at = ghost->getPosition();
            double nx, ny;
            if (!it->trigger || !tp::teleportLanding(*it, at.x, at.y, nx, ny)) continue;
            CCPoint to { static_cast<float>(nx), static_cast<float>(ny) };
            ghost->setPosition(to);
            ghost->m_position = to;
            tp::afterTeleport(*it, ghost);
            ++buf.ghostTeleports;
            break;
        }
        before[who] = ghost->getPositionX();
    }

    void checkGhost(PlayLayer* layer, PlayerObject* ghost, float dt) {
        ghost->m_collisionLogTop->removeAllObjects();
        ghost->m_collisionLogBottom->removeAllObjects();
        ghost->m_collisionLogLeft->removeAllObjects();
        ghost->m_collisionLogRight->removeAllObjects();
        // v1.63.0: the flying parts' floor and ceiling as they are at the GHOST's place, not yours (corridor.hpp); yours is put back at once
        auto yours = corridor::now(layer), there = corridor::at(layer, ghost->getPositionX(), yours);
        if (!corridor::exact) there = { there.y, yours.height, yours.free };
        corridor::put(layer, there);
        // v1.0.28: the game knows its icons by number (1 and 2) and marks an object per number. The ghosts have neither, so both count as number 2: what
        // the first one had used (a portal, a pad, an orb) was used up for the second one too. Each finds its own marks now (restoreObjects puts yours back)
        if (corridor::exact && buf.haveStartRects && buf.ghostDual) {
            bool two = ghost == buf.ghost2;
            for (auto const& s : buf.snapshots) {
                if (s.effect) s.effect->m_activatedByPlayer2 = buf.iconUsed[two].contains(s.object) || (two ? s.byP2 : s.byP1);
            }
        }
        moversDue = true;
        layer->checkCollisions(ghost, dt, false);
        corridor::put(layer, yours);
        ghostTriggers(ghost);
    }

    bool isMode(PlayerObject* p, GameObjectType type) {
        using T = GameObjectType;
        return (type == T::ShipPortal && p->m_isShip) || (type == T::BallPortal && p->m_isBall) || (type == T::UfoPortal && p->m_isBird) ||
            (type == T::WavePortal && p->m_isDart) || (type == T::RobotPortal && p->m_isRobot) || (type == T::SpiderPortal && p->m_isSpider) ||
            (type == T::SwingPortal && p->m_isSwing) ||
            (type == T::CubePortal && !p->m_isShip && !p->m_isBall && !p->m_isBird && !p->m_isDart && !p->m_isRobot && !p->m_isSpider && !p->m_isSwing);
    }

    void setGhostMode(PlayerObject* ghost, GameObjectType type) {
        using T = GameObjectType;
        bool now = isMode(ghost, type);
        if (now) {
            return;
        }
        buf.ghostSwitched = true;
        if (ghost->m_isShip) ghost->toggleFlyMode(false, true);
        if (ghost->m_isBall) ghost->toggleRollMode(false, true);
        if (ghost->m_isBird) ghost->toggleBirdMode(false, true);
        if (ghost->m_isDart) ghost->toggleDartMode(false, true);
        if (ghost->m_isRobot) ghost->toggleRobotMode(false, true);
        if (ghost->m_isSpider) ghost->toggleSpiderMode(false, true);
        if (ghost->m_isSwing) ghost->toggleSwingMode(false, true);
        switch (type) {
            case T::ShipPortal: ghost->toggleFlyMode(true, true); break;
            case T::BallPortal: ghost->toggleRollMode(true, true); break;
            case T::UfoPortal: ghost->toggleBirdMode(true, true); break;
            case T::WavePortal: ghost->toggleDartMode(true, true); break;
            case T::RobotPortal: ghost->toggleRobotMode(true, true); break;
            case T::SpiderPortal: ghost->toggleSpiderMode(true, true); break;
            case T::SwingPortal: ghost->toggleSwingMode(true, true); break;
            default: break;
        }
    }

    bool isFlying(PlayerObject* player) {
        return player->m_isDart || player->m_isBird || player->m_isSwing || player->m_isShip;
    }

    void releaseAutoClicks(int who) {   // 0: both icons, 1 / 2: only that one
        if (buf.auto1 && who != 2) {
            if (!buf.held1 && buf.ghost1) {
                buf.ghost1->releaseButton(PlayerButton::Jump);
            }
            buf.auto1 = false;
        }
        if (buf.auto2 && who != 1) {
            if (!buf.held2 && buf.ghost2) {
                buf.ghost2->releaseButton(PlayerButton::Jump);
            }
            buf.auto2 = false;
        }
    }

}
