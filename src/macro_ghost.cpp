#include "macro.hpp"
#include "macro_ghost.hpp"
#include "macro_session.hpp"

#include <chrono>

// MACRO 2.0, milestone 2: THE GHOST. See macro_ghost.hpp.
//
// HOW A STEP RUNS. The run swaps its own hidden players in as the input buffer's ghosts for the hooks (deaths, the collision filter),
// sets the same flags the buffer's own trajectory view uses (orbs are clicked only by the macro's inputs, gamemode portals are taken, the
// full state is copied), marks the level's objects so everything a ghost touches is put back afterwards, and then for every step: hands
// the ghost the macro's inputs of that step, advances both icons with the game's player update, checks their collisions against the level,
// and acts on the dual, solo and teleport portals they touched. A death is noted (the first one is the result) and the run goes on through
// it for two more seconds, so the path after it can still be drawn. Everything is put back before the slice returns.
//
// OBJECT MEMORY. The hooks keep one set of used objects (pads, portals), one of used orbs and one of portals already taken. A run keeps
// its own sets per icon (so in a dual both icons can use the same pad, like in the game) and lends them to the hooks while that icon moves.
// Orbs that were only touched are never kept as used: they stay usable.
//
// STEP NUMBERS. A run from 0% meets the step counter values 0, u, 2u, ... where u is the counter's unit per step (read from the recorded
// path). An input recorded at counter value f is given at the first step whose value is f or more: the same rule playback uses.
//
// LIMITS (said honestly): triggers do not run in a ghost (moving, rotating, toggled objects stay where they are in the level right now,
// so a level with such triggers is "uncertain" unless the ghost dies); a dual portal starts Player 2 the way the game does as far as
// known (a copy of Player 1 with gravity reversed); teleport orbs teleport when the macro presses on them.

namespace synca::mc {

    namespace {
        constexpr int SNAP_EVERY = 960;           // a saved state every ~4 s of level (960 steps at 240 TPS)
        constexpr float TELEPORT_JUMP = 90.f;     // a step that moves farther than this is a teleport (the line breaks)
        constexpr int AFTER_HIT_STEPS = 480;      // the path is followed this far past the first death, then the run ends

        // ---- the hidden players: one pool per level, freed when the level closes
        struct Pool {
            PlayLayer* layer = nullptr;
            unsigned generation = 1;
            CCLayer* live = nullptr;      // players a run moves: what the game adds to this layer during a slice (effects) is removed after
            unsigned liveBase = 0;
            CCLayer* store = nullptr;     // the saved states' copies
            std::vector<PlayerObject*> freeLive, freeStore;
        } pool;

        bool poolFor(PlayLayer* layer) {
            if (!layer) return false;
            if (pool.layer == layer && pool.live && pool.store) return true;
            freeGhostPlayers(layer);
            auto* live = CCLayer::create();
            auto* store = CCLayer::create();
            if (!live || !store) return false;
            live->retain();
            store->retain();
            pool.layer = layer;
            pool.live = live;
            pool.store = store;
            pool.liveBase = live->getChildrenCount();
            return true;
        }

        PlayerObject* borrow(PlayLayer* layer, bool live) {
            if (!poolFor(layer)) return nullptr;
            auto& list = live ? pool.freeLive : pool.freeStore;
            if (!list.empty()) {
                auto* p = list.back();
                list.pop_back();
                return p;
            }
            auto* parent = live ? pool.live : pool.store;
            auto* p = PlayerObject::create(1, 1, layer, parent, true);
            if (!p) return nullptr;
            p->setVisible(false);
            parent->addChild(p);
            if (live) pool.liveBase = pool.live->getChildrenCount();
            return p;
        }

        void giveBack(PlayerObject* p, bool live, unsigned generation) {
            if (!p || generation != pool.generation) return;
            (live ? pool.freeLive : pool.freeStore).push_back(p);
        }

        void sweepLive() {
            if (!pool.live) return;
            auto* kids = pool.live->getChildren();
            while (kids && kids->count() > pool.liveBase) {
                pool.live->removeChild(static_cast<CCNode*>(kids->lastObject()), true);
            }
        }

        // the input buffer's ghost state, kept while a macro ghost runs and put back after
        struct BufKeep {
            PlayerObject* g1 = buf.ghost1;
            PlayerObject* g2 = buf.ghost2;
            bool smart = buf.smart, orbClick = buf.orbClick, orbAfter = buf.orbAfterFirst, realRect = buf.haveRealRect,
                 startRects = buf.haveStartRects, trackMovers = buf.trackMovers, portal = buf.portalPredict, full = buf.fullState,
                 held1 = buf.held1, held2 = buf.held2, simulating = buf.simulating, through = buf.recordThroughHits, died = buf.ghostDied,
                 hitPortal = buf.ghostHitPortal, switched = buf.ghostSwitched, touchedOrb = buf.touchedOrb, laterOrb = buf.laterOrbTouched,
                 auto1 = buf.auto1, auto2 = buf.auto2, predict = buf.predictMovers;
            int autoAt1 = buf.autoAt1, autoAt2 = buf.autoAt2, firstOrb = buf.firstOrbTick, lastOrb = buf.lastOrbTick,
                orbUsed = buf.orbUsedTick, simTick = buf.simTick;
            RingObject* firstRing = buf.firstUsedRing;
            GameObject* portalObject = buf.ghostPortal;
            GameObject* killer = buf.throughKiller;
            float shift = buf.ghostShiftX;
            std::vector<CCPoint>* path = buf.recordPath;
            int* collision = buf.recordPathCollision;

            ~BufKeep() {
                buf.ghost1 = g1;
                buf.ghost2 = g2;
                buf.smart = smart;
                buf.orbClick = orbClick;
                buf.orbAfterFirst = orbAfter;
                buf.haveRealRect = realRect;
                buf.haveStartRects = startRects;
                buf.trackMovers = trackMovers;
                buf.portalPredict = portal;
                buf.fullState = full;
                buf.held1 = held1;
                buf.held2 = held2;
                buf.simulating = simulating;
                buf.recordThroughHits = through;
                buf.ghostDied = died;
                buf.ghostHitPortal = hitPortal;
                buf.ghostSwitched = switched;
                buf.touchedOrb = touchedOrb;
                buf.laterOrbTouched = laterOrb;
                buf.auto1 = auto1;
                buf.auto2 = auto2;
                buf.predictMovers = predict;
                buf.autoAt1 = autoAt1;
                buf.autoAt2 = autoAt2;
                buf.firstOrbTick = firstOrb;
                buf.lastOrbTick = lastOrb;
                buf.orbUsedTick = orbUsed;
                buf.simTick = simTick;
                buf.firstUsedRing = firstRing;
                buf.ghostPortal = portalObject;
                buf.throughKiller = killer;
                buf.ghostShiftX = shift;
                buf.recordPath = path;
                buf.recordPathCollision = collision;
            }
        };

        // a complete copy of one player into another (hidden) one, position and spin included
        void copyFull(PlayerObject* dst, PlayerObject* src) {
            if (!dst || !src || dst == src) return;
            bool full = buf.fullState;
            float shift = buf.ghostShiftX;
            buf.fullState = true;
            buf.ghostShiftX = 0.f;
            copyState(dst, src);
            buf.fullState = full;
            buf.ghostShiftX = shift;
            dst->setPosition(src->getPosition());
            dst->m_position = src->m_position;
            dst->m_lastPosition = src->m_lastPosition;
            dst->setRotation(src->getRotation());
            dst->m_isRotating = src->m_isRotating;
            dst->m_rotationSpeed = src->m_rotationSpeed;
            dst->m_rotateSpeed = src->m_rotateSpeed;
            dst->m_yVelocity = src->m_yVelocity;
            dst->m_isDead = false;
            dst->setVisible(false);
        }

        float stepDt() {
            float dt = buf.tickLength;
            if (!(dt > 0.001f && dt < 2.0f)) dt = TICK * 240.f / static_cast<float>(std::max(240, buf.tps));
            return dt;
        }

        void moveBy(PlayerObject* p, CCPoint d) {
            CCPoint at = p->getPosition() + d;
            p->setPosition(at);
            p->m_position = at;
            p->m_lastPosition = at;
        }
    }

    void freeGhostPlayers(PlayLayer* current) {
        bool alive = pool.layer && pool.layer == current;
        for (auto** layer : { &pool.live, &pool.store }) {
            if (*layer && alive) {
                (*layer)->removeAllChildrenWithCleanup(true);
                (*layer)->release();
            }
            *layer = nullptr;
        }
        pool.freeLive.clear();
        pool.freeStore.clear();
        pool.layer = nullptr;
        pool.liveBase = 0;
        ++pool.generation;
    }

    std::string GhostResult::text() const {
        std::string extra;
        if (duals > 0) extra += fmt::format(", {} dual section{}", duals, duals == 1 ? "" : "s");
        if (teleports > 0) extra += fmt::format(", {} teleport{}", teleports, teleports == 1 ? "" : "s");
        switch (kind) {
            case Kind::Running: return "Ghost: running...";
            case Kind::Cancelled: return "Ghost: cancelled.";
            case Kind::Completed: return fmt::format("Ghost: COMPLETED the level ({} steps{})", steps, extra);
            case Kind::Failed:
                return fmt::format("Ghost: FAILED at {:.2f}% (step {}, {}{}{}){}{}", hitPct, hitStamp, hitPlayer == 2 ? "Player 2, " : "",
                    macro::modeName(hitMode), killerId > 0 ? fmt::format(", object {}", killerId) : std::string(),
                    lastEvent >= 0 ? fmt::format(", last input before it: #{}", lastEvent + 1) : std::string(),
                    movers ? " (this level has triggers the ghost does not run: if that object moves, check it with a real playback)" : "");
            case Kind::Uncertain: return "Ghost: UNCERTAIN: " + why;
            case Kind::NoStart: return "Ghost: not run: " + why;
        }
        return {};
    }

    GhostRun::~GhostRun() {
        givePlayersBack();
    }

    bool GhostRun::valid() const {
        return m_g1 && m_g2 && m_layer && m_generation == pool.generation && pool.layer == m_layer;
    }

    bool GhostRun::takePlayers(PlayLayer* layer) {
        if (valid() && m_layer == layer) return true;
        if (m_generation == pool.generation) givePlayersBack();
        else {
            m_g1 = m_g2 = nullptr;
            m_snapshots.clear();
            m_kept = nullptr;
        }
        m_layer = layer;
        m_g1 = borrow(layer, true);
        m_g2 = borrow(layer, true);
        m_generation = pool.generation;
        if (!m_g1 || !m_g2) {
            givePlayersBack();
            return false;
        }
        return true;
    }

    void GhostRun::givePlayersBack() {
        clearSnapshots();
        giveBack(m_g1, true, m_generation);
        giveBack(m_g2, true, m_generation);
        m_g1 = m_g2 = nullptr;
    }

    void GhostRun::clearSnapshots() {
        for (auto& s : m_snapshots) {
            giveBack(s.a, false, m_generation);
            giveBack(s.b, false, m_generation);
        }
        m_snapshots.clear();
        giveBack(m_kept, false, m_generation);
        m_kept = nullptr;
        m_keepAt = -1;
        m_settle = 0;
    }

    void GhostRun::finish(GhostResult::Kind kind, std::string why) {
        m_done = true;
        m_result.steps = m_step;
        if (m_result.hitStep >= 0) {
            m_result.kind = GhostResult::Kind::Failed;
            return;
        }
        if (kind == GhostResult::Kind::Completed && m_result.movers && m_stopAtStep < 0) {
            m_result.kind = GhostResult::Kind::Uncertain;
            m_result.why = fmt::format("it reached the end ({} steps), but this level has move, rotate or toggle triggers and the ghost does "
                "not run them: a moving block or spike may be somewhere else in the real level. Check it with a real playback.", m_step);
            return;
        }
        m_result.kind = kind;
        m_result.why = std::move(why);
    }

    void GhostRun::cancel() {
        if (m_done) return;
        m_done = true;
        m_result.kind = GhostResult::Kind::Cancelled;
    }

    float GhostRun::progress() const {
        if (m_samples.empty() || m_levelLength <= 0.f) return 0.f;
        return std::clamp(m_samples.back().x / m_levelLength, 0.f, 1.f);
    }

    size_t GhostRun::eventIndexFor(int step) const {
        // the inputs of the steps before `step` were given already
        int lastGiven = (step - 1) * m_unit;
        return static_cast<size_t>(std::upper_bound(m_events.begin(), m_events.end(), lastGiven,
            [](int f, Event const& e) { return f < e.frame; }) - m_events.begin());
    }

    void GhostRun::resetRun() {
        m_samples.clear();
        m_sampleBase = 0;
        m_step = 0;
        m_startStep = 0;
        m_eventIndex = 0;
        m_held1 = m_held2 = false;
        m_active2 = m_startDual;
        m_mem1 = {};
        m_mem2 = {};
        m_disabled.clear();
        m_floor = {};
        m_lastX = -1e9f;
        m_stuckSteps = 0;
        m_afterHit = 0;
        m_nextSnap = SNAP_EVERY;
        m_done = false;
        bool movers = m_result.movers;
        m_result = {};
        m_result.movers = movers;
        if (auto* s1 = startCopy(1)) copyFull(m_g1, s1);
        if (auto* s2 = startCopy(2)) copyFull(m_g2, s2);
        else copyFull(m_g2, m_g1);
        m_held1 = gameHolds(m_g1);
        m_held2 = gameHolds(m_g2);
    }

    bool GhostRun::begin(PlayLayer* layer, Macro const& source) {
        clearSnapshots();
        m_result = {};
        m_done = true;
        if (!layer) {
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "no level is open";
            return false;
        }
        auto* s1 = startCopy(1);
        if (!s1) {
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "this attempt did not begin at 0%: restart the level, then open the editor again";
            return false;
        }
        // a start position, or a macro recorded from another start: the ghost would start in the wrong place
        if (!source.path.empty() && source.startFrame == 0) {
            auto const& first = source.path.front();
            if (std::abs(first.x - s1->getPositionX()) > 60.f) {
                m_result.kind = GhostResult::Kind::NoStart;
                m_result.why = fmt::format("this level started at x {:.0f}, the macro starts at x {:.0f} (a start position?): open the level from its real start",
                    s1->getPositionX(), first.x);
                return false;
            }
        }
        if (!takePlayers(layer)) {
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "could not make the hidden players";
            return false;
        }
        m_twoPlayer = source.twoPlayer;
        m_startDual = startIsDual();
        m_events = source.events;
        m_path = source.path;
        m_unit = std::max(1, stepUnit(source));
        m_levelLength = layer->m_levelLength;
        m_stopAtStep = -1;
        m_stopOnHit = false;
        m_snapshotsOn = true;
        m_result.movers = levelScan.done && (levelScan.moving > 0 || levelScan.toggled > 0);
        resetRun();
        return true;
    }

    bool GhostRun::beginFrom(PlayLayer* layer, PlayerObject* from, bool held, std::vector<Event> const& events, int stopAtStep, bool stopOnHit, int keepAtStep,
        int settleSteps) {
        clearSnapshots();
        m_result = {};
        m_done = true;
        if (!layer || !from || !takePlayers(layer)) {
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "could not make the hidden players";
            return false;
        }
        m_twoPlayer = false;
        m_startDual = false;
        m_events = events;
        m_path.clear();
        m_unit = 1;
        m_levelLength = layer->m_levelLength;
        m_stopAtStep = stopAtStep;
        m_stopOnHit = stopOnHit;
        m_snapshotsOn = false;
        m_samples.clear();
        m_sampleBase = 0;
        m_step = 0;
        m_startStep = 0;
        m_eventIndex = 0;
        m_active2 = false;
        m_mem1 = {};
        m_mem2 = {};
        m_disabled.clear();
        m_floor = {};
        m_lastX = -1e9f;
        m_stuckSteps = 0;
        m_afterHit = 0;
        m_nextSnap = SNAP_EVERY;
        copyFull(m_g1, from);
        copyFull(m_g2, from);
        m_held1 = held;
        m_held2 = false;
        m_keepAt = keepAtStep;
        m_bend = {};
        m_settle = std::max(0, settleSteps);
        m_sawAir = false;
        m_groundRun = 0;
        m_done = false;
        return true;
    }

    void GhostRun::takeSnapshot() {
        Snapshot s;
        s.step = m_step;
        s.a = borrow(m_layer, false);
        if (!s.a) return;
        copyFull(s.a, m_g1);
        if (m_active2 || m_twoPlayer) {
            s.b = borrow(m_layer, false);
            if (s.b) copyFull(s.b, m_g2);
        }
        s.held1 = m_held1;
        s.held2 = m_held2;
        s.active2 = m_active2;
        s.mem1 = m_mem1;
        s.mem2 = m_mem2;
        s.disabled = m_disabled;
        s.floor = m_floor;
        m_snapshots.push_back(std::move(s));
    }

    void GhostRun::restoreSnapshot(Snapshot const& s) {
        copyFull(m_g1, s.a);
        if (s.b) copyFull(m_g2, s.b);
        m_held1 = s.held1;
        m_held2 = s.held2;
        m_active2 = s.active2;
        m_step = s.step;
        m_mem1 = s.mem1;
        m_mem2 = s.mem2;
        m_disabled = s.disabled;
        m_floor = s.floor;
    }

    void GhostRun::edit(std::vector<Event> const& events, int fromStamp) {
        m_events = events;
        if (!valid()) {
            m_done = true;
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "the level was closed";
            return;
        }
        // the latest saved state that comes before the change (the inputs it already had are all unchanged)
        int keep = -1;
        for (int i = static_cast<int>(m_snapshots.size()) - 1; i >= 0; --i) {
            if ((m_snapshots[static_cast<size_t>(i)].step - 1) * m_unit < fromStamp) {
                keep = i;
                break;
            }
        }
        for (size_t i = static_cast<size_t>(keep + 1); i < m_snapshots.size(); ++i) {
            giveBack(m_snapshots[i].a, false, m_generation);
            giveBack(m_snapshots[i].b, false, m_generation);
        }
        m_snapshots.resize(static_cast<size_t>(keep + 1));
        if (keep < 0) {
            resetRun();
            return;
        }
        restoreSnapshot(m_snapshots[static_cast<size_t>(keep)]);
        m_eventIndex = eventIndexFor(m_step);
        size_t keepSamples = static_cast<size_t>(std::max(0, m_step - m_sampleBase));
        if (m_samples.size() > keepSamples) m_samples.resize(keepSamples);
        m_done = false;
        if (m_result.hitStep >= m_step) {
            m_result.hitStep = -1;
            m_result.hitStamp = -1;
            m_result.hitPlayer = 0;
            m_result.killerId = 0;
            m_result.lastEvent = -1;
        }
        m_result.kind = GhostResult::Kind::Running;
        m_result.why.clear();
        m_lastX = m_samples.empty() ? -1e9f : m_samples.back().x;
        m_stuckSteps = 0;
        m_afterHit = 0;
        m_nextSnap = m_step + SNAP_EVERY;
    }

    bool GhostRun::forkFrom(PlayLayer* layer, GhostRun const& base, std::vector<Event> const& events, int fromStamp, int stopAtStep, bool stopOnHit) {
        clearSnapshots();
        m_result = {};
        m_done = true;
        if (!base.valid() || base.m_layer != layer || !takePlayers(layer)) {
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "the base run is not available";
            return false;
        }
        m_twoPlayer = base.m_twoPlayer;
        m_startDual = base.m_startDual;
        m_events = events;
        m_path = base.m_path;
        m_unit = base.m_unit;
        m_levelLength = base.m_levelLength;
        m_stopAtStep = stopAtStep;
        m_stopOnHit = stopOnHit;
        m_snapshotsOn = false;
        m_result.movers = base.m_result.movers;
        Snapshot const* from = nullptr;
        for (auto const& s : base.m_snapshots) {
            if ((s.step - 1) * m_unit < fromStamp) from = &s;
        }
        resetRun();
        if (from) restoreSnapshot(*from);
        m_startStep = m_step;
        m_sampleBase = m_step;
        m_eventIndex = eventIndexFor(m_step);
        // where the base run was just before the fork (for the stuck check and the teleport line break)
        int baseIndex = m_step - 1 - base.m_sampleBase;
        if (baseIndex >= 0 && static_cast<size_t>(baseIndex) < base.m_samples.size()) m_lastX = base.m_samples[static_cast<size_t>(baseIndex)].x;
        // a death before the fork point is still this macro's death
        if (base.m_result.hitStep >= 0 && base.m_result.hitStep < m_step) {
            m_result.hitStep = base.m_result.hitStep;
            m_result.hitStamp = base.m_result.hitStamp;
            m_result.hitPlayer = base.m_result.hitPlayer;
            m_result.hitX = base.m_result.hitX;
            m_result.hitY = base.m_result.hitY;
            m_result.hitPct = base.m_result.hitPct;
            m_result.hitMode = base.m_result.hitMode;
            m_result.killerId = base.m_result.killerId;
            m_result.lastEvent = base.m_result.lastEvent;
        }
        m_done = false;
        return true;
    }

    bool GhostRun::positionAt(int stamp, float& x, float& y, int player) const {
        if (m_samples.empty()) return false;
        auto it = std::upper_bound(m_samples.begin(), m_samples.end(), stamp, [](int f, GhostSample const& s) { return f < s.stamp; });
        if (it == m_samples.begin()) return false;
        auto const& s = *(it - 1);
        if (player == 2) {
            if (!s.second) return false;
            x = s.x2;
            y = s.y2;
        }
        else {
            x = s.x;
            y = s.y;
        }
        return true;
    }

    void GhostRun::enterDual() {
        // the game's dual portal: Player 2 appears on Player 1, with gravity the other way
        copyFull(m_g2, m_g1);
        m_g2->flipGravity(!m_g1->m_isUpsideDown, true);
        bool want = m_twoPlayer ? heldAt(m_events, 2, m_step * m_unit) : buf.held1;
        if (gameHolds(m_g2) != want) pressGhost(m_g2, want);
        else buf.held2 = want;
        m_active2 = true;
        ++m_result.duals;
    }

    void GhostRun::portalHit(GameObject* object, int player, bool pressedNow) {
        if (!object) return;
        auto type = object->m_objectType;
        auto* icon = player == 2 ? m_g2 : m_g1;
        auto& taken = player == 2 ? m_mem2.harmless : m_mem1.harmless;
        if (type == GameObjectType::DualPortal) {
            taken.insert(object);
            if (player == 1 && !m_active2) enterDual();
        }
        else if (type == GameObjectType::SoloPortal) {
            taken.insert(object);
            m_active2 = false;
        }
        else if (type == GameObjectType::TeleportPortal || (type == GameObjectType::TeleportOrb && pressedNow)) {
            auto* blue = typeinfo_cast<TeleportPortalObject*>(object);
            if (blue && blue->m_orangePortal) {
                taken.insert(object);
                moveBy(icon, blue->m_orangePortal->getPosition() - blue->getPosition());
                ++m_result.teleports;
            }
        }
    }

    bool GhostRun::step(PlayLayer* layer, double budgetMs) {
        if (m_done) return false;
        if (!layer || layer != m_layer || GameManager::get()->m_playLayer != layer || !valid()) {
            m_done = true;
            m_result.kind = GhostResult::Kind::NoStart;
            m_result.why = "the level was closed";
            return false;
        }
        if (m_result.hitStep >= 0 && (m_stopOnHit || m_step - m_result.hitStep >= AFTER_HIT_STEPS)) {
            finish(GhostResult::Kind::Failed);
            return false;
        }
        if (m_runTo >= 0 && m_step >= m_runTo) return true;   // (it waits for more)
        // a saved state, at a slice boundary only (the hidden players' layer is cleaned after every slice)
        if (m_snapshotsOn && m_step >= m_nextSnap) {
            takeSnapshot();
            m_nextSnap = m_step + SNAP_EVERY;
        }
        auto began = std::chrono::steady_clock::now();
        BufKeep keep;
        buf.ghost1 = m_g1;
        buf.ghost2 = m_g2;
        buf.smart = true;
        buf.orbClick = false;
        buf.orbAfterFirst = false;
        buf.haveRealRect = false;
        buf.haveStartRects = false;
        buf.trackMovers = false;
        buf.predictMovers = false;
        buf.portalPredict = true;
        buf.fullState = true;
        buf.ghostShiftX = 0.f;
        buf.held1 = m_held1;
        buf.held2 = m_held2;
        buf.autoAt1 = buf.autoAt2 = -1;
        buf.auto1 = buf.auto2 = false;
        buf.orbUsedTick = -1;
        buf.firstUsedRing = nullptr;
        std::vector<CCPoint> chunk;   // only its length is used: a death notes which step of this slice it came in
        chunk.reserve(512);
        int hitLocal = -1;
        buf.recordPath = &chunk;
        buf.recordThroughHits = true;
        buf.recordPathCollision = &hitLocal;
        buf.throughKiller = nullptr;
        buf.throughNote.clear();
        buf.simulating = true;
        std::swap(buf.simDisabled, m_disabled);
        struct Floor {
            corridor::Run& mine;
            explicit Floor(corridor::Run& r) : mine(r) { std::swap(corridor::run, mine); }
            ~Floor() { std::swap(corridor::run, mine); }
        } floor_(m_floor);
        struct Bent {
            explicit Bent(late::Bend& b) { late::ghostBend = &b; }
            ~Bent() { late::ghostBend = nullptr; }
        } bent(m_bend);
        // the hooks see the object memory of the icon that moves (swapped in and out, nothing is copied)
        int lent = 0;
        auto lend = [&](int who) {
            if (lent == who) return;
            auto swapWith = [](Memory& m) {
                std::swap(buf.simUsed, m.used);
                std::swap(buf.orbsUsed, m.orbs);
                std::swap(buf.harmless, m.harmless);
            };
            if (lent == 1) swapWith(m_mem1);
            else if (lent == 2) swapWith(m_mem2);
            if (who == 1) swapWith(m_mem1);
            else if (who == 2) swapWith(m_mem2);
            lent = who;
        };
        markLevelNodes(layer);
        movers.clear();
        float dt = stepDt();
        int sliceStart = m_step;
        int done = 0;
        while (true) {
            int stamp = m_step * m_unit;
            // the macro's inputs of this step (2-player: Player 2's go to Player 2 in a dual, to the one icon otherwise)
            bool pressed1 = false, pressed2 = false;
            while (m_eventIndex < m_events.size() && m_events[m_eventIndex].frame <= stamp) {
                auto const& e = m_events[m_eventIndex++];
                if (m_twoPlayer && e.player == 2 && m_active2) {
                    lend(2);
                    pressGhost(m_g2, e.down);
                    pressed2 = pressed2 || e.down;
                }
                else {
                    lend(1);
                    pressGhost(m_g1, e.down);
                    pressed1 = pressed1 || e.down;
                    if (m_active2 && !m_twoPlayer) {
                        lend(2);
                        pressGhost(m_g2, e.down);
                        pressed2 = pressed2 || e.down;
                    }
                }
            }
            buf.simTick = done;
            lend(1);
            advanceGhost(m_g1, dt);
            if (m_active2) {
                lend(2);
                advanceGhost(m_g2, dt);
            }
            int hitBefore = hitLocal;
            buf.ghostPortal = nullptr;
            lend(1);
            checkGhost(layer, m_g1, dt);
            GameObject* portal1 = buf.ghostPortal;
            bool hitBy1 = hitBefore < 0 && hitLocal >= 0;
            GameObject* portal2 = nullptr;
            if (m_active2) {
                buf.ghostPortal = nullptr;
                lend(2);
                checkGhost(layer, m_g2, dt);
                portal2 = buf.ghostPortal;
            }
            buf.ghostDied = false;
            chunk.push_back(m_g1->getPosition());
            if (portal1) {
                lend(1);
                portalHit(portal1, 1, pressed1);
            }
            if (portal2 && m_active2) {
                lend(2);
                portalHit(portal2, 2, pressed2);
            }

            GhostSample s;
            s.stamp = stamp;
            s.x = m_g1->getPositionX();
            s.y = m_g1->getPositionY();
            s.second = m_active2;
            if (m_active2) {
                s.x2 = m_g2->getPositionX();
                s.y2 = m_g2->getPositionY();
                s.mode2 = static_cast<uint8_t>(studioModeOf(m_g2));
                s.held2 = gameHolds(m_g2);
                s.rot2 = m_g2->getRotation();
                s.mx2 = m_g2->m_position.x;
                s.my2 = m_g2->m_position.y;
                s.vy2 = m_g2->m_yVelocity;
                s.flip2 = m_g2->m_isUpsideDown;
            }
            s.mode = static_cast<uint8_t>(studioModeOf(m_g1));
            s.held = gameHolds(m_g1);
            s.rot = m_g1->getRotation();
            s.mx = m_g1->m_position.x;
            s.my = m_g1->m_position.y;
            s.vy = m_g1->m_yVelocity;
            s.flip = m_g1->m_isUpsideDown;
            s.mini = m_g1->m_vehicleSize < 0.9f;
            if (!m_samples.empty()) {
                auto const& prev = m_samples.back();
                s.jump = std::hypot(s.x - prev.x, s.y - prev.y) > TELEPORT_JUMP;
            }
            m_samples.push_back(s);

            if (hitLocal >= 0 && m_result.hitStep < 0) {
                m_result.hitStep = sliceStart + hitLocal;
                size_t index = static_cast<size_t>(std::clamp(m_result.hitStep - m_sampleBase, 0, static_cast<int>(m_samples.size()) - 1));
                auto const& at = m_samples[index];
                m_result.hitStamp = at.stamp;
                m_result.hitPlayer = hitBy1 ? 1 : 2;
                m_result.hitX = m_result.hitPlayer == 2 ? at.x2 : at.x;
                m_result.hitY = m_result.hitPlayer == 2 ? at.y2 : at.y;
                m_result.hitMode = m_result.hitPlayer == 2 ? at.mode2 : at.mode;
                m_result.hitPct = m_levelLength > 0.f ? std::clamp(at.x / m_levelLength * 100.f, 0.f, 100.f) : 0.f;
                if (auto* killer = buf.throughKiller) m_result.killerId = killer->m_objectID;
                m_result.killNote = buf.throughNote;
                // the last input before the collision
                auto last = std::upper_bound(m_events.begin(), m_events.end(), at.stamp, [](int f, Event const& e) { return f < e.frame; });
                m_result.lastEvent = last == m_events.begin() ? -1 : static_cast<int>(last - m_events.begin()) - 1;
            }
            ++m_step;
            ++done;
            if (m_step == m_keepAt && !m_kept) {
                m_kept = borrow(m_layer, false);
                if (m_kept) copyFull(m_kept, m_g1);
            }
            // a jump that landed and stayed on a surface: alive (only after the kept step, so the kept state is there)
            if (m_settle > 0) {
                if (!m_g1->m_isOnGround) {
                    m_sawAir = true;
                    m_groundRun = 0;
                }
                else if (m_sawAir && ++m_groundRun >= m_settle && m_step > m_keepAt && m_result.hitStep < 0) {
                    finish(GhostResult::Kind::Completed);
                    break;
                }
            }

            float x = s.x;
            if (x > m_lastX + 0.01f) {
                m_lastX = x;
                m_stuckSteps = 0;
            }
            else if (++m_stuckSteps > 240 * 8) {
                finish(GhostResult::Kind::Uncertain, "the icon stopped moving forward for 8 seconds (a platformer part, or stuck)");
                break;
            }
            if (m_levelLength > 0.f && x >= m_levelLength) {
                finish(GhostResult::Kind::Completed);
                break;
            }
            if (m_result.hitStep >= 0 && (m_stopOnHit || m_step - m_result.hitStep >= AFTER_HIT_STEPS)) {
                finish(GhostResult::Kind::Failed);
                break;
            }
            if (m_stopAtStep >= 0 && m_step >= m_stopAtStep) {
                finish(GhostResult::Kind::Completed);
                break;
            }
            if (m_step >= m_maxSteps) {
                finish(GhostResult::Kind::Uncertain, "the run is longer than 15 minutes of level");
                break;
            }
            if (m_runTo >= 0 && m_step >= m_runTo) break;
            if (m_snapshotsOn && m_step >= m_nextSnap) break;   // the saved state is taken at the start of the next slice
            if ((done & 7) == 0 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() > budgetMs) break;
        }
        lend(0);
        std::swap(buf.simDisabled, m_disabled);
        // orbs this slice only touched are not "used" (only the used-orb set blocks an orb)
        for (auto const& snap : buf.snapshots) {
            if (snap.object && typeinfo_cast<RingObject*>(snap.object)) {
                m_mem1.used.erase(snap.object);
                m_mem2.used.erase(snap.object);
            }
        }
        restoreObjects();
        sweepLive();
        m_g1->stopAllActions();
        m_g2->stopAllActions();
        m_held1 = buf.held1;
        m_held2 = buf.held2;
        m_g1->setVisible(false);
        m_g2->setVisible(false);
        return !m_done;
    }
}

// ---------------------------------------------------------------- the Macro tab's GHOST TEST
namespace synca::mc {

    namespace {
        std::string ghostStatus = "Not run yet.";

        class GhostTester : public CCNode {
        public:
            GhostRun run;
            PlayLayer* layer = nullptr;

            static GhostTester* create(PlayLayer* layer) {
                auto* t = new GhostTester();
                if (t && t->init()) {
                    t->autorelease();
                    t->layer = layer;
                    return t;
                }
                delete t;
                return nullptr;
            }

            void update(float) override {
                if (GameManager::get()->m_playLayer != layer) {
                    ghostStatus = "Ghost: stopped (you left the level).";
                    this->removeFromParentAndCleanup(true);
                    return;
                }
                // more time per frame while the game is paused (the menu is open), little while you play
                run.step(layer, layer->m_isPaused ? 10.0 : 2.0);
                if (!run.done()) {
                    ghostStatus = fmt::format("Ghost: running... {:.1f}% ({} steps)", run.progress() * 100.f, run.stepNow());
                    return;
                }
                ghostStatus = run.result().text();
                postMessage(ghostStatus);
                this->removeFromParentAndCleanup(true);
            }
        };
    }

    std::string ghostLine() {
        return ghostStatus;
    }

    void ghostTest() {
        auto* layer = GameManager::get()->m_playLayer;
        auto* scene = CCDirector::get()->getRunningScene();
        if (!layer || !scene) {
            ghostStatus = "Ghost: open the level of the macro first.";
            postMessage(ghostStatus);
            return;
        }
        if (macro().events.empty()) {
            ghostStatus = "Ghost: no macro loaded.";
            postMessage(ghostStatus);
            return;
        }
        if (auto* old = scene->getChildByID("synca-ghost-test")) {
            old->removeFromParentAndCleanup(true);
            ghostStatus = "Ghost: cancelled.";
            postMessage(ghostStatus);
            return;   // a second press cancels
        }
        auto* tester = GhostTester::create(layer);
        if (!tester) return;
        if (!tester->run.begin(layer, macro())) {
            ghostStatus = tester->run.result().text();
            postMessage(ghostStatus);
            return;
        }
        tester->setID("synca-ghost-test");
        scene->addChild(tester);
        tester->scheduleUpdate();
        ghostStatus = "Ghost: running...";
        postMessage("Ghost test started (press Ghost test again to cancel).");
    }
}
