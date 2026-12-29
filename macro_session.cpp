#include "macro.hpp"
#include "macro_ghost.hpp"
#include "macro_guide.hpp"
#include "render.hpp"
#include "late_save.hpp"
#include "macro_window.hpp"
#include "macro_session.hpp"
#include "stepper.hpp"
#include "crash_guard.hpp"
#include "macro_recover.hpp"
#include "input_scheduler.hpp"
#include <atomic>
#include <chrono>
#include <thread>

#include <Geode/modify/PlayLayer.hpp>
#include <Geode/utils/file.hpp>
#include <ctime>
#include <fstream>

// MACRO 2.0: THE RECORDER AND THE PLAYER IN THE GAME (milestone 1, with the fixes of 1.1).
//
// STEPS. Every input is stamped with the game's step counter (GJGameState::m_currentProgress) of the physics step it belongs to
// (macro::inputFrame: the step that is running, or the next one between steps). Playback hands every input to the game at the start of
// that same step (processCommands hook, before the game's own step). The TIMING line measures the counter once per level.
//
// SESSIONS. Record and Play start at an attempt start (the level opening, a restart or a practice respawn); at 0% they start at once.
// The session never uses a pointer without checking that it is still the game's current level. Leaving the level, a new level, or the
// level's end ends it: a recording is closed (nothing left held) and kept in macros2/autosave; playback lets go of what it holds.
// While a session runs, Synca's input buffer and Click Between Frames are switched off (both settings on the Macro tab, on by default)
// and put back when it ends; if the game closes meanwhile they are put back the next time a level opens.
//
// ONE PATH + THE PRACTICE FIX. The game's own practice checkpoint does not bring the player back exactly (tiny differences in speed,
// rotation or position are enough to break a wave spam later). So when you place a checkpoint during a recording, Synca keeps an exact
// copy of both icons (every physics value, kept in hidden player objects) and how many inputs the macro had at that moment. When you
// respawn there, the game restores its checkpoint first, then Synca puts the exact copy back and drops exactly the inputs that came after
// the checkpoint (by count, not by guessing step numbers). It also checks the game's step counter: the step that really followed the
// checkpoint in your first pass is known from the recorded path; if the restored counter says otherwise, the inputs after the respawn
// are numbered the way an uninterrupted run will meet them (and the log says so). A restart (no checkpoint) or a frame-stepper step back
// drops everything from that step on.
//
// DRIFT. During playback the icon's position is compared with the recorded path every step; the first step that differs is written to the
// log with how far it was and how many steps after a practice respawn of the recording it came.

namespace synca::mc {

    namespace {
        constexpr char const* CBF_ID = "syzzi.click_between_frames";
        constexpr size_t MAX_CHECKPOINTS = 64;

        State st = State::Idle;
        Macro cur;
        PlayLayer* owner = nullptr;   // compared only, never used without GameManager agreeing it is the current level
        bool attemptStart = false;
        int recFrame = -1;            // recording: the game's step counter at the last step
        int stampOffset = 0;          // recording: added to the counter after a practice respawn that numbered the steps differently
        size_t playIndex = 0;
        int lastPlayFrame = -1;       // playback: the stamp (counter + playOffset) of the last step
        int playOffset = 0;           // v1.77.5: playback after a practice respawn: added to the counter so the steps keep the first pass's numbers
        // v1.77.5 teleport check (playback): where P1 was after the last step, and how the level's teleports lined up with the recording's
        bool lastPosValid = false;
        float lastPosX = 0.f, lastPosY = 0.f;
        int teleportsSame = 0, teleportsOff = 0;
        int playEnd = 0;
        bool isSending = false;
        std::filesystem::path savedPath;
        size_t loadCursor = 0;
        std::string message = "Nothing recorded yet.";
        int hudCountdown = 0;

        // drift report (playback)
        bool driftReported = false;
        int driftSteps = 0;
        float driftWorst = 0.f;
        // v1.82.0 follow the path (playback): steps put back on their exact recorded state, the biggest correction, steps left alone,
        // steps where the button was not in the recorded state
        int followSteps = 0, followOff = 0, heldOff = 0;
        bool followOn = true;
        float followWorst = 0.f;

        // ---- the practice fix: exact copies of the icons at every checkpoint of this recording
        struct Exact {
            PlayerObject* seed = nullptr;
            CCPoint pos;
            CCPoint position;
            CCPoint lastPosition;
            float rotation = 0.f;
            bool rotating = false;
            float rotationSpeed = 0.f;
            float rotateSpeed = 0.f;
            double yVelocity = 0.0;
            int mode = 0;
            float size = 1.f;
        };
        struct Kept {
            CheckpointObject* checkpoint = nullptr;   // compared only
            int frame = 0;
            size_t events = 0, raw = 0, path = 0;
            bool hasP2 = false;
            Exact p1, p2;
            // v1.77.4: the stamp of the first step that ran after this checkpoint in the first pass (fixed once; a respawn numbers its
            // first step with it). Before, it was read again from the path of the LAST try, which each respawn had numbered one step
            // later: the offset grew by a step per respawn and every input after it was recorded later and later.
            int next = -(1 << 30);
        };
        static constexpr int NO_NEXT = -(1 << 30);
        std::vector<Kept> kept;
        // v1.77.4: after a respawn, the first step that really runs is numbered `reanchorNext`; inputs since the respawn are moved with it
        int reanchorNext = NO_NEXT;
        size_t reanchorEvents = 0, reanchorRaw = 0;
        CheckpointObject* pendingLoad = nullptr;

        // the exact copy of the icons at 0% of the open level (the ghost's start)
        Exact start1, start2;
        bool startDual = false;
        PlayLayer* startLayer = nullptr;

        struct Probe {
            bool active = false;
            bool done = false;
            int ticks0 = 0;
            unsigned progress0 = 0;
            double time0 = 0.0;
            int calls = 0;
        } probe;
        std::string timing = "Not measured yet (open a level and play one second).";

        bool alive(PlayLayer* layer) {
            return layer && owner == layer && GameManager::get()->m_playLayer == layer;
        }

        int levelIdOf(PlayLayer* layer) {
            return layer && layer->m_level ? layer->m_level->m_levelID.value() : 0;
        }

        std::string levelNameOf(PlayLayer* layer) {
            return layer && layer->m_level ? std::string(layer->m_level->m_levelName) : std::string();
        }

        bool twoPlayerOf(PlayLayer* layer) {
            return layer && layer->m_level && layer->m_level->m_twoPlayerMode;
        }

        bool secondIconOf(PlayLayer* layer) {
            return layer->m_player2 && (twoPlayerOf(layer) || layer->m_gameState.m_isDualMode);
        }

        std::string cleanName(std::string const& name) {
            std::string out;
            for (char c : name) {
                unsigned char u = static_cast<unsigned char>(c);
                if (std::isalnum(u) || c == ' ' || c == '-' || c == '_' || c == '.' || c == '(' || c == ')') out.push_back(c);
            }
            while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
            return out.empty() ? std::string("macro") : out;
        }

        std::string defaultName(PlayLayer* layer) {
            auto now = std::time(nullptr);
            std::tm local {};
            localtime_s(&local, &now);
            std::string level = levelNameOf(layer);
            if (level.empty()) level = "Level";
            return fmt::format("{} {:02}-{:02} {:02}-{:02}", cleanName(level), local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min);
        }

        std::filesystem::path folder() {
            auto dir = synca::compat::saveDir() / "macros2";
            std::error_code ec;
            std::filesystem::create_directories(dir / "autosave", ec);
            return dir;
        }

        void note(std::string const& text) {
            message = text;
            say("MACRO: {}", text);
        }

        // ---- what a session switches off while it runs: Click Between Frames and Synca's input buffer
        void cbfOff() {
            if (!Mod::get()->getSavedValue<bool>("mc-disable-cbf", true)) return;
            if (Mod::get()->getSavedValue<bool>("mc-cbf-pending", false)) return;   // already off for this session
            auto* cbf = Loader::get()->getLoadedMod(CBF_ID);
            if (!cbf) return;
            bool before = cbf->getSettingValue<bool>("soft-toggle");
            Mod::get()->setSavedValue("mc-cbf-prev", before);
            Mod::get()->setSavedValue("mc-cbf-pending", true);
            cbf->setSettingValue<bool>("soft-toggle", true);
            say("MACRO: Click Between Frames off for the session (Disable CBF was {}, is now {})", before, cbf->getSettingValue<bool>("soft-toggle"));
        }

        void cbfRestore() {
            if (!Mod::get()->getSavedValue<bool>("mc-cbf-pending", false)) return;
            auto* cbf = Loader::get()->getLoadedMod(CBF_ID);
            if (!cbf) return;
            bool before = Mod::get()->getSavedValue<bool>("mc-cbf-prev", false);
            cbf->setSettingValue<bool>("soft-toggle", before);
            Mod::get()->setSavedValue("mc-cbf-pending", false);
            say("MACRO: Click Between Frames put back (Disable CBF = {})", before);
        }

        // v1.77.0 (M4): the buffer is SUSPENDED for the session (buf.suspended): the saved stage and profile are never written, so nothing
        // can be left behind by a crash, a death, a restart or a closed game. (Before 1.77 the stage itself was set to OFF and saved, with a
        // pending flag to put it back: such a flag left by an old version is honoured once.)
        void bufferOff() {
            if (!Mod::get()->getSavedValue<bool>("mc-buffer-off", true) || buf.suspended) return;
            buf.suspended = true;
            resetPending();
            applyStage();
            if (auto* layer = GameManager::get()->m_playLayer; layer && buf.appliedInput != buf.realInput) sendButton(layer, buf.realInput);
            refreshAutoTag();
            say("MACRO: Sora's input buffer suspended for the session (your stage {} is untouched)", buf.stage);
        }

        void bufferRestore() {
            if (Mod::get()->getSavedValue<bool>("mc-buffer-pending", false)) {
                int before = static_cast<int>(Mod::get()->getSavedValue<int64_t>("mc-buffer-prev", 0));
                Mod::get()->setSavedValue("mc-buffer-pending", false);
                studioSetStage(std::clamp(before, 0, STUDIO_STAGE_OFF));
                say("MACRO: Sora's input buffer put back (stage {}, left off by an older version)", before);
            }
            if (!buf.suspended) return;
            buf.suspended = false;
            resetPending();
            applyStage();
            refreshAutoTag();
            say("MACRO: Sora's input buffer back (stage {})", buf.stage);
        }

        // v1.84.7: late click rescue alone keeps the buffer ON (it is part of normal play; the rescue already ignores the presses the
        // buffer gives). Only a macro recording / playback suspends it. CBF stays off for all three (whole physics steps).
        bool macroRuns() { return st == State::Recording || st == State::Playing; }
        void envOn() {
            if (macroRuns()) bufferOff();
            else bufferRestore();
            cbfOff();
        }

        void envOff() {
            bufferRestore();
            cbfRestore();
        }

        // THE BOT ENVIRONMENT: Synca's input buffer and Click Between Frames are off while a macro records or plays, late click rescue is on
        // or the click guide is on (each needs the game to take your inputs on whole physics steps, untouched); put back when none is
        bool envApplied = false;

        bool envWanted() {
            // v1.83.4: the click guide no longer pauses the buffer (while it was on, every stage read OFF and the wave assist never
            // saw a click); a macro recording / playback and late click rescue turn CBF off; only the macro suspends the buffer (envOn)
            return st == State::Recording || st == State::Playing || late::settings.rescue;
        }

        // ---- inputs to the game (playback)
        void sendInput(PlayLayer* layer, bool down, int player) {
            isSending = true;
            sched::execute(layer, down, player != 2, sched::Source::Macro);
            isSending = false;
            if (player != 2) buf.realInput = buf.appliedInput = down;
        }

        PlayerObject* iconOf(PlayLayer* layer, int player) {
            return player == 2 ? layer->m_player2 : layer->m_player1;
        }

        // ---- the practice fix
        // v1.65.0: the hidden icon copies are reused (a pool) instead of being built and destroyed for every checkpoint: placing checkpoints
        // fast in a dual part made and freed two full game icons each time
        std::vector<PlayerObject*> seedPool;
        PlayLayer* poolLayer = nullptr;
        constexpr size_t POOL_MAX = 8;

        PlayerObject* takeSeed(PlayLayer* layer) {
            if (poolLayer != layer) {
                seedPool.clear();   // copies made for another level: dropped, never touched again (that level may be gone)
                poolLayer = layer;
            }
            if (!seedPool.empty()) {
                auto* p = seedPool.back();
                seedPool.pop_back();
                return p;
            }
            return macro::makeSeedPlayer(layer);
        }

        void freeExact(Exact& x) {
            if (x.seed && poolLayer && poolLayer == owner && seedPool.size() < POOL_MAX) seedPool.push_back(x.seed);
            else macro::freeSeedPlayer(x.seed);
            x.seed = nullptr;
        }

        void freePool() {
            for (auto* p : seedPool) macro::freeSeedPlayer(p);
            seedPool.clear();
        }

        void clearKept() {
            for (auto& k : kept) {
                freeExact(k.p1);
                freeExact(k.p2);
            }
            kept.clear();
            pendingLoad = nullptr;
        }

        // a state that can be trusted: a real icon with finite numbers
        bool sane(PlayerObject* p) {
            if (!p) return false;
            auto pos = p->getPosition();
            return std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(p->m_yVelocity) && std::isfinite(p->getRotation()) &&
                std::abs(pos.x) < 1e7f && std::abs(pos.y) < 1e7f;
        }

        bool capture(Exact& x, PlayLayer* layer, PlayerObject* real) {
            if (!sane(real)) {
                cg::crumb("checkpoint snapshot REJECTED: the icon's numbers are not valid");
                return false;
            }
            if (!x.seed) x.seed = takeSeed(layer);
            if (!x.seed || !real) return false;
            bool keepFull = buf.fullState;
            float keepShift = buf.ghostShiftX;
            buf.fullState = true;
            buf.ghostShiftX = 0.f;
            copyState(x.seed, real);
            buf.fullState = keepFull;
            buf.ghostShiftX = keepShift;
            x.seed->setPosition(real->getPosition());
            x.seed->m_position = real->m_position;
            x.seed->m_lastPosition = real->m_lastPosition;
            x.seed->setRotation(real->getRotation());
            x.seed->m_isRotating = real->m_isRotating;
            x.seed->m_rotationSpeed = real->m_rotationSpeed;
            x.seed->m_rotateSpeed = real->m_rotateSpeed;
            x.seed->m_yVelocity = real->m_yVelocity;
            x.seed->setVisible(false);
            x.pos = real->getPosition();
            x.position = real->m_position;
            x.lastPosition = real->m_lastPosition;
            x.rotation = real->getRotation();
            x.rotating = real->m_isRotating;
            x.rotationSpeed = real->m_rotationSpeed;
            x.rotateSpeed = real->m_rotateSpeed;
            x.yVelocity = real->m_yVelocity;
            x.mode = studioModeOf(real);
            x.size = real->m_vehicleSize;
            return true;
        }

        // the exact copy back onto the real icon (only when the game restored the same gamemode and size)
        bool restore(Exact const& x, PlayerObject* real) {
            if (!x.seed || !real) return false;
            if (studioModeOf(real) != x.mode || std::abs(real->m_vehicleSize - x.size) > 0.01f) return false;
            bool visible = real->isVisible();
            bool keepFull = buf.fullState;
            float keepShift = buf.ghostShiftX;
            buf.fullState = true;
            buf.ghostShiftX = 0.f;
            copyState(real, x.seed);   // made for hidden copies: it also hides its target, so visibility is put back below
            buf.fullState = keepFull;
            buf.ghostShiftX = keepShift;
            real->setVisible(visible);
            real->m_isDead = false;
            real->setPosition(x.pos);
            real->m_position = x.position;
            real->m_lastPosition = x.lastPosition;
            real->setRotation(x.rotation);
            real->m_isRotating = x.rotating;
            real->m_rotationSpeed = x.rotationSpeed;
            real->m_rotateSpeed = x.rotateSpeed;
            real->m_yVelocity = x.yVelocity;
            return true;
        }

        // ---- files
        bool writeFileChecked(std::filesystem::path const& path, std::string const& text);

        bool writeFile(std::filesystem::path const& path, std::string const& text) {
            bool ok = writeFileChecked(path, text);
            if (!ok) cg::crumbf("macro file NOT written: {} (the old file is kept)", path.filename().string());
            return ok;
        }

        // the write itself: temp file, read back and parsed, then it replaces the real one; no game calls (a worker thread may run it)
        bool writeFileChecked(std::filesystem::path const& path, std::string const& text) {
            auto tmp = path;
            tmp += ".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                out << text;
                out.flush();
                if (!out.good()) return false;
            }
            std::error_code ec;
            // v1.65.0 TRANSACTIONAL: the written file is read back and parsed before it replaces the real one (a cut or broken file never
            // takes its place; the old one stays)
            {
                std::ifstream in(tmp, std::ios::binary);
                std::string back((std::istreambuf_iterator<char>(in)), {});
                std::string error;
                if (back.size() != text.size() || !read(back, error)) {
                    std::filesystem::remove(tmp, ec);
                    return false;
                }
            }
            std::filesystem::rename(tmp, path, ec);
            if (ec) {
                std::filesystem::remove(tmp, ec);
                return false;
            }
            return true;
        }

        void autosave() {
            if (cur.events.empty()) return;
            auto path = folder() / "autosave" / (cleanName(cur.name) + ".synca2");
            if (writeFile(path, write(cur))) say("MACRO: kept a copy in macros2/autosave ({})", path.filename().string());
        }

        // v1.65.0 LIVE AUTOSAVE (crash recovery): while recording, the recording is saved every 30 seconds and when a checkpoint is placed
        // (at most every 5 s), to macros2/autosave/recording-live.synca2. The copy is taken on the main thread (a vector copy, not
        // the text), the text is made and written by a worker; one save at a time (a new one waits for the next chance, nothing piles up)
        std::atomic<bool> liveBusy { false };
        std::chrono::steady_clock::time_point liveLast {};

        bool writeFileChecked(std::filesystem::path const& path, std::string const& text);

        void liveAutosave(bool force) {
            if (st != State::Recording || cur.events.empty() || liveBusy.load()) return;
            auto now = std::chrono::steady_clock::now();
            double since = std::chrono::duration<double>(now - liveLast).count();
            if (since < (force ? 1.0 : 5.0)) return;
            liveLast = now;
            liveBusy = true;
            auto copy = std::make_shared<Macro>(cur);
            auto path = cg::liveRecordingPath();
            size_t events = copy->events.size();
            cg::crumbf("live autosave queued ({} events)", events);
            std::thread([copy, path, events] {
                std::string text = write(*copy);
                bool ok = writeFileChecked(path, text);
                geode::queueInMainThread([ok, events] {
                    cg::crumbf("live autosave {} ({} events)", ok ? "written" : "FAILED", events);
                    liveBusy = false;
                });
            }).detach();
        }

        void liveAutosaveTick() {
            if (st != State::Recording) return;
            double since = std::chrono::duration<double>(std::chrono::steady_clock::now() - liveLast).count();
            if (since >= 30.0) liveAutosave(true);
        }

        void liveAutosaveDone() {
            // a recording that ended normally is in its own autosave: the live copy (only for crashes) goes
            std::error_code ec;
            if (!liveBusy.load()) std::filesystem::remove(cg::liveRecordingPath(), ec);
        }

        // ---- v1.77.0 (M4) markers: what the level did to each icon since the last step (a portal, gravity, size, dual, a teleport)
        struct IconSeen {
            bool valid = false;
            int mode = 0;
            bool upside = false, mini = false;
            float x = 0.f, y = 0.f;
        };
        IconSeen seen[2];
        bool seenDual = false;

        void forgetSeen() {
            seen[0] = seen[1] = {};
        }

        void truncateMarkers(int frame) {
            std::erase_if(cur.markers, [frame](Marker const& k) { return k.frame >= frame; });
        }

        void noteMarkers(PlayLayer* layer, int frame) {
            bool dual = layer->m_gameState.m_isDualMode;
            for (int i = 0; i < 2; ++i) {
                auto* icon = i == 0 ? layer->m_player1 : layer->m_player2;
                bool present = icon && (i == 0 || secondIconOf(layer));
                if (!present || icon->m_isDead) {
                    seen[i] = {};
                    continue;
                }
                IconSeen now;
                now.valid = true;
                now.mode = studioModeOf(icon);
                now.upside = icon->m_isUpsideDown;
                now.mini = icon->m_vehicleSize < 1.f;
                now.x = icon->getPositionX();
                now.y = icon->getPositionY();
                auto const& was = seen[i];
                auto add = [&](MarkerKind kind, int value) {
                    Marker k;
                    k.frame = frame;
                    k.kind = kind;
                    k.player = static_cast<uint8_t>(i + 1);
                    k.value = value;
                    k.x = now.x;
                    k.y = now.y;
                    cur.markers.push_back(k);
                };
                if (was.valid) {
                    if (now.mode != was.mode) add(MarkerKind::Mode, now.mode);
                    if (now.upside != was.upside) add(MarkerKind::Gravity, now.upside ? 1 : 0);
                    if (now.mini != was.mini) add(MarkerKind::Size, now.mini ? 1 : 0);
                    // a teleport: the icon jumped further in one step than any speed carries it
                    if (std::abs(now.x - was.x) > 60.f || std::abs(now.y - was.y) > 60.f) add(MarkerKind::Teleport, 0);
                }
                seen[i] = now;
            }
            if (seen[0].valid && dual != seenDual) {
                Marker k;
                k.frame = frame;
                k.kind = MarkerKind::Dual;
                k.value = dual ? 1 : 0;
                k.x = seen[0].x;
                k.y = seen[0].y;
                cur.markers.push_back(k);
            }
            seenDual = dual;
        }

        // ---- recording
        int stampNow(PlayLayer* layer) {
            return macro::inputFrame(layer) + stampOffset;
        }

        void beginRecording(PlayLayer* layer) {
            updateEnvironment(true);   // before anything is recorded: switching the buffer off may hand the game a release
            int f = macro::frameNow(layer);
            cur = Macro {};
            playIndex = 0;   // v1.77.3: the last playback's position is not this recording's
            reanchorNext = NO_NEXT;
            cur.name = defaultName(layer);
            cur.levelId = levelIdOf(layer);
            cur.levelName = levelNameOf(layer);
            cur.tps = buf.tps;
            cur.startFrame = f;
            cur.twoPlayer = twoPlayerOf(layer);
            cur.source = std::clamp(static_cast<int>(Mod::get()->getSavedValue<int64_t>("mc-source", 0)), 0, 2);
            cur.created = static_cast<long long>(std::time(nullptr));
            savedPath.clear();
            clearKept();
            owner = layer;
            recFrame = f;
            stampOffset = 0;
            if (layer->m_player1) syncHeld(cur, cur.events, f, 1, gameHolds(layer->m_player1));
            if (cur.twoPlayer && layer->m_player2) syncHeld(cur, cur.events, f, 2, gameHolds(layer->m_player2));
            // v1.77.0 (M4): the environment the recording was made in (Click Between Frames after the session's own switch, the game speed)
            if (auto* cbf = Loader::get()->getLoadedMod(CBF_ID)) cur.cbf = cbf->getSettingValue<bool>("soft-toggle") ? 0 : 1;
            else cur.cbf = 0;
            cur.speed = CCDirector::get()->getScheduler()->getTimeScale();
            forgetSeen();
            seenDual = layer->m_gameState.m_isDualMode;
            st = State::Recording;
            note(fmt::format("Recording {} from step {} ({} TPS{}).", cur.name, f, cur.tps, cur.twoPlayer ? ", 2-player" : ""));
            cg::crumbf("recording started: {} at step {}, {} TPS, game speed {:.2f}x", cur.levelName, f, cur.tps, CCDirector::get()->getScheduler()->getTimeScale());
            liveLast = {};
        }

        // v1.70.6 ONLY THE RUN THAT PASSED: the recorded path holds only the final run (every death / respawn cut it back), but a click of a
        // dead attempt could stay behind (a respawn the rollback did not match, a click in the death tick). Every click is checked against
        // the path at its own tick: one that was made somewhere else (not on the final run's position) is from a dead attempt and goes.
        // Then each player's clicks alternate strictly press / release (a doubled one is dropped, never two presses in a row).
        int keepOnlyFinalRun(Macro& m, bool byPath = true) {
            if (m.path.empty()) return 0;
            int dropped = 0;
            std::vector<Event> kept;
            kept.reserve(m.events.size());
            for (auto const& e : m.events) {
                bool ok = true;
                // v1.71.2: your clicks are never judged by position any more (at speed the icon moves several units a tick, and real clicks were
                // dropped); only a click after the final run's last tick (a dead attempt's) goes
                if (false) {
                    auto it = std::lower_bound(m.path.begin(), m.path.end(), e.frame, [](PathPoint const& p, int frame) { return p.frame < frame; });
                    PathPoint const* closest = nullptr;
                    if (it != m.path.end()) closest = &*it;
                    if (it != m.path.begin()) {
                        auto prev = std::prev(it);
                        if (!closest || std::abs(prev->frame - e.frame) < std::abs(closest->frame - e.frame)) closest = &*prev;
                    }
                    if (closest && std::abs(closest->frame - e.frame) <= 2) {
                        float px = e.player == 2 && closest->second ? closest->x2 : closest->x, py = e.player == 2 && closest->second ? closest->y2 : closest->y;
                        if (std::abs(px - e.x) > 12.f || std::abs(py - e.y) > 40.f) ok = false;
                    }
                    else if (closest && e.frame > m.path.back().frame + 2) ok = false;   // after the final run's last tick
                }
                // v1.82.0: at a recording's end only (an edited macro's path may end before its last clicks: they are all played)
                if (byPath && !m.path.empty() && e.frame > m.path.back().frame + 2) ok = false;
                if (ok) kept.push_back(e);
                else ++dropped;
            }
            // strict press / release order per player
            std::vector<Event> clean;
            clean.reserve(kept.size());
            int state[3] = { -1, -1, -1 };
            for (auto const& e : kept) {
                int p = std::clamp<int>(e.player, 1, 2);
                if (state[p] == static_cast<int>(e.down)) {
                    ++dropped;
                    continue;
                }
                state[p] = e.down;
                clean.push_back(e);
            }
            m.events.swap(clean);
            relinkByOrder(m.events);
            return dropped;
        }

        void endRecording(char const* why) {
            int pruned = keepOnlyFinalRun(cur);
            if (pruned > 0) say("MACRO: {} click{} of dead attempts (or doubled) left out: only the run that passed is kept", pruned, pruned == 1 ? "" : "s");
            if (!cur.path.empty()) truncateMarkers(cur.path.back().frame + 3);
            int end = std::max(recFrame + stampOffset, cur.startFrame) + 1;
            int closed = finalize(cur, cur.events, end);
            finalize(cur, cur.raw, end);
            st = State::Idle;
            clearKept();
            updateEnvironment();
            auto c = count(cur.events);
            note(fmt::format("Recording stopped ({}): {} presses, {} releases{}. Not saved yet: press Save.", why, c.presses, c.releases,
                closed > 0 ? fmt::format(", {} held input{} closed", closed, closed == 1 ? "" : "s") : std::string()));
            autosave();
            liveAutosaveDone();
            cg::crumbf("recording stopped ({}): {} events", why, cur.events.size());
        }

        // back to an earlier step without a checkpoint of this recording (a restart, the frame stepper): drop from that step on
        // v1.77.4: the first step after a practice respawn runs: it gets the number the first step after that checkpoint had in the
        // first pass, and the inputs given since the respawn move with it (so a respawn never shifts the later inputs)
        void reanchor(int f) {
            int want = reanchorNext - f;
            reanchorNext = NO_NEXT;
            int delta = want - stampOffset;
            if (delta == 0) return;
            for (size_t i = std::min(reanchorEvents, cur.events.size()); i < cur.events.size(); ++i) cur.events[i].frame += delta;
            for (size_t i = std::min(reanchorRaw, cur.raw.size()); i < cur.raw.size(); ++i) cur.raw[i].frame += delta;
            if (!cur.anchors.empty()) cur.anchors.back() += delta;
            auto byFrame = [](Event const& a, Event const& b) { return a.frame < b.frame; };
            if (!std::is_sorted(cur.events.begin(), cur.events.end(), byFrame)) {
                std::stable_sort(cur.events.begin(), cur.events.end(), byFrame);
                relinkByOrder(cur.events);
            }
            if (!std::is_sorted(cur.raw.begin(), cur.raw.end(), byFrame)) std::stable_sort(cur.raw.begin(), cur.raw.end(), byFrame);
            stampOffset = want;
            say("MACRO: the first step after the respawn is step {} of your first pass (offset {:+})", f + want, want);
        }

        void rollbackToFrame(PlayLayer* layer, int f) {
            reanchorNext = NO_NEXT;
            int stamp = f + stampOffset;
            size_t dropped = truncateFrom(cur.events, stamp);
            truncateFrom(cur.raw, stamp);
            truncatePath(cur.path, stamp);
            truncateMarkers(stamp);
            forgetSeen();
            if (f == 0 || stamp < cur.startFrame) {
                // the start of the level: the numbering is the game's own again
                stampOffset = 0;
                stamp = f;
                if (f < cur.startFrame) cur.startFrame = f;
            }
            cur.anchors.push_back(stamp);
            // checkpoints placed after this step can never be respawned at as the same path
            kept.erase(std::remove_if(kept.begin(), kept.end(), [&](Kept& k) {
                if (k.events <= cur.events.size()) return false;
                freeExact(k.p1);
                freeExact(k.p2);
                return true;
            }), kept.end());
            int added = 0;
            if (layer->m_player1 && syncHeld(cur, cur.events, stamp, 1, gameHolds(layer->m_player1))) ++added;
            if (cur.twoPlayer && layer->m_player2 && syncHeld(cur, cur.events, stamp, 2, gameHolds(layer->m_player2))) ++added;
            say("MACRO: back to step {}: {} event{} dropped{}", stamp, dropped, dropped == 1 ? "" : "s", added ? ", held state matched to the game's" : "");
        }

        // a practice respawn at a checkpoint of this recording: the exact state back, exactly the later inputs dropped
        void rollbackToCheckpoint(PlayLayer* layer, Kept const& k) {
            int restored = macro::frameNow(layer);
            // the step that really followed this checkpoint in the first pass (from the recorded path, before it is cut)
            int expected = restored + stampOffset;
            bool known = false;
            reanchorNext = NO_NEXT;
            if (k.next != NO_NEXT) {
                expected = k.next;
                known = true;
            }
            else if (k.path < cur.path.size()) {
                auto const& p = cur.path[k.path];
                bool sameAsCheckpoint = std::abs(p.x - k.p1.pos.x) < 0.01f && std::abs(p.y - k.p1.pos.y) < 0.01f;
                if (!sameAsCheckpoint) {
                    expected = p.frame;
                    known = true;
                }
                else if (k.path + 1 < cur.path.size()) {
                    expected = cur.path[k.path + 1].frame;
                    known = true;
                }
            }
            // how far the game's own checkpoint was from your first pass (before the exact copy goes back)
            auto* p1 = layer->m_player1;
            float dPos = p1 ? std::hypot(p1->getPositionX() - k.p1.pos.x, p1->getPositionY() - k.p1.pos.y) : 0.f;
            double dVel = p1 ? std::abs(p1->m_yVelocity - k.p1.yVelocity) : 0.0;
            float dRot = p1 ? std::abs(p1->getRotation() - k.p1.rotation) : 0.f;
            size_t dropped = truncateToCount(cur.events, k.events);
            truncateToCount(cur.raw, k.raw);
            if (k.next != NO_NEXT) {
                reanchorNext = k.next;
                reanchorEvents = cur.events.size();
                reanchorRaw = cur.raw.size();
            }
            if (cur.path.size() > k.path) cur.path.resize(k.path);
            truncateMarkers(k.frame + 1);
            forgetSeen();
            bool exact1 = restore(k.p1, p1);
            bool exact2 = k.hasP2 && secondIconOf(layer) ? restore(k.p2, layer->m_player2) : false;
            int newOffset = known ? expected - restored : stampOffset;
            if (newOffset != stampOffset) {
                say("MACRO: after this checkpoint the game counts step {}, your first pass went on at step {}: the inputs after the respawn are numbered like the first pass ({:+})",
                    restored, expected, newOffset);
            }
            stampOffset = newOffset;
            int stamp = restored + stampOffset;
            cur.anchors.push_back(stamp);
            // checkpoints placed after this one belong to the dropped try
            kept.erase(std::remove_if(kept.begin(), kept.end(), [&](Kept& x) {
                if (x.events <= k.events) return false;
                freeExact(x.p1);
                freeExact(x.p2);
                return true;
            }), kept.end());
            int added = 0;
            if (p1 && syncHeld(cur, cur.events, stamp, 1, gameHolds(p1))) ++added;
            if (cur.twoPlayer && layer->m_player2 && syncHeld(cur, cur.events, stamp, 2, gameHolds(layer->m_player2))) ++added;
            say("MACRO: practice respawn (checkpoint of step {}): {} event{} of the failed try dropped; the game's checkpoint was {:.4f} units, y speed {:.5f}, {:.2f} deg off your first pass; {}{}",
                k.frame, dropped, dropped == 1 ? "" : "s", dPos, dVel, dRot,
                exact1 ? "the exact state was put back" : "the exact state could NOT be put back (gamemode or size differ)",
                k.hasP2 ? (exact2 ? " (both icons)" : " (Player 2 not restored)") : std::string());
            if (added) say("MACRO: held state matched to the game's after the respawn");
        }

        // ---- playback
        std::string playProblem(PlayLayer* layer) {
            if (cur.events.empty()) return "No macro loaded or recorded.";
            if (layer) {
                int id = levelIdOf(layer);
                bool sameLevel = (cur.levelId != 0 && cur.levelId == id) || (cur.levelId == 0 && cur.levelName == levelNameOf(layer));
                if (!sameLevel) return fmt::format("This macro is for {} (id {}), not this level.", cur.levelName, cur.levelId);
                if (cur.twoPlayer != twoPlayerOf(layer)) return "The macro and the level differ in 2-player mode.";
            }
            // v1.77.0 (M4): never converted silently: every step would move by the ratio and round, changing the macro
            if (cur.tps != buf.tps) return fmt::format("Recorded at {} TPS, the game runs {} TPS: set the same TPS first (Sora never shifts the inputs to another tick rate).", cur.tps, buf.tps);
            return {};
        }

        // v1.77.0 (M4): what the macro asks of the game, said before it plays
        std::string rateText() {
            auto r = rates(cur.events, std::max(1, cur.tps) * std::max(1, stepUnit(cur)));
            std::string text = fmt::format("busiest second: {} clicks ({} presses + releases)", r.peakClicks, r.peakEdges);
            if (r.sameStepTaps > 0) text += fmt::format("; {} press{} released on the same step (a 1-step tap at most, may not register)", r.sameStepTaps, r.sameStepTaps == 1 ? "" : "es");
            else if (r.crowdedSteps > 0) text += fmt::format("; {} step{} with 2+ inputs of one player (applied in order inside the step)", r.crowdedSteps, r.crowdedSteps == 1 ? "" : "s");
            int maxClicks = cur.tps / 2;   // a press and a release need a step each
            if (r.peakClicks > maxClicks) text += fmt::format("; above {} clicks a second the game cannot give each press and release its own step at {} TPS", maxClicks, cur.tps);
            return text;
        }

        void seek(PlayLayer* layer, int f) {
            playIndex = static_cast<size_t>(std::lower_bound(cur.events.begin(), cur.events.end(), f,
                [](Event const& e, int frame) { return e.frame < frame; }) - cur.events.begin());
            for (int p = 1; p <= (cur.twoPlayer ? 2 : 1); ++p) {
                auto* icon = iconOf(layer, p);
                if (!icon) continue;
                bool want = heldAt(cur.events, p, f - 1);
                if (gameHolds(icon) != want) sendInput(layer, want, p);
            }
            lastPlayFrame = f;
        }

        void beginPlayback(PlayLayer* layer) {
            // an older recording may still hold clicks of dead attempts: only the run that passed is played
            if (int pruned = keepOnlyFinalRun(cur, false); pruned > 0) say("MACRO: {} click{} of dead attempts (or doubled) left out of the playback", pruned, pruned == 1 ? "" : "s");
            auto problem = playProblem(layer);
            if (!problem.empty()) {
                st = State::Idle;
                note("Not played: " + problem);
                return;
            }
            updateEnvironment(true);
            owner = layer;
            playEnd = lastFrame(cur);
            driftReported = false;
            driftSteps = 0;
            driftWorst = 0.f;
            followSteps = followOff = heldOff = 0;
            followOn = Mod::get()->getSavedValue<bool>("mc-fix-position", true);
            followWorst = 0.f;
            playOffset = 0;
            reanchorNext = NO_NEXT;
            lastPosValid = false;
            teleportsSame = teleportsOff = 0;
            clearKept();
            st = State::Playing;
            seek(layer, macro::frameNow(layer));
            note(fmt::format("Playing {} from step {} ({} inputs).", cur.name, macro::frameNow(layer), cur.events.size() - playIndex));
            say("MACRO: {}", rateText());
            if (cur.speed != 1.f && std::abs(CCDirector::get()->getScheduler()->getTimeScale() - cur.speed) > 0.001f) {
                say("MACRO: recorded at game speed {:.2f}x, playing at {:.2f}x (the inputs stay on their steps; only how fast it looks changes)", cur.speed,
                    CCDirector::get()->getScheduler()->getTimeScale());
            }
        }

        int fixedSteps = 0;
        void endPlayback(char const* why, PlayLayer* layer) {
            if (alive(layer)) {
                for (int p = 1; p <= (cur.twoPlayer ? 2 : 1); ++p) {
                    auto* icon = iconOf(layer, p);
                    if (icon && gameHolds(icon)) sendInput(layer, false, p);
                }
            }
            st = State::Idle;
            clearKept();
            reanchorNext = NO_NEXT;
            playOffset = 0;
            updateEnvironment();
            note(fmt::format("Playback stopped ({}){}.", why,
                driftSteps > 0 ? fmt::format("; it left the recorded path on {} steps (up to {:.2f} units)", driftSteps, driftWorst) : std::string()) +
                (fixedSteps > 0 ? fmt::format(" ({} steps put back on the recorded path)", fixedSteps) : std::string()));
            if (teleportsSame + teleportsOff > 0) {
                say("MACRO TELEPORTS: {} on the recorded step, {} on another step", teleportsSame, teleportsOff);
            }
            say("MACRO FOLLOW: {} steps held on the recorded path ({} needed a correction, the biggest {:.4f} units), {} left alone, {} with the button off the recording",
                followSteps, fixedSteps, followWorst, followOff, heldOff);
            fixedSteps = 0;
        }

        // v1.77.5: a step next to something the level did to the icon (a teleport, a gamemode portal, dual): the position fix stays away
        bool nearLevelJump(int f) {
            for (auto const& k : cur.markers) {
                if (std::abs(k.frame - f) > 3) continue;
                if (k.kind == MarkerKind::Teleport || k.kind == MarkerKind::Mode || k.kind == MarkerKind::Dual) return true;
            }
            return false;
        }

        // v1.77.5 TELEPORT CHECK: the level moved P1 further in one step than any speed does; was it on the step the recording has it?
        // (the inputs are on their steps either way: a teleport on another step means the game itself placed it differently this time)
        void checkTeleport(PlayLayer* layer, int f) {
            auto* p1 = layer->m_player1;
            if (!p1) return;
            float x = p1->getPositionX(), y = p1->getPositionY();
            bool jumped = lastPosValid && (std::abs(x - lastPosX) > 60.f || std::abs(y - lastPosY) > 60.f);
            lastPosValid = !p1->m_isDead;
            lastPosX = x;
            lastPosY = y;
            if (!jumped) return;
            int best = 1 << 30;
            for (auto const& k : cur.markers) {
                if (k.kind != MarkerKind::Teleport || k.player != 1) continue;
                if (std::abs(k.frame - f) < std::abs(best - f)) best = k.frame;
            }
            if (best == f) {
                ++teleportsSame;
                return;
            }
            ++teleportsOff;
            if (teleportsOff > 3) return;
            if (std::abs(best - f) > 30) say("MACRO TELEPORT: the level moved the icon at step {} (x {:.1f} y {:.1f}); the recording has no teleport near that step", f, x, y);
            else say("MACRO TELEPORT: the level moved the icon at step {}, in the recording at step {} ({} step{} {}): the game placed it on another step this time",
                f, best, std::abs(best - f), std::abs(best - f) == 1 ? "" : "s", best > f ? "earlier now" : "later now");
        }

        // v1.82.0: the full physics state of the icons after a step, kept in the path point (exact floats; the file keeps them in "state")
        void fillState(PathPoint& p, PlayLayer* layer) {
            auto* p1 = layer->m_player1;
            if (!p1 || p1->m_isDead) return;
            p.exact = true;
            p.held = gameHolds(p1);
            p.mx = p1->m_position.x;
            p.my = p1->m_position.y;
            p.rot = p1->getRotation();
            p.vy = p1->m_yVelocity;
            if (p.second && layer->m_player2) {
                auto* p2 = layer->m_player2;
                p.held2 = gameHolds(p2);
                p.mx2 = p2->m_position.x;
                p.my2 = p2->m_position.y;
                p.rot2 = p2->getRotation();
                p.vy2 = p2->m_yVelocity;
            }
        }

        void applyIcon(PlayerObject* p, float x, float y, float mx, float my, float rot, double vy) {
            p->setPosition({ x, y });
            p->m_position = CCPoint(mx, my);
            p->setRotation(rot);
            p->m_yVelocity = vy;
        }

        // the recorded state of this step back onto the icons (true = done)
        bool followStep(PlayLayer* layer, PathPoint const& pt, int f, float gap) {
            if (!followOn) return false;
            auto* p1 = layer->m_player1;
            if (!p1 || p1->m_isDead) return false;
            if (static_cast<uint8_t>(studioModeOf(p1)) != pt.mode) return false;   // a portal the game took a step off: the next step agrees
            if (gap > 60.f && !nearLevelJump(f)) {
                if (++followOff <= 3) say("MACRO FOLLOW: at step {} the icon is {:.1f} units from the recorded path and no teleport is near: left as it is", f, gap);
                return false;
            }
            applyIcon(p1, pt.x, pt.y, pt.mx, pt.my, pt.rot, pt.vy);
            if (pt.second && secondIconOf(layer) && layer->m_player2 && !layer->m_player2->m_isDead) {
                applyIcon(layer->m_player2, pt.x2, pt.y2, pt.mx2, pt.my2, pt.rot2, pt.vy2);
            }
            ++followSteps;
            if (gap > 0.001f) {
                ++fixedSteps;
                followWorst = std::max(followWorst, gap);
            }
            return true;
        }

        // the button after this step against the recording: a difference means an input landed on another step than recorded
        void checkHeld(PlayLayer* layer, PathPoint const& pt, int f) {
            auto* p1 = layer->m_player1;
            if (!p1 || p1->m_isDead || gameHolds(p1) == pt.held) return;
            if (++heldOff <= 3) {
                say("MACRO INPUT: after step {} the game {} the button, the recording {} (an input landed on another step)", f,
                    pt.held ? "does not hold" : "holds", pt.held ? "held it" : "did not");
            }
        }

        // the step that just ran (stamp `f`) against the recorded path
        void checkDrift(PlayLayer* layer, int f) {
            auto it = std::lower_bound(cur.path.begin(), cur.path.end(), f, [](PathPoint const& p, int frame) { return p.frame < frame; });
            if (it == cur.path.end() || it->frame != f || !layer->m_player1) return;
            float d = std::hypot(layer->m_player1->getPositionX() - it->x, layer->m_player1->getPositionY() - it->y);
            float d2 = 0.f;
            if (it->second && layer->m_player2) d2 = std::hypot(layer->m_player2->getPositionX() - it->x2, layer->m_player2->getPositionY() - it->y2);
            float worst = std::max(d, d2);
            // v1.82.0 FOLLOW THE PATH: a step with the exact recorded state gets it back, whatever the gap (the game's physics landing a
            // hair off, a frame-rate change, a teleport the level placed a step off); only a different gamemode or a huge gap far from any
            // teleport (a real other route) is left alone and reported
            if (it->exact) {
                checkHeld(layer, *it, f);
                if (followStep(layer, *it, f, worst)) return;
            }
            if (worst <= 0.05f) return;
            // v1.70.5 POSITION FIX: the icon is put back on the recorded path (the game's own sub-step timing, a frame-rate change or a
            // click between frames made the replay land a fraction off, and that grew into a death). Only small gaps (a real different
            // route, a death in the recording or a respawn is left alone), only in the same gamemode.
            // v1.77.4: only a fraction of a unit (2 at most): a bigger gap put back looked like the icon jumping back a few steps, and
            // it is a real different path the snap cannot mend
            // v1.77.5: never next to a teleport / portal / dual switch (a teleport the game placed a step off left the icon about one
            // step of movement away, under 2 units at normal speed: the fix moved it a step ahead and the clicks after it landed early)
            if (Mod::get()->getSavedValue<bool>("mc-fix-position", true) && worst < 2.f && static_cast<uint8_t>(studioModeOf(layer->m_player1)) == it->mode &&
                !nearLevelJump(f)) {
                layer->m_player1->setPosition({ it->x, it->y });
                if (it->second && layer->m_player2 && secondIconOf(layer)) layer->m_player2->setPosition({ it->x2, it->y2 });
                ++fixedSteps;
                return;
            }
            ++driftSteps;
            driftWorst = std::max(driftWorst, worst);
            if (driftReported) return;
            driftReported = true;
            int anchor = -1;
            for (int a : cur.anchors) {
                if (a <= f) anchor = std::max(anchor, a);
            }
            float pct = layer->m_levelLength > 0.f ? std::clamp(layer->m_player1->getPositionX() / layer->m_levelLength * 100.f, 0.f, 100.f) : 0.f;
            say("MACRO DRIFT: at step {} ({:.2f}%) the icon left the recorded path: P1 {:.3f} units ({:.2f}, {:.2f} vs recorded {:.2f}, {:.2f}){}, {}; {}",
                f, pct, d, layer->m_player1->getPositionX(), layer->m_player1->getPositionY(), it->x, it->y,
                it->second ? fmt::format(", P2 {:.3f} units", d2) : std::string(), macro::modeName(studioModeOf(layer->m_player1)),
                anchor >= 0 ? fmt::format("{} steps after a practice respawn of the recording (step {})", f - anchor, anchor) : std::string("no practice respawn before it"));
        }

        // ---- the REC / PLAY tag in the level
        void hud(PlayLayer* layer) {
            if (--hudCountdown > 0) return;
            hudCountdown = 12;
            auto* label = typeinfo_cast<CCLabelBMFont*>(layer->getChildByID("synca-macro-hud"));
            bool show = st != State::Idle && alive(layer) && Mod::get()->getSavedValue<bool>("mc-show-tag", false);
            if (!show) {
                if (label) label->setVisible(false);
                return;
            }
            if (!label) {
                label = CCLabelBMFont::create("", "bigFont.fnt");
                label->setID("synca-macro-hud");
                label->setAnchorPoint({ 0.f, 1.f });
                label->setScale(0.32f);
                auto win = CCDirector::get()->getWinSize();
                label->setPosition({ 8.f, win.height - 8.f });
                layer->addChild(label, 1002);
            }
            label->setVisible(true);
            float pct = layer->m_levelLength > 0.f && layer->m_player1
                ? std::clamp(layer->m_player1->getPositionX() / layer->m_levelLength * 100.f, 0.f, 100.f) : 0.f;
            if (st == State::Recording) {
                auto c = count(cur.events);
                label->setString(fmt::format("REC  {:.1f}%  {} presses  {} checkpoints", pct, c.presses, kept.size()).c_str());
                label->setColor({ 255, 80, 110 });
            }
            else if (st == State::Playing) {
                label->setString(fmt::format("PLAY  {:.1f}%  {} / {}{}", pct, playIndex, cur.events.size(), driftSteps ? "  DRIFT" : "").c_str());
                label->setColor(driftSteps ? ccColor3B { 255, 200, 90 } : ccColor3B { 110, 255, 150 });
            }
            else {
                label->setString(st == State::ArmedRecord ? "REC at the next attempt" : "PLAY at the next attempt");
                label->setColor({ 255, 220, 120 });
            }
        }

        void probeStep(PlayLayer* layer) {
            if (!probe.active || probe.done) return;
            ++probe.calls;
            double elapsed = layer->m_gameState.m_levelTime - probe.time0;
            if (elapsed < 1.0) return;
            int ticks = tickCount - probe.ticks0;
            unsigned progress = layer->m_gameState.m_currentProgress - probe.progress0;
            timing = fmt::format("{:.2f} s of level time: {} physics ticks, {} step calls, step counter +{} ({:.2f} per tick), TPS setting {}",
                elapsed, ticks, probe.calls, progress, ticks > 0 ? static_cast<double>(progress) / ticks : 0.0, buf.tps);
            say("TIMING: {}", timing);
            probe.done = true;
        }

        void probeStart(PlayLayer* layer) {
            if (probe.done) return;
            probe.active = true;
            probe.ticks0 = tickCount;
            probe.progress0 = layer->m_gameState.m_currentProgress;
            probe.time0 = layer->m_gameState.m_levelTime;
            probe.calls = 0;
        }
    }

    PlayerObject* startCopy(int player) {
        auto* layer = GameManager::get()->m_playLayer;
        if (!layer || layer != startLayer) return nullptr;
        return player == 2 ? start2.seed : start1.seed;
    }

    bool startIsDual() {
        return startDual;
    }

    void postMessage(std::string const& text) {
        note(text);
    }

    bool replaceMacro(Macro const& edited) {
        if (st == State::Recording || st == State::Playing) {
            note("Stop the recording / playback first.");
            return false;
        }
        cur = edited;
        if (st == State::ArmedPlay || st == State::ArmedRecord) st = State::Idle;
        return true;
    }

    State state() { return st; }
    Macro const& macro() { return cur; }
    bool sending() { return isSending; }
    bool blocksInput() { return st == State::Playing; }

    // a level opens: match the buffer and CBF to what is wanted now (also puts them back after a game that closed while they were off)
    void restoreCbfIfPending() {
        bool want = envWanted();
        if (want) envOn();
        else envOff();
        envApplied = want;
    }

    // v1.77.0 (M4): the game starts (the main menu) or closes: whatever a session switched off is put back. Click Between Frames is
    // switched through its own public setting (soft-toggle); if the game closed during a session, its old value comes back here, before
    // any level, instead of waiting for the next level to open.
    void restoreEnvironmentNow(char const* why) {
        bool had = envApplied || buf.suspended || Mod::get()->getSavedValue<bool>("mc-cbf-pending", false) ||
            Mod::get()->getSavedValue<bool>("mc-buffer-pending", false);
        if (!had) return;
        envOff();
        envApplied = false;
        say("MACRO: buffer and Click Between Frames put back ({})", why);
    }

    void updateEnvironment(bool force) {
        bool want = force || envWanted();
        // a macro starting / ending while rescue keeps the environment on: the buffer follows the macro alone
        if (want && envApplied && buf.suspended != macroRuns()) {
            envOn();
            return;
        }
        if (want == envApplied) return;
        if (want) envOn();
        else envOff();
        envApplied = want;
    }

    std::string environmentLine() {
        if (!envApplied) return "Buffer and Click Between Frames: as you set them.";
        bool cbf = Mod::get()->getSavedValue<bool>("mc-cbf-pending", false);
        bool bufferOff = buf.suspended;
        return fmt::format("Bot mode: input buffer {}, Click Between Frames {} (put back when nothing needs them off).",
            bufferOff ? "OFF" : "as set", cbf ? "OFF" : "as set");
    }

    void toggleRecord() {
        auto* layer = GameManager::get()->m_playLayer;
        switch (st) {
            case State::Recording:
                endRecording("you stopped it");
                return;
            case State::ArmedRecord:
                st = State::Idle;
                note("Recording cancelled.");
                return;
            case State::Playing:
                endPlayback("recording instead", layer);
                break;
            default:
                break;
        }
        if (layer && layer->m_player1 && macro::frameNow(layer) == 0 && !layer->m_player1->m_isDead) {
            beginRecording(layer);
            return;
        }
        st = State::ArmedRecord;
        attemptStart = false;
        note(layer ? "Recording starts at your next attempt (restart, or a respawn in practice)." : "Recording starts in the next level you open.");
    }

    void togglePlay() {
        auto* layer = GameManager::get()->m_playLayer;
        switch (st) {
            case State::Playing:
                endPlayback("you stopped it", layer);
                return;
            case State::ArmedPlay:
                st = State::Idle;
                note("Playback cancelled.");
                return;
            case State::Recording:
                endRecording("playing instead");
                break;
            default:
                break;
        }
        auto problem = playProblem(layer);
        if (!problem.empty()) {
            note("Not played: " + problem);
            return;
        }
        if (layer && layer->m_player1 && macro::frameNow(layer) == 0 && !layer->m_player1->m_isDead) {
            beginPlayback(layer);
            return;
        }
        st = State::ArmedPlay;
        attemptStart = false;
        note(layer ? "Playback starts at your next attempt (restart, or a respawn in practice)." : "Playback starts in the next level you open.");
    }

    bool save() {
        if (st == State::Recording) {
            note("Stop the recording first.");
            return false;
        }
        if (cur.events.empty()) {
            note("Nothing to save.");
            return false;
        }
        auto dir = folder();
        auto path = dir / (cleanName(cur.name) + ".synca2");
        std::error_code ec;
        if (path != savedPath) {
            for (int n = 2; std::filesystem::exists(path, ec) && n < 1000; ++n) {
                path = dir / fmt::format("{} ({}).synca2", cleanName(cur.name), n);
            }
        }
        else if (std::filesystem::exists(path, ec)) {
            auto backup = path;
            backup += ".bak";
            std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, ec);
        }
        if (!writeFile(path, write(cur))) {
            note("Could not write " + path.filename().string() + ".");
            return false;
        }
        savedPath = path;
        note("Saved as " + path.filename().string() + ".");
        return true;
    }

    // v1.70.7 LIBRARY: every saved macro (and the autosaves), this level's first, newest first
    std::vector<std::filesystem::path> library() {
        auto dir = folder();
        std::vector<std::filesystem::path> files;
        std::error_code ec;
        for (auto const& sub : { dir, dir / "autosave", dir / "online" }) {   // v1.78.0: online = downloaded from Sora Online
            for (auto const& e : std::filesystem::directory_iterator(sub, ec)) {
                if (e.is_regular_file() && e.path().extension() == ".synca2") files.push_back(e.path());
            }
        }
        auto* layer = GameManager::get()->m_playLayer;
        std::string levelName = levelNameOf(layer);
        auto mine = [&](std::filesystem::path const& p) {
            return !levelName.empty() && p.filename().string().rfind(cleanName(levelName), 0) == 0;
        };
        std::sort(files.begin(), files.end(), [&](auto const& a, auto const& b) {
            if (mine(a) != mine(b)) return mine(a);
            return std::filesystem::last_write_time(a, ec) > std::filesystem::last_write_time(b, ec);
        });
        return files;
    }

    bool loadPath(std::filesystem::path const& path) {
        if (st == State::Recording || st == State::Playing) {
            note("Stop the recording / playback first.");
            return false;
        }
        std::ifstream in(path, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::string error;
        auto loaded = read(text, error);
        if (!loaded) {
            note(fmt::format("{} was not loaded: {}.", path.filename().string(), error));
            return false;
        }
        cur = std::move(*loaded);
        savedPath = path.parent_path().filename() == "autosave" || path.parent_path().filename() == "online" ? std::filesystem::path() : path;   // SAVE never writes over an autosave or a download
        auto c = count(cur.events);
        note(fmt::format("Loaded {} ({}): {} presses, {} releases, {} TPS.", path.filename().string(), cur.levelName, c.presses, c.releases, cur.tps));
        return true;
    }

    bool deletePath(std::filesystem::path const& path) {
        std::error_code ec;
        auto root = std::filesystem::weakly_canonical(folder(), ec);
        auto target = std::filesystem::weakly_canonical(path, ec);
        auto parent = target.parent_path();
        if (parent != root && parent != root / "autosave" && parent != root / "online") {
            note("That file is not in the macros folder.");
            return false;
        }
        std::filesystem::remove(target, ec);
        if (ec) {
            note("Could not delete " + path.filename().string() + ".");
            return false;
        }
        if (savedPath == path) savedPath.clear();
        note("Deleted " + path.filename().string() + ".");
        return true;
    }

    bool loadNext() {
        if (st == State::Recording || st == State::Playing) {
            note("Stop the recording / playback first.");
            return false;
        }
        auto dir = folder();
        std::vector<std::filesystem::path> files;
        std::error_code ec;
        for (auto const& sub : { dir, dir / "autosave", dir / "online" }) {   // v1.78.0: online = downloaded from Sora Online
            for (auto const& e : std::filesystem::directory_iterator(sub, ec)) {
                if (e.is_regular_file() && e.path().extension() == ".synca2") files.push_back(e.path());
            }
        }
        if (files.empty()) {
            note("No saved macros in macros2 yet.");
            return false;
        }
        auto* layer = GameManager::get()->m_playLayer;
        std::string levelName = levelNameOf(layer);
        auto mine = [&](std::filesystem::path const& p) {
            return !levelName.empty() && p.filename().string().rfind(cleanName(levelName), 0) == 0;
        };
        std::sort(files.begin(), files.end(), [&](auto const& a, auto const& b) {
            if (mine(a) != mine(b)) return mine(a);
            return std::filesystem::last_write_time(a, ec) > std::filesystem::last_write_time(b, ec);
        });
        auto path = files[loadCursor % files.size()];
        ++loadCursor;
        std::ifstream in(path, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::string error;
        auto loaded = read(text, error);
        if (!loaded) {
            note(fmt::format("{} was not loaded: {}.", path.filename().string(), error));
            return false;
        }
        cur = std::move(*loaded);
        savedPath = path.parent_path().filename() == "autosave" || path.parent_path().filename() == "online" ? std::filesystem::path() : path;   // SAVE never writes over an autosave or a download
        auto c = count(cur.events);
        note(fmt::format("Loaded {} ({}{}): {} presses, {} releases, {} TPS. {} of {} macros.", path.filename().string(), cur.levelName,
            path.parent_path().filename() == "autosave" ? ", autosave" : (path.parent_path().filename() == "online" ? ", downloaded" : ""), c.presses, c.releases, cur.tps, (loadCursor - 1) % files.size() + 1, files.size()));
        return true;
    }

    void clear() {
        auto* layer = GameManager::get()->m_playLayer;
        if (st == State::Recording) endRecording("cleared");
        if (st == State::Playing) endPlayback("cleared", layer);
        st = State::Idle;
        cur = Macro {};
        playIndex = 0;
        savedPath.clear();
        clearKept();
        note("Cleared.");
    }

    void openFolder() {
        synca::compat::openFolder(folder());
    }

    std::string stateLine() {
        switch (st) {
            case State::Recording: return fmt::format("RECORDING {} (step {}, {} checkpoints kept exactly)", cur.name, recFrame + stampOffset, kept.size());
            case State::ArmedRecord: return "RECORD: waiting for your next attempt";
            case State::Playing: return fmt::format("PLAYING {}: input {} of {}{}", cur.name, playIndex, cur.events.size(), driftSteps ? ", left the path" : "");
            case State::ArmedPlay: return "PLAY: waiting for your next attempt";
            default: return "Idle";
        }
    }

    std::string macroLine() {
        if (cur.events.empty() && cur.name.empty()) return "No macro loaded.";
        auto c = count(cur.events);
        auto r = rates(cur.events, std::max(1, cur.tps) * std::max(1, stepUnit(cur)));
        return fmt::format("{} | {} (id {}) | {} presses, {} releases{} | steps {}-{} | {} TPS | peak {} CPS | {} markers | {} respawns | {}{}", cur.name,
            cur.levelName, cur.levelId, c.presses, c.releases, c.open ? fmt::format(", {} open", c.open) : std::string(), cur.startFrame, lastFrame(cur), cur.tps,
            r.peakClicks, cur.markers.size(), cur.anchors.size(), cur.source == 0 ? "game's inputs" : (cur.source == 1 ? "your fingers" : "both kept"),
            savedPath.empty() ? " | not saved" : "");
    }

    std::string messageLine() { return message; }

    // v1.66.0: how far the playback is (0..1) for the macro window's progress bar
    float playFraction() { return cur.events.empty() ? 0.f : std::clamp(static_cast<float>(playIndex) / static_cast<float>(cur.events.size()), 0.f, 1.f); }

    // ---- the Crash Guard's view of the bot (main thread, once a second) and recovery
    std::string guardInfo() {
        static constexpr char const* NAMES[] = { "idle", "armed to record", "RECORDING", "armed to play", "PLAYING" };
        int s = static_cast<int>(st);
        std::string state = s >= 0 && s < 5 ? NAMES[s] : "?";
        auto c = count(cur.events);
        int openP1 = heldAt(cur.events, 1, 1 << 30) ? 1 : 0, openP2 = heldAt(cur.events, 2, 1 << 30) ? 1 : 0;
        std::string out = fmt::format("macro: {} | {} | {} events ({} presses, {} releases, {} held now) | playback at event {} of {}\n", state,
            cur.name.empty() ? std::string("(none)") : cur.name, cur.events.size(), c.presses, c.releases, openP1 + openP2, playIndex, cur.events.size());
        out += fmt::format("practice checkpoints kept exactly: {} (newest at step {}) | icon copies waiting for reuse: {} | step offset {}",
            kept.size(), kept.empty() ? -1 : kept.back().frame, seedPool.size(), stampOffset);
        liveAutosaveTick();
        return out;
    }

    bool adoptRecovered(std::string const& text, std::string& outcome) {
        if (st == State::Recording || st == State::Playing) {
            outcome = "Stop the macro first, then restore.";
            return false;
        }
        std::string error;
        auto m = read(text, error);
        if (!m) {
            outcome = "The saved recording could not be read (" + error + ").";
            return false;
        }
        auto report = repair(*m);
        if (!report.usable) {
            outcome = "The saved recording had no usable inputs.";
            return false;
        }
        m->name += " (recovered)";
        cur = std::move(*m);
        savedPath.clear();
        bool saved = save();   // a new file (a free name), the original is never overwritten
        outcome = fmt::format("Recovered {} inputs{}{}. {}", report.kept,
            report.removed() ? fmt::format(", {} broken ones removed", report.removed()) : std::string(),
            report.closedPresses ? fmt::format(", {} open press closed", report.closedPresses) : std::string(),
            saved ? "Saved as " + savedPath.filename().string() + " (macro window to rename it)." : "Loaded: save it from the macro window.");
        cg::crumbf("recording recovered: {} inputs kept, {} removed", report.kept, report.removed());
        return true;
    }
    std::string timingLine() { return timing; }

    // ---------------------------------------------------------------- hooks

    void onLevelInit(PlayLayer* layer) {
        cg::crumbf("level loaded: {} (id {}) | {} TPS | game speed {:.2f}x | memory {} MB", levelNameOf(layer), levelIdOf(layer), buf.tps,
            CCDirector::get()->getScheduler()->getTimeScale(), cg::privateMB());
        if (owner && owner != layer) {
            if (st == State::Recording) endRecording("a new level opened");
            if (st == State::Playing) {
                st = State::Idle;
                updateEnvironment();
                note("Playback stopped (a new level opened).");
            }
            owner = nullptr;
        }
        // normally onQuit freed all of this while the old level was alive; if it was missed, the old objects are dropped (not freed: they
        // belong to a level that may be gone)
        kept.clear();
        pendingLoad = nullptr;
        start1.seed = nullptr;
        start2.seed = nullptr;
        startLayer = nullptr;
        freeGhostPlayers(layer);
        render::onLevelInit(layer);
        tools::applyPitch(true);
        restoreCbfIfPending();
        attemptStart = true;
        probe = {};
        probeStart(layer);
        hudCountdown = 0;
    }

    void onReset(PlayLayer* layer) {
        attemptStart = true;
        if (!probe.done) probeStart(layer);
        if (st == State::Recording && alive(layer)) {
            Kept const* k = nullptr;
            if (pendingLoad) {
                for (auto const& x : kept) {
                    if (x.checkpoint == pendingLoad) k = &x;
                }
            }
            if (k && k->p1.seed && (!k->hasP2 || k->p2.seed)) {
                cg::crumbf("rollback to the checkpoint of step {}", k->frame);
                Kept copy = *k;   // the list may change inside
                rollbackToCheckpoint(layer, copy);
            }
            else {
                if (pendingLoad) say("MACRO: practice respawn at a checkpoint placed before this recording: dropped from its step on (no exact copy of it)");
                int f = macro::frameNow(layer);
                if (f < recFrame || f == 0) rollbackToFrame(layer, f);
            }
            recFrame = macro::frameNow(layer);
        }
        else if (st == State::Playing && alive(layer)) {
            // v1.77.5 PLAYBACK IN PRACTICE: a respawn at a checkpoint placed during this playback gets the same fix as a recording: the
            // exact state of both icons back, and the first step after it numbered like the first pass (the game's restored counter can be
            // a step off, and every input after the respawn was a step early or late). beforeStep then seeks: the input cursor and the
            // held state of each player follow the macro at that step.
            Kept const* k = nullptr;
            if (pendingLoad) {
                for (auto const& x : kept) {
                    if (x.checkpoint == pendingLoad) k = &x;
                }
            }
            lastPosValid = false;
            reanchorNext = NO_NEXT;
            if (k && k->p1.seed && (!k->hasP2 || k->p2.seed)) {
                Kept copy = *k;
                bool exact1 = restore(copy.p1, layer->m_player1);
                bool exact2 = copy.hasP2 && secondIconOf(layer) ? restore(copy.p2, layer->m_player2) : false;
                kept.erase(std::remove_if(kept.begin(), kept.end(), [&](Kept& x) {
                    if (x.frame <= copy.frame) return false;
                    freeExact(x.p1);
                    freeExact(x.p2);
                    return true;
                }), kept.end());
                if (copy.next != NO_NEXT) reanchorNext = copy.next;
                say("MACRO: playback respawn at the checkpoint of step {}: {}{}{}", copy.frame, exact1 ? "exact state put back" : "exact state NOT put back (gamemode or size differ)",
                    copy.hasP2 ? (exact2 ? " (both icons)" : " (Player 2 not restored)") : "",
                    copy.next != NO_NEXT ? fmt::format(", the next step is step {} again", copy.next) : std::string());
            }
            else if (macro::frameNow(layer) == 0) {
                playOffset = 0;   // the start of the level: the game's own numbering
            }
        }
        pendingLoad = nullptr;
    }

    void onCheckpointStored(PlayLayer* layer, CheckpointObject* checkpoint) {
        if ((st != State::Recording && st != State::Playing) || !alive(layer) || !checkpoint || stepper::rewinding) return;
        bool playing = st == State::Playing;
        size_t done = playing ? playIndex : cur.events.size();   // playback: the input cursor (what was already sent)
        // a checkpoint at an address used before (a deleted one) is a new checkpoint
        auto old = std::find_if(kept.begin(), kept.end(), [&](Kept const& k) { return k.checkpoint == checkpoint; });
        if (old != kept.end()) {
            freeExact(old->p1);
            freeExact(old->p2);
            kept.erase(old);
        }
        int frame = macro::frameNow(layer) + (playing ? playOffset : stampOffset);
        // v1.65.0 DUPLICATES: a checkpoint at the same step as the newest one, with nothing recorded in between, is the same state: the
        // copy already kept is used for it (no new copies)
        if (!kept.empty() && kept.back().frame == frame && kept.back().events == done) {
            kept.back().checkpoint = checkpoint;
            cg::crumbf("checkpoint at step {}: same state as the last one (reused)", frame);
            return;
        }
        if (kept.size() >= MAX_CHECKPOINTS) {
            freeExact(kept.front().p1);
            freeExact(kept.front().p2);
            kept.erase(kept.begin());
        }
        Kept k;
        k.checkpoint = checkpoint;
        k.frame = frame;
        k.events = done;
        k.raw = playing ? 0 : cur.raw.size();
        k.path = playing ? 0 : cur.path.size();
        // both icons in the same physics moment (this call), each on its own; a dual part needs Player 2 or the checkpoint is not kept
        bool dual = secondIconOf(layer);
        if (!capture(k.p1, layer, layer->m_player1)) {
            freeExact(k.p1);
            return;
        }
        k.hasP2 = dual && capture(k.p2, layer, layer->m_player2);
        if (dual && !k.hasP2) {
            freeExact(k.p1);
            freeExact(k.p2);
            cg::crumbf("checkpoint at step {} NOT kept: Player 2's state was not valid", frame);
            return;
        }
        kept.push_back(k);
        cg::crumbf("checkpoint stored at step {} ({}{} events, {} kept, pool {})", frame, dual ? "both icons, " : "", k.events, kept.size(), seedPool.size());
        if (!playing) liveAutosave(false);
    }

    void onCheckpointLoaded(PlayLayer* layer, CheckpointObject* checkpoint) {
        if (stepper::rewinding) return;   // the frame stepper's own history, not a practice respawn
        if ((st == State::Recording || st == State::Playing) && alive(layer)) {
            pendingLoad = checkpoint;
            cg::crumb("practice respawn at a checkpoint (the exact copy goes back after the game's reset)");
        }
    }

    void onQuit(PlayLayer* layer) {
        cg::crumbf("left the level ({})", levelNameOf(layer));
        if (st == State::Recording && (owner == layer || !owner)) endRecording("you left the level");
        else if (st == State::Playing && (owner == layer || !owner)) {
            st = State::Idle;
            updateEnvironment();
            note("Playback stopped (you left the level).");
        }
        else if (st == State::ArmedRecord || st == State::ArmedPlay) {
            st = State::Idle;
            note("Cancelled (you left the level).");
        }
        clearKept();
        freeExact(start1);
        freeExact(start2);
        freePool();   // the level is still alive here: its icon copies can be freed
        startLayer = nullptr;
        freeGhostPlayers(layer);
        guide::onQuit();
        render::onQuit();
        tools::applyPitch(false);
        owner = nullptr;
        probe = {};
    }

    void onComplete() {
        render::onComplete();
        auto* layer = GameManager::get()->m_playLayer;
        if (st == State::Recording && alive(layer)) {
            recFrame = std::max(recFrame, macro::frameNow(layer));
            endRecording("the level is complete");
        }
        else if (st == State::Playing && alive(layer)) {
            endPlayback("the level is complete", layer);
        }
    }

    void beforeStep(PlayLayer* layer) {
        if (!layer || buf.simulating) return;
        updateEnvironment();   // late click rescue or the guide switched on / off in a menu
        int f = macro::frameNow(layer);
        // the ghost's start: your icons exactly as the level begins (once per level)
        if (f == 0 && startLayer != layer && layer->m_player1) {
            freeExact(start1);
            freeExact(start2);
            capture(start1, layer, layer->m_player1);
            if (layer->m_player2) capture(start2, layer, layer->m_player2);
            startDual = layer->m_gameState.m_isDualMode;
            startLayer = layer;
        }
        if (attemptStart) {
            attemptStart = false;
            if (st == State::ArmedRecord) beginRecording(layer);
            else if (st == State::ArmedPlay) beginPlayback(layer);
        }
        if (st == State::Recording && alive(layer)) {
            if (f < recFrame) rollbackToFrame(layer, f);   // the frame stepper went back
            if (reanchorNext != NO_NEXT) reanchor(f);
            recFrame = f;
        }
        else if (st == State::Playing && alive(layer)) {
            // the macro's step for this physics step: the game's counter, plus the offset a practice respawn needed (v1.77.5)
            bool respawned = reanchorNext != NO_NEXT;
            if (respawned) {
                playOffset = reanchorNext - f;
                reanchorNext = NO_NEXT;
            }
            else if (f == 0) {
                playOffset = 0;   // the start of the level is the game's own numbering
            }
            int s = f + playOffset;
            if (respawned || s < lastPlayFrame) seek(layer, s);   // the cursor and both players' held state at that step
            // every input of this step, in the recorded order, before the game runs the step (nothing reads the icon's position)
            while (playIndex < cur.events.size() && cur.events[playIndex].frame <= s) {
                auto const& e = cur.events[playIndex++];
                sendInput(layer, e.down, e.player);
            }
            lastPlayFrame = s;
        }
    }

    void afterStep(PlayLayer* layer) {
        if (!layer || buf.simulating) return;
        probeStep(layer);
        if (st == State::Recording && alive(layer) && layer->m_player1) {
            PathPoint p;
            p.frame = recFrame + stampOffset;
            p.x = layer->m_player1->getPositionX();
            p.y = layer->m_player1->getPositionY();
            p.mode = static_cast<uint8_t>(studioModeOf(layer->m_player1));
            p.second = secondIconOf(layer);
            if (p.second) {
                p.x2 = layer->m_player2->getPositionX();
                p.y2 = layer->m_player2->getPositionY();
            }
            fillState(p, layer);
            if (cur.path.empty() || cur.path.back().frame < p.frame) cur.path.push_back(p);
            else if (cur.path.back().frame == p.frame) cur.path.back() = p;
            // v1.77.4: the checkpoints placed just before: the number of the first step that moved on from them (kept for good)
            for (auto it = kept.rbegin(); it != kept.rend() && it->next == NO_NEXT; ++it) {
                bool same = std::abs(p.x - it->p1.pos.x) < 0.01f && std::abs(p.y - it->p1.pos.y) < 0.01f;
                if (!same) it->next = p.frame;
            }
            noteMarkers(layer, p.frame);
        }
        if (st == State::Playing && alive(layer)) {
            checkTeleport(layer, lastPlayFrame);
            checkDrift(layer, lastPlayFrame);
            // v1.77.5: the checkpoints placed during this playback: the stamp of the first step that moved on from them
            if (auto* p1 = layer->m_player1) {
                for (auto it = kept.rbegin(); it != kept.rend() && it->next == NO_NEXT; ++it) {
                    bool same = std::abs(p1->getPositionX() - it->p1.pos.x) < 0.01f && std::abs(p1->getPositionY() - it->p1.pos.y) < 0.01f;
                    if (!same) it->next = lastPlayFrame;
                }
            }
            if (playIndex >= cur.events.size() && lastPlayFrame > playEnd + std::max(60, buf.tps)) endPlayback("the macro ended", layer);
        }
        hud(layer);
    }

    void onRawInput(PlayLayer* layer, bool down, bool isPlayer1) {
        if (st != State::Recording || !alive(layer) || isSending || cur.source == 0) return;
        Event e;
        e.frame = stampNow(layer);
        e.player = static_cast<uint8_t>(cur.twoPlayer && !isPlayer1 ? 2 : 1);
        e.down = down;
        e.flags = !cur.twoPlayer && layer->m_gameState.m_isDualMode ? FLAG_SHARED : 0;
        if (auto* icon = iconOf(layer, e.player)) {
            e.mode = static_cast<uint8_t>(studioModeOf(icon));
            e.x = icon->getPositionX();
            e.y = icon->getPositionY();
        }
        e.frac = sched::fracNow();
        append(cur, cur.source == 1 ? cur.events : cur.raw, e);
    }

    void onOrbUsed(PlayLayer* layer, PlayerObject* player, int objectId) {
        if (st != State::Recording || !alive(layer) || !player) return;
        Marker k;
        k.frame = recFrame + stampOffset;
        k.kind = MarkerKind::Orb;
        k.player = static_cast<uint8_t>(player == layer->m_player2 ? 2 : 1);
        k.value = objectId;
        k.x = player->getPositionX();
        k.y = player->getPositionY();
        cur.markers.push_back(k);
    }

    void onRescuedPress(PlayLayer* layer, int takenFrame, int usedFrame) {
        if (st != State::Recording || !alive(layer)) return;
        int from = takenFrame + stampOffset;
        int to = usedFrame + stampOffset;
        bool moved = false;
        for (size_t i = cur.events.size(); i-- > 0;) {
            auto& e = cur.events[i];
            if (e.frame < from) break;
            if (e.player == 1 && e.down && e.frame == from) {
                e.frame = to;
                moved = true;
                break;
            }
        }
        if (!moved) return;
        std::stable_sort(cur.events.begin(), cur.events.end(), [](Event const& a, Event const& b) { return a.frame < b.frame; });
        relinkByOrder(cur.events);
        truncatePath(cur.path, to);   // the steps since then followed the path before the rescue
        say("MACRO: a rescued press moved from step {} to step {} in the recording", from, to);
    }

    void onRescuedRelease(PlayLayer* layer, int takenFrame, int later) {
        if (st != State::Recording || !alive(layer) || later <= 0) return;
        int around = takenFrame + stampOffset;
        // the release taken in that step (its step counter can be one off from the copy's: the newest within one step of it)
        for (size_t i = cur.events.size(); i-- > 0;) {
            auto& e = cur.events[i];
            if (e.frame < around - 1) break;
            if (e.player == 1 && !e.down && std::abs(e.frame - around) <= 1) {
                int from = e.frame;
                e.frame += later;
                std::stable_sort(cur.events.begin(), cur.events.end(), [](Event const& a, Event const& b) { return a.frame < b.frame; });
                relinkByOrder(cur.events);
                truncatePath(cur.path, from);
                say("MACRO: a rescued release moved from step {} to step {} in the recording", from, from + later);
                return;
            }
        }
    }

    void onDeliveredInput(PlayLayer* layer, bool down, bool isPlayer1) {
        // the frame stepper's replay after a step back is recorded too: the macro was rolled back to the stepper's kept state, and these
        // are the inputs of the path from there
        if (st != State::Recording || !alive(layer) || isSending || cur.source == 1) return;
        Event e;
        e.frame = stampNow(layer);
        e.player = static_cast<uint8_t>(cur.twoPlayer && !isPlayer1 ? 2 : 1);
        e.down = down;
        e.flags = !cur.twoPlayer && layer->m_gameState.m_isDualMode ? FLAG_SHARED : 0;
        if (auto* icon = iconOf(layer, e.player)) {
            e.mode = static_cast<uint8_t>(studioModeOf(icon));
            e.x = icon->getPositionX();
            e.y = icon->getPositionY();
        }
        e.frac = sched::fracNow();
        append(cur, cur.events, e);
    }
}

// the game's practice checkpoints: placed (exact copy kept) and respawned at (the copy goes back in onReset, after the game's reset)
class $modify(MacroCheckpointLayer, PlayLayer) {
    void storeCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::storeCheckpoint(checkpoint);
        synca::mc::onCheckpointStored(this, checkpoint);
    }

    void loadFromCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::loadFromCheckpoint(checkpoint);
        synca::mc::onCheckpointLoaded(this, checkpoint);
    }
};
