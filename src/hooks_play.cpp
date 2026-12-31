#include "clicksync.hpp"
#include "trigger_plan.hpp"
#include "crash_guard.hpp"
#include "click_stats.hpp"
#include "straight.hpp"
#include "engine.hpp"
#include "practice_fix.hpp"
#include "spam.hpp"
#include "macro.hpp"
#include "late_save.hpp"
#include "death_log.hpp"
#include "miss_meter.hpp"
#include "features.hpp"
#include "macro_session.hpp"
#include "stepper.hpp"
#include "terminal.hpp"

using namespace synca;

class $modify(BufPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::playEndAnimationToPos", HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::pauseGame", HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::resume", HOOK_PRIORITY);
    }

    void dropBufferedInput() {
        if (buf.owner != this) {
            return;
        }
        resetPending();
        resetRhythm();
        buf.rapid = 0;
        buf.sinceInput = 999;
        buf.autoReleased = false;
        forgetPress();
        sweepGhostLayer();
    }

    void pauseGame(bool paused) {
        dropBufferedInput();
        if (paused) {
            // what the buffer has learned is written to disk whenever you pause, so a crash costs at most a few seconds of it
            saveMemory();
            pfix::save();
            spam::learnSave();
            adaptiveSave(memoryKey);
            (void)Mod::get()->saveData();
        }
        PlayLayer::pauseGame(paused);
    }

    void resume() {
        dropBufferedInput();
        PlayLayer::resume();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (buf.simulating && isGhost(player)) {
            // v1.65.0: GD's ANTI-CHEAT SPIKE (an invisible spike, id 8) kills a player that seems to have teleported or cheated. A ghost
            // starts somewhere else than the real icon (the editor's ghost at 0% while the level stands at your playhead), so GD took it
            // for a cheater and killed it with that spike: "DIES at 0.00% by object 8" on levels with no spike there. Never a real hazard
            // for a ghost: ignored.
            if (object && object == m_anticheatSpike) {
                static int told = 0;
                if (told++ < 3) synca::cg::crumb("ghost: GD's anti-cheat spike ignored (not a real hazard)");
                return;
            }            if (buf.recordThroughHits && buf.recordPathCollision) {
                if (*buf.recordPathCollision < 0 && buf.recordPath) {
                    *buf.recordPathCollision = static_cast<int>(buf.recordPath->size());
                    buf.throughKiller = object;
                    // what it was touching, where, how fast (a death by no object: crushed, out of bounds or a slope)
                    buf.throughNote = fmt::format("{} | touching top {} bottom {} left {} right {} | y {:.1f} yvel {:.2f} | on ground {} on slope {} | corridor {:.0f}",
                        object ? fmt::format("object {} (type {}{})", object->m_objectID, static_cast<int>(object->m_objectType), object->m_isNoTouch ? ", no touch" : "")
                               : std::string("no object (crushed, out of bounds or a slope)"),
                        player->m_collisionLogTop ? player->m_collisionLogTop->count() : 0u, player->m_collisionLogBottom ? player->m_collisionLogBottom->count() : 0u,
                        player->m_collisionLogLeft ? player->m_collisionLogLeft->count() : 0u, player->m_collisionLogRight ? player->m_collisionLogRight->count() : 0u,
                        player->getPositionY(), player->m_yVelocity, player->m_isOnGround, player->m_isOnSlope, m_gameState.m_portalY);
                }
                return;
            }
            buf.ghostDied = true;

            if (buf.captureKiller && !buf.killerSeen) {
                buf.killerSeen = true;
                buf.killerTick = buf.simTick;
                // for deaths "by no object": what the ghost was touching when it died (a crush has something above AND below it)
                buf.killerNote = fmt::format("touching top {} bottom {} left {} right {} | y {:.1f} yvel {:.2f} | on ground {} on slope {} sliding {}",
                    player->m_collisionLogTop ? player->m_collisionLogTop->count() : 0u, player->m_collisionLogBottom ? player->m_collisionLogBottom->count() : 0u,
                    player->m_collisionLogLeft ? player->m_collisionLogLeft->count() : 0u, player->m_collisionLogRight ? player->m_collisionLogRight->count() : 0u,
                    player->getPositionY(), player->m_yVelocity, player->m_isOnGround, player->m_isOnSlope, player->m_isSliding);
                buf.ghostDeathRect = player->getObjectRect();
                if (object) {
                    buf.killerId = object->m_objectID;
                    buf.killerType = static_cast<int>(object->m_objectType);
                    buf.killerNoTouch = object->m_isNoTouch;
                    buf.killerDisabled = object->m_isDisabled;
                    buf.killerRect = object->getObjectRect();
                }
                else {
                    buf.killerId = 0;
                    buf.killerType = -1;
                }
            }
            return;
        }

        bool wasDead = player && player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (!player || wasDead || !player->m_isDead) {
            if (player && !wasDead && object && object != m_anticheatSpike && player == m_player1) pfix::onNoclip();
            // noclip: it would have been a crash, and Full learns from it all the same
            if (player && !wasDead && object && object != m_anticheatSpike && player == m_player1 && buf.owner == this) spam::learnCrash(this, object);
            return;
        }
        features::onDeath(this, object);
        if (buf.owner == this) spam::learnCrash(this, object);
        predictionDeath(this->getCurrentPercent());
        clickDeath();
        clickstats::onDeath(this);
        autoSaveConsole(this->getCurrentPercent());
        {
            // the cause counts: a death right after a "no save" whose best delay sat at the edge of the window says the window was too small
            int points = 2;
            if (tickCount - buf.lastNoSaveTick <= st(150)) points = buf.lastNoSaveEdge ? 4 : 0;
            adaptiveDeath(this->getCurrentPercent(), points);
        }
        deathSnapshot(this, this->getCurrentPercent());
        funOnDeath(this->getCurrentPercent());
        if (player == m_player1 && object != m_anticheatSpike) {
            deaths::onDeath(this, object);
            miss::onDeath(this);
        }
        pfix::onDeath(this);

        if (buf.appliedInput && buf.owner == this) {
            sendButton(this, false);
        }
        refreshAutoTag();
        resetPending();
        buf.appliedInput = false;
        buf.autoReleased = false;
        buf.rapid = 0;
        resetRhythm();
        forgetPress();
        memoryDeath();
        benchFinish();
        refreshHeatmap();
        endAttempt();
        finishDrift(" (died)");
    }

#ifdef SYNCA_GD2091
    bool init(GJGameLevel* level, bool dontCreateObjects) {   // 2.2091 dropped useReplay
#else
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
#endif
        // v1.77.3: nothing of a level that is gone may be read while the new one builds (a level reopened without leaving it first)
        movingNow.clear();
        watched.clear();
        movers.clear();
#ifdef SYNCA_GD2091
        if (!PlayLayer::init(level, dontCreateObjects)) {
#else
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) {
#endif
            return false;
        }
        dropGhosts();
        readSettings();
        applyStage();
        exportLines.clear();
        inputLedger.clear();
        nextInputEventId = 0;
        ledgerCurrent = 0;
        logClock = 0;
        loadMemory(level);
        pfix::load(level);
        spam::learnLoad(memoryKey);
        if (statsKey != memoryKey) {
            statsKey = memoryKey;
            sessionStats = {};
        }
        attemptStats = {};
        benchNeedStart = true;
        benchRecording = false;
        benchBest = {};
        benchBestDirty = false;
        benchBestTicks = benchSavedTicks();
        loadProfile();
        adaptiveLoad(memoryKey);
        scanLevel(this);
        perfGuard = {};
        if (buf.saveDing) {
            FMODAudioEngine::sharedEngine()->preloadEffect("counter003.ogg");
        }
        buf.ghost1 = makeGhost(this);
        buf.ghost2 = makeGhost(this);
        buf.ghostLayerBase = buf.ghostLayer ? buf.ghostLayer->getChildrenCount() : 0;
        if (!buf.ghost1 || !buf.ghost2) {
            geode::log::warn("synca: could not create the prediction players, the buffer is off for this level");
            for (auto** g : { &buf.ghost1, &buf.ghost2 }) {
                if (*g) {
                    (*g)->removeFromParentAndCleanup(true);
                    (*g)->release();
                    *g = nullptr;
                }
            }
            buf.enabled = false;
        }

        auto win = CCDirector::get()->getWinSize();
        synca::terminal::build(this);

        buf.watermark = CCLabelBMFont::create("", "bigFont.fnt");
        buf.watermark->setScale(0.28f);
        buf.watermark->setColor({ 150, 205, 255 });
        buf.watermark->setOpacity(153);
        buf.watermark->setAnchorPoint({ 0.f, 0.f });
        buf.watermark->setPosition({ 6.f, 4.f });
        buf.watermark->setZOrder(1000);
        this->addChild(buf.watermark);
        buf.usedThisAttempt = false;
        refreshWatermark();

        buf.orbDot = CCDrawNode::create();
        buf.orbDot->setZOrder(1000);
        this->addChild(buf.orbDot);
        buf.orbConf = 0;
        buf.orbConfAge = 100000;
        buf.orbConfShown = -1;
        applyHudLayout();

        buf.autoTag = CCLabelBMFont::create("AUTO INPUTS ON", "bigFont.fnt");
        buf.autoTag->setScale(0.24f);
        buf.autoTag->setColor({ 255, 120, 120 });
        buf.autoTag->setOpacity(153);
        buf.autoTag->setAnchorPoint({ 1.f, 0.f });
        buf.autoTag->setPosition({ win.width - 6.f, 4.f });
        buf.autoTag->setZOrder(1000);
        this->addChild(buf.autoTag);
        refreshAutoTag();

        buf.nextModeLabel = CCLabelBMFont::create("", "bigFont.fnt");
        buf.nextModeLabel->setScale(0.42f);
        buf.nextModeLabel->setOpacity(215);
        buf.nextModeLabel->setColor({ 210, 240, 255 });
        buf.nextModeLabel->setAnchorPoint({ 0.5f, 1.f });
        buf.nextModeLabel->setPosition({ win.width / 2.f, win.height - 24.f });
        buf.nextModeLabel->setZOrder(1000);
        buf.nextModeLabel->setVisible(false);
        this->addChild(buf.nextModeLabel);

        buf.funHud = CCLabelBMFont::create("", "bigFont.fnt");
        buf.funHud->setScale(0.26f);
        buf.funHud->setOpacity(215);
        buf.funHud->setColor({ 215, 234, 243 });
        buf.funHud->setAnchorPoint({ 0.f, 1.f });
        buf.funHud->setAlignment(kCCTextAlignmentLeft);
        buf.funHud->setPosition({ 8.f, win.height - 74.f });
        buf.funHud->setZOrder(1000);
        buf.funHud->setVisible(false);
        this->addChild(buf.funHud);
        buf.funFlash = CCLabelBMFont::create("", "goldFont.fnt");
        buf.funFlash->setScale(0.7f);
        buf.funFlash->setPosition({ win.width / 2.f, win.height * 0.74f });
        buf.funFlash->setZOrder(1001);
        buf.funFlash->setVisible(false);
        this->addChild(buf.funFlash);
        funReset();
        hazardsScanned = false;
        spam::onLevelStart();

        buf.hintLabel = CCLabelBMFont::create("", "bigFont.fnt");
        buf.hintLabel->setColor({ 255, 170, 215 });
        buf.hintLabel->setOpacity(0);
        buf.hintLabel->setPosition({ win.width / 2.f, win.height - 40.f });
        buf.hintLabel->setZOrder(1000);
        this->addChild(buf.hintLabel);

        buf.heatNode = nullptr;
        if (m_progressBar) {
            buf.heatNode = CCDrawNode::create();
            m_progressBar->addChild(buf.heatNode, 5);
            refreshHeatmap();
        }

        buf.realInput = false;
        buf.appliedInput = false;
        buf.isPlayer1 = true;
        buf.sinceInput = 999;
        buf.rapid = 0;
        forgetPress();
        buf.owner = this;
        mc::onLevelInit(this);
        clickstats::open(this);
        sched::progressLevelOpen(level);   // v1.76.3 (M3): crash-proof runs (puts back a lost best % / attempts)
        return true;
    }

    void onQuit() {
        benchFinish();
        benchFlush();
        benchRecording = false;
        saveMemory();
        pfix::save();
        sched::progressTick(true);
        sched::levelEnd(m_level ? std::string(m_level->m_levelName) : std::string());

        saveProfile();
        adaptiveSave(memoryKey);
        restoreGlobals();
        buf.hintLabel = nullptr;
        buf.heatNode = nullptr;
        spam::learnSave();
        memoryKey.clear();
        mc::onQuit(this);
        late::onQuit();
        miss::onQuit();
        deaths::onQuit();
        features::onQuit();
        clickstats::close();
        stepper::onQuit();
        dropGhosts();
        PlayLayer::onQuit();
    }

    void resetLevel() {
        adaptive.lastBucket = -1;
        funOnAttempt();
        if (buf.owner == this) clickstats::attempt();
        buf.attemptTick = tickCount;
        straight::forget();
        sched::attemptStart();
        moverTapesAttempt();
        tp::newAttempt();
        buf.lastAppliedEdgeTick = -1000000;
        predictionReset();
        benchFinish();
        benchNeedStart = true;
        endAttempt();
        buf.usedThisAttempt = false;

        if (buf.owner != this) {
            clicksync::byGame(true);
            PlayLayer::resetLevel();
            clicksync::byGame(false);
            mc::onReset(this);
            return;
        }
        if (buf.appliedInput && !buf.realInput) {
            sendButton(this, false);
        }
        resetPending();

        resetRhythm();
        buf.rapid = 0;
        buf.sinceInput = 999;
        forgetPress();
        refreshAutoTag();
        buf.autoReleased = false;
        forgetWaveRoute();
        drift.active = false;
        clicksync::byGame(true);
        PlayLayer::resetLevel();
        clicksync::byGame(false);
        moverTapesResync();

        syncHeld(this);
        mc::onReset(this);
        pfix::onReset(this);
        late::onReset(this);
        miss::onReset();
        deaths::onReset(this);
        features::onReset(this);
        stepper::onReset(this);
    }

    void togglePracticeMode(bool practiceMode) {
        PlayLayer::togglePracticeMode(practiceMode);
        refreshWatermark();
        refreshAutoTag();
    }

    void playEndAnimationToPos(CCPoint position) {
        if (buf.simulating) {
            return;
        }
        PlayLayer::playEndAnimationToPos(position);
    }

    void spawnCircle() {
        if (buf.simulating) {
            return;
        }
        PlayLayer::spawnCircle();
    }
};

class $modify(BufEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        bool ok = LevelEditorLayer::init(level, noUI);
        dropGhosts();
        return ok;
    }
};

class $modify(BufHardStreak, HardStreak) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("HardStreak::addPoint", HOOK_PRIORITY);
    }

    void addPoint(CCPoint point) {
        if (buf.simulating) {
            return;
        }
        HardStreak::addPoint(point);
    }
};

class $modify(BufEffectGameObject, EffectGameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("EffectGameObject::triggerObject", HOOK_PRIORITY);
    }

    void triggerObject(GJBaseGameLayer* layer, int uniqueID, gd::vector<int> const* remapKeys) {
        if (buf.simulating) {
            return;
        }
        tp::fired(this, static_cast<long long>(tickCount));   // (before it runs: it may spawn others)
        EffectGameObject::triggerObject(layer, uniqueID, remapKeys);
    }

    void playTriggerEffect() {
        if (buf.simulating) {
            return;
        }
        EffectGameObject::playTriggerEffect();
    }
};

class $modify(BufGameObject, GameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GameObject::playShineEffect", HOOK_PRIORITY);
    }

    void playShineEffect() {
        if (buf.simulating) {
            return;
        }
        GameObject::playShineEffect();
    }

    void playDestroyObjectAnim(GJBaseGameLayer* layer) {
        if (buf.simulating) {
            return;
        }
        GameObject::playDestroyObjectAnim(layer);
    }
};

class $modify(BufRingObject, RingObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("RingObject::powerOnObject", HOOK_PRIORITY);
        (void)self.setHookPriority("RingObject::spawnCircle", HOOK_PRIORITY);
    }

    void powerOnObject(int state) {
        if (buf.simulating) {
            return;
        }
        RingObject::powerOnObject(state);
    }

    void spawnCircle() {
        if (buf.simulating) {
            return;
        }
        RingObject::spawnCircle();
    }

    void triggerActivated(float xPosition) {
        if (buf.simulating) {
            return;
        }
        RingObject::triggerActivated(xPosition);
    }
};
