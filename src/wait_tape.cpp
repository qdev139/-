#include "wait_tape.hpp"
#include "trigger_plan.hpp"

namespace synca::tape {

#ifdef SYNCA_GD2091
#define TAPE_PLACE(X) X(m_position) X(m_lastPosition) X(m_positionX) X(m_positionY)
#define TAPE_FIELDS(X) \
    X(m_width) X(m_height) X(m_wasTeleported) X(m_fixGravityBug) X(m_reverseSync) X(m_yVelocityBeforeSlope) \
    X(m_dashX) X(m_dashY) X(m_dashAngle) X(m_dashStartTime) X(m_slopeStartTime) \
    X(m_lastCollisionBottom) X(m_lastCollisionTop) X(m_lastCollisionLeft) X(m_lastCollisionRight) \
    X(m_prevCollisionBottom) X(m_prevCollisionTop) X(m_currentSlope2) X(m_preLastGroundObject) \
    X(m_slopeAngle) X(m_slopeSlidingMaybeRotated) X(m_collidedObject) X(m_lastGroundObject) \
    X(m_collidingWithLeft) X(m_collidingWithRight) X(m_maybeSavedPlayerFrame) X(m_scaleXRelated2) \
    X(m_groundYVelocity) X(m_yVelocityRelated) X(m_scaleXRelated3) X(m_collidingBetweenSteps) \
    X(m_scaleXRelated4) X(m_scaleXRelated5) X(m_isCollidingWithSlope) X(m_isBallRotating) \
    X(m_noPotentialSlope) X(m_currentPotentialSlope) X(m_currentSlope) X(m_slopeCenterOffset) \
    X(m_collidingWithSlopeId) X(m_slopeIsDownhill) X(m_slopeAngleRadians) X(m_rotationSpeed) \
    X(m_rotateSpeed) X(m_isRotating) X(m_ballSpinning) X(m_speedMultiplier) X(m_yStart) X(m_gravity) \
    X(m_gameModeChangedTime) X(m_hasStartedFalling) X(m_maybeCanRunIntoBlocks) \
    X(m_landedSinceFlip) X(m_lastJumpTime) X(m_lastFlipTime) X(m_lastSpiderFlipTime) \
    X(m_accelerationOrSpeed) X(m_snapDistance) X(m_usedRingThisStep) X(m_objectSnappedTo) \
    X(m_specialGroundHit) X(m_slopeRotation) X(m_currentSlopeYVelocity) X(m_lastSlopeSnapY) \
    X(m_lastSlopeSnapOffset) X(m_lastSlopeSnapAtFarEdge) X(m_lastSlopeSnapAtNearEdge) \
    X(m_isAccelerating) X(m_isCurrentSlopeTop) X(m_collidedTopMinY) X(m_collidedBottomMaxY) \
    X(m_collidedLeftMaxX) X(m_collidedRightMinX) X(m_maybeIsColliding) X(m_jumpBuffered) \
    X(m_stateRingJump) X(m_wasJumpBuffered) X(m_wasRobotJump) X(m_stateJumpBuffered) X(m_statePreJump) \
    X(m_touchedRing) X(m_touchedCustomRing) X(m_touchedGravityPortal) X(m_brokeBlockSincePress) \
    X(m_touchedPad) X(m_yVelocity) X(m_fallSpeed) X(m_isOnSlope) X(m_wasOnSlope) X(m_slopeVelocity) \
    X(m_slopeResnapped) X(m_isUpsideDown) X(m_isDead) X(m_isOnGround) X(m_isGoingLeft) X(m_isSideways) \
    X(m_reverseCooldown) X(m_maybeReverseSpeed) X(m_reverseSyncStep) X(m_ballRollSpeed) X(m_isDashing) \
    X(m_dashFireFrame) X(m_groundObjectMaterial) X(m_vehicleSize) X(m_playerSpeed) \
    X(m_lastPortalPos) X(m_touchingGround) X(m_lastLandTime) X(m_decelerationRamp) \
    X(m_isRising) X(m_lastGroundXDeltaTime) X(m_decreaseBoostSlide) X(m_isLocked) X(m_controlsDisabled) \
    X(m_lastGroundedPos) X(m_lastActivatedPortal) X(m_hasEverJumped) X(m_hasEverHitRing) X(m_totalTime) \
    X(m_diagonalYStep) X(m_stateOnGround) X(m_stateBoostY) X(m_ringJumpedSincePress) \
    X(m_stateBoostX) X(m_stateNoWallPush) X(m_stateScale) X(m_isOnIce) X(m_wasTouchingGround) \
    X(m_wasCollidingTopOrBottom) X(m_slopeJumpCount) X(m_slopeJumpResetTime) X(m_changedDirectionsTime) \
    X(m_slopeEndTime) X(m_isMoving) X(m_stateNoAutoJump) X(m_stateDartSlide) X(m_stateHitHead) \
    X(m_stateFlipGravity) X(m_gravityMod) X(m_stateForce) X(m_stateForceVector) X(m_affectedByForces) \
    X(m_lastMovedTime) X(m_playerSpeedAC) X(m_inputsLocked) X(m_isOutOfBounds) X(m_fallStartY) \
    X(m_ignoreDamage) X(m_lastCheckpointTime) X(m_shouldTryPlacingCheckpoint) X(m_canPlaceCheckpoint) \
    X(m_onFlyCheckpointTries)
#define TAPE_LISTS(X) X(m_rotateObjectsRelated) X(m_potentialSlopeMap) X(m_usedRings) X(m_touchedRings) X(m_touchedForceIds) X(m_holdingButtons)

    namespace {
        template <class T>
        void copyList(T& to, T const& from) {
            if (!to.empty() || !from.empty()) to = from;
        }

        struct Ghost {
#define TAPE_DECLARE(f) std::remove_cvref_t<decltype(std::declval<PlayerObject&>().f)> f {};
            TAPE_PLACE(TAPE_DECLARE)
            TAPE_FIELDS(TAPE_DECLARE)
            TAPE_LISTS(TAPE_DECLARE)
#undef TAPE_DECLARE
            CCPoint place;
            float turn = 0.f, scale = 1.f;
            std::vector<CCObject*> touching;
        };

        // the run's own notes (buf) at that tick
        struct Notes {
            int firstOrbTick, lastOrbTick, firstRingLeave, orbUsedTick, autoAt1, autoAt2;
            GameObject* firstRing;
            GameObjectType firstRingType;
            RingObject* firstUsedRing;
            bool laterOrbTouched, dashSeen, touchedOrb, held1, held2, auto1, auto2, sawMover;
        };

        struct Tick {
            Ghost ghost[2];
            Notes notes;
            std::vector<ObjSnapshot> before, now;
            std::unordered_set<GameObject*> harmless, orbsUsed, disabled, used1, used2;
        };

        struct Key {
            PlayLayer* layer = nullptr;
            PlayerObject* p1 = nullptr;
            PlayerObject* p2 = nullptr;
            PlayerObject* ghost1 = nullptr;
            int tick = -1;
            bool second = false, applied = false, holds = false, ignore = false, smart = false, movers = false, watch = false;
            float step = 1.f, dt = 0.f, x1 = 0.f, y1 = 0.f, x2 = 0.f, y2 = 0.f;
            double v1 = 0.0, v2 = 0.0;
            bool operator==(Key const&) const = default;
        };

        // does the ghost click orbs by itself: only the same as long as it met none
        struct Orbs {
            bool click = false, after = false;
            int delay = 0;
            bool operator==(Orbs const&) const = default;
        };

        // slot 0: nothing pressed yet; the others: one run each, from "base" on
        struct Slot {
            std::vector<std::unique_ptr<Tick>> ticks;
            std::vector<Event> events;
            Orbs orbs;
            int base = 0, count = 0;
            unsigned used = 0;
        };

        std::array<Slot, 6> g_slots;
        std::vector<Event> g_events;   // of the run that plays now
        Orbs g_orbs;
        int g_own = 0;                 // its slot (0 = none yet)
        unsigned g_uses = 0;
        bool g_closed = false;
        Key g_key;
        constexpr int MOST = 260;

        void save(Ghost& s, PlayerObject* p) {
#define TAPE_SAVE(f) s.f = p->f;
            TAPE_PLACE(TAPE_SAVE)
            TAPE_FIELDS(TAPE_SAVE)
#undef TAPE_SAVE
#define TAPE_SAVE(f) copyList(s.f, p->f);
            TAPE_LISTS(TAPE_SAVE)
#undef TAPE_SAVE
            s.place = p->getPosition();
            s.turn = p->getRotation();
            s.scale = p->getScale();
            s.touching.clear();
            if (auto* rings = p->m_touchingRings) for (unsigned i = 0; i < rings->count(); ++i) s.touching.push_back(rings->objectAtIndex(i));
        }

        void load(PlayerObject* p, Ghost const& s) {
            if (p->getScale() != s.scale) p->setScale(s.scale);
            p->setPosition(s.place);
            p->setRotation(s.turn);
#define TAPE_LOAD(f) p->f = s.f;
            TAPE_PLACE(TAPE_LOAD)
            TAPE_FIELDS(TAPE_LOAD)
#undef TAPE_LOAD
#define TAPE_LOAD(f) copyList(p->f, s.f);
            TAPE_LISTS(TAPE_LOAD)
#undef TAPE_LOAD
            p->m_isObjectRectDirty = true;
            p->m_isOrientedBoxDirty = true;
            if (auto* rings = p->m_touchingRings) {
                if (rings->count() > 0) rings->removeAllObjects();
                for (auto* ring : s.touching) rings->addObject(ring);
            }
        }
    }

    void completeState(PlayerObject* ghost, PlayerObject* real) {
        if (!full) return;
#define TAPE_COPY(f) ghost->f = real->f;
        TAPE_FIELDS(TAPE_COPY)
#undef TAPE_COPY
#define TAPE_COPY(f) copyList(ghost->f, real->f);
        TAPE_LISTS(TAPE_COPY)
#undef TAPE_COPY
        ghost->setRotation(real->getRotation());
        ghost->m_isObjectRectDirty = true;
        ghost->m_isOrientedBoxDirty = true;
    }

    bool ready(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool second, float dt) {
        if (!on || !full || nextOff || !buf.fullState || buf.ghostShiftX != 0.f || buf.waveV46 || buf.recordPath || buf.recordGround ||
            p1->m_isDashing || (second && p2->m_isDashing) || (buf.portalPredict && !tp::teleports().empty())) return false;
        Key k;
        k.layer = layer;
        k.p1 = p1;
        k.p2 = second ? p2 : nullptr;
        k.ghost1 = buf.ghost1;
        k.tick = tickCount;
        k.second = second;
        k.applied = buf.appliedInput;
        k.holds = gameHolds(p1);
        k.ignore = buf.ignoreTouching;
        k.smart = buf.smart;
        k.movers = buf.predictMovers;
        k.watch = buf.trackMovers;
        k.step = buf.firstStep;
        k.dt = dt;
        k.x1 = p1->getPositionX();
        k.y1 = p1->getPositionY();
        k.v1 = p1->m_yVelocity;
        if (second) {
            k.x2 = p2->getPositionX();
            k.y2 = p2->getPositionY();
            k.v2 = p2->m_yVelocity;
        }
        if (!(k == g_key)) {
            drop();
            g_key = k;
        }
        return true;
    }

    void write(int tick, bool second) {
        if (g_closed) return;
        bool idle = g_events.empty() || g_events.front().tick >= tick;
        int which = 0;
        if (idle) {
            if (tick != g_slots[0].count) return;
            if (tick > 0 && !(g_slots[0].orbs == g_orbs) && g_slots[0].ticks[static_cast<size_t>(tick - 1)]->notes.firstOrbTick >= 0) return;
            g_slots[0].orbs = g_orbs;
        }
        else {
            if (Branches::depth <= 0) return;
            if (g_own == 0) {   // the one that was not needed for the longest time
                g_own = 1;
                for (int i = 2; i < static_cast<int>(g_slots.size()); ++i) if (g_slots[i].used < g_slots[g_own].used) g_own = i;
                auto& slot = g_slots[static_cast<size_t>(g_own)];
                slot.events = g_events;
                slot.orbs = g_orbs;
                slot.base = tick;
                slot.count = 0;
                slot.used = ++g_uses;
            }
            which = g_own;
        }
        auto& slot = g_slots[static_cast<size_t>(which)];
        if (slot.count >= MOST) return;
        // (a portal, a size portal or a dash changes more than the fields: the runs play on by themselves from there)
        auto same = [](PlayerObject* ghost, PlayerObject* real) { return ghost->m_vehicleSize == real->m_vehicleSize && ghost->m_isDashing == real->m_isDashing; };
        if (buf.ghostSwitched || buf.ghostNoTape || !same(buf.ghost1, g_key.p1) || (second && !same(buf.ghost2, g_key.p2))) {
            g_closed = true;
            return;
        }
        if (slot.ticks.size() <= static_cast<size_t>(slot.count)) slot.ticks.push_back(std::make_unique<Tick>());
        auto& t = *slot.ticks[static_cast<size_t>(slot.count++)];
        save(t.ghost[0], buf.ghost1);
        if (second) save(t.ghost[1], buf.ghost2);
        t.notes = { buf.firstOrbTick, buf.lastOrbTick, buf.firstRingLeave, buf.orbUsedTick, buf.autoAt1, buf.autoAt2, buf.firstRing, buf.firstRingType,
            buf.firstUsedRing, buf.laterOrbTouched, buf.dashSeen, buf.touchedOrb, buf.held1, buf.held2, buf.auto1, buf.auto2, buf.sawMover };
        t.before = buf.snapshots;
        t.now = buf.snapshots;
        for (auto& s : t.now) {
            s.isActivated = s.object->m_isActivated;
            if (!s.effect) continue;
            s.activated = s.effect->m_activated;
            s.byP1 = s.effect->m_activatedByPlayer1;
            s.byP2 = s.effect->m_activatedByPlayer2;
        }
        copyList(t.harmless, buf.harmless);
        copyList(t.used1, buf.iconUsed[0]);
        copyList(t.used2, buf.iconUsed[1]);
        copyList(t.orbsUsed, buf.orbsUsed);
        copyList(t.disabled, buf.simDisabled);
    }

    int start(std::vector<Event> const& events, int most, bool second) {
        g_events = events;
        g_orbs = { buf.orbClick, buf.orbAfterFirst, buf.orbClickDelay };
        g_own = 0;
        g_closed = false;
        int at = 0, from = -1;
        for (int i = 0; i < static_cast<int>(g_slots.size()); ++i) {
            auto const& slot = g_slots[static_cast<size_t>(i)];
            if (slot.count <= 0) continue;
            // as far as both do the same (the idle slot has no events)
            int same = most;
            size_t n = 0;
            while (n < slot.events.size() && n < events.size() && slot.events[n] == events[n]) ++n;
            if (n < slot.events.size()) same = std::min(same, slot.events[n].tick);
            if (n < events.size()) same = std::min(same, events[n].tick);
            int t = std::min(same, slot.base + slot.count - 1);
            if (!(slot.orbs == g_orbs)) while (t >= slot.base && slot.ticks[static_cast<size_t>(t - slot.base)]->notes.firstOrbTick >= 0) --t;
            if (t < slot.base || t <= at) continue;
            at = t;
            from = i;
        }
        if (from < 0) return 0;
        auto& slot = g_slots[static_cast<size_t>(from)];
        slot.used = ++g_uses;
        auto const& t = *slot.ticks[static_cast<size_t>(at - slot.base)];
        load(buf.ghost1, t.ghost[0]);
        if (second) load(buf.ghost2, t.ghost[1]);
        auto const& n = t.notes;
        buf.firstOrbTick = n.firstOrbTick;
        buf.lastOrbTick = n.lastOrbTick;
        buf.firstRingLeave = n.firstRingLeave;
        buf.orbUsedTick = n.orbUsedTick;
        buf.autoAt1 = n.autoAt1;
        buf.autoAt2 = n.autoAt2;
        buf.firstRing = n.firstRing;
        if (n.firstRing) buf.firstRingType = n.firstRingType;
        buf.firstUsedRing = n.firstUsedRing;
        buf.laterOrbTouched = n.laterOrbTouched;
        buf.dashSeen = n.dashSeen;
        buf.touchedOrb = buf.touchedOrb || n.touchedOrb;
        buf.held1 = n.held1;
        buf.held2 = n.held2;
        buf.auto1 = n.auto1;
        buf.auto2 = n.auto2;
        buf.sawMover = buf.sawMover || n.sawMover;
        for (size_t i = 0; i < t.now.size(); ++i) {
            auto const& s = t.now[i];
            buf.simUsed.insert(s.object);
            buf.snapshots.push_back(t.before[i]);
            s.object->m_isActivated = s.isActivated;
            if (!s.effect) continue;
            s.effect->m_activated = s.activated;
            s.effect->m_activatedByPlayer1 = s.byP1;
            s.effect->m_activatedByPlayer2 = s.byP2;
        }
        copyList(buf.harmless, t.harmless);
        copyList(buf.iconUsed[0], t.used1);
        copyList(buf.iconUsed[1], t.used2);
        copyList(buf.orbsUsed, t.orbsUsed);
        copyList(buf.simDisabled, t.disabled);
        savedTicks += at;
        return at;
    }

    void drop() {
        for (auto& slot : g_slots) {
            slot.count = slot.base = 0;
            slot.used = 0;
            slot.events.clear();
        }
        g_own = 0;
        g_closed = false;
        g_key = {};
    }
#else
    void completeState(PlayerObject* ghost, PlayerObject* real) {
        if (full) ghost->setRotation(real->getRotation());
    }
    bool ready(PlayLayer*, PlayerObject*, PlayerObject*, bool, float) { return false; }
    void write(int, bool) {}
    int start(std::vector<Event> const&, int, bool) { return 0; }
    void drop() {}
#endif
}