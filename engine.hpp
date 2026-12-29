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
    constexpr size_t PANEL_LINES = 4;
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

    constexpr uint64_t SIZE_TYPES = typeBit(GameObjectType::RegularSizePortal) | typeBit(GameObjectType::MiniSizePortal);
    bool hasType(uint64_t mask, GameObject* object);
    float speedPortalValue(int id);

    std::string stageText();
    std::string stageShortText();
    std::string forecastText();
    void drawRealTrail();
    void ghostAudit(PlayerObject* real, PlayerObject* ghost);
    void deathSnapshot(PlayLayer* layer, float percent);
    int fullWaveHorizon(bool mini, bool alternate);
    void sendButton(PlayLayer* layer, bool down);
    float stepScale();
    int st(int ticks240);
    // the fewest ticks the assist may assume between two edges of YOURS (default 5 = 20.8 ms, about 24 clicks a second): a route that needs
    // a faster flip than that is a route nobody can click, so it does not count as a way out
    int humanMinGap();
    int updateAlternatePhase(bool wasDown, int observedTicks);
    bool alternatePhaseStable(bool wasDown);

    struct AlternatePhaseForecast {
        std::array<int, 7> intervals{};
        int count = 0;
    };
    AlternatePhaseForecast alternatePhaseForecast(bool wasDown);
    void resetAlternateRhythm();

    struct AlternatePredictionScope {
        int previous, previousDown, previousUp;
        std::array<int, 7> previousDownPattern, previousUpPattern;
        int previousDownCount, previousUpCount;
        AlternatePredictionScope(int period, int down, int up,
            AlternatePhaseForecast const& downPattern = {}, AlternatePhaseForecast const& upPattern = {})
          : previous(buf.altPredictionEvery), previousDown(buf.altPredictionDownEvery), previousUp(buf.altPredictionUpEvery),
            previousDownPattern(buf.altPredictionDownPattern), previousUpPattern(buf.altPredictionUpPattern),
            previousDownCount(buf.altPredictionDownPatternCount), previousUpCount(buf.altPredictionUpPatternCount) {
            buf.altPredictionEvery = period;
            buf.altPredictionDownEvery = down;
            buf.altPredictionUpEvery = up;
            buf.altPredictionDownPattern = downPattern.intervals;
            buf.altPredictionUpPattern = upPattern.intervals;
            buf.altPredictionDownPatternCount = downPattern.count;
            buf.altPredictionUpPatternCount = upPattern.count;
        }
        ~AlternatePredictionScope() {
            buf.altPredictionEvery = previous;
            buf.altPredictionDownEvery = previousDown;
            buf.altPredictionUpEvery = previousUp;
            buf.altPredictionDownPattern = previousDownPattern;
            buf.altPredictionUpPattern = previousUpPattern;
            buf.altPredictionDownPatternCount = previousDownCount;
            buf.altPredictionUpPatternCount = previousUpCount;
        }
    };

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
    ccColor3B lineColor(std::string const& line);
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
        int sinceInput = 999, rapid = 0, altRapid = 0;
        std::array<int, 7> altDownSamples{}, altUpSamples{};
        int altDownSampleCount = 0, altUpSampleCount = 0, altDownSampleNext = 0, altUpSampleNext = 0;
        int altDownEvery = 7, altUpEvery = 7, altWaveDelay = 0;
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
                resetAlternateRhythm();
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
    };
    inline std::vector<Mover> movers;
    void collectMovers();
    void placeMovers(int steps);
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
    void memoryNote(PlayerObject* p1, int delay);
    void memoryTick();

    bool memorySaysSkip(int slice);
    void memoryDeath();
    bool memorySaysSkip(int slice);
    int memoryDelay(int slice);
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
    void releaseAutoClicks();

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
    bool pathTrajectoryOn();   // engine_session.cpp: the light trajectory path view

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
    std::vector<CCPoint> recordRun(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter, bool* died = nullptr, bool traceThroughHits = false, int* collisionAt = nullptr);
    void drawPath(std::vector<CCPoint> const& path, int delay, ccColor4F color, int collisionAt = -1, CCDrawNode* node = nullptr);

    struct RouteChoice {
        std::vector<CCPoint> path;
        int delay = 0;
        int hit = -1;
        bool idle = true;
        bool survives = false;
        float clear = 1000.f;
    };

    inline std::vector<CCPoint> hazardPts;
    inline std::vector<CCPoint> solidPts;

    inline std::vector<CCRect> hazardRects;
    inline std::vector<CCRect> solidRects;
    inline bool hazardsScanned = false;
    float pointClearance(CCPoint at, float halfW, float halfH);
    void ensureHazards(PlayLayer* layer);
    float routeClearance(std::vector<CCPoint> const& path);
    RouteChoice chooseRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int releaseAfter, int maxDelay, double limitMs);
    void showPaths(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int chosen, bool down, int horizon, int releaseAfter, bool force = false);
    inline bool pathBestEffort = false;

    struct WaveRoute {
        std::vector<int> edges;
        int reach = 0;
        bool survives = false;
        int runs = 0;
        bool tapStyle = false;
    };

    struct WavePlanAlt {
        std::vector<int> flips;
        int reach = 0;
        bool survives = false;
    };
    struct WaveVerdict {
        int fire = 0;
        bool changed = false;
        bool partial = false;
        bool planned = false;
        bool portal = false;
        bool planSurvives = false;
        bool timedOut = false;
        int look = 0;
        int lifeNow = 0;
        int lifeAfter = 0;
        int tolerance = -1;
        int runs = 0;
        std::vector<int> plan;
        std::vector<WavePlanAlt> alts;
        std::string why;
    };
    int waveLook(PlayLayer* layer, PlayerObject* p1);
    void noteYourPress(int tick);
    // ticks between YOUR recent presses (average of the last few, counting the one being decided), or -1 when fewer than two
    int yourPressGap();
    // ticks between your last two presses (the one being decided counts), or -1
    int yourLastPressGap();
    bool spamNow();
    // one line for the log: how fast you click, whether it is steady, and what the takeover needs
    std::string spamStatus();
    // are your last 4 presses evenly spaced (consistency spam)?
    bool yourRhythmSteady();
    // STRICT SPAM: in a tight corridor the wave assist only takes over when your own clicks reach the band; true = it must not (why = the log text)
    bool strictSpamBlocks(PlayLayer* layer, PlayerObject* p1, std::string* why);
    void resetSpamNow();
    double yourCps();

    // what made a steady zigzag work at a spot: tried first the next time the same spot is planned (a faster start for the wave spam)
    struct RhythmHint {
        bool valid = false;
        double rate = 0.0;
        int bias = 0;
        int drift = 0;
        int phase = 0;
    };
    struct WaveFlipPlan {
        RhythmHint chosen;
        bool warm = false;
        std::vector<int> flips;
        bool portalAhead = false;
        int reach = 0;
        bool survives = false;
        int runs = 0;
        int nodes = 0;
        bool timedOut = false;
        bool rhythm = false;
        bool letGo = false;
        double cps = 0.0;
        int room = 0;
        int bias = 0;
        int drift = 0;
        // a route refused in a wide gap because it grazes a hazard or a wall: how close it came (units), -1 = not refused
        float graze = -1.f;
        // the CPS cap left no route in this gap: true when a route exists without the cap (only worked out while Explain inputs is on)
        bool capBlocked = false;
    };
    // the only click rates the wave alternate assist ever spams at (the CPS cap, 16 by default, sits inside this range)
    inline constexpr int RHYTHM_CPS_LOW = 15;
    inline constexpr int RHYTHM_CPS_HIGH = 21;   // 20-21 CPS is about the most a human can click
    // a gap with at least this much room (ticks, up and down together) is a WIDE gap: the assist keeps away from the walls there (Stay off the walls)
    inline constexpr int WIDE_GAP_ROOM = 36;
    // The CPS CAP as a rule for every route: the fewest ticks between two presses (240 / cap, 16 CPS = 15 ticks). The top of the range (21) means
    // "no cap": 0, the old behaviour.
    inline int capPeriodTicks(double capCps, int ticksPerSecond) {
        if (capCps >= static_cast<double>(RHYTHM_CPS_HIGH) - 0.001) {
            return 0;
        }
        return std::max(1, static_cast<int>(std::ceil(static_cast<double>(std::max(1, ticksPerSecond)) / std::max(1.0, capCps) - 0.001)));
    }
    struct RhythmParams {
        double cpsMin = RHYTHM_CPS_LOW;
        double cpsMax = RHYTHM_CPS_HIGH;
        // the CPS CAP: no zigzag is ever planned above rateCeil, and the least a zigzag may run at is rateFloor (15, or the cap when the cap is lower)
        double rateFloor = RHYTHM_CPS_LOW;
        double rateCeil = RHYTHM_CPS_HIGH;
        // STAY OFF THE WALLS (ticks, 0 = off): in a wide gap the zigzag walks toward the middle of the gap, and a zigzag that still grazes a
        // hazard or a wall (closer than about half of this, in units) is not followed
        int comfort = 0;
        double userCps = 0.0;
        // a very steady slow spam (5 to 10 CPS, the Grief consistency part) is followed at your own rate; anything else stays in the band
        bool steady = false;
        // you spam slower than the band (under 12 CPS): the route runs at YOUR rate and never faster, because every flip of the
        // route needs a click of yours (a plan at 15 CPS over a 7.7 CPS spam missed every other flip)
        bool ownOnly = false;
        // the rate of the route that is running now: a re-plan keeps it, so the spam does not wander between rates
        double preferRate = 0.0;
        // when planning from scratch: the first flip is wanted this many ticks from now (0 = right at your click), -1 = no wish
        int firstWanted = -1;
        int maxRoom = 18;
        int drift = 0;
        RhythmHint hint;
    };
    WaveFlipPlan planWaveRhythm(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel, int goalRel,
        int minGap, double budgetMs, RhythmParams const& params);
    WaveFlipPlan planSpiderFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel, int goalRel,
        int minGap, int hold, double budgetMs);
    // minPeriod: the fewest ticks between two flips of the same kind (a press and the next press), which is the CPS cap (240 / cap ticks, 0 = none).
    // margin: the fewest ticks before the crash the route may turn at (always tried); preferMargin: how early it likes to turn (a wide gap turns
    // well before the wall, 0 = the margin); maxMargin: the most it may try.
    WaveFlipPlan planWaveFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& fixedRel,
        std::vector<int> const& seedRel, int goalRel, int minGap, int margin, double budgetMs, int minPeriod = 0, int maxMargin = 14,
        int preferMargin = 0);
    // the least distance (units) between the wave and a hazard or a wall along a route (1000 = nothing near), -1 when the route does not survive;
    // startClear (when given) gets the distance the wave has right now
    float routeGrazeClearance(PlayLayer* layer, PlayerObject* p1, std::vector<int> const& flipsRel, int horizon, float* startClear = nullptr);
    // A route in a wide gap is refused when it passes closer than `graze` units to a hazard or a wall AND closer than the wave is right now
    // (a wave that already sits near the floor may leave it: that route only gets safer)
    inline bool routeGrazes(float routeClear, float startClear, float graze) {
        return routeClear >= 0.f && routeClear < graze && routeClear < startClear - 0.5f;
    }
    std::vector<CCPoint> traceFlips(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> const& flipsRel, int horizon, int* hit);
    bool pathFollowActive();
    void resetPathFollow();
    void endPathFollow(PlayLayer* layer, char const* why);
    bool followOnEdge(PlayLayer* layer, PlayerObject* p1, bool down);
    void tickPathFollow(PlayLayer* layer, PlayerObject* p1);
    WaveVerdict judgeWaveEdge(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, std::vector<int> const& pending,
        int defaultFire, double budgetMs, bool wantAlts, int userGap = -1);
    void drawWaveVerdict(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, WaveVerdict const& v, bool candidates);
    WaveRoute liveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, double budgetMs);
    WaveRoute planTapRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, std::vector<int> seed, int horizon,
        int hold, double budgetMs, int fixedPairs, int slack);

    constexpr int ROUTE_LOOK = 300;   // 1.25 s: one 480-tick run cost more than the whole planning budget, so the planner never got past the first spike (v1.45.0)
    void backgroundRoute(PlayLayer* layer, PlayerObject* p1);
    int routeGuidedPress(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int maxDelay, int hold, std::string* why);
    WaveRoute planWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int firstDelay, bool down,
        std::vector<int> seed, int horizon, double budgetMs);
    WaveRoute liveWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, double budgetMs);
    std::vector<CCPoint> recordWaveRoute(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, WaveRoute const& route,
        int horizon, int* hitAt, std::vector<CCPoint>* second = nullptr);
    int routeEdgeDelay(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay,
        std::vector<int>* routeOut, bool preferRoute = false);
    void forgetWaveRoute();
    void drawWaveRoute(std::vector<CCPoint> const& path, std::vector<int> const& edges, bool tapStyle, bool survives, int hitAt);
    void startDrift(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter);
    void decided(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int delay, bool down, int horizon, int releaseAfter);
    int fullWaveHorizon(bool mini, bool alternate = false);
    int alignOrb(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int horizon, int releaseAfter, int learned, int maxDelay, int* landed);

#ifdef GEODE_IS_MOBILE
    inline constexpr bool IS_PHONE = true;
#else
    inline constexpr bool IS_PHONE = false;
#endif
    inline int dbgBestK = 0;
    inline int dbgBestRet = -1;
    bool probeGap(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, int& holdLife, int& idleLife);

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

    struct ForecastStats {
        int n = 0;
        long absSum = 0;
        long sum = 0;
        int last = 0;
    };
    inline ForecastStats altForecast;

    struct TrailPoint {
        CCPoint pos;
        float err;
    };
    inline std::deque<TrailPoint> realTrail;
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
    int searchWave(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay, int base, int* landed, bool requireFullSurvival = false, int preferredDelay = 0);
    int searchAlternateWave(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, int horizon, int maxDelay, int base, int preferredDelay, int* landed, int smoothTarget = -1);
    int searchDelay(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, bool dual, bool down, bool anyWave, int horizon, int maxDelay, int releaseAfter, int base, int* landed, bool needFull = false, int preferredDelay = 0);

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
    void livePath(PlayLayer* layer, PlayerObject* p1);
    void queueInput(int ticks, bool down);
    void ledgerOpen(bool down, bool p2Side);
    void ledgerClose(bool held);
    void ledgerMark(uint32_t id, char status);
    std::string ledgerText();

    struct Stats {
        int saves = 0;
        int earlySum = 0;
        int attempts = 0;
        std::map<int, int> savesAt;

        int altEdges = 0;
        int altAdjusted = 0;
        int altNoGain = 0;
        int altMarginRejected = 0;
        int altPortalPass = 0;
        int altDelaySum = 0;
    };
    inline Stats attemptStats;
    inline Stats sessionStats;
    inline std::string statsKey;

    enum class AlternateResult { Adjusted, NoGain, MarginRejected, PortalPass };

    struct AltEdge {
        int tick;
        AlternateResult result;
        int delay;
    };
    inline std::deque<AltEdge> altRecent;
    void noteAlternateResult(AlternateResult result, int delay = 0);
    void altDeathReport(float percent);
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
