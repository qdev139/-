#pragma once

#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/SliderNode.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <map>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/RingObject.hpp>
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cctype>
#include <climits>
#include <cmath>
#include <complex>
#include <deque>
#include <filesystem>
#include <functional>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace geode::prelude;

#include "synca.hpp"
#include "input_scheduler.hpp"

namespace synca {
    constexpr int HOOK_PRIORITY = -1000000;
    constexpr size_t PANEL_LINES = 6;
    constexpr int SPIDER_LAND = 12;

    constexpr uint64_t typeBit(GameObjectType type) {
        return 1ull << static_cast<int>(type);
    }

    constexpr uint64_t COLLIDING_TYPES = typeBit(GameObjectType::Solid) | typeBit(GameObjectType::Hazard) | typeBit(GameObjectType::Slope) |
                                         typeBit(GameObjectType::CollisionObject) | typeBit(GameObjectType::AnimatedHazard);

    constexpr uint64_t HAZARD_TYPES = typeBit(GameObjectType::Hazard) | typeBit(GameObjectType::AnimatedHazard);

    constexpr uint64_t INTERACT_TYPES =
        typeBit(GameObjectType::YellowJumpPad) | typeBit(GameObjectType::PinkJumpPad) | typeBit(GameObjectType::RedJumpPad) |
        typeBit(GameObjectType::GravityPad) | typeBit(GameObjectType::SpiderPad) | typeBit(GameObjectType::YellowJumpRing) |
        typeBit(GameObjectType::PinkJumpRing) | typeBit(GameObjectType::RedJumpRing) | typeBit(GameObjectType::GravityRing) |
        typeBit(GameObjectType::GreenRing) | typeBit(GameObjectType::DropRing) | typeBit(GameObjectType::CustomRing) |
        typeBit(GameObjectType::DashRing) | typeBit(GameObjectType::GravityDashRing) | typeBit(GameObjectType::SpiderOrb) |
        typeBit(GameObjectType::InverseGravityPortal) | typeBit(GameObjectType::NormalGravityPortal) |
        typeBit(GameObjectType::GravityTogglePortal);

    constexpr uint64_t STOP_TYPES =
        typeBit(GameObjectType::ShipPortal) | typeBit(GameObjectType::CubePortal) | typeBit(GameObjectType::BallPortal) |
        typeBit(GameObjectType::UfoPortal) | typeBit(GameObjectType::WavePortal) | typeBit(GameObjectType::RobotPortal) |
        typeBit(GameObjectType::SpiderPortal) | typeBit(GameObjectType::SwingPortal) | typeBit(GameObjectType::DualPortal) |
        typeBit(GameObjectType::SoloPortal) | typeBit(GameObjectType::TeleportPortal) | typeBit(GameObjectType::TeleportOrb);

    constexpr uint64_t MODE_TYPES =
        typeBit(GameObjectType::ShipPortal) | typeBit(GameObjectType::CubePortal) | typeBit(GameObjectType::BallPortal) |
        typeBit(GameObjectType::UfoPortal) | typeBit(GameObjectType::WavePortal) | typeBit(GameObjectType::RobotPortal) |
        typeBit(GameObjectType::SpiderPortal) | typeBit(GameObjectType::SwingPortal);

    // what works once and is over: it must not work on the ghost again when you are in it already
    constexpr uint64_t USED_ONCE_TYPES = typeBit(GameObjectType::InverseGravityPortal) | typeBit(GameObjectType::NormalGravityPortal) |
        typeBit(GameObjectType::GravityTogglePortal) | typeBit(GameObjectType::GravityPad) | typeBit(GameObjectType::SpiderPad) |
        typeBit(GameObjectType::YellowJumpPad) | typeBit(GameObjectType::PinkJumpPad) | typeBit(GameObjectType::RedJumpPad);

    bool isMode(PlayerObject* p, GameObjectType portal);

    constexpr uint64_t SIZE_TYPES = typeBit(GameObjectType::RegularSizePortal) | typeBit(GameObjectType::MiniSizePortal);
    bool hasType(uint64_t mask, GameObject* object);
    float speedPortalValue(int id);

    std::string stageText();
    std::string stageShortText();
    std::string rhythmText();
    void ghostAudit(PlayerObject* real, PlayerObject* ghost);
    void deathSnapshot(PlayLayer* layer, float percent);
    void sendButton(PlayLayer* layer, bool down);
    float stepScale();
    int st(int ticks240);
    // the fewest ticks the assist may assume between two edges of YOURS (default 5 = 20.8 ms, about 24 clicks a second): a route that needs
    // a faster flip than that is a route nobody can click, so it does not count as a way out
    int humanMinGap();
    void updateRhythm(bool wasDown, int observedTicks);
    void resetRhythm();

    struct Watched {
        double x;
        double y;
        int movedTick;
        double vx = 0.0;
        double vy = 0.0;
        double pvx = 0.0;
        double pvy = 0.0;
        double rot = 0.0;
        double vrot = 0.0;
    };
    constexpr int MOVER_TICKS = 120;
    constexpr size_t WATCH_LIMIT = 4096;
    inline std::unordered_map<GameObject*, Watched> watched;

    // MOVER TAPES. A hazard that has not started to move cannot be predicted from its speed (it has none yet). But a hazard that
    // starts when you pass a certain x does the same thing, from the same x, on every try. So what each moving hazard did is
    // recorded (where YOU were when it began, where it stood, where it was after 1, 2, 3 ... ticks), and once two tries gave the same
    // recording the ghost knows the hazard will start when it reaches that x. A recording that differs between tries (a hazard that
    // moves because of something YOU did) is never used.
    struct MoverPhase {
        double startX = 0.0;
        double baseX = 0.0, baseY = 0.0;
        std::vector<std::pair<float, float>> disp;
        int confirmations = 0;
    };
    struct MoverTape {
        MoverPhase ref;
        MoverPhase cur;
        bool recording = false;
        bool doneThisAttempt = false;
        int quiet = 0;
    };
    inline std::unordered_map<GameObject*, MoverTape> moverTapes;
    inline std::vector<GameObject*> recordingMovers;
    // v1.0.25, THE WALL MAP AND THE GHOST SEE THE SAME MOVES (0 = as it was, for the test bench)
    inline int liveMoves = 1;
    // a hazard in the middle of a move it made the same way on earlier tries: that recording, and how far it is in it (null = not known)
    MoverPhase const* moverMidway(GameObject* object, int& done);
    // how far a hazard that is only seen moving will have come after `steps` ticks (its speed, how the speed changes, the curve it flies)
    void moverGuess(Watched const& w, int steps, double& dx, double& dy);
    void moverTapesAttempt();
    void moverTapesResync();

    struct Drift {
        std::vector<CCPoint> path;
        bool active = false;
        int index = -1;
        int compared = 0;
        float maxErr = 0.f;
        int maxAt = 0;
    };
    inline Drift drift;
    void refreshPanel();

    constexpr size_t EXPORT_LINES = 400;
    inline std::deque<std::string> exportLines;
    inline int logClock = 0;
    void sayLine(std::string const& msg);
    bool isGhost(PlayerObject* p);
    void resetPending();
    void readSettings();

    inline int watchdogUntil = 0;
    inline int watchdogStrikes = 0;
    void clickBudget();
    // the buffer was just turned off: nothing of it keeps the button (called before applyStage)
    void handsOff(PlayLayer* layer);
    void applyStage();
    void refreshWatermark();
    void refreshAutoTag();
    void updateProgressStageBand(PlayLayer* layer);

    size_t memorySpots();
    void exportConsole();
    void autoSaveConsole(float percent);
    std::string stageText();
    void dropGhosts();
    PlayerObject* makeGhost(PlayLayer* layer);
    void sweepGhostLayer();
    bool gameHolds(PlayerObject* player);
    void verifyDelivery(PlayLayer* layer, PlayerObject* p1);

    struct InputSlot {
        bool realInput = false, appliedInput = false, isPlayer1 = false;
        std::deque<QueuedInput> queue;
        int shift = 0, releaseShift = 0;
        int sinceInput = 999, rapid = 0;
        std::array<int, 7> altDownSamples{}, altUpSamples{};
        int altDownSampleCount = 0, altUpSampleCount = 0, altDownSampleNext = 0, altUpSampleNext = 0;
        int altDownEvery = 7, altUpEvery = 7;
        bool autoReleased = false, autoDash = false;
    };
    inline InputSlot slotP2;
    void swapInputSlot(InputSlot& s);

    struct P2Context {
        explicit P2Context(PlayLayer* layer) {
            g_p2.active = true;
            swapInputSlot(slotP2);
            if (g_p2.needsReset) {
                g_p2.needsReset = false;
                buf.queue.clear();
                buf.shift = 0;
                buf.releaseShift = 0;
                buf.realInput = buf.appliedInput = gameHolds(layer->m_player2);
                buf.isPlayer1 = false;
                resetRhythm();
                buf.rapid = 0;
                buf.sinceInput = 999;
                buf.autoReleased = buf.autoDash = false;
            }
        }
        ~P2Context() {
            swapInputSlot(slotP2);
            g_p2.active = false;
        }
        P2Context(P2Context const&) = delete;
        P2Context& operator=(P2Context const&) = delete;
    };
    bool p2OwnBuffer(PlayLayer* layer);
    void syncHeld(PlayLayer* layer);
    void sendButton(PlayLayer* layer, bool down);
    void pressGhost(PlayerObject* ghost, bool down);
    void copyState(PlayerObject* ghost, PlayerObject* real);

    constexpr int HOLD_SAMPLES = 8;

    struct HoldStats {
        int samples[HOLD_SAMPLES] = {};
        int count = 0;
        int index = 0;

        void add(int ticks) {
            samples[index] = std::clamp(ticks, 1, 240);
            index = (index + 1) % HOLD_SAMPLES;
            count = std::min(count + 1, HOLD_SAMPLES);
        }

        int pick(int fallback, int percent) const {
            if (count == 0) {
                return fallback;
            }
            int tmp[HOLD_SAMPLES];
            std::copy(samples, samples + count, tmp);
            int at = std::min(count - 1, count * percent / 100);
            std::nth_element(tmp, tmp + at, tmp + count);
            return tmp[at];
        }
    };

    inline HoldStats tapHold, robotHold;

    // the click catalogue (engine_clicks.cpp): the order is the table there
    enum ClickKind : int {
        CK_ORB_YELLOW, CK_ORB_PINK, CK_ORB_RED, CK_ORB_BLUE, CK_ORB_GREEN, CK_ORB_BLACK, CK_ORB_DASH_GREEN, CK_ORB_DASH_PINK,
        CK_ORB_SPIDER, CK_ORB_TELEPORT, CK_ORB_TOGGLE, CK_DASH_RELEASE,
        CK_CUBE_GROUND, CK_CUBE_AIR_BUFFER, CK_CUBE_DOUBLE, CK_CUBE_SPAM, CK_CUBE_SLOPE, CK_CUBE_MINI, CK_CUBE_UPSIDE, CK_CUBE_RELEASE,
        CK_SHIP_PRESS, CK_SHIP_RELEASE, CK_SHIP_TAP, CK_SHIP_MINI, CK_SHIP_SPAM,
        CK_BALL_GROUND, CK_BALL_AIR_BUFFER, CK_BALL_DOUBLE, CK_BALL_MINI, CK_BALL_SPAM, CK_BALL_RELEASE,
        CK_UFO_GROUND, CK_UFO_AIR, CK_UFO_DOUBLE, CK_UFO_SPAM, CK_UFO_MINI,
        CK_WAVE_PRESS, CK_WAVE_RELEASE, CK_WAVE_SPAM, CK_WAVE_MINI, CK_WAVE_TAP,
        CK_ROBOT_GROUND, CK_ROBOT_AIR_BUFFER, CK_ROBOT_RELEASE_SHORT, CK_ROBOT_RELEASE_BOOST, CK_ROBOT_MINI, CK_ROBOT_DOUBLE,
        CK_SPIDER_GROUND, CK_SPIDER_AIR, CK_SPIDER_DOUBLE, CK_SPIDER_MINI, CK_SPIDER_SPAM,
        CK_SWING_FLIP, CK_SWING_DOUBLE, CK_SWING_SPAM, CK_SWING_MINI, CK_SWING_RELEASE,
        CK_DUAL_SAME, CK_DUAL_MIXED, CK_DUAL_MIRROR,
        CK_FP_240, CK_FP_120, CK_FP_60, CK_TIGHT, CK_PORTAL_CLICK, CK_FAST_SPEED, CK_MID_TICK, CK_BEST_EFFORT,
        CK_TIMING_EARLY, CK_TIMING_ONTIME, CK_TIMING_LATE, CK_LEDGE_HOLD,
        CK_SCENE_BASE,
        // what is in front of a cube / robot jump (engine_clicks.cpp, readScene): 10 scenes x (4 cube + 2 robot variants)
        CK_COUNT = CK_SCENE_BASE + 60
    };
    inline int clickLedgeTicks = -1; // a press on a platform: ticks until the icon would walk off its edge (-1 = not a ledge)
    inline int clickNow = -1;   // kind of the click being decided
    inline int clickDual = -1;  // CK_DUAL_* when two icons are steered, else -1
    int readClick(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, float midTick);
    bool clickLedgeHoldOn();
    void clickPassed();
    void clickRelease(int heldTicks);
    int clickCapTicks();
    int clickHoldFor(int fallback);
    bool clickWantsCentre();
    bool clickWantsRobust();
    bool clickFpCare();
    char const* clickName(int kind);
    int clickWindowTag(int windowTicks);
    void clickSaved(int delay, int windowTicks, bool bestEffort);
    void clickNoSave(bool late = false);
    void clickPortal();
    void clickDeath();
    std::string clickSummaryLine();

    enum class InputKind { Tap, Wave, Robot, Other };
    inline int pressTick = -1;
    inline InputKind pressKind = InputKind::Other;
    InputKind kindOf(PlayerObject* p);
    void recordRealInput(bool down, PlayerObject* p1);
    void forgetPress();
    int holdEstimate();
    void watchObject(GameObject* object);

    inline std::vector<GameObject*> movingNow;
    void updateWatched();

    struct Mover {
        GameObject* object;
        double x, y, vx, vy;
        double turn = 0.0;
        double rotX = 0.0, rotY = 0.0, vrot = 0.0;
        double ax = 0.0, ay = 0.0;
        int accelSteps = 0;
        // a hazard that has not started yet: its recording and the number of ticks until you reach the x where it starts
        MoverPhase const* phase = nullptr;
        int phaseDelay = 0;
        // v1.64.0: a hazard its triggers will move (trigger_plan.hpp): the index of its plan, and its rotation before the ghost ran
        int plan = -1;
        double rot0 = 0.0;
        double reach = 0.0;   // v1.0.8: how far its triggers can take it along your way (not placed while the ghost is further off than that)
    };
    inline std::vector<Mover> movers;
    void collectMovers();
    void placeMovers(int steps, double ghostX = 0.0);
    void finishDrift(char const* why);
    void driftStep(PlayerObject* real);

    constexpr float SLICE = 15.f;
    constexpr int OUTCOME_TICKS = 90;

    struct Spot {
        uint32_t ok = 0;
        uint32_t bad = 0;
        uint32_t deaths = 0;
        uint32_t delaySum = 0;
        uint32_t last = 0;
        uint32_t upOk = 0, upSum = 0, upLast = 0;   // the delays of releases (they were mixed with the presses)
        uint32_t broken = 0; // saves here whose promise of staying alive was broken by a death (the ghost was wrong)
    };
    void memoryBroken(int slice);
    bool memoryDoubts(int slice);

    inline std::unordered_map<int, Spot> memory;
    inline std::string memoryKey;
    inline bool memoryDirty = false;
    inline int memoryUpdates = 0;

    struct PendingOutcome {
        bool active = false;
        int slice = 0;
        int tick = 0;
        int delay = 0;
        bool skipped = false;
        bool down = true;
    };
    inline PendingOutcome pending;

    inline float frontierBest = 0.f;
    int sliceOf(PlayerObject* p);
    Spot spotAround(int slice);
    std::filesystem::path memoryFile();
    size_t memorySpots();
    void saveMemory();
    void memoryAutosave();
    void loadMemory(GJGameLevel* level);
    void memoryChanged();
    void creditPending();
    void memoryNote(PlayerObject* p1, int delay, bool down);
    void memoryTick();

    bool memorySaysSkip(int slice);
    void memoryDeath();
    bool memorySaysSkip(int slice);
    int memoryDelay(int slice, bool down);
    float memoryHardestX();
    bool memoryRisky(int slice);
    void snapshotObject(GameObject* object);

    struct NodeMark {
        CCNode* node;
        unsigned count;
    };
    inline std::vector<NodeMark> levelMarks;
    void markLevelNodes(PlayLayer* layer);
    void sweepLevelNodes();
    void restoreObjects();
    void advanceGhost(PlayerObject* ghost, float dt);
    void checkGhost(PlayLayer* layer, PlayerObject* ghost, float dt);
    void setGhostMode(PlayerObject* ghost, GameObjectType type);
    bool isFlying(PlayerObject* player);
    void releaseAutoClicks(int who = 0);

    enum class SimEnd { Ok, StopSearch };
    int simulate(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter, int stopAt, SimEnd* end);

    inline std::chrono::steady_clock::time_point clickStart;
    inline bool clickTimed = false;
    double clickMs();
    bool clickOverTime();
    double searchBudget();
    // v1.46.3: the measured cost of a ghost run (engine_accuracy.cpp / engine_core.cpp)
    double usPerGhostTick();
    double ghostRunMs(int ticks);
    bool ghostRunFits(double elapsedMs, int ticks, double budgetMs);
    // v1.86.0 PATH TIME BUDGET (like Afterflow's click budget, for the path view): ghost runs started by the path
    // have a deadline, checked every 8 ticks inside simulate, so one run in a dense level cannot stall a frame.
    double pathElapsedMs();
    bool pathOverTime();
    struct PathTimeScope {
        bool prevTimed;
        double prevBudget;
        explicit PathTimeScope(double budgetMs) : prevTimed(buf.pathTimed), prevBudget(buf.pathBudgetMs) {
            if (!buf.pathTimed) {
                buf.pathTimed = true;
                buf.pathStart = std::chrono::steady_clock::now();
                buf.pathBudgetMs = std::max(0.5, budgetMs);
                buf.pathAborted = false;
            }
        }
        ~PathTimeScope() {
            if (!prevTimed) {
                buf.pathTimed = false;
                buf.pathAborted = false;
                buf.pathBudgetMs = prevBudget;
            }
        }
    };
    // where the ghost time goes (GHOST SPEED TEST, engine_session.cpp)
    inline double profAdvanceUs = 0.0;
    inline double profUpdateUs = 0.0;
    inline double profCollideUs = 0.0;
    inline double profFilterUs = 0.0;
    inline double profOrigUs = 0.0;
    inline long profObjects = 0;
    inline long profChecks = 0;
    std::string ghostSpeedTest();

    // device calibration + prediction accuracy (engine_accuracy.cpp)
    inline double calibTicks = 0.0;   // ghost ticks run during the current click
    inline double calibUs = 0.0;      // microseconds those ticks took
    inline double lastClickSimMs = 0.0; // how much of the last click was ghost runs (for the lag report)
    inline double horizonScale = 1.0; // look-ahead multiplier this device can afford (0.45 .. 1)
    void loadCalibration();
    void calibrateClick();
    int scaledHorizon(int ticks, int floorTicks240);
    void notePrediction(int surviveTicks, bool bestEffort, int slice);
    void predictionEdge();
    void predictionTick();
    void predictionDeath(float percent);
    void predictionReset();
    std::string accuracyText();
    void letGo(GJBaseGameLayer* layer, bool player1);   // the game was told to release: does it?
    inline bool checkLetGo = true;                      // (the test bench switches it off to compare)

    struct ClickTimer {
        // Only the outermost timer owns the click: a nested one must not restart the deadline or switch it off on exit.
        bool const outer;
        ClickTimer() : outer(!clickTimed) {
            if (outer) {
                clickStart = std::chrono::steady_clock::now();
                clickTimed = true;
            }
        }
        ~ClickTimer() {
            if (outer) {
                calibrateClick();
                clickTimed = false;
            }
        }
        ClickTimer(ClickTimer const&) = delete;
        ClickTimer& operator=(ClickTimer const&) = delete;
    };

    // times one ghost run of a click (see simulate)
    struct CalibScope {
        std::chrono::steady_clock::time_point t0;
        int const* ticks = nullptr;
        bool on = false;
        CalibScope() : on(clickTimed) {
            if (on) t0 = std::chrono::steady_clock::now();
        }
        ~CalibScope() {
            if (!on || !ticks) return;
            calibUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            calibTicks += *ticks;
        }
    };
    int simulateOrbs(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter, int stopAt, SimEnd* end);

    // the hold search (engine_hold.cpp): a press that would die waits while every tick looks at a few more timings
    struct HoldRequest {
        bool dual = false, robot = false, spider = false, centre = false;
        bool flaps = false;     // UFO or swing
        bool orb = false, orbNow = false;   // an orb press: which timings touch the orb, does the click as it is use it
        int orbFrom = 0, orbTo = 0;
        bool distant = false;       // the orb is still a long way off: the press just waits, the timings are looked at when it comes near
        bool dash = false;      // a dash orb: the length of your hold matters
        bool fallback = false;  // robot: the press as it was made lives with another hold: only a timing that is good with yours is better
        bool grow = false;      // the wait may grow to the end of the platform (up to 48 ticks)
        bool doomed = false;    // it lands, but in a place no jump gets out of: only a timing that really stands is better, else it goes at once
        int maxDelay = 0, horizon = 0, releaseAfter = -1, base = 0, early = 0, slice = 0, learned = 0;
        std::string tag;
    };
    enum class HoldResult { Nothing, Held };
    HoldResult holdStart(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, HoldRequest const& r);
    void holdTick(PlayLayer* layer);
    void holdCancel();
    bool holdActive();
    bool holdOrbAgain(bool secondOrb);   // you clicked again while a press waits for a far orb: one press, your last release
    int holdLastTick();                  // ... and how many ticks the waiting press has left at most
    int holdOrbLength(int held);         // the longest a press that waited for a far orb is held after it
    bool holdSpotBroken(int slice);
    // the wave hold (engine_wavehold.cpp): the same for a controlled wave press or release
    enum class WaveHoldResult { Unknown, Pass, Held };
    WaveHoldResult waveHoldStart(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int maxDelay, int horizon, int early,
        int slice, std::string const& tag);
    void waveHoldTick(PlayLayer* layer);
    void waveHoldCancel();
    bool waveHoldActive();
    bool waveHoldFollow(bool down, int early);
    int waveUsualNext(bool down, float x, float* out, int most);
    void waveRhythmEdge(PlayerObject* p1, bool down);
    void waveRhythmForget();
    // engine_next.cpp: where your next clicks come (learned while you play)
    struct NextClicks {
        int hold = -1;       // how long you usually hold a press made here
        int next = -1;       // ticks from now until your next press
        int nextHold = -1;
        int second = -1;     // and the one after it
        int stamp = 0;       // the tick these count from
    };
    inline NextClicks nextNow;   // what comes after the click being judged
    inline bool liveOpen = false;   // liveOn: the time ran out before your next click was tried everywhere, nothing is known against this timing
    inline bool liveTight = false;  // liveOn: it lives only if your next click is right on time
    inline bool flapSoft = false;   // flapLive: there is a way on, but not with the next click where you usually make it
    inline bool orbSoft = false;    // orbTry: this timing lives, but not with your usual next click
    inline int orbEarly = 0;        // what the press at hand is early by (intercept), for alignOrb
    int orbTry(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int k, int horizon, int releaseAfter, bool* used, SimEnd* end);
    inline int clicksBehind = 0;    // the clicks that wait already behind the one being judged (judgeWaiting)
    inline int airGoal = -1;        // the tick air_way.cpp picked for the click being judged (-1 = none)
    // SWING: the arithmetic of air_way.cpp first, the ghost only flies what it lets through. -1 = it does not know, the old way decides
    int airScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold, SimEnd* end);
    int flapLive(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold);
    bool robotSteady(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon);
    inline int nextApart = 1;       // (test bench) 0: two clicks close together share one place in nextClicksAt, as before v1.0.28
    int yourUsualGap();             // ticks between your last presses (-1 = not known)
    int dashOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int hold, int lived);
    int liveOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int hold, int lived, int past = 36);
    void nextEdge(PlayerObject* p1, bool down);
    void nextForget();
    NextClicks nextClicksAt(PlayerObject* p1, bool down);
    inline bool rejudging = false;   // a click that waited behind another one gets its own decision now
    bool waveTapsFast();
    inline bool holdOff = false;    // the old search inside the click (to compare the two in the test bench)
    inline int robotCalm = 3;       // (test bench) 0: a robot jump that lives for a while waits for the edge of its platform like any other
    inline int robotOrb = 1;        // (test bench) 0: an orb on the way of a robot jump is not looked at
    inline bool robotByOrb = false; // it lives because of an orb you can click on the way
    int robotOrbOn(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int lived);
    inline int flapCap = 1;         // (test bench) 0: a UFO or swing flap may be held for the whole window, as before v1.0.27
    inline bool dashShort = false;  // the time ran out before every release of a dash was tried
    inline bool nextOff = false;    // the judging before v1.0.8: nothing known of your next click (test bench only)
    inline int simLookOn = 0;       // ticks a run goes on after the ghost stands (0 = it ends there, as always)
    inline bool simWeak = false;    // it stood, but died within simLookOn
    inline int simSafeTicks = 0;    // how long the last run that ended standing really was (the promise a save makes)
    inline int simStoodAt = -1;     // the tick (after the press) it stood in, in the last run that looked on
    // engine_landing.cpp (v1.0.20): a landing with no way out, and a click let go just before the landing
    int deadEnd(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int releaseAfter);
    int robotLift(PlayLayer* layer, PlayerObject* p1, int keep, int most);   // a robot jump a little too low for the orb on its way: ticks to hold on
    void airClick(bool on);
    void airTick(PlayerObject* p1);
    int landingRelease(PlayLayer* layer, PlayerObject* p1, int reach);
    int orbRelease(PlayLayer* layer, PlayerObject* p1, int reach);
    inline bool orbKeep = true, cliffNow = true, tapNow = true, wallNow = true, robotLiftOn = true, robotHigher = true, cliffNext = true, moversOnce = true, moversDue = true;   // (test bench: false = as before v1.0.31)
    std::vector<CCPoint> recordRun(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter, bool* died = nullptr, bool traceThroughHits = false, int* collisionAt = nullptr);
    inline std::vector<CCRect> hazardRects;
    inline std::vector<CCRect> solidRects;
    inline bool hazardsScanned = false;
    float pointClearance(CCPoint at, float halfW, float halfH);
    void ensureHazards(PlayLayer* layer);
    inline bool pathBestEffort = false;

    struct WaveRoute {
        std::vector<int> edges;
        int reach = 0;
        bool survives = false;
        int runs = 0;
        bool tapStyle = false;
    };

    void noteYourPress(int tick);
    // ticks between YOUR recent presses (average of the last few, counting the one being decided), or -1 when fewer than two
    int yourPressGap();
    int quickPresses(int slowest);   // how many of your last presses (4 at most) came quickly behind each other
    // v1.0.28: the game forgets the orbs you left in this tick BEFORE a waiting click is sent (your own clicks come before that): on the last tick of an
    // orb a click of yours got it, the same click from the buffer did not. While a click waits, that is done right after it is sent (hooks_player.cpp)
    inline int orbGrid = 1;          // (test bench: 0 = as before v1.0.28, see nextTry in engine_hold.cpp)
    inline int ringsLate = 1;        // (test bench: 0 = as before)
    inline bool waveRoomOn = true;   // (test bench: false = as before v1.0.38)
    inline bool spamJumps = true;    // (test bench: false = as before v1.0.31)
    inline int cubeSpamFrom = 4;     // (test bench: 2 = as before v1.0.28)
    // ticks between your last two presses (the one being decided counts), or -1
    int yourLastPressGap();
    void resetYourPresses();
    double yourCps();

    // a route of clicks (a press and a release each) through the next ticks, for Full as a ball, a UFO or a spider. Everything in it is an
    // absolute tick, so a search can go on in the next tick where it stopped.
    struct TapSearch {
        struct Node {
            int reach = 0, lo = 0, hi = 0, at = 0, step = 1, tries = 0;
            bool held = false, odd = false, sorted = false;
            std::vector<std::pair<int, int>> found;   // a click, and how far it gets
        };
        bool on = false, survives = false;
        int goal = 0, gap = 3, hold = 4;
        std::vector<int> route;   // the way as it is tried now: ticks where the button turns
        size_t fired = 0;         // how many of them went out since the search began
        size_t fixed = 0;         // how many of them can not be taken back
        std::vector<Node> stack;
        std::vector<int> best;
        int bestReach = 0, drops = 0, runs = 0;
        int through() const { return goal - std::max(1, st(2)); }
        void begin(PlayLayer* layer, PlayerObject* p1, int now, std::vector<int> way, size_t fixedFlips, int goalTick, int gapTicks, int holdTicks);
        void open(int now, int reach);
        // goes on for about this long; true when it is done (best, bestReach, survives)
        bool step(PlayLayer* layer, PlayerObject* p1, int now, double ms);
        // one run along a way: the tick it lives to
        static int check(PlayLayer* layer, PlayerObject* p1, int now, std::vector<int> const& way, int goalTick);
    };    bool pathFollowActive();
    void resetPathFollow();
    void endPathFollow(PlayLayer* layer, char const* why);
    bool followOnEdge(PlayLayer* layer, PlayerObject* p1, bool down);
    void tickPathFollow(PlayLayer* layer, PlayerObject* p1);
    WaveRoute liveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, double budgetMs);
    WaveRoute planTapRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> seed, int horizon,
        int hold, double budgetMs, int fixedPairs, int slack);

    constexpr int ROUTE_LOOK = 300;   // 1.25 s: one 480-tick run cost more than the whole planning budget, so the planner never got past the first spike (v1.45.0)
    void backgroundRoute(PlayLayer* layer, PlayerObject* p1);
    int routeGuidedPress(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int maxDelay, int hold, std::string* why);
    void forgetWaveRoute();
    void startDrift(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter);
    void decided(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter);
    int fullWaveHorizon(bool mini);
    int alignOrb(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, int releaseAfter, int learned, int maxDelay, int* landed, int reach = 0);

#ifdef GEODE_IS_MOBILE
    inline constexpr bool IS_PHONE = true;
#else
    inline constexpr bool IS_PHONE = false;
#endif
    inline int dbgBestK = 0;
    inline int dbgBestRet = -1;

    constexpr int WAVE_TURN_MARGINS[] = { 4, 8, 12 };
    constexpr int WAVE_MIN_TURN = 6;
    constexpr int WAVE_ESCAPE = 16;
    int waveScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int target, SimEnd* end);

    constexpr int ROBOT_HOLDS[] = { 6, 14, 26, 45 };
    inline int robotUsedHold = -1;

    inline bool quickScore = false;
    int robotScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int target, SimEnd* end);

    constexpr int SPIDER_RETAP[] = { 4, 8, 12 };
    constexpr int SPIDER_MIN_RETAP = 4;
    int spiderScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int releaseAfter, int target, SimEnd* end);

    constexpr int SAME_CRASH_TRIES = 4;
    inline bool crashFixed = false;
    inline bool longDelayBypass = false;
    inline bool bandsPausedByHand = false;

    bool sameCrash(int k, int ret, int base, int& streak);
    int delayStep(int k);
    int nextDelay(int k, int maxDelay);
    int searchSmallest(int horizon, int maxDelay, int base, int* landed, std::function<int(int, int, SimEnd*)> const& score, double budget = -1.0, bool quiet = false, bool needFull = false);
    int searchTwoPass(int horizon, int maxDelay, int base, int* landed, std::function<int(int, int, SimEnd*)> const& score, bool needFull = false);

    constexpr int SHIP_RECOVER[] = { 8, 16, 24 };
    int shipScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int target, SimEnd* end);

    constexpr int UFO_REFLAP[] = { 6, 12, 18 };
    int ufoScore(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, int horizon, int releaseAfter, int target, SimEnd* end);

    inline bool marginUsed = false;
    int searchWave(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay, int base, int* landed);
    int searchDelay(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool anyWave, int horizon, int maxDelay, int releaseAfter, int base, int* landed, bool needFull = false);

    struct BenchRun {
        float startX = 0.f, startY = 0.f, dt = TICK;
        std::vector<std::pair<int, bool>> inputs;
        std::vector<CCPoint> track;
    };
    inline BenchRun benchLive;
    inline bool benchRecording = false;
    inline bool benchNeedStart = false;
    inline bool benchPending = false;
    inline std::string lastBench;
    std::filesystem::path benchFile();
    size_t benchSavedTicks();
    bool benchLoad(BenchRun& r);
    void benchStart(PlayLayer* layer, PlayerObject* p1);
    void benchInput(bool down);
    void benchStep(PlayerObject* p1);

    inline BenchRun benchBest;
    inline size_t benchBestTicks = 0;
    inline bool benchBestDirty = false;
    void benchFinish();
    void benchFlush();
    void benchCheck(PlayLayer* layer, PlayerObject* p1);
    void queueInput(int ticks, bool down);   // (click_gate.cpp)
    void ledgerOpen(bool down, bool p2Side);
    void ledgerClose(bool held);
    void ledgerMark(uint32_t id, char status);
    std::string ledgerText();

    struct Stats {
        int saves = 0;
        int earlySum = 0;
        int attempts = 0;
        std::map<int, int> savesAt;

        int spamMoved = 0;    // clicks the spam assist moved, and how long they waited (ticks)
        int spamWaited = 0;
    };
    inline Stats attemptStats;
    inline Stats sessionStats;
    inline std::string statsKey;

    void noteSpamMove(int delay);
    void noteSave(PlayLayer* layer, int ticks);
    std::string attemptSummary();
    void endAttempt();
    bool trainInstead(PlayLayer* layer, int ticks, bool down, char const* what);

    constexpr char const* PROFILE_KEYS[] = { "robust-saves", "orb-align", "orb-timing", "level-memory",
        "more-time-death-spots", "ship-buffer", "ufo-smart", "ball-smart", "swing-smart", "cbf-sync", "predict-moving-objects",
        "training-mode" };

    struct Globals {
        bool have = false;
        std::vector<bool> values;
        std::string setup;
    };
    inline Globals globals;
    std::string profileKey();
    void saveProfile();
    void restoreGlobals();
    void loadProfile();
    void recoverGlobals();
    void refreshHeatmap();
    std::string statsText();
    bool intercept(GJBaseGameLayer* self, bool down, bool isPlayer1);
    void cycleStage(int dir);

    constexpr int AUTO_MARGIN = 2;

    inline int autoCooldownUntil = 0;

    void updateAutoTagFade();
    void updateNextModeHud(PlayLayer* layer);
    void tryShipGuard(PlayLayer* layer, PlayerObject* p1);
    void deliverPending(PlayLayer* layer, PlayerObject* player);
    // v1.84.6: the click's path ghost run, done on the next physics tick instead of inside the click
    void runDeferredPath(PlayLayer* layer, PlayerObject* p1);
    std::string levelHardestText();
    void forgetLevelMemory();
    void requestRunCheck();
    MenuTelemetry sessionTelemetry();
    void applyHudLayout();
    void refreshOrbDot();
}
