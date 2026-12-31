#include "macro.hpp"
#include "stepper.hpp"
#include "macro_session.hpp"
#include "crash_guard.hpp"
#include "history_budget.hpp"
#include "input_scheduler.hpp"

#ifdef GEODE_IS_WINDOWS
#include <psapi.h>
#endif

// THE FRAME STEPPER (v1.49.0)
//
// HISTORY. While you play, the whole game state is kept every 60 physics steps (the game's own checkpoint, createCheckpoint: your icon,
// both players, the level's objects and triggers, the level time) and every press and release with its step. Nothing is shown and
// nothing is added to practice's checkpoints.
//
// BACK. One step back = the latest kept state at or before the step you want is loaded (the game's own checkpoint loader, so objects
// and triggers come back exactly as they were), then your logged inputs are played again up to that step and the level stands
// still there. So from 65% you can step back all the way to where the attempt started. Stepping forward after that plays your logged
// inputs again, until you click: a click of yours from there on replaces what came after it.
// v1.55.0: the state is loaded with the game's own checkpoint loader, straight: practice mode is never switched on.
//
// HOLD the step key and it keeps stepping (after a short wait, like a key repeat but one step every frame); CLICK while it stands still
// and the click is taken on the next step.

namespace synca::stepper {

    namespace {
        struct Kept {
            int frame;
            CheckpointObject* checkpoint;
            size_t bytes = 0;   // v1.65.0: what this saved state weighs (the process's memory before / after it)
        };
        std::vector<Kept> kept;
        std::vector<macro::Input> inputs;   // this attempt's presses and releases, by step
        PlayLayer* owner = nullptr;
        bool holdFwd = false, holdBk = false;
        float holdFwdTime = 0.f, holdBkTime = 0.f;
        float holdFwdAcc = 0.f, holdBkAcc = 0.f;
        constexpr float HOLD_DELAY = 0.32f;   // a held step key starts repeating after this
        constexpr float HOLD_RATE = 30.f;     // ... at this many steps a second, whatever the frame rate
        bool musicPaused = false;
        bool stepping = false;   // a step back is running (no new one may start inside it)
        int replayIndex = 0;
        constexpr int EVERY = 60;
        constexpr size_t MAX_KEPT = 1600;
        constexpr size_t KEEP_NEWEST = 16;   // the newest saved states are never thinned
        size_t avgBytes = 0;                  // the weight of one saved state in this level (smoothed)
        size_t keptBytes = 0;

        size_t privateBytes() {
#ifdef GEODE_IS_WINDOWS
            PROCESS_MEMORY_COUNTERS_EX pmc {};
            if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc)) return pmc.PrivateUsage;
#endif
            return 0;
        }

        size_t budgetBytes() {
            return cg::historyBudgetMB() * 1024 * 1024;
        }

        void recount() {
            keptBytes = 0;
            for (auto const& k : kept) keptBytes += k.bytes;
        }

        // v1.65.0: the history under its memory budget (history_budget.hpp): the older part thinned, the newest kept
        void fitBudget(size_t budget, char const* why) {
            std::vector<hb::Entry> list;
            list.reserve(kept.size());
            for (auto const& k : kept) list.push_back({ k.frame, k.bytes });
            auto drop = hb::toDrop(list, budget, KEEP_NEWEST);
            if (drop.empty()) return;
            for (size_t d = drop.size(); d-- > 0;) {
                auto& k = kept[drop[d]];
                if (k.checkpoint) k.checkpoint->release();
                kept.erase(kept.begin() + static_cast<long>(drop[d]));
            }
            recount();
            cg::crumbf("stepper history thinned ({}): {} states dropped, {} kept, {} MB", why, drop.size(), kept.size(), keptBytes / (1024 * 1024));
        }
        void freeKept() {
            for (auto& k : kept) {
                if (k.checkpoint) k.checkpoint->release();
            }
            kept.clear();
            keptBytes = 0;
        }

        void dropAfter(int frame) {
            while (!kept.empty() && kept.back().frame > frame) {
                if (kept.back().checkpoint) kept.back().checkpoint->release();
                keptBytes -= std::min(keptBytes, kept.back().bytes);
                kept.pop_back();
            }
        }

        void keep(PlayLayer* layer, int frame) {
            if (!kept.empty() && kept.back().frame >= frame) return;
            if (cg::memoryHigh()) return;   // the game is short of memory: no new saved states (the ones kept stay)
            size_t before = privateBytes();
            auto* cp = layer->createCheckpoint();
            if (!cp) return;
            cp->retain();
            size_t after = privateBytes();
            // the weight of this state: the memory it took (never below a small floor; a freed page elsewhere can make it look free)
            size_t bytes = std::max<size_t>(after > before ? after - before : 0, 64 * 1024);
            avgBytes = avgBytes == 0 ? bytes : (avgBytes * 7 + bytes) / 8;
            kept.push_back({ frame, cp, bytes });
            keptBytes += bytes;
            if (keptBytes > budgetBytes()) fitBudget(budgetBytes(), "over its budget");
            // a very long attempt: every other old state goes (the newest ones stay dense)
            if (kept.size() > MAX_KEPT) {
                std::vector<Kept> thin;
                for (size_t i = 0; i < kept.size(); ++i) {
                    if (i < kept.size() / 2 && i % 2 == 1) {
                        if (kept[i].checkpoint) kept[i].checkpoint->release();
                        continue;
                    }
                    thin.push_back(kept[i]);
                }
                kept = std::move(thin);
                recount();
            }
        }

        void sendLogged(PlayLayer* layer, int frame) {
            if (mc::state() == mc::State::Playing) return;   // a playing macro hands the game its own inputs
            while (replayIndex < static_cast<int>(inputs.size()) && inputs[static_cast<size_t>(replayIndex)].frame < frame) ++replayIndex;
            while (replayIndex < static_cast<int>(inputs.size()) && inputs[static_cast<size_t>(replayIndex)].frame == frame) {
                auto const& e = inputs[static_cast<size_t>(replayIndex++)];
                replaying = true;
                sched::execute(layer, e.down, !e.p2, sched::Source::Other);
                replaying = false;
                if (!e.p2) buf.realInput = buf.appliedInput = e.down;
            }
        }

        void pauseMusic(bool pause) {
            auto* fmod = FMODAudioEngine::sharedEngine();
            if (!fmod) return;
            if (pause && !musicPaused) {
                fmod->pauseAllMusic(true);
                musicPaused = true;
            }
            else if (!pause && musicPaused) {
                // the song goes on from where the level now is (it may have been stepped back)
                if (auto* layer = GameManager::get()->m_playLayer) {
                    float offset = layer->m_levelSettings ? layer->m_levelSettings->m_songOffset : 0.f;
                    double ms = (layer->m_gameState.m_levelTime + offset) * 1000.0;
                    if (ms >= 0.0) fmod->setMusicTimeMS(static_cast<unsigned>(ms), true, 0);
                }
                fmod->resumeAllMusic();
                musicPaused = false;
            }
        }
    }

    int historyStart() { return kept.empty() ? -1 : kept.front().frame; }
    int historyCheckpoints() { return static_cast<int>(kept.size()); }
    size_t historyBytes() { return keptBytes; }

    // the Crash Guard: memory is short (or an allocation failed): the older half of the history goes (the newest states stay)
    size_t emergencyFree(char const* why) {
        if (kept.size() <= KEEP_NEWEST || stepping || rewinding) return 0;
        size_t before = keptBytes;
        fitBudget(keptBytes / 2, why);
        return before - keptBytes;
    }

    void toggle(PlayLayer* layer) {
        if (!layer) return;
        macro::stepper = !macro::stepper;
        macro::stepRequests = 0;
        holdFwd = holdBk = false;
        pauseMusic(macro::stepper);
        macro::toast(macro::stepper ? "Frame stepper ON: step forward / back, hold to keep going, click any time" : "Frame stepper OFF");
        macro::refreshStepperHud(layer);
    }

    void stepBack(PlayLayer* layer, int steps) {
        if (!layer || !macro::stepper || kept.empty() || stepping) return;
        struct Busy {
            Busy() { stepping = true; }
            ~Busy() { stepping = false; }
        } busy;
        int now = macro::frameNow(layer);
        int target = std::max(kept.front().frame, now - std::max(1, steps));
        if (target >= now) return;
        // the latest kept state at or before the target
        Kept const* from = nullptr;
        for (auto const& k : kept) {
            if (k.frame <= target) from = &k;
        }
        if (!from || !from->checkpoint) return;
        // v1.55.0: the kept state is loaded straight into the level (the game's own checkpoint loader: players, objects, triggers, time).
        // No practice mode, no respawn, nothing added to practice's checkpoints, the level stays in the mode it was in.
        rewinding = true;
        layer->loadFromCheckpoint(from->checkpoint);
        rewinding = false;
        say("STEPPER: back to step {} (kept state at {}, replaying {} steps), practice {}", target, from->frame, target - from->frame,
            layer->m_isPracticeMode ? "was already on" : "stays off");
        // replay the logged inputs up to the target, without drawing
        replayIndex = 0;
        int guard = 0;
        while (macro::frameNow(layer) < target && guard++ < 20000) {
            macro::stepRequests = 1;
            layer->update(1.f / static_cast<float>(std::max(240, buf.tps)));
            if (layer->m_player1 && layer->m_player1->m_isDead) break;
        }
        macro::stepRequests = 0;
        // a respawn starts the song again: it stays paused while the stepper is on
        if (auto* fmod = FMODAudioEngine::sharedEngine()) fmod->pauseAllMusic(true);
        musicPaused = true;
        macro::refreshStepperHud(layer);
    }

    void holdForward(bool down) {
        holdFwd = down;
        holdFwdTime = 0.f;
        holdFwdAcc = 0.f;
        if (down && macro::stepper) macro::stepRequests = std::min(macro::stepRequests + 1, 8);
    }

    void holdBack(bool down) {
        holdBk = down;
        holdBkTime = 0.f;
        holdBkAcc = 0.f;
        if (down && macro::stepper) stepBack(GameManager::get()->m_playLayer, 1);
    }

    void frame(PlayLayer* layer, float dt) {
        // not while a step back is replaying (its own updates come through here)
        if (!macro::stepper || !layer || rewinding || stepping) return;
        // a held key repeats after a short wait, HOLD_RATE steps a second in real time (one step = one physics tick at your TPS)
        if (holdFwd) {
            holdFwdTime += dt;
            if (holdFwdTime > HOLD_DELAY) {
                holdFwdAcc += dt;
                while (holdFwdAcc >= 1.f / HOLD_RATE) {
                    holdFwdAcc -= 1.f / HOLD_RATE;
                    macro::stepRequests = std::min(macro::stepRequests + 1, 4);
                }
            }
        }
        if (holdBk) {
            holdBkTime += dt;
            if (holdBkTime > HOLD_DELAY) {
                holdBkAcc += dt;
                int steps = 0;
                while (holdBkAcc >= 1.f / HOLD_RATE) {
                    holdBkAcc -= 1.f / HOLD_RATE;
                    ++steps;
                }
                if (steps > 0) stepBack(layer, std::min(steps, 4));
            }
        }
    }

    void beforeStep(PlayLayer* layer) {
        if (layer && !buf.simulating) cg::noteStep();
        if (!layer || buf.simulating) return;
        sendLogged(layer, macro::frameNow(layer));
    }

    void afterStep(PlayLayer* layer) {
        if (!layer || buf.simulating || !Mod::get()->getSavedValue<bool>("stepper-history", true)) return;
        if (owner != layer) {
            freeKept();
            inputs.clear();
            owner = layer;
            avgBytes = 0;
            cg::crumb("stepper history: a new level, started again");
        }
        int f = macro::frameNow(layer);
        // a level whose saved states are heavy keeps them further apart (at least ~200 fit the budget)
        int every = hb::spacing(EVERY, avgBytes, budgetBytes(), 200);
        if (kept.empty() || f - kept.back().frame >= every) keep(layer, f);
    }

    void noteInput(GJBaseGameLayer* base, bool down, bool isPlayer1) {
        if (replaying || buf.simulating) return;
        auto* layer = typeinfo_cast<PlayLayer*>(base);
        if (!layer) return;
        int f = macro::inputFrame(layer);
        // a click of yours after a step back: what was logged after it is gone (your new path replaces it)
        while (!inputs.empty() && inputs.back().frame > f) inputs.pop_back();
        inputs.push_back({ f, down, !isPlayer1, false });
        replayIndex = static_cast<int>(inputs.size());
    }

    void onReset(PlayLayer* layer) {
        if (rewinding || !layer) return;
        int f = macro::frameNow(layer);
        dropAfter(f);
        while (!inputs.empty() && inputs.back().frame >= f) inputs.pop_back();
        replayIndex = static_cast<int>(inputs.size());
        if (owner == layer) keep(layer, f);
    }

    void onQuit() {
        freeKept();
        inputs.clear();
        owner = nullptr;
        holdFwd = holdBk = false;
        if (musicPaused) {
            musicPaused = false;
        }
    }
}
