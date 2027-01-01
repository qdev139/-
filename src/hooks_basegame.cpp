#include "corridor.hpp"
#include "click_stats.hpp"
#include "clicksync.hpp"
#include "macro_guide.hpp"
#include "macro_session.hpp"
#include "engine.hpp"
#include "practice_fix.hpp"
#include "macro.hpp"
#include "late_save.hpp"
#include "death_log.hpp"
#include "miss_meter.hpp"
#include "stepper.hpp"
#include "trigger_plan.hpp"

using namespace synca;

namespace {
    void keyAction(int action) {
        auto* layer = GameManager::get()->m_playLayer;

        if (action == 1) {
            // the menu key first gets you out of the welcome slides / intro (they swallow every click), then it opens the menu
            dismissSyncaOverlays();
            if (layer && !layer->m_isPaused) {
                layer->pauseGame(true);
            }
            openMenu();
            return;
        }
        // The stage key (6 by default), the wave direct key (5), the toggle and the forget key also fire while you TYPE a number
        // into a box of the menu (a 16 pressed the stage key and left the buffer off, a 25 switched the wave buffer off until the
        // game was restarted). While the menu is open they do nothing; the menu has its own stage arrows. Panic still works.
        if (menuIsOpen() && (action == 0 || action == 5 || action == 6 || action == 8)) {
            return;
        }
        if (!layer) {
            return;
        }
        switch (action) {
            case 0:
                cycleStage();
                break;
            case 2:
                exportConsole();
                break;
            case 3:
                buf.panelOpen = !buf.panelOpen;
                refreshPanel();
                break;
            case 6:
                studioToggle();
                break;
            case 7:
                studioPanic();
                break;
            case 5:
                memory.clear();
                pending.active = false;
                memoryDirty = true;
                saveMemory();
                say("memory for this level cleared");
                break;
            case 8:
                buf.waveDirectSpam = !buf.waveDirectSpam;
                resetPending();
                say("wave direct input {}", buf.waveDirectSpam ? "on (buffer bypassed)" : "off");
                notify(buf.waveDirectSpam ? "Wave direct input ON: no buffer in the wave" : "Wave direct input off",
                    buf.waveDirectSpam ? NotificationIcon::Warning : NotificationIcon::Success);
                break;
        }
    }

    void setupKeybinds() {
        // (the place of a key is its action's number; 4 was the path view)
        char const* binds[] = { "bind-stage", "bind-menu", "bind-export", "bind-console", nullptr, "bind-forget",
            "bind-toggle", "bind-panic", "bind-wave-direct" };
        for (int i = 0; i < static_cast<int>(std::size(binds)); ++i) {
            if (!binds[i]) continue;
            listenForKeybindSettingPresses(binds[i], [i](Keybind const&, bool down, bool repeat, double) {
                if (down && !repeat) {
                    keyAction(i);
                }
                return false;
            });
        }
    }

}

$on_mod(Loaded) {
    setupKeybinds();
}

static bool tpsDriving = false;
static double tpsCarry = 0.0;

class $modify(BufBaseGameLayer, GJBaseGameLayer) {
    void update(float dt) {
        // FRAME STEPPER: the level stands still; each step key press runs exactly one physics step
        if (macro::stepper && !tpsDriving && typeinfo_cast<PlayLayer*>(this)) {
            stepper::frame(static_cast<PlayLayer*>(static_cast<GJBaseGameLayer*>(this)), dt);
            if (macro::stepRequests <= 0) {
                return;
            }
            --macro::stepRequests;
            tpsDriving = true;
            GJBaseGameLayer::update(1.f / static_cast<float>(std::max(240, buf.tps)));
            tpsDriving = false;
            if (auto* layer = typeinfo_cast<PlayLayer*>(this)) macro::refreshStepperHud(layer);
            return;
        }
        if (!tpsDriving && typeinfo_cast<PlayLayer*>(this)) dt = sched::evenFrame(dt);   // (delta-time normalization; the same time back when it is off)
        int tps = buf.tps;
        if (tps <= 240 || tpsDriving || !typeinfo_cast<PlayLayer*>(this)) {
            GJBaseGameLayer::update(dt);
            return;
        }
        double step = 1.0 / tps;
        tpsCarry += dt;
        int steps = static_cast<int>(tpsCarry / step);
        int cap = std::max(1, tps / 15);
        if (steps > cap) {
            steps = cap;
            tpsCarry = 0.0;
        }
        else {
            tpsCarry -= steps * step;
        }
        tpsDriving = true;
        for (int i = 0; i < steps; ++i) {
            GJBaseGameLayer::update(static_cast<float>(step));
        }
        tpsDriving = false;
    }

    double getModifiedDelta(float dt) {
        if (!tpsDriving) {
            return GJBaseGameLayer::getModifiedDelta(dt);
        }
        m_extraDelta = 0.0;
        if (m_resumeTimer > 0) {
            --m_resumeTimer;
            return 0.0;
        }
        return dt;
    }

    static void onModify(auto& self) {
        (void)self.setHookPriority("GJBaseGameLayer::canBeActivatedByPlayer", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::handleButton", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::collisionCheckObjects", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::playerTouchedRing", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::flipGravity", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::gameEventTriggered", HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::playerWillSwitchMode", HOOK_PRIORITY);
    }

    bool canBeActivatedByPlayer(PlayerObject* player, EffectGameObject* object) {
        if (buf.simulating) {
            if (!buf.smart || !isGhost(player) || !object) {
                return false;
            }

            if (typeinfo_cast<RingObject*>(object)) {
                if (corridor::exact && buf.haveStartRects ? buf.iconUsed[player == buf.ghost2].contains(object) : buf.orbsUsed.contains(object)) {
                    return false;
                }
                snapshotObject(object);
                return true;
            }
            if (corridor::exact && buf.haveStartRects) {
                if (!buf.iconUsed[player == buf.ghost2].insert(object).second) return false;
            }
            else if (buf.simUsed.contains(object)) {
                return false;
            }
            snapshotObject(object);
            return true;
        }
        return GJBaseGameLayer::canBeActivatedByPlayer(player, object);
    }

    void collisionCheckObjects(PlayerObject* player, gd::vector<GameObject*>* objects, int objectCount, float dt) {
        if (!buf.simulating) {

            if ((buf.predictMovers || buf.avoidMovers) && levelScan.moving > 0 && objects) {
                static int feedCounter = 0;
                auto* playLayer = GameManager::get()->m_playLayer;
                if (++feedCounter >= 4 && playLayer && player == playLayer->m_player1) {
                    feedCounter = 0;
                    int added = 0;
                    for (int i = 0; i < objectCount && added < 160; ++i) {
                        auto* object = (*objects)[i];
                        if (!object) {
                            continue;
                        }
                        auto type = static_cast<unsigned>(object->m_objectType);
                        uint64_t bit = type < 64 ? (1ull << type) : 0;
                        if (!(COLLIDING_TYPES & bit)) {
                            continue;
                        }
                        auto [slot, isNew] = watched.try_emplace(object,
                            Watched { object->m_positionX, object->m_positionY, -MOVER_TICKS });
                        if (isNew) {
                            slot->second.rot = object->getRotation();
                            ++added;
                        }
                    }
                }
            }
            GJBaseGameLayer::collisionCheckObjects(player, objects, objectCount, dt);
            return;
        }
        // v1.76.3 (M2) TELEPORT TRIGGERS: the ghost passing a teleport trigger's x is put where the trigger sends you (the level's
        // triggers do not run for a ghost)
        if (!corridor::exact && buf.portalPredict && !tp::teleports().empty()) {
            static float prevX = 0.f;
            static PlayerObject* prevPlayer = nullptr;
            static int prevTick = -1;
            float x = player->getPositionX();
            if (player != prevPlayer || buf.simTick <= 1 || buf.simTick < prevTick) prevX = x;
            prevPlayer = player;
            prevTick = buf.simTick;
            if (x > prevX) {
                auto const& list = tp::teleports();
                auto it = std::upper_bound(list.begin(), list.end(), static_cast<double>(prevX), [](double v, tp::Teleport const& t) { return v < t.x; });
                for (; it != list.end() && it->x <= x; ++it) {
                    if (!it->trigger) continue;
                    double nx, ny;
                    CCPoint at = player->getPosition();
                    if (!tp::teleportLanding(*it, at.x, at.y, nx, ny)) continue;
                    CCPoint to { static_cast<float>(nx), static_cast<float>(ny) };
                    player->setPosition(to);
                    player->m_position = to;
                    ++buf.ghostTeleports;
                    break;
                }
            }
            prevX = player->getPositionX();
        }
        auto profStart = std::chrono::steady_clock::now();
        profObjects += objectCount;
        ++profChecks;
        static gd::vector<GameObject*> relevant;
        relevant.clear();
        if (static_cast<int>(relevant.capacity()) < objectCount) {
            relevant.reserve(objectCount);
        }

        uint64_t keep = buf.smart ? (COLLIDING_TYPES | INTERACT_TYPES) : COLLIDING_TYPES;
        bool haveRect = false;
        CCRect ghostRect;
        auto& list = *objects;
        for (int i = 0; i < objectCount; ++i) {
            auto* object = list[i];
            if (!object) {
                continue;
            }
            auto type = static_cast<unsigned>(object->m_objectType);
            uint64_t bit = type < 64 ? (1ull << type) : 0;
            // v1.76.2: the SPECIAL BLOCKS (D: the wave may touch blocks, H: cube / robot / spider may hit a block's underside, J: no auto
            // jump, S: stops dash orbs, F: gravity flip on a block's underside) were filtered out of the ghost's collisions, so the ghost
            // died where the real player lives (a wave touching a block inside a D block). They go to the game's own collision code now.
            // By id only (D 1755, J 1813, S 1829, H 1859): other modifiers can be touch triggers, which must never fire from a ghost.
            if (int sid = object->m_objectID; (sid == 1755 || sid == 1813 || sid == 1829 || sid == 1859) && !(keep & bit)) {
                relevant.push_back(object);
                continue;
            }
            if (keep & bit) {
                // v1.0.28: a gravity portal or a gravity / spider pad you are in already has done its work on YOU. The ghost used it once more: a green
                // portal turned it back, and it went on upside down
                if (corridor::exact && buf.haveStartRects && (USED_ONCE_TYPES & bit) &&
                    object->getObjectRect().intersectsRect(player == buf.ghost2 && buf.realRect2.size.width > 0.f ? buf.realRect2 : buf.realRect1)) {
                    // (only if it really has: one you touch from this very tick on still turns you)
                    auto* effect = typeinfo_cast<EffectGameObject*>(object);
                    if (!effect || effect->m_isMultiActivate || object->hasBeenActivatedByPlayer(player == buf.ghost2 ? this->m_player2 : this->m_player1)) continue;
                }

                if (!buf.simDisabled.empty() && buf.simDisabled.contains(object)) {
                    continue;
                }
                // A ROUND hazard (a saw) is never harmless: its bounding box is a square, so a wave skimming a saw overlaps that
                // square almost always, and the ghost used to fly through the blade for the whole prediction (the plan looked safe,
                // the real wave died on the saw). Only square hazards (a spike that follows you) get the grace below.
                if (buf.haveRealRect && (bit & HAZARD_TYPES) && !(object->m_objectRadius > 0.f)) {
                    if (!buf.harmless.empty() && buf.harmless.contains(object)) {
                        // A hazard that overlapped you when the click was made is only harmless while the ghost still
                        // overlaps it (a spike that follows you, noclip). Once the ghost has LEFT it, touching it again
                        // is a real hit: a wave skimming a spike along a wall used to fly through that spike for the
                        // whole run, so the plan looked safe and the real wave died on it.
                        if (!haveRect) {
                            ghostRect = player->getObjectRect();
                            haveRect = true;
                        }
                        if (ghostRect.intersectsRect(object->getObjectRect())) {
                            continue;
                        }
                        buf.harmless.erase(object);
                    }
                    else if (buf.simTick <= 1) {
                        auto const& r = object->getObjectRect();
                        if (r.intersectsRect(buf.realRect1) || r.intersectsRect(buf.realRect2)) {
                            buf.harmless.insert(object);
                            continue;
                        }
                    }
                }
                relevant.push_back(object);
                if (buf.trackMovers && (COLLIDING_TYPES & bit)) {
                    watchObject(object);
                }
                continue;
            }
            if (!buf.smart) {
                continue;
            }
            bool stop = (STOP_TYPES & bit) != 0;
            bool size = (SIZE_TYPES & bit) != 0;
            float speed = (stop || size) ? 0.f : speedPortalValue(object->m_objectID);
            if (!stop && !size && speed <= 0.f) {
                continue;
            }
            if (!haveRect) {
                ghostRect = player->getObjectRect();
                haveRect = true;
            }
            if (ghostRect.intersectsRect(object->getObjectRect())) {
                if (stop) {
                    bool const own = corridor::exact && buf.haveStartRects;
                    int const who = player == buf.ghost2 ? 1 : 0;
                    if (own && buf.portalUsed[who].contains(object)) continue;
                    auto take = [&] {
                        if (own) {
                            buf.portalUsed[who].insert(object);
                            buf.ghostNoTape = true;
                        }
                        else buf.harmless.insert(object);
                    };

                    if (buf.harmless.contains(object)) {
                        continue;
                    }
                    auto const& r = object->getObjectRect();
                    // (v1.0.28: a portal you already touch, but that the game has not used yet, still counts for the ghost)
                    bool const unused = corridor::exact && ((MODE_TYPES & bit) || object->m_objectType == GameObjectType::DualPortal || object->m_objectType == GameObjectType::SoloPortal) &&
                        !object->hasBeenActivatedByPlayer(player == buf.ghost2 ? this->m_player2 : this->m_player1);
                    if (!unused && buf.haveStartRects && buf.simTick <= 1 && object->m_objectType != GameObjectType::TeleportOrb &&
                        (own ? r.intersectsRect(who ? buf.realRect2 : buf.realRect1) : r.intersectsRect(buf.realRect1) || r.intersectsRect(buf.realRect2))) {
                        if (own) buf.portalUsed[who].insert(object);
                        else buf.harmless.insert(object);
                        continue;
                    }

                    // v1.76.3 (M2) TELEPORT PORTALS: the ghost goes through (it used to stop there: "a portal ahead is not simulated");
                    // it lands where the real game put you at this portal before (or with the offset kept, the first time)
                    if (buf.portalPredict && object->m_objectType == GameObjectType::TeleportPortal) {
                        if (auto const* t = tp::teleportNear(object->m_positionX, object->m_positionY, 1.0); t && !t->trigger) {
                            double nx, ny;
                            CCPoint at = player->getPosition();
                            if (tp::teleportLanding(*t, at.x, at.y, nx, ny)) {
                                CCPoint to { static_cast<float>(nx), static_cast<float>(ny) };
                                player->setPosition(to);
                                player->m_position = to;
                                if (corridor::exact) tp::afterTeleport(*t, player);
                                else if (t->gravity == 1) player->m_isUpsideDown = false;
                                else if (t->gravity == 2) player->m_isUpsideDown = true;
                                else if (t->gravity == 3) player->m_isUpsideDown = !player->m_isUpsideDown;
                                take();
                                ++buf.ghostTeleports;
                                continue;
                            }
                        }
                    }
                    bool const dualPortal = object->m_objectType == GameObjectType::DualPortal;
                    if (buf.ghostDualOk && (dualPortal || object->m_objectType == GameObjectType::SoloPortal)) {
                        take();
                        if (dualPortal != buf.ghostDual && !buf.ghostDualTo) {   // (two at once: the first one counts)
                            buf.ghostDualTo = dualPortal ? 1 : 2;
                            buf.ghostDualBy = player;
                            buf.ghostPortal = object;
                        }
                        continue;
                    }
                    if (buf.portalPredict && buf.fullState && (MODE_TYPES & bit) && buf.haveStartRects && corridor::exact) {
                        auto* play = typeinfo_cast<PlayLayer*>(static_cast<GJBaseGameLayer*>(this));
                        auto* other = buf.ghostDual ? (player == buf.ghost2 ? buf.ghost1 : buf.ghost2) : nullptr;
                        buf.ghostLastPortal = object;
                        // (both the same gamemode in a dual: they fall opposite ways)
                        if (other && !this->m_isPlatformer && isMode(other, object->m_objectType)) player->flipGravity(!other->m_isUpsideDown, true);
                        setGhostMode(player, object->m_objectType);
                        bool ground = object->m_objectType != GameObjectType::CubePortal && object->m_objectType != GameObjectType::RobotPortal;
                        if (other) {
                            float height = corridor::heightOf(object->m_objectType);
                            if (height < 270.f) height = 270.f;
                            corridor::ghostGround(play, player->getPositionX(), buf.ghostDualPortal ? buf.ghostDualPortal : object, std::max(height, corridor::heightOf(other)), true);
                        }
                        else if (ground) corridor::ghostGround(play, player->getPositionX(), object, corridor::heightOf(object->m_objectType));
                        take();
                        continue;
                    }
                    if (buf.portalPredict && buf.fullState && (MODE_TYPES & bit)) {
                        // v1.77.2: the flying part after it gets its floor and ceiling (a part you never played had none: the ship was pinned)
                        auto* play = typeinfo_cast<PlayLayer*>(static_cast<GJBaseGameLayer*>(this));
                        if (!corridor::exact) corridor::ghostPortal(play, object->getPositionX(), object->getPositionY(), object->m_objectType);
                        else if (object->m_objectType != GameObjectType::CubePortal && object->m_objectType != GameObjectType::RobotPortal)
                            corridor::ghostGround(play, player->getPositionX(), object, corridor::heightOf(object->m_objectType));
                        setGhostMode(player, object->m_objectType);
                        buf.harmless.insert(object);
                        continue;
                    }
                    buf.ghostHitPortal = true;
                    buf.ghostPortal = object;
                }
                else if (size) {
                    bool mini = object->m_objectType == GameObjectType::MiniSizePortal;
                    if ((player->m_vehicleSize < 1.f) != mini) {
                        player->togglePlayerScale(mini, true);
                    }
                }
                else if (corridor::exact) {
                    // (every speed has its own multiplier as well: without it the ghost was up to 3 % too slow or too fast from there on)
                    player->updateTimeMod(speed, true);
                    if (buf.ghostDual && buf.haveStartRects) (player == buf.ghost2 ? buf.ghost1 : buf.ghost2)->updateTimeMod(speed, true);   // (both icons)
                }
                else {
                    player->m_playerSpeed = speed;
                }
            }
        }
        // (the game calls this once for every section around the icon, a dozen times a tick: the moving objects belong to the first call only)
        if (buf.predictMovers && !movers.empty() && (moversDue || !moversOnce || nextOff)) {
            moversDue = false;

            float ghostX = player->getPosition().x;
            for (auto const& mover : movers) {
                auto* object = mover.object;
                if (!object || std::abs(object->m_positionX - ghostX) > (nextOff ? 420.0 : 250.0)) {
                    continue;
                }
                auto type = static_cast<unsigned>(object->m_objectType);
                uint64_t bit = type < 64 ? (1ull << type) : 0;
                if (!((nextOff ? COLLIDING_TYPES : keep) & bit)) {
                    continue;
                }
                if (!buf.simDisabled.empty() && buf.simDisabled.contains(object)) {
                    continue;
                }
                if (!buf.harmless.empty() && buf.harmless.contains(object)) {
                    continue;
                }
                if (std::find(relevant.begin(), relevant.end(), object) != relevant.end()) {
                    continue;
                }
                relevant.push_back(object);
                if (buf.trackMovers && (COLLIDING_TYPES & bit)) {
                    watchObject(object);
                }
            }
        }
        auto profMid = std::chrono::steady_clock::now();
        profFilterUs += std::chrono::duration<double, std::micro>(profMid - profStart).count();
        GJBaseGameLayer::collisionCheckObjects(player, &relevant, static_cast<int>(relevant.size()), dt);
        profOrigUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - profMid).count();
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        // a macro that plays owns the button: your own clicks are left out (its own inputs come in with buf.injecting set)
        if (!buf.simulating && button == 1 && !buf.injecting && mc::blocksInput() && typeinfo_cast<PlayLayer*>(this)) {
            return;
        }
        if (!buf.simulating && button == 1 && !buf.injecting) {
            if (auto* play = typeinfo_cast<PlayLayer*>(this)) {
                sched::noteRaw(down);   // v1.76.3 (M3): your click, stamped (tick + fraction)
                clicksync::onRaw(down, !isPlayer1);
                clickstats::onRaw(play, down, !isPlayer1);
                miss::onRaw(play, down, isPlayer1);
                deaths::onRaw(play, down, isPlayer1);
                mc::onRawInput(play, down, isPlayer1);
                // the click guide's SNAP holds an early press for the macro's step (and LET GO takes your late release)
                if (mc::guide::onRawInput(play, down, isPlayer1)) return;
            }
        }
        if (!buf.simulating && button == 1 && !buf.injecting) {
            auto* p1 = this->m_player1;
            auto* levelLayer = GameManager::get()->m_playLayer;
            bool ownP2 = !isPlayer1 && p2OwnBuffer(levelLayer);
            if (!ownP2) {
                if (down || (p1 && (p1->m_isDart || p1->m_isRobot))) {
                    finishDrift("");
                }
                recordRealInput(down, p1);
                funOnClick(down);
            }
        }
        if (!buf.simulating && button == 1 && !buf.injecting) {

            buf.simRuns = 0;
            buf.simTicks = 0;
            auto start = std::chrono::steady_clock::now();
            ledgerOpen(down, !isPlayer1);
            bool held = intercept(this, down, isPlayer1);
            ledgerClose(held);
            sweepGhostLayer();
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            sched::costNow().click += ms;
            buf.lastPerfMs = ms;
            if (ms > (IS_PHONE ? 6.0 : 12.0)) {
                // lag report for the log: how long the click took, how much of it was ghost runs, and how fast the ghost runs here
                static int lastLagTick = -1000000;
                if (tickCount - lastLagTick > st(120)) {
                    lastLagTick = tickCount;
                    say("LAG click: {:.1f} ms = {:.1f} ms of ghost runs + {:.1f} ms of the rest (budget {:.1f}, look-ahead {:.0f}%), {} runs, {} ghost ticks = {:.0f} us per tick{}",
                        ms, lastClickSimMs, ms - lastClickSimMs, buf.budgetMs, horizonScale * 100.0, buf.simRuns, buf.simTicks,
                        ms * 1000.0 / static_cast<double>(std::max(1L, buf.simTicks)), buf.simAborted ? ", gave up mid-prediction" : "");
                }
            }
            buf.lastPerfRuns = buf.simRuns;
            buf.lastPerfTicks = buf.simTicks;
            if (buf.panelOpen) {
                buf.panelDirty = true;
            }
            if (buf.perfLog && buf.simRuns > 0) {
                say("perf: {:.2f} ms, {} runs, {} ghost ticks ({:.1f} us/tick)", ms, buf.simRuns, buf.simTicks,
                    ms * 1000.0 / static_cast<double>(std::max(1L, buf.simTicks)));
            }
            if (held) {
                return;
            }
        }
        if (!buf.simulating && button == 1) {
            benchInput(down);
            if (isPlayer1 && !g_p2.active) {
                buf.lastAppliedEdgeTick = tickCount;
            }
            if (auto* play = typeinfo_cast<PlayLayer*>(this)) {
                sched::noteDelivered(down, isPlayer1, buf.injecting);
                clicksync::onDelivered(down, !isPlayer1);
                clickstats::onDelivered(play, down, !isPlayer1);
                mc::onDeliveredInput(play, down, isPlayer1);   // what the game gets (after the buffer)
                late::onDelivered(play, down, isPlayer1, buf.injecting);
                miss::onDelivered(play, down, isPlayer1);
                pfix::onSent(play, down, isPlayer1);
            }
            stepper::noteInput(this, down, isPlayer1);
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (!buf.simulating && button == 1 && !down) letGo(this, isPlayer1);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* ring) {
        if (buf.simulating) {
            if (!buf.smart || !isGhost(player)) {
                return;
            }
            snapshotObject(ring);
            buf.touchedOrb = true;
            if (buf.firstOrbTick < 0) {
                buf.firstOrbTick = buf.simTick;
                buf.firstRing = ring;
                buf.firstRingType = ring->m_objectType;
            }
            if (buf.firstRing == ring) buf.firstRingLeave = buf.simTick;
            buf.lastOrbTick = buf.simTick;
            if (buf.orbUsedTick >= 0 && !buf.orbsUsed.contains(ring)) {
                buf.laterOrbTouched = true;
            }
        }
        GJBaseGameLayer::playerTouchedRing(player, ring);

        bool autoOrb = buf.orbClick || (buf.orbAfterFirst && buf.orbUsedTick >= 0 && !buf.orbsUsed.contains(ring));
        if (buf.simulating && autoOrb) {
            bool first = player == buf.ghost1;
            bool& held = first ? buf.held1 : buf.held2;
            bool& autoClick = first ? buf.auto1 : buf.auto2;
            int& autoAt = first ? buf.autoAt1 : buf.autoAt2;
            // v1.0.12: the number of the Orbs page is how long YOUR press may wait for that orb. It was used here as well, as how late the
            // ghost clicks an orb it meets: a window of 51 ticks meant "every orb is clicked 51 ticks late", far behind most orbs.
            int customOrbDelay = nextOff ? studioOrbDelay(ring->m_objectType) : -1;
            int orbDelay = customOrbDelay >= 0 ? customOrbDelay : buf.orbClickDelay;
            if (orbDelay > 0) {
                if (!held && autoAt == -1) {
                    autoAt = buf.simTick + orbDelay;
                }
            }
            else if (!held && !autoClick) {
                player->pushButton(PlayerButton::Jump);
                autoClick = true;
            }
        }
    }

    void flipGravity(PlayerObject* player, bool flip, bool noEffects) {
        if (buf.simulating) {
            if (buf.smart && isGhost(player)) {
                bool turns = player->m_isUpsideDown != flip;
                player->flipGravity(flip, true);
                // the game's rule for a dual with two icons of the same gamemode: what turns one turns the other one the other way
                if (turns && corridor::exact && buf.haveStartRects && buf.ghostDual && buf.ghost1 && buf.ghost2 && !this->m_isPlatformer &&
                    !(this->m_levelSettings && this->m_levelSettings->m_twoPlayerMode)) {
                    auto *a = buf.ghost1, *b = buf.ghost2;
                    if (a->m_isShip == b->m_isShip && a->m_isBird == b->m_isBird && a->m_isBall == b->m_isBall && a->m_isRobot == b->m_isRobot &&
                        a->m_isSpider == b->m_isSpider && a->m_isSwing == b->m_isSwing) (player == a ? b : a)->flipGravity(!flip, true);
                }
            }
            return;
        }
        GJBaseGameLayer::flipGravity(player, flip, noEffects);
    }

    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::gameEventTriggered(event, material, playerID);
    }

    void toggleGroupTriggered(int group, bool activate, gd::vector<int> const& remapKeys, int triggerID, int controlID) {
        if (buf.simulating) {

            if (!activate) {
                if (auto* objects = this->getGroup(group)) {
                    for (auto* object : CCArrayExt<GameObject*>(objects)) {
                        buf.simDisabled.insert(object);
                    }
                }
            }
            return;
        }
        GJBaseGameLayer::toggleGroupTriggered(group, activate, remapKeys, triggerID, controlID);
    }

    void spawnGroup(int group, bool ordered, double delay, gd::vector<int> const& remapKeys, int triggerID, int controlID) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::spawnGroup(group, ordered, delay, remapKeys, triggerID, controlID);
    }

    void toggleGroup(int id, bool activate) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::toggleGroup(id, activate);
    }

    void pickupItem(EffectGameObject* object) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::pickupItem(object);
    }

    void updateCounters(int itemId, int value) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::updateCounters(itemId, value);
    }

    void activateItemEditTrigger(ItemTriggerGameObject* object) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::activateItemEditTrigger(object);
    }

    void activateItemCompareTrigger(ItemTriggerGameObject* object, gd::vector<int> const& remapKeys) {
        if (buf.simulating) {
            return;
        }
        GJBaseGameLayer::activateItemCompareTrigger(object, remapKeys);
    }

    void playerWillSwitchMode(PlayerObject* player, GameObject* object) {
        if (buf.simulating) {
            buf.ghostHitPortal = true;
            return;
        }
        GJBaseGameLayer::playerWillSwitchMode(player, object);
    }
};
